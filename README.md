# Kettle

Terminal applications in plain C. You write three functions, and Kettle runs
the event loop, draws the screen and puts the terminal back afterwards. It has
no dependencies, not even ncurses.

![The gallery example: a moving graph, themes, Markdown, a text box and a dialog](assets/gallery.gif)

## A first program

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

Install Kettle, then build it:

```sh
git clone https://github.com/Someblueman/kettle
cd kettle
sudo make install          # or: make install PREFIX=$HOME/.local

cc -std=c99 app.c $(pkg-config --cflags --libs kettle) -o app
```

You need GNU make and a C99 compiler. You can also copy `src/kettle` into your
project and compile its `.c` files with your own.

## What is in it

- **A runtime.** Keys, mouse, paste, resizes, timers, child processes and file
  descriptors arrive as messages. An idle program sleeps, a frame writes only
  the cells that changed, and the terminal is restored even after a crash.
- **Components.** Lists, tables, text fields, forms, dialogs, tabs, a command
  palette, notifications, and help made from your key bindings.
- **Themes.** You draw with names such as "muted" or "danger". The theme turns
  them into colours for 24-bit, 256 or 16 colour terminals, or none.
- **Drawing.** Markdown, coloured source code, charts, graphs, shadows and
  layout.
- **A terminal inside your program.** Run a shell in a pane, with scrollback.
  It understands [a limited set of sequences](src/kettle/TERMINAL.md), not all
  of xterm.
- **Tests without a terminal.** Send keys, move the clock and read the screen
  as text.

The [guide](src/kettle/README.md) explains each part, and the
[headers](src/kettle) are the full reference.

## Examples

```sh
make examples
build/kettle-gallery             # the recording above
build/kettle-counter             # the smallest complete application
build/kettle-components          # most components in one screen
build/kettle-themes              # styles and themes
build/kettle-workspace --shell   # panes with a real shell in one
```

## Good to know

- **It is young.** The API still changes and there is no stable release yet, so
  pin a commit.
- **Linux and macOS** are tested. The runtime needs POSIX. The drawing core is
  plain C99 without any system calls, and `make core` builds only that. There is
  no Windows support.
- **Wide characters and emoji** take the right number of cells. Right-to-left
  text is not reordered.
- Kettle started in [Hydra](https://github.com/Someblueman/hydra), whose
  control centre is built with it.

## Tests

```sh
make test        # everything that needs no terminal
make test-pty    # the examples on real pseudo-terminals
make sanitize    # both, with the compiler's memory and undefined behaviour checks
```

## License

[MIT](LICENSE). The Unicode tables come under the
[Unicode license](src/kettle/UNICODE-LICENSE.txt), so keep that file with them.
