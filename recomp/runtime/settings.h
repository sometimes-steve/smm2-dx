// User settings (larecomp.ini next to the executable's working directory), edited from the in-game menu.
#pragma once
#include <stdbool.h>

enum { ASPECT_UNLOCKED = 0, ASPECT_ORIGINAL = 1 };
enum { RES_MATCH = 0, /* 1..8 = 1x..8x */ RES_DYNAMIC = 9, RES_Q75 = 10, RES_Q25 = 11, RES_Q50 = 12 };
// (11 was 67% of the display: larecomp.ini "67%" now loads as RES_Q75)
enum { UPSCALE_BILINEAR = 0, UPSCALE_METALFX = 1, UPSCALE_FSR1 = 2 /* Windows: AMD FSR 1 */ };
#define UPSCALE_SHARP UPSCALE_FSR1
enum { AA_OFF = 0, AA_SMAA = 1 };
enum { FRAMEGEN_OFF = 0, FRAMEGEN_120 = 1, FRAMEGEN_REPLAY = 2 };  // runtime/nvn/framegen.h; REPLAY: the same as 120
// Menu colour themes (runtime/ui/menu.cpp kThemes: the palettes, in this order; names are the ini values)
enum { THEME_DEFAULT = 0, THEME_NES = 1, N_THEMES = 2 };
enum { SKIP_TO_COURSE_WORLD = 0, SKIP_TO_MAKE = 1, N_SKIP_TO = 2 };  // where Skip mode select lands (games/smm2/mods/skip_intro.c)
extern const char *const g_theme_names[N_THEMES];  // the ini's value and the menu's label: "Default", "NES"
enum { PROMPTS_AUTO = 0, PROMPTS_NINTENDO = 1, PROMPTS_XBOX = 2, PROMPTS_PLAYSTATION = 3 };
enum { CHAOS_LETTERS_OFF = 0, CHAOS_LETTERS_EXPLORED = 1, CHAOS_LETTERS_MAP = 2 /* explored, all with the Map */ };
// System language served to the game (runtime/services/am.c GetDesiredLanguage, services/hid_set.c GetLanguageCode):
// the game picks its text language from it, as it would from the Switch's own system setting. LANG_AUTO follows the
// host locale ($LC_ALL / $LC_MESSAGES / $LANG); the rest are the codes of the languages the game has text for.
enum { LANG_AUTO = 0, N_LANGUAGES = 12 };
extern const char *const g_language_codes[N_LANGUAGES];  // what the game is told: "ja", "en-US", "es", ...
extern const char *const g_language_names[N_LANGUAGES];  // for the menu ("Auto", "Japanese", ..., "Spanish")

#define DEADZONE_MAX 40  // the largest stick dead zone that can be set, %

typedef struct {
    int aspect;          // ASPECT_*: unlocked = fill the window (wider/taller views), original = 16:9 with bars
    bool fullscreen;
    bool auto_translate; // EXPERIMENTAL (Extras tab, dx-27): translate text into the language set in General (runtime/translate.h)
    bool ultrawide;      // EXPERIMENTAL (Video tab): a wider window shows more of the course instead of black bars (nvn/output_scale.c)
    bool hide_cursor;    // the mouse cursor is hidden over the game while the menu is closed
    int res_mode;        // RES_MATCH, 1..4 (N x the Switch's 1080p), RES_DYNAMIC, RES_Q75/50/25 (share of the display)
    int upscaler;        // UPSCALE_*: how a lower internal resolution reaches the window (FSR 1)
    int antialias;       // AA_*: anti-aliasing of the game image before it is scaled to the window
    int frame_gen;       // FRAMEGEN_*: an in-between frame per real one for 120 Hz displays (the game stays at 60)
    float volume;        // master volume, 1 = 100%
    bool reverb;         // room reverb effect
    bool movie_audio;
    bool show_fps;
    bool show_course_deaths;  // SMM2, Extras tab: a text overlay with the player's deaths in the course being played (mods/course_deaths.c)
    bool show_endless_skips;  // SMM2, Extras tab: a text overlay with the skip count while the Endless Challenge is played (mods/endless_skips.c)
    bool no_skip_endless;  // SMM2, Extras tab: Minus does nothing in the Endless Challenge, so no course can be skipped (mods/endless_skips.c)
    bool show_clock;  // the menu footer shows the local time of day: ui/clock.h
    float menu_scale;  // General tab > Menu size: the in-game menu's size relative to its default (1 = 100%)
    bool show_memory;  // the app's memory use in the corner (menu.mm, platform.h plat_memory_used)
    bool show_graphs;  // Debug page: a small frame-time graph with the frame rate and memory in the top right corner (ui/debug_rows.c)
    bool dpad_move;      // the d-pad (and arrow keys) move Link like the stick
    bool pads_from_p2;   // every controller is player 2, 3, 4 (the keyboard / on-screen controls stay player 1):
                         // runtime/hle/input.c
    int deadzone_left;   // Controls tab (dx-17): each controller stick's dead zone, % of full tilt (0 = the stick as it reads):
    int deadzone_right;  // runtime/hle/input.c
    bool rumble;         // Controls tab (dx-19): controller vibration as the game asks for it: runtime/hle/rumble.c
    int rumble_strength; // 10..100 %
    bool move_360;       // analog movement in any direction (the game snaps the stick to 8): runtime/hle/qol.c
    bool blur_removal;   // no tilt-shift blur at the top / bottom of the screen
    bool hide_hero_icon; // no Hero Mode icon on the HUD
    bool mirror_mode;    // the world mirrored left to right (Gameplay tab): renderers + runtime/hle/input.c
    int language;        // LANG_AUTO or an index into g_language_codes: the game's text language
    int prompts;         // PROMPTS_*: button glyphs (auto = follow the controller SDL reports): runtime/nvn/texpatch.c
    bool inv_keys;       // randomizer: show every dungeon's keys on the pause menu's Items page
    bool tracker;        // randomizer: check tracker on the pause menu's Map page
    int chaos_letters;   // CHAOS_LETTERS_*: room-shuffle doorway letters on the dungeon map
    bool aspect_asked;   // the start screen's one-time "authentic 16:9 or unlocked?" question was answered
    bool menu_tip_seen;  // the start screen's one-time "how to open the menu" note was shown (first PLAY ever)
    // cheats (runtime/ui/cheats.mm), applied every frame while a save is loaded
    bool cheat_hearts;   // health kept full
    bool cheat_ammo;     // bombs / arrows / magic powder kept full (for the bags Link owns)
    bool cheat_rupees;   // rupees kept at 999
    bool cheat_hookshot; // hookshot latches onto any surface (Gameplay tab; runtime/hle/hookshot.c; seeds made with it: always)
    bool no_buff_drops;  // no Guardian Acorns / Pieces of Power (Gameplay tab; runtime/hle/qol.c; seeds made with it: always)
    // difficulty (runtime/ui/difficulty.mm)
    float diff_damage;   // damage taken multiplier (1 = normal)
    bool diff_ohko;      // any hit kills
    bool diff_hero;      // Hero Mode flag forced on in the loaded save (2x damage, no recovery hearts)
    // cosmetics (runtime/ui/cosmetics.mm; applied live by runtime/nvn/texpatch.c), never part of a seed
    int tunic;           // index into g_tunic_colours (0 = Default: the game's / the seed's own)
    int hearts;          // index into g_heart_colours (0 = Default red)
    char rando_seed[128];  // active randomizer seed (rando/<name>/), empty = vanilla
    bool clean_usernames;     // private-use symbols and line breaks are taken out of other players' names in OCW's answers: services/ssl.c
    char own_flag[3];         // the player's own flag, a country code from nexcountry.h's NEXC_FLAGS (default CA)
    bool maker_flags;         // makers get a flag (OCW has no country): a guess from the name's script, else a pick: services/ssl.c, nexcountry.h
    bool strip_discord_tags;  // a "#" or "#0" left at the end of an imported Discord name is taken off in OCW's answers: services/ssl.c
    bool replace_bad_mii;     // another maker's blank / broken Mii from OCW is replaced by a generated one: games/smm2/mods/ocw.c
    bool show_recomp_version; // the title screen's Ver. box shows the recomp's version, not the game's: services/am.c
    bool skip_intro;     // skip the boot logo presentation animations
    bool mute;           // no sound at all; Volume keeps its value: Audio > Sound
    bool mute_in_background;  // the sound fades out while the window is not in the foreground or is minimized: services/audio.c
    bool keep_obj_cache;  // keep the game code's compiled objects (~800 MB) so a rebuild after an update is quicker: General > Game
    bool skip_mode_select;  // SMM2: press L+R on the title screen and open Course World by itself (games/smm2/mods/skip_intro.c)
    int skip_mode_select_to;  // SKIP_TO_*: where it goes (read when the game starts)
    int theme;           // THEME_*: the look of the menu (General tab > Theme)
    bool ahead_fast;     // prepare shaders at full speed (all cores, no waiting for quiet moments): Video > Shaders
} Settings;

enum { N_TUNIC_COLOURS = 13, N_HEART_COLOURS = 9 };
extern const char *const g_tunic_colours[N_TUNIC_COLOURS];
extern const char *const g_heart_colours[N_HEART_COLOURS];

extern Settings g_settings;

void settings_load(void);
void settings_save(void);
// The language code to serve the game ("es", "en-US", ...): the setting, or the host locale for LANG_AUTO
const char *settings_language(void);
// That code's name for the menu ("Spanish")
const char *settings_language_name(void);
