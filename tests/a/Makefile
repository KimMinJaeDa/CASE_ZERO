# A's test build: the game with the NOTE_CLOSED Shell double instead of src/shell/shell.c.
# Usage from the repository root: make -C tests/a

CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2

ROOT := ../..
NCURSES_CFLAGS := $(shell pkg-config --cflags ncursesw 2>/dev/null)
NCURSES_LIBS := $(shell pkg-config --libs ncursesw 2>/dev/null || echo -lncursesw)
INCLUDES := -I$(ROOT)/src/shell -I$(ROOT)/src/evidence -I$(ROOT)/src/filesystem \
            -I$(ROOT)/src/guardian -I$(ROOT)/src/game
THREAD_FLAGS := -pthread

SOURCES := $(ROOT)/src/game/main.c $(ROOT)/src/game/game.c \
           $(ROOT)/src/evidence/evidence.c $(ROOT)/src/filesystem/filesystem.c \
           $(ROOT)/src/guardian/guardian.c $(ROOT)/src/guardian/monitor.c shell_note_closed.c
HEADERS := $(ROOT)/src/game/game.h $(ROOT)/src/shell/shell.h $(ROOT)/src/evidence/evidence.h \
           $(ROOT)/src/evidence/evidence_policy.h $(ROOT)/src/filesystem/filesystem.h $(ROOT)/src/guardian/guardian.h \
           $(ROOT)/src/guardian/monitor.h

# A4: the Game Monitor Thread run directly, with a send-fail double (the C1 stub's behavior)
# and with a scriptable double. Neither links src/guardian/.
MONITOR_COMMON := $(ROOT)/src/game/game.c $(ROOT)/src/evidence/evidence.c \
                  $(ROOT)/src/filesystem/filesystem.c shell_note_closed.c
MONITOR_HEADERS := $(HEADERS) monitor_test_util.h

.PHONY: all clean test-monitor

all: case01-note-closed case01-guardian-lost monitor-stub-test monitor-fake-test shutdown-join-test \
     hook-test

case01-note-closed: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ $(SOURCES) $(NCURSES_LIBS)

# A6: the game with the real Shell and a Guardian double that can be lost (clock_notice_test.sh).
LOST_SOURCES := $(ROOT)/src/game/main.c $(ROOT)/src/game/game.c $(ROOT)/src/shell/shell.c \
                $(ROOT)/src/evidence/evidence.c $(ROOT)/src/filesystem/filesystem.c \
                $(ROOT)/src/timeline/timeline.c guardian_lost.c

case01-guardian-lost: $(LOST_SOURCES) $(HEADERS) $(ROOT)/src/timeline/timeline.h
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) -I$(ROOT)/src/timeline $(NCURSES_CFLAGS) \
	    -Wl,--wrap=evidence_init -o $@ $(LOST_SOURCES) $(NCURSES_LIBS)

monitor-stub-test: monitor_stub_test.c guardian_send_fail.c $(MONITOR_COMMON) $(MONITOR_HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ \
	    monitor_stub_test.c guardian_send_fail.c $(MONITOR_COMMON) $(NCURSES_LIBS)

monitor-fake-test: monitor_fake_test.c guardian_fake.c guardian_fake.h $(MONITOR_COMMON) $(MONITOR_HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ \
	    monitor_fake_test.c guardian_fake.c $(MONITOR_COMMON) $(NCURSES_LIBS)

# A5: pthread_join()/pthread_sigmask() failures are injected, and guardian_stop() is counted.
SHUTDOWN_WRAP := -Wl,--wrap=pthread_join -Wl,--wrap=pthread_sigmask -Wl,--wrap=guardian_stop

shutdown-join-test: shutdown_join_test.c guardian_fake.c guardian_fake.h $(MONITOR_COMMON) $(MONITOR_HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) $(SHUTDOWN_WRAP) -o $@ \
	    shutdown_join_test.c guardian_fake.c $(MONITOR_COMMON) $(NCURSES_LIBS)

# A7: the game's ShellHooks against the scriptable double; the Shell double hands the hooks over.
HOOK_COMMON := $(ROOT)/src/game/game.c $(ROOT)/src/evidence/evidence.c \
               $(ROOT)/src/filesystem/filesystem.c shell_hooks_capture.c

hook-test: hook_test.c guardian_fake.c guardian_fake.h $(HOOK_COMMON) $(MONITOR_HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ \
	    hook_test.c guardian_fake.c $(HOOK_COMMON) $(NCURSES_LIBS)

test-monitor: monitor-stub-test monitor-fake-test shutdown-join-test hook-test
	./monitor-stub-test
	./monitor-fake-test
	./shutdown-join-test
	./hook-test

clean:
	rm -f case01-note-closed case01-guardian-lost monitor-stub-test monitor-fake-test shutdown-join-test \
	      hook-test
