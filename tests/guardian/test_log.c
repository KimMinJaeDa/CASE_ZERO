#define _POSIX_C_SOURCE 200809L
#include "guardian.h"
#include "../../src/filesystem/filesystem.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s (errno=%d)\n", \
                __FILE__, __LINE__, #condition, errno); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum WriteFault { WRITE_NORMAL, FAIL_START, FAIL_DENIALS };
static enum WriteFault write_fault;
static unsigned denial_writes;

ssize_t __real_write(int fd, const void *data, size_t count);

ssize_t __wrap_write(int fd, const void *data, size_t count)
{
    const char *bytes = data;
    if (count >= 28 && bytes[0] == '[' && bytes[20] == ']') {
        if (write_fault == FAIL_START && memcmp(bytes + 22, "START ", 6) == 0) {
            errno = ENOSPC;
            return -1;
        }
        if (write_fault == FAIL_DENIALS && count >= 36 && memcmp(bytes + 22, "UNLOCK_DENIED ", 14) == 0) {
            ++denial_writes;
            if (denial_writes != 3) {
                errno = ENOSPC;
                return -1;
            }
        }
    }
    return __real_write(fd, data, count);
}

static GuardianEvent next_event(int type, int value)
{
    GuardianEvent event;
    CHECK(guardian_poll_event(1500, &event) == 1);
    CHECK(event.type == type && event.value == value);
    return event;
}

static void unlock(int approved)
{
    CHECK(guardian_request_unlock() == 0);
    next_event(GUARDIAN_EVENT_UNLOCK_RESULT, approved);
}

static void register_id(const char *id, int accepted)
{
    CHECK(guardian_submit_evidence(id) == 0);
    GuardianEvent event = next_event(GUARDIAN_EVENT_REGISTER_RESULT, accepted);
    CHECK(strcmp(event.evidence_id, id) == 0);
}

static size_t query_lines(char lines[GUARDIAN_LOG_QUERY_MAX][GUARDIAN_MESSAGE_MAX])
{
    CHECK(guardian_request_log() == 0);
    for (size_t count = 0; count <= GUARDIAN_LOG_QUERY_MAX; ++count) {
        GuardianEvent event;
        CHECK(guardian_poll_event(1500, &event) == 1);
        CHECK(event.evidence_id[0] == '\0');
        if (event.type == GUARDIAN_EVENT_LOG_END) {
            CHECK(event.value == (int)count && event.message[0] == '\0');
            return count;
        }
        CHECK(count < GUARDIAN_LOG_QUERY_MAX);
        CHECK(event.type == GUARDIAN_EVENT_LOG_ENTRY && event.value == 0);
        CHECK(strchr(event.message, '\n') == NULL);
        memcpy(lines[count], event.message, sizeof event.message);
    }
    CHECK(!"LOG_END");
    return 0;
}

static void timestamp(time_t now, char text[22])
{
    struct tm kst;
    now += FILESYSTEM_KST_OFFSET_SECONDS;
    CHECK(gmtime_r(&now, &kst) != NULL);
    CHECK(strftime(text, 22, "[%Y-%m-%d %H:%M:%S]", &kst) == 21);
}

static void expect_file_change(int expected, const char *path)
{
    GuardianEvent event = next_event(GUARDIAN_EVENT_FILE_CHANGED, expected);
    CHECK(strcmp(event.message, path) == 0);
}

static void compare_file(size_t skip, size_t expected_count,
                         char lines[GUARDIAN_LOG_QUERY_MAX][GUARDIAN_MESSAGE_MAX])
{
    FILE *file = fopen("logs/guardian.log", "r");
    CHECK(file != NULL);
    char line[GUARDIAN_MESSAGE_MAX + 1];
    for (size_t index = 0; index < skip; ++index) {
        CHECK(fgets(line, sizeof line, file) != NULL);
        CHECK(strchr(line, '\n') != NULL);
    }
    for (size_t index = 0; index < expected_count; ++index) {
        CHECK(fgets(line, sizeof line, file) != NULL);
        size_t length = strlen(line);
        CHECK(length > 0 && line[length - 1] == '\n');
        line[length - 1] = '\0';
        CHECK(strcmp(lines[index], line) == 0);
    }
    CHECK(fgetc(file) == EOF && feof(file));
    CHECK(fclose(file) == 0);
}

int main(void)
{
    CHECK(setenv("TZ", "UTC", 1) == 0);
    tzset();
    CHECK(mkdir("watch", 0700) == 0);
    CHECK(guardian_request_log() == -1);
    time_t before = time(NULL);
    CHECK(before != (time_t)-1);
    CHECK(guardian_start("watch") == 0);
    time_t after = time(NULL);
    CHECK(after != (time_t)-1);

    unlock(0);
    register_id(EVIDENCE_ID_NONE, 0);
    unlock(0);
    for (size_t index = 0; index < EVIDENCE_REQUIRED_COUNT; ++index) {
        register_id(EVIDENCE_REQUIRED[index].id, 1);
    }
    unlock(1);

    const char *name = "한글\n파일";
    const char *path = "watch/한글\n파일";
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    CHECK(fd >= 0);
    expect_file_change(GUARDIAN_FILE_CREATED, name);
    CHECK(write(fd, "x", 1) == 1);
    expect_file_change(GUARDIAN_FILE_MODIFIED, name);
    CHECK(close(fd) == 0);
    CHECK(unlink(path) == 0);
    expect_file_change(GUARDIAN_FILE_DELETED, name);
    CHECK(rename("watch", "moved") == 0);
    next_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_MONITOR);

    char lines[GUARDIAN_LOG_QUERY_MAX][GUARDIAN_MESSAGE_MAX];
    CHECK(query_lines(lines) == 12);
    char first[22], last[22];
    timestamp(before, first);
    timestamp(after, last);
    CHECK(strncmp(lines[0], first, 21) >= 0 && strncmp(lines[0], last, 21) <= 0);
    CHECK(strstr(lines[0], "START watch") != NULL);
    CHECK(strstr(lines[1], "UNLOCK_DENIED Evidence failures=1") != NULL);
    CHECK(strstr(lines[2], "REGISTER_REJECTED") != NULL);
    CHECK(strstr(lines[3], "UNLOCK_DENIED Evidence failures=2") != NULL);
    CHECK(strstr(lines[4], "REGISTER_ACCEPTED") != NULL);
    CHECK(strstr(lines[7], "UNLOCK_APPROVED") != NULL);
    CHECK(strstr(lines[8], "FILE_CREATED 한글 파일") != NULL);
    CHECK(strstr(lines[9], "FILE_MODIFIED 한글 파일") != NULL);
    CHECK(strstr(lines[10], "FILE_DELETED 한글 파일") != NULL);
    CHECK(strstr(lines[11], "ERROR") != NULL);
    compare_file(0, 12, lines);
    puts("PASS: KST, events, failure counts, live file and IPC byte equality");

    const size_t extra_entries = 200; /* 파일 끝의 제한된 읽기 범위를 넘어가게 한다. */
    for (size_t index = 0; index < extra_entries; ++index) {
        register_id(EVIDENCE_REQUIRED[index % EVIDENCE_REQUIRED_COUNT].id, 1);
    }
    CHECK(query_lines(lines) == GUARDIAN_LOG_QUERY_MAX);
    for (size_t index = 0; index < GUARDIAN_LOG_QUERY_MAX; ++index) {
        CHECK(strstr(lines[index], "REGISTER_ACCEPTED") != NULL);
        CHECK(strstr(lines[index], EVIDENCE_REQUIRED[(extra_entries - GUARDIAN_LOG_QUERY_MAX + index) %
                                       EVIDENCE_REQUIRED_COUNT].title) != NULL);
    }
    guardian_stop();

    FILE *file = fopen("logs/guardian.log", "r");
    CHECK(file != NULL);
    char line[GUARDIAN_MESSAGE_MAX + 1], final[sizeof line] = {0};
    while (fgets(line, sizeof line, file) != NULL) {
        strcpy(final, line);
    }
    CHECK(feof(file) && strstr(final, "STOP ") != NULL);
    CHECK(fclose(file) == 0);
    CHECK(rename("moved", "watch") == 0);
    puts("PASS: recent 64, exact LOG_END, stop logged");

    CHECK(guardian_start("watch") == 0);
    CHECK(query_lines(lines) == GUARDIAN_LOG_QUERY_MAX);
    CHECK(strstr(lines[GUARDIAN_LOG_QUERY_MAX - 2], "STOP ") != NULL);
    CHECK(strstr(lines[GUARDIAN_LOG_QUERY_MAX - 1], "START watch") != NULL);
    size_t skip = 12 + extra_entries + 2 - GUARDIAN_LOG_QUERY_MAX;
    compare_file(skip, GUARDIAN_LOG_QUERY_MAX, lines);

    unlock(0);
    CHECK(query_lines(lines) == GUARDIAN_LOG_QUERY_MAX);
    CHECK(strstr(lines[GUARDIAN_LOG_QUERY_MAX - 1],
                 "UNLOCK_DENIED Evidence failures=1") != NULL);
    compare_file(skip + 1, GUARDIAN_LOG_QUERY_MAX, lines);
    guardian_stop();
    puts("PASS: restart keeps prior log order and resets unlock failures");

    write_fault = FAIL_START;
    CHECK(guardian_start("watch") == -1);
    write_fault = FAIL_DENIALS;
    CHECK(guardian_start("watch") == 0);
    unlock(0);
    next_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_LOG);
    unlock(0);
    GuardianEvent idle;
    CHECK(guardian_poll_event(100, &idle) == 0);
    unlock(0);
    unlock(0);
    next_event(GUARDIAN_EVENT_ERROR, GUARDIAN_ERR_LOG);
    register_id(EVIDENCE_REQUIRED[0].id, 1);
    guardian_stop();
    puts("PASS: startup write failure, nonfatal runtime errors, recovery and repeat failure");
    return 0;
}
