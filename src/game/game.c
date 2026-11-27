#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE_EXTENDED 1
#include "game.h"

#include <errno.h>
#include <locale.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "evidence.h"
#include "filesystem.h"
#include "shell.h"

static volatile sig_atomic_t quit_signal = 0;

static void on_quit_signal(int signo)
{
    quit_signal = signo;
}

static int signals_install(void)
{
    static const int signals[] = { SIGINT, SIGTERM, SIGHUP };
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = on_quit_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0; /* no SA_RESTART: let blocking reads return early */

    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); ++i) {
        if (sigaction(signals[i], &action, NULL) < 0) {
            perror("sigaction");
            return -1;
        }
    }
    return 0;
}

static int ui_init(GameContext *ctx)
{
    SCREEN *screen = newterm(NULL, stdout, stdin);
    if (screen == NULL) {
        fprintf(stderr, "터미널 화면을 초기화할 수 없습니다. TERM 설정을 확인하세요.\n");
        return -1;
    }
    /* newterm() makes this SCREEN current, so stdscr now refers to it. */
    ctx->screen = screen;
    ctx->ui_ready = true;

    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);
    timeout(GAME_INPUT_TIMEOUT_MS);
    return 0;
}

static void ui_shutdown(GameContext *ctx)
{
    if (!ctx->ui_ready) return;
    endwin();
    delscreen(ctx->screen);
    ctx->screen = NULL;
    ctx->ui_ready = false;
}

int game_init(GameContext *ctx)
{
    if (ctx == NULL) return -1;

    /* Step numbers follow docs/interfaces.md 12.1 (v3.0 r3). */

    /* 1. Locale: no threads or child processes involved. */
    if (setlocale(LC_ALL, "") == NULL) {
        fprintf(stderr, "UTF-8 로케일을 활성화할 수 없습니다. LANG 설정을 확인하세요.\n");
        return -1;
    }

    /* 2. Story times on case files (interfaces.md 5.1), before Guardian watches them. */
    if (filesystem_prepare_case(GAME_CASE_DIRECTORY) < 0) {
        perror("filesystem_prepare_case");
        fprintf(stderr, "사건 데이터를 준비할 수 없습니다: %s\n", GAME_CASE_DIRECTORY);
        return -1;
    }

    /*
     * 3. Guardian Process (interfaces.md 3.1). This is the fork(): no thread
     *    exists yet, and the UI is not created. On failure exit before the UI
     *    (11.2); guardian_start() has already cleaned up, so guardian_stop()
     *    is not called.
     */
    if (guardian_start(GAME_EVIDENCE_DIRECTORY) < 0) {
        perror("guardian_start");
        fprintf(stderr, "Guardian을 시작할 수 없습니다: %s\n", GAME_EVIDENCE_DIRECTORY);
        return -1;
    }
    ctx->guardian_started = true;

    /* 4. Signal handlers: after fork (child keeps defaults), before newterm (ncurses keeps ours). */
    if (signals_install() < 0) {
        game_shutdown(ctx);
        return -1;
    }
    ctx->signals_ready = true;

    /* 5. Local evidence registry (interfaces.md 4.1). */
    if (evidence_init() < 0) {
        fprintf(stderr, "증거 관리 모듈을 초기화할 수 없습니다.\n");
        game_shutdown(ctx);
        return -1;
    }
    ctx->evidence_ready = true;

    /* 6. Evidence access stays disabled by default; no call is needed (interfaces.md 6.2 rule 1). */

    /*
     * 7. Game Monitor Thread (A-22), after the fork and with all signals
     *    blocked in it, so SIGINT/SIGTERM/SIGHUP reach the main thread (10.7).
     */
    if (game_monitor_start() < 0) {
        fprintf(stderr, "Guardian 감시 스레드를 시작할 수 없습니다.\n");
        game_shutdown(ctx);
        return -1;
    }

    /* 8. Terminal UI (ncurses). */
    if (ui_init(ctx) < 0) {
        game_shutdown(ctx);
        return -1;
    }
    return 0;
}

void game_shutdown(GameContext *ctx)
{
    if (ctx == NULL) return;

    /* interfaces.md 12.2 order (v3.0 r3). */

    /* 1. Evidence access off. 0 is always a valid argument, so it cannot fail. */
    (void)shell_set_evidence_access(0);

    /*
     * 2. Game Monitor Thread: stop request (A-25), then pthread_join() (A-26).
     *    It must be gone before guardian_stop() closes the socket it polls.
     *    Always called: it returns 0 when no thread is left, and -1 when the
     *    join failed, including inside a failed game_monitor_start(). The
     *    thread may then still be running: skip step 3. A later
     *    game_shutdown() retries the join.
     */
    bool monitor_joined = game_monitor_stop() == 0;
    if (!monitor_joined) {
        fprintf(stderr, "Guardian 감시 스레드를 종료할 수 없습니다.\n");
    }

    /*
     * 3. Guardian Process: SHUTDOWN, reap, SIGKILL after the timeout (C). Also when UNAVAILABLE.
     *    Only when no monitor thread is left. Otherwise guardian_started stays set
     *    for a retry; if the process exits first, the child sees EOF and exits (3.8 rule 3).
     */
    if (ctx->guardian_started && monitor_joined) {
        guardian_stop();
        ctx->guardian_started = false;
    }

    /* 4. Local evidence registry. */
    if (ctx->evidence_ready) {
        evidence_cleanup();
        ctx->evidence_ready = false;
    }

    /* 5. ncurses shutdown (endwin, delscreen). */
    ui_shutdown(ctx);

    /* Signal handlers stay installed; the process is about to exit. */
}

int game_quit_requested(void)
{
    return (int)quit_signal;
}

/*
 * ShellHooks (interfaces.md 6.6, 10.6). Hooks run on the main thread inside
 * shell_run() and never call curses; B prints the message.
 */

/* Copy text into the Shell's buffer, truncated at a UTF-8 character boundary. */
static void write_hook_message(char *message, size_t message_size, const char *text)
{
    if (message == NULL || message_size == 0) return;
    size_t length = strlen(text);
    if (length > message_size - 1) {
        length = message_size - 1;
        /* Back up over continuation bytes so no character is cut in half. */
        while (length > 0 && ((unsigned char)text[length] & 0xC0) == 0x80) --length;
    }
    memcpy(message, text, length);
    message[length] = '\0';
}

/*
 * A-19 (10.3, 10.6): the hooks send through the Game Monitor Thread and wait
 * for Guardian's reply. A 0 from guardian_submit_evidence() or
 * guardian_request_unlock() means only "sent"; the judgment is the value of
 * the REGISTER_RESULT / UNLOCK_RESULT that comes back.
 */

/* 10.4: Guardian is unavailable for the session; same wording as the HOME notice (A-12). */
static const char HOOK_GUARDIAN_RESTART[] = "Guardian과 연결이 끊겼습니다.\n게임을 다시 시작해 주세요.";
/* 10.6 request_unlock step 1: already authorized, no IPC. */
static const char HOOK_ALREADY_APPROVED[] = "Evidence 해제가 이미 승인되었습니다.";

/* Set only on the main thread, inside request_unlock, after UNLOCK_RESULT(1) (11.1 rule 1). */
static bool guardian_authorized = false;

static void monitor_mark_unavailable(void);

bool game_guardian_authorized(void)
{
    return guardian_authorized;
}

/*
 * FAILED path. A quit request (10.3) is not a Guardian fault and leaves the
 * message empty, because the Shell returns SHELL_EXIT_QUIT right away.
 * Otherwise Guardian is UNAVAILABLE (or the thread is not running): turn
 * access off here, inside the hook (10.8), and ask for a restart (10.4).
 */
static int hook_failed(char *message, size_t message_size)
{
    game_guardian_apply_revocation();
    write_hook_message(message, message_size,
                       game_quit_requested() != 0 ? "" : HOOK_GUARDIAN_RESTART);
    return SHELL_HOOK_FAILED;
}

/* Fatal condition found by the hook itself (10.6, 11.2): UNAVAILABLE, then FAILED. */
static int hook_fatal(char *message, size_t message_size)
{
    monitor_mark_unavailable();
    return hook_failed(message, message_size);
}

static int hook_submit_evidence(void *context, const char *evidence_id,
                                char *message, size_t message_size)
{
    (void)context;
    if (game_guardian_unavailable()) return hook_failed(message, message_size);

    GuardianEvent reply;
    if (game_guardian_register(evidence_id, &reply) != 0) return hook_failed(message, message_size);

    /* game_guardian_register() already checked the type and the echoed ID (10.2). */
    bool none = strcmp(evidence_id, EVIDENCE_ID_NONE) == 0;
    if (reply.value == 1 && !none) {
        write_hook_message(message, message_size, reply.message);
        return SHELL_HOOK_ACCEPTED;
    }
    if (reply.value == 0) {
        /* Non-fatal (11.2): one line with Guardian's judgment, "증거로 인정되지 않음". */
        write_hook_message(message, message_size, reply.message);
        return SHELL_HOOK_REFUSED;
    }
    /* value 1 for EVIDENCE_ID_NONE, or a value outside 0/1 (3.6): protocol violation. */
    return hook_fatal(message, message_size);
}

static int hook_request_unlock(void *context, char *message, size_t message_size)
{
    (void)context;
    /*
     * 10.6 order: 1. already approved -> ACCEPTED (no IPC), 2. UNAVAILABLE -> FAILED.
     * guardian_authorized records the approval; it does not mean access is on.
     * If Guardian is already UNAVAILABLE, access is still turned off here,
     * inside the hook (10.8, 11.1 rule 2).
     */
    if (guardian_authorized) {
        game_guardian_apply_revocation();
        write_hook_message(message, message_size, HOOK_ALREADY_APPROVED);
        return SHELL_HOOK_ACCEPTED;
    }
    if (game_guardian_unavailable()) return hook_failed(message, message_size);

    GuardianEvent reply;
    if (game_guardian_unlock(&reply) != 0) return hook_failed(message, message_size);

    if (reply.value == 1) {
        /* 1 is always a valid argument (6.2); a failure would leave access off. */
        if (shell_set_evidence_access(1) != 0) return hook_fatal(message, message_size);
        guardian_authorized = true;
        write_hook_message(message, message_size, reply.message);
        return SHELL_HOOK_ACCEPTED;
    }
    if (reply.value == 0) {
        int complete = evidence_is_complete();
        if (complete == 0) {
            /* Defensive (6.4): the automatic trigger only calls this when complete. */
            write_hook_message(message, message_size, reply.message);
            return SHELL_HOOK_REFUSED;
        }
        /* Denied although B's registry is complete: the stores disagree (11.2). */
        return hook_fatal(message, message_size);
    }
    return hook_fatal(message, message_size); /* value outside 0/1 (3.6) */
}

static int hook_quit_requested(void *context)
{
    (void)context;
    return game_quit_requested() != 0;
}

static const ShellHooks game_shell_hooks = {
    .context = NULL,
    .submit_evidence = hook_submit_evidence,
    .request_unlock = hook_request_unlock,
    .quit_requested = hook_quit_requested,
};

enum ShellExit game_run_shell(const char *case_directory)
{
    /* The shell reads lines with getnstr(), which needs blocking input (interfaces.md 6.1 rule 2). */
    timeout(-1);
    enum ShellExit result = (enum ShellExit)shell_run(case_directory, &game_shell_hooks);
    timeout(GAME_INPUT_TIMEOUT_MS);
    game_guardian_apply_revocation(); /* 10.8: right after shell_run() returns */
    /*
     * Queued Guardian events are shown by HOME (A-20, main.c) on its next
     * loop pass. The main thread never calls guardian_poll_event(); the Game
     * Monitor Thread is the only receiver (7.7, 10.7).
     */
    return result;
}

/*
 * Game Monitor Thread and its shared state (A-22 to A-26, interfaces.md 10.2-10.7).
 *
 * One mutex and one condition variable protect everything below except
 * `thread` and `cond_ready`, which only the main thread touches. Every state
 * change broadcasts, and every wait re-checks its predicate in a loop (A-24).
 * No guardian_*() call and no blocking wait other than pthread_cond_*wait()
 * is made while the mutex is held.
 */

enum MonitorSlotState {
    SLOT_EMPTY = 0,  /* no request */
    SLOT_PENDING,    /* main put a request; the thread has not sent it */
    SLOT_SENT,       /* the thread sent it and waits for the reply */
    SLOT_DONE,       /* the reply is in the reply slot */
    SLOT_CANCELLED   /* main gave up (quit, timeout, UNAVAILABLE); late replies are discarded */
};

enum MonitorRequestKind {
    REQUEST_REGISTER = 1,
    REQUEST_UNLOCK,
    REQUEST_LOG
};

static struct {
    pthread_mutex_t mutex;
    pthread_cond_t cond;          /* valid while cond_ready (main thread only) */
    bool cond_ready;
    pthread_t thread;             /* valid while running */
    bool running;                 /* created and not yet joined */
    bool stop;                    /* A-25 stop flag */
    bool unavailable;             /* 10.4: false = READY, true = UNAVAILABLE */
    enum MonitorSlotState slot;
    enum MonitorRequestKind kind;
    char evidence_id[EVIDENCE_ID_MAX];
    GuardianEvent reply;
    char log_lines[GUARDIAN_LOG_QUERY_MAX][GUARDIAN_MESSAGE_MAX];
    size_t log_count;
    GuardianEvent queue[GAME_EVENT_QUEUE_CAP];  /* oldest first */
    size_t queue_length;
    unsigned long dropped;
} monitor = { .mutex = PTHREAD_MUTEX_INITIALIZER };

/* Lock and unlock. Failure means a corrupted mutex, so stop rather than race. */
static void monitor_lock(void)
{
    int rc = pthread_mutex_lock(&monitor.mutex);
    if (rc != 0) {
        fprintf(stderr, "pthread_mutex_lock: %s\n", strerror(rc));
        abort();
    }
}

static void monitor_unlock(void)
{
    int rc = pthread_mutex_unlock(&monitor.mutex);
    if (rc != 0) {
        fprintf(stderr, "pthread_mutex_unlock: %s\n", strerror(rc));
        abort();
    }
}

/* Mutex held. pthread_cond_broadcast() cannot fail on an initialized condition. */
static void monitor_broadcast(void)
{
    (void)pthread_cond_broadcast(&monitor.cond);
}

/* Mutex held. 10.4: terminal for the session; either thread may set it. */
static void monitor_set_unavailable(void)
{
    monitor.unavailable = true;
    monitor_broadcast();
}

/* Main thread, mutex not held: a hook found a fatal condition in a reply (10.6). */
static void monitor_mark_unavailable(void)
{
    monitor_lock();
    monitor.unavailable = true;
    if (monitor.cond_ready) monitor_broadcast();
    monitor_unlock();
}

static long long monotonic_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) {
        perror("clock_gettime");
        abort();
    }
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/* 11.2: IPC and INVALID_MESSAGE are fatal, MONITOR and LOG are not. Unknown codes are treated as fatal. */
static bool error_is_fatal(int code)
{
    return code != GUARDIAN_ERR_MONITOR && code != GUARDIAN_ERR_LOG;
}

static bool event_is_fatal(const GuardianEvent *event)
{
    return event->type == GUARDIAN_EVENT_ERROR && error_is_fatal(event->value);
}

/*
 * Mutex held. 10.5: when full, drop the oldest non-fatal entry and count it.
 * At most one fatal entry exists (the thread stops polling after it), so a
 * full queue always holds a non-fatal entry to drop.
 */
static void queue_push(const GuardianEvent *event)
{
    if (monitor.queue_length == GAME_EVENT_QUEUE_CAP) {
        size_t victim = 0;
        while (victim < monitor.queue_length && event_is_fatal(&monitor.queue[victim])) ++victim;
        if (victim == monitor.queue_length) return; /* unreachable: see above */
        memmove(&monitor.queue[victim], &monitor.queue[victim + 1],
                (monitor.queue_length - victim - 1) * sizeof(monitor.queue[0]));
        --monitor.queue_length;
        ++monitor.dropped;
    }
    monitor.queue[monitor.queue_length++] = *event;
}

/* Mutex held. A reply type arrived (10.2, 10.7). */
static void handle_reply(const GuardianEvent *event)
{
    /* Reply to a request main already gave up on (quit): the session is ending. */
    if (monitor.slot == SLOT_CANCELLED) return;

    if (monitor.slot != SLOT_SENT) {
        monitor_set_unavailable(); /* reply with no request: protocol violation */
        return;
    }

    switch (monitor.kind) {
    case REQUEST_REGISTER:
        if (event->type != GUARDIAN_EVENT_REGISTER_RESULT ||
            strcmp(event->evidence_id, monitor.evidence_id) != 0) {
            monitor_set_unavailable();
            return;
        }
        break;
    case REQUEST_UNLOCK:
        if (event->type != GUARDIAN_EVENT_UNLOCK_RESULT) {
            monitor_set_unavailable();
            return;
        }
        break;
    case REQUEST_LOG:
        if (event->type == GUARDIAN_EVENT_LOG_ENTRY) {
            if (monitor.log_count == GUARDIAN_LOG_QUERY_MAX) {
                monitor_set_unavailable(); /* more than 3.4 allows */
                return;
            }
            memcpy(monitor.log_lines[monitor.log_count++], event->message, GUARDIAN_MESSAGE_MAX);
            return; /* collect until LOG_END */
        }
        /* 3.6, 7.4: LOG_END(n) carries the number of entries actually sent. */
        if (event->type != GUARDIAN_EVENT_LOG_END ||
            event->value < 0 || event->value > GUARDIAN_LOG_QUERY_MAX ||
            (size_t)event->value != monitor.log_count) {
            monitor_set_unavailable();
            return;
        }
        break;
    }

    monitor.reply = *event;
    monitor.slot = SLOT_DONE;
    monitor_broadcast();
}

/* Mutex held. One event from guardian_poll_event() (10.7). */
static void handle_event(const GuardianEvent *received)
{
    /* Guardian validates messages (7.5); terminate the strings anyway before using them. */
    GuardianEvent event = *received;
    event.evidence_id[EVIDENCE_ID_MAX - 1] = '\0';
    event.message[GUARDIAN_MESSAGE_MAX - 1] = '\0';

    switch (event.type) {
    case GUARDIAN_EVENT_REGISTER_RESULT:
    case GUARDIAN_EVENT_UNLOCK_RESULT:
    case GUARDIAN_EVENT_LOG_ENTRY:
    case GUARDIAN_EVENT_LOG_END:
        handle_reply(&event);
        break;
    case GUARDIAN_EVENT_FILE_CHANGED:
        queue_push(&event);
        monitor_broadcast();
        break;
    case GUARDIAN_EVENT_ERROR:
        if (error_is_fatal(event.value)) monitor.unavailable = true;
        queue_push(&event);
        monitor_broadcast();
        break;
    default:
        monitor_set_unavailable(); /* unknown event type: protocol violation */
        break;
    }
}

/* A-23 monitor loop (10.7). All signals are blocked in this thread (A-22). */
static void *game_monitor_main(void *argument)
{
    (void)argument;

    monitor_lock();
    while (!monitor.stop) {
        if (monitor.unavailable) {
            /* 10.4: no more guardian_*() calls; wait only for the stop request. */
            (void)pthread_cond_wait(&monitor.cond, &monitor.mutex);
            continue;
        }

        enum MonitorRequestKind kind = 0;
        char evidence_id[EVIDENCE_ID_MAX] = "";
        if (monitor.slot == SLOT_PENDING) {
            kind = monitor.kind;
            memcpy(evidence_id, monitor.evidence_id, sizeof(evidence_id));
            monitor.slot = SLOT_SENT;
            monitor_broadcast();
        }
        monitor_unlock();

        if (kind != 0) {
            int sent = -1;
            switch (kind) {
            case REQUEST_REGISTER: sent = guardian_submit_evidence(evidence_id); break;
            case REQUEST_UNLOCK:   sent = guardian_request_unlock(); break;
            case REQUEST_LOG:      sent = guardian_request_log(); break;
            }
            if (sent < 0) {
                monitor_lock();
                monitor_set_unavailable(); /* 10.6: a send failure is fatal */
                continue;
            }
            /*
             * 10.4: main may have timed out (UNAVAILABLE) or asked to stop while
             * the send ran. Check again before starting a new poll.
             */
            monitor_lock();
            if (monitor.stop || monitor.unavailable) continue;
            monitor_unlock();
        }

        GuardianEvent event;
        memset(&event, 0, sizeof(event));
        int polled = guardian_poll_event(GAME_MONITOR_POLL_SLICE_MS, &event);

        monitor_lock();
        if (polled < 0) {
            monitor_set_unavailable(); /* 11.2: Guardian exited or the socket failed */
        } else if (polled == 1) {
            handle_event(&event);
        }
    }
    monitor_unlock();
    return NULL;
}

int game_monitor_start(void)
{
    if (monitor.cond_ready) return -1; /* already running */

    pthread_condattr_t attributes;
    int rc = pthread_condattr_init(&attributes);
    if (rc != 0) {
        fprintf(stderr, "pthread_condattr_init: %s\n", strerror(rc));
        return -1;
    }
    rc = pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC);
    if (rc == 0) rc = pthread_cond_init(&monitor.cond, &attributes);
    (void)pthread_condattr_destroy(&attributes);
    if (rc != 0) {
        fprintf(stderr, "pthread_cond_init: %s\n", strerror(rc));
        return -1;
    }
    monitor.cond_ready = true;

    /* No other thread exists yet, but keep the locking rule anyway. */
    monitor_lock();
    monitor.running = false;
    monitor.stop = false;
    monitor.unavailable = false;
    monitor.slot = SLOT_EMPTY;
    monitor.log_count = 0;
    monitor.queue_length = 0;
    monitor.dropped = 0;
    monitor_unlock();

    /* A-22: block every signal around pthread_create() so the thread inherits a full mask. */
    sigset_t all_signals, previous;
    if (sigfillset(&all_signals) < 0) {
        perror("sigfillset");
        goto fail_cond;
    }
    rc = pthread_sigmask(SIG_SETMASK, &all_signals, &previous);
    if (rc != 0) {
        fprintf(stderr, "pthread_sigmask: %s\n", strerror(rc));
        goto fail_cond;
    }

    rc = pthread_create(&monitor.thread, NULL, game_monitor_main, NULL);
    int create_rc = rc;
    int restore_rc = pthread_sigmask(SIG_SETMASK, &previous, NULL);

    if (create_rc != 0) {
        fprintf(stderr, "pthread_create: %s\n", strerror(create_rc));
        if (restore_rc != 0) fprintf(stderr, "pthread_sigmask: %s\n", strerror(restore_rc));
        goto fail_cond;
    }
    monitor_lock();
    monitor.running = true;
    monitor_unlock();

    if (restore_rc != 0) {
        /* The main thread would no longer receive SIGINT/SIGTERM/SIGHUP; undo the start. */
        fprintf(stderr, "pthread_sigmask: %s\n", strerror(restore_rc));
        (void)game_monitor_stop();
        return -1;
    }
    return 0;

fail_cond:
    (void)pthread_cond_destroy(&monitor.cond);
    monitor.cond_ready = false;
    return -1;
}

int game_monitor_stop(void)
{
    if (!monitor.cond_ready) return 0; /* never started, or already stopped */

    monitor_lock();
    bool running = monitor.running;
    monitor.stop = true;
    monitor_broadcast();
    monitor_unlock();

    if (running) {
        int rc = pthread_join(monitor.thread, NULL);
        if (rc != 0) {
            fprintf(stderr, "pthread_join: %s\n", strerror(rc));
            return -1; /* the thread may still use the condition variable; keep it */
        }
        monitor_lock();
        monitor.running = false;
        monitor_unlock();
    }

    (void)pthread_cond_destroy(&monitor.cond);
    monitor.cond_ready = false;
    return 0;
}

/*
 * 10.3 on the main thread: put one request in the slot and wait for the reply
 * in GAME_GUARDIAN_WAIT_SLICE_MS slices, so a quit request is noticed quickly.
 * On success the reply (and, for a log query, the collected lines) is copied out.
 */
static int request_and_wait(enum MonitorRequestKind kind, const char *evidence_id,
                            GuardianEvent *reply,
                            char lines[GUARDIAN_LOG_QUERY_MAX][GUARDIAN_MESSAGE_MAX],
                            size_t *count)
{
    if (!monitor.cond_ready) return -1;

    monitor_lock();
    if (!monitor.running || monitor.stop || monitor.unavailable) {
        monitor_unlock();
        return -1;
    }
    if (monitor.slot == SLOT_PENDING || monitor.slot == SLOT_SENT) {
        monitor_unlock(); /* 10.2: one outstanding request; a caller bug, not a Guardian fault */
        return -1;
    }

    monitor.kind = kind;
    memset(monitor.evidence_id, 0, sizeof(monitor.evidence_id));
    if (evidence_id != NULL) memcpy(monitor.evidence_id, evidence_id, strlen(evidence_id));
    monitor.log_count = 0;
    monitor.slot = SLOT_PENDING;
    monitor_broadcast();

    long long deadline = monotonic_ms() + GAME_GUARDIAN_REPLY_TIMEOUT_MS;
    int result = -1;
    for (;;) {
        if (monitor.slot == SLOT_DONE) {
            if (reply != NULL) *reply = monitor.reply;
            if (lines != NULL && count != NULL) {
                memcpy(lines, monitor.log_lines, monitor.log_count * sizeof(monitor.log_lines[0]));
                *count = monitor.log_count;
            }
            monitor.slot = SLOT_EMPTY;
            result = 0;
            break;
        }
        if (monitor.unavailable) {
            monitor.slot = SLOT_CANCELLED;
            break;
        }
        if (game_quit_requested() != 0) {
            monitor.slot = SLOT_CANCELLED; /* not fatal: the Shell will see quit_requested */
            break;
        }
        long long now = monotonic_ms();
        if (now >= deadline) {
            monitor.slot = SLOT_CANCELLED;
            monitor_set_unavailable(); /* 11.2: reply timeout is fatal */
            break;
        }

        long long wake = now + GAME_GUARDIAN_WAIT_SLICE_MS;
        if (wake > deadline) wake = deadline;
        struct timespec until = { .tv_sec = (time_t)(wake / 1000),
                                  .tv_nsec = (long)(wake % 1000) * 1000000L };
        int rc = pthread_cond_timedwait(&monitor.cond, &monitor.mutex, &until);
        if (rc != 0 && rc != ETIMEDOUT) {
            fprintf(stderr, "pthread_cond_timedwait: %s\n", strerror(rc));
            abort();
        }
    }
    monitor_broadcast();
    monitor_unlock();
    return result;
}

int game_guardian_register(const char *evidence_id, GuardianEvent *reply)
{
    if (evidence_id == NULL || evidence_id[0] == '\0' ||
        strlen(evidence_id) >= EVIDENCE_ID_MAX) {
        return -1;
    }
    return request_and_wait(REQUEST_REGISTER, evidence_id, reply, NULL, NULL);
}

int game_guardian_unlock(GuardianEvent *reply)
{
    return request_and_wait(REQUEST_UNLOCK, NULL, reply, NULL, NULL);
}

int game_guardian_log(char lines[GUARDIAN_LOG_QUERY_MAX][GUARDIAN_MESSAGE_MAX],
                      size_t *count, GuardianEvent *reply)
{
    if (lines == NULL || count == NULL) return -1;
    *count = 0;
    return request_and_wait(REQUEST_LOG, NULL, reply, lines, count);
}

bool game_guardian_unavailable(void)
{
    monitor_lock();
    bool unavailable = monitor.unavailable;
    monitor_unlock();
    return unavailable;
}

void game_guardian_apply_revocation(void)
{
    /* 0 is always a valid argument, so it cannot fail. */
    if (game_guardian_unavailable()) (void)shell_set_evidence_access(0);
}

int game_guardian_pop_event(GuardianEvent *event)
{
    if (event == NULL) return 0;
    monitor_lock();
    int popped = 0;
    if (monitor.queue_length > 0) {
        *event = monitor.queue[0];
        memmove(&monitor.queue[0], &monitor.queue[1],
                (monitor.queue_length - 1) * sizeof(monitor.queue[0]));
        --monitor.queue_length;
        popped = 1;
    }
    monitor_unlock();
    return popped;
}

int game_guardian_pop_event_type(int type, GuardianEvent *event)
{
    if (event == NULL) return 0;
    monitor_lock();
    int popped = 0;
    for (size_t i = 0; i < monitor.queue_length; ++i) {
        if (monitor.queue[i].type != type) continue;
        *event = monitor.queue[i];
        memmove(&monitor.queue[i], &monitor.queue[i + 1],
                (monitor.queue_length - i - 1) * sizeof(monitor.queue[0]));
        --monitor.queue_length;
        popped = 1;
        break;
    }
    monitor_unlock();
    return popped;
}

unsigned long game_guardian_take_dropped(void)
{
    monitor_lock();
    unsigned long dropped = monitor.dropped;
    monitor.dropped = 0;
    monitor_unlock();
    return dropped;
}
