#define _POSIX_C_SOURCE 200809L
#include "guardian.h"
#include "ipc.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

/* NDEBUG 설정과 관계없이 테스트 조건을 평가한다. */
#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); \
            exit(EXIT_FAILURE); \
        } \
    } while (0)

static volatile sig_atomic_t interrupted;

static void on_alarm(int signal_number)
{
    (void)signal_number;
    interrupted = 1;
}

static double now_ms(void)
{
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}

static void check_interruption(int timeout_ms)
{
    struct sigaction action = {0}, previous;
    struct itimerval timer = {0};
    GuardianEvent event = {0};
    action.sa_handler = on_alarm;
    CHECK(sigemptyset(&action.sa_mask) == 0);
    CHECK(sigaction(SIGALRM, &action, &previous) == 0);
    timer.it_value.tv_usec = 30000;
    interrupted = 0;
    CHECK(setitimer(ITIMER_REAL, &timer, NULL) == 0);
    CHECK(guardian_poll_event(timeout_ms, &event) == 0);
    CHECK(interrupted);
    CHECK(event.type == 0);
    timer.it_value.tv_usec = 0;
    CHECK(setitimer(ITIMER_REAL, &timer, NULL) == 0);
    CHECK(sigaction(SIGALRM, &previous, NULL) == 0);
}

int main(void)
{
    GuardianEvent event, original;
    guardian_stop();
    for (int i = 0; i < 100; ++i) {
        CHECK(guardian_start("data/case01/Evidence") == 0);
        CHECK(guardian_submit_evidence("E-01") == -1);
        CHECK(guardian_submit_evidence(EVIDENCE_ID_NONE) == -1);
        CHECK(guardian_request_unlock() == -1);
        CHECK(guardian_request_log() == -1);
        guardian_stop();
        guardian_stop();
    }
    memset(&event, 0x5a, sizeof event);
    memcpy(&original, &event, sizeof event);
    CHECK(guardian_poll_event(0, &event) == 0);
    CHECK(memcmp(&event, &original, sizeof event) == 0);
    double start = now_ms();
    CHECK(guardian_poll_event(80, &event) == 0);
    double elapsed = now_ms() - start;
    CHECK(elapsed >= 79.0);
    CHECK(memcmp(&event, &original, sizeof event) == 0);
    CHECK(guardian_poll_event(0, NULL) == -1);
    check_interruption(1000);
    check_interruption(-1);
    printf("PASS: all six APIs, lifecycle x100, no events, waits (80ms: %.2fms), NULL, EINTR\n", elapsed);
    return 0;
}
