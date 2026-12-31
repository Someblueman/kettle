#define _POSIX_C_SOURCE 200809L
#include "kettle/components.h"
#include "kettle/markdown.h"
#include "kettle/terminal.h"
#include "kettle/tree.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t now_ns(void) {
    struct timespec ts;
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

static FILE *null_stream(void) {
    return fopen("/dev/null", "wb");
}

/* 1 & 2: Full-frame & 1%-dirty incremental kt_present (200x60). */
static void bench_present(void) {
    enum { W = 200, H = 60, N = W * H };
    static struct kt_cell cells[N], prev[N];
    struct kt_canvas canvas;
    struct kt_presenter pres;
    FILE *out = null_stream();
    const struct kt_paint paints[2] = {
        {&kt_theme_dark, KT_PROFILE_TRUECOLOR},
        {&kt_theme_dark, KT_PROFILE_256},
    };
    const char *names[2] = {"truecolor", "256-color"};
    int p, y, x, iter;

    if (!out) { fprintf(stderr, "cannot open /dev/null\n"); exit(1); }
    kt_init(&canvas, cells, N, W, H, true);
    /* Populate a realistic mixed-style UI frame (tokens + RGB + text). */
    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            struct kt_style st = (y % 4 == 0) ? KT_STYLE(KT_COLOR_ACCENT, KT_COLOR_RAISED, KT_BOLD)
                               : (x % 15 < 5) ? KT_STYLE(KT_RGB(180 + (x * 7) % 60, 140 + (y * 3) % 80, 200), KT_COLOR_SURFACE, 0)
                                              : KT_BASE;
            kt_put(&canvas, x, y, (uint32_t)('A' + ((x + y) % 26)), st);
        }
    }

    for (p = 0; p < 2; p++) {
        uint64_t t0, t1;
        int iters = 200;
        long bytes;
        kt_present_init(&pres, prev, N);
        pres.overwrite = true;
        t0 = now_ns();
        for (iter = 0; iter < iters; iter++) {
            kt_present_invalidate(&pres);
            if (!kt_present(&pres, &canvas, out, &paints[p])) exit(1);
        }
        t1 = now_ns();
        printf("present full (%s, %dx%d): %.3f ms/frame  (%.0f FPS)\n",
               names[p], W, H, (double)(t1 - t0) / 1e6 / iters,
               (double)iters * 1e9 / (double)(t1 - t0));

        /* Measure exact wire bytes for a 1%-dirty frame via tmpfile. */
        {
            FILE *tmp = tmpfile();
            int k;
            kt_present_init(&pres, prev, N);
            pres.overwrite = true;
            if (!kt_present(&pres, &canvas, tmp, &paints[p])) exit(1);
            bytes = ftell(tmp);
            for (k = 0; k < N / 100; k++) {
                int rx = (k * 37) % W, ry = (k * 13) % H;
                kt_put(&canvas, rx, ry, (uint32_t)('0' + ((k + p) % 10)), KT_WARNING);
            }
            if (!kt_present(&pres, &canvas, tmp, &paints[p])) exit(1);
            bytes = ftell(tmp) - bytes;
            fclose(tmp);
        }

        iters = 2000;
        kt_present_init(&pres, prev, N);
        pres.overwrite = true;
        if (!kt_present(&pres, &canvas, out, &paints[p])) exit(1);
        t0 = now_ns();
        for (iter = 0; iter < iters; iter++) {
            int k;
            for (k = 0; k < N / 100; k++) {
                int rx = (k * 37 + iter) % W, ry = (k * 13) % H;
                kt_put(&canvas, rx, ry, (uint32_t)('0' + ((k + iter) % 10)), KT_WARNING);
            }
            if (!kt_present(&pres, &canvas, out, &paints[p])) exit(1);
        }
        t1 = now_ns();
        printf("present 1%% diff (%s, %dx%d): %.3f ms/frame  (%.0f FPS, %ld B/frame)\n",
               names[p], W, H, (double)(t1 - t0) / 1e6 / iters,
               (double)iters * 1e9 / (double)(t1 - t0), bytes);
    }
    fclose(out);
}

/* 3: kt_term_feed throughput (10 MiB mixed ASCII + SGR + scrolling). */
static void bench_terminal(void) {
    enum { W = 120, H = 40, HIST = 1000 };
    static struct kt_cell primary[W * H], alt[W * H], history[W * HIST];
    static struct kt_terminal_model term;
    const char *chunk =
        "\033[32mINFO\033[0m  [2026-12-30T12:00:00Z] request method=GET path=/api/v1/items/42 status=200 dur=1.4ms\r\n"
        "\033[33mWARN\033[0m  cache miss key=session:abcdef0123456789 falling back to primary store\r\n"
        "\033[36mDEBUG\033[0m build step compiled src/kettle/terminal_screen.c in 18ms (0 warnings)\r\n";
    size_t chunk_len = strlen(chunk), total = 0, target = 10U * 1024U * 1024U;
    uint64_t t0, t1;

    kt_term_init(&term, primary, alt, W, H, history, HIST, W, H);
    t0 = now_ns();
    while (total < target) {
        kt_term_feed(&term, chunk, chunk_len);
        total += chunk_len;
    }
    t1 = now_ns();
    printf("term_feed (10 MiB mixed ASCII+SGR+scroll, %dx%d): %.2f ms  (%.1f MiB/s)\n",
           W, H, (double)(t1 - t0) / 1e6,
           ((double)total / (1024.0 * 1024.0)) / ((double)(t1 - t0) / 1e9));
}

/* 4: kt_fuzzy + kt_fuzzy_rank over 100,000 realistic file paths. */
static void bench_fuzzy(void) {
    enum { ITEMS = 100000 };
    static const char *const dirs[] = {"src/kettle", "src/core", "tests/unit", "examples/tui", "docs/guides", "include/sys"};
    static const char *const names[] = {"terminal_screen.c", "program_frame.c", "component.c", "textarea.c",
                                        "markdown.c", "fuzzy.c", "viewport.c", "workspace.c", "table.c", "palette.c"};
    char **paths = malloc(ITEMS * sizeof(*paths));
    struct kt_match *matches = malloc(ITEMS * sizeof(*matches));
    size_t i, found = 0;
    uint64_t t0, t1, t2;

    if (!paths || !matches) exit(1);
    for (i = 0; i < ITEMS; i++) {
        paths[i] = malloc(64);
        if (!paths[i]) exit(1);
        snprintf(paths[i], 64, "%s/%zu/%s", dirs[i % 6], i / 6, names[i % 10]);
    }
    t0 = now_ns();
    for (i = 0; i < ITEMS; i++) {
        int score = kt_fuzzy("termscr", paths[i], NULL, 0);
        if (score >= 0) {
            matches[found].index = i;
            matches[found].score = score;
            found++;
        }
    }
    t1 = now_ns();
    kt_fuzzy_rank(matches, found);
    t2 = now_ns();
    printf("fuzzy filter (100k paths, %zu hits): %.2f ms  (rank: %.2f ms)\n",
           found, (double)(t1 - t0) / 1e6, (double)(t2 - t1) / 1e6);
    for (i = 0; i < ITEMS; i++) free(paths[i]);
    free(paths);
    free(matches);
}

/* 5: kt_textarea wrap + 16 KiB paste. */
static void bench_textarea(void) {
    static char buf[32768], paste[16384];
    static struct kt_cell cells[80 * 24];
    struct kt_canvas canvas;
    struct kt_textarea ta;
    size_t i;
    int iter;
    uint64_t t0, t1, t2;

    for (i = 0; i < sizeof(paste); i++)
        paste[i] = (i % 64 == 63) ? '\n' : (i % 7 == 0) ? ' ' : (char)('a' + (i % 26));
    kt_init(&canvas, cells, 80 * 24, 80, 24, true);
    kt_textarea_init(&ta, buf, sizeof(buf));
    kt_textarea_place(&ta, (struct kt_rect){0, 0, 80, 24});
    t0 = now_ns();
    kt_textarea_insert(&ta, paste, sizeof(paste));
    t1 = now_ns();
    for (iter = 0; iter < 50; iter++)
        kt_textarea_view(&ta, &canvas, (struct kt_rect){0, 0, 80, 24});
    t2 = now_ns();
    printf("textarea (16 KiB paste): %.2f ms  (50 views: %.2f ms, %.3f ms/view)\n",
           (double)(t1 - t0) / 1e6, (double)(t2 - t1) / 1e6, (double)(t2 - t1) / 1e6 / 50.0);
}

/* 6: kt_tree scroll + draw over 2,048 nodes. */
static void bench_tree(void) {
    static struct kt_tree_node nodes[KT_TREE_MAX_NODES];
    static struct kt_cell cells[80 * 40];
    struct kt_canvas canvas;
    struct kt_tree tree;
    size_t i, scroll = 0;
    int iter;
    uint64_t t0, t1;

    for (i = 0; i < KT_TREE_MAX_NODES; i++) {
        nodes[i].label = (i % 16 == 0) ? "directory_group" : "source_file_entry.c";
        nodes[i].value = i;
        nodes[i].depth = (unsigned)(i % 16 == 0 ? 0 : (i % 16 < 4 ? 1 : 2));
        nodes[i].expanded = (i % 32 != 0);
        nodes[i].style = KT_BASE;
    }
    if (!kt_tree_init(&tree, nodes, KT_TREE_MAX_NODES)) exit(1);
    tree.selected = KT_TREE_MAX_NODES - 1;
    kt_init(&canvas, cells, 80 * 40, 80, 40, true);
    t0 = now_ns();
    for (iter = 0; iter < 2000; iter++) {
        kt_tree_draw(&tree, &canvas, &scroll, true);
    }
    t1 = now_ns();
    printf("tree draw (2048 nodes, 2000 frames): %.2f ms  (%.4f ms/frame)\n",
           (double)(t1 - t0) / 1e6, (double)(t1 - t0) / 1e6 / 2000.0);
}

/* 7: kt_markdown render of 200-line doc with code blocks & underscores. */
static void bench_markdown(void) {
    static char doc[65536];
    static struct kt_cell cells[100 * 40];
    struct kt_canvas canvas;
    size_t used = 0;
    int i, iter;
    uint64_t t0, t1;

    for (i = 0; i < 40; i++) {
        int n = snprintf(doc + used, sizeof(doc) - used,
                         "## section_%d_header\n"
                         "Paragraph referencing foo_bar_baz_qux and alpha_beta_gamma with **bold** and `code_sym`.\n"
                         "- item_one_name in module_two_path\n"
                         "```c\nstatic int compute_value_%d(int x) { return x * 2 + 1; }\n```\n\n",
                         i, i);
        if (n > 0) used += (size_t)n;
    }
    kt_init(&canvas, cells, 100 * 40, 100, 40, true);
    t0 = now_ns();
    for (iter = 0; iter < 500; iter++)
        (void)kt_markdown(&canvas, (struct kt_rect){0, 0, 100, 40}, doc, (iter % 100));
    t1 = now_ns();
    printf("markdown (200 lines w/ code+underscores, 500 frames): %.2f ms  (%.3f ms/frame)\n",
           (double)(t1 - t0) / 1e6, (double)(t1 - t0) / 1e6 / 500.0);
}

int main(void) {
    puts("Kettle benchmarks");
    puts("-----------------");
    bench_present();
    bench_terminal();
    bench_fuzzy();
    bench_textarea();
    bench_tree();
    bench_markdown();
    return 0;
}
