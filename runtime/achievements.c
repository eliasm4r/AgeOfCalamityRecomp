// Achievements (#66): the list of the menu's tab and the popup (ui/achievements_page.cpp), and RecompLauncher's. The
// launcher starts the game with RL_SESSION, the name of a pipe (Windows) or
// socket (Linux); one JSON object per line goes each way (github.com/elripalda/RecompAchievements, docs/SPEC.md). The
// game only names what the player reached: achievements.json, hosted by the launcher, gives each name its title and
// points, and the launcher does the rest, its own popup included: ours stays away then (quiet).
//
// Everything is read from the save file (svdt, 1 MiB, not encrypted), which the game writes after every mission: the
// save it loads gives what the player already had, each later one what is new. No address of the running game, so
// nothing to follow between updates. Layout: aoc-archipelago's notes (MIT, github.com/DrPuffball/aoc-archipelago),
// checked on saves of 1.3.0.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "achievements.h"
#include "cheats.h"
#include "host.h"
#include "platform/platform.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#define GAME_ID "ageofcalamityrecomp"
#define LOOK_MS 500u
#define RETRY_LOOKS 4   // 2 s
#define PRESENCE_LOOKS 10

enum {
    SAVE_SIZE = 0x100000, SAVE_FORMAT = 0x89,
    RECORDS = 0x2cf34, RECORD_SIZE = 0x84,   // per mission: +4 the best time (u32) on each difficulty, 0 = not cleared
    HEROES = 0x2bcad, HERO_SIZE = 30,        // +0 level - 1, +0x1c 1 = playable; 0-17 the game's own, 18-20 the DLC's
    QUESTS = 0xb34, NQUESTS = 1000,          // a byte each, 3 = done; 101 more follow that are no quests, some 3 too
    KOROKS = 0x8dd, NKOROKS = 21 * 20,       // a byte each, 1 = found: 20 per story mission, then the challenges'
    CHESTS = 0x2cb4b, NCHESTS = 20 * 10,     // a byte each, 1 = opened: 10 per story mission (the DLC's come after)
    RUPEES = 0x2c3a4,
};
enum { VERY_HARD = 3, NDIFFICULTIES = 6 };

static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// How many of the missions first to last are cleared, on that difficulty or a harder one.
static int cleared(const uint8_t *s, int first, int last, int difficulty) {
    int n = 0;
    for (int r = first; r <= last; r++)
        for (int d = difficulty; d < NDIFFICULTIES; d++)
            if (u32(s + RECORDS + r * RECORD_SIZE + 4 + 4 * d)) {
                n++;
                break;
            }
    return n;
}
static int count(const uint8_t *p, int n, uint8_t value) {
    int k = 0;
    for (int i = 0; i < n; i++) k += p[i] == value;
    return k;
}
static int hero(const uint8_t *s, int slot) { return s[HEROES + slot * HERO_SIZE + 0x1c] == 1; }

typedef struct { const char *name; int tier, have, goal; } Row;

// What the save has of each achievement; returns how many there are. The names are the "event" of achievements.json, the
// tiers its points (5, 10, 25, 50). A name never changes: it is what achievements.txt and the launcher know.
static int read_rows(const uint8_t *s, Row *out) {
    int heroes = 0, level = 0;
    for (int i = 0; i < 21; i++)
        if (hero(s, i)) {
            heroes += i < 18;
            if (s[HEROES + i * HERO_SIZE] + 1 > level) level = s[HEROES + i * HERO_SIZE] + 1;
        }
    int challenges = cleared(s, 100, 266, 0), beasts = cleared(s, 233, 247, 0), ex = cleared(s, 320, 374, 0);
    int quests = count(s + QUESTS, NQUESTS, 3), koroks = count(s + KOROKS, NKOROKS, 1);
    int chests = count(s + CHESTS, NCHESTS, 1);
    const Row t[] = {
        {"story_chapter_1", 0, cleared(s, 1, 2, 0) == 2, 1},
        {"story_chapter_2", 1, cleared(s, 3, 9, 0) == 7, 1},
        {"story_chapter_3", 1, cleared(s, 10, 12, 0) == 3, 1},
        {"story_chapter_4", 1, cleared(s, 13, 16, 0) == 4, 1},
        {"story_chapter_5", 2, cleared(s, 17, 21, 0) == 5, 1},
        {"story_chapter_6", 2, cleared(s, 22, 25, 0) == 4, 1},
        {"story_complete", 3, cleared(s, 28, 28, 0) == 1, 1},
        {"story_very_hard_1", 1, cleared(s, 1, 28, VERY_HARD), 1},
        {"story_very_hard_all", 3, cleared(s, 1, 28, VERY_HARD), 28},
        {"hero_great_fairies", 1, hero(s, 13), 1},
        {"hero_monk", 1, hero(s, 15), 1},
        {"hero_king", 1, hero(s, 2), 1},
        {"hero_terrako", 2, hero(s, 16), 1},
        {"hero_ganon", 2, hero(s, 17), 1},
        {"heroes_all", 3, heroes, 18},
        {"level_30", 0, level, 30},
        {"level_60", 1, level, 60},
        {"level_100", 2, level, 100},
        {"challenges_10", 0, challenges, 10},
        {"challenges_50", 1, challenges, 50},
        {"challenges_100", 2, challenges, 100},
        {"challenges_all", 3, challenges, 161},   // 6 of the 167 records are never opened (193, 194, 235, 239, 243, 248)
        {"beasts_1", 0, beasts, 1},
        {"beasts_all", 2, beasts, 12},
        {"quests_25", 0, quests, 25},
        {"quests_100", 1, quests, 100},
        {"quests_200", 2, quests, 200},
        {"koroks_1", 0, koroks, 1},
        {"koroks_30", 1, koroks, 30},
        {"koroks_75", 2, koroks, 75},
        {"koroks_all", 3, koroks, 134},
        {"chests_10", 0, chests, 10},
        {"chests_75", 1, chests, 75},
        {"chests_all", 2, chests, 153},
        {"rupees_100000", 1, (int)u32(s + RUPEES), 100000},
        {"dlc_guardian", 1, hero(s, 18), 1},
        {"dlc_purah_robbie", 1, hero(s, 19), 1},
        {"dlc_sooga", 1, hero(s, 20), 1},
        {"dlc_story", 2, cleared(s, 300, 307, 0), 8},
        {"dlc_challenges_10", 1, ex, 10},
    };
    _Static_assert(sizeof t / sizeof *t <= ACH_MAX, "a bit each");
    memcpy(out, t, sizeof t);
    return (int)(sizeof t / sizeof *t);
}

static PlatMutex g_lock = PLAT_MUTEX_INIT;
static Row g_rows[ACH_MAX];       // of the save read last
static int64_t g_when[ACH_MAX];   // when it was earned (Unix time), 0 before the list existed
static int g_n, g_loaded;
static uint64_t g_have;                    // earned: once is for good, whatever the save becomes (rupees are spent)
static uint64_t g_earlier, g_live;         // for the launcher: earned before this run, and in it
static uint64_t g_new, g_popups;           // not seen on the page yet, not shown by the popup yet
static int g_quiet;                        // RecompLauncher shows its own popup

// A cheat stops the achievements of the save it was used on, for good; those earned stay. Every save written from then
// on is marked with its hash, so the saves of before stay clean: going back to one (F1 > Game > Saves) earns again.
// <profile>/achievements.txt: "<name> <time>" for each one earned, "cheated <SHA-256 of the svdt>" for each mark.
static int g_locked, g_missions, g_owner;
static char g_svdt[65];   // the last save's hash: a commit that leaves the svdt as it was is not marked
static char *g_marks;     // the marks' lines; shortcut: 73 bytes a save and never shortened, prune them if they reach megabytes
static size_t g_marks_n;

static int cheating(void) {
    for (int i = 0; i < cheats_count(); i++) {
        CheatKind k = cheats_info(i)->kind;   // a master cheat is always on and does nothing by itself
        if (cheats_on(i) && (k == CHEAT_CODE || k == CHEAT_KEY || k == CHEAT_DATA)) return 1;
    }
    return 0;
}

// The author plays with both: a key file only they have. RecompLauncher still hears about the cheats (launcher_thread).
static int owner(void) {
    static const char want[] = "8fefac8e46732c6a1acee7d703357ead6710ea7d34b20126f5502b9ad08e4af6";
    const char *home = getenv("USERPROFILE");
    char path[1200], hex[65];
    if (!home) home = getenv("HOME");
    if (!home) return 0;
    snprintf(path, sizeof path, "%s/.acr-owner", home);
    uint64_t n = 0;
    uint8_t *key = plat_file_read(path, &n), h[32];
    if (!key) return 0;
    while (n && key[n - 1] <= ' ') n--;
    rt_sha256(key, (size_t)n, h);
    free(key);
    for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", h[i]);
    return !strcmp(hex, want);
}

static void lock_now(void) {
    if (g_owner || g_locked) return;
    g_locked = 1;
    rt_log("achievements: a cheat is on, this save earns no more of them");
}

void achievements_cheat(void) {
    plat_mutex_lock(&g_lock);
    if (g_loaded) lock_now();
    plat_mutex_unlock(&g_lock);
}
int achievements_locked(void) { return g_locked; }
int achievements_cheat_asks(void) { return !g_locked && !g_owner; }

static int marked(const char *hex) { return g_marks && strstr(g_marks, hex) != NULL; }
static int mark(const char *hex) {
    char *p = marked(hex) ? NULL : realloc(g_marks, g_marks_n + 80);
    if (!p) return 0;
    g_marks = p;
    g_marks_n += (size_t)snprintf(p + g_marks_n, 80, "cheated %s\n", hex);
    return 1;
}

static void file_read(const char *path) {
    uint64_t n = 0;
    char *b = (char *)plat_file_read(path, &n), line[128], name[64], hex[65];
    for (uint64_t at = 0; b && at < n;) {
        uint64_t end = at;
        while (end < n && b[end] != '\n') end++;
        snprintf(line, sizeof line, "%.*s", (int)(end - at < 127 ? end - at : 127), b + at);
        at = end + 1;
        long long when;
        if (sscanf(line, "cheated %64s", hex) == 1) mark(hex);
        else if (sscanf(line, "%63s %lld", name, &when) == 2)
            for (int i = 0; i < g_n; i++)
                if (!strcmp(g_rows[i].name, name)) g_have |= 1ull << i, g_when[i] = when;
    }
    free(b);
}
static void file_write(const char *path) {
    char *b = malloc((size_t)g_n * 96 + g_marks_n + 1);
    if (!b) return;
    size_t n = 0;
    for (int i = 0; i < g_n; i++)
        if (g_have >> i & 1) n += (size_t)snprintf(b + n, 96, "%s %lld\n", g_rows[i].name, (long long)g_when[i]);
    if (g_marks_n) memcpy(b + n, g_marks, g_marks_n), n += g_marks_n;
    if (!plat_file_write_atomic(path, b, n)) rt_log("achievements: cannot write %s", path);
    free(b);
}

void achievements_save(const char *dir, const char *profile, int loading) {
    if (loading && g_loaded) return;   // later mounts are the game writing its own save
    char path[1200], file[1200], hex[65] = "";
    snprintf(path, sizeof path, "%s/svdt", dir);
    snprintf(file, sizeof file, "%s/achievements.txt", profile);
    uint64_t size = 0, now = 0;
    uint8_t *s = plat_file_read(path, &size);
    if (s && (size != SAVE_SIZE || *s != SAVE_FORMAT)) {
        rt_log("achievements: a save of another format (%llu bytes, %#x): left out", (unsigned long long)size, size ? *s : 0);
        free(s);
        return;
    }
    Row rows[ACH_MAX];
    int missions = 0;
    if (s) {
        uint8_t h[32];
        int n = read_rows(s, rows);
        for (int i = 0; i < n; i++)
            if (rows[i].have >= rows[i].goal) now |= 1ull << i;
        missions = cleared(s, 1, 399, 0);
        rt_sha256(s, SAVE_SIZE, h);
        for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", h[i]);
    }
    plat_mutex_lock(&g_lock);
    if (s) memcpy(g_rows, rows, sizeof *rows * (size_t)g_n);
    free(s);
    if (loading) {
        file_read(file);
        g_locked = *hex && !g_owner && marked(hex);
    } else {
        if (missions < g_missions) g_locked = 0;   // a new game
        if (cheating()) lock_now();
    }
    g_missions = missions;
    uint64_t fresh = g_locked ? 0 : now & ~g_have;
    int64_t today = loading ? 0 : (int64_t)(plat_unix_time_ns() / 1000000000u);
    for (int i = 0; i < g_n; i++)
        if (fresh >> i & 1) g_when[i] = today;
    g_have |= fresh;
    if (loading) {
        g_loaded = 1, g_earlier = g_have;
        if (cheating()) lock_now();   // what it had before counts
    } else {
        g_live |= fresh, g_new |= fresh, g_popups |= fresh;
    }
    int write = g_locked && !loading && *hex && strcmp(hex, g_svdt) && mark(hex);
    memcpy(g_svdt, hex, sizeof g_svdt);
    if (write || fresh) file_write(file);
    int locked = g_locked, had = 0;
    for (int i = 0; i < g_n; i++) had += (int)(g_have >> i & 1);
    plat_mutex_unlock(&g_lock);
    for (int i = 0; i < g_n && !loading; i++)
        if (fresh >> i & 1) rt_log("achievements: %s", g_rows[i].name);
    if (loading) rt_log("achievements: %d earned%s", had, locked ? ", and this save earns no more: cheats were used" : "");
}

int achievements_list(Achievement *out, int max) {
    plat_mutex_lock(&g_lock);
    int n = g_n < max ? g_n : max;
    for (int i = 0; i < n; i++) {
        const Row *r = &g_rows[i];
        out[i] = (Achievement){r->tier, r->have < r->goal ? r->have : r->goal, r->goal, g_when[i], (int)(g_have >> i & 1),
                               (int)(g_new >> i & 1)};
    }
    plat_mutex_unlock(&g_lock);
    return n;
}
void achievements_seen(void) {
    plat_mutex_lock(&g_lock);
    g_new = 0;
    plat_mutex_unlock(&g_lock);
}
uint64_t achievements_popups(void) {
    if (!__atomic_load_n(&g_popups, __ATOMIC_RELAXED)) return 0;   // asked every frame
    plat_mutex_lock(&g_lock);
    uint64_t bits = g_quiet ? 0 : g_popups;
    g_popups = 0;
    plat_mutex_unlock(&g_lock);
    return bits;
}

// What the launcher sent: lists and toasts are its own business, "quiet" says it shows them. A piece read can end inside
// that word, so its last characters stay for the next one.
#define QUIET "\"t\":\"quiet\""
enum { PIECE = 4096, KEPT = sizeof QUIET - 2 };
static char g_in[KEPT + PIECE + 1];
static size_t g_in_n;

static void heard(size_t n) {   // n more bytes at g_in + g_in_n
    g_in_n += n;
    g_in[g_in_n] = 0;
    if (strstr(g_in, QUIET)) g_quiet = 1;
    if (g_in_n <= KEPT) return;
    memmove(g_in, g_in + g_in_n - KEPT, KEPT);
    g_in_n = KEPT;
}

#ifdef _WIN32
typedef HANDLE Conn;
#define NO_CONN INVALID_HANDLE_VALUE

static Conn conn_open(const char *name) {
    return CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
}
static int conn_write(Conn c, const char *p, size_t n) {
    DWORD w = 0;
    return WriteFile(c, p, (DWORD)n, &w, NULL) && w == n;
}
// Reads what the launcher sent; 0 when it is gone.
static int conn_drain(Conn c) {
    DWORD n = 0, r = 0;
    for (;;) {
        if (!PeekNamedPipe(c, NULL, 0, NULL, &n, NULL)) return 0;
        if (!n) return 1;
        if (!ReadFile(c, g_in + g_in_n, n < PIECE ? n : PIECE, &r, NULL) || !r) return 0;
        heard(r);
    }
}
static void conn_close(Conn c) { CloseHandle(c); }
#else
typedef int Conn;
#define NO_CONN (-1)

static Conn conn_open(const char *name) {
    struct sockaddr_un a = {0};
    a.sun_family = AF_UNIX;
    if (strlen(name) >= sizeof a.sun_path) return NO_CONN;
    strcpy(a.sun_path, name);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return NO_CONN;
    if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) return fd;
    close(fd);
    return NO_CONN;
}
static int conn_write(Conn c, const char *p, size_t n) {
    while (n) {
        ssize_t w = send(c, p, n, MSG_NOSIGNAL);
        if (w <= 0) return 0;
        p += w, n -= (size_t)w;
    }
    return 1;
}
static int conn_drain(Conn c) {
    ssize_t r;
    while ((r = recv(c, g_in + g_in_n, PIECE, MSG_DONTWAIT)) > 0) heard((size_t)r);
    return r < 0;   // 0: closed; -1: nothing waiting, or an error the next write meets too
}
static void conn_close(Conn c) { close(c); }
#endif

static int send_line(Conn c, const char *json) { return conn_write(c, json, strlen(json)) && conn_write(c, "\n", 1); }

static int send_events(Conn c, uint64_t bits, const char *more) {
    char json[128];
    for (int i = 0; i < g_n; i++) {
        if (!(bits >> i & 1)) continue;
        snprintf(json, sizeof json, "{\"t\":\"event\",\"name\":\"%s\"%s}", g_rows[i].name, more);
        if (!send_line(c, json)) return 0;
    }
    return 1;
}

// A new connection gets the session's events again: the launcher keeps each one once.
static void launcher_thread(void *arg) {
    const char *session = arg;
    plat_thread_priority(PLAT_PRIO_LOWEST);
    Conn c = NO_CONN;
    int logged = 0, looks = 0, casual = 0, sent_loaded = 0, sent_casual = 0;
    uint64_t sent_earlier = 0, sent_live = 0;
    char shown[2 * PLAYING_MAX + 8] = "";
    for (;; plat_sleep_ms(LOOK_MS)) {
        if (cheating() || g_locked) casual = 1;   // for the whole session: what a cheat gave stays in the save
        if (c == NO_CONN) {
            if (looks++ % RETRY_LOOKS) continue;
            c = conn_open(session);
            if (c == NO_CONN) {
                if (!logged++) rt_log("achievements: RecompLauncher does not answer; trying again every 2 s");
                continue;
            }
            char hello[200];
            snprintf(hello, sizeof hello, "{\"t\":\"hello\",\"sdk\":1,\"console\":\"\",\"memory\":false,"
                     "\"game\":\"" GAME_ID "\",\"version\":\"%s\"}", rt_port_version);
            sent_loaded = sent_casual = 0;
            sent_earlier = sent_live = 0;
            *shown = 0;
            if (send_line(c, hello)) rt_log("achievements: connected to RecompLauncher");
        }
        plat_mutex_lock(&g_lock);
        int loaded = g_loaded;
        uint64_t earlier = g_earlier, live = g_live;
        plat_mutex_unlock(&g_lock);
        int ok = conn_drain(c);
        if (ok && casual && !sent_casual) ok = sent_casual = send_line(c, "{\"t\":\"casual\",\"reason\":\"cheats\"}");
        if (ok && loaded && !sent_loaded) ok = sent_loaded = send_line(c, "{\"t\":\"save_loaded\"}");
        if (ok) ok = send_events(c, earlier & ~sent_earlier, ",\"earlier\":true") && send_events(c, live & ~sent_live, "");
        sent_earlier = earlier, sent_live = live;
        if (ok && ++looks % PRESENCE_LOOKS == 0) {
            char mission[PLAYING_MAX], hero[PLAYING_MAX], now[sizeof shown], json[sizeof now + 40];
            playing_now(mission, hero);
            snprintf(now, sizeof now, "%s%s%s", mission, *hero ? " - " : "", hero);
            if (strcmp(now, shown)) {
                snprintf(json, sizeof json, "{\"t\":\"presence\",\"text\":\"%s\"}", now);
                ok = send_line(c, json);
                strcpy(shown, now);
            }
        }
        if (ok) continue;
        rt_log("achievements: RecompLauncher went away");
        conn_close(c);
        c = NO_CONN;
        g_quiet = 0, g_in_n = 0;
    }
}

void achievements_start(void) {
    uint8_t *none = calloc(1, SAVE_SIZE);   // the list of a game not begun
    if (!none) return;
    g_n = read_rows(none, g_rows);
    free(none);
    g_owner = owner();
    const char *session = getenv("RL_SESSION");
    if (!session || !*session) return;
    plat_thread_spawn(launcher_thread, (void *)session, "achievements", 256u << 10);
}
