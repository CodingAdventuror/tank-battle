# Tank Duel P2P - Linux C11 build
CC ?= gcc
CPPFLAGS ?= -Isrc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -Wshadow -O2
LDFLAGS ?=

TARGET := tank_battle
SRC := src/main.c src/net.c src/protocol.c src/game.c
OBJ := $(SRC:.c=.o)
DEPS := $(OBJ:.o=.d)

UNIT_TEST := tests/test_game
INTEGRATION := tests/integration.py

.PHONY: all test integration check clean

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(CFLAGS) $(OBJ) $(LDFLAGS) -o $@

src/%.o: src/%.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(UNIT_TEST): tests/test_game.c src/game.c src/protocol.c src/game.h src/protocol.h
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_game.c src/game.c src/protocol.c -o $@

test: $(UNIT_TEST)
	./$(UNIT_TEST)

integration: $(TARGET)
	python3 $(INTEGRATION) ./$(TARGET)

check: test integration

clean:
	rm -f $(TARGET) $(OBJ) $(DEPS) $(UNIT_TEST)

-include $(DEPS)
