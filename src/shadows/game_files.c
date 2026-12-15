/*
 * GTAIV.GraphicsRestore - shadows: the files of the mod's Shadows folder in the game's update folder.
 *
 * The shadow changes come with files the game itself loads: FusionFix's shaders changed for the 1.0.4.0 shadow system
 * (update\common\shaders\win32_30, in place of FusionFix's own) and the "Shadow Density" menu text
 * (update\common\text\american9.gxt). The user copies them from the mod's Shadows folder into the game folder with
 * Enabled = 1 and puts FusionFix's own back with Enabled = 0. The mod cannot load them itself, so at start-up it
 * only checks which of them are in place, as shipped (size and FNV-1a hash, shadow_files.h), and says in the log
 * when they do not go with the Enabled option. Only read at start-up (DllMain): about 4 MB.
 */
#include "shadows_internal.h"
#include "shadow_files.h"
#include "../stipple/stipple.h"
#include "../msaa/msaa.h"

/* How many of the Shadows folder's files are in the game's update folder as shipped (either set: for FusionFix 5.1.2
   or for its dev builds); *first_other: the first file that is not (missing or another version), *first_in_place:
   the first one that is (either may be 0); *n_release, *n_dev: how many of each set's own files (a file both sets
   have alike, such as the menu text, counts for neither). */
static u32 g_n_stipple;                               /* how many of them are the Stipple or Msaa folder's instead */
static u32 shadow_files_in_place(const char **first_other, const char **first_in_place, u32 *n_release,
                                 u32 *n_dev) {
    u32 count = 0;
    *first_other = *first_in_place = 0;
    *n_release = *n_dev = 0;
    g_n_stipple = 0;
    for (u32 i = 0; i < N_SHADOW_FILES; i++) {
        u32 size, hash;
        int ok = update_file(g_shadow_files[i].path, &size, &hash);
        int release = ok && mod_file_is(&g_shadow_files[i], size, hash);
        int dev = ok && mod_file_is(&g_shadow_dev_files[i], size, hash);
        if (release || dev) {
            count++;
            if (release && !dev) (*n_release)++;
            else if (dev && !release) (*n_dev)++;
            if (!*first_in_place) *first_in_place = g_shadow_files[i].path;
        } else {
            if (ok && (stipple_file_is(g_shadow_files[i].path, size, hash) ||
                       msaa_file_is(g_shadow_files[i].path, size, hash)))
                g_n_stipple++;
            if (!*first_other) *first_other = g_shadow_files[i].path;
        }
    }
    return count;
}

/* 1 if the file is the Shadows folder's (either set), as shipped */
int shadows_file_is(const char *path, u32 size, u32 hash) {
    return mod_file_listed(g_shadow_files, g_shadow_dev_files, N_SHADOW_FILES, path, size, hash);
}

void check_shadow_files(int enabled) {
    const char *other, *in_place;
    u32 n_release, n_dev;
    u32 n = shadow_files_in_place(&other, &in_place, &n_release, &n_dev);
    if (enabled && n == N_SHADOW_FILES) {
        log_text(n_dev ? "the files of the mod's Shadows folder are in the game's update folder (for FusionFix's dev "
                         "builds)\r\n"
                       : "the files of the mod's Shadows folder are in the game's update folder (for FusionFix "
                         "5.1.2)\r\n");
        if (g_ff_newer && !n_dev) {
            log_text("the Shadows folder: files for FusionFix 5.1.2 with a newer FusionFix - copy the Shadows folder's "
                     "\"FusionFix dev\" update folder instead\r\n");
        } else if (!g_ff_newer && n_dev) {
            log_text("the Shadows folder: files for FusionFix's dev builds with FusionFix 5.x - copy the Shadows "
                     "folder's \"FusionFix 5.1.2\" update folder instead\r\n");
        }
        if (n_release && n_dev) {
            log_text("the Shadows folder: files of both sets mixed - copy one set's update folder again\r\n");
        }
    } else if (enabled) {
        log_text("the mod's Shadows folder: ");
        log_dec(N_SHADOW_FILES - n);
        log_text(" of its ");
        log_dec(N_SHADOW_FILES);
        log_text(" files missing from the game's update folder or another version (the first: update\\");
        log_text(other);
        log_text(") - copy the Shadows folder's update folder for your FusionFix into the game folder; without them "
                 "the shadows do not look as they should\r\n");
        if (g_n_stipple) {
            log_text("  ");
            log_dec(g_n_stipple);
            log_text(" of them are the Stipple or Msaa folder's versions: that folder was copied after the Shadows "
                     "folder - copy the Shadows folder's again (its files have the original stipple and the 360's "
                     "alpha-to-mask too)\r\n");
        }
    } else if (n) {
        log_text("the mod's Shadows folder: ");
        log_dec(n);
        log_text(" of its files still in the game's update folder (the first: update\\");
        log_text(in_place);
        log_text(") - FusionFix's shadows are drawn with them and do not look as they should: put FusionFix's own "
                 "files back (update\\common\\shaders\\win32_30 from its download) and delete "
                 "update\\common\\text\\american9.gxt\r\n");
    } else {
        log_text("none of the files of the mod's Shadows folder are in the game's update folder\r\n");
    }
}
