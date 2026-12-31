#ifndef KT_OUTPUT_INTERNAL_H
#define KT_OUTPUT_INTERNAL_H
/* Shared between the library's own files. Not an application interface. */
#include "kettle.h"

/* If a joiner took the last slot, consuming its partner must also
 * retire the joiner. Otherwise every subsequent glyph joins forever. */
static inline void kt_store_join(struct kt_cell *base, uint32_t cp) {
    if (base->combining_count < KT_COMBINING_MAX)
        base->combining[base->combining_count++] = cp;
    else if (base->combining[KT_COMBINING_MAX - 1] == 0x200dU && cp != 0x200dU)
        base->combining[--base->combining_count] = 0;
}

/* The part of r's first row that is on the canvas; empty when none is. */
struct kt_rect kt_visible_row(const struct kt_canvas *c, struct kt_rect r);
/* Copies a pre-clipped row, blanking split wide characters at either edge. */
void kt_copy_cells(struct kt_canvas *c, int x, int y, const struct kt_cell *from, int count);
/* Like kt_spans, with optional byte lengths for borrowed UTF-8 slices. */
int kt_spans_bytes(struct kt_canvas *c, struct kt_rect r, const struct kt_span *spans, const size_t *lengths,
                   size_t count);
/* Decodes one scalar and returns the bytes it took; an invalid byte is '?'. */
size_t kt_next_scalar(const char *text, size_t remaining, uint32_t *cp);

/* Allocation-free buffered byte sink used by output, presenter, and runtime.
 * If `file` is non-NULL, full buffers flush to `file`. Otherwise `grow` is
 * called to expand `data` backed by caller/runtime storage. */
struct kt_sink {
    char *data;
    size_t length, capacity;
    FILE *file;
    bool (*grow)(void *context, char **data, size_t *capacity, size_t needed);
    void *context;
    bool error;
};

void kt_sink_init_file(struct kt_sink *sink, char *buffer, size_t capacity, FILE *file);
void kt_sink_init_grow(struct kt_sink *sink, char *data, size_t capacity,
                       bool (*grow)(void *context, char **data, size_t *capacity, size_t needed),
                       void *context);
bool kt_sink_reserve(struct kt_sink *sink, size_t extra);
bool kt_sink_bytes(struct kt_sink *sink, const char *bytes, size_t length);
bool kt_sink_str(struct kt_sink *sink, const char *text);
bool kt_sink_uint(struct kt_sink *sink, unsigned value);
bool kt_sink_cup(struct kt_sink *sink, int row1, int col1);
bool kt_sink_flush(struct kt_sink *sink);

/* Direct-mapped style resolution cache inside kt_pen. */
#define KT_PEN_CACHE_SIZE 64
struct kt_pen_cache_entry {
    struct kt_style key, value;
    bool valid;
};
struct kt_pen_token {
    kt_color color;
    unsigned attrs;
};

/* The terminal's rendition while cells are being written. `known` is false
 * until the first sequence, which then starts from a reset. `seen` and
 * `shown` remember the last style resolved, while `tokens` holds all theme
 * tokens resolved once per frame and `cache` caches composite styles. */
struct kt_pen {
    const struct kt_paint *paint;
    struct kt_style now, seen, shown;
    bool known, cached, has_tokens;
    struct kt_pen_token tokens[KT_TOKEN_COUNT];
    struct kt_pen_cache_entry cache[KT_PEN_CACHE_SIZE];
};
void kt_pen_begin(struct kt_pen *pen, const struct kt_paint *paint, bool known);
bool kt_pen_row_sink(struct kt_pen *pen, const struct kt_canvas *canvas, int row, struct kt_sink *sink);
bool kt_pen_end_sink(struct kt_pen *pen, struct kt_sink *sink);
/* Writes one row's cells, changing the rendition as their styles require. */
bool kt_pen_row(struct kt_pen *pen, const struct kt_canvas *canvas, int row, FILE *output);
/* Returns the terminal to its default rendition if the pen left it. */
bool kt_pen_end(struct kt_pen *pen, FILE *output);
/* Internal presenter writing directly to a kt_sink. */
bool kt_present_sink(struct kt_presenter *p, const struct kt_canvas *c, struct kt_sink *sink,
                     const struct kt_paint *paint);

#endif
