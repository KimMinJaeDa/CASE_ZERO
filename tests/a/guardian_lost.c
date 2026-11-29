/*
 * Guardian double for the A-05, A-12 test (clock_notice_test.sh): the game runs normally until
 * the file named by CASE01_LOST_FILE exists, and then guardian_poll_event()
 * returns -1, as if the Guardian Process had exited (interfaces.md 3.5).
 * With CASE01_ACCESS=1, Evidence access starts enabled (--wrap=evidence_init),
 * so the test can see it revoked. Built only by tests/a/Makefile.
 *
 * A8: when the file named by CASE01_EVENTS_FILE exists, it is read and
 * removed, and each line becomes one event returned by guardian_poll_event():
 *   ERROR <code>          GUARDIAN_EVENT_ERROR with that GuardianErrorCode
 *   FILE <change> <path>  GUARDIAN_EVENT_FILE_CHANGED with that GuardianFileChange
 * The test writes it with a temporary name and renames it into place.
 */
#define _POSIX_C_SOURCE 200809L
#include "guardian.h"
#include "shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int __real_evidence_init(void);
int __wrap_evidence_init(void);

int __wrap_evidence_init(void)
{
    const char *access_on = getenv("CASE01_ACCESS");
    if (access_on != NULL && strcmp(access_on, "1") == 0 && shell_set_evidence_access(1) != 0) return -1;
    return __real_evidence_init();
}

int guardian_start(const char *watch_path) { (void)watch_path; return 0; }
int guardian_submit_evidence(const char *evidence_id) { (void)evidence_id; return -1; }
int guardian_request_unlock(void) { return -1; }
int guardian_request_log(void) { return -1; }
void guardian_stop(void) {}

#define SCRIPT_MAX 128
static GuardianEvent script[SCRIPT_MAX];
static int script_length = 0, script_next = 0;

/* Load CASE01_EVENTS_FILE once it exists; called only by the monitor thread. */
static void load_script(void)
{
    const char *path = getenv("CASE01_EVENTS_FILE");
    if (path == NULL || script_next < script_length) return;
    FILE *file = fopen(path, "r");
    if (file == NULL) return;
    script_length = script_next = 0;
    char line[256];
    while (script_length < SCRIPT_MAX && fgets(line, sizeof line, file) != NULL) {
        GuardianEvent *event = &script[script_length];
        memset(event, 0, sizeof *event);
        int value;
        char name[GUARDIAN_MESSAGE_MAX];
        if (sscanf(line, "ERROR %d", &value) == 1) {
            event->type = GUARDIAN_EVENT_ERROR;
            event->value = value;
            snprintf(event->message, sizeof event->message, "test error %d", value);
        } else if (sscanf(line, "FILE %d %127s", &value, name) == 2) {
            event->type = GUARDIAN_EVENT_FILE_CHANGED;
            event->value = value;
            snprintf(event->message, sizeof event->message, "%s", name);
        } else {
            continue;
        }
        ++script_length;
    }
    fclose(file);
    unlink(path);
}

int guardian_poll_event(int timeout_ms, GuardianEvent *event)
{
    const char *lost = getenv("CASE01_LOST_FILE");
    if (event == NULL) return -1;
    if (lost != NULL && access(lost, F_OK) == 0) return -1;
    load_script();
    if (script_next < script_length) {
        *event = script[script_next++];
        return 1;
    }
    struct timespec delay = { timeout_ms / 1000, (long)(timeout_ms % 1000) * 1000000L };
    nanosleep(&delay, NULL);
    return 0;
}
