/*
 * GTAIV.GraphicsRestore - grass: the game's grass and other scattered objects at any View Distance and Detail
 * Distance as they are at the game's default 25 and 31. What the core (core/core.c) calls in this part of the mod.
 */
#ifndef GR_GRASS_H
#define GR_GRASS_H
#include "../core/core.h"

int grass_enabled(void);              /* [Grass] Enabled: 0 = the mod leaves the grass alone */
void grass_off(void);                 /* Enabled = 0: changes nothing in the game */
int grass_init(void);                 /* start-up: checks the game's code and installs; 0 = nothing was patched */

#endif
