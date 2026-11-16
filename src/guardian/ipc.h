#ifndef IPC_H
#define IPC_H

/* 프로세스 간 통신 메시지 */
typedef struct {
    int type;
    char evidence_id[16];
    char data[128];
} GuardianMessage;

/* 메시지 종류 */
enum {
    MSG_START = 1,
    MSG_REGISTER_EVIDENCE,
    MSG_UNLOCK_REQUEST,
    MSG_SHUTDOWN,
    MSG_FILE_CHANGED,
    MSG_UNLOCK_RESULT,
    MSG_ERROR
};

#endif
