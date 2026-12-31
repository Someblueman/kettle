#include "kettle.h"
#include <math.h>

/* Each Braille cell stores a 2x4 pixel column. ASCII plots use whole cells. */
void kt_plot(struct kt_canvas *c, struct kt_rect r, const double *values,
             const bool *valid, size_t count, double maximum, struct kt_style style) {
    static const unsigned dots[2][4] = {{0, 1, 2, 6}, {3, 4, 5, 7}};
    int64_t right = (int64_t)r.x + r.width, bottom = (int64_t)r.y + r.height;
    int x0, x1, y0, y1, x, y;
    if (!values || !count || r.width <= 0 || r.height <= 0 ||
        !isfinite(maximum) || maximum <= 0 ||
        right <= 0 || bottom <= 0 || r.x >= c->width || r.y >= c->height) return;
    x0 = r.x < 0 ? 0 : r.x;
    y0 = r.y < 0 ? 0 : r.y;
    x1 = right < c->width ? (int)right : c->width;
    y1 = bottom < c->height ? (int)bottom : c->height;
    for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) {
        int64_t dx = (int64_t)x - r.x, dy = (int64_t)y - r.y;
        unsigned bits = 0, sub, columns = c->unicode ? 2U : 1U;
        for (sub = 0; sub < columns; sub++) {
            double position = ((double)dx * columns + sub) / ((double)r.width * columns);
            size_t sample = (size_t)(position * count);
            double level, scaled;
            int64_t pixel;
            unsigned rows = c->unicode ? 4U : 1U;
            if (sample >= count) sample = count - 1;
            if ((valid && !valid[sample]) || !isfinite(values[sample]) || values[sample] < 0) continue;
            level = values[sample] > maximum ? maximum : values[sample];
            scaled = level / maximum * ((double)r.height * rows - 1);
            pixel = (int64_t)r.height * rows - 1 - (int64_t)scaled;
            if (pixel / rows != dy) continue;
            bits |= 1U << dots[sub][pixel % rows];
        }
        if (bits) kt_put(c, x, y, c->unicode ? 0x2800U + bits : '*', style);
    }
}

/* Eighths of a cell a sample fills; whole cells where blocks cannot show. */
static int column_eighths(const struct kt_canvas *c, double value, double maximum, int height) {
    double level = value > maximum ? maximum : value;
    int eighths;
    if (!isfinite(value) || value <= 0) return 0;
    eighths = (int)(level / maximum * height * 8 + 0.5);
    if (!c->unicode) eighths = (eighths + 7) / 8 * 8;
    return eighths ? eighths : 1;
}

static void column(struct kt_canvas *c, struct kt_rect r, int eighths, struct kt_style style) {
    int x, y;
    for (y = 0; y < r.height && eighths > 0; y++, eighths -= 8) {
        uint32_t glyph = !c->unicode ? '#' : 0x2580U + (uint32_t)(eighths > 8 ? 8 : eighths);
        for (x = 0; x < r.width; x++) kt_put(c, r.x + x, r.y + r.height - 1 - y, glyph, style);
    }
}

void kt_columns(struct kt_canvas *c, struct kt_rect r, const double *values, size_t count, double maximum,
                struct kt_style style, struct kt_style last) {
    int each, gap;
    size_t i;
    if (!values || !count || r.width <= 0 || r.height <= 0 || !isfinite(maximum) || maximum <= 0) return;
    /* More samples than cells: the newest ones. */
    if (count > (size_t)r.width) { values += count - (size_t)r.width; count = (size_t)r.width; }
    each = r.width / (int)count;
    gap = each > 1;
    for (i = 0; i < count; i++)
        column(c, (struct kt_rect){r.x + (int)i * each, r.y, each - gap, r.height}, column_eighths(c, values[i], maximum, r.height),
               i + 1 == count ? last : style);
}

void kt_sparkline(struct kt_canvas *c, struct kt_rect r, const double *values,
                  const bool *valid, size_t count, double minimum, double maximum,
                  struct kt_style style) {
    static const char ascii_levels[] = "._-:=+*#";
    double lo = minimum, hi = maximum;
    bool have_range = isfinite(minimum) && isfinite(maximum) && maximum > minimum;
    size_t i;
    if (!c || !values || !count || r.width <= 0 || r.height <= 0) return;
    if (count > (size_t)r.width) {
        size_t skip = count - (size_t)r.width;
        values += skip;
        if (valid) valid += skip;
        count = (size_t)r.width;
    }
    if (!have_range) {
        bool any = false;
        for (i = 0; i < count; i++) {
            if ((valid && !valid[i]) || !isfinite(values[i])) continue;
            if (!any) { lo = hi = values[i]; any = true; }
            else {
                if (values[i] < lo) lo = values[i];
                if (values[i] > hi) hi = values[i];
            }
        }
        if (!any) return;
    }
    for (i = 0; i < count; i++) {
        int level = 3;
        uint32_t glyph;
        if ((valid && !valid[i]) || !isfinite(values[i])) continue;
        if (hi > lo) {
            double v = values[i];
            if (v < lo) v = lo;
            if (v > hi) v = hi;
            level = (int)((v - lo) / (hi - lo) * 7.0 + 0.5);
            if (level < 0) level = 0;
            if (level > 7) level = 7;
        }
        glyph = c->unicode ? 0x2581U + (uint32_t)level : (uint32_t)(unsigned char)ascii_levels[level];
        kt_put(c, r.x + (int)i, r.y, glyph, style);
    }
}

static void plot_format_tick(char *out, size_t capacity, double value, double span, const char *unit) {
    const char *suffix = unit ? unit : "";
    if (span >= 10.0) (void)snprintf(out, capacity, "%.0f%s", value, suffix);
    else if (span >= 1.0) (void)snprintf(out, capacity, "%.1f%s", value, suffix);
    else (void)snprintf(out, capacity, "%.2f%s", value, suffix);
}

static int plot_abs(int v) { return v < 0 ? -v : v; }

static void plot_dot(struct kt_canvas *c, struct kt_rect r, int px, int py, struct kt_style style) {
    static const unsigned dots[2][4] = {{0, 1, 2, 6}, {3, 4, 5, 7}};
    int cx, cy;
    if (px < 0 || py < 0) return;
    if (c->unicode) {
        unsigned bit;
        uint32_t glyph;
        cx = r.x + px / 2;
        cy = r.y + py / 4;
        if (cx < r.x || cy < r.y || cx >= r.x + r.width || cy >= r.y + r.height) return;
        if (cx < 0 || cy < 0 || cx >= c->width || cy >= c->height) return;
        bit = 1U << dots[px & 1][py & 3];
        glyph = c->cells[(size_t)cy * (size_t)c->stride + (size_t)cx].glyph;
        if (glyph >= 0x2800U && glyph <= 0x28ffU) glyph |= bit;
        else glyph = 0x2800U | bit;
        kt_put(c, cx, cy, glyph, style);
    } else {
        cx = r.x + px;
        cy = r.y + py;
        if (cx < r.x || cy < r.y || cx >= r.x + r.width || cy >= r.y + r.height) return;
        if (cx < 0 || cy < 0 || cx >= c->width || cy >= c->height) return;
        kt_put(c, cx, cy, '*', style);
    }
}

static void plot_segment(struct kt_canvas *c, struct kt_rect r, int x0, int y0, int x1, int y1, struct kt_style style) {
    int dx = plot_abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -plot_abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        int e2;
        plot_dot(c, r, x0, y0, style);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static int plot_map_y(double value, double lo, double hi, int ph) {
    double v = value, t;
    int py;
    if (ph <= 1) return 0;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    t = (v - lo) / (hi - lo);
    py = (ph - 1) - (int)(t * (double)(ph - 1) + 0.5);
    if (py < 0) py = 0;
    if (py >= ph) py = ph - 1;
    return py;
}

void kt_plot_series(struct kt_canvas *c, struct kt_rect area,
                    const struct kt_series *series, size_t series_count,
                    const struct kt_plot_axis *axis) {
    struct kt_rect plot_rect = area;
    struct kt_style axis_style;
    double lo = 0.0, hi = 0.0;
    bool have_range = axis && isfinite(axis->minimum) && isfinite(axis->maximum) && axis->maximum > axis->minimum;
    size_t s, i;
    int pw, ph;
    if (!c || !series || !series_count || area.width <= 0 || area.height <= 0) return;
    if (have_range) {
        lo = axis->minimum;
        hi = axis->maximum;
    } else {
        bool any = false;
        for (s = 0; s < series_count; s++) {
            const struct kt_series *sr = &series[s];
            if (!sr->values) continue;
            for (i = 0; i < sr->count; i++) {
                if ((sr->valid && !sr->valid[i]) || !isfinite(sr->values[i])) continue;
                if (!any) { lo = hi = sr->values[i]; any = true; }
                else {
                    if (sr->values[i] < lo) lo = sr->values[i];
                    if (sr->values[i] > hi) hi = sr->values[i];
                }
            }
        }
        if (!any) return;
        if (hi <= lo) { lo -= 1.0; hi += 1.0; }
    }
    axis_style = (axis && (axis->axis_style.fg || axis->axis_style.bg || axis->axis_style.attrs))
        ? axis->axis_style : KT_INK(KT_COLOR_MUTED, 0);
    if (axis && axis->legend && plot_rect.height >= 3) {
        int lx = plot_rect.x;
        int limit = plot_rect.x + plot_rect.width;
        for (s = 0; s < series_count && lx < limit; s++) {
            const char *label = series[s].label;
            int w;
            if (!label || !label[0]) continue;
            if (lx > plot_rect.x) lx += 2;
            if (lx + 2 >= limit) break;
            kt_put(c, lx, plot_rect.y, c->unicode ? 0x25cfU : '*', series[s].style);
            lx += 2;
            w = kt_text_aligned(c, (struct kt_rect){lx, plot_rect.y, limit - lx, 1}, label, KT_ALIGN_LEFT, axis_style);
            lx += w;
        }
        plot_rect.y++;
        plot_rect.height--;
    }
    if (axis && axis->y_labels && plot_rect.width >= 10 && plot_rect.height >= 2) {
        char max_str[32], mid_str[32], min_str[32];
        double span = hi - lo;
        int w_max, w_mid, w_min, label_w, y;
        plot_format_tick(max_str, sizeof(max_str), hi, span, axis->unit);
        plot_format_tick(mid_str, sizeof(mid_str), (hi + lo) * 0.5, span, axis->unit);
        plot_format_tick(min_str, sizeof(min_str), lo, span, axis->unit);
        w_max = kt_text_width(max_str);
        w_mid = kt_text_width(mid_str);
        w_min = kt_text_width(min_str);
        label_w = w_max;
        if (w_mid > label_w) label_w = w_mid;
        if (w_min > label_w) label_w = w_min;
        if (label_w > plot_rect.width / 3) label_w = plot_rect.width / 3;
        if (label_w < 1) label_w = 1;
        (void)kt_text_aligned(c, (struct kt_rect){plot_rect.x, plot_rect.y, label_w, 1}, max_str, KT_ALIGN_RIGHT, axis_style);
        if (plot_rect.height >= 3)
            (void)kt_text_aligned(c, (struct kt_rect){plot_rect.x, plot_rect.y + plot_rect.height / 2, label_w, 1},
                                  mid_str, KT_ALIGN_RIGHT, axis_style);
        (void)kt_text_aligned(c, (struct kt_rect){plot_rect.x, plot_rect.y + plot_rect.height - 1, label_w, 1},
                              min_str, KT_ALIGN_RIGHT, axis_style);
        for (y = plot_rect.y; y < plot_rect.y + plot_rect.height; y++)
            kt_put(c, plot_rect.x + label_w, y, c->unicode ? 0x2502U : '|', axis_style);
        plot_rect.x += label_w + 1;
        plot_rect.width -= label_w + 1;
    }
    if (plot_rect.width <= 0 || plot_rect.height <= 0) return;
    if (axis && axis->grid && plot_rect.height >= 3) {
        int gy = plot_rect.y + plot_rect.height / 2, gx;
        for (gx = plot_rect.x; gx < plot_rect.x + plot_rect.width; gx++)
            kt_put(c, gx, gy, c->unicode ? 0x2504U : '-', axis_style);
    }
    pw = plot_rect.width * (c->unicode ? 2 : 1);
    ph = plot_rect.height * (c->unicode ? 4 : 1);
    for (s = 0; s < series_count; s++) {
        const struct kt_series *sr = &series[s];
        bool have_prev = false;
        int prev_x = 0, prev_y = 0;
        if (!sr->values || !sr->count) continue;
        if (sr->count <= (size_t)pw) {
            for (i = 0; i < sr->count; i++) {
                int px, py;
                if ((sr->valid && !sr->valid[i]) || !isfinite(sr->values[i])) {
                    have_prev = false;
                    continue;
                }
                px = sr->count > 1 ? (int)((double)i * (double)(pw - 1) / (double)(sr->count - 1) + 0.5) : 0;
                py = plot_map_y(sr->values[i], lo, hi, ph);
                if (have_prev) plot_segment(c, plot_rect, prev_x, prev_y, px, py, sr->style);
                else plot_dot(c, plot_rect, px, py, sr->style);
                prev_x = px;
                prev_y = py;
                have_prev = true;
            }
        } else {
            int px;
            for (px = 0; px < pw; px++) {
                size_t idx = pw > 1 ? (size_t)((double)px * (double)(sr->count - 1) / (double)(pw - 1) + 0.5) : 0;
                int py;
                if (idx >= sr->count) idx = sr->count - 1;
                if ((sr->valid && !sr->valid[idx]) || !isfinite(sr->values[idx])) {
                    have_prev = false;
                    continue;
                }
                py = plot_map_y(sr->values[idx], lo, hi, ph);
                if (have_prev) plot_segment(c, plot_rect, prev_x, prev_y, px, py, sr->style);
                else plot_dot(c, plot_rect, px, py, sr->style);
                prev_x = px;
                prev_y = py;
                have_prev = true;
            }
        }
    }
}
