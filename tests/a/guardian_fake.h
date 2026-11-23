/*
 * Scriptable Guardian double for A4 tests (tests/ only; never in the game build).
 * It implements the guardian.h API. Events pushed with fake_push_event() are
 * returned by guardian_poll_event() in order.
 */
#ifndef GUARDIAN_FAKE_H
#define GUARDIAN_FAKE_H

#include "guardian.h"

/* Called from guardian_submit_evidence/request_unlock/request_log on the monitor thread. */
typedef void (*FakeSendHook)(int message_type, const char *evidence_id);

void fake_reset(void);
void fake_set_send_result(int result);     /* return value of the three send calls (default 0) */
void fake_set_poll_result_fail(int fail);  /* nonzero: guardian_poll_event returns -1 */
void fake_set_send_hook(FakeSendHook hook);
void fake_push_event(int type, int value, const char *evidence_id, const char *message);
int fake_send_count(void);
int fake_poll_count(void);

#endif
