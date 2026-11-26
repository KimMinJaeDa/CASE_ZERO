#define _POSIX_C_SOURCE 200809L
#include "guardian.h"
#include "ipc.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s (errno=%d)\n", \
                __FILE__, __LINE__, #condition, errno); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum Fault { NONE, SHORT_PACKET, OVERSIZED_PACKET, NO_NUL, BAD_TYPE, BAD_FIELD,
             EMPTY_PACKET, SEND_FULL };
static enum Fault request_fault;
static enum Fault reply_fault;

ssize_t __real_send(int fd, const void *data, size_t size, int flags);

ssize_t __wrap_send(int fd, const void *data, size_t size, int flags)
{
    if (size != sizeof(GuardianMessage)) {
        return __real_send(fd, data, size, flags);
    }
    GuardianMessage message = *(const GuardianMessage *)data;
    if (message.type == MSG_UNLOCK_REQUEST ||
        message.type == MSG_REGISTER_EVIDENCE) {
        CHECK((flags & (MSG_NOSIGNAL | MSG_DONTWAIT)) ==
              (MSG_NOSIGNAL | MSG_DONTWAIT));
        CHECK((fcntl(fd, F_GETFD) & FD_CLOEXEC) != 0);
    }
    enum Fault fault = message.type == MSG_UNLOCK_REQUEST ? request_fault :
                       message.type == MSG_UNLOCK_RESULT ? reply_fault : NONE;
    unsigned char oversized[sizeof message + 1] = {0};
    switch (fault) {
    case NONE:
        return __real_send(fd, data, size, flags);
    case SEND_FULL:
        errno = EAGAIN;
        return -1;
    case EMPTY_PACKET:
        CHECK(__real_send(fd, data, 0, flags) == 0);
        return (ssize_t)size;
    case SHORT_PACKET:
        CHECK(__real_send(fd, data, size - 1, flags) == (ssize_t)size - 1);
        return (ssize_t)size;
    case OVERSIZED_PACKET:
        memcpy(oversized, data, size);
        CHECK(__real_send(fd, oversized, sizeof oversized, flags) ==
              (ssize_t)sizeof oversized);
        return (ssize_t)size;
    case NO_NUL:
        memset(message.data, 'x', sizeof message.data);
        break;
    case BAD_TYPE:
        message.type = MSG_START;
        break;
    case BAD_FIELD:
        message.evidence_id[1] = 'x';
        break;
    }
    return __real_send(fd, &message, size, flags);
}

static void check_register(const char *id, int accepted)
{
    GuardianEvent reply;
    CHECK(guardian_submit_evidence(id) == 0);
    CHECK(guardian_poll_event(1000, &reply) == 1);
    CHECK(reply.type == GUARDIAN_EVENT_REGISTER_RESULT);
    CHECK(reply.value == accepted);
    CHECK(strcmp(reply.evidence_id, id) == 0);
    if (!accepted) {
        CHECK(strcmp(reply.message, "증거로 인정되지 않음") == 0);
    }
}

static void check_unlock(int accepted)
{
    GuardianEvent reply;
    CHECK(guardian_request_unlock() == 0);
    CHECK(guardian_poll_event(1000, &reply) == 1);
    CHECK(reply.type == GUARDIAN_EVENT_UNLOCK_RESULT);
    CHECK(reply.value == accepted);
    CHECK(reply.evidence_id[0] == '\0');
}

static void check_invalid(void)
{
    GuardianEvent event;
    CHECK(guardian_request_unlock() == 0);
    CHECK(guardian_poll_event(1000, &event) == 1);
    CHECK(event.type == GUARDIAN_EVENT_ERROR);
    CHECK(event.value == GUARDIAN_ERR_INVALID_MESSAGE);
}

static void test_child_exit(void)
{
    FILE *children = fopen("/proc/thread-self/children", "r");
    CHECK(children != NULL);
    long child;
    CHECK(fscanf(children, "%ld", &child) == 1 && child > 0);
    CHECK(fclose(children) == 0);
    CHECK(kill((pid_t)child, SIGKILL) == 0);

    GuardianEvent event = { .type = GUARDIAN_EVENT_LOG_END, .value = 123 };
    CHECK(guardian_poll_event(1000, &event) == -1);
    CHECK(guardian_poll_event(-1, &event) == -1);
    CHECK(event.type == GUARDIAN_EVENT_LOG_END && event.value == 123);
    guardian_stop();
    CHECK(waitpid((pid_t)child, NULL, WNOHANG) == -1 && errno == ECHILD);
}

int main(void)
{
    CHECK(mkdir("watch", 0700) == 0);
    CHECK(guardian_request_unlock() == -1);
    CHECK(guardian_start("watch") == 0);

    GuardianEvent event = { .type = GUARDIAN_EVENT_LOG_END, .value = 123 };
    CHECK(guardian_poll_event(0, &event) == 0);
    CHECK(event.type == GUARDIAN_EVENT_LOG_END && event.value == 123);
    CHECK(guardian_poll_event(10, &event) == 0);
    CHECK(guardian_poll_event(0, NULL) == -1);
    CHECK(guardian_submit_evidence(NULL) == -1 && errno == EINVAL);
    CHECK(guardian_submit_evidence("") == -1 && errno == EINVAL);
    char too_long[EVIDENCE_ID_MAX + 1];
    memset(too_long, 'x', EVIDENCE_ID_MAX);
    too_long[EVIDENCE_ID_MAX] = '\0';
    CHECK(guardian_submit_evidence(too_long) == -1 && errno == EINVAL);

    check_unlock(0);
    check_register(EVIDENCE_ID_NONE, 0);
    check_register("UNKNOWN", 0);
    check_unlock(0);
    check_register(EVIDENCE_REQUIRED[0].id, 1);
    check_register(EVIDENCE_REQUIRED[0].id, 1);
    check_unlock(0);
    for (size_t index = 1; index < EVIDENCE_REQUIRED_COUNT; ++index) {
        check_register(EVIDENCE_REQUIRED[index].id, 1);
        check_unlock(index + 1 == EVIDENCE_REQUIRED_COUNT);
    }
    request_fault = SEND_FULL;
    CHECK(guardian_request_unlock() == -1 && errno == EAGAIN);
    request_fault = NONE;
    check_unlock(1);
    test_child_exit();
    puts("PASS: 0–3 evidence, duplicates, rejected IDs, echoed IDs, EAGAIN, EOF");

    for (enum Fault fault = SHORT_PACKET; fault <= EMPTY_PACKET; ++fault) {
        CHECK(guardian_start("watch") == 0);
        request_fault = fault;
        check_invalid();
        CHECK(guardian_poll_event(1000, &event) == -1);
        request_fault = NONE;
        guardian_stop();

        reply_fault = fault;
        CHECK(guardian_start("watch") == 0);
        check_invalid();
        CHECK(guardian_poll_event(0, &event) == 0);
        guardian_stop();
        reply_fault = NONE;
    }
    puts("PASS: invalid request and reply size, NUL, type and fields");

    CHECK(guardian_start("watch") == 0);
    check_unlock(0);
    guardian_stop();
    guardian_stop();
    puts("PASS: new session resets evidence and IPC receive state");
    return 0;
}
