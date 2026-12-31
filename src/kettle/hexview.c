#include "component_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Binary hex + ASCII viewer with cursor navigation, hex/ASCII search,
 * jump-to-offset prompt, mouse selection, and an inline integer inspector. */

#define HV_GROUP "Hex"
#define HV_MAX_PAT 128

static const struct kt_binding hv_keys[KT_HEXVIEW_ACTIONS] = {
    KT_UI_ROW(KT_HEXVIEW_UP, "hex.up", "up", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, 3, 2,
              KT_UI_CHORD(KT_KEY_UP, 0), KT_UI_CHORD('k', 0)),
    KT_UI_ROW(KT_HEXVIEW_DOWN, "hex.down", "down", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, 3, 2,
              KT_UI_CHORD(KT_KEY_DOWN, 0), KT_UI_CHORD('j', 0)),
    KT_UI_ROW(KT_HEXVIEW_LEFT, "hex.left", "left", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, 3, 2,
              KT_UI_CHORD(KT_KEY_LEFT, 0), KT_UI_CHORD('h', 0)),
    KT_UI_ROW(KT_HEXVIEW_RIGHT, "hex.right", "right", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, 3, 2,
              KT_UI_CHORD(KT_KEY_RIGHT, 0), KT_UI_CHORD('l', 0)),
    KT_UI_ROW(KT_HEXVIEW_PAGE_UP, "hex.page_up", "page up", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_PAGE_UP, 0), KT_UI_CHORD('b', KT_MOD_CTRL)),
    KT_UI_ROW(KT_HEXVIEW_PAGE_DOWN, "hex.page_down", "page down", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_PAGE_DOWN, 0), KT_UI_CHORD('f', KT_MOD_CTRL)),
    KT_UI_ROW(KT_HEXVIEW_TOP, "hex.top", "top", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, -1, 1,
              KT_UI_CHORD(KT_KEY_HOME, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_HEXVIEW_BOTTOM, "hex.bottom", "bottom", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_END, 0), KT_UI_CHORD('G', 0)),
    KT_UI_ROW(KT_HEXVIEW_SEARCH, "hex.search", "search", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, 2, 1,
              KT_UI_CHORD('/', 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_HEXVIEW_SEARCH_ACCEPT, "hex.search_accept", "find", KT_HEXVIEW_SCOPE_SEARCHING, HV_GROUP, 2, 1,
              KT_UI_CHORD(KT_KEY_ENTER, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_HEXVIEW_SEARCH_CLEAR, "hex.search_clear", "clear",
              KT_HEXVIEW_SCOPE_SEARCHING | KT_HEXVIEW_SCOPE_SEARCHED, HV_GROUP, 2, 1,
              KT_UI_CHORD(KT_KEY_ESCAPE, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_HEXVIEW_NEXT_MATCH, "hex.next", "next", KT_HEXVIEW_SCOPE_SEARCHED, HV_GROUP, 1, 1,
              KT_UI_CHORD('n', 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_HEXVIEW_PREV_MATCH, "hex.prev", "prev", KT_HEXVIEW_SCOPE_SEARCHED, HV_GROUP, 1, 1,
              KT_UI_CHORD('N', 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_HEXVIEW_GOTO, "hex.goto", "goto", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, 2, 2,
              KT_UI_CHORD('g', 0), KT_UI_CHORD(':', 0)),
    KT_UI_ROW(KT_HEXVIEW_GOTO_ACCEPT, "hex.goto_accept", "jump", KT_HEXVIEW_SCOPE_GOTO, HV_GROUP, 2, 1,
              KT_UI_CHORD(KT_KEY_ENTER, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_HEXVIEW_GOTO_CANCEL, "hex.goto_cancel", "cancel", KT_HEXVIEW_SCOPE_GOTO, HV_GROUP, 2, 1,
              KT_UI_CHORD(KT_KEY_ESCAPE, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_HEXVIEW_TOGGLE_ENDIAN, "hex.endian", "endian", KT_HEXVIEW_SCOPE_BROWSE, HV_GROUP, 1, 1,
              KT_UI_CHORD('e', 0), KT_UI_NO_CHORD),
};

static int hv_bpr(const struct kt_hexview *v, int width) {
    if (v->bytes_per_row >= 1 && v->bytes_per_row <= 32) return v->bytes_per_row;
    if (width >= 76) return 16;
    return 8;
}

static size_t hv_total_rows(const struct kt_hexview *v, int bpr) {
    if (!v->length || bpr < 1) return 0;
    return (v->length + (size_t)bpr - 1) / (size_t)bpr;
}

static int hv_hex_col(int b) {
    return 10 + b * 3 + (b >= 8 ? b / 8 : 0);
}

static int hv_ascii_start(int bpr) {
    return 10 + bpr * 3 + (bpr > 8 ? (bpr - 1) / 8 : 0) + 1;
}

static void hv_layout(const struct kt_hexview *v, struct kt_rect area,
                      struct kt_rect *header_rect, struct kt_rect *body,
                      struct kt_rect *prompt_rect, struct kt_rect *insp_rect,
                      struct kt_rect *sb_rect, int *out_bpr) {
    struct kt_rect rem = area;
    int bpr;
    size_t total;
    *header_rect = (struct kt_rect){0, 0, 0, 0};
    *prompt_rect = (struct kt_rect){0, 0, 0, 0};
    *insp_rect = (struct kt_rect){0, 0, 0, 0};
    *sb_rect = (struct kt_rect){0, 0, 0, 0};
    if (rem.width < 0) rem.width = 0;
    if (rem.height < 0) rem.height = 0;

    if (v->header && rem.height > 1) {
        *header_rect = (struct kt_rect){rem.x, rem.y, rem.width, 1};
        rem.y++;
        rem.height--;
    }
    if (v->inspector && rem.height > 1) {
        rem.height--;
        *insp_rect = (struct kt_rect){rem.x, rem.y + rem.height, rem.width, 1};
    }
    if ((v->searching || v->jumping) && rem.height > 1) {
        rem.height--;
        *prompt_rect = (struct kt_rect){rem.x, rem.y + rem.height, rem.width, 1};
    }
    bpr = hv_bpr(v, rem.width);
    total = hv_total_rows(v, bpr);
    if (v->scrollbar && rem.width > 1 && total > (size_t)rem.height) {
        rem.width--;
        *sb_rect = (struct kt_rect){rem.x + rem.width, rem.y, 1, rem.height};
    }
    *body = rem;
    *out_bpr = bpr;
}

static void hv_reveal(struct kt_hexview *v) {
    struct kt_rect header_rect, body, prompt_rect, insp_rect, sb_rect;
    int bpr;
    size_t row, total;
    if (!v->length) { v->top_row = 0; return; }
    if (v->cursor >= v->length) v->cursor = v->length - 1;
    hv_layout(v, v->area, &header_rect, &body, &prompt_rect, &insp_rect, &sb_rect, &bpr);
    if (body.height < 1 || bpr < 1) return;
    total = hv_total_rows(v, bpr);
    row = v->cursor / (size_t)bpr;
    if (row < v->top_row) v->top_row = row;
    else if (row >= v->top_row + (size_t)body.height) v->top_row = row - (size_t)body.height + 1;
    if (total > (size_t)body.height && v->top_row > total - (size_t)body.height) {
        v->top_row = total - (size_t)body.height;
    } else if (total <= (size_t)body.height) {
        v->top_row = 0;
    }
}

static int hv_hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static size_t hv_parse_query(const char *query, uint8_t *out, size_t cap) {
    size_t len = 0;
    if (!query || !query[0]) return 0;
    if ((strncmp(query, "hex:", 4) == 0) || (strncmp(query, "HEX:", 4) == 0) ||
        (strncmp(query, "0x", 2) == 0) || (strncmp(query, "0X", 2) == 0)) {
        const char *p = (query[1] == 'x' || query[1] == 'X') ? query + 2 : query + 4;
        while (*p && len < cap) {
            int hi, lo;
            while (*p == ' ' || *p == '\t' || *p == ':' || *p == '-') p++;
            if (!*p) break;
            hi = hv_hex_digit(*p++);
            if (hi < 0) return 0;
            if (!*p) return 0;
            lo = hv_hex_digit(*p++);
            if (lo < 0) return 0;
            out[len++] = (uint8_t)((hi << 4) | lo);
        }
        return len;
    }
    while (query[len] && len < cap) {
        out[len] = (uint8_t)query[len];
        len++;
    }
    return len;
}

bool kt_hexview_search(struct kt_hexview *v, const char *query, int direction) {
    uint8_t pat[HV_MAX_PAT];
    size_t pat_len, i, start;
    if (!v || !v->data || !v->length) return false;
    pat_len = hv_parse_query(query, pat, sizeof(pat));
    if (pat_len == 0 || pat_len > v->length) {
        v->match_length = 0;
        return false;
    }
    if (direction >= 0) {
        start = (v->cursor + 1) % v->length;
        for (i = 0; i < v->length; i++) {
            size_t pos = (start + i) % v->length;
            if (pos + pat_len <= v->length && memcmp(v->data + pos, pat, pat_len) == 0) {
                v->match_offset = pos;
                v->match_length = pat_len;
                v->cursor = pos;
                hv_reveal(v);
                return true;
            }
        }
    } else {
        start = v->cursor > 0 ? v->cursor - 1 : v->length - 1;
        for (i = 0; i < v->length; i++) {
            size_t pos = (start + v->length - i) % v->length;
            if (pos + pat_len <= v->length && memcmp(v->data + pos, pat, pat_len) == 0) {
                v->match_offset = pos;
                v->match_length = pat_len;
                v->cursor = pos;
                hv_reveal(v);
                return true;
            }
        }
    }
    v->match_length = 0;
    return false;
}

bool kt_hexview_goto(struct kt_hexview *v, size_t offset) {
    if (!v || !v->length || offset >= v->length) return false;
    v->cursor = offset;
    hv_reveal(v);
    return true;
}

void kt_hexview_init(struct kt_hexview *v) {
    if (!v) return;
    memset(v, 0, sizeof(*v));
    v->inspector = true;
    v->header = true;
    v->scrollbar = true;
    kt_textinput_init(&v->prompt, NULL, 0);
    v->style.offset = KT_INK(KT_COLOR_MUTED, 0);
    v->style.hex = KT_INK(KT_COLOR_TEXT, 0);
    v->style.hex_zero = KT_INK(KT_COLOR_FAINT, 0);
    v->style.ascii = KT_INK(KT_COLOR_TEXT, 0);
    v->style.ascii_nonprint = KT_INK(KT_COLOR_FAINT, 0);
    v->style.cursor = KT_STYLE(KT_COLOR_ON_ACCENT, KT_COLOR_ACCENT, KT_BOLD);
    v->style.cursor_other = KT_STYLE(KT_COLOR_ON_SELECTION, KT_COLOR_SELECTION, 0);
    v->style.match = KT_STYLE(KT_COLOR_ON_SELECTION, KT_COLOR_WARNING, 0);
    v->style.inspector = KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SUNKEN, 0);
    v->style.header = KT_STYLE(KT_COLOR_ACCENT, KT_COLOR_SUNKEN, KT_BOLD);
    v->style.scrollbar = KT_INK(KT_COLOR_BORDER, 0);
    v->style.thumb = KT_INK(KT_COLOR_MUTED, 0);
    memcpy(v->keys, hv_keys, sizeof(hv_keys));
}

void kt_hexview_set(struct kt_hexview *v, const uint8_t *data, size_t length) {
    if (!v) return;
    v->data = data;
    v->length = data ? length : 0;
    v->cursor = 0;
    v->top_row = 0;
    v->match_offset = 0;
    v->match_length = 0;
}

uint32_t kt_hexview_scope(const struct kt_hexview *v) {
    if (!v) return KT_HEXVIEW_SCOPE_BROWSE;
    if (v->searching) return KT_HEXVIEW_SCOPE_SEARCHING;
    if (v->jumping) return KT_HEXVIEW_SCOPE_GOTO;
    return KT_HEXVIEW_SCOPE_BROWSE | (v->match_length > 0 ? KT_HEXVIEW_SCOPE_SEARCHED : 0);
}

struct kt_keymap kt_hexview_keymap(struct kt_hexview *v) {
    struct kt_keymap km;
    km.bindings = v->keys;
    km.count = KT_HEXVIEW_ACTIONS;
    return km;
}

void kt_hexview_place(struct kt_hexview *v, struct kt_rect area) {
    if (!v) return;
    v->area = area;
    hv_reveal(v);
}

enum kt_hexview_result kt_hexview_update(struct kt_hexview *v, const struct kt_msg *msg, struct kt_cmds *cmds) {
    bool consumed = false;
    int action, wheel, mx, my, bpr;
    struct kt_rect header_rect, body, prompt_rect, insp_rect, sb_rect;
    size_t prev_cursor;
    if (!v || !msg) return KT_HEXVIEW_IGNORED;
    prev_cursor = v->cursor;
    hv_layout(v, v->area, &header_rect, &body, &prompt_rect, &insp_rect, &sb_rect, &bpr);

    wheel = kt_ui_wheel(msg);
    if (wheel && kt_ui_inside(v->area, msg->u.event.x, msg->u.event.y)) {
        size_t total = hv_total_rows(v, bpr);
        size_t max_top = (body.height > 0 && total > (size_t)body.height) ? total - (size_t)body.height : 0;
        size_t prev_top = v->top_row;
        if (wheel < 0) {
            size_t step = (size_t)(-wheel * 3);
            v->top_row = v->top_row > step ? v->top_row - step : 0;
        } else {
            size_t step = (size_t)(wheel * 3);
            v->top_row = v->top_row + step > max_top ? max_top : v->top_row + step;
        }
        return v->top_row != prev_top ? KT_HEXVIEW_MOVED : KT_HEXVIEW_HANDLED;
    }

    if (kt_ui_click(msg, body, &mx, &my) && v->length > 0) {
        size_t row = v->top_row + (size_t)my;
        int col_byte = -1;
        int ascii_x = hv_ascii_start(bpr);
        if (mx >= ascii_x && mx < ascii_x + bpr) {
            col_byte = mx - ascii_x;
        } else if (mx >= 10) {
            int b;
            for (b = 0; b < bpr; b++) {
                int hx = hv_hex_col(b);
                if (mx >= hx && mx <= hx + 1) { col_byte = b; break; }
            }
        }
        if (col_byte >= 0) {
            size_t target = row * (size_t)bpr + (size_t)col_byte;
            if (target < v->length) {
                v->cursor = target;
                return v->cursor != prev_cursor ? KT_HEXVIEW_MOVED : KT_HEXVIEW_HANDLED;
            }
        }
    }

    action = kt_ui_action(v->keys, KT_HEXVIEW_ACTIONS, &v->chord, kt_hexview_scope(v), msg, &consumed);
    if (action >= 0) {
        size_t page = (body.height > 1 ? (size_t)body.height : 1) * (size_t)bpr;
        switch (action) {
        case KT_HEXVIEW_LEFT:
            if (v->cursor > 0) v->cursor--;
            break;
        case KT_HEXVIEW_RIGHT:
            if (v->length && v->cursor + 1 < v->length) v->cursor++;
            break;
        case KT_HEXVIEW_UP:
            if (v->cursor >= (size_t)bpr) v->cursor -= (size_t)bpr;
            break;
        case KT_HEXVIEW_DOWN:
            if (v->length && v->cursor + (size_t)bpr < v->length) v->cursor += (size_t)bpr;
            else if (v->length) v->cursor = v->length - 1;
            break;
        case KT_HEXVIEW_PAGE_UP:
            v->cursor = v->cursor > page ? v->cursor - page : 0;
            break;
        case KT_HEXVIEW_PAGE_DOWN:
            if (v->length) {
                v->cursor = (v->cursor + page < v->length) ? v->cursor + page : v->length - 1;
            }
            break;
        case KT_HEXVIEW_TOP:
            v->cursor = 0;
            break;
        case KT_HEXVIEW_BOTTOM:
            v->cursor = v->length ? v->length - 1 : 0;
            break;
        case KT_HEXVIEW_SEARCH:
            v->searching = true;
            v->jumping = false;
            v->prompt.prompt = "/";
            v->prompt.placeholder = "ascii or hex:de ad";
            v->prompt.focused = true;
            return KT_HEXVIEW_HANDLED;
        case KT_HEXVIEW_SEARCH_ACCEPT:
            v->searching = false;
            v->prompt.focused = false;
            (void)kt_hexview_search(v, kt_textinput_value(&v->prompt), 1);
            return v->cursor != prev_cursor ? KT_HEXVIEW_MOVED : KT_HEXVIEW_HANDLED;
        case KT_HEXVIEW_SEARCH_CLEAR:
            v->searching = false;
            v->prompt.focused = false;
            v->match_length = 0;
            return KT_HEXVIEW_HANDLED;
        case KT_HEXVIEW_NEXT_MATCH:
            (void)kt_hexview_search(v, kt_textinput_value(&v->prompt), 1);
            return v->cursor != prev_cursor ? KT_HEXVIEW_MOVED : KT_HEXVIEW_HANDLED;
        case KT_HEXVIEW_PREV_MATCH:
            (void)kt_hexview_search(v, kt_textinput_value(&v->prompt), -1);
            return v->cursor != prev_cursor ? KT_HEXVIEW_MOVED : KT_HEXVIEW_HANDLED;
        case KT_HEXVIEW_GOTO:
            v->jumping = true;
            v->searching = false;
            v->prompt.prompt = "offset 0x";
            v->prompt.placeholder = "hex";
            kt_textinput_set(&v->prompt, "");
            v->prompt.focused = true;
            return KT_HEXVIEW_HANDLED;
        case KT_HEXVIEW_GOTO_ACCEPT:
            v->jumping = false;
            v->prompt.focused = false;
            {
                const char *s = kt_textinput_value(&v->prompt);
                char *end = NULL;
                unsigned long long val = strtoull(s, &end, 16);
                if (end && end != s) {
                    size_t off = (size_t)val;
                    if (v->base_address > 0 && off >= v->base_address && off - v->base_address < v->length) {
                        off -= v->base_address;
                    }
                    (void)kt_hexview_goto(v, off);
                }
            }
            return v->cursor != prev_cursor ? KT_HEXVIEW_MOVED : KT_HEXVIEW_HANDLED;
        case KT_HEXVIEW_GOTO_CANCEL:
            v->jumping = false;
            v->prompt.focused = false;
            return KT_HEXVIEW_HANDLED;
        case KT_HEXVIEW_TOGGLE_ENDIAN:
            v->big_endian = !v->big_endian;
            return KT_HEXVIEW_HANDLED;
        default:
            break;
        }
        hv_reveal(v);
        return v->cursor != prev_cursor ? KT_HEXVIEW_MOVED : KT_HEXVIEW_HANDLED;
    }

    if (v->searching || v->jumping) {
        enum kt_textinput_result tr = kt_textinput_update(&v->prompt, msg, cmds);
        if (tr != KT_TEXTINPUT_IGNORED) return KT_HEXVIEW_HANDLED;
    }
    return consumed ? KT_HEXVIEW_HANDLED : KT_HEXVIEW_IGNORED;
}

static uint64_t hv_read_uint(const uint8_t *p, int n, bool big_endian) {
    uint64_t v = 0;
    int i;
    if (big_endian) {
        for (i = 0; i < n; i++) v = (v << 8) | p[i];
    } else {
        for (i = n - 1; i >= 0; i--) v = (v << 8) | p[i];
    }
    return v;
}

void kt_hexview_view(const struct kt_hexview *v, struct kt_canvas *canvas, struct kt_rect area) {
    struct kt_rect header_rect, body, prompt_rect, insp_rect, sb_rect;
    int bpr, r, b;
    size_t total;
    if (!v || !canvas || area.width < 1 || area.height < 1) return;
    hv_layout(v, area, &header_rect, &body, &prompt_rect, &insp_rect, &sb_rect, &bpr);
    total = hv_total_rows(v, bpr);

    if (header_rect.height > 0) {
        kt_fill(canvas, header_rect, v->style.header);
        kt_text(canvas, (struct kt_rect){header_rect.x, header_rect.y, 10, 1}, "OFFSET", v->style.header);
        for (b = 0; b < bpr; b++) {
            int hx = header_rect.x + hv_hex_col(b);
            char hbuf[4];
            if (hx + 1 < header_rect.x + header_rect.width) {
                snprintf(hbuf, sizeof(hbuf), "%02X", (unsigned)(b & 0xff));
                kt_text(canvas, (struct kt_rect){hx, header_rect.y, 2, 1}, hbuf, v->style.header);
            }
        }
        {
            int ax = header_rect.x + hv_ascii_start(bpr);
            if (ax < header_rect.x + header_rect.width) {
                kt_text(canvas, (struct kt_rect){ax, header_rect.y, header_rect.x + header_rect.width - ax, 1},
                        "ASCII", v->style.header);
            }
        }
    }

    for (r = 0; r < body.height; r++) {
        size_t row = v->top_row + (size_t)r;
        size_t base = row * (size_t)bpr;
        int y = body.y + r;
        int ax = body.x + hv_ascii_start(bpr);
        char obuf[16];
        if (!v->data || base >= v->length) break;

        snprintf(obuf, sizeof(obuf), "%08llx  ", (unsigned long long)(v->base_address + base));
        kt_text(canvas, (struct kt_rect){body.x, y, body.width, 1}, obuf, v->style.offset);

        for (b = 0; b < bpr; b++) {
            size_t idx = base + (size_t)b;
            uint8_t byte;
            int hx = body.x + hv_hex_col(b);
            bool is_cur, is_match;
            struct kt_style hs, as;
            char hbuf[4];
            if (idx >= v->length) break;
            byte = v->data[idx];
            is_cur = idx == v->cursor;
            is_match = v->match_length > 0 && idx >= v->match_offset && idx < v->match_offset + v->match_length;

            if (is_cur) {
                hs = v->style.cursor;
                as = v->style.cursor_other;
            } else if (is_match) {
                hs = v->style.match;
                as = v->style.match;
            } else {
                hs = byte == 0 ? v->style.hex_zero : v->style.hex;
                as = (byte >= 0x20 && byte <= 0x7e) ? v->style.ascii : v->style.ascii_nonprint;
            }

            if (hx + 1 < body.x + body.width) {
                snprintf(hbuf, sizeof(hbuf), "%02x", (unsigned)byte);
                kt_text(canvas, (struct kt_rect){hx, y, 2, 1}, hbuf, hs);
            }
            if (ax + b < body.x + body.width) {
                uint32_t g = (byte >= 0x20 && byte <= 0x7e) ? (uint32_t)byte : '.';
                kt_put(canvas, ax + b, y, g, as);
            }
        }
    }

    if (sb_rect.width > 0) {
        kt_ui_scrollbar(canvas, sb_rect, total, v->top_row, (size_t)body.height,
                        v->style.scrollbar, v->style.thumb);
    }

    if (prompt_rect.height > 0) {
        kt_textinput_view(&v->prompt, canvas, prompt_rect);
    }

    if (insp_rect.height > 0) {
        char buf[160];
        kt_fill(canvas, insp_rect, v->style.inspector);
        if (v->data && v->cursor < v->length) {
            size_t rem = v->length - v->cursor;
            const uint8_t *p = v->data + v->cursor;
            int off = 0;
            off += snprintf(buf + off, sizeof(buf) - (size_t)off, "%s 0x%llx u8=%u i8=%d",
                            v->big_endian ? "BE" : "LE",
                            (unsigned long long)(v->base_address + v->cursor),
                            (unsigned)p[0], (int)(signed char)p[0]);
            if (rem >= 2 && (size_t)off < sizeof(buf)) {
                off += snprintf(buf + off, sizeof(buf) - (size_t)off, " u16=%u",
                                (unsigned)hv_read_uint(p, 2, v->big_endian));
            }
            if (rem >= 4 && (size_t)off < sizeof(buf)) {
                off += snprintf(buf + off, sizeof(buf) - (size_t)off, " u32=%lu",
                                (unsigned long)hv_read_uint(p, 4, v->big_endian));
            }
            if (rem >= 8 && (size_t)off < sizeof(buf)) {
                off += snprintf(buf + off, sizeof(buf) - (size_t)off, " u64=%llu",
                                (unsigned long long)hv_read_uint(p, 8, v->big_endian));
            }
        } else {
            snprintf(buf, sizeof(buf), "%s (empty)", v->big_endian ? "BE" : "LE");
        }
        (void)kt_text_aligned(canvas, insp_rect, buf, KT_ALIGN_LEFT, v->style.inspector);
    }
}
