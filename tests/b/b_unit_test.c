/*
 * B unit tests (no ncurses, no Guardian): evidence registry, case file times, timeline.
 *
 * Build and run from the repository root:
 *   gcc -std=c11 -Wall -Wextra -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
 *       tests/b/b_unit_test.c src/evidence/evidence.c src/filesystem/filesystem.c \
 *       src/timeline/timeline.c -o /tmp/b_unit_test
 *   TZ=UTC /tmp/b_unit_test
 *
 * It copies data/case01 to a temporary directory first, so the real data is not touched.
 */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "evidence.h"
#include "filesystem.h"
#include "timeline.h"

static int failures;

#define CHECK(cond, name)                                       \
    do {                                                        \
        if (cond) printf("PASS  %s\n", name);                  \
        else { printf("FAIL  %s\n", name); ++failures; }        \
    } while (0)

int main(void)
{
    const char *copy = "/tmp/b_unit_case01";
    if (system("rm -rf /tmp/b_unit_case01 && cp -a data/case01 /tmp/b_unit_case01") != 0) {
        puts("FAIL  cannot copy data/case01 (run from the repository root)");
        return 1;
    }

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
    CHECK(stat("/tmp/b_unit_case01/Documents/hangyeol_access_record.txt", &st) == 0 &&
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
