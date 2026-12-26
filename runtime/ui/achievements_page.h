// The achievements' tab of the menu and the popup of one just earned (Dear ImGui, present path only).
#pragma once
#include <stdint.h>

#include "imgui.h"

void tab_achievements(ImVec2 pos, ImVec2 size, float scale);   // where the page goes, in pixels
bool achievements_popup_next(uint64_t frame);                  // every presented frame: whether there is one to draw
void achievements_popup_draw(float screen_w, float screen_h, float scale);
