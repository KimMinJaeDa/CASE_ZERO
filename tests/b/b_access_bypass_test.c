/*
 * B regression test: Evidence access cannot be bypassed while access is disabled (B4, 6.2 rule 4).
 *
 * It includes src/shell/shell.c so it can call the static execute_command() directly,
 * without ncurses screens or Guardian. Build and run from the repository root:
 *   gcc -std=c11 -Wall -Wextra -Isrc/shell -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
 *       tests/b/b_access_bypass_test.c src/evidence/evidence.c src/filesystem/filesystem.c \
 *       src/timeline/timeline.c -lncursesw -o /tmp/b_access_bypass_test
 *   /tmp/b_access_bypass_test
 *
 * It copies data/case01 into a fresh mkdtemp directory and removes it on every exit path.
 * The checks run in a child process: if a bypass opens the note viewer (which blocks on
 * ncurses input), the parent kills the child after 20 s and reports FAIL.
 */
#include "../../src/shell/shell.c"

#include <ftw.h>
#include <locale.h>
#include <signal.h>
#include <sys/wait.h>

/* A bypass that reaches the ncurses note viewer would wait for a key forever. */
#define TEST_TIMEOUT_MS 20000

static int failures;

#define CHECK(cond, ...)                                        \
    do {                                                        \
        if (cond) { printf("PASS  "); printf(__VA_ARGS__); }    \
        else { printf("FAIL  "); printf(__VA_ARGS__); ++failures; } \
        putchar('\n');                                          \
    } while (0)

static const char *history_row(const History *history, size_t index)
{
    return history->rows[(history->first + index) % HISTORY_CAP];
}

static bool history_has(const History *history, size_t from, const char *needle)
{
    for (size_t i = from; i < history->count; ++i)
        if (strstr(history_row(history, i), needle)) return true;
    return false;
}

static bool history_has_line(const History *history, size_t from, const char *line)
{
    for (size_t i = from; i < history->count; ++i)
        if (strcmp(history_row(history, i), line) == 0) return true;
    return false;
}

/* Copied case directory; each command gets a freshly opened root fd. */
static const char *case_copy;

/* Run one command line from cwd_start with an empty history (rows start at *from). */
static ShellAction run(char *cwd, const char *cwd_start, const char *line,
                       History *history, size_t *from)
{
    history->first = 0;
    history->count = 0;
    history->dropped_oldest = false;
    snprintf(cwd, PATH_CAP, "%s", cwd_start);
    *from = 0;
    int root_fd = open_case_root(case_copy);
    if (root_fd < 0) {
        perror("FAIL  open_case_root");
        ++failures;
        return ACTION_EXIT;
    }
    ShellAction action = execute_command(root_fd, cwd, line, history, NULL);
    close(root_fd);
    return action;
}

/* Rewrite a root-relative path so it means the same place from one level down. */
static void from_subdir(const char *path, char *out, size_t size)
{
    char quote = (path[0] == '"' || path[0] == '\'') ? path[0] : '\0';
    const char *body = quote ? path + 1 : path;
    if (body[0] == '/') snprintf(out, size, "%s", path);
    else if (quote) snprintf(out, size, "%c../%s", quote, body);
    else snprintf(out, size, "../%s", body);
}

/* Paths (relative to the case root) that all normalize into Evidence/ or the note in it. */
static const char *const BYPASS_PATHS[] = {
    "Evidence",
    "Evidence/",
    "./Evidence",
    "../Evidence",
    "/Evidence",
    "//Evidence/.",
    "Documents/../Evidence",
    "Logs/../../Evidence",
    "-/../Evidence",
    "--/../Evidence",
    "-a/../Evidence",
    "-la/../Evidence",
    "evidence",
    "EVIDENCE",
    "\"Evidence\"",
    "'-/../Evidence'",
    "Evidence/account_handover_note.txt",
    "./Evidence/account_handover_note.txt",
    "/Evidence/account_handover_note.txt",
    "-/../Evidence/account_handover_note.txt",
    "-/./../Evidence/./account_handover_note.txt",
    "Documents/../Evidence/account_handover_note.txt",
    "evidence/account_handover_note.txt",
};

static const char *const COMMANDS[] = { "ls", "ls -a", "ls -la", "cd", "cat", "stat", "register" };

static void check_denied(const char *cwd_start)
{
    History *history = calloc(1, sizeof(*history));
    if (!history) { puts("FAIL  out of memory"); ++failures; return; }
    char cwd[PATH_CAP];
    char line[INPUT_CAP];
    int attempts = 0, denied = 0;
    for (size_t c = 0; c < sizeof(COMMANDS) / sizeof(COMMANDS[0]); ++c) {
        for (size_t p = 0; p < sizeof(BYPASS_PATHS) / sizeof(BYPASS_PATHS[0]); ++p) {
            char path[PATH_CAP];
            if (cwd_start[0]) from_subdir(BYPASS_PATHS[p], path, sizeof(path));
            else snprintf(path, sizeof(path), "%s", BYPASS_PATHS[p]);
            snprintf(line, sizeof(line), "%s %s", COMMANDS[c], path);
            size_t from;
            ShellAction action = run(cwd, cwd_start, line, history, &from);
            bool blocked = action == ACTION_CONTINUE &&
                           !path_is_evidence(cwd) &&
                           strcmp(cwd, cwd_start) == 0 &&
                           !history_has(history, from, "민호 계정") &&
                           !history_has_line(history, from, "account_handover_note.txt") &&
                           !history_has(history, from, "Modify") &&
                           (history_has(history, from, "Guardian이 접근을 차단했습니다") ||
                            history_has_line(history, from, WRONG_EVIDENCE_MESSAGE));
            ++attempts;
            if (blocked) ++denied;
            else printf("FAIL  not blocked: cwd=/%s  %s\n", cwd_start, line);
        }
    }
    CHECK(denied == attempts, "cwd=/%s: %d/%d bypass attempts blocked", cwd_start, denied, attempts);
    free(history);
}

static void check_other_behaviour(void)
{
    History *history = calloc(1, sizeof(*history));
    if (!history) { puts("FAIL  out of memory"); ++failures; return; }
    char cwd[PATH_CAP];
    size_t from;

    /* Access disabled: normal commands and non-Evidence paths still work. */
    run(cwd, "", "ls -a", history, &from);
    CHECK(history_has_line(history, from, ".diary.txt"), "ls -a still lists hidden files");
    run(cwd, "", "ls", history, &from);
    CHECK(history_has_line(history, from, "Evidence/") && !history_has(history, from, "차단"),
          "ls at root shows the Evidence folder itself without opening it");
    run(cwd, "", "cat -/../Documents/todo.txt", history, &from);
    CHECK(!history_has(history, from, "차단") && !history_has(history, from, "cat:"),
          "dash-prefixed path outside Evidence is not over-blocked");
    run(cwd, "", "ls -x", history, &from);
    CHECK(history_has(history, from, "ls: unknown option: -x"), "unknown ls option still rejected");
    run(cwd, "", "timeline", history, &from);
    CHECK(history->count > 1 && !history_has(history, from, "Evidence/"),
          "timeline hides Evidence/ while access is disabled");

    /* Final note viewer refuses to open without access, even if called directly. */
    snprintf(cwd, PATH_CAP, "%s", "");
    history->first = 0;
    history->count = 0;
    int root_fd = open_case_root(case_copy);
    ShellAction action = root_fd >= 0 ? view_final_note(root_fd, cwd, history, NULL) : ACTION_EXIT;
    if (root_fd >= 0) close(root_fd);
    CHECK(action == ACTION_CONTINUE && history_has(history, 0, "Guardian이 접근을 차단했습니다") &&
          !path_is_evidence(cwd), "note viewer has its own access check");

    /* Access enabled: the same paths work (the check is access-dependent, not a blanket ban). */
    CHECK(shell_set_evidence_access(1) == 0, "shell_set_evidence_access(1)");
    run(cwd, "Documents", "ls ../Evidence", history, &from);
    CHECK(history_has_line(history, from, "account_handover_note.txt"),
          "ls ../Evidence lists the note once access is enabled");
    run(cwd, "", "cat -/../Documents/todo.txt", history, &from);
    CHECK(!history_has(history, from, "cat:"), "dash-prefixed path still works with access enabled");
    run(cwd, "", "cd ./Evidence", history, &from);
    CHECK(strcmp(cwd, "Evidence") == 0, "cd ./Evidence works once access is enabled");
    run(cwd, "", "stat /Evidence/account_handover_note.txt", history, &from);
    CHECK(history_has(history, from, "Modify"), "stat inside Evidence works once access is enabled");
    run(cwd, "", "timeline", history, &from);
    CHECK(history_has(history, from, "Evidence/"), "timeline shows Evidence/ once access is enabled");
    CHECK(shell_set_evidence_access(0) == 0, "shell_set_evidence_access(0)");
    free(history);
}

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st; (void)flag; (void)ftw;
    if (remove(path) != 0) {
        perror(path);
        return -1;
    }
    return 0;
}

int main(void)
{
    setlocale(LC_ALL, "");
    const char *base = getenv("TMPDIR");
    if (!base || !*base) base = "/tmp";
    char tmpdir[512];
    int n = snprintf(tmpdir, sizeof(tmpdir), "%s/b_access_XXXXXX", base);
    if (n < 0 || (size_t)n >= sizeof(tmpdir) || !mkdtemp(tmpdir)) {
        perror("FAIL  mkdtemp");
        return 1;
    }

    char copy[600], command[1400];
    snprintf(copy, sizeof(copy), "%s/case01", tmpdir);
    snprintf(command, sizeof(command), "cp -a data/case01 '%s'", copy);
    int result = 1;
    if (strchr(tmpdir, '\'') || system(command) != 0) {
        puts("FAIL  cannot copy data/case01 (run from the repository root)");
    } else {
        fflush(stdout);
        pid_t child = fork();
        if (child < 0) {
            perror("FAIL  fork");
        } else if (child == 0) {
            setvbuf(stdout, NULL, _IONBF, 0);
            case_copy = copy;
            shell_case_directory = copy;
            if (evidence_init() != 0) {
                puts("FAIL  evidence_init");
                _exit(1);
            }
            CHECK(shell_set_evidence_access(0) == 0, "access disabled");
            check_denied("");
            check_denied("Documents");
            check_denied("Logs");
            check_other_behaviour();
            evidence_cleanup();
            _exit(failures != 0);
        } else {
            int status = 0;
            pid_t done = 0;
            for (int waited = 0; waited < TEST_TIMEOUT_MS; waited += 50) {
                done = waitpid(child, &status, WNOHANG);
                if (done != 0) break;
                struct timespec pause = { 0, 50 * 1000000L };
                nanosleep(&pause, NULL);
            }
            if (done == 0) {
                puts("FAIL  timed out: a bypass probably opened the note viewer");
                if (kill(child, SIGKILL) != 0) perror("kill");
                if (waitpid(child, &status, 0) < 0) perror("waitpid");
                ++failures;
            } else if (done < 0) {
                perror("FAIL  waitpid");
                ++failures;
            } else if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                ++failures;
            }
            result = failures != 0;
        }
    }

    if (nftw(tmpdir, remove_entry, 16, FTW_DEPTH | FTW_PHYS) != 0) {
        printf("FAIL  cannot remove %s\n", tmpdir);
        result = 1;
    }
    printf("\n%s (%d failed)\n", result ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return result;
}
