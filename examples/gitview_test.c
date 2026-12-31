/* Headless test suite for examples/gitview.c (demo and live git spawn modes). */
#define main gitview_main
#include "gitview.c"
#undef main
#include "testing.h"
#include <assert.h>

static void test_demo_mode(void) {
    static struct gv_model model;
    struct kt_test *test;
    memset(&model, 0, sizeof(model));
    model.demo = true;
    test = kt_test_new(&gv_app, &model, 120, 12, NULL);
    assert(test);

    assert(kt_test_contains(test, "gitview"));
    assert(kt_test_contains(test, "a1b2c3d"));
    assert(kt_test_contains(test, "main.c"));
    assert(kt_test_contains(test, "hello kettle"));

    /* Select second commit. */
    kt_test_type(test, "j");
    assert(model.active_commit == 1);
    assert(kt_test_contains(test, "e4f5g6h"));
    assert(kt_test_contains(test, "parser.c"));

    /* Tab to file treeview, collapse and expand root node. */
    kt_test_type(test, "\t");
    assert(model.focus == GV_FOCUS_FILES);
    kt_test_type(test, " ");
    assert(model.tree_nodes[0].expanded == false);
    kt_test_type(test, " ");
    assert(model.tree_nodes[0].expanded == true);

    /* Tab to diff, toggle split mode, jump hunk. */
    kt_test_type(test, "\t");
    assert(model.focus == GV_FOCUS_DIFF);
    kt_test_type(test, "v");
    assert(model.diff.mode == KT_DIFF_SPLIT);
    assert(kt_test_contains(test, "SPLIT"));
    kt_test_type(test, "]");
    assert(model.diff.top > 0);

    /* Copy commit hash toast and quit. */
    kt_test_type(test, "c");
    assert(kt_test_contains(test, "Copied commit hash"));
    kt_test_type(test, "q");
    assert(!kt_test_running(test) && kt_test_status(test) == 0);
    kt_test_free(test);
    gv_free_patch(&model);
}

static void test_live_spawn_mode(void) {
    static struct gv_model model;
    struct kt_test *test;
    const struct kt_test_process *p0, *p1;
    static const char *mock_log =
        "1111111 feat: live commit one\n"
        "2222222 fix: live commit two\n";
    static const char *mock_show =
        "diff --git a/app.c b/app.c\n"
        "--- a/app.c\n"
        "+++ b/app.c\n"
        "@@ -1,2 +1,2 @@\n"
        "-int v = 1;\n"
        "+int v = 2;\n";

    memset(&model, 0, sizeof(model));
    model.demo = false;
    test = kt_test_new(&gv_app, &model, 120, 30, NULL);
    assert(test);

    /* First spawned process is git log. */
    p0 = kt_test_process(test, 0);
    assert(p0 && !strcmp(p0->spawn.argv[0], "git") && p0->running);
    assert(kt_test_exit(test, p0->id, 0, mock_log));
    assert(model.commit_count == 2);
    assert(kt_test_contains(test, "1111111"));

    /* Second spawned process is git show for first commit. */
    p1 = kt_test_process(test, 1);
    assert(p1 && !strcmp(p1->spawn.argv[0], "git") && !strcmp(p1->spawn.argv[1], "show"));
    assert(kt_test_exit(test, p1->id, 0, mock_show));
    assert(kt_test_contains(test, "app.c"));
    assert(kt_test_contains(test, "int v = 2;"));

    kt_test_type(test, "q");
    assert(!kt_test_running(test) && kt_test_status(test) == 0);
    kt_test_free(test);
    gv_free_patch(&model);
}

int main(void) {
    test_demo_mode();
    test_live_spawn_mode();
    puts("gitview: demo navigation, split diff, hunk jump, copy toast and live git spawn passed");
    return 0;
}
