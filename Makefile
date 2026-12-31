# GNU make. CC, AR, CFLAGS, CPPFLAGS, PREFIX and DESTDIR can be overridden.
VERSION = 0.1.0
CC = cc
AR = ar
CFLAGS = -O2
CPPFLAGS =
# Warnings are errors by default; pass WERROR= for a compiler that warns.
WERROR = -Werror
PREFIX = /usr/local
BUILD_DIR = build
BUILD := $(BUILD_DIR)
export BUILD_DIR
FLAGS = $(CPPFLAGS) $(CFLAGS) -std=c99 -Wall -Wextra $(WERROR) -pedantic -Isrc -Isrc/kettle

# The portable core: C99 and nothing else. `make core` builds only this.
CORE = canvas color theme draw effects markdown code layout plot graph present workspace unicode output \
	input keymap tree terminal_screen terminal_csi terminal_sgr terminal_parser
# POSIX: the runtime (program.h), its test driver (testing.h), the adapters.
POSIX = program program_frame program_child program_posix testing pty_posix terminal_posix
# Components (components.h) use the runtime's messages and commands.
COMPONENTS = component fuzzy help textinput textarea list table viewport confirm form modal tabs spinner \
	toast palette motion treeview diff hexview statusbar kv
objects = $(patsubst %,$(BUILD)/%.o,$(1))
HEADERS = $(wildcard src/kettle/*.h src/kettle/*.inc)
PUBLIC_HEADERS = $(filter-out %_internal.h,$(wildcard src/kettle/*.h))
LIB = $(BUILD)/libkettle.a

TESTS = $(filter-out test_kettle_check,$(basename $(notdir $(wildcard tests/c/test_kettle*.c))))
EXAMPLE_TESTS = counter brew themes components gallery sysmon logview gitview hexview
TEST_BINS = $(addprefix $(BUILD)/,$(TESTS)) $(patsubst %,$(BUILD)/test-example-%,$(EXAMPLE_TESTS))
EXAMPLES = $(BUILD)/kettle-example $(BUILD)/kettle-workspace $(addprefix $(BUILD)/kettle-,$(EXAMPLE_TESTS))
PTY_SUPPORT = $(patsubst %,$(BUILD)/pty-%.o,pty_support screen_support fixture_support)

CXX ?= c++
UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
SHARED_EXT = dylib
SHARED_FLAGS = -dynamiclib -install_name $(PREFIX)/lib/libkettle.$(SHARED_EXT)
else
SHARED_EXT = so
SHARED_FLAGS = -shared -Wl,-soname,libkettle.$(SHARED_EXT)
endif
SHARED_LIB = $(BUILD)/libkettle.$(SHARED_EXT)
SHARED_OBJS = $(patsubst %,$(BUILD)/shared/%.o,$(CORE) $(POSIX) $(COMPONENTS))

.PHONY: all core shared examples pieces test test-pty test-cxx amalgamate test-amalgamation check sanitize bench install uninstall clean
all: $(LIB)
core: $(BUILD)/libkettle-core.a
shared: $(SHARED_LIB)
examples: $(EXAMPLES)
$(BUILD):
	mkdir -p $@
$(BUILD)/%.o: src/kettle/%.c $(HEADERS) | $(BUILD)
	$(CC) $(FLAGS) -c $< -o $@
$(BUILD)/shared:
	mkdir -p $@
$(BUILD)/shared/%.o: src/kettle/%.c $(HEADERS) | $(BUILD)/shared
	$(CC) $(FLAGS) -fPIC -c $< -o $@
$(SHARED_LIB): $(SHARED_OBJS)
	$(CC) $(SHARED_FLAGS) $^ -o $@
$(LIB): $(call objects,$(CORE) $(POSIX) $(COMPONENTS))
$(BUILD)/libkettle-core.a: $(call objects,$(CORE))
$(LIB) $(BUILD)/libkettle-core.a:
	rm -f $@
	$(AR) rcs $@ $^

$(BUILD)/kettle-example: examples/kettle.c $(BUILD)/libkettle-core.a
	$(CC) $(FLAGS) $^ -o $@
$(BUILD)/kettle-workspace: examples/workspace.c examples/workspace_view.c examples/workspace_input.c $(LIB) | examples/workspace_demo.h
	$(CC) $(FLAGS) $^ -o $@
$(addprefix $(BUILD)/kettle-,$(EXAMPLE_TESTS)): $(BUILD)/kettle-%: examples/%.c $(LIB)
	$(CC) $(FLAGS) $^ -o $@

$(BUILD)/test_%: tests/c/test_%.c $(LIB)
	$(CC) $(FLAGS) $^ -o $@
$(BUILD)/test-example-%: examples/%_test.c $(LIB) examples/%.c
	$(CC) $(FLAGS) $< $(LIB) -o $@
$(BUILD)/pty-%.o: tests/kettle/%.c tests/kettle/pty_support.h | $(BUILD)
	$(CC) $(FLAGS) -c $< -o $@
$(BUILD)/test-pty $(BUILD)/test-program-pty: $(BUILD)/test-%: $(PTY_SUPPORT)
$(BUILD)/test-pty: tests/kettle/test_pty.c
$(BUILD)/test-program-pty: tests/kettle/test_program_pty.c
$(BUILD)/test-pty $(BUILD)/test-program-pty:
	$(CC) $(FLAGS) $^ -o $@
$(BUILD)/kettle-program-fixture: tests/kettle/program_fixture.c $(LIB)
	$(CC) $(FLAGS) $^ -o $@
$(BUILD)/test-workspace-child: tests/c/test_workspace_child.c | $(BUILD)
	$(CC) $(FLAGS) $^ -o $@

# Each program in docs/pieces.md, under the name in the comment above it.
PIECES = $(shell sed -n 's/^<!-- \([a-z]*\)\.c -->$$/\1/p' docs/pieces.md)
.SECONDARY: $(PIECES:%=$(BUILD)/pieces/%.c)
pieces: $(addprefix $(BUILD)/pieces/,$(PIECES))
	$(BUILD)/pieces/testing
$(BUILD)/pieces/%.c: docs/pieces.md
	@mkdir -p $(BUILD)/pieces
	awk -v name="$*" '$$0 == "<!-- " name ".c -->" {found = 1} /^```$$/ {if (on) exit} on {print} \
		found && /^```c$$/ {on = 1}' docs/pieces.md > $@
$(BUILD)/pieces/%: $(BUILD)/pieces/%.c $(LIB)
	$(CC) $(FLAGS) $^ -o $@

test-cxx:
	@set -e; for h in $(PUBLIC_HEADERS); do \
		$(CXX) -std=c++17 -Wall -Wextra $(WERROR) -pedantic -Isrc -Isrc/kettle -x c++ -fsyntax-only $$h; \
	done; echo "ok   c++17 public headers"

amalgamate:
	sh scripts/amalgamate.sh $(BUILD)/amalgamation

test-amalgamation: amalgamate
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c99 -Wall -Wextra $(WERROR) -pedantic -I$(BUILD)/amalgamation -c $(BUILD)/amalgamation/kettle_core.c -o $(BUILD)/amalgamation/kettle_core.o
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c99 -Wall -Wextra $(WERROR) -pedantic -I$(BUILD)/amalgamation -c $(BUILD)/amalgamation/kettle.c -o $(BUILD)/amalgamation/kettle.o
	@echo "ok   amalgamation (kettle_core.c + kettle.c)"

test: $(TEST_BINS)
	@set -e; for test in $^; do $$test > $$test.log 2>&1 || { cat $$test.log; echo "FAIL $$test"; exit 1; }; \
		echo "ok   $${test##*/}"; done
# On real terminals; needs ps.
test-pty: examples $(BUILD)/test-workspace-child $(BUILD)/kettle-program-fixture $(BUILD)/test-pty $(BUILD)/test-program-pty
	$(BUILD)/test-program-pty
	$(BUILD)/test-pty
check: test pieces test-pty
$(BUILD)/bench-text: tests/bench_text.c $(LIB)
	$(CC) $(FLAGS) $^ -o $@
$(BUILD)/kettle-bench: bench/bench_kettle.c $(LIB) | $(BUILD)
	$(CC) $(FLAGS) $^ -o $@
bench: $(BUILD)/bench-text $(BUILD)/kettle-bench
	$(BUILD)/bench-text
	$(BUILD)/kettle-bench
# Address checks are Linux only here, as in the runs this was tested with.
sanitize:
	$(MAKE) BUILD_DIR=$(BUILD)/sanitize check \
		CFLAGS="-O1 -g -fno-omit-frame-pointer -fno-sanitize-recover=all -fsanitize=undefined$$([ "$$(uname -s)" = Darwin ] || echo ,address)"

install: $(LIB)
	mkdir -p "$(DESTDIR)$(PREFIX)/include/kettle" "$(DESTDIR)$(PREFIX)/lib/pkgconfig" "$(DESTDIR)$(PREFIX)/share/licenses/kettle"
	cp $(PUBLIC_HEADERS) "$(DESTDIR)$(PREFIX)/include/kettle/"
	cp $(LIB) "$(DESTDIR)$(PREFIX)/lib/"
	cp LICENSE src/kettle/UNICODE-LICENSE.txt "$(DESTDIR)$(PREFIX)/share/licenses/kettle/"
	printf '%s\n' 'prefix=$(PREFIX)' '' 'Name: kettle' 'Description: Terminal applications in plain C' \
		'Version: $(VERSION)' 'Cflags: -I$${prefix}/include' 'Libs: -L$${prefix}/lib -lkettle' \
		'Libs.private: -lm' \
		> "$(DESTDIR)$(PREFIX)/lib/pkgconfig/kettle.pc"
uninstall:
	rm -rf "$(DESTDIR)$(PREFIX)/include/kettle" "$(DESTDIR)$(PREFIX)/share/licenses/kettle"
	rm -f "$(DESTDIR)$(PREFIX)/lib/libkettle.a" "$(DESTDIR)$(PREFIX)/lib/pkgconfig/kettle.pc"
clean:
	rm -rf $(BUILD)
