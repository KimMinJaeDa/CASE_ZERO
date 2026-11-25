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

# A4: the Game Monitor Thread run directly, with C's C1 stub and with a scriptable double.
MONITOR_COMMON := $(ROOT)/src/game/game.c $(ROOT)/src/evidence/evidence.c \
                  $(ROOT)/src/filesystem/filesystem.c shell_note_closed.c
MONITOR_HEADERS := $(HEADERS) monitor_test_util.h

.PHONY: all clean test-monitor

all: case01-note-closed monitor-stub-test monitor-fake-test shutdown-join-test

case01-note-closed: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ $(SOURCES) $(NCURSES_LIBS)

monitor-stub-test: monitor_stub_test.c $(MONITOR_COMMON) $(ROOT)/src/guardian/guardian.c $(ROOT)/src/guardian/monitor.c $(MONITOR_HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ \
	    monitor_stub_test.c $(MONITOR_COMMON) $(ROOT)/src/guardian/guardian.c $(ROOT)/src/guardian/monitor.c $(NCURSES_LIBS)

monitor-fake-test: monitor_fake_test.c guardian_fake.c guardian_fake.h $(MONITOR_COMMON) $(MONITOR_HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ \
	    monitor_fake_test.c guardian_fake.c $(MONITOR_COMMON) $(NCURSES_LIBS)

# A5: pthread_join()/pthread_sigmask() failures are injected, and guardian_stop() is counted.
SHUTDOWN_WRAP := -Wl,--wrap=pthread_join -Wl,--wrap=pthread_sigmask -Wl,--wrap=guardian_stop

shutdown-join-test: shutdown_join_test.c guardian_fake.c guardian_fake.h $(MONITOR_COMMON) $(MONITOR_HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) $(SHUTDOWN_WRAP) -o $@ \
	    shutdown_join_test.c guardian_fake.c $(MONITOR_COMMON) $(NCURSES_LIBS)

test-monitor: monitor-stub-test monitor-fake-test shutdown-join-test
	./monitor-stub-test
	./monitor-fake-test
	./shutdown-join-test

clean:
	rm -f case01-note-closed monitor-stub-test monitor-fake-test shutdown-join-test
