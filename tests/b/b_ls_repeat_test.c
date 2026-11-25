/*
 * B regression test: listing the case root again must not come back empty.
 *
 * The Shell keeps one root fd for the whole session. Root listings used to start from
 * dup(root_fd), which shares the directory read offset, so the second `ls` at the root
 * printed "(empty)". This test runs root listings many times on one root fd and checks
 * that every listing is the same and that no fd is leaked.
 *
 * It includes src/shell/shell.c so it can call the static execute_command() directly,
 * without ncurses screens. It only reads data/case01. Build and run from the repository root:
 *   gcc -std=c11 -Wall -Wextra -Isrc/shell -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
 *       tests/b/b_ls_repeat_test.c src/evidence/evidence.c src/filesystem/filesystem.c \
 *       src/timeline/timeline.c -lncursesw -o /tmp/b_ls_repeat_test
 *   /tmp/b_ls_repeat_test
 */
#include "../../src/shell/shell.c"

#include <locale.h>

#define REPEAT 100

static int failures;

#define CHECK(cond, ...)                                        \
    do {                                                        \
        if (cond) { printf("PASS  "); printf(__VA_ARGS__); }    \
        else { printf("FAIL  "); printf(__VA_ARGS__); ++failures; } \
        putchar('\n');                                          \
    } while (0)

/* Count open fds of this process; -1 on error. */
static int count_fds(void)
{
    DIR *dir = opendir("/proc/self/fd");
    if (!dir) return -1;
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
        if (entry->d_name[0] != '.') ++count;
    if (closedir(dir) != 0) return -1;
    return count - 1; /* the fd opendir itself used */
}

/* Run one command from cwd_start; join its output rows (without the prompt) into out. */
static void run(int root_fd, const char *cwd_start, const char *line, History *history,
                char *out, size_t size)
{
    char cwd[PATH_CAP];
    snprintf(cwd, sizeof(cwd), "%s", cwd_start);
    history->first = 0;
    history->count = 0;
    history->dropped_oldest = false;
    execute_command(root_fd, cwd, line, history, NULL);
    out[0] = '\0';
    for (size_t i = 1; i < history->count; ++i) {
        size_t used = strlen(out);
        snprintf(out + used, size - used, "%s\n", history->rows[(history->first + i) % HISTORY_CAP]);
    }
}

int main(void)
{
    setlocale(LC_ALL, "");
    History *history = calloc(1, sizeof(*history));
    if (!history) {
        puts("FAIL  out of memory");
        return 1;
    }
    int root_fd = open_case_root("data/case01");
    if (root_fd < 0) {
        perror("FAIL  open_case_root data/case01 (run from the repository root)");
        free(history);
        return 1;
    }

    char first[8192], again[8192], hidden_first[8192];
    run(root_fd, "", "ls", history, first, sizeof(first));
    run(root_fd, "", "ls -a", history, hidden_first, sizeof(hidden_first));
    CHECK(strstr(first, "Documents/\n") && strstr(first, "Evidence/\n") &&
          !strstr(first, "(empty)"), "first root ls lists the case folders");
    CHECK(strstr(hidden_first, ".diary.txt\n") != NULL, "first root ls -a lists hidden files");

    int fds_before = count_fds();
    int same = 0, same_hidden = 0, same_other_forms = 0;
    for (int i = 0; i < REPEAT; ++i) {
        run(root_fd, "", "ls", history, again, sizeof(again));
        if (strcmp(again, first) == 0) ++same;
        run(root_fd, "", "ls -a", history, again, sizeof(again));
        if (strcmp(again, hidden_first) == 0) ++same_hidden;
        /* Other ways of naming the root: "/", ".", and ".." from a subfolder. */
        char a[8192], b[8192], c[8192];
        run(root_fd, "", "ls /", history, a, sizeof(a));
        run(root_fd, "", "ls .", history, b, sizeof(b));
        run(root_fd, "Documents", "ls ..", history, c, sizeof(c));
        if (!strcmp(a, first) && !strcmp(b, first) && !strcmp(c, first)) ++same_other_forms;
    }
    int fds_after = count_fds();

    CHECK(same == REPEAT, "root ls repeated %d times: %d identical", REPEAT, same);
    CHECK(same_hidden == REPEAT, "root ls -a repeated %d times: %d identical", REPEAT, same_hidden);
    CHECK(same_other_forms == REPEAT, "ls /, ls ., ls .. (from Documents): %d/%d identical",
          same_other_forms, REPEAT);
    CHECK(fds_before >= 0 && fds_before == fds_after, "no fd leaked (%d before, %d after)",
          fds_before, fds_after);

    char sub_first[8192], sub_again[8192];
    run(root_fd, "", "ls Documents", history, sub_first, sizeof(sub_first));
    run(root_fd, "", "ls Documents", history, sub_again, sizeof(sub_again));
    CHECK(!strstr(sub_first, "(empty)") && strcmp(sub_first, sub_again) == 0,
          "subfolder ls repeated is unchanged");

    if (close(root_fd) != 0) {
        perror("FAIL  close root_fd");
        ++failures;
    }
    free(history);
    printf("\n%s (%d failed)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures != 0;
}
