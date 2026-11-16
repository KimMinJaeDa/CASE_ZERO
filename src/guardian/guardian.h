
#ifndef GUARDIAN_H
#define GUARDIAN_H

/* Guardian에서 게임으로 전달하는 이벤트 */
typedef struct {
    int type;
    int value;
    char message[128];
} GuardianEvent;

/* Guardian 이벤트 종류 */
enum {
    GUARDIAN_EVENT_FILE_CHANGED = 1,
    GUARDIAN_EVENT_UNLOCK_RESULT,
    GUARDIAN_EVENT_ERROR
};

/* Guardian 프로세스 제어 및 통신 인터페이스 */
int guardian_start(const char *watch_path);

int guardian_submit_evidence(const char *evidence_id);

int guardian_request_unlock(void);

int guardian_poll_event(int timeout_ms, GuardianEvent *event);

void guardian_stop(void);

#endif
