/*
 * Test double for B's Shell (guide.md A3, development.md 6A.3).
 * shell_run() returns SHELL_EXIT_NOTE_CLOSED at once, as if the player had
 * opened and closed the final note. Built only by tests/a/Makefile; it is
 * never linked into the game build.
 */
#include "shell.h"

int shell_run(const char *case_directory, const ShellHooks *hooks)
{
    (void)case_directory;
    (void)hooks;
    return SHELL_EXIT_NOTE_CLOSED;
}

int shell_set_evidence_access(int enabled)
{
    return (enabled == 0 || enabled == 1) ? 0 : -1;
}
