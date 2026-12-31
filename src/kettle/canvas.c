#include "output_internal.h"
#include <limits.h>
#include <string.h>

bool kt_init(struct kt_canvas *out, struct kt_cell *cells, size_t capacity,
             int width, int height, bool unicode) {
    if (!out || !cells || width < 1 || height < 1 || width > 4096 || height > 4096 ||
        (size_t)width * (size_t)height > capacity) return false;
    out->cells = cells; out->stride = width; out->width = width; out->height = height; out->unicode = unicode;
    out->has_left = out->has_right = false;
    kt_clear(out, KT_BASE);
    return true;
}

static struct kt_cell blank(struct kt_style style) {
    struct kt_cell cell;
    memset(&cell, 0, sizeof(cell));
    cell.glyph = ' '; cell.width = 1;
    cell.foreground = style.fg; cell.background = style.bg; cell.attributes = style.attrs;
    return cell;
}

struct kt_style kt_cell_style(const struct kt_cell *cell) {
    struct kt_style style;
    style.fg = cell->foreground; style.bg = cell->background; style.attrs = cell->attributes;
    return style;
}

/* The style a cell ends up with when `style` is drawn on it: KT_KEEP leaves
 * the colour the cell has. */
static struct kt_style over(const struct kt_cell *cell, struct kt_style style) {
    if (style.fg == KT_KEEP) style.fg = cell->foreground;
    if (style.bg == KT_KEEP) style.bg = cell->background;
    return style;
}

bool kt_canvas_view(struct kt_canvas *out, const struct kt_canvas *parent, struct kt_rect r) {
    if (!out || !parent || r.x < 0 || r.y < 0 || r.width < 1 || r.height < 1 ||
        (int64_t)r.x + r.width > parent->width || (int64_t)r.y + r.height > parent->height) return false;
    *out = *parent;
    out->has_left = parent->has_left || r.x > 0;
    out->has_right = parent->has_right || r.x + r.width < parent->width;
    out->cells = parent->cells + (size_t)r.y * (size_t)parent->stride + (size_t)r.x;
    out->width = r.width; out->height = r.height;
    return true;
}

bool kt_cell_equal(const struct kt_cell *a, const struct kt_cell *b) {
    return a->glyph == b->glyph && a->width == b->width &&
        a->foreground == b->foreground && a->background == b->background &&
        a->attributes == b->attributes && a->combining_count == b->combining_count &&
        (a->combining_count == 0 ||
         !memcmp(a->combining, b->combining, a->combining_count * sizeof(a->combining[0])));
}

/* There is no cell to keep a colour from: KT_KEEP clears to the default. */
void kt_clear(struct kt_canvas *c, struct kt_style style) {
    int x, y;
    struct kt_cell cell, *row0;
    size_t row_bytes;
    if (c->width < 1 || c->height < 1) return;
    if (style.fg == KT_KEEP) style.fg = KT_DEFAULT;
    if (style.bg == KT_KEEP) style.bg = KT_DEFAULT;
    cell = blank(style);
    for (y = 0; y < c->height; y++) {
        struct kt_cell *row = c->cells + (size_t)y * (size_t)c->stride;
        /* Root cells may be uninitialized on the first clear. */
        if (c->has_left && !row[0].width) row[-1] = blank(kt_cell_style(row - 1));
        if (c->has_right && row[c->width - 1].width == 2)
            row[c->width] = blank(kt_cell_style(row + c->width));
    }
    row0 = c->cells;
    for (x = 0; x < c->width; x++) row0[x] = cell;
    row_bytes = (size_t)c->width * sizeof(*c->cells);
    for (y = 1; y < c->height; y++)
        memcpy(c->cells + (size_t)y * (size_t)c->stride, row0, row_bytes);
}

static void erase_partner(struct kt_canvas *c, int x, int y) {
    struct kt_cell *cell = &c->cells[(size_t)y * (size_t)c->stride + (size_t)x];
    if (!cell->width && (x > 0 || c->has_left)) cell[-1] = blank(kt_cell_style(cell - 1));
    if (cell->width == 2 && (x + 1 < c->width || c->has_right)) cell[1] = blank(kt_cell_style(cell + 1));
}

void kt_copy_cells(struct kt_canvas *c, int x, int y, const struct kt_cell *from, int count) {
    struct kt_cell *to = c->cells + (size_t)y * (size_t)c->stride + (size_t)x;
    int i;
    bool left = !to->width && (x || c->has_left);
    bool right = to[count - 1].width == 2 && (x + count < c->width || c->has_right);
    memmove(to, from, (size_t)count * sizeof(*to));
    if (left) to[-1] = blank(kt_cell_style(to - 1));
    if (right) to[count] = blank(kt_cell_style(to + count));
    if (!to->width) *to = blank(kt_cell_style(to));
    if (to[count - 1].width == 2) to[count - 1] = blank(kt_cell_style(to + count - 1));
    if (!c->unicode) for (i = 0; i < count; i++) {
        to[i].glyph = to[i].width ? kt_ascii_fallback(to[i].glyph) : ' ';
        to[i].width = 1; to[i].combining_count = 0;
    }
}

/* The part of `r` that is on the canvas; empty when none is. */
static struct kt_rect visible(const struct kt_canvas *c, struct kt_rect r) {
    int64_t right = (int64_t)r.x + r.width, bottom = (int64_t)r.y + r.height;
    struct kt_rect out = {0, 0, 0, 0};
    if (r.width <= 0 || r.height <= 0 || right <= 0 || bottom <= 0 || r.x >= c->width || r.y >= c->height) return out;
    out.x = r.x < 0 ? 0 : r.x; out.y = r.y < 0 ? 0 : r.y;
    out.width = (int)(right < c->width ? right : c->width) - out.x;
    out.height = (int)(bottom < c->height ? bottom : c->height) - out.y;
    return out;
}

struct kt_rect kt_visible_row(const struct kt_canvas *c, struct kt_rect r) {
    r.height = r.height > 0;
    return visible(c, r);
}

void kt_fill(struct kt_canvas *c, struct kt_rect r, struct kt_style style) {
    int x, y;
    r = visible(c, r);
    if (!r.width || !r.height) return;
    if (style.fg != KT_KEEP && style.bg != KT_KEEP) {
        struct kt_cell fill = blank(style);
        struct kt_cell *row0 = c->cells + (size_t)r.y * (size_t)c->stride + (size_t)r.x;
        size_t row_bytes = (size_t)r.width * sizeof(*c->cells);
        for (y = r.y; y < r.y + r.height; y++) {
            erase_partner(c, r.x, y);
            if (r.width > 1) erase_partner(c, r.x + r.width - 1, y);
        }
        for (x = 0; x < r.width; x++) row0[x] = fill;
        for (y = r.y + 1; y < r.y + r.height; y++)
            memcpy(c->cells + (size_t)y * (size_t)c->stride + (size_t)r.x, row0, row_bytes);
        return;
    }
    for (y = r.y; y < r.y + r.height; y++) {
        struct kt_cell *row = c->cells + (size_t)y * (size_t)c->stride;
        /* A wide cell the edge cuts through loses its other half as well. */
        erase_partner(c, r.x, y);
        if (r.width > 1) erase_partner(c, r.x + r.width - 1, y);
        for (x = r.x; x < r.x + r.width; x++)
            row[x] = blank(over(&row[x], style));
    }
}

void kt_ground(struct kt_canvas *c, struct kt_rect r, kt_color from, kt_color to) {
    int x, y;
    r = visible(c, r);
    for (y = r.y; y < r.y + r.height; y++) for (x = r.x; x < r.x + r.width; x++) {
        struct kt_cell *cell = &c->cells[(size_t)y * (size_t)c->stride + (size_t)x];
        if (cell->background == from) cell->background = to;
    }
}

void kt_restyle(struct kt_canvas *c, struct kt_rect r, struct kt_style style) {
    int x, y;
    r = visible(c, r);
    for (y = r.y; y < r.y + r.height; y++) for (x = r.x; x < r.x + r.width; x++) {
        struct kt_cell *cell = &c->cells[(size_t)y * (size_t)c->stride + (size_t)x];
        struct kt_style next = over(cell, style);
        cell->foreground = next.fg; cell->background = next.bg; cell->attributes |= next.attrs;
    }
}

/* The base cell a joining scalar at column x would attach to, if any. */
static struct kt_cell *join_base(struct kt_canvas *c, struct kt_rect r, int x) {
    struct kt_cell *cell;
    /* An area that begins left of the canvas has no cells there. */
    if (x <= r.x || x <= 0 || x - 1 >= c->width) return NULL;
    cell = &c->cells[(size_t)r.y * (size_t)c->stride + (size_t)x - 1];
    if (cell->width) return cell;
    return x - 2 >= r.x && x >= 2 ? cell - 1 : NULL;
}

/* ATTACH/WIDEN: ASCII mode drops joined scalars; WIDEN takes the next column. */
static int join_scalar(struct kt_canvas *c, struct kt_rect r, int x, struct kt_cell *base, uint32_t cp, bool widen) {
    struct kt_cell *next;
    if (!c->unicode) return 0;
    if (widen && (x >= c->width || x >= (int64_t)r.x + r.width)) return -1;
    kt_store_join(base, cp);
    if (!widen) return 0;
    erase_partner(c, x, r.y);
    next = &c->cells[(size_t)r.y * (size_t)c->stride + (size_t)x];
    *next = *base; next->width = 0; next->glyph = ' '; next->combining_count = 0;
    base->width = 2;
    return 1;
}

int kt_put_scalar(struct kt_canvas *c, struct kt_rect r, int x, uint32_t cp, struct kt_style style) {
    struct kt_cell *cell, *base;
    enum kt_join join;
    int width;
    if (r.y < 0 || r.y >= c->height || x < r.x || x < 0) return -1;
    if (cp == 0xadU) cp = '-'; /* tmux and wcwidth show a soft hyphen in one column */
    base = join_base(c, r, x);
    join = kt_cell_join(base, cp);
    if (join == KT_JOIN_DROP) return 0;
    if (join != KT_JOIN_NONE) return join_scalar(c, r, x, base, cp, join == KT_JOIN_WIDEN);
    width = kt_codepoint_width(cp);
    if (width < 0) { cp = '?'; width = 1; }
    if ((int64_t)x + width > (int64_t)r.x + r.width || x > c->width - width) return -1;
    erase_partner(c, x, r.y);
    if (width == 2) erase_partner(c, x + 1, r.y);
    cell = &c->cells[(size_t)r.y * (size_t)c->stride + (size_t)x];
    if (width == 2) cell[1] = blank(over(&cell[1], style));
    *cell = blank(over(cell, style)); cell->glyph = cp; cell->width = (unsigned char)width;
    if (!c->unicode && cp > 126) {
        /* The approximation keeps a wide scalar's columns so alignment holds. */
        cell->glyph = kt_ascii_fallback(cp); cell->width = 1;
    } else if (width == 2) cell[1].width = 0;
    return width;
}

void kt_put(struct kt_canvas *c, int x, int y, uint32_t glyph, struct kt_style style) {
    struct kt_rect row = {0, y, c->width, 1};
    if (x < 0 || y < 0 || x > c->width || y >= c->height) return;
    /* A wide scalar at the last column is replaced by a space. */
    if (kt_put_scalar(c, row, x, glyph, style) < 0 && x < c->width) (void)kt_put_scalar(c, row, x, ' ', style);
}

void kt_text(struct kt_canvas *c, struct kt_rect r, const char *text, struct kt_style style) {
    int64_t x = r.x;
    struct kt_rect area;
    size_t remaining;
    if (!text) return;
    area = kt_visible_row(c, r);
    if (!area.width) return;
    remaining = strlen(text);
    while (remaining && x <= (int64_t)area.x + area.width) {
        uint32_t cp;
        size_t used = kt_next_scalar(text, remaining, &cp);
        int advance;
        text += used; remaining -= used;
        if (x < 0) { int width = kt_codepoint_width(cp); x += width < 0 ? 1 : width; continue; }
        advance = kt_put_scalar(c, area, (int)x, cp, style);
        if (advance < 0) break;
        x += advance;
    }
}

void kt_panel_styled(struct kt_canvas *c, struct kt_rect r, const char *title,
                     struct kt_style border, struct kt_style title_style) {
    if (r.width < 2 || r.height < 2) return;
    kt_box(c, r, &kt_border_rounded, border);
    if (title && title[0] && r.x <= INT_MAX - 2 && r.width > 5) {
        char padded[512];
        int used = snprintf(padded, sizeof(padded), " %s ", title);
        if (used > 0) kt_text(c, (struct kt_rect){r.x + 2, r.y, r.width - 4, 1}, padded, title_style);
    }
}

void kt_panel(struct kt_canvas *c, struct kt_rect r, const char *title) {
    kt_panel_styled(c, r, title, KT_BORDER, KT_STRONG);
}

void kt_bar(struct kt_canvas *c, struct kt_rect r, uint64_t value, uint64_t maximum,
            struct kt_style style) {
    int64_t right = (int64_t)r.x + r.width;
    int x, x0, x1;
    if (r.width <= 0 || r.height <= 0 || r.y < 0 || r.y >= c->height || right <= 0 || r.x >= c->width) return;
    if (maximum == 0) { kt_text(c, r, "unavailable", KT_WARNING); return; }
    if (value > maximum) value = maximum;
    x0 = r.x < 0 ? 0 : r.x;
    x1 = right < c->width ? (int)right : c->width;
    for (x = x0; x < x1; x++) {
        int64_t offset = (int64_t)x - r.x;
        double fill = (double)value / (double)maximum * r.width - (double)offset;
        unsigned part = fill >= 1 ? 8U : fill <= 0 ? 0U : (unsigned)(fill * 8);
        kt_put(c, x, r.y, c->unicode ? (part == 0 ? 0x2591U : 0x2590U - part) : (part ? '#' : '.'), style);
    }
}
