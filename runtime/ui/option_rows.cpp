// Settings pages (option_rows.h): rows in a card, the selected row's description in a card beside it. The name on the left,
// the control in a box of one width on the right. One cursor for the controller, the keyboard and the mouse: the mouse
// takes it to the row it moves over.
//
// Adapted from SavageWindRecomp's runtime/ui/option_rows.mm (https://github.com/Revivedx/SavageWindRecomp @
// 575ad88e02f9a89a9a885d90039d48af33c982f4, MIT, Copyright (c) 2026 Revivedx and the Savage Wind Recomp contributors,
// Copyright (c) 2026 Peiikai): the left / right stepping and the hold speed-up. The rows
// read and write cfg keys instead of a settings struct, take their text from the menu catalog (menu_text), and show
// the default, "after restart" and environment notes; the text field, radio and on-screen keyboard rows are not ported.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "imgui.h"
#include "imgui_internal.h"   // SetKeyOwner, SetFocusID, NavCursorVisible, ImTextCharFromUtf8

#include "ui/option_rows.h"
#include "ui/theme.h"

extern "C" {
#include "cfg.h"
#include "platform/platform.h"
#include "ui_text.h"
// host.h pulls in cpu.h, which is C only: the one function needed from it, as declared there.
void rt_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
}

static float g_scale = 1;
static bool g_focus_req, g_take_first;   // opt_focus_first: requested / this page's first row takes it
static char g_focus_key[64];             // opt_focus_key: the row that takes the cursor when it is next drawn
static bool g_held;                      // the last row's left / right has been held a while (steppers go faster)
static ImVec2 g_pos, g_size, g_help, g_help_max;   // opt_area
static bool g_disable_next;              // opt_disable_next: the next row is greyed out with g_disable_note
static const char *g_disable_note;

static bool g_shut;                      // the rows drawn now belong to a section that is folded
static ImGuiStorage g_folded;            // by heading: folded until the game closes
static char g_query[128];                // opt_search_begin: the folded text looked for; "" no search
static int g_found;                      // the rows it found

// The description pane: this frame's selected row, the page's first row, and the last one shown.
struct Desc { char text[UI_DESC_BYTES], title[256]; bool is_default; };
static Desc g_focus, g_first, g_shown;

// disabled: the note of a row opt_disable_next greyed out, else NULL.
static void desc_set(Desc &d, const char *title, const char *desc, const char *key, const CfgMeta *m, const char *disabled,
                     bool is_default = false) {
    snprintf(d.title, sizeof d.title, "%s", title);
    d.is_default = is_default;
    int n = snprintf(d.text, sizeof d.text, "%s", desc);
    if (n < 0 || n >= (int)sizeof d.text) return;
    if (disabled)
        snprintf(d.text + n, sizeof d.text - n, "\n\n%s", disabled);
    else if (cfg_from_env(key))
        snprintf(d.text + n, sizeof d.text - n, "\n\n%s %s", menu_text(UI_MENU_SET_BY_ENV), key);
    else if (cfg_after_restart(m))
        snprintf(d.text + n, sizeof d.text - n, "\n\n%s", menu_text(UI_MENU_AFTER_RESTART));
}

void opt_focus_first(void) { g_focus_req = true; }

void opt_focus_key(const char *key) { snprintf(g_focus_key, sizeof g_focus_key, "%s", key); }

void opt_area(ImVec2 pos, ImVec2 size, ImVec2 help, ImVec2 help_max) {
    g_pos = pos, g_size = size, g_help = help, g_help_max = help_max;
}
ImVec2 opt_area_size(void) { return g_size; }

void opt_disable_next(UiTextId note) { opt_disable_next_text(menu_text(note)); }

void opt_disable_next_text(const char *note) {
    g_disable_next = true;
    g_disable_note = note;
}

void opt_begin(const char *id, float scale) {
    g_scale = scale;
    g_shut = false;
    ImGui::PushID(id);
    if (g_query[0]) return;   // the search has its own page around every tab's rows
    g_take_first = g_focus_req;
    g_focus_req = false;
    if (g_take_first) ImGui::NavMoveRequestCancel();   // this frame's move goes to the first row instead
    g_focus.text[0] = g_first.text[0] = 0;
    ImGui::SetCursorScreenPos(g_pos);
    ImGui::BeginChild("##rows", g_size, ImGuiChildFlags_NavFlattened);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, floorf(3 * scale)));
}

void opt_end(void) {
    if (g_query[0]) return ImGui::PopID();
    ImGui::PopStyleVar();
    ImGui::EndChild();
    // the selected row, else the last shown, else the first row
    if (g_focus.text[0]) g_shown = g_focus;
    else if (!g_shown.text[0]) g_shown = g_first;
    // its card: as tall as its text, its bottom level with the rows' card
    if (g_shown.text[0] && g_help_max.x > 200 * g_scale) {
        const float fs = ImGui::GetFontSize(), big = fs * 1.04f, small = floorf(fs * 0.88f), px = 34 * g_scale, py = 20 * g_scale;
        ImFont *font = ImGui::GetFont(), *bold = ui_bold_for(g_shown.title);
        const float wrap = g_help_max.x - px * 2;
        const ImVec2 t = bold->CalcTextSizeA(big, FLT_MAX, wrap, g_shown.title);
        const ImVec2 b = font->CalcTextSizeA(small, FLT_MAX, wrap, g_shown.text);
        const char *mark = g_shown.is_default ? menu_text(UI_MENU_DEFAULT_MARK) : "";
        const float gap = 10 * g_scale, mh = *mark ? small * 0.9f + gap : 0;
        const float h = fminf(t.y + gap * 2 + b.y + mh + py * 2, g_help_max.y);
        const ImVec2 p0(g_help.x, g_help.y - h), p1(g_help.x + g_help_max.x, g_help.y);
        ImDrawList *dl = ImGui::GetBackgroundDrawList();
        ui_card(dl, p0, p1, 22, false, g_scale);
        const ImVec4 clip(p0.x, p0.y, p1.x, p1.y - py * 0.5f);
        const float x = p0.x + px, line = fmaxf(1.0f, g_scale);
        float y = p0.y + py;
        dl->AddText(bold, big, ImVec2(x, y), UI_INK_BRIGHT, g_shown.title, NULL, wrap, &clip);
        y += t.y + gap * 0.7f;
        dl->AddRectFilled(ImVec2(x, y), ImVec2(p1.x - px, y + line), ui_fade(UI_ACCENT, 0.4f));
        dl->AddRectFilled(ImVec2(x, y - line), ImVec2(x + 90 * g_scale, y + line * 2), UI_ACCENT);
        y += gap * 1.3f;
        dl->AddText(font, small, ImVec2(x, y), IM_COL32(185, 221, 230, 255), g_shown.text, NULL, wrap, &clip);
        y += b.y + gap;
        if (*mark) dl->AddText(font, small * 0.9f, ImVec2(x, y), UI_MUTED, mark, NULL, wrap, &clip);
    }
    ImGui::PopID();
}

// ---- the search: every tab draws its rows into one page, and those that do not match draw nothing

// Lower case without accents, for comparing: Latin and Vietnamese letters to their base letter, Cyrillic to lower case.
static void fold(const char *in, char *out, size_t size) {
    static const char latin[] =   // U+00C0..U+017F
        "aaaaaaaceeeeiiiidnooooo*ouuuuypsaaaaaaaceeeeiiiidnooooo/ouuuuypyaaaaaaccccccccddddeeeeeeeeeegggg"
        "gggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
    static const char viet[] =    // U+1EA0..U+1EF9
        "aaaaaaaaaaaaaaaaaaaaaaaaeeeeeeeeeeeeeeeeiiiioooooooooooooooooooooooouuuuuuuuuuuuuuyyyyyyyy";
    static_assert(sizeof latin == 0x180 - 0xC0 + 1 && sizeof viet == 0x1EFA - 0x1EA0 + 1, "one letter per character");
    size_t n = 0;
    while (*in && n + 5 < size) {
        unsigned c;
        in += ImTextCharFromUtf8(&c, in, nullptr);
        if (c >= 'A' && c <= 'Z') c += 32;
        else if (c >= 0xC0 && c < 0x180) c = (unsigned char)latin[c - 0xC0];
        else if (c >= 0x1EA0 && c < 0x1EFA) c = (unsigned char)viet[c - 0x1EA0];
        else if (c == 0x1A0 || c == 0x1A1) c = 'o';
        else if (c == 0x1AF || c == 0x1B0) c = 'u';
        else if (c >= 0x410 && c < 0x430) c += 0x20;
        else if (c >= 0x400 && c < 0x410) c += 0x50;
        char u[5];
        n += (size_t)snprintf(out + n, size - n, "%s", ImTextCharToUtf8(u, c));
    }
    out[n] = 0;
}

int opt_search_check(void) {   // --probe-window, with the font's
    char b[64];
    fold("Écran ŒÝŁŻ ÿ Ẩỹ Ỵ ưƠ ЯЁ 解像度", b, sizeof b);
    return !strcmp(b, "ecran oylz y ay y uo яё 解像度");
}

void opt_search_begin(const char *query, float scale) {
    static char last[sizeof g_query];
    g_query[0] = 0;
    opt_begin("##search", scale);
    fold(query, g_query, sizeof g_query);
    if (strcmp(last, g_query)) {   // another text: its first row is described, and the page starts at its top
        snprintf(last, sizeof last, "%s", g_query);
        g_shown.text[0] = 0;
        ImGui::SetScrollY(0);
    }
    g_found = 0;
}
bool opt_searching(void) { return g_query[0] != 0; }
int opt_search_end(UiTextId none) {
    g_query[0] = 0;
    if (!g_found) opt_text(none);
    opt_end();
    return g_found;
}

// Whether a row stays out: folded with its section, or not what the search looks for ("##" rows are actions, which
// belong to their page).
static bool left_out(const char *key, const char *label, const char *desc) {
    if (!g_query[0]) return g_shut;
    if (!strncmp(key, "##", 2)) return true;
    static char hay[UI_DESC_BYTES + 512];
    fold(label, hay, 512);
    if (!strstr(hay, g_query)) {
        fold(desc, hay, sizeof hay);
        if (!strstr(hay, g_query)) return true;
    }
    g_found++;
    return false;
}

// The item just added takes the cursor when the page asks for it (its first row, opt_focus_key) or the mouse moves over
// it. Returns whether it has the cursor.
bool opt_take_cursor(const char *key) {
    const bool to_key = g_focus_key[0] && !strcmp(key, g_focus_key);
    const ImVec2 moved = ImGui::GetIO().MouseDelta;
    const bool mouse = (moved.x != 0 || moved.y != 0) && ImGui::IsItemHovered() && !ImGui::IsAnyItemActive();
    if (g_take_first || to_key || (mouse && !ImGui::IsItemFocused())) {
        ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
        ImGui::SetNavCursorVisible(true);
        if (g_take_first) ImGui::SetScrollY(0);   // the page's top: text and a heading above the first row show
        else if (to_key) ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);   // as a cursor move would (the last row whole)
        g_take_first = false;
        if (to_key) g_focus_key[0] = 0;
    }
    return ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible;
}

// What a row shows besides its label.
struct RowView {
    const char *value;   // in the control; "" for none
    bool is_default;     // the value is the setting's default: not highlighted, "default" in the description
    bool arrows;         // a stepper: < value >, the arrows click too
    const char *note;    // under the label; NULL for none
    int check = -1;      // a switch in place of the value: 0 off, 1 on
    float share = -1;    // a slider: where the value is, 0..1
    int at = -1, of = 0; // a choice: its place in the list, for the marks under the value
    bool link = false;   // leads to a page of its own: a box across the row
};
static float g_drag = -1;   // the last row's slider is held with the mouse: where, 0..1

// The switch: a diamond, lit when on.
static void draw_switch(ImDrawList *dl, ImVec2 c, bool on, bool off) {
    const float s = g_scale, r = 21 * s;
    if (off) {
        ui_diamond(dl, c, r, UI_SUNKEN, UI_GREY, 2 * s);
        if (on) ui_diamond(dl, c, 10 * s, UI_GREY, 0, 0);
    } else if (on) {
        ui_glow(dl, c, 32 * s, UI_ACCENT);
        ui_diamond(dl, c, r, IM_COL32(4, 32, 44, 255), IM_COL32(191, 246, 255, 255), 2 * s);
        ui_glow(dl, c, 17 * s, UI_ACCENT);
        ui_diamond(dl, c, 10 * s, UI_CORE, 0, 0);
    } else {
        ui_diamond(dl, c, r, IM_COL32(27, 13, 3, 255), ui_fade(UI_ORANGE, 0.75f), 2 * s);
    }
}

// One row: draws it, handles A / click and left / right while selected. Returns 2 (A / click), -1 / +1 (left / right),
// 3 / 4 (move up / down, movable rows only) or 0; always 0 for a row the environment fixes (greyed out, still selectable
// so its description shows). movable: the top / left face buttons, Ctrl+Up / Ctrl+Down and two drawn arrows move it.
static int row_text(const char *key, const char *label, const char *desc, const RowView &v, bool movable) {
    const CfgMeta *m = cfg_meta(key);
    const char *disabled = g_disable_next ? g_disable_note : NULL;
    g_disable_next = false;
    g_drag = -1;
    g_held = false;
    if (left_out(key, label, desc)) return 0;
    const bool off = disabled || cfg_from_env(key) != 0;
    ImGui::PushID(key);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    // h whole pixels: ImGui truncates cursor positions, which rounds a fractional height the other way above the window's
    // top (negative y), so the page grew a pixel per row scrolled out and a row scrolled to the bottom was cut off
    const float s = g_scale, fs = ImGui::GetFontSize(), w = ImGui::GetContentRegionAvail().x, h = floorf(58 * s);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));   // the row's own light shows the selection
    const bool clicked = ImGui::InvisibleButton("##row", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    const bool held = ImGui::IsItemActive() && ImGui::IsMouseDown(0), foc = opt_take_cursor(key);
    int step = clicked && !off ? 2 : 0;
    if (foc && !off) {
        // the left stick arrives as the D-pad (menu.cpp pad_events)
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft) || ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) step = -1;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight) || ImGui::IsKeyPressed(ImGuiKey_RightArrow)) step = 1;
        static const ImGuiKey steps[] = {ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_LeftArrow,
                                         ImGuiKey_RightArrow};
        for (ImGuiKey k : steps) {
            if (ImGui::GetKeyData(k)->DownDuration > 1.0f) g_held = true;
            // left and right belong to the row (navigation would otherwise move sideways out of the page)
            ImGui::SetKeyOwner(k, ImGui::GetItemID());
        }
        if (movable) {
            const bool ctrl = ImGui::GetIO().KeyCtrl;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false) || (ctrl && ImGui::IsKeyPressed(ImGuiKey_UpArrow)))
                step = 3;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) || (ctrl && ImGui::IsKeyPressed(ImGuiKey_DownArrow)))
                step = 4;
        }
    }
    if (foc) desc_set(g_focus, label, desc, key, m, disabled, v.is_default && m);
    if (!g_first.text[0]) desc_set(g_first, label, desc, key, m, disabled, v.is_default && m);

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImFont *font = ImGui::GetFont();
    const float cy = p.y + h * 0.5f, small = fs * 0.68f, mx = ImGui::GetIO().MousePos.x, line = 3 * s;
    const ImVec2 q(p.x + w, p.y + h), a(v.link ? p.x + 2 * s : q.x - floorf(w * 0.55f), p.y + 3 * s), b(q.x - 2 * s, q.y - 3 * s);
    const ImU32 ink = off ? UI_GREY : foc ? UI_INK_BRIGHT : UI_INK, mark = off ? UI_GREY : foc ? UI_INK_BRIGHT : UI_SAND;
    if (foc) ui_cursor(dl, p, q, s);
    const bool released = clicked && ImGui::IsMouseReleased(0);   // by the mouse, not A
    float left = b.x;   // where the control starts
    // the value in the middle of the box, smaller when long
    auto centred = [&](const char *t, float x0, float x1, float y) {
        const float tw = ImGui::CalcTextSize(t).x, room = x1 - x0, size = tw > room ? fmaxf(fs * room / tw, fs * 0.62f) : fs * 0.97f;
        const float vw = font->CalcTextSizeA(size, FLT_MAX, 0, t).x;
        const ImVec4 clip(x0, a.y, x1, b.y);
        dl->AddText(font, size, ImVec2(vw < room ? x0 + (room - vw) * 0.5f : x0, y - size * 0.5f), ink, t, NULL, 0, &clip);
    };
    if (v.check >= 0) {
        const ImVec2 c(q.x - 33 * s, cy);
        draw_switch(dl, c, v.check != 0, off);
        left = c.x - 26 * s;
    } else if (v.link) {
        ui_well(dl, a, b, foc, s);
        const float tip = b.x - 20 * s, vw = ImGui::CalcTextSize(v.value).x;
        ui_chevron(dl, ImVec2(tip, cy), 1, 0, 8 * s, mark, line);
        left = tip - 24 * s - vw;
        dl->AddText(ImVec2(left, cy - fs * 0.5f), UI_MUTED, v.value);
    } else if (v.arrows) {
        left = a.x;
        const float arrow = 52 * s;
        ui_well(dl, a, b, foc, s);
        ui_chevron(dl, ImVec2(a.x + 20 * s, cy), -1, 0, 8 * s, mark, line);
        ui_chevron(dl, ImVec2(b.x - 20 * s, cy), 1, 0, 8 * s, mark, line);
        centred(v.value, a.x + arrow, b.x - arrow, cy - 5 * s);
        const float y = b.y - 11 * s, x0 = a.x + 78 * s, x1 = b.x - 78 * s;
        if (v.share >= 0) {   // the line under the value, filled up to it
            const float x = x0 + (x1 - x0) * ImMin(v.share, 1.0f);
            dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + line), IM_COL32(29, 83, 103, 255));
            if (!off) dl->AddRectFilled(ImVec2(x0, y - 2 * s), ImVec2(x, y + line + 2 * s), ui_fade(UI_ACCENT, 0.22f));
            dl->AddRectFilled(ImVec2(x0, y), ImVec2(x, y + line), off ? UI_GREY : UI_ACCENT);
            const float from = ImGui::GetIO().MouseClickedPos[0].x;
            const bool inside = from >= a.x + arrow && from <= b.x - arrow;   // the whole box between the arrows drags
            if (released && !off) step = inside || from < a.x ? 0 : from < a.x + arrow ? -1 : 1;
            if (!off && held && inside) g_drag = ImClamp((mx - x0) / (x1 - x0), 0.0f, 1.0f);
        } else {
            if (v.of > 1) {   // one mark per choice
                const float room = x1 - x0, gap = ImMin(6 * s, room / v.of * 0.3f), pw = ImMin(14 * s, room / v.of - gap);
                float x = (a.x + b.x - v.of * (pw + gap) + gap) * 0.5f;
                for (int i = 0; i < v.of; i++, x += pw + gap) {
                    if (i == v.at && !off)
                        dl->AddRectFilled(ImVec2(x - 2 * s, y - 2 * s), ImVec2(x + pw + 2 * s, y + line + 2 * s), ui_fade(UI_ACCENT, 0.3f));
                    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + pw, y + line), i != v.at ? UI_BORDER : off ? UI_GREY : UI_ACCENT);
                }
            }
            if (released && !off && mx >= a.x && mx <= a.x + arrow) step = -1;   // elsewhere on: the next one
        }
    } else {
        const float vw = ImGui::CalcTextSize(v.value).x, x1 = q.x - 14 * s;
        if (key[0] == '#' && !*v.value) {   // an action
            left = x1 - 20 * s;
            ui_chevron(dl, ImVec2(x1 - 4 * s, cy), 1, 0, 8 * s, mark, line);
        } else {
            left = x1 - vw;
            dl->AddText(ImVec2(left, cy - fs * 0.5f), ink, v.value);
        }
        if (movable) {   // up and down arrows left of the value; a click on one moves the row
            // a fixed value column (On / Off differ in width) keeps the arrows of the rows in one line
            const float cx = x1 - fmaxf(vw, fs * 2.8f) - fs * 1.2f;
            ui_chevron(dl, ImVec2(cx, cy - fs * 0.55f), 0, -1, 8 * s, mark, line);
            ui_chevron(dl, ImVec2(cx, cy + fs * 0.55f), 0, 1, 8 * s, mark, line);
            if (released && !off && mx >= cx - fs * 0.8f && mx <= cx + fs * 0.8f)
                step = ImGui::GetIO().MousePos.y < cy ? 3 : 4;
            left = cx - fs * 0.6f;
        }
    }
    // the label and its note, clipped before the control; a long one gets smaller first, then takes two lines
    const char *note = disabled ? disabled : off ? menu_text(UI_MENU_SET_BY_ENV) : v.note && *v.note ? v.note
                     : cfg_after_restart(m) ? menu_text(UI_MENU_AFTER_RESTART) : NULL;
    const float x = p.x + 18 * s, room = left - 10 * s - x, lw = ImGui::CalcTextSize(label).x;
    const ImVec4 clip(p.x, p.y, left - 8 * s, q.y);
    const ImU32 name = off ? UI_GREY : foc ? UI_INK_BRIGHT : UI_INK;
    if (!note && lw > room * 1.25f) {
        const float size = fs * 0.8f, th = font->CalcTextSizeA(size, FLT_MAX, room, label).y;
        dl->AddText(font, size, ImVec2(x, cy - ImMin(th, h) * 0.5f), name, label, NULL, room, &clip);
    } else {
        const float size = lw > room ? fmaxf(fs * room / lw, fs * 0.6f) : fs;
        dl->AddText(font, size, ImVec2(x, note ? cy - size * 0.92f : cy - size * 0.5f), name, label, NULL, 0, &clip);
        if (note) dl->AddText(font, small, ImVec2(x, cy + fs * 0.12f), v.note && !off ? UI_SECTION : UI_MUTED, note, NULL, 0, &clip);
    }
    ImGui::PopID();
    return off ? 0 : step;
}

static int row(const char *key, UiTextId label, UiTextId desc, const RowView &v) {
    return row_text(key, menu_text(label), menu_text(desc), v, false);
}

int opt_text_row(const char *id, const char *label, const char *value, const char *note, const char *desc,
                 bool movable) {
    RowView v = {value ? value : "", false, false, note};
    return row_text(id, label, desc, v, movable);
}

// ---- writing a setting: at once in memory (live settings follow), to settings.ini a moment later (opt_save_tick)
static uint64_t g_save_at;   // plat_now_ns deadline of the pending write; 0 none
static bool g_save_logged;

static void apply(const char *key, const char *value) {
    if (*value) {
        cfg_set(key, value);
    } else {   // the automatic choice: the key unset, its line removed from settings.ini
        const char *k = key;
        cfg_reset(&k, 1);
    }
    opt_save_soon();
}

void opt_save_soon(void) { g_save_at = plat_now_ns() + 400000000ull; }

int opt_save_tick(int force) {
    if (!g_save_at || (!force && plat_now_ns() < g_save_at)) return g_save_at != 0;
    g_save_at = 0;
    if (!cfg_save() && !g_save_logged) {
        g_save_logged = true;
        rt_log("menu: could not write settings.ini; the changed settings hold for this session");
    }
    return 0;
}

// ---- rows

bool opt_toggle(const char *key, UiTextId label, UiTextId desc, bool inverted) {
    const CfgMeta *m = cfg_meta(key);
    bool set = cfg_bool(key) != 0, def = m && strcmp(m->def, "0") != 0;
    bool on = set != inverted;   // what the row shows
    RowView v = {"", set == def, false, NULL, on};
    if (!row(key, label, desc, v)) return false;   // any step flips it
    apply(key, set ? "0" : "1");
    return true;
}

bool opt_button(const char *id, UiTextId label, UiTextId desc, const char *value) {
    RowView v = {value ? value : "", false, false, NULL};
    return row(id, label, desc, v) == 2;   // A or a click; left and right do nothing
}

bool opt_toggle_text(const char *id, const char *label, const char *desc, bool on, const char *value) {
    RowView v = {value ? value : "", !on, false, NULL, value ? -1 : on};
    return row_text(id, label, desc, v, false) != 0;   // any step flips it
}

bool opt_link(const char *id, UiTextId label, UiTextId desc, const char *value) {
    RowView v = {value, false, false, NULL};
    v.link = true;
    const int s = row(id, label, desc, v);
    return s == 2 || s == 1;
}

void opt_group_text(const char *title) {
    g_shut = false;
    if (g_query[0]) return;
    const float s = g_scale, h = floorf(42 * s), size = ImGui::GetFontSize() * 0.8f;
    ImGui::Dummy(ImVec2(0, floorf(6 * s)));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, cy = p.y + h * 0.5f;
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));
    const bool clicked = ImGui::InvisibleButton(title, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    bool &shut = *g_folded.GetBoolRef(ImGui::GetItemID());
    if (clicked) shut = !shut;
    const bool first = g_take_first && !shut;   // the first row under it has the cursor before it
    if (first) g_take_first = false;
    const bool foc = opt_take_cursor(title);
    if (first) g_take_first = true;
    g_shut = shut;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if (foc) dl->AddRectFilledMultiColor(p, ImVec2(p.x + w, p.y + h), ui_fade(UI_ORANGE, 0.30f), ui_fade(UI_ORANGE, 0),
                                         ui_fade(UI_ORANGE, 0), ui_fade(UI_ORANGE, 0.30f));
    const ImVec2 dot(p.x + 18 * s, cy);
    ui_glow(dl, dot, 13 * s, UI_ORANGE);
    ui_diamond(dl, dot, 6.5f * s, UI_ORANGE, 0, 0);
    ImFont *bold = ui_bold_for(title);
    const float x = p.x + 36 * s, end = p.x + w - 50 * s, tw = bold->CalcTextSizeA(size, FLT_MAX, 0, title).x;
    const ImVec4 clip(p.x, p.y, end, p.y + h);
    dl->AddText(bold, size, ImVec2(x, cy - size * 0.5f), UI_SECTION, title, NULL, 0, &clip);
    if (x + tw + 12 * s < end)
        dl->AddRectFilledMultiColor(ImVec2(x + tw + 12 * s, cy), ImVec2(end, cy + fmaxf(1.0f, s)), ui_fade(UI_ORANGE, 0.7f),
                                    ui_fade(UI_ORANGE, 0.07f), ui_fade(UI_ORANGE, 0.07f), ui_fade(UI_ORANGE, 0.7f));
    if (shut) ui_chevron(dl, ImVec2(p.x + w - 22 * s, cy), 1, 0, 7 * s, UI_ORANGE, 3 * s);
    else ui_chevron(dl, ImVec2(p.x + w - 27 * s, cy + 4 * s), 0, 1, 7 * s, UI_ORANGE, 3 * s);
}

void opt_text_str(const char *text, bool warn) {
    if (g_query[0] || g_shut) return;
    ImGui::Indent(18 * g_scale);
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(ImColor(warn ? UI_DANGER : UI_MUTED).Value, "%s", text);
    ImGui::PopTextWrapPos();
    ImGui::Unindent(18 * g_scale);
}

void opt_group(UiTextId title) { opt_group_text(menu_text(title)); }

void opt_text(UiTextId text, bool warn) { opt_text_str(menu_text(text), warn); }

bool opt_choice_list(const char *key, UiTextId label, const char *const *values, const char *const *names, int n,
                     UiTextId desc, int cur, const char *note) {
    const CfgMeta *m = cfg_meta(key);
    const char *now = cfg_value(key);
    if (cur < 0)
        for (int i = 0; i < n; i++)
            if (!strcmp(values[i], now)) cur = i;
    int def = -1;
    for (int i = 0; m && i < n; i++)
        if (!strcmp(values[i], m->def)) def = i;
    RowView v = {cur >= 0 ? names[cur] : now, cur == def, true, note, -1, -1, cur, n};
    int step = row(key, label, desc, v);
    if (!step || n <= 0) return false;
    int nv;
    if (cur < 0) nv = 0;
    else if (step == 2) nv = (cur + 1) % n;               // A / click: the next value, round to the first
    else nv = cur + step < 0 ? 0 : cur + step >= n ? n - 1 : cur + step;   // left / right stop at the ends
    if (nv == cur) return false;
    apply(key, values[nv]);
    return true;
}

bool opt_choice(const char *key, UiTextId label, const UiTextId *names, int n, UiTextId desc, const char *note) {
    enum { MAX = 32 };
    const CfgMeta *m = cfg_meta(key);
    const char *values[MAX], *shown[MAX];
    char buf[256];
    int k = 0;
    if (m && !m->def[0]) values[k++] = "";   // the automatic choice
    snprintf(buf, sizeof buf, "%s", m && m->values ? m->values : "");
    for (char *s = buf, *e; *s && k < MAX; s = e) {
        e = strchr(s, '|');
        if (e) *e++ = 0;
        else e = s + strlen(s);
        values[k++] = s;
    }
    if (n > k) n = k;
    for (int i = 0; i < n; i++) shown[i] = menu_text(names[i]);
    return opt_choice_list(key, label, values, shown, n, desc, -1, note);
}

bool opt_slider(const char *key, UiTextId label, float lo, float hi, UiTextId desc, float step, const char *fmt,
                const char *note, const char *fallback) {
    const char *set = cfg_get(key);
    const char *src = fallback && !(set && *set) ? fallback : key;   // unset: show the value in effect, the fallback's
    const CfgMeta *m = cfg_meta(src);
    double v = cfg_double(src), def = m ? strtod(m->def, NULL) : lo;
    char shown[48];
    snprintf(shown, sizeof shown, fmt, v);
    RowView rv = {shown, fabs(v - def) < step * 0.01, true, note, -1, ImClamp((float)((v - lo) / (hi - lo)), 0.0f, 1.0f)};
    int s = row(key, label, desc, rv);
    const float drag = g_drag;
    if (!s && drag < 0) return false;
    int steps = g_held && (hi - lo) > 40 * step ? 10 : 1;   // held: ten steps at a time over a long range
    double n = round(v / step) * step + (s == 2 ? step : s * step * steps);
    if (s == 2 && n > hi + step * 0.01) n = lo;   // A / click past the top goes round; left / right stop at the ends
    if (drag >= 0) n = round((lo + drag * (hi - lo)) / step) * step;
    n = n < lo ? lo : n > hi ? hi : n;
    if (fabs(n - v) < step * 0.01) return false;
    char out[32];
    if (step >= 1) snprintf(out, sizeof out, "%d", (int)lround(n));
    else snprintf(out, sizeof out, "%g", round(n / step) * step);
    apply(key, out);
    return true;
}

// ---- binding rows (the remapping rows of the Controls tab): a label and three cells, each its own nav item

// Text centred (left-aligned when centred is false) in [x0, x1] on a row from y to y + h, at the font size or smaller so
// a long name ("Right stick press", "Right arrow") fits; under 65 % it is clipped instead.
static void fit_text(ImDrawList *dl, float x0, float x1, float y, float h, ImU32 col, const char *t, bool centred) {
    ImFont *font = ImGui::GetFont();
    float fs = ImGui::GetFontSize(), room = x1 - x0, tw = font->CalcTextSizeA(fs, FLT_MAX, 0, t).x;
    if (tw > room) {
        fs = fmaxf(fs * room / tw, fs * 0.65f);
        tw = font->CalcTextSizeA(fs, FLT_MAX, 0, t).x;
    }
    float x = centred && tw < room ? x0 + (room - tw) * 0.5f : x0;
    ImVec4 clip(x0, y, x1, y + h);
    dl->AddText(font, fs, ImVec2(x, y + (h - fs) * 0.5f), col, t, NULL, 0, &clip);
}

// The label column and the three cells of a binding row of width w.
static void bind_columns(float x, float w, float cx[3], float *cw) {
    float lw = floorf(w * 0.34f), gap = floorf(8 * g_scale);
    *cw = floorf((w - lw - gap * 3) / 3);
    for (int c = 0; c < 3; c++) cx[c] = x + lw + gap + c * (*cw + gap);
}

void opt_bind_header(UiTextId c0, UiTextId c1, UiTextId c2) {
    if (g_query[0] || g_shut) return;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, cx[3], cw, fs = ImGui::GetFontSize() * 0.8f;
    bind_columns(p.x, w, cx, &cw);
    const UiTextId cols[3] = {c0, c1, c2};
    ImFont *font = ImGui::GetFont();
    for (int c = 0; c < 3; c++) {
        const char *t = menu_text(cols[c]);
        float tw = font->CalcTextSizeA(fs, FLT_MAX, 0, t).x;
        ImGui::GetWindowDrawList()->AddText(font, fs, ImVec2(cx[c] + (cw - tw) * 0.5f, p.y), UI_MUTED, t);
    }
    ImGui::Dummy(ImVec2(w, fs * 1.2f));
}

int opt_bind_row(const char *key, const char *label, UiTextId desc, const char *const cells[3], const bool enabled[3],
                 const char *note) {
    if (g_query[0] || g_shut) return -1;
    ImGui::PushID(key);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float fs = ImGui::GetFontSize(), w = ImGui::GetContentRegionAvail().x, h = floorf(50 * g_scale), cx[3], cw;
    bind_columns(p.x, w, cx, &cw);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float pad = 12 * g_scale;
    fit_text(dl, p.x + 18 * g_scale, cx[0] - fs * 0.3f, p.y, h, UI_INK, label, false);
    int result = -1;
    bool row_foc = false;
    for (int c = 0; c < 3; c++) {
        ImVec2 a(cx[c], p.y), b(cx[c] + cw, p.y + h);
        const char *t = cells[c] && cells[c][0] ? cells[c] : "-";
        if (!enabled[c]) {   // not a nav item: the cursor skips it
            dl->AddRect(a, b, UI_SUNKEN);
            fit_text(dl, a.x + pad, b.x - pad, a.y, h, UI_GREY, t, true);
            continue;
        }
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(c);
        ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));   // the cell's own border shows the selection
        bool clicked = ImGui::InvisibleButton("##cell", ImVec2(cw, h), ImGuiButtonFlags_EnableNav);
        ImGui::PopStyleColor();
        char id[80];
        snprintf(id, sizeof id, "%s#%d", key, c);
        const bool foc = opt_take_cursor(id);
        row_foc |= foc;
        if (clicked) result = c;
        if (foc && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false) ||
                    ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)))
            result = 10 + c;
        if (foc) dl->AddRectFilled(ImVec2(a.x - 3 * g_scale, a.y), ImVec2(b.x + 3 * g_scale, b.y), ui_fade(UI_ACCENT, 0.25f));
        ui_well(dl, a, b, foc, g_scale);
        fit_text(dl, a.x + pad, b.x - pad, a.y, h, UI_INK_BRIGHT, t, true);
        ImGui::PopID();
    }
    char k[64];
    snprintf(k, sizeof k, "ACR_%s", key);
    if (row_foc) desc_set(g_focus, label, menu_text(desc), k, NULL, NULL);
    if (!g_first.text[0]) desc_set(g_first, label, menu_text(desc), k, NULL, NULL);
    if (note && row_foc) {   // e.g. what moved here, after the description
        Desc &d = g_focus;
        size_t n = strlen(d.text);
        snprintf(d.text + n, sizeof d.text - n, "\n\n%s", note);
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(w, h));
    ImGui::PopID();
    return result;
}
