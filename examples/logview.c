/* logview: a structured log viewer built with kettle.
 *
 * Uses kt_statusbar_view, kt_sparkline, kt_viewport (with search, follow,
 * wrap, level-colored spans), kt_cmd_clipboard, kt_toasts, and kt_help.
 *
 *   logview [--demo] [FILE] */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "components.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LV_MAX_LINES 1024
#define LV_BUCKETS 24

enum lv_level { LV_DEBUG, LV_INFO, LV_WARN, LV_ERROR };
enum { LV_TICK = 1, LV_TOAST_TAG };
enum {
    LV_ACT_LVL_ALL, LV_ACT_LVL_INFO, LV_ACT_LVL_WARN, LV_ACT_LVL_ERR,
    LV_ACT_FOLLOW, LV_ACT_WRAP, LV_ACT_STREAM, LV_ACT_COPY, LV_ACT_THEME, LV_ACT_QUIT,
    LV_ACTIONS
};

static const struct kt_theme *const lv_themes[] = {&kt_theme_dark, &kt_theme_light, &kt_theme_terminal};
#define LV_THEMES (sizeof(lv_themes) / sizeof(lv_themes[0]))

struct lv_entry {
    enum lv_level level;
    char *text;
};

struct lv_model {
    char source[64];
    bool streaming, own_lines;
    enum lv_level min_level;
    size_t theme, tick;
    struct lv_entry entries[LV_MAX_LINES];
    size_t entry_count;
    size_t filtered[LV_MAX_LINES];
    size_t filtered_count;
    double activity[LV_BUCKETS];
    size_t bucket_count;
    struct kt_viewport vp;
    struct kt_toasts toasts;
    struct kt_help help;
    struct kt_binding keys[LV_ACTIONS];
    struct kt_keymap_state chord;
    int width, height;
};

static const struct kt_binding lv_keys[LV_ACTIONS] = {
    {"log.all", "all", LV_ACT_LVL_ALL, 1, {{{{'1', 0}}, 1}}, 1, 0, "Filter", 2},
    {"log.info", "info+", LV_ACT_LVL_INFO, 1, {{{{'2', 0}}, 1}}, 1, 0, "Filter", 1},
    {"log.warn", "warn+", LV_ACT_LVL_WARN, 1, {{{{'3', 0}}, 1}}, 1, 0, "Filter", 1},
    {"log.error", "error", LV_ACT_LVL_ERR, 1, {{{{'4', 0}}, 1}}, 1, 0, "Filter", 2},
    {"log.follow", "follow", LV_ACT_FOLLOW, 1, {{{{'f', 0}}, 1}}, 1, 0, "View", 2},
    {"log.wrap", "wrap", LV_ACT_WRAP, 1, {{{{'w', 0}}, 1}}, 1, 0, "View", 1},
    {"log.stream", "stream", LV_ACT_STREAM, 1, {{{{'a', 0}}, 1}}, 1, 0, "View", 1},
    {"log.copy", "copy", LV_ACT_COPY, 1, {{{{'c', 0}}, 1}}, 1, 0, "View", 2},
    {"log.theme", "theme", LV_ACT_THEME, 1, {{{{'t', 0}}, 1}}, 1, 0, "View", 1},
    {"log.quit", "quit", LV_ACT_QUIT, 1, {{{{'q', 0}}, 1}}, 1, 0, "View", 3},
};

static enum lv_level lv_detect_level(const char *s) {
    if (strstr(s, "ERROR") || strstr(s, "FATAL")) return LV_ERROR;
    if (strstr(s, "WARN")) return LV_WARN;
    if (strstr(s, "DEBUG")) return LV_DEBUG;
    return LV_INFO;
}

static const char *lv_level_name(enum lv_level lvl) {
    switch (lvl) {
    case LV_DEBUG: return "ALL";
    case LV_INFO:  return "INFO+";
    case LV_WARN:  return "WARN+";
    case LV_ERROR: return "ERROR";
    default:       return "ALL";
    }
}

static void lv_free_entries(struct lv_model *m) {
    size_t i;
    if (!m->own_lines) return;
    for (i = 0; i < m->entry_count; i++) {
        free(m->entries[i].text);
        m->entries[i].text = NULL;
    }
    m->entry_count = 0;
}

static void lv_add_line(struct lv_model *m, enum lv_level lvl, const char *text) {
    size_t len;
    char *copy;
    if (m->entry_count >= LV_MAX_LINES) return;
    len = strlen(text);
    copy = malloc(len + 1);
    if (!copy) return;
    memcpy(copy, text, len + 1);
    m->entries[m->entry_count].level = lvl;
    m->entries[m->entry_count].text = copy;
    m->entry_count++;
    m->own_lines = true;
}

static void lv_refilter(struct lv_model *m) {
    size_t i;
    m->filtered_count = 0;
    for (i = 0; i < m->entry_count; i++) {
        if (m->entries[i].level >= m->min_level) {
            m->filtered[m->filtered_count++] = i;
        }
    }
    kt_viewport_set_count(&m->vp, m->filtered_count);
}

static void lv_seed_demo(struct lv_model *m) {
    static const char *const samples[] = {
        "12:00:01.102 INFO  [boot] starting kettle-httpd v0.4.2",
        "12:00:01.145 DEBUG [cfg] loaded 14 routes from /etc/httpd.conf",
        "12:00:01.210 INFO  [db] connected pool size=16 latency=1.2ms",
        "12:00:02.004 INFO  [http] GET /api/health 200 0.4ms",
        "12:00:02.410 WARN  [cache] miss ratio exceeded threshold (0.42)",
        "12:00:03.118 INFO  [http] POST /api/jobs 201 12.6ms",
        "12:00:03.890 ERROR [worker] job 441 timeout after 5000ms",
        "12:00:04.012 DEBUG [gc] swept 128 expired sessions",
        "12:00:04.555 WARN  [db] slow query 184ms SELECT * FROM events",
        "12:00:05.102 INFO  [http] GET /metrics 200 1.8ms",
        "12:00:05.771 ERROR [tls] handshake failed peer=192.0.2.14",
        "12:00:06.200 INFO  [worker] job 442 completed ok",
    };
    size_t i;
    snprintf(m->source, sizeof(m->source), "demo-stream");
    for (i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
        lv_add_line(m, lv_detect_level(samples[i]), samples[i]);
    }
    m->bucket_count = 12;
    for (i = 0; i < m->bucket_count; i++) {
        m->activity[i] = (double)((i * 3 + 2) % 9 + 1);
    }
}

static bool lv_load_file(struct lv_model *m, const char *path) {
    FILE *fp = fopen(path, "r");
    char line[512];
    const char *base;
    size_t i;
    if (!fp) return false;
    base = strrchr(path, '/');
    snprintf(m->source, sizeof(m->source), "%s", base ? base + 1 : path);
    while (fgets(line, sizeof(line), fp) && m->entry_count < LV_MAX_LINES) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        lv_add_line(m, lv_detect_level(line), line);
    }
    fclose(fp);
    m->bucket_count = LV_BUCKETS;
    for (i = 0; i < m->bucket_count; i++) m->activity[i] = 0.0;
    for (i = 0; i < m->entry_count; i++) {
        size_t b = (i * LV_BUCKETS) / (m->entry_count ? m->entry_count : 1);
        if (b >= LV_BUCKETS) b = LV_BUCKETS - 1;
        m->activity[b] += m->entries[i].level >= LV_WARN ? 3.0 : 1.0;
    }
    return true;
}

static size_t lv_line_cb(void *context, size_t index, struct kt_span *spans, size_t capacity) {
    const struct lv_model *m = context;
    const struct lv_entry *e;
    struct kt_style st;
    if (index >= m->filtered_count || capacity < 1) return 0;
    e = &m->entries[m->filtered[index]];
    switch (e->level) {
    case LV_DEBUG: st = KT_INK(KT_COLOR_MUTED, 0); break;
    case LV_INFO:  st = KT_INK(KT_COLOR_INFO, 0); break;
    case LV_WARN:  st = KT_INK(KT_COLOR_WARNING, 0); break;
    case LV_ERROR: st = KT_INK(KT_COLOR_DANGER, KT_BOLD); break;
    default:       st = KT_INK(KT_COLOR_TEXT, 0); break;
    }
    spans[0].text = e->text ? e->text : "";
    spans[0].style = st;
    return 1;
}

static void lv_layout(const struct lv_model *m, struct kt_rect *top_bar,
                      struct kt_rect *spark_row, struct kt_rect *vp_area,
                      struct kt_rect *footer) {
    struct kt_rect rem = {0, 0, m->width > 0 ? m->width : 100, m->height > 0 ? m->height : 24};
    *top_bar = kt_rect_cut(rem, KT_SIDE_TOP, 1, &rem);
    *spark_row = kt_rect_cut(rem, KT_SIDE_TOP, 1, &rem);
    *footer = kt_rect_cut(rem, KT_SIDE_BOTTOM, 1, &rem);
    *vp_area = rem;
}

static void lv_refresh_help(struct lv_model *m) {
    struct kt_help_source sources[2];
    sources[0].bindings = m->vp.keys;
    sources[0].count = KT_VIEWPORT_ACTIONS;
    sources[0].scope = kt_viewport_scope(&m->vp);
    sources[1].bindings = m->keys;
    sources[1].count = LV_ACTIONS;
    sources[1].scope = 1;
    kt_help_set(&m->help, sources, 2);
}

static void lv_init(void *model, struct kt_cmds *cmds) {
    struct lv_model *m = model;
    memcpy(m->keys, lv_keys, sizeof(lv_keys));
    if (m->entry_count == 0) lv_seed_demo(m);
    kt_viewport_init(&m->vp, lv_line_cb, m, 0);
    m->vp.searchable = true;
    m->vp.follow = true;
    m->vp.scrollbar = true;
    lv_refilter(m);
    kt_toasts_init(&m->toasts, LV_TOAST_TAG);
    kt_help_init(&m->help);
    lv_refresh_help(m);
    if (m->streaming) (void)kt_cmd_timer(cmds, LV_TICK, 1000, 1000);
}

static bool lv_update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct lv_model *m = model;
    struct kt_rect top_bar, spark_row, vp_area, footer;
    if (msg->type == KT_MSG_RESIZE) {
        m->width = msg->u.resize.columns;
        m->height = msg->u.resize.rows;
        lv_layout(m, &top_bar, &spark_row, &vp_area, &footer);
        kt_viewport_place(&m->vp, vp_area);
        kt_toasts_place(&m->toasts, (struct kt_rect){0, 0, m->width, m->height - 1});
        return true;
    }
    if (kt_toasts_update(&m->toasts, msg, cmds) != KT_TOASTS_IGNORED) return true;
    if (msg->type == KT_MSG_TIMER && msg->tag == LV_TICK && m->streaming) {
        char buf[128];
        enum lv_level lvl = (m->tick % 5 == 0) ? LV_ERROR : (m->tick % 3 == 0 ? LV_WARN : LV_INFO);
        snprintf(buf, sizeof(buf), "12:01:%02u.000 %-5s [live] event seq=%u",
                 (unsigned)(m->tick % 60),
                 lvl == LV_ERROR ? "ERROR" : (lvl == LV_WARN ? "WARN" : "INFO"),
                 (unsigned)m->tick);
        m->tick++;
        lv_add_line(m, lvl, buf);
        if (m->bucket_count < LV_BUCKETS) {
            m->activity[m->bucket_count++] = lvl >= LV_WARN ? 8.0 : 3.0;
        } else {
            memmove(m->activity, m->activity + 1, (LV_BUCKETS - 1) * sizeof(double));
            m->activity[LV_BUCKETS - 1] = lvl >= LV_WARN ? 8.0 : 3.0;
        }
        lv_refilter(m);
        return true;
    }
    if (kt_viewport_update(&m->vp, msg, cmds) != KT_VIEWPORT_IGNORED) {
        lv_refresh_help(m);
        return true;
    }
    if (msg->type == KT_MSG_KEY) {
        const struct kt_binding *matched = NULL;
        if (kt_bindings_feed(m->keys, LV_ACTIONS, &m->chord, 1, &msg->u.event, &matched) == KT_KEY_ACTION && matched) {
            switch (matched->action) {
            case LV_ACT_LVL_ALL:  m->min_level = LV_DEBUG; lv_refilter(m); return true;
            case LV_ACT_LVL_INFO: m->min_level = LV_INFO;  lv_refilter(m); return true;
            case LV_ACT_LVL_WARN: m->min_level = LV_WARN;  lv_refilter(m); return true;
            case LV_ACT_LVL_ERR:  m->min_level = LV_ERROR; lv_refilter(m); return true;
            case LV_ACT_FOLLOW:
                m->vp.follow = !m->vp.follow;
                if (m->vp.follow) kt_viewport_bottom(&m->vp);
                return true;
            case LV_ACT_WRAP:
                m->vp.wrap = !m->vp.wrap;
                return true;
            case LV_ACT_STREAM:
                m->streaming = !m->streaming;
                if (m->streaming) (void)kt_cmd_timer(cmds, LV_TICK, 1000, 1000);
                return true;
            case LV_ACT_COPY:
                if (m->vp.top < m->filtered_count) {
                    const char *line = m->entries[m->filtered[m->vp.top]].text;
                    if (line) kt_cmd_clipboard(cmds, line, strlen(line));
                    kt_toasts_push(&m->toasts, cmds, KT_TOAST_SUCCESS, "Copied line to clipboard");
                }
                return true;
            case LV_ACT_THEME:
                m->theme = (m->theme + 1) % LV_THEMES;
                kt_cmd_theme(cmds, lv_themes[m->theme]);
                return true;
            case LV_ACT_QUIT:
                kt_cmd_quit(cmds, 0);
                return true;
            default:
                break;
            }
        }
    }
    return false;
}

static void lv_view(const void *model, struct kt_frame *frame) {
    const struct lv_model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    struct kt_rect top_bar, spark_row, vp_area, footer;
    char count_buf[48], stats_buf[80];
    size_t i, n_err = 0, n_warn = 0;

    lv_layout(m, &top_bar, &spark_row, &vp_area, &footer);
    kt_clear(canvas, KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SURFACE, 0));

    for (i = 0; i < m->entry_count; i++) {
        if (m->entries[i].level == LV_ERROR) n_err++;
        else if (m->entries[i].level == LV_WARN) n_warn++;
    }
    snprintf(count_buf, sizeof(count_buf), "%zu/%zu", m->filtered_count, m->entry_count);
    {
        struct kt_status_segment segs[5] = {
            {"logview", KT_STYLE(KT_COLOR_ON_ACCENT, KT_COLOR_ACCENT, KT_BOLD), KT_STATUS_LEFT, 1},
            {m->source, KT_INK(KT_COLOR_TEXT, 0), KT_STATUS_LEFT, 1},
            {lv_level_name(m->min_level), KT_INK(KT_COLOR_INFO, KT_BOLD), KT_STATUS_CENTER, 1},
            {m->vp.follow ? "FOLLOW" : "PAUSED", KT_INK(m->vp.follow ? KT_COLOR_SUCCESS : KT_COLOR_WARNING, 0), KT_STATUS_RIGHT, 1},
            {count_buf, KT_INK(KT_COLOR_MUTED, 0), KT_STATUS_RIGHT, 1},
        };
        kt_statusbar_view(canvas, top_bar, segs, 5, KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SUNKEN, 0), "│");
    }

    snprintf(stats_buf, sizeof(stats_buf), " activity: %zu warn  %zu err  %s",
             n_warn, n_err, m->vp.wrap ? "[wrap]" : "[clip]");
    kt_fill(canvas, spark_row, KT_STYLE(KT_COLOR_MUTED, KT_COLOR_RAISED, 0));
    if (spark_row.width > LV_BUCKETS + 4) {
        kt_sparkline(canvas, (struct kt_rect){spark_row.x + 1, spark_row.y, LV_BUCKETS, 1},
                     m->activity, NULL, m->bucket_count, 0.0, 0.0, KT_INK(KT_COLOR_ACCENT, 0));
        (void)kt_text_aligned(canvas,
                              (struct kt_rect){spark_row.x + LV_BUCKETS + 2, spark_row.y,
                                               spark_row.width - LV_BUCKETS - 2, 1},
                              stats_buf, KT_ALIGN_LEFT, KT_INK(KT_COLOR_MUTED, 0));
    }

    kt_viewport_view(&m->vp, canvas, vp_area);
    kt_help_view(&m->help, canvas, footer);
    kt_toasts_view(&m->toasts, canvas, (struct kt_rect){0, 0, m->width, m->height - 1});
}

static const struct kt_app lv_app = {lv_init, lv_update, lv_view};

int main(int argc, char **argv) {
    static struct lv_model model;
    struct kt_options options = {0};
    struct kt_program *program;
    const char *path = NULL;
    int status, i;
    memset(&model, 0, sizeof(model));
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--demo") == 0) model.streaming = true;
        else path = argv[i];
    }
    if (path) {
        if (!lv_load_file(&model, path)) {
            fprintf(stderr, "logview: could not open %s\n", path);
            return 1;
        }
    } else {
        model.streaming = true;
    }
    options.alt_screen = true;
    options.mouse = true;
    options.theme = lv_themes[0];
    program = kt_program_new(&lv_app, &model, &options);
    if (!program) { lv_free_entries(&model); return 1; }
    status = kt_program_run(program);
    kt_program_free(program);
    lv_free_entries(&model);
    if (status < 0) fputs("logview needs an interactive terminal\n", stderr);
    return status < 0 ? 1 : status;
}
