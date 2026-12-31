#include "kettle/component_internal.h"
#include "test_kettle_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VIEW_W 120
#define VIEW_H 24
static struct kt_cell view_cells[VIEW_W * VIEW_H];
static struct kt_canvas view_canvas;

static void blank(int w, int h, bool unicode) {
    CHECK(kt_init(&view_canvas, view_cells, sizeof(view_cells) / sizeof(view_cells[0]), w, h, unicode));
    kt_clear(&view_canvas, KT_BASE);
}

static const char *row(int y) { return canvas_row(&view_canvas, y); }
static const struct kt_cell *cell(int x, int y) { return &view_canvas.cells[y * view_canvas.stride + x]; }

static struct kt_msg key_msg(uint32_t code, unsigned mods) {
    struct kt_msg msg;
    memset(&msg, 0, sizeof(msg));
    msg.type = KT_MSG_KEY;
    msg.u.event.type = KT_KEY;
    msg.u.event.key = code;
    msg.u.event.mods = mods;
    return msg;
}

static struct kt_msg mouse_msg(int x, int y, unsigned button) {
    struct kt_msg msg;
    memset(&msg, 0, sizeof(msg));
    msg.type = KT_MSG_MOUSE;
    msg.u.event.type = KT_MOUSE;
    msg.u.event.x = x;
    msg.u.event.y = y;
    msg.u.event.button = button;
    return msg;
}

/* ---- treeview ----------------------------------------------------------- */

static void test_treeview_basic_and_nav(void) {
    struct kt_tree_node nodes[] = {
        {"root", 0, 0, true, {0}},
        {"src", 1, 1, false, {0}},
        {"main.c", 2, 2, true, {0}},
        {"util.c", 3, 2, true, {0}},
        {"README.md", 4, 1, true, {0}},
    };
    struct kt_treeview tv;
    struct kt_keymap km;
    char err[128];
    struct kt_msg m;

    /* Empty tree is valid. */
    CHECK(kt_treeview_init(&tv, NULL, 0));
    CHECK(kt_treeview_selected(&tv) == KT_NONE);
    blank(40, 6, true);
    kt_treeview_view(&tv, &view_canvas, (struct kt_rect){0, 0, 40, 6});
    CHECK(strstr(row(0), "No entries") != NULL);

    /* Populated tree. */
    CHECK(kt_treeview_init(&tv, nodes, sizeof(nodes) / sizeof(nodes[0])));
    km = kt_treeview_keymap(&tv);
    CHECK(kt_keymap_check(&km, err, sizeof(err)));
    tv.status_line = true;
    kt_treeview_place(&tv, (struct kt_rect){0, 0, 40, 8});
    CHECK(kt_treeview_selected(&tv) == 0);

    /* Unicode guides & chevrons. */
    blank(40, 8, true);
    kt_treeview_view(&tv, &view_canvas, (struct kt_rect){0, 0, 40, 8});
    CHECK(strstr(row(0), "root") != NULL);
    CHECK(strstr(row(0), "\xe2\x96\xbe") != NULL); /* ▾ */
    CHECK(strstr(row(1), "src") != NULL);
    CHECK(strstr(row(1), "\xe2\x94\x9c") != NULL); /* ├ */
    CHECK(strstr(row(1), "\xe2\x96\xb8") != NULL); /* ▸ */
    CHECK(strstr(row(2), "README.md") != NULL);
    CHECK(strstr(row(2), "\xe2\x94\x94") != NULL); /* └ */
    CHECK(strstr(row(7), "1/3") != NULL);

    /* ASCII mode. */
    blank(40, 8, false);
    kt_treeview_view(&tv, &view_canvas, (struct kt_rect){0, 0, 40, 8});
    CHECK(strchr(row(0), 'v') != NULL);
    CHECK(strchr(row(1), '+') != NULL);
    CHECK(strchr(row(1), '>') != NULL);
    CHECK(strchr(row(2), '`') != NULL);

    /* Navigation and expand/collapse/toggle. */
    m = key_msg('j', 0);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_MOVED);
    CHECK(kt_treeview_selected(&tv) == 1); /* src (collapsed) */
    m = key_msg('l', 0);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_TOGGLED);
    CHECK(nodes[1].expanded == true);
    m = key_msg('l', 0); /* already expanded -> move to first child */
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_MOVED);
    CHECK(kt_treeview_selected(&tv) == 2); /* main.c */
    m = key_msg(KT_KEY_ENTER, 0);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_CHOSEN);
    m = key_msg('h', 0); /* collapse on leaf -> jump to parent */
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_MOVED);
    CHECK(kt_treeview_selected(&tv) == 1);
    m = key_msg(' ', 0); /* toggle collapse */
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_TOGGLED);
    CHECK(nodes[1].expanded == false);

    /* Mouse click: select README.md at row 2, then click again to choose leaf. */
    m = mouse_msg(5, 2, 0);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_MOVED);
    CHECK(kt_treeview_selected(&tv) == 4);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_CHOSEN);
    CHECK(kt_treeview_node(&tv, 4)->value == 4);
    CHECK(kt_treeview_node(&tv, 99) == NULL);

    /* Mouse click on collapsed branch twice toggles it. */
    m = mouse_msg(5, 1, 0);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_MOVED);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_TOGGLED);
    CHECK(nodes[1].expanded == true);

    /* Mouse wheel scroll when taller than viewport. */
    kt_treeview_place(&tv, (struct kt_rect){0, 0, 40, 2});
    tv.top = 0;
    m = mouse_msg(2, 0, 65); /* wheel down */
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_HANDLED);
    CHECK(tv.top > 0);
}

static void test_treeview_fuzzy_filter(void) {
    struct kt_tree_node nodes[] = {
        {"root", 0, 0, true, {0}},
        {"src", 1, 1, false, {0}},       /* collapsed */
        {"secret.c", 2, 2, true, {0}},   /* hidden until filtered */
        {"other.c", 3, 2, true, {0}},
        {"docs", 4, 1, true, {0}},
        {"guide.md", 5, 2, true, {0}},
    };
    bool vis[6];
    struct kt_treeview tv;
    struct kt_msg m;

    CHECK(kt_treeview_init(&tv, nodes, 6));
    kt_treeview_filter_storage(&tv, vis, 6);
    kt_treeview_place(&tv, (struct kt_rect){0, 0, 40, 8});

    /* Programmatic filter surfaces match inside collapsed subtree + keeps ancestors. */
    kt_treeview_set_filter(&tv, "scrt");
    CHECK(vis[0] == true); /* root */
    CHECK(vis[1] == true); /* src */
    CHECK(vis[2] == true); /* secret.c */
    CHECK(vis[3] == false);
    CHECK(vis[4] == false);
    CHECK(vis[5] == false);
    CHECK(kt_treeview_scope(&tv) & KT_TREEVIEW_SCOPE_FILTERED);

    blank(40, 8, true);
    kt_treeview_view(&tv, &view_canvas, (struct kt_rect){0, 0, 40, 8});
    CHECK(strstr(row(0), "root") != NULL);
    CHECK(strstr(row(1), "src") != NULL);
    CHECK(strstr(row(2), "secret.c") != NULL);

    /* Clear via Escape. */
    m = key_msg(KT_KEY_ESCAPE, 0);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_HANDLED);
    CHECK(!(kt_treeview_scope(&tv) & KT_TREEVIEW_SCOPE_FILTERED));

    /* Interactive filter mode: '/', 'g', Enter. */
    m = key_msg('/', 0);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_HANDLED);
    CHECK(tv.filtering == true);
    m = key_msg('g', 0);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_HANDLED);
    m = key_msg(KT_KEY_ENTER, 0);
    CHECK(kt_treeview_update(&tv, &m, NULL) == KT_TREEVIEW_HANDLED);
    CHECK(tv.filtering == false);
    CHECK(vis[5] == true); /* guide.md */
    CHECK(vis[4] == true); /* docs */
    CHECK(vis[0] == true); /* root */
}

/* ---- diff --------------------------------------------------------------- */

static const char *sample_patch =
    "diff --git a/foo.c b/foo.c\n"
    "--- a/foo.c\n"
    "+++ b/foo.c\n"
    "@@ -1,4 +1,4 @@\n"
    " int x = 1;\n"
    "--old_flag;\n"
    "++new_flag;\n"
    " return x;\n"
    "@@ -10,2 +10,3 @@\n"
    " int y = 2;\n"
    "+int z = 3;\n"
    " return y;\n";

static void test_diff_viewer(void) {
    struct kt_diff_line lines[32];
    size_t total, got;
    struct kt_diff d;
    struct kt_keymap km;
    char err[128];
    struct kt_msg m;

    total = kt_diff_parse(sample_patch, strlen(sample_patch), NULL, 0);
    CHECK(total == 12);
    got = kt_diff_parse(sample_patch, strlen(sample_patch), lines, 32);
    CHECK(got == 12);
    CHECK(lines[0].kind == KT_DIFF_HEADER);
    CHECK(lines[1].kind == KT_DIFF_HEADER);
    CHECK(lines[2].kind == KT_DIFF_HEADER);
    CHECK(lines[3].kind == KT_DIFF_HUNK);
    CHECK(lines[3].old_line == 1 && lines[3].new_line == 1);
    CHECK(lines[4].kind == KT_DIFF_CONTEXT);
    CHECK(lines[4].old_line == 1 && lines[4].new_line == 1);
    /* Leading -- and ++ inside a hunk remain DEL/ADD lines, not headers. */
    CHECK(lines[5].kind == KT_DIFF_DEL);
    CHECK(lines[5].old_line == 2);
    CHECK(lines[5].length == strlen("-old_flag;"));
    CHECK(lines[6].kind == KT_DIFF_ADD);
    CHECK(lines[6].new_line == 2);
    CHECK(lines[6].length == strlen("+new_flag;"));
    CHECK(lines[8].kind == KT_DIFF_HUNK);
    CHECK(lines[8].old_line == 10 && lines[8].new_line == 10);

    kt_diff_init(&d);
    km = kt_diff_keymap(&d);
    CHECK(kt_keymap_check(&km, err, sizeof(err)));
    kt_diff_set(&d, lines, got);
    kt_diff_place(&d, (struct kt_rect){0, 0, 80, 10});

    /* Unified rows = 12; Split pairs the 1 DEL + 1 ADD into 1 row => 11 rows. */
    CHECK(kt_diff_rows(&d) == 12);
    d.language = "c";
    blank(80, 12, true);
    kt_diff_view(&d, &view_canvas, (struct kt_rect){0, 0, 80, 12});
    CHECK(strstr(row(3), "@@") != NULL);
    CHECK(strstr(row(5), "-old_flag;") != NULL);
    CHECK(strstr(row(6), "+new_flag;") != NULL);

    /* Hunk jumping. */
    CHECK(kt_diff_next_hunk(&d, 1) == true);
    CHECK(d.top == 3);
    CHECK(kt_diff_next_hunk(&d, 1) == true);
    CHECK(d.top == 8);
    CHECK(kt_diff_next_hunk(&d, -1) == true);
    CHECK(d.top == 3);

    /* Horizontal scroll. */
    m = key_msg('l', 0);
    CHECK(kt_diff_update(&d, &m, NULL) == KT_DIFF_MOVED);
    CHECK(d.left == 4);
    m = key_msg('h', 0);
    CHECK(kt_diff_update(&d, &m, NULL) == KT_DIFF_MOVED);
    CHECK(d.left == 0);

    /* Toggle split mode via 'v'. */
    m = key_msg('v', 0);
    CHECK(kt_diff_update(&d, &m, NULL) == KT_DIFF_HANDLED);
    CHECK(d.mode == KT_DIFF_SPLIT);
    CHECK(kt_diff_rows(&d) == 11);

    blank(80, 12, true);
    kt_diff_view(&d, &view_canvas, (struct kt_rect){0, 0, 80, 12});
    CHECK(strstr(row(5), "-old_flag;") != NULL);
    CHECK(strstr(row(5), "+new_flag;") != NULL);
    CHECK(strstr(row(5), "\xe2\x94\x82") != NULL); /* │ separator */
}

/* ---- hexview ------------------------------------------------------------ */

static void test_hexview(void) {
    uint8_t data[48];
    size_t i;
    struct kt_hexview hv;
    struct kt_keymap km;
    char err[128];
    struct kt_msg m;

    for (i = 0; i < sizeof(data); i++) data[i] = (uint8_t)i;
    data[0] = 0x00;
    data[1] = 0x01;
    data[10] = 'H';
    data[11] = 'i';
    data[20] = 0xde;
    data[21] = 0xad;
    data[22] = 0xbe;
    data[23] = 0xef;
    data[40] = 'H';
    data[41] = 'i';

    kt_hexview_init(&hv);
    km = kt_hexview_keymap(&hv);
    CHECK(kt_keymap_check(&km, err, sizeof(err)));
    kt_hexview_set(&hv, data, sizeof(data));
    kt_hexview_place(&hv, (struct kt_rect){0, 0, 80, 6});

    /* Render check: header, offset, zero-byte dimming, ASCII, inspector. */
    blank(80, 6, true);
    kt_hexview_view(&hv, &view_canvas, (struct kt_rect){0, 0, 80, 6});
    CHECK(strstr(row(0), "OFFSET") != NULL);
    CHECK(strstr(row(0), "ASCII") != NULL);
    CHECK(strstr(row(1), "00000000") != NULL);
    CHECK(strstr(row(1), "Hi") != NULL);
    CHECK(strstr(row(5), "LE 0x0 u8=0 i8=0 u16=256") != NULL);

    /* Endian toggle 'e' flips u16=256 -> u16=1. */
    m = key_msg('e', 0);
    CHECK(kt_hexview_update(&hv, &m, NULL) == KT_HEXVIEW_HANDLED);
    CHECK(hv.big_endian == true);
    blank(80, 6, true);
    kt_hexview_view(&hv, &view_canvas, (struct kt_rect){0, 0, 80, 6});
    CHECK(strstr(row(5), "BE 0x0 u8=0 i8=0 u16=1") != NULL);

    /* Cursor nav. */
    m = key_msg('l', 0);
    CHECK(kt_hexview_update(&hv, &m, NULL) == KT_HEXVIEW_MOVED);
    CHECK(hv.cursor == 1);
    m = key_msg('j', 0);
    CHECK(kt_hexview_update(&hv, &m, NULL) == KT_HEXVIEW_MOVED);
    CHECK(hv.cursor == 17);
    m = key_msg('h', 0);
    CHECK(hv.cursor == 17);
    CHECK(kt_hexview_update(&hv, &m, NULL) == KT_HEXVIEW_MOVED);
    CHECK(hv.cursor == 16);
    m = key_msg('k', 0);
    CHECK(kt_hexview_update(&hv, &m, NULL) == KT_HEXVIEW_MOVED);
    CHECK(hv.cursor == 0);

    /* Goto API and bounds check. */
    CHECK(kt_hexview_goto(&hv, 20) == true);
    CHECK(hv.cursor == 20);
    CHECK(kt_hexview_goto(&hv, 999) == false);

    /* Goto prompt ':'. */
    m = key_msg(':', 0);
    CHECK(kt_hexview_update(&hv, &m, NULL) == KT_HEXVIEW_HANDLED);
    m = key_msg('1', 0);
    (void)kt_hexview_update(&hv, &m, NULL);
    m = key_msg('0', 0);
    (void)kt_hexview_update(&hv, &m, NULL);
    m = key_msg(KT_KEY_ENTER, 0);
    CHECK(kt_hexview_update(&hv, &m, NULL) == KT_HEXVIEW_MOVED);
    CHECK(hv.cursor == 0x10);

    /* Hex search and ASCII search with wrap-around. */
    hv.cursor = 0;
    CHECK(kt_hexview_search(&hv, "hex:de ad", 1) == true);
    CHECK(hv.cursor == 20 && hv.match_length == 2);
    CHECK(kt_hexview_search(&hv, "0xbeef", 1) == true);
    CHECK(hv.cursor == 22 && hv.match_length == 2);
    hv.cursor = 0;
    CHECK(kt_hexview_search(&hv, "Hi", 1) == true);
    CHECK(hv.cursor == 10);
    CHECK(kt_hexview_search(&hv, "Hi", 1) == true);
    CHECK(hv.cursor == 40);
    CHECK(kt_hexview_search(&hv, "Hi", 1) == true); /* wrap */
    CHECK(hv.cursor == 10);
    CHECK(kt_hexview_search(&hv, "Hi", -1) == true); /* wrap backwards */
    CHECK(hv.cursor == 40);
    CHECK(kt_hexview_search(&hv, "NOPE", 1) == false);
    CHECK(hv.match_length == 0);

    /* Mouse click on hex byte 2 (x = 10 + 2*3 = 16, y = 1) and ASCII byte 10. */
    hv.top_row = 0;
    m = mouse_msg(16, 1, 0);
    CHECK(kt_hexview_update(&hv, &m, NULL) == KT_HEXVIEW_MOVED);
    CHECK(hv.cursor == 2);
    /* ASCII starts at 10 + 16*3 + 1 + 1 = 60 for bpr=16. */
    m = mouse_msg(60 + 10, 1, 0);
    CHECK(kt_hexview_update(&hv, &m, NULL) == KT_HEXVIEW_MOVED);
    CHECK(hv.cursor == 10);
}

/* ---- statusbar ---------------------------------------------------------- */

static void test_statusbar(void) {
    struct kt_status_segment segs[] = {
        {"NORMAL", KT_STYLE(KT_COLOR_ON_ACCENT, KT_COLOR_ACCENT, KT_BOLD), KT_STATUS_LEFT, 1},
        {"main.c", KT_INK(KT_COLOR_TEXT, 0), KT_STATUS_LEFT, 1},
        {"center", KT_INK(KT_COLOR_INFO, 0), KT_STATUS_CENTER, 0},
        {"UTF-8", KT_INK(KT_COLOR_MUTED, 0), KT_STATUS_RIGHT, 1},
        {"12:4", KT_INK(KT_COLOR_TEXT, 0), KT_STATUS_RIGHT, 1},
    };
    struct kt_style bg = KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SUNKEN, 0);

    blank(50, 1, true);
    kt_statusbar_view(&view_canvas, (struct kt_rect){0, 0, 50, 1}, segs, 5, bg, "|");
    CHECK(strstr(row(0), " NORMAL ") != NULL);
    CHECK(strstr(row(0), "main.c") != NULL);
    CHECK(strstr(row(0), "center") != NULL);
    CHECK(strstr(row(0), "UTF-8") != NULL);
    CHECK(strstr(row(0), "12:4") != NULL);
    /* Background inheritance for KT_KEEP. */
    CHECK(cell(0, 0)->background == KT_COLOR_ACCENT);
    CHECK(cell(49, 0)->background == KT_COLOR_SUNKEN);

    /* Narrow width clips center without overwriting left or right. */
    blank(14, 1, true);
    kt_statusbar_view(&view_canvas, (struct kt_rect){0, 0, 14, 1}, segs, 5, bg, "|");
    CHECK(strstr(row(0), "NORMAL") != NULL);
    CHECK(strstr(row(0), "center") == NULL);
}

/* ---- kv ----------------------------------------------------------------- */

static void test_kv_view(void) {
    struct kt_kv_item items[] = {
        {"General", NULL, {0}, true},
        {"Name", "kettle", {0}, false},
        {"Desc", "one two three four five six", KT_INK(KT_COLOR_SUCCESS, 0), false},
        {"Other", "ok", {0}, false},
    };
    struct kt_kv_style st = kt_kv_default_style();
    int total, measured;

    /* Measuring with canvas == NULL returns exact virtual row count. */
    measured = kt_kv_view(NULL, (struct kt_rect){0, 0, 20, 4}, items, 4, 0, 0, &st);
    CHECK(measured >= 5);

    blank(20, 4, true);
    total = kt_kv_view(&view_canvas, (struct kt_rect){0, 0, 20, 4}, items, 4, 0, 0, &st);
    CHECK(total == measured);
    CHECK(strstr(row(0), "General") != NULL);
    CHECK(strstr(row(1), "Name") != NULL);
    CHECK(strstr(row(1), "kettle") != NULL);
    CHECK(strstr(row(2), "Desc") != NULL);

    /* Scroll down so the wrapped value is partially clipped. */
    blank(20, 4, true);
    total = kt_kv_view(&view_canvas, (struct kt_rect){0, 0, 20, 4}, items, 4, 0, 3, &st);
    CHECK(total == measured);
    CHECK(strstr(row(0), "General") == NULL);
    CHECK(strstr(row(0), "Name") == NULL);
}

int main(void) {
    test_treeview_basic_and_nav();
    test_treeview_fuzzy_filter();
    test_diff_viewer();
    test_hexview();
    test_statusbar();
    test_kv_view();
    printf("all view tests passed\n");
    return 0;
}
