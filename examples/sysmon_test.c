/* Headless test suite for examples/sysmon.c. */
#define main sysmon_main
#include "sysmon.c"
#undef main
#include "testing.h"
#include <assert.h>

int main(void) {
    static struct sm_model model;
    struct kt_test *test;
    size_t before;
    memset(&model, 0, sizeof(model));
    model.demo = true;
    test = kt_test_new(&sm_app, &model, 100, 30, NULL);
    assert(test);

    /* Initial screen renders statusbar, chart, summary, and process table. */
    assert(kt_test_contains(test, "sysmon"));
    assert(kt_test_contains(test, "DEMO"));
    assert(kt_test_contains(test, "CPU & Memory"));
    assert(kt_test_contains(test, "Summary"));
    assert(kt_test_contains(test, "cc1"));

    /* Timer tick updates telemetry history. */
    before = model.hist_count;
    kt_test_advance(test, 2000);
    assert(model.hist_count > before);

    /* Sort toggles order. */
    kt_test_type(test, "s");
    assert(model.table.sort_descending == false);

    /* Filter narrows visible rows and Escape clears it. */
    kt_test_type(test, "/nginx\r");
    assert(kt_table_rows(&model.table) == 1);
    assert(kt_test_contains(test, "nginx"));
    kt_test_type(test, "\033");
    kt_test_advance(test, 100);
    assert(kt_table_rows(&model.table) == model.proc_count);

    /* Mark a process, open kill confirm modal, accept it, verify toast + removal. */
    before = model.proc_count;
    kt_test_type(test, " ");
    assert(kt_table_marked_count(&model.table) == 1);
    kt_test_type(test, "x");
    assert(kt_test_contains(test, "Terminate process"));
    kt_test_type(test, "y");
    assert(model.proc_count == before - 1);
    assert(kt_test_contains(test, "Sent SIGTERM to 1 process"));

    /* Pause/resume and theme cycle. */
    kt_test_type(test, "p");
    assert(model.paused == true);
    assert(kt_test_contains(test, "PAUSED"));
    kt_test_type(test, "t");
    assert(model.theme == 1);

    /* Quit cleanly. */
    kt_test_type(test, "q");
    assert(!kt_test_running(test) && kt_test_status(test) == 0);
    kt_test_free(test);
    puts("sysmon: telemetry, sort, filter, mark, kill modal, pause, theme and quit passed");
    return 0;
}
