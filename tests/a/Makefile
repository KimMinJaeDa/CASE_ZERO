# A's test build: the game with the NOTE_CLOSED Shell double instead of src/shell/shell.c.
# Usage from the repository root: make -C tests/a

CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2

ROOT := ../..
NCURSES_CFLAGS := $(shell pkg-config --cflags ncursesw 2>/dev/null)
NCURSES_LIBS := $(shell pkg-config --libs ncursesw 2>/dev/null || echo -lncursesw)
INCLUDES := -I$(ROOT)/src/shell -I$(ROOT)/src/evidence -I$(ROOT)/src/filesystem

SOURCES := $(ROOT)/src/game/main.c $(ROOT)/src/game/game.c \
           $(ROOT)/src/evidence/evidence.c $(ROOT)/src/filesystem/filesystem.c \
           shell_note_closed.c
HEADERS := $(ROOT)/src/game/game.h $(ROOT)/src/shell/shell.h $(ROOT)/src/evidence/evidence.h \
           $(ROOT)/src/evidence/evidence_policy.h $(ROOT)/src/filesystem/filesystem.h

.PHONY: all clean

all: case01-note-closed

case01-note-closed: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ $(SOURCES) $(NCURSES_LIBS)

clean:
	rm -f case01-note-closed
