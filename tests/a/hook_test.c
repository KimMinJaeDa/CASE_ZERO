/*
 * A7 (A-19) hook test: the game's submit_evidence / request_unlock hooks
 * against the scriptable Guardian double (guardian_fake.c), interfaces.md
 * 6.6, 10.3, 10.4, 10.6, 10.8, 11.2. The hooks are taken from
 * game_run_shell() through the Shell double shell_hooks_capture.c.
 */
#define _POSIX_C_SOURCE 200809L
#include "game.h"
#include "evidence.h"
#include "guardian_fake.h"
#include "ipc.h"
#include "monitor_test_util.h"

extern const ShellHooks *capture_hooks;
extern int capture_access;
extern int capture_access_calls;

static const char RESTART[] = "Guardian과 연결이 끊겼습니다.\n게임을 다시 시작해 주세요.";

/* How the double answers the next request. */
static int reply_type = 0;            /* 0: the type the request expects */
static int reply_value = 1;
static const char *reply_id = NULL;   /* NULL: echo the submitted ID */
static const char *reply_message = NULL;
static int silent = 0;                /* nonzero: send succeeds, no reply ever comes */

static void answer(int message_type, const char *evidence_id)
{
    if (silent) return;
    if (message_type == MSG_REGISTER_EVIDENCE) {
        fake_push_event(reply_type ? reply_type : GUARDIAN_EVENT_REGISTER_RESULT, reply_value,
                        reply_id ? reply_id : evidence_id,
                        reply_message ? reply_message
                                      : (reply_value ? "증거 등록 승인" : "증거로 인정되지 않음"));
    } else if (message_type == MSG_UNLOCK_REQUEST) {
        fake_push_event(reply_type ? reply_type : GUARDIAN_EVENT_UNLOCK_RESULT, reply_value, "",
                        reply_message ? reply_message
                                      : (reply_value ? "해제 승인" : "필수 증거가 부족합니다"));
    }
}

static void fresh(void)
{
    fake_reset();
    fake_set_send_hook(answer);
    reply_type = 0;
    reply_value = 1;
    reply_id = NULL;
    reply_message = NULL;
    silent = 0;
    CHECK(game_monitor_start() == 0);
}

static void finish(void)
{
    CHECK(game_monitor_stop() == 0);
}

static char message[SHELL_HOOK_MESSAGE_MAX];

static int submit(const char *id)
{
    memset(message, 'x', sizeof message);
    message[0] = '\0';
    return capture_hooks->submit_evidence(capture_hooks->context, id, message, sizeof message);
}

static int unlock(void)
{
    memset(message, 'x', sizeof message);
    message[0] = '\0';
    return capture_hooks->request_unlock(capture_hooks->context, message, sizeof message);
}

#define CHECK_MESSAGE(text) do { \
    if (strcmp(message, (text)) != 0) { \
        fprintf(stderr, "%s:%d: message \"%s\", expected \"%s\"\n", __FILE__, __LINE__, message, (text)); \
        exit(1); \
    } \
} while (0)

/* A fatal case: FAILED, restart message, UNAVAILABLE, access turned off inside the hook (10.8). */
static void expect_fatal(int result, int access_calls_before)
{
    CHECK(result == SHELL_HOOK_FAILED);
    CHECK_MESSAGE(RESTART);
    CHECK(game_guardian_unavailable());
    CHECK(capture_access == 0);
    CHECK(capture_access_calls > access_calls_before);

    /* 10.4: later hooks fail at once without IPC. */
    int sends = fake_send_count();
    CHECK(submit("E-01") == SHELL_HOOK_FAILED);
    CHECK_MESSAGE(RESTART);
    CHECK(fake_send_count() == sends);
    if (!game_guardian_authorized()) {
        CHECK(unlock() == SHELL_HOOK_FAILED);
        CHECK_MESSAGE(RESTART);
        CHECK(fake_send_count() == sends);
    }
    printf("     (later hooks FAILED without IPC)\n");
}

int main(void)
{
    CHECK(game_run_shell(GAME_CASE_DIRECTORY) == SHELL_EXIT_NORMAL);
    CHECK(capture_hooks != NULL && capture_hooks->submit_evidence && capture_hooks->request_unlock &&
          capture_hooks->quit_requested);
    CHECK(capture_hooks->quit_requested(capture_hooks->context) == 0);
    CHECK(evidence_init() == 0);

    /* Thread not running: FAILED with the restart message, no crash. */
    fake_reset();
    CHECK(submit("E-01") == SHELL_HOOK_FAILED);
    CHECK_MESSAGE(RESTART);
    CHECK(unlock() == SHELL_HOOK_FAILED);
    CHECK(fake_send_count() == 0);
    printf("ok   hooks without the monitor thread fail with the restart message\n");

    fresh();
    CHECK(submit("E-01") == SHELL_HOOK_ACCEPTED);
    CHECK_MESSAGE("증거 등록 승인");
    CHECK(fake_send_count() == 1);
    CHECK(!game_guardian_unavailable() && capture_access == 0);
    printf("ok   REGISTER_RESULT(1, same id) -> ACCEPTED with Guardian's message, access unchanged\n");

    reply_value = 0;
    CHECK(submit(EVIDENCE_ID_NONE) == SHELL_HOOK_REFUSED);
    CHECK_MESSAGE("증거로 인정되지 않음");
    CHECK(!game_guardian_unavailable());
    printf("ok   NONE -> REGISTER_RESULT(0) -> REFUSED, one line \"증거로 인정되지 않음\", non-fatal\n");

    CHECK(submit("E-02") == SHELL_HOOK_REFUSED);
    CHECK_MESSAGE("증거로 인정되지 않음");
    CHECK(!game_guardian_unavailable());
    printf("ok   required ID refused -> REFUSED, non-fatal\n");

    reply_value = 1;
    reply_message = "증거등록승인";
    char small[8];
    memset(small, 'x', sizeof small);
    small[0] = '\0';
    CHECK(capture_hooks->submit_evidence(NULL, "E-03", small, sizeof small) == SHELL_HOOK_ACCEPTED);
    CHECK(strcmp(small, "증거") == 0); /* 7 bytes allowed, cut back to a character boundary */
    printf("ok   message truncated at a UTF-8 boundary\n");
    reply_message = NULL;

    int calls = capture_access_calls;
    reply_value = 1;
    expect_fatal(submit(EVIDENCE_ID_NONE), calls);
    printf("ok   REGISTER_RESULT(1) for NONE -> FAILED, UNAVAILABLE\n");
    finish();

    fresh();
    calls = capture_access_calls;
    reply_id = "E-02";
    expect_fatal(submit("E-01"), calls);
    printf("ok   REGISTER_RESULT with another ID -> FAILED, UNAVAILABLE\n");
    finish();

    fresh();
    calls = capture_access_calls;
    reply_value = 2;
    expect_fatal(submit("E-01"), calls);
    printf("ok   REGISTER_RESULT value outside 0/1 -> FAILED, UNAVAILABLE\n");
    finish();

    fresh();
    calls = capture_access_calls;
    fake_set_send_result(-1);
    expect_fatal(submit("E-01"), calls);
    printf("ok   guardian_submit_evidence() -1 -> FAILED, UNAVAILABLE\n");
    finish();

    fresh();
    calls = capture_access_calls;
    silent = 1;
    long long started = test_now_ms();
    int result = submit("E-01");
    long long waited = test_now_ms() - started;
    CHECK(waited >= GAME_GUARDIAN_REPLY_TIMEOUT_MS - 50 && waited < GAME_GUARDIAN_REPLY_TIMEOUT_MS + 1000);
    expect_fatal(result, calls);
    printf("ok   no reply -> FAILED after %lld ms, UNAVAILABLE\n", waited);
    finish();

    fresh();
    calls = capture_access_calls;
    silent = 1;
    result = unlock();
    expect_fatal(result, calls);
    printf("ok   unlock with no reply -> FAILED, UNAVAILABLE\n");
    finish();

    /* Unlock with B's registry incomplete (E-01 only). */
    CHECK(evidence_register("E-01") == 1);
    fresh();
    reply_value = 0;
    CHECK(unlock() == SHELL_HOOK_REFUSED);
    CHECK_MESSAGE("필수 증거가 부족합니다");
    CHECK(!game_guardian_unavailable() && !game_guardian_authorized() && capture_access == 0);
    printf("ok   UNLOCK_RESULT(0) while incomplete -> REFUSED, not authorized (defensive)\n");

    calls = capture_access_calls;
    reply_type = GUARDIAN_EVENT_REGISTER_RESULT;
    expect_fatal(unlock(), calls);
    printf("ok   unexpected reply type for unlock -> FAILED, UNAVAILABLE\n");
    finish();

    fresh();
    calls = capture_access_calls;
    fake_set_send_result(-1);
    expect_fatal(unlock(), calls);
    printf("ok   guardian_request_unlock() -1 -> FAILED, UNAVAILABLE\n");
    finish();

    /* B's registry complete. */
    CHECK(evidence_register("E-02") == 1);
    CHECK(evidence_register("E-03") == 1);
    CHECK(evidence_is_complete() == 1);

    fresh();
    calls = capture_access_calls;
    reply_value = 0;
    expect_fatal(unlock(), calls);
    CHECK(!game_guardian_authorized());
    printf("ok   UNLOCK_RESULT(0) while complete -> FAILED, UNAVAILABLE (stores disagree)\n");
    finish();

    fresh();
    calls = capture_access_calls;
    reply_value = 3;
    expect_fatal(unlock(), calls);
    printf("ok   UNLOCK_RESULT value outside 0/1 -> FAILED, UNAVAILABLE\n");
    finish();

    fresh();
    CHECK(!game_guardian_authorized() && capture_access == 0);
    CHECK(unlock() == SHELL_HOOK_ACCEPTED);
    CHECK_MESSAGE("해제 승인");
    CHECK(game_guardian_authorized() && capture_access == 1);
    CHECK(fake_send_count() == 1);
    printf("ok   UNLOCK_RESULT(1) -> authorized, shell_set_evidence_access(1) inside the hook, ACCEPTED\n");

    CHECK(unlock() == SHELL_HOOK_ACCEPTED);
    CHECK_MESSAGE("Evidence 해제가 이미 승인되었습니다.");
    CHECK(fake_send_count() == 1 && capture_access == 1);
    printf("ok   already authorized -> ACCEPTED without IPC\n");

    /* Leaving and re-entering the Shell keeps access (6.2 rule 2, 11.1 rule 4). */
    CHECK(game_run_shell(GAME_CASE_DIRECTORY) == SHELL_EXIT_NORMAL);
    CHECK(game_run_shell(GAME_CASE_DIRECTORY) == SHELL_EXIT_NORMAL);
    CHECK(capture_access == 1 && game_guardian_authorized());
    printf("ok   access kept across Shell re-entry\n");

    /* Guardian lost after the approval: the next hook turns access off (10.8). */
    fake_set_poll_result_fail(1);
    for (int i = 0; i < 50 && !game_guardian_unavailable(); ++i) test_sleep_ms(10);
    CHECK(game_guardian_unavailable());
    CHECK(capture_access == 1); /* the thread never touches the Shell */
    int sends = fake_send_count();
    /* 10.6 step 1 comes before step 2: already approved -> ACCEPTED, no IPC. */
    CHECK(unlock() == SHELL_HOOK_ACCEPTED);
    CHECK_MESSAGE("Evidence 해제가 이미 승인되었습니다.");
    CHECK(capture_access == 0); /* 10.8: still turned off inside the hook */
    CHECK(fake_send_count() == sends);
    CHECK(game_guardian_authorized()); /* approval history stays; access does not */
    CHECK(unlock() == SHELL_HOOK_ACCEPTED); /* calling again gives the same answer */
    CHECK_MESSAGE("Evidence 해제가 이미 승인되었습니다.");
    CHECK(capture_access == 0 && fake_send_count() == sends);
    printf("ok   UNAVAILABLE after approval -> request_unlock ACCEPTED again, revokes access, no IPC\n");

    CHECK(shell_set_evidence_access(1) == 0); /* reopen to see submit_evidence revoke too */
    CHECK(submit("E-01") == SHELL_HOOK_FAILED);
    CHECK_MESSAGE(RESTART);
    CHECK(capture_access == 0);
    CHECK(fake_send_count() == sends);
    printf("ok   Guardian lost after approval -> submit_evidence FAILED, revokes access\n");
    finish();

    evidence_cleanup();
    printf("\nPASS\n");
    return 0;
}
