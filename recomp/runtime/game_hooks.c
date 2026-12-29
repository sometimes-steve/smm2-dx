// Per-game hook points with neutral defaults.
//
// LAS Recomp's renderers, input and file code call into its Link's Awakening features (widescreen camera, mirror
// mode, randomizer ticks, pot glow, save editor...). Those features are the game's and were not forked; their call
// sites stay (so upstream changes still merge), and land here: every hook does nothing and reports "off". A game
// overrides any of them by defining the same function in games/<game>/ (these are weak symbols).
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "cpu.h"
#include "game_rows.h"
#include "settings.h"

#define WEAK __attribute__((weak))

// ---- frame / level (renderers): the current level's name, for logs and per-level render-target resets
WEAK const char *game_level_name(void) { return ""; }
WEAK void romfs_file_read_hook(const char *path) { (void)path; }
// a folder of files a game's mods generate, laid over the RomFS when no RECOMP_MOD_DIR is set (runtime/services/fs.c)
WEAK const char *game_romfs_overlay(void) { return NULL; }
WEAK int game_gamebanana_id(void) { return 0; }  // (runtime/gamebanana.h: none, no GameBanana list)
// The game is showing an error (runtime/services/am.c): a game's mod may say what it means for the player instead
// (msg, true), e.g. that an online backend's login failed and what still works. None by default.
WEAK bool game_online_error(char *msg, size_t cap) { (void)msg, (void)cap; return false; }

// ... and a look at the textures the game makes and drops (runtime/nvn/objects.c, on the game's thread): the guest
// address of the texels, the size and the NVN format. SMM2's costumes find the textures of their models with it.
WEAK void game_texture_init(uint64_t addr, uint32_t width, uint32_t height, uint32_t format) {
    (void)addr, (void)width, (void)height, (void)format;
}
WEAK void game_texture_final(uint64_t addr) { (void)addr; }

// ---- a game's mod settings that are not switches, in the same tab after them (runtime/game_rows.h): none
WEAK int game_mod_rows(const GameModRow **out) { *out = NULL; return 0; }
WEAK void game_mod_rows_changed(void) {}
WEAK int game_online_state(void) { return 0; }
WEAK bool game_online_import(const char *path) { (void)path; return false; }
WEAK void game_online_profile(OnlineProfile *out) { memset(out, 0, sizeof *out); }
WEAK void game_online_boards(OnlineBoards *out) { memset(out, 0, sizeof *out); }
WEAK void game_online_boards_refresh(void) {}
WEAK int game_current_character(void) { return -1; }
WEAK int game_current_style(void) { return -1; }
WEAK bool game_own_maker(char out[10]) { (void)out; return false; }
WEAK void game_search_status(SearchStatus *out) { memset(out, 0, sizeof *out); }
WEAK unsigned game_search_count(const SearchFilter *f) { (void)f; return 0; }
WEAK unsigned game_search_list(const SearchFilter *f, unsigned from, unsigned n, SearchRow *rows) { (void)f, (void)from, (void)n, (void)rows; return 0; }
WEAK void game_search_show(const char *id) { (void)id; }
WEAK void game_search_refresh(void) {}
WEAK void game_search_roll(const SearchFilter *f) { (void)f; }
WEAK int game_search_result(SearchCourse *out, char err[96]) { (void)out, (void)err; return 0; }
WEAK const uint8_t *game_search_image(const char *id, int *w, int *h) { (void)id, (void)h; *w = -1; return NULL; }
WEAK bool game_search_launch(const char *id, char msg[96]) { (void)id; snprintf(msg, 96, "Not available"); return false; }
WEAK void game_search_go(const char *id) { (void)id; }
WEAK bool game_change_face_launch(void) { return false; }
WEAK bool game_search_pending(char out[12]) { (void)out; return false; }
WEAK bool game_replace_bad_mii(const char *maker, const char *name, uint8_t out[0x58]) { (void)maker, (void)name, (void)out; return false; }

// ---- once per frame on the game's main thread (runtime/hle/input.c), and per presented frame (renderers)
WEAK void warp_game_tick(Cpu *c) { (void)c; }
WEAK void give_item_tick(Cpu *c, uint64_t frame) { (void)c, (void)frame; }
WEAK void chamber_game_tick(Cpu *c, uint64_t frame) { (void)c, (void)frame; }
WEAK void digs_game_tick(Cpu *c, uint64_t frame) { (void)c, (void)frame; }
WEAK void qol_tick(void) {}
WEAK void pets_game_tick(Cpu *c) { (void)c; }
WEAK void warp_frame(uint64_t frame) { (void)frame; }
WEAK void save_editor_frame(uint64_t frame) { (void)frame; }

// ---- input (runtime/hle/input.c)
WEAK bool mirror_input(void) { return false; }
WEAK uint64_t pets_menu_input(uint64_t b, int32_t st[4]) { (void)st; return b; }
WEAK void input_note_rstick(int32_t ry) { (void)ry; }
// test scripts' held stick / buttons (frame-limited; 0 = none)
WEAK int32_t g_test_lx, g_test_ly, g_stick_lx, g_stick_ly;
WEAK int32_t g_test_rx, g_test_ry;  // the right stick held by a mod until g_test_rstick_until (runtime/hle/input.c)
WEAK uint64_t g_test_rstick_until;

// ---- a PC's keys, mouse buttons and wheel, before they become the game's input (runtime/hle/input.c): a game can take
// them for its own PC controls (SMM2: the Course Maker, games/smm2/mods/pc_editor.c). true: taken. Keys: an SDL scancode,
// cmd = Ctrl; mouse: button 2 middle, 3 right, act 0 down / 1 move / 2 up, x, y in 0..1 of the window.
WEAK bool game_pc_key(int scancode, bool cmd, bool shift, bool down, bool repeat) {
    (void)scancode, (void)cmd, (void)shift, (void)down, (void)repeat;
    return false;
}
WEAK bool game_pc_mouse(int button, int act, float x, float y) { (void)button, (void)act, (void)x, (void)y; return false; }
WEAK bool game_pc_wheel(float dx, float dy, bool shift) { (void)dx, (void)dy, (void)shift; return false; }
WEAK uint64_t g_test_stick_until, g_test_buttons, g_test_buttons_until, g_stick_freeze_until;

// ---- a game's host-drawn screens over its frame (renderers via runtime/ui/menu.cpp; input.c): none
// game_overlay_image: once per presented frame; an RGBA8 image to draw over the game (NULL: none), *full = opaque and
// covering the game's frame, *seq changes with the image. game_overlay_captured: the game gets no input meanwhile.
WEAK const uint8_t *game_overlay_image(int *w, int *h, int *full, uint64_t *seq) {
    (void)w, (void)h, (void)full, (void)seq;
    return 0;
}
// game_splash: a game's loading screen, drawn by the menu layer while it is true (the dot art, the banner, a loading bar
// with *progress 0..1 and the step in *what, the coffee line): runtime/ui/menu.cpp. While frames are hidden
// (g_present_hidden) the window would stay black, so runtime/nvn/objects.c puts a frame in it every 100 ms.
WEAK bool game_splash(float *progress, const char **what) {
    (void)progress, (void)what;
    return false;
}
// game_launch_skipping: true while a game is still starting up with its intro skipped (Skip intro / Skip mode select):
// the menu layer then shows the recomp's version in the game's own Ver. box's look (Show recomp version), which those
// options never let the title screen show. It goes away once the game has launched.
WEAK bool game_launch_skipping(void) { return false; }
// game_endless_playing: the player is in a course of the Endless Challenge right now (SMM2: the Show Endless skips text overlay)
WEAK bool game_endless_playing(void) { return false; }
// game_course_deaths: a course is being played right now: true, and the player's deaths in it so far (SMM2: the Show course deaths overlay)
WEAK bool game_course_deaths(unsigned *deaths) { (void)deaths; return false; }
// game_course_code: the player is in a course right now (the menu may be open over it): true, and its Course ID "AAA-BBB-CCC" (SMM2: the Extras
// page's View Course on Wizul.us)
WEAK bool game_course_code(char out[12]) { (void)out; return false; }
WEAK bool game_endless_noskip(void) { return false; }  // (No-skip Endless is in force for this visit to the Endless Challenge: the overlay's icon)
WEAK int game_endless_skips(void) { return 0; }  // (the skips since the Endless Challenge was entered)
// game_input_blocked: the player's keyboard, mouse, touch and controller buttons do nothing for now (a game drives its own
// start with presses of its own, and a stray one spoils it: Skip mode select): runtime/hle/input.c input_user_blocked.
WEAK bool game_input_blocked(void) { return false; }
WEAK bool game_overlay_captured(void) { return false; }
WEAK uint64_t game_input_mask(void) { return ~0ull; }
WEAK void game_blocked_attempt(void) {}  // the player pressed a button, or touched the screen, that game_input_mask / game_touch_blocked kept from the game (SMM2: No-skip Endless)
WEAK float game_endless_noskip_shake(void) { return 0; }  // 1 just after such an attempt, falling to 0 within half a second: the overlay's no-skip icon shakes
WEAK bool game_touch_blocked(void) { return false; }  // the touch screen (and the mouse as a finger) reaches the game as no touches for now (No-skip Endless): runtime/hle/touch.c
// the game's mixed audio (interleaved stereo float) just before it is played: a host screen's sounds go in here
WEAK void game_audio_mix(float *stereo, int n, int rate) { (void)stereo, (void)n, (void)rate; }  // (the player's buttons a host screen keeps from the game)

// ---- the virtual LAN's relay and room (runtime/net/vlan.c), when a game supplies them: none
WEAK bool game_lan_config(char *relay, size_t relay_len, char *room, size_t room_len, int *slot) {
    (void)relay, (void)relay_len, (void)room, (void)room_len, (void)slot;
    return false;
}

// ---- the game's modules are loaded and relocated, nothing of the game has run yet (runtime/mods.c mods_boot, after
// loader_load): where a game writes into its own loaded image (the whole mapping is read/write, runtime/loader.c)
WEAK void game_modules_loaded(void) {}

// ---- the game network stack's settings (runtime/net/netcfg.h), when a game keeps them in its own settings: none
WEAK bool game_net_config(const char *key, char *out, size_t cap) {
    (void)key, (void)out, (void)cap;
    return false;
}
WEAK void game_net_config_set(const char *key, const char *val) { (void)key, (void)val; }

// ---- save data written by the game (runtime/services/fs.c)
WEAK void flags_ext_save_written(const char *path, uint64_t addr, int64_t off, int64_t size) {
    (void)path, (void)addr, (void)off, (void)size;
}

// ---- screenshots requested by game code or tests (renderers: saved after the next present)
WEAK char g_window_shot_request[256];
WEAK char g_frame_shot_request[256];  // (runtime/nvn: the next presented frame, saved at its own size)

// ---- widescreen (renderers): the game's own 16:9 output, unless the experimental Ultrawide setting is on
WEAK bool widescreen_allowed(void) { return g_settings.ultrawide; }
WEAK void widescreen_set_factor(float f) { (void)f; }
WEAK void widescreen_frame_end(uint64_t frame) { (void)frame; }
WEAK void widescreen_present_crop(uint64_t frame, double shape, float *crop, double *vx, double *vy, double *vw,
                                  double *vh) {
    (void)frame, (void)shape, (void)vx, (void)vy, (void)vw, (void)vh;
    crop[0] = 0, crop[1] = 0, crop[2] = 1, crop[3] = 1;
}
WEAK void widescreen_backdrop_seen(uint64_t hash) { (void)hash; }
WEAK void widescreen_scene_ubo(const float *u, uint64_t size) { (void)u, (void)size; }
WEAK float widescreen_effect_stretch(uint64_t fs_hash) { (void)fs_hash; return 1.0f; }

// ---- per-draw effects (renderers): none
WEAK bool mirror_draw(bool composite) { (void)composite; return false; }
WEAK bool pets_hide_item_cursor(void) { return false; }
WEAK bool pot_glow_active(void) { return false; }
WEAK bool pot_level_active(void) { return false; }
WEAK void pot_item_draw(float *m) { (void)m; }
WEAK void pot_probe(const float *m, bool tintable, uint64_t mesh, uint32_t inst) {
    (void)m, (void)tintable, (void)mesh, (void)inst;
}
WEAK bool pot_tint(const float *m, float tint[8], uint64_t mesh) { (void)m, (void)tint, (void)mesh; return false; }
WEAK bool pot_instance_gold(const float *m) { (void)m; return false; }
WEAK void pot_gold_tint(float tint[8]) { (void)tint; }
WEAK void escape_bottle_tint(int kind, const float *ui, uint32_t ui_size, float tint[8]) {
    (void)kind, (void)ui, (void)ui_size, (void)tint;
}

// ---- cosmetic colour choices kept in the settings file (none in the shared runtime besides "Default")
WEAK const char *const g_tunic_colours[N_TUNIC_COLOURS] = {"Default"};
WEAK const char *const g_heart_colours[N_HEART_COLOURS] = {"Default"};
