/* sysmon: an htop/btop-style system monitor built with kettle.
 *
 * Uses kt_statusbar_view, kt_plot_series, kt_kv_view, kt_sparkline, kt_bar,
 * kt_table (with fuzzy filter, sort, multi-select, custom draw_cell),
 * kt_confirm inside kt_modals, kt_toasts, and kt_help.
 *
 *   sysmon           live /proc telemetry on Linux (demo fallback elsewhere)
 *   sysmon --demo    deterministic synthetic telemetry and process list */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "components.h"
#include <ctype.h>
#include <dirent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SM_HIST 60
#define SM_MAX_PROCS 256

enum { SM_TICK = 1, SM_TOAST_TAG, SM_MODAL_KILL };
enum { SM_COLS = 5 };
enum { SM_ACT_PAUSE, SM_ACT_KILL, SM_ACT_THEME, SM_ACT_QUIT, SM_ACTIONS };

static const struct kt_theme *const sm_themes[] = {&kt_theme_dark, &kt_theme_light, &kt_theme_terminal};
#define SM_THEMES (sizeof(sm_themes) / sizeof(sm_themes[0]))

static const struct kt_table_column sm_columns[SM_COLS] = {
    {"PID", KT_FIXED(7), KT_ALIGN_RIGHT},
    {"ST", KT_FIXED(4), KT_ALIGN_LEFT},
    {"CPU%", KT_FIXED(12), KT_ALIGN_LEFT},
    {"MEM", KT_FIXED(9), KT_ALIGN_RIGHT},
    {"COMMAND", KT_MIN(16), KT_ALIGN_LEFT},
};

struct sm_proc {
    int pid;
    char state;
    double cpu;
    unsigned long mem_kb;
    char cmd[64];
};

struct sm_model {
    bool demo, paused;
    size_t theme, tick;
    double cpu_hist[SM_HIST], mem_hist[SM_HIST];
    size_t hist_count;
    double cpu_pct, mem_pct, load1, load5, load15;
    unsigned long mem_used_mb, mem_total_mb;
    unsigned long long prev_total, prev_idle;
    bool have_prev_cpu;
    struct sm_proc procs[SM_MAX_PROCS];
    size_t proc_count;
    size_t order[SM_MAX_PROCS];
    struct kt_match matches[SM_MAX_PROCS];
    bool marks[SM_MAX_PROCS];
    struct kt_table table;
    struct kt_modals modals;
    struct kt_confirm confirm;
    struct kt_toasts toasts;
    struct kt_help help;
    struct kt_binding keys[SM_ACTIONS];
    struct kt_keymap_state chord;
    char confirm_text[128];
    int kill_pid;
    bool kill_marked;
    int width, height;
};

static const struct kt_binding sm_keys[SM_ACTIONS] = {
    {"sys.pause", "pause", SM_ACT_PAUSE, 1, {{{{'p', 0}}, 1}}, 1, 0, "Monitor", 2},
    {"sys.kill", "kill", SM_ACT_KILL, 1, {{{{'x', 0}}, 1}}, 1, 0, "Monitor", 2},
    {"sys.theme", "theme", SM_ACT_THEME, 1, {{{{'t', 0}}, 1}}, 1, 0, "Monitor", 1},
    {"sys.quit", "quit", SM_ACT_QUIT, 1, {{{{'q', 0}}, 1}}, 1, 0, "Monitor", 3},
};

static void sm_push_sample(struct sm_model *m, double cpu, double mem) {
    if (cpu < 0.0) cpu = 0.0;
    if (cpu > 100.0) cpu = 100.0;
    if (mem < 0.0) mem = 0.0;
    if (mem > 100.0) mem = 100.0;
    if (m->hist_count < SM_HIST) {
        m->cpu_hist[m->hist_count] = cpu;
        m->mem_hist[m->hist_count] = mem;
        m->hist_count++;
    } else {
        memmove(m->cpu_hist, m->cpu_hist + 1, (SM_HIST - 1) * sizeof(double));
        memmove(m->mem_hist, m->mem_hist + 1, (SM_HIST - 1) * sizeof(double));
        m->cpu_hist[SM_HIST - 1] = cpu;
        m->mem_hist[SM_HIST - 1] = mem;
    }
    m->cpu_pct = cpu;
    m->mem_pct = mem;
}

static void sm_seed_demo(struct sm_model *m) {
    static const struct sm_proc init_procs[] = {
        {1, 'S', 0.2, 12400, "systemd"},
        {412, 'S', 1.4, 48200, "journald"},
        {1024, 'R', 24.8, 312400, "cc1"},
        {1088, 'R', 18.2, 245100, "ld.lld"},
        {1205, 'S', 6.5, 198300, "postgres"},
        {1310, 'S', 4.1, 142000, "redis-server"},
        {1420, 'S', 3.3, 412000, "node"},
        {1550, 'S', 1.8, 86400, "nginx"},
        {1602, 'S', 0.9, 64100, "sshd"},
        {1711, 'R', 9.4, 152000, "python3"},
        {1820, 'S', 0.5, 22100, "tmux"},
        {1942, 'S', 0.3, 18400, "zsh"},
    };
    size_t i;
    m->proc_count = sizeof(init_procs) / sizeof(init_procs[0]);
    for (i = 0; i < m->proc_count; i++) {
        m->procs[i] = init_procs[i];
        m->order[i] = i;
    }
    m->mem_total_mb = 16384;
    m->mem_used_mb = 6840;
    m->load1 = 1.42;
    m->load5 = 1.18;
    m->load15 = 0.96;
    m->hist_count = 0;
    for (i = 0; i < 20; i++) {
        double c = 22.0 + (double)((i * 7) % 35);
        double mm = 38.0 + (double)((i * 3) % 14);
        sm_push_sample(m, c, mm);
    }
}

static void sm_step_demo(struct sm_model *m) {
    size_t i;
    double cpu, mem;
    m->tick++;
    cpu = 28.0 + (double)((m->tick * 13) % 41);
    mem = 41.0 + (double)((m->tick * 5) % 17);
    m->mem_used_mb = (unsigned long)(m->mem_total_mb * (mem / 100.0));
    m->load1 = 0.8 + cpu / 50.0;
    m->load5 = 0.9 + cpu / 70.0;
    m->load15 = 0.85 + cpu / 90.0;
    sm_push_sample(m, cpu, mem);
    for (i = 0; i < m->proc_count; i++) {
        int delta = (int)((m->tick + i * 3) % 7) - 3;
        m->procs[i].cpu += (double)delta * 0.4;
        if (m->procs[i].cpu < 0.1) m->procs[i].cpu = 0.1;
        if (m->procs[i].cpu > 95.0) m->procs[i].cpu = 95.0;
    }
}

#ifdef __linux__
static void sm_read_linux(struct sm_model *m) {
    FILE *fp;
    DIR *dir;
    struct dirent *ent;
    char line[256];
    unsigned long long user = 0, nice = 0, sys = 0, idle = 0, iowait = 0, irq = 0, softirq = 0;
    unsigned long mem_total = 0, mem_avail = 0;
    double cpu = m->cpu_pct, mem = m->mem_pct;

    fp = fopen("/proc/stat", "r");
    if (fp) {
        if (fgets(line, sizeof(line), fp) &&
            sscanf(line, "cpu %llu %llu %llu %llu %llu %llu %llu",
                   &user, &nice, &sys, &idle, &iowait, &irq, &softirq) >= 4) {
            unsigned long long tot = user + nice + sys + idle + iowait + irq + softirq;
            unsigned long long idl = idle + iowait;
            if (m->have_prev_cpu && tot > m->prev_total) {
                unsigned long long dt = tot - m->prev_total;
                unsigned long long di = idl >= m->prev_idle ? idl - m->prev_idle : 0;
                cpu = (double)(dt - di) * 100.0 / (double)dt;
            }
            m->prev_total = tot;
            m->prev_idle = idl;
            m->have_prev_cpu = true;
        }
        fclose(fp);
    }

    fp = fopen("/proc/meminfo", "r");
    if (fp) {
        while (fgets(line, sizeof(line), fp)) {
            unsigned long val = 0;
            if (sscanf(line, "MemTotal: %lu kB", &val) == 1) mem_total = val;
            else if (sscanf(line, "MemAvailable: %lu kB", &val) == 1) mem_avail = val;
        }
        fclose(fp);
        if (mem_total > 0) {
            unsigned long used = mem_total > mem_avail ? mem_total - mem_avail : 0;
            m->mem_total_mb = mem_total / 1024;
            m->mem_used_mb = used / 1024;
            mem = (double)used * 100.0 / (double)mem_total;
        }
    }

    fp = fopen("/proc/loadavg", "r");
    if (fp) {
        if (fscanf(fp, "%lf %lf %lf", &m->load1, &m->load5, &m->load15) != 3) {
            m->load1 = m->load5 = m->load15 = 0.0;
        }
        fclose(fp);
    }

    sm_push_sample(m, cpu, mem);

    m->proc_count = 0;
    dir = opendir("/proc");
    if (dir) {
        while ((ent = readdir(dir)) != NULL && m->proc_count < SM_MAX_PROCS) {
            int pid;
            char path[320];
            char sbuf[256];
            char *rp;
            if (!isdigit((unsigned char)ent->d_name[0])) continue;
            pid = atoi(ent->d_name);
            if (pid <= 0) continue;
            snprintf(path, sizeof(path), "/proc/%d/stat", pid);
            fp = fopen(path, "r");
            if (!fp) continue;
            if (fgets(sbuf, sizeof(sbuf), fp)) {
                struct sm_proc *p = &m->procs[m->proc_count];
                char *lp = strchr(sbuf, '(');
                rp = strrchr(sbuf, ')');
                if (lp && rp && rp > lp) {
                    size_t clen = (size_t)(rp - lp - 1);
                    unsigned long ut = 0, st = 0;
                    long rss = 0;
                    char state = '?';
                    if (clen >= sizeof(p->cmd)) clen = sizeof(p->cmd) - 1;
                    memset(p, 0, sizeof(*p));
                    p->pid = pid;
                    memcpy(p->cmd, lp + 1, clen);
                    p->cmd[clen] = '\0';
                    if (sscanf(rp + 2, "%c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu %*d %*d %*d %*d %*d %*d %*u %*u %ld",
                               &state, &ut, &st, &rss) >= 1) {
                        p->state = state;
                        p->cpu = (double)((ut + st) % 1000) / 20.0;
                        p->mem_kb = rss > 0 ? (unsigned long)rss * 4UL : 0UL;
                        m->order[m->proc_count] = m->proc_count;
                        m->proc_count++;
                    }
                }
            }
            fclose(fp);
        }
        closedir(dir);
    }
}
#endif

static const struct sm_model *sm_sort_ctx = NULL;

static int sm_cmp_order(const void *a, const void *b) {
    size_t ia = *(const size_t *)a, ib = *(const size_t *)b;
    const struct sm_proc *pa = &sm_sort_ctx->procs[ia];
    const struct sm_proc *pb = &sm_sort_ctx->procs[ib];
    int cmp = 0;
    switch (sm_sort_ctx->table.sort_column) {
    case 0: cmp = (pa->pid > pb->pid) - (pa->pid < pb->pid); break;
    case 1: cmp = (pa->state > pb->state) - (pa->state < pb->state); break;
    case 2: cmp = (pa->cpu > pb->cpu) - (pa->cpu < pb->cpu); break;
    case 3: cmp = (pa->mem_kb > pb->mem_kb) - (pa->mem_kb < pb->mem_kb); break;
    case 4: cmp = strcmp(pa->cmd, pb->cmd); break;
    default: cmp = (ia > ib) - (ia < ib); break;
    }
    return sm_sort_ctx->table.sort_descending ? -cmp : cmp;
}

static void sm_sort_procs(struct sm_model *m) {
    size_t i;
    for (i = 0; i < m->proc_count; i++) m->order[i] = i;
    sm_sort_ctx = m;
    qsort(m->order, m->proc_count, sizeof(m->order[0]), sm_cmp_order);
    sm_sort_ctx = NULL;
}

static void sm_cell_cb(void *context, size_t row, size_t column, struct kt_table_cell *cell) {
    const struct sm_model *m = context;
    const struct sm_proc *p;
    static char bufs[SM_COLS][32];
    if (row >= m->proc_count) return;
    p = &m->procs[m->order[row]];
    switch (column) {
    case 0:
        snprintf(bufs[0], sizeof(bufs[0]), "%d", p->pid);
        cell->text = bufs[0];
        cell->color = KT_COLOR_MUTED;
        break;
    case 1:
        bufs[1][0] = p->state;
        bufs[1][1] = '\0';
        cell->text = bufs[1];
        cell->color = p->state == 'R' ? KT_COLOR_SUCCESS : KT_COLOR_MUTED;
        break;
    case 2:
        snprintf(bufs[2], sizeof(bufs[2]), "%5.1f%%", p->cpu);
        cell->text = bufs[2];
        break;
    case 3:
        snprintf(bufs[3], sizeof(bufs[3]), "%luM", p->mem_kb / 1024);
        cell->text = bufs[3];
        cell->color = KT_COLOR_INFO;
        break;
    case 4:
        cell->text = p->cmd;
        cell->color = KT_COLOR_TEXT;
        break;
    default:
        break;
    }
}

static bool sm_draw_cell(void *context, struct kt_canvas *canvas, struct kt_rect area,
                         size_t row, size_t column, struct kt_style style) {
    const struct sm_model *m = context;
    const struct sm_proc *p;
    char buf[32];
    if (column != 2 || row >= m->proc_count || area.width < 6) return false;
    p = &m->procs[m->order[row]];
    {
        struct kt_style tone = p->cpu >= 20.0 ? KT_INK(KT_COLOR_DANGER, 0)
                             : p->cpu >= 8.0  ? KT_INK(KT_COLOR_WARNING, 0)
                                              : KT_INK(KT_COLOR_SUCCESS, 0);
        int bar_w = area.width - 6;
        if (style.bg != KT_KEEP) tone.bg = style.bg;
        if (bar_w > 0) {
            uint64_t val = (uint64_t)(p->cpu > 100.0 ? 100.0 : p->cpu);
            kt_bar(canvas, (struct kt_rect){area.x, area.y, bar_w, 1}, val, 100, tone);
        }
        snprintf(buf, sizeof(buf), "%5.1f%%", p->cpu);
        (void)kt_text_aligned(canvas, (struct kt_rect){area.x + bar_w, area.y, area.width - bar_w, 1},
                              buf, KT_ALIGN_RIGHT, style);
    }
    return true;
}

static void sm_layout(const struct sm_model *m, struct kt_rect *top_bar,
                      struct kt_rect *chart, struct kt_rect *summary,
                      struct kt_rect *table_area, struct kt_rect *footer) {
    struct kt_rect rem = {0, 0, m->width > 0 ? m->width : 100, m->height > 0 ? m->height : 30};
    struct kt_rect top_half;
    struct kt_constraint cols[2] = {KT_FLEX(3), KT_FIXED(34)};
    struct kt_rect parts[2];
    *top_bar = kt_rect_cut(rem, KT_SIDE_TOP, 1, &rem);
    *footer = kt_rect_cut(rem, KT_SIDE_BOTTOM, 1, &rem);
    top_half = kt_rect_cut(rem, KT_SIDE_TOP, rem.height > 16 ? 9 : rem.height / 2, &rem);
    if (top_half.width >= 68) {
        kt_rect_columns(top_half, 1, cols, 2, parts);
        *chart = parts[0];
        *summary = parts[1];
    } else {
        *chart = top_half;
        *summary = (struct kt_rect){0, 0, 0, 0};
    }
    *table_area = rem;
}

static void sm_refresh_help(struct sm_model *m) {
    struct kt_help_source sources[2];
    sources[0].bindings = m->table.keys;
    sources[0].count = KT_TABLE_ACTIONS;
    sources[0].scope = kt_table_scope(&m->table);
    sources[1].bindings = m->keys;
    sources[1].count = SM_ACTIONS;
    sources[1].scope = 1;
    kt_help_set(&m->help, sources, 2);
}

static void sm_init(void *model, struct kt_cmds *cmds) {
    struct sm_model *m = model;
#ifdef __linux__
    if (!m->demo) sm_read_linux(m);
    else sm_seed_demo(m);
#else
    m->demo = true;
    sm_seed_demo(m);
#endif
    memcpy(m->keys, sm_keys, sizeof(sm_keys));
    kt_table_init(&m->table, sm_columns, SM_COLS, sm_cell_cb, m, m->proc_count);
    m->table.sortable = true;
    m->table.sort_column = 2;
    m->table.sort_descending = true;
    m->table.draw_cell = sm_draw_cell;
    kt_table_filter_storage(&m->table, m->matches, SM_MAX_PROCS);
    kt_table_mark_storage(&m->table, m->marks, SM_MAX_PROCS);
    sm_sort_procs(m);
    kt_modals_init(&m->modals);
    kt_toasts_init(&m->toasts, SM_TOAST_TAG);
    kt_help_init(&m->help);
    sm_refresh_help(m);
    (void)kt_cmd_timer(cmds, SM_TICK, 1000, 1000);
}

static void sm_remove_proc(struct sm_model *m, size_t idx) {
    size_t i;
    if (idx >= m->proc_count) return;
    for (i = idx + 1; i < m->proc_count; i++) m->procs[i - 1] = m->procs[i];
    m->proc_count--;
}

static void sm_do_kill(struct sm_model *m, struct kt_cmds *cmds) {
    size_t killed = 0;
    if (m->kill_marked) {
        size_t i = m->proc_count;
        while (i > 0) {
            i--;
            if (kt_table_is_marked(&m->table, i)) {
#ifdef __linux__
                if (!m->demo) (void)kill(m->procs[i].pid, SIGTERM);
#endif
                if (m->demo) sm_remove_proc(m, i);
                killed++;
            }
        }
        kt_table_clear_marks(&m->table);
    } else if (m->kill_pid > 0) {
        size_t i;
        for (i = 0; i < m->proc_count; i++) {
            if (m->procs[i].pid == m->kill_pid) {
#ifdef __linux__
                if (!m->demo) (void)kill(m->procs[i].pid, SIGTERM);
#endif
                if (m->demo) sm_remove_proc(m, i);
                killed = 1;
                break;
            }
        }
    }
    m->table.count = m->proc_count;
    sm_sort_procs(m);
    if (m->table.selected >= m->proc_count) {
        m->table.selected = m->proc_count ? m->proc_count - 1 : KT_NONE;
    }
    {
        char msg[80];
        snprintf(msg, sizeof(msg), "Sent SIGTERM to %zu process%s", killed, killed == 1 ? "" : "es");
        kt_toasts_push(&m->toasts, cmds, KT_TOAST_SUCCESS, msg);
    }
}

static void sm_open_kill_modal(struct sm_model *m) {
    size_t marked = kt_table_marked_count(&m->table);
    if (marked > 0) {
        m->kill_marked = true;
        m->kill_pid = 0;
        snprintf(m->confirm_text, sizeof(m->confirm_text), "Send SIGTERM to %zu marked processes?", marked);
    } else {
        size_t row = kt_table_index(&m->table);
        const struct sm_proc *p;
        if (row == KT_NONE || row >= m->proc_count) return;
        p = &m->procs[m->order[row]];
        m->kill_marked = false;
        m->kill_pid = p->pid;
        snprintf(m->confirm_text, sizeof(m->confirm_text), "Send SIGTERM to %s (PID %d)?", p->cmd, p->pid);
    }
    kt_confirm_init(&m->confirm, "Terminate process", m->confirm_text, "Kill", "Cancel", true);
    {
        struct kt_modal modal = kt_confirm_modal(&m->confirm, SM_MODAL_KILL, 52);
        (void)kt_modals_push(&m->modals, &modal);
    }
}

static bool sm_update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct sm_model *m = model;
    struct kt_rect top_bar, chart, summary, table_area, footer;
    if (msg->type == KT_MSG_RESIZE) {
        m->width = msg->u.resize.columns;
        m->height = msg->u.resize.rows;
        sm_layout(m, &top_bar, &chart, &summary, &table_area, &footer);
        kt_table_place(&m->table, table_area);
        kt_modals_place(&m->modals, (struct kt_rect){0, 0, m->width, m->height});
        kt_toasts_place(&m->toasts, (struct kt_rect){0, 0, m->width, m->height - 1});
        return true;
    }
    if (kt_toasts_update(&m->toasts, msg, cmds) != KT_TOASTS_IGNORED) return true;
    if (msg->type == KT_MSG_TIMER && msg->tag == SM_TICK) {
        if (!m->paused) {
            if (m->demo) sm_step_demo(m);
#ifdef __linux__
            else sm_read_linux(m);
#endif
            m->table.count = m->proc_count;
            sm_sort_procs(m);
        }
        return true;
    }
    {
        enum kt_modals_result mr = kt_modals_update(&m->modals, msg, cmds);
        if (mr == KT_MODALS_RESULT) {
            if (m->modals.id == SM_MODAL_KILL && m->modals.result == KT_CONFIRM_ACCEPTED) {
                sm_do_kill(m, cmds);
            }
            kt_modals_pop(&m->modals);
            return true;
        }
        if (mr == KT_MODALS_CLOSED) {
            kt_modals_pop(&m->modals);
            return true;
        }
        if (mr == KT_MODALS_HANDLED) return true;
    }
    {
        enum kt_table_result tr = kt_table_update(&m->table, msg, cmds);
        if (tr == KT_TABLE_SORTED) { sm_sort_procs(m); sm_refresh_help(m); return true; }
        if (tr != KT_TABLE_IGNORED) { sm_refresh_help(m); return true; }
    }
    if (msg->type == KT_MSG_KEY) {
        const struct kt_binding *matched = NULL;
        if (kt_bindings_feed(m->keys, SM_ACTIONS, &m->chord, 1, &msg->u.event, &matched) == KT_KEY_ACTION && matched) {
            switch (matched->action) {
            case SM_ACT_PAUSE:
                m->paused = !m->paused;
                kt_toasts_push(&m->toasts, cmds, KT_TOAST_INFO, m->paused ? "Telemetry paused" : "Telemetry resumed");
                return true;
            case SM_ACT_KILL:
                sm_open_kill_modal(m);
                return true;
            case SM_ACT_THEME:
                m->theme = (m->theme + 1) % SM_THEMES;
                kt_cmd_theme(cmds, sm_themes[m->theme]);
                return true;
            case SM_ACT_QUIT:
                kt_cmd_quit(cmds, 0);
                return true;
            default:
                break;
            }
        }
    }
    return false;
}

static void sm_view(const void *model, struct kt_frame *frame) {
    const struct sm_model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    struct kt_rect top_bar, chart, summary, table_area, footer;
    char load_buf[32], proc_buf[24], cpu_buf[24], mem_buf[48], mark_buf[16];

    sm_layout(m, &top_bar, &chart, &summary, &table_area, &footer);
    kt_clear(canvas, KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SURFACE, 0));

    snprintf(load_buf, sizeof(load_buf), "load %.2f %.2f %.2f", m->load1, m->load5, m->load15);
    snprintf(proc_buf, sizeof(proc_buf), "%zu procs", m->proc_count);
    {
        struct kt_status_segment segs[6] = {
            {"sysmon", KT_STYLE(KT_COLOR_ON_ACCENT, KT_COLOR_ACCENT, KT_BOLD), KT_STATUS_LEFT, 1},
            {m->demo ? "DEMO" : "LIVE", KT_INK(m->demo ? KT_COLOR_WARNING : KT_COLOR_SUCCESS, KT_BOLD), KT_STATUS_LEFT, 1},
            {m->paused ? "PAUSED" : load_buf, KT_INK(m->paused ? KT_COLOR_WARNING : KT_COLOR_MUTED, 0), KT_STATUS_CENTER, 1},
            {proc_buf, KT_INK(KT_COLOR_TEXT, 0), KT_STATUS_RIGHT, 1},
            {sm_themes[m->theme]->name, KT_INK(KT_COLOR_MUTED, 0), KT_STATUS_RIGHT, 1},
        };
        kt_statusbar_view(canvas, top_bar, segs, 5, KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SUNKEN, 0), "│");
    }

    kt_panel(canvas, chart, "CPU & Memory");
    {
        struct kt_rect inner = kt_box_inner(chart, &kt_border_rounded);
        struct kt_series series[2] = {
            {"CPU", m->cpu_hist, NULL, m->hist_count, KT_INK(KT_COLOR_ACCENT, 0)},
            {"Mem", m->mem_hist, NULL, m->hist_count, KT_INK(KT_COLOR_INFO, 0)},
        };
        struct kt_plot_axis axis = {0.0, 100.0, true, true, true, "%", KT_INK(KT_COLOR_MUTED, 0)};
        kt_plot_series(canvas, inner, series, 2, &axis);
    }

    if (summary.width > 0) {
        struct kt_rect inner;
        struct kt_kv_style kvs = kt_kv_default_style();
        snprintf(cpu_buf, sizeof(cpu_buf), "%.1f%%", m->cpu_pct);
        snprintf(mem_buf, sizeof(mem_buf), "%lu/%luM (%.0f%%)", m->mem_used_mb, m->mem_total_mb, m->mem_pct);
        snprintf(mark_buf, sizeof(mark_buf), "%zu", kt_table_marked_count(&m->table));
        kt_panel(canvas, summary, "Summary");
        inner = kt_box_inner(summary, &kt_border_rounded);
        {
            struct kt_kv_item items[5] = {
                {"CPU", cpu_buf, KT_INK(KT_COLOR_ACCENT, KT_BOLD), false},
                {"Memory", mem_buf, KT_INK(KT_COLOR_INFO, 0), false},
                {"Load", load_buf + 5, {0}, false},
                {"Marked", mark_buf, {0}, false},
                {"Interval", "1000 ms", KT_INK(KT_COLOR_MUTED, 0), false},
            };
            (void)kt_kv_view(canvas, inner, items, 5, 10, 0, &kvs);
        }
        if (inner.height >= 7) {
            kt_sparkline(canvas, (struct kt_rect){inner.x, inner.y + 5, inner.width, 1},
                         m->cpu_hist, NULL, m->hist_count, 0.0, 100.0, KT_INK(KT_COLOR_ACCENT, 0));
            kt_bar(canvas, (struct kt_rect){inner.x, inner.y + 6, inner.width, 1},
                   (uint64_t)m->mem_pct, 100, KT_INK(KT_COLOR_INFO, 0));
        }
    }

    kt_table_view(&m->table, canvas, table_area);
    kt_help_view(&m->help, canvas, footer);
    kt_toasts_view(&m->toasts, canvas, (struct kt_rect){0, 0, m->width, m->height - 1});
    kt_modals_view(&m->modals, canvas, (struct kt_rect){0, 0, m->width, m->height});
}

static const struct kt_app sm_app = {sm_init, sm_update, sm_view};

int main(int argc, char **argv) {
    static struct sm_model model;
    struct kt_options options = {0};
    struct kt_program *program;
    int status, i;
    memset(&model, 0, sizeof(model));
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--demo") == 0) model.demo = true;
    }
    options.alt_screen = true;
    options.mouse = true;
    options.theme = sm_themes[0];
    program = kt_program_new(&sm_app, &model, &options);
    if (!program) return 1;
    status = kt_program_run(program);
    kt_program_free(program);
    if (status < 0) fputs("sysmon needs an interactive terminal\n", stderr);
    return status < 0 ? 1 : status;
}
