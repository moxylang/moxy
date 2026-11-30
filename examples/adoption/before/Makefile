CC     ?= cc
CFLAGS ?= -O2 -Wall -std=c11

SRC := $(wildcard src/*.c)
OBJ := $(SRC:src/%.c=build/%.o)

app: $(OBJ)
	$(CC) $(OBJ) -o $@

build/%.o: src/%.c $(wildcard src/*.h)
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

clean:
	rm -rf build app

.PHONY: clean
