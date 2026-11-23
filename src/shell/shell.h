#ifndef CASE01_SHELL_H
#define CASE01_SHELL_H

#include <stddef.h>

/* shell_run() return values */
enum ShellExit {
    SHELL_EXIT_ERROR       = -1,  /* case root unusable or unrecoverable Shell error */
    SHELL_EXIT_NORMAL      = 0,   /* player typed exit */
    SHELL_EXIT_NOTE_CLOSED = 1,   /* final note opened and closed */
    SHELL_EXIT_QUIT        = 2    /* hooks->quit_requested() returned nonzero */
};

/* ShellHooks callback return values */
enum ShellHookResult {
    SHELL_HOOK_FAILED   = -1,  /* Guardian unavailable or communication failure */
    SHELL_HOOK_ACCEPTED = 0,   /* evidence accepted / unlock approved */
    SHELL_HOOK_REFUSED  = 1    /* evidence rejected / unlock denied */
};

/* Size of the message buffer the Shell passes to hooks. */
#define SHELL_HOOK_MESSAGE_MAX 256

typedef struct {
    void *context;

    /* Forward one evidence ID to Guardian and wait for its result. */
    int (*submit_evidence)(void *context, const char *evidence_id,
                           char *message, size_t message_size);

    /* Ask Guardian to authorize Evidence access and wait for its result. */
    int (*request_unlock)(void *context, char *message, size_t message_size);

    /* Return nonzero if the game must quit (for example after SIGINT). */
    int (*quit_requested)(void *context);
} ShellHooks;

int shell_run(const char *case_directory, const ShellHooks *hooks);
int shell_set_evidence_access(int enabled);

#endif
