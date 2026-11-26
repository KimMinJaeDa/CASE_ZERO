#define _POSIX_C_SOURCE 200809L
#include "guardian.h"
#include "ipc.h"
#include "monitor.h"

#include <errno.h>
#include <fcntl.h>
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
    CHILD_WAIT_SLICE_MS = 10
};

static int guardian_socket = -1;
static pid_t guardian_pid = -1;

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
    if (count <= 0) {
        return (int)count;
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
                  O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NONBLOCK, 0600);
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

static _Noreturn void run_child(int fd, int parent_fd)
{
    if (ignore_child_signals() == -1 || close(parent_fd) == -1) {
        _exit(EXIT_FAILURE);
    }

    GuardianMonitor *monitor = NULL;
    int log_fd = -1;
    int status = EXIT_FAILURE;
    GuardianMessage command;
    if (receive_child_command(fd, &command) != 1 ||
        command.type != MSG_START || command.value != 0 ||
        !all_zero(command.evidence_id, sizeof command.evidence_id) ||
        command.data[0] == '\0') {
        goto cleanup;
    }

    log_fd = open_runtime_log();
    if (log_fd >= 0) {
        monitor = guardian_monitor_start(command.data);
    }

    GuardianMessage reply = { .type = MSG_START_RESULT, .value = monitor != NULL };
    const char *description = "ready";
    if (log_fd < 0) {
        description = "log initialization failed";
    } else if (monitor == NULL) {
        description = "monitor initialization failed";
    }
    memcpy(reply.data, description, strlen(description) + 1);
    if (send_packet(fd, &reply) == -1 || reply.value == 0) {
        goto cleanup;
    }

    /* C2 처리 범위는 시작·종료다. 이벤트 전달은 C4 후속에서 연결한다. */
    int received = receive_child_command(fd, &command);
    if (received == 0 || (received == 1 && valid_shutdown(&command))) {
        status = EXIT_SUCCESS;
    }

cleanup:
    if (guardian_monitor_stop(&monitor) == -1) {
        status = EXIT_FAILURE;
    }
    if (log_fd >= 0 && close(log_fd) == -1) {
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
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sockets) == -1) {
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
}
