// The achievements (achievements.c) for the menu's tab and the popup (ui/achievements_page.cpp).
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { ACH_MAX = 64 };
typedef struct {
    int tier;           // 0 bronze, 1 silver, 2 gold, 3 diamond
    int have, goal;     // what the save has of it
    int64_t when;       // Unix time it was earned, 0 unknown
    int earned, fresh;  // fresh: earned in this run and not seen on the page yet
} Achievement;

int achievements_list(Achievement *out, int max);   // in the order of achievements.json
void achievements_seen(void);
uint64_t achievements_popups(void);                 // a bit each: those to show now, given once; 0 under a launcher that shows its own
void achievements_cheat(void);                      // a cheat was switched on: the save earns no more
int achievements_cheat_asks(void);                  // 1 when switching one on would stop them: ask first
int achievements_locked(void);                      // 1 when the save being played was cheated on

#ifdef __cplusplus
}
#endif
