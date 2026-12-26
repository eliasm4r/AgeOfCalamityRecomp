// The achievements: the menu's tab, a list with the total and the medals above it, and the popup of one just earned, drawn
// over the game at the bottom (achievements.c says which are earned).
#include <algorithm>
#include <cfloat>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "imgui.h"
#include "imgui_internal.h"   // ImClamp, ImLerp
#include "ui/achievements_page.h"
#include "ui/option_rows.h"
#include "ui/theme.h"

extern "C" {
#include "achievements.h"
#include "cfg.h"
#include "platform/platform.h"
#include "ui_text.h"
}

enum { ICON_SWORD, ICON_FLAME, ICON_CROWN, ICON_BOLT, ICON_TARGET, ICON_BEAST, ICON_BOOK, ICON_LEAF, ICON_CHEST, ICON_RUPEE, ICON_STAR };
// Their strokes on a 24 x 24 grid, in tenths: x and y in turn, 255 between strokes, twice at the end.
static const unsigned char kIcons[][87] = {
    {200, 40, 90, 150, 255, 200, 40, 150, 40, 70, 120, 255, 200, 40, 200, 90, 120, 170, 255, 50, 130, 110, 190, 255,
     80, 160, 40, 200, 255, 255},
    {120, 30, 130, 56, 145, 76, 162, 94, 175, 114, 180, 140, 174, 166, 157, 187, 133, 198, 107, 198, 83, 187, 66, 166,
     60, 140, 62, 124, 67, 111, 73, 99, 78, 86, 80, 70, 91, 76, 99, 83, 105, 90, 109, 99, 110, 110, 116, 98,
     121, 85, 124, 70, 124, 52, 120, 30, 120, 30, 255, 255},
    {40, 190, 200, 190, 255, 50, 160, 30, 70, 80, 110, 120, 40, 160, 110, 210, 70, 190, 160, 50, 160, 255, 255},
    {130, 30, 50, 140, 110, 140, 100, 210, 190, 90, 130, 90, 130, 30, 255, 255},
    {120, 40, 85, 48, 57, 70, 42, 102, 42, 138, 57, 170, 85, 192, 120, 200, 155, 192, 183, 170, 198, 138, 198, 102,
     183, 70, 155, 48, 120, 40, 120, 40, 255, 120, 90, 107, 93, 97, 101, 91, 113, 91, 127, 97, 139, 107, 147, 120,
     150, 133, 147, 143, 139, 149, 127, 149, 113, 143, 101, 133, 93, 120, 90, 120, 90, 255, 120, 10, 120, 50, 255, 120,
     190, 120, 230, 255, 10, 120, 50, 120, 255, 190, 120, 230, 120, 255, 255},
    {20, 190, 80, 80, 120, 140, 150, 90, 220, 190, 20, 190, 255, 80, 80, 90, 130, 255, 150, 90, 140, 150, 255, 255},
    {120, 60, 102, 50, 84, 45, 66, 43, 48, 45, 30, 50, 30, 180, 48, 175, 66, 173, 84, 175, 102, 180, 120, 190,
     138, 180, 156, 175, 174, 173, 192, 175, 210, 180, 210, 50, 192, 45, 174, 43, 156, 45, 138, 50, 120, 60, 120, 60,
     255, 120, 60, 120, 190, 255, 255},
    {120, 210, 120, 120, 255, 120, 150, 85, 143, 62, 126, 48, 100, 42, 71, 40, 40, 71, 44, 94, 57, 109, 75, 117,
     96, 120, 120, 123, 96, 131, 75, 146, 57, 169, 44, 200, 40, 198, 71, 192, 100, 178, 126, 155, 143, 120, 150, 120,
     150, 255, 255},
    {30, 110, 210, 110, 210, 200, 30, 200, 30, 110, 255, 30, 110, 30, 90, 32, 73, 39, 59, 49, 49, 63, 42, 80,
     40, 160, 40, 177, 42, 191, 49, 201, 59, 208, 73, 210, 90, 210, 110, 255, 100, 110, 100, 150, 140, 150, 140, 110,
     255, 255},
    {120, 20, 180, 80, 180, 160, 120, 220, 60, 160, 60, 80, 120, 20, 255, 120, 70, 140, 90, 140, 150, 120, 170, 100,
     150, 100, 90, 120, 70, 255, 255},
    {120, 20, 150, 90, 220, 120, 150, 150, 120, 220, 90, 150, 20, 120, 90, 90, 120, 20, 255, 255},
};

struct Look { int icon; UiTextId desc; };   // in the order of achievements.json; a "%d" in desc takes the goal
static const Look kLook[] = {
    {ICON_SWORD, UI_ACH_CHAPTER}, {ICON_SWORD, UI_ACH_CHAPTER}, {ICON_SWORD, UI_ACH_CHAPTER}, {ICON_SWORD, UI_ACH_CHAPTER},
    {ICON_SWORD, UI_ACH_CHAPTER}, {ICON_SWORD, UI_ACH_CHAPTER}, {ICON_SWORD, UI_ACH_STORY}, {ICON_FLAME, UI_ACH_HARD},
    {ICON_FLAME, UI_ACH_HARD_ALL}, {ICON_CROWN, UI_ACH_FAIRIES}, {ICON_CROWN, UI_ACH_MONK}, {ICON_CROWN, UI_ACH_KING},
    {ICON_CROWN, UI_ACH_TERRAKO}, {ICON_CROWN, UI_ACH_GANON}, {ICON_CROWN, UI_ACH_HEROES}, {ICON_BOLT, UI_ACH_LEVEL},
    {ICON_BOLT, UI_ACH_LEVEL}, {ICON_BOLT, UI_ACH_LEVEL}, {ICON_TARGET, UI_ACH_CHALLENGES}, {ICON_TARGET, UI_ACH_CHALLENGES},
    {ICON_TARGET, UI_ACH_CHALLENGES}, {ICON_TARGET, UI_ACH_CHALLENGES_ALL}, {ICON_BEAST, UI_ACH_BEAST},
    {ICON_BEAST, UI_ACH_BEASTS_ALL}, {ICON_BOOK, UI_ACH_QUESTS}, {ICON_BOOK, UI_ACH_QUESTS}, {ICON_BOOK, UI_ACH_QUESTS},
    {ICON_LEAF, UI_ACH_KOROK}, {ICON_LEAF, UI_ACH_KOROKS}, {ICON_LEAF, UI_ACH_KOROKS}, {ICON_LEAF, UI_ACH_KOROKS_ALL},
    {ICON_CHEST, UI_ACH_CHESTS}, {ICON_CHEST, UI_ACH_CHESTS}, {ICON_CHEST, UI_ACH_CHESTS_ALL}, {ICON_RUPEE, UI_ACH_RUPEES},
    {ICON_STAR, UI_ACH_GUARDIAN}, {ICON_STAR, UI_ACH_PURAH}, {ICON_STAR, UI_ACH_SOOGA}, {ICON_STAR, UI_ACH_X_STORY},
    {ICON_STAR, UI_ACH_X_CHALLENGES},
};
enum { LOOKS = sizeof kLook / sizeof *kLook };
static_assert(LOOKS == UI_ACH_TITLE_LAST - UI_ACH_TITLE + 1, "a title each");

static const char *title(int i) { return menu_text((UiTextId)(UI_ACH_TITLE + i)); }
static const char *describe(int i, const Achievement &a, char *buf, size_t n) {
    snprintf(buf, n, menu_text(kLook[i].desc), kLook[i].desc == UI_ACH_CHAPTER ? i + 1 : a.goal);
    return buf;
}

// ---- the medal
struct Metal { ImU32 line, inside, glyph; };
static const Metal kTier[4] = {{IM_COL32(232, 148, 90, 255), IM_COL32(74, 38, 18, 255), IM_COL32(255, 220, 194, 255)},
                               {IM_COL32(201, 219, 228, 255), IM_COL32(48, 66, 78, 255), IM_COL32(255, 255, 255, 255)},
                               {IM_COL32(255, 208, 87, 255), IM_COL32(84, 66, 18, 255), IM_COL32(255, 243, 207, 255)},
                               {IM_COL32(111, 242, 255, 255), IM_COL32(10, 78, 96, 255), IM_COL32(242, 254, 255, 255)}};
static const Metal kAsleep = {IM_COL32(59, 107, 123, 255), IM_COL32(6, 24, 34, 255), IM_COL32(95, 147, 163, 255)};
static const Metal kLit = {IM_COL32(79, 227, 255, 255), IM_COL32(4, 32, 44, 255), IM_COL32(223, 251, 255, 255)};   // the popup's
static const Metal kGolden = {IM_COL32(255, 216, 115, 255), IM_COL32(43, 33, 6, 255), IM_COL32(255, 243, 207, 255)};

static void icon(ImDrawList *dl, int which, ImVec2 c, float size, ImU32 colour, float width) {
    const float k = size / 240;
    for (const unsigned char *p = kIcons[which]; *p != 255; p++) {
        for (; *p != 255; p += 2) dl->PathLineTo(ImVec2(c.x + (p[0] - 120) * k, c.y + (p[1] - 120) * k));
        dl->PathStroke(colour, 0, width);
    }
}

static void medal(ImDrawList *dl, ImVec2 c, float size, const Metal &m, int which, bool lit, float scale) {
    const float r = size * 0.5f;
    for (int g = 1; lit && g <= 5; g++) ui_diamond(dl, c, r * (1 + g * 0.05f), 0, ui_fade(m.line, 0.13f), r * 0.02f * (6 - g) + g * scale);
    ui_diamond(dl, c, r, m.inside, m.line, 2 * scale);
    if (lit) ui_diamond(dl, c, r * 0.82f, 0, ui_fade(m.line, 0.55f), fmaxf(1, scale));
    icon(dl, which, c, size * 0.4f, m.glyph, fmaxf(1, size * 0.034f));
}

// ---- text
static float width_of(ImFont *f, float size, const char *t) { return f->CalcTextSizeA(size, FLT_MAX, 0, t).x; }

// One line in at most `room` pixels, smaller when it is longer; returns its width.
static float line_in(ImDrawList *dl, ImFont *f, float size, ImVec2 at, float room, ImU32 colour, const char *t) {
    float w = width_of(f, size, t);
    if (w > room) at.y += size * (1 - room / w) * 0.5f, size *= room / w, w = room;
    dl->AddText(f, size, at, colour, t);
    return w;
}
static void line_right(ImDrawList *dl, ImFont *f, float size, ImVec2 at, ImU32 colour, const char *t) {
    dl->AddText(f, size, ImVec2(at.x - width_of(f, size, t), at.y), colour, t);
}

static bool lang_in(const char *list) { return strstr(list, menu_lang()) != nullptr; }

static const char *number(int n, char *b, size_t size) {   // 100000 as the language writes it
    const char *sep = lang_in("fr ru pl") ? " " : lang_in("de es it nl pt-BR tr id vi") ? "." : ",";
    if (n < 1000) snprintf(b, size, "%d", n);
    else snprintf(b, size, "%d%s%03d", n / 1000, sep, n % 1000);
    return b;
}
static const char *date(int64_t when, char *b, size_t size) {
    struct tm t = {};
    *b = 0;
    if (!when || !plat_localtime(when, &t)) return b;
    const int d = t.tm_mday, m = t.tm_mon + 1, y = t.tm_year + 1900;
    if (lang_in("ja ko zh-Hans zh-Hant")) snprintf(b, size, "%d/%02d/%02d", y, m, d);
    else if (lang_in("en")) snprintf(b, size, "%02d/%02d/%d", m, d, y);
    else snprintf(b, size, lang_in("de ru pl tr") ? "%02d.%02d.%d" : "%02d/%02d/%d", d, m, y);
    return b;
}

static void bar(ImDrawList *dl, ImVec2 a, ImVec2 b, float share, ImU32 from, ImU32 to) {
    dl->AddRectFilled(a, b, IM_COL32(20, 60, 76, 255));
    dl->AddRectFilledMultiColor(a, ImVec2(a.x + (b.x - a.x) * share, b.y), from, to, to, from);
}

// ---- the tab
// The total, a gold bar (or why there will be no more) and the medals of each tier.
static void summary(ImDrawList *dl, ImVec2 p, float w, float h, const Achievement *a, int n, float s) {
    ImFont *font = ImGui::GetFont(), *bold = ui_bold_for("0");
    int got = 0, had[4] = {}, all[4] = {};
    for (int i = 0; i < n; i++) got += a[i].earned, had[a[i].tier] += a[i].earned, all[a[i].tier]++;
    char t[32];
    const float cy = p.y + h * 0.5f;
    snprintf(t, sizeof t, "%d", got);
    float x = p.x + 8 * s;
    dl->AddText(bold, 58 * s, ImVec2(x, cy - 30 * s), UI_INK_BRIGHT, t);
    x += width_of(bold, 58 * s, t) + 10 * s;
    snprintf(t, sizeof t, "/ %d", n);
    dl->AddText(font, 28 * s, ImVec2(x, cy - 4 * s), UI_MUTED, t);
    x += width_of(font, 28 * s, t) + 34 * s;
    float right = p.x + w - 8 * s;
    for (int k = 0; k < 4; k++) {   // from the right: bronze last
        snprintf(t, sizeof t, "/ %d", all[k]);
        right -= width_of(font, 24 * s, t);
        dl->AddText(font, 24 * s, ImVec2(right, cy - 12 * s), UI_MUTED, t);
        snprintf(t, sizeof t, "%d", had[k]);
        right -= width_of(bold, 25 * s, t) + 7 * s;
        dl->AddText(bold, 25 * s, ImVec2(right, cy - 12.5f * s), UI_INK_BRIGHT, t);
        right -= 31 * s;
        medal(dl, ImVec2(right, cy), 46 * s, kTier[k], ICON_STAR, true, s);
        right -= 49 * s;
    }
    right += 14 * s;
    if (achievements_locked()) {
        const char *ask = menu_text(UI_MENU_CHEATS_ASK), *how = strrchr(ask, '\n');   // its last line: how to earn again
        const ImU32 colour = IM_COL32(255, 178, 122, 255);
        line_in(dl, font, 23 * s, ImVec2(x, cy - 28 * s), right - x, colour, menu_text(UI_MENU_CHEATS_LOCKED));
        if (how) line_in(dl, font, 23 * s, ImVec2(x, cy + 3 * s), right - x, colour, how + 1);
    } else if (n) {
        bar(dl, ImVec2(x, cy - 6 * s), ImVec2(right, cy + 6 * s), (float)got / n, IM_COL32(201, 142, 29, 255), IM_COL32(255, 208, 87, 255));
    }
    dl->AddRectFilled(ImVec2(p.x, p.y + h), ImVec2(p.x + w, p.y + h + fmaxf(1, s)), UI_BORDER);
}

static void cell(ImDrawList *dl, ImVec2 p, float w, float h, int i, const Achievement &a, bool fresh, bool foc, float s) {
    ImFont *font = ImGui::GetFont();
    char b[256], num[2][24];
    const float cy = p.y + h * 0.5f, right = p.x + w - 18 * s, col = 190 * s, x = p.x + 98 * s, room = right - col - 16 * s - x;
    if (foc) ui_cursor(dl, p, ImVec2(p.x + w, p.y + h), s);
    medal(dl, ImVec2(p.x + 47 * s, cy), 70 * s, a.earned ? kTier[a.tier] : kAsleep, kLook[i].icon, a.earned, s);
    const char *t = title(i);
    line_in(dl, ui_bold_for(t), 26 * s, ImVec2(x, cy - 30 * s), room, a.earned || foc ? UI_INK_BRIGHT : IM_COL32(169, 200, 209, 255), t);
    line_in(dl, font, 21 * s, ImVec2(x, cy + 3 * s), room, IM_COL32(165, 206, 217, 255), describe(i, a, b, sizeof b));
    if (!a.earned && a.goal > 1) {
        snprintf(b, sizeof b, "%s / %s", number(a.have, num[0], sizeof num[0]), number(a.goal, num[1], sizeof num[1]));
        line_right(dl, font, 21 * s, ImVec2(right, cy - 22 * s), IM_COL32(185, 221, 230, 255), b);
        bar(dl, ImVec2(right - col, cy + 10 * s), ImVec2(right, cy + 17 * s), (float)a.have / a.goal, UI_ORANGE, UI_ORANGE);
        return;
    }
    const char *tier = menu_text((UiTextId)(UI_ACH_BRONZE + a.tier));
    ImFont *bold = ui_bold_for(tier);
    const float tw = width_of(bold, 17 * s, tier) + 24 * s;
    const bool dated = a.earned && *date(a.when, b, sizeof b);
    const ImVec2 q(right - tw, dated ? cy + 3 * s : cy - 13 * s), r(right, q.y + 26 * s);
    if (a.earned) dl->AddRectFilled(q, r, kTier[a.tier].line);
    else dl->AddRect(q, r, kAsleep.line, 0, 0, fmaxf(1, s));
    dl->AddText(bold, 17 * s, ImVec2(q.x + 12 * s, q.y + 4 * s), a.earned ? IM_COL32(4, 18, 27, 255) : UI_MUTED, tier);
    if (dated) line_right(dl, font, 20 * s, ImVec2(right, cy - 25 * s), IM_COL32(185, 221, 230, 255), b);
    if (fresh) {
        const ImVec2 c(right - (dated ? width_of(font, 20 * s, b) : tw) - 16 * s, dated ? cy - 14 * s : cy);
        ui_glow(dl, c, 13 * s, UI_ORANGE);
        ui_diamond(dl, c, 8 * s, UI_ORANGE, 0, 0);
    }
}

void tab_achievements(ImVec2 pos, ImVec2 size, float s) {
    static uint64_t fresh;       // the new ones, as they were when the page was opened: they stay marked while it is
    static int last_frame = -2;
    Achievement a[ACH_MAX];
    const int n = std::min(achievements_list(a, ACH_MAX), (int)LOOKS), frame = ImGui::GetFrameCount();
    if (last_frame != frame - 1) fresh = 0;
    last_frame = frame;
    for (int i = 0; i < n; i++)
        if (a[i].fresh) fresh |= 1ull << i;
    achievements_seen();

    const float top = floorf(100 * s);
    summary(ImGui::GetBackgroundDrawList(), pos, size.x, top, a, n, s);
    opt_area(ImVec2(pos.x, pos.y + top + floorf(6 * s)), ImVec2(size.x, size.y - top - floorf(6 * s)), ImVec2(0, 0), ImVec2(0, 0));

    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(pos.x, pos.y + top + 2 * s), ImVec2(pos.x + size.x, pos.y + size.y),
                                                  IM_COL32(4, 19, 28, 200));   // the card's stars stay behind the text

    int order[LOOKS], got = 0;   // earned: the new ones, then the latest; the others: the closest first
    for (int i = 0; i < n; i++) order[i] = i, got += a[i].earned;
    std::stable_sort(order, order + n, [&](int x, int y) {
        const Achievement &p = a[x], &q = a[y];
        if (p.earned != q.earned) return p.earned > q.earned;
        if (!p.earned) return (int64_t)p.have * q.goal > (int64_t)q.have * p.goal;
        const bool u = fresh >> x & 1, v = fresh >> y & 1;
        return u != v ? u : p.when > q.when;
    });

    opt_begin("##achievements", s);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float gap = floorf(26 * s), h = floorf(92 * s);
    const int cols = size.x > 1200 * s ? 2 : 1;
    const float w = floorf((size.x - gap * (cols - 1)) / cols);
    static ImGuiID was;   // the cell that had the cursor
    for (int part = 0, i = 0; part < 2; part++) {
        const int end = part ? n : got, first = i;
        if (i == end) continue;
        const char *t = menu_text(part ? UI_ACH_LEFT : UI_ACH_EARNED);
        ImFont *bold = ui_bold_for(t);
        const ImVec2 q = ImGui::GetCursorScreenPos();
        const float fs = 21 * s, cy = q.y + 24 * s, x = q.x + 38 * s + width_of(bold, fs, t) + 12 * s;
        ui_glow(dl, ImVec2(q.x + 16 * s, cy), 12 * s, UI_ORANGE);
        ui_diamond(dl, ImVec2(q.x + 16 * s, cy), 6.5f * s, UI_ORANGE, 0, 0);
        dl->AddText(bold, fs, ImVec2(q.x + 34 * s, cy - fs * 0.5f), UI_SECTION, t);
        const ImU32 l = ui_fade(UI_ORANGE, 0.7f), none = ui_fade(UI_ORANGE, 0.07f);
        dl->AddRectFilledMultiColor(ImVec2(x, cy), ImVec2(q.x + size.x - 8 * s, cy + fmaxf(1, s)), l, none, none, l);
        ImGui::Dummy(ImVec2(size.x, floorf(42 * s)));
        for (; i < end; i++) {
            if ((i - first) % cols) ImGui::SameLine(0, gap);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            char id[16];
            snprintf(id, sizeof id, "##ach%d", order[i]);
            ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));
            ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
            ImGui::PopStyleColor();
            const bool foc = opt_take_cursor(id);
            if (foc && was != ImGui::GetItemID()) {
                was = ImGui::GetItemID();
                if (i < cols) ImGui::SetScrollY(0);   // the heading above the first ones shows too
            }
            if (ImGui::IsItemVisible()) cell(dl, p, w, h, order[i], a[order[i]], fresh >> order[i] & 1, foc, s);
        }
    }
    opt_end();
}

// ---- the popup: the medal wakes up in orange, lights up, and the frame unfolds from behind it to the right; it goes the
// same way back. Up to three at once, one above the other; the next ones wait for them.
enum { POPUPS = 3 };
static const float kPopup = 6.4f, kStagger = 0.45f;   // seconds
static struct { int n, which[POPUPS]; uint64_t start; } g_show;
static uint64_t g_wait;

bool achievements_popup_next(uint64_t frame) {
    // ACR_POPUP_TEST=<frame>:<id>[,<id>...]: shows the popup of those at that presented frame, earned or not
    static const char *test = cfg_get("ACR_POPUP_TEST");
    if (test && frame >= strtoull(test, nullptr, 10)) {
        for (const char *p = strchr(test, ':'); p; p = strchr(p + 1, ',')) {
            const int id = atoi(p + 1);
            if (id >= 1 && id <= LOOKS) g_wait |= 1ull << (id - 1);
        }
        test = nullptr;
    }
    g_wait |= achievements_popups();
    const uint64_t now = plat_now_ns();
    if (g_show.n && (now - g_show.start) / 1e9 > kPopup + kStagger * (g_show.n - 1)) g_show.n = 0;
    if (!g_show.n && g_wait) {
        g_show.start = now;
        for (int i = 0; i < LOOKS && g_show.n < POPUPS; i++)
            if (g_wait >> i & 1) g_show.which[g_show.n++] = i, g_wait &= ~(1ull << i);
        if (!g_show.n) g_wait = 0;
    }
    return g_show.n > 0;
}

// t from 0 to 1 between a and b, eased.
static float ramp(float t, float a, float b) {
    t = ImClamp((t - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}
static ImU32 mix(ImU32 a, ImU32 b, float t) {
    return ImGui::ColorConvertFloat4ToU32(ImLerp(ImGui::ColorConvertU32ToFloat4(a), ImGui::ColorConvertU32ToFloat4(b), t));
}

void achievements_popup_draw(float screen_w, float screen_h, float s) {
    if (!g_show.n) return;
    Achievement a[ACH_MAX];
    const int n = achievements_list(a, ACH_MAX);
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    ImFont *font = ImGui::GetFont();
    const char *head = menu_text(UI_ACH_GOT), *points = menu_text(UI_ACH_POINTS);
    char desc[POPUPS][256];
    // as wide as the longest text; popups shown together share one width
    const float left = 88 * s, tail = width_of(font, 17 * s, points) + 50 * s;
    float text = 420 * s;
    for (int k = 0; k < g_show.n; k++) {
        const int i = g_show.which[k];
        if (i >= n) return;
        text = fmaxf(text, width_of(ui_bold_for(title(i)), 29 * s, title(i)));
        text = fmaxf(text, width_of(font, 21 * s, describe(i, a[i], desc[k], sizeof desc[k])));
    }
    text = fminf(text, screen_w - 2 * 27 * s - 58 * s - left - tail);
    const float box = left + text + tail, w = 58 * s + box, x = floorf((screen_w - w) * 0.5f);
    const float age = (float)((plat_now_ns() - g_show.start) / 1e9);
    for (int k = 0; k < g_show.n; k++) {
        const float t = (age - k * kStagger) / kPopup;
        if (t <= 0 || t >= 1) continue;
        const int i = g_show.which[k];
        const Metal &m = a[i].tier == 3 ? kGolden : kLit;
        const float y = floorf(screen_h - 72 * s - 124 * s - k * 142 * s);

        const float open = ramp(t, 0.09f, 0.17f) * (1 - ramp(t, 0.87f, 0.93f));
        if (open > 0) {
            const float o = 30 * s;
            const ImVec2 p(x + 58 * s, y + 8 * s), q(p.x + box, p.y + 108 * s);
            const float cut = 20 * s, cy = (p.y + q.y) * 0.5f;
            const ImVec2 shape[5] = {p, ImVec2(q.x, p.y), ImVec2(q.x, q.y - cut), ImVec2(q.x - cut, q.y), ImVec2(p.x, q.y)};
            dl->PushClipRect(ImVec2(p.x, p.y - o), ImVec2(p.x + (box + o) * open, q.y + o), true);
            for (int g = 4; g > 0; g--) dl->AddPolyline(shape, 5, ui_fade(m.line, 0.09f), ImDrawFlags_Closed, g * 5 * s);
            dl->AddConvexPolyFilled(shape, 5, IM_COL32(4, 20, 29, 242));
            dl->AddPolyline(shape, 5, m.line, ImDrawFlags_Closed, 2 * s);
            const ImVec2 corner[4] = {ImVec2(q.x, p.y + 52 * s), ImVec2(q.x, q.y - cut), ImVec2(q.x - cut, q.y), ImVec2(q.x - 58 * s, q.y)};
            dl->AddPolyline(corner, 4, UI_ORANGE, 0, 5 * s);
            const char *name = title(i);
            const float tx = p.x + left;
            line_in(dl, font, 19 * s, ImVec2(tx, cy - 44 * s), text, m.line, head);
            line_in(dl, ui_bold_for(name), 29 * s, ImVec2(tx, cy - 20 * s), text, UI_INK_BRIGHT, name);
            line_in(dl, font, 21 * s, ImVec2(tx, cy + 17 * s), text, IM_COL32(185, 221, 230, 255), desc[k]);
            static const char *const worth[4] = {"5", "10", "25", "50"};
            ImFont *bold = ui_bold_for("0");
            const float mid = q.x - 30 * s - width_of(font, 17 * s, points) * 0.5f;
            dl->AddText(bold, 30 * s, ImVec2(mid - width_of(bold, 30 * s, worth[a[i].tier]) * 0.5f, cy - 27 * s), m.line, worth[a[i].tier]);
            dl->AddText(font, 17 * s, ImVec2(q.x - 30 * s - width_of(font, 17 * s, points), cy + 7 * s), UI_MUTED, points);
            dl->PopClipRect();
        }

        const float grow = t < 0.05f ? 1.12f * ramp(t, 0, 0.05f) : t < 0.07f ? 1.12f - 0.12f * ramp(t, 0.05f, 0.07f) : 1 - ramp(t, 0.93f, 0.98f);
        if (grow <= 0) continue;
        const float lit = ramp(t, 0.07f, 0.15f), flash = ramp(t, 0.07f, 0.10f) * (1 - ramp(t, 0.10f, 0.15f));
        const ImVec2 c(x + 62 * s, y + 62 * s);
        const Metal now = {mix(mix(UI_ORANGE, m.line, lit), UI_INK_BRIGHT, flash), mix(mix(IM_COL32(27, 13, 3, 255), m.inside, lit), m.line, flash),
                           mix(mix(UI_ORANGE, m.glyph, lit), UI_INK_BRIGHT, flash)};
        medal(dl, c, 124 * s * grow, now, kLook[i].icon, true, s);
        for (int d = 0; d < 30; d++) {   // the dashes that turn round it
            const float from = 6.2831853f * (d / 30.0f + age / 14);
            dl->PathArcTo(c, 71 * s * grow, from, from + 0.12f, 3);
            dl->PathStroke(ui_fade(now.line, 0.65f), 0, 3 * s);
        }
    }
}
