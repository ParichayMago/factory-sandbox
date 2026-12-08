CC ?= cc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wno-unused-parameter -Isrc
GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0)
GTK_LIBS := $(shell pkg-config --libs gtk+-3.0)

BUILD := build
APP := $(BUILD)/factory-sandbox
GRID_TEST := $(BUILD)/grid_test

.PHONY: all run test clean

all: $(APP)

$(APP): src/main.c src/grid.c src/grid.h | $(BUILD)
	$(CC) $(CFLAGS) $(GTK_CFLAGS) -o $@ src/main.c src/grid.c $(GTK_LIBS) -lm

$(GRID_TEST): tests/grid_test.c src/grid.c src/grid.h | $(BUILD)
	$(CC) $(CFLAGS) -UNDEBUG -o $@ tests/grid_test.c src/grid.c -lm

$(BUILD):
	mkdir -p $@

run: $(APP)
	$(APP)

test: $(APP) $(GRID_TEST)
	$(GRID_TEST)
	python3 tests/window_test.py

clean:
	rm -rf $(BUILD)
