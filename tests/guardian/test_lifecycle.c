#define _XOPEN_SOURCE 700
#include "guardian.h"
#include "ipc.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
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

enum ReplyFault { REPLY_NORMAL, REPLY_BAD_TYPE, REPLY_BAD_VALUE, REPLY_BAD_ID,
                  REPLY_NO_NUL, REPLY_SHORT, REPLY_TRUNCATED, REPLY_TIMEOUT };
static enum ReplyFault reply_fault;

ssize_t __real_send(int fd, const void *data, size_t length, int flags);

ssize_t __wrap_send(int fd, const void *data, size_t length, int flags)
{
    const GuardianMessage *packet = data;
    if (length != sizeof *packet || packet->type != MSG_START_RESULT ||
        reply_fault == REPLY_NORMAL) {
        return __real_send(fd, data, length, flags);
    }

    GuardianMessage changed = *packet;
    unsigned char oversized[sizeof changed + 1] = {0};
    switch (reply_fault) {
    case REPLY_BAD_TYPE: changed.type = MSG_SHUTDOWN; break;
    case REPLY_BAD_VALUE: changed.value = 2; break;
    case REPLY_BAD_ID: changed.evidence_id[1] = 'x'; break;
    case REPLY_NO_NUL: memset(changed.data, 'x', sizeof changed.data); break;
    case REPLY_SHORT: return __real_send(fd, &changed, length - 1, flags);
    case REPLY_TRUNCATED:
        memcpy(oversized, &changed, length);
        return __real_send(fd, oversized, sizeof oversized, flags);
    case REPLY_TIMEOUT:
        for (;;) {
            pause();
        }
    case REPLY_NORMAL: break;
    }
    return __real_send(fd, &changed, length, flags);
}

static long long now_ms(void)
{
    struct timespec now;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return 1000LL * now.tv_sec + now.tv_nsec / 1000000;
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

static pid_t guardian_child_pid(void)
{
    FILE *children = fopen("/proc/thread-self/children", "r");
    CHECK(children != NULL);
    int child;
    CHECK(fscanf(children, "%d", &child) == 1 && child > 0);
    int extra;
    CHECK(fscanf(children, "%d", &extra) == EOF && feof(children));
    CHECK(fclose(children) == 0);
    return (pid_t)child;
}

static void check_baseline(int baseline_fds)
{
    errno = 0;
    CHECK(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);
    CHECK(count_entries("/proc/self/fd") == baseline_fds);
    CHECK(count_entries("/proc/self/task") == 1);
}

static void test_parent_death(void)
{
    CHECK(prctl(PR_SET_CHILD_SUBREAPER, 1L, 0L, 0L, 0L) == 0);
    int pipefd[2];
    CHECK(pipe(pipefd) == 0);
    pid_t game = fork();
    CHECK(game >= 0);
    if (game == 0) {
        CHECK(close(pipefd[0]) == 0);
        CHECK(guardian_start("watch") == 0);
        pid_t child = guardian_child_pid();
        CHECK(write(pipefd[1], &child, sizeof child) == sizeof child);
        CHECK(close(pipefd[1]) == 0);
        for (;;) {
            pause();
        }
    }

    CHECK(close(pipefd[1]) == 0);
    pid_t orphan;
    CHECK(read(pipefd[0], &orphan, sizeof orphan) == sizeof orphan);
    CHECK(close(pipefd[0]) == 0);
    CHECK(kill(game, SIGKILL) == 0);
    int status;
    CHECK(waitpid(game, &status, 0) == game);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);

    long long deadline = now_ms() + 3000;
    pid_t result;
    while ((result = waitpid(orphan, &status, WNOHANG)) == 0 &&
           now_ms() < deadline) {
        struct timespec delay = { .tv_nsec = 10000000 };
        CHECK(nanosleep(&delay, NULL) == 0);
    }
    if (result == 0) {
        CHECK(kill(orphan, SIGKILL) == 0);
        CHECK(waitpid(orphan, &status, 0) == orphan);
    }
    CHECK(result == orphan && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

int main(void)
{
    /* 실행 명령에서 만든 전용 임시 디렉터리를 사용한다. */
    CHECK(mkdir("watch", 0700) == 0);
    umask(0);
    int baseline_fds = count_entries("/proc/self/fd");
    guardian_stop();
    for (int round = 0; round < 50; ++round) {
        CHECK(guardian_start("watch") == 0);
        CHECK(guardian_start("watch") == -1 && errno == EALREADY);
        pid_t child = guardian_child_pid();
        char tasks[64];
        CHECK(snprintf(tasks, sizeof tasks, "/proc/%ld/task", (long)child) > 0);
        CHECK(count_entries(tasks) == 2);
        const int ignored[] = { SIGINT, SIGQUIT, SIGHUP, SIGTSTP };
        for (size_t index = 0; index < sizeof ignored / sizeof ignored[0]; ++index) {
            CHECK(kill(child, ignored[index]) == 0);
        }
        guardian_stop();
        guardian_stop();
        check_baseline(baseline_fds);
    }
    struct stat info;
    CHECK(stat("logs", &info) == 0 && (info.st_mode & 0777) == 0700);
    CHECK(stat("logs/guardian.log", &info) == 0 && (info.st_mode & 0777) == 0600);
    puts("PASS: start/stop x50, threads, fds, child reaping and log modes");

    char too_long[IPC_DATA_MAX + 1];
    memset(too_long, 'x', sizeof too_long - 1);
    too_long[sizeof too_long - 1] = '\0';
    CHECK(guardian_start(NULL) == -1 && errno == EINVAL);
    CHECK(guardian_start("") == -1 && errno == EINVAL);
    CHECK(guardian_start(too_long) == -1 && errno == EINVAL);
    CHECK(guardian_start("missing") == -1);
    CHECK(guardian_start("logs/guardian.log") == -1);
    CHECK(rename("logs", "saved-logs") == 0);
    int fd = open("logs", O_CREAT | O_EXCL | O_WRONLY, 0600);
    CHECK(fd >= 0 && close(fd) == 0);
    CHECK(guardian_start("watch") == -1);
    CHECK(unlink("logs") == 0);
    CHECK(rename("saved-logs", "logs") == 0);
    struct rlimit original, limited;
    CHECK(getrlimit(RLIMIT_NOFILE, &original) == 0);
    limited = original;
    /* 표준 FD 3개, 자식 소켓, 로그 FD까지만 허용한다. */
    limited.rlim_cur = 5;
    CHECK(setrlimit(RLIMIT_NOFILE, &limited) == 0);
    CHECK(guardian_start("watch") == -1);
    CHECK(setrlimit(RLIMIT_NOFILE, &original) == 0);
    guardian_stop();
    check_baseline(baseline_fds);
    puts("PASS: bad argument/path, log failure and fd exhaustion");

    for (reply_fault = REPLY_BAD_TYPE; reply_fault < REPLY_TIMEOUT; ++reply_fault) {
        CHECK(guardian_start("watch") == -1 && errno == EPROTO);
        check_baseline(baseline_fds);
    }
    long long start = now_ms();
    CHECK(guardian_start("watch") == -1 && errno == ETIMEDOUT);
    long long elapsed = now_ms() - start;
    CHECK(elapsed >= 1990 && elapsed < 3000);
    reply_fault = REPLY_NORMAL;
    check_baseline(baseline_fds);
    printf("PASS: invalid start replies and startup timeout (%lldms)\n", elapsed);

    CHECK(guardian_start("watch") == 0);
    CHECK(kill(guardian_child_pid(), SIGTERM) == 0);
    guardian_stop();
    check_baseline(baseline_fds);

    CHECK(guardian_start("watch") == 0);
    pid_t child = guardian_child_pid();
    CHECK(kill(child, SIGSTOP) == 0);
    int status;
    CHECK(waitpid(child, &status, WUNTRACED) == child && WIFSTOPPED(status));
    start = now_ms();
    guardian_stop();
    elapsed = now_ms() - start;
    CHECK(elapsed >= 1990 && elapsed < 3000);
    check_baseline(baseline_fds);
    printf("PASS: abnormal child exit and forced shutdown (%lldms)\n", elapsed);

    test_parent_death();
    check_baseline(baseline_fds);
    puts("PASS: parent SIGKILL, child exits on EOF and is reaped");
    return 0;
}
