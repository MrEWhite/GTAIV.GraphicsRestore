/*
 * GTAIV.GraphicsRestore - stipple: the game's original stipple (the all_stips dot patterns) in FusionFix's shaders.
 * What the core (core/core.c) calls in this part of the mod.
 */
#ifndef GR_STIPPLE_H
#define GR_STIPPLE_H
#include "../core/core.h"

int stipple_enabled(void);            /* [Stipple] Enabled: 0 = the mod leaves the stipple alone */
void stipple_off(void);               /* Enabled = 0: changes nothing in the game; checks what is left to undo */
int stipple_init(void);               /* start-up: checks the game's code and installs; 0 = nothing was patched */
void *stipple_render_target_hook(void);   /* the stipple's function in the wrapper's SetRenderTarget slot, or 0 */
void stipple_background(void);        /* on the background thread, about 4 times a second (core.c) */
int stipple_file_is(const char *path, u32 size, u32 hash);   /* the Stipple folder's file (either set), as shipped */

#endif
