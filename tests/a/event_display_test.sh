#!/usr/bin/env bash
# guide.md A8 test (A-20): Guardian events shown in HOME (interfaces.md 10.5, 11.2).
# Part 1 runs the real game build (real Shell, real Guardian with C4 file
# monitoring) and changes data/case01/Evidence from outside. Part 2 runs the
# Guardian double guardian_lost.c, which injects ERROR and FILE_CHANGED events.
# Needs bash, tmux, and a UTF-8 locale. Usage from anywhere: tests/a/event_display_test.sh
set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
EVIDENCE="$ROOT/data/case01/Evidence"
MOVED="$ROOT/data/case01/Evidence.a8moved"
SESSION="case01-a8-$$"
WORK=$(mktemp -d) || exit 1
RC_FILE="$WORK/rc"
EVENTS="$WORK/events"
FAILS=0

cleanup() {
    tmux kill-session -t "$SESSION" 2>/dev/null
    [ -d "$MOVED" ] && [ ! -e "$EVIDENCE" ] && mv "$MOVED" "$EVIDENCE"
    rm -f "$EVIDENCE"/a8_*
    rm -rf "$WORK"
}
trap cleanup EXIT
make -s -C "$ROOT" case01 || { echo "build failed"; exit 1; }
make -s -C "$ROOT/tests/a" case01-guardian-lost || { echo "build failed"; exit 1; }

screen() { tmux capture-pane -p -t "$SESSION"; }
type_keys() { tmux send-keys -t "$SESSION" -l "$1"; sleep "${2:-0.3}"; }
press() { tmux send-keys -t "$SESSION" "$1"; sleep 0.3; }
shell_line() { tmux send-keys -t "$SESSION" -l "$1"; tmux send-keys -t "$SESSION" Enter; sleep "${2:-0.4}"; }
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
    sleep "${3:-0.5}"
    if screen | grep -Eq "$2"; then fail "$1 (found /$2/)"; else echo "ok   $1"; fi
}
expect_rc() {
    for _ in $(seq 60); do [ -s "$RC_FILE" ] && break; sleep 0.1; done
    if [ "$(cat "$RC_FILE" 2>/dev/null)" = "$2" ]; then echo "ok   $1"; else fail "$1 (rc $(cat "$RC_FILE" 2>/dev/null))"; fi
}
# inject LINES...: hand events to the Guardian double (part 2).
inject() { printf '%s\n' "$@" > "$EVENTS.tmp" && mv "$EVENTS.tmp" "$EVENTS"; sleep 0.4; }

# start_game BINARY [ENV...]
start_game() {
    local bin=$1; shift
    tmux kill-session -t "$SESSION" 2>/dev/null
    rm -f "$RC_FILE" "$EVENTS"
    tmux new-session -d -s "$SESSION" -x 100 -y 30 \
        "cd '$ROOT' && env LANG=C.UTF-8 TZ=UTC CASE01_EVENTS_FILE='$EVENTS' $* '$bin'; echo \$? > '$RC_FILE'; sleep 5"
    sleep 0.8
    # Leave the startup case briefing for HOME.
    tmux send-keys -t "$SESSION" Enter; sleep 0.3
}

# Paths are for the map in development.md 4.5 (as in clock_notice_test.sh).
START_TO_CLOCK="wwwddddddddddddddddddwwwwwddddddddddddddwwwwwwwwwww"
CLOCK_TO_WARDROBE="ssssddddddddddddd"
WARDROBE_TO_COFFEE="sssssaaaaaaaaaassaaaaaaaaaaaaaaaaaaawwwwwwaaaaaaaaaaaaaaaa"
COFFEE_TO_TRASH="ssssssssa"
TRASH_TO_COMPUTER="wwddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddwwwwwaaaaaaaaaaaa"
PROMPT="investigator@jy-pc:~"
SEEN="Guardian이 Evidence 폴더의 변화를 감지했습니다"

# Investigate the required objects up to the trash message (left open, A-11 pending).
to_trash() {
    type_keys "$START_TO_CLOCK" 2; type_keys "wde s" 0.6
    type_keys "$CLOCK_TO_WARDROBE" 1; type_keys "we " 0.5
    type_keys "$WARDROBE_TO_COFFEE" 2.5; type_keys "ae " 0.5
    type_keys "$COFFEE_TO_TRASH" 0.6; type_keys "ae" 0.5
}
to_shell() {
    to_trash
    type_keys "  " 0.5  # trash message, then the A-11 event
    type_keys "$TRASH_TO_COMPUTER" 4; type_keys "we" 0.6
    expect "E on the computer opens the Shell" "$PROMPT"
}
leave_shell() { shell_line "exit" 0.8; }

# ===== Part 1: real Guardian and C4 =====

# --- No FILE_CHANGED from starting the game (filesystem_prepare_case sets mtimes before guardian_start)
start_game "$ROOT/case01"
reject "fresh start: no FILE_CHANGED" "$SEEN" 2.5
to_shell
leave_shell
reject "Shell without file changes: no FILE_CHANGED" "$SEEN" 1.5

# --- Create, modify, delete from outside while in the Shell; shown after it, one at a time
type_keys " " 0.3; type_keys "we" 0.6
expect "Shell again" "$PROMPT"
touch "$EVIDENCE/a8_probe.txt"; sleep 0.3
printf 'x' >> "$EVIDENCE/a8_probe.txt"; sleep 0.3
rm "$EVIDENCE/a8_probe.txt"; sleep 0.6
reject "nothing is drawn over the Shell" "$SEEN" 0.2
leave_shell
expect "after the Shell: line 1" "^ {4}$SEEN\.$"
expect "created" "^ {4}Evidence/a8_probe\.txt 파일이 생성되었습니다\.$"
type_keys " " 0.4
expect "then modified" "^ {4}Evidence/a8_probe\.txt 파일이 수정되었습니다\.$"
type_keys " " 0.4
expect "then deleted" "^ {4}Evidence/a8_probe\.txt 파일이 삭제되었습니다\.$"
type_keys " " 0.4
reject "no more messages" "$SEEN|외 [0-9]+건"

# --- During exploration the event opens without a key
touch "$EVIDENCE/a8_live.txt"
expect "HOME idle: shown without a key" "Evidence/a8_live\.txt 파일이 생성되었습니다"
type_keys "d" 0.3
expect "movement does not close it" "Evidence/a8_live\.txt 파일이 생성되었습니다"
type_keys " " 0.3
rm "$EVIDENCE/a8_live.txt"
expect "delete shown too" "Evidence/a8_live\.txt 파일이 삭제되었습니다"
type_keys " " 0.3; type_keys "a" 0.3

# --- Not in the notebook; shown when HOME is back
press Tab
touch "$EVIDENCE/a8_note.txt"
reject "not shown in the notebook" "a8_note" 0.8
press Tab
expect "shown back in HOME" "Evidence/a8_note\.txt 파일이 생성되었습니다"
type_keys " " 0.3
rm "$EVIDENCE/a8_note.txt"
expect "its delete" "Evidence/a8_note\.txt 파일이 삭제되었습니다"
type_keys " " 0.3

# --- Overflow: 50 creates while in the Shell -> 32 shown, then one summary line
type_keys "we" 0.6
expect "Shell for the overflow" "$PROMPT"
for i in $(seq -w 1 50); do touch "$EVIDENCE/a8_flood_$i.txt"; done
sleep 1
leave_shell
shown=0
first=""
for _ in $(seq 60); do
    if screen | grep -Eq "외 [0-9]+건의 변경이 더 감지되었습니다\."; then break; fi
    if screen | grep -Eq "a8_flood_[0-9]+\.txt 파일이 생성되었습니다"; then
        shown=$((shown + 1))
        [ -z "$first" ] && first=$(screen | grep -Eo "a8_flood_[0-9]+" | head -1)
    fi
    type_keys " " 0.15
done
dropped=$(screen | sed -nE 's/.*외 ([0-9]+)건의 변경이 더 감지되었습니다\..*/\1/p')
if [ "$shown" -eq 32 ] && [ "${dropped:-0}" -eq 18 ]; then
    echo "ok   overflow: 32 shown (queue cap), then \"외 18건의 변경이 더 감지되었습니다.\""
else
    fail "overflow: shown $shown, summary ${dropped:-none} (expected 32 and 18)"
fi
if [ "$first" = "a8_flood_19" ]; then echo "ok   the 18 oldest were dropped (first shown: $first)"; else fail "first shown is ${first:-none}, expected a8_flood_19"; fi
expect "summary is one line in the message area" "^ {4}외 18건의 변경이 더 감지되었습니다\.$"
type_keys " " 0.3
reject "summary shown once" "외 [0-9]+건"

# --- Watched folder renamed: ERROR(MONITOR) shown once, the game goes on
type_keys "we" 0.6
expect "Shell for the rename" "$PROMPT"
mv "$EVIDENCE" "$MOVED"; sleep 0.6
mv "$MOVED" "$EVIDENCE"; sleep 0.3
leave_shell
expect "MONITOR error line 1" "^ {4}Guardian의 파일 감시가 중단되었습니다\.$"
expect "MONITOR error line 2" "^ {4}조사는 계속할 수 있습니다\.$"
type_keys " " 0.4
reject "MONITOR error shown once, no restart notice" "파일 감시가 중단|게임을 다시 시작해 주세요"
type_keys "s" 0.3; type_keys "w" 0.3
type_keys "we" 0.6
expect "the Shell still opens after the MONITOR error" "$PROMPT"
shell_line "ls"
expect "and works" "desktop_memo\.txt"
touch "$EVIDENCE/a8_after.txt"; sleep 0.5
leave_shell
reject "monitoring stopped: no more FILE_CHANGED" "$SEEN" 1
rm -f "$EVIDENCE/a8_after.txt"
for i in $(seq -w 1 50); do rm -f "$EVIDENCE/a8_flood_$i.txt"; done
type_keys "q" 0.3
expect_rc "q exits with 0" 0

# ===== Part 2: Guardian double with injected events =====
LOST="$ROOT/tests/a/case01-guardian-lost"

# --- Fatal ERROR: only the A6 notice, once
start_game "$LOST"
inject "ERROR 1"
expect "fatal ERROR(IPC): the A6 notice" "Guardian과 연결이 끊겼습니다\."
expect "with the restart line" "게임을 다시 시작해 주세요\."
reject "the error itself is not shown" "test error|파일 감시가 중단|기록을 남기지"
type_keys " " 0.4
reject "nothing after the notice" "Guardian과 연결이 끊겼습니다|test error|외 [0-9]+건" 0.8
type_keys "q" 0.3
expect_rc "q exits with 0" 0

start_game "$LOST"
inject "ERROR 2"
expect "fatal ERROR(INVALID_MESSAGE): the A6 notice" "게임을 다시 시작해 주세요\."
type_keys " " 0.4
reject "shown once" "Guardian과 연결이 끊겼습니다|test error" 0.8

# --- Non-fatal: each kind once
start_game "$LOST"
inject "ERROR 3" "ERROR 3" "ERROR 4" "ERROR 4" "ERROR 3"
expect "MONITOR shown" "^ {4}Guardian의 파일 감시가 중단되었습니다\.$"
type_keys " " 0.4
expect "then LOG, not a second MONITOR" "^ {4}Guardian 기록을 남기지 못했습니다\.$"
expect "LOG line 2" "^ {4}조사는 계속할 수 있습니다\.$"
type_keys " " 0.4
reject "no repeats" "파일 감시가 중단|기록을 남기지" 0.8
reject "no restart notice for non-fatal errors" "게임을 다시 시작해 주세요" 0
inject "ERROR 3" "ERROR 4"
reject "later MONITOR/LOG errors stay hidden" "파일 감시가 중단|기록을 남기지" 0.8

# --- Priority: ERROR > A-11 event > FILE_CHANGED (all pending when the trash message closes)
start_game "$LOST"
to_trash
expect "trash message open" "영수증|원두"
inject "FILE 1 p.txt" "ERROR 3"
reject "pending messages wait for the open message" "파일 감시가 중단|p\.txt" 0.3
type_keys " " 0.4
expect "1st: the MONITOR error" "Guardian의 파일 감시가 중단되었습니다"
type_keys " " 0.4
expect "2nd: the A-11 event" "작업실의 컴퓨터를 조사해야겠다"
type_keys " " 0.4
expect "3rd: FILE_CHANGED" "Evidence/p\.txt 파일이 생성되었습니다\."
type_keys " " 0.4
reject "then nothing" "$SEEN|작업실의 컴퓨터" 0.6

# --- Fatal ERROR together with file events: the notice first, file events still follow
inject "FILE 2 q.txt" "ERROR 1" "FILE 3 q.txt"
expect "fatal among file events: the notice first" "게임을 다시 시작해 주세요\."
type_keys " " 0.4
expect "then the file event queued before it" "Evidence/q\.txt 파일이 수정되었습니다\."
type_keys " " 0.4
reject "nothing after (no polling after UNAVAILABLE)" "$SEEN|Guardian과 연결이 끊겼습니다" 0.6

# --- Long path: cut to the message width, the close hint stays on its row
start_game "$LOST"
long=$(printf 'd%.0s' $(seq 110))
inject "FILE 1 $long.txt"
expect "long path ends with …" "^ {4}Evidence/d+…$"
expect "close hint not overwritten" "^ {4}\[SPACE / ENTER\] 닫기"
width=$(screen | grep -E "^ {4}Evidence/d+…$" | awk '{ print length($0) }')
if [ "${width:-999}" -le 96 ]; then echo "ok   long line fits in 96 columns ($width)"; else fail "long line is $width columns"; fi
type_keys "q" 0.3
expect_rc "q exits with 0" 0

if [ "$FAILS" -eq 0 ]; then echo; echo "PASS"; else echo; echo "$FAILS failed"; exit 1; fi
