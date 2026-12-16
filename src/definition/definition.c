/*
 * GTAIV.GraphicsRestore - definition: 1.2.0.59's Definition Off blur (static blur, stipple smoothing) and its depth
 * of field, in FusionFix's final composite - and the composite's part of the Xbox 360's MSAA, the edge blend
 * (c197.w, from msaa/msaa.c), which is why this file also runs for [Msaa] with [Definition] Enabled = 0: then every
 * option below counts as 0 and the picture is FusionFix's but for that blend.
 *
 * What 1.2.0.59 does
 *   With Definition Off, its final composite (rage_postfx, the GTACompositePostFx passes) reads 4 bilinear taps of
 *   the scene around the pixel, at A (-0.5,-1.5), B (1.5,-0.5), C (0.5,1.5) and D (-1.5,0.5) texels:
 *   - stipple smoothing: when the pixel's brightness stands out from the taps' mean more than the taps differ among
 *     themselves (a stipple dot, a speck - an "outlier"), the pixel becomes the taps' average;
 *   - static blur: any other pixel is blended by its G-buffer mask code (G-buffer 2 alpha x 256): the bucket
 *     (8, 256] blends it half and half with tap D. On PC the materials write their alpha there, 1 for every opaque
 *     pixel, so every drawn pixel is blended with tap D: the whole-screen softness of Definition Off. (The Xbox 360
 *     writes 0 there except on the edges its 2x MSAA finds, and on those the code of the neighbour to blend with:
 *     it has no static blur, and its stipple smoothing on otherwise sharp pixels is its "oil-painted" look.)
 *   - depth of field: every pixel that is not an outlier is blended with the average of the same 4 taps, by f^2, f
 *     growing with the distance from dofDist.w + dofDist.y / 2 over dofDist.z, from dofBlur.y up to dofBlur.z (the
 *     timecycle's far blur); an outlier already is that average.
 *
 * What FusionFix does
 *   Its composite leaves all three out. It has a stipple filter of its own ([SRF] StippleFilter, a pass before the
 *   composite) and a depth of field of its own (dof_coc, a pass before the composite whatever Definition is set to:
 *   a half-resolution disc blur, widened with the screen height, with a highlight boost and a near blur). Its
 *   G-buffer no longer holds the material alpha.
 *
 * What the mod does
 *   The Definition folder holds FusionFix's rage_postfx.fxc with the three put back, each with its own switch
 *   (tools/build_definition.py); FusionFix's motion blur is not touched. The shader takes everything from pixel
 *   shader constants no other shader of the game, FusionFix or the mod reads (c143-c197, and for the depth of
 *   field c106-c109, c114-c117, c121-c124; layout: build_definition.py). The mod sets them on the render thread
 *   right before the composite is drawn: in the composite's setup (92f570), at its call that hands the effect
 *   dofBlur (930391), the last thing before the draw (9303a9, which FusionFix hooks).
 *   - Stipple smoothing: drawn as a pass of its own before the composite, in place of FusionFix's stipple filter
 *     (passes.c), so the depth of field and the motion blur read the smoothed picture; in the composite itself
 *     only when that pass does not draw.
 *   - Depth of field: drawn the same way, in place of FusionFix's depth of field pass (passes.c), so the motion
 *     blur reads the blurred picture; in the composite itself only when that pass does not draw. It comes after
 *     the static blur and the MSAA edge blend, as in 1.2.0.59's composite: its pass draws those two first, and
 *     the composite leaves them out when the pass has drawn.
 *   - Static blur: applied to every pixel, as 1.2.0.59 does to every pixel of an opaque surface (it differs only
 *     where nothing was drawn: the sky, which 1.2.0.59 blurs by depth of field instead).
 *   - With the mod's 2x MSAA (msaa/), G-buffer 2's alpha holds the 360's edge codes: the composite blends those
 *     pixels with their neighbour (1.2.0.59's own mask blend) and draws no static blur (c197.w, msaa_edge_blend).
 *
 * Scaling above 720p (s = screen height / 720)
 *   1.2.0.59 reads its taps per pixel at every resolution, so its blurs are about a pixel wide and fade as the
 *   resolution goes up. Scaled, each tap (at 720p one bilinear read: the average of a 2x2 texel box) is the average
 *   of the 2s x 2s texel box at s times its offset, read as up to 3 x 3 bilinear reads whose positions and weights
 *   are worked out here (exact up to s = 3, 2160p; above that the box is still covered, each read standing for more
 *   than 2 texels). At 720p scaled and per pixel are the same single read.
 *   - StaticBlurScale = 1: tap D scaled - the softness 1.2.0.59 has at 720p.
 *   - StippleFilterScale = 0: per pixel, as 1.2.0.59 (stipple dots are drawn per screen pixel at any resolution, so
 *     the per-pixel test catches them at any resolution).
 *   - StippleFilterScale = 1: the taps scaled, the test still on single pixels: about as many pixels as at 720p are
 *     replaced, by averages 720p pixels wide - detail finer than a 720p pixel looks smeared.
 *   - StippleFilterScale = 2: the taps scaled and the test as a 720p screen makes it: the brightness compared with
 *     the taps is the average of the s x s texels round the pixel - the 720p pixel it would be part of - not the
 *     pixel's own, so about as much of the picture is replaced as on the Xbox 360's 720p screen. The box moves with
 *     the pixel (no grid), so what is replaced blends into what is not.
 *   - DepthOfFieldScale = 1: the depth of field's taps scaled - the depth of field 1.2.0.59 has at 720p.
 *
 * Definition On or Off
 *   FusionFix (5.1.2 and newer) replaces the game's Definition option (PREF_DOF) with its own (MAIN.Definition): the
 *   menu changes FusionFix's setting and the game's stays as it was loaded, so neither the game's value (dofBlur.w,
 *   which 1.2.0.59 also forces to Off during cutscenes) nor its preference says what the menu shows. FusionFix
 *   hands its own setting to the shaders every frame (c223.z), and the mod's shader code asks that: the blur
 *   follows the menu, in cutscenes too, and a change applies at once.
 *
 * Depth of field (DepthOfField = 1)
 *   1.2.0.59's is drawn again, in FusionFix's depth of field pass in place of FusionFix's shader (passes.c; in the
 *   composite, as 1.2.0.59 has it, only when that pass does not draw), and FusionFix's own is not: the dofBlur the
 *   game hands the composite effect goes to the effect with x, y and z 0 - FusionFix's shader, where it still
 *   runs, then copies the picture unchanged - and to the mod's code whole, in c106. FusionFix's map menu blur
 *   (c221.z) still works: the mod's pass hands on FusionFix's blurred picture then, as FusionFix's does.
 *   - Distance: FusionFix's is kept - its log depth (c209), read from its copy of the depth from before the
 *     transparent objects (so the blur goes through windows), along the view ray when its volumetric fog is on.
 *   - Strength: the timecycle's as FusionFix leaves it - its menu's Depth of Field scales the timecycle's blur
 *     (Very High: as the timecycle has it; High, Medium, Low: 0.9, 0.8, 0.7; Off and Cutscenes Only: 0 - in
 *     cutscenes their own values).
 *   - Whether it is drawn follows that menu option too, as FusionFix's own pass does, not Definition: with any
 *     setting but Off. (FusionFix's test for Cutscenes Only, CCutsceneManager::IsRunning, is true at all times in
 *     5.1.2 and the dev builds - it tests the state's address, not the state - so its pass runs then too, with the
 *     timecycle's blur 0 outside cutscenes.)
 *   - The taps are read only where f^2 is not 0. When they are not the stipple smoothing's taps (the two scales
 *     differ), an outlier - replaced by the average of the stipple taps - is blended by f^2 with the depth of
 *     field's taps too, as 1.2.0.59's outlier is the average of its depth of field's taps.
 *   - Halo fix (DepthOfFieldHaloFix = 1, not 1.2.0.59): 1.2.0.59 blends a distant pixel with its taps even where
 *     they fall on a sharp object in front of it, so the object's colour spreads onto the blurred background round
 *     it (by a 720p pixel or two; by s times that when scaled). With the fix every read of a tap (up to 3 x 3 a
 *     tap) counts only as far as the place it is read from is blurred itself: by sat(f^2 there / f^2 of the pixel),
 *     taking the nearest of the texels the read covers (tools/build_definition.py: dof_tap_lines); the rest of the
 *     read is the pixel itself. A sharp object lends the background nothing, one blurred a little lends a little -
 *     as much as the background lends it, so an edge is blurred alike on both sides.
 *
 * FusionFix's menu options (Definition, Depth of Field) are read on the background thread every 250 ms; the render
 * thread only reads the answers.
 *
 * Settings ([Definition] in GTAIV.GraphicsRestore.ini, read once at start-up):
 *   Enabled              1: the changes below (they need the Definition folder's file)
 *                        0: none of them, the default. With [Msaa] on the composite's setup is still followed, and
 *                           the Definition folder's composite still drawn, for the MSAA edge blend alone: every
 *                           option below counts as 0, so the picture is FusionFix's but for that blend.
 *   StaticBlur           0: none, as the 360 (c197.z = 0)                    1: the static blur, as 1.2.0.59 on PC
 *   StaticBlurScale      1: as at 720p                                       0: per pixel, as 1.2.0.59
 *   StippleFilter        1: FusionFix's stipple filter alone (c196.z = 0), the default
 *                        0: the mod's stipple smoothing, as 1.2.0.59 (with Definition Off), drawn as a pass of its
 *                           own before the composite (passes.c); FusionFix's filter is never drawn
 *   StippleFilterScale   0: per pixel, as 1.2.0.59   1: taps as at 720p   2: and the test as at 720p, as the 360
 *   DepthOfField         1: 1.2.0.59's (FusionFix's menu switches it), drawn as a pass of its own before the
 *                           composite, in place of FusionFix's (passes.c)    0: FusionFix's (c107.x = c123.x = 0)
 *   DepthOfFieldScale    1: as at 720p                                       0: per pixel, as 1.2.0.59
 *   DepthOfFieldHaloFix  1: no halo round sharp objects (not 1.2.0.59)       0: as 1.2.0.59
 */
#include "definition.h"
#include "../core/d3d9.h"
#include "definition_files.h"
#include "../msaa/msaa.h"

#define DOFBLUR_SET_CALL  0x930391    /* composite setup: the effect variable set (436d70) of dofBlur */
#define EFFECT_VAR_SET    0x436d70
#define DEVICE            0x17ed8d8   /* pointer to the game's device wrapper (laid out as an IDirect3DDevice9) */
#define WRAPPER_REAL_DEVICE 0x11ac    /* in it: the Direct3D device behind it */
/* The blur's and the smoothing's constants, set as one run of registers, c143-c197:
     c143-c146  the 720p test's centre reads          c147       its control
     c150-c158  static blur: tap D, 9 reads           c160-c195  stipple smoothing: 4 taps of 9 reads each
     c196       the stipple smoothing's control       c197       the static blur's control
   (c148, c149 and c159 are not used and stay 0). The names below are indices into that run. */
#define FIRST_CONSTANT    143
#define N_CONSTANTS       55
#define CENTRE_READS      0           /* index of c143 */
#define CENTRE_CONTROL    4           /* c147: (720p test on, K >= 2, 0, 0) */
#define STATIC_READS      7           /* index of c150 */
#define STIPPLE_READS     17          /* index of c160 */
#define STIPPLE_CONTROL   53          /* c196: (K >= 2, K = 3, smoothing in the composite, smoothing in the pass) */
#define STATIC_CONTROL    54          /* c197: (K >= 2, K = 3, static blur on, MSAA edge blend 0 / 1 / 2) */
/* the depth of field's, set in three runs of registers no other shader reads: c106-c109, c114-c117, c121-c122 */
#define DOF_FIRST_A       106         /* c106: the game's dofBlur; c107: control; c108, c109: offset -1.5 */
#define DOF_FIRST_B       114         /* c114, c115: offset -0.5; c116, c117: offset 0.5 */
#define DOF_FIRST_C       121         /* c121, c122: offset 1.5; c123: the depth of field's pass; c124: halo fix */

static u8 g_static_blur, g_static_blur_scale, g_stipple_smoothing, g_stipple_smoothing_scale;
static u8 g_dof, g_dof_scale, g_dof_halo;

/* an option of [Definition] that is on or off */
static u8 read_option(const char *key, u8 fallback) {
    return GetPrivateProfileIntA("Definition", key, fallback, g_ini_path) != 0;
}

/* an option of [Definition] with levels 0 to 'highest' */
static u8 read_level(const char *key, u8 fallback, u8 highest) {
    u32 v = GetPrivateProfileIntA("Definition", key, fallback, g_ini_path);
    return v > highest ? highest : (u8)v;
}

int definition_enabled(void) {
    return read_option("Enabled", 0);
}

/* ---------------------------------------------------------------- the Definition folder's files
   Copied by the user into the game's update folder (the mod cannot load them itself); checked at start-up only. */
/* how many of the files are there as shipped; the first that is not, and the first that is (0: none) */
static u32 definition_files_in_place(const char **first_other, const char **first_in_place) {
    u32 count = 0;
    *first_other = *first_in_place = 0;
    for (u32 i = 0; i < N_DEFINITION_FILES; i++) {
        u32 size, hash;
        if (update_file(g_definition_files[i].path, &size, &hash) && mod_file_is(&g_definition_files[i], size, hash)) {
            count++;
            if (!*first_in_place) *first_in_place = g_definition_files[i].path;
        } else if (!*first_other) {
            *first_other = g_definition_files[i].path;
        }
    }
    return count;
}

static u8 g_files_ok;                                 /* the Definition folder's files are in place */
static u8 g_installed;                                /* the composite's setup is hooked */
static u8 g_edge_only;                                /* Enabled = 0 with [Msaa] on: for the MSAA edge blend alone */

/* 1 when the composite draws the Definition folder's block (MSAA's edge blend is part of it) */
int definition_composite_ready(void) {
    return g_installed && g_files_ok;
}

/* sets g_files_ok and logs what the user has to copy (enabled) or to put back (not enabled) */
static void check_definition_files(int enabled) {
    const char *other, *in_place;
    u32 n = definition_files_in_place(&other, &in_place);
    g_files_ok = n == N_DEFINITION_FILES;
    if (enabled && n == N_DEFINITION_FILES) {
        log_text("the files of the mod's Definition folder are in the game's update folder\r\n");
    } else if (enabled) {
        log_text("the mod's Definition folder: update\\");
        log_text(other);
        log_text(" is missing from the game's update folder or another version - copy the Msaa or the Definition "
                 "folder's update folder into the game folder (both have it); without it ");
        log_text(g_edge_only ? "there is no MSAA\r\n" : "Definition stays FusionFix's\r\n");
    } else if (n) {
        log_text("the mod's Definition folder: update\\");
        log_text(in_place);
        log_text(" is still in the game's update folder - put FusionFix's own back (from its download): without "
                 "the mod setting its constants that shader is not meant to run\r\n");
    }
}

void definition_off(void) {
    log_text("Enabled = 0: Definition is left as it is - FusionFix's own\r\n");
    check_definition_files(0);
}

/* ---------------------------------------------------------------- the taps' boxes, as bilinear reads */
typedef struct {
    float pos[3], weight[3];                          /* texels from the pixel's centre; weights add up to 1 */
    u32 n;
} axis_reads;

static int floor_int(float v) {
    int i = (int)v;
    return (float)i > v ? i - 1 : i;
}

/* The box of width 2s centred at offset * s along one axis: the share of each texel inside it, then the texels in
   pairs, each pair one bilinear read between them (a read at k + f is (1 - f) * texel k + f * texel k + 1). */
static void axis_box(float offset, float s, u32 max_reads, axis_reads *r) {
    float centre = offset * s, lo = centre - s, hi = centre + s;
    int first = floor_int(lo + 0.5f), last = -floor_int(0.5f - hi);
    float share[16];
    int texel[16];
    u32 n = 0;
    for (int k = first; k <= last && n < 16; k++) {
        float a = lo > k - 0.5f ? lo : k - 0.5f, b = hi < k + 0.5f ? hi : k + 0.5f;
        if (b - a > 1e-4f) {
            texel[n] = k;
            share[n] = b - a;
            n++;
        }
    }
    float total = 0;
    for (u32 i = 0; i < n; i++) total += share[i];
    if (n <= 2 * max_reads) {                         /* exact: pairs of texels */
        r->n = 0;
        for (u32 i = 0; i < n; i += 2) {
            if (i + 1 < n) {
                float w = share[i] + share[i + 1];
                r->pos[r->n] = texel[i] + share[i + 1] / w;
                r->weight[r->n] = w / total;
            } else {
                r->pos[r->n] = (float)texel[i];
                r->weight[r->n] = share[i] / total;
            }
            r->n++;
        }
    } else {                                          /* above 2160p: max_reads groups, each read at its centre */
        r->n = max_reads;
        for (u32 g = 0; g < max_reads; g++) {
            u32 from = g * n / max_reads, to = (g + 1) * n / max_reads;
            float w = 0, at = 0;
            for (u32 i = from; i < to; i++) {
                w += share[i];
                at += share[i] * texel[i];
            }
            r->pos[g] = at / w;
            r->weight[g] = w / total;
        }
    }
}

/* the constants for screen height h, from c150: a tap's reads are (x, y, weight, 0) per slot; a control is
   (K >= 2, K = 3, on, 0), K the reads per axis of its taps */
static float g_constants[N_CONSTANTS][4];
static u32 g_static_k, g_stipple_k;

static const float g_tap[4][2] = {{-0.5f, -1.5f}, {1.5f, -0.5f}, {0.5f, 1.5f}, {-1.5f, 0.5f}};   /* 1.2.0.59's */

/* the 9 read slots of tap t, spread by s, from constant index 'first'; returns K */
static u32 tap_reads(u32 t, float s, u32 first) {
    static const u8 slot_xy[9][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 2}, {1, 2}, {2, 0}, {2, 1}, {2, 2}};
    axis_reads x, y;
    axis_box(g_tap[t][0], s, 3, &x);
    axis_box(g_tap[t][1], s, 3, &y);
    for (u32 slot = 0; slot < 9; slot++) {
        u32 i = slot_xy[slot][0], j = slot_xy[slot][1];
        if (i >= x.n || j >= y.n) continue;           /* weight 0 */
        float *c = g_constants[first + slot];
        c[0] = x.pos[i];
        c[1] = y.pos[j];
        c[2] = x.weight[i] * y.weight[j];
    }
    return x.n > y.n ? x.n : y.n;
}

/* a control register: (K >= 2, K = 3, on, 0) */
static void control(u32 index, u32 k, u8 on) {
    g_constants[index][0] = k >= 2 ? 1.0f : 0.0f;
    g_constants[index][1] = k >= 3 ? 1.0f : 0.0f;
    g_constants[index][2] = on ? 1.0f : 0.0f;
}

/* s for screen height h: how far the taps of an option are spread - h / 720 when it is scaled, 1 when not */
static float spread(u8 scaled, u32 h) {
    float s = scaled ? (float)h / 720.0f : 1.0f;
    return s > 7.0f ? 7.0f : s;                       /* 5040p: as far as the 16 texels of axis_box reach */
}

/* the 720p test: the average of the box s texels wide round the pixel - the 720p pixel it would be part of - as up
   to 2 x 2 reads, from c143; returns K */
static u32 g_centre_k;
static u32 centre_reads(float s) {
    static const u8 slot_xy[4][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}};
    axis_reads x;
    axis_box(0.0f, s * 0.5f, 2, &x);                  /* the same along both axes */
    for (u32 slot = 0; slot < 4; slot++) {
        u32 i = slot_xy[slot][0], j = slot_xy[slot][1];
        if (i >= x.n || j >= x.n) continue;           /* weight 0 */
        float *c = g_constants[CENTRE_READS + slot];
        c[0] = x.pos[i];
        c[1] = x.pos[j];
        c[2] = x.weight[i] * x.weight[j];
    }
    return x.n;
}

/* The depth of field's taps, read separably: for each of the 4 offsets along an axis (-1.5, -0.5, 0.5, 1.5) its reads
   (positions, weights: two registers); a tap reads every pair of its x offset's and its y offset's reads. */
static float g_dof_a[4][4], g_dof_b[4][4], g_dof_c[4][4];   /* c106-c109, c114-c117, c121-c124 */
#define DOF_BLUR    g_dof_a[0]                        /* c106: the game's dofBlur */
#define DOF_CONTROL g_dof_a[1]                        /* c107: (on in the composite, K >= 2, K = 3, taps differ) */
#define DOF_PASS    g_dof_c[2]                        /* c123: (on in its own pass, edge blend there, static blur) */
#define DOF_HALO    g_dof_c[3]                        /* c124: (halo fix on, 1, 31/64, -31/64) */
static u32 g_dof_k;

/* the reads of one offset along an axis, into its two registers (3 positions, 3 weights) */
static void dof_axis(float offset, float s, float *pos, float *weight) {
    axis_reads r;
    axis_box(offset, s, 3, &r);
    for (u32 i = 0; i < 3; i++) {
        pos[i] = i < r.n ? r.pos[i] : 0.0f;
        weight[i] = i < r.n ? r.weight[i] : 0.0f;
    }
    if (r.n > g_dof_k) g_dof_k = r.n;
}

/* the depth of field's constants for screen height h (but c106 and c107.x, which are set per frame) */
static void work_out_dof(u32 h) {
    float s = spread(g_dof_scale, h);
    g_dof_k = 1;
    memset(&g_dof_a[1], 0, sizeof g_dof_a - sizeof DOF_BLUR);     /* c106 (dofBlur) is the game's, per frame */
    memset(g_dof_b, 0, sizeof g_dof_b);
    memset(g_dof_c, 0, sizeof g_dof_c);
    dof_axis(-1.5f, s, g_dof_a[2], g_dof_a[3]);
    dof_axis(-0.5f, s, g_dof_b[0], g_dof_b[1]);
    dof_axis(0.5f, s, g_dof_b[2], g_dof_b[3]);
    dof_axis(1.5f, s, g_dof_c[0], g_dof_c[1]);
    DOF_HALO[0] = g_dof_halo ? 1.0f : 0.0f;           /* the halo fix: a read counts by */
    DOF_HALO[1] = 1.0f;                               /* 1 * the blur where it is read from / the pixel's blur, */
    DOF_HALO[2] = 31.0f / 64.0f;                      /* its distance the nearest of the texels it covers: read */
    DOF_HALO[3] = -31.0f / 64.0f;                     /* this many texels from it, along both axes */
    DOF_CONTROL[0] = 0.0f;                            /* per frame: FusionFix's menu (definition_before_composite) */
    DOF_CONTROL[1] = g_dof_k >= 2 ? 1.0f : 0.0f;
    DOF_CONTROL[2] = g_dof_k >= 3 ? 1.0f : 0.0f;
    /* the taps differ: outliers too */
    DOF_CONTROL[3] = g_dof_scale != (g_stipple_smoothing_scale != 0) ? 1.0f : 0.0f;
}

/* every constant for screen height h (but those set per frame, in definition_before_composite) */
static void work_out_reads(u32 h) {
    memset(g_constants, 0, sizeof g_constants);
    if (g_stipple_smoothing_scale == 2) {
        g_centre_k = centre_reads(spread(1, h));
        g_constants[CENTRE_CONTROL][0] = 1.0f;
        g_constants[CENTRE_CONTROL][1] = g_centre_k >= 2 ? 1.0f : 0.0f;
    }
    g_static_k = tap_reads(3, spread(g_static_blur_scale, h), STATIC_READS);   /* tap D */
    g_stipple_k = 1;
    for (u32 t = 0; t < 4; t++) {
        u32 k = tap_reads(t, spread(g_stipple_smoothing_scale != 0, h), STIPPLE_READS + 9 * t);
        if (k > g_stipple_k) g_stipple_k = k;
    }
    control(STATIC_CONTROL, g_static_k, g_static_blur);
    control(STIPPLE_CONTROL, g_stipple_k, g_stipple_smoothing);
    work_out_dof(h);
}

static void log_scale(u32 h) {
    u32 scale = (h * 100 + 360) / 720;
    log_dec(scale / 100);
    log_text(scale % 100 < 10 ? ".0" : ".");
    log_dec(scale % 100);
}

static void log_spread(const char *what, u8 on, u8 scaled, u32 k, u32 h) {
    log_text(what);
    if (!on) {
        log_text(" off");
    } else if (scaled == 2) {
        log_text(" scaled x");
        log_scale(h);
        log_text(", tested as at 720p (");
        log_dec(k * k);
        log_text(" reads per tap, ");
        log_dec(g_centre_k * g_centre_k);
        log_text(" for the test)");
    } else if (!scaled || k == 1) {
        log_text(" per pixel, as 1.2.0.59 (1 read per tap)");
    } else {
        log_text(" scaled x");
        log_scale(h);
        log_text(" (");
        log_dec(k * k);
        log_text(" reads per tap)");
    }
}

/* ---------------------------------------------------------------- right before the composite (render thread) */
typedef u32 (__attribute__((thiscall)) *fn_target_size)(void *);
static volatile u8 g_composites_seen;                 /* the game runs: the background check may start */

/* ---------------------------------------------------------------- FusionFix's stipple filter
   FusionFix's own stipple filter (a pass of its own before the composite, [SRF] StippleFilter, on by default) smooths
   stipple a second time on top of 1.2.0.59's. With StippleFilter = 0 FusionFix's filter is never drawn, whatever the
   menu's Definition is (so with Definition On, when 1.2.0.59's smoothing is not drawn, nothing smooths the stipple:
   the mod's is the only stipple filter then). Its pass is kept running, though, while the mod draws its own
   smoothing in it (passes.c), and turned off when it does not. FusionFix reads
   [SRF] StippleFilter once, into a flag of its post-processing object (PostFxResources.useStippleFilter), which its
   post-processing (in the composite's draw, after the mod's call at 930391) asks every frame; the mod sets that flag
   there. It is found in FusionFix's code (5.1.2 and newer alike): the function reading "StippleFilter" stores the
   value with "setne al; mov [edi + offset], al", edi being the object it is called for, and that function is called
   once, with "mov ecx, object". The flag must be 0 or 1, in FusionFix's data, and read by "cmp byte ptr [flag], 0"
   in FusionFix's code; if anything differs the mod leaves FusionFix's filter alone and the log says so.
   Only the flag in memory is changed, never FusionFix's setting. */
static u8 *g_ff_filter;                               /* FusionFix's flag, or 0 */
static volatile i32 g_menu_definition = 1;            /* FusionFix's Definition (its menu's): its default until it is
                                                         read on the background thread (below) */

typedef struct {
    u8 *start;
    u32 size;
} ff_section;

/* a section of FusionFix's module (".text", ".data", ...) by its name in the PE header's section table */
static int ff_find_section(const char *name, ff_section *out) {
    const u8 *m = (const u8 *)g_ff_module;
    const u8 *nt = m + *(const u32 *)(m + 0x3c);      /* the PE header */
    u32 count = *(const u16 *)(nt + 6);               /* NumberOfSections */
    u32 opt = *(const u16 *)(nt + 20);                /* SizeOfOptionalHeader: the section table follows it */
    const u8 *sec = nt + 24 + opt;
    for (u32 i = 0; i < count; i++, sec += 40) {      /* 40 bytes a section: its name is the first 8 */
        u32 k = 0;
        while (k < 8 && name[k] && sec[k] == (u8)name[k]) k++;
        if (k < 8 && !name[k] && !sec[k]) {
            out->start = (u8 *)m + *(const u32 *)(sec + 12);   /* VirtualAddress */
            out->size = *(const u32 *)(sec + 8);               /* VirtualSize */
            return 1;
        }
    }
    return 0;
}

/* 1 if the n bytes at p are those of pat */
static int bytes_at(const u8 *p, const u8 *pat, u32 n) {
    for (u32 i = 0; i < n; i++)
        if (p[i] != pat[i]) return 0;
    return 1;
}

/* FusionFix's flag, found as described above; 0 unless every step finds exactly what it expects */
u8 *find_ff_filter(void) {
    ff_section text, data, rdata;
    if (!ff_find_section(".text", &text) || !ff_find_section(".data", &data) || !ff_find_section(".rdata", &rdata))
        return 0;
    /* 1. the text "StippleFilter" in FusionFix's constants: once */
    static const u8 name[] = "\0StippleFilter";       /* with the 0 before it and the one after it */
    u8 *str = 0;
    u32 found = 0;
    for (u8 *p = rdata.start; p + sizeof name <= rdata.start + rdata.size; p++)
        if (*p == 0 && bytes_at(p, name, sizeof name)) {
            str = p + 1;
            found++;
        }
    if (found != 1) return 0;
    /* 2. the code that uses it, once: mov dword ptr [eax], text; mov dword ptr [eax + 4], 13 (a string_view of
          the name, its length 13, for the settings reader) */
    u8 ref[13] = {0xc7, 0x00, 0, 0, 0, 0, 0xc7, 0x40, 0x04, 0x0d, 0x00, 0x00, 0x00};
    *(u32 *)(ref + 2) = (u32)str;
    u8 *use = 0;
    found = 0;
    for (u8 *p = text.start; p + 13 <= text.start + text.size; p++)
        if (*p == 0xc7 && bytes_at(p, ref, 13)) {
            use = p;
            found++;
        }
    if (found != 1) return 0;
    /* 3. where the value read is stored, soon after: setne al, then mov byte ptr [edi + offset], al */
    u8 *store = 0;
    for (u8 *p = use + 13; p < use + 80 && !store; p++)
        if (p[0] == 0x0f && p[1] == 0x95 && p[2] == 0xc0)
            for (u8 *q = p + 3; q < p + 19 && !store; q++)
                if (q[0] == 0x88 && q[1] == 0x87) store = q;
    if (!store) return 0;
    i32 offset = *(i32 *)(store + 2);
    /* 4. the start of that function, before it: int3 padding, then push ebp; mov ebp, esp - and edi must be
          the object it is called for (mov edi, ecx near its start) */
    u8 *fn = use;
    while (fn > use - 4096 && !(fn[-1] == 0xcc && fn[0] == 0x55 && fn[1] == 0x8b && fn[2] == 0xec)) fn--;
    if (fn <= use - 4096) return 0;
    int this_in_edi = 0;
    for (u8 *p = fn; p < fn + 64; p++)
        if (p[0] == 0x8b && p[1] == 0xf9) this_in_edi = 1;    /* mov edi, ecx */
    if (!this_in_edi) return 0;
    /* 5. the one call of that function, which names the object: mov ecx, object; call fn */
    u32 object = 0;
    found = 0;
    for (u8 *p = text.start; p + 10 <= text.start + text.size; p++)
        if (p[0] == 0xb9 && p[5] == 0xe8 && (u32)(p + 10) + *(i32 *)(p + 6) == (u32)fn) {
            object = *(u32 *)(p + 1);
            found++;
        }
    if (found != 1) return 0;
    /* 6. the flag: in FusionFix's data, 0 or 1, and read somewhere by cmp byte ptr [flag], 0 */
    u8 *flag = (u8 *)(object + (u32)offset);
    if (flag < data.start || flag >= data.start + data.size || *flag > 1) return 0;
    u8 read[7] = {0x80, 0x3d, 0, 0, 0, 0, 0x00};
    *(u32 *)(read + 2) = (u32)flag;
    for (u8 *p = text.start; p + 7 <= text.start + text.size; p++)
        if (*p == 0x80 && bytes_at(p, read, 7)) return flag;
    return 0;
}

/* render thread, every frame before FusionFix's post-processing: its flag as the mod needs it - on while the mod's
   smoothing is drawn in FusionFix's filter pass (passes.c: the pass has to run; what it draws is the mod's
   shader, never FusionFix's filter), off otherwise. FusionFix sets the flag only when it reads its settings, so this
   writes once, and again after each such read or when the pass is given up. */
static void apply_ff_filter(u8 pass_in_use) {
    static u8 logged = 0xff;
    if (*(volatile u8 *)g_ff_filter != pass_in_use) *(volatile u8 *)g_ff_filter = pass_in_use;
    if (logged != pass_in_use) {
        logged = pass_in_use;
        log_text(pass_in_use ? "FusionFix's stipple filter: its pass is kept running for the mod's smoothing, which "
                               "is drawn in its place (StippleFilter = 0)\r\n"
                             : "FusionFix's stipple filter: turned off (StippleFilter = 0)\r\n");
        log_flush();
    }
}

/* the dofBlur the game hands the composite effect: kept for the mod's composite (c106); with DepthOfField = 1
   FusionFix's pass gets it with no blur (x, y, z 0; w, the game's Definition, as it was) */
static float g_dof_zero[4];
/* FusionFix's Depth of Field menu: 0 Off .. 5, 0xff not known yet */
static volatile u8 g_ff_dof = 0xff;

/* the composite's size, when it is new: every constant worked out for it, and a line in the log */
static void note_composite_size(u32 w, u32 h) {
    static u32 width, height;
    if (h == height && w == width) return;
    width = w;
    height = h;
    work_out_reads(h);
    log_text("composite ");
    log_dec(w);
    log_text("x");
    log_dec(h);
    if (g_edge_only) {
        log_text(": FusionFix's, with the MSAA edge blend ([Definition] Enabled = 0)");
    } else {
        log_spread(": static blur", g_static_blur, g_static_blur_scale, g_static_k, h);
        log_spread(", stipple smoothing", g_stipple_smoothing, g_stipple_smoothing_scale, g_stipple_k, h);
        log_spread(", depth of field", g_dof, g_dof_scale, g_dof_k, h);
    }
    log_text("\r\n");
    log_flush();
}

/* Every frame, at the composite's setup (render thread): what is drawn this frame and where - in the composite or
   in one of the mod's passes before it (passes.c) - and the constants for it. A pass that is in use takes its part
   over from the composite once it has drawn a frame; until then, and whenever it did not draw the frame before,
   the composite draws that part itself. */
__attribute__((used)) void definition_before_composite(void *postfx, const float **dof_blur) {
    void *scene = *(void **)((u8 *)postfx + 0xc);     /* what the composite reads: its TexelSize is 1 / its size */
    u32 h = ((fn_target_size)VT(scene, 9))(scene);    /* grcRenderTarget +0x24: height */
    u32 w = ((fn_target_size)VT(scene, 8))(scene);    /* +0x20: width */
    note_composite_size(w, h);
    const float *blur = *dof_blur;
    memcpy(DOF_BLUR, blur, sizeof DOF_BLUR);
    if (g_dof) {
        g_dof_zero[3] = blur[3];
        *dof_blur = g_dof_zero;                       /* the set copies it into the effect at once */
    }
    void *device = *(void **)CE(DEVICE);
    void *real = *(void **)((u8 *)device + WRAPPER_REAL_DEVICE);

    /* the 2x MSAA edge blend: on when this frame's G-buffer was drawn with MSAA and resolved (its edge codes are in
       G-buffer 2's alpha); then without the static blur (the 360 has none: G-buffer 2's alpha is 0 on any pixel
       that is not an edge). 1: whatever Definition is; 2: only with Definition Off (the shader asks c223.z) */
    int edge = msaa_edge_blend();
    float edge_blend = (float)edge;
    float static_blur = !edge && g_static_blur ? 1.0f : 0.0f;

    /* the stipple smoothing: in a pass of its own when FusionFix's filter pass draws it (c196.w), in the composite
       (c196.z) for a frame after one the pass did not draw, and always when there is no pass */
    int stipple_pass = 0, definition_off = 0;
    if (g_stipple_smoothing && g_files_ok) {          /* (without the Definition folder's file: no smoothing at all) */
        definition_off = g_composites_seen && g_menu_definition == 0;   /* known to be Off */
        stipple_pass = real ? stipple_pass_frame(real, definition_off) : 0;
        g_constants[STIPPLE_CONTROL][2] = stipple_pass == 2 ? 0.0f : 1.0f;
        g_constants[STIPPLE_CONTROL][3] = stipple_pass ? 1.0f : 0.0f;
    }

    /* the depth of field, switched by FusionFix's menu (until that is known: its default, Cutscenes Only): in a pass
       of its own when FusionFix's depth of field pass draws it (c123.x), in the composite (c107.x) for a frame after
       one the pass did not draw, and always when there is no pass. FusionFix's pass runs with any setting of its
       menu but Off. */
    u8 ff_dof = g_ff_dof;
    int dof_on = g_dof && ff_dof != 0;
    int dof_pass = g_dof && real ? dof_pass_frame(real, ff_dof != 0 && ff_dof != 0xff) : 0;
    int in_pass = dof_on && dof_pass;                 /* the pass is to draw it */
    int pass_drew = dof_on && dof_pass == 2;          /* and drew the last frame: the composite leaves it out */
    DOF_CONTROL[0] = dof_on && !pass_drew ? 1.0f : 0.0f;
    DOF_PASS[0] = in_pass ? 1.0f : 0.0f;
    /* The depth of field comes after the MSAA edge blend and the static blur, so its pass draws those two as well,
       in front of it (c123.y and .z, as the composite's c197.w and .z), and the composite leaves them out too. */
    DOF_PASS[1] = in_pass ? edge_blend : 0.0f;
    DOF_PASS[2] = in_pass ? static_blur : 0.0f;
    g_constants[STATIC_CONTROL][3] = pass_drew ? 0.0f : edge_blend;
    g_constants[STATIC_CONTROL][2] = pass_drew ? 0.0f : static_blur;

    dev_set_pixel_shader_constant_f(device, FIRST_CONSTANT, &g_constants[0][0], N_CONSTANTS);
    dev_set_pixel_shader_constant_f(device, DOF_FIRST_A, &g_dof_a[0][0], 4);
    dev_set_pixel_shader_constant_f(device, DOF_FIRST_B, &g_dof_b[0][0], 4);
    dev_set_pixel_shader_constant_f(device, DOF_FIRST_C, &g_dof_c[0][0], 4);
    /* FusionFix's pass runs for the mod's shader only: until its filter's shader has been found (to be replaced), it
       runs just while there is something to smooth (Definition Off), and the pass is given up if the shader is not
       found then */
    if (g_ff_filter) apply_ff_filter(stipple_pass != 0 && (definition_off || stipple_pass_found()));
    if (!g_composites_seen) {
        g_composites_seen = 1;
        background_start();                           /* for FusionFix's settings in the log */
    }
}

/* in place of the call to the effect variable set at 930391: our constants, then the set itself, with every register
   and the stack as the game left them (edi is the composite's object; the set's arguments are on the stack: the
   effect's instance data, the variable, the value - the game's dofBlur, on its stack - its size, count and type).
   The value's argument is handed over by address: with DepthOfField = 1 it is pointed at g_dof_zero. */
u32 g_effect_var_set;
__attribute__((naked, used)) static void dofblur_set_thunk(void) {
    __asm__ volatile("pushal\n\t"
                     "leal 44(%esp), %eax\n\t"      /* 32 (pushal) + 12: the value's argument */
                     "pushl %eax\n\t"
                     "pushl %edi\n\t"
                     "calll _definition_before_composite\n\t"
                     "addl $8, %esp\n\t"
                     "popal\n\t"
                     "jmpl *_g_effect_var_set");
}

/* ---------------------------------------------------------------- FusionFix's settings (background thread)
   Its menu's Definition (MAIN.Definition: the shaders read it from FusionFix every frame, c223.z) is asked here for
   the log and for the stipple smoothing's pass (which only has something to draw with Definition Off); its Depth of
   Field (MISC.DepthOfField) switches the mod's depth of field. Both every 250 ms, on the background thread: newer
   versions answer through ASI Settings, which may wait for FusionFix's settings lock; 5.x keeps its menu's options
   in its settings file (<FusionFix name>.cfg, written on every change), read when it has changed (its .ini only
   holds its defaults for them). */
static i32 g_menu_dof = 1;                            /* FusionFix's default until it is read */

static void read_ff_menu(void) {
    if (g_ff_newer) {
        g_menu_definition = ff_setting("MAIN.Definition", 1);
        g_menu_dof = ff_setting("MISC.DepthOfField", 1);
        return;
    }
    static file_stamp stamp;
    if (!g_ff_cfg_path[0]) {
        ff_find_cfg();
        if (!g_ff_cfg_path[0]) return;                /* not made yet: FusionFix's defaults */
    }
    if (!file_changed(g_ff_cfg_path, &stamp)) return;
    g_menu_definition = (i32)GetPrivateProfileIntA("MAIN", "Definition", 1, g_ff_cfg_path);
    g_menu_dof = (i32)GetPrivateProfileIntA("MISC", "DepthOfField", 1, g_ff_cfg_path);
}

static const char *const g_dof_names[6] = {"Off", "Cutscenes Only", "Low", "Medium", "High", "Very High"};

void definition_background(void) {
    static u8 checked;
    if (!g_composites_seen || g_edge_only) return;    /* edge blend alone: nothing of FusionFix's menu is needed */
    read_ff_menu();
    if (g_dof) {
        i32 v = g_menu_dof;
        u8 now = v < 0 ? 0 : v > 5 ? 5 : (u8)v;
        if (now != g_ff_dof) {
            g_ff_dof = now;
            log_text("FusionFix's Depth of Field: ");
            log_text(g_dof_names[now]);
            log_text(now == 0   ? " - no depth of field\r\n"
                     : now == 1 ? " - 1.2.0.59's depth of field, in cutscenes (the timecycle's blur is 0 outside "
                                  "them)\r\n"
                     : now == 5 ? " - 1.2.0.59's depth of field, at the timecycle's strength (as 1.2.0.59)\r\n"
                                : " - 1.2.0.59's depth of field, weaker than the timecycle's (FusionFix's "
                                  "70-90%)\r\n");
            log_flush();
        }
    }
    if (checked) return;
    checked = 1;
    if (!g_ff_newer) {
        log_text("FusionFix's menu options: ");
        log_text(g_ff_cfg_path[0] ? g_ff_cfg_path : "its defaults (its settings file was not found)");
        log_text("\r\n");
    }
    log_text(g_menu_definition
                 ? "FusionFix's Definition (the menu's) is On at start: no Definition Off blur until it is Off\r\n"
                 : "FusionFix's Definition (the menu's) is Off at start: the Definition Off blur is drawn\r\n");
    log_flush();
}

/* ---------------------------------------------------------------- start-up */
static const u8 g_dofblur_set_code[] = {
    0xff, 0xb7, 0xa4, 0x02, 0x00, 0x00,               /* push [edi+0x2a4]   (the dofBlur variable) */
    0x8d, 0x41, 0x14,                                 /* lea eax, [ecx+0x14] */
    0x8b, 0x49, 0x18,                                 /* mov ecx, [ecx+0x18] */
    0x50,                                             /* push eax */
};

int definition_init(void) {
    g_edge_only = !definition_enabled();
    if (g_edge_only) {                                /* every option 0: FusionFix's picture, but for the edge blend */
        log_text("Enabled = 0: Definition and the depth of field are left as they are - FusionFix's own; the "
                 "Definition folder's composite is used for the MSAA edge blend alone\r\n");
        check_definition_files(1);
        if (!expect_code(DOFBLUR_SET_CALL - sizeof g_dofblur_set_code, g_dofblur_set_code,
                         sizeof g_dofblur_set_code, "composite dofBlur set") ||
            !calls_to(DOFBLUR_SET_CALL, EFFECT_VAR_SET)) {
            log_text("definition: the composite's setup is not as expected (another version or another mod)\r\n");
            return 0;
        }
        if (!g_files_ok) return 0;
        g_effect_var_set = CE(EFFECT_VAR_SET);
        work_out_reads(720);
        patch_call(DOFBLUR_SET_CALL, (void *)dofblur_set_thunk);
        log_text("definition: the composite's setup is followed for the MSAA edge blend\r\n");
        g_installed = 1;
        return 1;
    }
    g_static_blur = read_option("StaticBlur", 0);
    g_static_blur_scale = read_option("StaticBlurScale", 1);
    /* 0: the mod's stipple smoothing; 1: FusionFix's filter */
    g_stipple_smoothing = !read_option("StippleFilter", 1);
    g_stipple_smoothing_scale = read_level("StippleFilterScale", 0, 2);
    g_dof = read_option("DepthOfField", 1);
    g_dof_scale = read_option("DepthOfFieldScale", 1);
    g_dof_halo = read_option("DepthOfFieldHaloFix", 1);
    log_text("StaticBlur = ");
    log_dec(g_static_blur);
    log_text(", StaticBlurScale = ");
    log_dec(g_static_blur_scale);
    log_text(", StippleFilter = ");
    log_dec(!g_stipple_smoothing);
    log_text(", StippleFilterScale = ");
    log_dec(g_stipple_smoothing_scale);
    log_text(", DepthOfField = ");
    log_dec(g_dof);
    log_text(", DepthOfFieldScale = ");
    log_dec(g_dof_scale);
    log_text(", DepthOfFieldHaloFix = ");
    log_dec(g_dof_halo);
    log_text(!g_static_blur && !g_stipple_smoothing && !g_dof ? " - nothing to do: FusionFix's composite as it is\r\n"
                                                           : "\r\n");
    check_definition_files(1);
    if (!g_files_ok) g_dof = 0;                       /* FusionFix's composite: its depth of field is left alone */
    if (!expect_code(DOFBLUR_SET_CALL - sizeof g_dofblur_set_code, g_dofblur_set_code, sizeof g_dofblur_set_code,
                     "composite dofBlur set") ||
        !calls_to(DOFBLUR_SET_CALL, EFFECT_VAR_SET)) {
        log_text("definition: the composite's setup is not as expected (another version or another mod)\r\n");
        return 0;
    }
    g_effect_var_set = CE(EFFECT_VAR_SET);
    work_out_reads(720);                              /* until the first composite tells the size */
    if (g_stipple_smoothing && g_files_ok) {
        g_ff_filter = find_ff_filter();
        if (g_ff_filter) {
            log_text("FusionFix's stipple filter: its switch found (FusionFix + ");
            log_hex((u32)g_ff_filter - (u32)g_ff_module);
            log_text(") - FusionFix's filter is not drawn\r\n");
        } else {
            log_text("FusionFix's stipple filter: its switch was not found (another FusionFix version?) - its pass is "
                     "left as FusionFix's settings say; where it runs, the mod's smoothing is drawn in its place\r\n");
        }
    }
    if (g_dof)
        log_text("depth of field: 1.2.0.59's, switched and scaled by FusionFix's Depth of Field menu (Very High: the "
                 "timecycle's strength, as 1.2.0.59); FusionFix's own pass is handed no blur\r\n");
    patch_call(DOFBLUR_SET_CALL, (void *)dofblur_set_thunk);
    log_text("definition: installed\r\n");
    g_installed = 1;
    return 1;
}
