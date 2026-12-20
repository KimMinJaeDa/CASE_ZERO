/*
 * B unit test: normal output of the Shell search commands grep, find, head, tail, and wc.
 *
 * It includes src/shell/shell.c so it can call the static execute_command() directly,
 * without ncurses screens or Guardian. The files are written into a fresh mkdtemp case
 * directory (not data/case01), so every expected line and number is known exactly, and the
 * directory is removed on every exit path. Build and run from the repository root:
 *   gcc -std=c11 -Wall -Wextra -Isrc/shell -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
 *       tests/b/b_shell_search_test.c src/evidence/evidence.c src/filesystem/filesystem.c \
 *       src/timeline/timeline.c -lncursesw -o /tmp/b_shell_search_test
 *   /tmp/b_shell_search_test
 */
#include "../../src/shell/shell.c"

#include <ftw.h>
#include <locale.h>

static int failures;

#define CHECK(cond, ...)                                        \
    do {                                                        \
        if (cond) { printf("PASS  "); printf(__VA_ARGS__); }    \
        else { printf("FAIL  "); printf(__VA_ARGS__); ++failures; } \
        putchar('\n');                                          \
    } while (0)

static const char *case_dir;
static History history;

static const char *row(size_t index)
{
    return history.rows[(history.first + index) % HISTORY_CAP];
}

/* Run one command line from cwd_start; history then holds the prompt row and the output. */
static void run(const char *cwd_start, const char *line)
{
    history.first = 0;
    history.count = 0;
    history.dropped_oldest = false;
    char cwd[PATH_CAP];
    snprintf(cwd, sizeof(cwd), "%s", cwd_start);
    int root_fd = open_case_root(case_dir);
    if (root_fd < 0) {
        perror("FAIL  open_case_root");
        ++failures;
        return;
    }
    execute_command(root_fd, cwd, line, &history, NULL);
    close(root_fd);
}

/* The output rows (after the prompt row) are exactly the given lines, in order. */
static bool output_is(const char *const *lines, size_t count)
{
    if (history.count != count + 1) return false;
    for (size_t i = 0; i < count; ++i)
        if (strcmp(row(i + 1), lines[i]) != 0) return false;
    return true;
}

#define EXPECT(line, ...)                                                       \
    do {                                                                        \
        static const char *const expected_[] = { __VA_ARGS__ };                 \
        run("", line);                                                          \
        bool ok_ = output_is(expected_, sizeof(expected_) / sizeof(*expected_)); \
        CHECK(ok_, "%s", line);                                                 \
        if (!ok_) dump();                                                       \
    } while (0)

/* The command printed nothing after its prompt row. */
#define EXPECT_EMPTY(line)                                       \
    do {                                                         \
        run("", line);                                           \
        CHECK(history.count == 1, "%s prints nothing", line);    \
        if (history.count != 1) dump();                          \
    } while (0)

static void dump(void)
{
    for (size_t i = 0; i < history.count; ++i) printf("      | %s\n", row(i));
}

static int write_file(const char *name, const char *text, size_t length)
{
    char path[700];
    snprintf(path, sizeof(path), "%s/%s", case_dir, name);
    FILE *file = fopen(path, "wb");
    if (!file) return -1;
    size_t written = fwrite(text, 1, length, file);
    return fclose(file) == 0 && written == length ? 0 : -1;
}

static int make_dir(const char *name)
{
    char path[700];
    snprintf(path, sizeof(path), "%s/%s", case_dir, name);
    return mkdir(path, 0755);
}

#define TEXT(name, literal) write_file(name, literal, sizeof(literal) - 1)

static int make_fixture(void)
{
    char numbers[64] = "";
    for (int i = 1; i <= 15; ++i) {
        char line[8];
        snprintf(line, sizeof(line), "%d\n", i);
        strcat(numbers, line);
    }
    /* A 5000-byte line with the word "needle" near its end (longer than FILE_LINE_CAP). */
    static char long_line[5100];
    memset(long_line, 'a', 5000);
    memcpy(long_line + 4990, "needle", 6);
    long_line[5000] = '\n';
    return make_dir("docs") || make_dir("docs/sub") || make_dir("logs") ||
           TEXT("docs/alpha.txt", "Alpha line one\nbeta LINE two\nGAMMA\n\nlast line no newline") ||
           TEXT("docs/beta.txt", "line in beta\nnothing here\n") ||
           TEXT("docs/sub/deep.log", "deep\tlog\r\nsecond\x01line\n") ||
           TEXT("logs/a.log", "민호 로그인\n윤서 로그아웃\n") ||
           TEXT("logs/.hidden.log", "hidden\n") ||
           TEXT("README", "  two  words \n") ||
           write_file("docs/numbers.txt", numbers, strlen(numbers)) ||
           write_file("docs/long.txt", long_line, 5001)
        ? -1 : 0;
}

static void check_grep(void)
{
    EXPECT("grep line docs/alpha.txt", "Alpha line one", "last line no newline");
    EXPECT("grep -n line docs/alpha.txt", "1:Alpha line one", "5:last line no newline");
    EXPECT("grep -i line docs/alpha.txt", "Alpha line one", "beta LINE two", "last line no newline");
    EXPECT("grep -i -n gamma docs/alpha.txt", "3:GAMMA");
    EXPECT("grep -n -i gamma docs/alpha.txt", "3:GAMMA");
    EXPECT("grep line docs/alpha.txt docs/beta.txt",
           "docs/alpha.txt:Alpha line one", "docs/alpha.txt:last line no newline",
           "docs/beta.txt:line in beta");
    EXPECT("grep -n -i LINE docs/alpha.txt docs/beta.txt",
           "docs/alpha.txt:1:Alpha line one", "docs/alpha.txt:2:beta LINE two",
           "docs/alpha.txt:5:last line no newline", "docs/beta.txt:1:line in beta");
    run("docs", "grep beta alpha.txt beta.txt");
    CHECK(history.count == 3 && strcmp(row(1), "alpha.txt:beta LINE two") == 0 &&
          strcmp(row(2), "beta.txt:line in beta") == 0,
          "grep with relative paths labels lines with the names as typed");
    EXPECT("grep 민호 logs/a.log", "민호 로그인");
    EXPECT("grep -n 'two  words' README", "1:  two  words ");
    EXPECT("grep -n 'log' docs/sub/deep.log", "1:deep log");
    EXPECT("grep -n second?line docs/sub/deep.log", "2:second?line");
    EXPECT_EMPTY("grep 'line.*' docs/alpha.txt");
    EXPECT_EMPTY("grep -i LINE. docs/alpha.txt");
    EXPECT_EMPTY("grep nomatch docs/alpha.txt");
    run("", "grep -n needle docs/long.txt");
    CHECK(history.count > 2 && strncmp(row(1), "1:aaaa", 6) == 0 &&
          strstr(row(history.count - 1), "needle"),
          "grep finds a pattern near the end of a 5000-byte line");
    EXPECT("grep line docs/alpha.txt nofile docs/beta.txt",
           "docs/alpha.txt:Alpha line one", "docs/alpha.txt:last line no newline",
           "grep: nofile: No such file or directory", "docs/beta.txt:line in beta");
    EXPECT("grep line docs", "grep: target is not a regular file");
    EXPECT("grep", "usage: grep [-i] [-n] PATTERN FILE...");
    EXPECT("grep line", "usage: grep [-i] [-n] PATTERN FILE...");
    EXPECT("grep -i -n", "usage: grep [-i] [-n] PATTERN FILE...");
    EXPECT("grep -in line docs/alpha.txt", "usage: grep [-i] [-n] PATTERN FILE...");
    EXPECT("grep -x line docs/alpha.txt", "usage: grep [-i] [-n] PATTERN FILE...");
}

static void check_find(void)
{
    EXPECT("find", "docs/", "docs/alpha.txt", "docs/beta.txt", "docs/long.txt",
           "docs/numbers.txt", "docs/sub/", "docs/sub/deep.log", "logs/", "logs/.hidden.log",
           "logs/a.log", "README");
    EXPECT("find -name '*.log'", "docs/sub/deep.log", "logs/.hidden.log", "logs/a.log");
    EXPECT("find docs -name '*.txt'", "docs/alpha.txt", "docs/beta.txt", "docs/long.txt",
           "docs/numbers.txt");
    EXPECT("find . -name sub", "docs/sub/");
    EXPECT("find logs", "logs/.hidden.log", "logs/a.log");
    EXPECT("find docs -name '[ab]*'", "docs/alpha.txt", "docs/beta.txt");
    EXPECT("find -name '*.TXT'", "(no match)");
    run("docs", "find");
    CHECK(history.count == 7 && strcmp(row(1), "docs/alpha.txt") == 0 &&
          strcmp(row(6), "docs/sub/deep.log") == 0,
          "find with no DIR starts here and prints paths from the case root");
    run("docs/sub", "find .. -name '*.log'");
    CHECK(history.count == 2 && strcmp(row(1), "docs/sub/deep.log") == 0,
          "find .. from a subdirectory prints paths from the case root");
    EXPECT("find nodir", "find: nodir: No such file or directory");
    EXPECT("find README", "find: README: Not a directory");
    EXPECT("find -name", "usage: find [DIR] [-name PATTERN]");
    EXPECT("find docs -name", "usage: find [DIR] [-name PATTERN]");
    EXPECT("find docs logs", "usage: find [DIR] [-name PATTERN]");
    EXPECT("find -type f", "usage: find [DIR] [-name PATTERN]");
    EXPECT("find docs -name a b", "usage: find [DIR] [-name PATTERN]");
}

static void check_head_tail(void)
{
    EXPECT("head docs/numbers.txt", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10");
    EXPECT("head -n 3 docs/numbers.txt", "1", "2", "3");
    EXPECT("head -n 1000 docs/beta.txt", "line in beta", "nothing here");
    EXPECT("tail docs/numbers.txt", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15");
    EXPECT("tail -n 2 docs/numbers.txt", "14", "15");
    EXPECT("tail -n 1 docs/alpha.txt", "last line no newline");
    EXPECT("tail -n 3 docs/alpha.txt", "GAMMA", "", "last line no newline");
    EXPECT("head -n 2 docs/sub/deep.log", "deep log", "second?line");
    run("", "tail -n 1 docs/long.txt");
    CHECK(history.count > 2 && strstr(row(history.count - 1), "needle") &&
          strncmp(row(1), "aaaa", 4) == 0,
          "tail -n 1 shows a 5000-byte line split into rows");
    EXPECT("head docs", "head: target is not a regular file");
    EXPECT("tail nofile", "tail: nofile: No such file or directory");
    EXPECT("head", "usage: head [-n N] FILE  (N: 1-1000)");
    EXPECT("head -n 0 docs/numbers.txt", "usage: head [-n N] FILE  (N: 1-1000)");
    EXPECT("head -n 1001 docs/numbers.txt", "usage: head [-n N] FILE  (N: 1-1000)");
    EXPECT("tail -n -1 docs/numbers.txt", "usage: tail [-n N] FILE  (N: 1-1000)");
    EXPECT("tail -n 5x docs/numbers.txt", "usage: tail [-n N] FILE  (N: 1-1000)");
    EXPECT("tail -5 docs/numbers.txt", "usage: tail [-n N] FILE  (N: 1-1000)");
    EXPECT("head docs/numbers.txt -n 3", "usage: head [-n N] FILE  (N: 1-1000)");
}

static void check_wc(void)
{
    EXPECT("wc docs/alpha.txt", "4 11 56 docs/alpha.txt");
    EXPECT("wc docs/numbers.txt", "15 15 36 docs/numbers.txt");
    EXPECT("wc README", "1 2 14 README");
    EXPECT("wc logs/a.log", "2 4 37 logs/a.log");
    EXPECT("wc docs/long.txt", "1 1 5001 docs/long.txt");
    EXPECT("wc docs", "wc: target is not a regular file");
    EXPECT("wc", "usage: wc FILE");
    EXPECT("wc docs/alpha.txt docs/beta.txt", "usage: wc FILE");
}

static void check_cat_unchanged(void)
{
    EXPECT("cat docs/alpha.txt", "Alpha line one", "beta LINE two", "GAMMA", "",
           "last line no newline");
    EXPECT("cat docs/sub/deep.log", "deep log", "second?line");
}

/* Every command closes what it opens, on success and on error paths. */
static void check_no_fd_leak(void)
{
    static const char *const LINES[] = {
        "grep -n line docs/alpha.txt nofile docs", "find", "find nodir", "find -name '*.log'",
        "head docs/numbers.txt", "tail -n 3 docs/long.txt", "tail docs", "wc docs/alpha.txt",
        "wc nofile", "cat docs/alpha.txt",
    };
    int before = dup(0);
    if (before >= 0) close(before);
    for (int round = 0; round < 50; ++round)
        for (size_t i = 0; i < sizeof(LINES) / sizeof(LINES[0]); ++i) run("", LINES[i]);
    int after = dup(0);
    if (after >= 0) close(after);
    CHECK(before >= 0 && before == after, "no fd leaked after 500 commands (next fd %d -> %d)",
          before, after);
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
    setlocale(LC_ALL, "C.UTF-8");
    const char *base = getenv("TMPDIR");
    if (!base || !*base) base = "/tmp";
    char tmpdir[512];
    int n = snprintf(tmpdir, sizeof(tmpdir), "%s/b_search_XXXXXX", base);
    if (n < 0 || (size_t)n >= sizeof(tmpdir) || !mkdtemp(tmpdir)) {
        perror("FAIL  mkdtemp");
        return 1;
    }
    case_dir = tmpdir;
    if (make_fixture() != 0) {
        perror("FAIL  cannot write the test files");
        ++failures;
    } else {
        check_grep();
        check_find();
        check_head_tail();
        check_wc();
        check_cat_unchanged();
        check_no_fd_leak();
    }
    if (nftw(tmpdir, remove_entry, 16, FTW_DEPTH | FTW_PHYS) != 0) {
        printf("FAIL  cannot remove %s\n", tmpdir);
        ++failures;
    }
    printf("\n%s (%d failed)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures != 0;
}
