/*
 * Guardian double for the A6 test (guide.md A6): the game runs normally until
 * the file named by CASE01_LOST_FILE exists, and then guardian_poll_event()
 * returns -1, as if the Guardian Process had exited (interfaces.md 3.5).
 * With CASE01_ACCESS=1, Evidence access starts enabled (--wrap=evidence_init),
 * so the test can see it revoked. Built only by tests/a/Makefile.
 */
#define _POSIX_C_SOURCE 200809L
#include "guardian.h"
#include "shell.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int __real_evidence_init(void);
int __wrap_evidence_init(void);

int __wrap_evidence_init(void)
{
    const char *access_on = getenv("CASE01_ACCESS");
    if (access_on != NULL && strcmp(access_on, "1") == 0 && shell_set_evidence_access(1) != 0) return -1;
    return __real_evidence_init();
}

int guardian_start(const char *watch_path) { (void)watch_path; return 0; }
int guardian_submit_evidence(const char *evidence_id) { (void)evidence_id; return -1; }
int guardian_request_unlock(void) { return -1; }
int guardian_request_log(void) { return -1; }
void guardian_stop(void) {}

int guardian_poll_event(int timeout_ms, GuardianEvent *event)
{
    const char *lost = getenv("CASE01_LOST_FILE");
    if (event == NULL) return -1;
    if (lost != NULL && access(lost, F_OK) == 0) return -1;
    struct timespec delay = { timeout_ms / 1000, (long)(timeout_ms % 1000) * 1000000L };
    nanosleep(&delay, NULL);
    return 0;
}
