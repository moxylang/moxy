MOXY   ?= moxy
CC     ?= cc
CFLAGS ?= -O2 -Wall -std=c11

# the Moxy side is its own project and builds to a static library plus a header
LIB := moxy/build/debug/libwords.a

app: c/main.c c/lower.c c/text.h $(LIB)
	$(CC) $(CFLAGS) -Ic c/main.c c/lower.c $(LIB) -lm -o $@

$(LIB): $(wildcard moxy/src/*.mxy) moxy/moxy.yaml
	cd moxy && $(MOXY) build

clean:
	rm -rf app moxy/build

.PHONY: clean
