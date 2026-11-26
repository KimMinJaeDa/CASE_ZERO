#!/usr/bin/env bash
# B regression test: the final note viewer survives small terminals (guide.md 8, B9).
# Runs the real Shell with stub hooks (tests/b/b_shell_stub_hooks.c) in tmux, opens the
# note, and checks that
#   - below 80x20 the viewer shows a resize notice instead of overlapping text,
#   - q closes the note even while the notice is shown,
#   - a line wider than the screen is clipped instead of wrapping onto the next row,
#   - growing the window back redraws the full note,
#   - a resize at the "아무 키나 누르면" prompt after closing is not taken as a key press.
# The case data is copied to a temporary directory; the copy's note gets one extra long
# line so clipping is exercised. Needs bash, gcc, ncursesw, tmux and a UTF-8 locale.
# Usage from anywhere: tests/b/b_note_resize_test.sh
set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
WORK=$(mktemp -d)
SESSION="case01-b-note-$$"
FAILS=0

cleanup() {
    tmux kill-session -t "$SESSION" 2>/dev/null
    rm -rf "$WORK"
}
trap cleanup EXIT

BIN="$WORK/b_shell_test"
gcc -std=c11 -Wall -Wextra -I"$ROOT/src/shell" -I"$ROOT/src/evidence" -I"$ROOT/src/filesystem" \
    -I"$ROOT/src/timeline" "$ROOT/tests/b/b_shell_stub_hooks.c" "$ROOT/src/shell/shell.c" \
    "$ROOT/src/evidence/evidence.c" "$ROOT/src/filesystem/filesystem.c" \
    "$ROOT/src/timeline/timeline.c" -lncursesw -o "$BIN" || { echo "build failed"; exit 1; }

LONG_LINE="이 줄은 화면보다 길게 만든 시험용 줄이다. 오른쪽 끝에서 잘려야 하고 다음 줄로 넘어가면 안 된다. 끝표시WRAPMARK"

screen() { tmux capture-pane -p -t "$SESSION"; }
send_line() { tmux send-keys -t "$SESSION" -l "$1"; tmux send-keys -t "$SESSION" Enter; sleep 0.4; }
press() { tmux send-keys -t "$SESSION" "$1"; sleep 0.4; }
resize() { tmux resize-window -t "$SESSION" -x "$1" -y "$2"; sleep 0.6; }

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
        screen | sed 's/^/     | /'
    else
        echo "ok   $1"
    fi
}

# Start the stub Shell on a fresh case copy and open the note (3 registrations unlock it).
open_note() {
    tmux kill-session -t "$SESSION" 2>/dev/null
    rm -rf "$WORK/case"
    cp -a "$ROOT/data/case01" "$WORK/case" || { echo "copy failed"; exit 1; }
    printf '%s\n' "$LONG_LINE" >> "$WORK/case/Evidence/account_handover_note.txt"
    : > "$WORK/rc"
    # ncurses draws on stdout, so stdout stays on the tmux pane; only the exit code goes to a file.
    tmux new-session -d -s "$SESSION" -x 100 -y 30 \
        "LANG=C.UTF-8 '$BIN' '$WORK/case'; echo \$? > '$WORK/rc'; sleep 30"
    sleep 0.8
    send_line "register Logs/.guardian.log"
    send_line "register Documents/audit_draft.txt"
    send_line "register Logs/smart_doorlock.log"
    send_line "cd Evidence"
    send_line "cat account_handover_note.txt"
    expect "note opens at 100x30" "q: 닫기"
}

# expect_rc DESCRIPTION CODE: wait up to 3 s for the test binary to exit with CODE.
expect_rc() {
    for _ in $(seq 30); do
        if [ -s "$WORK/rc" ]; then
            if [ "$(cat "$WORK/rc")" = "$2" ]; then echo "ok   $1"; return 0; fi
            break
        fi
        sleep 0.1
    done
    echo "FAIL $1 (exit code: $(cat "$WORK/rc" 2>/dev/null || echo none), expected $2)"
    FAILS=$((FAILS + 1))
    return 1
}

echo "== run 1: shrink, grow back, close normally"
open_note
expect "note text shown" "민호 계정\(minho\) 비밀번호를 알려줬다"
expect "long line is drawn" "이 줄은 화면보다 길게"
reject "long line is clipped (its end is not shown)" "WRAPMARK"
reject "long line does not wrap onto the next row" "^[^ ]"

for size in "70 18" "40 10" "79 20" "80 19"; do
    set -- $size
    resize "$1" "$2"
    expect "${1}x${2}: resize notice" "Terminal too small"
    reject "${1}x${2}: no note text under the notice" "민호|한결데이터|q: 닫기"
done

resize 80 20
expect "80x20: note drawn again" "q: 닫기"
reject "80x20: no resize notice" "Terminal too small"
reject "80x20: nothing wraps onto column 0" "^[^ ]"

resize 100 30
expect "100x30: header back" "account_handover_note.txt"
expect "100x30: first line back" "\[메모\] 2026-11-03"
expect "100x30: last original line back" "점검 끝나면 둘 다 꼭 바꿀 것\."
reject "100x30: nothing wraps onto column 0" "^[^ ]"

press q
expect "q closes the note" "메모를 닫았습니다\."
resize 90 25
resize 100 30
expect "a resize at the close prompt is not taken as a key" "아무 키나 누르면 범인 지목으로"
press x
expect "shell_run returns NOTE_CLOSED" "shell_run = 1 "
expect_rc "test binary exits 0" 0

echo "== run 2: close with q while the resize notice is shown"
open_note
resize 70 18
expect "70x18: resize notice" "Terminal too small"
press q
resize 100 30
expect "q under the notice closed the note" "메모를 닫았습니다\."
press x
expect "shell_run returns NOTE_CLOSED" "shell_run = 1 "
expect_rc "test binary exits 0" 0

echo
if [ "$FAILS" -eq 0 ]; then echo "PASS"; else echo "FAIL ($FAILS)"; fi
[ "$FAILS" -eq 0 ]
