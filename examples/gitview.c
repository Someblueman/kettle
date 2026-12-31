/* gitview: a Git commit, file tree, and diff browser built with kettle.
 *
 * Uses kt_statusbar_view, kt_list (commits, filterable), kt_treeview
 * (changed files, collapsible, filterable), kt_diff (unified/split, C syntax
 * highlighting, hunk jump), kt_cmd_spawn (live git), kt_cmd_clipboard,
 * kt_toasts, and kt_help.
 *
 *   gitview           inspect the repository in the current directory
 *   gitview --demo    built-in 3-commit C repository demo */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "components.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GV_MAX_COMMITS 64
#define GV_MAX_DIFF_LINES 512
#define GV_MAX_TREE_NODES 64
#define GV_PATH_LEN 96

enum { GV_CMD_LOG = 1, GV_CMD_SHOW, GV_TOAST_TAG };
enum gv_focus { GV_FOCUS_COMMITS, GV_FOCUS_FILES, GV_FOCUS_DIFF, GV_FOCUSES };
enum { GV_ACT_TAB, GV_ACT_COPY, GV_ACT_THEME, GV_ACT_QUIT, GV_ACTIONS };

static const struct kt_theme *const gv_themes[] = {&kt_theme_dark, &kt_theme_light, &kt_theme_terminal};
#define GV_THEMES (sizeof(gv_themes) / sizeof(gv_themes[0]))

struct gv_commit {
    char hash[16];
    char subject[96];
    const char *patch;
    const char *const *files;
    size_t file_count;
};

static const char *const gv_demo_files_0[] = {"src", "main.c", "util.c"};
static const char gv_demo_patch_0[] =
    "diff --git a/src/main.c b/src/main.c\n"
    "--- a/src/main.c\n"
    "+++ b/src/main.c\n"
    "@@ -1,4 +1,5 @@\n"
    " #include <stdio.h>\n"
    " int main(void) {\n"
    "-    puts(\"hello\");\n"
    "+    puts(\"hello kettle\");\n"
    "+    return 0;\n"
    " }\n"
    "@@ -10,3 +11,4 @@\n"
    " int helper(int x) {\n"
    "-    return x;\n"
    "+    return x + 1;\n"
    " }\n";

static const char *const gv_demo_files_1[] = {"src", "parser.c"};
static const char gv_demo_patch_1[] =
    "diff --git a/src/parser.c b/src/parser.c\n"
    "--- a/src/parser.c\n"
    "+++ b/src/parser.c\n"
    "@@ -20,4 +20,5 @@\n"
    " int parse_tok(const char *s) {\n"
    "     if (!s) return -1;\n"
    "-    return 0;\n"
    "+    if (*s == '#') return 2;\n"
    "+    return 1;\n"
    " }\n"
    "@@ -42,3 +43,3 @@\n"
    " int parse_end(void) {\n"
    "-    return -1;\n"
    "+    return 0;\n"
    " }\n";

static const char *const gv_demo_files_2[] = {"tests", "test_core.c"};
static const char gv_demo_patch_2[] =
    "diff --git a/tests/test_core.c b/tests/test_core.c\n"
    "--- a/tests/test_core.c\n"
    "+++ b/tests/test_core.c\n"
    "@@ -1,4 +1,5 @@\n"
    " #include <assert.h>\n"
    " int test_ok(void) {\n"
    "-    assert(1);\n"
    "+    assert(1 == 1);\n"
    "+    return 0;\n"
    " }\n";

struct gv_model {
    bool demo, live_loading;
    size_t theme, active_commit;
    enum gv_focus focus;
    struct gv_commit commits[GV_MAX_COMMITS];
    size_t commit_count;
    struct kt_match commit_matches[GV_MAX_COMMITS];
    struct kt_list commit_list;
    struct kt_tree_node tree_nodes[GV_MAX_TREE_NODES];
    char tree_labels[GV_MAX_TREE_NODES][GV_PATH_LEN];
    bool tree_vis[GV_MAX_TREE_NODES];
    size_t tree_count;
    struct kt_treeview files;
    struct kt_diff_line diff_lines[GV_MAX_DIFF_LINES];
    size_t diff_count;
    struct kt_diff diff;
    char *patch_buf;
    struct kt_toasts toasts;
    struct kt_help help;
    struct kt_binding keys[GV_ACTIONS];
    struct kt_keymap_state chord;
    int width, height;
};

static const struct kt_binding gv_keys[GV_ACTIONS] = {
    {"git.tab", "pane", GV_ACT_TAB, 1, {{{{KT_KEY_TAB, 0}}, 1}}, 1, 0, "Nav", 3},
    {"git.copy", "copy hash", GV_ACT_COPY, 1, {{{{'c', 0}}, 1}}, 1, 0, "Git", 2},
    {"git.theme", "theme", GV_ACT_THEME, 1, {{{{'t', 0}}, 1}}, 1, 0, "View", 1},
    {"git.quit", "quit", GV_ACT_QUIT, 1, {{{{'q', 0}}, 1}}, 1, 0, "View", 3},
};

static void gv_free_patch(struct gv_model *m) {
    free(m->patch_buf);
    m->patch_buf = NULL;
}

static void gv_build_tree_from_patch(struct gv_model *m, const struct gv_commit *c, const char *patch, size_t len) {
    size_t n = 0;
    if (c && c->files && c->file_count >= 2 && m->demo) {
        size_t i;
        snprintf(m->tree_labels[n], GV_PATH_LEN, "%s", c->files[0]);
        m->tree_nodes[n] = (struct kt_tree_node){m->tree_labels[n], n, 0, true, {0}};
        n++;
        for (i = 1; i < c->file_count && n < GV_MAX_TREE_NODES; i++) {
            snprintf(m->tree_labels[n], GV_PATH_LEN, "%s", c->files[i]);
            m->tree_nodes[n] = (struct kt_tree_node){m->tree_labels[n], n, 1, true, {0}};
            n++;
        }
    } else {
        size_t pos = 0;
        snprintf(m->tree_labels[n], GV_PATH_LEN, "changed");
        m->tree_nodes[n] = (struct kt_tree_node){m->tree_labels[n], n, 0, true, {0}};
        n++;
        while (patch && pos < len && n < GV_MAX_TREE_NODES) {
            size_t start = pos, llen;
            while (pos < len && patch[pos] != '\n') pos++;
            llen = pos - start;
            if (pos < len && patch[pos] == '\n') pos++;
            if (llen > 14 && memcmp(patch + start, "diff --git a/", 13) == 0) {
                const char *p = patch + start + 13;
                const char *sp = memchr(p, ' ', llen - 13);
                size_t plen = sp ? (size_t)(sp - p) : (llen - 13);
                if (plen >= GV_PATH_LEN) plen = GV_PATH_LEN - 1;
                memcpy(m->tree_labels[n], p, plen);
                m->tree_labels[n][plen] = '\0';
                m->tree_nodes[n] = (struct kt_tree_node){m->tree_labels[n], n, 1, true, {0}};
                n++;
            }
        }
    }
    m->tree_count = n;
    (void)kt_treeview_init(&m->files, m->tree_nodes, m->tree_count);
    m->files.status_line = true;
    m->files.focused = (m->focus == GV_FOCUS_FILES);
    kt_treeview_filter_storage(&m->files, m->tree_vis, GV_MAX_TREE_NODES);
}

static void gv_apply_patch(struct gv_model *m, size_t idx, const char *patch, size_t len) {
    m->active_commit = idx;
    m->diff_count = kt_diff_parse(patch, len, m->diff_lines, GV_MAX_DIFF_LINES);
    kt_diff_set(&m->diff, m->diff_lines, m->diff_count);
    gv_build_tree_from_patch(m, idx < m->commit_count ? &m->commits[idx] : NULL, patch, len);
}

static void gv_seed_demo(struct gv_model *m) {
    m->demo = true;
    m->commit_count = 3;
    snprintf(m->commits[0].hash, sizeof(m->commits[0].hash), "a1b2c3d");
    snprintf(m->commits[0].subject, sizeof(m->commits[0].subject), "feat: greet kettle in main");
    m->commits[0].patch = gv_demo_patch_0;
    m->commits[0].files = gv_demo_files_0;
    m->commits[0].file_count = sizeof(gv_demo_files_0) / sizeof(gv_demo_files_0[0]);

    snprintf(m->commits[1].hash, sizeof(m->commits[1].hash), "e4f5g6h");
    snprintf(m->commits[1].subject, sizeof(m->commits[1].subject), "fix: handle comment tokens");
    m->commits[1].patch = gv_demo_patch_1;
    m->commits[1].files = gv_demo_files_1;
    m->commits[1].file_count = sizeof(gv_demo_files_1) / sizeof(gv_demo_files_1[0]);

    snprintf(m->commits[2].hash, sizeof(m->commits[2].hash), "9i8j7k6");
    snprintf(m->commits[2].subject, sizeof(m->commits[2].subject), "test: tighten core assertion");
    m->commits[2].patch = gv_demo_patch_2;
    m->commits[2].files = gv_demo_files_2;
    m->commits[2].file_count = sizeof(gv_demo_files_2) / sizeof(gv_demo_files_2[0]);

    m->commit_list.count = m->commit_count;
    m->commit_list.selected = 0;
    gv_apply_patch(m, 0, m->commits[0].patch, strlen(m->commits[0].patch));
}

static void gv_spawn_log(struct gv_model *m, struct kt_cmds *cmds) {
    static char *argv[] = {"git", "log", "--oneline", "-n", "40", NULL};
    struct kt_spawn spawn = {0};
    spawn.argv = argv;
    spawn.budget_ms = 5000;
    m->live_loading = kt_cmd_spawn(cmds, GV_CMD_LOG, &spawn) != 0;
}

static void gv_spawn_show(struct gv_model *m, size_t idx, struct kt_cmds *cmds) {
    static char hash_arg[24];
    static char *argv[5];
    struct kt_spawn spawn = {0};
    if (idx >= m->commit_count) return;
    snprintf(hash_arg, sizeof(hash_arg), "%s", m->commits[idx].hash);
    argv[0] = "git";
    argv[1] = "show";
    argv[2] = "--patch";
    argv[3] = hash_arg;
    argv[4] = NULL;
    spawn.argv = argv;
    spawn.budget_ms = 5000;
    m->active_commit = idx;
    (void)kt_cmd_spawn(cmds, GV_CMD_SHOW, &spawn);
}

static void gv_commit_item(void *context, size_t index, struct kt_list_item *item) {
    const struct gv_model *m = context;
    if (index >= m->commit_count) return;
    item->title = m->commits[index].subject;
    item->detail = m->commits[index].hash;
    item->icon = "\xe2\x97\x8f";
    item->icon_color = index == m->active_commit ? KT_COLOR_ACCENT : KT_COLOR_MUTED;
}

static void gv_layout(const struct gv_model *m, struct kt_rect *top_bar,
                      struct kt_rect *commits_rect, struct kt_rect *files_rect,
                      struct kt_rect *diff_rect, struct kt_rect *footer) {
    struct kt_rect rem = {0, 0, m->width > 0 ? m->width : 120, m->height > 0 ? m->height : 30};
    struct kt_constraint cols[2] = {KT_FIXED(rem.width >= 90 ? 34 : rem.width / 3), KT_FLEX(1)};
    struct kt_constraint left_rows[2] = {KT_FLEX(1), KT_FLEX(1)};
    struct kt_rect lr[2], rr[2];
    *top_bar = kt_rect_cut(rem, KT_SIDE_TOP, 1, &rem);
    *footer = kt_rect_cut(rem, KT_SIDE_BOTTOM, 1, &rem);
    kt_rect_columns(rem, 1, cols, 2, lr);
    kt_rect_rows(lr[0], 0, left_rows, 2, rr);
    *commits_rect = rr[0];
    *files_rect = rr[1];
    *diff_rect = lr[1];
}

static void gv_sync_focus(struct gv_model *m) {
    m->commit_list.focused = (m->focus == GV_FOCUS_COMMITS);
    m->files.focused = (m->focus == GV_FOCUS_FILES);
}

static void gv_refresh_help(struct gv_model *m) {
    struct kt_help_source sources[2];
    if (m->focus == GV_FOCUS_COMMITS) {
        sources[0].bindings = m->commit_list.keys;
        sources[0].count = KT_LIST_ACTIONS;
        sources[0].scope = kt_list_scope(&m->commit_list);
    } else if (m->focus == GV_FOCUS_FILES) {
        sources[0].bindings = m->files.keys;
        sources[0].count = KT_TREEVIEW_ACTIONS;
        sources[0].scope = kt_treeview_scope(&m->files);
    } else {
        sources[0].bindings = m->diff.keys;
        sources[0].count = KT_DIFF_ACTIONS;
        sources[0].scope = kt_diff_scope(&m->diff);
    }
    sources[1].bindings = m->keys;
    sources[1].count = GV_ACTIONS;
    sources[1].scope = 1;
    kt_help_set(&m->help, sources, 2);
}

static void gv_place_all(struct gv_model *m) {
    struct kt_rect top_bar, commits_rect, files_rect, diff_rect, footer;
    gv_layout(m, &top_bar, &commits_rect, &files_rect, &diff_rect, &footer);
    kt_list_place(&m->commit_list, kt_box_inner(commits_rect, &kt_border_rounded));
    kt_treeview_place(&m->files, kt_box_inner(files_rect, &kt_border_rounded));
    kt_diff_place(&m->diff, kt_box_inner(diff_rect, &kt_border_rounded));
    kt_toasts_place(&m->toasts, (struct kt_rect){0, 0, m->width, m->height - 1});
}

static void gv_init(void *model, struct kt_cmds *cmds) {
    struct gv_model *m = model;
    memcpy(m->keys, gv_keys, sizeof(gv_keys));
    kt_list_init(&m->commit_list, gv_commit_item, m, 0);
    m->commit_list.item_height = 2;
    kt_list_filter_storage(&m->commit_list, m->commit_matches, GV_MAX_COMMITS);
    (void)kt_treeview_init(&m->files, m->tree_nodes, 0);
    m->files.status_line = true;
    kt_treeview_filter_storage(&m->files, m->tree_vis, GV_MAX_TREE_NODES);
    kt_diff_init(&m->diff);
    m->diff.language = "c";
    kt_toasts_init(&m->toasts, GV_TOAST_TAG);
    kt_help_init(&m->help);
    if (m->demo) {
        gv_seed_demo(m);
    } else {
        gv_spawn_log(m, cmds);
    }
    gv_sync_focus(m);
    gv_refresh_help(m);
}

static void gv_handle_log(struct gv_model *m, const struct kt_process_result *res, struct kt_cmds *cmds) {
    size_t pos = 0;
    m->live_loading = false;
    if (res->failed || res->status != 0 || !res->output || res->length == 0) {
        gv_seed_demo(m);
        kt_toasts_push(&m->toasts, cmds, KT_TOAST_WARNING, "git unavailable; showing demo");
        return;
    }
    m->commit_count = 0;
    while (pos < res->length && m->commit_count < GV_MAX_COMMITS) {
        size_t start = pos, llen;
        const char *line, *sp;
        while (pos < res->length && res->output[pos] != '\n') pos++;
        llen = pos - start;
        if (pos < res->length && res->output[pos] == '\n') pos++;
        if (llen == 0) continue;
        line = res->output + start;
        sp = memchr(line, ' ', llen);
        if (!sp) continue;
        {
            size_t hlen = (size_t)(sp - line);
            size_t slen = llen - hlen - 1;
            if (hlen >= sizeof(m->commits[0].hash)) hlen = sizeof(m->commits[0].hash) - 1;
            if (slen >= sizeof(m->commits[0].subject)) slen = sizeof(m->commits[0].subject) - 1;
            memcpy(m->commits[m->commit_count].hash, line, hlen);
            m->commits[m->commit_count].hash[hlen] = '\0';
            memcpy(m->commits[m->commit_count].subject, sp + 1, slen);
            m->commits[m->commit_count].subject[slen] = '\0';
            m->commits[m->commit_count].patch = NULL;
            m->commits[m->commit_count].files = NULL;
            m->commits[m->commit_count].file_count = 0;
            m->commit_count++;
        }
    }
    m->commit_list.count = m->commit_count;
    m->commit_list.selected = m->commit_count ? 0 : KT_NONE;
    if (m->commit_count > 0) gv_spawn_show(m, 0, cmds);
}

static void gv_handle_show(struct gv_model *m, const struct kt_process_result *res) {
    if (res->failed || res->status != 0 || !res->output) return;
    gv_free_patch(m);
    m->patch_buf = malloc(res->length + 1);
    if (!m->patch_buf) return;
    memcpy(m->patch_buf, res->output, res->length);
    m->patch_buf[res->length] = '\0';
    gv_apply_patch(m, m->active_commit, m->patch_buf, res->length);
    gv_place_all(m);
}

static bool gv_update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct gv_model *m = model;
    if (msg->type == KT_MSG_RESIZE) {
        m->width = msg->u.resize.columns;
        m->height = msg->u.resize.rows;
        gv_place_all(m);
        return true;
    }
    if (kt_toasts_update(&m->toasts, msg, cmds) != KT_TOASTS_IGNORED) return true;
    if (msg->type == KT_MSG_PROCESS) {
        if (msg->tag == GV_CMD_LOG) gv_handle_log(m, &msg->u.process, cmds);
        else if (msg->tag == GV_CMD_SHOW) gv_handle_show(m, &msg->u.process);
        gv_place_all(m);
        return true;
    }
    if (msg->type == KT_MSG_KEY) {
        const struct kt_binding *matched = NULL;
        if (kt_bindings_feed(m->keys, GV_ACTIONS, &m->chord, 1, &msg->u.event, &matched) == KT_KEY_ACTION && matched) {
            switch (matched->action) {
            case GV_ACT_TAB:
                m->focus = (enum gv_focus)(((int)m->focus + 1) % GV_FOCUSES);
                gv_sync_focus(m);
                gv_refresh_help(m);
                return true;
            case GV_ACT_COPY:
                if (m->active_commit < m->commit_count) {
                    const char *h = m->commits[m->active_commit].hash;
                    kt_cmd_clipboard(cmds, h, strlen(h));
                    kt_toasts_push(&m->toasts, cmds, KT_TOAST_SUCCESS, "Copied commit hash");
                }
                return true;
            case GV_ACT_THEME:
                m->theme = (m->theme + 1) % GV_THEMES;
                kt_cmd_theme(cmds, gv_themes[m->theme]);
                return true;
            case GV_ACT_QUIT:
                kt_cmd_quit(cmds, 0);
                return true;
            default:
                break;
            }
        }
    }
    if (m->focus == GV_FOCUS_COMMITS) {
        enum kt_list_result lr = kt_list_update(&m->commit_list, msg, cmds);
        if (lr == KT_LIST_MOVED || lr == KT_LIST_CHOSEN) {
            size_t idx = kt_list_index(&m->commit_list);
            if (idx != KT_NONE && idx < m->commit_count) {
                if (m->demo && m->commits[idx].patch) {
                    gv_apply_patch(m, idx, m->commits[idx].patch, strlen(m->commits[idx].patch));
                } else {
                    gv_spawn_show(m, idx, cmds);
                }
                gv_place_all(m);
            }
            gv_refresh_help(m);
            return true;
        }
        if (lr != KT_LIST_IGNORED) { gv_refresh_help(m); return true; }
    } else if (m->focus == GV_FOCUS_FILES) {
        if (kt_treeview_update(&m->files, msg, cmds) != KT_TREEVIEW_IGNORED) {
            gv_refresh_help(m);
            return true;
        }
    } else {
        if (kt_diff_update(&m->diff, msg, cmds) != KT_DIFF_IGNORED) {
            gv_refresh_help(m);
            return true;
        }
    }
    return false;
}

static void gv_view(const void *model, struct kt_frame *frame) {
    const struct gv_model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    struct kt_rect top_bar, commits_rect, files_rect, diff_rect, footer;
    const char *focus_name = m->focus == GV_FOCUS_COMMITS ? "Commits"
                           : m->focus == GV_FOCUS_FILES   ? "Files"
                                                          : "Diff";
    const char *hash = (m->active_commit < m->commit_count) ? m->commits[m->active_commit].hash : "-";

    gv_layout(m, &top_bar, &commits_rect, &files_rect, &diff_rect, &footer);
    kt_clear(canvas, KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SURFACE, 0));

    {
        struct kt_status_segment segs[5] = {
            {"gitview", KT_STYLE(KT_COLOR_ON_ACCENT, KT_COLOR_ACCENT, KT_BOLD), KT_STATUS_LEFT, 1},
            {m->demo ? "DEMO" : "LIVE", KT_INK(m->demo ? KT_COLOR_WARNING : KT_COLOR_SUCCESS, KT_BOLD), KT_STATUS_LEFT, 1},
            {hash, KT_INK(KT_COLOR_INFO, 0), KT_STATUS_CENTER, 1},
            {m->diff.mode == KT_DIFF_SPLIT ? "SPLIT" : "UNIFIED", KT_INK(KT_COLOR_TEXT, 0), KT_STATUS_RIGHT, 1},
            {focus_name, KT_INK(KT_COLOR_ACCENT, KT_BOLD), KT_STATUS_RIGHT, 1},
        };
        kt_statusbar_view(canvas, top_bar, segs, 5, KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SUNKEN, 0), "│");
    }

    kt_panel_styled(canvas, commits_rect, "Commits",
                    KT_INK(m->focus == GV_FOCUS_COMMITS ? KT_COLOR_ACCENT : KT_COLOR_BORDER, 0),
                    KT_INK(m->focus == GV_FOCUS_COMMITS ? KT_COLOR_ACCENT : KT_COLOR_MUTED, KT_BOLD));
    kt_list_view(&m->commit_list, canvas, kt_box_inner(commits_rect, &kt_border_rounded));

    kt_panel_styled(canvas, files_rect, "Files",
                    KT_INK(m->focus == GV_FOCUS_FILES ? KT_COLOR_ACCENT : KT_COLOR_BORDER, 0),
                    KT_INK(m->focus == GV_FOCUS_FILES ? KT_COLOR_ACCENT : KT_COLOR_MUTED, KT_BOLD));
    kt_treeview_view(&m->files, canvas, kt_box_inner(files_rect, &kt_border_rounded));

    kt_panel_styled(canvas, diff_rect, "Diff",
                    KT_INK(m->focus == GV_FOCUS_DIFF ? KT_COLOR_ACCENT : KT_COLOR_BORDER, 0),
                    KT_INK(m->focus == GV_FOCUS_DIFF ? KT_COLOR_ACCENT : KT_COLOR_MUTED, KT_BOLD));
    kt_diff_view(&m->diff, canvas, kt_box_inner(diff_rect, &kt_border_rounded));

    kt_help_view(&m->help, canvas, footer);
    kt_toasts_view(&m->toasts, canvas, (struct kt_rect){0, 0, m->width, m->height - 1});
}

static const struct kt_app gv_app = {gv_init, gv_update, gv_view};

int main(int argc, char **argv) {
    static struct gv_model model;
    struct kt_options options = {0};
    struct kt_program *program;
    int status, i;
    memset(&model, 0, sizeof(model));
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--demo") == 0) model.demo = true;
    }
    options.alt_screen = true;
    options.mouse = true;
    options.theme = gv_themes[0];
    program = kt_program_new(&gv_app, &model, &options);
    if (!program) return 1;
    status = kt_program_run(program);
    kt_program_free(program);
    gv_free_patch(&model);
    if (status < 0) fputs("gitview needs an interactive terminal\n", stderr);
    return status < 0 ? 1 : status;
}
