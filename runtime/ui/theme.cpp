// The Sheikah look of the menu (theme.h), drawn with Dear ImGui's draw lists alone: no picture, no shader.
#include <math.h>
#include <stdint.h>

#include "imgui.h"
#include "imgui_internal.h"   // ShadeVertsLinearColorGradientKeepAlpha, ImTextCharFromUtf8
#include "ui/theme.h"

static const float TAU = 6.2831853f;
ImFont *ui_bold;

ImU32 ui_fade(ImU32 c, float alpha) {
    const float a = (float)(c >> IM_COL32_A_SHIFT) * ImClamp(alpha, 0.0f, 1.0f);
    return (c & ~IM_COL32_A_MASK) | (ImU32)(a + 0.5f) << IM_COL32_A_SHIFT;
}

ImFont *ui_bold_for(const char *text) {
    if (!ui_bold) return ImGui::GetFont();
    for (const char *p = text; *p;) {
        unsigned c;
        p += ImTextCharFromUtf8(&c, p, nullptr);
        if (!ui_bold->FindGlyphNoFallback((ImWchar)c)) return ImGui::GetFont();
    }
    return ui_bold;
}

void ui_text(ImDrawList *dl, ImFont *font, float size, ImVec2 at, ImU32 colour, const char *text, bool glow, float scale) {
    if (glow)
        for (int i = 0; i < 8; i++) {
            const float a = TAU * i / 8, r = (i & 1 ? 3.2f : 1.8f) * scale;
            dl->AddText(font, size, ImVec2(at.x + cosf(a) * r, at.y + sinf(a) * r), ui_fade(UI_ACCENT, 0.10f), text);
        }
    dl->AddText(font, size, at, colour, text);
}

// A rectangle with its top left and bottom right corners cut off, clockwise.
static void cut_box(ImVec2 out[6], ImVec2 a, ImVec2 b, float c) {
    out[0] = ImVec2(a.x + c, a.y), out[1] = ImVec2(b.x, a.y), out[2] = ImVec2(b.x, b.y - c);
    out[3] = ImVec2(b.x - c, b.y), out[4] = ImVec2(a.x, b.y), out[5] = ImVec2(a.x, a.y + c);
}

// A convex shape filled from colour c0 at y0 to c1 at y1, with c0's alpha. Its edge is not smoothed: a line goes over it.
static void fill_down(ImDrawList *dl, const ImVec2 *p, int n, float y0, float y1, ImU32 c0, ImU32 c1) {
    const ImDrawListFlags flags = dl->Flags;
    const int from = dl->VtxBuffer.Size;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    dl->AddConvexPolyFilled(p, n, c0);
    dl->Flags = flags;
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, from, dl->VtxBuffer.Size, ImVec2(0, y0), ImVec2(0, y1), c0, c1);
}

// n dashes round a circle, each frac of its share, turned by rot.
static void dashes(ImDrawList *dl, ImVec2 c, float r, int n, float frac, float rot, ImU32 colour, float width) {
    for (int i = 0; i < n; i++) {
        const float a = rot + TAU * i / n, span = TAU * frac / n;
        dl->PathArcTo(c, r, a, a + span, 2 + (int)(span * 8));
        dl->PathStroke(colour, 0, width);
    }
}

// The glyphs of the rune column: strokes on an 18 x 18 grid, x and y in turn, 0 0 between strokes, -1 at the end.
static const signed char kRunes[8][24] = {
    {2, 2, 16, 2, 16, 10, 8, 10, 8, 16, -1},
    {9, 2, 9, 16, 0, 0, 2, 9, 16, 9, 0, 0, 2, 2, 2, 7, -1},
    {2, 16, 2, 2, 16, 2, 16, 16, 0, 0, 9, 8, 9, 10, -1},
    {2, 2, 16, 2, 2, 16, 16, 16, -1},
    {2, 9, 11, 9, 11, 2, 0, 0, 16, 5, 16, 16, 6, 16, -1},
    {9, 2, 16, 9, 9, 16, 2, 9, 9, 2, -1},
    {2, 2, 2, 16, 16, 16, 0, 0, 8, 2, 8, 10, 16, 10, -1},
    {2, 5, 16, 5, 0, 0, 2, 13, 10, 13, 0, 0, 16, 9, 16, 16, -1},
};

static void rune_column(ImDrawList *dl, ImVec2 at, float height, float scale) {
    const double now = ImGui::GetTime();
    for (int i = 0; (i + 1) * 32 * scale <= height; i++) {
        const float t = (float)fmod(now + 9 * 100 - i * 0.16, 9.0) / 9;   // one after the other lights up, every 9 s
        const float lit = t < 0.06f ? t / 0.06f : t < 0.16f ? 1 - (t - 0.06f) / 0.10f : 0;
        const ImU32 colour = ui_fade(UI_ACCENT, 0.28f + 0.72f * lit);
        const signed char *g = kRunes[(i * 5 + (i >> 2)) % 8];
        for (; *g >= 0; g += 2) {
            if (*g) dl->PathLineTo(ImVec2(at.x + g[0] * scale, at.y + (i * 32 + g[1]) * scale));
            else dl->PathStroke(colour, 0, 1.8f * scale);
        }
        dl->PathStroke(colour, 0, 1.8f * scale);
    }
}

// The lower part of the big card: a ring of the slate behind a map of stars. Places are those of a 768 x 905 card, from
// its bottom right corner.
static void star_map(ImDrawList *dl, ImVec2 b, float scale) {
    enum { STARS = 26 };
    static float star[STARS][3];
    static int near[STARS][2];
    if (!star[0][0]) {
        uint64_t seed = 7;
        auto rnd = [&] { return (float)(seed = seed * 16807 % 2147483647) / 2147483647.0f; };
        for (auto &s : star) s[0] = 60 + rnd() * 650, s[1] = 470 + rnd() * 400, s[2] = 1.5f + rnd() * 3;
        for (int i = 0; i < STARS; i++) {   // each to its two nearest
            float best[2] = {1e9f, 1e9f};
            for (int j = 0; j < STARS; j++) {
                const float d = hypotf(star[i][0] - star[j][0], star[i][1] - star[j][1]);
                if (i == j || d >= best[1]) continue;
                const bool first = d < best[0];
                if (first) best[1] = best[0], near[i][1] = near[i][0];
                best[!first] = d, near[i][!first] = j;
            }
        }
    }
    auto at = [&](float x, float y) { return ImVec2(b.x - (768 - x) * scale, b.y - (905 - y) * scale); };
    const float k = 2.1f * scale, turn = (float)fmod(ImGui::GetTime(), 180.0) / 180 * TAU;
    const ImVec2 c = at(600, 700);
    const ImU32 ring = ui_fade(UI_ACCENT, 0.17f);
    dl->AddCircle(c, 100 * k, ring, 0, 1.5f * k);
    dashes(dl, c, 92 * k, 41, 0.214f, turn, ring, 7 * k);
    dl->AddCircle(c, 70 * k, ring, 0, 1.2f * k);
    dashes(dl, c, 58 * k, 5, 0.63f, -turn, ring, 5 * k);
    dl->AddCircle(c, 30 * k, ring, 0, 2 * k);
    for (int i = 0; i < 4; i++) {
        const float x = i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f, y = i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f;
        dl->AddLine(ImVec2(c.x + x * 88 * k, c.y + y * 88 * k), ImVec2(c.x + x * 118 * k, c.y + y * 118 * k), ring, 1.5f * k);
    }
    dl->AddTriangle(ImVec2(c.x, c.y - 30 * k), ImVec2(c.x + 26 * k, c.y + 15 * k), ImVec2(c.x - 26 * k, c.y + 15 * k), ring,
                    1.5f * k);
    for (int i = 0; i < STARS; i++) {
        const ImVec2 p = at(star[i][0], star[i][1]);
        for (int j : near[i]) dl->AddLine(p, at(star[j][0], star[j][1]), ui_fade(UI_ACCENT, 0.20f), scale);
        dl->AddCircleFilled(p, star[i][2] * scale, ui_fade(UI_CORE, 0.38f));
    }
}

void ui_card(ImDrawList *dl, ImVec2 a, ImVec2 b, float cut, bool runes, float scale) {
    const float c = cut * scale, mid = a.y + (b.y - a.y) * 0.35f;
    ImVec2 p[6];
    for (int i = 4; i > 0; i--) {   // its light on the game
        const float o = i * 3 * scale;
        cut_box(p, ImVec2(a.x - o, a.y - o), ImVec2(b.x + o, b.y + o), c + o * 0.6f);
        dl->AddPolyline(p, 6, ui_fade(UI_ACCENT, 0.055f), ImDrawFlags_Closed, 3.5f * scale);
    }
    const ImVec2 upper[5] = {ImVec2(a.x + c, a.y), ImVec2(b.x, a.y), ImVec2(b.x, mid), ImVec2(a.x, mid), ImVec2(a.x, a.y + c)};
    const ImVec2 lower[5] = {ImVec2(a.x, mid), ImVec2(b.x, mid), ImVec2(b.x, b.y - c), ImVec2(b.x - c, b.y), ImVec2(a.x, b.y)};
    fill_down(dl, upper, 5, a.y, mid, IM_COL32(11, 51, 69, 239), IM_COL32(5, 23, 34, 239));
    fill_down(dl, lower, 5, mid, b.y, IM_COL32(5, 23, 34, 239), IM_COL32(3, 13, 21, 239));
    if (runes) {
        dl->PushClipRect(a, b, true);
        star_map(dl, b, scale);
        dl->PopClipRect();
        rune_column(dl, ImVec2(a.x + 15 * scale, a.y + 44 * scale), b.y - a.y - 64 * scale, scale);
    }
    const float in = 8 * scale;
    cut_box(p, ImVec2(a.x + in, a.y + in), ImVec2(b.x - in, b.y - in), c - 2 * scale);
    dl->AddPolyline(p, 6, ui_fade(UI_ACCENT, 0.22f), ImDrawFlags_Closed, fmaxf(1.0f, scale));
    cut_box(p, a, b, c);
    dl->AddPolyline(p, 6, UI_ACCENT, ImDrawFlags_Closed, fmaxf(1.0f, 2 * scale));
    const float arm = 46 * scale;   // the orange brackets on the cut corners
    const ImVec2 tl[4] = {ImVec2(a.x, a.y + c + arm), ImVec2(a.x, a.y + c), ImVec2(a.x + c, a.y), ImVec2(a.x + c + arm, a.y)};
    const ImVec2 br[4] = {ImVec2(b.x, b.y - c - arm), ImVec2(b.x, b.y - c), ImVec2(b.x - c, b.y), ImVec2(b.x - c - arm, b.y)};
    dl->AddPolyline(tl, 4, UI_ORANGE, 0, 5 * scale);
    dl->AddPolyline(br, 4, UI_ORANGE, 0, 5 * scale);
}

void ui_well(ImDrawList *dl, ImVec2 a, ImVec2 b, bool lit, float scale) {
    const float line = fmaxf(1.0f, 2 * scale);
    ImVec2 p[6];
    cut_box(p, a, b, 12 * scale);
    dl->AddConvexPolyFilled(p, 6, lit ? UI_ACCENT : UI_BORDER);
    a = ImVec2(a.x + line, a.y + line), b = ImVec2(b.x - line, b.y - line);
    cut_box(p, a, b, 11 * scale);
    fill_down(dl, p, 6, a.y, b.y, IM_COL32(3, 16, 26, 255), IM_COL32(7, 37, 52, 255));
}

void ui_cursor(ImDrawList *dl, ImVec2 a, ImVec2 b, float scale) {
    const float mid = a.x + (b.x - a.x) * 0.6f, bar = 5 * scale;
    const ImU32 c0 = ui_fade(UI_ACCENT, 0.45f), c1 = ui_fade(UI_ACCENT, 0.13f), c2 = ui_fade(UI_ACCENT, 0.04f);
    dl->AddRectFilledMultiColor(a, ImVec2(mid, b.y), c0, c1, c1, c0);
    dl->AddRectFilledMultiColor(ImVec2(mid, a.y), b, c1, c2, c2, c1);
    // a light that sweeps over it
    const float t = (float)fmod(ImGui::GetTime(), 3.4) / 3.4f / 0.55f;
    if (t < 1) {
        const float e = t * t * (3 - 2 * t), half = (b.x - a.x) * 0.12f, x = a.x - half + (b.x - a.x + 2 * half) * e;
        const ImU32 on = ui_fade(UI_CORE, 0.22f), none = ui_fade(UI_CORE, 0);
        dl->PushClipRect(a, b, true);
        dl->AddRectFilledMultiColor(ImVec2(x - half, a.y), ImVec2(x, b.y), none, on, on, none);
        dl->AddRectFilledMultiColor(ImVec2(x, a.y), ImVec2(x + half, b.y), on, none, none, on);
        dl->PopClipRect();
    }
    dl->AddRect(a, b, ui_fade(UI_ACCENT, 0.55f), 0, 0, fmaxf(1.0f, scale));
    const ImU32 near = ui_fade(UI_ACCENT, 0.55f), far = ui_fade(UI_ACCENT, 0);
    dl->AddRectFilledMultiColor(ImVec2(a.x + bar, a.y), ImVec2(a.x + bar * 3.4f, b.y), near, far, far, near);
    dl->AddRectFilled(a, ImVec2(a.x + bar, b.y), UI_CORE);
}

void ui_diamond(ImDrawList *dl, ImVec2 c, float r, ImU32 fill, ImU32 line, float width) {
    const ImVec2 p[4] = {ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y)};
    dl->AddConvexPolyFilled(p, 4, fill);
    if (width > 0) dl->AddPolyline(p, 4, line, ImDrawFlags_Closed, width);
}

void ui_glow(ImDrawList *dl, ImVec2 c, float r, ImU32 colour) {
    for (int i = 1; i <= 5; i++) dl->AddCircleFilled(c, r * i / 5, ui_fade(colour, 0.09f), 24);
}

void ui_chevron(ImDrawList *dl, ImVec2 tip, float dx, float dy, float r, ImU32 colour, float width) {
    const ImVec2 p[3] = {ImVec2(tip.x - (dx + dy) * r, tip.y - (dy + dx) * r), tip,
                         ImVec2(tip.x - (dx - dy) * r, tip.y - (dy - dx) * r)};
    dl->AddPolyline(p, 3, colour, 0, width);
}

void ui_eye(ImDrawList *dl, ImVec2 c, float scale) {
    const double now = ImGui::GetTime();
    const float w = 1.7f * scale;
    ui_glow(dl, c, 36 * scale, UI_ACCENT);
    dashes(dl, c, 27 * scale, 6, 0.707f, (float)fmod(now / 40, 1.0) * TAU, UI_ACCENT, w);
    dashes(dl, c, 22.5f * scale, 20, 0.286f, -(float)fmod(now / 70, 1.0) * TAU, UI_ACCENT, 3 * scale);
    auto at = [&](float x, float y) { return ImVec2(c.x + (x - 29) * scale, c.y + (y - 29) * scale); };
    dl->PathLineTo(at(12, 29));
    dl->PathBezierCubicCurveTo(at(21, 17), at(37, 17), at(46, 29));
    dl->PathBezierCubicCurveTo(at(37, 41), at(21, 41), at(12, 29));
    dl->PathStroke(UI_CORE, 0, w);
    dl->AddCircleFilled(c, 5 * scale, UI_CORE);
    dl->AddLine(at(29, 38), at(29, 47), UI_ORANGE, 3 * scale);
}

void ui_banner(ImDrawList *dl, float w, float h, float scale) {
    const ImU32 top = IM_COL32(7, 29, 41, 250), low = IM_COL32(3, 12, 19, 250);
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(w, h), top, top, low, low);
    const ImU32 near = ui_fade(UI_ACCENT, 0.32f), far = ui_fade(UI_ACCENT, 0);
    dl->AddRectFilledMultiColor(ImVec2(0, h), ImVec2(w, h + 16 * scale), near, near, far, far);
    const float line = fmaxf(1.0f, 1.5f * scale);
    dl->AddRectFilled(ImVec2(0, h - line), ImVec2(w, h), UI_ACCENT);
    // the light that runs along it
    const float half = 210 * scale, x = (float)fmod(ImGui::GetTime(), 7.0) / 7 * (w + half * 2) - half;
    const ImU32 on = UI_INK_BRIGHT, none = ui_fade(UI_INK_BRIGHT, 0);
    dl->AddRectFilledMultiColor(ImVec2(x - half, h - line * 2), ImVec2(x, h + line), none, on, on, none);
    dl->AddRectFilledMultiColor(ImVec2(x, h - line * 2), ImVec2(x + half, h + line), on, none, none, on);
}
