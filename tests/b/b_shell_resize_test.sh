#!/usr/bin/env bash
# B regression test: resizing the terminal while the Shell waits for a line (guide.md 8, B9).
# A resize ends getnstr() with KEY_RESIZE. It used to be handled like Enter, so it
#   - left an empty "~$" line in the history, and
#   - ran a half-typed command without Enter (even `register`, which goes to Guardian).
# Runs the real Shell with stub hooks (tests/b/b_shell_stub_hooks.c) in tmux and checks that
# a resize neither adds an empty line nor runs the typed text, that dropping typed text prints
# "입력이 취소되었습니다.", and that normal input still works. A last part closes the Shell's
# input (stdin from /dev/null) and checks that shell_run() returns SHELL_EXIT_ERROR (-1)
# instead of spinning on ERR.
# The case data is copied to a temporary directory. Needs bash, gcc, ncursesw, tmux and a
# UTF-8 locale. Usage from anywhere: tests/b/b_shell_resize_test.sh
set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
WORK=$(mktemp -d)
SESSION="case01-b-resize-$$"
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
cp -a "$ROOT/data/case01" "$WORK/case" || { echo "copy failed"; exit 1; }

screen() { tmux capture-pane -p -t "$SESSION"; }
# The whole pane including lines scrolled out of view (-S -).
screen_all() { tmux capture-pane -p -S - -t "$SESSION"; }
type_text() { tmux send-keys -t "$SESSION" -l "$1"; sleep 0.3; }
enter() { tmux send-keys -t "$SESSION" Enter; sleep 0.4; }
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

# reject DESCRIPTION REGEX: REGEX must not show up in the pane (scrollback included)
# at any point during the next 2 s, so late output is caught too.
reject() {
    for _ in $(seq 20); do
        if screen_all | grep -Eq "$2"; then
            echo "FAIL $1 (found /$2/)"; FAILS=$((FAILS + 1))
            screen_all | sed 's/^/     | /'
            return 1
        fi
        sleep 0.1
    done
    echo "ok   $1"
}

# count_matches REGEX: number of pane lines (scrollback included) matching REGEX.
count_matches() { screen_all | grep -Ec "$1"; }

# An echoed empty command: "~$" alone on a history row (the input prompt row has the user@host).
EMPTY_ECHO='^ +~\$ *$'

: > "$WORK/rc"
# ncurses draws on stdout, so stdout stays on the tmux pane; only the exit code goes to a file.
tmux new-session -d -s "$SESSION" -x 100 -y 30 \
    "LANG=C.UTF-8 '$BIN' '$WORK/case'; echo \$? > '$WORK/rc'; sleep 30"
sleep 0.8
expect "Shell started" "investigator@jy-pc:~\\$"

echo "== resize with an empty input line"
for size in "90 28" "120 40" "100 30"; do
    set -- $size
    resize "$1" "$2"
done
reject "no empty '~\$' line after three resizes" "$EMPTY_ECHO"
reject "no cancel notice when nothing was typed" "입력이 취소되었습니다"

echo "== resize with a half-typed command (no Enter)"
type_text "pwd"
resize 110 32
expect "dropped input is reported" "입력이 취소되었습니다\\."
reject "half-typed pwd was not run" "^ +~\\$ pwd"
reject "no pwd output" "^ +/ *$"
resize 100 30

type_text "register Logs/.guardian.log"
resize 90 28
reject "half-typed register was not run" "register Logs/\\.guardian\\.log"
reject "nothing was submitted to Guardian" "stub Guardian|증거 등록"
resize 100 30
# A tall window shows every history row, so a blank "~$" row cannot hide above the view.
resize 100 60
reject "still no empty '~\$' line" "$EMPTY_ECHO"
n=$(count_matches "입력이 취소되었습니다")
if [ "$n" -eq 2 ]; then echo "ok   one cancel notice per dropped input (2)"
else echo "FAIL expected 2 cancel notices, found $n"; FAILS=$((FAILS + 1)); fi
resize 100 30

echo "== normal input still works after resizes"
type_text "pwd"; enter
expect "pwd with Enter runs" "^ +~\\$ pwd"
expect "pwd prints /" "^ +/ *$"
type_text "register Logs/.guardian.log"; enter
expect "register with Enter reaches Guardian" "\\[stub Guardian\\] E-01 승인"
expect "and commits locally" "증거 등록: E-01 .*\\(1/3\\)"

type_text "exit"; enter
expect "exit returns from shell_run" "shell_run = 0 "
expect "only the Enter-ed register was submitted" "submit calls = 1,"
for _ in $(seq 30); do [ -s "$WORK/rc" ] && break; sleep 0.1; done
if [ "$(cat "$WORK/rc" 2>/dev/null)" = "0" ]; then echo "ok   test binary exits 0"
else echo "FAIL test binary exit code $(cat "$WORK/rc" 2>/dev/null)"; FAILS=$((FAILS + 1)); fi

echo "== closed input ends shell_run() with SHELL_EXIT_ERROR"
tmux kill-session -t "$SESSION" 2>/dev/null
rm -rf "$WORK/case"; cp -a "$ROOT/data/case01" "$WORK/case" || { echo "copy failed"; exit 1; }
: > "$WORK/rc"
# stdin is /dev/null, so every getnstr() returns ERR at once (like a closed pty).
tmux new-session -d -s "$SESSION" -x 100 -y 30 \
    "LANG=C.UTF-8 '$BIN' '$WORK/case' < /dev/null; echo \$? > '$WORK/rc'; sleep 30"
expect "shell_run returns -1 on closed input" "shell_run = -1 "
for _ in $(seq 30); do [ -s "$WORK/rc" ] && break; sleep 0.1; done
if [ "$(cat "$WORK/rc" 2>/dev/null)" = "0" ]; then echo "ok   test binary exits after closed input"
else echo "FAIL test binary exit code $(cat "$WORK/rc" 2>/dev/null)"; FAILS=$((FAILS + 1)); fi

echo
if [ "$FAILS" -eq 0 ]; then echo "PASS"; else echo "FAIL ($FAILS)"; fi
[ "$FAILS" -eq 0 ]
