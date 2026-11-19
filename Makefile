CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2

NCURSES_CFLAGS := $(shell pkg-config --cflags ncursesw 2>/dev/null)
NCURSES_LIBS := $(shell pkg-config --libs ncursesw 2>/dev/null || echo -lncursesw)

INCLUDES := -Isrc/shell

.PHONY: all clean

all: case01

case01: src/game/main.c src/game/game.c src/game/game.h src/shell/shell.c src/shell/shell.h
	$(CC) $(CFLAGS) $(INCLUDES) $(NCURSES_CFLAGS) -o $@ src/game/main.c src/game/game.c src/shell/shell.c $(NCURSES_LIBS)

clean:
	rm -f case01
