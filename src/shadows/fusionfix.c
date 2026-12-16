/*
 * GTAIV.GraphicsRestore - shadows: FusionFix's shadow options (finding FusionFix and reading its options in general:
 * core/fusionfix.c).
 *
 * FusionFix's options that decide what casts lamp and headlight shadows are only used with FusionFixShadows = 1;
 * with 0 the shadows are 1.0.4.0's whatever they say.
 * They come in two forms:
 *   FusionFix 5.x      [SHADOWS] ExtraNightShadows in its settings file (<FusionFix name>.cfg), written on every
 *                      change (its menu option "Extra Night Shadows", default 0):
 *                        0 Off: lamp shadows only in interiors    1 Lampposts    2 Lampposts and Headlights
 *                        3 Lampposts and Headlights + Vehicle Night Shadows
 *   newer FusionFix    SHADOWS.StreetlightShadows (0 Off, 1 Scenery, 2 + People, 3 + Vehicles; default 3),
 *                      SHADOWS.HeadlightShadows (default 1), SHADOWS.VehicleNightShadows (default 1), asked from
 *                      FusionFix itself through ASI Settings (ff_setting, core)
 * The newer form is the one of FusionFix builds that export AsiSettings_GetApi (5.1.2 does not).
 * Also: HighResolutionNightShadows (its .ini) for the night shadow resolution (menu.c), and ExtraDynamicShadows and
 * DynamicShadowsForTrees, which are only reported in the log (fusionfix_undo.c undoes what they change).
 *
 * Threads: the night shadow options are read on the mod's background thread (core.c), because reading them means
 * opening FusionFix's settings file (5.x) or taking the lock FusionFix holds while it writes that file (newer
 * versions); a game thread waiting for either would be a stutter. The game's main thread takes the values over once
 * a frame (apply_ff_night_shadow_options), so they change between frames, as they did when the main thread read them.
 */
#include "shadows_internal.h"

u32 g_ff_high_res;
/* what FusionFix's options turn on (1.0.4.0's behaviour until they are read, and always with FusionFixShadows = 0) */
u8 g_lamps_outdoors = 1, g_ff_headlights = 1, g_vehicle_night_shadows = 0, g_streetlight_casters = 3;

/* ---------------------------------------------------------------- its night shadow options (FusionFixShadows = 1)
   Read on the background thread (the first time on the main thread, in the first frame: shadows.c), and logged
   when they changed. What they turn on is kept packed in one word, which the main thread takes over:
   bit 0 lamps cast outdoors, bit 1 headlight shadows, bit 2 Vehicle Night Shadows, bits 4-5 Streetlight Shadows,
   bit 31 read (0: not read yet - 1.0.4.0's values stay). */
static volatile u32 g_ff_options_read;

void read_ff_night_shadow_options(void) {
    static u32 logged;
    u32 outdoors, headlights, vehicles, casters, steps = 0;
    if (g_ff_newer) {
        i32 streetlights = ff_setting("SHADOWS.StreetlightShadows", 3);
        casters = streetlights < 0 || streetlights > 3 ? 3 : (u32)streetlights;
        outdoors = 1;                                 /* Off and Scenery act on the lamps' flags (FusionFix's hook) */
        headlights = ff_setting("SHADOWS.HeadlightShadows", 1) != 0;
        vehicles = ff_setting("SHADOWS.VehicleNightShadows", 1) != 0;
    } else {
        if (!g_ff_cfg_path[0]) ff_find_cfg();
        steps = g_ff_cfg_path[0] ? GetPrivateProfileIntA("SHADOWS", "ExtraNightShadows", 0, g_ff_cfg_path) : 0;
        if (steps > 3) steps = 3;
        outdoors = steps != 0;                        /* FusionFix's meaning of Off */
        headlights = steps >= 2;
        vehicles = steps != 2;                        /* FusionFix 5.1.2: bVehicleNightShadows = value != 2 */
        casters = 3;
    }
    u32 packed = 0x80000000u | outdoors | headlights << 1 | vehicles << 2 | casters << 4;
    g_ff_options_read = packed;
    if (packed == logged) return;
    logged = packed;
    if (g_ff_newer) {
        static const char *const names[4] = {"Off", "Scenery", "Scenery and people", "Scenery, people and vehicles"};
        log_text("FusionFix: Streetlight Shadows ");
        log_text(names[casters]);
        log_text(headlights ? ", Headlight Shadows on" : ", Headlight Shadows off");
        log_text(vehicles ? ", Vehicle Night Shadows on\r\n" : ", Vehicle Night Shadows off\r\n");
    } else {
        log_text("FusionFix: Extra Night Shadows = ");
        log_dec(steps);
        log_text(steps == 0   ? " (Off: lamp shadows in interiors only)"
                 : steps == 1 ? " (Lampposts)"
                 : steps == 2 ? " (Lampposts and Headlights)"
                              : " (Lampposts and Headlights + Vehicle Night Shadows)");
        log_text(" - from ");
        log_text(g_ff_cfg_path[0] ? g_ff_cfg_path : "its default (settings file not found)");
        log_text("\r\n");
    }
    log_flush();
}

/* background thread: read again when they may have changed (5.x: its settings file has not been found yet, or was
   written to; newer versions: asked every time - FusionFix answers from memory) */
void poll_ff_night_shadow_options(void) {
    static file_stamp stamp;
    if (g_ff_newer || !g_ff_cfg_path[0] || file_changed(g_ff_cfg_path, &stamp)) read_ff_night_shadow_options();
}

/* main thread, once a frame (light selection, lamps.c): the values last read, if they changed */
void apply_ff_night_shadow_options(void) {
    static u32 applied;
    u32 v = g_ff_options_read;
    if (v == applied) return;
    applied = v;
    g_lamps_outdoors = (u8)(v & 1);
    g_ff_headlights = (u8)(v >> 1 & 1);
    g_vehicle_night_shadows = (u8)(v >> 2 & 1);
    g_streetlight_casters = (u8)(v >> 4 & 3);
}

/* ---------------------------------------------------------------- its .ini (5.x) */
/* at start-up (5.x; newer versions have no such option) */
void read_ff_high_res(void) {
    char p[400];
    ff_ini_path(p, sizeof p);
    g_ff_high_res = GetPrivateProfileIntA("SHADOWS", "HighResolutionNightShadows", 0, p) != 0;
}

/* where the call at 'at' goes: the game's function, FusionFix, or another module */
static void log_call(u32 at, u32 game) {
    u32 t = call_destination(at);
    if (!t) log_text("not a call");
    else if (t == CE(game)) log_text("the game");
    else if (t >= g_ff_start && t < g_ff_end) log_text("FusionFix");
    else log_hex(t);
}

/* FusionFix's options that add casters (ExtraDynamicShadows: models that cast no shadow in the game do;
   DynamicShadowsForTrees: trees as full models), as FusionFix reads them (5.x: its .ini; newer: ASI Settings), and
   whether its hooks for them are in place. Once, on the background thread, after the status line (shadows.c). */
void report_ff_shadow_options(void) {
    u32 extra, trees;
    if (g_ff_newer) {
        extra = (u32)ff_setting("SHADOWS.ExtraDynamicShadows", 2);
        trees = (u32)ff_setting("SHADOWS.DynamicShadowsForTrees", 1);
    } else {
        char p[400];
        ff_ini_path(p, sizeof p);
        extra = (u32)GetPrivateProfileIntA("SHADOWS", "ExtraDynamicShadows", 2, p);
        trees = (u32)GetPrivateProfileIntA("SHADOWS", "DynamicShadowsForTrees", 1, p);
    }
    log_text("  FusionFix ExtraDynamicShadows = ");
    log_dec(extra);
    log_text(", DynamicShadowsForTrees = ");
    log_dec(trees);
    log_text("; model shadow flags (9d7622) -> ");
    log_call(0x9d7622, 0x9daee0);
    log_text(", instance models (9d75d5) -> ");
    log_call(0x9d75d5, 0x9dbd90);
    log_text(g_settings.fusionfix ? " - tree models and their flags the game's, other models' flags FusionFix's\r\n"
                                  : " - undone: the game's own (FusionFixShadows = 0)\r\n");
}
