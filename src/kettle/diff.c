#include "component_internal.h"
#include "markdown.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Unified and side-by-side diff viewer over caller-owned patch slices. */

#define DIFF_GROUP "Diff"

static const struct kt_binding diff_keys[KT_DIFF_ACTIONS] = {
    KT_UI_ROW(KT_DIFF_UP, "diff.up", "up", KT_DIFF_SCOPE_ALL, DIFF_GROUP, 3, 2,
              KT_UI_CHORD(KT_KEY_UP, 0), KT_UI_CHORD('k', 0)),
    KT_UI_ROW(KT_DIFF_DOWN, "diff.down", "down", KT_DIFF_SCOPE_ALL, DIFF_GROUP, 3, 2,
              KT_UI_CHORD(KT_KEY_DOWN, 0), KT_UI_CHORD('j', 0)),
    KT_UI_ROW(KT_DIFF_PAGE_UP, "diff.page_up", "page up", KT_DIFF_SCOPE_ALL, DIFF_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_PAGE_UP, 0), KT_UI_CHORD('b', 0)),
    KT_UI_ROW(KT_DIFF_PAGE_DOWN, "diff.page_down", "page down", KT_DIFF_SCOPE_ALL, DIFF_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_PAGE_DOWN, 0), KT_UI_CHORD(' ', 0)),
    KT_UI_ROW(KT_DIFF_TOP, "diff.top", "top", KT_DIFF_SCOPE_ALL, DIFF_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_HOME, 0), KT_UI_CHORD('g', 0)),
    KT_UI_ROW(KT_DIFF_BOTTOM, "diff.bottom", "bottom", KT_DIFF_SCOPE_ALL, DIFF_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_END, 0), KT_UI_CHORD('G', 0)),
    KT_UI_ROW(KT_DIFF_LEFT, "diff.left", "left", KT_DIFF_SCOPE_ALL, DIFF_GROUP, 0, 2,
              KT_UI_CHORD(KT_KEY_LEFT, 0), KT_UI_CHORD('h', 0)),
    KT_UI_ROW(KT_DIFF_RIGHT, "diff.right", "right", KT_DIFF_SCOPE_ALL, DIFF_GROUP, 0, 2,
              KT_UI_CHORD(KT_KEY_RIGHT, 0), KT_UI_CHORD('l', 0)),
    KT_UI_ROW(KT_DIFF_NEXT_HUNK, "diff.next_hunk", "next hunk", KT_DIFF_SCOPE_ALL, DIFF_GROUP, 2, 2,
              KT_UI_CHORD(']', 0), KT_UI_CHORD('n', 0)),
    KT_UI_ROW(KT_DIFF_PREV_HUNK, "diff.prev_hunk", "prev hunk", KT_DIFF_SCOPE_ALL, DIFF_GROUP, 2, 2,
              KT_UI_CHORD('[', 0), KT_UI_CHORD('p', 0)),
    KT_UI_ROW(KT_DIFF_TOGGLE_MODE, "diff.toggle_mode", "split/unified", KT_DIFF_SCOPE_ALL, DIFF_GROUP, 2, 1,
              KT_UI_CHORD('v', 0), KT_UI_NO_CHORD),
};

static bool diff_parse_hunk(const char *s, size_t len, int *old_start, int *old_count,
                            int *new_start, int *new_count) {
    size_t i = 0;
    char *end = NULL;
    long v;
    if (len < 4 || s[0] != '@' || s[1] != '@') return false;
    while (i < len && s[i] != '-') i++;
    if (i >= len) return false;
    i++;
    v = strtol(s + i, &end, 10);
    if (!end || end == s + i) return false;
    *old_start = (int)v;
    i = (size_t)(end - s);
    if (i < len && s[i] == ',') {
        i++;
        v = strtol(s + i, &end, 10);
        if (!end || end == s + i) return false;
        *old_count = (int)v;
        i = (size_t)(end - s);
    } else {
        *old_count = 1;
    }
    while (i < len && s[i] != '+') i++;
    if (i >= len) return false;
    i++;
    v = strtol(s + i, &end, 10);
    if (!end || end == s + i) return false;
    *new_start = (int)v;
    i = (size_t)(end - s);
    if (i < len && s[i] == ',') {
        i++;
        v = strtol(s + i, &end, 10);
        if (!end || end == s + i) return false;
        *new_count = (int)v;
    } else {
        *new_count = 1;
    }
    return true;
}

static bool diff_starts_with(const char *s, size_t len, const char *prefix) {
    size_t plen = strlen(prefix);
    return len >= plen && memcmp(s, prefix, plen) == 0;
}

size_t kt_diff_parse(const char *patch, size_t length, struct kt_diff_line *lines, size_t capacity) {
    size_t pos = 0, count = 0;
    int old_cur = 0, new_cur = 0, old_rem = 0, new_rem = 0;
    bool in_hunk = false;
    if (!patch || length == 0) return 0;
    while (pos < length) {
        size_t start = pos, line_len;
        struct kt_diff_line dl;
        while (pos < length && patch[pos] != '\n') pos++;
        line_len = pos - start;
        if (pos < length && patch[pos] == '\n') pos++;
        if (line_len > 0 && patch[start + line_len - 1] == '\r') line_len--;

        memset(&dl, 0, sizeof(dl));
        dl.text = patch + start;
        dl.length = line_len;
        dl.old_line = -1;
        dl.new_line = -1;

        if (diff_starts_with(dl.text, line_len, "@@")) {
            int os = 0, oc = 0, ns = 0, nc = 0;
            dl.kind = KT_DIFF_HUNK;
            if (diff_parse_hunk(dl.text, line_len, &os, &oc, &ns, &nc)) {
                old_cur = os;
                new_cur = ns;
                old_rem = oc;
                new_rem = nc;
                dl.old_line = os;
                dl.new_line = ns;
                in_hunk = true;
            }
        } else if (diff_starts_with(dl.text, line_len, "diff --git ") ||
                   diff_starts_with(dl.text, line_len, "index ") ||
                   diff_starts_with(dl.text, line_len, "new file ") ||
                   diff_starts_with(dl.text, line_len, "deleted file ") ||
                   diff_starts_with(dl.text, line_len, "old mode ") ||
                   diff_starts_with(dl.text, line_len, "new mode ") ||
                   diff_starts_with(dl.text, line_len, "similarity ") ||
                   diff_starts_with(dl.text, line_len, "rename ") ||
                   diff_starts_with(dl.text, line_len, "Binary files ") ||
                   (line_len > 0 && dl.text[0] == '\\')) {
            dl.kind = KT_DIFF_HEADER;
            if (diff_starts_with(dl.text, line_len, "diff --git ")) {
                in_hunk = false;
                old_rem = 0;
                new_rem = 0;
            }
        } else if ((!in_hunk || (old_rem == 0 && new_rem == 0)) &&
                   (diff_starts_with(dl.text, line_len, "--- ") ||
                    diff_starts_with(dl.text, line_len, "+++ "))) {
            dl.kind = KT_DIFF_HEADER;
        } else if (in_hunk && line_len > 0 && dl.text[0] == '+') {
            dl.kind = KT_DIFF_ADD;
            dl.new_line = new_cur++;
            if (new_rem > 0) new_rem--;
            dl.text++;
            dl.length--;
        } else if (in_hunk && line_len > 0 && dl.text[0] == '-') {
            dl.kind = KT_DIFF_DEL;
            dl.old_line = old_cur++;
            if (old_rem > 0) old_rem--;
            dl.text++;
            dl.length--;
        } else if (in_hunk && line_len > 0 && dl.text[0] == ' ') {
            dl.kind = KT_DIFF_CONTEXT;
            dl.old_line = old_cur++;
            dl.new_line = new_cur++;
            if (old_rem > 0) old_rem--;
            if (new_rem > 0) new_rem--;
            dl.text++;
            dl.length--;
        } else if (in_hunk) {
            dl.kind = KT_DIFF_CONTEXT;
            dl.old_line = old_cur++;
            dl.new_line = new_cur++;
            if (old_rem > 0) old_rem--;
            if (new_rem > 0) new_rem--;
        } else {
            dl.kind = KT_DIFF_HEADER;
        }

        if (lines && count < capacity) lines[count] = dl;
        count++;
    }
    return count;
}

struct diff_row {
    size_t left;   /* KT_NONE if blank */
    size_t right;  /* KT_NONE if blank */
};

typedef bool (*diff_row_fn)(void *ctx, size_t row_idx, struct diff_row row);

static size_t diff_walk(const struct kt_diff *d, diff_row_fn fn, void *ctx) {
    size_t i = 0, row_idx = 0;
    if (!d || !d->lines || d->count == 0) return 0;
    if (d->mode == KT_DIFF_UNIFIED) {
        for (i = 0; i < d->count; i++) {
            struct diff_row r = {i, KT_NONE};
            if (fn && !fn(ctx, row_idx, r)) return row_idx + 1;
            row_idx++;
        }
        return row_idx;
    }
    while (i < d->count) {
        enum kt_diff_kind k = d->lines[i].kind;
        if (k == KT_DIFF_DEL || k == KT_DIFF_ADD) {
            size_t del_start = i, del_end = i;
            size_t add_start, add_end, n_del, n_add, pairs, p;
            while (del_end < d->count && d->lines[del_end].kind == KT_DIFF_DEL) del_end++;
            add_start = del_end;
            add_end = add_start;
            while (add_end < d->count && d->lines[add_end].kind == KT_DIFF_ADD) add_end++;
            n_del = del_end - del_start;
            n_add = add_end - add_start;
            pairs = n_del > n_add ? n_del : n_add;
            for (p = 0; p < pairs; p++) {
                struct diff_row r;
                r.left = p < n_del ? del_start + p : KT_NONE;
                r.right = p < n_add ? add_start + p : KT_NONE;
                if (fn && !fn(ctx, row_idx, r)) return row_idx + 1;
                row_idx++;
            }
            i = add_end;
        } else {
            struct diff_row r = {i, i};
            if (fn && !fn(ctx, row_idx, r)) return row_idx + 1;
            row_idx++;
            i++;
        }
    }
    return row_idx;
}

size_t kt_diff_rows(const struct kt_diff *d) {
    return diff_walk(d, NULL, NULL);
}

struct diff_hunk_ctx {
    const struct kt_diff *d;
    size_t from;
    int direction;
    size_t found;
    bool ok;
};

static bool diff_find_hunk_cb(void *context, size_t row_idx, struct diff_row row) {
    struct diff_hunk_ctx *c = context;
    size_t line_idx = row.left != KT_NONE ? row.left : row.right;
    if (line_idx == KT_NONE || c->d->lines[line_idx].kind != KT_DIFF_HUNK) return true;
    if (c->direction >= 0) {
        if (row_idx > c->from) {
            c->found = row_idx;
            c->ok = true;
            return false;
        }
    } else {
        if (row_idx < c->from) {
            c->found = row_idx;
            c->ok = true;
        }
    }
    return true;
}

bool kt_diff_next_hunk(struct kt_diff *d, int direction) {
    struct diff_hunk_ctx ctx;
    if (!d || !d->lines || d->count == 0) return false;
    ctx.d = d;
    ctx.from = d->top;
    ctx.direction = direction;
    ctx.found = 0;
    ctx.ok = false;
    (void)diff_walk(d, diff_find_hunk_cb, &ctx);
    if (!ctx.ok) return false;
    d->top = ctx.found;
    return true;
}

static size_t diff_max_top(const struct kt_diff *d, int height) {
    size_t total = kt_diff_rows(d);
    if (height < 1 || total <= (size_t)height) return 0;
    return total - (size_t)height;
}

void kt_diff_init(struct kt_diff *d) {
    if (!d) return;
    memset(d, 0, sizeof(*d));
    d->mode = KT_DIFF_UNIFIED;
    d->line_numbers = true;
    d->scrollbar = true;
    d->style.text = KT_INK(KT_COLOR_TEXT, 0);
    d->style.add_fg = KT_INK(KT_COLOR_SUCCESS, 0);
    d->style.add_bg = KT_STYLE(KT_COLOR_SUCCESS, KT_BLEND(KT_TOKEN_SURFACE, KT_TOKEN_SUCCESS, 18), 0);
    d->style.del_fg = KT_INK(KT_COLOR_DANGER, 0);
    d->style.del_bg = KT_STYLE(KT_COLOR_DANGER, KT_BLEND(KT_TOKEN_SURFACE, KT_TOKEN_DANGER, 18), 0);
    d->style.hunk = KT_STYLE(KT_COLOR_INFO, KT_COLOR_SUNKEN, KT_BOLD);
    d->style.header = KT_INK(KT_COLOR_ACCENT, KT_BOLD);
    d->style.lineno = KT_INK(KT_COLOR_FAINT, 0);
    d->style.separator = KT_INK(KT_COLOR_BORDER, 0);
    d->style.scrollbar = KT_INK(KT_COLOR_BORDER, 0);
    d->style.thumb = KT_INK(KT_COLOR_MUTED, 0);
    memcpy(d->keys, diff_keys, sizeof(diff_keys));
}

void kt_diff_set(struct kt_diff *d, const struct kt_diff_line *lines, size_t count) {
    if (!d) return;
    d->lines = lines;
    d->count = lines ? count : 0;
    d->top = 0;
    d->left = 0;
}

uint32_t kt_diff_scope(const struct kt_diff *d) {
    (void)d;
    return KT_DIFF_SCOPE_ALL;
}

struct kt_keymap kt_diff_keymap(struct kt_diff *d) {
    struct kt_keymap km;
    km.bindings = d->keys;
    km.count = KT_DIFF_ACTIONS;
    return km;
}

void kt_diff_place(struct kt_diff *d, struct kt_rect area) {
    size_t max_top;
    if (!d) return;
    d->area = area;
    max_top = diff_max_top(d, area.height);
    if (d->top > max_top) d->top = max_top;
}

enum kt_diff_result kt_diff_update(struct kt_diff *d, const struct kt_msg *msg, struct kt_cmds *cmds) {
    bool consumed = false;
    int action, wheel, page;
    size_t max_top, prev_top;
    int prev_left;
    (void)cmds;
    if (!d || !msg) return KT_DIFF_IGNORED;
    page = d->area.height > 1 ? d->area.height : 1;
    max_top = diff_max_top(d, d->area.height);
    prev_top = d->top;
    prev_left = d->left;

    wheel = kt_ui_wheel(msg);
    if (wheel && kt_ui_inside(d->area, msg->u.event.x, msg->u.event.y)) {
        if (wheel < 0) {
            size_t step = (size_t)(-wheel * 3);
            d->top = d->top > step ? d->top - step : 0;
        } else {
            size_t step = (size_t)(wheel * 3);
            d->top = d->top + step > max_top ? max_top : d->top + step;
        }
        return d->top != prev_top ? KT_DIFF_MOVED : KT_DIFF_HANDLED;
    }

    action = kt_ui_action(d->keys, KT_DIFF_ACTIONS, &d->chord, kt_diff_scope(d), msg, &consumed);
    if (action < 0) return consumed ? KT_DIFF_HANDLED : KT_DIFF_IGNORED;

    switch (action) {
    case KT_DIFF_UP:
        if (d->top > 0) d->top--;
        break;
    case KT_DIFF_DOWN:
        if (d->top < max_top) d->top++;
        break;
    case KT_DIFF_PAGE_UP:
        d->top = d->top > (size_t)page ? d->top - (size_t)page : 0;
        break;
    case KT_DIFF_PAGE_DOWN:
        d->top = d->top + (size_t)page > max_top ? max_top : d->top + (size_t)page;
        break;
    case KT_DIFF_TOP:
        d->top = 0;
        break;
    case KT_DIFF_BOTTOM:
        d->top = max_top;
        break;
    case KT_DIFF_LEFT:
        d->left = d->left > 4 ? d->left - 4 : 0;
        break;
    case KT_DIFF_RIGHT:
        d->left += 4;
        break;
    case KT_DIFF_NEXT_HUNK:
        (void)kt_diff_next_hunk(d, 1);
        if (d->top > max_top) d->top = max_top;
        break;
    case KT_DIFF_PREV_HUNK:
        (void)kt_diff_next_hunk(d, -1);
        break;
    case KT_DIFF_TOGGLE_MODE:
        d->mode = d->mode == KT_DIFF_UNIFIED ? KT_DIFF_SPLIT : KT_DIFF_UNIFIED;
        d->top = 0;
        return KT_DIFF_HANDLED;
    default:
        break;
    }
    return (d->top != prev_top || d->left != prev_left) ? KT_DIFF_MOVED : KT_DIFF_HANDLED;
}

static void diff_draw_code(struct kt_canvas *canvas, struct kt_rect rect,
                           const char *text, size_t len, int left,
                           const char *language, struct kt_style style) {
    struct kt_canvas view;
    if (rect.width < 1 || rect.height < 1 || !text || len == 0) return;
    if (language && language[0]) {
        if (!kt_canvas_view(&view, canvas, rect)) return;
        kt_code_line(&view, (struct kt_rect){-left, 0, rect.width + left, 1}, text, len, language);
        return;
    }
    {
        size_t pos = 0;
        int col = 0, x = rect.x;
        while (pos < len && x < rect.x + rect.width) {
            uint32_t cp = 0;
            size_t step = kt_utf8_decode(text + pos, len - pos, &cp);
            if (!step) break;
            pos += step;
            if (cp == '\t') {
                int next = col + 4 - (col % 4);
                while (col < next && x < rect.x + rect.width) {
                    if (col >= left) kt_put(canvas, x++, rect.y, ' ', style);
                    col++;
                }
            } else {
                int w = kt_codepoint_width(cp);
                if (w < 0) { cp = '?'; w = 1; }
                if (w == 0) {
                    if (col > left && x > rect.x) {
                        (void)kt_put_scalar(canvas, rect, x, cp, style);
                    }
                    continue;
                }
                if (col + w > left) {
                    if (col < left) {
                        while (col < left) col++;
                    } else {
                        int adv = kt_put_scalar(canvas, rect, x, cp, style);
                        if (adv < 0) break;
                        x += adv;
                        col += w;
                    }
                } else {
                    col += w;
                }
            }
        }
    }
}

static void diff_draw_slice_bg(struct kt_canvas *canvas, struct kt_rect rect,
                               const struct kt_diff_line *dl, int left,
                               const char *language, bool line_numbers,
                               bool unified_nums, const struct kt_diff_style *st) {
    struct kt_style bg = {KT_KEEP, KT_KEEP, 0};
    struct kt_style fg = st->text;
    char prefix = ' ';
    int x = rect.x;
    if (!dl || rect.width < 1) return;

    switch (dl->kind) {
    case KT_DIFF_ADD:
        bg = st->add_bg;
        fg = st->add_fg;
        prefix = '+';
        break;
    case KT_DIFF_DEL:
        bg = st->del_bg;
        fg = st->del_fg;
        prefix = '-';
        break;
    case KT_DIFF_HUNK:
        bg = st->hunk;
        fg = st->hunk;
        break;
    case KT_DIFF_HEADER:
        fg = st->header;
        break;
    default:
        break;
    }

    if (bg.bg != KT_KEEP) kt_fill(canvas, rect, KT_STYLE(bg.fg, bg.bg, 0));

    if (dl->kind == KT_DIFF_HUNK || dl->kind == KT_DIFF_HEADER) {
        diff_draw_code(canvas, rect, dl->text, dl->length, left, NULL, fg);
        return;
    }

    if (line_numbers) {
        char num[24];
        int nw;
        if (unified_nums) {
            if (dl->old_line > 0 && dl->new_line > 0) {
                snprintf(num, sizeof(num), "%4d %4d ", dl->old_line, dl->new_line);
            } else if (dl->old_line > 0) {
                snprintf(num, sizeof(num), "%4d      ", dl->old_line);
            } else if (dl->new_line > 0) {
                snprintf(num, sizeof(num), "     %4d ", dl->new_line);
            } else {
                snprintf(num, sizeof(num), "          ");
            }
            nw = 10;
        } else {
            int ln = dl->kind == KT_DIFF_ADD ? dl->new_line : dl->old_line;
            if (ln > 0) snprintf(num, sizeof(num), "%4d ", ln);
            else snprintf(num, sizeof(num), "     ");
            nw = 5;
        }
        if (x + nw <= rect.x + rect.width) {
            struct kt_style ns = st->lineno;
            if (bg.bg != KT_KEEP) ns.bg = bg.bg;
            kt_text(canvas, (struct kt_rect){x, rect.y, nw, 1}, num, ns);
            x += nw;
        }
    }

    if (x < rect.x + rect.width) {
        struct kt_style ps = fg;
        if (bg.bg != KT_KEEP) ps.bg = bg.bg;
        kt_put(canvas, x++, rect.y, (uint32_t)(unsigned char)prefix, ps);
    }

    if (x < rect.x + rect.width) {
        struct kt_rect text_rect = {x, rect.y, rect.x + rect.width - x, 1};
        struct kt_style ts = st->text;
        if (bg.bg != KT_KEEP) ts.bg = bg.bg;
        if (dl->kind == KT_DIFF_ADD || dl->kind == KT_DIFF_DEL) ts.fg = fg.fg;
        diff_draw_code(canvas, text_rect, dl->text, dl->length, left, language, ts);
    }
}

struct diff_draw_ctx {
    const struct kt_diff *d;
    struct kt_canvas *canvas;
    struct kt_rect body;
    int row;
};

static bool diff_draw_cb(void *context, size_t row_idx, struct diff_row row) {
    struct diff_draw_ctx *c = context;
    struct kt_rect r;
    if (row_idx < c->d->top) return true;
    if (c->row >= c->body.height) return false;
    r = (struct kt_rect){c->body.x, c->body.y + c->row, c->body.width, 1};

    if (c->d->mode == KT_DIFF_UNIFIED) {
        const struct kt_diff_line *dl = &c->d->lines[row.left];
        diff_draw_slice_bg(c->canvas, r, dl, c->d->left, c->d->language,
                           c->d->line_numbers, true, &c->d->style);
    } else {
        size_t ref = row.left != KT_NONE ? row.left : row.right;
        if (ref != KT_NONE &&
            (c->d->lines[ref].kind == KT_DIFF_HUNK || c->d->lines[ref].kind == KT_DIFF_HEADER)) {
            diff_draw_slice_bg(c->canvas, r, &c->d->lines[ref], c->d->left, NULL,
                               false, false, &c->d->style);
        } else {
            int sep_x = r.x + r.width / 2;
            struct kt_rect left_rect = {r.x, r.y, sep_x - r.x, 1};
            struct kt_rect right_rect = {sep_x + 1, r.y, r.x + r.width - (sep_x + 1), 1};
            if (row.left != KT_NONE) {
                diff_draw_slice_bg(c->canvas, left_rect, &c->d->lines[row.left], c->d->left,
                                   c->d->language, c->d->line_numbers, false, &c->d->style);
            }
            if (sep_x >= r.x && sep_x < r.x + r.width) {
                kt_put(c->canvas, sep_x, r.y, c->canvas->unicode ? 0x2502U : '|', c->d->style.separator);
            }
            if (row.right != KT_NONE) {
                diff_draw_slice_bg(c->canvas, right_rect, &c->d->lines[row.right], c->d->left,
                                   c->d->language, c->d->line_numbers, false, &c->d->style);
            }
        }
    }
    c->row++;
    return true;
}

void kt_diff_view(const struct kt_diff *d, struct kt_canvas *canvas, struct kt_rect area) {
    struct kt_rect body = area, sb = {0, 0, 0, 0};
    struct diff_draw_ctx ctx;
    size_t total;
    if (!d || !canvas || area.width < 1 || area.height < 1) return;
    total = kt_diff_rows(d);
    if (d->scrollbar && body.width > 1 && total > (size_t)body.height) {
        body.width--;
        sb = (struct kt_rect){body.x + body.width, body.y, 1, body.height};
    }
    ctx.d = d;
    ctx.canvas = canvas;
    ctx.body = body;
    ctx.row = 0;
    (void)diff_walk(d, diff_draw_cb, &ctx);
    if (sb.width > 0) {
        kt_ui_scrollbar(canvas, sb, total, d->top, (size_t)body.height,
                        d->style.scrollbar, d->style.thumb);
    }
}
