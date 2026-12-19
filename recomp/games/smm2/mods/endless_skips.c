// Endless skip counter (issue #32): counts the courses skipped in the Endless Challenge (runtime/ui/skips.c), for the Stats tab, and
// tells the menu layer when an Endless course is being played and how many skips this visit has had, for the Show Endless skips overlay
// (Extras page).
//
// Both come from steps of the game found by counting its function entries (fnprof, recomp/tools/autoplay.py):
//  - a skip runs main+0x12E05A0 once, and nothing else the game does does (a tap of Minus, Start Over, a clear, the first course of a run),
//  - an Endless course runs main+0x1BB9440 on every frame, and a course of Course World does not.
// recomp/tools/test_endless_skips.py checks that they still do.
#include <stdint.h>
#include <stdbool.h>

#include "mod.h"
#include "../../../runtime/settings.h"
#include "../../../runtime/ui/skips.h"

#define SKIP_STATE MAIN_ADDR(0x12E05A0)
#define ENDLESS_TICK MAIN_ADDR(0x1BB9440)
#define PLAY_INFO MAIN_ADDR(0x2c57d58)  // (mods/pc_editor.c: *(*+0x30): +0x10 kind, +0x14 what kind of course)

extern uint64_t renderer_present_count(void);

static volatile uint64_t g_tick_frame;  // the presented frame the Endless step last ran in (0: never)
static volatile uint32_t g_sub;         // the kind of course the Endless step ran in last (the info object's +0x14; 0: none yet): so an Endless course is known as soon as it plays
static volatile bool g_noskip;         // No-skip Endless is in force for this visit (on when the visit began with the setting on, or from when it was switched on; off only when a visit ends)
static volatile int g_visit_skips;      // skips since the Endless Challenge was entered: a new visit starts after a minute away from it
enum { VISIT_GAP = 3600 };              // (presented frames: a skip's loading is about ten seconds, the way out to the menus and back is longer)

void course_deaths_skip_noted(void);  // mods/course_deaths.c

static void endless_skip(Cpu *c) {
    skips_note();
    course_deaths_skip_noted();
    g_visit_skips++;
    LOG("[mod] endless skip: %d this session, %ld in all\n", skips_session(), skips_total());
    guest_call_orig(c, SKIP_STATE);
}

static void endless_tick(Cpu *c) {
    uint64_t now = renderer_present_count();
    if (!g_tick_frame || now - g_tick_frame > VISIT_GAP) g_visit_skips = 0, g_noskip = g_settings.no_skip_endless;
    else if (g_settings.no_skip_endless) g_noskip = true;  // (switched on in the middle of a visit: at once; switched off: only when the visit ends)
    if (!g_tick_frame || now - g_tick_frame > 30) LOG("[mod] endless course: playing\n");
    g_tick_frame = now;
    uint64_t h = g64(PLAY_INFO), info = h ? g64(h + 0x30) : 0;
    if (info && g32(info + 0x10) == 2) g_sub = g32(info + 0x14);
    guest_call_orig(c, ENDLESS_TICK);
}

bool game_course_deaths(unsigned *deaths);  // mods/course_deaths.c: a course is being played

// runtime/game_hooks.c game_endless_playing: the step ran within the last few frames, or a course of the kind it last ran in is being played (the
// Show Endless skips overlay then shows with the deaths, from the course's first frame)
bool game_endless_playing(void) {
    uint64_t t = g_tick_frame;
    if (t && renderer_present_count() - t <= 5) return true;
    unsigned d;
    uint64_t h = g64(PLAY_INFO), info = h ? g64(h + 0x30) : 0;
    return g_sub && info && g32(info + 0x10) == 2 && g32(info + 0x14) == g_sub && game_course_deaths(&d);
}

// runtime/game_hooks.c game_endless_noskip: No-skip Endless is in force (the visit began with it on)
bool game_endless_noskip(void) { return g_noskip; }

// runtime/game_hooks.c game_input_mask: with No-skip Endless the player's Minus (button 11 in runtime/hle/input.c) never reaches the game in an Endless
// course, and a skip is a hold of Minus (or of the screen, see game_touch_blocked). (The skip step itself is left alone: not running it would leave the game half-way through a skip.)
uint64_t game_input_mask(void) { return g_noskip && game_endless_playing() ? ~(1ull << 11) : ~0ull; }

// runtime/game_hooks.c game_touch_blocked: the touch screen (and the mouse as a finger) shows the game no touches in an Endless course with No-skip Endless:
// a skip can also be made by a hold and a swipe on the screen
bool game_touch_blocked(void) { return g_noskip && game_endless_playing(); }

static volatile uint64_t g_blocked_frame;  // the presented frame a press or touch was last kept from the game (0: never)
enum { SHAKE_FRAMES = 30 };

// runtime/game_hooks.c game_blocked_attempt: Minus or a touch was kept from the game: the no-skip icon shakes (game_endless_noskip_shake); logged at most every three seconds or so
void game_blocked_attempt(void) {
    uint64_t now = renderer_present_count(), last = g_blocked_frame;
    g_blocked_frame = now;
    if (!last || now - last >= 180) LOG("[mod] no-skip endless: a skip was blocked\n");
}

// runtime/game_hooks.c game_endless_noskip_shake: 1 when a press was just kept from the game, down to 0 over half a second: the no-skip icon shakes and turns red
float game_endless_noskip_shake(void) {
    uint64_t t = g_blocked_frame, now = renderer_present_count();
    return t && now >= t && now - t < SHAKE_FRAMES ? 1.0f - (float)(now - t) / SHAKE_FRAMES : 0.0f;
}

// runtime/game_hooks.c game_endless_skips: the skips of this visit to the Endless Challenge (the Show Endless skips overlay)
int game_endless_skips(void) { return g_visit_skips; }

__attribute__((constructor)) static void endless_skips_register(void) {
    hle_override(SKIP_STATE, endless_skip, "mod: count Endless Challenge skips");
    hle_override(ENDLESS_TICK, endless_tick, "mod: know when an Endless Challenge course is played");
}
