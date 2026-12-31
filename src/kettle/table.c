#include "component_internal.h"
#include <string.h>

/* Rows of columns over the caller's data. Rows are one line each; the
 * selection, scrolling and marks are the list's. */

#define TABLE_NAV KT_TABLE_SCOPE_BROWSE
#define TABLE_MOVE "Move"

static const struct kt_binding table_keys[KT_TABLE_ACTIONS] = {
    KT_UI_ROW(KT_TABLE_UP, "table.up", "select", TABLE_NAV, TABLE_MOVE, 3, 2, KT_UI_CHORD(KT_KEY_UP, 0), KT_UI_CHORD('k', 0)),
    KT_UI_ROW(KT_TABLE_DOWN, "table.down", "select", TABLE_NAV, TABLE_MOVE, 3, 2, KT_UI_CHORD(KT_KEY_DOWN, 0),
              KT_UI_CHORD('j', 0)),
    KT_UI_ROW(KT_TABLE_PAGE_UP, "table.page_up", "page", TABLE_NAV, TABLE_MOVE, -1, 2, KT_UI_CHORD(KT_KEY_PAGE_UP, 0),
              KT_UI_CHORD('b', KT_MOD_CTRL)),
    KT_UI_ROW(KT_TABLE_PAGE_DOWN, "table.page_down", "page", TABLE_NAV, TABLE_MOVE, -1, 2, KT_UI_CHORD(KT_KEY_PAGE_DOWN, 0),
              KT_UI_CHORD('f', KT_MOD_CTRL)),
    KT_UI_ROW(KT_TABLE_TOP, "table.top", "first", TABLE_NAV, TABLE_MOVE, -1, 2, KT_UI_CHORD(KT_KEY_HOME, 0), KT_UI_CHORD('g', 0)),
    KT_UI_ROW(KT_TABLE_BOTTOM, "table.bottom", "last", TABLE_NAV, TABLE_MOVE, -1, 2, KT_UI_CHORD(KT_KEY_END, 0),
              KT_UI_CHORD('G', 0)),
    KT_UI_ROW(KT_TABLE_CHOOSE, "table.choose", "open", TABLE_NAV, TABLE_MOVE, 2, 1, KT_UI_CHORD(KT_KEY_ENTER, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TABLE_SORT, "table.sort", "sort", KT_TABLE_SCOPE_SORTABLE, TABLE_MOVE, 0, 1, KT_UI_CHORD('s', 0),
              KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TABLE_REVERSE, "table.reverse", "reverse", KT_TABLE_SCOPE_SORTABLE, TABLE_MOVE, -1, 1,
              KT_UI_CHORD('S', 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TABLE_FILTER, "table.filter", "filter", KT_TABLE_SCOPE_FILTERABLE, TABLE_MOVE, 1, 1,
              KT_UI_CHORD('/', 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TABLE_FILTER_ACCEPT, "table.filter_accept", "keep filter", KT_TABLE_SCOPE_FILTERING, TABLE_MOVE, 2, 1,
              KT_UI_CHORD(KT_KEY_ENTER, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TABLE_FILTER_CLEAR, "table.filter_clear", "clear filter",
              KT_TABLE_SCOPE_FILTERING | KT_TABLE_SCOPE_FILTERED, TABLE_MOVE, 2, 1,
              KT_UI_CHORD(KT_KEY_ESCAPE, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TABLE_LEFT, "table.left", "columns left", KT_TABLE_SCOPE_HSCROLL, TABLE_MOVE, -1, 2,
              KT_UI_CHORD(KT_KEY_LEFT, 0), KT_UI_CHORD('h', 0)),
    KT_UI_ROW(KT_TABLE_RIGHT, "table.right", "columns right", KT_TABLE_SCOPE_HSCROLL, TABLE_MOVE, -1, 2,
              KT_UI_CHORD(KT_KEY_RIGHT, 0), KT_UI_CHORD('l', 0)),
    KT_UI_ROW(KT_TABLE_TOGGLE_MARK, "table.mark", "mark", KT_TABLE_SCOPE_MULTI, TABLE_MOVE, 0, 1,
              KT_UI_CHORD(' ', 0), KT_UI_NO_CHORD),
};

static size_t columns_of(const struct kt_table *t) {
    return t->column_count < KT_TABLE_COLUMNS ? t->column_count : KT_TABLE_COLUMNS;
}

static bool table_filter_applied(const struct kt_table *t) {
    return t->matches && t->filter.length > 0;
}

static bool table_shows_filter(const struct kt_table *t) {
    return t->filtering || table_filter_applied(t);
}

size_t kt_table_rows(const struct kt_table *t) {
    return table_filter_applied(t) ? t->match_count : t->count;
}

size_t kt_table_row_item(const struct kt_table *t, size_t row) {
    if (row >= kt_table_rows(t)) return KT_NONE;
    return table_filter_applied(t) ? t->matches[row].index : row;
}

size_t kt_table_index(const struct kt_table *t) {
    return kt_table_row_item(t, t->selected);
}

static struct kt_ui_rows table_rows_of(const struct kt_table *t) {
    return (struct kt_ui_rows){kt_table_rows(t), NULL, NULL};
}

/* The area less the filter bar, the header, the status line and the scroll bar's column. */
static struct kt_rect table_body_of(const struct kt_table *t, struct kt_rect area) {
    struct kt_ui_rows rows = table_rows_of(t);
    if (table_shows_filter(t)) (void)kt_rect_cut(area, KT_SIDE_TOP, 1, &area);
    if (t->header) (void)kt_rect_cut(area, KT_SIDE_TOP, 1, &area);
    if (t->status_line && area.height > 1) (void)kt_rect_cut(area, KT_SIDE_BOTTOM, 1, &area);
    if (t->scrollbar && kt_ui_bottom_top(&rows, area.height) > 0) (void)kt_rect_cut(area, KT_SIDE_RIGHT, 1, &area);
    return area;
}

void kt_table_columns(const struct kt_table *t, struct kt_rect area, struct kt_rect *parts) {
    struct kt_constraint constraints[KT_TABLE_COLUMNS];
    size_t i, n = columns_of(t), first = t->first_column < n ? t->first_column : 0;
    int left_inset = t->marks ? 6 : 2;
    int header_y = area.y + (table_shows_filter(t) ? 1 : 0);
    for (i = 0; i < first; i++) parts[i] = (struct kt_rect){0, 0, 0, 0};
    for (i = first; i < n; i++) constraints[i - first] = t->columns[i].width;
    if (n > first)
        kt_rect_columns(kt_rect_inset(table_body_of(t, area), 0, 1, 0, left_inset), t->gap, constraints,
                        n - first, parts + first);
    for (i = first; i < n; i++) { parts[i].y = header_y; parts[i].height = 1; }
}

static void table_reveal(struct kt_table *t) {
    struct kt_ui_rows rows = table_rows_of(t);
    int height = table_body_of(t, t->area).height;
    size_t last = kt_ui_bottom_top(&rows, height);
    if (t->top > last) t->top = last;
    if (t->selected != KT_NONE) t->top = kt_ui_scroll_to(&rows, t->top, t->selected, height);
}

static enum kt_table_result table_select_row(struct kt_table *t, long row) {
    size_t before = t->selected, total = kt_table_rows(t);
    if (!total) return KT_TABLE_HANDLED;
    if (row < 0) row = 0;
    if ((size_t)row >= total) row = (long)total - 1;
    t->selected = (size_t)row;
    table_reveal(t);
    return t->selected != before ? KT_TABLE_MOVED : KT_TABLE_HANDLED;
}

bool kt_table_select(struct kt_table *t, size_t index) {
    size_t row, rows = kt_table_rows(t);
    for (row = 0; row < rows; row++) {
        if (kt_table_row_item(t, row) != index) continue;
        t->selected = row;
        table_reveal(t);
        return true;
    }
    return false;
}

/* ---- filtering ---------------------------------------------------------- */

static void table_add_match(struct kt_table *t, size_t item, const char *pattern) {
    size_t col, n = columns_of(t);
    int best = -1;
    for (col = 0; col < n; col++) {
        struct kt_table_cell cell = {NULL, KT_DEFAULT, 0};
        int score;
        t->cell(t->context, item, col, &cell);
        if (!cell.text) continue;
        score = kt_fuzzy(pattern, cell.text, NULL, 0);
        if (score > best) best = score;
    }
    if (best < 0) return;
    t->matches[t->match_count].index = item;
    t->matches[t->match_count++].score = best;
}

static void table_refilter(struct kt_table *t, size_t keep) {
    const char *pattern = kt_textinput_value(&t->filter);
    size_t i, rows;
    t->match_count = 0;
    if (table_filter_applied(t) && t->cell)
        for (i = 0; i < t->count && t->match_count < t->match_capacity; i++) table_add_match(t, i, pattern);
    if (t->ranked) kt_fuzzy_rank(t->matches, t->match_count);
    rows = kt_table_rows(t);
    t->selected = KT_NONE;
    if (keep == KT_NONE || !kt_table_select(t, keep)) t->selected = rows ? 0 : KT_NONE;
    table_reveal(t);
}

static enum kt_table_result table_filtered(struct kt_table *t, size_t before) {
    t->top = 0;
    table_refilter(t, before);
    return kt_table_index(t) != before ? KT_TABLE_MOVED : KT_TABLE_HANDLED;
}

void kt_table_filter_storage(struct kt_table *t, struct kt_match *matches, size_t capacity) {
    t->matches = capacity ? matches : NULL;
    t->match_capacity = capacity;
    table_refilter(t, kt_table_index(t));
}

void kt_table_set_filter(struct kt_table *t, const char *text) {
    kt_textinput_set(&t->filter, text);
    t->top = 0;
    table_refilter(t, kt_table_index(t));
}

static enum kt_table_result table_clear_filter(struct kt_table *t) {
    size_t before = kt_table_index(t);
    t->filtering = t->filter.focused = false;
    kt_textinput_set(&t->filter, "");
    return table_filtered(t, before);
}

/* ---- multi-select ------------------------------------------------------- */

void kt_table_mark_storage(struct kt_table *t, bool *marks, size_t capacity) {
    t->marks = capacity ? marks : NULL;
    t->mark_capacity = capacity;
}

bool kt_table_is_marked(const struct kt_table *t, size_t index) {
    return t->marks && index < t->mark_capacity && t->marks[index];
}

void kt_table_set_marked(struct kt_table *t, size_t index, bool marked) {
    if (t->marks && index < t->mark_capacity) t->marks[index] = marked;
}

void kt_table_clear_marks(struct kt_table *t) {
    size_t i;
    if (!t->marks) return;
    for (i = 0; i < t->mark_capacity; i++) t->marks[i] = false;
}

size_t kt_table_marked_count(const struct kt_table *t) {
    size_t i, n = 0, limit = t->count < t->mark_capacity ? t->count : t->mark_capacity;
    if (!t->marks) return 0;
    for (i = 0; i < limit; i++) n += t->marks[i] ? 1U : 0U;
    return n;
}

static enum kt_table_result table_toggle_mark(struct kt_table *t) {
    size_t idx = kt_table_index(t);
    if (!t->marks || idx == KT_NONE || idx >= t->mark_capacity) return KT_TABLE_HANDLED;
    t->marks[idx] = !t->marks[idx];
    return KT_TABLE_MARKED;
}

static long table_page(const struct kt_table *t) {
    int height = table_body_of(t, t->area).height;
    return height > 1 ? height - 1 : 1;
}

static enum kt_table_result sort(struct kt_table *t, size_t column, bool reverse) {
    size_t n = columns_of(t);
    if (!n) return KT_TABLE_HANDLED;
    if (reverse) t->sort_descending = !t->sort_descending;
    else if (column == t->sort_column) t->sort_descending = !t->sort_descending;
    else { t->sort_column = column < n ? column : 0; t->sort_descending = false; }
    return KT_TABLE_SORTED;
}

static enum kt_table_result table_perform(struct kt_table *t, int action) {
    long at = t->selected == KT_NONE ? -1 : (long)t->selected;
    size_t next = t->sort_column == KT_NONE ? 0 : t->sort_column + 1;
    size_t n = columns_of(t);
    switch (action) {
    case KT_TABLE_UP: return table_select_row(t, at - 1);
    case KT_TABLE_DOWN: return table_select_row(t, at + 1);
    case KT_TABLE_PAGE_UP: return table_select_row(t, at - table_page(t));
    case KT_TABLE_PAGE_DOWN: return table_select_row(t, at + table_page(t));
    case KT_TABLE_TOP: return table_select_row(t, 0);
    case KT_TABLE_BOTTOM: return table_select_row(t, (long)kt_table_rows(t) - 1);
    case KT_TABLE_CHOOSE: return t->selected != KT_NONE ? KT_TABLE_CHOSEN : KT_TABLE_HANDLED;
    case KT_TABLE_SORT: return sort(t, next < n ? next : 0, false);
    case KT_TABLE_REVERSE: return sort(t, t->sort_column == KT_NONE ? 0 : t->sort_column, t->sort_column != KT_NONE);
    case KT_TABLE_FILTER: t->filtering = t->filter.focused = true; table_reveal(t); return KT_TABLE_HANDLED;
    case KT_TABLE_FILTER_ACCEPT: t->filtering = t->filter.focused = false; table_reveal(t); return KT_TABLE_HANDLED;
    case KT_TABLE_FILTER_CLEAR: return table_clear_filter(t);
    case KT_TABLE_LEFT:
        if (t->first_column > 0) t->first_column--;
        return KT_TABLE_HANDLED;
    case KT_TABLE_RIGHT:
        if (n > 0 && t->first_column + 1 < n) t->first_column++;
        return KT_TABLE_HANDLED;
    case KT_TABLE_TOGGLE_MARK: return table_toggle_mark(t);
    default: return KT_TABLE_HANDLED;
    }
}

/* A click on a heading sorts by that column. */
static enum kt_table_result heading_click(struct kt_table *t, int x) {
    struct kt_rect parts[KT_TABLE_COLUMNS];
    size_t i, n = columns_of(t);
    if (!t->sortable) return KT_TABLE_HANDLED;
    kt_table_columns(t, t->area, parts);
    for (i = 0; i < n; i++)
        if (parts[i].width > 0 && x >= parts[i].x && x < parts[i].x + parts[i].width) return sort(t, i, false);
    return KT_TABLE_HANDLED;
}

static enum kt_table_result table_mouse(struct kt_table *t, const struct kt_msg *msg) {
    struct kt_rect body = table_body_of(t, t->area);
    struct kt_ui_rows rows = table_rows_of(t);
    int header_y = t->area.y + (table_shows_filter(t) ? 1 : 0);
    size_t row;
    int x, y, wheel = kt_ui_wheel(msg);
    if (wheel && kt_ui_inside(t->area, msg->u.event.x, msg->u.event.y)) {
        t->top = kt_ui_scroll_by(&rows, t->top, wheel * 3L, body.height);
        return KT_TABLE_HANDLED;
    }
    if (t->header && kt_ui_click(msg, (struct kt_rect){t->area.x, header_y, t->area.width, 1}, &x, &y))
        return heading_click(t, msg->u.event.x);
    if (!kt_ui_click(msg, body, &x, &y)) return kt_ui_click(msg, t->area, &x, &y) ? KT_TABLE_HANDLED : KT_TABLE_IGNORED;
    row = kt_ui_row_at(&rows, t->top, y, body.height);
    if (row == KT_NONE) return KT_TABLE_HANDLED;
    if (row == t->selected) return KT_TABLE_CHOSEN;
    t->selected = row;
    return KT_TABLE_MOVED;
}

static bool table_filter_text(const struct kt_msg *msg) {
    return msg->type == KT_MSG_PASTE || (msg->type == KT_MSG_KEY && kt_event_text(&msg->u.event));
}

static enum kt_table_result table_editing_keys(struct kt_table *t, const struct kt_msg *msg) {
    size_t before = kt_table_index(t);
    enum kt_textinput_result r = kt_textinput_update(&t->filter, msg, NULL);
    if (r == KT_TEXTINPUT_CHANGED) return table_filtered(t, before);
    return r == KT_TEXTINPUT_IGNORED ? KT_TABLE_IGNORED : KT_TABLE_HANDLED;
}

enum kt_table_result kt_table_update(struct kt_table *t, const struct kt_msg *msg, struct kt_cmds *cmds) {
    bool consumed;
    int action;
    (void)cmds;
    if (msg->type == KT_MSG_MOUSE) return table_mouse(t, msg);
    if (t->filtering && table_filter_text(msg)) return table_editing_keys(t, msg);
    action = kt_ui_action(t->keys, KT_TABLE_ACTIONS, &t->chord, kt_table_scope(t), msg, &consumed);
    if (action >= 0) return table_perform(t, action);
    if (consumed) return KT_TABLE_HANDLED;
    return t->filtering ? table_editing_keys(t, msg) : KT_TABLE_IGNORED;
}

uint32_t kt_table_scope(const struct kt_table *t) {
    uint32_t scope;
    if (t->filtering) return KT_TABLE_SCOPE_FILTERING;
    scope = KT_TABLE_SCOPE_BROWSE;
    if (t->sortable) scope |= KT_TABLE_SCOPE_SORTABLE;
    if (t->matches) scope |= KT_TABLE_SCOPE_FILTERABLE;
    if (table_filter_applied(t)) scope |= KT_TABLE_SCOPE_FILTERED;
    if (t->horizontal_scroll) scope |= KT_TABLE_SCOPE_HSCROLL;
    if (t->marks && t->mark_capacity) scope |= KT_TABLE_SCOPE_MULTI;
    return scope;
}

struct kt_keymap kt_table_keymap(struct kt_table *t) {
    return (struct kt_keymap){t->keys, KT_TABLE_ACTIONS};
}

void kt_table_init(struct kt_table *t, const struct kt_table_column *columns, size_t column_count,
                   kt_table_cell_fn cell, void *context, size_t count) {
    struct kt_table_style *s = &t->style;
    memset(t, 0, sizeof(*t));
    t->columns = columns;
    t->column_count = column_count;
    t->cell = cell;
    t->context = context;
    t->count = count;
    t->selected = count ? 0 : KT_NONE;
    t->sort_column = KT_NONE;
    t->focused = t->header = t->scrollbar = t->ranked = true;
    t->gap = 2;
    t->empty = "Nothing here";
    kt_textinput_init(&t->filter, NULL, 0);
    t->filter.prompt = "/ ";
    t->filter.style.field = KT_STYLE(KT_KEEP, KT_KEEP, 0);
    t->filter.placeholder = "filter";
    s->header = KT_INK(KT_COLOR_MUTED, 0);
    s->sort = KT_INK(KT_COLOR_ACCENT, 0);
    s->cell = KT_INK(KT_COLOR_TEXT, 0);
    s->cell_selected = KT_INK(KT_COLOR_ON_SELECTION, KT_BOLD);
    s->selection = KT_STYLE(KT_COLOR_ON_SELECTION, KT_COLOR_SELECTION, 0);
    s->bar = KT_INK(KT_COLOR_ACCENT, 0);
    s->bar_unfocused = KT_INK(KT_COLOR_FAINT, 0);
    s->match = KT_INK(KT_COLOR_ACCENT, KT_UNDERLINE);
    s->status = KT_INK(KT_COLOR_MUTED, 0);
    s->empty = KT_INK(KT_COLOR_MUTED, 0);
    s->scrollbar = KT_INK(KT_COLOR_FAINT, 0);
    s->thumb = KT_INK(KT_COLOR_MUTED, 0);
    memcpy(t->keys, table_keys, sizeof(table_keys));
}

void kt_table_set_count(struct kt_table *t, size_t count) {
    size_t keep = kt_table_index(t);
    t->count = count;
    if (keep != KT_NONE && keep >= count) keep = count ? count - 1 : KT_NONE;
    if (table_filter_applied(t)) {
        table_refilter(t, keep);
        return;
    }
    if (!count) t->selected = KT_NONE;
    else if (t->selected == KT_NONE) t->selected = 0;
    else if (t->selected >= count) t->selected = count - 1;
    table_reveal(t);
}

void kt_table_place(struct kt_table *t, struct kt_rect area) {
    t->area = area;
    kt_textinput_place(&t->filter, (struct kt_rect){area.x + 1, area.y, area.width - 1, 1});
    table_reveal(t);
}

/* ---- view --------------------------------------------------------------- */

static void table_draw_filter(const struct kt_table *t, struct kt_canvas *canvas, struct kt_rect line) {
    char count[48];
    int used = 0;
    if (table_filter_applied(t)) {
        snprintf(count, sizeof(count), "%zu of %zu", t->match_count, t->count);
        used = kt_text_aligned(canvas, line, count, KT_ALIGN_RIGHT, t->style.status);
    }
    kt_textinput_view(&t->filter, canvas, kt_rect_inset(line, 0, used ? used + 2 : 0, 0, 1));
}

static void table_draw_heading(const struct kt_table *t, struct kt_canvas *canvas, struct kt_rect part, size_t column) {
    const struct kt_table_column *c = &t->columns[column];
    const char *mark = t->sort_descending ? "\xe2\x96\xbc" : "\xe2\x96\xb2";
    int used;
    if (column != t->sort_column) {
        (void)kt_text_aligned(canvas, part, c->title, c->align, t->style.header);
        return;
    }
    /* The indicator follows the title and is never cut off by it. */
    used = kt_text_aligned(canvas, kt_rect_inset(part, 0, 2, 0, 0), c->title, KT_ALIGN_LEFT, t->style.header);
    (void)kt_text_aligned(canvas, (struct kt_rect){part.x + used + 1, part.y, 1, 1}, mark, KT_ALIGN_LEFT, t->style.sort);
}

static void table_draw_row(const struct kt_table *t, struct kt_canvas *canvas, const struct kt_rect *parts, struct kt_rect line,
                           size_t row) {
    bool selected = row == t->selected;
    bool lit = selected && t->focused;
    size_t item = kt_table_row_item(t, row);
    struct kt_style base = lit ? t->style.cell_selected : t->style.cell;
    struct kt_style match_style = lit ? kt_ui_lit(t->style.match, t->style.selection) : t->style.match;
    const char *pattern = table_filter_applied(t) ? kt_textinput_value(&t->filter) : NULL;
    size_t column, n = columns_of(t), first = t->first_column < n ? t->first_column : 0;
    if (selected) {
        base.attrs |= KT_BOLD;
        kt_ui_selection(canvas, line, t->focused, t->style.selection, t->style.bar, t->style.bar_unfocused);
    }
    if (t->marks) {
        bool marked = kt_table_is_marked(t, item);
        struct kt_style box = lit ? kt_ui_lit(t->style.cell, t->style.selection) : (marked ? t->style.bar : t->style.header);
        (void)kt_text_aligned(canvas, (struct kt_rect){line.x + 2, line.y, 3, 1}, marked ? "[x]" : "[ ]", KT_ALIGN_LEFT, box);
    }
    for (column = first; column < n; column++) {
        struct kt_table_cell cell = {NULL, KT_DEFAULT, 0};
        struct kt_style style = base;
        struct kt_rect part = parts[column];
        part.y = line.y;
        if (part.width <= 0) continue;
        if (t->draw_cell && t->draw_cell(t->context, canvas, part, item, column, base)) continue;
        if (!t->cell) continue;
        t->cell(t->context, item, column, &cell);
        /* A lit row's cells all take the selection's ink (kt_ui_lit). */
        if (cell.color != KT_DEFAULT && !lit) style.fg = cell.color;
        style.attrs |= cell.attrs;
        if (cell.text) {
            if (pattern && t->columns[column].align == KT_ALIGN_LEFT)
                (void)kt_ui_marked(canvas, part, cell.text, pattern, style, match_style);
            else
                (void)kt_text_aligned(canvas, part, cell.text, t->columns[column].align, style);
        }
    }
}

static void table_draw_status(const struct kt_table *t, struct kt_canvas *canvas, struct kt_rect line, int height) {
    char text[128];
    size_t total = kt_table_rows(t);
    size_t last = t->top + (size_t)height < total ? t->top + (size_t)height : total;
    size_t marked = kt_table_marked_count(t);
    if (!total) return;
    if (marked > 0)
        snprintf(text, sizeof(text), "%zu\xe2\x80\x93%zu of %zu \xe2\x80\xa2 %zu selected",
                 t->top + 1, last, total, marked);
    else
        snprintf(text, sizeof(text), "%zu\xe2\x80\x93%zu of %zu", t->top + 1, last, total);
    (void)kt_text_aligned(canvas, line, text, KT_ALIGN_LEFT, t->style.status);
}

void kt_table_view(const struct kt_table *t, struct kt_canvas *canvas, struct kt_rect area) {
    struct kt_rect parts[KT_TABLE_COLUMNS], body = table_body_of(t, area);
    size_t column, row, total = kt_table_rows(t), n = columns_of(t), first = t->first_column < n ? t->first_column : 0;
    if (area.width < 1 || area.height < 1 || (!t->cell && !t->draw_cell)) return;
    if (table_shows_filter(t)) table_draw_filter(t, canvas, (struct kt_rect){area.x, area.y, area.width, 1});
    kt_table_columns(t, area, parts);
    for (column = first; t->header && column < n; column++)
        if (parts[column].width > 0) table_draw_heading(t, canvas, parts[column], column);
    if (t->status_line && area.height > 1)
        table_draw_status(t, canvas, (struct kt_rect){area.x, area.y + area.height - 1, area.width, 1}, body.height);
    if (!total) {
        const char *empty = table_filter_applied(t) ? "No matches" : t->empty;
        (void)kt_text_aligned(canvas, (struct kt_rect){body.x + 2, body.y, body.width - 2, 1}, empty, KT_ALIGN_LEFT,
                              t->style.empty);
        return;
    }
    for (row = t->top; row < total && (int)(row - t->top) < body.height; row++)
        table_draw_row(t, canvas, parts, (struct kt_rect){body.x, body.y + (int)(row - t->top), body.width, 1}, row);
    if (body.width < area.width) {
        struct kt_ui_rows rows = table_rows_of(t);
        kt_ui_scrollbar(canvas, (struct kt_rect){body.x + body.width, body.y, 1, body.height}, total, t->top,
                        kt_ui_rows_shown(&rows, t->top, body.height), t->style.scrollbar, t->style.thumb);
    }
}
