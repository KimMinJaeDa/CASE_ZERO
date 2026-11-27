#!/usr/bin/env bash
# guide.md A6 test: in-game clock (A-05), wardrobe memo, and the Guardian
# UNAVAILABLE notice in HOME (A-12). Runs the game with the real Shell and the
# Guardian double guardian_lost.c in a 100x30 tmux session.
# Needs bash, tmux, and a UTF-8 locale. Usage from anywhere: tests/a/clock_notice_test.sh
set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN="$ROOT/tests/a/case01-guardian-lost"
SESSION="case01-a6-$$"
WORK=$(mktemp -d) || exit 1
LOST="$WORK/lost"
RC_FILE="$WORK/rc"
FAILS=0

trap 'tmux kill-session -t "$SESSION" 2>/dev/null; rm -rf "$WORK"' EXIT
make -s -C "$ROOT/tests/a" case01-guardian-lost || { echo "build failed"; exit 1; }

screen() { tmux capture-pane -p -t "$SESSION"; }
type_keys() { tmux send-keys -t "$SESSION" -l "$1"; sleep "${2:-0.3}"; }
press() { tmux send-keys -t "$SESSION" "$1"; sleep 0.3; }
shell_line() { tmux send-keys -t "$SESSION" -l "$1"; tmux send-keys -t "$SESSION" Enter; sleep 0.3; }
fail() { echo "FAIL $1"; FAILS=$((FAILS + 1)); screen | sed 's/^/     | /'; }

# expect DESCRIPTION REGEX: wait up to 3 s for REGEX on the screen.
expect() {
    for _ in $(seq 30); do
        if screen | grep -Eq "$2"; then echo "ok   $1"; return; fi
        sleep 0.1
    done
    fail "$1 (expected /$2/)"
}
reject() {
    sleep 0.5
    if screen | grep -Eq "$2"; then fail "$1 (found /$2/)"; else echo "ok   $1"; fi
}

# start_game [ENV...]
start_game() {
    tmux kill-session -t "$SESSION" 2>/dev/null
    rm -f "$LOST" "$RC_FILE"
    tmux new-session -d -s "$SESSION" -x 100 -y 30 \
        "cd '$ROOT' && env LANG=C.UTF-8 TZ=${GAME_TZ:-UTC} CASE01_LOST_FILE='$LOST' $* '$BIN'; echo \$? > '$RC_FILE'; sleep 5"
    sleep 0.8
    # Leave the startup case briefing for HOME.
    tmux send-keys -t "$SESSION" Enter; sleep 0.3
}
expect_rc() {
    for _ in $(seq 30); do [ -s "$RC_FILE" ] && break; sleep 0.1; done
    if [ "$(cat "$RC_FILE" 2>/dev/null)" = "$2" ]; then echo "ok   $1"; else fail "$1 (rc $(cat "$RC_FILE" 2>/dev/null))"; fi
}

# Paths are for the map in development.md 4.5. Each ends on a fixed cell.
START_TO_CLOCK="wwwddddddddddddddddddwwwwwddddddddddddddwwwwwwwwwww"
CLOCK_TO_WARDROBE="ssssddddddddddddd"
WARDROBE_TO_COFFEE="sssssaaaaaaaaaassaaaaaaaaaaaaaaaaaaawwwwwwaaaaaaaaaaaaaaaa"
COFFEE_TO_TRASH="ssssssssa"
TRASH_TO_COMPUTER="wwddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddwwwwwaaaaaaaaaaaa"
COMPUTER_TO_CLOCK="sssddddddddddddssaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaawwwwwwwwwwaaaw"
CLOCK_TO_COMPUTER="sssssssssssdddddddddddddddddddddddddddddddddddddddddddwwwwwaaaaaaaaaaaa"

# look TIME DESCRIPTION: at the clock cell, investigate the clock and close the message.
look() {
    type_keys "de" 0.4
    expect "$2" "^ {4}11/14 $1 *$"
    type_keys " " 0.3
}

# --- Clock, wardrobe memo
GAME_TZ=America/New_York start_game
reject "the time is not always on screen" "11/1[0-9] [0-9][0-9]:"
type_keys "$START_TO_CLOCK" 2
look 14:00 "first interaction: the clock shows the start 14:00 (any TZ), movement adds nothing"
look 14:05 "re-investigation also takes 5 minutes"
press Tab; press Tab
type_keys "ssssss" 0.4; type_keys "e" 0.4
expect "E with no object" "조사할 수 있는 물건이 없습니다"
type_keys " " 0.3; type_keys "wwwwww" 0.4
look 14:10 "notebook, movement and E with no object add nothing"
type_keys "wde " 0.6; type_keys "s" 0.3
look 14:20 "photo frame and clock each added 5 minutes"
type_keys "$CLOCK_TO_WARDROBE" 1; type_keys "we" 0.4
expect "wardrobe memo line 1" "요즘 누군가 내 주변을 맴도는 것 같다. 모아 둔 자료가 새어 나가면 안 된다."
expect "wardrobe memo line 2" "무슨 일이 생겨도 Guardian이 기록을 지켜줄 것이다. — 재윤"
type_keys " " 0.3
type_keys "$WARDROBE_TO_COFFEE" 2.5; type_keys "ae " 0.5
type_keys "$COFFEE_TO_TRASH" 0.6; type_keys "ae" 0.5
touch "$LOST"

# --- Notice while a message is open: it waits, then comes before the A-11 event
reject "open message is not replaced by the notice" "Guardian과 연결이 끊겼습니다"
type_keys " " 0.3
expect "notice line 1 after the message is closed" "Guardian과 연결이 끊겼습니다."
expect "notice line 2 asks to restart" "게임을 다시 시작해 주세요."
type_keys "d" 0.3
expect "movement does not close the notice" "Guardian과 연결이 끊겼습니다."
type_keys " " 0.3
expect "then the A-11 event" "작업실의 컴퓨터를 조사해야겠다"
type_keys " " 0.3
reject "the notice is shown once" "Guardian과 연결이 끊겼습니다"

# 14:25 clock + 14:30 wardrobe + 14:35 coffee + 14:40 trash, then the computer (14:40 -> 14:45)
type_keys "$TRASH_TO_COMPUTER" 4; type_keys "we" 0.6
expect "E on the computer opens the Shell" "investigator@jy-pc:~"
shell_line "ls"; shell_line "cat desktop_memo.txt"; shell_line "stat Logs"; shell_line "exit"
expect "back in HOME" "컴퓨터에서 돌아왔습니다"
reject "no second notice after the Shell" "Guardian과 연결이 끊겼습니다"
type_keys "$COMPUTER_TO_CLOCK" 4
look 14:45 "opening the Shell adds 5 minutes, Shell commands add nothing"
type_keys "q" 0.3
expect_rc "q exits with 0 while Guardian is UNAVAILABLE" 0

# --- Blocked computer is an interaction; notice in HOME, not in the notebook
start_game
type_keys "$START_TO_CLOCK" 2; type_keys "$CLOCK_TO_COMPUTER" 3; type_keys "we" 0.4
expect "computer is blocked" "다른 곳을 좀 더 둘러보는 게 좋을 것 같다"
type_keys " " 0.3; type_keys "$COMPUTER_TO_CLOCK" 4
look 14:05 "blocked computer adds 5 minutes"
press Tab
touch "$LOST"
reject "notice does not show in the notebook" "Guardian과 연결이 끊겼습니다"
press Tab
expect "notice shows when HOME is back" "Guardian과 연결이 끊겼습니다."
press Enter
reject "Enter closes it" "Guardian과 연결이 끊겼습니다"
tmux kill-session -t "$SESSION"

# --- Idle HOME: the notice opens without a key, also with a small terminal
start_game
touch "$LOST"
expect "notice opens without a key" "게임을 다시 시작해 주세요."
tmux resize-window -t "$SESSION" -x 90 -y 25; sleep 0.4
expect "small terminal warning" "최소 100x30"
tmux resize-window -t "$SESSION" -x 100 -y 30; sleep 0.4
expect "notice redrawn after resize" "게임을 다시 시작해 주세요."
tmux kill-session -t "$SESSION"

# --- Guardian lost inside the Shell: revoked on return, notice in HOME
start_game CASE01_ACCESS=1
type_keys "$START_TO_CLOCK" 2; type_keys "wde s" 0.6
type_keys "$CLOCK_TO_WARDROBE" 1; type_keys "we " 0.5
type_keys "$WARDROBE_TO_COFFEE" 2.5; type_keys "ae " 0.5
type_keys "$COFFEE_TO_TRASH" 0.6; type_keys "ae  " 0.8
type_keys "$TRASH_TO_COMPUTER" 4; type_keys "we" 0.6
shell_line "ls Evidence"
expect "Evidence is readable first" "account_handover_note.txt"
touch "$LOST"; sleep 0.4
reject "notice does not show in the Shell" "Guardian과 연결이 끊겼습니다"
shell_line "exit"
expect "notice shows after the Shell" "Guardian과 연결이 끊겼습니다."
type_keys " " 0.3; type_keys "we" 0.6
shell_line "ls Evidence"
expect "Evidence access was revoked" "차단했습니다"
shell_line "exit"; type_keys "q" 0.3
expect_rc "q exits with 0" 0

# --- Guardian lost, then SIGTERM
start_game
touch "$LOST"; expect "notice before SIGTERM" "게임을 다시 시작해 주세요."
pkill -TERM -P "$(tmux list-panes -t "$SESSION" -F '#{pane_pid}')" -f case01-guardian-lost
expect_rc "SIGTERM exits with 143" 143

if [ "$FAILS" -eq 0 ]; then echo; echo "PASS"; else echo; echo "$FAILS failed"; exit 1; fi
