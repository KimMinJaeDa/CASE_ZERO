/*
 * B manual test: runs the real Shell with stub hooks instead of Guardian (B5, B6, B8).
 * Stub Guardian accepts E-01..E-03, judges anything else as "증거로 인정되지 않음",
 * and approves unlock. Not part of the game build.
 *
 * Build and run from the repository root:
 *   gcc -std=c11 -Wall -Wextra -Isrc/shell -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
 *       tests/b/b_shell_stub_hooks.c src/shell/shell.c src/evidence/evidence.c \
 *       src/filesystem/filesystem.c src/timeline/timeline.c -lncursesw -o /tmp/b_shell_test
 *   rm -rf /tmp/b_case && cp -a data/case01 /tmp/b_case && TZ=UTC /tmp/b_shell_test /tmp/b_case
 *
 * Try: timeline, relate, register desktop_memo.txt, register Logs/.guardian.log,
 *      register Documents/audit_draft.txt, register Logs/smart_doorlock.log,
 *      cd Evidence, cat account_handover_note.txt, q, any key.
 */
#define _XOPEN_SOURCE_EXTENDED 1

#include <curses.h>
#include <locale.h>
#include <stdio.h>
#include <string.h>

#include "evidence.h"
#include "filesystem.h"
#include "shell.h"

static int submit_calls, unlock_calls;

static int stub_submit(void *context, const char *id, char *message, size_t size)
{
    (void)context;
    ++submit_calls;
    if (strcmp(id, EVIDENCE_ID_NONE) == 0) {
        snprintf(message, size, "[stub Guardian] 증거로 인정되지 않음");
        return SHELL_HOOK_REFUSED;
    }
    snprintf(message, size, "[stub Guardian] %s 승인", id);
    return SHELL_HOOK_ACCEPTED;
}

static int stub_unlock(void *context, char *message, size_t size)
{
    (void)context;
    ++unlock_calls;
    shell_set_evidence_access(1);
    snprintf(message, size, "[stub Guardian] Evidence 접근 허용");
    return SHELL_HOOK_ACCEPTED;
}

static int stub_quit(void *context)
{
    (void)context;
    return 0;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "/tmp/b_case";
    if (filesystem_prepare_case(dir) < 0 || evidence_init() < 0) {
        fprintf(stderr, "cannot prepare %s\n", dir);
        return 1;
    }
    ShellHooks hooks = { NULL, stub_submit, stub_unlock, stub_quit };
    setlocale(LC_ALL, "");
    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    int result = shell_run(dir, &hooks);
    endwin();
    printf("shell_run = %d (1 = NOTE_CLOSED), submit calls = %d, unlock calls = %d, complete = %d\n",
           result, submit_calls, unlock_calls, evidence_is_complete());
    shell_set_evidence_access(0);
    evidence_cleanup();
    return 0;
}
