#ifndef CASE01_GAME_H
#define CASE01_GAME_H

#include <ncurses.h>
#include <stdbool.h>
#include <stddef.h>
#include "guardian.h"
#include "shell.h"

/* Input timeout used by the house screen loop (milliseconds). */
#define GAME_INPUT_TIMEOUT_MS 100

/* Case data root passed to filesystem_prepare_case() and shell_run() (interfaces.md 5.1, 6.1). */
#define GAME_CASE_DIRECTORY "data/case01"
/* Directory Guardian watches, passed to guardian_start() (interfaces.md 3.1, 12.1 step 3). */
#define GAME_EVIDENCE_DIRECTORY GAME_CASE_DIRECTORY "/Evidence"

/*
 * Process-level resources owned by the Game module.
 *
 * screen: the SCREEN created by newterm() in game_init(). GameContext owns it
 *         and game_shutdown() releases it with endwin() + delscreen().
 *         stdscr and all curses calls are valid only while ui_ready is true;
 *         they must not be used after game_shutdown().
 *
 * evidence_ready: evidence_init() succeeded; game_shutdown() calls
 *                 evidence_cleanup() once (docs/interfaces.md 12.1, 12.2).
 * guardian_started: guardian_start() succeeded; game_shutdown() calls
 *                   guardian_stop() once, after the monitor thread is joined.
 *                   Stays set (guardian_stop() is skipped) while the join
 *                   fails, so a repeated game_shutdown() retries both.
 *
 * The monitor thread needs no flag here: game_monitor_stop() knows whether
 * a thread is left to join (12.2 steps 2-3).
 */
typedef struct {
    SCREEN *screen;
    bool ui_ready;
    bool signals_ready;
    bool guardian_started;
    bool evidence_ready;
} GameContext;

/* Initialize the game process; return 0 on success, -1 after releasing partial resources. */
int game_init(GameContext *ctx);

/* Release resources in docs/interfaces.md 12.2 order; safe to call more than once. */
void game_shutdown(GameContext *ctx);

/* Return the signal number that requested termination, or 0 if none. */
int game_quit_requested(void);

/*
 * Run the investigation shell with the game's ShellHooks and blocking input,
 * then restore the game input timeout. Returns shell_run()'s enum ShellExit.
 */
enum ShellExit game_run_shell(const char *case_directory);

/*
 * Game Monitor Thread (A-22 to A-26, docs/interfaces.md 10.2-10.7).
 *
 * The thread is the only caller of guardian_submit_evidence(),
 * guardian_request_unlock(), guardian_request_log(), and guardian_poll_event()
 * in the Game Process. The main thread talks to it through one mutex-protected
 * shared state: the request slot, the reply slot, the event queue, the dropped
 * counter, the availability state, the log buffer, and the stop flag.
 *
 * game_init() starts it after guardian_start() (12.1 step 7), and
 * game_shutdown() joins it before guardian_stop() (12.2 steps 2-3).
 */

/* Reply wait limit for one request (10.3, decided). */
#define GAME_GUARDIAN_REPLY_TIMEOUT_MS 3000
/* Event queue capacity (10.5, decided). */
#define GAME_EVENT_QUEUE_CAP 32
/* guardian_poll_event() timeout per loop pass; bounds stop latency (10.7, A-internal). */
#define GAME_MONITOR_POLL_SLICE_MS 100
/* Main-thread condition-variable wait slice while a hook waits (10.3, A-internal). */
#define GAME_GUARDIAN_WAIT_SLICE_MS 50

/*
 * Start the Game Monitor Thread with every signal blocked in it (A-22).
 * Resets the shared state to READY with an empty slot and queue.
 * Call only on the main thread, after guardian_start() and before ncurses.
 * Returns 0 on success, -1 if it is already running or creation failed
 * (nothing is left running, unless the signal mask could not be restored and
 * the join then failed too; game_monitor_stop() retries that join).
 */
int game_monitor_start(void);

/*
 * Set the stop flag, wake the thread, and pthread_join() it (A-25, A-26).
 * Safe when the thread was never started or was already stopped (returns 0).
 * Returns -1 only if pthread_join() fails. Call before guardian_stop() (12.2).
 */
int game_monitor_stop(void);

/*
 * Main-thread requests (10.3). Each puts one request in the slot and waits up
 * to GAME_GUARDIAN_REPLY_TIMEOUT_MS for the matching reply.
 *
 * Returns 0 when the reply arrived and was copied to *reply; -1 when the
 * thread is not running, Guardian is UNAVAILABLE (already, or set during the
 * wait by a send failure, a protocol violation, or the timeout), or
 * game_quit_requested() became nonzero (the request is cancelled; not fatal).
 * 0 means only that Guardian answered: reply->value carries the judgment.
 *
 * game_guardian_register: reply is REGISTER_RESULT with the same evidence_id.
 *   evidence_id NULL, empty, or EVIDENCE_ID_MAX bytes or longer returns -1
 *   without IPC and without changing the availability state.
 * game_guardian_unlock:   reply is UNLOCK_RESULT.
 * game_guardian_log:      lines receives up to GUARDIAN_LOG_QUERY_MAX entries
 *   (oldest first), *count their number, and reply the LOG_END event.
 */
int game_guardian_register(const char *evidence_id, GuardianEvent *reply);
int game_guardian_unlock(GuardianEvent *reply);
int game_guardian_log(char lines[GUARDIAN_LOG_QUERY_MAX][GUARDIAN_MESSAGE_MAX],
                      size_t *count, GuardianEvent *reply);

/* Return true once Guardian is UNAVAILABLE (10.4); terminal for the session. */
bool game_guardian_unavailable(void);

/*
 * Return true once request_unlock received UNLOCK_RESULT(1) and turned
 * Evidence access on (10.6, A-19). Main thread only; kept for the session.
 */
bool game_guardian_authorized(void);

/* Main thread only: turn Evidence access off if Guardian is UNAVAILABLE (10.8). */
void game_guardian_apply_revocation(void);

/*
 * Pop the oldest queued FILE_CHANGED or ERROR event (10.5).
 * Returns 1 and writes *event, or 0 when the queue is empty (or event is NULL).
 */
int game_guardian_pop_event(GuardianEvent *event);

/*
 * Pop the oldest queued event whose type is `type` (GUARDIAN_EVENT_ERROR or
 * GUARDIAN_EVENT_FILE_CHANGED), leaving the others in order. Lets HOME show
 * ERROR before FILE_CHANGED (A-20). Returns 1 and writes *event, or 0.
 */
int game_guardian_pop_event_type(int type, GuardianEvent *event);

/* Return the number of events dropped by queue overflow since the last call, and reset it. */
unsigned long game_guardian_take_dropped(void);

#endif
