<p align="center">
  <img src="assets/banner.webp" width="100%" alt="Kettle: terminal applications in plain C. A smiling copper kettle, drawn in terminal cells, lets off steam.">
</p>

<p align="center">
  <a href="https://github.com/Someblueman/kettle/actions/workflows/test.yml"><img src="https://github.com/Someblueman/kettle/actions/workflows/test.yml/badge.svg" alt="Tests"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-E07F3F" alt="MIT license"></a>
  <img src="https://img.shields.io/badge/C99-no%20dependencies-E07F3F" alt="C99, no dependencies">
  <img src="https://img.shields.io/badge/runs%20on-Linux%20%7C%20macOS-E07F3F" alt="Runs on Linux and macOS">
</p>

<p align="center">
  <a href="#your-first-program"><b>Your first program</b></a> ·
  <a href="#what-is-in-the-box"><b>What is in the box</b></a> ·
  <a href="docs/pieces.md"><b>Examples to copy</b></a> ·
  <a href="src/kettle/README.md"><b>Guide</b></a>
</p>

**Build the kind of terminal application people keep open all day.** Kettle
gives a C program lists, forms, dialogs, charts, themes, mouse support and
smooth movement. You write three functions, and it does the rest.

<p align="center">
  <img src="assets/brew.webp" alt="brew, a tea timer: a tea is chosen, the kettle heats over a flame and steams while a chart follows the temperature, the tea steeps, a new tea is added in a form, and the theme changes">
</p>

That is [`brew`](examples/brew.c), a tea timer in one C file. The kettle, the
steam and the big figures are ordinary terminal text. To try it, use a UTF-8
terminal on Linux or macOS with GNU make and a C99 compiler such as GCC or
Clang.

```sh
git clone https://github.com/Someblueman/kettle
cd kettle
make examples
build/kettle-brew --fast
```

Use the arrow keys to choose a tea, **Enter** to brew and **q** to quit.
Press **Esc** to leave a dialog first. The compact layout fits 74×24. Try
100×30 for the full animation. Drop `--fast` to steep in real time.

## Why Kettle

- **No third-party libraries.** Kettle uses C99 and the system libraries.
  You can copy its sources into your project.
- **Small.** The [counter example](examples/counter.c) includes Kettle in
  about 85 KB when stripped on x86-64 Linux with GCC 14 and `-O2`.
- **Quiet.** An idle program sleeps. Kettle writes changed runs of cells
  and can include short gaps to keep words together.
- **Terminal cleanup.** Kettle restores terminal settings on normal exit and
  attempts recovery on several fatal signals. An uncatchable kill such as
  `SIGKILL` prevents cleanup.
- **You can test it.** A test presses keys, moves the clock and reads the screen,
  without a terminal and without waiting.

## Your first program

Your program is a struct. `update` changes it when something happens, and `view`
draws it. Kettle works out when to call them.

<p align="center"><img src="assets/first.png" width="380" alt="A panel called counter that says Count: 8"></p>

```c
#include <kettle/program.h>

struct model { int count; };

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    if (msg->type != KT_MSG_KEY) return false;
    switch (msg->u.event.key) {
    case '+': m->count++; return true;
    case '-': m->count--; return true;
    case 'q': kt_cmd_quit(cmds, 0); return true;
    default: return false;
    }
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    char line[64];
    snprintf(line, sizeof(line), "Count: %d", m->count);
    kt_panel(canvas, (struct kt_rect){0, 0, 30, 5}, "counter");
    kt_text(canvas, (struct kt_rect){2, 2, 26, 1}, line, KT_STRONG);
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    struct model model = {0};
    struct kt_options options = {.alt_screen = true};
    struct kt_program *program = kt_program_new(&app, &model, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

Save the program as `app.c`. Run these commands in the Kettle checkout
to install for your account. This build command uses `pkg-config` to find
the installed headers and library.

```sh
make install PREFIX="$HOME/.local"
export PKG_CONFIG_PATH="$HOME/.local/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
cc -std=c99 app.c $(pkg-config --cflags --libs kettle) -o app
./app
```

Press **+** or **-** to count and **q** to quit. Keep the export in your
shell profile for future builds. For a system install, `sudo make install`
uses `/usr/local` by default.

You can also integrate Kettle in any of these ways:

- **CMake**: `add_subdirectory(kettle)` exposes `kettle::kettle` (full runtime + components) and `kettle::core` (portable zero-alloc core). Pass `-DKETTLE_BUILD_EXAMPLES=ON` or `-DKETTLE_BUILD_TESTS=ON` as needed.
- **Single-file amalgamation**: `make amalgamate` generates `build/amalgamation/kettle.h` plus `kettle.c` (full library) and `kettle_core.c` (core only) to drop straight into your build.
- **Shared library**: `make shared` builds `build/libkettle.so` (or `.dylib` on macOS).
- **C++ compatibility**: All public headers carry `extern "C"` guards and compile cleanly under `-std=c++17 -Wall -Wextra -Werror -pedantic` (`make test-cxx`).
- **Source copy**: Copy `src/kettle` into your project and compile its `.c` files with your own.

## What is in the box

Click a picture for a complete program that makes it.

<table>
<tr>
<td width="50%" valign="top"><a href="docs/pieces.md#list"><b>List</b><br><img src="assets/pieces/list.png" alt="A list of cities with a status dot, a note at the right and one row selected"></a></td>
<td width="50%" valign="top"><a href="docs/pieces.md#table"><b>Table</b><br><img src="assets/pieces/table.png" alt="A table of files sorted by size"></a></td>
</tr>
<tr>
<td width="50%" valign="top"><a href="docs/pieces.md#form"><b>Form</b><br><img src="assets/pieces/form.png" alt="A form with a name, a size and a switch for backups"></a></td>
<td width="50%" valign="top"><a href="docs/pieces.md#dialog"><b>Dialog</b><br><img src="assets/pieces/dialog.png" alt="A red dialog that asks whether to delete 214 photos"></a></td>
</tr>
<tr>
<td width="50%" valign="top"><a href="docs/pieces.md#keys-footer-and-command-palette"><b>Keys, footer and command palette</b><br><img src="assets/pieces/palette.png" alt="A command palette with the word open half typed, above a footer of keys"></a></td>
<td width="50%" valign="top"><a href="docs/pieces.md#tabs-and-a-log"><b>Tabs and a log</b><br><img src="assets/pieces/log.png" alt="A server log with coloured status codes under two tabs"></a></td>
</tr>
<tr>
<td width="50%" valign="top"><a href="docs/pieces.md#spinner-progress-bar-and-notifications"><b>Spinner, progress bar and notifications</b><br><img src="assets/pieces/progress.png" alt="A download at two thirds with a warning in the corner"></a></td>
<td width="50%" valign="top"><a href="docs/pieces.md#text-box"><b>Text box</b><br><img src="assets/pieces/chat.png" alt="A sent message above a box with the next one being typed"></a></td>
</tr>
<tr>
<td width="50%" valign="top"><a href="docs/pieces.md#markdown-and-source-code"><b>Markdown and source code</b><br><img src="assets/pieces/markdown.png" alt="Release notes with a list, a quote and coloured code"></a></td>
<td width="50%" valign="top"><a href="docs/pieces.md#charts"><b>Charts</b><br><img src="assets/pieces/charts.png" alt="Columns for visits, a curve for load and a bar for disk use"></a></td>
</tr>
<tr>
<td width="50%" valign="top"><a href="docs/pieces.md#graph"><b>Graph</b><br><img src="assets/pieces/graph.png" alt="Compile and lint lead to test, which leads to deploy"></a></td>
<td width="50%" valign="top"><a href="docs/pieces.md#a-terminal-inside-your-program"><b>A terminal inside your program</b><br><img src="assets/pieces/shell.png" alt="A shell in a panel that has just run ls and echo"></a></td>
</tr>
</table>

They all work the same way, so once you know one, you know the rest. This adds a
list to a program:

```diff
 struct model {
+    struct kt_list list;
 };

 /* once, at the start: city() describes a row, CITIES says how many there are */
+kt_list_init(&m->list, city, m, CITIES);

 /* in update */
+if (msg->type == KT_MSG_RESIZE) kt_list_place(&m->list, where_it_goes);
+if (kt_list_update(&m->list, msg, cmds) == KT_LIST_CHOSEN) open_city(kt_list_index(&m->list));

 /* in view */
+kt_list_view(&m->list, canvas, m->list.area);
```

## One program, any terminal

You draw with names such as "muted" or "danger", and the theme says what they look
like. Change the theme while the program runs and everything follows. This is one
screen in three of them:

<p align="center"><img src="assets/themes.png" alt="The tea timer cut in three: a warm copper theme, a cool dark one and a light one"></p>

Kettle turns the colours into 24-bit, 256 or 16, or leaves them out, depending on
what the terminal can show. [Your own theme](docs/pieces.md#your-own-theme) is one
table of colours.

## Tests that press the keys

```diff
 kt_test_type(test, "j\r");             /* choose the second tea */
 kt_test_advance(test, 5000);           /* five seconds, at once */
 assert(strstr(kt_test_screen(test), "Time left"));
```

The tests of the tea timer brew a whole cup this way, in a few milliseconds.
[Testing](docs/pieces.md#testing) has a full example, and
[`brew_test.c`](examples/brew_test.c) a larger one.

## Built with Kettle

<p align="center"><a href="https://github.com/Someblueman/hydra"><img src="assets/hydra.png" alt="Hydra's control centre: a list of agents, a graph of a running plan with its timings, and live output"></a></p>

**[Hydra](https://github.com/Someblueman/hydra)** runs coding agents side by side
and on other machines. Kettle was made for its control centre, with live terminals,
diffs and moving graphs in one screen, and still drives it.

Have you made something with Kettle? Open an issue and show it.

## Performance

Run `make bench` to measure throughput on your machine. Reference numbers from `bench/bench_kettle.c` (`-O2`, x86_64 Linux):

| Benchmark | Result |
| --- | --- |
| Present full frame (truecolor, 200×60) | 0.92 ms/frame (1,088 FPS) |
| Present 1% diff (truecolor, 200×60) | 0.11 ms/frame (9,300 FPS, 1,153 B/frame) |
| Present full frame (256-color, 200×60) | 0.13 ms/frame (7,557 FPS) |
| Present 1% diff (256-color, 200×60) | 0.11 ms/frame (9,354 FPS, 1,141 B/frame) |
| Terminal parser (`term_feed`, 10 MiB mixed ASCII+SGR+scroll) | 150.0 ms (66.7 MiB/s) |
| Fuzzy filter (100k paths, 10k hits) | 16.8 ms (rank: 1.13 ms) |
| Textarea (16 KiB paste / 50 views) | 0.59 ms / 0.39 ms per view |
| Tree draw (2,048 nodes) | 0.14 ms/frame |
| Markdown (200 lines with code & emphasis) | 0.26 ms/frame |

## More to look at

- [The pieces](docs/pieces.md): a picture and a complete program for each part.
- [The guide](src/kettle/README.md): how it all works, in depth.
- [The headers](src/kettle): the full reference, including `kt_treeview`, `kt_diff`,
  `kt_hexview`, `kt_statusbar_view`, `kt_kv_view`, `kt_sparkline`, and `kt_plot_series`.
- [`examples/`](examples):
  - **Flagship apps**: `sysmon` (system monitor with live `/proc` or `--demo`),
    `logview` (structured log viewer with level filters and search),
    `gitview` (commit list, file tree, and syntax-highlighted unified/split diff),
    `hexview` (binary/ELF hex inspector).
  - **Demos**: `brew`, `gallery`, `components`, `themes`, `counter`, and
    `workspace --shell` with a real shell in a pane.

## Good to know

- **It is young.** The API still changes and there is no stable release yet, so
  record the full hash with `git rev-parse HEAD`. Use `git switch --detach <hash>`
  in a fresh clone to build that version. Rebuild applications and the library
  together when upgrading.
- **Linux, macOS, and BSD** are supported (FreeBSD/OpenBSD/NetBSD session signal
  fallbacks included). The runtime needs POSIX, so there is no Windows support.
  The drawing core is plain C99 without system calls or libm, and `make core`
  builds only that.
- **Terminal support.** Use an interactive terminal with ANSI cursor addressing.
  Mouse reporting, bracketed paste and colour depend on the emulator. Raw mode
  delivers Ctrl-C as a key. See [example controls](src/kettle/README.md#run-the-examples).
- **Modern terminal protocols.** Optional inline non-alt-screen mode
  (`options.inline_rows`), Kitty keyboard protocol (`CSI u`, `options.kitty_keyboard`),
  xterm `modifyOtherKeys`, strikethrough (`KT_STRIKETHROUGH`), and OSC 52 clipboard
  (`kt_cmd_clipboard`).
- **Unicode.** A cell stores its base character and up to three joined scalars.
  Longer emoji can appear shortened. Widths can differ by font or terminal,
  and right-to-left text is not reordered. See the [text limits](src/kettle/README.md#text-and-sizing-limits).

To work on Kettle itself, run `make check`. It tests the library, the programs in
the documentation and the examples on real pseudo-terminals. `make sanitize` adds
the compiler's undefined behaviour checks and, on Linux, memory checks.
`make bench` runs text-editing/log benchmarks and `bench/bench_kettle.c`;
`make test-cxx` checks C++17 headers and `make test-amalgamation` verifies the
single-file build.

## License

[MIT](LICENSE). The Unicode tables come under the
[Unicode license](src/kettle/UNICODE-LICENSE.txt), so keep that file with them.
