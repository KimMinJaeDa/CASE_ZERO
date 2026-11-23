#ifndef IPC_H
#define IPC_H

#include "evidence_policy.h"   /* EVIDENCE_ID_MAX */

#define IPC_DATA_MAX 128

typedef struct {
    int type;                           /* enum GuardianMessageType */
    int value;
    char evidence_id[EVIDENCE_ID_MAX];
    char data[IPC_DATA_MAX];
} GuardianMessage;

enum GuardianMessageType {
    MSG_START             = 1,
    MSG_START_RESULT      = 2,
    MSG_REGISTER_EVIDENCE = 3,
    MSG_REGISTER_RESULT   = 4,
    MSG_UNLOCK_REQUEST    = 5,
    MSG_SHUTDOWN          = 6,
    MSG_FILE_CHANGED      = 7,
    MSG_UNLOCK_RESULT     = 8,
    MSG_ERROR             = 9,
    MSG_LOG_REQUEST       = 10,
    MSG_LOG_ENTRY         = 11,
    MSG_LOG_END           = 12
};

#endif
