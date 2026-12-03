MOXY ?= ../../build/moxy

SRC = $(wildcard *.mxy scan/*.mxy nav/*.mxy edit/*.mxy)

all: moxylsp

moxylsp: $(SRC)
	$(MOXY) build --release moxylsp.mxy -o moxylsp

# drives the server over stdio with JSON-RPC, using the same compiler
test: moxylsp
	MOXY_PATH=$(MOXY) $(MOXY) tests/lsp.mxys

clean:
	rm -f moxylsp

.PHONY: all test clean
