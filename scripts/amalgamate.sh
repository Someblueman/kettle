#!/bin/sh
set -eu

OUT_DIR="${1:-build/amalgamation}"
SRC_DIR="src/kettle"

mkdir -p "$OUT_DIR"

CORE_HEADERS="style.h kettle.h input.h keymap.h layout.h effects.h markdown.h tree.h workspace.h terminal.h"
ALL_HEADERS="$CORE_HEADERS program.h components.h posix.h pty_posix.h testing.h"

CORE_INTERNAL="output_internal.h terminal_internal.h"
ALL_INTERNAL="$CORE_INTERNAL program_internal.h component_internal.h"

CORE_SOURCES="canvas color theme draw effects markdown code layout plot graph present workspace unicode output input keymap tree terminal_screen terminal_csi terminal_sgr terminal_parser"
POSIX_SOURCES="program program_frame program_child program_posix testing pty_posix terminal_posix"
COMPONENT_SOURCES="component fuzzy help textinput textarea list table viewport confirm form modal tabs spinner toast palette motion treeview diff hexview statusbar kv"
ALL_SOURCES="$CORE_SOURCES $POSIX_SOURCES $COMPONENT_SOURCES"

# Emit a header or source file with local #include "*.h" stripped,
# feature-test macros stripped (hoisted by caller), and unicode_tables.inc inlined.
emit_file() {
    file="$1"
    printf '\n/* ==== %s ==== */\n' "$file"
    awk -v srcdir="$SRC_DIR" '
        /^#include "unicode_tables\.inc"$/ {
            while ((getline line < (srcdir "/unicode_tables.inc")) > 0) print line
            close(srcdir "/unicode_tables.inc")
            next
        }
        /^#include "[^"]+\.h"$/ { next }
        /^#define _POSIX_C_SOURCE / { next }
        /^#define _XOPEN_SOURCE / { next }
        /^#define _DARWIN_C_SOURCE$/ { next }
        { print }
    ' "$SRC_DIR/$file"
}

{
    printf '#ifndef KETTLE_CORE_AMALGAMATED_H\n'
    printf '#define KETTLE_CORE_AMALGAMATED_H\n'
    for h in $CORE_HEADERS; do
        emit_file "$h"
    done
    printf '\n#endif /* KETTLE_CORE_AMALGAMATED_H */\n'
} > "$OUT_DIR/kettle_core.h"

{
    printf '#ifndef KETTLE_AMALGAMATED_H\n'
    printf '#define KETTLE_AMALGAMATED_H\n'
    for h in $ALL_HEADERS; do
        emit_file "$h"
    done
    printf '\n#endif /* KETTLE_AMALGAMATED_H */\n'
} > "$OUT_DIR/kettle.h"

{
    printf '#include "kettle_core.h"\n'
    for h in $CORE_INTERNAL; do
        emit_file "$h"
    done
    for s in $CORE_SOURCES; do
        emit_file "$s.c"
    done
} > "$OUT_DIR/kettle_core.c"

{
    printf '#define _XOPEN_SOURCE 700\n'
    printf '#ifdef __APPLE__\n'
    printf '#define _DARWIN_C_SOURCE\n'
    printf '#endif\n'
    printf '#include "kettle.h"\n'
    for h in $ALL_INTERNAL; do
        emit_file "$h"
    done
    for s in $ALL_SOURCES; do
        emit_file "$s.c"
    done
} > "$OUT_DIR/kettle.c"
