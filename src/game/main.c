/* wcwidth() needs X/Open; pkg-config --cflags ncursesw may already pass -D_XOPEN_SOURCE=600. */
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#define _XOPEN_SOURCE_EXTENDED 1
#include <locale.h>
#include <ncurses.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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
    STATE_BRIEFING,           /* case briefing, shown once at startup before HOME */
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
    [OBJ_WARDROBE]        = { 54,  2,  9, 5, L"옷장", L"요즘 누군가 내 주변을 맴도는 것 같다. 모아 둔 자료가 새어 나가면 안 된다.", L"무슨 일이 생겨도 Guardian이 기록을 지켜줄 것이다. — 재윤", art_wardrobe },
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
 * A-05: in-game clock (story.md 7.6, guide.md 7장). Each E interaction with an
 * object takes CLOCK_STEP_MINUTES; movement, Shell commands and the notebook
 * take none. It is display only: nothing is triggered by it and nothing expires
 * (story.md 4.3).
 */
#define CLOCK_START_SECONDS 1794664800L  /* 2026-11-14 14:00:00 KST wall time, read as UTC */
#define CLOCK_STEP_MINUTES 5

static long clock_interactions = 0;

/*
 * Second line of the bedroom clock message, "11/14 14:00". The clock is the
 * exception to story.md 9.3 (same message on re-investigation): 7.6 requires
 * it to show the current investigation time. The start is KST wall time
 * already, so gmtime() gives the same text under any host TZ.
 */
static const wchar_t *clock_text(void)
{
    static wchar_t text[16];
    time_t now = (time_t)(CLOCK_START_SECONDS + clock_interactions * CLOCK_STEP_MINUTES * 60L);
    const struct tm *tm_value = gmtime(&now);
    if (tm_value == NULL || wcsftime(text, COUNT_OF(text), L"%m/%d %H:%M", tm_value) == 0)
        return L"";
    return text;
}

/*
 * A-12: notice shown once in HOME when Guardian becomes UNAVAILABLE
 * (interfaces.md 10.4, 11.2). Hook messages are printed by the Shell (6.6).
 */
static bool guardian_notice_shown = false;

static bool guardian_notice_due(void)
{
    return !guardian_notice_shown && game_guardian_unavailable();
}

static void open_guardian_notice(void)
{
    guardian_notice_shown = true;
    open_inspect_message(L"Guardian과 연결이 끊겼습니다.", L"게임을 다시 시작해 주세요.");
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
 * It is one of the pending HOME messages (see open_next_home_message()).
 */
static bool investigation_event_fired = false;
static bool investigation_event_pending = false;

/*
 * A-20: Guardian events in HOME (interfaces.md 10.5, 11.2). The Game Monitor
 * Thread queues FILE_CHANGED and ERROR; only HOME shows them, one at a time
 * in the message area, so they wait while the Shell, the notebook, the
 * accusation, or the endings are on screen.
 *
 * A fatal ERROR has already made Guardian UNAVAILABLE before it was queued,
 * so the A-12 notice stands for it and the entry itself is not shown. Each
 * kind of non-fatal ERROR (MONITOR, LOG) is shown once per session.
 */
#define EVENT_LINE_MAX 160
#define EVENT_LINE_COLUMNS (SCREEN_MIN_COLS - 8)  /* message text starts at column 4 */

static bool monitor_error_shown = false;
static bool log_error_shown = false;
static wchar_t event_line2[EVENT_LINE_MAX];
static wchar_t dropped_line[EVENT_LINE_MAX];

/* 11.2: MONITOR and LOG are non-fatal; IPC, INVALID_MESSAGE and unknown codes are fatal. */
static bool guardian_error_is_fatal(int code)
{
    return code != GUARDIAN_ERR_MONITOR && code != GUARDIAN_ERR_LOG;
}

/* Cut text so it fits EVENT_LINE_COLUMNS screen columns, ending with "…" when cut. */
static void fit_event_line(wchar_t *text)
{
    int columns = 0;
    for (size_t i = 0; text[i] != L'\0'; ++i) {
        int width = wcwidth(text[i]);
        columns += width > 0 ? width : 1;
        if (columns > EVENT_LINE_COLUMNS) {
            while (i > 0 && columns > EVENT_LINE_COLUMNS - 1) {
                --i;
                width = wcwidth(text[i]);
                columns -= width > 0 ? width : 1;
            }
            text[i] = L'…';
            text[i + 1] = L'\0';
            return;
        }
    }
}

/* Open the next non-fatal Guardian ERROR not shown yet; fatal ones are covered by A-12. */
static bool open_guardian_error(void)
{
    GuardianEvent event;
    while (game_guardian_pop_event_type(GUARDIAN_EVENT_ERROR, &event) == 1) {
        if (guardian_error_is_fatal(event.value)) continue;
        if (event.value == GUARDIAN_ERR_MONITOR) {
            if (monitor_error_shown) continue;
            monitor_error_shown = true;
            open_inspect_message(L"Guardian의 파일 감시가 중단되었습니다.", L"조사는 계속할 수 있습니다.");
        } else {
            if (log_error_shown) continue;
            log_error_shown = true;
            open_inspect_message(L"Guardian 기록을 남기지 못했습니다.", L"조사는 계속할 수 있습니다.");
        }
        return true;
    }
    return false;
}

static bool open_file_changed(void)
{
    GuardianEvent event;
    if (game_guardian_pop_event_type(GUARDIAN_EVENT_FILE_CHANGED, &event) != 1) return false;

    const wchar_t *action;
    switch (event.value) {
    case GUARDIAN_FILE_CREATED: action = L"생성되었습니다"; break;
    case GUARDIAN_FILE_MODIFIED: action = L"수정되었습니다"; break;
    case GUARDIAN_FILE_DELETED: action = L"삭제되었습니다"; break;
    default: action = L"변경되었습니다"; break;  /* not in 3.6; the thread never queues it */
    }
    /* The path is relative to the watch path (3.6), UTF-8 under the game's locale. */
    wchar_t path[GUARDIAN_MESSAGE_MAX];
    event.message[GUARDIAN_MESSAGE_MAX - 1] = '\0';
    if (mbstowcs(path, event.message, COUNT_OF(path)) == (size_t)-1) {
        path[0] = L'?';
        path[1] = L'\0';
    }
    path[COUNT_OF(path) - 1] = L'\0';
    swprintf(event_line2, COUNT_OF(event_line2), L"Evidence/%ls 파일이 %ls.", path, action);
    fit_event_line(event_line2);
    open_inspect_message(L"Guardian이 Evidence 폴더의 변화를 감지했습니다.", event_line2);
    return true;
}

/* 10.5: one summary line for events dropped by queue overflow. */
static bool open_dropped_summary(void)
{
    unsigned long dropped = game_guardian_take_dropped();
    if (dropped == 0) return false;
    swprintf(dropped_line, COUNT_OF(dropped_line), L"외 %lu건의 변경이 더 감지되었습니다.", dropped);
    open_inspect_message(dropped_line, L"");
    return true;
}

/*
 * HOME only, when no message is open: open the next pending message and
 * return true, or return false when nothing is pending. Order: the Guardian
 * notice (A-12, stands for a fatal ERROR), non-fatal Guardian ERROR, the
 * A-11 event, FILE_CHANGED, then the dropped-events summary (guide.md A8).
 */
static bool open_next_home_message(void)
{
    if (guardian_notice_due()) {
        open_guardian_notice();
        return true;
    }
    if (open_guardian_error()) return true;
    if (investigation_event_pending) {
        investigation_event_pending = false;
        open_inspect_message(L"현장에 남겨진 주요 흔적을 확인했다. 이제 작업실의 컴퓨터를 조사해야겠다.", L"");
        return true;
    }
    if (open_file_changed()) return true;
    return open_dropped_summary();
}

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
    return state == STATE_HOME || state == STATE_INVESTIGATION || state == STATE_SHELL ||
           state == STATE_ACCUSATION || state == STATE_ENDING_CLOSED ||
           state == STATE_ENDING_UNRESOLVED || state == STATE_BRIEFING;
}

/*
 * A-10: game flags, kept for the whole session (interfaces.md 11.1 rule 4).
 * The authorization flag lives with the hooks in game.c, which set it inside
 * request_unlock (A-19); read it with game_guardian_authorized().
 * note_closed: the Shell returned SHELL_EXIT_NOTE_CLOSED (interfaces.md 6.5).
 */
static struct {
    bool note_closed;
} game_flags;

static bool is_notebook_key(int key)
{
    return key == '\t';
}

/* Hints for evidence not registered yet (first-play guidance). No file names or paths. */
static const struct {
    const char *id;
    const wchar_t *hint;
} evidence_hints[] = {
    { "E-01", L"??? — 누군가 보호된 영역에 접근하려 한 흔적이 있다" },
    { "E-02", L"??? — 사건 당일 누군가 고쳐 쓴 문서가 있다" },
    { "E-03", L"??? — 그날 밤 이 집을 드나든 기록이 있다" },
};

static const wchar_t *evidence_hint(const char *id)
{
    for (size_t i = 0; i < COUNT_OF(evidence_hints); ++i)
        if (strcmp(evidence_hints[i].id, id) == 0) return evidence_hints[i].hint;
    return L"???";
}

/*
 * A-13: investigation notebook (INVESTIGATION state). It lists the evidence in
 * EVIDENCE_REQUIRED order: the ID and title from evidence_policy.h for what
 * the local registry holds (evidence_is_registered() == 1), a dim hint otherwise.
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
        if (result == 0) {
            /* A dim hint instead of the ID and title. It never names a file or a path. */
            attron(A_DIM);
            mvaddwstr(row++, 4, evidence_hint(EVIDENCE_REQUIRED[i].id));
            attroff(A_DIM);
            continue;
        }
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
        [STATE_BRIEFING] = "BRIEFING",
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
 * A-14: suspect selection (ACCUSATION). Suspects are listed in 가나다 order
 * so the list does not point at the culprit. The arrow keys move the cursor,
 * Enter asks "확실합니까?", and the answer is chosen with the arrow keys
 * (아니오 first) and Enter. Q is ignored; the state is left only by a
 * confirmed choice (development.md 4.4).
 */
typedef struct {
    const wchar_t *name;
    const wchar_t *name_object;  /* name with the object particle 을/를 */
    bool culprit;
    const wchar_t *wrong_hint;   /* question on CASE UNRESOLVED when this suspect was chosen */
} Suspect;

static const Suspect suspects[] = {
    { L"강민호", L"강민호를", false, L"그 시각, 강민호는 어디에 있었습니까?" },
    { L"김성윤", L"김성윤을", true, NULL },
    { L"최형우", L"최형우를", false, L"최형우가 이 집을 나간 뒤, 누가 들어왔습니까?" },
};

/* Shown under the suspect's question on CASE UNRESOLVED. */
static const wchar_t ending_unresolved_hint[] =
    L"기록된 내용과 그 기록이 만들어진 시각이 서로 맞는지 확인해 보십시오.";

#define SUSPECT_COUNT ((int)COUNT_OF(suspects))

static struct {
    int cursor;         /* index into suspects[] */
    bool confirming;    /* the "확실합니까?" question is shown */
    bool confirm_yes;   /* 예 is highlighted (starts at 아니오) */
} accusation;

/* A-15: the verdict is whether the confirmed suspect is 김성윤 (story.md 8.2). */
static enum GameState accusation_verdict(int suspect)
{
    return suspects[suspect].culprit ? STATE_ENDING_CLOSED : STATE_ENDING_UNRESOLVED;
}

static bool screen_too_small(void)
{
    if (LINES >= SCREEN_MIN_ROWS && COLS >= SCREEN_MIN_COLS) return false;
    erase();
    mvaddwstr(0, 0, L"터미널 창을 최소 100x30 크기로 키워 주세요.");
    refresh();
    return true;
}

static void draw_accusation(void)
{
    if (screen_too_small()) return;
    erase();
    mvaddwstr(0, 3, L"CASE 01");
    mvaddwstr(0, 13, L"범인 지목");
    mvaddwstr(2, 4, L"범인을 지목하세요.");
    for (int i = 0; i < SUSPECT_COUNT; ++i) {
        if (i == accusation.cursor) mvaddwstr(4 + i, 4, L">");
        mvaddwstr(4 + i, 6, suspects[i].name);
    }
    if (accusation.confirming) {
        mvprintw(8, 4, "%ls 범인으로 지목합니다. 확실합니까?", suspects[accusation.cursor].name_object);
        mvaddwstr(10, 8, accusation.confirm_yes ? L"[예]    아니오" : L" 예    [아니오]");
        mvaddwstr(ROW_CONTROLS, 4, L"←→ 선택     Enter 확인");
    } else {
        mvaddwstr(ROW_CONTROLS, 4, L"↑↓ 선택     Enter 지목");
    }
    refresh();
}

/* A-16: endings. The text is A's (guide.md 7장); facts follow story.md 2.4, 4.2 and 5. */
static const wchar_t *const ending_closed_lines[] = {
    L"김성윤은 한결데이터의 고객 정보 12만 건 유출을 숨긴 보안팀장이었다.",
    L"김재윤이 그 사실을 보고서에 기록하자, 그는 내용을 빼라고 압박했다.",
    L"11월 13일 밤, 김성윤은 김재윤에게 받은 현관 비밀번호로 집에 들어왔다.",
    L"점검 과정에서 알게 된 강민호 계정으로 컴퓨터에 로그인해 의심을 민호에게 돌렸다.",
    L"21:50에는 회사 출입기록을 고쳐 23:10 퇴근 기록으로 알리바이를 만들었고,",
    L"21:52에는 보고서에서 유출 관련 내용을 지웠다.",
    L"Evidence의 메모는 그가 강민호 계정과 현관 비밀번호를 알고 있었다는 사실을 보여 준다.",
    L"",
    L"흩어진 디지털 증거를 맞춰 사건의 진상을 밝혀냈다.",
};

/* The wrong ending never names the real culprit (story.md 8.2). */
static const wchar_t *const ending_unresolved_lines[] = {
    L"지목한 인물로는 기록에 남은 모순이 설명되지 않는다.",
    L"사건은 미해결로 남았다.",
    L"",
    L"수집한 증거를 다시 살펴보자.",
};

static void draw_ending(enum GameState state)
{
    if (screen_too_small()) return;
    erase();
    bool closed = state == STATE_ENDING_CLOSED;
    const wchar_t *const *lines = closed ? ending_closed_lines : ending_unresolved_lines;
    size_t count = closed ? COUNT_OF(ending_closed_lines) : COUNT_OF(ending_unresolved_lines);
    mvaddwstr(0, 3, L"CASE 01");
    mvaddwstr(2, 4, closed ? L"CASE CLOSED" : L"CASE UNRESOLVED");
    for (size_t i = 0; i < count; ++i) mvaddwstr(4 + (int)i, 4, lines[i]);
    if (!closed) {
        /* Hints above the retry line: the chosen suspect's question, then the common one. */
        int row = 4 + (int)count + 1;
        const wchar_t *question = suspects[accusation.cursor].wrong_hint;
        if (question != NULL) mvaddwstr(row++, 4, question);
        mvaddwstr(row, 4, ending_unresolved_hint);
    }
    mvaddwstr(ROW_CONTROLS, 4, closed ? L"Enter 게임 종료" : L"Enter 다시 추리하기");
    refresh();
}

/* Enter (or the keypad Enter) confirms on the accusation and ending screens. */
static bool is_enter_key(int key)
{
    return key == '\n' || key == '\r' || key == KEY_ENTER;
}

/* Show the selection list again, with no question open. Retry keeps the cursor. */
static enum GameState enter_accusation(void)
{
    accusation.confirming = false;
    accusation.confirm_yes = false;
    draw_accusation();
    return STATE_ACCUSATION;
}

static enum GameState accusation_handle_key(int key)
{
    if (key == KEY_RESIZE || LINES < SCREEN_MIN_ROWS || COLS < SCREEN_MIN_COLS) {
        draw_accusation();
        return STATE_ACCUSATION;
    }
    if (accusation.confirming) {
        if (key == KEY_LEFT || key == KEY_RIGHT) {
            accusation.confirm_yes = !accusation.confirm_yes;
        } else if (is_enter_key(key)) {
            if (accusation.confirm_yes) {
                enum GameState ending = accusation_verdict(accusation.cursor);
                draw_ending(ending);
                return ending;
            }
            accusation.confirming = false;  /* 아니오: back to the list */
        } else {
            return STATE_ACCUSATION;
        }
    } else if (key == KEY_UP) {
        accusation.cursor = (accusation.cursor + SUSPECT_COUNT - 1) % SUSPECT_COUNT;
    } else if (key == KEY_DOWN) {
        accusation.cursor = (accusation.cursor + 1) % SUSPECT_COUNT;
    } else if (is_enter_key(key)) {
        accusation.confirming = true;
        accusation.confirm_yes = false;
    } else {
        return STATE_ACCUSATION;
    }
    draw_accusation();
    return STATE_ACCUSATION;
}

/* ENDING_CLOSED: Enter ends the game. ENDING_UNRESOLVED: Enter retries (story.md 8.2). */
static enum GameState ending_handle_key(enum GameState state, int key, bool *quit)
{
    if (key == KEY_RESIZE || LINES < SCREEN_MIN_ROWS || COLS < SCREEN_MIN_COLS) {
        draw_ending(state);
        return state;
    }
    if (!is_enter_key(key)) return state;
    if (state == STATE_ENDING_CLOSED) {
        *quit = true;
        return state;
    }
    /* Retry keeps evidence, authorization and investigation progress (interfaces.md 11.1 rule 4). */
    return enter_accusation();
}

/*
 * Case briefing (story.md 8.1 step 2), shown once at startup before HOME.
 * The text is the approved wording. It has more lines than the minimum
 * screen (SCREEN_MIN_ROWS), so blank lines are left out from the bottom up
 * until it fits; text lines are never left out.
 */
static const wchar_t *const briefing_lines[] = {
    L"========================================",
    L"              CASE ZERO",
    L"       DIGITAL FORENSICS UNIT",
    L"========================================",
    L"",
    L"        CASE 01. 김재윤 사망 사건",
    L"",
    L"[ 사건 개요 ]",
    L"발생일: 11월 13일 (금)",
    L"부검 추정 사망 시각: 21:00 ~ 23:00",
    L"수사 일시: 11월 14일 (토) 14:00",
    L"",
    L"프리랜서 보안 개발자 김재윤이 자택 작업실에서",
    L"사망한 채 발견되었다.",
    L"",
    L"현장에는 켜진 채 남겨진 컴퓨터와 각종",
    L"디지털 자료가 남아 있다.",
    L"",
    L"[ 주요 관계자 ]",
    L"강민호 - 김재윤의 동업자",
    L"최형우 - 김재윤의 오랜 친구",
    L"김성윤 - 한결데이터 보안팀장, 의뢰인",
    L"",
    L"[ 수사 목표 ]",
    L"당신은 본 사건에 파견된 디지털 포렌식 수사관이다.",
    L"피해자의 컴퓨터에서 디지털 증거를 찾아 등록하고,",
    L"이를 바탕으로 사건의 범인을 지목하라.",
    L"",
    L"----------------------------------------",
    L"       [ ENTER ] 수사 시작",
    L"========================================",
};

#define BRIEFING_LINE_COUNT ((int)COUNT_OF(briefing_lines))

/* Display width of a wide string in terminal columns (a Korean character takes two). */
static int text_columns(const wchar_t *text)
{
    int columns = 0;
    for (size_t i = 0; text[i] != L'\0'; ++i) {
        int width = wcwidth(text[i]);
        columns += width > 0 ? width : 1;
    }
    return columns;
}

/*
 * Same minimum size as the other game screens (screen_too_small()). The block
 * keeps the text's own indentation and is centered as a whole.
 */
static void draw_briefing(void)
{
    if (screen_too_small()) return;
    erase();

    bool drawn[BRIEFING_LINE_COUNT];
    int rows = BRIEFING_LINE_COUNT, width = 0;
    for (int i = 0; i < BRIEFING_LINE_COUNT; ++i) {
        drawn[i] = true;
        int columns = text_columns(briefing_lines[i]);
        if (columns > width) width = columns;
    }
    for (int i = BRIEFING_LINE_COUNT - 1; i >= 0 && rows > LINES; --i) {
        if (briefing_lines[i][0] != L'\0') continue;
        drawn[i] = false;
        --rows;
    }

    int y = (LINES - rows) / 2;
    int x = (COLS - width) / 2;
    for (int i = 0; i < BRIEFING_LINE_COUNT; ++i)
        if (drawn[i]) mvaddwstr(y++, x, briefing_lines[i]);
    refresh();
}

/* BRIEFING: only Enter starts the investigation; Q and other keys are ignored. No time passes. */
static enum GameState briefing_handle_key(int key)
{
    if (key == KEY_RESIZE || LINES < SCREEN_MIN_ROWS || COLS < SCREEN_MIN_COLS) {
        draw_briefing();
        return STATE_BRIEFING;
    }
    if (!is_enter_key(key)) return STATE_BRIEFING;
    draw_house(status_message);
    return STATE_HOME;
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
    if (next == STATE_ACCUSATION) return enter_accusation();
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
            inspect.open = false;
            (void)open_next_home_message();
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
        const wchar_t *time_text = object == OBJ_CLOCK ? clock_text() : L"";
        if (object >= 0) ++clock_interactions;  /* the clock shows the time this interaction began */
        if (object < 0) {
            open_inspect_message(L"조사할 수 있는 물건이 없습니다.", L"");
        } else if (object == OBJ_CLOCK) {
            open_inspect_message(objects[object].message_line1, time_text);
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

    enum GameState state = STATE_BRIEFING;
    bool quit = false;
    draw_briefing();

    while (!quit && !game_quit_requested()) {
        enum GameState resolved = resolve_state(state);
        if (resolved != state) draw_house(status_message);
        state = resolved;

        if (state == STATE_SHELL) {
            state = run_shell_state(&quit);
            continue;
        }
        /* interfaces.md 10.8: revoke access on each iteration in a non-Shell state. */
        game_guardian_apply_revocation();
        /* A-12, A-20: pending messages open in HOME without a key. */
        if (state == STATE_HOME && !inspect.open && open_next_home_message()) {
            draw_house(status_message);
        }
        int key = getch();
        if (key == ERR) continue;
        switch (state) {
        case STATE_BRIEFING: state = briefing_handle_key(key); break;
        case STATE_INVESTIGATION: state = notebook_handle_key(key); break;
        case STATE_ACCUSATION: state = accusation_handle_key(key); break;
        case STATE_ENDING_CLOSED:
        case STATE_ENDING_UNRESOLVED: state = ending_handle_key(state, key, &quit); break;
        default: state = home_handle_key(key, &quit); break;  /* STATE_HOME */
        }
    }

    game_shutdown(&ctx);
    report_state_errors();
    int signo = game_quit_requested();
    return signo ? 128 + signo : EXIT_SUCCESS;
}
