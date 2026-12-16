/*
 * GTAIV.GraphicsRestore - shadows: tree shadows.
 *
 * The sun shadow draws trees in batches, each tree as a flat picture of itself (its "imposter") facing the shadow
 * camera. The pictures are drawn once per tree type into small textures ("imposter generation").
 *
 * Batches: the tree batch commands of the transplanted list draw go through the tp_tree_* adapters below.
 * Imposters, as in 1.0.4.0:
 *   - 64x64 instead of 128-512 (TreeImpostersAs1040, a patch made at start-up by shadows.c),
 *   - generated with 1.0.4.0's Direct3D states (device_states.c) and with 1.0.4.0's dot-pattern texture
 *     (TreeStippleAs1040) - imposter_render, put in place at start-up by shadows.c.
 */
#include "shadows_internal.h"
#include "../core/d3d9.h"

/* ---------------------------------------------------------------- tree batches
   1.0.4.0's list draw 86dbb0 queues the tree batch begin (b9b550) and end (b9b570) for all 16 batch indices of
   every list it draws in the "no pass" mode, with or without items; 1.2.0.59's ae3310 queues begin (932cf0) only
   right before the first item of a batch, and end (9339a0) only when begun. These run on the render thread as
   command callbacks, in queue order, so putting the begin off until the first item gives exactly 1.2.0.59's
   sequence. */
static u8 g_batch_pending[16], g_batch_begun[16], g_in_tree_item;

/* i: the batch's index (16 and above are not tree batches of a list: passed on as they are) */
__attribute__((used)) void tp_tree_begin(u32 i) {
    if (i >= 16) {
        ((void (*)(u32))CE(0x932cf0))(i);
        return;
    }
    if (g_in_tree_item) {                             /* refill inside b9c410: begin now */
        g_batch_pending[i] = 0;
        g_batch_begun[i] = 1;
        ((void (*)(u32))CE(0x932cf0))(i);
    } else {
        g_batch_pending[i] = 1;
    }
}

/* The item is 1.0.4.0's b9c410 (transplanted): it builds each tree's picture from the shadow camera's x, y and z
   rows, like 1.0.4.0. 1.2.0.59's 931580 faces it along the camera's z row only, which drew tree crowns as flat
   ellipses away from their trunks. Vertex format (36 bytes), buffers, counts and type table are the same.
   1.0.4.0's batch draw b9b590 is transplanted with it: b9c410 writes each tree as a 6-vertex triangle strip piece
   (first and last vertex doubled to join the pieces), which b9b590 draws as a strip; 1.2.0.59's 932d00 draws
   triangle lists, which made every piece two zero-area triangles (no tree shadows at all). */
__attribute__((used)) void tp_tree_item(u32 i, void *m, u32 b) {
    if (i < 16 && g_batch_pending[i]) {
        g_batch_pending[i] = 0;
        g_batch_begun[i] = 1;
        ((void (*)(u32))CE(0x932cf0))(i);
    }
    g_in_tree_item = 1;
    ((void (*)(u32, void *, u32))OLD_FN(B9C410))(i, m, b);
    g_in_tree_item = 0;
}

__attribute__((used)) void tp_tree_end(u32 i) {
    if (i >= 16) {
        ((void (*)(u32))CE(0x9339a0))(i);
        return;
    }
    g_batch_pending[i] = 0;
    if (g_batch_begun[i]) {
        g_batch_begun[i] = 0;
        ((void (*)(u32))CE(0x9339a0))(i);
    }
}

/* ---------------------------------------------------------------- imposter generation
   1.2.0.59 d8b610 (= 1.0.4.0 bfd030) draws a tree into its imposter texture with the technique groups "imposter"
   and "imposterdeferred", queued as a render callback by d8af96 and d8b4b6 (push 0xd8b610); those two pushes are
   made to push imposter_render instead. It runs the draw with 1.0.4.0's Direct3D states, and with 1.0.4.0's
   StippleTexture on sampler 10:

   1.0.4.0's imposter programs cut the leaves with the StippleTexture dot pattern. Both games' pc/textures/
   stipple.wtd are the same file (all_stips, 32x32 DXT1, 1 level: core/all_stips.c). FusionFix replaces it
   (update/pc/textures/stipple.wtd, 1024x32 A8R8G8B8, made for its own shaders). The 1.0.4.0 "imposterdeferred"
   program picks the pattern cell from its own output alpha, which is 0 for views 0-5 (and below one step for
   view 6), so it reads cell 0, which is empty in all_stips: every pixel is cut, 1.0.4.0's imposters keep only
   view 7 (alpha high nibble, dithered) and a tree's sun shadow is dappled. FusionFix's texture is lit at those
   spots, all 8 views survive and the shadow is a solid shape.

   The game's StippleTexture (1.2.0.59 [15b0e8c], set by 1457570; a grcTexturePC, vtable fca72c, Direct3D texture
   at +0x18, size at +0x1c/+0x1e) is not changed. For the imposter draw only, the device gets our all_stips on
   sampler 10 and the wrapper's texture table (17f21a8 + 4 * stage) is told it holds FusionFix's texture, so the
   effect's binds of FusionFix's texture are dropped as "already set". Afterwards the device gets FusionFix's texture
   back (or all_stips, when the stipple feature has it on sampler 10 for the scene: the table says so), and the
   table and the device agree again. */

#define STIPPLE_SAMPLER 10                            /* the sampler the shaders read the StippleTexture from */
u8 g_stipple_on;                                      /* TreeStippleAs1040 and everything checked (shadows.c) */
volatile u32 g_stipple_swaps, g_stipple_failures;

/* the Direct3D texture behind the game's StippleTexture (FusionFix's), with its size checked; 0 if not as expected */
static void *game_stipple_texture(void) {
    const u8 *t = *(const u8 *const *)CE(0x15b0e8c);
    if (!t || *(const u32 *)t != CE(0xfca72c)) return 0;   /* not a grcTexturePC */
    void *texture = *(void *const *)(t + 0x18);
    if (!texture) return 0;
    d3d_surface_desc desc;
    if (tex_get_level_desc(texture, 0, &desc) < 0) return 0;
    if (desc.width != *(const u16 *)(t + 0x1c) || desc.height != *(const u16 *)(t + 0x1e)) return 0;
    return texture;
}

/* in place of the game's imposter draw d8b610 (a, b: its arguments, passed on) */
__attribute__((used)) void imposter_render(u32 a, u32 b) {
    device_states_begin(0);
    void *d = g_states_applied ? wrapper_device() : 0, *game = 0;
    /* the wrapper's texture table: what it believes each sampler has */
    u32 *bound = (u32 *)CE(0x17f21a8);
    int swapped = 0;
    void *ours = 0, *back = 0;
    if (g_stipple_on && d) {
        game = game_stipple_texture();
        ours = all_stips_texture(d);
        /* what goes back afterwards: FusionFix's texture, or all_stips where the stipple feature has it on */
        back = ours && bound[STIPPLE_SAMPLER] == (u32)ours ? ours : game;
        if (game && game != ours && ours && dev_set_texture(d, STIPPLE_SAMPLER, ours) >= 0) {
            bound[STIPPLE_SAMPLER] = (u32)game;
            swapped = 1;
            g_stipple_swaps++;
        } else if (game) {
            g_stipple_failures++;
        }
    }
    ((void (*)(u32, u32))CE(0xd8b610))(a, b);         /* the game's imposter draw */
    if (swapped && bound[STIPPLE_SAMPLER] == (u32)game) {   /* else the device already has what the table says */
        dev_set_texture(d, STIPPLE_SAMPLER, back);
        bound[STIPPLE_SAMPLER] = (u32)back;
    }
    device_states_end(0);
}
