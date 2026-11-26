/*
 * guide.md A4: run the Game Monitor Thread against guardian_send_fail.c, a
 * double with the behavior of C's C1 stub (C3 replaces the stub itself).
 * Its guardian_submit_evidence()/request_unlock()/request_log() return -1,
 * which must make Guardian UNAVAILABLE; the stop flag must end the loop and
 * pthread_join() must complete.
 */
#define _POSIX_C_SOURCE 200809L
#include "game.h"
#include "monitor_test_util.h"

#include <pthread.h>

static int same_mask(const sigset_t *a, const sigset_t *b)
{
    for (int signo = 1; signo < 32; ++signo) {
        if (sigismember(a, signo) != sigismember(b, signo)) return 0;
    }
    return 1;
}

int main(void)
{
    GuardianEvent reply;
    int base_fds = test_count_entries("/proc/self/fd");
    test_snapshot_threads();
    const int base = test_baseline_count;  /* 1, or more under a sanitizer */

    /* Not started: requests fail without IPC, stop is a no-op. */
    CHECK(game_guardian_register("E-01", &reply) == -1);
    CHECK(game_monitor_stop() == 0);

    sigset_t before, after;
    CHECK(pthread_sigmask(SIG_SETMASK, NULL, &before) == 0);
    CHECK(game_monitor_start() == 0);
    CHECK(pthread_sigmask(SIG_SETMASK, NULL, &after) == 0);
    CHECK(same_mask(&before, &after));                 /* main thread mask restored */
    CHECK(test_threads_settle(base + 1) == base + 1);
    CHECK(test_new_thread_blocks_signals());    /* A-22: signals only reach main */
    CHECK(game_monitor_start() == -1);                 /* already running */
    CHECK(!game_guardian_unavailable());
    printf("PASS: start -> 2 threads, monitor thread blocks signals, main mask unchanged\n");

    /* The stub's submit returns -1: fatal, UNAVAILABLE, no 3 s timeout. */
    long long start = test_now_ms();
    CHECK(game_guardian_register("E-01", &reply) == -1);
    long long elapsed = test_now_ms() - start;
    CHECK(elapsed < GAME_GUARDIAN_REPLY_TIMEOUT_MS / 2);
    CHECK(game_guardian_unavailable());
    start = test_now_ms();
    CHECK(game_guardian_unlock(&reply) == -1);         /* UNAVAILABLE: returns at once */
    CHECK(test_now_ms() - start < 10);
    printf("PASS: stub submit -1 -> UNAVAILABLE in %lld ms; later requests fail at once\n", elapsed);

    /* Stop flag while the thread waits in UNAVAILABLE. */
    start = test_now_ms();
    CHECK(game_monitor_stop() == 0);
    long long stop_unavailable = test_now_ms() - start;
    CHECK(test_threads_settle(base) == base);
    CHECK(game_monitor_stop() == 0);                   /* repeated stop */
    CHECK(game_guardian_register("E-01", &reply) == -1);
    printf("PASS: stop from UNAVAILABLE joined in %lld ms; repeated stop is a no-op\n", stop_unavailable);

    /* Stop flag while the thread is in the poll loop (stub poll waits one slice). */
    CHECK(game_monitor_start() == 0);
    CHECK(!game_guardian_unavailable());               /* state reset on start */
    test_sleep_ms(3 * GAME_MONITOR_POLL_SLICE_MS + 30);
    start = test_now_ms();
    CHECK(game_monitor_stop() == 0);
    long long stop_polling = test_now_ms() - start;
    CHECK(stop_polling <= GAME_MONITOR_POLL_SLICE_MS + 50);
    CHECK(test_threads_settle(base) == base);
    printf("PASS: stop from poll loop joined in %lld ms (slice %d ms)\n", stop_polling, GAME_MONITOR_POLL_SLICE_MS);

    /* Unlock and log through the stub: both -1 -> UNAVAILABLE. */
    char lines[GUARDIAN_LOG_QUERY_MAX][GUARDIAN_MESSAGE_MAX];
    size_t count = 99;
    CHECK(game_monitor_start() == 0);
    CHECK(game_guardian_unlock(&reply) == -1 && game_guardian_unavailable());
    CHECK(game_monitor_stop() == 0);
    CHECK(game_monitor_start() == 0);
    CHECK(game_guardian_log(lines, &count, &reply) == -1 && count == 0 && game_guardian_unavailable());
    CHECK(game_monitor_stop() == 0);
    /* Bad IDs never reach Guardian and are not fatal. */
    CHECK(game_monitor_start() == 0);
    CHECK(game_guardian_register(NULL, &reply) == -1);
    CHECK(game_guardian_register("", &reply) == -1);
    CHECK(game_guardian_register("0123456789ABCDEF", &reply) == -1);
    CHECK(!game_guardian_unavailable());
    CHECK(game_monitor_stop() == 0);
    printf("PASS: stub unlock/log -1 -> UNAVAILABLE; bad IDs rejected without IPC\n");

    for (int i = 0; i < 50; ++i) {
        CHECK(game_monitor_start() == 0);
        if (i % 2 == 0) CHECK(game_guardian_register("E-02", &reply) == -1);
        CHECK(game_monitor_stop() == 0);
    }
    CHECK(test_threads_settle(base) == base);
    CHECK(test_count_entries("/proc/self/fd") == base_fds);
    printf("PASS: start/stop x50: threads and fds back to baseline\n");
    return 0;
}
