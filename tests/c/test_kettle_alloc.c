/* Refuse runtime allocations at every point in a batch, then throughout
 * shutdown. The test driver and its fake children use their own storage. */
#define _POSIX_C_SOURCE 200809L
#include "kettle/testing.h"
#include "test_kettle_check.h"
#include <poll.h>
#include <string.h>
#include <unistd.h>

enum { BATCH = 12 };
struct model {
    size_t attempts, fail_at, live, posts, timers;
    uint64_t ids[BATCH], timer, watch;
    bool reported[BATCH], failed, cut, paste_cut;
    int fd;
};

static void *resize(void *context, void *pointer, size_t size) {
    struct model *m = context;
    bool fresh = !pointer;
    void *block;
    if (!size) {
        if (pointer) { CHECK(m->live); m->live--; }
        free(pointer);
        return NULL;
    }
    m->attempts++;
    if (m->fail_at && m->attempts >= m->fail_at) return NULL;
    block = realloc(pointer, size);
    CHECK(block);
    if (fresh) m->live++;
    return block;
}

static void request(struct model *m, struct kt_cmds *cmds, uint32_t key) {
    char *argv[] = {"child", NULL};
    struct kt_spawn spawn = {.argv = argv};
    struct kt_msg post = {.type = KT_MSG_USER};
    size_t i;
    if (key == 's' || key == 'b') {
        for (i = 0; i < (key == 'b' ? BATCH : 1); i++)
            m->ids[i] = kt_cmd_spawn(cmds, i, &spawn);
    }
    if (key == 't' || key == 'b')
        for (i = 0; i < (key == 'b' ? BATCH : 1); i++) m->timer = kt_cmd_timer(cmds, i, 10, 0);
    if (key == 'w' || key == 'b')
        for (i = 0; i < (key == 'b' ? BATCH : 1); i++) m->watch = kt_cmd_watch(cmds, i, m->fd, POLLIN);
    if (key == 'b') {
        for (i = 0; i < BATCH * 2; i++) {
            post.tag = i;
            kt_cmd_post(cmds, &post);
        }
    }
    if (key == 'q') kt_cmd_quit(cmds, 3);
    if (key == 'e') kt_cmd_exec(cmds, 0, argv);
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    switch (msg->type) {
    case KT_MSG_KEY: request(m, cmds, msg->u.event.key); break;
    case KT_MSG_USER: CHECK(msg->tag == m->posts++); break;
    case KT_MSG_TIMER: m->timers++; break;
    case KT_MSG_PASTE: m->paste_cut = msg->u.paste.truncated; break;
    case KT_MSG_PROCESS:
        CHECK(msg->tag < BATCH && !m->reported[msg->tag]);
        CHECK(msg->u.process.id && msg->u.process.id == m->ids[msg->tag]);
        m->reported[msg->tag] = true;
        m->failed = msg->u.process.failed;
        m->cut = msg->u.process.truncated;
        break;
    default: break;
    }
    return true;
}

static void view(const void *model, struct kt_frame *frame) {
    (void)model;
    kt_text(kt_frame_canvas(frame), (struct kt_rect){0, 0, 8, 1}, "test", KT_BASE);
}

static struct kt_test *start(struct model *m) {
    static const struct kt_app app = {.update = update, .view = view};
    struct kt_options options = {.alt_screen = true, .allocator = {resize, m}};
    return kt_test_new(&app, m, 12, 4, &options);
}

static void finish(struct kt_test *t, struct model *m) {
    size_t i;
    kt_test_free(t);
    for (i = 0; i < BATCH; i++) CHECK(m->reported[i] == (m->ids[i] != 0));
    CHECK(!m->live);
}

/* Try each allocation in construction, a mixed batch and a resize. */
static size_t batch(int fd, size_t fail_at) {
    struct model m = {.fail_at = fail_at, .fd = fd};
    struct kt_test *t = start(&m);
    if (t) {
        kt_test_type(t, "b");
        if (kt_test_running(t)) kt_test_resize(t, 40, 12);
        if (kt_test_running(t)) kt_test_advance(t, 10);
        if (fail_at) CHECK(!kt_test_running(t) && kt_test_status(t) == -1);
        else {
            CHECK(kt_test_running(t) && m.posts == BATCH * 2 && m.timers == BATCH);
            CHECK(kt_test_process_count(t) == BATCH);
        }
    } else CHECK(fail_at);
    finish(t, &m);
    return m.attempts;
}

static void refuse(int fd, const char *key, size_t after) {
    struct model m = {.fd = fd};
    struct kt_test *t = start(&m);
    CHECK(t);
    m.fail_at = m.attempts + after;
    kt_test_type(t, key);
    CHECK(!kt_test_running(t) && kt_test_status(t) == -1);
    CHECK(!m.timer && !m.watch && !m.ids[0]);
    CHECK(strstr(kt_test_restore(t), "\033[?1049l") != NULL);
    finish(t, &m);
}

static void full_queue(void) {
    struct model m = {0};
    struct kt_test *t = start(&m);
    struct kt_msg msg = {.type = KT_MSG_USER};
    size_t i;
    CHECK(t);
    kt_test_type(t, "s");
    CHECK(m.ids[0] && kt_test_process_count(t) == 1);
    m.fail_at = m.attempts + 1;
    for (i = 0; i < 32; i++) { msg.tag = i; CHECK(kt_program_post(kt_test_program(t), &msg)); }
    kt_test_step(t);
    CHECK(!kt_test_running(t) && kt_test_status(t) == -1);
    CHECK(m.reported[0] && !kt_test_process(t, 0)->running);
    finish(t, &m);
}

static void partial_data(void) {
    struct model m = {0};
    struct kt_test *t = start(&m);
    CHECK(t);
    kt_test_type(t, "s");
    m.fail_at = m.attempts + 1;
    CHECK(kt_test_exit(t, m.ids[0], 0, "output"));
    CHECK(m.failed && m.cut && kt_test_running(t));
    kt_test_type(t, "\033[200~hello\033[201~");
    CHECK(m.paste_cut && kt_test_running(t));
    finish(t, &m);
}

int main(void) {
    int fds[2];
    size_t allocations, i;
    CHECK(pipe(fds) == 0);
    allocations = batch(fds[0], 0);
    for (i = 1; i <= allocations; i++) (void)batch(fds[0], i);
    refuse(fds[0], "q", 1);
    refuse(fds[0], "t", 2);
    refuse(fds[0], "w", 2);
    refuse(fds[0], "s", 1);
    refuse(fds[0], "e", 1);
    full_queue();
    partial_data();
    close(fds[0]); close(fds[1]);
    printf("allocator: %zu failure points, command ids, queue pressure and child results passed\n", allocations);
    return 0;
}
