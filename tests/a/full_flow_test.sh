#!/usr/bin/env bash
# guide.md A9 test: one whole game with the real game build (real Shell, real
# Guardian Process, no test double) in a 100x30 tmux session.
# HOME -> Shell -> E-01..E-03 -> automatic unlock -> final note -> NOTE_CLOSED
# -> ACCUSATION -> wrong -> retry -> correct -> exit 0 -> Guardian reaped.
# Needs bash, tmux, pgrep, and a UTF-8 locale. Usage from anywhere: tests/a/full_flow_test.sh
set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN="$ROOT/case01"
SESSION="case01-a9-$$"
WORK=$(mktemp -d) || exit 1
RC_FILE="$WORK/rc"
FAILS=0

trap 'tmux kill-session -t "$SESSION" 2>/dev/null; rm -rf "$WORK"' EXIT
make -s -C "$ROOT" case01 || { echo "build failed"; exit 1; }

screen() { tmux capture-pane -p -t "$SESSION"; }
type_keys() { tmux send-keys -t "$SESSION" -l "$1"; sleep "${2:-0.3}"; }
press() { tmux send-keys -t "$SESSION" "$1"; sleep "${2:-0.3}"; }
shell_line() { tmux send-keys -t "$SESSION" -l "$1"; tmux send-keys -t "$SESSION" Enter; sleep "${2:-0.4}"; }
fail() { echo "FAIL $1"; FAILS=$((FAILS + 1)); screen | sed 's/^/     | /'; }

# expect DESCRIPTION REGEX [SECONDS]: wait for REGEX on the screen.
expect() {
    for _ in $(seq $(( ${3:-3} * 10 ))); do
        if screen | grep -Eq "$2"; then echo "ok   $1"; return; fi
        sleep 0.1
    done
    fail "$1 (expected /$2/)"
}
# reject DESCRIPTION REGEX: REGEX must not be on the screen.
reject() {
    sleep 0.4
    if screen | grep -Eq "$2"; then fail "$1 (found /$2/)"; else echo "ok   $1"; fi
}
# count DESCRIPTION REGEX N: REGEX appears on exactly N screen lines.
count() {
    local n
    n=$(screen | grep -Ec "$2")
    if [ "$n" -eq "$3" ]; then echo "ok   $1"; else fail "$1 ($n lines match /$2/, expected $3)"; fi
}

# Processes running this build ($BIN), to find leftovers (the game and Guardian share it).
bin_pids() { for exe in /proc/[0-9]*/exe; do [ "$(readlink "$exe" 2>/dev/null)" = "$BIN" ] && { d=${exe%/exe}; echo "${d#/proc/}"; }; done | sort; }

# dim_hints DESCRIPTION N: exactly N "???" hint lines, each drawn dim (SGR 2).
dim_hints() {
    local all dim
    all=$(screen | grep -c '???')
    dim=$(tmux capture-pane -e -p -t "$SESSION" | grep '???' | grep -c $'\e\[2m')
    if [ "$all" -eq "$2" ] && [ "$dim" -eq "$2" ]; then echo "ok   $1"; else fail "$1 ($all hint lines, $dim dim, expected $2)"; fi
}
FILE_NAMES="\\.log|\\.txt|Logs/|Documents/|Evidence/|Messenger/|audit|doorlock|guardian"

start_game() {
    rm -f "$RC_FILE"
    BASELINE=$(bin_pids)
    tmux new-session -d -s "$SESSION" -x 100 -y 30 \
        "cd '$ROOT' && env LANG=C.UTF-8 TZ=UTC '$BIN'; echo \$? > '$RC_FILE'; sleep 5"
    sleep 0.8
    # Leave the startup case briefing for HOME.
    tmux send-keys -t "$SESSION" Enter; sleep 0.3
    PANE=$(tmux list-panes -t "$SESSION" -F '#{pane_pid}')
    GAME=$(pgrep -P "$PANE" -x case01)
    GUARDIAN=$(pgrep -P "$GAME")
    if [ -n "$GAME" ] && [ -n "$GUARDIAN" ]; then echo "ok   game $GAME started Guardian $GUARDIAN"; else fail "game or Guardian not found"; fi
}
game_alive() { [ -n "$GAME" ] && kill -0 "$GAME" 2>/dev/null && [ ! -s "$RC_FILE" ]; }
expect_rc() {
    for _ in $(seq 60); do [ -s "$RC_FILE" ] && break; sleep 0.1; done
    if [ "$(cat "$RC_FILE" 2>/dev/null)" = "$2" ]; then echo "ok   $1"; else fail "$1 (rc $(cat "$RC_FILE" 2>/dev/null))"; fi
}

# Paths are for the map in development.md 4.5 (as in auth_flow_test.sh).
START_TO_CLOCK="wwwddddddddddddddddddwwwwwddddddddddddddwwwwwwwwwww"
CLOCK_TO_WARDROBE="ssssddddddddddddd"
WARDROBE_TO_COFFEE="sssssaaaaaaaaaassaaaaaaaaaaaaaaaaaaawwwwwwaaaaaaaaaaaaaaaa"
COFFEE_TO_TRASH="ssssssssa"
TRASH_TO_COMPUTER="wwddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddwwwwwaaaaaaaaaaaa"
PROMPT="investigator@jy-pc:~"
NOTE="Evidence/account_handover_note.txt"
NOTE_LINE="민호 계정\(minho\) 비밀번호를 알려줬다"

# --- 1. HOME: the four objects story.md 9.8 requires, then the computer opens the Shell
start_game
type_keys "$START_TO_CLOCK" 2; type_keys "wde s" 0.6
type_keys "$CLOCK_TO_WARDROBE" 1; type_keys "we " 0.5
type_keys "$WARDROBE_TO_COFFEE" 2.5; type_keys "ae " 0.5
type_keys "$COFFEE_TO_TRASH" 0.6; type_keys "ae" 0.5
expect "fourth object: kitchen trash message" "원두 구매 영수증이 있다"
type_keys " " 0.5
# The A-11 event waits for the open message, then opens by itself (clock_notice_test.sh).
expect "A-11 event after the fourth object" "작업실의 컴퓨터를 조사해야겠다"
type_keys " " 0.5
press Tab
expect "notebook 0 / 3" "등록한 증거 \(0 / 3\)"
expect "0/3: E-01 hint" "^ +\?\?\? — 누군가 보호된 영역에 접근하려 한 흔적이 있다 *$"
expect "0/3: E-02 hint" "^ +\?\?\? — 사건 당일 누군가 고쳐 쓴 문서가 있다 *$"
expect "0/3: E-03 hint" "^ +\?\?\? — 그날 밤 이 집을 드나든 기록이 있다 *$"
dim_hints "0/3: three hints, all dim" 3
reject "0/3: no IDs or titles yet" "E-0[123] "
reject "0/3: no file names or paths" "$FILE_NAMES"
press Tab
type_keys "$TRASH_TO_COMPUTER" 4; type_keys "we" 0.6
expect "E on the computer opens the Shell" "$PROMPT"

# --- 2. Before registration the final note is denied (6.5 second gate)
shell_line "cat $NOTE" 0.6
expect "note denied before the unlock" "cat: $NOTE: Guardian이 접근을 차단했습니다"
reject "no viewer before the unlock" "q: 닫기"
shell_line "ls Evidence"
expect "Evidence listing denied before the unlock" "차단했습니다"

# --- 3. E-01, E-02, E-03 -> 3/3 and automatic unlock
shell_line "clear"
shell_line "register Logs/.guardian.log" 0.8
expect "E-01 committed" "증거 등록: E-01 .*\(1/3\)"
shell_line "exit"
expect "1/3: back in HOME" "컴퓨터에서 돌아왔습니다"
type_keys " " 0.3
press Tab
expect "notebook 1 / 3" "등록한 증거 \(1 / 3\)"
expect "1/3: E-01 shows its ID and title" "^ +E-01 +Guardian 접근 및 삭제 시도 로그 *$"
reject "1/3: E-01 hint replaced" "\?\?\? — 누군가 보호된 영역에 접근하려 한 흔적이 있다"
expect "1/3: E-02 hint" "^ +\?\?\? — 사건 당일 누군가 고쳐 쓴 문서가 있다 *$"
expect "1/3: E-03 hint" "^ +\?\?\? — 그날 밤 이 집을 드나든 기록이 있다 *$"
dim_hints "1/3: two hints, both dim" 2
reject "1/3: no file names or paths" "$FILE_NAMES"
press Tab
type_keys "we" 0.6
expect "1/3: Shell again" "$PROMPT"
shell_line "clear"
shell_line "register Documents/audit_draft.txt" 0.8
expect "E-02 committed" "증거 등록: E-02 .*\(2/3\)"
reject "no unlock at 2/3" "^ *해제 승인 *$"
shell_line "register Logs/smart_doorlock.log" 1
expect "E-03 committed" "증거 등록: E-03 .*\(3/3\)"
expect "automatic unlock approved by Guardian" "^ *해제 승인 *$"
shell_line "exit"
expect "back in HOME" "컴퓨터에서 돌아왔습니다"
type_keys " " 0.3
press Tab
expect "notebook: 3 / 3" "등록한 증거 \(3 / 3\)"
count "notebook lists E-01, E-02, E-03" "^ +E-0[123] " 3
dim_hints "3/3: no hints left" 0
press Tab
type_keys "we" 0.6
expect "Shell again" "$PROMPT"
shell_line "clear"
shell_line "ls Evidence"
expect "Evidence readable after the unlock" "account_handover_note.txt"

# --- 4. cat opens the viewer; the Shell does not return while it is open
shell_line "cat $NOTE" 0.8
expect "viewer opens" "q: 닫기"
expect "viewer shows the note" "$NOTE_LINE"
type_keys "x" 0.5
reject "other keys keep the viewer: no prompt" "$PROMPT"
reject "other keys keep the viewer: no ACCUSATION" "범인을 지목하세요"
if game_alive; then echo "ok   game still running with the viewer open"; else fail "game ended with the viewer open"; fi

# --- 5. q closes it; the next key leaves the Shell with NOTE_CLOSED -> ACCUSATION
type_keys "q" 0.6
expect "closed: back on the Evidence screen" "메모를 닫았습니다\."
expect "closed: any-key prompt" "아무 키나 누르면 범인 지목으로 넘어갑니다\."
reject "not yet ACCUSATION before the key" "범인을 지목하세요"
type_keys " " 0.6
expect "NOTE_CLOSED -> ACCUSATION" "범인을 지목하세요\."
expect "cursor on 강민호" "^ +> 강민호"

# --- 6. 강민호 -> CASE UNRESOLVED -> retry -> 김성윤 -> CASE CLOSED -> rc 0
press Enter
expect "confirmation for 강민호" "강민호를 범인으로 지목합니다\. 확실합니까\?"
press Right
press Enter
expect "강민호 -> CASE UNRESOLVED" "CASE UNRESOLVED"
expect "retry offered" "Enter 다시 추리하기"
press Enter
expect "retry: back to ACCUSATION" "범인을 지목하세요\."
press Down
expect "Down moves to 김성윤" "^ +> 김성윤"
press Enter
expect "confirmation for 김성윤" "김성윤을 범인으로 지목합니다\. 확실합니까\?"
press Right
press Enter
expect "김성윤 -> CASE CLOSED" "CASE CLOSED"
expect "CASE CLOSED offers exit" "Enter 게임 종료"
press Enter
expect_rc "Enter on CASE CLOSED exits with 0" 0

# --- 7. After the exit: Guardian reaped, nothing left behind
sleep 0.2
if [ -n "$GUARDIAN" ] && [ ! -e "/proc/$GUARDIAN" ]; then echo "ok   Guardian $GUARDIAN reaped"; else fail "Guardian $GUARDIAN still exists"; fi
if [ -n "$GAME" ] && [ ! -e "/proc/$GAME" ]; then echo "ok   game $GAME gone"; else fail "game $GAME still exists"; fi
left=$(pgrep -P "$PANE" | while read -r pid; do [ "$(cat "/proc/$pid/comm" 2>/dev/null)" = "sleep" ] || echo "$pid"; done)
if [ -z "$left" ]; then echo "ok   no other process left under the pane"; else fail "left under the pane: $left"; fi
orphans=$(comm -13 <(echo "$BASELINE") <(bin_pids) | grep -v '^$')
if [ -z "$orphans" ]; then echo "ok   no orphan $BIN process"; else fail "orphan $BIN processes: $orphans"; fi

if [ "$FAILS" -eq 0 ]; then echo; echo "PASS"; else echo; echo "$FAILS failed"; exit 1; fi
