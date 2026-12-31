#include "component_internal.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

/* Interactive hierarchical tree component wrapping kt_tree with guides,
 * chevrons, fuzzy filtering (keeping ancestor chains visible), scrollbar,
 * status line, and keyboard/mouse navigation. */

#define TV_NAV (KT_TREEVIEW_SCOPE_BROWSE | KT_TREEVIEW_SCOPE_FILTERING)
#define TV_GROUP "Tree"

static const struct kt_binding tv_keys[KT_TREEVIEW_ACTIONS] = {
    KT_UI_ROW(KT_TREEVIEW_UP, "tree.up", "up", TV_NAV, TV_GROUP, 3, 2,
              KT_UI_CHORD(KT_KEY_UP, 0), KT_UI_CHORD('k', 0)),
    KT_UI_ROW(KT_TREEVIEW_DOWN, "tree.down", "down", TV_NAV, TV_GROUP, 3, 2,
              KT_UI_CHORD(KT_KEY_DOWN, 0), KT_UI_CHORD('j', 0)),
    KT_UI_ROW(KT_TREEVIEW_PAGE_UP, "tree.page_up", "page up", TV_NAV, TV_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_PAGE_UP, 0), KT_UI_CHORD('b', KT_MOD_CTRL)),
    KT_UI_ROW(KT_TREEVIEW_PAGE_DOWN, "tree.page_down", "page down", TV_NAV, TV_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_PAGE_DOWN, 0), KT_UI_CHORD('f', KT_MOD_CTRL)),
    KT_UI_ROW(KT_TREEVIEW_TOP, "tree.top", "first", TV_NAV, TV_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_HOME, 0), KT_UI_CHORD('g', 0)),
    KT_UI_ROW(KT_TREEVIEW_BOTTOM, "tree.bottom", "last", TV_NAV, TV_GROUP, -1, 2,
              KT_UI_CHORD(KT_KEY_END, 0), KT_UI_CHORD('G', 0)),
    KT_UI_ROW(KT_TREEVIEW_EXPAND, "tree.expand", "expand", KT_TREEVIEW_SCOPE_BROWSE, TV_GROUP, 2, 2,
              KT_UI_CHORD(KT_KEY_RIGHT, 0), KT_UI_CHORD('l', 0)),
    KT_UI_ROW(KT_TREEVIEW_COLLAPSE, "tree.collapse", "collapse", KT_TREEVIEW_SCOPE_BROWSE, TV_GROUP, 2, 2,
              KT_UI_CHORD(KT_KEY_LEFT, 0), KT_UI_CHORD('h', 0)),
    KT_UI_ROW(KT_TREEVIEW_TOGGLE, "tree.toggle", "toggle", KT_TREEVIEW_SCOPE_BROWSE, TV_GROUP, 2, 1,
              KT_UI_CHORD(' ', 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TREEVIEW_CHOOSE, "tree.choose", "open", KT_TREEVIEW_SCOPE_BROWSE, TV_GROUP, 2, 1,
              KT_UI_CHORD(KT_KEY_ENTER, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TREEVIEW_FILTER, "tree.filter", "filter", KT_TREEVIEW_SCOPE_FILTERABLE, TV_GROUP, 1, 1,
              KT_UI_CHORD('/', 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TREEVIEW_FILTER_ACCEPT, "tree.filter_accept", "keep filter", KT_TREEVIEW_SCOPE_FILTERING, TV_GROUP, 2, 1,
              KT_UI_CHORD(KT_KEY_ENTER, 0), KT_UI_NO_CHORD),
    KT_UI_ROW(KT_TREEVIEW_FILTER_CLEAR, "tree.filter_clear", "clear filter",
              KT_TREEVIEW_SCOPE_FILTERING | KT_TREEVIEW_SCOPE_FILTERED, TV_GROUP, 2, 1,
              KT_UI_CHORD(KT_KEY_ESCAPE, 0), KT_UI_NO_CHORD),
};

static bool tv_has_children(const struct kt_tree *t, size_t idx) {
    return idx + 1 < t->count && t->nodes[idx + 1].depth > t->nodes[idx].depth;
}

static bool tv_filter_active(const struct kt_treeview *v) {
    return v->filter_visible && v->filter_capacity >= v->tree.count && v->filter.length > 0;
}

static bool tv_node_visible_unfiltered(const struct kt_tree *t, size_t idx) {
    unsigned depth;
    if (idx >= t->count) return false;
    depth = t->nodes[idx].depth;
    while (idx > 0 && depth > 0) {
        idx--;
        if (t->nodes[idx].depth < depth) {
            if (!t->nodes[idx].expanded) return false;
            depth = t->nodes[idx].depth;
        }
    }
    return true;
}

static bool tv_node_visible(const struct kt_treeview *v, size_t idx) {
    if (idx >= v->tree.count) return false;
    if (tv_filter_active(v)) return v->filter_visible[idx];
    return tv_node_visible_unfiltered(&v->tree, idx);
}

static void tv_recompute_filter(struct kt_treeview *v) {
    size_t stack[36];
    size_t i;
    const char *pat;
    if (!v->filter_visible || v->filter_capacity < v->tree.count) return;
    memset(v->filter_visible, 0, v->tree.count * sizeof(bool));
    if (v->filter.length == 0) return;
    pat = kt_textinput_value(&v->filter);
    memset(stack, 0, sizeof(stack));
    for (i = 0; i < v->tree.count; i++) {
        unsigned d = v->tree.nodes[i].depth;
        const char *label = v->tree.nodes[i].label ? v->tree.nodes[i].label : "";
        if (d < 36) stack[d] = i;
        if (kt_fuzzy(pat, label, NULL, 0) >= 0) {
            unsigned k;
            v->filter_visible[i] = true;
            for (k = 0; k < d && k < 36; k++) v->filter_visible[stack[k]] = true;
        }
    }
}

/* Forward O(N) visibility scan helpers. */
static size_t tv_visible_count(const struct kt_treeview *v) {
    size_t i, total = 0;
    unsigned hidden_depth = UINT_MAX;
    bool filtered = tv_filter_active(v);
    for (i = 0; i < v->tree.count; i++) {
        if (filtered) {
            if (v->filter_visible[i]) total++;
        } else {
            unsigned d = v->tree.nodes[i].depth;
            if (hidden_depth != UINT_MAX) {
                if (d > hidden_depth) continue;
                hidden_depth = UINT_MAX;
            }
            total++;
            if (!v->tree.nodes[i].expanded) hidden_depth = d;
        }
    }
    return total;
}

static size_t tv_visible_at(const struct kt_treeview *v, size_t ordinal) {
    size_t i, cur = 0;
    unsigned hidden_depth = UINT_MAX;
    bool filtered = tv_filter_active(v);
    for (i = 0; i < v->tree.count; i++) {
        if (filtered) {
            if (!v->filter_visible[i]) continue;
        } else {
            unsigned d = v->tree.nodes[i].depth;
            if (hidden_depth != UINT_MAX) {
                if (d > hidden_depth) continue;
                hidden_depth = UINT_MAX;
            }
            if (!v->tree.nodes[i].expanded) hidden_depth = d;
        }
        if (cur++ == ordinal) return i;
    }
    return KT_NONE;
}

static size_t tv_ordinal_of(const struct kt_treeview *v, size_t target) {
    size_t i, cur = 0;
    unsigned hidden_depth = UINT_MAX;
    bool filtered = tv_filter_active(v);
    for (i = 0; i < v->tree.count; i++) {
        if (filtered) {
            if (!v->filter_visible[i]) continue;
        } else {
            unsigned d = v->tree.nodes[i].depth;
            if (hidden_depth != UINT_MAX) {
                if (d > hidden_depth) continue;
                hidden_depth = UINT_MAX;
            }
            if (!v->tree.nodes[i].expanded) hidden_depth = d;
        }
        if (i == target) return cur;
        cur++;
    }
    return KT_NONE;
}

static void tv_ensure_selected_visible(struct kt_treeview *v) {
    size_t sel;
    if (!v->tree.count) { v->tree.selected = 0; return; }
    if (v->tree.selected >= v->tree.count) v->tree.selected = v->tree.count - 1;
    if (tv_node_visible(v, v->tree.selected)) return;
    sel = v->tree.selected;
    while (sel > 0 && !tv_node_visible(v, sel)) sel--;
    if (tv_node_visible(v, sel)) { v->tree.selected = sel; return; }
    sel = tv_visible_at(v, 0);
    v->tree.selected = sel != KT_NONE ? sel : 0;
}

static void tv_layout(const struct kt_treeview *v, struct kt_rect area,
                      struct kt_rect *body, struct kt_rect *filter_rect,
                      struct kt_rect *status_rect, struct kt_rect *sb_rect,
                      size_t total) {
    struct kt_rect rem = area;
    *status_rect = (struct kt_rect){0, 0, 0, 0};
    *filter_rect = (struct kt_rect){0, 0, 0, 0};
    *sb_rect = (struct kt_rect){0, 0, 0, 0};
    if (rem.width < 0) rem.width = 0;
    if (rem.height < 0) rem.height = 0;
    if (v->status_line && rem.height > 1) {
        rem.height--;
        *status_rect = (struct kt_rect){rem.x, rem.y + rem.height, rem.width, 1};
    }
    if (v->filtering && rem.height > 1) {
        rem.height--;
        *filter_rect = (struct kt_rect){rem.x, rem.y + rem.height, rem.width, 1};
    }
    if (v->scrollbar && rem.width > 1 && total > (size_t)rem.height) {
        rem.width--;
        *sb_rect = (struct kt_rect){rem.x + rem.width, rem.y, 1, rem.height};
    }
    *body = rem;
}

static void tv_reveal(struct kt_treeview *v) {
    size_t total = tv_visible_count(v), ord;
    struct kt_rect body, filter_rect, status_rect, sb_rect;
    struct kt_ui_rows rows;
    if (!total) { v->top = 0; return; }
    tv_layout(v, v->area, &body, &filter_rect, &status_rect, &sb_rect, total);
    if (body.height < 1) return;
    ord = tv_ordinal_of(v, v->tree.selected);
    if (ord == KT_NONE) ord = 0;
    rows.count = total;
    rows.height = NULL;
    rows.context = NULL;
    v->top = kt_ui_scroll_to(&rows, v->top, ord, body.height);
}

static bool tv_more_sibling(const struct kt_treeview *v, size_t idx, unsigned depth) {
    size_t i;
    bool filtered = tv_filter_active(v);
    for (i = idx + 1; i < v->tree.count; i++) {
        unsigned d = v->tree.nodes[i].depth;
        if (filtered && !v->filter_visible[i]) continue;
        if (d < depth) return false;
        if (d == depth) return true;
    }
    return false;
}

static size_t tv_parent_of(const struct kt_treeview *v, size_t idx) {
    unsigned d;
    if (idx == 0 || idx >= v->tree.count) return KT_NONE;
    d = v->tree.nodes[idx].depth;
    if (d == 0) return KT_NONE;
    while (idx > 0) {
        idx--;
        if (v->tree.nodes[idx].depth < d) return idx;
    }
    return KT_NONE;
}

bool kt_treeview_init(struct kt_treeview *v, struct kt_tree_node *nodes, size_t count) {
    if (!v) return false;
    memset(v, 0, sizeof(*v));
    if (!kt_tree_init(&v->tree, nodes, count)) return false;
    v->focused = true;
    v->scrollbar = true;
    v->status_line = false;
    v->guides = true;
    v->empty = "No entries";
    kt_textinput_init(&v->filter, NULL, 0);
    v->filter.prompt = "/ ";
    v->filter.placeholder = "filter...";
    v->style.text = KT_INK(KT_COLOR_TEXT, 0);
    v->style.selected = KT_STYLE(KT_COLOR_ON_SELECTION, KT_COLOR_SELECTION, KT_BOLD);
    v->style.selection = KT_STYLE(KT_COLOR_ON_SELECTION, KT_COLOR_SELECTION, 0);
    v->style.bar = KT_INK(KT_COLOR_ACCENT, KT_BOLD);
    v->style.bar_unfocused = KT_INK(KT_COLOR_BORDER, 0);
    v->style.guide = KT_INK(KT_COLOR_FAINT, 0);
    v->style.chevron = KT_INK(KT_COLOR_MUTED, 0);
    v->style.match = KT_INK(KT_COLOR_ACCENT, KT_BOLD);
    v->style.status = KT_STYLE(KT_COLOR_MUTED, KT_COLOR_SUNKEN, 0);
    v->style.empty = KT_INK(KT_COLOR_FAINT, KT_ITALIC);
    v->style.scrollbar = KT_INK(KT_COLOR_BORDER, 0);
    v->style.thumb = KT_INK(KT_COLOR_MUTED, 0);
    memcpy(v->keys, tv_keys, sizeof(tv_keys));
    return true;
}

void kt_treeview_filter_storage(struct kt_treeview *v, bool *visible, size_t capacity) {
    if (!v) return;
    v->filter_visible = visible;
    v->filter_capacity = visible ? capacity : 0;
    tv_recompute_filter(v);
    tv_ensure_selected_visible(v);
    tv_reveal(v);
}

void kt_treeview_set_filter(struct kt_treeview *v, const char *pattern) {
    if (!v) return;
    kt_textinput_set(&v->filter, pattern ? pattern : "");
    tv_recompute_filter(v);
    tv_ensure_selected_visible(v);
    v->top = 0;
    tv_reveal(v);
}

uint32_t kt_treeview_scope(const struct kt_treeview *v) {
    uint32_t scope = KT_TREEVIEW_SCOPE_BROWSE;
    if (!v) return scope;
    if (v->filter_visible && v->filter_capacity >= v->tree.count) scope |= KT_TREEVIEW_SCOPE_FILTERABLE;
    if (v->filtering) {
        scope = KT_TREEVIEW_SCOPE_FILTERING;
    } else if (tv_filter_active(v)) {
        scope |= KT_TREEVIEW_SCOPE_FILTERED;
    }
    return scope;
}

struct kt_keymap kt_treeview_keymap(struct kt_treeview *v) {
    struct kt_keymap km;
    km.bindings = v->keys;
    km.count = KT_TREEVIEW_ACTIONS;
    return km;
}

size_t kt_treeview_selected(const struct kt_treeview *v) {
    if (!v || !v->tree.count || v->tree.selected >= v->tree.count) return KT_NONE;
    if (tv_filter_active(v) && !v->filter_visible[v->tree.selected]) return KT_NONE;
    return v->tree.selected;
}

const struct kt_tree_node *kt_treeview_node(const struct kt_treeview *v, size_t index) {
    if (!v || index >= v->tree.count) return NULL;
    return &v->tree.nodes[index];
}

void kt_treeview_place(struct kt_treeview *v, struct kt_rect area) {
    if (!v) return;
    v->area = area;
    tv_reveal(v);
}

static enum kt_treeview_result tv_move_to_ord(struct kt_treeview *v, size_t ord) {
    size_t total = tv_visible_count(v), idx, prev = v->tree.selected;
    if (!total) return KT_TREEVIEW_HANDLED;
    if (ord >= total) ord = total - 1;
    idx = tv_visible_at(v, ord);
    if (idx == KT_NONE) return KT_TREEVIEW_HANDLED;
    v->tree.selected = idx;
    tv_reveal(v);
    return idx != prev ? KT_TREEVIEW_MOVED : KT_TREEVIEW_HANDLED;
}

enum kt_treeview_result kt_treeview_update(struct kt_treeview *v, const struct kt_msg *msg, struct kt_cmds *cmds) {
    bool consumed = false;
    int action;
    int wheel, mx, my;
    size_t total;
    struct kt_rect body, filter_rect, status_rect, sb_rect;
    if (!v || !msg) return KT_TREEVIEW_IGNORED;
    total = tv_visible_count(v);
    tv_layout(v, v->area, &body, &filter_rect, &status_rect, &sb_rect, total);

    wheel = kt_ui_wheel(msg);
    if (wheel && kt_ui_inside(v->area, msg->u.event.x, msg->u.event.y)) {
        struct kt_ui_rows rows;
        rows.count = total;
        rows.height = NULL;
        rows.context = NULL;
        v->top = kt_ui_scroll_by(&rows, v->top, (long)wheel * 3, body.height > 0 ? body.height : 1);
        return KT_TREEVIEW_HANDLED;
    }

    if (kt_ui_click(msg, body, &mx, &my)) {
        size_t hit = tv_visible_at(v, v->top + (size_t)my);
        (void)mx;
        if (hit == KT_NONE) return KT_TREEVIEW_IGNORED;
        if (hit == v->tree.selected) {
            if (!tv_filter_active(v) && tv_has_children(&v->tree, hit)) {
                v->tree.nodes[hit].expanded = !v->tree.nodes[hit].expanded;
                tv_reveal(v);
                return KT_TREEVIEW_TOGGLED;
            }
            return KT_TREEVIEW_CHOSEN;
        }
        v->tree.selected = hit;
        tv_reveal(v);
        return KT_TREEVIEW_MOVED;
    }

    if (v->filtering && (msg->type == KT_MSG_PASTE || (msg->type == KT_MSG_KEY && kt_event_text(&msg->u.event)))) {
        enum kt_textinput_result tr = kt_textinput_update(&v->filter, msg, cmds);
        if (tr == KT_TEXTINPUT_CHANGED) {
            tv_recompute_filter(v);
            tv_ensure_selected_visible(v);
            v->top = 0;
            tv_reveal(v);
            return KT_TREEVIEW_HANDLED;
        }
        return tr == KT_TEXTINPUT_IGNORED ? KT_TREEVIEW_IGNORED : KT_TREEVIEW_HANDLED;
    }

    action = kt_ui_action(v->keys, KT_TREEVIEW_ACTIONS, &v->chord, kt_treeview_scope(v), msg, &consumed);
    if (action >= 0) {
        size_t cur_ord = tv_ordinal_of(v, v->tree.selected);
        int page = body.height > 1 ? body.height : 1;
        if (cur_ord == KT_NONE) cur_ord = 0;
        switch (action) {
        case KT_TREEVIEW_UP:
            return cur_ord > 0 ? tv_move_to_ord(v, cur_ord - 1) : KT_TREEVIEW_HANDLED;
        case KT_TREEVIEW_DOWN:
            return tv_move_to_ord(v, cur_ord + 1);
        case KT_TREEVIEW_PAGE_UP:
            return tv_move_to_ord(v, cur_ord > (size_t)page ? cur_ord - (size_t)page : 0);
        case KT_TREEVIEW_PAGE_DOWN:
            return tv_move_to_ord(v, cur_ord + (size_t)page);
        case KT_TREEVIEW_TOP:
            return tv_move_to_ord(v, 0);
        case KT_TREEVIEW_BOTTOM:
            return total ? tv_move_to_ord(v, total - 1) : KT_TREEVIEW_HANDLED;
        case KT_TREEVIEW_EXPAND:
            if (!v->tree.count || v->tree.selected >= v->tree.count) return KT_TREEVIEW_HANDLED;
            if (!tv_filter_active(v) && tv_has_children(&v->tree, v->tree.selected)) {
                if (!v->tree.nodes[v->tree.selected].expanded) {
                    v->tree.nodes[v->tree.selected].expanded = true;
                    tv_reveal(v);
                    return KT_TREEVIEW_TOGGLED;
                }
                return tv_move_to_ord(v, cur_ord + 1);
            }
            return KT_TREEVIEW_HANDLED;
        case KT_TREEVIEW_COLLAPSE:
            if (!v->tree.count || v->tree.selected >= v->tree.count) return KT_TREEVIEW_HANDLED;
            if (!tv_filter_active(v) && tv_has_children(&v->tree, v->tree.selected) &&
                v->tree.nodes[v->tree.selected].expanded) {
                v->tree.nodes[v->tree.selected].expanded = false;
                tv_reveal(v);
                return KT_TREEVIEW_TOGGLED;
            }
            {
                size_t parent = tv_parent_of(v, v->tree.selected);
                if (parent != KT_NONE && tv_node_visible(v, parent)) {
                    v->tree.selected = parent;
                    tv_reveal(v);
                    return KT_TREEVIEW_MOVED;
                }
            }
            return KT_TREEVIEW_HANDLED;
        case KT_TREEVIEW_TOGGLE:
            if (!v->tree.count || v->tree.selected >= v->tree.count) return KT_TREEVIEW_HANDLED;
            if (!tv_filter_active(v) && tv_has_children(&v->tree, v->tree.selected)) {
                v->tree.nodes[v->tree.selected].expanded = !v->tree.nodes[v->tree.selected].expanded;
                tv_reveal(v);
                return KT_TREEVIEW_TOGGLED;
            }
            return KT_TREEVIEW_HANDLED;
        case KT_TREEVIEW_CHOOSE:
            return total && tv_node_visible(v, v->tree.selected) ? KT_TREEVIEW_CHOSEN : KT_TREEVIEW_HANDLED;
        case KT_TREEVIEW_FILTER:
            if (!v->filter_visible || v->filter_capacity < v->tree.count) return KT_TREEVIEW_IGNORED;
            v->filtering = true;
            v->filter.focused = true;
            return KT_TREEVIEW_HANDLED;
        case KT_TREEVIEW_FILTER_ACCEPT:
            v->filtering = false;
            v->filter.focused = false;
            return KT_TREEVIEW_HANDLED;
        case KT_TREEVIEW_FILTER_CLEAR:
            v->filtering = false;
            v->filter.focused = false;
            kt_textinput_set(&v->filter, "");
            tv_recompute_filter(v);
            tv_ensure_selected_visible(v);
            tv_reveal(v);
            return KT_TREEVIEW_HANDLED;
        default:
            break;
        }
    }

    if (v->filtering) {
        enum kt_textinput_result tr = kt_textinput_update(&v->filter, msg, cmds);
        if (tr == KT_TEXTINPUT_CHANGED) {
            tv_recompute_filter(v);
            tv_ensure_selected_visible(v);
            v->top = 0;
            tv_reveal(v);
            return KT_TREEVIEW_HANDLED;
        }
        if (tr != KT_TEXTINPUT_IGNORED) return KT_TREEVIEW_HANDLED;
    }

    return consumed ? KT_TREEVIEW_HANDLED : KT_TREEVIEW_IGNORED;
}

void kt_treeview_view(const struct kt_treeview *v, struct kt_canvas *canvas, struct kt_rect area) {
    struct kt_rect body, filter_rect, status_rect, sb_rect;
    size_t total, i, ord = 0;
    unsigned hidden_depth = UINT_MAX;
    size_t ancestor[36];
    int row = 0;
    bool filtered;
    if (!v || !canvas || area.width < 1 || area.height < 1) return;
    filtered = tv_filter_active(v);
    total = tv_visible_count(v);
    tv_layout(v, area, &body, &filter_rect, &status_rect, &sb_rect, total);
    memset(ancestor, 0, sizeof(ancestor));

    if (total == 0 && body.height > 0 && body.width > 0) {
        kt_text_aligned(canvas, (struct kt_rect){body.x, body.y, body.width, 1},
                        v->empty ? v->empty : "No entries", KT_ALIGN_LEFT, v->style.empty);
    }

    for (i = 0; i < v->tree.count && row < body.height; i++) {
        const struct kt_tree_node *n = &v->tree.nodes[i];
        unsigned d = n->depth;
        if (filtered) {
            if (!v->filter_visible[i]) continue;
            if (d < 36) ancestor[d] = i;
        } else {
            if (hidden_depth != UINT_MAX) {
                if (d > hidden_depth) continue;
                hidden_depth = UINT_MAX;
            }
            if (d < 36) ancestor[d] = i;
            if (!n->expanded) hidden_depth = d;
        }
        if (ord++ < v->top) continue;

        {
            struct kt_rect r = {body.x, body.y + row, body.width, 1};
            bool is_sel = i == v->tree.selected;
            bool branch = tv_has_children(&v->tree, i);
            int x = r.x + 1;
            struct kt_style base_style = n->style.fg || n->style.bg || n->style.attrs ? n->style : v->style.text;
            struct kt_style guide_style = v->style.guide;
            struct kt_style chev_style = v->style.chevron;
            struct kt_style match_style = v->style.match;

            if (is_sel) {
                kt_ui_selection(canvas, r, v->focused, v->style.selection, v->style.bar, v->style.bar_unfocused);
                if (v->focused) {
                    base_style = kt_ui_lit(v->style.selected, v->style.selection);
                    guide_style = kt_ui_lit(guide_style, v->style.selection);
                    chev_style = kt_ui_lit(chev_style, v->style.selection);
                    match_style = kt_ui_lit(match_style, v->style.selection);
                }
            }

            if (v->guides && d > 0) {
                unsigned k;
                for (k = 1; k < d && x + 1 < r.x + r.width; k++) {
                    bool cont = (k < 36) && tv_more_sibling(v, ancestor[k], k);
                    if (cont) {
                        kt_put(canvas, x, r.y, canvas->unicode ? 0x2502U : '|', guide_style);
                    }
                    x += 2;
                }
                if (x + 1 < r.x + r.width) {
                    bool more = tv_more_sibling(v, i, d);
                    uint32_t branch_glyph = more ? (canvas->unicode ? 0x251CU : '+')
                                                 : (canvas->unicode ? 0x2514U : '`');
                    uint32_t dash_glyph = canvas->unicode ? 0x2500U : '-';
                    kt_put(canvas, x, r.y, branch_glyph, guide_style);
                    if (x + 1 < r.x + r.width) kt_put(canvas, x + 1, r.y, dash_glyph, guide_style);
                    x += 2;
                }
            } else {
                x += (int)d * 2;
            }

            if (x < r.x + r.width) {
                if (branch) {
                    uint32_t chev = filtered || n->expanded
                                        ? (canvas->unicode ? 0x25BEU : 'v')
                                        : (canvas->unicode ? 0x25B8U : '>');
                    kt_put(canvas, x, r.y, chev, chev_style);
                } else {
                    kt_put(canvas, x, r.y, ' ', chev_style);
                }
                x += 2;
            }

            if (x < r.x + r.width) {
                struct kt_rect label_rect = {x, r.y, r.x + r.width - x, 1};
                const char *label = n->label ? n->label : "";
                if (filtered) {
                    (void)kt_ui_marked(canvas, label_rect, label, kt_textinput_value(&v->filter),
                                       base_style, match_style);
                } else {
                    (void)kt_text_aligned(canvas, label_rect, label, KT_ALIGN_LEFT, base_style);
                }
            }
        }
        row++;
    }

    if (sb_rect.width > 0 && sb_rect.height > 0) {
        kt_ui_scrollbar(canvas, sb_rect, total, v->top, (size_t)body.height,
                        v->style.scrollbar, v->style.thumb);
    }

    if (filter_rect.height > 0) {
        kt_textinput_view(&v->filter, canvas, filter_rect);
    }

    if (status_rect.height > 0) {
        char buf[96];
        size_t ord_sel = total ? tv_ordinal_of(v, v->tree.selected) : 0;
        if (ord_sel == KT_NONE) ord_sel = 0;
        kt_fill(canvas, status_rect, v->style.status);
        if (filtered) {
            snprintf(buf, sizeof(buf), " %zu/%zu (filtered)", total ? ord_sel + 1 : 0, total);
        } else {
            snprintf(buf, sizeof(buf), " %zu/%zu", total ? ord_sel + 1 : 0, total);
        }
        (void)kt_text_aligned(canvas, status_rect, buf, KT_ALIGN_LEFT, v->style.status);
    }
}
