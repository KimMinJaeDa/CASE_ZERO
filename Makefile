CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2

NCURSES_CFLAGS := $(shell pkg-config --cflags ncursesw 2>/dev/null)
NCURSES_LIBS := $(shell pkg-config --libs ncursesw 2>/dev/null || echo -lncursesw)

INCLUDES := -Isrc/shell -Isrc/evidence -Isrc/filesystem -Isrc/timeline -Isrc/guardian
THREAD_FLAGS := -pthread

SOURCES := src/game/main.c src/game/game.c src/shell/shell.c \
           src/evidence/evidence.c src/filesystem/filesystem.c src/timeline/timeline.c \
           src/guardian/guardian.c src/guardian/monitor.c
HEADERS := src/game/game.h src/shell/shell.h src/evidence/evidence.h \
           src/evidence/evidence_policy.h src/filesystem/filesystem.h \
           src/timeline/timeline.h src/guardian/guardian.h src/guardian/monitor.h

.PHONY: all clean

all: case01

case01: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) $(THREAD_FLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ $(SOURCES) $(NCURSES_LIBS)

clean:
	rm -f case01
	rm -rf logs
