/*
 * GTAIV.GraphicsRestore - shadows: the [Shadows] options of GTAIV.GraphicsRestore.ini.
 *
 * The feature is off by default (Enabled = 0); with it on, every default is 1.0.4.0's behaviour (a missing
 * option gives it):
 *   Enabled              1: the shadow changes                       0: none - FusionFix's own shadows, as without
 *                           the mod (shadows_off, shadows.c); the default
 *   FusionFixShadows     0: 1.0.4.0's shadows through and through: FusionFix's shadow options and its changes to
 *                           what casts shadows are left out (fusionfix_undo.c, lamp_models.c)
 *                        1: FusionFix's shadow options and improvements apply to the 1.0.4.0 shadow system
 *                           (fusionfix.c, lamps.c, vehicles.c)
 *   TreeImpostersAs1040  1: 64x64 tree imposters                     0: 1.2.0.59's size (shadows.c)
 *   TreeStippleAs1040    1: tree imposters cut with 1.0.4.0's stipple 0: with FusionFix's (trees.c)
 *   ShadowLightOcclusionFix
 *                        0: lights that have a shadow are dimmed by baked ambient occlusion as in 1.0.4.0, far
 *                           more than lights without one: where the occlusion is strong they give next to no light
 *                        1: they are dimmed like lights without a shadow, which is FusionFix's fix (lamps.c). Made
 *                           for Various Fixes, whose shadow-casting tunnel lights otherwise leave the tunnels
 *                           black around the player
 * They are read once, when the mod starts (they decide what is patched), so a change applies the next time the game
 * starts. Nothing here runs while the game runs. The options after Enabled are only read with Enabled = 1.
 */
#include "shadows_internal.h"

shadow_settings g_settings = {
    .fusionfix = 0,
    .tree_imposters_1040 = 1,
    .tree_stipple_1040 = 1,
    .occlusion_fix = 0,
};

/* an option of [Shadows] that is on or off */
static u8 read_option(const char *key, u8 fallback) {
    return GetPrivateProfileIntA("Shadows", key, fallback, g_ini_path) != 0;
}

int shadows_enabled(void) {
    return read_option("Enabled", 0);
}

void read_settings(void) {
    g_settings.fusionfix = read_option("FusionFixShadows", 0);
    g_settings.tree_imposters_1040 = read_option("TreeImpostersAs1040", 1);
    g_settings.tree_stipple_1040 = read_option("TreeStippleAs1040", 1);
    g_settings.occlusion_fix = read_option("ShadowLightOcclusionFix", 0);
    log_text(g_settings.fusionfix
                 ? "FusionFixShadows = 1: FusionFix's shadow options and improvements apply to the 1.0.4.0 shadows\r\n"
                 : "FusionFixShadows = 0: 1.0.4.0's shadows through and through (FusionFix's shadow options and "
                   "changes left out)\r\n");
    if (g_settings.occlusion_fix)
        log_text("ShadowLightOcclusionFix = 1: lights that have a shadow are dimmed by baked ambient occlusion like "
                 "lights without one (FusionFix's fix; for tunnels with Various Fixes), not as in 1.0.4.0\r\n");
    /* options of the mod's early versions, now part of FusionFixShadows: said in the log when the ini still has
       them (-7: a value no one would set, returned when the option is not there) */
    static const char *const former[2] = {"VehiclesCastAtNight", "OccupantsCastShadows"};
    for (u32 i = 0; i < 2; i++)
        if (GetPrivateProfileIntA("Shadows", former[i], -7, g_ini_path) != (u32)-7) {
            log_text(former[i]);
            log_text(" in " GR_NAME ".ini is no longer used: vehicles at night and people inside vehicles follow "
                     "FusionFixShadows (and FusionFix's options)\r\n");
        }
}
