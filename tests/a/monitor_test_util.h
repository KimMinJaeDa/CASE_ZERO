/* Helpers shared by the A4 Game Monitor Thread tests. */
#ifndef MONITOR_TEST_UTIL_H
#define MONITOR_TEST_UTIL_H

#include <dirent.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
        exit(1); \
    } \
} while (0)

static inline long long test_now_ms(void)
{
    struct timespec now;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static inline void test_sleep_ms(int ms)
{
    struct timespec delay = { ms / 1000, (long)(ms % 1000) * 1000000L };
    while (nanosleep(&delay, &delay) < 0) {}
}

/* Count entries of a /proc/self directory (threads or fds). */
static inline int test_count_entries(const char *path)
{
    DIR *dir = opendir(path);
    CHECK(dir != NULL);
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] != '.') ++count;
    }
    CHECK(closedir(dir) == 0);
    return count;
}

/* Wait up to 1 s for the thread count to settle (join is synchronous; this only absorbs /proc lag). */
static inline int test_threads_settle(int expected)
{
    long long deadline = test_now_ms() + 1000;
    int n;
    while ((n = test_count_entries("/proc/self/task")) != expected && test_now_ms() < deadline) {
        test_sleep_ms(1);
    }
    return n;
}

/* Thread IDs present before the monitor thread starts (main, plus any sanitizer threads). */
static int test_baseline_tids[16];
static int test_baseline_count;

static inline void *test_noop_thread(void *argument) { return argument; }

static inline void test_snapshot_threads(void)
{
    /* A sanitizer starts its own thread at the first pthread_create(); let that happen first. */
    pthread_t warmup;
    CHECK(pthread_create(&warmup, NULL, test_noop_thread, NULL) == 0);
    CHECK(pthread_join(warmup, NULL) == 0);
    test_sleep_ms(20);

    DIR *dir = opendir("/proc/self/task");
    CHECK(dir != NULL);
    struct dirent *entry;
    test_baseline_count = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        CHECK(test_baseline_count < 16);
        test_baseline_tids[test_baseline_count++] = atoi(entry->d_name);
    }
    CHECK(closedir(dir) == 0);
}

/*
 * Read SigBlk of the one thread that is new since test_snapshot_threads() and
 * check that SIGINT, SIGTERM, SIGHUP, SIGQUIT, and SIGUSR1 are blocked there.
 */
static inline int test_new_thread_blocks_signals(void)
{
    DIR *dir = opendir("/proc/self/task");
    CHECK(dir != NULL);
    struct dirent *entry;
    int ok = 0, seen = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        int tid = atoi(entry->d_name), old = 0;
        for (int i = 0; i < test_baseline_count; ++i) old |= test_baseline_tids[i] == tid;
        if (old) continue;
        char path[300], line[256];
        snprintf(path, sizeof path, "/proc/self/task/%s/status", entry->d_name);
        FILE *status = fopen(path, "r");
        CHECK(status != NULL);
        while (fgets(line, sizeof line, status) != NULL) {
            unsigned long long mask;
            if (sscanf(line, "SigBlk: %llx", &mask) == 1) {
                const int signals[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGUSR1 };
                ok = 1;
                for (size_t i = 0; i < sizeof signals / sizeof signals[0]; ++i) {
                    if (!(mask & (1ULL << (signals[i] - 1)))) ok = 0;
                }
            }
        }
        CHECK(fclose(status) == 0);
        ++seen;
    }
    CHECK(closedir(dir) == 0);
    return seen == 1 && ok;
}

#endif
