#include "component_internal.h"
#include <string.h>

/* Scrollable key-value inspector with section headers and wrapped values. */

struct kt_kv_style kt_kv_default_style(void) {
    struct kt_kv_style st;
    st.key = KT_INK(KT_COLOR_MUTED, 0);
    st.value = KT_INK(KT_COLOR_TEXT, 0);
    st.header = KT_INK(KT_COLOR_ACCENT, KT_BOLD);
    st.header_rule = KT_INK(KT_COLOR_BORDER, 0);
    st.separator = KT_INK(KT_COLOR_FAINT, 0);
    return st;
}

static int kv_resolve_key_width(const struct kt_kv_item *items, size_t count, int width, int key_width) {
    int max_w = 0, cap;
    size_t i;
    if (key_width > 0) return key_width;
    if (width < 2) return 0;
    cap = width / 2;
    for (i = 0; i < count; i++) {
        int w;
        if (items[i].header || !items[i].key) continue;
        w = kt_text_width(items[i].key) + 2;
        if (w > max_w) max_w = w;
    }
    if (max_w > cap) max_w = cap;
    if (max_w < 1 && cap >= 1) max_w = 1;
    return max_w;
}

int kt_kv_view(struct kt_canvas *canvas, struct kt_rect area,
               const struct kt_kv_item *items, size_t count,
               int key_width, int scroll, const struct kt_kv_style *style) {
    struct kt_kv_style def = kt_kv_default_style();
    const struct kt_kv_style *st = style ? style : &def;
    int kw, val_w, y = 0;
    size_t i;
    if (!items || count == 0 || area.width < 1) return 0;
    if (scroll < 0) scroll = 0;
    kw = kv_resolve_key_width(items, count, area.width, key_width);
    if (kw >= area.width) kw = area.width > 1 ? area.width - 1 : 0;
    val_w = area.width - kw;

    for (i = 0; i < count; i++) {
        const struct kt_kv_item *it = &items[i];
        if (it->header) {
            if (canvas && area.height > 0 && y >= scroll && y < scroll + area.height) {
                struct kt_rect r = {area.x, area.y + (y - scroll), area.width, 1};
                kt_rule_styled(canvas, r, it->key ? it->key : "", KT_ALIGN_LEFT,
                               st->header, st->header_rule);
            }
            y++;
        } else {
            const char *val = it->value ? it->value : "";
            int h = val_w > 0 ? kt_paragraph_height(val, val_w) : 1;
            if (h < 1) h = 1;

            if (canvas && area.height > 0 && y + h > scroll && y < scroll + area.height) {
                int draw_y = y - scroll;
                if (draw_y >= 0 && kw > 0 && it->key && it->key[0]) {
                    struct kt_rect kr = {area.x, area.y + draw_y, kw > 1 ? kw - 1 : kw, 1};
                    (void)kt_text_aligned(canvas, kr, it->key, KT_ALIGN_LEFT, st->key);
                }
                if (val_w > 0) {
                    struct kt_style vs = (it->value_style.fg || it->value_style.bg || it->value_style.attrs)
                                             ? it->value_style
                                             : st->value;
                    int skip = draw_y < 0 ? -draw_y : 0;
                    int vis_y = draw_y < 0 ? 0 : draw_y;
                    int vis_h = area.height - vis_y;
                    struct kt_rect vr = {area.x + kw, area.y + vis_y, val_w, vis_h};
                    if (skip > 0) {
                        struct kt_canvas view;
                        if (kt_canvas_view(&view, canvas, vr)) {
                            (void)kt_paragraph(&view, (struct kt_rect){0, -skip, vr.width, vr.height + skip}, val, vs);
                        }
                    } else {
                        (void)kt_paragraph(canvas, vr, val, vs);
                    }
                }
            }
            y += h;
        }
    }
    return y;
}
