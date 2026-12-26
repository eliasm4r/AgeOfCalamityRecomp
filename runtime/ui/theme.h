// The menu's look: a Sheikah slate. Cyan is lit (the cursor, what is on), orange is asleep (sections, what is off), as on
// the shrines. The colours, and the shapes the pages draw with them (theme.cpp).
#pragma once
#include "imgui.h"

#define UI_INK          IM_COL32(230, 251, 255, 255)   // text
#define UI_INK_BRIGHT   IM_COL32(255, 255, 255, 255)   // text that stands out
#define UI_MUTED        IM_COL32(143, 192, 205, 255)   // text that stays back
#define UI_GREY         IM_COL32(124, 152, 162, 255)   // a row that cannot change
#define UI_ACCENT       IM_COL32( 79, 227, 255, 255)   // lit
#define UI_CORE         IM_COL32(223, 251, 255, 255)   // the heart of a light
#define UI_ORANGE       IM_COL32(255, 146,  52, 255)   // asleep
#define UI_SECTION      IM_COL32(255, 171,  82, 255)
#define UI_DANGER       IM_COL32(255, 122,  96, 255)
#define UI_RAISED       IM_COL32( 10,  52,  70, 255)
#define UI_SURFACE      IM_COL32(  4,  18,  27, 248)   // a popup
#define UI_SUNKEN       IM_COL32(  4,  20,  29, 255)   // a control's well
#define UI_BORDER       IM_COL32( 42, 111, 134, 255)
#define UI_SAND         IM_COL32(169, 230, 243, 255)   // tab titles, arrows

ImU32 ui_fade(ImU32 colour, float alpha);   // its alpha times this
extern ImFont *ui_bold;                     // the bold cut (menu.cpp fonts_up); Latin and Cyrillic only
ImFont *ui_bold_for(const char *text);      // ui_bold, or the current font when it lacks a character of text

// scale: pixels per pixel of the 1080 line layout, as everywhere in ui/.
void ui_text(ImDrawList *dl, ImFont *font, float size, ImVec2 at, ImU32 colour, const char *text, bool glow, float scale);
void ui_card(ImDrawList *dl, ImVec2 a, ImVec2 b, float cut, bool runes, float scale);   // a panel over the live game
void ui_well(ImDrawList *dl, ImVec2 a, ImVec2 b, bool lit, float scale);                // the box a control sits in
void ui_cursor(ImDrawList *dl, ImVec2 a, ImVec2 b, float scale);                        // the row under the cursor
void ui_diamond(ImDrawList *dl, ImVec2 c, float r, ImU32 fill, ImU32 line, float width);
void ui_glow(ImDrawList *dl, ImVec2 c, float r, ImU32 colour);                          // light around a point
void ui_chevron(ImDrawList *dl, ImVec2 tip, float dx, float dy, float r, ImU32 colour, float width);   // pointing dx, dy
void ui_eye(ImDrawList *dl, ImVec2 c, float scale);                                     // the emblem of the banner
void ui_banner(ImDrawList *dl, float w, float h, float scale);
