#include "output_internal.h"
#include <string.h>

/* ---- sink --------------------------------------------------------------- */

void kt_sink_init_file(struct kt_sink *sink, char *buffer, size_t capacity, FILE *file) {
    sink->data = buffer;
    sink->length = 0;
    sink->capacity = capacity;
    sink->file = file;
    sink->grow = NULL;
    sink->context = NULL;
    sink->error = false;
}

void kt_sink_init_grow(struct kt_sink *sink, char *data, size_t capacity,
                       bool (*grow)(void *context, char **data, size_t *capacity, size_t needed),
                       void *context) {
    sink->data = data;
    sink->length = 0;
    sink->capacity = capacity;
    sink->file = NULL;
    sink->grow = grow;
    sink->context = context;
    sink->error = false;
}

bool kt_sink_flush(struct kt_sink *sink) {
    if (sink->error) return false;
    if (!sink->file || !sink->length) return true;
    if (fwrite(sink->data, 1, sink->length, sink->file) != sink->length) {
        sink->error = true;
        return false;
    }
    sink->length = 0;
    return true;
}

bool kt_sink_reserve(struct kt_sink *sink, size_t extra) {
    if (sink->error) return false;
    if (extra <= sink->capacity - sink->length) return true;
    if (sink->file) {
        if (!kt_sink_flush(sink)) return false;
        if (extra <= sink->capacity) return true;
        sink->error = true;
        return false;
    }
    if (sink->grow && sink->length <= SIZE_MAX - extra &&
        sink->grow(sink->context, &sink->data, &sink->capacity, sink->length + extra)) {
        return true;
    }
    sink->error = true;
    return false;
}

bool kt_sink_bytes(struct kt_sink *sink, const char *bytes, size_t length) {
    if (sink->error) return false;
    if (!length) return true;
    if (sink->file && length > sink->capacity) {
        if (!kt_sink_flush(sink)) return false;
        if (fwrite(bytes, 1, length, sink->file) != length) {
            sink->error = true;
            return false;
        }
        return true;
    }
    if (!kt_sink_reserve(sink, length)) return false;
    memcpy(sink->data + sink->length, bytes, length);
    sink->length += length;
    return true;
}

bool kt_sink_str(struct kt_sink *sink, const char *text) {
    return kt_sink_bytes(sink, text, strlen(text));
}

bool kt_sink_uint(struct kt_sink *sink, unsigned value) {
    char digits[12];
    size_t count = 0;
    char out[12];
    size_t i;
    do { digits[count++] = (char)('0' + value % 10U); value /= 10U; } while (value);
    for (i = 0; i < count; i++) out[i] = digits[count - 1 - i];
    return kt_sink_bytes(sink, out, count);
}

bool kt_sink_cup(struct kt_sink *sink, int row1, int col1) {
    char buf[32];
    size_t used = 0, rlen = 0, clen = 0;
    char rbuf[12], cbuf[12];
    unsigned rv = (unsigned)(row1 > 0 ? row1 : 1);
    unsigned cv = (unsigned)(col1 > 0 ? col1 : 1);
    buf[used++] = '\033';
    buf[used++] = '[';
    do { rbuf[rlen++] = (char)('0' + rv % 10U); rv /= 10U; } while (rv);
    while (rlen) buf[used++] = rbuf[--rlen];
    buf[used++] = ';';
    do { cbuf[clen++] = (char)('0' + cv % 10U); cv /= 10U; } while (cv);
    while (clen) buf[used++] = cbuf[--clen];
    buf[used++] = 'H';
    return kt_sink_bytes(sink, buf, used);
}

/* ---- glyphs ------------------------------------------------------------- */

static bool emit_scalar(struct kt_sink *sink, uint32_t cp) {
    char bytes[4];
    size_t length = kt_utf8_encode(cp, bytes);
    return kt_sink_bytes(sink, bytes, length);
}

static bool emit_glyphs(struct kt_sink *sink, const struct kt_cell *cell) {
    unsigned i;
    if (cell->glyph < 0x80 && !cell->combining_count) {
        char ch = (char)cell->glyph;
        return kt_sink_bytes(sink, &ch, 1);
    }
    if (!emit_scalar(sink, cell->glyph)) return false;
    for (i = 0; i < cell->combining_count && i < KT_COMBINING_MAX; i++)
        if (!emit_scalar(sink, cell->combining[i])) return false;
    return true;
}

/* ---- pen ---------------------------------------------------------------- */

static unsigned style_hash(struct kt_style s) {
    uint32_t h = s.fg * UINT32_C(2654435761) ^ s.bg * UINT32_C(2246822519) ^ (s.attrs * UINT32_C(3266489917));
    return (h >> 26) & (KT_PEN_CACHE_SIZE - 1);
}

static struct kt_style resolve_fast(struct kt_pen *pen, struct kt_style style) {
    unsigned slot;
    struct kt_pen_cache_entry *entry;
    /* Fast token path when neither colour is a blend and KT_SHADE is absent. */
    if (pen->has_tokens && !(style.attrs & (unsigned)KT_SHADE) &&
        KT_COLOR_KIND(style.fg) == KT_KIND_TOKEN && KT_COLOR_KIND(style.bg) == KT_KIND_TOKEN) {
        uint32_t fi = KT_COLOR_VALUE(style.fg), bi = KT_COLOR_VALUE(style.bg);
        if (fi < KT_TOKEN_COUNT && bi < KT_TOKEN_COUNT) {
            struct kt_style out;
            out.fg = pen->tokens[fi].color;
            out.bg = pen->tokens[bi].color;
            out.attrs = (style.attrs | pen->tokens[fi].attrs | pen->tokens[bi].attrs) &
                        (unsigned)(KT_BOLD | KT_DIM | KT_ITALIC | KT_UNDERLINE | KT_REVERSE | KT_STRIKETHROUGH);
            return out;
        }
    }
    slot = style_hash(style);
    entry = &pen->cache[slot];
    if (entry->valid && kt_style_equal(entry->key, style)) return entry->value;
    entry->key = style;
    entry->value = kt_style_resolve(style, pen->paint);
    entry->valid = true;
    return entry->value;
}

void kt_pen_begin(struct kt_pen *pen, const struct kt_paint *paint, bool known) {
    static const struct kt_style plain = {KT_DEFAULT, KT_DEFAULT, 0};
    size_t i;
    pen->paint = paint;
    pen->now = plain;
    pen->known = known;
    pen->cached = false;
    pen->has_tokens = paint != NULL;
    memset(pen->cache, 0, sizeof(pen->cache));
    if (paint) {
        for (i = 0; i < KT_TOKEN_COUNT; i++) {
            struct kt_style s = kt_style_resolve(KT_STYLE(KT_TOKEN(i), KT_DEFAULT, 0), paint);
            pen->tokens[i].color = s.fg;
            pen->tokens[i].attrs = s.attrs;
        }
    }
}

/* Moves the terminal's rendition to a cell's style. */
static bool pen_move_sink(struct kt_pen *pen, const struct kt_cell *cell, struct kt_sink *sink) {
    struct kt_style style = kt_cell_style(cell);
    char sequence[KT_SGR_MAX];
    size_t len;
    if (!pen->cached || !kt_style_equal(style, pen->seen)) {
        pen->seen = style;
        pen->shown = resolve_fast(pen, style);
        pen->cached = true;
    }
    len = kt_sgr(sequence, pen->known ? &pen->now : NULL, pen->shown);
    if (!len) return true;
    pen->now = pen->shown;
    pen->known = true;
    return kt_sink_bytes(sink, sequence, len);
}

bool kt_pen_row_sink(struct kt_pen *pen, const struct kt_canvas *c, int row, struct kt_sink *sink) {
    const struct kt_cell *cells = c->cells + (size_t)row * (size_t)c->stride;
    int x = 0;
    while (x < c->width) {
        const struct kt_cell *cell = &cells[x];
        if (!cell->width && x > 0) { x++; continue; }
        if (pen->paint && !pen_move_sink(pen, cell, sink)) return false;
        if (!cell->width || (cell->width == 2 && x + 1 == c->width)) {
            if (!kt_sink_bytes(sink, " ", 1)) return false;
            x++;
            continue;
        }
        /* Batch contiguous single-width ASCII cells sharing this cell's style. */
        if (cell->glyph < 0x80 && !cell->combining_count && cell->width == 1) {
            struct kt_style run_style = kt_cell_style(cell);
            char batch[128];
            size_t count = 0;
            do {
                batch[count++] = (char)cells[x].glyph;
                x++;
                if (count == sizeof(batch)) {
                    if (!kt_sink_bytes(sink, batch, count)) return false;
                    count = 0;
                }
            } while (x < c->width && cells[x].width == 1 && cells[x].glyph < 0x80 &&
                     !cells[x].combining_count &&
                     (!pen->paint || kt_style_equal(kt_cell_style(&cells[x]), run_style)));
            if (count && !kt_sink_bytes(sink, batch, count)) return false;
            continue;
        }
        if (!emit_glyphs(sink, cell)) return false;
        x++;
    }
    return !sink->error;
}

bool kt_pen_end_sink(struct kt_pen *pen, struct kt_sink *sink) {
    static const struct kt_style plain = {KT_DEFAULT, KT_DEFAULT, 0};
    if (!pen->paint || !pen->known || kt_style_equal(pen->now, plain)) return true;
    pen->now = plain;
    return kt_sink_bytes(sink, "\033[0m", 4);
}

bool kt_pen_row(struct kt_pen *pen, const struct kt_canvas *c, int row, FILE *out) {
    char buffer[4096];
    struct kt_sink sink;
    kt_sink_init_file(&sink, buffer, sizeof(buffer), out);
    return kt_pen_row_sink(pen, c, row, &sink) && kt_sink_flush(&sink) && !ferror(out);
}

bool kt_pen_end(struct kt_pen *pen, FILE *out) {
    char buffer[64];
    struct kt_sink sink;
    kt_sink_init_file(&sink, buffer, sizeof(buffer), out);
    return kt_pen_end_sink(pen, &sink) && kt_sink_flush(&sink) && !ferror(out);
}

bool kt_write_row(const struct kt_canvas *c, int row, FILE *out, const struct kt_paint *paint) {
    char buffer[4096];
    struct kt_sink sink;
    struct kt_pen pen;
    if (row < 0 || row >= c->height || !out) return false;
    kt_sink_init_file(&sink, buffer, sizeof(buffer), out);
    kt_pen_begin(&pen, paint, true);
    return kt_pen_row_sink(&pen, c, row, &sink) && kt_pen_end_sink(&pen, &sink) &&
           kt_sink_flush(&sink) && !ferror(out);
}
