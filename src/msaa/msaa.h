/*
 * GTAIV.GraphicsRestore - msaa: the Xbox 360's 2x MSAA G-buffer, edge blend and alpha-to-mask.
 * What the other parts of the mod call, and what the files of this folder share.
 */
#ifndef GR_MSAA_H
#define GR_MSAA_H
#include "../core/core.h"

int msaa_enabled(void);               /* [Msaa] Enabled */
int msaa_init(void);                  /* start-up (after definition_init): 0 = nothing was patched */
int msaa_edge_blend(void);            /* composite setup, once a frame: c197.w (0 off, 1 on, 2 Definition Off only) */
int msaa_file_is(const char *path, u32 size, u32 hash);   /* the Msaa folder's file (either set), as shipped */

/* alpha_to_mask.c, called by msaa.c */
int a2m_init(void);                   /* msaa_init: [Msaa] AlphaToMask and the Msaa folder's files */
void a2m_device(void *dev);           /* the 2x targets were made (the device's methods are followed from the first) */
void a2m_begin(void *dev, u32 height); /* the 2x targets (this high) are bound for the game's G-buffer */
void a2m_end(void *dev);              /* the G-buffer pass ends (before the resolve) */
void a2m_lost(void);                  /* device lost */

#endif
