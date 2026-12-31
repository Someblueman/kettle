#ifndef KT_COMPONENTS_H
#define KT_COMPONENTS_H
/* Components: the pieces an application is built from (a footer of key
 * hints, a list, a table, a text field, a dialog, ...), in the shape of the
 * runtime in program.h.
 *
 * Each component is a plain struct that the application keeps in its model
 * and initialises in place with kt_<name>_init. Nothing here allocates:
 * storage a component needs is inline and bounded, or supplied by the
 * caller, and the data it shows comes through callbacks or caller-owned
 * arrays that are read where they are, never copied.
 *
 *   kt_<name>_update(component, msg, cmds)
 *       feeds it one message and says what happened in the component's own
 *       result enum. Every one starts with _IGNORED (0: not for this
 *       component, the application handles it) and _HANDLED (1: consumed,
 *       nothing to act on); the values after those are outcomes the
 *       application acts on, such as KT_LIST_CHOSEN. Keys are routed by
 *       offering them to the focused component first.
 *   kt_<name>_view(component, canvas, area)
 *       draws it into an area of the frame. It never changes the component.
 *   kt_<name>_place(component, area)
 *       tells it, from update, where its view will draw: scrolling needs the
 *       height and the mouse needs the position. Call it when the layout
 *       changes (on KT_MSG_RESIZE) with the area the view will be given.
 *
 * Keys come from each component's own binding table, `keys`, in keymap.h
 * terms: an application rebinds them with kt_keymap_configure on
 * kt_<name>_keymap(), and the footer and help screen are generated from the
 * same table that drives input (struct kt_help). Every look is a theme token
 * by default, in the component's `style` member, which an application may
 * change per instance after init.
 *
 * A component that keeps time (spinner, toast) asks for a timer with the tag
 * given at init, recognises its own KT_MSG_TIMER by that tag and the timer's
 * id, and cancels the timer whenever it has nothing to show, so an idle
 * program stays asleep.
 *
 * Part of the optional POSIX layer: messages and commands are program.h's. */
#include "program.h"
#include "keymap.h"
#include "layout.h"
#include "tree.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Every scope bit: a binding table read as a whole. */
#define KT_SCOPE_ALL UINT32_MAX
/* The position of no item. */
#define KT_NONE ((size_t)-1)

/* ---- text -------------------------------------------------------------- */

/* A paragraph: text wrapped at blanks to the area's width, one row per line,
 * with '\n' starting a new line. A word longer than the width is cut between
 * cells. Returns the rows used; rows beyond the area are not drawn.
 * kt_paragraph_height counts the rows the same text takes at a width. */
int kt_paragraph(struct kt_canvas *canvas, struct kt_rect area, const char *text, struct kt_style style);
int kt_paragraph_height(const char *text, int width);

/* ---- fuzzy matching ----------------------------------------------------- */

/* Most matched characters kt_fuzzy reports positions for. */
#define KT_FUZZY_POSITIONS 64
/* Scores `text` against `pattern` typed as an abbreviation: every character
 * of the pattern must appear in the text in order, ignoring ASCII case;
 * blanks in the pattern are skipped. Returns -1 when the text does not match,
 * otherwise a score where higher is better: characters that are adjacent,
 * that start the text or a word, and a short overall span score more. An
 * empty pattern matches everything with score 0. `positions`, when not NULL,
 * receives the byte offset in `text` of each matched character, at most
 * `capacity` of them; their count is the pattern's length in characters
 * less its blanks, up to capacity. */
int kt_fuzzy(const char *pattern, const char *text, size_t *positions, size_t capacity);

/* A filtered item: its index in the caller's data and its score. */
struct kt_match { size_t index; int score; };
/* Orders matches best first: higher score, then lower index. In place, no
 * allocation, O(n log n). */
void kt_fuzzy_rank(struct kt_match *matches, size_t count);

/* ---- help and footer ---------------------------------------------------- */

/* One binding table and the scopes of it that are live, as kt_keymap_feed
 * reads it. A component's table is `keys` with kt_<name>_scope(). */
struct kt_help_source { const struct kt_binding *bindings; size_t count; uint32_t scope; };
#define KT_HELP_SOURCES 8

/* Key hints generated from binding tables, so what a footer says is what the
 * keys do. An entry is a binding live in its source's scope that has a label
 * and a chord; bindings next to each other in one table with the same label
 * are one entry ("up" and "down" labelled "select" read "up/down select"),
 * and three or more read first to last ("1-9 jump to tab"). Keys are written
 * with kt_chord_hint.
 *
 * The short form is one line that fits its width, entries separated by
 * a bullet (U+2022; a bar on an ASCII canvas). It lists entries in source
 * order; when they do not all fit, it drops the lowest-priority entries
 * (the latest first among equals), never part of one, and ends with the
 * help's own toggle and "more" ("? more"). A negative priority keeps a
 * binding out of the short form.
 *
 * The full form lists every entry with all of its chords (the first only
 * when all of them would take more than twelve columns), under the heading
 * of its binding's group, groups in the order they first appear, each
 * group's entries in as many columns as the width holds, filled top to
 * bottom. Key columns line up across groups. */
enum kt_help_action { KT_HELP_TOGGLE, KT_HELP_CLOSE, KT_HELP_ACTIONS };
enum kt_help_result { KT_HELP_IGNORED, KT_HELP_HANDLED, KT_HELP_OPENED, KT_HELP_CLOSED };
struct kt_help_style {
    struct kt_style key, label, separator, heading;
};
struct kt_help {
    struct kt_help_source sources[KT_HELP_SOURCES];
    size_t count;
    bool full;              /* the full form is open (toggled by the keys)    */
    const char *more;       /* label after the toggle when entries dropped    */
    struct kt_help_style style;
    struct kt_binding keys[KT_HELP_ACTIONS];   /* help.toggle "?", help.close "esc" */
    struct kt_keymap_state chord;
};
void kt_help_init(struct kt_help *help);
/* Sets what the help describes. Sources are listed in order; the help's own
 * toggle is not added unless passed. Returns false, keeping the first
 * KT_HELP_SOURCES, when there are more. The tables are not copied and must
 * stay in place while the help uses them. */
bool kt_help_set(struct kt_help *help, const struct kt_help_source *sources, size_t count);
/* Toggle opens and closes the full form; close (Esc) closes it while open. */
enum kt_help_result kt_help_update(struct kt_help *help, const struct kt_msg *msg, struct kt_cmds *cmds);
/* The short form on the first row of the area; returns the columns drawn. */
int kt_help_view(const struct kt_help *help, struct kt_canvas *canvas, struct kt_rect area);
/* The full form: headings and columns from the area's top-left; returns the
 * rows drawn. kt_help_full_height says how many rows it takes at a width,
 * kt_help_full_width how wide it is with a number of columns. */
int kt_help_full_view(const struct kt_help *help, struct kt_canvas *canvas, struct kt_rect area);
int kt_help_full_height(const struct kt_help *help, int width);
int kt_help_full_width(const struct kt_help *help, int columns);
uint32_t kt_help_scope(const struct kt_help *help);
struct kt_keymap kt_help_keymap(struct kt_help *help);
/* The short form of any sources, with a given toggle chord for "more" (NULL
 * for none), for a footer or a dialog's bottom edge. */
int kt_help_line(struct kt_canvas *canvas, struct kt_rect area, const struct kt_help_source *sources, size_t count,
                 const struct kt_binding *toggle, const char *more, const struct kt_help_style *style);

/* ---- text input --------------------------------------------------------- */

/* One line of editable text: a cursor, horizontal scrolling, a prompt, a
 * placeholder, a character limit, validation and suggestions.
 *
 * The text lives in the caller's buffer (kt_textinput_init) or, given NULL,
 * in KT_TEXTINPUT_LOCAL bytes inside the struct. Printable keys insert; a
 * paste arrives as one message and is inserted as one edit, with line breaks
 * and tabs as spaces and other controls left out. Word motions are alt+b and
 * alt+f (ctrl+left and ctrl+right); alt+backspace and ctrl+w delete a word
 * back, ctrl+u and ctrl+k to the start and the end. The cursor is drawn as a
 * reverse-video cell; kt_textinput_cursor gives its position for an
 * application that shows the terminal's cursor there instead.
 *
 * The validation hook runs after every change and on Enter; it returns false
 * with a reason in `error`. Enter then reports _INVALID instead of
 * _SUBMITTED. Suggestions are caller strings: the first one that extends
 * what is typed shows faintly after the cursor, tab or right at the end
 * takes it, ctrl+n and ctrl+p step through the others. */
#define KT_TEXTINPUT_LOCAL 128
#define KT_TEXTINPUT_ERROR 96
enum kt_textinput_action {
    KT_TEXTINPUT_LEFT, KT_TEXTINPUT_RIGHT, KT_TEXTINPUT_WORD_LEFT, KT_TEXTINPUT_WORD_RIGHT,
    KT_TEXTINPUT_HOME, KT_TEXTINPUT_END, KT_TEXTINPUT_BACKSPACE, KT_TEXTINPUT_DELETE,
    KT_TEXTINPUT_DELETE_WORD, KT_TEXTINPUT_DELETE_START, KT_TEXTINPUT_DELETE_END,
    KT_TEXTINPUT_ACCEPT, KT_TEXTINPUT_NEXT_SUGGESTION, KT_TEXTINPUT_PREVIOUS_SUGGESTION,
    KT_TEXTINPUT_SUBMIT, KT_TEXTINPUT_ACTIONS
};
enum kt_textinput_result {
    KT_TEXTINPUT_IGNORED, KT_TEXTINPUT_HANDLED,
    KT_TEXTINPUT_CHANGED,     /* the text changed                               */
    KT_TEXTINPUT_SUBMITTED,   /* Enter, and the text is valid                   */
    KT_TEXTINPUT_INVALID      /* Enter, refused by validation: see `error`      */
};
struct kt_textinput_style {
    struct kt_style text, prompt, prompt_focused, placeholder, cursor, suggestion, field;
};
typedef bool (*kt_validate_fn)(void *context, const char *text, char *error, size_t capacity);
struct kt_textinput {
    char *buffer;                 /* NULL: `local`                              */
    size_t capacity;              /* bytes in buffer, terminator included       */
    size_t length, cursor;        /* bytes; the cursor is on a scalar boundary  */
    size_t offset;                /* first byte shown                           */
    size_t limit;                 /* most characters; 0: as many as fit         */
    const char *prompt;           /* before the text; default U+2503 and a space */
    const char *placeholder;      /* drawn faintly while empty                  */
    bool focused;                 /* draws the cursor and the focused prompt    */
    uint32_t mask;                /* 0: plaintext; non-zero: mask glyph         */
    kt_validate_fn validate;
    void *validate_context;
    bool valid;
    char error[KT_TEXTINPUT_ERROR];
    const char *const *suggestions;
    size_t suggestion_count, suggestion;   /* which matching one is offered     */
    struct kt_rect area;
    struct kt_textinput_style style;
    struct kt_binding keys[KT_TEXTINPUT_ACTIONS];
    struct kt_keymap_state chord;
    char local[KT_TEXTINPUT_LOCAL];
};
/* buffer may be NULL; otherwise capacity is at least 1 and the buffer's
 * current text, if terminated within it, is kept. */
void kt_textinput_init(struct kt_textinput *input, char *buffer, size_t capacity);
enum kt_textinput_result kt_textinput_update(struct kt_textinput *input, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_textinput_view(const struct kt_textinput *input, struct kt_canvas *canvas, struct kt_rect area);
void kt_textinput_place(struct kt_textinput *input, struct kt_rect area);
const char *kt_textinput_value(const struct kt_textinput *input);
/* Replaces the text, cut to the capacity and limit; the cursor goes to the end. */
void kt_textinput_set(struct kt_textinput *input, const char *text);
/* Runs the validation hook now; true when the text is valid. */
bool kt_textinput_validate(struct kt_textinput *input);
/* Inserts at the cursor as typing would; false when nothing fitted. */
bool kt_textinput_insert(struct kt_textinput *input, const char *text, size_t length);
/* The suggestion offered now, or NULL. */
const char *kt_textinput_suggestion(const struct kt_textinput *input);
/* False if unfocused or if the placed area has no room for a cursor. */
bool kt_textinput_cursor(const struct kt_textinput *input, int *x, int *y);
uint32_t kt_textinput_scope(const struct kt_textinput *input);
struct kt_keymap kt_textinput_keymap(struct kt_textinput *input);

/* ---- text area ---------------------------------------------------------- */

/* Several lines of editable text in the caller's buffer, wrapped at blanks to
 * the width of the area and scrolled to keep the cursor in view. Enter
 * submits; ctrl+j and alt+enter start a new line, and a paste keeps its line
 * breaks (tabs become blanks, other controls are left out). Up and down move
 * by rows as drawn and keep their column; the keys within a line are those of
 * the text input, with home, end, ctrl+u and ctrl+k acting on the line. The
 * area is at least 5 columns wide, the room one wide character needs. */
enum kt_textarea_action {
    KT_TEXTAREA_LEFT, KT_TEXTAREA_RIGHT, KT_TEXTAREA_UP, KT_TEXTAREA_DOWN,
    KT_TEXTAREA_WORD_LEFT, KT_TEXTAREA_WORD_RIGHT, KT_TEXTAREA_HOME, KT_TEXTAREA_END,
    KT_TEXTAREA_BACKSPACE, KT_TEXTAREA_DELETE, KT_TEXTAREA_DELETE_WORD, KT_TEXTAREA_DELETE_START,
    KT_TEXTAREA_DELETE_END, KT_TEXTAREA_NEWLINE, KT_TEXTAREA_SUBMIT, KT_TEXTAREA_ACTIONS
};
enum kt_textarea_result {
    KT_TEXTAREA_IGNORED, KT_TEXTAREA_HANDLED,
    KT_TEXTAREA_CHANGED,      /* the text changed                               */
    KT_TEXTAREA_SUBMITTED     /* Enter                                          */
};
struct kt_textarea {
    char *buffer;
    size_t capacity;              /* bytes in buffer, terminator included       */
    size_t length, cursor;        /* bytes; the cursor is on a scalar boundary  */
    int top;                      /* the first row shown                        */
    int goal;                     /* the column up and down aim for, or -1      */
    bool focused;
    const char *placeholder;
    struct kt_rect area;
    struct kt_textinput_style style;      /* text, prompt (the bar), placeholder, cursor, field */
    struct kt_binding keys[KT_TEXTAREA_ACTIONS];
    struct kt_keymap_state chord;
};
/* capacity is at least 1; the buffer's current text, if terminated within
 * it, is kept. */
void kt_textarea_init(struct kt_textarea *area, char *buffer, size_t capacity);
enum kt_textarea_result kt_textarea_update(struct kt_textarea *area, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_textarea_view(const struct kt_textarea *area, struct kt_canvas *canvas, struct kt_rect r);
void kt_textarea_place(struct kt_textarea *area, struct kt_rect r);
/* The rows the text takes in an area of this width, for one that grows. */
int kt_textarea_height(const struct kt_textarea *area, int width);
void kt_textarea_set(struct kt_textarea *area, const char *text);
/* Inserts at the cursor as a paste would; false when nothing fitted. */
bool kt_textarea_insert(struct kt_textarea *area, const char *text, size_t length);
/* False if unfocused or if the placed area has no room for a cursor. */
bool kt_textarea_cursor(const struct kt_textarea *area, int *x, int *y);
struct kt_keymap kt_textarea_keymap(struct kt_textarea *area);

/* ---- list --------------------------------------------------------------- */

/* One row of a list, as the application's callback describes it. Strings
 * are borrowed and must stay valid until the view or update that asked
 * returns. */
struct kt_list_item {
    const char *title;
    const char *detail;     /* height 1: right-aligned; height 2: second line */
    const char *icon;       /* a glyph before the title, such as a status dot */
    kt_color icon_color;    /* KT_DEFAULT: the title's colour                 */
    bool header;            /* a section header: never selected               */
};
typedef void (*kt_list_item_fn)(void *context, size_t index, struct kt_list_item *item);

/* A selectable, scrolling list over the caller's items, read through a
 * callback so nothing is copied, with optional section headers, items one or
 * two rows high, a status line, an empty text and filter-as-you-type.
 *
 * Rows: without a filter, every item in order. With one, the items whose
 * title matches it (kt_fuzzy), best first unless `ranked` is false, matched
 * characters highlighted; headers are left out while filtering. The filter
 * needs caller storage for its matches (kt_list_filter_storage); with
 * fewer slots than matches, the first that fit in item order are shown.
 *
 * '/' starts typing a filter, which goes to an embedded text input: typed
 * characters edit it, the arrow and page keys still move, Enter keeps the
 * filter and returns to the list, and Esc, then or later, clears it. The selected row is filled and marked
 * with a bar at its left edge, and everything on it (bar, icon, title,
 * detail, matched characters) takes the fill's foreground, which the theme
 * makes read on the selection; an unfocused list keeps the bar only. The
 * table and the palette draw their selected rows the same way. The
 * mouse wheel scrolls; a click selects, and a click on the selected item
 * chooses it. */
enum kt_list_action {
    KT_LIST_UP, KT_LIST_DOWN, KT_LIST_PAGE_UP, KT_LIST_PAGE_DOWN, KT_LIST_TOP, KT_LIST_BOTTOM,
    KT_LIST_CHOOSE, KT_LIST_FILTER, KT_LIST_FILTER_ACCEPT, KT_LIST_FILTER_CLEAR, KT_LIST_TOGGLE_MARK,
    KT_LIST_ACTIONS
};
enum kt_list_result {
    KT_LIST_IGNORED, KT_LIST_HANDLED,
    KT_LIST_MOVED,     /* the selection moved to another item (or none)      */
    KT_LIST_CHOSEN,    /* Enter or a click on the selected item              */
    KT_LIST_MARKED     /* Space toggled the selected item's mark             */
};
/* Scope bits of the list's bindings; kt_list_scope says which are live:
 * browsing, filtering possible, typing a filter, a filter applied, multi-select. */
enum { KT_LIST_SCOPE_BROWSE = 1, KT_LIST_SCOPE_FILTERABLE = 2, KT_LIST_SCOPE_FILTERING = 4, KT_LIST_SCOPE_FILTERED = 8,
       KT_LIST_SCOPE_MULTI = 16 };
struct kt_list_style {
    struct kt_style title, title_selected, detail, header, header_rule, selection, bar, bar_unfocused,
        match, status, empty, scrollbar, thumb;
};
struct kt_list {
    kt_list_item_fn item;
    void *context;
    size_t count;              /* items in the caller's data                     */
    size_t selected;           /* row of the selection, KT_NONE when none        */
    size_t top;                /* first row shown                                */
    int item_height;           /* 1 or 2 rows per item; headers take one         */
    bool focused, ranked, status_line, scrollbar;
    const char *empty;         /* shown when there are no rows                   */
    struct kt_match *matches;  /* filter storage                                 */
    size_t match_capacity, match_count;
    bool *marks;               /* optional multi-select marks indexed by item    */
    size_t mark_capacity;
    bool filtering;            /* the filter input has the keys                  */
    struct kt_textinput filter;
    struct kt_rect area;
    struct kt_list_style style;
    struct kt_binding keys[KT_LIST_ACTIONS];
    struct kt_keymap_state chord;
};
void kt_list_init(struct kt_list *list, kt_list_item_fn item, void *context, size_t count);
/* Enables filtering with room for `capacity` matches. */
void kt_list_filter_storage(struct kt_list *list, struct kt_match *matches, size_t capacity);
/* Enables multi-select marks with caller-owned storage indexed by item index. */
void kt_list_mark_storage(struct kt_list *list, bool *marks, size_t capacity);
bool kt_list_is_marked(const struct kt_list *list, size_t index);
void kt_list_set_marked(struct kt_list *list, size_t index, bool marked);
void kt_list_clear_marks(struct kt_list *list);
size_t kt_list_marked_count(const struct kt_list *list);
/* The data changed: `count` items now. The filter is applied again and the
 * selection stays on the same item index when it is still a row. */
void kt_list_set_count(struct kt_list *list, size_t count);
/* Applies filter text as if typed (empty clears it). */
void kt_list_set_filter(struct kt_list *list, const char *text);
enum kt_list_result kt_list_update(struct kt_list *list, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_list_view(const struct kt_list *list, struct kt_canvas *canvas, struct kt_rect area);
void kt_list_place(struct kt_list *list, struct kt_rect area);
/* Rows shown (items, or matches while filtering, headers included). */
size_t kt_list_rows(const struct kt_list *list);
/* The item index of a row, KT_NONE beyond the end. */
size_t kt_list_row_item(const struct kt_list *list, size_t row);
/* The selected item's index, KT_NONE when nothing is selected. */
size_t kt_list_index(const struct kt_list *list);
/* Selects the row showing item `index`; false when no row shows it. */
bool kt_list_select(struct kt_list *list, size_t index);
uint32_t kt_list_scope(const struct kt_list *list);
struct kt_keymap kt_list_keymap(struct kt_list *list);

/* ---- table -------------------------------------------------------------- */

/* A column: its heading, how it shares the width (layout.h constraints) and
 * how its cells align. */
struct kt_table_column { const char *title; struct kt_constraint width; enum kt_align align; };
/* One cell as the callback describes it. `color` KT_DEFAULT is the row's
 * text colour; attrs are added to it. The text is borrowed, as for lists. */
struct kt_table_cell { const char *text; kt_color color; unsigned attrs; };
typedef void (*kt_table_cell_fn)(void *context, size_t row, size_t column, struct kt_table_cell *cell);
typedef bool (*kt_table_draw_fn)(void *context, struct kt_canvas *canvas, struct kt_rect area,
                                 size_t row, size_t column, struct kt_style style);
#define KT_TABLE_COLUMNS 32

/* Rows of columns from the caller's data, with a header, the list's
 * selection and scrolling, cells cut with an ellipsis where they do not fit,
 * and a sort indicator. Sorting is the application's: 's' (or a click on a
 * heading) asks for the next column or the clicked one, 'S' (or a second
 * click) reverses the order; the table records the choice in sort_column
 * and sort_descending, reports _SORTED, and the application reorders its
 * data. Columns past KT_TABLE_COLUMNS are not shown. */
enum kt_table_action {
    KT_TABLE_UP, KT_TABLE_DOWN, KT_TABLE_PAGE_UP, KT_TABLE_PAGE_DOWN, KT_TABLE_TOP, KT_TABLE_BOTTOM,
    KT_TABLE_CHOOSE, KT_TABLE_SORT, KT_TABLE_REVERSE,
    KT_TABLE_FILTER, KT_TABLE_FILTER_ACCEPT, KT_TABLE_FILTER_CLEAR,
    KT_TABLE_LEFT, KT_TABLE_RIGHT, KT_TABLE_TOGGLE_MARK, KT_TABLE_ACTIONS
};
enum kt_table_result {
    KT_TABLE_IGNORED, KT_TABLE_HANDLED, KT_TABLE_MOVED, KT_TABLE_CHOSEN, KT_TABLE_SORTED, KT_TABLE_MARKED
};
enum {
    KT_TABLE_SCOPE_BROWSE = 1, KT_TABLE_SCOPE_SORTABLE = 2,
    KT_TABLE_SCOPE_FILTERABLE = 4, KT_TABLE_SCOPE_FILTERING = 8,
    KT_TABLE_SCOPE_FILTERED = 16, KT_TABLE_SCOPE_HSCROLL = 32,
    KT_TABLE_SCOPE_MULTI = 64
};
struct kt_table_style {
    struct kt_style header, sort, cell, cell_selected, selection, bar, bar_unfocused, match, status, empty, scrollbar, thumb;
};
struct kt_table {
    const struct kt_table_column *columns;
    size_t column_count;
    kt_table_cell_fn cell;
    kt_table_draw_fn draw_cell;
    void *context;
    size_t count, selected, top;     /* rows; selected is KT_NONE when empty  */
    size_t sort_column;              /* KT_NONE: unsorted                     */
    bool sort_descending, sortable;
    bool focused, header, status_line, scrollbar;
    bool horizontal_scroll, ranked, filtering;
    size_t first_column;
    struct kt_match *matches;
    size_t match_capacity, match_count;
    struct kt_textinput filter;
    bool *marks;
    size_t mark_capacity;
    int gap;                         /* columns between columns; default 2    */
    const char *empty;
    struct kt_rect area;
    struct kt_table_style style;
    struct kt_binding keys[KT_TABLE_ACTIONS];
    struct kt_keymap_state chord;
};
void kt_table_init(struct kt_table *table, const struct kt_table_column *columns, size_t column_count,
                   kt_table_cell_fn cell, void *context, size_t count);
void kt_table_filter_storage(struct kt_table *table, struct kt_match *matches, size_t capacity);
void kt_table_set_filter(struct kt_table *table, const char *text);
size_t kt_table_rows(const struct kt_table *table);
size_t kt_table_row_item(const struct kt_table *table, size_t row);
size_t kt_table_index(const struct kt_table *table);
bool kt_table_select(struct kt_table *table, size_t index);
void kt_table_mark_storage(struct kt_table *table, bool *marks, size_t capacity);
bool kt_table_is_marked(const struct kt_table *table, size_t index);
void kt_table_set_marked(struct kt_table *table, size_t index, bool marked);
void kt_table_clear_marks(struct kt_table *table);
size_t kt_table_marked_count(const struct kt_table *table);
/* The data changed; the selection is kept in range. */
void kt_table_set_count(struct kt_table *table, size_t count);
enum kt_table_result kt_table_update(struct kt_table *table, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_table_view(const struct kt_table *table, struct kt_canvas *canvas, struct kt_rect area);
void kt_table_place(struct kt_table *table, struct kt_rect area);
/* Where each column is drawn in an area: `parts` holds column_count
 * rectangles (at most KT_TABLE_COLUMNS), the header row's. */
void kt_table_columns(const struct kt_table *table, struct kt_rect area, struct kt_rect *parts);
uint32_t kt_table_scope(const struct kt_table *table);
struct kt_keymap kt_table_keymap(struct kt_table *table);

/* ---- viewport ----------------------------------------------------------- */

/* A line of a viewport, as styled runs: the callback fills at most
 * `capacity` spans and returns how many. Texts are borrowed until the call
 * that asked returns. */
typedef size_t (*kt_viewport_line_fn)(void *context, size_t index, struct kt_span *spans, size_t capacity);
#define KT_VIEWPORT_SPANS 32

/* Scrollable read-only text: lines of styled runs from a callback, or the
 * rows of a canvas the application drew (kt_viewport_set_canvas). Lines are
 * clipped, with left and right scrolling sideways, or wrapped at blanks
 * (`wrap`; a canvas is always clipped). With `follow`, a viewport scrolled to
 * the end stays at the end as lines are added (kt_viewport_set_count), the
 * way a log is read; scrolling up leaves the end and scrolling back to it
 * returns. A scroll bar shows where the view is. Keys: arrows and j/k,
 * pgup/pgdn and b/space, half pages with ctrl+u/ctrl+d, g/G and home/end; the
 * mouse wheel scrolls three rows. */
enum kt_viewport_action {
    KT_VIEWPORT_UP, KT_VIEWPORT_DOWN, KT_VIEWPORT_PAGE_UP, KT_VIEWPORT_PAGE_DOWN, KT_VIEWPORT_HALF_UP,
    KT_VIEWPORT_HALF_DOWN, KT_VIEWPORT_TOP, KT_VIEWPORT_BOTTOM, KT_VIEWPORT_LEFT, KT_VIEWPORT_RIGHT,
    KT_VIEWPORT_SEARCH, KT_VIEWPORT_SEARCH_ACCEPT, KT_VIEWPORT_SEARCH_CLEAR,
    KT_VIEWPORT_NEXT_MATCH, KT_VIEWPORT_PREV_MATCH, KT_VIEWPORT_ACTIONS
};
enum kt_viewport_result { KT_VIEWPORT_IGNORED, KT_VIEWPORT_HANDLED };
enum {
    KT_VIEWPORT_SCOPE_SCROLL = 1, KT_VIEWPORT_SCOPE_SIDEWAYS = 2,
    KT_VIEWPORT_SCOPE_SEARCHABLE = 4, KT_VIEWPORT_SCOPE_SEARCHING = 8,
    KT_VIEWPORT_SCOPE_SEARCHED = 16
};
struct kt_viewport_style { struct kt_style scrollbar, thumb, match, match_current, status; };
struct kt_viewport {
    kt_viewport_line_fn line;
    void *context;
    const struct kt_canvas *source;  /* when set, its rows are the lines      */
    size_t count;                    /* lines                                 */
    size_t top;                      /* first line shown                      */
    int top_row;                     /* rows of it scrolled off, when wrapped */
    int left;                        /* columns scrolled off, when clipped    */
    bool wrap, follow, scrollbar;
    bool at_end;                     /* following the end now                 */
    bool searchable, searching, search_case_sensitive;
    size_t match_line, match_col, match_count, match_index;
    struct kt_textinput search;
    struct kt_rect area;
    struct kt_viewport_style style;
    struct kt_binding keys[KT_VIEWPORT_ACTIONS];
    struct kt_keymap_state chord;
};
void kt_viewport_init(struct kt_viewport *viewport, kt_viewport_line_fn line, void *context, size_t count);
/* Shows the rows of `source` instead; NULL goes back to the callback. */
void kt_viewport_set_canvas(struct kt_viewport *viewport, const struct kt_canvas *source);
/* The text changed: `count` lines now. Following, the end stays in view. */
void kt_viewport_set_count(struct kt_viewport *viewport, size_t count);
void kt_viewport_set_search(struct kt_viewport *viewport, const char *query);
bool kt_viewport_search_next(struct kt_viewport *viewport, bool forward);
enum kt_viewport_result kt_viewport_update(struct kt_viewport *viewport, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_viewport_view(const struct kt_viewport *viewport, struct kt_canvas *canvas, struct kt_rect area);
void kt_viewport_place(struct kt_viewport *viewport, struct kt_rect area);
/* Scrolls by rows (negative up), to the top, or to the end. */
void kt_viewport_scroll(struct kt_viewport *viewport, long rows);
void kt_viewport_top(struct kt_viewport *viewport);
void kt_viewport_bottom(struct kt_viewport *viewport);
bool kt_viewport_at_bottom(const struct kt_viewport *viewport);
/* Rows a line takes at a width: 1 clipped, its wrapped rows otherwise. */
int kt_viewport_line_rows(const struct kt_viewport *viewport, size_t index, int width);
/* How far down the view is, 0 to 100, by lines. */
int kt_viewport_percent(const struct kt_viewport *viewport);
uint32_t kt_viewport_scope(const struct kt_viewport *viewport);
struct kt_keymap kt_viewport_keymap(struct kt_viewport *viewport);

/* ---- confirm ------------------------------------------------------------ */

/* A question in a dialog panel: a title in its top edge, a body wrapped to
 * its width, buttons at the bottom right and key hints in its bottom edge.
 * y accepts and n or Esc cancels whatever button has the focus; left and
 * right (tab, shift+tab) move the focus and Enter or space presses the
 * focused button; a click presses the button under it. A destructive
 * question draws its border and its accepting button in the danger colour.
 * Given fewer rows than kt_confirm_height, it drops its blank rows first so
 * the body keeps as much room as there is; a body still taller than its room
 * scrolls (up and down, j and k, the page keys), and the bottom edge then
 * offers "more" while rows remain below.
 * Buttons are the caller's strings: the first two are cancel and accept as
 * set by init, and a third may be added for another way out (_CHOSEN).
 * A keyed question answers only to its keys and clicks: Enter and space press
 * no button, so a stray Enter never accepts (or cancels) it. */
#define KT_CONFIRM_BUTTONS 3
enum kt_confirm_action { KT_CONFIRM_ACCEPT, KT_CONFIRM_CANCEL, KT_CONFIRM_PREVIOUS, KT_CONFIRM_NEXT,
                         KT_CONFIRM_PRESS, KT_CONFIRM_SCROLL_UP, KT_CONFIRM_SCROLL_DOWN, KT_CONFIRM_PAGE_UP,
                         KT_CONFIRM_PAGE_DOWN, KT_CONFIRM_ACTIONS };
/* Scope bits of the bindings: always, rows below the body's room, rows
 * scrolled off its top. kt_confirm_scope says which are live. */
enum { KT_CONFIRM_SCOPE_ALL = 1, KT_CONFIRM_SCOPE_MORE = 2, KT_CONFIRM_SCOPE_BACK = 4 };
enum kt_confirm_result {
    KT_CONFIRM_IGNORED, KT_CONFIRM_HANDLED,
    KT_CONFIRM_ACCEPTED, KT_CONFIRM_CANCELLED,
    KT_CONFIRM_CHOSEN          /* another button: `chosen` says which         */
};
struct kt_confirm_style {
    struct kt_style border, border_destructive, title, body, button, button_focused, button_destructive;
    struct kt_help_style hints;
};
struct kt_confirm {
    const char *title, *body;
    const char *buttons[KT_CONFIRM_BUTTONS];
    size_t button_count;
    size_t accept, cancel;     /* the buttons y and n press                    */
    size_t focus;              /* the button Enter presses                     */
    size_t chosen;             /* the button pressed last                      */
    size_t scroll;             /* body rows scrolled off the top               */
    bool destructive, keyed;
    struct kt_rect area;
    struct kt_confirm_style style;
    struct kt_binding keys[KT_CONFIRM_ACTIONS];
    struct kt_keymap_state chord;
};
/* Buttons "cancel" then "accept". Destructive questions start on cancel,
 * other questions on accept. Set focus after init to choose another default.
 * The hint for y reads the accepting button's label in lower case ("y remove"). */
void kt_confirm_init(struct kt_confirm *confirm, const char *title, const char *body, const char *accept,
                     const char *cancel, bool destructive);
enum kt_confirm_result kt_confirm_update(struct kt_confirm *confirm, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_confirm_view(const struct kt_confirm *confirm, struct kt_canvas *canvas, struct kt_rect area);
void kt_confirm_place(struct kt_confirm *confirm, struct kt_rect area);
/* Rows the dialog needs at a width, its border included. */
int kt_confirm_height(const struct kt_confirm *confirm, int width);
/* Whether body rows lie below the room the placed dialog gives them. */
bool kt_confirm_more(const struct kt_confirm *confirm);
uint32_t kt_confirm_scope(const struct kt_confirm *confirm);
struct kt_keymap kt_confirm_keymap(struct kt_confirm *confirm);

/* ---- form --------------------------------------------------------------- */

/* A sequence of labelled fields: text (a caller's struct kt_textinput),
 * choice (one of the caller's options) and toggle. Tab and down move to the
 * next field, shift+tab and up back; left and right change a choice, space
 * or left and right flip a toggle; Enter submits and Esc cancels. Each field
 * shows its hint, or its error in its place. Submitting checks every text
 * field's validation and then the form's own, focuses the first field with
 * an error and reports _INVALID; otherwise _SUBMITTED. With a title the form
 * draws itself as a dialog panel, as kt_confirm does. `body`, when set, is a
 * paragraph wrapped above the fields (what the form is for, what submitting
 * does), counted by kt_form_height. */
#define KT_FIELD_ERROR 96
enum kt_field_kind {
    KT_FIELD_TEXT, KT_FIELD_CHOICE, KT_FIELD_TOGGLE,
    KT_FIELD_PASSWORD, KT_FIELD_NUMBER, KT_FIELD_SLIDER, KT_FIELD_MULTI
};
struct kt_field {
    enum kt_field_kind kind;
    const char *label, *hint;
    struct kt_textinput *input;            /* TEXT/PASSWORD: caller-owned             */
    const char *const *options;            /* CHOICE/MULTI: options; TOGGLE: off, on  */
    size_t option_count, choice;
    bool on;                               /* TOGGLE                                  */
    double value, min, max, step;          /* NUMBER, SLIDER                          */
    int decimals;                          /* NUMBER, SLIDER: decimal places          */
    uint64_t selected_mask;                /* MULTI: bit i = option i selected        */
    char error[KT_FIELD_ERROR];            /* set by validation or the application    */
};
enum kt_form_action { KT_FORM_NEXT, KT_FORM_PREVIOUS, KT_FORM_SUBMIT, KT_FORM_CANCEL, KT_FORM_LEFT, KT_FORM_RIGHT,
                      KT_FORM_FLIP, KT_FORM_ACTIONS };
enum kt_form_result {
    KT_FORM_IGNORED, KT_FORM_HANDLED,
    KT_FORM_CHANGED,      /* a field's value changed                          */
    KT_FORM_SUBMITTED, KT_FORM_INVALID, KT_FORM_CANCELLED
};
enum { KT_FORM_SCOPE_FIELDS = 1, KT_FORM_SCOPE_CHOICE = 2, KT_FORM_SCOPE_TOGGLE = 4, KT_FORM_SCOPE_NUMBER = 8 };
struct kt_form;
/* Cross-field validation: set fields' errors and return false to refuse. */
typedef bool (*kt_form_validate_fn)(void *context, struct kt_form *form);
struct kt_form_style {
    struct kt_style border, title, label, label_focused, hint, error, option, option_selected, field, prompt,
        prompt_focused, body;
    struct kt_help_style hints;
};
struct kt_form {
    const char *title;            /* NULL: fields only, without a panel       */
    const char *body;             /* NULL: no paragraph above the fields      */
    struct kt_field *fields;
    size_t count, focus;
    int scroll;
    kt_form_validate_fn validate;
    void *validate_context;
    struct kt_rect area;
    struct kt_form_style style;
    struct kt_binding keys[KT_FORM_ACTIONS];
    struct kt_keymap_state chord;
};
/* Focuses the first field; the fields stay the caller's. */
void kt_form_init(struct kt_form *form, const char *title, struct kt_field *fields, size_t count);
enum kt_form_result kt_form_update(struct kt_form *form, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_form_view(const struct kt_form *form, struct kt_canvas *canvas, struct kt_rect area);
void kt_form_place(struct kt_form *form, struct kt_rect area);
/* Rows the form needs at a width, its panel included when it has a title. */
int kt_form_height(const struct kt_form *form, int width);
/* Runs every check as submitting does; true when nothing has an error. */
bool kt_form_check(struct kt_form *form);
void kt_form_focus(struct kt_form *form, size_t field);
uint32_t kt_form_scope(const struct kt_form *form);
struct kt_keymap kt_form_keymap(struct kt_form *form);

/* ---- tabs --------------------------------------------------------------- */

/* A tab bar: the active tab filled with the accent, the others muted, an
 * optional badge after a label ("Attention 3"). When the tabs do not fit,
 * the inactive ones lose their padding, and then only those around the
 * active tab are shown, with an arrow at each side that hides some. tab and
 * ']' select the next tab, shift+tab and '[' the previous, 1 to 9 a tab by
 * number (a number with no tab is ignored); a click selects the tab under
 * it. */
struct kt_tab { const char *label, *badge; kt_color badge_color; };
enum kt_tabs_action { KT_TABS_NEXT, KT_TABS_PREVIOUS, KT_TABS_JUMP, KT_TABS_ACTIONS = KT_TABS_JUMP + 9 };
enum kt_tabs_result { KT_TABS_IGNORED, KT_TABS_HANDLED, KT_TABS_CHANGED };
struct kt_tabs_style { struct kt_style active, inactive, badge, badge_active, overflow; };
struct kt_tabs {
    const struct kt_tab *tabs;
    size_t count, active;
    struct kt_rect area;
    struct kt_tabs_style style;
    struct kt_binding keys[KT_TABS_ACTIONS];
    struct kt_keymap_state chord;
};
void kt_tabs_init(struct kt_tabs *tabs, const struct kt_tab *items, size_t count);
enum kt_tabs_result kt_tabs_update(struct kt_tabs *tabs, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_tabs_view(const struct kt_tabs *tabs, struct kt_canvas *canvas, struct kt_rect area);
void kt_tabs_place(struct kt_tabs *tabs, struct kt_rect area);
/* Where tab `index` is drawn in an area; an empty rectangle when hidden. */
struct kt_rect kt_tabs_rect(const struct kt_tabs *tabs, struct kt_rect area, size_t index);
uint32_t kt_tabs_scope(const struct kt_tabs *tabs);
struct kt_keymap kt_tabs_keymap(struct kt_tabs *tabs);

/* ---- spinner, progress, toasts ------------------------------------------ */

/* A spinner ticks only while it is running and shown: kt_spinner_start and
 * kt_spinner_stop say whether work is going on, kt_spinner_show whether the
 * view draws it. Its repeating timer exists exactly while both hold, so a
 * stopped or hidden spinner costs no wake-ups. */
struct kt_spinner {
    const char *const *frames;       /* Unicode frames; default braille dots   */
    size_t frame_count;
    const char *const *ascii_frames; /* for ASCII canvases; default | / - \   */
    size_t ascii_count;
    size_t frame;
    unsigned interval_ms;            /* default 80                             */
    uint64_t tag, timer;
    bool running, visible;
    const char *label;               /* drawn after the frame                  */
    struct kt_style style, label_style;
};
enum kt_spinner_result { KT_SPINNER_IGNORED, KT_SPINNER_HANDLED };
/* Visible and stopped. `tag` marks its timer messages. */
void kt_spinner_init(struct kt_spinner *spinner, uint64_t tag);
void kt_spinner_start(struct kt_spinner *spinner, struct kt_cmds *cmds);
void kt_spinner_stop(struct kt_spinner *spinner, struct kt_cmds *cmds);
void kt_spinner_show(struct kt_spinner *spinner, bool visible, struct kt_cmds *cmds);
/* Advances on its own timer; everything else is ignored. */
enum kt_spinner_result kt_spinner_update(struct kt_spinner *spinner, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_spinner_view(const struct kt_spinner *spinner, struct kt_canvas *canvas, struct kt_rect area);

/* ---- motion ------------------------------------------------------------- */

/* One clock for everything that moves: the view reads a phase or a frame
 * number from it, so any number of moving things cost one timer and stay in
 * step. kt_motion_want says whether anything on screen is working, and
 * kt_motion_enable whether the user wants motion at all; the timer exists
 * exactly while both hold, and without it every reading is 0, a still picture. */
struct kt_motion {
    uint64_t tag, timer, elapsed_ms;
    unsigned interval_ms;            /* default 80                             */
    bool wanted, enabled;
};
/* Enabled, and still. `tag` marks its timer messages. */
void kt_motion_init(struct kt_motion *motion, uint64_t tag);
void kt_motion_want(struct kt_motion *motion, bool wanted, struct kt_cmds *cmds);
void kt_motion_enable(struct kt_motion *motion, bool enabled, struct kt_cmds *cmds);
/* True when the message was this clock's tick. */
bool kt_motion_update(struct kt_motion *motion, const struct kt_msg *msg);
/* Where a cycle of `period_ms` stands, from 0 up to 1. */
double kt_motion_phase(const struct kt_motion *motion, unsigned period_ms);
/* The frame to show of `count` that last `frame_ms` each. */
size_t kt_motion_frame(const struct kt_motion *motion, size_t count, unsigned frame_ms);

/* A determinate progress bar: eighths of a cell with block characters, whole
 * cells of '#' on an ASCII canvas, an optional percentage after it. It has
 * no input and no timer: the application sets the value. */
struct kt_progress { double value; bool percent; struct kt_style fill, track, label; };
void kt_progress_init(struct kt_progress *progress);
/* Clamped to 0..1. */
void kt_progress_set(struct kt_progress *progress, double value);
void kt_progress_view(const struct kt_progress *progress, struct kt_canvas *canvas, struct kt_rect area);

/* Notifications that stack in a corner and go away by themselves. Each one
 * has its own one-shot timer for its timeout, so nothing ticks while they
 * wait and nothing at all when there are none. At most `limit` (up to
 * KT_TOASTS_MAX) show; a new one beyond that replaces the oldest. A click
 * dismisses the one under it, toast.dismiss (unbound by default) the newest,
 * as does kt_toasts_dismiss. Text is copied, cut at KT_TOAST_TEXT bytes. */
#define KT_TOASTS_MAX 4
#define KT_TOAST_TEXT 120
enum kt_toast_kind { KT_TOAST_INFO, KT_TOAST_SUCCESS, KT_TOAST_WARNING, KT_TOAST_ERROR };
struct kt_toast { char text[KT_TOAST_TEXT]; enum kt_toast_kind kind; uint64_t timer; };
enum kt_toasts_action { KT_TOASTS_DISMISS, KT_TOASTS_ACTIONS };
enum kt_toasts_result { KT_TOASTS_IGNORED, KT_TOASTS_HANDLED, KT_TOASTS_EXPIRED, KT_TOASTS_DISMISSED };
struct kt_toasts_style { struct kt_style body, info, success, warning, error; };
struct kt_toasts {
    struct kt_toast items[KT_TOASTS_MAX];   /* oldest first                     */
    size_t count, limit;                    /* limit default 3                  */
    unsigned timeout_ms;                    /* default 4000                     */
    int width;                              /* most columns per toast; 48       */
    uint64_t tag;
    struct kt_rect area;
    struct kt_toasts_style style;
    struct kt_binding keys[KT_TOASTS_ACTIONS];
    struct kt_keymap_state chord;
};
void kt_toasts_init(struct kt_toasts *toasts, uint64_t tag);
void kt_toasts_push(struct kt_toasts *toasts, struct kt_cmds *cmds, enum kt_toast_kind kind, const char *text);
/* Removes the newest, or every one; their timers are cancelled. */
void kt_toasts_dismiss(struct kt_toasts *toasts, struct kt_cmds *cmds);
void kt_toasts_clear(struct kt_toasts *toasts, struct kt_cmds *cmds);
enum kt_toasts_result kt_toasts_update(struct kt_toasts *toasts, const struct kt_msg *msg, struct kt_cmds *cmds);
/* Stacked in the bottom-right corner of the area, newest lowest. */
void kt_toasts_view(const struct kt_toasts *toasts, struct kt_canvas *canvas, struct kt_rect area);
void kt_toasts_place(struct kt_toasts *toasts, struct kt_rect area);
struct kt_keymap kt_toasts_keymap(struct kt_toasts *toasts);

/* ---- command palette ---------------------------------------------------- */

/* A dialog listing the application's bindings, filtered as one types
 * (kt_fuzzy over the label and the name, matches highlighted, best first),
 * each with its keys. Up and down (ctrl+p, ctrl+n) move, Enter chooses and
 * Esc cancels; a click chooses. kt_palette_chosen then gives the binding,
 * whose action the application performs as if its keys had been pressed.
 * Bindings with a label are listed, with or without keys. A footer's label is
 * short; with `describe` set (before kt_palette_set) each command reads as the
 * application says it: a title, which is what typing searches, and a second
 * line on what it would do now. A binding it returns false for is left out,
 * such as the keys that move a selection. */
#define KT_PALETTE_MAX 128
struct kt_command { char title[96], detail[256]; };
enum kt_palette_action { KT_PALETTE_UP, KT_PALETTE_DOWN, KT_PALETTE_CHOOSE, KT_PALETTE_CANCEL, KT_PALETTE_ACTIONS };
enum kt_palette_result { KT_PALETTE_IGNORED, KT_PALETTE_HANDLED, KT_PALETTE_CHOSEN, KT_PALETTE_CANCELLED };
struct kt_palette_style {
    struct kt_style border, title, label, name, keys, match, selection, bar, empty;   /* name: also a detail, and the count */
    struct kt_help_style hints;
};
struct kt_palette {
    const char *title;
    struct kt_help_source sources[KT_HELP_SOURCES];
    size_t source_count;
    struct kt_textinput query;
    struct kt_match matches[KT_PALETTE_MAX];   /* index: position among listed bindings */
    size_t match_count, listed, selected, top;
    int rows;                                  /* results shown at once; default 10      */
    bool (*describe)(void *context, const struct kt_binding *binding, struct kt_command *command);
    void *context;
    const struct kt_binding *chosen;
    struct kt_rect area;
    struct kt_palette_style style;
    struct kt_binding keys[KT_PALETTE_ACTIONS];
    struct kt_keymap_state chord;
};
void kt_palette_init(struct kt_palette *palette, const char *title);
/* What it lists, as for kt_help_set; also empties the query. */
bool kt_palette_set(struct kt_palette *palette, const struct kt_help_source *sources, size_t count);
enum kt_palette_result kt_palette_update(struct kt_palette *palette, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_palette_view(const struct kt_palette *palette, struct kt_canvas *canvas, struct kt_rect area);
void kt_palette_place(struct kt_palette *palette, struct kt_rect area);
int kt_palette_height(const struct kt_palette *palette, int width);
const struct kt_binding *kt_palette_chosen(const struct kt_palette *palette);
uint32_t kt_palette_scope(const struct kt_palette *palette);
struct kt_keymap kt_palette_keymap(struct kt_palette *palette);

/* ---- modal stack -------------------------------------------------------- */

/* Dialogs over the application's view. The view draws the base and then the
 * stack: the base is restyled with `backdrop` (KT_SHADE by default: it keeps
 * its colours and recedes, dim where the colours are the terminal's own), and
 * each modal is drawn centred over it on the raised surface, the top one last. Input (keys, mouse,
 * pastes) goes to the top modal only; Esc that it leaves unhandled closes
 * it. Other messages are offered to the top modal and, when it ignores them,
 * reported as ignored so the application's own handling runs. A modal's
 * outcome comes back as _RESULT with the modal's id and its component's
 * result; the application decides what follows, usually kt_modals_pop.
 *
 * A modal is a component seen through three functions; kt_<name>_modal
 * makes one for the confirm, the form, the palette and the help screen. */
#define KT_MODALS_MAX 4
typedef int (*kt_modal_update_fn)(void *component, const struct kt_msg *msg, struct kt_cmds *cmds);
typedef void (*kt_modal_view_fn)(const void *component, struct kt_canvas *canvas, struct kt_rect area);
typedef void (*kt_modal_place_fn)(void *component, struct kt_rect area);
typedef int (*kt_modal_height_fn)(const void *component, int width);
struct kt_modal {
    uint32_t id;                  /* the application's name for it             */
    void *component;
    kt_modal_update_fn update;    /* returns the component's result            */
    kt_modal_view_fn view;
    kt_modal_place_fn place;      /* may be NULL                               */
    kt_modal_height_fn measure;   /* rows at a width; NULL: `height`           */
    int width, height;            /* preferred size; cut to the area           */
};
enum kt_modals_result {
    KT_MODALS_IGNORED,    /* no modal, or a message the top one left alone     */
    KT_MODALS_HANDLED,    /* taken by the top modal                            */
    KT_MODALS_CLOSED,     /* Esc closed the top modal: `id` was its id         */
    KT_MODALS_RESULT      /* the top modal had an outcome: `id`, `result`      */
};
struct kt_modals {
    struct kt_modal stack[KT_MODALS_MAX];
    size_t count;
    struct kt_rect area;
    struct kt_style backdrop;
    uint32_t id;
    int result;
};
void kt_modals_init(struct kt_modals *modals);
/* False when the stack is full. The modal is placed at once. */
bool kt_modals_push(struct kt_modals *modals, const struct kt_modal *modal);
void kt_modals_pop(struct kt_modals *modals);
const struct kt_modal *kt_modals_top(const struct kt_modals *modals);
enum kt_modals_result kt_modals_update(struct kt_modals *modals, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_modals_view(const struct kt_modals *modals, struct kt_canvas *canvas, struct kt_rect area);
/* The area modals are centred in; every modal is placed again. */
void kt_modals_place(struct kt_modals *modals, struct kt_rect area);
/* Where modal `index` sits in an area. */
struct kt_rect kt_modals_rect(const struct kt_modals *modals, size_t index, struct kt_rect area);
struct kt_modal kt_confirm_modal(struct kt_confirm *confirm, uint32_t id, int width);
struct kt_modal kt_form_modal(struct kt_form *form, uint32_t id, int width);
struct kt_modal kt_palette_modal(struct kt_palette *palette, uint32_t id, int width);
/* The full help in a panel titled "Keyboard"; its toggle and Esc report
 * KT_HELP_CLOSED as the result. Width 0 fits two columns. */
struct kt_modal kt_help_modal(struct kt_help *help, uint32_t id, int width);

/* ---- tree view ---------------------------------------------------------- */

/* Interactive hierarchical tree component wrapping kt_tree with tree guides,
 * chevrons, fuzzy filtering (keeping ancestor chains visible), scrollbar,
 * status line, and keyboard/mouse navigation. Caller owns node storage. */
enum kt_treeview_action {
    KT_TREEVIEW_UP, KT_TREEVIEW_DOWN, KT_TREEVIEW_PAGE_UP, KT_TREEVIEW_PAGE_DOWN,
    KT_TREEVIEW_TOP, KT_TREEVIEW_BOTTOM, KT_TREEVIEW_EXPAND, KT_TREEVIEW_COLLAPSE,
    KT_TREEVIEW_TOGGLE, KT_TREEVIEW_CHOOSE, KT_TREEVIEW_FILTER,
    KT_TREEVIEW_FILTER_ACCEPT, KT_TREEVIEW_FILTER_CLEAR, KT_TREEVIEW_ACTIONS
};
enum kt_treeview_result {
    KT_TREEVIEW_IGNORED, KT_TREEVIEW_HANDLED, KT_TREEVIEW_MOVED,
    KT_TREEVIEW_TOGGLED, KT_TREEVIEW_CHOSEN
};
enum kt_treeview_scope {
    KT_TREEVIEW_SCOPE_BROWSE = 1, KT_TREEVIEW_SCOPE_FILTERABLE = 2,
    KT_TREEVIEW_SCOPE_FILTERING = 4, KT_TREEVIEW_SCOPE_FILTERED = 8
};
struct kt_treeview_style {
    struct kt_style text, selected, selection, bar, bar_unfocused,
        guide, chevron, match, status, empty, scrollbar, thumb;
};
struct kt_treeview {
    struct kt_tree tree;
    size_t top;
    bool focused, scrollbar, status_line, guides;
    const char *empty;
    bool *filter_visible;
    size_t filter_capacity;
    bool filtering;
    struct kt_textinput filter;
    struct kt_rect area;
    struct kt_treeview_style style;
    struct kt_binding keys[KT_TREEVIEW_ACTIONS];
    struct kt_keymap_state chord;
};
bool kt_treeview_init(struct kt_treeview *view, struct kt_tree_node *nodes, size_t count);
void kt_treeview_filter_storage(struct kt_treeview *view, bool *visible, size_t capacity);
void kt_treeview_set_filter(struct kt_treeview *view, const char *pattern);
enum kt_treeview_result kt_treeview_update(struct kt_treeview *view, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_treeview_view(const struct kt_treeview *view, struct kt_canvas *canvas, struct kt_rect area);
void kt_treeview_place(struct kt_treeview *view, struct kt_rect area);
size_t kt_treeview_selected(const struct kt_treeview *view);
const struct kt_tree_node *kt_treeview_node(const struct kt_treeview *view, size_t index);
uint32_t kt_treeview_scope(const struct kt_treeview *view);
struct kt_keymap kt_treeview_keymap(struct kt_treeview *view);

/* ---- diff viewer -------------------------------------------------------- */

/* Unified and side-by-side diff viewer over caller-owned patch text slices.
 * Supports optional syntax highlighting via kt_code_line, line numbers,
 * horizontal scrolling, hunk jumping, and vertical scrolling. */
enum kt_diff_kind { KT_DIFF_CONTEXT, KT_DIFF_ADD, KT_DIFF_DEL, KT_DIFF_HUNK, KT_DIFF_HEADER };
struct kt_diff_line {
    enum kt_diff_kind kind;
    const char *text;
    size_t length;
    int old_line, new_line;
};
size_t kt_diff_parse(const char *patch, size_t length, struct kt_diff_line *lines, size_t capacity);
enum kt_diff_mode { KT_DIFF_UNIFIED, KT_DIFF_SPLIT };
enum kt_diff_action {
    KT_DIFF_UP, KT_DIFF_DOWN, KT_DIFF_PAGE_UP, KT_DIFF_PAGE_DOWN,
    KT_DIFF_TOP, KT_DIFF_BOTTOM, KT_DIFF_LEFT, KT_DIFF_RIGHT,
    KT_DIFF_NEXT_HUNK, KT_DIFF_PREV_HUNK, KT_DIFF_TOGGLE_MODE, KT_DIFF_ACTIONS
};
enum kt_diff_result { KT_DIFF_IGNORED, KT_DIFF_HANDLED, KT_DIFF_MOVED };
enum kt_diff_scope { KT_DIFF_SCOPE_ALL = 1 };
struct kt_diff_style {
    struct kt_style text, add_fg, add_bg, del_fg, del_bg, hunk, header,
        lineno, separator, scrollbar, thumb;
};
struct kt_diff {
    const struct kt_diff_line *lines;
    size_t count, top;
    int left;
    enum kt_diff_mode mode;
    const char *language;
    bool line_numbers, scrollbar;
    struct kt_rect area;
    struct kt_diff_style style;
    struct kt_binding keys[KT_DIFF_ACTIONS];
    struct kt_keymap_state chord;
};
void kt_diff_init(struct kt_diff *diff);
void kt_diff_set(struct kt_diff *diff, const struct kt_diff_line *lines, size_t count);
enum kt_diff_result kt_diff_update(struct kt_diff *diff, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_diff_view(const struct kt_diff *diff, struct kt_canvas *canvas, struct kt_rect area);
void kt_diff_place(struct kt_diff *diff, struct kt_rect area);
size_t kt_diff_rows(const struct kt_diff *diff);
bool kt_diff_next_hunk(struct kt_diff *diff, int direction);
uint32_t kt_diff_scope(const struct kt_diff *diff);
struct kt_keymap kt_diff_keymap(struct kt_diff *diff);

/* ---- hex viewer --------------------------------------------------------- */

/* Binary hex + ASCII viewer with cursor navigation, hex/ASCII search,
 * jump-to-offset prompt, mouse selection, and an inline integer inspector. */
enum kt_hexview_action {
    KT_HEXVIEW_UP, KT_HEXVIEW_DOWN, KT_HEXVIEW_LEFT, KT_HEXVIEW_RIGHT,
    KT_HEXVIEW_PAGE_UP, KT_HEXVIEW_PAGE_DOWN, KT_HEXVIEW_TOP, KT_HEXVIEW_BOTTOM,
    KT_HEXVIEW_SEARCH, KT_HEXVIEW_SEARCH_ACCEPT, KT_HEXVIEW_SEARCH_CLEAR,
    KT_HEXVIEW_NEXT_MATCH, KT_HEXVIEW_PREV_MATCH, KT_HEXVIEW_GOTO,
    KT_HEXVIEW_GOTO_ACCEPT, KT_HEXVIEW_GOTO_CANCEL, KT_HEXVIEW_TOGGLE_ENDIAN,
    KT_HEXVIEW_ACTIONS
};
enum kt_hexview_result { KT_HEXVIEW_IGNORED, KT_HEXVIEW_HANDLED, KT_HEXVIEW_MOVED };
enum kt_hexview_scope {
    KT_HEXVIEW_SCOPE_BROWSE = 1, KT_HEXVIEW_SCOPE_SEARCHING = 2,
    KT_HEXVIEW_SCOPE_SEARCHED = 4, KT_HEXVIEW_SCOPE_GOTO = 8
};
struct kt_hexview_style {
    struct kt_style offset, hex, hex_zero, ascii, ascii_nonprint,
        cursor, cursor_other, match, inspector, header, scrollbar, thumb;
};
struct kt_hexview {
    const uint8_t *data;
    size_t length, cursor, top_row, base_address;
    int bytes_per_row;
    bool big_endian, inspector, header, scrollbar, searching, jumping;
    struct kt_textinput prompt;
    size_t match_offset, match_length;
    struct kt_rect area;
    struct kt_hexview_style style;
    struct kt_binding keys[KT_HEXVIEW_ACTIONS];
    struct kt_keymap_state chord;
};
void kt_hexview_init(struct kt_hexview *view);
void kt_hexview_set(struct kt_hexview *view, const uint8_t *data, size_t length);
enum kt_hexview_result kt_hexview_update(struct kt_hexview *view, const struct kt_msg *msg, struct kt_cmds *cmds);
void kt_hexview_view(const struct kt_hexview *view, struct kt_canvas *canvas, struct kt_rect area);
void kt_hexview_place(struct kt_hexview *view, struct kt_rect area);
bool kt_hexview_goto(struct kt_hexview *view, size_t offset);
bool kt_hexview_search(struct kt_hexview *view, const char *query, int direction);
uint32_t kt_hexview_scope(const struct kt_hexview *view);
struct kt_keymap kt_hexview_keymap(struct kt_hexview *view);

/* ---- status bar --------------------------------------------------------- */

/* Single-row status bar with left, center, and right aligned segments. */
enum kt_status_slot { KT_STATUS_LEFT, KT_STATUS_CENTER, KT_STATUS_RIGHT };
struct kt_status_segment {
    const char *text;
    struct kt_style style;
    enum kt_status_slot slot;
    int pad;
};
void kt_statusbar_view(struct kt_canvas *canvas, struct kt_rect area,
                       const struct kt_status_segment *segments, size_t count,
                       struct kt_style background, const char *separator);

/* ---- key-value view ----------------------------------------------------- */

/* Scrollable key-value inspector with section headers and wrapped values.
 * Returns total virtual rows; safe to call with canvas == NULL to measure. */
struct kt_kv_item {
    const char *key, *value;
    struct kt_style value_style;
    bool header;
};
struct kt_kv_style {
    struct kt_style key, value, header, header_rule, separator;
};
struct kt_kv_style kt_kv_default_style(void);
int kt_kv_view(struct kt_canvas *canvas, struct kt_rect area,
               const struct kt_kv_item *items, size_t count,
               int key_width, int scroll, const struct kt_kv_style *style);


#ifdef __cplusplus
}
#endif
#endif
