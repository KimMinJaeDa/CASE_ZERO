/*
 * Shell double for the A7 hook test (hook_test.c). shell_run() only keeps the
 * ShellHooks pointer the game passes, so the test can call the hooks directly.
 * shell_set_evidence_access() records the state like B's Shell (6.2).
 * Built only by tests/a/Makefile; never linked into the game build.
 */
#include "shell.h"

const ShellHooks *capture_hooks = NULL;
int capture_access = 0;        /* current Evidence access state (disabled at start) */
int capture_access_calls = 0;  /* number of valid shell_set_evidence_access() calls */

int shell_run(const char *case_directory, const ShellHooks *hooks)
{
    (void)case_directory;
    capture_hooks = hooks;
    return SHELL_EXIT_NORMAL;
}

int shell_set_evidence_access(int enabled)
{
    if (enabled != 0 && enabled != 1) return -1;
    capture_access = enabled;
    ++capture_access_calls;
    return 0;
}
