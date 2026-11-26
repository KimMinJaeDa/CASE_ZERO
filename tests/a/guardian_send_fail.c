/*
 * Guardian double for monitor-stub-test (guide.md A4). It keeps the behavior
 * of C's C1 stub, which C3 replaces in src/guardian/guardian.c, so the A4
 * checks do not depend on how far C's implementation has come:
 * - guardian_submit_evidence / guardian_request_unlock / guardian_request_log return -1.
 * - guardian_poll_event waits timeout_ms and returns 0 (no event); a signal
 *   that interrupts the wait also returns 0, and a NULL event returns -1.
 * - guardian_start returns 0 and guardian_stop does nothing (no process).
 * Built only by tests/a/Makefile.
 */
#define _POSIX_C_SOURCE 200809L
#include "guardian.h"

#include <errno.h>
#include <poll.h>
#include <stddef.h>

int guardian_start(const char *watch_path) { (void)watch_path; return 0; }
int guardian_submit_evidence(const char *evidence_id) { (void)evidence_id; return -1; }
int guardian_request_unlock(void) { return -1; }
int guardian_request_log(void) { return -1; }
void guardian_stop(void) {}

int guardian_poll_event(int timeout_ms, GuardianEvent *event)
{
    if (event == NULL) return -1;
    if (poll(NULL, 0, timeout_ms) < 0 && errno != EINTR) return -1;
    return 0;
}
