#define _GNU_SOURCE
#include "guardian.h"
#include "evidence_policy.h"
#include "ipc.h"
#include "monitor.h"
#include "../filesystem/filesystem.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum {
    GUARDIAN_START_TIMEOUT_MS = 2000,
    GUARDIAN_STOP_TIMEOUT_MS = 2000,
    CHILD_WAIT_SLICE_MS = 10,
    MONITOR_STATUS_POLL_MS = 100
};

static int guardian_socket = -1;
static pid_t guardian_pid = -1;
/* 게임 감시 스레드가 사용하고, join 이후 guardian_stop()에서 초기화한다. */
static bool guardian_receive_failed;

static const char rejected_evidence[] = "증거로 인정되지 않음";

static int64_t monotonic_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        return -1;
    }
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int send_packet(int fd, const GuardianMessage *packet)
{
    ssize_t count = send(fd, packet, sizeof *packet,
                         MSG_NOSIGNAL | MSG_DONTWAIT);
    if (count == sizeof *packet) {
        return 0;
    }
    if (count >= 0) {
        errno = EIO;
    }
    return -1;
}

/* 1: 메시지, 0: 연결 종료, -1: 수신 또는 프로토콜 오류. */
static int receive_packet(int fd, GuardianMessage *packet, int flags)
{
    struct iovec data = { .iov_base = packet, .iov_len = sizeof *packet };
    struct msghdr message = { .msg_iov = &data, .msg_iovlen = 1 };
    ssize_t count = recvmsg(fd, &message, flags);
    if (count < 0) {
        return -1;
    }
    if (count == 0) {
        /* SOCK_SEQPACKET은 길이 0인 패킷도 수신할 수 있다. */
        struct pollfd peer = { .fd = fd, .events = POLLRDHUP };
        if (poll(&peer, 1, 0) == -1) {
            return -1;
        }
        if (peer.revents & (POLLRDHUP | POLLHUP)) {
            return 0;
        }
        errno = EPROTO;
        return -1;
    }
    if (count != sizeof *packet || (message.msg_flags & MSG_TRUNC) ||
        memchr(packet->evidence_id, '\0', sizeof packet->evidence_id) == NULL ||
        memchr(packet->data, '\0', sizeof packet->data) == NULL) {
        errno = EPROTO;
        return -1;
    }
    return 1;
}

static bool all_zero(const char *bytes, size_t length)
{
    for (size_t index = 0; index < length; ++index) {
        if (bytes[index] != '\0') {
            return false;
        }
    }
    return true;
}

static int await_start_result(int fd, int64_t deadline)
{
    for (;;) {
        int64_t now = monotonic_ms();
        if (now < 0) {
            return -1;
        }
        if (now >= deadline) {
            errno = ETIMEDOUT;
            return -1;
        }

        struct pollfd socket = { .fd = fd, .events = POLLIN };
        int ready = poll(&socket, 1, (int)(deadline - now));
        if (ready < 0 && errno != EINTR) {
            return -1;
        }
        if (ready <= 0) {
            continue;
        }

        GuardianMessage reply;
        int received = receive_packet(fd, &reply, MSG_DONTWAIT);
        if (received < 0 && (errno == EINTR || errno == EAGAIN)) {
            continue;
        }
        if (received <= 0) {
            if (received == 0) {
                errno = ECONNRESET;
            }
            return -1;
        }
        if (reply.type != MSG_START_RESULT ||
            (reply.value != 0 && reply.value != 1) ||
            !all_zero(reply.evidence_id, sizeof reply.evidence_id)) {
            errno = EPROTO;
            return -1;
        }
        if (reply.value == 0) {
            errno = EIO;
            return -1;
        }
        return 0;
    }
}

/* Linux에서는 close 오류 뒤 같은 FD 번호로 재시도하지 않는다. */
static void close_parent_socket(int fd)
{
    int saved_error = errno;
    if (close(fd) == -1) {
        perror("Guardian socket close");
    }
    errno = saved_error;
}

static int open_runtime_log(void)
{
    if (mkdir("logs", 0700) == -1 && errno != EEXIST) {
        return -1;
    }

    /* 기존 경로에 FIFO가 있으면 open에서 대기하지 않는다. */
    int fd = open("logs/guardian.log",
                  O_RDWR | O_CREAT | O_APPEND | O_CLOEXEC | O_NONBLOCK, 0600);
    if (fd < 0) {
        return -1;
    }
    struct stat info;
    int inspected = fstat(fd, &info);
    if (inspected == 0 && S_ISREG(info.st_mode)) {
        return fd;
    }
    int saved_error = inspected == -1 ? errno : EINVAL;
    if (close(fd) == -1) {
        return -1;
    }
    errno = saved_error;
    return -1;
}

typedef struct {
    char lines[GUARDIAN_LOG_QUERY_MAX][IPC_DATA_MAX];
    size_t next;
    size_t count;
} LogHistory;

typedef struct {
    int fd;
    LogHistory history;
    uint64_t unlock_failures;
    bool write_failed;
    bool error_pending;
} RuntimeLog;

typedef struct {
    LogHistory snapshot;
    size_t sent;
    bool active;
} LogQuery;

static void remember_log_line(LogHistory *history, const char *line)
{
    memcpy(history->lines[history->next], line, strlen(line) + 1);
    history->next = (history->next + 1) % GUARDIAN_LOG_QUERY_MAX;
    if (history->count < GUARDIAN_LOG_QUERY_MAX) {
        ++history->count;
    }
}

/* 정상 로그 한 줄은 개행을 포함해 최대 IPC_DATA_MAX 바이트다. */
static int restore_log_history(RuntimeLog *log)
{
    struct stat info;
    if (fstat(log->fd, &info) == -1) {
        return -1;
    }

    char tail[GUARDIAN_LOG_QUERY_MAX * IPC_DATA_MAX + 1];
    off_t offset = info.st_size > (off_t)sizeof tail
                   ? info.st_size - (off_t)sizeof tail : 0;
    size_t length = (size_t)(info.st_size - offset);
    size_t read_bytes = 0;
    while (read_bytes < length) {
        ssize_t count = pread(log->fd, tail + read_bytes,
                              length - read_bytes, offset + (off_t)read_bytes);
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            if (count == 0) {
                errno = EIO;
            }
            return -1;
        }
        read_bytes += (size_t)count;
    }

    size_t start = 0;
    if (offset > 0) {
        /* 첫 바이트는 잘린 줄의 일부이거나 바로 앞 줄의 개행이다. */
        while (start < length && tail[start] != '\n') {
            ++start;
        }
        if (start < length) {
            ++start;
        }
    }

    while (start < length) {
        const char *newline = memchr(tail + start, '\n', length - start);
        size_t end = newline == NULL ? length : (size_t)(newline - tail);
        size_t line_length = end - start;
        if (line_length > 0 && line_length < IPC_DATA_MAX &&
            memchr(tail + start, '\0', line_length) == NULL) {
            char line[IPC_DATA_MAX];
            memcpy(line, tail + start, line_length);
            line[line_length] = '\0';
            remember_log_line(&log->history, line);
        }
        start = end + 1;
    }

    if (length > 0 && tail[length - 1] != '\n') {
        /* 종료 직전에 남은 본문과 이번 실행의 START를 같은 줄에 붙이지 않는다. */
        ssize_t count;
        do {
            count = write(log->fd, "\n", 1);
        } while (count == -1 && errno == EINTR);
        if (count != 1) {
            if (count == 0) {
                errno = EIO;
            }
            return -1;
        }
    }
    return 0;
}

/* 디스크와 IPC에 같은 본문을 사용한다. 파일에는 마지막 개행만 추가한다. */
static int append_log(RuntimeLog *log, const char *kind, const char *detail)
{
    time_t now = time(NULL);
    struct tm kst;
    char timestamp[sizeof "YYYY-MM-DD HH:MM:SS"];
    if (now == (time_t)-1) {
        return -1;
    }
    now += FILESYSTEM_KST_OFFSET_SECONDS;
    if (gmtime_r(&now, &kst) == NULL ||
        strftime(timestamp, sizeof timestamp, "%Y-%m-%d %H:%M:%S", &kst) == 0) {
        errno = EOVERFLOW;
        return -1;
    }

    char line[IPC_DATA_MAX];
    int prefix = snprintf(line, sizeof line, "[%s] %s ", timestamp, kind);
    if (prefix < 0 || (size_t)prefix >= sizeof line) {
        errno = EOVERFLOW;
        return -1;
    }
    size_t length = strnlen(detail, sizeof line - 1 - (size_t)prefix);
    /* UTF-8 문자의 중간에서 잘리지 않도록 다음 바이트를 확인한다. */
    while (length > 0 && ((unsigned char)detail[length] & 0xc0) == 0x80) {
        --length;
    }
    for (size_t index = 0; index < length; ++index) {
        unsigned char byte = (unsigned char)detail[index];
        line[prefix + index] = (byte < 0x20 || byte == 0x7f) ? ' ' : (char)byte;
    }
    length += (size_t)prefix;
    line[length] = '\n';
    ssize_t written;
    do {
        written = write(log->fd, line, length + 1);
    } while (written < 0 && errno == EINTR);
    if (written != (ssize_t)(length + 1)) {
        if (written >= 0) {
            errno = EIO;
        }
        return -1;
    }

    line[length] = '\0';
    remember_log_line(&log->history, line);
    return 0;
}

static void record_log(RuntimeLog *log, const char *kind, const char *detail)
{
    if (append_log(log, kind, detail) == 0) {
        log->write_failed = false;
    } else if (!log->write_failed) {
        /* 같은 쓰기 장애가 계속되는 동안에는 ERROR를 한 번만 알린다. */
        log->write_failed = true;
        log->error_pending = true;
    }
}

static void prepare_log_packet(const LogQuery *query, GuardianMessage *packet)
{
    *packet = (GuardianMessage){ .type = MSG_LOG_END, .value = (int)query->sent };
    if (query->sent < query->snapshot.count) {
        size_t first = (query->snapshot.next + GUARDIAN_LOG_QUERY_MAX -
                        query->snapshot.count) % GUARDIAN_LOG_QUERY_MAX;
        size_t index = (first + query->sent) % GUARDIAN_LOG_QUERY_MAX;
        const char *line = query->snapshot.lines[index];
        packet->type = MSG_LOG_ENTRY;
        packet->value = 0;
        memcpy(packet->data, line, strlen(line) + 1);
    }
}

static int ignore_child_signals(void)
{
    const int signals[] = { SIGINT, SIGQUIT, SIGHUP, SIGTSTP };
    struct sigaction action = { .sa_handler = SIG_IGN };
    if (sigemptyset(&action.sa_mask) == -1) {
        return -1;
    }
    for (size_t index = 0; index < sizeof signals / sizeof signals[0]; ++index) {
        if (sigaction(signals[index], &action, NULL) == -1) {
            return -1;
        }
    }
    return 0;
}

static int receive_child_command(int fd, GuardianMessage *command)
{
    int received;
    do {
        received = receive_packet(fd, command, 0);
    } while (received == -1 && errno == EINTR);
    return received;
}

static bool valid_shutdown(const GuardianMessage *command)
{
    return command->type == MSG_SHUTDOWN && command->value == 0 &&
           all_zero(command->evidence_id, sizeof command->evidence_id) &&
           all_zero(command->data, sizeof command->data);
}

static void register_evidence(const char *id, bool registered[],
                              GuardianMessage *reply, RuntimeLog *log)
{
    const char *target = "등록 대상 아님";
    reply->type = MSG_REGISTER_RESULT;
    memcpy(reply->evidence_id, id, strlen(id) + 1);
    for (size_t index = 0; index < EVIDENCE_REQUIRED_COUNT; ++index) {
        if (strcmp(id, EVIDENCE_REQUIRED[index].id) == 0) {
            target = EVIDENCE_REQUIRED[index].title;
            registered[index] = true;
            reply->value = 1;
            break;
        }
    }
    const char *description = reply->value ? "증거 등록 승인" : rejected_evidence;
    memcpy(reply->data, description, strlen(description) + 1);
    record_log(log, reply->value ? "REGISTER_ACCEPTED" : "REGISTER_REJECTED", target);
}

static bool unlock_allowed(const bool registered[])
{
    for (size_t index = 0; index < EVIDENCE_REQUIRED_COUNT; ++index) {
        if (!registered[index]) {
            return false;
        }
    }
    return true;
}

static bool handle_request(const GuardianMessage *request, bool registered[],
                           GuardianMessage *reply, RuntimeLog *log)
{
    if (request->value != 0 || !all_zero(request->data, sizeof request->data)) {
        return false;
    }

    switch (request->type) {
    case MSG_REGISTER_EVIDENCE:
        if (request->evidence_id[0] == '\0') {
            return false;
        }
        register_evidence(request->evidence_id, registered, reply, log);
        return true;
    case MSG_UNLOCK_REQUEST: {
        if (!all_zero(request->evidence_id, sizeof request->evidence_id)) {
            return false;
        }
        reply->type = MSG_UNLOCK_RESULT;
        reply->value = unlock_allowed(registered);
        const char *description = reply->value ? "해제 승인" : "필수 증거가 부족합니다";
        memcpy(reply->data, description, strlen(description) + 1);
        if (reply->value) {
            record_log(log, "UNLOCK_APPROVED", "Evidence");
        } else {
            if (log->unlock_failures < UINT64_MAX) {
                ++log->unlock_failures;
            }
            char detail[64];
            snprintf(detail, sizeof detail, "Evidence failures=%" PRIu64, log->unlock_failures);
            record_log(log, "UNLOCK_DENIED", detail);
        }
        return true;
    }
    default:
        return false;
    }
}

/* 2: 로그 조회 시작, 1: 응답 준비, 0: 정상 종료, -1: 오류 응답 후 종료. */
static int prepare_reply(int fd, bool registered[], GuardianMessage *reply,
                         RuntimeLog *log, LogQuery *query)
{
    GuardianMessage request;
    int received = receive_child_command(fd, &request);
    if (received == 0 || (received == 1 && valid_shutdown(&request))) {
        return 0;
    }

    if (received == 1 && request.type == MSG_LOG_REQUEST && request.value == 0 &&
        all_zero(request.evidence_id, sizeof request.evidence_id) &&
        all_zero(request.data, sizeof request.data)) {
        *query = (LogQuery){ .snapshot = log->history, .active = true };
        return 2;
    }

    *reply = (GuardianMessage){0};
    if (received == 1 && handle_request(&request, registered, reply, log)) {
        return 1;
    }

    bool io_error = received == -1 && errno != EPROTO;
    reply->type = MSG_ERROR;
    reply->value = io_error ? GUARDIAN_ERR_IPC : GUARDIAN_ERR_INVALID_MESSAGE;
    const char *description = io_error ? "Guardian IPC 수신 오류" : "잘못된 Guardian 요청";
    memcpy(reply->data, description, strlen(description) + 1);
    record_log(log, "ERROR", description);
    return -1;
}

static void prepare_monitor_error(GuardianMessage *packet, int error)
{
    *packet = (GuardianMessage){ .type = MSG_ERROR, .value = GUARDIAN_ERR_MONITOR };
    snprintf(packet->data, sizeof packet->data, "파일 감시 오류 (errno=%d)", error);
}

/* 감시 오류를 큐에 넣고 이후에는 감시 파이프를 대기하지 않는다. */
static bool read_monitor_event(GuardianMonitor *monitor, int *monitor_fd,
                               GuardianMessage *packet, RuntimeLog *log)
{
    GuardianMonitorEvent event;
    int received = guardian_monitor_next_event(monitor, &event);
    if (received == 0) {
        return false;
    }

    if (received == 1) {
        int change;
        const char *kind;
        switch (event.type) {
        case GUARDIAN_MONITOR_CREATED: change = GUARDIAN_FILE_CREATED; kind = "FILE_CREATED"; break;
        case GUARDIAN_MONITOR_MODIFIED: change = GUARDIAN_FILE_MODIFIED; kind = "FILE_MODIFIED"; break;
        case GUARDIAN_MONITOR_DELETED: change = GUARDIAN_FILE_DELETED; kind = "FILE_DELETED"; break;
        default: change = 0; kind = NULL; break;
        }
        if (change != 0) {
            *packet = (GuardianMessage){ .type = MSG_FILE_CHANGED, .value = change };
            memcpy(packet->data, event.path, strlen(event.path) + 1);
            record_log(log, kind, event.path);
            return true;
        }
    }

    int error = received < 0 ? errno :
                event.type == GUARDIAN_MONITOR_ERROR ? event.error_code : EPROTO;
    prepare_monitor_error(packet, error);
    record_log(log, "ERROR", packet->data);
    *monitor_fd = -1;
    return true;
}

/* 1: 전송 완료, 0: POLLOUT에서 재시도, -1: 소켓 오류. */
static int flush_packet(int fd, const GuardianMessage *packet)
{
    if (send_packet(fd, packet) == 0) {
        return 1;
    }
    return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 0 : -1;
}

static int serve_requests(int fd, GuardianMonitor *monitor, RuntimeLog *log)
{
    bool registered[EVIDENCE_REQUIRED_COUNT] = { false };
    GuardianMessage reply, monitor_packet;
    int reply_state = 0;
    LogQuery query = {0};
    int monitor_fd = guardian_monitor_event_fd(monitor);
    bool monitor_pending = monitor_fd < 0;
    if (monitor_pending) {
        prepare_monitor_error(&monitor_packet, errno);
        record_log(log, "ERROR", monitor_packet.data);
    }

    for (;;) {
        /* 응답 송신이 막히면 SHUTDOWN 처리도 밀릴 수 있으며 부모의 2초 제한이 적용된다. */
        struct pollfd fds[] = {
            { .fd = fd, .events = POLLRDHUP |
                                  (reply_state == 0 && !query.active ? POLLIN : 0) |
                                  (reply_state != 0 || monitor_pending ||
                                   query.active || log->error_pending ? POLLOUT : 0) },
            { .fd = monitor_pending || reply_state != 0 ? -1 : monitor_fd,
              .events = POLLIN }
        };
        /* 감시 스레드가 끝나도 파이프는 join까지 열린 상태다. */
        int timeout = fds[1].fd >= 0 ? MONITOR_STATUS_POLL_MS : -1;
        if (poll(fds, 2, timeout) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (fds[0].revents & (POLLRDHUP | POLLHUP)) {
            return 0;
        }
        if (fds[0].revents & (POLLERR | POLLNVAL)) {
            return -1;
        }
        if (reply_state == 0 && !query.active && (fds[0].revents & POLLIN)) {
            reply_state = prepare_reply(fd, registered, &reply, log, &query);
            if (reply_state == 0) {
                return 0;
            }
            if (reply_state == 2) {
                reply_state = 0;
            }
        }
        if (reply_state != 0) {
            int sent = flush_packet(fd, &reply);
            if (sent < 0 || (sent == 1 && reply_state < 0)) {
                return -1;
            }
            if (sent == 0) {
                continue;
            }
            reply_state = 0;
        }

        if (query.active) {
            GuardianMessage packet;
            prepare_log_packet(&query, &packet);
            int sent = flush_packet(fd, &packet);
            if (sent < 0) {
                return -1;
            }
            if (sent == 1) {
                if (packet.type == MSG_LOG_END) {
                    query.active = false;
                } else {
                    ++query.sent;
                }
            }
        }

        if (log->error_pending) {
            const GuardianMessage packet = {
                .type = MSG_ERROR, .value = GUARDIAN_ERR_LOG,
                .data = "Guardian 로그 쓰기 오류"
            };
            int sent = flush_packet(fd, &packet);
            if (sent < 0) {
                return -1;
            }
            if (sent == 1) {
                log->error_pending = false;
            }
        }

        /* 한 번에 감시 패킷 하나를 보내고 다음 IPC 요청을 확인한다. */
        if (!monitor_pending && monitor_fd >= 0) {
            monitor_pending = read_monitor_event(monitor, &monitor_fd, &monitor_packet, log);
        }
        if (monitor_pending) {
            int sent = flush_packet(fd, &monitor_packet);
            if (sent < 0) {
                return -1;
            }
            monitor_pending = sent == 0;
        }
    }
}

static _Noreturn void run_child(int fd, int parent_fd)
{
    if (ignore_child_signals() == -1 || close(parent_fd) == -1) {
        _exit(EXIT_FAILURE);
    }

    GuardianMonitor *monitor = NULL;
    RuntimeLog log = { .fd = -1 };
    int status = EXIT_FAILURE;
    GuardianMessage command;
    if (receive_child_command(fd, &command) != 1 ||
        command.type != MSG_START || command.value != 0 ||
        !all_zero(command.evidence_id, sizeof command.evidence_id) ||
        command.data[0] == '\0') {
        goto cleanup;
    }

    log.fd = open_runtime_log();
    bool log_ready = log.fd >= 0 && restore_log_history(&log) == 0;
    if (log_ready) {
        monitor = guardian_monitor_start(command.data);
    }

    GuardianMessage reply = { .type = MSG_START_RESULT };
    const char *description = "ready";
    if (!log_ready) {
        description = "log initialization failed";
    } else if (monitor == NULL) {
        description = "monitor initialization failed";
    } else if (append_log(&log, "START", command.data) == -1) {
        description = "log initialization failed";
    } else {
        reply.value = 1;
    }
    memcpy(reply.data, description, strlen(description) + 1);
    if (send_packet(fd, &reply) == -1 || reply.value == 0) {
        goto cleanup;
    }

    status = serve_requests(fd, monitor, &log) == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    if (status != EXIT_SUCCESS) {
        record_log(&log, "ERROR", "Guardian IPC 종료");
    }
    record_log(&log, "STOP", "Guardian 종료");
    if (log.error_pending) {
        const GuardianMessage packet = {
            .type = MSG_ERROR, .value = GUARDIAN_ERR_LOG,
            .data = "Guardian 로그 쓰기 오류"
        };
        if (send_packet(fd, &packet) == -1) {
            /* 종료 경로에서는 상대의 수신을 기다리지 않는다. */
        }
    }

cleanup:
    if (guardian_monitor_stop(&monitor) == -1) {
        status = EXIT_FAILURE;
    }
    if (log.fd >= 0 && close(log.fd) == -1) {
        status = EXIT_FAILURE;
    }
    if (close(fd) == -1) {
        status = EXIT_FAILURE;
    }
    _exit(status);
}

/* true면 자식이 회수됐거나 이미 회수된 상태다. */
static bool reap_until(pid_t child, int timeout_ms)
{
    int64_t start = monotonic_ms();
    if (start < 0) {
        return false;
    }
    for (;;) {
        pid_t result = waitpid(child, NULL, WNOHANG);
        if (result == child || (result == -1 && errno == ECHILD)) {
            return true;
        }
        if (result == -1 && errno != EINTR) {
            perror("Guardian waitpid");
            return false;
        }

        int64_t now = monotonic_ms();
        if (now < 0 || now - start >= timeout_ms) {
            return false;
        }
        int remaining = (int)(start + timeout_ms - now);
        int delay = remaining < CHILD_WAIT_SLICE_MS ? remaining : CHILD_WAIT_SLICE_MS;
        if (poll(NULL, 0, delay) < 0 && errno != EINTR) {
            perror("Guardian shutdown wait");
            return false;
        }
    }
}

static void terminate_and_reap(pid_t child)
{
    pid_t result;
    do {
        result = waitpid(child, NULL, WNOHANG);
    } while (result == -1 && errno == EINTR);
    if (result == child || (result == -1 && errno == ECHILD)) {
        return;
    }
    if (result == -1) {
        perror("Guardian waitpid");
        return;
    }
    if (kill(child, SIGKILL) == -1 && errno != ESRCH) {
        perror("Guardian SIGKILL");
        return;
    }
    do {
        result = waitpid(child, NULL, 0);
    } while (result == -1 && errno == EINTR);
    if (result == -1 && errno != ECHILD) {
        perror("Guardian waitpid after SIGKILL");
    }
}

int guardian_start(const char *watch_path)
{
    GuardianMessage command = { .type = MSG_START };
    if (guardian_pid > 0) {
        errno = EALREADY;
        return -1;
    }
    if (watch_path == NULL || watch_path[0] == '\0' ||
        strnlen(watch_path, sizeof command.data) == sizeof command.data) {
        errno = EINVAL;
        return -1;
    }
    memcpy(command.data, watch_path, strlen(watch_path) + 1);

    int sockets[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sockets) == -1) {
        return -1;
    }
    pid_t child = fork();
    if (child == -1) {
        close_parent_socket(sockets[0]);
        close_parent_socket(sockets[1]);
        return -1;
    }
    if (child == 0) {
        run_child(sockets[1], sockets[0]);
    }

    int unused_closed = close(sockets[1]);
    int64_t start = unused_closed == 0 ? monotonic_ms() : -1;
    if (start < 0 || send_packet(sockets[0], &command) == -1 ||
        await_start_result(sockets[0], start + GUARDIAN_START_TIMEOUT_MS) == -1) {
        int saved_error = errno;
        close_parent_socket(sockets[0]);
        terminate_and_reap(child);
        errno = saved_error;
        return -1;
    }

    guardian_socket = sockets[0];
    guardian_pid = child;
    return 0;
}

static int send_request(const GuardianMessage *request)
{
    if (guardian_socket < 0 || guardian_receive_failed) {
        errno = ENOTCONN;
        return -1;
    }
    return send_packet(guardian_socket, request);
}

int guardian_submit_evidence(const char *evidence_id)
{
    GuardianMessage request = { .type = MSG_REGISTER_EVIDENCE };
    if (evidence_id == NULL || evidence_id[0] == '\0') {
        errno = EINVAL;
        return -1;
    }
    size_t length = strnlen(evidence_id, sizeof request.evidence_id);
    if (length == sizeof request.evidence_id) {
        errno = EINVAL;
        return -1;
    }
    memcpy(request.evidence_id, evidence_id, length + 1);
    return send_request(&request);
}

int guardian_request_unlock(void)
{
    const GuardianMessage request = { .type = MSG_UNLOCK_REQUEST };
    return send_request(&request);
}

int guardian_request_log(void)
{
    const GuardianMessage request = { .type = MSG_LOG_REQUEST };
    return send_request(&request);
}

static int reply_event_type(const GuardianMessage *reply)
{
    if (reply->type == MSG_REGISTER_RESULT) {
        if (reply->evidence_id[0] != '\0' &&
            (reply->value == 1 ||
             (reply->value == 0 && strcmp(reply->data, rejected_evidence) == 0))) {
            return GUARDIAN_EVENT_REGISTER_RESULT;
        }
        return 0;
    }

    if (!all_zero(reply->evidence_id, sizeof reply->evidence_id)) {
        return 0;
    }
    switch (reply->type) {
    case MSG_UNLOCK_RESULT:
        return (reply->value == 0 || reply->value == 1) ? GUARDIAN_EVENT_UNLOCK_RESULT : 0;
    case MSG_FILE_CHANGED:
        switch (reply->value) {
        case GUARDIAN_FILE_CREATED:
        case GUARDIAN_FILE_MODIFIED:
        case GUARDIAN_FILE_DELETED:
            return GUARDIAN_EVENT_FILE_CHANGED;
        default:
            return 0;
        }
    case MSG_ERROR:
        switch (reply->value) {
        case GUARDIAN_ERR_IPC:
        case GUARDIAN_ERR_INVALID_MESSAGE:
        case GUARDIAN_ERR_MONITOR:
        case GUARDIAN_ERR_LOG:
            return GUARDIAN_EVENT_ERROR;
        default:
            return 0;
        }
    case MSG_LOG_ENTRY:
        return reply->value == 0 ? GUARDIAN_EVENT_LOG_ENTRY : 0;
    case MSG_LOG_END:
        return (reply->value >= 0 && reply->value <= GUARDIAN_LOG_QUERY_MAX &&
                all_zero(reply->data, sizeof reply->data)) ? GUARDIAN_EVENT_LOG_END : 0;
    default:
        return 0;
    }
}

static int invalid_message_event(GuardianEvent *event)
{
    *event = (GuardianEvent){
        .type = GUARDIAN_EVENT_ERROR,
        .value = GUARDIAN_ERR_INVALID_MESSAGE,
        .message = "잘못된 Guardian 응답"
    };
    return 1;
}

int guardian_poll_event(int timeout_ms, GuardianEvent *event)
{
    if (event == NULL || timeout_ms < -1) {
        errno = EINVAL;
        return -1;
    }
    if (guardian_socket < 0 || guardian_receive_failed) {
        errno = ENOTCONN;
        return -1;
    }

    struct pollfd socket = { .fd = guardian_socket, .events = POLLIN };
    int ready = poll(&socket, 1, timeout_ms);
    if (ready == 0 || (ready < 0 && errno == EINTR)) {
        return 0;
    }
    if (ready < 0) {
        guardian_receive_failed = true;
        return -1;
    }

    GuardianMessage reply;
    int received = receive_packet(guardian_socket, &reply, MSG_DONTWAIT);
    if (received < 0 && (errno == EINTR ||
        ((errno == EAGAIN || errno == EWOULDBLOCK) &&
         !(socket.revents & (POLLERR | POLLHUP | POLLNVAL))))) {
        return 0;
    }
    if (received < 0 && errno == EPROTO) {
        return invalid_message_event(event);
    }
    if (received <= 0) {
        guardian_receive_failed = true;
        if (received == 0) {
            errno = ECONNRESET;
        }
        return -1;
    }

    int type = reply_event_type(&reply);
    if (type == 0) {
        return invalid_message_event(event);
    }
    *event = (GuardianEvent){ .type = type, .value = reply.value };
    memcpy(event->evidence_id, reply.evidence_id, strlen(reply.evidence_id) + 1);
    memcpy(event->message, reply.data, strlen(reply.data) + 1);
    return 1;
}

void guardian_stop(void)
{
    if (guardian_pid <= 0) {
        return;
    }

    GuardianMessage command = { .type = MSG_SHUTDOWN };
    if (send_packet(guardian_socket, &command) == -1) {
        /* §3.7: 자식이 이미 종료됐어도 회수 절차는 계속한다. */
    }
    if (!reap_until(guardian_pid, GUARDIAN_STOP_TIMEOUT_MS)) {
        terminate_and_reap(guardian_pid);
    }
    close_parent_socket(guardian_socket);
    guardian_socket = -1;
    guardian_pid = -1;
    guardian_receive_failed = false;
}
