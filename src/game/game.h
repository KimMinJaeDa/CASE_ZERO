#ifndef CASE01_GAME_H
#define CASE01_GAME_H

#include <ncurses.h>
#include <stdbool.h>

/* Input timeout used by the house screen loop (milliseconds). */
#define GAME_INPUT_TIMEOUT_MS 100

/*
 * Process-level resources owned by the Game module.
 *
 * screen: the SCREEN created by newterm() in game_init(). GameContext owns it
 *         and game_shutdown() releases it with endwin() + delscreen().
 *         stdscr and all curses calls are valid only while ui_ready is true;
 *         they must not be used after game_shutdown().
 *
 * guardian_started / evidence_ready are reserved for the Guardian and
 * Evidence integration (docs/interfaces.md 12.1, 12.2). They stay false until
 * those APIs are connected.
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

/* Run the investigation shell with blocking input, then restore the game input timeout. */
int game_run_shell(const char *case_directory);

#endif
