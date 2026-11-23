#include "guardian.h"

#include <errno.h>
#include <poll.h>
#include <stddef.h>

/* C1 스텁: 경로 검사나 프로세스 생성 없이 0을 반환한다. */
int guardian_start(const char *watch_path)
{
    (void)watch_path;
    return 0;
}

/* C1 스텁: 증거를 전송하거나 등록하지 않고 -1을 반환한다. */
int guardian_submit_evidence(const char *evidence_id)
{
    (void)evidence_id;
    return -1;
}

/* C1 스텁: 해제 요청을 전송하지 않으며, 접근을 승인하지 않는다. */
int guardian_request_unlock(void)
{
    return -1;
}

/* C1 스텁: 로그 요청을 전송하지 않고 -1을 반환한다. */
int guardian_request_log(void)
{
    return -1;
}

/*
 * C1 스텁: 지정 시간 동안 기다린 뒤 이벤트 없음(0)을 반환한다.
 * event의 내용은 변경하지 않는다.
 * timeout_ms가 0이면 즉시 반환하고, -1이면 시그널까지 대기한다.
 * NULL 인자는 -1, 시그널에 의한 대기 중단(EINTR)은 0을 반환한다.
 */
int guardian_poll_event(int timeout_ms, GuardianEvent *event)
{
    if (event == NULL) {
        return -1;
    }

    int result = poll(NULL, 0, timeout_ms);

    if (result < 0 && errno != EINTR) {
        return -1;
    }

    return 0;
}

/* C1 스텁: 생성한 자원이 없으므로 아무 작업도 하지 않는다. */
void guardian_stop(void)
{
}
