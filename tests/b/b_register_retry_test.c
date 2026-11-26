/*
 * B regression test: interfaces.md §14.2 local-commit failure after Guardian acceptance.
 *
 *   - "Simulated evidence_register() == -1 after acceptance: the retry converges and the
 *     Guardian count stays 3."
 *   - "With the third commit failing once (evidence_register() == -1), no unlock is sent.
 *     The retry commits and triggers unlock once."
 *
 * The Shell's registration flow (§9.2) runs through execute_command() with a fake Guardian
 * in the hooks: it keeps an accepted-ID set like C's store (§7.3, idempotent) and approves
 * unlock only with all three IDs. evidence_register() is wrapped with the linker so a chosen
 * call returns -1 once. ncurses draws to /dev/null.
 *
 * Build and run from the repository root:
 *   gcc -std=c11 -Wall -Wextra -Isrc/shell -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
 *       tests/b/b_register_retry_test.c src/evidence/evidence.c src/filesystem/filesystem.c \
 *       src/timeline/timeline.c -lncursesw -Wl,--wrap=evidence_register \
 *       -o /tmp/b_register_retry_test
 *   /tmp/b_register_retry_test
 */
#include "../../src/shell/shell.c"

#include <locale.h>

static int failures;

#define CHECK(cond, ...)                                        \
    do {                                                        \
        if (cond) { printf("PASS  "); printf(__VA_ARGS__); }    \
        else { printf("FAIL  "); printf(__VA_ARGS__); ++failures; } \
        putchar('\n');                                          \
    } while (0)

/* ---- evidence_register() wrapper: fail chosen calls with -1 ---- */

int __real_evidence_register(const char *evidence_id);

static char fail_id[EVIDENCE_ID_MAX];  /* ID whose next commits fail */
static int fail_remaining;             /* how many more commits of fail_id fail */
static int commit_calls;

int __wrap_evidence_register(const char *evidence_id)
{
    ++commit_calls;
    if (fail_remaining > 0 && evidence_id && strcmp(evidence_id, fail_id) == 0) {
        --fail_remaining;
        return -1;
    }
    return __real_evidence_register(evidence_id);
}

static void fail_next_commits(const char *id, int times)
{
    snprintf(fail_id, sizeof(fail_id), "%s", id);
    fail_remaining = times;
}

/* ---- fake Guardian behind the hooks ---- */

static bool guardian_store[EVIDENCE_REQUIRED_COUNT];
static int submit_calls, unlock_calls;

static int guardian_count(void)
{
    int count = 0;
    for (int i = 0; i < EVIDENCE_REQUIRED_COUNT; ++i) count += guardian_store[i];
    return count;
}

static int fake_submit(void *context, const char *id, char *message, size_t size)
{
    (void)context;
    ++submit_calls;
    for (int i = 0; i < EVIDENCE_REQUIRED_COUNT; ++i) {
        if (strcmp(EVIDENCE_REQUIRED[i].id, id) == 0) {
            guardian_store[i] = true;  /* a set: resubmitting is not counted again */
            snprintf(message, size, "증거 등록 승인");
            return SHELL_HOOK_ACCEPTED;
        }
    }
    snprintf(message, size, "증거로 인정되지 않음");
    return SHELL_HOOK_REFUSED;
}

static int fake_unlock(void *context, char *message, size_t size)
{
    (void)context;
    ++unlock_calls;
    if (guardian_count() != EVIDENCE_REQUIRED_COUNT) {
        snprintf(message, size, "해제 거부");
        return SHELL_HOOK_REFUSED;
    }
    shell_set_evidence_access(1);  /* access is enabled inside the hook (§6.4) */
    snprintf(message, size, "해제 승인");
    return SHELL_HOOK_ACCEPTED;
}

static int fake_quit(void *context)
{
    (void)context;
    return 0;
}

static const ShellHooks hooks = {
    .context = NULL,
    .submit_evidence = fake_submit,
    .request_unlock = fake_unlock,
    .quit_requested = fake_quit,
};

/* ---- helpers ---- */

static History history;

static bool history_has(const char *needle)
{
    for (size_t i = 0; i < history.count; ++i)
        if (strstr(history.rows[(history.first + i) % HISTORY_CAP], needle)) return true;
    return false;
}

/* Run one Shell command line at the case root with an empty history. */
static void run(int root_fd, const char *line)
{
    char cwd[PATH_CAP] = "";
    history.first = 0;
    history.count = 0;
    history.dropped_oldest = false;
    ShellAction action = execute_command(root_fd, cwd, line, &history, &hooks);
    if (action != ACTION_CONTINUE) {
        printf("FAIL  unexpected action %d for: %s\n", (int)action, line);
        ++failures;
    }
}

static int local_count(void)
{
    return registered_count();
}

/* Fresh session: empty registries, access disabled, counters cleared. */
static bool reset(void)
{
    evidence_cleanup();
    if (evidence_init() != 0) {
        puts("FAIL  evidence_init");
        ++failures;
        return false;
    }
    shell_set_evidence_access(0);
    memset(guardian_store, 0, sizeof(guardian_store));
    submit_calls = unlock_calls = commit_calls = 0;
    fail_remaining = 0;
    return true;
}

#define E01 "register Logs/.guardian.log"
#define E02 "register Documents/audit_draft.txt"
#define E03 "register Logs/smart_doorlock.log"

static void scenario_first_commit_fails(int root_fd)
{
    puts("== §14.2: a commit fails once after acceptance; the retry converges");
    if (!reset()) return;
    fail_next_commits("E-01", 1);
    run(root_fd, E01);
    CHECK(history_has("증거 등록 승인") && history_has("증거를 기록하지 못했습니다"),
          "E-01 accepted by Guardian, local commit -1: retry message shown");
    CHECK(local_count() == 0 && guardian_count() == 1, "B has 0, Guardian has 1");

    run(root_fd, E01);
    CHECK(submit_calls == 2, "retry is not blocked by step 2 (B has no record): hook called again");
    CHECK(local_count() == 1 && history_has("(1/3)"), "retry commits E-01 (1/3)");
    CHECK(guardian_count() == 1, "Guardian count not doubled by the resubmission");

    run(root_fd, E02);
    run(root_fd, E03);
    CHECK(local_count() == 3 && guardian_count() == 3, "both stores converge at 3");
    CHECK(unlock_calls == 1 && evidence_access_enabled == 1, "unlock sent once, access enabled");
}

static void scenario_third_commit_fails(int root_fd)
{
    puts("== §14.2: the third commit fails once; no unlock until the retry commits");
    if (!reset()) return;
    run(root_fd, E01);
    run(root_fd, E02);
    CHECK(local_count() == 2 && unlock_calls == 0, "2/3 registered, no unlock yet");

    fail_next_commits("E-03", 1);
    run(root_fd, E03);
    CHECK(history_has("증거 등록 승인") && history_has("증거를 기록하지 못했습니다"),
          "E-03 accepted by Guardian, local commit -1: retry message shown");
    CHECK(unlock_calls == 0, "no unlock is sent after the failed third commit");
    CHECK(!history_has("해제를 요청하는 중"), "no unlock status line either");
    CHECK(evidence_access_enabled == 0, "Evidence stays denied");
    CHECK(local_count() == 2 && guardian_count() == 3, "B has 2, Guardian already has 3");

    run(root_fd, "ls Evidence");
    CHECK(history_has("Guardian이 접근을 차단했습니다"), "ls Evidence still denied");

    run(root_fd, E03);
    CHECK(submit_calls == 4, "retry resubmits E-03 (Guardian answers 1 again)");
    CHECK(local_count() == 3 && history_has("(3/3)"), "retry commits E-03 (3/3)");
    CHECK(unlock_calls == 1 && history_has("해제 승인"), "the retry triggers unlock exactly once");
    CHECK(evidence_access_enabled == 1, "access enabled inside the unlock hook");
    CHECK(guardian_count() == 3, "Guardian count stays 3");

    run(root_fd, E03);
    CHECK(history_has("이미 등록된 증거입니다") && submit_calls == 4 && unlock_calls == 1,
          "a further repeat stops at step 2: no hook, no second unlock");
    run(root_fd, "ls Evidence");
    CHECK(history_has("account_handover_note.txt"), "Evidence is listed after unlock");
}

static void scenario_third_commit_fails_twice(int root_fd)
{
    puts("== the third commit fails twice (retried through another path); unlock still once");
    if (!reset()) return;
    run(root_fd, E01);
    run(root_fd, E02);
    fail_next_commits("E-03", 2);
    run(root_fd, E03);
    run(root_fd, "register ./Logs/../Logs/smart_doorlock.log");
    CHECK(unlock_calls == 0 && local_count() == 2 && evidence_access_enabled == 0,
          "two failed commits: still no unlock, Evidence denied");
    run(root_fd, "register /Logs/smart_doorlock.log");
    CHECK(local_count() == 3 && unlock_calls == 1 && evidence_access_enabled == 1,
          "third attempt commits and unlocks once");
    CHECK(guardian_count() == 3 && submit_calls == 5, "Guardian count 3 after 5 submissions");
}

int main(void)
{
    setlocale(LC_ALL, "");
    /* show_status() draws through ncurses; send it to /dev/null instead of the terminal. */
    if (!getenv("TERM")) setenv("TERM", "xterm", 1);
    FILE *out = fopen("/dev/null", "w");
    FILE *in = fopen("/dev/null", "r");
    SCREEN *screen = (out && in) ? newterm(NULL, out, in) : NULL;
    if (!screen) {
        puts("FAIL  cannot start ncurses on /dev/null");
        if (out) fclose(out);
        if (in) fclose(in);
        return 1;
    }

    int root_fd = open_case_root("data/case01");
    if (root_fd < 0) {
        endwin();
        delscreen(screen);
        fclose(out);
        fclose(in);
        perror("FAIL  open_case_root data/case01 (run from the repository root)");
        return 1;
    }
    shell_case_directory = "data/case01";

    scenario_first_commit_fails(root_fd);
    scenario_third_commit_fails(root_fd);
    scenario_third_commit_fails_twice(root_fd);

    evidence_cleanup();
    shell_set_evidence_access(0);
    close(root_fd);
    endwin();
    delscreen(screen);
    fclose(out);
    fclose(in);
    printf("\n%s (%d failed)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures != 0;
}
