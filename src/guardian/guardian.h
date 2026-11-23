#ifndef GUARDIAN_H
#define GUARDIAN_H

#include "evidence_policy.h"   /* EVIDENCE_ID_MAX */

#define GUARDIAN_MESSAGE_MAX   128
#define GUARDIAN_LOG_QUERY_MAX 64

typedef struct {
    int type;                               /* enum GuardianEventType */
    int value;                              /* see section 3.6 */
    char evidence_id[EVIDENCE_ID_MAX];      /* REGISTER_RESULT only, else "" */
    char message[GUARDIAN_MESSAGE_MAX];     /* NUL-terminated text */
} GuardianEvent;

enum GuardianEventType {
    GUARDIAN_EVENT_FILE_CHANGED = 1,
    GUARDIAN_EVENT_REGISTER_RESULT,
    GUARDIAN_EVENT_UNLOCK_RESULT,
    GUARDIAN_EVENT_ERROR,
    GUARDIAN_EVENT_LOG_ENTRY,
    GUARDIAN_EVENT_LOG_END
};

enum GuardianFileChange {
    GUARDIAN_FILE_CREATED = 1,
    GUARDIAN_FILE_MODIFIED,
    GUARDIAN_FILE_DELETED
};

enum GuardianErrorCode {
    GUARDIAN_ERR_IPC = 1,          /* Guardian-side send/receive failure      (fatal)     */
    GUARDIAN_ERR_INVALID_MESSAGE,  /* malformed, truncated, or unknown message (fatal)    */
    GUARDIAN_ERR_MONITOR,          /* Monitor Thread or inotify failure        (non-fatal) */
    GUARDIAN_ERR_LOG               /* runtime log write failure                (non-fatal) */
};

int guardian_start(const char *watch_path);
int guardian_submit_evidence(const char *evidence_id);
int guardian_request_unlock(void);
int guardian_request_log(void);
int guardian_poll_event(int timeout_ms, GuardianEvent *event);
void guardian_stop(void);

#endif
