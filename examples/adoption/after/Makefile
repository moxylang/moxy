# The same project with src/words.c replaced by src/words.mxy. Every .mxy file
# in src/ is turned into C by `moxy emit`; every .c file is compiled as before.
# Delete the .c file when you move a file over.

MOXY   ?= moxy
CC     ?= cc
CFLAGS ?= -O2 -Wall -std=c11

HDR  := $(wildcard src/*.h)
MXY  := $(wildcard src/*.mxy)
CSRC := $(wildcard src/*.c)
OBJ  := $(CSRC:src/%.c=build/%.o) $(MXY:src/%.mxy=build/%.o)

app: $(OBJ)
	$(CC) $(OBJ) -o $@

$(OBJ): $(HDR)

build/%.o: src/%.c
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

# -Isrc lets the generated C find the headers the .mxy file includes. Every
# .mxy file is a prerequisite so that a change to one that another includes
# regenerates the C.
build/%.c: src/%.mxy $(MXY)
	@mkdir -p build
	$(MOXY) emit $< -o $@

build/%.o: build/%.c
	$(CC) $(CFLAGS) -Isrc -c $< -o $@

clean:
	rm -rf build app

.PHONY: clean
.SECONDARY:
