/* Headless test suite for examples/logview.c. */
#define main logview_main
#include "logview.c"
#undef main
#include "testing.h"
#include <assert.h>

int main(void) {
    static struct lv_model model;
    struct kt_test *test;
    memset(&model, 0, sizeof(model));
    model.streaming = false;
    test = kt_test_new(&lv_app, &model, 100, 24, NULL);
    assert(test);

    /* Initial screen renders statusbar, sparkline stats, and logs. */
    assert(kt_test_contains(test, "logview"));
    assert(kt_test_contains(test, "FOLLOW"));
    assert(kt_test_contains(test, "demo-stream"));
    assert(kt_test_contains(test, "starting kettle-httpd"));

    /* Level filter '4' shows only ERROR lines; '1' restores ALL. */
    kt_test_type(test, "4");
    assert(model.min_level == LV_ERROR);
    assert(model.filtered_count == 2);
    assert(kt_test_contains(test, "ERROR"));
    assert(!kt_test_contains(test, "DEBUG"));
    kt_test_type(test, "1");
    assert(model.filtered_count == model.entry_count);

    /* Search inside viewport: '/', query, Enter, 'n', Escape. */
    kt_test_type(test, "/worker\r");
    assert(kt_test_contains(test, "/"));
    kt_test_type(test, "n");
    kt_test_type(test, "\033");
    kt_test_advance(test, 100);

    /* Toggle wrap and follow. */
    kt_test_type(test, "w");
    assert(model.vp.wrap == true);
    assert(kt_test_contains(test, "[wrap]"));
    kt_test_type(test, "f");
    assert(model.vp.follow == false);
    assert(kt_test_contains(test, "PAUSED"));

    /* Copy top visible line and verify toast notification. */
    kt_test_type(test, "c");
    assert(kt_test_contains(test, "Copied line to clipboard"));

    /* Quit cleanly and release heap-allocated lines. */
    kt_test_type(test, "q");
    assert(!kt_test_running(test) && kt_test_status(test) == 0);
    kt_test_free(test);
    lv_free_entries(&model);
    puts("logview: level filter, search, wrap, follow, copy toast and quit passed");
    return 0;
}
