/*
 * GTAIV.GraphicsRestore - definition: 1.2.0.59's Definition Off blur (static blur and stipple smoothing).
 * What the core (core/core.c) calls in this part of the mod.
 */
#ifndef GR_DEFINITION_H
#define GR_DEFINITION_H
#include "../core/core.h"

int definition_enabled(void);         /* [Definition] Enabled: 0 = the mod leaves Definition alone */
void definition_off(void);            /* Enabled = 0: changes nothing in the game; checks what is left to undo */
int definition_init(void);            /* start-up: checks the game's code and installs; 0 = nothing was patched */
void definition_background(void);     /* on the background thread, about 4 times a second (core.c) */
u8 *find_ff_filter(void);
int definition_composite_ready(void); /* the Definition folder's composite is drawn (msaa needs it) */             /* FusionFix's stipple filter flag, or 0 (definition.c; also the test harness) */

#endif
