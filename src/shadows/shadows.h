/*
 * GTAIV.GraphicsRestore - shadows: 1.0.4.0's shadow system (sun, lamps, headlights, vehicles, trees).
 * What the core (core/core.c) calls in this part of the mod.
 */
#ifndef GR_SHADOWS_H
#define GR_SHADOWS_H
#include "../core/core.h"

int shadows_enabled(void);            /* [Shadows] Enabled: 0 = the mod leaves the shadows alone */
void shadows_off(void);               /* Enabled = 0: changes nothing in the game; checks what is left to undo */
int shadows_init(void);               /* from DllMain: checks the game's code and installs; 0 = nothing was patched */
void shadows_background(void);        /* on the background thread, about 4 times a second (core.c) */
/* 1 if a file of the game's update folder (path from there) is the Shadows folder's, as shipped (game_files.c) */
int shadows_file_is(const char *path, u32 size, u32 hash);

/* crash log */
int shadows_owns(u32 address);        /* 1 if the address is inside the transplanted 1.0.4.0 code */
int shadows_describe(u32 address);    /* if shadows_owns(address): writes "1.0.4.0 code +offset" and returns 1 */
void shadows_crash_info(void);        /* one line of shadow state */

#endif
