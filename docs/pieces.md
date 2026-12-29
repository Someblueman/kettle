# The pieces

Each piece below has a picture and a complete program that you can copy, build
and change. The [guide](../src/kettle/README.md) explains them in more depth.

```sh
make pieces             # builds every program on this page
build/pieces/list       # q quits, or Esc where you type
```

The programs are then in `build/pieces` as well. Follow the
[installation instructions](../README.md#your-first-program) to set up
`pkg-config` before building your own copy.

```sh
cc -std=c99 list.c $(pkg-config --cflags --libs kettle) -o list
```

## How a piece fits into your program

Every piece works the same way, so once you know one you know them all:

1. Keep its struct in your model and call its `_init` once.
2. When the terminal's size changes, tell it where it will be drawn with `_place`.
3. In `update`, offer it each message with `_update`. It returns what happened,
   such as `KT_LIST_CHOSEN`, or `_IGNORED` when the message is not for it.
4. In `view`, draw it with `_view`.

To combine pieces, offer the message to the one that has the focus first, and
try the next one when it answers `_IGNORED`.

- [List](#list)
- [Table](#table)
- [Form](#form)
- [Dialog](#dialog)
- [Keys, footer and command palette](#keys-footer-and-command-palette)
- [Tabs and a log](#tabs-and-a-log)
- [Spinner, progress bar and notifications](#spinner-progress-bar-and-notifications)
- [Text box](#text-box)
- [Markdown and source code](#markdown-and-source-code)
- [Charts](#charts)
- [Graph](#graph)
- [Your own theme](#your-own-theme)
- [A terminal inside your program](#a-terminal-inside-your-program)
- [Testing](#testing)

## List

A scrolling list over your own data. Press `/` to filter it as you type.

<img src="../assets/pieces/list.png" width="560" alt="A list of cities with a status dot, a note at the right and one row selected">

<!-- list.c -->
```c
#include <kettle/components.h>

static const char *const cities[] = {"Amsterdam", "Berlin", "Copenhagen", "Dublin", "Edinburgh", "Florence",
                                     "Gothenburg", "Helsinki", "Istanbul", "Krakow", "Lisbon", "Madrid"};
#define CITIES (sizeof(cities) / sizeof(cities[0]))
struct model { struct kt_list list; struct kt_match matches[CITIES]; };

/* The list asks for the rows it draws; nothing is copied. */
static void city(void *context, size_t index, struct kt_list_item *item) {
    (void)context;
    item->title = cities[index];
    item->detail = index % 3 ? "visited" : "to do";
    item->icon = "●";
    item->icon_color = index % 3 ? KT_COLOR_SUCCESS : KT_COLOR_WARNING;
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    if (msg->type == KT_MSG_RESIZE)
        kt_list_place(&m->list, (struct kt_rect){0, 0, msg->u.resize.columns, msg->u.resize.rows});
    switch (kt_list_update(&m->list, msg, cmds)) {
    case KT_LIST_CHOSEN: kt_cmd_quit(cmds, 0); return true;   /* kt_list_index() says which */
    case KT_LIST_IGNORED: break;                              /* not a key of the list */
    default: return true;
    }
    if (msg->type == KT_MSG_KEY && msg->u.event.key == 'q') kt_cmd_quit(cmds, 0);
    return false;
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    kt_list_view(&m->list, kt_frame_canvas(frame), m->list.area);
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    static struct model m;
    struct kt_options options = {.alt_screen = true, .theme = &kt_theme_dark, .mouse = KT_MOUSE_BUTTONS};
    kt_list_init(&m.list, city, &m, CITIES);
    kt_list_filter_storage(&m.list, m.matches, CITIES);   /* "/" now filters */
    m.list.status_line = true;
    struct kt_program *program = kt_program_new(&app, &m, &options);
    if (!program || kt_program_run(program) < 0) return 1;
    kt_program_free(program);
    printf("%s\n", kt_list_index(&m.list) == KT_NONE ? "nothing" : cities[kt_list_index(&m.list)]);
    return 0;
}
```

Set `item->header` for section headings, or `list.item_height = 2` for a second line under each title.

## Table

Columns that share the width. The table draws the headings and the selection and reports how to sort. You sort the rows.

<img src="../assets/pieces/table.png" width="560" alt="A table of files sorted by size">

<!-- table.c -->
```c
#include <kettle/components.h>
#include <stdlib.h>
#include <string.h>

struct file { const char *name; int size; const char *kind; };
static struct file files[] = {{"program.c", 58, "source"}, {"README.md", 31, "text"}, {"gallery.gif", 217, "image"},
                              {"table.c", 14, "source"}, {"LICENSE", 1, "text"}, {"unicode.c", 9, "source"},
                              {"banner.png", 96, "image"}, {"theme.c", 12, "source"}, {"layout.c", 7, "source"},
                              {"notes.md", 4, "text"}, {"list.c", 11, "source"}, {"Makefile", 6, "text"}};
#define FILES (sizeof(files) / sizeof(files[0]))
static const struct kt_table_column columns[] = {
    {"NAME", KT_MIN(12), KT_ALIGN_LEFT}, {"KIND", KT_FIXED(10), KT_ALIGN_LEFT}, {"KB", KT_FIXED(6), KT_ALIGN_RIGHT}};

static void cell(void *context, size_t row, size_t column, struct kt_table_cell *out) {
    static char size[16];
    (void)context;
    snprintf(size, sizeof(size), "%d", files[row].size);
    out->text = column == 0 ? files[row].name : column == 1 ? files[row].kind : size;
    if (column == 1) out->color = KT_COLOR_MUTED;
}

/* The table says how to sort; the rows are yours, so you sort them. */
static const struct kt_table *sorting;
static int compare(const void *a, const void *b) {
    const struct file *x = a, *y = b;
    int order = sorting->sort_column == 0 ? strcmp(x->name, y->name)
              : sorting->sort_column == 1 ? strcmp(x->kind, y->kind) : x->size - y->size;
    return sorting->sort_descending ? -order : order;
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct kt_table *table = model;
    if (msg->type == KT_MSG_RESIZE)
        kt_table_place(table, (struct kt_rect){0, 0, msg->u.resize.columns, msg->u.resize.rows});
    if (kt_table_update(table, msg, cmds) == KT_TABLE_SORTED) {   /* s, S or a click on a heading */
        sorting = table;
        qsort(files, FILES, sizeof(files[0]), compare);
    }
    if (msg->type == KT_MSG_KEY && msg->u.event.key == 'q') kt_cmd_quit(cmds, 0);
    return false;
}

static void view(const void *model, struct kt_frame *frame) {
    const struct kt_table *table = model;
    kt_table_view(table, kt_frame_canvas(frame), table->area);
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    static struct kt_table table;
    struct kt_options options = {.alt_screen = true, .theme = &kt_theme_dark, .mouse = KT_MOUSE_BUTTONS};
    kt_table_init(&table, columns, 3, cell, NULL, FILES);
    table.sortable = true;
    struct kt_program *program = kt_program_new(&app, &table, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

## Form

Text fields, choices and switches, with hints and checks. Tab moves between them and Enter submits.

<img src="../assets/pieces/form.png" width="560" alt="A form with a name, a size and a switch for backups">

<!-- form.c -->
```c
#include <kettle/components.h>

static const char *const sizes[] = {"small", "medium", "large"};
struct model { struct kt_form form; struct kt_field fields[3]; struct kt_textinput name; };

static bool needs_name(void *context, const char *text, char *error, size_t capacity) {
    (void)context;
    if (*text) return true;
    snprintf(error, capacity, "Give it a name");
    return false;
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    if (msg->type == KT_MSG_RESIZE)
        kt_form_place(&m->form, (struct kt_rect){2, 1, 50, kt_form_height(&m->form, 50)});
    switch (kt_form_update(&m->form, msg, cmds)) {
    case KT_FORM_SUBMITTED: kt_cmd_quit(cmds, 0); return true;   /* every field is valid */
    case KT_FORM_CANCELLED: kt_cmd_quit(cmds, 1); return true;
    default: return false;
    }
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    kt_form_view(&m->form, kt_frame_canvas(frame), m->form.area);
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    static struct model m;
    struct kt_options options = {.alt_screen = true, .bracketed_paste = true, .theme = &kt_theme_dark};
    kt_textinput_init(&m.name, NULL, 0);
    m.name.placeholder = "my-server";
    m.name.validate = needs_name;
    m.fields[0] = (struct kt_field){.kind = KT_FIELD_TEXT, .label = "Name", .input = &m.name, .hint = "Lower case"};
    m.fields[1] = (struct kt_field){.kind = KT_FIELD_CHOICE, .label = "Size", .options = sizes, .option_count = 3};
    m.fields[2] = (struct kt_field){.kind = KT_FIELD_TOGGLE, .label = "Backups", .on = true};
    kt_form_init(&m.form, "New server", m.fields, 3);
    struct kt_program *program = kt_program_new(&app, &m, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    if (status == 0) printf("%s, %s, backups %s\n", kt_textinput_value(&m.name), sizes[m.fields[1].choice],
                            m.fields[2].on ? "on" : "off");
    return status < 0 ? 1 : status;
}
```

Pass `NULL` as the title to draw the fields without a panel. A single text field is `kt_textinput`.

## Dialog

A question over your screen. The screen behind it dims, and keys go to the dialog until it closes.

<img src="../assets/pieces/dialog.png" width="560" alt="A red dialog that asks whether to delete 214 photos">

<!-- dialog.c -->
```c
#include <kettle/components.h>

struct model { struct kt_modals modals; struct kt_confirm confirm; bool deleted; };
enum { DELETE = 1 };

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    if (msg->type == KT_MSG_RESIZE)
        kt_modals_place(&m->modals, (struct kt_rect){0, 0, msg->u.resize.columns, msg->u.resize.rows});
    switch (kt_modals_update(&m->modals, msg, cmds)) {   /* an open dialog gets the keys first */
    case KT_MODALS_RESULT:
        if (m->modals.id == DELETE && m->modals.result == KT_CONFIRM_ACCEPTED) m->deleted = true;
        kt_modals_pop(&m->modals);
        return true;
    case KT_MODALS_IGNORED: break;
    default: return true;
    }
    if (msg->type != KT_MSG_KEY) return false;
    if (msg->u.event.key == 'q') kt_cmd_quit(cmds, 0);
    if (msg->u.event.key == 'd') {
        struct kt_modal modal;
        kt_confirm_init(&m->confirm, "Delete photos", "Delete 214 photos? This cannot be undone.", "Delete", "Keep", true);
        m->confirm.keyed = true;  /* Require an explicit answer for deletion. */
        modal = kt_confirm_modal(&m->confirm, DELETE, 44);
        kt_modals_push(&m->modals, &modal);
    }
    return true;
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    struct kt_rect all = {0, 0, kt_frame_columns(frame), kt_frame_rows(frame)};
    kt_panel(canvas, all, "Photos");
    kt_text(canvas, (struct kt_rect){3, 2, 40, 1}, m->deleted ? "No photos" : "214 photos, 3.1 GB", KT_STRONG);
    kt_text(canvas, (struct kt_rect){3, 3, 40, 1}, "d delete   q quit", KT_MUTED);
    kt_modals_view(&m->modals, canvas, all);   /* last: it dims what is behind */
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    static struct model m;
    struct kt_options options = {.alt_screen = true, .theme = &kt_theme_dark, .mouse = KT_MOUSE_BUTTONS};
    kt_modals_init(&m.modals);
    struct kt_program *program = kt_program_new(&app, &m, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

`kt_form_modal`, `kt_palette_modal` and `kt_help_modal` put the other pieces in a dialog the same way.

## Keys, footer and command palette

List your keys once. The footer, the help and the command palette all come from that list, so they always agree.

<img src="../assets/pieces/palette.png" width="560" alt="A command palette with the word open half typed, above a footer of keys">

<!-- palette.c -->
```c
#include <kettle/components.h>

enum { SAVE, OPEN, FIND, COMMANDS, QUIT, ACTIONS };
#define KEY(id, name, label, character, modifiers) \
    {name, label, id, 1, {{{{character, modifiers}}, 1}}, 1, 0, "File", 0}
/* One table drives the keys, the footer and the palette. */
static const struct kt_binding keys[ACTIONS] = {
    KEY(SAVE, "file.save", "save", 's', KT_MOD_CTRL), KEY(OPEN, "file.open", "open", 'o', KT_MOD_CTRL),
    KEY(FIND, "file.find", "find", 'f', KT_MOD_CTRL), KEY(COMMANDS, "commands", "commands", ':', 0),
    KEY(QUIT, "quit", "quit", 'q', 0)};
static const struct kt_help_source source = {keys, ACTIONS, KT_SCOPE_ALL};
struct model {
    struct kt_modals modals;
    struct kt_palette palette;
    struct kt_help footer;
    struct kt_keymap_state chord;
    const char *last;
};

static void perform(struct model *m, const struct kt_binding *binding, struct kt_cmds *cmds) {
    if (binding->action != COMMANDS) m->last = binding->label;
    if (binding->action == QUIT) kt_cmd_quit(cmds, 0);
    if (binding->action == COMMANDS) {
        struct kt_modal modal;
        kt_palette_set(&m->palette, &source, 1);
        modal = kt_palette_modal(&m->palette, 1, 46);
        kt_modals_push(&m->modals, &modal);
    }
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    struct kt_keymap map = {(struct kt_binding *)(uintptr_t)keys, ACTIONS};
    const struct kt_binding *binding;
    if (msg->type == KT_MSG_RESIZE)
        kt_modals_place(&m->modals, (struct kt_rect){0, 0, msg->u.resize.columns, msg->u.resize.rows});
    switch (kt_modals_update(&m->modals, msg, cmds)) {
    case KT_MODALS_RESULT:
        kt_modals_pop(&m->modals);
        if (m->modals.result == KT_PALETTE_CHOSEN) perform(m, kt_palette_chosen(&m->palette), cmds);
        return true;
    case KT_MODALS_IGNORED: break;
    default: return true;
    }
    if (msg->type == KT_MSG_KEY &&
        kt_keymap_feed(&map, &m->chord, KT_SCOPE_ALL, &msg->u.event, &binding) == KT_KEY_ACTION) perform(m, binding, cmds);
    return false;
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    struct kt_rect all = {0, 0, kt_frame_columns(frame), kt_frame_rows(frame)};
    kt_text(canvas, (struct kt_rect){1, 1, 40, 1}, m->last ? m->last : "Press : for commands", KT_STRONG);
    kt_help_view(&m->footer, canvas, (struct kt_rect){1, all.height - 1, all.width - 2, 1});
    kt_modals_view(&m->modals, canvas, all);
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    static struct model m;
    struct kt_options options = {.alt_screen = true, .theme = &kt_theme_dark};
    kt_modals_init(&m.modals);
    kt_palette_init(&m.palette, "Commands");
    kt_help_init(&m.footer);
    kt_help_set(&m.footer, &source, 1);
    struct kt_program *program = kt_program_new(&app, &m, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

## Tabs and a log

Tabs switch pages. The log stays at the newest line until the reader scrolls up.

<img src="../assets/pieces/log.png" width="560" alt="A server log with coloured status codes under two tabs">

<!-- log.c -->
```c
#include <kettle/components.h>

static const struct kt_tab pages[] = {{.label = "Server"}, {.label = "Errors", .badge = "2", .badge_color = KT_COLOR_DANGER}};
static const char *const events[] = {"GET /", "GET /style.css", "POST /login", "GET /missing", "GET /photo.jpg"};
enum { TICK = 1 };
struct model { struct kt_tabs tabs; struct kt_viewport log; size_t lines; };

/* A line is a few styled runs. */
static size_t line(void *context, size_t index, struct kt_span *spans, size_t capacity) {
    static char time[16];
    const struct model *m = context;
    bool errors = m->tabs.active == 1, missing = errors || index % 5 == 3;
    if (capacity < 3) return 0;
    snprintf(time, sizeof(time), "12:%02u:%02u  ", (unsigned)(index / 60 % 60), (unsigned)(index % 60));
    spans[0] = (struct kt_span){time, KT_INK(KT_COLOR_FAINT, 0)};
    spans[1] = (struct kt_span){missing ? "404 " : "200 ", KT_INK(missing ? KT_COLOR_DANGER : KT_COLOR_SUCCESS, 0)};
    spans[2] = (struct kt_span){events[errors ? 3 : index % 5], KT_INK(KT_COLOR_TEXT, 0)};
    return 3;
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    if (msg->type == KT_MSG_RESIZE) {
        kt_tabs_place(&m->tabs, (struct kt_rect){0, 0, msg->u.resize.columns, 1});
        kt_viewport_place(&m->log, (struct kt_rect){1, 2, msg->u.resize.columns - 2, msg->u.resize.rows - 2});
    }
    if (msg->type == KT_MSG_TIMER) m->lines++;
    if (msg->type == KT_MSG_TIMER || kt_tabs_update(&m->tabs, msg, cmds) == KT_TABS_CHANGED)
        kt_viewport_set_count(&m->log, m->tabs.active ? 2 : m->lines);
    kt_viewport_update(&m->log, msg, cmds);
    if (msg->type == KT_MSG_KEY && msg->u.event.key == 'q') kt_cmd_quit(cmds, 0);
    return false;
}

static void init(void *model, struct kt_cmds *cmds) {
    (void)model;
    kt_cmd_timer(cmds, TICK, 400, 400);
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    kt_tabs_view(&m->tabs, kt_frame_canvas(frame), m->tabs.area);
    kt_viewport_view(&m->log, kt_frame_canvas(frame), m->log.area);
}

int main(void) {
    static const struct kt_app app = {init, update, view};
    static struct model m = {.lines = 30};
    struct kt_options options = {.alt_screen = true, .theme = &kt_theme_dark, .mouse = KT_MOUSE_BUTTONS};
    kt_tabs_init(&m.tabs, pages, 2);
    kt_viewport_init(&m.log, line, &m, m.lines);
    m.log.follow = m.log.at_end = true;   /* stay at the end until the reader scrolls up */
    struct kt_program *program = kt_program_new(&app, &m, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

## Spinner, progress bar and notifications

Each asks for its own timer and stops it when nothing moves, so an idle program sleeps.

<img src="../assets/pieces/progress.png" width="560" alt="A download at two thirds with a warning in the corner">

<!-- progress.c -->
```c
#include <kettle/components.h>

enum { STEP = 1, SPIN, TOAST };   /* tags: which timer a message came from */
struct model { struct kt_spinner spinner; struct kt_progress progress; struct kt_toasts toasts; uint64_t timer; };

static void init(void *model, struct kt_cmds *cmds) {
    struct model *m = model;
    kt_spinner_start(&m->spinner, cmds);
    m->timer = kt_cmd_timer(cmds, STEP, 100, 100);
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    if (msg->type == KT_MSG_RESIZE)
        kt_toasts_place(&m->toasts, (struct kt_rect){0, 0, msg->u.resize.columns, msg->u.resize.rows});
    if (kt_spinner_update(&m->spinner, msg, cmds) != KT_SPINNER_IGNORED) return true;
    if (kt_toasts_update(&m->toasts, msg, cmds) != KT_TOASTS_IGNORED) return true;
    if (msg->type == KT_MSG_KEY && msg->u.event.key == 'q') kt_cmd_quit(cmds, 0);
    if (msg->type != KT_MSG_TIMER || msg->tag != STEP) return false;
    kt_progress_set(&m->progress, m->progress.value + 0.02);
    if (m->progress.value > 0.49 && m->progress.value < 0.51)
        kt_toasts_push(&m->toasts, cmds, KT_TOAST_WARNING, "The connection is slow");
    if (m->progress.value >= 1) {
        kt_cmd_cancel(cmds, m->timer);
        kt_spinner_stop(&m->spinner, cmds);   /* nothing moves, so the program sleeps */
        kt_toasts_push(&m->toasts, cmds, KT_TOAST_SUCCESS, "Downloaded photos.zip");
    }
    return true;
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    kt_spinner_view(&m->spinner, canvas, (struct kt_rect){2, 1, 40, 1});
    kt_progress_view(&m->progress, canvas, (struct kt_rect){2, 3, 44, 1});
    kt_toasts_view(&m->toasts, canvas, m->toasts.area);
}

int main(void) {
    static const struct kt_app app = {init, update, view};
    static struct model m;
    struct kt_options options = {.alt_screen = true, .theme = &kt_theme_dark};
    kt_spinner_init(&m.spinner, SPIN);
    m.spinner.label = "Downloading photos.zip";
    kt_progress_init(&m.progress);
    kt_toasts_init(&m.toasts, TOAST);
    struct kt_program *program = kt_program_new(&app, &m, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

## Text box

Several lines that wrap to the width. Enter sends, ctrl+j starts a new line, and a paste keeps its lines.

<img src="../assets/pieces/chat.png" width="560" alt="A sent message above a box with the next one being typed">

<!-- chat.c -->
```c
#include <kettle/components.h>

struct model { struct kt_textarea box; char text[1000], sent[1000]; };

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    if (msg->type == KT_MSG_RESIZE)
        kt_textarea_place(&m->box, (struct kt_rect){2, msg->u.resize.rows - 4, msg->u.resize.columns - 4, 3});
    if (kt_textarea_update(&m->box, msg, cmds) == KT_TEXTAREA_SUBMITTED) {   /* Enter; ctrl+j starts a new line */
        snprintf(m->sent, sizeof(m->sent), "%s", m->text);
        kt_textarea_set(&m->box, "");
    }
    if (msg->type == KT_MSG_KEY && msg->u.event.key == KT_KEY_ESCAPE) kt_cmd_quit(cmds, 0);
    return false;
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    kt_paragraph(canvas, (struct kt_rect){2, 1, kt_frame_columns(frame) - 4, 6}, m->sent, KT_BASE);
    kt_rule(canvas, (struct kt_rect){2, m->box.area.y - 1, m->box.area.width, 1}, "Message", KT_MUTED);
    kt_textarea_view(&m->box, canvas, m->box.area);
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    static struct model m;
    struct kt_options options = {.alt_screen = true, .bracketed_paste = true, .theme = &kt_theme_dark};
    kt_textarea_init(&m.box, m.text, sizeof(m.text));
    m.box.focused = true;
    m.box.placeholder = "Write a message";
    struct kt_program *program = kt_program_new(&app, &m, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

## Markdown and source code

Drawn straight from your text, so text that is still arriving works too.

<img src="../assets/pieces/markdown.png" width="560" alt="Release notes with a list, a quote and coloured code">

<!-- markdown.c -->
```c
#include <kettle/markdown.h>
#include <kettle/program.h>

static const char text[] =
    "# Release notes\n"
    "Lines **wrap to the width**, and `code` stands out.\n\n"
    "- Lists and *emphasis*\n"
    "- Links keep their address: [docs](https://example.com)\n\n"
    "> Quotes too.\n\n"
    "```c\n"
    "int answer = 42;   /* coloured by language */\n"
    "return \"done\";\n"
    "```\n";

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    int *first = model;   /* the first row shown */
    if (msg->type != KT_MSG_KEY) return false;
    if (msg->u.event.key == KT_KEY_DOWN) ++*first;
    if (msg->u.event.key == KT_KEY_UP && *first > 0) --*first;
    if (msg->u.event.key == 'q') kt_cmd_quit(cmds, 0);
    return true;
}

static void view(const void *model, struct kt_frame *frame) {
    struct kt_rect area = {2, 1, kt_frame_columns(frame) - 4, kt_frame_rows(frame) - 2};
    kt_markdown(kt_frame_canvas(frame), area, text, *(const int *)model);
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    int first = 0;
    struct kt_options options = {.alt_screen = true, .theme = &kt_theme_dark};
    struct kt_program *program = kt_program_new(&app, &first, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

`kt_code_line` colours a single line of source code.

## Charts

Columns, a line and a bar. This example also shows that you can draw one frame and exit, without the event loop.

<img src="../assets/pieces/charts.png" width="560" alt="Columns for visits, a curve for load and a bar for disk use">

<!-- charts.c -->
```c
#include <kettle/kettle.h>

/* Drawing needs no runtime: this prints one frame, like any command. */
int main(void) {
    static struct kt_cell cells[60 * 14];
    static const double visits[] = {12, 18, 9, 24, 31, 28, 40, 36, 22, 45, 52, 48};
    double load[56];
    struct kt_canvas canvas;
    struct kt_paint paint = {.theme = &kt_theme_dark, .profile = KT_PROFILE_TRUECOLOR};
    for (int i = 0; i < 56; i++) load[i] = 50 + (i / 28 ? -1 : 1) * (i % 28) * (28 - i % 28) / 5.0;

    kt_init(&canvas, cells, 60 * 14, 60, 14, true);
    kt_clear(&canvas, KT_BASE);
    kt_rule(&canvas, (struct kt_rect){2, 1, 26, 1}, "Visits", KT_MUTED);
    kt_columns(&canvas, (struct kt_rect){2, 2, 26, 7}, visits, 12, 52, KT_INK(KT_COLOR_INFO, 0), KT_INK(KT_COLOR_ACCENT, 0));
    kt_rule(&canvas, (struct kt_rect){32, 1, 26, 1}, "Load", KT_MUTED);
    kt_plot(&canvas, (struct kt_rect){32, 2, 26, 7}, load, NULL, 56, 100, KT_INK(KT_COLOR_SUCCESS, 0));
    kt_text(&canvas, (struct kt_rect){2, 11, 10, 1}, "Disk", KT_MUTED);
    kt_bar(&canvas, (struct kt_rect){12, 11, 40, 1}, 72, 100, KT_INK(KT_COLOR_WARNING, 0));
    kt_text(&canvas, (struct kt_rect){54, 11, 4, 1}, "72%", KT_BASE);
    for (int row = 0; row < 14; row++) {
        if (!kt_write_row(&canvas, row, stdout, &paint)) return 1;
        putchar('\n');
    }
    return 0;
}
```

## Graph

Cards joined by lines, for builds and other steps that depend on each other. The edge of a card that works glows.

<img src="../assets/pieces/graph.png" width="560" alt="Compile and lint lead to test, which leads to deploy">

<!-- graph.c -->
```c
#include <kettle/effects.h>
#include <kettle/program.h>

/* A build: compile and lint run side by side, then the tests, then deploy. */
static const struct { const char *title, *glyph; int x, y; kt_color tone; bool active; } steps[] = {
    {"compile", "✓", 3, 1, KT_COLOR_SUCCESS, false}, {"lint", "✓", 33, 1, KT_COLOR_SUCCESS, false},
    {"test", "●", 18, 6, KT_COLOR_ACCENT, true}, {"deploy", "○", 18, 11, KT_COLOR_MUTED, false}};
static const struct { int from, to; } edges[] = {{0, 2}, {1, 2}, {2, 3}};
enum { WIDTH = 24, TICK = 1 };

static void init(void *model, struct kt_cmds *cmds) {
    (void)model;
    kt_cmd_timer(cmds, TICK, 80, 80);
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    double *phase = model;
    if (msg->type == KT_MSG_TIMER) *phase = *phase >= 0.95 ? 0 : *phase + 0.05;
    if (msg->type == KT_MSG_KEY && msg->u.event.key == 'q') kt_cmd_quit(cmds, 0);
    return false;
}

static void view(const void *model, struct kt_frame *frame) {
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    for (int i = 0; i < 3; i++) {   /* lines that meet join into a tee */
        int from = steps[edges[i].from].x + WIDTH / 2, to = steps[edges[i].to].x + WIDTH / 2;
        int top = steps[edges[i].from].y + KT_CARD_HEIGHT, bottom = steps[edges[i].to].y - 1;
        struct kt_point line[] = {{from, top}, {from, top + 1}, {to, top + 1}, {to, bottom}};
        kt_path(canvas, line, 4, KT_INK(KT_COLOR_MUTED, 0));
    }
    for (int i = 0; i < 4; i++) {
        struct kt_card card = {.glyph = steps[i].glyph, .title = steps[i].title, .tone = steps[i].tone,
                               .detail = steps[i].active ? "82 of 118 passed" : NULL,
                               .active = steps[i].active, .phase = *(const double *)model};
        kt_card_view(&card, canvas, (struct kt_rect){steps[i].x, steps[i].y, WIDTH, KT_CARD_HEIGHT});
    }
}

int main(void) {
    static const struct kt_app app = {init, update, view};
    double phase = 0;
    struct kt_options options = {.alt_screen = true, .theme = &kt_theme_dark};
    struct kt_program *program = kt_program_new(&app, &phase, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

`kt_graph_layout` works out positions for you, up to 128 nodes.

## Your own theme

Views name what a thing is, and the theme says how it looks. Colours are converted for terminals that show fewer.

<img src="../assets/pieces/theme.png" width="560" alt="A panel in a green theme with an amber accent">

<!-- theme.c -->
```c
#include <kettle/program.h>

/* Views draw with names such as KT_COLOR_ACCENT. A theme says what they look like. */
static const struct kt_theme forest = {"forest", {
    [KT_TOKEN_TEXT] = {.color = KT_HEX(0xE4EBDD)},       [KT_TOKEN_MUTED] = {.color = KT_HEX(0x9DB08F)},
    [KT_TOKEN_SURFACE] = {.color = KT_HEX(0x16211A)},    [KT_TOKEN_BORDER] = {.color = KT_HEX(0x4C6B52)},
    [KT_TOKEN_ACCENT] = {.color = KT_HEX(0xE8B04B)},     [KT_TOKEN_SUCCESS] = {.color = KT_HEX(0x7FC97F)},
    [KT_TOKEN_DANGER] = {.color = KT_HEX(0xE5735C)}}};
static const struct kt_theme *const themes[] = {&forest, &kt_theme_dark, &kt_theme_light, &kt_theme_terminal};

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    int *theme = model;
    if (msg->type != KT_MSG_KEY) return false;
    if (msg->u.event.key == 't') kt_cmd_theme(cmds, themes[*theme = (*theme + 1) % 4]);
    if (msg->u.event.key == 'q') kt_cmd_quit(cmds, 0);
    return true;
}

static void view(const void *model, struct kt_frame *frame) {
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    char title[64];
    snprintf(title, sizeof(title), "The %s theme", themes[*(const int *)model]->name);
    kt_panel(canvas, (struct kt_rect){1, 1, 46, 8}, title);
    kt_text(canvas, (struct kt_rect){4, 3, 40, 1}, "An accent", KT_INK(KT_COLOR_ACCENT, KT_BOLD));
    kt_text(canvas, (struct kt_rect){4, 4, 40, 1}, "All tests passed", KT_INK(KT_COLOR_SUCCESS, 0));
    kt_text(canvas, (struct kt_rect){4, 5, 40, 1}, "One file is missing", KT_INK(KT_COLOR_DANGER, 0));
    kt_text(canvas, (struct kt_rect){4, 6, 40, 1}, "t next theme   q quit", KT_MUTED);
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    int theme = 0;
    struct kt_options options = {.alt_screen = true, .theme = themes[0]};
    struct kt_program *program = kt_program_new(&app, &theme, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    return status < 0 ? 1 : status;
}
```

## A terminal inside your program

A real shell in a panel. The same works for an editor or any other program.

<img src="../assets/pieces/shell.png" width="560" alt="A shell in a panel that has just run ls and echo">

<!-- shell.c -->
```c
#include <kettle/program.h>
#include <kettle/pty_posix.h>
#include <kettle/terminal.h>
#include <poll.h>
#include <unistd.h>

enum { COLUMNS = 200, ROWS = 60, HISTORY = 500 };
struct model { struct kt_pty pty; struct kt_terminal_model screen; uint64_t watch; short events; };

/* Joins the shell to the loop; there is a message whenever it can be read or written. */
static void watch(struct model *m, struct kt_cmds *cmds) {
    short events = (short)(POLLIN | (m->pty.pending_length ? POLLOUT : 0));
    if (events == m->events) return;
    if (m->watch) kt_cmd_cancel(cmds, m->watch);
    m->watch = kt_cmd_watch(cmds, 0, m->pty.fd, m->events = events);
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    char bytes[4096];
    ssize_t length;
    size_t reply;
    if (msg->type == KT_MSG_RESIZE) {
        int columns = msg->u.resize.columns - 2, rows = msg->u.resize.rows - 2;
        columns = columns > COLUMNS ? COLUMNS : columns < 1 ? 1 : columns;
        rows = rows > ROWS ? ROWS : rows < 1 ? 1 : rows;
        kt_term_resize(&m->screen, columns, rows);
        kt_pty_resize(&m->pty, columns, rows);
    }
    if (msg->type == KT_MSG_KEY) kt_pty_enqueue(&m->pty, msg->u.event.bytes, msg->u.event.length);
    if (msg->type == KT_MSG_FD && (length = kt_pty_read(&m->pty, bytes, sizeof(bytes))) > 0) {
        kt_term_feed(&m->screen, bytes, (size_t)length);
        while ((reply = kt_term_take_reply(&m->screen, bytes, sizeof(bytes))) > 0) kt_pty_enqueue(&m->pty, bytes, reply);
    }
    kt_pty_flush(&m->pty);
    kt_pty_reap(&m->pty);
    if (m->pty.finished || m->pty.eof) kt_cmd_quit(cmds, 0);   /* type "exit" to leave */
    else watch(m, cmds);
    return msg->type != KT_MSG_SIGNAL;
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame), inside;
    struct kt_rect all = {0, 0, kt_frame_columns(frame), kt_frame_rows(frame)};
    kt_panel(canvas, all, "A shell in a panel");
    if (!kt_canvas_view(&inside, canvas, kt_box_inner(all, &kt_border_light))) return;
    kt_term_draw(&m->screen, &inside, 0, true);
}

int main(void) {
    static struct kt_cell primary[COLUMNS * ROWS], alternate[COLUMNS * ROWS], history[COLUMNS * HISTORY];
    static struct model m;
    static char *shell[] = {"/bin/sh", NULL};
    static const struct kt_app app = {.update = update, .view = view};
    struct kt_options options = {.alt_screen = true, .theme = &kt_theme_dark};
    struct termios settings;
    if (tcgetattr(0, &settings) || !kt_pty_spawn(&m.pty, shell[0], shell, &settings, 80, 24)) return 1;
    kt_term_init(&m.screen, primary, alternate, COLUMNS, ROWS, history, HISTORY, 80, 24);
    struct kt_program *program = kt_program_new(&app, &m, &options);
    int status = program ? kt_program_run(program) : 1;
    kt_program_free(program);
    kt_pty_close(&m.pty);
    return status < 0 ? 1 : status;
}
```

It knows [a limited set of terminal sequences](../src/kettle/TERMINAL.md). `examples/workspace.c` adds scrolling and more panes.

## Testing

Run your program without a terminal: type keys, move the clock and read the screen.

<!-- testing.c -->
```c
#include <kettle/program.h>
#include <kettle/testing.h>
#include <assert.h>

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    int *count = model;
    if (msg->type == KT_MSG_KEY && msg->u.event.key == '+') ++*count;
    if (msg->type == KT_MSG_KEY && msg->u.event.key == 'q') kt_cmd_quit(cmds, 0);
    return msg->type == KT_MSG_KEY;
}

static void view(const void *model, struct kt_frame *frame) {
    char line[32];
    snprintf(line, sizeof(line), "Count: %d", *(const int *)model);
    kt_text(kt_frame_canvas(frame), (struct kt_rect){0, 0, 30, 1}, line, KT_BASE);
}

int main(void) {
    static const struct kt_app app = {.update = update, .view = view};
    int count = 0;
    struct kt_test *test = kt_test_new(&app, &count, 40, 10, NULL);   /* a pretend 40x10 terminal */
    kt_test_type(test, "++");
    assert(kt_test_contains(test, "Count: 2"));                       /* what the screen shows */
    kt_test_type(test, "q");
    assert(!kt_test_running(test) && kt_test_status(test) == 0);
    kt_test_free(test);
    return 0;
}
```

`kt_test_advance` moves the clock, and `kt_test_exit` answers for a child process.
