/* Headless test suite for examples/hexview.c. */
#define main hexview_main
#include "hexview.c"
#undef main
#include "testing.h"
#include <assert.h>

int main(void) {
    static struct hv_app_model model;
    struct kt_test *test;
    memset(&model, 0, sizeof(model));
    test = kt_test_new(&hv_app, &model, 120, 24, NULL);
    assert(test);

    /* Initial screen renders hexview, sample.elf, ELF64 inspector sidebar. */
    assert(kt_test_contains(test, "hexview"));
    assert(kt_test_contains(test, "sample.elf"));
    assert(kt_test_contains(test, "Inspector"));
    assert(kt_test_contains(test, "ELF64"));
    assert(kt_test_contains(test, "kettle-hexview"));

    /* Cursor navigation. */
    kt_test_type(test, "lj");
    assert(model.hv.cursor == 17);

    /* Search for hex:de ad via '/'. */
    kt_test_type(test, "/hex:de ad\r");
    assert(model.hv.cursor == 0x50);
    assert(model.hv.match_length == 2);

    /* Jump to offset 0x10 via ':'. */
    kt_test_type(test, ":10\r");
    assert(model.hv.cursor == 0x10);

    /* Toggle endianness. */
    kt_test_type(test, "e");
    assert(model.hv.big_endian == true);
    assert(kt_test_contains(test, "BE"));

    /* Copy cursor byte toast and quit. */
    kt_test_type(test, "c");
    assert(kt_test_contains(test, "Copied cursor byte"));
    kt_test_type(test, "q");
    assert(!kt_test_running(test) && kt_test_status(test) == 0);
    kt_test_free(test);
    hv_free_buf(&model);
    puts("hexview: ELF inspector, nav, hex search, goto, endian toggle, copy toast and quit passed");
    return 0;
}
