/*
 * B unit tests (no ncurses, no Guardian): evidence registry, case file times, timeline.
 *
 * Build and run from the repository root:
 *   gcc -std=c11 -Wall -Wextra -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
 *       tests/b/b_unit_test.c src/evidence/evidence.c src/filesystem/filesystem.c \
 *       src/timeline/timeline.c -o /tmp/b_unit_test
 *   TZ=UTC /tmp/b_unit_test
 *
 * It copies data/case01 into a fresh mkdtemp directory, so the real data is not touched,
 * and removes that directory on every exit path.
 */
#define _XOPEN_SOURCE 700

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "evidence.h"
#include "filesystem.h"
#include "timeline.h"

static int failures;

#define CHECK(cond, name)                                       \
    do {                                                        \
        if (cond) printf("PASS  %s\n", name);                  \
        else { printf("FAIL  %s\n", name); ++failures; }        \
    } while (0)

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw)
{
    (void)st; (void)flag; (void)ftw;
    if (remove(path) != 0) {
        perror(path);
        return -1;
    }
    return 0;
}

/* Remove the temporary tree; returns 0 on success, -1 if anything was left behind. */
static int remove_tree(const char *dir)
{
    return nftw(dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS) == 0 ? 0 : -1;
}

static int run_tests(const char *copy);

int main(void)
{
    const char *base = getenv("TMPDIR");
    if (!base || !*base) base = "/tmp";
    char tmpdir[512];
    int n = snprintf(tmpdir, sizeof(tmpdir), "%s/b_unit_XXXXXX", base);
    if (n < 0 || (size_t)n >= sizeof(tmpdir) || !mkdtemp(tmpdir)) {
        perror("FAIL  mkdtemp");
        return 1;
    }

    char copy[600], command[1400];
    snprintf(copy, sizeof(copy), "%s/case01", tmpdir);
    snprintf(command, sizeof(command), "cp -a data/case01 '%s'", copy);
    int result;
    if (strchr(tmpdir, '\'') || system(command) != 0) {
        puts("FAIL  cannot copy data/case01 (run from the repository root)");
        result = 1;
    } else {
        result = run_tests(copy);
    }

    if (remove_tree(tmpdir) != 0) {
        printf("FAIL  cannot remove %s\n", tmpdir);
        result = 1;
    }
    return result;
}

static int run_tests(const char *copy)
{

    /* Evidence registry (B-21~B-26) */
    CHECK(evidence_register("E-01") == -1, "register before init fails");
    CHECK(evidence_init() == 0, "evidence_init");
    CHECK(evidence_is_complete() == 0, "0 registered: not complete");
    CHECK(evidence_register("E-01") == 1, "E-01 newly registered");
    CHECK(evidence_register("E-01") == 0, "E-01 duplicate is not counted");
    CHECK(evidence_register(EVIDENCE_ID_NONE) == -1, "NONE is never stored");
    CHECK(evidence_register("E-99") == -1, "unknown ID rejected");
    CHECK(evidence_is_registered("E-02") == 0, "E-02 not yet registered");
    CHECK(evidence_register("E-02") == 1 && evidence_is_complete() == 0, "2 registered: not complete");
    CHECK(evidence_register("E-03") == 1 && evidence_is_complete() == 1, "3 registered: complete");
    CHECK(evidence_is_registered(NULL) == -1, "NULL ID is an error");
    evidence_cleanup();
    CHECK(evidence_init() == 0 && evidence_is_complete() == 0, "re-init clears the registry");
    evidence_cleanup();

    /* Case file times (B-18): KST regardless of TZ */
    CHECK(filesystem_prepare_case(copy) == 0, "filesystem_prepare_case");
    struct stat st;
    char record[700];
    snprintf(record, sizeof(record), "%s/Documents/hangyeol_access_record.txt", copy);
    CHECK(stat(record, &st) == 0 &&
          st.st_mtime == 1794574200, "access record mtime = 2026-11-13 21:50 KST (1794574200)");
    CHECK(filesystem_prepare_case("/nonexistent") == -1, "missing case directory fails");

    /* Timeline (B-28, B-30): order, hidden files, Evidence rule */
    TimelineEntry entries[64];
    int locked = timeline_build(copy, 0, entries, 64);
    int sorted = 1, hidden = 0, evidence = 0;
    for (int i = 0; i < locked; ++i) {
        if (i && entries[i - 1].modified > entries[i].modified) sorted = 0;
        if (entries[i].path[0] == '.' || strstr(entries[i].path, "/.")) hidden = 1;
        if (strncmp(entries[i].path, "Evidence", 8) == 0) evidence = 1;
    }
    CHECK(locked > 0 && sorted, "timeline sorted by mtime");
    CHECK(!hidden, "timeline skips hidden files");
    CHECK(!evidence, "timeline hides Evidence while locked");
    int unlocked = timeline_build(copy, 1, entries, 64);
    CHECK(unlocked == locked + 1, "timeline shows Evidence when unlocked");
    char text[40];
    timeline_format_kst(1794574200, text, sizeof(text));
    CHECK(strcmp(text, "2026-11-13 21:50:00 KST") == 0, "timeline_format_kst");

    printf("\n%s (%d failed)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures != 0;
}
