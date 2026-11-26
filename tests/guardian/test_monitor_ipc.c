#define _POSIX_C_SOURCE 200809L
#include "game.h"
#include "evidence_policy.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s (errno=%d)\n", \
                __FILE__, __LINE__, #condition, errno); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { FLOOD_FILES = 400, EVENT_TIMEOUT_MS = 3000, AUTH_LIMIT_MS = 1500 };
static atomic_int produced;

static long long now_ms(void)
{
    struct timespec now;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return 1000LL * now.tv_sec + now.tv_nsec / 1000000;
}

static void pause_ms(long milliseconds)
{
    struct timespec delay = { .tv_nsec = milliseconds * 1000000L };
    while (nanosleep(&delay, &delay) == -1) {
        CHECK(errno == EINTR);
    }
}

static int count_entries(const char *path)
{
    DIR *directory = opendir(path);
    CHECK(directory != NULL);
    int count = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(directory);
        if (entry == NULL) {
            CHECK(errno == 0);
            break;
        }
        if (entry->d_name[0] != '.') {
            ++count;
        }
    }
    CHECK(closedir(directory) == 0);
    return count;
}

static pid_t child_pid(void)
{
    FILE *children = fopen("/proc/thread-self/children", "r");
    CHECK(children != NULL);
    long child;
    CHECK(fscanf(children, "%ld", &child) == 1 && child > 0);
    CHECK(fclose(children) == 0);
    return (pid_t)child;
}

static int child_threads(pid_t child)
{
    char path[64];
    CHECK(snprintf(path, sizeof path, "/proc/%ld/task", (long)child) > 0);
    return count_entries(path);
}

static bool matches(const GuardianEvent *event, int type, int value,
                    const char *path)
{
    return event->type == type && event->value == value &&
           (path == NULL || strcmp(event->message, path) == 0);
}

static void expect_event(int type, int value, const char *path)
{
    long long deadline = now_ms() + EVENT_TIMEOUT_MS;
    do {
        GuardianEvent event;
        while (game_guardian_pop_event(&event) == 1) {
            if (matches(&event, type, value, path)) {
                CHECK(event.evidence_id[0] == '\0');
                return;
            }
            CHECK(event.type != GUARDIAN_EVENT_ERROR);
        }
        pause_ms(5);
    } while (now_ms() < deadline);
    CHECK(!"expected Guardian event");
}

static void create_file(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    CHECK(fd >= 0);
    CHECK(close(fd) == 0);
}

static void modify_file(const char *path)
{
    int fd = open(path, O_WRONLY | O_APPEND);
    CHECK(fd >= 0);
    CHECK(write(fd, "x", 1) == 1);
    CHECK(close(fd) == 0);
}

static void register_and_check(const char *id)
{
    GuardianEvent reply;
    long long start = now_ms();
    CHECK(game_guardian_register(id, &reply) == 0);
    CHECK(now_ms() - start < AUTH_LIMIT_MS);
    CHECK(reply.type == GUARDIAN_EVENT_REGISTER_RESULT && reply.value == 1);
    CHECK(strcmp(reply.evidence_id, id) == 0);
}

static void unlock_and_check(int approved)
{
    GuardianEvent reply;
    long long start = now_ms();
    CHECK(game_guardian_unlock(&reply) == 0);
    CHECK(now_ms() - start < AUTH_LIMIT_MS);
    CHECK(reply.type == GUARDIAN_EVENT_UNLOCK_RESULT && reply.value == approved);
}

static void *produce_changes(void *unused)
{
    (void)unused;
    for (int index = 0; index < FLOOD_FILES; ++index) {
        char path[64];
        CHECK(snprintf(path, sizeof path, "watch/flood-%d", index) > 0);
        create_file(path);
        modify_file(path);
        CHECK(unlink(path) == 0);
        atomic_store(&produced, index + 1);
        pause_ms(1);
    }
    return NULL;
}

static void test_flood(void)
{
    pthread_t producer;
    CHECK(pthread_create(&producer, NULL, produce_changes, NULL) == 0);

    /* 게임 쪽 수신을 잠시 늦춰 소켓과 감시 파이프에 변경이 쌓이게 한다. */
    long long deadline = now_ms() + EVENT_TIMEOUT_MS;
    while (atomic_load(&produced) < 150) {
        CHECK(now_ms() < deadline);
        pause_ms(5);
    }
    CHECK(game_monitor_start() == 0);
    for (int index = 0; index < 10; ++index) {
        register_and_check(EVIDENCE_REQUIRED[index % EVIDENCE_REQUIRED_COUNT].id);
    }
    unlock_and_check(1);
    CHECK(pthread_join(producer, NULL) == 0);
    CHECK(atomic_load(&produced) == FLOOD_FILES);

    create_file("watch/probe");
    expect_event(GUARDIAN_EVENT_FILE_CHANGED, GUARDIAN_FILE_CREATED, "probe");
    CHECK(unlink("watch/probe") == 0);
    CHECK(!game_guardian_unavailable());
}

static void check_shutdown(pid_t child, int starting_fds)
{
    CHECK(game_monitor_stop() == 0);
    guardian_stop();
    CHECK(waitpid(child, NULL, WNOHANG) == -1 && errno == ECHILD);
    char path[64];
    CHECK(snprintf(path, sizeof path, "/proc/%ld/fd", (long)child) > 0);
    CHECK(access(path, F_OK) == -1 && errno == ENOENT);
    CHECK(count_entries("/proc/self/fd") == starting_fds);
}

int main(void)
{
    CHECK(mkdir("watch", 0700) == 0);
    int starting_fds = count_entries("/proc/self/fd");
    CHECK(guardian_start("watch") == 0);
    pid_t child = child_pid();
    CHECK(child_threads(child) == 2);
    CHECK(game_monitor_start() == 0);

    create_file("watch/sample");
    expect_event(GUARDIAN_EVENT_FILE_CHANGED, GUARDIAN_FILE_CREATED, "sample");
    modify_file("watch/sample");
    expect_event(GUARDIAN_EVENT_FILE_CHANGED, GUARDIAN_FILE_MODIFIED, "sample");
    CHECK(unlink("watch/sample") == 0);
    expect_event(GUARDIAN_EVENT_FILE_CHANGED, GUARDIAN_FILE_DELETED, "sample");
    puts("PASS: game receives create, modify and delete with relative paths");

    CHECK(rename("watch", "moved") == 0);
    expect_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_MONITOR, NULL);
    CHECK(!game_guardian_unavailable());
    unlock_and_check(0);
    for (int index = 0; index < EVIDENCE_REQUIRED_COUNT; ++index) {
        register_and_check(EVIDENCE_REQUIRED[index].id);
    }
    unlock_and_check(1);
    check_shutdown(child, starting_fds);
    CHECK(rmdir("moved") == 0);
    puts("PASS: moved watch reports MONITOR error; authentication continues");

    CHECK(mkdir("watch", 0700) == 0);
    CHECK(guardian_start("watch") == 0);
    child = child_pid();
    test_flood();
    CHECK(rmdir("watch") == 0);
    expect_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_MONITOR, NULL);
    CHECK(!game_guardian_unavailable());
    register_and_check(EVIDENCE_REQUIRED[0].id);
    unlock_and_check(1);
    check_shutdown(child, starting_fds);
    puts("PASS: 1,200 changes, matching replies below timeout, delete error, clean shutdown");
    return 0;
}
