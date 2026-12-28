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

## What you can build with it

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

There is also [a page for your own theme](docs/pieces.md#your-own-theme) and one
for [testing without a terminal](docs/pieces.md#testing).

## How the pieces fit in

Every piece works the same way. This adds a list to a program:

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

Tables, forms, dialogs and the rest have the same four calls. [The
pieces](docs/pieces.md) has a program for each.

## What runs underneath

- **The event loop.** Keys, mouse, paste, resizes, timers, child processes and
  file descriptors arrive as messages. An idle program sleeps, a frame writes
  only the cells that changed, and the terminal is restored even after a crash.
- **Colours that fit the terminal.** You draw with names such as "muted" or
  "danger". The theme turns them into 24-bit, 256 or 16 colours, or none.

The [guide](src/kettle/README.md) explains each part in depth, and the
[headers](src/kettle) are the full reference.

## Larger examples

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
make pieces      # the programs in docs/pieces.md
make test-pty    # the examples on real pseudo-terminals
make sanitize    # both, with the compiler's memory and undefined behaviour checks
```

## License

[MIT](LICENSE). The Unicode tables come under the
[Unicode license](src/kettle/UNICODE-LICENSE.txt), so keep that file with them.
