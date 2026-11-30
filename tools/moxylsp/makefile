MOXY ?= ../../build/moxy
CC ?= cc
CFLAGS ?= -Wall -O2

SRC = json.c scan.c nav.c proc.c check.c edit.c
HDR = json.h scan.h nav.h proc.h check.h edit.h

all: moxylsp

moxylsp: moxylsp.mxy lsp.mxy nav.mxy edit.mxy $(HDR) $(SRC)
	$(MOXY) emit moxylsp.mxy -o gen.c
	$(CC) -std=c11 -D_POSIX_C_SOURCE=200809L $(CFLAGS) -o moxylsp gen.c $(SRC) -lm
	rm -f gen.c

test: moxylsp
	bun tests/lsp.test.ts

clean:
	rm -f moxylsp gen.c

.PHONY: all test clean
