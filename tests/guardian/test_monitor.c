#define _GNU_SOURCE
#include "monitor.h"

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double now_ms(void)
{
    struct timespec ts;
    assert(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}

static void pause_ms(int ms)
{
    struct timespec delay = { .tv_sec = ms / 1000,
                             .tv_nsec = (ms % 1000) * 1000000L };
    while (nanosleep(&delay, &delay) < 0) {
        assert(errno == EINTR);
    }
}

static int entries(const char *path)
{
    DIR *dir = opendir(path);
    assert(dir != NULL);
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (strcmp(entry->d_name, ".") != 0 &&
            strcmp(entry->d_name, "..") != 0) {
            ++count;
        }
    }
    assert(closedir(dir) == 0);
    return count;
}

static void check_counts(int fds, int tasks)
{
    double deadline = now_ms() + 1000;
    while (entries("/proc/self/task") != tasks && now_ms() < deadline) {
        pause_ms(1);
    }
    assert(entries("/proc/self/fd") == fds);
    assert(entries("/proc/self/task") == tasks);
}

static void file_path(char *out, const char *dir, const char *name)
{
    int n = snprintf(out, PATH_MAX, "%s/%s", dir, name);
    assert(n >= 0 && n < PATH_MAX);
}

static void create_file(const char *path)
{
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    assert(fd >= 0);
    assert(close(fd) == 0);
}

/* 이벤트 개수를 고정하지 않고 종류와 경로를 확인한다. */
static void expect_event(GuardianMonitor *monitor, int type,
                         const char *name, int error_code)
{
    double deadline = now_ms() + 3000;
    while (now_ms() < deadline) {
        GuardianMonitorEvent event;
        int result = guardian_monitor_next_event(monitor, &event);
        assert(result >= 0);
        if (result == 1) {
            if (event.type == type && strcmp(event.path, name) == 0 &&
                event.error_code == error_code) {
                return;
            }
            assert(event.type != GUARDIAN_MONITOR_ERROR);
            continue;
        }
        struct pollfd pfd = { .fd = guardian_monitor_event_fd(monitor),
                              .events = POLLIN };
        int ready = poll(&pfd, 1, 50);
        assert(ready >= 0 || errno == EINTR);
    }
    fprintf(stderr, "Missing event: type=%d name=%s\n", type, name);
    abort();
}

static void expect_finished(GuardianMonitor *monitor)
{
    double deadline = now_ms() + 3000;
    while (now_ms() < deadline) {
        GuardianMonitorEvent event;
        int result = guardian_monitor_next_event(monitor, &event);
        if (result == -1) {
            assert(errno == EPIPE);
            return;
        }
        pause_ms(1);
    }
    abort();
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    char root[] = "/tmp/casezero-monitor-XXXXXX";
    assert(mkdtemp(root) != NULL);
    int baseline_fds = entries("/proc/self/fd");
    int baseline_tasks = entries("/proc/self/task");
    char path[PATH_MAX], other[PATH_MAX];

    GuardianMonitor *monitor = guardian_monitor_start(root);
    assert(monitor != NULL);
    GuardianMonitorEvent output, original;
    memset(&output, 0x5a, sizeof output);
    memcpy(&original, &output, sizeof output);
    assert(guardian_monitor_next_event(monitor, &output) == 0);
    assert(memcmp(&output, &original, sizeof output) == 0);

    file_path(path, root, "sample.txt");
    create_file(path);
    expect_event(monitor, GUARDIAN_MONITOR_CREATED, "sample.txt", 0);
    int fd = open(path, O_WRONLY | O_APPEND);
    assert(fd >= 0);
    assert(write(fd, "data", 4) == 4);
    assert(close(fd) == 0);
    expect_event(monitor, GUARDIAN_MONITOR_MODIFIED, "sample.txt", 0);

    fd = open(path, O_RDONLY);
    assert(fd >= 0);
    char content[4];
    assert(read(fd, content, sizeof content) == sizeof content);
    assert(close(fd) == 0);
    struct pollfd idle = { .fd = guardian_monitor_event_fd(monitor), .events = POLLIN };
    assert(poll(&idle, 1, 80) == 0);

    file_path(other, root, "renamed.txt");
    assert(rename(path, other) == 0);
    expect_event(monitor, GUARDIAN_MONITOR_DELETED, "sample.txt", 0);
    expect_event(monitor, GUARDIAN_MONITOR_CREATED, "renamed.txt", 0);
    assert(unlink(other) == 0);
    expect_event(monitor, GUARDIAN_MONITOR_DELETED, "renamed.txt", 0);
    pause_ms(20);
    double start = now_ms();
    assert(guardian_monitor_stop(&monitor) == 0);
    double idle_stop_ms = now_ms() - start;
    assert(idle_stop_ms < 2000 && monitor == NULL);
    assert(guardian_monitor_stop(&monitor) == 0);
    check_counts(baseline_fds, baseline_tasks);
    printf("PASS: create/modify/delete/rename; reads ignored; idle stop %.2fms\n", idle_stop_ms);

    monitor = guardian_monitor_start(root);
    assert(monitor != NULL);
    int pipe_fd = guardian_monitor_event_fd(monitor);
    int capacity = fcntl(pipe_fd, F_SETPIPE_SZ, 4096);
    assert(capacity > 0);
    for (int i = 0; i < 120; ++i) {
        char name[32];
        assert(snprintf(name, sizeof name, "f-%03d", i) > 0);
        file_path(path, root, name);
        create_file(path);
    }
    int queued = 0;
    double deadline = now_ms() + 3000;
    do {
        assert(ioctl(pipe_fd, FIONREAD, &queued) == 0);
        if (queued > capacity - (int)sizeof(GuardianMonitorEvent)) {
            break;
        }
        pause_ms(1);
    } while (now_ms() < deadline);
    assert(queued > capacity - (int)sizeof(GuardianMonitorEvent));
    pause_ms(20);
    start = now_ms();
    assert(guardian_monitor_stop(&monitor) == 0);
    double full_stop_ms = now_ms() - start;
    assert(full_stop_ms < 2000 && monitor == NULL);
    for (int i = 0; i < 120; ++i) {
        char name[32];
        assert(snprintf(name, sizeof name, "f-%03d", i) > 0);
        file_path(path, root, name);
        assert(unlink(path) == 0);
    }
    check_counts(baseline_fds, baseline_tasks);
    printf("PASS: saturated pipe %d/%d bytes; stop %.2fms\n", queued, capacity, full_stop_ms);

    for (int i = 0; i < 50; ++i) {
        monitor = guardian_monitor_start(root);
        assert(monitor != NULL);
        assert(guardian_monitor_stop(&monitor) == 0);
        assert(guardian_monitor_stop(&monitor) == 0);
        check_counts(baseline_fds, baseline_tasks);
    }
    assert(guardian_monitor_start(NULL) == NULL && errno == EINVAL);
    assert(guardian_monitor_start("") == NULL && errno == EINVAL);
    file_path(path, root, "missing");
    for (int i = 0; i < 50; ++i) {
        assert(guardian_monitor_start(path) == NULL && errno == ENOENT);
    }
    file_path(path, root, "regular");
    create_file(path);
    assert(guardian_monitor_start(path) == NULL && errno == ENOTDIR);
    assert(unlink(path) == 0);
    assert(guardian_monitor_event_fd(NULL) == -1 && errno == EINVAL);
    assert(guardian_monitor_next_event(NULL, &output) == -1 && errno == EINVAL);
    assert(guardian_monitor_stop(NULL) == -1 && errno == EINVAL);
    check_counts(baseline_fds, baseline_tasks);
    puts("PASS: lifecycle x50, invalid arguments, failed starts x50; FD/thread counts unchanged");

    /* 첫 FD 생성 후 pipe 생성이 실패하는 경로의 정리를 확인한다. */
    struct rlimit previous_limit, limited;
    assert(getrlimit(RLIMIT_NOFILE, &previous_limit) == 0);
    limited = previous_limit;
    limited.rlim_cur = 4;
    assert(setrlimit(RLIMIT_NOFILE, &limited) == 0);
    monitor = guardian_monitor_start(root);
    int saved_error = errno;
    assert(setrlimit(RLIMIT_NOFILE, &previous_limit) == 0);
    assert(monitor == NULL && saved_error == EMFILE);
    check_counts(baseline_fds, baseline_tasks);
    puts("PASS: FD exhaustion during partial initialization; no leaks");

    file_path(path, root, "watched");
    assert(mkdir(path, 0700) == 0);
    monitor = guardian_monitor_start(path);
    assert(monitor != NULL);
    assert(rmdir(path) == 0);
    expect_event(monitor, GUARDIAN_MONITOR_ERROR, "", ESTALE);
    expect_finished(monitor);
    assert(guardian_monitor_stop(&monitor) == 0);
    check_counts(baseline_fds, baseline_tasks);
    puts("PASS: watched directory deletion -> error -> finished -> cleanup");

    monitor = guardian_monitor_start(root);
    assert(monitor != NULL);
    char long_name[201];
    memset(long_name, 'x', sizeof long_name - 1);
    long_name[sizeof long_name - 1] = '\0';
    file_path(path, root, long_name);
    create_file(path);
    expect_event(monitor, GUARDIAN_MONITOR_ERROR, "", ENAMETOOLONG);
    expect_finished(monitor);
    assert(guardian_monitor_stop(&monitor) == 0);
    assert(unlink(path) == 0);
    check_counts(baseline_fds, baseline_tasks);
    assert(rmdir(root) == 0);
    puts("PASS: long filename reported without truncation; all temporary files removed");
    return 0;
}
