#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE_EXTENDED 1
#include "game.h"

#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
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

    /*
     * 2. [Not connected] filesystem_prepare_case("data/case01") — interfaces.md 5.1.
     *    On failure the game exits.
     *
     * 3. [Not connected] guardian_start("data/case01/Evidence") — interfaces.md 3.1.
     *    This is the fork(); no thread exists yet, and the UI is not created.
     *    On failure print the error and exit before the UI (11.2); guardian_stop() is not called.
     *    On success set ctx->guardian_started = true.
     */

    /* 4. Signal handlers: after fork (child keeps defaults), before newterm (ncurses keeps ours). */
    if (signals_install() < 0) {
        game_shutdown(ctx);
        return -1;
    }
    ctx->signals_ready = true;

    /*
     * 5. [Not connected] evidence_init() — interfaces.md 4.1.
     *    On failure call game_shutdown(ctx) and return -1.
     *    On success set ctx->evidence_ready = true.
     *
     * 6. Evidence access stays disabled by default; no call is needed (interfaces.md 6.2 rule 1).
     *
     * 7. [Not connected] Create the Game Monitor Thread (A-22) with all signals
     *    blocked (interfaces.md 10.7). On failure call game_shutdown(ctx) and return -1.
     */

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

    /*
     * interfaces.md 12.2 order (v3.0 r3):
     * 1. [Not connected] shell_set_evidence_access(0)
     * 2. [Not connected] If the Game Monitor Thread was created: stop request (A-25),
     *    then pthread_join() (A-26), before guardian_stop().
     * 3. [Not connected] if (ctx->guardian_started) { guardian_stop(); ctx->guardian_started = false; }
     *    (also when Guardian is UNAVAILABLE)
     * 4. [Not connected] if (ctx->evidence_ready) { evidence_cleanup(); ctx->evidence_ready = false; }
     */

    /* 5. ncurses shutdown (endwin, delscreen). */
    ui_shutdown(ctx);

    /* Signal handlers stay installed; the process is about to exit. */
}

int game_quit_requested(void)
{
    return (int)quit_signal;
}

int game_run_shell(const char *case_directory)
{
    /* The shell reads lines with getnstr(), which needs blocking input. */
    timeout(-1);
    int result = shell_run(case_directory);
    timeout(GAME_INPUT_TIMEOUT_MS);
    /*
     * [Not connected] After shell_run() returns, apply any access revocation
     * (interfaces.md 10.8) and show queued Guardian events in HOME (10.5).
     * The main thread never calls guardian_poll_event(); the Game Monitor
     * Thread is the only receiver (7.7, 10.7).
     */
    return result;
}
