/* Compare scaling within a run. CPU times exclude setup and terminal I/O.
 * Hard limits on shared CI hosts are unreliable, so test_kettle_long_text
 * separately checks results and how often the viewport reloads its data. */
#include "kettle/components.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { MAX_BYTES = 65536, TRIALS = 5 };
static char text[MAX_BYTES + 1], buffer[2 * MAX_BYTES + 1];

static size_t line(void *context, size_t index, struct kt_span *spans, size_t capacity) {
    (void)index;
    if (!capacity) return 0;
    spans[0] = (struct kt_span){context, KT_BASE};
    return 1;
}

static int compare(const void *a, const void *b) {
    clock_t x = *(const clock_t *)a, y = *(const clock_t *)b;
    return (x > y) - (x < y);
}

static double median(clock_t samples[TRIALS]) {
    qsort(samples, TRIALS, sizeof(*samples), compare);
    return 1000.0 * samples[TRIALS / 2] / CLOCKS_PER_SEC;
}

static void measure(size_t bytes) {
    clock_t set[TRIALS], paste[TRIALS], edit[TRIALS], page[TRIALS];
    int i;
    memset(text, 'a', bytes);
    text[bytes] = '\0';
    for (i = 0; i < TRIALS; i++) {
        struct kt_textinput input;
        struct kt_textarea area;
        struct kt_viewport log;
        clock_t start;
        buffer[0] = '\0';
        kt_textinput_init(&input, buffer, sizeof(buffer));
        kt_textinput_place(&input, (struct kt_rect){0, 0, 80, 1});
        start = clock();
        kt_textinput_set(&input, text);
        set[i] = clock() - start;
        if (input.length != bytes) exit(1);

        input.cursor = bytes / 2;
        input.limit = 2 * bytes;
        start = clock();
        if (!kt_textinput_insert(&input, text, bytes)) exit(1);
        paste[i] = clock() - start;
        if (input.length != 2 * bytes) exit(1);

        buffer[0] = '\0';
        kt_textarea_init(&area, buffer, sizeof(buffer));
        kt_textarea_place(&area, (struct kt_rect){0, 0, 80, 10});
        if (!kt_textarea_insert(&area, text, bytes)) exit(1);
        start = clock();
        if (!kt_textarea_insert(&area, "x", 1)) exit(1);
        edit[i] = clock() - start;

        kt_viewport_init(&log, line, text, 1);
        log.wrap = true;
        kt_viewport_place(&log, (struct kt_rect){0, 0, 80, 24});
        start = clock();
        kt_viewport_scroll(&log, 23);
        page[i] = clock() - start;
        if (bytes >= 4096 && log.top_row != 23) exit(1);
    }
    printf("%8zu %10.3f %12.3f %14.3f %11.3f\n", bytes, median(set), median(paste), median(edit), median(page));
}

int main(void) {
    size_t bytes;
    puts("Median CPU milliseconds for a single unbroken line");
    puts("   bytes  input set  paste at 1/2  textarea edit   page down");
    measure(128);
    for (bytes = 4096; bytes <= MAX_BYTES; bytes *= 2) measure(bytes);
    return 0;
}
