# Builds the single `moxy` executable. The compiler is written in Moxy (src/*.mxy) and
# bootstraps from bootstrap/moxy.c, the committed C output of an earlier build:
#
#   stage0   bootstrap/moxy.c compiled with $(HOSTCC)
#   stage1   src/ compiled by stage0, then $(HOSTCC)
#   moxy     src/ compiled by stage1, then $(CC)    -> build/moxy
#
# `make verify` checks that build/moxy reproduces its own C; `make seed` refreshes the
# bootstrap. goose (libs/goose) is linked in as a library.
#
# The runtime headers written in Moxy (runtime/X.mxy) are generated into runtime/X.h
# by build/moxy and committed: `make runtime` regenerates them, `make verify` checks.

CC      ?= cc
AR      ?= ar
HOSTCC  ?= cc
HOSTAR  ?= ar
GOOSE   ?= libs/goose
PREFIX  ?= /usr/local

CFLAGS      ?= -O2
HOST_CFLAGS ?= -O2
WARN      = -Wall -Wextra -std=c11
INC       = -I$(GOOSE)/include -I$(GOOSE)/src -I$(GOOSE)/libs/libyaml/include
YAML_DEFS = -DYAML_VERSION_MAJOR=0 -DYAML_VERSION_MINOR=2 -DYAML_VERSION_PATCH=5 -DYAML_VERSION_STRING='"0.2.5"'

# goose on Windows: its POSIX calls mapped onto the C runtime by compat/win,
# and libyaml linked statically
GOOSE_WIN = -Icompat/win -include compat/win/goose.h -DYAML_DECLARE_STATIC
YAML_WIN  = -DYAML_DECLARE_STATIC

# building on Windows (MSYS2): programs end in .exe, and host and target are both Windows
ifeq ($(OS),Windows_NT)
EXE       = .exe
GOOSE_OS  = $(GOOSE_WIN)
GOOSE_DEP = compat/win/goose.h
YAML_OS   = $(YAML_WIN)
endif

BUILD = build
BIN   = $(BUILD)/moxy$(EXE)
BINC  = $(BUILD)/moxy.c
SEED  = bootstrap/moxy.c
S0    = $(BUILD)/stage0/moxy$(EXE)
S1    = $(BUILD)/stage1/moxy$(EXE)
S1C   = $(BUILD)/stage1/moxy.c

EMBED    = src/embed/data.mxy
EMBED_IN = VERSION $(wildcard runtime/*.h) $(wildcard std/*.mxy) docs/errors.md scripts/genembed.sh
SRC      = $(filter-out $(EMBED), $(shell find src -name '*.mxy')) $(EMBED)

GOOSE_SRC = $(filter-out $(GOOSE)/src/main.c, $(wildcard $(GOOSE)/src/*.c)) \
            $(wildcard $(GOOSE)/src/cmd/*.c) $(wildcard $(GOOSE)/src/cc/*.c)
YAML_SRC  = $(wildcard $(GOOSE)/libs/libyaml/src/*.c)

# goose for the target ($(CC)) and for the bootstrap stages ($(HOSTCC))
GOOSE_LIB   = $(BUILD)/libgoose.a
GOOSE_OBJS  = $(GOOSE_SRC:$(GOOSE)/%.c=$(BUILD)/obj/goose/%.o) $(YAML_SRC:$(GOOSE)/%.c=$(BUILD)/obj/goose/%.o)
HGOOSE_LIB  = $(BUILD)/host/libgoose.a
HGOOSE_OBJS = $(GOOSE_SRC:$(GOOSE)/%.c=$(BUILD)/host/obj/%.o) $(YAML_SRC:$(GOOSE)/%.c=$(BUILD)/host/obj/%.o)

.PHONY: all clean install uninstall lsp test check-goose sanitize verify seed runtime bench budget soak playground playground-test site site-check windows fuzz

all: check-goose $(BIN)

check-goose:
	@test -f $(GOOSE)/include/goose.h || { \
	  echo "goose sources not found in $(GOOSE)"; \
	  echo "run: git submodule update --init libs/goose"; exit 1; }

$(EMBED): $(EMBED_IN)
	sh scripts/genembed.sh

$(S0): $(SEED) $(HGOOSE_LIB)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) -std=c11 -w $(INC) $(SEED) $(HGOOSE_LIB) -lm -o $@

$(S1C): $(S0) $(SRC)
	@mkdir -p $(dir $@)
	$(S0) emit src/main.mxy > $@.tmp && mv $@.tmp $@

$(S1): $(S1C) $(HGOOSE_LIB)
	$(HOSTCC) $(HOST_CFLAGS) $(WARN) $(INC) $< $(HGOOSE_LIB) -lm -o $@

$(BINC): $(S1) $(SRC)
	$(S1) emit src/main.mxy > $@.tmp && mv $@.tmp $@

$(BIN): $(BINC) $(GOOSE_LIB)
	$(CC) $(CFLAGS) $(WARN) $(INC) $< $(GOOSE_LIB) -lm -o $@ $(LDFLAGS)

$(GOOSE_LIB): $(GOOSE_OBJS)
	$(AR) rcs $@ $^

$(HGOOSE_LIB): $(HGOOSE_OBJS)
	$(HOSTAR) rcs $@ $^

$(BUILD)/obj/goose/libs/%.o: $(GOOSE)/libs/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -w $(YAML_DEFS) $(YAML_OS) -I$(GOOSE)/libs/libyaml/include -I$(GOOSE)/libs/libyaml/src -c $< -o $@

$(BUILD)/obj/goose/%.o: $(GOOSE)/%.c $(GOOSE_DEP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=c11 -w $(GOOSE_OS) -I$(GOOSE)/src -I$(GOOSE)/libs/libyaml/include -c $< -o $@

$(BUILD)/host/obj/libs/%.o: $(GOOSE)/libs/%.c
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) -w $(YAML_DEFS) $(YAML_OS) -I$(GOOSE)/libs/libyaml/include -I$(GOOSE)/libs/libyaml/src -c $< -o $@

$(BUILD)/host/obj/%.o: $(GOOSE)/%.c $(GOOSE_DEP)
	@mkdir -p $(dir $@)
	$(HOSTCC) $(HOST_CFLAGS) -std=c11 -w $(GOOSE_OS) -I$(GOOSE)/src -I$(GOOSE)/libs/libyaml/include -c $< -o $@

# build/moxy must generate exactly the C it was built from, and the runtime headers
# that runtime/*.mxy generate
verify: all
	./$(BIN) emit src/main.mxy > $(BUILD)/verify.c
	@cmp $(BINC) $(BUILD)/verify.c || { echo "build/moxy does not reproduce itself"; exit 1; }
	@echo "  fixed point ok"
	@./$(BIN) scripts/runtime.mxys --check ./$(BIN)
	@echo "  runtime headers ok"

# runtime/X.h from runtime/X.mxy, then the compiler that embeds them
runtime: all
	./$(BIN) scripts/runtime.mxys ./$(BIN)
	$(MAKE) all

seed: verify
	cp $(BINC) $(SEED)

sanitize:
	$(MAKE) BUILD=build/asan CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer" \
	  LDFLAGS="-fsanitize=address,undefined"

test: all
	./$(BIN) test tests
	./$(BIN) test std
	sh tests/doc/run.sh
	sh tests/blocks/run.sh
	sh tests/timeout/run.sh
	sh tests/gates/run.sh
	sh tests/actors/run.sh
	sh tests/tcc/run.sh
	sh tests/fmt/run.sh
	sh tests/incremental/run.sh
	sh tests/cache/run.sh
	sh tests/deps/run.sh
	sh tests/script/run.sh
	sh tests/runtime/run.sh
	sh tests/packages/run.sh $(BIN)
	MOXY=./$(BIN) sh tests/diag/run.sh
	MOXY=./$(BIN) sh tests/cwarn/run.sh
	@for f in examples/*.mxy; do \
	  grep -qE "(void|int) main" $$f || continue; \
	  ./$(BIN) run $$f > /dev/null || exit 1; \
	done; echo "  examples ok"

# fuzzing (tools/fuzz): the pipeline in process under libFuzzer with ASan and UBSan,
# then mutated programs through build/moxy with the generated C checked by $(CC).
# `make fuzz` is the short run CI does; FUZZTIME sets the seconds per part.
# Long runs: docs/book/architecture.md#fuzzing
FUZZCC   ?= $(firstword $(wildcard /opt/homebrew/opt/llvm/bin/clang /usr/local/opt/llvm/bin/clang) clang)
FUZZTIME ?= 60
FZ       = $(BUILD)/fuzz

$(FZ)/fuzz.c: $(BIN) $(SRC) tools/fuzz/main.mxy
	@mkdir -p $(dir $@)
	./$(BIN) emit -Isrc tools/fuzz/main.mxy > $@.tmp && mv $@.tmp $@

$(FZ)/moxyfuzz: $(FZ)/fuzz.c
	$(FUZZCC) -O1 -g -std=c11 -w -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined $< -lm -pthread -o $@

fuzz: $(FZ)/moxyfuzz
	sh tools/fuzz/run.sh parse $(FUZZTIME)
	sh tools/fuzz/run.sh emit $(FUZZTIME)
	./$(BIN) tools/fuzz/oracle.mxys --time $(FUZZTIME) --out $(FZ)/findings

# moxy.exe for Windows, cross-built with MinGW from the same generated C as
# build/moxy. goose builds unchanged with compat/win force-included.
WINCC   ?= x86_64-w64-mingw32-gcc
WINAR   ?= x86_64-w64-mingw32-ar
WIN     = $(BUILD)/windows
WIN_LIB  = $(WIN)/libgoose.a
WIN_OBJS = $(GOOSE_SRC:$(GOOSE)/%.c=$(WIN)/obj/%.o) $(YAML_SRC:$(GOOSE)/%.c=$(WIN)/obj/%.o)

windows: check-goose $(WIN)/moxy.exe

$(WIN)/moxy.exe: $(BINC) $(WIN_LIB)
	$(WINCC) $(CFLAGS) $(WARN) $(INC) $< $(WIN_LIB) -lm -static -o $@

$(WIN_LIB): $(WIN_OBJS)
	$(WINAR) rcs $@ $^

$(WIN)/obj/libs/%.o: $(GOOSE)/libs/%.c
	@mkdir -p $(dir $@)
	$(WINCC) $(CFLAGS) -w $(YAML_DEFS) $(YAML_WIN) -I$(GOOSE)/libs/libyaml/include -I$(GOOSE)/libs/libyaml/src -c $< -o $@

$(WIN)/obj/%.o: $(GOOSE)/%.c compat/win/goose.h
	@mkdir -p $(dir $@)
	$(WINCC) $(CFLAGS) -std=c11 -w $(GOOSE_WIN) -I$(GOOSE)/src -I$(GOOSE)/libs/libyaml/include -c $< -o $@

# benchmarks against C: `make bench`, or `make bench BENCHFLAGS=--check` to fail on a regression
BENCHFLAGS ?=

bench: all
	./$(BIN) bench/run.mxys $(BENCHFLAGS)

# resource budgets (bench/budget.json): compiler memory and self-compile time,
# binary and runtime sizes, idle memory and threads, the cache on disk. Run
# after `make test` for a meaningful cache size; `moxy bench/budget.mxys --update`
# records new limits
budget: all
	./$(BIN) bench/budget.mxys

# soak runs of bench/soak/*.mxy: `make soak SOAKMIN=240` for four hours
SOAKMIN ?= 2

soak: all
	./$(BIN) bench/soak.mxys --minutes $(SOAKMIN)

# the browser playground: the compiler's source -> C pipeline built to wasm32-wasi
# with zig cc, plus the page around it (playground/dist)
WASMCC   ?= zig cc -target wasm32-wasi
PG       = $(BUILD)/playground
PG_SRC   = $(wildcard playground/wasm/*.mxy) $(wildcard playground/wasm/include/*.h)

$(PG)/moxy.c: $(BIN) $(SRC) $(PG_SRC)
	@mkdir -p $(dir $@)
	./$(BIN) emit -Isrc playground/wasm/main.mxy > $@.tmp && mv $@.tmp $@

$(PG)/moxy.wasm: $(PG)/moxy.c
	$(WASMCC) -O2 -s -std=c11 -w -Iplayground/wasm/include $< -o $@

playground: $(PG)/moxy.wasm
	cd playground && bun run build.ts ../$(PG)/moxy.wasm

# the wasm build must emit exactly what build/moxy emits
playground-test: $(PG)/moxy.wasm
	cd playground && bun test tests

# the website (moxy.codes): site/dist, static files ready to serve from a directory.
# The generator is a MoxyScript; the home page's C comes from build/moxy, the
# playground embeds the wasm build, and bun bundles the browser scripts.
site: $(BIN) $(PG)/moxy.wasm
	REQUIRE_WASM=1 MOXY=$(BIN) MOXY_WASM=$(PG)/moxy.wasm ./$(BIN) site/build.mxys

# the links of site/dist: every internal link, fragment and asset
site-check:
	./$(BIN) site/check/links.mxys

# moxylsp, the language server (tools/moxylsp), built by build/moxy
LSP = tools/moxylsp/moxylsp$(EXE)

lsp: all
	$(MAKE) -C tools/moxylsp MOXY=$(CURDIR)/$(BIN)

install: all lsp
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 $(BIN) $(DESTDIR)$(PREFIX)/bin/moxy$(EXE)
	install -m 755 $(LSP) $(DESTDIR)$(PREFIX)/bin/moxylsp$(EXE)

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/moxy$(EXE) $(DESTDIR)$(PREFIX)/bin/moxylsp$(EXE)

clean:
	rm -rf $(BUILD)
