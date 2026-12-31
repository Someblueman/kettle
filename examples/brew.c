/* brew: a tea timer with a pretend kettle.
 *
 *   Choose a tea and press Enter. The kettle heats to the right temperature,
 *   the tea steeps for its time, and a notification says when it is ready.
 *   'n' adds a tea of your own, 't' changes the theme, 'q' quits.
 *
 *   brew           steeps in real minutes
 *   brew --fast    one second counts as twenty
 *
 * The kettle is drawn from half blocks, two pixels to a cell. Everything that
 * moves shares one clock, which stops when nothing is brewing. */
#include "components.h"
#include <stdlib.h>
#include <string.h>

/* ---- teas ----------------------------------------------------------------- */

#define NAME_LIMIT 24
struct tea { char name[NAME_LIMIT * 4 + 1]; int degrees, seconds; kt_color color; const char *notes; };
#define TEAS_MAX 24
static const struct tea stock[] = {
    {"Sencha", 75, 90, KT_HEX(0x8FBF5A), "Grassy and bright. Hotter water makes it bitter."},
    {"Gyokuro", 60, 120, KT_HEX(0x5E9E5A), "Shaded for weeks before the harvest. Sweet and thick."},
    {"Jasmine", 80, 150, KT_HEX(0xD9CF7A), "Green tea scented with fresh flowers, night after night."},
    {"White peony", 80, 240, KT_HEX(0xE6D9B0), "Young buds and leaves. Soft, with a little melon."},
    {"Oolong", 90, 180, KT_HEX(0xD99A4E), "Half way between green and black. Good for many cups."},
    {"Darjeeling", 95, 180, KT_HEX(0xC97B3D), "The first flush is light and smells of muscat grapes."},
    {"Assam", 100, 240, KT_HEX(0xA8482C), "Strong and malty. It can take the milk."},
    {"Earl Grey", 100, 210, KT_HEX(0x8C5A3C), "Black tea with oil of bergamot."},
    {"Rooibos", 100, 360, KT_HEX(0xC2452D), "Not a tea at all, so it never turns bitter."},
    {"Peppermint", 100, 300, KT_HEX(0x6CC0A0), "Cover the cup, or the best part flies away."}};
#define STOCK (sizeof(stock) / sizeof(stock[0]))
static const char *const degrees[] = {"70", "80", "90", "100"};
static const char *const minutes[] = {"1", "2", "3", "4", "5"};

/* ---- model ---------------------------------------------------------------- */

enum phase { IDLE, HEATING, STEEPING, READY };
enum { MOTION = 1, TOAST };                         /* timer tags                */
enum { OWN_TEA = 1, STOP, KEYS };                   /* dialogs                   */
enum { DO_NEW, DO_STOP, DO_THEME, DO_QUIT, ACTIONS };
enum { ALWAYS = 1, WORKING = 2 };                   /* when a key is live        */
#define ROOM 20
#define HISTORY 56
#define KETTLE_WIDTH 46
#define MIN_COLUMNS 74
#define MIN_ROWS 24

struct model {
    struct tea teas[TEAS_MAX];
    size_t count, brewing, theme;
    enum phase phase;
    double water, steeped, speed;                   /* degrees; seconds; factor  */
    double history[HISTORY];
    size_t readings, ticks, every;                  /* every so many ticks       */
    uint64_t last_tick, steep_start;                /* monotonic milliseconds    */
    bool too_small;
    struct kt_motion motion;
    struct kt_list list;
    struct kt_help help;
    struct kt_toasts toasts;
    struct kt_modals modals;
    struct kt_confirm confirm;
    struct kt_form form;
    struct kt_field fields[3];
    struct kt_textinput name;
    struct kt_binding keys[ACTIONS];
    struct kt_keymap_state chord;
};

/* A theme is data. This one is the kettle's own. */
static const struct kt_theme copper = {"copper", {
    [KT_TOKEN_TEXT] = {.color = KT_HEX(0xF3E6D3)},      [KT_TOKEN_MUTED] = {.color = KT_HEX(0xB79F88)},
    [KT_TOKEN_FAINT] = {.color = KT_HEX(0x84705F)},     [KT_TOKEN_SURFACE] = {.color = KT_HEX(0x1D1613)},
    [KT_TOKEN_RAISED] = {.color = KT_HEX(0x2B211C)},    [KT_TOKEN_SUNKEN] = {.color = KT_HEX(0x130E0C)},
    [KT_TOKEN_SELECTION] = {.color = KT_HEX(0x5A2F1C), .ansi16 = KT_INDEX(1), .plain = KT_REVERSE},
    [KT_TOKEN_ON_SELECTION] = {.color = KT_HEX(0xFFF6EA)},
    [KT_TOKEN_BORDER] = {.color = KT_HEX(0x59463A)},    [KT_TOKEN_ACCENT] = {.color = KT_HEX(0xF0914A)},
    [KT_TOKEN_ON_ACCENT] = {.color = KT_HEX(0x24110A)}, [KT_TOKEN_SUCCESS] = {.color = KT_HEX(0x9CCB7A)},
    [KT_TOKEN_WARNING] = {.color = KT_HEX(0xF4C04F)},   [KT_TOKEN_DANGER] = {.color = KT_HEX(0xEE6A4D)},
    [KT_TOKEN_INFO] = {.color = KT_HEX(0x7DB9B6)}}};
static const struct kt_theme *const themes[] = {&copper, &kt_theme_dark, &kt_theme_light, &kt_theme_terminal};
#define THEMES (sizeof(themes) / sizeof(themes[0]))

#define KEY(id, name, label, when, priority, character) \
    {name, label, id, when, {{{{character, 0}}, 1}}, 1, 0, "Brew", priority}
static const struct kt_binding keys[ACTIONS] = {
    KEY(DO_NEW, "brew.new", "new tea", ALWAYS, 5, 'n'),
    KEY(DO_STOP, "brew.stop", "stop", WORKING, 8, 'x'), KEY(DO_THEME, "view.theme", "theme", ALWAYS, 4, 't'),
    KEY(DO_QUIT, "quit", "quit", ALWAYS, 7, 'q')};

static bool working(const struct model *m) { return m->phase == HEATING || m->phase == STEEPING; }

static size_t chosen(const struct model *m) {
    size_t index = kt_list_index(&m->list);
    return index == KT_NONE ? 0 : index;
}

/* ---- update --------------------------------------------------------------- */

static uint32_t live(const struct model *m) { return ALWAYS | (working(m) ? (uint32_t)WORKING : 0); }

static void refresh_help(struct model *m) {
    struct kt_help_source sources[3];
    m->list.keys[KT_LIST_CHOOSE].scope = working(m) ? 0 : KT_LIST_SCOPE_BROWSE;   /* one kettle */
    sources[0] = (struct kt_help_source){m->list.keys, KT_LIST_ACTIONS, kt_list_scope(&m->list)};
    sources[1] = (struct kt_help_source){m->keys, ACTIONS, live(m)};
    sources[2] = (struct kt_help_source){m->help.keys, KT_HELP_ACTIONS, kt_help_scope(&m->help)};
    (void)kt_help_set(&m->help, sources, 3);
}

static void enter(struct model *m, enum phase phase, struct kt_cmds *cmds) {
    m->phase = phase;
    kt_motion_want(&m->motion, working(m), cmds);
}

static void brew(struct model *m, struct kt_cmds *cmds) {
    m->brewing = chosen(m);
    m->water = ROOM;
    m->steeped = 0;
    m->readings = m->ticks = 0;
    m->every = 1;
    m->last_tick = kt_cmd_now(cmds);
    enter(m, HEATING, cmds);
}

/* The whole brew in a fixed number of readings: when they are full, every
 * other one goes and the rest stand for twice as long. */
static void read_water(struct model *m) {
    if (m->ticks++ % m->every) return;
    if (m->readings == HISTORY) {
        size_t i;
        for (i = 0; i < HISTORY / 2; i++) m->history[i] = m->history[2 * i + 1];
        m->readings = HISTORY / 2;
        m->every *= 2;
    }
    m->history[m->readings++] = m->water;
}

/* One tick of the clock. */
static void simmer(struct model *m, struct kt_cmds *cmds) {
    const struct tea *tea = &m->teas[m->brewing];
    double seconds = m->motion.interval_ms / 1000.0;
    if (m->phase == HEATING) {
        m->water += seconds * (4 + (tea->degrees + 12 - m->water) * 0.32);
        if (m->water >= tea->degrees) {
            m->water = tea->degrees;
            m->steep_start = m->last_tick;
            enter(m, STEEPING, cmds);
        }
    } else if (m->phase == STEEPING) {
        m->steeped = (m->last_tick - m->steep_start) * m->speed / 1000.0;
        if (m->steeped >= tea->seconds) {
            char text[KT_TOAST_TEXT];
            snprintf(text, sizeof(text), "Your %s is ready", tea->name);
            kt_toasts_push(&m->toasts, cmds, KT_TOAST_SUCCESS, text);
            m->steeped = tea->seconds;
            enter(m, READY, cmds);
        }
        m->water = tea->degrees - m->steeped * 0.03;
    }
    read_water(m);
}

static void open_modal(struct model *m, struct kt_modal modal) { (void)kt_modals_push(&m->modals, &modal); }

static void perform(struct model *m, uint32_t action, struct kt_cmds *cmds) {
    switch (action) {
    case DO_NEW:
        if (m->count >= TEAS_MAX) {
            char text[64];
            snprintf(text, sizeof(text), "Tea list full (%d teas)", TEAS_MAX);
            kt_toasts_push(&m->toasts, cmds, KT_TOAST_WARNING, text);
            break;
        }
        kt_textinput_set(&m->name, "");
        kt_form_focus(&m->form, 0);
        open_modal(m, kt_form_modal(&m->form, OWN_TEA, 48));
        break;
    case DO_STOP:
        kt_confirm_init(&m->confirm, "Stop", "Pour this one away?", "Pour", "Keep", true);
        open_modal(m, kt_confirm_modal(&m->confirm, STOP, 40));
        break;
    case DO_THEME: m->theme = (m->theme + 1) % THEMES; kt_cmd_theme(cmds, themes[m->theme]); break;
    default: kt_cmd_quit(cmds, 0); break;
    }
}

static void add_tea(struct model *m) {
    struct tea *tea;
    if (m->count >= TEAS_MAX) return;
    tea = &m->teas[m->count];
    snprintf(tea->name, sizeof(tea->name), "%s", kt_textinput_value(&m->name));
    tea->degrees = 70 + 10 * (int)m->fields[1].choice;
    tea->seconds = 60 * (1 + (int)m->fields[2].choice);
    tea->color = KT_COLOR_ACCENT;
    tea->notes = "Your own.";
    kt_list_set_count(&m->list, ++m->count);
    (void)kt_list_select(&m->list, m->count - 1);
}

static void answered(struct model *m, struct kt_cmds *cmds) {
    uint32_t id = m->modals.id;
    int result = m->modals.result;
    if (id == OWN_TEA && result != KT_FORM_SUBMITTED && result != KT_FORM_CANCELLED) return;   /* still filling it in */
    kt_modals_pop(&m->modals);
    if (id == OWN_TEA && result == KT_FORM_SUBMITTED) add_tea(m);
    if (id == STOP && result == KT_CONFIRM_ACCEPTED) enter(m, IDLE, cmds);
}

static bool input(struct model *m, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct kt_keymap map = {m->keys, ACTIONS};
    const struct kt_binding *binding;
    enum kt_modals_result dialog = kt_modals_update(&m->modals, msg, cmds);
    if (dialog == KT_MODALS_RESULT) answered(m, cmds);
    if (dialog != KT_MODALS_IGNORED) return true;
    if (kt_toasts_update(&m->toasts, msg, cmds) != KT_TOASTS_IGNORED) return true;
    switch (kt_list_update(&m->list, msg, cmds)) {
    case KT_LIST_CHOSEN:
        if (!working(m)) brew(m, cmds);
        return true;
    case KT_LIST_IGNORED: break;
    default: return true;
    }
    if (kt_help_update(&m->help, msg, cmds) == KT_HELP_OPENED) {
        open_modal(m, kt_help_modal(&m->help, KEYS, 0));
        return true;
    }
    if (msg->type != KT_MSG_KEY) return false;
    if (kt_keymap_feed(&map, &m->chord, live(m), &msg->u.event, &binding) ==
        KT_KEY_ACTION) perform(m, binding->action, cmds);
    return true;
}

static void place(struct model *m, int columns, int rows) {
    m->too_small = columns < MIN_COLUMNS || rows < MIN_ROWS;
    if (m->too_small) return;
    kt_list_place(&m->list, (struct kt_rect){1, 3, 21, rows - 5});
    kt_toasts_place(&m->toasts, (struct kt_rect){0, 0, columns - 1, rows - 2});
    kt_modals_place(&m->modals, (struct kt_rect){0, 0, columns, rows});
}

static bool update(void *model, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct model *m = model;
    bool handled = true;
    if (msg->type == KT_MSG_RESIZE) place(m, msg->u.resize.columns, msg->u.resize.rows);
    else if (kt_motion_update(&m->motion, msg)) {
        uint64_t at = msg->u.timer.now_ms;
        /* Advance the animation once. Catch the kettle up to the real clock
         * in fixed steps, stopping at Ready even after a long pause. */
        while (working(m) && at >= m->last_tick && at - m->last_tick >= m->motion.interval_ms) {
            m->last_tick += m->motion.interval_ms;
            simmer(m, cmds);
        }
    } else if (m->too_small && (msg->type == KT_MSG_KEY || msg->type == KT_MSG_MOUSE || msg->type == KT_MSG_PASTE)) {
        if (msg->type == KT_MSG_KEY && kt_event_is(&msg->u.event, 'q', 0)) kt_cmd_quit(cmds, 0);
    } else handled = input(m, msg, cmds);
    refresh_help(m);
    return handled;
}

/* ---- pixels: two to a cell, drawn as half blocks -------------------------- */

struct pixels { struct kt_canvas *canvas; int x, y, width, rows; bool plain; };
#define FACE_INK KT_HEX(0x2A120B)

static void pixel(const struct pixels *p, int x, int y, kt_color color) {
    int column = p->x + x, row = p->y + y / 2;
    const struct kt_cell *cell;
    if (x < 0 || y < 0 || x >= p->width || y >= p->rows * 2 || column >= p->canvas->width || row >= p->canvas->height) return;
    cell = &p->canvas->cells[(size_t)row * (size_t)p->canvas->stride + (size_t)column];
    if (p->plain) {
        /* With no background colours, use solid blocks and leave the eyes
         * and smile open so they are visible in the terminal's own ink. */
        uint32_t half = y % 2 ? 0x2584 : 0x2580;
        if (color == FACE_INK || cell->glyph == 0x2588) return;
        if (cell->glyph == (y % 2 ? 0x2580U : 0x2584U)) half = 0x2588;
        kt_put(p->canvas, column, row, half, KT_BASE);
        return;
    }
    if (y % 2 == 0) {
        /* The upper half: the lower one keeps its colour when it has one. */
        if (cell->glyph == 0x2584) kt_put(p->canvas, column, row, 0x2580, KT_STYLE(color, kt_cell_style(cell).fg, 0));
        else kt_put(p->canvas, column, row, 0x2580, KT_INK(color, 0));
    } else if (cell->glyph == 0x2580) {
        kt_put(p->canvas, column, row, 0x2580, KT_STYLE(kt_cell_style(cell).fg, color, 0));
    } else {
        kt_put(p->canvas, column, row, 0x2584, KT_INK(color, 0));
    }
}

/* ---- the kettle ----------------------------------------------------------- */

static double square(double v) { return v * v; }

/* How far a point is from the line between two others, squared. */
static double from_line(double x, double y, double ax, double ay, double bx, double by) {
    double along = ((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / (square(bx - ax) + square(by - ay));
    along = along < 0 ? 0 : along > 1 ? 1 : along;
    return square(x - ax - along * (bx - ax)) + square(y - ay - along * (by - ay));
}

enum part { NOTHING, BODY, LID, KNOB, SPOUT, HANDLE };

/* The part at a point; x from the middle, y up from the bottom. */
static enum part part_at(double x, double y) {
    double ring = square(x + 13) + square((y - 10) * 1.05);
    if (y >= 0 && y < 18 && x * x < square(14.5 - 0.024 * square(y - 5) - (y < 1 ? 1.5 : 0))) return BODY;
    if (y >= 18 && y < 21 && x * x < square(9.5 - (y - 18) * 1.7)) return LID;
    if (square(x) + square(y - 22.4) < 4) return KNOB;
    if (from_line(x, y, 12, 6, 20, 16) < square(3.4 - 0.09 * y)) return SPOUT;
    if (ring < square(8.6) && ring > square(5.4) && x < -10) return HANDLE;
    return NOTHING;
}

static bool edge(double x, double y) {
    return !part_at(x - 1, y) || !part_at(x + 1, y) || !part_at(x, y - 1) || !part_at(x, y + 1);
}

static kt_color metal(double x, double y, enum part part) {
    static const kt_color shades[] = {KT_HEX(0xFFC48A), KT_HEX(0xF5A05C), KT_HEX(0xE07F3F), KT_HEX(0xC5642F), KT_HEX(0xA34C24)};
    int shade = (int)((x + 15) / 6.2 + (y < 3 ? 1 : 0));
    if (edge(x, y)) return KT_HEX(0x4A2114);
    if (part == HANDLE || part == KNOB) return KT_HEX(0x7A3A22);
    if (part == LID) shade++;
    if (part == BODY && y >= 16) return KT_HEX(0x8A3F20);
    return shades[shade < 0 ? 0 : shade > 4 ? 4 : shade];
}

/* Eyes that blink, cheeks that warm up with the water, and a smile. */
static kt_color face(double x, double y, const struct model *m, kt_color under) {
    double side = x < 0 ? -x : x;
    bool blink = m->motion.elapsed_ms % 2600 > 2440, happy = m->phase == READY;
    const kt_color dark = FACE_INK;
    if (happy && side > 2.4 && side < 5.6) {
        if (side > 3.4 && side < 4.6 ? y > 10 && y < 11 : y > 9 && y < 10) return dark;
    } else if (side > 3.4 && side < 5.6 && y > (blink ? 9 : 8) && y < (blink ? 10 : 11)) {
        return y > 10 && (x < 0 ? side > 4.4 : side < 4.6) ? KT_HEX(0xFFF3E0) : dark;
    }
    if ((side < 2 && y > 5 && y < 6.1) || (side > 2 && side < 3.1 && y > 6 && y < 7.1)) return dark;
    if (side > 6 && side < 8.6 && y > 6 && y < 8.1 && m->water > 45) return KT_HEX(0xF0603F);
    return under;
}

static int flicker(int x, uint64_t frame) { return (int)((unsigned)(x * 7919 + (int)(frame * 104729U % 9973U)) % 5U); }

static void draw_stove(const struct pixels *p, int middle, int bottom, int step, const struct model *m) {
    static const kt_color tones[] = {KT_HEX(0x5BA8E0), KT_HEX(0xFFD36B), KT_HEX(0xF79A3E), KT_HEX(0xE4572E)};
    uint64_t frame = m->motion.elapsed_ms / 160;
    int x, y;
    for (x = -13 / step; x <= 13 / step; x++) pixel(p, middle + x, bottom + 5, KT_HEX(0x6B5A50));
    for (y = 1; y < 5; y++) {
        pixel(p, middle - 11 / step, bottom + y, KT_HEX(0x6B5A50));
        pixel(p, middle + 11 / step, bottom + y, KT_HEX(0x6B5A50));
    }
    if (m->phase != HEATING) return;
    for (x = -10 / step; x <= 10 / step; x++)
        for (y = 0; y < 1 + flicker(x, frame) && y < 4; y++) pixel(p, middle + x, bottom + 4 - y, tones[y]);
}

/* Puffs leave the spout, grow, drift and fade. */
static void draw_steam(const struct pixels *p, int middle, int bottom, int step, const struct model *m) {
    double heat = (m->water - 45) / 55, clock = (double)m->motion.elapsed_ms / 3200.0;
    int puff, x, y;
    if (m->phase == IDLE || heat <= 0) return;
    for (puff = 6; puff >= 0; puff--) {
        double age = clock + puff / 7.0, drift, radius, cx, cy;
        age -= (double)(long)age;
        drift = (puff % 2 ? 1 : -1) * 3.2 * age * (1 - age) * 4;
        radius = (1.2 + 3.4 * age * (0.4 + heat)) / step;
        cx = middle + (22 + drift - 5 * age) / step;
        cy = bottom - (18 + age * (8 + 20 * heat)) / step;
        for (y = (int)(cy - radius); y <= (int)(cy + radius); y++)
            for (x = (int)(cx - radius); x <= (int)(cx + radius); x++)
                if (square(x - cx) + square(y - cy) < radius * radius)
                    pixel(p, x, y, KT_BLEND(KT_TOKEN_TEXT, KT_TOKEN_SURFACE, 25 + (int)(age * 70)));
    }
}

static void draw_kettle(struct kt_canvas *canvas, struct kt_rect area, const struct model *m, bool plain) {
    struct pixels p = {canvas, area.x, area.y, area.width, area.height, plain};
    /* Sample the same kettle at half resolution on a compact screen. */
    int step = area.width < KETTLE_WIDTH || area.height < 16 ? 2 : 1;
    int middle = area.width / 2 - (step == 1 ? 2 : 0), bottom = area.height * 2 - 7, x, y;
    int hop = m->phase == HEATING && m->water > 70 ? (int)(m->motion.elapsed_ms / 80 % 4 == 0) : 0;
    if (step == 2 && area.height > 12) bottom -= area.height - 12;
    draw_steam(&p, middle, bottom, step, m);
    draw_stove(&p, middle, bottom, step, m);
    for (y = step - 1; y < 26; y += step)
        for (x = -22; x <= 22; x += step) {
            enum part part = part_at(x, y + 0.5);
            kt_color color;
            if (!part) continue;
            color = metal(x, y + 0.5, part);
            if (part == BODY) color = face(x, y + 0.5, m, color);
            /* Keep the corners of the smile between compact samples. */
            if (step == 2 && y == 7 && (x == -2 || x == 2)) color = FACE_INK;
            pixel(&p, middle + x / step, bottom - y / step - hop, color);
        }
}

/* ---- the rest of the screen ----------------------------------------------- */

/* Figures three pixels wide and five high, one bit a pixel. */
static void draw_figure(struct kt_canvas *canvas, struct kt_rect area, const char *text, kt_color color) {
    static const unsigned figures[] = {0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7252, 0x7BEF, 0x7BCF};
    int at = 0, x, y;
    for (; *text; text++) {
        unsigned bits = *text == ':' ? 0x0410 : figures[*text - '0'];
        for (y = 0; y < 5 && y < area.height; y++)
            for (x = 0; x < 6 && at + x < area.width; x++)
                if (bits >> (14 - (y * 3 + x / 2)) & 1U)
                    kt_put(canvas, area.x + at + x, area.y + y, 0x2588, KT_INK(color, 0));
        at += *text == ':' ? 6 : 8;
    }
}

static void heading(struct kt_canvas *canvas, struct kt_rect row, const char *title) {
    kt_rule_styled(canvas, row, title, KT_ALIGN_LEFT, KT_INK(KT_COLOR_TEXT, KT_BOLD), KT_INK(KT_COLOR_BORDER, 0));
}

static const char *status(const struct model *m) {
    static const char *const words[] = {"Pick a tea and press Enter", "Heating the water", "Steeping", "Ready to drink"};
    return words[m->phase];
}

static void draw_numbers(struct kt_canvas *canvas, struct kt_rect area, const struct model *m) {
    const struct tea *tea = &m->teas[working(m) || m->phase == READY ? m->brewing : chosen(m)];
    int left = tea->seconds - (int)m->steeped, chart = area.height - 19;
    struct kt_progress steeping;
    char text[32];
    if (m->phase == IDLE) left = tea->seconds;
    heading(canvas, (struct kt_rect){area.x, area.y, area.width, 1}, m->phase == IDLE ? "Heat to" : "Water");
    snprintf(text, sizeof(text), "%d", m->phase == IDLE ? tea->degrees : (int)m->water);
    draw_figure(canvas, (struct kt_rect){area.x, area.y + 2, area.width, 5}, text, KT_COLOR_ACCENT);
    kt_text(canvas, (struct kt_rect){area.x + 8 * (int)strlen(text), area.y + 2, 3, 1}, "\xc2\xb0""C", KT_INK(KT_COLOR_ACCENT, KT_BOLD));
    if (chart > 2 && m->readings)
        kt_plot(canvas, (struct kt_rect){area.x, area.y + 8, area.width, chart}, m->history, NULL, m->readings, 100,
                KT_INK(KT_COLOR_ACCENT, 0));
    area.y += 9 + (chart > 2 ? chart : 0);
    heading(canvas, (struct kt_rect){area.x, area.y, area.width, 1}, m->phase == STEEPING ? "Time left" : m->phase == READY ? "Ready" : "Steep for");
    snprintf(text, sizeof(text), "%d:%02d", left / 60, left % 60);
    draw_figure(canvas, (struct kt_rect){area.x, area.y + 2, area.width, 5}, text, m->phase == READY ? KT_COLOR_SUCCESS : KT_COLOR_INFO);
    kt_progress_init(&steeping);
    steeping.percent = false;
    steeping.fill = KT_INK(KT_COLOR_INFO, 0);
    kt_progress_set(&steeping, m->phase == IDLE ? 0 : m->steeped / tea->seconds);
    kt_progress_view(&steeping, canvas, (struct kt_rect){area.x, area.y + 8, area.width, 1});
}

static void draw_tea(struct kt_frame *frame, struct kt_rect area, const struct tea *tea, const struct model *m) {
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    int margin = area.width < KETTLE_WIDTH ? 1 : 3;
    int width = area.width - 2 * margin, lines = kt_paragraph_height(tea->notes, width);
    int name_y = area.y + area.height - lines - 1;
    draw_kettle(canvas, (struct kt_rect){area.x, area.y, area.width, name_y - area.y - 1}, m,
                kt_frame_profile(frame) == KT_PROFILE_NONE);
    (void)kt_text_aligned(canvas, (struct kt_rect){area.x + margin, name_y, width, 1},
                          tea->name, KT_ALIGN_LEFT, KT_INK(tea->color, KT_BOLD));
    (void)kt_paragraph(canvas, (struct kt_rect){area.x + margin, name_y + 1, width, lines},
                       tea->notes, KT_INK(KT_COLOR_MUTED, 0));
}

static void view(const void *model, struct kt_frame *frame) {
    const struct model *m = model;
    struct kt_canvas *canvas = kt_frame_canvas(frame);
    int width = kt_frame_columns(frame), rows = kt_frame_rows(frame);
    struct kt_rect all = {0, 0, width, rows}, top = {0, 0, width, 1}, middle = {23, 2, width - 23 - 30, rows - 4};
    const struct tea *tea = &m->teas[working(m) || m->phase == READY ? m->brewing : chosen(m)];
    kt_frame_title(frame, "brew");
    if (width < MIN_COLUMNS || rows < MIN_ROWS) {
        char hint[64];
        snprintf(hint, sizeof(hint), "brew needs %dx%d", MIN_COLUMNS, MIN_ROWS);
        kt_text(canvas, top, width >= 27 ? "q quit  |  " : "q quit", KT_TITLE);
        if (width >= 27) kt_text(canvas, (struct kt_rect){11, 0, width - 11, 1}, hint, KT_MUTED);
        else if (rows > 1) kt_text(canvas, (struct kt_rect){0, 1, width, 1}, hint, KT_MUTED);
        return;
    }
    kt_fill(canvas, top, KT_STYLE(KT_COLOR_TEXT, KT_COLOR_RAISED, 0));
    kt_text(canvas, (struct kt_rect){2, 0, 20, 1}, "brew", KT_INK(KT_COLOR_ACCENT, KT_BOLD));
    (void)kt_text_aligned(canvas, (struct kt_rect){0, 0, width, 1}, status(m), KT_ALIGN_CENTER, KT_INK(KT_COLOR_TEXT, 0));
    (void)kt_text_aligned(canvas, (struct kt_rect){0, 0, width - 2, 1}, themes[m->theme]->name, KT_ALIGN_RIGHT, KT_INK(KT_COLOR_MUTED, 0));
    heading(canvas, (struct kt_rect){1, 2, 21, 1}, "Teas");
    kt_list_view(&m->list, canvas, m->list.area);
    draw_tea(frame, middle, tea, m);
    draw_numbers(canvas, (struct kt_rect){width - 29, 2, 28, rows - 4}, m);
    (void)kt_help_view(&m->help, canvas, (struct kt_rect){2, rows - 1, width - 4, 1});
    kt_toasts_view(&m->toasts, canvas, m->toasts.area);
    kt_modals_view(&m->modals, canvas, all);
}

/* ---- start ---------------------------------------------------------------- */

static void tea_row(void *context, size_t index, struct kt_list_item *item) {
    static char detail[24];
    const struct model *m = context;
    const struct tea *tea = &m->teas[index];
    snprintf(detail, sizeof(detail), "%d\xc2\xb0", tea->degrees);
    item->title = tea->name;
    item->detail = detail;
    item->icon = "\xe2\x97\x8f";
    item->icon_color = tea->color;
}

static bool needs_name(void *context, const char *text, char *error, size_t capacity) {
    (void)context;
    if (!*text) snprintf(error, capacity, "Every tea has a name");
    return *text != '\0';
}

static void start(struct model *m, bool fast) {
    memset(m, 0, sizeof(*m));
    memcpy(m->teas, stock, sizeof(stock));
    memcpy(m->keys, keys, sizeof(keys));
    m->count = STOCK;
    m->water = ROOM;
    m->speed = fast ? 20 : 1;
    kt_motion_init(&m->motion, MOTION);
    kt_list_init(&m->list, tea_row, m, m->count);
    kt_help_init(&m->help);
    kt_toasts_init(&m->toasts, TOAST);
    kt_modals_init(&m->modals);
    m->modals.backdrop = KT_STYLE(KT_KEEP, KT_KEEP, 0);      /* the kettle keeps its colours */
    m->list.keys[KT_LIST_CHOOSE].label = "brew";
    m->list.keys[KT_LIST_CHOOSE].priority = 9;
    kt_textinput_init(&m->name, NULL, 0);
    m->name.placeholder = "Lapsang souchong";
    m->name.limit = NAME_LIMIT;
    m->name.validate = needs_name;
    m->fields[0] = (struct kt_field){.kind = KT_FIELD_TEXT, .label = "Name", .input = &m->name};
    m->fields[1] = (struct kt_field){.kind = KT_FIELD_CHOICE, .label = "Water, \xc2\xb0""C", .options = degrees, .option_count = 4};
    m->fields[2] = (struct kt_field){.kind = KT_FIELD_CHOICE, .label = "Minutes", .options = minutes, .option_count = 5};
    kt_form_init(&m->form, "New tea", m->fields, 3);
    m->form.keys[KT_FORM_SUBMIT].label = "add";
    refresh_help(m);
}

static const struct kt_app brew_app = {.update = update, .view = view};

int main(int argc, char **argv) {
    static struct model model;
    struct kt_options options = {.alt_screen = true, .bracketed_paste = true, .mouse = KT_MOUSE_BUTTONS, .theme = &copper};
    struct kt_program *program;
    int status_code;
    start(&model, argc > 1 && !strcmp(argv[1], "--fast"));
    program = kt_program_new(&brew_app, &model, &options);
    if (!program) return 1;
    status_code = kt_program_run(program);
    kt_program_free(program);
    if (status_code < 0) fputs("brew needs an interactive terminal\n", stderr);
    return status_code < 0 ? 1 : status_code;
}
