#include "kettle/components.h"
#include "test_kettle_check.h"
#include <limits.h>
#include <string.h>

enum { BYTES = 65536 };
static char text[BYTES + 1], buffer[2 * BYTES + 1];
static struct kt_cell cells[4096];
static int loads;

static size_t line(void *context, size_t index, struct kt_span *spans, size_t capacity) {
    (void)context;
    CHECK(!index && capacity);
    loads++;
    spans[0] = (struct kt_span){text, KT_BASE};
    return 1;
}

static void log_view(void) {
    struct kt_viewport v;
    struct kt_canvas c;
    kt_viewport_init(&v, line, NULL, 1);
    v.wrap = true;
    /* At one column the scrollbar must give way to the content. */
    kt_viewport_place(&v, (struct kt_rect){0,0,1,3});
    CHECK(kt_viewport_line_rows(&v, 0, 1) == BYTES);
    loads = 0;
    kt_viewport_scroll(&v, 5000);
    CHECK(v.top_row == 5000 && loads == 1);
    kt_viewport_scroll(&v, LONG_MAX);
    CHECK(v.top_row == BYTES - 3 && kt_viewport_at_bottom(&v));
    CHECK(kt_init(&c, cells, 4096, 1, 3, true));
    kt_viewport_view(&v, &c, v.area);
    CHECK(cells[2].glyph == 'Z');
    kt_viewport_scroll(&v, LONG_MIN);
    CHECK(!v.top_row && !kt_viewport_at_bottom(&v));
    v.scrollbar = false;
    kt_viewport_place(&v, (struct kt_rect){0,0,4096,1});
    kt_viewport_bottom(&v);
    CHECK(kt_init(&c, cells, 4096, 4096, 1, true));
    kt_viewport_view(&v, &c, v.area);
    CHECK(cells[4095].glyph == 'Z');
}

struct log_data { size_t count; const char *first; };

static size_t changing_line(void *context, size_t index, struct kt_span *spans, size_t capacity) {
    struct log_data *data = context;
    CHECK(index < data->count && capacity);
    spans[0] = (struct kt_span){index ? "next" : data->first, KT_BASE};
    return 1;
}

static void changing_log(void) {
    struct kt_viewport v;
    struct log_data data = {5, "abcdefghijklmnopqrstuvwxyz"};
    kt_viewport_init(&v, changing_line, &data, data.count);
    v.wrap = v.follow = true;
    kt_viewport_place(&v, (struct kt_rect){0, 0, 5, 2});
    kt_viewport_scroll(&v, 3);
    CHECK(!v.at_end && v.top_row == 3);
    data.count = 3;
    data.first = "x";
    kt_viewport_set_count(&v, data.count);
    CHECK(v.top == 0 && v.top_row == 0 && !v.at_end);
    data.count = 0;
    kt_viewport_set_count(&v, 0);
    CHECK(v.top == 0 && v.top_row == 0 && v.at_end);
}

static void fit_edges(void) {
    char mixed[1024];
    int width;
    memset(mixed, 'x', sizeof(mixed));
    /* The first non-ASCII scalar can still attach to the last cell. */
    memcpy(mixed + 512, "\xcc\x81Z", 3);
    CHECK(kt_text_fit(mixed, sizeof(mixed), 512, &width) == 514 && width == 512);
    CHECK(kt_text_fit(mixed, sizeof(mixed), 511, &width) == 511 && width == 511);
    memcpy(mixed + 512, "❤️Z", 7);
    CHECK(kt_text_fit(mixed, sizeof(mixed), 513, &width) == 512 && width == 512);
    CHECK(kt_text_fit(mixed, sizeof(mixed), 514, &width) == 518 && width == 514);
    memcpy(mixed + 512, "👨‍👩‍👧‍👦 OK", sizeof("👨‍👩‍👧‍👦 OK"));
    CHECK(kt_text_width(mixed) == 517);
    CHECK(kt_text_fit(mixed, strlen(mixed), 514, &width) == 512 + strlen("👨‍👩‍👧‍👦") && width == 514);
}

static void editors(void) {
    struct kt_textinput input;
    struct kt_textarea area;
    struct kt_canvas c;
    struct kt_rect row = {0,0,4096,1};
    int x, y;
    kt_textinput_init(&input, buffer, sizeof(buffer));
    input.focused = true;
    input.limit = BYTES + 1;
    kt_textinput_place(&input, row);
    kt_textinput_set(&input, "茶");
    input.cursor = 0;
    CHECK(kt_textinput_insert(&input, text, BYTES));
    CHECK(input.length == BYTES + 3 && !strcmp(buffer + BYTES, "茶"));
    CHECK(!kt_textinput_insert(&input, "x", 1));
    CHECK(kt_textinput_cursor(&input, &x, &y) && x == row.width - 1 && y == 0);
    CHECK(kt_init(&c, cells, 4096, 4096, 1, true));
    kt_textinput_view(&input, &c, row);
    CHECK(cells[4094].glyph == 'Z');
    kt_textinput_set(&input, "ab");
    input.cursor = 1;
    CHECK(kt_textinput_insert(&input, buffer, 2) && !strcmp(buffer, "aabb"));

    kt_textinput_set(&input, buffer);
    CHECK(input.length == 4 && !strcmp(buffer, "aabb"));
    kt_textinput_place(&input, (struct kt_rect){0, 0, 3, 1});
    CHECK(kt_textinput_cursor(&input, &x, &y) && x == 2);
    kt_textinput_place(&input, (struct kt_rect){0, 0, 2, 1});
    CHECK(!kt_textinput_cursor(&input, &x, &y));

    buffer[0] = '\0';
    kt_textarea_init(&area, buffer, sizeof(buffer));
    kt_textarea_place(&area, (struct kt_rect){0,0,80,10});
    kt_textarea_set(&area, text);
    area.cursor = 0;
    CHECK(kt_textarea_insert(&area, text, BYTES));
    CHECK(area.length == 2 * BYTES && !memcmp(buffer, text, BYTES) && !strcmp(buffer + BYTES, text));
    CHECK(kt_textarea_height(&area, 80) == (2 * BYTES + 76) / 77);
    kt_textarea_set(&area, "abc");
    area.cursor = 1;
    CHECK(kt_textarea_insert(&area, "茶\r\nX", 6) && !strcmp(buffer, "a茶\nXbc"));
    kt_textarea_set(&area, buffer);
    CHECK(!strcmp(buffer, "a茶\nXbc"));
    area.focused = true;
    kt_textarea_place(&area, (struct kt_rect){0, 0, 4, 1});
    kt_textarea_set(&area, "茶");
    CHECK(kt_textarea_cursor(&area, &x, &y) && x == 2 && y == 0);
    CHECK(kt_init(&c, cells, 4096, 6, 1, true));
    kt_textarea_view(&area, &c, area.area);
    CHECK(!(cells[4].attributes & KT_REVERSE));
    kt_textarea_place(&area, (struct kt_rect){0, 0, 2, 1});
    CHECK(!kt_textarea_cursor(&area, &x, &y));
}

int main(void) {
    memset(text, 'a', BYTES);
    text[BYTES - 1] = 'Z';
    fit_edges();
    log_view();
    changing_log();
    editors();
    puts("long text: end of wrapped lines, wide views, large pastes and cursor visibility passed");
    return 0;
}
