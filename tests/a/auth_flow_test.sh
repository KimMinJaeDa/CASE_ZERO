#!/usr/bin/env bash
# guide.md A7 test (A-19): registration, automatic unlock, and reply timeout
# with the real game build (real Shell, real Guardian Process) in a 100x30
# tmux session. interfaces.md 14.2 registration, unlock, and timeout items.
# Needs bash, tmux, pgrep, and a UTF-8 locale. Usage from anywhere: tests/a/auth_flow_test.sh
set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN="$ROOT/case01"
SESSION="case01-a7-$$"
WORK=$(mktemp -d) || exit 1
RC_FILE="$WORK/rc"
FAILS=0

trap 'tmux kill-session -t "$SESSION" 2>/dev/null; rm -rf "$WORK"' EXIT
make -s -C "$ROOT" case01 || { echo "build failed"; exit 1; }

screen() { tmux capture-pane -p -t "$SESSION"; }
type_keys() { tmux send-keys -t "$SESSION" -l "$1"; sleep "${2:-0.3}"; }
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

start_game() {
    tmux kill-session -t "$SESSION" 2>/dev/null
    rm -f "$RC_FILE"
    tmux new-session -d -s "$SESSION" -x 100 -y 30 \
        "cd '$ROOT' && env LANG=C.UTF-8 TZ=UTC '$BIN'; echo \$? > '$RC_FILE'; sleep 5"
    sleep 0.8
    # Leave the startup case briefing for HOME.
    tmux send-keys -t "$SESSION" Enter; sleep 0.3
    GAME=$(pgrep -P "$(tmux list-panes -t "$SESSION" -F '#{pane_pid}')" -x case01)
    GUARDIAN=$(pgrep -P "$GAME")
    if [ -n "$GAME" ] && [ -n "$GUARDIAN" ]; then echo "ok   game $GAME started Guardian $GUARDIAN"; else fail "game or Guardian not found"; fi
}
expect_rc() {
    for _ in $(seq 60); do [ -s "$RC_FILE" ] && break; sleep 0.1; done
    if [ "$(cat "$RC_FILE" 2>/dev/null)" = "$2" ]; then echo "ok   $1"; else fail "$1 (rc $(cat "$RC_FILE" 2>/dev/null))"; fi
}
expect_reaped() {
    sleep 0.2
    if kill -0 "$GUARDIAN" 2>/dev/null; then fail "$1 (Guardian $GUARDIAN still exists)"; else echo "ok   $1"; fi
}

# Paths are for the map in development.md 4.5 (as in clock_notice_test.sh).
START_TO_CLOCK="wwwddddddddddddddddddwwwwwddddddddddddddwwwwwwwwwww"
CLOCK_TO_WARDROBE="ssssddddddddddddd"
WARDROBE_TO_COFFEE="sssssaaaaaaaaaassaaaaaaaaaaaaaaaaaaawwwwwwaaaaaaaaaaaaaaaa"
COFFEE_TO_TRASH="ssssssssa"
TRASH_TO_COMPUTER="wwddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddwwwwwaaaaaaaaaaaa"
PROMPT="investigator@jy-pc:~"

# Investigate everything story.md 9.8 requires, then open the Shell at the computer.
to_shell() {
    type_keys "$START_TO_CLOCK" 2; type_keys "wde s" 0.6
    type_keys "$CLOCK_TO_WARDROBE" 1; type_keys "we " 0.5
    type_keys "$WARDROBE_TO_COFFEE" 2.5; type_keys "ae " 0.5
    type_keys "$COFFEE_TO_TRASH" 0.6; type_keys "ae  " 0.8
    type_keys "$TRASH_TO_COMPUTER" 4; type_keys "we" 0.6
    expect "E on the computer opens the Shell" "$PROMPT"
}

# --- Registration and automatic unlock (14.2), access kept across re-entry
start_game
to_shell
shell_line "ls Evidence"
expect "Evidence is denied before the unlock" "차단했습니다"
shell_line "register desktop_memo.txt" 0.8
expect "wrong file: Guardian's judgment" "^ *증거로 인정되지 않음 *$"
expect "wrong file: then the Shell's line" "다른 증거를 등록해 주세요"
shell_line "clear"
shell_line "register Logs/.guardian.log" 0.8
expect "E-01: Guardian's acceptance" "^ *증거 등록 승인 *$"
expect "E-01: committed" "증거 등록: E-01 .*\(1/3\)"
shell_line "register Logs/.guardian.log" 0.8
expect "E-01 again stops before any hook" "이미 등록된 증거입니다: E-01"
count "no second acceptance line" "^ *증거 등록 승인 *$" 1
shell_line "ls Evidence"
expect "Evidence still denied with 1/3" "차단했습니다"
shell_line "clear"
shell_line "register Documents/audit_draft.txt" 0.8
expect "E-02: committed" "증거 등록: E-02 .*\(2/3\)"
reject "no unlock request at 2/3" "해제 승인|해제를 요청"
shell_line "register Logs/smart_doorlock.log" 1
expect "E-03: committed" "증거 등록: E-03 .*\(3/3\)"
expect "automatic unlock approved in the same command" "^ *해제 승인 *$"
count "Guardian accepted E-02 and E-03 (E-01 was cleared)" "^ *증거 등록 승인 *$" 2
shell_line "ls Evidence"
expect "Evidence is readable after the unlock" "account_handover_note.txt"
shell_line "exit"
expect "back in HOME" "컴퓨터에서 돌아왔습니다"
type_keys " " 0.3; type_keys "we" 0.6
expect "Shell again" "$PROMPT"
shell_line "ls Evidence"
expect "access kept after exit and re-entry" "account_handover_note.txt"
shell_line "register Logs/smart_doorlock.log" 0.8
expect "registered evidence again: no IPC" "이미 등록된 증거입니다: E-03"
reject "no second unlock" "이미 승인되었습니다"

# --- Guardian killed after the approval: the next hook revokes access (10.8)
kill -KILL "$GUARDIAN"; sleep 0.4
shell_line "clear"
shell_line "register desktop_memo.txt" 0.8
expect "hook FAILED with the restart message" "게임을 다시 시작해 주세요"
shell_line "ls Evidence"
expect "access revoked inside the hook" "차단했습니다"
shell_line "exit"
expect "HOME notice" "Guardian과 연결이 끊겼습니다"
type_keys " " 0.3; type_keys "q" 0.3
expect_rc "q exits with 0" 0
expect_reaped "killed Guardian reaped"

# --- Reply timeout: Guardian stopped, nothing committed, UNAVAILABLE (14.2)
start_game
to_shell
kill -STOP "$GUARDIAN"
start=$(date +%s%N)
shell_line "register Logs/.guardian.log" 0.1
expect "timeout: restart message" "게임을 다시 시작해 주세요" 6
waited=$(( ($(date +%s%N) - start) / 1000000 ))
if [ "$waited" -ge 2900 ] && [ "$waited" -le 4500 ]; then echo "ok   reply timeout after ${waited} ms"; else fail "reply timeout took ${waited} ms"; fi
reject "timeout: nothing committed" "증거 등록: E-01"
shell_line "register Logs/.guardian.log" 0.5
reject "timeout: retry is not committed either" "증거 등록: E-01"
count "timeout: retry fails at once with the restart message" "게임을 다시 시작해 주세요" 2
shell_line "ls Evidence"
expect "timeout: Evidence denied" "차단했습니다"
shell_line "exit"
expect "timeout: HOME notice" "Guardian과 연결이 끊겼습니다"
type_keys " " 0.3; type_keys "q" 0.3
expect_rc "q exits with 0 (guardian_stop kills the stopped child)" 0
expect_reaped "stopped Guardian reaped"

# --- Ctrl+C during a hook wait (14.2): clean shutdown, child reaped
start_game
to_shell
kill -STOP "$GUARDIAN"
shell_line "register Logs/.guardian.log" 0.5
tmux send-keys -t "$SESSION" C-c
expect_rc "Ctrl+C during the wait exits with 130" 130
expect_reaped "Guardian reaped after Ctrl+C"

if [ "$FAILS" -eq 0 ]; then echo; echo "PASS"; else echo; echo "$FAILS failed"; exit 1; fi
