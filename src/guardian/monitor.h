#ifndef GUARDIAN_MONITOR_H
#define GUARDIAN_MONITOR_H

#define GUARDIAN_MONITOR_PATH_MAX 128

typedef struct GuardianMonitor GuardianMonitor;

enum GuardianMonitorEventType {
    GUARDIAN_MONITOR_CREATED = 1,
    GUARDIAN_MONITOR_MODIFIED,
    GUARDIAN_MONITOR_DELETED,
    GUARDIAN_MONITOR_ERROR
};

typedef struct {
    int type;
    int error_code;
    char path[GUARDIAN_MONITOR_PATH_MAX];
} GuardianMonitorEvent;

/* 성공하면 감시 객체, 실패하면 NULL을 반환하고 errno를 설정한다. */
GuardianMonitor *guardian_monitor_start(const char *path);

/* poll용으로 빌리는 FD다. 호출자가 닫거나 직접 읽으면 안 된다. */
int guardian_monitor_event_fd(const GuardianMonitor *monitor);

/* 이벤트 1, 아직 없음 0, 감시 종료 또는 오류 -1. 출력은 1일 때만 유효하다. */
int guardian_monitor_next_event(GuardianMonitor *monitor, GuardianMonitorEvent *event);

/* 종료 요청, join, 자원 정리. 해제한 포인터는 NULL로 만든다. */
int guardian_monitor_stop(GuardianMonitor **monitor);

#endif
