#define _XOPEN_SOURCE_EXTENDED 1
#include <locale.h>
#include <ncurses.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "evidence.h"
#include "game.h"

/*
 * A-09: game states (docs/development.md 4.4). HOME, INVESTIGATION and SHELL
 * have a screen and input today. The others are reserved for A-14 to A-16.
 */
enum GameState {
    STATE_HOME,               /* house exploration, investigation messages */
    STATE_INVESTIGATION,      /* investigation notebook (A-13) */
    STATE_SHELL,              /* shell_run() is running */
    STATE_ACCUSATION,         /* suspect selection (A-14), not implemented */
    STATE_ENDING_CLOSED,      /* CASE CLOSED (A-16), not implemented */
    STATE_ENDING_UNRESOLVED,  /* CASE UNRESOLVED (A-16), not implemented */
    STATE_COUNT
};
enum Object {
    /* 현관 */
    OBJ_DOORLOCK, OBJ_SHOE_CABINET, OBJ_UMBRELLA_STAND, OBJ_DOORMAT,
    /* 주방 */
    OBJ_FRIDGE, OBJ_SINK, OBJ_DISH_RACK, OBJ_COFFEE_BAG, OBJ_KITCHEN_CABINET,
    OBJ_KITCHEN_TRASH,
    /* 침실 */
    OBJ_BED, OBJ_PHOTO_FRAME, OBJ_CLOCK, OBJ_WARDROBE, OBJ_LAUNDRY_BASKET, OBJ_WINDOW,
    /* 작업실 */
    OBJ_COMPUTER, OBJ_DESK_DRAWER, OBJ_COFFEE_CUP, OBJ_CHAIR, OBJ_PRINTER, OBJ_OFFICE_TRASH,
    /* 거실 */
    OBJ_BOOKSHELF,
    OBJECT_COUNT
};

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Minimum terminal size and the bottom UI rows below the map (map rows 1-24, row 26 blank). */
#define SCREEN_MIN_COLS 100
#define SCREEN_MIN_ROWS 30
#define ROW_CONTROLS 25
#define ROW_MESSAGE_1 27
#define ROW_MESSAGE_2 28
#define ROW_CLOSE_HINT 29

/* Map geometry uses absolute screen coordinates: x = column, y = row. */
typedef struct {
    int x, y;
    int width, height;
} Rect;

/*
 * A room is a rectangle whose outline is wall. Rooms may share wall lines.
 * The label is drawn at (label_x, label_y), on the floor or on a wall line.
 */
typedef struct {
    const wchar_t *label;
    int label_x, label_y;
    Rect rect;
} Room;

/*
 * A doorway is a gap in a wall line. Doors are kept in one list for the whole
 * house, so a gap in a wall shared by two rooms opens it for both rooms.
 */
enum DoorAxis { DOOR_VERTICAL, DOOR_HORIZONTAL };

typedef struct {
    int x, y;
    int length;
    enum DoorAxis axis;  /* VERTICAL: cells (x, y .. y+length-1); HORIZONTAL: (x .. x+length-1, y) */
} Door;

/* The house outline; every cell outside it is blocked. */
static const Rect house = { 1, 1, 98, 24 };

/* Labels sit on the outer wall next to each room. */
static const Room rooms[] = {
    { L"[ 주방 ]",   3,  1, {  1,  1, 30, 17 } },
    { L"[ 현관 ]",  20, 24, {  1, 17, 30,  8 } },
    { L"[ 침실 ]",  33,  1, { 30,  1, 35, 13 } },
    { L"[ 작업실 ]", 67,  1, { 64,  1, 35, 13 } },
    { L"[ 거실 ]",  44, 24, { 30, 13, 69, 12 } },
};

/* Every room opens onto 거실. 작업실 is the deepest room, farthest from 현관. */
static const Door doors[] = {
    { 30, 14, 3, DOOR_VERTICAL },    /* 주방 - 거실 */
    { 30, 19, 3, DOOR_VERTICAL },    /* 현관 - 거실 */
    { 45, 13, 4, DOOR_HORIZONTAL },  /* 침실 - 거실 */
    { 88, 13, 4, DOOR_HORIZONTAL },  /* 작업실 - 거실 */
};

/*
 * Objects block movement over their whole rectangle, and every object can be
 * investigated with E (A-05, A-06). width is the display width in terminal
 * columns: a Korean character takes two columns.
 */
typedef struct {
    int x, y;
    int width, height;
    const wchar_t *name;
    const wchar_t *message_line1;
    const wchar_t *message_line2;
    const wchar_t *const *art;  /* height rows, each exactly width columns wide */
} Interactable;

static const wchar_t *const art_doorlock[] = { L"[도어락]" };
static const wchar_t *const art_shoe_cabinet[] = { L"+------+", L"|신발장|", L"+------+" };
static const wchar_t *const art_umbrella_stand[] = { L"[우산꽂이]" };
static const wchar_t *const art_doormat[] = { L"[매트]" };
static const wchar_t *const art_fridge[] = { L"+------+", L"|냉장고|", L"|      |", L"+------+" };
static const wchar_t *const art_sink[] = { L"+------+", L"|싱크대|", L"+------+" };
static const wchar_t *const art_dish_rack[] = { L"+------+", L"|건조대|", L"+------+" };
static const wchar_t *const art_coffee_bag[] = { L"[원두 봉투]" };
static const wchar_t *const art_kitchen_cabinet[] = { L"+------+", L"|수납장|", L"+------+" };
static const wchar_t *const art_trash[] = { L"[쓰레기통]" };
static const wchar_t *const art_bed[] = {
    L"+-----------+", L"|  _______  |", L"| |  침대 | |", L"| |_______| |", L"+-----------+"
};
static const wchar_t *const art_photo_frame[] = { L"[액자]" };
static const wchar_t *const art_clock[] = { L"[시계]" };
static const wchar_t *const art_wardrobe[] = {
    L"+-------+", L"|  옷장 |", L"|  |||  |", L"|  |||  |", L"+-------+"
};
static const wchar_t *const art_laundry_basket[] = { L"[빨래 바구니]" };
static const wchar_t *const art_window[] = { L"[======]" };
static const wchar_t *const art_computer[] = {
    L"+------------+", L"|  +------+  |", L"|  |컴퓨터|  |", L"|  +------+  |",
    L"+------------+", L"      ||      ", L"   ___||___   "
};
static const wchar_t *const art_desk_drawer[] = { L"[서랍]" };
static const wchar_t *const art_coffee_cup[] = { L"[커피잔]" };
static const wchar_t *const art_chair[] = { L"[의자]" };
static const wchar_t *const art_printer[] = { L"+------+", L"|프린터|", L"+------+" };
static const wchar_t *const art_bookshelf[] = {
    L"+--------------+", L"|     책장     |", L"+--------------+"
};

/* x, y, width, height, name, message line 1, message line 2, art */
static const Interactable objects[OBJECT_COUNT] = {
    /* 현관 */
    [OBJ_DOORLOCK]        = { 10, 24,  8, 1, L"현관문 도어락", L"현관문의 스마트 도어락이다.", L"", art_doorlock },
    [OBJ_SHOE_CABINET]    = {  2, 18,  8, 3, L"신발장", L"평범한 신발장이다. 특별한 것은 없는 것 같다.", L"", art_shoe_cabinet },
    [OBJ_UMBRELLA_STAND]  = { 19, 18, 10, 1, L"우산꽂이", L"평범한 우산꽂이다. 특별한 것은 없는 것 같다.", L"", art_umbrella_stand },
    [OBJ_DOORMAT]         = { 20, 23,  6, 1, L"현관 매트", L"평범한 현관 매트다. 특별한 것은 없는 것 같다.", L"", art_doormat },
    /* 주방 */
    [OBJ_FRIDGE]          = {  2,  2,  8, 4, L"냉장고", L"일반 식료품과 음료만 들어 있다.", L"", art_fridge },
    [OBJ_SINK]            = { 11,  2,  8, 3, L"싱크대", L"평범한 싱크대다. 특별한 것은 없는 것 같다.", L"", art_sink },
    [OBJ_DISH_RACK]       = { 21,  2,  8, 3, L"식기 건조대", L"평범한 식기 건조대다. 특별한 것은 없는 것 같다.", L"", art_dish_rack },
    [OBJ_COFFEE_BAG]      = {  2,  8, 11, 1, L"원두 봉투", L"이미 개봉해 사용한 원두 봉투다.", L"", art_coffee_bag },
    [OBJ_KITCHEN_CABINET] = {  2,  9,  8, 3, L"수납장", L"평범한 수납장이다. 특별한 것은 없는 것 같다.", L"", art_kitchen_cabinet },
    [OBJ_KITCHEN_TRASH]   = {  2, 16, 10, 1, L"주방 쓰레기통", L"11월 13일 원두 구매 영수증이 있다.", L"구매자 이름은 적혀 있지 않다.", art_trash },
    /* 침실 */
    [OBJ_BED]             = { 32,  2, 13, 5, L"침대", L"평범한 침대다. 특별한 것은 없는 것 같다.", L"", art_bed },
    [OBJ_PHOTO_FRAME]     = { 46,  2,  6, 1, L"사진 액자", L"김재윤과 최형우가 함께 찍힌 사진이다.", L"", art_photo_frame },
    [OBJ_CLOCK]           = { 46,  3,  6, 1, L"아날로그 시계", L"침대 옆 탁자 위의 아날로그 시계다.", L"", art_clock },
    [OBJ_WARDROBE]        = { 54,  2,  9, 5, L"옷장", L"요즘 누군가 나를 지켜보고 있는 것 같다...", L"guardian이 지켜줄 거야.", art_wardrobe },
    [OBJ_LAUNDRY_BASKET]  = { 32, 12, 13, 1, L"빨래 바구니", L"평범한 빨래 바구니다. 특별한 것은 없는 것 같다.", L"", art_laundry_basket },
    [OBJ_WINDOW]          = { 46,  1,  8, 1, L"창문", L"평범한 창문이다. 특별한 것은 없는 것 같다.", L"", art_window },
    /* 작업실 */
    [OBJ_COMPUTER]        = { 72,  2, 14, 7, L"컴퓨터", L"", L"", art_computer },
    [OBJ_DESK_DRAWER]     = { 65,  8,  6, 1, L"책상 서랍", L"펜, 포스트잇, 충전 케이블, 일반 USB가 들어 있다.", L"", art_desk_drawer },
    [OBJ_COFFEE_CUP]      = { 87,  8,  8, 1, L"커피잔", L"커피가 반쯤 남아 있는 커피잔이다.", L"", art_coffee_cup },
    [OBJ_CHAIR]           = { 80, 10,  6, 1, L"의자", L"평범한 의자다. 특별한 것은 없는 것 같다.", L"", art_chair },
    [OBJ_PRINTER]         = { 90,  2,  8, 3, L"프린터", L"일반 용지만 들어 있다.", L"출력물은 없다.", art_printer },
    [OBJ_OFFICE_TRASH]    = { 65, 12, 10, 1, L"작업실 쓰레기통", L"편의점 영수증 한 장이 있다.", L"생수와 간식 같은 평범한 구매 내역이다.", art_trash },
    /* 거실 */
    [OBJ_BOOKSHELF]       = { 60, 21, 16, 3, L"책장", L"보안·사이버보안·Linux·시스템 프로그래밍 관련 책이 꽂혀 있다.", L"", art_bookshelf },
};

static int player_x = 13, player_y = 22;  /* 현관, just inside the front door */
static int facing_x = 0, facing_y = -1;

/*
 * A-02 / A-05: investigation message in the bottom message area (story.md 9.2-9.4).
 * While open, movement and interaction are blocked; only SPACE or ENTER closes it.
 */
typedef struct {
    bool open;
    const wchar_t *line1;
    const wchar_t *line2;
} InspectMessage;

static InspectMessage inspect = { false, L"", L"" };

static void open_inspect_message(const wchar_t *line1, const wchar_t *line2)
{
    inspect.open = true;
    inspect.line1 = line1;
    inspect.line2 = line2;
}

/*
 * A-10: per-object investigation record, indexed like objects[].
 * It lasts for the whole game session. Re-investigation shows the same
 * message (story.md 9.3) and never increases investigated_count.
 */
static bool investigated[OBJECT_COUNT];
static int investigated_count = 0;

/* Return 1 on the first investigation of object, 0 on a re-investigation. */
static int record_investigation(int object)
{
    if (investigated[object]) return 0;
    investigated[object] = true;
    ++investigated_count;
    return 1;
}

/* story.md 9.8: all of these must be investigated before the computer opens the Shell. */
static const enum Object required_objects[] = {
    OBJ_WARDROBE, OBJ_PHOTO_FRAME, OBJ_COFFEE_BAG, OBJ_KITCHEN_TRASH
};

static bool required_investigation_done(void)
{
    for (size_t i = 0; i < COUNT_OF(required_objects); ++i)
        if (!investigated[required_objects[i]]) return false;
    return true;
}

/*
 * A-11: investigation-complete story event. It fires once per game session,
 * on the first investigation that completes required_objects[], and stays
 * pending until the current investigation message is closed.
 * [Not connected] With A-20, pending HOME messages show in this order:
 * Guardian ERROR, then this event, then FILE_CHANGED.
 */
static bool investigation_event_fired = false;
static bool investigation_event_pending = false;

static bool is_close_key(int key)
{
    return key == ' ' || key == '\n' || key == '\r' || key == KEY_ENTER;
}

static bool rect_contains(const Rect *rect, int x, int y)
{
    return x >= rect->x && x < rect->x + rect->width &&
           y >= rect->y && y < rect->y + rect->height;
}

static bool on_outline(const Rect *rect, int x, int y)
{
    return rect_contains(rect, x, y) &&
           (x == rect->x || x == rect->x + rect->width - 1 ||
            y == rect->y || y == rect->y + rect->height - 1);
}

static bool is_corner(const Rect *rect, int x, int y)
{
    return (x == rect->x || x == rect->x + rect->width - 1) &&
           (y == rect->y || y == rect->y + rect->height - 1);
}

static bool on_horizontal_edge(const Rect *rect, int x, int y)
{
    return on_outline(rect, x, y) && (y == rect->y || y == rect->y + rect->height - 1);
}

static bool in_door(int x, int y)
{
    for (size_t i = 0; i < COUNT_OF(doors); ++i) {
        const Door *door = &doors[i];
        if (door->axis == DOOR_VERTICAL) {
            if (x == door->x && y >= door->y && y < door->y + door->length) return true;
        } else {
            if (y == door->y && x >= door->x && x < door->x + door->length) return true;
        }
    }
    return false;
}

/* A wall cell lies on the house outline or a room outline and is not in a doorway. */
static bool is_wall(int x, int y)
{
    if (in_door(x, y)) return false;
    if (on_outline(&house, x, y)) return true;
    for (size_t i = 0; i < COUNT_OF(rooms); ++i)
        if (on_outline(&rooms[i].rect, x, y)) return true;
    return false;
}

/* '+' where any outline has a corner, '-' on horizontal edges, '|' otherwise. */
static char wall_glyph(int x, int y)
{
    bool horizontal = on_horizontal_edge(&house, x, y);
    if (is_corner(&house, x, y)) return '+';
    for (size_t i = 0; i < COUNT_OF(rooms); ++i) {
        if (!on_outline(&rooms[i].rect, x, y)) continue;
        if (is_corner(&rooms[i].rect, x, y)) return '+';
        if (on_horizontal_edge(&rooms[i].rect, x, y)) horizontal = true;
    }
    return horizontal ? '-' : '|';
}

/* Walls and collision use the same is_wall(), so what is drawn is what blocks. */
static void draw_walls(void)
{
    for (int y = house.y; y < house.y + house.height; ++y)
        for (int x = house.x; x < house.x + house.width; ++x)
            if (is_wall(x, y)) mvaddch(y, x, wall_glyph(x, y));
}

static void draw_room_labels(void)
{
    for (size_t i = 0; i < COUNT_OF(rooms); ++i)
        mvaddwstr(rooms[i].label_y, rooms[i].label_x, rooms[i].label);
}

static void draw_objects(void)
{
    for (int i = 0; i < OBJECT_COUNT; ++i)
        for (int row = 0; row < objects[i].height; ++row)
            mvaddwstr(objects[i].y + row, objects[i].x, objects[i].art[row]);
}

static void draw_house(const wchar_t *message)
{
    erase();
    if (LINES < SCREEN_MIN_ROWS || COLS < SCREEN_MIN_COLS) {
        mvaddwstr(0, 0, L"터미널 창을 최소 100x30 크기로 키워 주세요.");
        refresh();
        return;
    }
    mvaddwstr(0, 3, L"CASE 01");
    mvaddwstr(0, 13, L"김재윤의 집");
    draw_walls();
    draw_room_labels();
    draw_objects();

    mvaddwstr(player_y, player_x, L"@");

    mvaddwstr(ROW_CONTROLS, 4, L"WASD / 방향키 이동     E 조사     Tab 수사 노트     Q 종료");
    if (inspect.open) {
        mvaddwstr(ROW_MESSAGE_1, 4, inspect.line1);
        if (inspect.line2[0] != L'\0') mvaddwstr(ROW_MESSAGE_2, 4, inspect.line2);
        mvaddwstr(ROW_CLOSE_HINT, 4, L"[SPACE / ENTER] 닫기");
    } else if (message && *message) {
        mvaddwstr(ROW_MESSAGE_1, 4, message);
    }
    refresh();
}

static int object_at(int x, int y)
{
    for (int i = 0; i < OBJECT_COUNT; ++i) {
        if (x >= objects[i].x && x < objects[i].x + objects[i].width &&
            y >= objects[i].y && y < objects[i].y + objects[i].height)
            return i;
    }
    return -1;
}

static bool is_blocked(int x, int y)
{
    if (!rect_contains(&house, x, y)) return true;
    if (is_wall(x, y)) return true;
    return object_at(x, y) >= 0;
}

/*
 * A-06: check the four orthogonally adjacent cells, starting with the one
 * the player faces, then the other three in clockwise order from it.
 * Diagonal cells are never checked.
 */
static int find_interaction(void)
{
    int dx = facing_x, dy = facing_y;
    for (int turn = 0; turn < 4; ++turn) {
        int object = object_at(player_x + dx, player_y + dy);
        if (object >= 0) return object;
        /* Rotate 90 degrees clockwise (screen y grows downward): up -> right -> down -> left. */
        int next_dx = -dy;
        dy = dx;
        dx = next_dx;
    }
    return -1;
}

/* Bottom status line in HOME; investigation messages use inspect instead. */
static const wchar_t *status_message = L"집 안을 둘러보세요.";

/* States whose screen and input exist. */
static bool state_implemented(enum GameState state)
{
    return state == STATE_HOME || state == STATE_INVESTIGATION || state == STATE_SHELL;
}

/*
 * A-10: game flags, kept for the whole session (interfaces.md 11.1 rule 4).
 * authorized: Guardian approved Evidence access. [Not connected] Set by A-19
 *             (guide.md A7) when request_unlock receives UNLOCK_RESULT(1).
 * note_closed: the Shell returned SHELL_EXIT_NOTE_CLOSED (interfaces.md 6.5).
 */
static struct {
    bool authorized;
    bool note_closed;
} game_flags;

static bool is_notebook_key(int key)
{
    return key == '\t';
}

/*
 * A-13: investigation notebook (INVESTIGATION state). It lists only the
 * evidence the local registry holds (evidence_is_registered() == 1), in
 * EVIDENCE_REQUIRED order, with the ID and title from evidence_policy.h.
 */
static void draw_notebook(void)
{
    erase();
    if (LINES < SCREEN_MIN_ROWS || COLS < SCREEN_MIN_COLS) {
        mvaddwstr(0, 0, L"터미널 창을 최소 100x30 크기로 키워 주세요.");
        refresh();
        return;
    }
    mvaddwstr(0, 3, L"CASE 01");
    mvaddwstr(0, 13, L"수사 노트");

    int registered = 0;
    bool lookup_failed = false;
    int row = 4;
    for (int i = 0; i < EVIDENCE_REQUIRED_COUNT; ++i) {
        int result = evidence_is_registered(EVIDENCE_REQUIRED[i].id);
        if (result < 0) {
            /* Only a bad argument returns -1; the IDs come from the policy table. */
            lookup_failed = true;
            continue;
        }
        if (result == 0) continue;
        ++registered;
        mvprintw(row++, 4, "%-6s%s", EVIDENCE_REQUIRED[i].id, EVIDENCE_REQUIRED[i].title);
    }
    mvprintw(2, 4, "등록한 증거 (%d / %d)", registered, EVIDENCE_REQUIRED_COUNT);
    if (registered == 0) mvaddwstr(row++, 4, L"아직 등록한 증거가 없습니다.");
    if (lookup_failed) mvaddwstr(row + 1, 4, L"일부 증거의 등록 상태를 확인할 수 없습니다.");

    mvaddwstr(ROW_CONTROLS, 4, L"Tab 닫기");
    refresh();
}

/* INVESTIGATION: only Tab closes the notebook (development.md 4.4); Q is ignored here. */
static enum GameState notebook_handle_key(int key)
{
    if (key == KEY_RESIZE || LINES < SCREEN_MIN_ROWS || COLS < SCREEN_MIN_COLS) {
        draw_notebook();
        return STATE_INVESTIGATION;
    }
    if (is_notebook_key(key)) {
        draw_house(status_message);
        return STATE_HOME;
    }
    return STATE_INVESTIGATION;
}

/* Result of checking a state value before the main loop handles it. */
enum StateCheck {
    STATE_CHECK_OK,             /* implemented state */
    STATE_CHECK_UNIMPLEMENTED,  /* valid GameState, no screen yet (A-13 to A-16) */
    STATE_CHECK_INVALID         /* not a GameState value */
};

static enum StateCheck check_state(enum GameState state)
{
    if ((unsigned)state >= STATE_COUNT) return STATE_CHECK_INVALID;
    return state_implemented(state) ? STATE_CHECK_OK : STATE_CHECK_UNIMPLEMENTED;
}

static const char *state_name(enum GameState state)
{
    static const char *const names[STATE_COUNT] = {
        [STATE_HOME] = "HOME", [STATE_INVESTIGATION] = "INVESTIGATION",
        [STATE_SHELL] = "SHELL", [STATE_ACCUSATION] = "ACCUSATION",
        [STATE_ENDING_CLOSED] = "ENDING_CLOSED", [STATE_ENDING_UNRESOLVED] = "ENDING_UNRESOLVED",
    };
    return (unsigned)state < STATE_COUNT ? names[state] : "?";
}

/*
 * Development diagnostics for state errors. No transition produces them in
 * normal play. The first error is kept and all are counted; the report goes
 * to stderr after ncurses has shut down (report_state_errors()).
 */
static struct {
    int unimplemented_count;
    int invalid_count;
    int first_value;
    enum StateCheck first_kind;
} state_errors;

/*
 * A state that is not implemented, or not a state at all, is recorded as an
 * error and replaced by HOME, so no wrong screen is drawn.
 */
static enum GameState resolve_state(enum GameState state)
{
    enum StateCheck check = check_state(state);
    if (check == STATE_CHECK_OK) return state;

    if (state_errors.unimplemented_count + state_errors.invalid_count == 0) {
        state_errors.first_kind = check;
        state_errors.first_value = (int)state;
    }
    if (check == STATE_CHECK_UNIMPLEMENTED) ++state_errors.unimplemented_count;
    else ++state_errors.invalid_count;
    return STATE_HOME;
}

/* Print recorded state errors. Call only after game_shutdown() (curses is off). */
static void report_state_errors(void)
{
    if (state_errors.unimplemented_count + state_errors.invalid_count == 0) return;
    fprintf(stderr, "case01: internal state error: %d unimplemented, %d invalid; replaced by HOME.\n",
            state_errors.unimplemented_count, state_errors.invalid_count);
    if (state_errors.first_kind == STATE_CHECK_UNIMPLEMENTED)
        fprintf(stderr, "case01: first: unimplemented state %s (%d)\n",
                state_name((enum GameState)state_errors.first_value), state_errors.first_value);
    else
        fprintf(stderr, "case01: first: invalid state value %d\n", state_errors.first_value);
}

/*
 * State after shell_run() returns (interfaces.md 6.1, development.md 4.4):
 * SHELL_EXIT_NORMAL and SHELL_EXIT_ERROR -> HOME,
 * SHELL_EXIT_NOTE_CLOSED -> ACCUSATION, SHELL_EXIT_QUIT -> quit.
 * A value outside enum ShellExit is not defined by the interface; it is
 * handled like SHELL_EXIT_ERROR. ACCUSATION is not implemented yet (A-14),
 * so resolve_state() records it and falls back to HOME.
 */
static enum GameState state_after_shell(enum ShellExit shell_result, bool *quit)
{
    switch (shell_result) {
    case SHELL_EXIT_NOTE_CLOSED:
        game_flags.note_closed = true;
        return STATE_ACCUSATION;
    case SHELL_EXIT_QUIT:
        *quit = true;
        return STATE_HOME;
    case SHELL_EXIT_NORMAL:
    case SHELL_EXIT_ERROR:
    default:
        return STATE_HOME;
    }
}

/* HOME status line after leaving the Shell; NULL keeps the current one. */
static const wchar_t *shell_exit_message(enum ShellExit shell_result)
{
    switch (shell_result) {
    case SHELL_EXIT_NORMAL: return L"컴퓨터에서 돌아왔습니다.";
    case SHELL_EXIT_NOTE_CLOSED:
    case SHELL_EXIT_QUIT: return NULL;
    case SHELL_EXIT_ERROR:
    default: return L"게임 데이터 폴더를 열지 못했습니다.";
    }
}

/* SHELL: run the Shell with blocking input, then leave the state. */
static enum GameState run_shell_state(bool *quit)
{
    enum ShellExit shell_result = game_run_shell(GAME_CASE_DIRECTORY);
    enum GameState next = state_after_shell(shell_result, quit);
    const wchar_t *message = shell_exit_message(shell_result);
    if (message != NULL) status_message = message;
    if (next == STATE_HOME && !*quit) draw_house(status_message);
    return next;
}

/*
 * HOME: handle one key (A-02 to A-06, A-10, story.md 9.8). Return the next
 * state. *quit is set by Q, which also works while a message is open.
 */
static enum GameState home_handle_key(int key, bool *quit)
{
    if (key == 'q' || key == 'Q') {
        *quit = true;
        return STATE_HOME;
    }
    if (key == KEY_RESIZE || LINES < SCREEN_MIN_ROWS || COLS < SCREEN_MIN_COLS) {
        draw_house(status_message);
        return STATE_HOME;
    }
    if (inspect.open) {
        /* Movement and interaction stay blocked until SPACE or ENTER (story.md 9.2). */
        if (is_close_key(key)) {
            if (investigation_event_pending) {
                investigation_event_pending = false;
                open_inspect_message(L"현장에 남겨진 주요 흔적을 확인했다. 이제 작업실의 컴퓨터를 조사해야겠다.", L"");
            } else {
                inspect.open = false;
            }
            status_message = L"";
            draw_house(status_message);
        }
        return STATE_HOME;
    }
    /* A-13: Tab opens the notebook, but not while a message is open (story.md 9.2). */
    if (is_notebook_key(key)) {
        draw_notebook();
        return STATE_INVESTIGATION;
    }

    int dx = 0, dy = 0;
    switch (key) {
    case 'w': case 'W': case KEY_UP: dy = -1; break;
    case 's': case 'S': case KEY_DOWN: dy = 1; break;
    case 'a': case 'A': case KEY_LEFT: dx = -1; break;
    case 'd': case 'D': case KEY_RIGHT: dx = 1; break;
    case 'e': case 'E': {
        int object = find_interaction();
        bool first_investigation = object >= 0 && record_investigation(object) == 1;
        if (first_investigation && !investigation_event_fired && required_investigation_done()) {
            investigation_event_fired = true;
            investigation_event_pending = true;
        }
        if (object < 0) {
            open_inspect_message(L"조사할 수 있는 물건이 없습니다.", L"");
        } else if (object == OBJ_COMPUTER) {
            if (required_investigation_done()) return STATE_SHELL;
            /* Never name the missing objects (story.md 9.8). */
            open_inspect_message(L"다른 곳을 좀 더 둘러보는 게 좋을 것 같다.", L"");
        } else {
            open_inspect_message(objects[object].message_line1, objects[object].message_line2);
        }
        break;
    }
    default: break;
    }

    if (dx || dy) {
        facing_x = dx;
        facing_y = dy;
        if (!is_blocked(player_x + dx, player_y + dy)) {
            player_x += dx;
            player_y += dy;
            status_message = L"";
        } else {
            status_message = L"그쪽으로는 갈 수 없습니다.";
        }
    }
    draw_house(status_message);
    return STATE_HOME;
}

int main(void)
{
    GameContext ctx = {0};
    if (game_init(&ctx) < 0) return EXIT_FAILURE;

    enum GameState state = STATE_HOME;
    bool quit = false;
    draw_house(status_message);

    while (!quit && !game_quit_requested()) {
        enum GameState resolved = resolve_state(state);
        if (resolved != state) draw_house(status_message);
        state = resolved;

        if (state == STATE_SHELL) {
            state = run_shell_state(&quit);
            continue;
        }
        int key = getch();
        if (key == ERR) continue;
        if (state == STATE_INVESTIGATION) state = notebook_handle_key(key);
        else state = home_handle_key(key, &quit);  /* STATE_HOME */
    }

    game_shutdown(&ctx);
    report_state_errors();
    int signo = game_quit_requested();
    return signo ? 128 + signo : EXIT_SUCCESS;
}
