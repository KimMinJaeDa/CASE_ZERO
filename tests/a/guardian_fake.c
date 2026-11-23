#define _POSIX_C_SOURCE 200809L
#include "guardian_fake.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ipc.h"

#define FAKE_QUEUE_MAX 256

static pthread_mutex_t fake_mutex = PTHREAD_MUTEX_INITIALIZER;
static GuardianEvent fake_queue[FAKE_QUEUE_MAX];
static size_t fake_head, fake_length;
static int fake_send_result, fake_poll_fail, fake_sends, fake_polls;
static FakeSendHook fake_hook;

static void lock(void) { if (pthread_mutex_lock(&fake_mutex) != 0) abort(); }
static void unlock(void) { if (pthread_mutex_unlock(&fake_mutex) != 0) abort(); }

void fake_reset(void)
{
    lock();
    fake_head = fake_length = 0;
    fake_send_result = 0;
    fake_poll_fail = 0;
    fake_sends = fake_polls = 0;
    fake_hook = NULL;
    unlock();
}

void fake_set_send_result(int result) { lock(); fake_send_result = result; unlock(); }
void fake_set_poll_result_fail(int fail) { lock(); fake_poll_fail = fail; unlock(); }
void fake_set_send_hook(FakeSendHook hook) { lock(); fake_hook = hook; unlock(); }
int fake_send_count(void) { lock(); int n = fake_sends; unlock(); return n; }
int fake_poll_count(void) { lock(); int n = fake_polls; unlock(); return n; }

void fake_push_event(int type, int value, const char *evidence_id, const char *message)
{
    GuardianEvent event;
    memset(&event, 0, sizeof(event));
    event.type = type;
    event.value = value;
    if (evidence_id != NULL) snprintf(event.evidence_id, sizeof(event.evidence_id), "%s", evidence_id);
    if (message != NULL) snprintf(event.message, sizeof(event.message), "%s", message);
    lock();
    if (fake_length == FAKE_QUEUE_MAX) abort();
    fake_queue[(fake_head + fake_length++) % FAKE_QUEUE_MAX] = event;
    unlock();
}

static int fake_send(int message_type, const char *evidence_id)
{
    lock();
    ++fake_sends;
    int result = fake_send_result;
    FakeSendHook hook = fake_hook;
    unlock();
    if (result == 0 && hook != NULL) hook(message_type, evidence_id);
    return result;
}

int guardian_start(const char *watch_path) { (void)watch_path; return 0; }
int guardian_submit_evidence(const char *evidence_id) { return fake_send(MSG_REGISTER_EVIDENCE, evidence_id); }
int guardian_request_unlock(void) { return fake_send(MSG_UNLOCK_REQUEST, NULL); }
int guardian_request_log(void) { return fake_send(MSG_LOG_REQUEST, NULL); }
void guardian_stop(void) {}

/* Returns a queued event at once, or sleeps for the timeout in 5 ms steps. */
int guardian_poll_event(int timeout_ms, GuardianEvent *event)
{
    if (event == NULL) return -1;
    int waited = 0;
    for (;;) {
        lock();
        ++fake_polls;
        if (fake_poll_fail) { unlock(); return -1; }
        if (fake_length > 0) {
            *event = fake_queue[fake_head];
            fake_head = (fake_head + 1) % FAKE_QUEUE_MAX;
            --fake_length;
            unlock();
            return 1;
        }
        unlock();
        if (timeout_ms >= 0 && waited >= timeout_ms) return 0;
        struct timespec step = { 0, 5 * 1000000L };
        nanosleep(&step, NULL);
        waited += 5;
    }
}
