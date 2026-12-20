/*
 * B unit test: Shell pipelines (CMD | CMD [| CMD]).
 *
 * It includes src/shell/shell.c so it can call the static execute_command() directly,
 * without ncurses screens or Guardian. Each pipeline really runs: pipe() + fork() per stage.
 * The files are written into a fresh mkdtemp case directory (not data/case01) and removed on
 * every exit path. Build and run from the repository root:
 *   gcc -std=c11 -Wall -Wextra -Isrc/shell -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
 *       tests/b/b_shell_pipe_test.c src/evidence/evidence.c src/filesystem/filesystem.c \
 *       src/timeline/timeline.c -lncursesw -o /tmp/b_shell_pipe_test
 *   timeout 180 /tmp/b_shell_pipe_test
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

static void dump(void)
{
    for (size_t i = 0; i < history.count; ++i) printf("      | %s\n", row(i));
}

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

static bool output_is(const char *const *lines, size_t count)
{
    if (history.count != count + 1) return false;
    for (size_t i = 0; i < count; ++i)
        if (strcmp(row(i + 1), lines[i]) != 0) return false;
    return true;
}

static bool output_has(const char *needle)
{
    for (size_t i = 1; i < history.count; ++i)
        if (strstr(row(i), needle)) return true;
    return false;
}

#define EXPECT(line, ...)                                                       \
    do {                                                                        \
        static const char *const expected_[] = { __VA_ARGS__ };                 \
        run("", line);                                                          \
        bool ok_ = output_is(expected_, sizeof(expected_) / sizeof(*expected_)); \
        CHECK(ok_, "%s", line);                                                 \
        if (!ok_) dump();                                                       \
    } while (0)

#define EXPECT_EMPTY(line)                                       \
    do {                                                         \
        run("", line);                                           \
        CHECK(history.count == 1, "%s prints nothing", line);    \
        if (history.count != 1) dump();                          \
    } while (0)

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

/* 2 MB: much more than a pipe buffer (64 KiB) and than PIPE_OUTPUT_CAP (256 KiB). */
#define BIG_LINES 200000

static int make_fixture(void)
{
    char numbers[64] = "";
    for (int i = 1; i <= 15; ++i) {
        char line[8];
        snprintf(line, sizeof(line), "%d\n", i);
        strcat(numbers, line);
    }
    size_t big_size = (size_t)BIG_LINES * 11;
    char *big = malloc(big_size + 1);
    if (!big) return -1;
    size_t used = 0;
    for (int i = 0; i < BIG_LINES; ++i)
        used += (size_t)snprintf(big + used, big_size + 1 - used, "line%06d\n", i + 1);
    int result = make_dir("docs") || make_dir("logs") ||
                 TEXT("docs/alpha.txt", "Alpha line one\nbeta LINE two\nGAMMA\n\nlast line no newline") ||
                 TEXT("docs/pipes.txt", "x|y\nplain\nx y\n") ||
                 TEXT("logs/a.log", "21:01 minho login\n21:30 jaeyoon lock\n22:05 minho logout\n") ||
                 write_file("docs/numbers.txt", numbers, strlen(numbers)) ||
                 write_file("docs/big.txt", big, used)
        ? -1 : 0;
    free(big);
    return result;
}

static void check_output(void)
{
    EXPECT("cat logs/a.log | grep minho", "21:01 minho login", "22:05 minho logout");
    EXPECT("cat logs/a.log | grep -n -i MINHO", "1:21:01 minho login", "3:22:05 minho logout");
    EXPECT("grep line docs/alpha.txt | head -n 1", "Alpha line one");
    EXPECT("grep -i line docs/alpha.txt docs/numbers.txt | head -n 2",
           "docs/alpha.txt:Alpha line one", "docs/alpha.txt:beta LINE two");
    EXPECT("find | grep log", "logs/", "logs/a.log");
    EXPECT("find -name '*.txt' | grep docs/ | wc", "4 4 60");
    EXPECT("cat docs/numbers.txt | wc", "15 15 36");
    EXPECT("cat docs/alpha.txt | wc", "5 11 57");
    EXPECT("ls docs | grep -i ALPHA", "alpha.txt");
    EXPECT("ls | wc", "2 2 12");
    EXPECT("cat docs/numbers.txt | tail -n 2", "14", "15");
    EXPECT("cat docs/numbers.txt | tail", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15");
    EXPECT("cat docs/numbers.txt | head", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10");
    EXPECT("head -n 12 docs/numbers.txt | tail -n 2", "11", "12");
    EXPECT("tail -n 3 docs/numbers.txt | grep 1", "13", "14", "15");
    run("", "timeline | grep numbers");
    CHECK(history.count == 2 && strstr(row(1), "docs/numbers.txt") && strstr(row(1), "KST"),
          "timeline | grep numbers");
    if (history.count != 2) dump();
    run("docs", "cat numbers.txt | head -n 1");
    CHECK(history.count == 2 && strcmp(row(1), "1") == 0, "pipeline runs from the current directory");
    EXPECT_EMPTY("cat logs/a.log | grep nobody");
}

static void check_three_stages(void)
{
    EXPECT("cat docs/numbers.txt | grep 1 | head -n 3", "1", "10", "11");
    EXPECT("cat logs/a.log | grep minho | wc", "2 6 37");
    EXPECT("find | grep docs | tail -n 2", "docs/numbers.txt", "docs/pipes.txt");
    EXPECT("head -n 14 docs/numbers.txt | tail -n 5 | grep -n 1", "1:10", "2:11", "3:12",
           "4:13", "5:14");
}

static void check_quotes(void)
{
    EXPECT("grep 'x|y' docs/pipes.txt", "x|y");
    EXPECT("grep \"x|y\" docs/pipes.txt", "x|y");
    EXPECT("grep x\\|y docs/pipes.txt", "x|y");
    EXPECT("cat docs/pipes.txt | grep 'x|y'", "x|y");
    EXPECT("cat docs/pipes.txt | grep '|' | wc", "1 1 4");
    EXPECT("cat docs/pipes.txt | grep \"x y\"", "x y");
}

static void check_rejected(void)
{
    static const char *const LINES[] = {
        "cat docs/numbers.txt | cat",
        "cat docs/numbers.txt | cat docs/alpha.txt",
        "cat docs/numbers.txt | grep 1 docs/alpha.txt",
        "cat docs/numbers.txt | head docs/alpha.txt",
        "cat docs/numbers.txt | head -n 0",
        "cat docs/numbers.txt | tail -n 1001",
        "cat docs/numbers.txt | tail -5",
        "cat docs/numbers.txt | wc docs/alpha.txt",
        "cat docs/numbers.txt | grep",
        "cat docs/numbers.txt | grep -x 1",
        "cat docs/numbers.txt | ls",
        "cat docs/numbers.txt | find",
        "wc docs/numbers.txt | grep 1",
        "stat docs/numbers.txt | grep 1",
        "register docs/numbers.txt | wc",
        "pwd | wc",
        "cat docs/numbers.txt |",
        "| wc",
        "cat docs/numbers.txt || wc",
        "cat docs/numbers.txt | | wc",
        "cat docs/numbers.txt | grep 1 | head | wc",
    };
    int rejected = 0;
    for (size_t i = 0; i < sizeof(LINES) / sizeof(LINES[0]); ++i) {
        run("", LINES[i]);
        bool ok = history.count == 2 && strncmp(row(1), "usage: CMD |", 12) == 0;
        if (ok) ++rejected;
        else { printf("FAIL  not rejected: %s\n", LINES[i]); dump(); }
    }
    CHECK(rejected == (int)(sizeof(LINES) / sizeof(LINES[0])),
          "%d/%zu invalid pipelines rejected with one usage line", rejected,
          sizeof(LINES) / sizeof(LINES[0]));
    run("", "cat 'docs/numbers.txt | wc");
    CHECK(history.count == 2 && strcmp(row(1), "parse: unclosed quote") == 0,
          "an unclosed quote is a parse error, not a pipeline");
}

static void check_errors(void)
{
    /* An error line is shown and not passed on as input. */
    EXPECT("cat nofile | wc", "cat: nofile: No such file or directory", "0 0 0");
    EXPECT("cat docs | grep target", "cat: target is not a regular file");
    EXPECT("grep -n line docs/alpha.txt nofile | head -n 1",
           "grep: nofile: No such file or directory", "docs/alpha.txt:1:Alpha line one");
    EXPECT("head -n 2 docs/numbers.txt docs | wc",
           "usage: head [-n N] FILE  (N: 1-1000)", "0 0 0");
}

static long now_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void check_big_input(void)
{
    /* head ends after one line; cat then gets EPIPE (SIGPIPE ignored) and stops. */
    long start = now_ms();
    EXPECT("cat docs/big.txt | head -n 1", "line000001");
    /* grep reads everything cat sends, so cat reaches the cap and says so. */
    EXPECT("cat docs/big.txt | grep line000002 | head -n 1",
           "pipe: output limited to 262144 bytes per command", "line000002");
    CHECK(now_ms() - start < 5000, "early-ending head does not stall the pipeline (%ld ms)",
          now_ms() - start);

    /* One stage writes at most PIPE_OUTPUT_CAP bytes; the rest is dropped with a notice. */
    run("", "cat docs/big.txt | wc");
    unsigned long long lines = 0, words = 0, bytes = 0;
    bool counted = false;
    for (size_t i = 1; i < history.count; ++i)
        if (sscanf(row(i), "%llu %llu %llu", &lines, &words, &bytes) == 3) counted = true;
    CHECK(counted && bytes <= PIPE_OUTPUT_CAP && bytes > PIPE_OUTPUT_CAP - 64 && lines == bytes / 11 &&
              output_has("pipe: output limited to 262144 bytes per command"),
          "cat of a 2 MB file stops at the 256 KiB pipe cap with a notice (%llu bytes)", bytes);
    run("", "cat docs/big.txt | tail -n 1");
    CHECK(history.count >= 2 && strcmp(row(history.count - 1), "line023831") == 0,
          "tail -n 1 after the cap shows the last line that got through");
    if (history.count < 2) dump();
}

static int count_fds(void)
{
    int count = 0;
    for (int fd = 0; fd < 1024; ++fd)
        if (fcntl(fd, F_GETFD) != -1) ++count;
    return count;
}

static void check_no_leaks(void)
{
    static const char *const LINES[] = {
        "cat logs/a.log | grep minho | wc", "cat docs/big.txt | head -n 1", "find | grep log",
        "cat nofile | wc", "cat docs/numbers.txt | tail -n 2", "cat docs/numbers.txt | cat",
        "cat Evidence/x | wc",
    };
    int before = count_fds();
    for (int round = 0; round < 30; ++round)
        for (size_t i = 0; i < sizeof(LINES) / sizeof(LINES[0]); ++i) run("", LINES[i]);
    int after = count_fds();
    CHECK(before == after, "no fd leaked after 210 pipelines (%d -> %d open fds)", before, after);
    errno = 0;
    pid_t left = waitpid(-1, NULL, WNOHANG);
    CHECK(left == -1 && errno == ECHILD, "no child process left (no zombie, none running)");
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
    int n = snprintf(tmpdir, sizeof(tmpdir), "%s/b_pipe_XXXXXX", base);
    if (n < 0 || (size_t)n >= sizeof(tmpdir) || !mkdtemp(tmpdir)) {
        perror("FAIL  mkdtemp");
        return 1;
    }
    case_dir = tmpdir;
    shell_case_directory = tmpdir;
    if (make_fixture() != 0) {
        perror("FAIL  cannot write the test files");
        ++failures;
    } else {
        check_output();
        check_three_stages();
        check_quotes();
        check_rejected();
        check_errors();
        check_big_input();
        check_no_leaks();
    }
    if (nftw(tmpdir, remove_entry, 16, FTW_DEPTH | FTW_PHYS) != 0) {
        printf("FAIL  cannot remove %s\n", tmpdir);
        ++failures;
    }
    printf("\n%s (%d failed)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures != 0;
}
