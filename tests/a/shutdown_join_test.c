/*
 * guide.md A5: game_shutdown() must not call guardian_stop() while the Game
 * Monitor Thread may still be running (interfaces.md 12.2 steps 2-3, 7.7).
 * pthread_join() and pthread_sigmask() failures are injected with --wrap.
 * game_init() is not called: it needs a terminal and the case data. Each case
 * sets guardian_started and starts the thread the way game_init() steps 3 and 7 do.
 */
#define _POSIX_C_SOURCE 200809L
#include "game.h"
#include "monitor_test_util.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>

static int join_failures;       /* number of pthread_join() calls that still fail */
static int mask_fail_at;        /* 1-based pthread_sigmask() call that fails; 0 = none */
static int mask_calls, joins, joined, stops;
static int base;                /* thread count without the monitor thread */
static int stop_joined;         /* successful joins before the last guardian_stop() */

int __real_pthread_join(pthread_t thread, void **result);
int __wrap_pthread_join(pthread_t thread, void **result);
int __real_pthread_sigmask(int how, const sigset_t *set, sigset_t *old);
int __wrap_pthread_sigmask(int how, const sigset_t *set, sigset_t *old);
void __real_guardian_stop(void);
void __wrap_guardian_stop(void);

int __wrap_pthread_join(pthread_t thread, void **result)
{
    ++joins;
    if (join_failures > 0) {
        --join_failures;
        return EDEADLK;
    }
    int rc = __real_pthread_join(thread, result);
    if (rc == 0) ++joined;
    return rc;
}

int __wrap_pthread_sigmask(int how, const sigset_t *set, sigset_t *old)
{
    if (++mask_calls == mask_fail_at) return EINVAL;
    return __real_pthread_sigmask(how, set, old);
}

void __wrap_guardian_stop(void)
{
    ++stops;
    stop_joined = joined;
    __real_guardian_stop();
}

static void reset_counts(void)
{
    join_failures = mask_fail_at = mask_calls = joins = joined = stops = stop_joined = 0;
}

/* expected_joins counts every pthread_join() call so far; 0 means no thread was created. */
static void check_shutdown(GameContext *ctx, int expected_joins, int expected_stops)
{
    game_shutdown(ctx);
    CHECK(joins == expected_joins);
    CHECK(stops == expected_stops);
    CHECK(ctx->guardian_started == (expected_stops == 0));
    if (expected_stops > 0) {
        CHECK(stop_joined == (expected_joins > 0)); /* joined before guardian_stop() */
        CHECK(test_threads_settle(base) == base);
    }
}

int main(void)
{
    test_snapshot_threads();
    base = test_baseline_count;

    /* Nothing started: no join, no guardian_stop(). */
    reset_counts();
    GameContext ctx = {0};
    game_shutdown(&ctx);
    CHECK(joins == 0 && stops == 0);

    /* Guardian started, thread never started (game_init() failed at step 4 or 5). */
    reset_counts();
    ctx = (GameContext){ .guardian_started = true };
    check_shutdown(&ctx, 0, 1);
    printf("PASS: without a monitor thread guardian_stop() runs once, and only if Guardian started\n");

    /* Normal shutdown: join, then guardian_stop(); repeats do nothing. */
    reset_counts();
    ctx = (GameContext){ .guardian_started = true };
    CHECK(game_monitor_start() == 0);
    check_shutdown(&ctx, 1, 1);
    check_shutdown(&ctx, 1, 1);
    printf("PASS: join before guardian_stop(); repeated shutdown does nothing\n");

    /* Join fails twice: guardian_stop() waits for the retry that succeeds. */
    reset_counts();
    ctx = (GameContext){ .guardian_started = true };
    CHECK(game_monitor_start() == 0);
    join_failures = 2;
    check_shutdown(&ctx, 1, 0);
    check_shutdown(&ctx, 2, 0);
    check_shutdown(&ctx, 3, 1);
    check_shutdown(&ctx, 3, 1);
    printf("PASS: join failure keeps Guardian running; a later shutdown retries and stops it once\n");

    /* Start fails restoring the signal mask, and joins its thread itself. */
    sigset_t saved;
    CHECK(__real_pthread_sigmask(SIG_SETMASK, NULL, &saved) == 0);
    reset_counts();
    ctx = (GameContext){ .guardian_started = true };
    mask_fail_at = 2;
    CHECK(game_monitor_start() == -1);
    CHECK(__real_pthread_sigmask(SIG_SETMASK, &saved, NULL) == 0);
    check_shutdown(&ctx, 1, 1);
    printf("PASS: failed start that joined its thread -> guardian_stop() runs\n");

    /* Start fails restoring the signal mask, and its own join fails too. */
    reset_counts();
    ctx = (GameContext){ .guardian_started = true };
    mask_fail_at = 2;
    join_failures = 2;
    CHECK(game_monitor_start() == -1);
    CHECK(__real_pthread_sigmask(SIG_SETMASK, &saved, NULL) == 0);
    check_shutdown(&ctx, 2, 0);
    check_shutdown(&ctx, 3, 1);
    printf("PASS: failed start whose join failed -> guardian_stop() only after the retry\n");

    /* The module is usable again afterwards. */
    reset_counts();
    ctx = (GameContext){ .guardian_started = true };
    CHECK(game_monitor_start() == 0);
    check_shutdown(&ctx, 1, 1);

    printf("PASS: all shutdown cases\n");
    return 0;
}
