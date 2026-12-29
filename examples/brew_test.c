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

static void compact(void) {
    static struct model model;
    struct kt_test *test;
    struct kt_msg tick = {.type = KT_MSG_TIMER, .tag = MOTION};
    size_t i;
    start(&model, true);
    test = kt_test_new(&brew_app, &model, 80, 24, NULL);
    if (!test) exit(1);
    CHECK(has(kt_test_screen(test), "bitter.") && has(kt_test_screen(test), "Steep for"));
    /* Pixels between the list and the numbers belong to the small kettle. */
    {
        int row, pixels = 0;
        for (row = 2; row < 18; row++) {
            const char *line = kt_test_row(test, row);
            size_t end = kt_text_fit(line, strlen(line), 50, NULL);
            size_t at = kt_text_fit(line, end, 23, NULL);
            while (at < end) {
                uint32_t glyph;
                size_t bytes = kt_utf8_decode(line + at, end - at, &glyph);
                CHECK(bytes > 0);
                if (glyph == 0x2580 || glyph == 0x2584) pixels++;
                at += bytes;
            }
        }
        CHECK(pixels > 50);
    }
    kt_test_resize(test, 74, 24);
    for (i = 0; i < STOCK; i++) {
        const char *last = strrchr(stock[i].notes, ' ');
        CHECK(last && has(kt_test_screen(test), last + 1));
        if (i + 1 < STOCK) kt_test_type(test, "j");
    }
    kt_test_resize(test, 70, 20);
    kt_test_type(test, "n\r\033[<0;5;4M\033[200~ignored\033[201~");
    CHECK(!model.modals.count && model.phase == IDLE && chosen(&model) == STOCK - 1);
    CHECK(has(kt_test_screen(test), "q quit"));
    kt_test_resize(test, 80, 24);
    kt_test_type(test, "nGreen");
    kt_test_resize(test, 5, 1);
    kt_test_type(test, "a\r\033[200~ignore\033[201~");
    kt_test_resize(test, 80, 24);
    CHECK(model.modals.count == 1 && !strcmp(kt_textinput_value(&model.name), "Green"));
    kt_test_type(test, "\r\r");
    CHECK(model.phase == HEATING && model.last_tick == 1000);
    /* An entire brew can elapse between two frames. Even a hidden kettle
     * must finish, cancel its timer and post just one notification. */
    kt_test_resize(test, 30, 5);
    tick.u.timer.id = model.motion.timer;
    tick.u.timer.now_ms = model.last_tick + 60000;
    kt_test_send(test, &tick);
    CHECK(model.phase == READY && !model.motion.timer && model.steeped == 60);
    kt_test_send(test, &tick);
    CHECK(model.toasts.count == 1);
    kt_test_resize(test, 80, 24);
    CHECK(has(kt_test_screen(test), "Your Green is ready"));
    kt_test_type(test, "n");
    kt_test_resize(test, 1, 1);
    kt_test_type(test, "q");
    CHECK(!kt_test_running(test) && kt_test_status(test) == 0);
    kt_test_free(test);
}

static void monochrome(void) {
    static struct model model;
    struct kt_options options = {.profile = KT_PROFILE_NONE};
    struct kt_test *test;
    start(&model, true);
    test = kt_test_new(&brew_app, &model, 80, 24, &options);
    if (!test) exit(1);
    /* Negative space outlines the two eyes in the compact silhouette. */
    CHECK(kt_test_contains(test, "█▀███▀█"));
    CHECK(kt_test_contains(test, "██████"));
    kt_test_free(test);
}

static void capacity(void) {
    static struct model model;
    struct kt_test *test;
    char name[4 * NAME_LIMIT + 1];
    size_t i;
    start(&model, true);
    test = kt_test_new(&brew_app, &model, 100, 30, NULL);
    if (!test) exit(1);
    for (i = 0; i < NAME_LIMIT; i++) memcpy(name + i * 4, "\xf0\x9f\x8d\xb5", 4);
    name[sizeof(name) - 1] = '\0';
    kt_test_type(test, "n\033[200~");
    kt_test_type(test, name);
    kt_test_type(test, "\033[201~\r");
    CHECK(!strcmp(model.teas[STOCK].name, name));
    for (i = STOCK + 1; i < TEAS_MAX; i++) kt_test_type(test, "nTea\r");
    CHECK(model.count == TEAS_MAX);
    kt_test_type(test, "n");
    CHECK(!model.modals.count && has(kt_test_screen(test), "Tea list full"));
    kt_test_free(test);
}

int main(void) {
    static struct model model;
    struct kt_options options = {.theme = &copper, .escape_ms = 10};
    struct kt_test *test;
    compact();
    monochrome();
    capacity();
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

    kt_test_resize(test, 80, 24);                   /* compact kettle */
    CHECK(has(kt_test_screen(test), "Steep for"));
    kt_test_resize(test, 30, 5);
    CHECK(has(kt_test_screen(test), "brew needs"));
    kt_test_type(test, "tq");
    CHECK(!kt_test_running(test) && kt_test_status(test) == 0);
    kt_test_free(test);
    puts("brew: a whole brew, both dialogs and small screens passed");
    return 0;
}
