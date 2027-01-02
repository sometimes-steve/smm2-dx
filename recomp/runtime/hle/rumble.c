// Controller rumble (dx-19). The game's own SDK sends its vibration values to the hid service (runtime/services/
// hid_set.c), one value per vibration device: a player's left and right side, each a low and a high frequency band.
// A PC controller has one strong low motor and one weak high one: each takes the louder side's band, scaled by the
// strength setting. Frequencies (HD rumble) are not reproduced.
//
// Nothing is left buzzing: a value the game doesn't send again within a second ends, the motors are told to stop while
// the menu is open or the window is in the background, and SDL is given a short duration that is renewed every turn.
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "../hle.h"
#include "../settings.h"
#include "rumble.h"

#define PLAYERS 4
#define STALE_MS 1000   // a request not renewed for this long is over
#define SDL_MS 250      // what SDL is asked for each time
#define TEST_MS 500

SDL_Gamepad *input_player_gamepad(int player);  // runtime/hle/input.c
bool input_scripted(void);
extern bool menu_input_captured(void);  // runtime/ui/menu.c

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct { float low, high; uint64_t at; } side[PLAYERS][2];
static _Atomic uint64_t test_until;
static _Atomic int test_player;

static float unit(float v) { return v > 0 ? (v < 1 ? v : 1) : 0; }  // (NaN: 0)

static void silence(void) {
    pthread_mutex_lock(&lock);
    memset(side, 0, sizeof side);
    pthread_mutex_unlock(&lock);
    test_until = 0;
}
RT_ON_RESET(rumble_reset) { silence(); }

static void stop_motors(void) {
    for (int p = 0; p < PLAYERS; p++) {
        SDL_Gamepad *g = input_player_gamepad(p);
        if (g) SDL_RumbleGamepad(g, 0, 0, 0);
    }
}

void rumble_send(uint32_t handle, const float value[4]) {
    unsigned id = (handle >> 8) & 0xFF, s = (handle >> 16) & 1;
    unsigned player = id < PLAYERS ? id : 0;  // (0x20: handheld, player 1's)
    pthread_mutex_lock(&lock);
    side[player][s].low = unit(value[0]);
    side[player][s].high = unit(value[2]);
    side[player][s].at = SDL_GetTicks();
    pthread_mutex_unlock(&lock);
}

void rumble_update(void) {
    static bool registered;
    if (!registered) registered = true, atexit(stop_motors);
    static bool buzzing[PLAYERS];
    static int shown[PLAYERS][2], nlog;
    bool scripted = input_scripted();  // (a test run never touches the controller of whoever is at the computer)
    bool quiet = !g_settings.rumble || (!scripted && (menu_input_captured() || !SDL_GetKeyboardFocus()));
    uint64_t now = SDL_GetTicks();
    float strength = (float)g_settings.rumble_strength / 100;
    for (int p = 0; p < PLAYERS; p++) {
        float low = 0, high = 0;
        pthread_mutex_lock(&lock);
        for (int s = 0; s < 2; s++) {
            if (now - side[p][s].at > STALE_MS) continue;
            if (side[p][s].low > low) low = side[p][s].low;
            if (side[p][s].high > high) high = side[p][s].high;
        }
        pthread_mutex_unlock(&lock);
        if (quiet) low = high = 0;
        if (g_settings.rumble && p == test_player && now < test_until) low = high = 0.6f;  // (the menu is open then)
        uint16_t l = (uint16_t)(unit(low * strength) * 65535), h = (uint16_t)(unit(high * strength) * 65535);
        // (the log: each start and stop, for tests; a limited number of them)
        if ((l || h) != (shown[p][0] || shown[p][1]) && nlog < 400) {
            nlog++;
            if (l || h) LOG("[rumble] player %d: on, low %d high %d\n", p + 1, l, h);
            else LOG("[rumble] player %d: off\n", p + 1);
        }
        shown[p][0] = l, shown[p][1] = h;
        if (scripted) continue;
        SDL_Gamepad *g = input_player_gamepad(p);
        if (!g) { buzzing[p] = false; continue; }
        if (l || h) SDL_RumbleGamepad(g, l, h, SDL_MS), buzzing[p] = true;
        else if (buzzing[p]) SDL_RumbleGamepad(g, 0, 0, 0), buzzing[p] = false;
    }
}

int rumble_test(void) {
    for (int p = 0; p < PLAYERS; p++) {
        SDL_Gamepad *g = input_player_gamepad(p);
        if (!g) continue;
        if (!SDL_GetBooleanProperty(SDL_GetGamepadProperties(g), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false))
            return RUMBLE_TEST_UNSUPPORTED;
        test_player = p;
        test_until = SDL_GetTicks() + TEST_MS;
        return RUMBLE_TEST_STARTED;
    }
    return RUMBLE_TEST_NO_CONTROLLER;
}
