/* Tests for brew.c with the headless driver: a whole brew on the test's own
 * clock, a clock that stops afterwards, both dialogs, and small screens. */
#define main brew_main
#include "brew.c"
#undef main
#include "testing.h"

static bool has(const char *text, const char *part) { return strstr(text, part) != NULL; }

static void check_at(bool passed, const char *what, int line, struct kt_test *test) {
    if (passed) return;
    fprintf(stderr, "FAIL examples/brew_test.c:%d: %s\n%s\n", line, what, kt_test_screen(test));
    exit(1);
}
#define CHECK(condition) check_at((condition), #condition, __LINE__, test)

int main(void) {
    static struct model model;
    struct kt_options options = {.theme = &copper, .escape_ms = 10};
    struct kt_test *test;
    start(&model, true);
    test = kt_test_new(&brew_app, &model, 100, 30, &options);
    if (!test) return 1;
    CHECK(has(kt_test_screen(test), "Pick a tea") && has(kt_test_screen(test), "enter brew"));
    CHECK(!model.motion.timer);

    kt_test_type(test, "j\r");                      /* Gyokuro: 60 degrees, two minutes */
    kt_test_advance(test, 500);
    CHECK(model.phase == HEATING && model.water > ROOM && model.water < 60);
    CHECK(has(kt_test_screen(test), "Heating") && has(kt_test_screen(test), "x stop") && !has(kt_test_screen(test), "enter brew"));
    {
        double water = model.water;
        kt_test_type(test, "\033[<0;5;5M");  /* clicking Gyokuro cannot restart it */
        CHECK(model.water == water && model.brewing == 1);
    }
    kt_test_type(test, "j\r");                      /* looking at another tea does not start it */
    CHECK(model.brewing == 1);
    kt_test_advance(test, 5000);
    CHECK(model.phase == STEEPING && has(kt_test_screen(test), "Time left"));
    kt_test_advance(test, 7000);
    CHECK(model.phase == READY && has(kt_test_screen(test), "Your Gyokuro is ready"));
    CHECK(!model.motion.timer && model.readings <= HISTORY);

    kt_test_type(test, "\r");                       /* stop asks first */
    kt_test_advance(test, 300);
    kt_test_type(test, "x");
    CHECK(has(kt_test_screen(test), "Pour this one away?"));
    kt_test_type(test, "n");
    CHECK(model.phase == HEATING);
    kt_test_type(test, "xy");
    CHECK(model.phase == IDLE && !model.motion.timer);

    kt_test_type(test, "n\r");                      /* a tea needs a name */
    CHECK(has(kt_test_screen(test), "Every tea has a name") && model.count == STOCK);
    kt_test_type(test, "Lapsang\r");
    CHECK(model.count == STOCK + 1 && has(kt_test_screen(test), "Lapsang") && chosen(&model) == STOCK);

    kt_test_resize(test, 80, 24);                   /* room for the numbers, not for the kettle */
    CHECK(has(kt_test_screen(test), "Steep for"));
    kt_test_resize(test, 30, 5);
    CHECK(has(kt_test_screen(test), "brew needs"));
    kt_test_type(test, "tq");
    CHECK(!kt_test_running(test) && kt_test_status(test) == 0);
    kt_test_free(test);
    puts("brew: a whole brew, both dialogs and small screens passed");
    return 0;
}
