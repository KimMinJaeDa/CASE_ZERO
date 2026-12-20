/*
 * B regression test: the Shell `help` text (team-approved wording, 2026-11-27).
 *
 * Runs `help` through the static execute_command() and checks every output line,
 * including the two blank separator lines, against the agreed text. It includes
 * src/shell/shell.c and needs no ncurses screen. Build and run from the repository root:
 *   gcc -std=c11 -Wall -Wextra -Isrc/shell -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
 *       tests/b/b_help_test.c src/evidence/evidence.c src/filesystem/filesystem.c \
 *       src/timeline/timeline.c -lncursesw -o /tmp/b_help_test
 *   /tmp/b_help_test
 */
#include "../../src/shell/shell.c"

#include <locale.h>

static const char *const EXPECTED[] = {
    "~$ help",
    "[기본 명령]",
    "ls [-a] [DIR]    파일 목록 (-a: 숨김 파일 포함)",
    "cd [DIR]         폴더 이동",
    "pwd              현재 위치",
    "cat FILE         파일 내용 보기",
    "stat FILE        파일 정보 (수정 시각 등)",
    "",
    "[수사 도구]",
    "timeline         파일을 수정 시각순으로 보기",
    "grep [-i] [-n] 문자열 FILE...  문자열 찾기 (-i 대소문자 무시, -n 줄 번호)",
    "find [DIR] [-name 패턴]        이름으로 파일 찾기 (예: -name '*.log')",
    "head/tail [-n N] FILE  파일 앞/뒤 N줄 보기 (기본 10줄)",
    "wc FILE          줄 수, 단어 수, 바이트 수 세기",
    "CMD | grep/head/tail/wc  파이프: 앞 명령의 출력을 이어 받기 (최대 3단계)",
    "register FILE    파일을 증거로 등록 (Guardian 인증)",
    "relate           등록한 증거 사이의 연결 고리 보기 (증거 2개 이상)",
    "",
    "clear  help  exit",
    "경로에 공백이 있으면 '작은따옴표'나 \"큰따옴표\"로 감싸세요.",
};

int main(void)
{
    setlocale(LC_ALL, "");
    static History history;
    char cwd[PATH_CAP] = "";
    int failures = 0;
    size_t expected_count = sizeof(EXPECTED) / sizeof(EXPECTED[0]);

    ShellAction action = execute_command(-1, cwd, "help", &history, NULL);
    if (action != ACTION_CONTINUE) {
        printf("FAIL  help returned action %d\n", (int)action);
        ++failures;
    }
    if (history.count != expected_count) {
        printf("FAIL  help printed %zu lines, expected %zu\n", history.count, expected_count);
        ++failures;
    }
    for (size_t i = 0; i < expected_count && i < history.count; ++i) {
        const char *row = history.rows[(history.first + i) % HISTORY_CAP];
        if (strcmp(row, EXPECTED[i]) == 0) {
            printf("PASS  line %2zu: %s\n", i, row);
        } else {
            printf("FAIL  line %2zu: got \"%s\", expected \"%s\"\n", i, row, EXPECTED[i]);
            ++failures;
        }
    }

    /* `help` takes no arguments; an extra argument still prints the usage line. */
    history.first = history.count = 0;
    execute_command(-1, cwd, "help me", &history, NULL);
    bool usage = history.count == 2 &&
                 strcmp(history.rows[(history.first + 1) % HISTORY_CAP], "usage: help") == 0;
    printf("%s  help with an argument prints usage\n", usage ? "PASS" : "FAIL");
    if (!usage) ++failures;

    printf("\n%s (%d failed)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures != 0;
}
