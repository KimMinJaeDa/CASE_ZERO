#!/usr/bin/env bash
# guide.md A3 test: ACCUSATION -> wrong -> retry -> wrong -> retry -> correct -> exit.
# Runs the game built with the NOTE_CLOSED Shell double (tests/a/Makefile) in a
# 100x30 tmux session. Needs bash, tmux, and a UTF-8 locale.
# Usage from anywhere: tests/a/accusation_test.sh
set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN="$ROOT/tests/a/case01-note-closed"
SESSION="case01-a3-$$"
RC_FILE=$(mktemp)
FAILS=0

make -s -C "$ROOT/tests/a" || { echo "build failed"; exit 1; }

screen() { tmux capture-pane -p -t "$SESSION"; }
type_keys() { tmux send-keys -t "$SESSION" -l "$1"; sleep "${2:-0.3}"; }
press() { tmux send-keys -t "$SESSION" "$1"; sleep 0.3; }

# expect DESCRIPTION REGEX: wait up to 3 s for REGEX on the screen.
expect() {
    for _ in $(seq 30); do
        if screen | grep -Eq "$2"; then echo "ok   $1"; return 0; fi
        sleep 0.1
    done
    echo "FAIL $1 (expected /$2/)"; FAILS=$((FAILS + 1))
    screen | sed 's/^/     | /'
    return 1
}

# reject DESCRIPTION REGEX: REGEX must not be on the screen now.
reject() {
    if screen | grep -Eq "$2"; then
        echo "FAIL $1 (found /$2/)"; FAILS=$((FAILS + 1))
    else
        echo "ok   $1"
    fi
}

start_game() {
    : > "$RC_FILE"
    tmux new-session -d -s "$SESSION" -x 100 -y 30 \
        "cd '$ROOT' && LANG=C.UTF-8 '$BIN'; echo \$? > '$RC_FILE'"
    sleep 0.8
    # Leave the startup case briefing for HOME.
    tmux send-keys -t "$SESSION" Enter; sleep 0.3
}

game_rc() {
    for _ in $(seq 30); do
        [ -s "$RC_FILE" ] && { cat "$RC_FILE"; return; }
        sleep 0.1
    done
    echo "running"
}

# Investigate the four required objects (story.md 9.8) and enter the Shell
# double from the computer. Paths are for the map in development.md 4.5.
reach_accusation() {
    type_keys "wwwddddddddddddddddddwwwwwddddddddddddddwwwwwwwddddddddddddd" 2.5  # to the wardrobe
    type_keys "we " 0.5
    type_keys "aaaaawwwaaaaaaaaww" 1                                            # photo frame
    type_keys "de " 0.5
    type_keys "ssssssssssssaaaaaaaaaaaaaaaawwwwwwwaaaaaaaaaaaaaaaaaaaaaa" 2.5   # coffee bag
    type_keys "se " 0.5
    type_keys "ddddddssssssssaaaaaaaa" 1                                         # kitchen trash
    type_keys "se " 0.5
    expect "A-11 event after the fourth object" "작업실의 컴퓨터를 조사해야겠다"
    type_keys " " 0.3
    type_keys "wdddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddwwwwwaaaaaaaaaa" 4
    type_keys "we" 0.5                                                           # computer -> Shell double
}

trap 'tmux kill-session -t "$SESSION" 2>/dev/null; rm -f "$RC_FILE"' EXIT

start_game
reach_accusation
expect "NOTE_CLOSED -> ACCUSATION screen" "범인을 지목하세요\."
expect "suspects in 가나다 order, cursor on 강민호" "^ +> 강민호"
reject "real culprit is not the default choice" "^ +> 김성윤"

type_keys "q"
expect "q is ignored on ACCUSATION" "범인을 지목하세요\."

press Enter
expect "Enter asks for confirmation" "강민호를 범인으로 지목합니다\. 확실합니까\?"
expect "confirmation starts at 아니오" "\[아니오\]"
press Enter
reject "아니오 returns to the list" "확실합니까"

press Enter
press Right
expect "Right moves to 예" "\[예\]"
press Enter
expect "wrong suspect -> CASE UNRESOLVED" "CASE UNRESOLVED"
reject "wrong ending does not name the culprit" "김성윤"
expect "강민호 wrong: his question" "^ +그 시각, 강민호는 어디에 있었습니까\? *$"
expect "강민호 wrong: the common hint under it" "^ +기록된 내용과 그 기록이 만들어진 시각이 서로 맞는지 확인해 보십시오\. *$"
reject "강민호 wrong: not 최형우's question" "최형우가 이 집을 나간 뒤, 누가 들어왔습니까\?"
expect "hints stay above the retry line" "Enter 다시 추리하기"
type_keys "q"
expect "q is ignored on the ending" "CASE UNRESOLVED"

press Enter
expect "Enter retries: back to ACCUSATION, cursor kept" "^ +> 강민호"
press Up
expect "Up wraps to 최형우" "^ +> 최형우"
press Enter
press Right
press Enter
expect "최형우 -> CASE UNRESOLVED" "CASE UNRESOLVED"
expect "최형우 wrong: his question" "^ +최형우가 이 집을 나간 뒤, 누가 들어왔습니까\? *$"
expect "최형우 wrong: the common hint" "^ +기록된 내용과 그 기록이 만들어진 시각이 서로 맞는지 확인해 보십시오\. *$"
reject "최형우 wrong: not 강민호's question" "그 시각, 강민호는 어디에 있었습니까\?"
tmux resize-window -t "$SESSION" -x 80 -y 24; sleep 0.4
expect "80x24 on CASE UNRESOLVED: size notice" "최소 100x30"
reject "80x24: no cut-off hint" "확인해 보십시오|어디에 있었습니까|누가 들어왔습니까"
tmux resize-window -t "$SESSION" -x 100 -y 30; sleep 0.4
expect "CASE UNRESOLVED hints redrawn after resize" "^ +최형우가 이 집을 나간 뒤, 누가 들어왔습니까\? *$"
press Enter

tmux resize-window -t "$SESSION" -x 90 -y 25; sleep 0.4
expect "small terminal warning on ACCUSATION" "최소 100x30"
tmux resize-window -t "$SESSION" -x 100 -y 30; sleep 0.4
expect "ACCUSATION redrawn after resize" "^ +> 최형우"

press Down
expect "Down wraps to 강민호" "^ +> 강민호"
press Down
expect "Down moves to 김성윤" "^ +> 김성윤"
press Enter
expect "confirmation names 김성윤" "김성윤을 범인으로 지목합니다\. 확실합니까\?"
press Right
press Enter
expect "김성윤 -> CASE CLOSED" "CASE CLOSED"
expect "CASE CLOSED summary" "강민호 계정으로 컴퓨터에 로그인"
reject "CASE CLOSED shows no wrong-ending hints" "기록된 내용과 그 기록이 만들어진 시각이 서로 맞는지 확인해 보십시오\.|그 시각, 강민호는 어디에 있었습니까\?|최형우가 이 집을 나간 뒤, 누가 들어왔습니까\?"
press Enter
rc=$(game_rc)
[ "$rc" = "0" ] && echo "ok   Enter on CASE CLOSED exits with 0" \
                || { echo "FAIL Enter on CASE CLOSED: rc=$rc"; FAILS=$((FAILS + 1)); }
tmux kill-session -t "$SESSION" 2>/dev/null

# SIGTERM while on ACCUSATION ends the game with 128 + 15.
start_game
reach_accusation
expect "second run reaches ACCUSATION" "범인을 지목하세요\."
# Match the game process by name (15-character kernel name), not the wrapping shell.
shell_pid=$(tmux list-panes -t "$SESSION" -F '#{pane_pid}')
pkill -TERM -P "$shell_pid" -x case01-note-clo
rc=$(game_rc)
[ "$rc" = "143" ] && echo "ok   SIGTERM on ACCUSATION exits with 143" \
                  || { echo "FAIL SIGTERM on ACCUSATION: rc=$rc"; FAILS=$((FAILS + 1)); }

echo
if [ "$FAILS" -eq 0 ]; then echo "PASS"; exit 0; fi
echo "$FAILS check(s) failed"; exit 1
