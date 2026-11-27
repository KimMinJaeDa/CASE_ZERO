#!/usr/bin/env bash
# Startup case briefing (story.md 8.1 step 2) with the real game build in tmux:
# shown first, every text line on screen at the game minimum 100x30, only
# Enter leaves it, no game time passes while it is shown, below 100x30 it
# shows the same size notice as the other screens, and Ctrl+C on it shuts
# down cleanly.
# Needs bash, tmux, pgrep, and a UTF-8 locale. Usage from anywhere: tests/a/briefing_test.sh
set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN="$ROOT/case01"
SESSION="case01-brief-$$"
WORK=$(mktemp -d) || exit 1
RC_FILE="$WORK/rc"
FAILS=0

trap 'tmux kill-session -t "$SESSION" 2>/dev/null; rm -rf "$WORK"' EXIT
make -s -C "$ROOT" case01 || { echo "build failed"; exit 1; }

screen() { tmux capture-pane -p -t "$SESSION"; }
type_keys() { tmux send-keys -t "$SESSION" -l "$1"; sleep "${2:-0.3}"; }
press() { tmux send-keys -t "$SESSION" "$1"; sleep "${2:-0.3}"; }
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

# The briefing text lines in order, without indentation (blank lines may be left out).
cat > "$WORK/expected" <<'EOF'
========================================
CASE ZERO
DIGITAL FORENSICS UNIT
========================================
CASE 01. 김재윤 사망 사건
[ 사건 개요 ]
발생일: 11월 13일 (금)
부검 추정 사망 시각: 21:00 ~ 23:00
수사 일시: 11월 14일 (토) 14:00
프리랜서 보안 개발자 김재윤이 자택 작업실에서
사망한 채 발견되었다.
현장에는 켜진 채 남겨진 컴퓨터와 각종
디지털 자료가 남아 있다.
[ 주요 관계자 ]
강민호 - 김재윤의 동업자
최형우 - 김재윤의 오랜 친구
김성윤 - 한결데이터 보안팀장, 의뢰인
[ 수사 목표 ]
당신은 본 사건에 파견된 디지털 포렌식 수사관이다.
피해자의 컴퓨터에서 디지털 증거를 찾아 등록하고,
이를 바탕으로 사건의 범인을 지목하라.
----------------------------------------
[ ENTER ] 수사 시작
========================================
EOF

# full_text DESCRIPTION ROWS: every text line is on screen, in order, uncut, in ROWS screen rows.
full_text() {
    sleep 0.4
    screen | sed -e 's/^ *//' -e 's/ *$//' | grep -v '^$' > "$WORK/shown"
    local rows
    rows=$(screen | wc -l)
    if diff -q "$WORK/expected" "$WORK/shown" >/dev/null && [ "$rows" -eq "$2" ]; then
        echo "ok   $1"
    else
        fail "$1 (rows $rows, expected $2)"
        diff "$WORK/expected" "$WORK/shown" | sed 's/^/     ! /'
    fi
}

start_game() {
    tmux kill-session -t "$SESSION" 2>/dev/null
    rm -f "$RC_FILE"
    tmux new-session -d -s "$SESSION" -x "$1" -y "$2" \
        "cd '$ROOT' && env LANG=C.UTF-8 TZ=UTC '$BIN'; echo \$? > '$RC_FILE'; sleep 5"
    sleep 0.8
    PANE=$(tmux list-panes -t "$SESSION" -F '#{pane_pid}')
    GAME=$(pgrep -P "$PANE" -x case01)
    GUARDIAN=$(pgrep -P "$GAME")
    if [ -n "$GAME" ] && [ -n "$GUARDIAN" ]; then echo "ok   game $GAME started Guardian $GUARDIAN"; else fail "game or Guardian not found"; fi
}
expect_rc() {
    for _ in $(seq 60); do [ -s "$RC_FILE" ] && break; sleep 0.1; done
    if [ "$(cat "$RC_FILE" 2>/dev/null)" = "$2" ]; then echo "ok   $1"; else fail "$1 (rc $(cat "$RC_FILE" 2>/dev/null))"; fi
}

START_TO_CLOCK="wwwddddddddddddddddddwwwwwddddddddddddddwwwwwwwwwww"
HOME_TITLE="김재윤의 집"

# --- 100x30: the briefing comes first, with every text line
start_game 100 30
expect "briefing first" "\[ ENTER \] 수사 시작"
reject "not HOME yet" "$HOME_TITLE"
full_text "100x30: every text line, in order, uncut" 30

# --- Only Enter leaves it; no game time passes while it is shown
type_keys "q" 0.4
type_keys "eeewasd" 0.4
press Tab; press " "; press Escape
expect "q, E, movement, Tab, Space, Esc keep the briefing" "\[ ENTER \] 수사 시작"
reject "still not HOME" "$HOME_TITLE"
if [ ! -s "$RC_FILE" ] && kill -0 "$GAME" 2>/dev/null; then echo "ok   q does not quit on the briefing"; else fail "game ended on the briefing"; fi
press Enter 0.6
expect "Enter -> HOME" "$HOME_TITLE"
reject "briefing gone" "\[ ENTER \] 수사 시작"
expect "HOME start message" "집 안을 둘러보세요"
reject "Enter on the briefing is not a HOME key (no message opened)" "\[SPACE / ENTER\] 닫기"
type_keys "$START_TO_CLOCK" 2
type_keys "de" 0.5
expect "clock starts at 11/14 14:00: no time passed on the briefing" "^ {4}11/14 14:00 *$"
type_keys " " 0.3
type_keys "q" 0.5
expect_rc "q in HOME exits with 0" 0

# --- Below the game minimum 100x30: only the size notice, as on the other screens
start_game 80 24
expect "80x24: the game's size notice" "터미널 창을 최소 100x30 크기로 키워 주세요"
reject "80x24: no partial briefing" "CASE ZERO|수사 목표|ENTER"
press Enter 0.5
reject "Enter is ignored while too small" "$HOME_TITLE"
tmux resize-window -t "$SESSION" -x 99 -y 30; sleep 0.5
expect "99x30: one column short, size notice" "터미널 창을 최소 100x30 크기로 키워 주세요"
reject "99x30: no partial briefing" "CASE ZERO|ENTER"
tmux resize-window -t "$SESSION" -x 100 -y 29; sleep 0.5
expect "100x29: one row short, size notice" "터미널 창을 최소 100x30 크기로 키워 주세요"
reject "100x29: no partial briefing" "CASE ZERO|ENTER"

# --- 30 rows leave out one blank line (above the footer); 31 rows show the text as given
tmux resize-window -t "$SESSION" -x 100 -y 30; sleep 0.5
full_text "resized to 100x30: full briefing redrawn" 30
if screen | grep -B1 -- '^ *-\{40\} *$' | head -1 | grep -q '지목하라'; then echo "ok   100x30: the blank line above the footer is left out"; else fail "100x30: unexpected line above the footer"; fi
tmux resize-window -t "$SESSION" -x 100 -y 31; sleep 0.5
full_text "100x31: full briefing" 31
if screen | grep -B1 -- '^ *-\{40\} *$' | head -1 | grep -q '^ *$'; then echo "ok   100x31: every blank line of the text is drawn"; else fail "100x31: blank line above the footer missing"; fi
tmux resize-window -t "$SESSION" -x 100 -y 30; sleep 0.5

# --- Ctrl+C on the briefing: clean shutdown, Guardian reaped
press C-c
expect_rc "Ctrl+C on the briefing exits with 130" 130
sleep 0.2
if [ ! -e "/proc/$GUARDIAN" ]; then echo "ok   Guardian reaped"; else fail "Guardian $GUARDIAN still exists"; fi

if [ "$FAILS" -eq 0 ]; then echo; echo "PASS"; else echo; echo "$FAILS failed"; exit 1; fi
