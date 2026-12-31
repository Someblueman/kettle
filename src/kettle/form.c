#include "component_internal.h"
#include <string.h>

/* Labelled fields in a column: a label, the field's row, and its hint or
 * error, with a blank row between fields; an optional body paragraph and a
 * blank row come first. */

#define FIELDS KT_FORM_SCOPE_FIELDS
#define ADJUST (KT_FORM_SCOPE_CHOICE | KT_FORM_SCOPE_TOGGLE | KT_FORM_SCOPE_NUMBER)

static const struct kt_binding form_keys[KT_FORM_ACTIONS] = {
    KT_UI_ROW(KT_FORM_NEXT, "form.next", "next field", FIELDS, NULL, 0, 2, KT_UI_CHORD(KT_KEY_TAB, 0),
              KT_UI_CHORD(KT_KEY_DOWN, 0)),
    KT_UI_ROW(KT_FORM_PREVIOUS, "form.previous", "previous field", FIELDS, NULL, -1, 2,
              KT_UI_CHORD(KT_KEY_TAB, KT_MOD_SHIFT), KT_UI_CHORD(KT_KEY_UP, 0)),
    KT_UI_ROW(KT_FORM_SUBMIT, "form.submit", "submit", FIELDS, NULL, 2, 1, KT_UI_CHORD(KT_KEY_ENTER, 0),
              KT_UI_NO_CHORD),
    KT_UI_ROW(KT_FORM_CANCEL, "form.cancel", "cancel", FIELDS, NULL, 1, 1, KT_UI_CHORD(KT_KEY_ESCAPE, 0),
              KT_UI_NO_CHORD),
    KT_UI_ROW(KT_FORM_LEFT, "form.left", "change", ADJUST, NULL, -1, 1, KT_UI_CHORD(KT_KEY_LEFT, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_FORM_RIGHT, "form.right", "change", ADJUST, NULL, -1, 1, KT_UI_CHORD(KT_KEY_RIGHT, 0),
              KT_UI_NO_CHORD),
    KT_UI_ROW(KT_FORM_FLIP, "form.flip", "switch", KT_FORM_SCOPE_TOGGLE, NULL, 0, 1, KT_UI_CHORD(' ', 0),
              KT_UI_NO_CHORD),
};

static bool form_is_text(const struct kt_field *field) {
    return field && (field->kind == KT_FIELD_TEXT || field->kind == KT_FIELD_PASSWORD);
}

static bool framed(const struct kt_form *f) { return f->title != NULL; }
static struct kt_rect form_inside_of(const struct kt_form *f, struct kt_rect area) {
    return framed(f) ? kt_rect_inset(area, 2, 3, 2, 3) : area;
}

static bool has_note(const struct kt_field *field) { return field->error[0] || (field->hint && field->hint[0]); }
/* Rows the body takes above the fields at an inside width, its gap included. */
static int body_rows(const struct kt_form *f, int width) {
    return f->body && f->body[0] ? kt_paragraph_height(f->body, width) + 1 : 0;
}
static int field_rows(const struct kt_field *field) { return 2 + (has_note(field) ? 1 : 0); }

static int form_total_rows(const struct kt_form *f, int width) {
    int rows = body_rows(f, width);
    size_t i;
    for (i = 0; i < f->count; i++) rows += field_rows(&f->fields[i]) + (i ? 1 : 0);
    return rows;
}

/* The rows of field `index` in the inside area: its label row first. */
static struct kt_rect field_rect(const struct kt_form *f, struct kt_rect inside, size_t index) {
    struct kt_rect r = inside;
    size_t i;
    r.y += body_rows(f, inside.width);
    for (i = 0; i < index && i < f->count; i++) r.y += field_rows(&f->fields[i]) + 1;
    r.height = index < f->count ? field_rows(&f->fields[index]) : 0;
    return r;
}

int kt_form_height(const struct kt_form *f, int width) {
    int rows = form_total_rows(f, framed(f) ? width - 6 : width);
    return rows + (framed(f) ? 4 : 0);
}

static void form_clamp_scroll(struct kt_form *f) {
    struct kt_rect inside = form_inside_of(f, f->area);
    int total = form_total_rows(f, inside.width);
    int max_scroll = total > inside.height ? total - inside.height : 0;
    if (f->scroll < 0) f->scroll = 0;
    if (f->scroll > max_scroll) f->scroll = max_scroll;
}

static void form_reveal(struct kt_form *f) {
    struct kt_rect inside = form_inside_of(f, f->area);
    struct kt_rect r;
    int top, bottom;
    if (inside.height <= 0 || f->focus >= f->count) { form_clamp_scroll(f); return; }
    r = field_rect(f, inside, f->focus);
    top = r.y - inside.y;
    bottom = top + r.height;
    if (top < f->scroll) f->scroll = top;
    else if (bottom > f->scroll + inside.height) f->scroll = bottom - inside.height;
    form_clamp_scroll(f);
}

static const struct kt_field *focused(const struct kt_form *f) { return f->focus < f->count ? &f->fields[f->focus] : NULL; }

uint32_t kt_form_scope(const struct kt_form *f) {
    const struct kt_field *field = focused(f);
    uint32_t scope = FIELDS;
    if (!field) return scope;
    if (field->kind == KT_FIELD_CHOICE) scope |= KT_FORM_SCOPE_CHOICE;
    else if (field->kind == KT_FIELD_TOGGLE) scope |= KT_FORM_SCOPE_TOGGLE;
    else if (field->kind == KT_FIELD_NUMBER || field->kind == KT_FIELD_SLIDER) scope |= KT_FORM_SCOPE_NUMBER;
    else if (field->kind == KT_FIELD_MULTI) scope |= KT_FORM_SCOPE_CHOICE | KT_FORM_SCOPE_TOGGLE;
    return scope;
}

struct kt_keymap kt_form_keymap(struct kt_form *f) {
    return (struct kt_keymap){f->keys, KT_FORM_ACTIONS};
}

static void form_sync_inputs(struct kt_form *f) {
    struct kt_rect inside = form_inside_of(f, f->area);
    int total = form_total_rows(f, inside.width);
    size_t i;
    if (total > inside.height && inside.width > 1) inside.width--;
    for (i = 0; i < f->count; i++) {
        struct kt_rect r = field_rect(f, inside, i);
        if (form_is_text(&f->fields[i]) && f->fields[i].input) {
            if (f->fields[i].kind == KT_FIELD_PASSWORD && !f->fields[i].input->mask)
                f->fields[i].input->mask = 0x2022U;
            kt_textinput_place(f->fields[i].input, (struct kt_rect){r.x, r.y + 1 - f->scroll, r.width, 1});
        }
    }
}

void kt_form_place(struct kt_form *f, struct kt_rect area) {
    f->area = area;
    form_reveal(f);
    form_sync_inputs(f);
}

void kt_form_focus(struct kt_form *f, size_t index) {
    size_t i;
    if (index < f->count) f->focus = index;
    for (i = 0; i < f->count; i++)
        if (form_is_text(&f->fields[i]) && f->fields[i].input) f->fields[i].input->focused = i == f->focus;
    form_reveal(f);
    form_sync_inputs(f);
}

void kt_form_init(struct kt_form *f, const char *title, struct kt_field *fields, size_t count) {
    struct kt_form_style *s = &f->style;
    size_t i;
    memset(f, 0, sizeof(*f));
    f->title = title;
    f->fields = fields;
    f->count = count;
    for (i = 0; i < count; i++) {
        if (fields[i].kind == KT_FIELD_PASSWORD && fields[i].input && !fields[i].input->mask)
            fields[i].input->mask = 0x2022U;
    }
    s->border = KT_INK(KT_COLOR_ACCENT, 0);
    s->title = KT_INK(KT_COLOR_TEXT, KT_BOLD);
    s->label = KT_INK(KT_COLOR_MUTED, 0);
    s->label_focused = KT_INK(KT_COLOR_TEXT, KT_BOLD);
    s->hint = KT_INK(KT_COLOR_MUTED, 0);
    s->body = KT_INK(KT_COLOR_TEXT, 0);
    s->error = KT_INK(KT_COLOR_DANGER, 0);
    s->option = KT_INK(KT_COLOR_MUTED, 0);
    s->option_selected = KT_INK(KT_COLOR_TEXT, KT_BOLD | KT_UNDERLINE);
    s->field = KT_STYLE(KT_COLOR_TEXT, KT_COLOR_SUNKEN, 0);
    s->prompt = KT_INK(KT_COLOR_FAINT, 0);
    s->prompt_focused = KT_INK(KT_COLOR_ACCENT, 0);
    s->hints = kt_ui_hint_style();
    memcpy(f->keys, form_keys, sizeof(form_keys));
    kt_form_focus(f, 0);
}

/* ---- checking ----------------------------------------------------------- */

static void text_error(struct kt_field *field) {
    field->error[0] = '\0';
    if (!form_is_text(field) || !field->input || field->input->valid) return;
    snprintf(field->error, sizeof(field->error), "%s", field->input->error);
}

static size_t first_error(const struct kt_form *f) {
    size_t i;
    for (i = 0; i < f->count; i++)
        if (f->fields[i].error[0]) return i;
    return KT_NONE;
}

bool kt_form_check(struct kt_form *f) {
    bool valid = true;
    size_t i;
    for (i = 0; i < f->count; i++) {
        struct kt_field *field = &f->fields[i];
        if (form_is_text(field) && field->input) (void)kt_textinput_validate(field->input);
        text_error(field);
    }
    if (f->validate) valid = f->validate(f->validate_context, f);
    return valid && first_error(f) == KT_NONE;
}

static enum kt_form_result form_submit(struct kt_form *f) {
    size_t bad;
    if (kt_form_check(f)) return KT_FORM_SUBMITTED;
    bad = first_error(f);
    if (bad != KT_NONE) kt_form_focus(f, bad);
    kt_form_place(f, f->area);
    return KT_FORM_INVALID;
}

/* ---- numeric helpers ---------------------------------------------------- */

static void form_slider_bounds(const struct kt_field *field, double *lo, double *hi) {
    if (field->max > field->min) {
        *lo = field->min;
        *hi = field->max;
    } else {
        *lo = 0.0;
        *hi = 100.0;
    }
}

static double form_step_of(const struct kt_field *field) {
    double lo, hi;
    if (field->step > 0.0) return field->step;
    if (field->kind == KT_FIELD_SLIDER) {
        form_slider_bounds(field, &lo, &hi);
        return (hi - lo) / 20.0;
    }
    return 1.0;
}

static int form_format_value(const struct kt_field *field, char *out, size_t capacity) {
    int dec = field->decimals > 0 ? field->decimals : 0;
    if (dec > 6) dec = 6;
    return snprintf(out, capacity, "%.*f", dec, field->value);
}

/* ---- input -------------------------------------------------------------- */

static enum kt_form_result form_adjust_number(struct kt_field *field, int step) {
    double delta = form_step_of(field);
    double next = field->value + (double)step * delta;
    if (field->max > field->min) {
        if (next < field->min) next = field->min;
        if (next > field->max) next = field->max;
    } else if (field->kind == KT_FIELD_SLIDER) {
        if (next < 0.0) next = 0.0;
        if (next > 100.0) next = 100.0;
    }
    if (next == field->value) return KT_FORM_HANDLED;
    field->value = next;
    return KT_FORM_CHANGED;
}

static enum kt_form_result adjust(struct kt_form *f, int step) {
    struct kt_field *field = &f->fields[f->focus];
    if (field->kind == KT_FIELD_TOGGLE) { field->on = !field->on; return KT_FORM_CHANGED; }
    if (field->kind == KT_FIELD_NUMBER || field->kind == KT_FIELD_SLIDER)
        return form_adjust_number(field, step);
    if (field->kind == KT_FIELD_MULTI) {
        if (!field->option_count) return KT_FORM_HANDLED;
        field->choice = (field->choice + field->option_count + (size_t)(step < 0 ? -1 : 1)) % field->option_count;
        return KT_FORM_HANDLED;
    }
    if (field->kind != KT_FIELD_CHOICE || !field->option_count) return KT_FORM_HANDLED;
    field->choice = (field->choice + field->option_count + (size_t)(step < 0 ? -1 : 1)) % field->option_count;
    return KT_FORM_CHANGED;
}

static enum kt_form_result form_flip(struct kt_form *f) {
    struct kt_field *field = &f->fields[f->focus];
    if (field->kind == KT_FIELD_TOGGLE) { field->on = !field->on; return KT_FORM_CHANGED; }
    if (field->kind == KT_FIELD_MULTI) {
        if (field->choice < field->option_count && field->choice < 64) {
            field->selected_mask ^= UINT64_C(1) << field->choice;
            return KT_FORM_CHANGED;
        }
        return KT_FORM_HANDLED;
    }
    return adjust(f, 1);
}

static enum kt_form_result form_move(struct kt_form *f, int step) {
    if (!f->count) return KT_FORM_HANDLED;
    kt_form_focus(f, (f->focus + f->count + (size_t)(step < 0 ? -1 : 1)) % f->count);
    return KT_FORM_HANDLED;
}

static enum kt_form_result form_perform(struct kt_form *f, int action) {
    switch (action) {
    case KT_FORM_NEXT: return form_move(f, 1);
    case KT_FORM_PREVIOUS: return form_move(f, -1);
    case KT_FORM_SUBMIT: return form_submit(f);
    case KT_FORM_CANCEL: return KT_FORM_CANCELLED;
    case KT_FORM_LEFT: return adjust(f, -1);
    case KT_FORM_RIGHT: return adjust(f, 1);
    case KT_FORM_FLIP: return form_flip(f);
    default: return KT_FORM_HANDLED;
    }
}

static enum kt_form_result text_input(struct kt_form *f, const struct kt_msg *msg, struct kt_cmds *cmds) {
    struct kt_field *field = f->focus < f->count ? &f->fields[f->focus] : NULL;
    enum kt_textinput_result r;
    bool grew;
    if (!form_is_text(field) || !field->input) return KT_FORM_IGNORED;
    grew = !has_note(field);
    r = kt_textinput_update(field->input, msg, cmds);
    if (r == KT_TEXTINPUT_IGNORED) return KT_FORM_IGNORED;
    if (r != KT_TEXTINPUT_CHANGED) return KT_FORM_HANDLED;
    text_error(field);
    /* An error that appears or goes moves the fields below. */
    if (grew != !has_note(field)) kt_form_place(f, f->area);
    return KT_FORM_CHANGED;
}

/* The option of a choice row under column x, or KT_NONE. */
static size_t option_at(const struct kt_field *field, int x, int left) {
    size_t i;
    int at = left + 2;   /* after the well's bar */
    for (i = 0; i < field->option_count; i++) {
        int width = kt_text_width(field->options[i]);
        if (x >= at && x < at + width) return i;
        at += width + 2;
    }
    return KT_NONE;
}

static size_t form_multi_option_at(const struct kt_field *field, int x, int left) {
    size_t i;
    int at = left + 2;
    for (i = 0; i < field->option_count; i++) {
        int width = 4 + kt_text_width(field->options[i]); /* "[x] " + label */
        if (x >= at && x < at + width) return i;
        at += width + 2;
    }
    return KT_NONE;
}

static int form_slider_bar_width(const struct kt_field *field, int room_width) {
    char buf[48];
    int vw = form_format_value(field, buf, sizeof(buf));
    int bar = room_width - vw - 1;
    return bar > 0 ? bar : 0;
}

static enum kt_form_result click_field(struct kt_form *f, size_t index, const struct kt_msg *msg, int line,
                                       struct kt_rect inside) {
    struct kt_field *field = &f->fields[index];
    size_t option;
    kt_form_focus(f, index);
    if (line != 1) return KT_FORM_HANDLED;
    if (form_is_text(field)) return text_input(f, msg, NULL);
    if (field->kind == KT_FIELD_TOGGLE) return adjust(f, 1);
    if (field->kind == KT_FIELD_SLIDER) {
        int bar_x = inside.x + 2;
        int bar_w = form_slider_bar_width(field, inside.width - 2);
        if (bar_w >= 2 && msg->u.event.x >= bar_x && msg->u.event.x < bar_x + bar_w) {
            double lo, hi, ratio, raw, step = form_step_of(field), next;
            form_slider_bounds(field, &lo, &hi);
            ratio = (double)(msg->u.event.x - bar_x) / (double)(bar_w - 1);
            if (ratio < 0.0) ratio = 0.0;
            if (ratio > 1.0) ratio = 1.0;
            raw = lo + ratio * (hi - lo);
            if (step > 0.0) {
                long steps = (long)((raw - lo) / step + 0.5);
                next = lo + (double)steps * step;
            } else {
                next = raw;
            }
            if (next < lo) next = lo;
            if (next > hi) next = hi;
            if (next == field->value) return KT_FORM_HANDLED;
            field->value = next;
            return KT_FORM_CHANGED;
        }
        return KT_FORM_HANDLED;
    }
    if (field->kind == KT_FIELD_MULTI) {
        option = form_multi_option_at(field, msg->u.event.x, inside.x);
        if (option == KT_NONE || option >= 64) return KT_FORM_HANDLED;
        field->choice = option;
        field->selected_mask ^= UINT64_C(1) << option;
        return KT_FORM_CHANGED;
    }
    if (field->kind != KT_FIELD_CHOICE) return KT_FORM_HANDLED;
    option = option_at(field, msg->u.event.x, inside.x);
    if (option == KT_NONE) return KT_FORM_HANDLED;
    field->choice = option;
    return KT_FORM_CHANGED;
}

static enum kt_form_result form_click(struct kt_form *f, const struct kt_msg *msg) {
    struct kt_rect inside = form_inside_of(f, f->area);
    int total = form_total_rows(f, inside.width);
    size_t i;
    int x, y, wheel = kt_ui_wheel(msg);
    if (wheel && kt_ui_inside(f->area, msg->u.event.x, msg->u.event.y)) {
        f->scroll += wheel * 2;
        form_clamp_scroll(f);
        form_sync_inputs(f);
        return KT_FORM_HANDLED;
    }
    if (!kt_ui_click(msg, f->area, &x, &y)) return KT_FORM_IGNORED;
    if (total > inside.height && inside.width > 1) inside.width--;
    for (i = 0; i < f->count; i++) {
        struct kt_rect r = field_rect(f, inside, i);
        r.y -= f->scroll;
        if (kt_ui_inside(r, msg->u.event.x, msg->u.event.y))
            return click_field(f, i, msg, msg->u.event.y - r.y, inside);
    }
    return KT_FORM_HANDLED;
}

enum kt_form_result kt_form_update(struct kt_form *f, const struct kt_msg *msg, struct kt_cmds *cmds) {
    bool consumed;
    int action;
    const struct kt_field *field = focused(f);
    if (msg->type == KT_MSG_MOUSE) return form_click(f, msg);
    if (msg->type == KT_MSG_KEY && field &&
        (field->kind == KT_FIELD_NUMBER || field->kind == KT_FIELD_SLIDER) &&
        !(msg->u.event.mods & (KT_MOD_CTRL | KT_MOD_ALT))) {
        if (msg->u.event.key == '+' || msg->u.event.key == '=') return adjust(f, 1);
        if (msg->u.event.key == '-') return adjust(f, -1);
    }
    action = kt_ui_action(f->keys, KT_FORM_ACTIONS, &f->chord, kt_form_scope(f), msg, &consumed);
    if (action >= 0) return form_perform(f, action);
    if (consumed) return KT_FORM_HANDLED;
    return text_input(f, msg, cmds);
}

/* ---- view --------------------------------------------------------------- */

/* The field's row: a well with a bar, then what the field shows. */
static struct kt_rect well(const struct kt_form *f, struct kt_canvas *canvas, struct kt_rect row, bool focus) {
    int bar;
    kt_fill(canvas, row, f->style.field);
    bar = kt_text_aligned(canvas, row, "\xe2\x94\x83 ", KT_ALIGN_LEFT, focus ? f->style.prompt_focused : f->style.prompt);
    return kt_rect_inset(row, 0, 0, 0, bar);
}

static void draw_choice(const struct kt_form *f, struct kt_canvas *canvas, struct kt_rect row,
                        const struct kt_field *field, bool focus) {
    struct kt_rect room = well(f, canvas, row, focus);
    size_t i;
    for (i = 0; i < field->option_count && room.width > 0; i++) {
        struct kt_style style = i == field->choice ? f->style.option_selected : f->style.option;
        int used = kt_text_aligned(canvas, room, field->options[i], KT_ALIGN_LEFT, style);
        room = kt_rect_inset(room, 0, 0, 0, used + 2);
    }
}

static void draw_toggle(const struct kt_form *f, struct kt_canvas *canvas, struct kt_rect row,
                        const struct kt_field *field, bool focus) {
    struct kt_rect room = well(f, canvas, row, focus);
    const char *label = field->on ? "on" : "off";
    int used;
    if (field->options && field->option_count >= 2) label = field->options[field->on ? 1 : 0];
    used = kt_text_aligned(canvas, room, field->on ? "[x]" : "[ ]", KT_ALIGN_LEFT, f->style.option_selected);
    (void)kt_text_aligned(canvas, kt_rect_inset(room, 0, 0, 0, used + 1), label, KT_ALIGN_LEFT, f->style.option);
}

static void form_draw_number(const struct kt_form *f, struct kt_canvas *canvas, struct kt_rect row,
                             const struct kt_field *field, bool focus) {
    struct kt_rect room = well(f, canvas, row, focus);
    char buf[64], text[80];
    (void)form_format_value(field, buf, sizeof(buf));
    if (focus) {
        if (canvas->unicode) snprintf(text, sizeof(text), "\xe2\x97\x80 %s \xe2\x96\xb6", buf);
        else snprintf(text, sizeof(text), "< %s >", buf);
    } else {
        snprintf(text, sizeof(text), "%s", buf);
    }
    (void)kt_text_aligned(canvas, room, text, KT_ALIGN_LEFT, focus ? f->style.option_selected : f->style.option);
}

static void form_draw_slider(const struct kt_form *f, struct kt_canvas *canvas, struct kt_rect row,
                             const struct kt_field *field, bool focus) {
    struct kt_rect room = well(f, canvas, row, focus);
    char buf[48];
    double lo, hi, ratio;
    int bar_w, thumb, i;
    (void)form_format_value(field, buf, sizeof(buf));
    bar_w = form_slider_bar_width(field, room.width);
    form_slider_bounds(field, &lo, &hi);
    ratio = (field->value - lo) / (hi - lo);
    if (ratio < 0.0) ratio = 0.0;
    if (ratio > 1.0) ratio = 1.0;
    thumb = bar_w > 1 ? (int)(ratio * (double)(bar_w - 1) + 0.5) : 0;
    for (i = 0; i < bar_w; i++) {
        uint32_t glyph;
        struct kt_style st;
        if (i == thumb) {
            glyph = canvas->unicode ? 0x25cfU : 'o';
            st = focus ? f->style.prompt_focused : f->style.option_selected;
        } else if (i < thumb) {
            glyph = canvas->unicode ? 0x2501U : '=';
            st = focus ? f->style.prompt_focused : f->style.option;
        } else {
            glyph = canvas->unicode ? 0x2500U : '-';
            st = f->style.prompt;
        }
        kt_put(canvas, room.x + i, room.y, glyph, st);
    }
    (void)kt_text_aligned(canvas, room, buf, KT_ALIGN_RIGHT, focus ? f->style.option_selected : f->style.option);
}

static void form_draw_multi(const struct kt_form *f, struct kt_canvas *canvas, struct kt_rect row,
                            const struct kt_field *field, bool focus) {
    struct kt_rect room = well(f, canvas, row, focus);
    size_t i;
    for (i = 0; i < field->option_count && room.width > 0; i++) {
        bool on = i < 64 && (field->selected_mask & (UINT64_C(1) << i)) != 0;
        bool cur = focus && i == field->choice;
        struct kt_style style = cur ? f->style.option_selected : (on ? f->style.label_focused : f->style.option);
        int used = kt_text_aligned(canvas, room, on ? "[x] " : "[ ] ", KT_ALIGN_LEFT, style);
        room = kt_rect_inset(room, 0, 0, 0, used);
        used = kt_text_aligned(canvas, room, field->options[i], KT_ALIGN_LEFT, style);
        room = kt_rect_inset(room, 0, 0, 0, used + 2);
    }
}

static void draw_field(const struct kt_form *f, struct kt_canvas *canvas, struct kt_rect r, struct kt_rect clip, size_t index) {
    const struct kt_field *field = &f->fields[index];
    bool focus = index == f->focus;
    struct kt_rect row = {r.x, r.y + 1, r.width, 1};
    int top = clip.y, bottom = clip.y + clip.height;
    if (r.y >= top && r.y < bottom)
        (void)kt_text_aligned(canvas, (struct kt_rect){r.x, r.y, r.width, 1}, field->label, KT_ALIGN_LEFT,
                              focus ? f->style.label_focused : f->style.label);
    if (row.y >= top && row.y < bottom) {
        if (form_is_text(field) && field->input) kt_textinput_view(field->input, canvas, row);
        else if (field->kind == KT_FIELD_CHOICE) draw_choice(f, canvas, row, field, focus);
        else if (field->kind == KT_FIELD_TOGGLE) draw_toggle(f, canvas, row, field, focus);
        else if (field->kind == KT_FIELD_NUMBER) form_draw_number(f, canvas, row, field, focus);
        else if (field->kind == KT_FIELD_SLIDER) form_draw_slider(f, canvas, row, field, focus);
        else if (field->kind == KT_FIELD_MULTI) form_draw_multi(f, canvas, row, field, focus);
    }
    if (r.y + 2 >= top && r.y + 2 < bottom) {
        if (field->error[0])
            (void)kt_text_aligned(canvas, (struct kt_rect){r.x, r.y + 2, r.width, 1}, field->error, KT_ALIGN_LEFT,
                                  f->style.error);
        else if (has_note(field))
            (void)kt_text_aligned(canvas, (struct kt_rect){r.x, r.y + 2, r.width, 1}, field->hint, KT_ALIGN_LEFT,
                                  f->style.hint);
    }
}

void kt_form_view(const struct kt_form *f, struct kt_canvas *canvas, struct kt_rect area) {
    struct kt_rect inside = area, content;
    int total;
    size_t i;
    if (framed(f)) {
        struct kt_help_source hints;
        hints.bindings = f->keys;
        hints.count = KT_FORM_ACTIONS;
        hints.scope = kt_form_scope(f);
        inside = kt_ui_dialog(canvas, area, f->title, f->style.border, f->style.title, &hints, 1, &f->style.hints);
    }
    content = inside;
    total = form_total_rows(f, inside.width);
    if (total > inside.height && inside.width > 1) {
        content.width--;
        total = form_total_rows(f, content.width);
        kt_ui_scrollbar(canvas, (struct kt_rect){inside.x + inside.width - 1, inside.y, 1, inside.height},
                        (size_t)total, (size_t)(f->scroll > 0 ? f->scroll : 0),
                        (size_t)(inside.height > 0 ? inside.height : 0), f->style.prompt, f->style.label);
    }
    if (f->body && f->body[0] && f->scroll == 0) (void)kt_paragraph(canvas, content, f->body, f->style.body);
    for (i = 0; i < f->count; i++) {
        struct kt_rect r = field_rect(f, content, i);
        r.y -= f->scroll;
        if (r.y + r.height <= inside.y) continue;
        if (r.y >= inside.y + inside.height) break;
        draw_field(f, canvas, r, inside, i);
    }
}
