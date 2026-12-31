/* hexview: a binary and ELF hex inspector built with kettle.
 *
 * Uses kt_statusbar_view, kt_hexview (with hex/ASCII search, goto offset,
 * endianness toggle, mouse selection), kt_kv_view inspector sidebar
 * (with ELF64/ELF32 header detection), kt_cmd_clipboard, kt_toasts, and
 * kt_help.
 *
 *   hexview [--demo] [FILE] */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "components.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HV_APP_MAX_FILE (1024U * 1024U)

enum { HV_TOAST_TAG = 1 };
enum { HV_ACT_COPY, HV_ACT_THEME, HV_ACT_QUIT, HV_ACTIONS };

static const struct kt_theme *const hv_themes[] = {&kt_theme_dark, &kt_theme_light, &kt_theme_terminal};
#define HV_THEMES (sizeof(hv_themes) / sizeof(hv_themes[0]))

/* Embedded 128-byte sample ELF64 header + .rodata payload for --demo. */
static const uint8_t hv_sample_elf[128] = {
    0x7f, 'E',  'L',  'F',  0x02, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x3e, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x10, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x38, 0x00, 0x01, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00,
    'k',  'e',  't',  't',  'l',  'e',  '-',  'h',  'e',  'x',  'v',  'i',  'e',  'w',  0x00, 0x00,
    0xde, 0xad, 0xbe, 0xef, 0xca, 0xfe, 0xba, 0xbe, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

struct hv_app_model {
    char name[64];
    uint8_t *owned_buf;
    const uint8_t *data;
    size_t length;
    size_t theme;
    struct kt_hexview hv;
    struct kt_toasts toasts;
    struct kt_help help;
    struct kt_binding keys[HV_ACTIONS];
    struct kt_keymap_state chord;
    int width, height;
};

static const struct kt_binding hv_app_keys[HV_ACTIONS] = {
    {"hv.copy", "copy", HV_ACT_COPY, 1, {{{{'c', 0}}, 1}}, 1, 0, "Hex", 2},
    {"hv.theme", "theme", HV_ACT_THEME, 1, {{{{'t', 0}}, 1}}, 1, 0, "View", 1},
    {"hv.quit", "quit", HV_ACT_QUIT, 1, {{{{'q', 0}}, 1}}, 1, 0, "View", 3},
};

static void hv_free_buf(struct hv_app_model *m) {
    free(m->owned_buf);
    m->owned_buf = NULL;
}

static bool hv_load_file(struct hv_app_model *m, const char *path) {
    FILE *fp = fopen(path, "rb");
    long sz;
    size_t got;
    const char *base;
    if (!fp) return false;
    if (fseek(fp, 0, SEEK_END) != 0 || (sz = ftell(fp)) < 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return false;
    }
    if ((size_t)sz > HV_APP_MAX_FILE) sz = (long)HV_APP_MAX_FILE;
    m->owned_buf = malloc(sz > 0 ? (size_t)sz : 1);
    if (!m->owned_buf) { fclose(fp); return false; }
    got = sz > 0 ? fread(m->owned_buf, 1, (size_t)sz, fp) : 0;
    fclose(fp);
    m->data = m->owned_buf;
    m->length = got;
    base = strrchr(path, '/');
    snprintf(m->name, sizeof(m->name), "%s", base ? base + 1 : path);
    return true;
}

static uint64_t hv_app_read_u(const uint8_t *p, int n, bool be) {
    uint64_t v = 0;
    int i;
    if (be) {
        for (i = 0; i < n; i++) v = (v << 8) | p[i];
    } else {
        for (i = n - 1; i >= 0; i--) v = (v << 8) | p[i];
    }
    return v;
}

static void hv_layout(const struct hv_app_model *m, struct kt_rect *top_bar,
                      struct kt_rect *hex_area, struct kt_rect *side_area,
                      struct kt_rect *footer) {
    struct kt_rect rem = {0, 0, m->width > 0 ? m->width : 120, m->height > 0 ? m->height : 24};
    *top_bar = kt_rect_cut(rem, KT_SIDE_TOP, 1, &rem);
    *footer = kt_rect_cut(rem, KT_SIDE_BOTTOM, 1, &rem);
    if (rem.width >= 100) {
        struct kt_constraint cols[2] = {KT_FLEX(1), KT_FIXED(34)};
        struct kt_rect parts[2];
        kt_rect_columns(rem, 1, cols, 2, parts);
        *hex_area = parts[0];
        *side_area = parts[1];
    } else {
        *hex_area = rem;
        *side_area = (struct kt_rect){0, 0, 0, 0};
    }
}

static void hv_refresh_help(struct hv_app_model *m) {
    struct kt_help_source sources[2];
    sources[0].bindings = m->hv.keys;
    sources[0].count = KT_HEXVIEW_ACTIONS;
    sources[0].scope = kt_hexview_scope(&m->hv);
    sources[1].bindings = m->keys;
    sources[1].count = HV_ACTIONS;
    sources[1].scope = 1;
    kt_help_set(&m->help, sources, 2);
}

static void hv_app_init(void *model, struct kt_cmds *cmds) {
    struct hv_app_model *m = model;
    (void)cmds;
    memcpy(m->keys, hv_app_keys, sizeof(hv_app_keys));
    if (!m->data) {
        m->data = hv_sample_elf;
        m->length = sizeof(hv_sample_elf);
        snprintf(m->name, sizeof(m->name), "sample.elf");
    }
    kt_hexview_init(&m->hv);
    kt_hexview_set(&m->hv, m->data, m->length);
    kt_toasts_init(&m->toasts, HV_TOAST_TAG);
    kt_help_init(&m->help);
    hv_refresh_help(m);
}

static bool hv_app_update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct hv_app_model *m = model;
    struct kt_rect top_bar, hex_area, side_area, footer;
    if (msg->type == KT_MSG_RESIZE) {
        m->width = msg->u.resize.columns;
        m->height = msg->u.resize.rows;
        hv_layout(m, &top_bar, &hex_area, &side_area, &footer);
        kt_hexview_place(&m->hv, hex_area);
        kt_toasts_place(&m->toasts, (struct kt_rect){0, 0, m->width, m->height - 1});
        return true;
    }
    if (kt_toasts_update(&m->toasts, msg, cmds) != KT_TOASTS_IGNORED) return true;
    /* Route app keys only when hexview isn't actively typing into search/goto prompt. */
    if (!(m->hv.searching || m->hv.jumping) && msg->type == KT_MSG_KEY) {
        const struct kt_binding *matched = NULL;
        if (kt_bindings_feed(m->keys, HV_ACTIONS, &m->chord, 1, &msg->u.event, &matched) == KT_KEY_ACTION && matched) {
            switch (matched->action) {
            case HV_ACT_COPY:
                if (m->data && m->hv.cursor < m->length) {
                    char clip[64];
                    snprintf(clip, sizeof(clip), "0x%zx: 0x%02x", m->hv.cursor, (unsigned)m->data[m->hv.cursor]);
                    kt_cmd_clipboard(cmds, clip, strlen(clip));
                    kt_toasts_push(&m->toasts, cmds, KT_TOAST_SUCCESS, "Copied cursor byte");
                }
                return true;
            case HV_ACT_THEME:
                m->theme = (m->theme + 1) % HV_THEMES;
                kt_cmd_theme(cmds, hv_themes[m->theme]);
                return true;
            case HV_ACT_QUIT:
                kt_cmd_quit(cmds, 0);
                return true;
            default:
                break;
            }
        }
    }
    if (kt_hexview_update(&m->hv, msg, cmds) != KT_HEXVIEW_IGNORED) {
        hv_refresh_help(m);
        return true;
    }
    return false;
}

static void hv_draw_inspector(const struct hv_app_model *m, struct kt_canvas *canvas, struct kt_rect side) {
    struct kt_rect inner;
    struct kt_kv_style kvs = kt_kv_default_style();
    struct kt_kv_item items[16];
    size_t n = 0;
    char off_b[48], hex_b[16], dec_b[16], bin_b[16], asc_b[16];
    char u8_b[24], u16_b[32], u32_b[40], u64_b[48];
    char elf_cls[24], elf_end[24], elf_mach[24], elf_entry[32];

    kt_panel(canvas, side, "Inspector");
    inner = kt_box_inner(side, &kt_border_rounded);
    if (inner.width < 4 || inner.height < 1 || !m->data || m->hv.cursor >= m->length) return;

    {
        size_t rem = m->length - m->hv.cursor;
        const uint8_t *p = m->data + m->hv.cursor;
        uint8_t byte = p[0];
        int bit;
        snprintf(off_b, sizeof(off_b), "0x%zx (%zu)", m->hv.cursor, m->hv.cursor);
        snprintf(hex_b, sizeof(hex_b), "0x%02x", (unsigned)byte);
        snprintf(dec_b, sizeof(dec_b), "%u", (unsigned)byte);
        for (bit = 0; bit < 8; bit++) bin_b[bit] = ((byte >> (7 - bit)) & 1) ? '1' : '0';
        bin_b[8] = '\0';
        snprintf(asc_b, sizeof(asc_b), (byte >= 0x20 && byte <= 0x7e) ? "'%c'" : "non-print", (int)byte);

        items[n++] = (struct kt_kv_item){"Cursor", NULL, {0}, true};
        items[n++] = (struct kt_kv_item){"Offset", off_b, KT_INK(KT_COLOR_ACCENT, 0), false};
        items[n++] = (struct kt_kv_item){"Hex", hex_b, {0}, false};
        items[n++] = (struct kt_kv_item){"Dec", dec_b, {0}, false};
        items[n++] = (struct kt_kv_item){"Bin", bin_b, KT_INK(KT_COLOR_MUTED, 0), false};
        items[n++] = (struct kt_kv_item){"ASCII", asc_b, {0}, false};

        items[n++] = (struct kt_kv_item){m->hv.big_endian ? "Integers (BE)" : "Integers (LE)", NULL, {0}, true};
        snprintf(u8_b, sizeof(u8_b), "%u / %d", (unsigned)byte, (int)(signed char)byte);
        items[n++] = (struct kt_kv_item){"u8/i8", u8_b, {0}, false};
        if (rem >= 2) {
            uint16_t u16 = (uint16_t)hv_app_read_u(p, 2, m->hv.big_endian);
            snprintf(u16_b, sizeof(u16_b), "%u / %d", (unsigned)u16, (int)(int16_t)u16);
            items[n++] = (struct kt_kv_item){"u16/i16", u16_b, {0}, false};
        }
        if (rem >= 4) {
            uint32_t u32 = (uint32_t)hv_app_read_u(p, 4, m->hv.big_endian);
            snprintf(u32_b, sizeof(u32_b), "%lu", (unsigned long)u32);
            items[n++] = (struct kt_kv_item){"u32", u32_b, {0}, false};
        }
        if (rem >= 8) {
            uint64_t u64 = hv_app_read_u(p, 8, m->hv.big_endian);
            snprintf(u64_b, sizeof(u64_b), "%llu", (unsigned long long)u64);
            items[n++] = (struct kt_kv_item){"u64", u64_b, {0}, false};
        }

        if (m->length >= 20 && memcmp(m->data, "\x7f" "ELF", 4) == 0) {
            bool is64 = m->data[4] == 2;
            bool elf_be = m->data[5] == 2;
            uint16_t mach = (uint16_t)hv_app_read_u(m->data + 18, 2, elf_be);
            items[n++] = (struct kt_kv_item){"Format", NULL, {0}, true};
            snprintf(elf_cls, sizeof(elf_cls), "ELF%s", is64 ? "64" : "32");
            snprintf(elf_end, sizeof(elf_end), "%s", elf_be ? "big-endian" : "little-endian");
            snprintf(elf_mach, sizeof(elf_mach), "0x%x%s", (unsigned)mach, mach == 0x3e ? " (x86_64)" : "");
            items[n++] = (struct kt_kv_item){"Magic", elf_cls, KT_INK(KT_COLOR_SUCCESS, KT_BOLD), false};
            items[n++] = (struct kt_kv_item){"Order", elf_end, {0}, false};
            items[n++] = (struct kt_kv_item){"Machine", elf_mach, {0}, false};
            if (is64 && m->length >= 32) {
                uint64_t entry = hv_app_read_u(m->data + 24, 8, elf_be);
                snprintf(elf_entry, sizeof(elf_entry), "0x%llx", (unsigned long long)entry);
                items[n++] = (struct kt_kv_item){"Entry", elf_entry, KT_INK(KT_COLOR_INFO, 0), false};
            }
        }
    }

    (void)kt_kv_view(canvas, inner, items, n, 10, 0, &kvs);
}

static void hv_app_view(const void *model, struct kt_frame *frame) {
    const struct hv_app_model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    struct kt_rect top_bar, hex_area, side_area, footer;
    char len_buf[32], cur_buf[32];

    hv_layout(m, &top_bar, &hex_area, &side_area, &footer);
    kt_clear(canvas, KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SURFACE, 0));

    snprintf(len_buf, sizeof(len_buf), "%zu B", m->length);
    snprintf(cur_buf, sizeof(cur_buf), "0x%zx", m->hv.cursor);
    {
        struct kt_status_segment segs[5] = {
            {"hexview", KT_STYLE(KT_COLOR_ON_ACCENT, KT_COLOR_ACCENT, KT_BOLD), KT_STATUS_LEFT, 1},
            {m->name, KT_INK(KT_COLOR_TEXT, 0), KT_STATUS_LEFT, 1},
            {len_buf, KT_INK(KT_COLOR_MUTED, 0), KT_STATUS_CENTER, 1},
            {m->hv.big_endian ? "BE" : "LE", KT_INK(KT_COLOR_INFO, KT_BOLD), KT_STATUS_RIGHT, 1},
            {cur_buf, KT_INK(KT_COLOR_ACCENT, 0), KT_STATUS_RIGHT, 1},
        };
        kt_statusbar_view(canvas, top_bar, segs, 5, KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SUNKEN, 0), "│");
    }

    kt_hexview_view(&m->hv, canvas, hex_area);
    if (side_area.width > 0) hv_draw_inspector(m, canvas, side_area);
    kt_help_view(&m->help, canvas, footer);
    kt_toasts_view(&m->toasts, canvas, (struct kt_rect){0, 0, m->width, m->height - 1});
}

static const struct kt_app hv_app = {hv_app_init, hv_app_update, hv_app_view};

int main(int argc, char **argv) {
    static struct hv_app_model model;
    struct kt_options options = {0};
    struct kt_program *program;
    const char *path = NULL;
    int status, i;
    memset(&model, 0, sizeof(model));
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--demo") == 0) path = NULL;
        else path = argv[i];
    }
    if (path) {
        if (!hv_load_file(&model, path)) {
            fprintf(stderr, "hexview: could not open %s\n", path);
            return 1;
        }
    }
    options.alt_screen = true;
    options.mouse = true;
    options.theme = hv_themes[0];
    program = kt_program_new(&hv_app, &model, &options);
    if (!program) { hv_free_buf(&model); return 1; }
    status = kt_program_run(program);
    kt_program_free(program);
    hv_free_buf(&model);
    if (status < 0) fputs("hexview needs an interactive terminal\n", stderr);
    return status < 0 ? 1 : status;
}
