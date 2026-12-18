/*
 * GTAIV.GraphicsRestore - definition: the final composite. 1.2.0.59's Definition Off blur (static blur and stipple
 * smoothing) and depth of field ([Definition]), and the MSAA edge blend, which is drawn there too ([Msaa], whether
 * [Definition] is on or not).
 * What the core (core/core.c) and msaa/ call in this part of the mod.
 */
#ifndef GR_DEFINITION_H
#define GR_DEFINITION_H
#include "../core/core.h"

int definition_enabled(void);         /* [Definition] Enabled: 0 = the mod leaves Definition alone */
void definition_off(void);            /* Enabled = 0: changes nothing in the game; checks what is left to undo */
int definition_init(void);            /* start-up: checks the game's code and installs; 0 = nothing was patched.
                                         With Enabled = 0 (core.c calls it then for [Msaa]): the edge blend alone */
void definition_background(void);     /* on the background thread, about 4 times a second (core.c) */
/* passes.c: the stipple smoothing and the depth of field as passes of their own, in place of FusionFix's */
int stipple_pass_frame(void *dev, int counts);     /* every frame; 0 no pass, 1 in use, 2 it drew the last frame */
int dof_pass_frame(void *dev, int counts);         /* the same for the depth of field */
int stipple_pass_found(void);                      /* FusionFix's filter shader is known (and so never drawn) */
int stipple_pass_is_ff_filter(const u32 *code, u32 n_tokens);   /* this shader is FusionFix's stipple filter */
int dof_pass_is_ff_pass(const u32 *code, u32 n_tokens);         /* this shader is FusionFix's depth of field pass */
u8 *find_ff_filter(void);             /* FusionFix's stipple filter flag, or 0 (definition.c) */
int definition_composite_ready(void); /* rage_postfx.fxc is the mod's and the composite's setup is followed: the
                                         edge blend can be drawn (msaa needs it) */

#endif
