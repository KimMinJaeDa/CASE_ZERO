#define _XOPEN_SOURCE_EXTENDED 1
#include <locale.h>
#include <ncurses.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "shell.h"

enum Screen { SCREEN_HOUSE, SCREEN_NOTE, SCREEN_TERMINAL };
enum Object { OBJ_WARDROBE, OBJ_BED, OBJ_COMPUTER, OBJECT_COUNT };

typedef struct {
    int x, y;
    int width, height;
    const wchar_t *name;
    const wchar_t *message_line1;
    const wchar_t *message_line2;
} Interactable;

static const Interactable objects[OBJECT_COUNT] = {
    { 24, 9, 9, 5, L"옷장", L"요즘 누군가 나를 지켜보고 있는 것 같다...", L"guardian이 지켜줄 거야." },
    { 9, 9, 13, 5, L"침대", L"평범한 침대다. 특별한 것은 없는 것 같다.", L"" },
    { 53, 8, 14, 7, L"컴퓨터", L"", L"" }
};

static int player_x = 40, player_y = 18;
static int facing_x = 0, facing_y = -1;

static void draw_box(int y, int x, int height, int width)
{
    mvaddch(y, x, '+');
    mvaddch(y, x + width - 1, '+');
    mvaddch(y + height - 1, x, '+');
    mvaddch(y + height - 1, x + width - 1, '+');
    for (int col = x + 1; col < x + width - 1; ++col) {
        mvaddch(y, col, '-');
        mvaddch(y + height - 1, col, '-');
    }
    for (int row = y + 1; row < y + height - 1; ++row) {
        mvaddch(row, x, '|');
        mvaddch(row, x + width - 1, '|');
    }
}

static void draw_room(int y, int x, int height, int width, bool door_on_left)
{
    int right = x + width - 1;
    int bottom = y + height - 1;
    int door_y1 = y + height / 2;
    int door_y2 = door_y1 + 2;
    mvaddch(y, x, '+');
    mvaddch(y, right, '+');
    mvaddch(bottom, x, '+');
    mvaddch(bottom, right, '+');
    for (int col = x + 1; col < right; ++col) {
        mvaddch(y, col, '-');
        mvaddch(bottom, col, '-');
    }
    for (int row = y + 1; row < bottom; ++row) {
        bool doorway = row >= door_y1 && row <= door_y2;
        if (!door_on_left || !doorway) mvaddch(row, x, '|');
        if (door_on_left || !doorway) mvaddch(row, right, '|');
    }
}

static void draw_furniture(void)
{
    static const char *const wardrobe[] = {
        "+-------+", "| CLOSET|", "|  |||  |", "|  |||  |", "+-------+"
    };
    static const char *const bed[] = {
        "+-----------+", "|  _______  |", "| |_______| |", "| |_______| |", "+-----------+"
    };
    static const char *const computer[] = {
        "+------------+", "|  +------+  |", "|  |      |  |", "|  +------+  |",
        "+------------+", "      ||      ", "   ___||___   "
    };
    const char *const *art[] = { wardrobe, bed, computer };
    for (int i = 0; i < OBJECT_COUNT; ++i)
        for (int row = 0; row < objects[i].height; ++row)
            mvaddnstr(objects[i].y + row, objects[i].x, art[i][row], objects[i].width);
}

static void draw_house(const wchar_t *message)
{
    erase();
    if (LINES < 27 || COLS < 80) {
        mvaddwstr(0, 0, L"터미널 창을 최소 80x27 크기로 키워 주세요.");
        refresh();
        return;
    }
    mvaddwstr(0, 3, L"CASE 01");
    mvaddwstr(0, 13, L"김재윤의 집");
    draw_box(2, 3, 20, 75);

    mvaddwstr(4, 17, L"침실");
    mvaddwstr(4, 55, L"작업실");
    draw_room(5, 7, 11, 30, false);
    draw_room(5, 44, 11, 31, true);

    draw_furniture();

    mvaddwstr(player_y, player_x, L"@");

    mvaddwstr(22, 4, L"WASD / 방향키 이동     E 조사     Q 종료");
    mvaddwstr(23, 4, L"가까이 다가가 바라본 뒤 E를 누르세요.");
    if (message && *message) mvaddwstr(24, 4, message);
    mvaddwstr(25, 4, L"[옷장] [침대] [컴퓨터]를 조사할 수 있습니다.");
    refresh();
}

static bool is_blocked(int x, int y)
{
    if (x < 4 || x > 76 || y < 3 || y > 20) return true;

    /* Room walls have one open doorway on the side facing the hall. */
    if (y == 5 && x >= 7 && x <= 36) return true;
    if (y == 15 && x >= 7 && x <= 36) return true;
    if (x == 7 && y >= 5 && y <= 15) return true;
    if (x == 36 && y >= 5 && y <= 15 && (y < 10 || y > 12)) return true;

    if (y == 5 && x >= 44 && x <= 74) return true;
    if (y == 15 && x >= 44 && x <= 74) return true;
    if (x == 74 && y >= 5 && y <= 15) return true;
    if (x == 44 && y >= 5 && y <= 15 && (y < 10 || y > 12)) return true;

    for (int i = 0; i < OBJECT_COUNT; ++i)
        if (x >= objects[i].x && x < objects[i].x + objects[i].width &&
            y >= objects[i].y && y < objects[i].y + objects[i].height) return true;
    return false;
}

static int find_interaction(void)
{
    int target_x = player_x + facing_x;
    int target_y = player_y + facing_y;
    for (int i = 0; i < OBJECT_COUNT; ++i) {
        if (target_x >= objects[i].x && target_x < objects[i].x + objects[i].width &&
            target_y >= objects[i].y && target_y < objects[i].y + objects[i].height)
            return i;
    }
    return -1;
}

static void show_note(int object)
{
    erase();
    draw_box(5, 8, 12, 64);
    mvaddwstr(7, 12, L"조사 결과");
    mvaddwstr(10, 12, objects[object].message_line1);
    if (objects[object].message_line2[0] != L'\0')
        mvaddwstr(12, 12, objects[object].message_line2);
    mvaddwstr(14, 12, L"아무 키나 눌러 집으로 돌아가기");
    refresh();
    getch();
}

int main(void)
{
    if (setlocale(LC_ALL, "") == NULL) {
        fprintf(stderr, "UTF-8 로케일을 활성화할 수 없습니다. LANG 설정을 확인하세요.\n");
        return EXIT_FAILURE;
    }

    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);

    enum Screen screen = SCREEN_HOUSE;
    int pending_note = -1;
    const wchar_t *message = L"집 안을 둘러보세요.";
    int key;
    draw_house(message);

    for (;;) {
        key = getch();
        if (key == ERR) continue;
        if (key == 'q' || key == 'Q') break;
        if (key == KEY_RESIZE) {
            draw_house(message);
            continue;
        }
        if (LINES < 27 || COLS < 80) {
            draw_house(message);
            continue;
        }
        int dx = 0, dy = 0;
        switch (key) {
        case 'w': case 'W': case KEY_UP: dy = -1; break;
        case 's': case 'S': case KEY_DOWN: dy = 1; break;
        case 'a': case 'A': case KEY_LEFT: dx = -1; break;
        case 'd': case 'D': case KEY_RIGHT: dx = 1; break;
        case 'e': case 'E': {
            int object = find_interaction();
            if (object < 0) {
                message = L"가구 바로 앞에서 가구 쪽을 바라보고 E를 누르세요.";
            } else if (object == OBJ_COMPUTER) {
                screen = SCREEN_TERMINAL;
            } else {
                screen = SCREEN_NOTE;
                pending_note = object;
            }
            break;
        }
        default: break;
        }

        if (screen == SCREEN_TERMINAL) {
            int shell_result = shell_run("data/case01");
            screen = SCREEN_HOUSE;
            if (shell_result == 0) {
                message = L"컴퓨터에서 돌아왔습니다.";
            } else {
                message = L"게임 데이터 폴더를 열지 못했습니다.";
            }
            draw_house(message);
            continue;
        }
        if (screen == SCREEN_NOTE) {
            show_note(pending_note);
            screen = SCREEN_HOUSE;
            message = L"다른 곳도 조사해 볼 수 있습니다.";
            draw_house(message);
            continue;
        }

        if (dx || dy) {
            facing_x = dx;
            facing_y = dy;
            if (!is_blocked(player_x + dx, player_y + dy)) {
                player_x += dx;
                player_y += dy;
                message = L"";
            } else {
                message = L"그쪽으로는 갈 수 없습니다.";
            }
        }
        draw_house(message);
    }

    endwin();
    return EXIT_SUCCESS;
}
