#include "component_internal.h"
#include <string.h>

/* Single-row status bar with left, center, and right aligned segments. */

static struct kt_style sb_resolve_style(struct kt_style seg, struct kt_style bg) {
    if (seg.bg == KT_KEEP) seg.bg = bg.bg;
    if (seg.fg == KT_KEEP) seg.fg = bg.fg;
    return seg;
}

static int sb_seg_width(const struct kt_status_segment *s) {
    int pad = s->pad > 0 ? s->pad : 0;
    return (s->text ? kt_text_width(s->text) : 0) + pad * 2;
}

static int sb_draw_segment(struct kt_canvas *canvas, int x, int max_x, int y,
                           const struct kt_status_segment *s, struct kt_style bg) {
    int pad = s->pad > 0 ? s->pad : 0;
    struct kt_style st = sb_resolve_style(s->style, bg);
    int drawn = 0, i;
    if (x >= max_x) return x;
    for (i = 0; i < pad && x < max_x; i++) {
        kt_put(canvas, x++, y, ' ', st);
    }
    if (s->text && x < max_x) {
        drawn = kt_text_aligned(canvas, (struct kt_rect){x, y, max_x - x, 1},
                                s->text, KT_ALIGN_LEFT, st);
        x += drawn;
    }
    for (i = 0; i < pad && x < max_x; i++) {
        kt_put(canvas, x++, y, ' ', st);
    }
    return x;
}

void kt_statusbar_view(struct kt_canvas *canvas, struct kt_rect area,
                       const struct kt_status_segment *segments, size_t count,
                       struct kt_style background, const char *separator) {
    int y, sep_w, lx, rx, right_total = 0, center_total = 0;
    size_t i, right_seen = 0, center_seen = 0, left_seen = 0;
    if (!canvas || area.width < 1 || area.height < 1) return;
    y = area.y;
    kt_fill(canvas, (struct kt_rect){area.x, y, area.width, 1}, background);
    if (!segments || count == 0) return;
    sep_w = (separator && separator[0]) ? kt_text_width(separator) : 0;

    /* Pass 1: LEFT */
    lx = area.x;
    rx = area.x + area.width;
    for (i = 0; i < count; i++) {
        const struct kt_status_segment *s = &segments[i];
        if (s->slot != KT_STATUS_LEFT || !s->text || !s->text[0]) continue;
        if (left_seen > 0 && sep_w > 0 && lx < rx) {
            lx += kt_text_aligned(canvas, (struct kt_rect){lx, y, rx - lx, 1},
                                  separator, KT_ALIGN_LEFT, background);
        }
        lx = sb_draw_segment(canvas, lx, rx, y, s, background);
        left_seen++;
    }

    /* Pass 2: RIGHT (measure first, draw left-to-right anchored at area end) */
    for (i = 0; i < count; i++) {
        const struct kt_status_segment *s = &segments[i];
        if (s->slot != KT_STATUS_RIGHT || !s->text || !s->text[0]) continue;
        if (right_seen > 0) right_total += sep_w;
        right_total += sb_seg_width(s);
        right_seen++;
    }
    if (right_seen > 0) {
        int avail = rx - lx;
        int start = right_total <= avail ? rx - right_total : lx;
        int x = start;
        size_t drawn_cnt = 0;
        if (start < rx) rx = start;
        for (i = 0; i < count; i++) {
            const struct kt_status_segment *s = &segments[i];
            if (s->slot != KT_STATUS_RIGHT || !s->text || !s->text[0]) continue;
            if (drawn_cnt > 0 && sep_w > 0 && x < area.x + area.width) {
                x += kt_text_aligned(canvas, (struct kt_rect){x, y, area.x + area.width - x, 1},
                                     separator, KT_ALIGN_LEFT, background);
            }
            x = sb_draw_segment(canvas, x, area.x + area.width, y, s, background);
            drawn_cnt++;
        }
    }

    /* Pass 3: CENTER fitted/clipped inside [lx, rx] */
    if (lx >= rx) return;
    for (i = 0; i < count; i++) {
        const struct kt_status_segment *s = &segments[i];
        if (s->slot != KT_STATUS_CENTER || !s->text || !s->text[0]) continue;
        if (center_seen > 0) center_total += sep_w;
        center_total += sb_seg_width(s);
        center_seen++;
    }
    if (center_seen > 0) {
        int avail = rx - lx;
        int x = center_total < avail ? lx + (avail - center_total) / 2 : lx;
        size_t drawn_cnt = 0;
        for (i = 0; i < count; i++) {
            const struct kt_status_segment *s = &segments[i];
            if (s->slot != KT_STATUS_CENTER || !s->text || !s->text[0]) continue;
            if (drawn_cnt > 0 && sep_w > 0 && x < rx) {
                x += kt_text_aligned(canvas, (struct kt_rect){x, y, rx - x, 1},
                                     separator, KT_ALIGN_LEFT, background);
            }
            x = sb_draw_segment(canvas, x, rx, y, s, background);
            drawn_cnt++;
        }
    }
}
