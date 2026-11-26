/*
 * A4 Game Monitor Thread tests against the scriptable Guardian double
 * (guardian_fake.c): reply slot, ID matching, log collection, event queue
 * overflow, 11.2 classification, timeout, and protocol violations.
 */
#define _POSIX_C_SOURCE 200809L
#include "game.h"
#include "guardian_fake.h"
#include "ipc.h"
#include "monitor_test_util.h"

static int reply_value = 1;
static const char *reply_id_override = NULL;
static int reply_type_override = 0;
static int log_entries = 0;
static int log_end_override = 0;      /* nonzero: send log_end_value instead of the real count */
static int log_end_value = 0;
static int send_delay_ms = 0;         /* nonzero: stall inside the send and answer nothing */
static int base_threads;

/* Answers each send like Guardian would (7.3, 7.4), with the overrides above. */
static void answer(int message_type, const char *evidence_id)
{
    if (send_delay_ms > 0) {
        test_sleep_ms(send_delay_ms);
        return;
    }
    switch (message_type) {
    case MSG_REGISTER_EVIDENCE:
        fake_push_event(reply_type_override ? reply_type_override : GUARDIAN_EVENT_REGISTER_RESULT,
                        reply_value, reply_id_override ? reply_id_override : evidence_id,
                        reply_value ? "증거 등록" : "증거로 인정되지 않음");
        break;
    case MSG_UNLOCK_REQUEST:
        fake_push_event(GUARDIAN_EVENT_UNLOCK_RESULT, reply_value, "", "해제");
        break;
    case MSG_LOG_REQUEST:
        for (int i = 0; i < log_entries; ++i) {
            char line[64];
            snprintf(line, sizeof line, "[2026-11-24 10:00:%02d] 시작 %d", i % 60, i);
            fake_push_event(GUARDIAN_EVENT_LOG_ENTRY, 0, "", line);
        }
        fake_push_event(GUARDIAN_EVENT_LOG_END, log_end_override ? log_end_value : log_entries, "", "");
        break;
    }
}

static void fresh(void)
{
    fake_reset();
    fake_set_send_hook(answer);
    reply_value = 1;
    reply_id_override = NULL;
    reply_type_override = 0;
    log_entries = 0;
    log_end_override = 0;
    log_end_value = 0;
    send_delay_ms = 0;
    CHECK(game_monitor_start() == 0);
}

static void finish(void)
{
    CHECK(game_monitor_stop() == 0);
    CHECK(test_threads_settle(base_threads) == base_threads);
}

/* Wait until the fake has handed out all pushed events and the thread handled them. */
static void settle(void)
{
    test_sleep_ms(2 * GAME_MONITOR_POLL_SLICE_MS);
}

static void expect_unavailable_after(const char *what, int ok)
{
    CHECK(ok);
    CHECK(game_guardian_unavailable());
    /*
     * 10.4: after UNAVAILABLE the thread makes no more guardian_*() calls.
     * A poll already in progress when main set it (timeout) may finish its slice first.
     */
    test_sleep_ms(GAME_MONITOR_POLL_SLICE_MS + 50);
    int polls = fake_poll_count(), sends = fake_send_count();
    GuardianEvent reply;
    CHECK(game_guardian_unlock(&reply) == -1);
    test_sleep_ms(GAME_MONITOR_POLL_SLICE_MS + 50);
    CHECK(fake_poll_count() == polls && fake_send_count() == sends);
    finish();
    printf("PASS: %s -> UNAVAILABLE, no further guardian calls\n", what);
}

int main(void)
{
    GuardianEvent reply, event;
    char lines[GUARDIAN_LOG_QUERY_MAX][GUARDIAN_MESSAGE_MAX];
    size_t count;
    test_snapshot_threads();
    base_threads = test_baseline_count;

    /* Replies reach the reply slot and are not queued. */
    fresh();
    CHECK(game_guardian_register("E-01", &reply) == 0);
    CHECK(reply.type == GUARDIAN_EVENT_REGISTER_RESULT && reply.value == 1);
    CHECK(strcmp(reply.evidence_id, "E-01") == 0);
    reply_value = 0;
    CHECK(game_guardian_register(EVIDENCE_ID_NONE, &reply) == 0);
    CHECK(reply.value == 0 && strcmp(reply.message, "증거로 인정되지 않음") == 0);
    reply_value = 1;
    CHECK(game_guardian_unlock(&reply) == 0 && reply.type == GUARDIAN_EVENT_UNLOCK_RESULT && reply.value == 1);
    log_entries = 3;
    CHECK(game_guardian_log(lines, &count, &reply) == 0);
    CHECK(count == 3 && reply.type == GUARDIAN_EVENT_LOG_END && reply.value == 3);
    CHECK(strstr(lines[0], "시작 0") != NULL && strstr(lines[2], "시작 2") != NULL);
    log_entries = GUARDIAN_LOG_QUERY_MAX;
    CHECK(game_guardian_log(lines, &count, &reply) == 0 && count == GUARDIAN_LOG_QUERY_MAX);
    CHECK(game_guardian_pop_event(&event) == 0);
    CHECK(!game_guardian_unavailable() && fake_send_count() == 5);
    finish();
    printf("PASS: register accepted/refused, unlock, log 3 and 64 entries via the reply slot\n");

    /* 10.5 queue: FILE_CHANGED overflow drops the oldest; non-fatal ERROR keeps READY. */
    fresh();
    for (int i = 0; i < GAME_EVENT_QUEUE_CAP + 8; ++i) {
        char name[32];
        snprintf(name, sizeof name, "f-%02d.txt", i);
        fake_push_event(GUARDIAN_EVENT_FILE_CHANGED, GUARDIAN_FILE_CREATED, "", name);
    }
    settle();
    CHECK(game_guardian_take_dropped() == 8);
    CHECK(game_guardian_take_dropped() == 0);
    CHECK(game_guardian_pop_event(&event) == 1 && strcmp(event.message, "f-08.txt") == 0);
    int remaining = 1;
    while (game_guardian_pop_event(&event) == 1) ++remaining;
    CHECK(remaining == GAME_EVENT_QUEUE_CAP && strcmp(event.message, "f-39.txt") == 0);
    fake_push_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_MONITOR, "", "감시 오류");
    fake_push_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_LOG, "", "로그 오류");
    settle();
    CHECK(!game_guardian_unavailable());
    CHECK(game_guardian_pop_event(&event) == 1 && event.value == GUARDIAN_ERR_MONITOR);
    CHECK(game_guardian_pop_event(&event) == 1 && event.value == GUARDIAN_ERR_LOG);
    CHECK(game_guardian_register("E-02", &reply) == 0);  /* still READY */
    finish();
    printf("PASS: queue cap %d, oldest dropped (8), MONITOR/LOG errors non-fatal\n", GAME_EVENT_QUEUE_CAP);

    /* A-20: pop by type takes the oldest of that type and keeps the rest in order. */
    fresh();
    fake_push_event(GUARDIAN_EVENT_FILE_CHANGED, GUARDIAN_FILE_CREATED, "", "a.txt");
    fake_push_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_MONITOR, "", "감시 오류");
    fake_push_event(GUARDIAN_EVENT_FILE_CHANGED, GUARDIAN_FILE_DELETED, "", "b.txt");
    fake_push_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_LOG, "", "로그 오류");
    settle();
    CHECK(game_guardian_pop_event_type(GUARDIAN_EVENT_ERROR, NULL) == 0);
    CHECK(game_guardian_pop_event_type(GUARDIAN_EVENT_ERROR, &event) == 1 && event.value == GUARDIAN_ERR_MONITOR);
    CHECK(game_guardian_pop_event_type(GUARDIAN_EVENT_ERROR, &event) == 1 && event.value == GUARDIAN_ERR_LOG);
    CHECK(game_guardian_pop_event_type(GUARDIAN_EVENT_ERROR, &event) == 0);
    CHECK(game_guardian_pop_event_type(GUARDIAN_EVENT_FILE_CHANGED, &event) == 1 && strcmp(event.message, "a.txt") == 0);
    CHECK(game_guardian_pop_event(&event) == 1 && strcmp(event.message, "b.txt") == 0);
    CHECK(game_guardian_pop_event_type(GUARDIAN_EVENT_FILE_CHANGED, &event) == 0);
    finish();
    printf("PASS: pop by type: ERROR first, FILE_CHANGED order kept\n");

    /* A fatal ERROR into a full queue: kept, one non-fatal dropped, UNAVAILABLE. */
    fresh();
    for (int i = 0; i < GAME_EVENT_QUEUE_CAP; ++i) {
        fake_push_event(GUARDIAN_EVENT_FILE_CHANGED, GUARDIAN_FILE_MODIFIED, "", "x");
    }
    fake_push_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_IPC, "", "IPC 오류");
    settle();
    CHECK(game_guardian_take_dropped() == 1);
    int fatal_seen = 0, total = 0;
    while (game_guardian_pop_event(&event) == 1) {
        ++total;
        if (event.type == GUARDIAN_EVENT_ERROR && event.value == GUARDIAN_ERR_IPC) fatal_seen = 1;
    }
    CHECK(total == GAME_EVENT_QUEUE_CAP && fatal_seen);
    expect_unavailable_after("ERROR(IPC) into a full queue (fatal kept, 1 dropped)", 1);

    fresh();
    fake_push_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_INVALID_MESSAGE, "", "bad");
    settle();
    expect_unavailable_after("ERROR(INVALID_MESSAGE)", game_guardian_pop_event(&event) == 1);

    fresh();
    reply_id_override = "E-03";
    expect_unavailable_after("REGISTER_RESULT ID mismatch", game_guardian_register("E-01", &reply) == -1);

    fresh();
    reply_type_override = GUARDIAN_EVENT_UNLOCK_RESULT;
    expect_unavailable_after("wrong reply type", game_guardian_register("E-01", &reply) == -1);

    fresh();
    fake_push_event(GUARDIAN_EVENT_UNLOCK_RESULT, 1, "", "");
    settle();
    expect_unavailable_after("reply with no outstanding request", 1);

    fresh();
    fake_push_event(99, 0, "", "");
    settle();
    expect_unavailable_after("unknown event type", 1);

    fresh();
    log_entries = GUARDIAN_LOG_QUERY_MAX + 1;
    expect_unavailable_after("more than 64 LOG_ENTRY", game_guardian_log(lines, &count, &reply) == -1);

    fresh();
    log_entries = 2;
    log_end_override = 1;
    log_end_value = 3;
    expect_unavailable_after("2 LOG_ENTRY then LOG_END(3)", game_guardian_log(lines, &count, &reply) == -1);

    fresh();
    log_entries = 0;
    log_end_override = 1;
    log_end_value = -1;
    expect_unavailable_after("LOG_END(-1)", game_guardian_log(lines, &count, &reply) == -1);

    fresh();
    log_entries = 0;
    log_end_override = 1;
    log_end_value = GUARDIAN_LOG_QUERY_MAX + 1;
    expect_unavailable_after("LOG_END(65) with 0 entries", game_guardian_log(lines, &count, &reply) == -1);

    fresh();
    fake_push_event(GUARDIAN_EVENT_ERROR, 99, "", "unknown");
    settle();
    expect_unavailable_after("ERROR(99) unknown code treated as fatal",
                             game_guardian_pop_event(&event) == 1 && event.value == 99);

    /*
     * 10.4 race: the send stalls past the reply timeout, so main sets UNAVAILABLE
     * while the monitor thread is still inside the send. When the send returns 0
     * the thread must not start another poll.
     */
    fresh();
    send_delay_ms = GAME_GUARDIAN_REPLY_TIMEOUT_MS + 300;
    CHECK(game_guardian_unlock(&reply) == -1 && game_guardian_unavailable());
    int polls_at_timeout = fake_poll_count();
    test_sleep_ms(300 + 2 * GAME_MONITOR_POLL_SLICE_MS);  /* the send has returned by now */
    CHECK(fake_poll_count() == polls_at_timeout);
    CHECK(fake_send_count() == 1);
    finish();
    printf("PASS: send outlasting the reply timeout -> no poll after the send returns\n");

    fresh();
    fake_set_send_result(-1);
    expect_unavailable_after("send returns -1", game_guardian_unlock(&reply) == -1);

    fresh();
    fake_set_poll_result_fail(1);
    settle();
    expect_unavailable_after("poll returns -1", 1);

    /* Reply timeout: nobody answers. */
    fresh();
    fake_set_send_hook(NULL);
    long long start = test_now_ms();
    int timed_out = game_guardian_register("E-01", &reply) == -1;
    long long elapsed = test_now_ms() - start;
    CHECK(elapsed >= GAME_GUARDIAN_REPLY_TIMEOUT_MS && elapsed < GAME_GUARDIAN_REPLY_TIMEOUT_MS + 200);
    printf("      timeout after %lld ms\n", elapsed);
    expect_unavailable_after("reply timeout", timed_out);

    CHECK(test_count_entries("/proc/self/task") == base_threads);
    printf("PASS: all fake-Guardian cases\n");
    return 0;
}
