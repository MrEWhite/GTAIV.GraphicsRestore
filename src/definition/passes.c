/*
 * GTAIV.GraphicsRestore - definition: the stipple smoothing and the depth of field as passes of their own.
 *
 * 1.2.0.59 smooths the stipple and blurs by depth of field in its final composite, and so the samples its motion
 * blur takes along the movement are of the picture before both: the dots come back and the blur goes while the
 * picture moves (FusionFix's motion blur, which grows with the frame rate, shows it far more than 1.2.0.59's).
 * FusionFix's own stipple filter and depth of field are passes of their own before the composite (its
 * post-processing, in the composite's draw: for each it sets a pixel shader, draws the scene into a second target
 * and hands that on), so everything after them - the composite and its motion blur - reads their result.
 * The mod's are drawn the same way, in FusionFix's passes, in place of FusionFix's shaders:
 *   the stipple smoothing (StippleFilter = 0)   in its stipple filter pass, in place of its stipple_filter
 *   the depth of field (DepthOfField = 1)       in its depth of field pass, in place of its dof_coc
 * The mod stands in front of the device's SetPixelShader, and when the shader being set is one of those two it sets
 * its own (stipple_pass_code.h, dof_pass_code.h, made by tools/build_definition.py --pass and --dof-pass: the
 * composite's very code, on the composite's constants, switched by c196.w and c123.x). The depth of field's pass
 * also draws what comes before the depth of field in the composite, the MSAA edge blend and the static blur
 * (c123.y, c123.z), so that the order stays the composite's.
 *
 * FusionFix's shaders are known by their code: ps_3_0 programs of fewer than 512 tokens whose only constants are
 *   stipple_filter   c1 = (0, 0.2125, 0.7154, 0.0721), c2 = (0.25, 1, 0.5, 0), c4 = (-0.5, -1.5, 1.5, 0.5)
 *   dof_coc          those three and c5 = (1e-6, 0, 0, 0)
 * (5.1.2 and the dev builds assemble both from the same text). A shader is looked at once, and only among the
 * first shaders set after the composite's setup, where FusionFix's post-processing runs (its stipple filter is the
 * first pass there, after a temporal anti-aliasing resolve in the dev builds; its depth of field's three passes
 * follow); the mod keeps a reference to the ones it found, so their addresses stay those shaders' for as long as
 * they are compared. Once they are found, a frame costs two compares for each shader set.
 *
 * The composite still does a part itself whenever its pass did not draw the frame before (definition.c: c196.z,
 * c107.x), so nothing is lost when FusionFix leaves a pass out; and when a pass never draws though it should
 * (FusionFix's shader was not known, or its pass does not run) the mod gives that pass up for good and says so:
 * then that part is as without the pass.
 */
#include "definition.h"
#include "../core/d3d9.h"
#include "stipple_pass_code.h"
#include "dof_pass_code.h"

#define WINDOW        16                              /* shaders looked at after each composite setup */
#define NOT_IT_SLOTS  32                              /* shaders known to be neither */
#define GIVE_UP_AFTER 120                             /* frames in which a pass should have drawn and did not */

/* shader code, as Direct3D 9 stores it: a version token, then instructions (opcode in the low 16 bits, the number
   of tokens that follow in bits 24-27; a comment has its length in bits 16-30 instead), then an end token */
#define PS_3_0        0xffff0300u
#define OP_DEFB       0x2fu
#define OP_DEFI       0x30u
#define OP_DEF        0x51u                           /* def cN, x, y, z, w: the register, then four floats */
#define OP_COMMENT    0xfffeu
#define OP_END        0xffffu
#define MAX_TOKENS    512                             /* FusionFix's stipple filter has 180, its dof_coc 162 */

/* one of the two passes */
typedef struct {
    const u32 *code;                                  /* the mod's shader for it */
    const char *drawn, *not_found;                    /* its log lines */
    void *ours;                                       /* that shader, made */
    void *ff_shader;                                  /* FusionFix's shader (a reference is held), or 0 */
    u32 frames_without;
    u8 state;                                         /* 0 not tried, 1 in use, 2 given up */
    u8 drew, drew_before, first_logged;
} pass;

static pass g_stipple = {
    .code = g_stipple_pass_code,
    .drawn = "stipple smoothing: drawn as a pass of its own, in place of FusionFix's stipple filter\r\n",
    .not_found = "stipple smoothing: FusionFix's stipple filter pass was not found (it does not run, or its shader "
                 "is not the one known) - the smoothing stays in the composite\r\n",
};
static pass g_dof = {
    .code = g_dof_pass_code,
    .drawn = "depth of field: drawn as a pass of its own, in place of FusionFix's depth of field pass\r\n",
    .not_found = "depth of field: FusionFix's depth of field pass was not found (it does not run, or its shader is "
                 "not the one known) - the depth of field stays in the composite\r\n",
};

static d3d_fn_set_pixel_shader g_set_pixel_shader;    /* the device's own */
static u8 g_hook;                                     /* SetPixelShader: 0 not tried, 1 followed, 2 could not be */
static void *g_not_it[NOT_IT_SLOTS];
static u32 g_not_it_next, g_window, g_frames;

/* ---------------------------------------------------------------- FusionFix's shaders, by their code */
/* a def instruction's five tokens after the opcode: the register, then the four floats' bits */
static const u32 g_ff_defs[4][5] = {
    {0xa00f0001, 0x00000000, 0x3e59999a, 0x3f372474, 0x3d93a92a},   /* c1 = (0, 0.2125, 0.7154, 0.0721) */
    {0xa00f0002, 0x3e800000, 0x3f800000, 0x3f000000, 0x00000000},   /* c2 = (0.25, 1, 0.5, 0) */
    {0xa00f0004, 0xbf000000, 0xbfc00000, 0x3fc00000, 0x3f000000},   /* c4 = (-0.5, -1.5, 1.5, 0.5) */
    {0xa00f0005, 0x358637bd, 0x00000000, 0x00000000, 0x00000000},   /* c5 = (1e-6, 0, 0, 0) */
};

/* Which of g_ff_defs the program defines, a bit each; 0 if it is not a ps_3_0 program of the size looked for, or
   defines anything else. */
static u32 defs_of(const u32 *code, u32 n_tokens) {
    if (n_tokens < 8 || n_tokens >= MAX_TOKENS || code[0] != PS_3_0) return 0;
    u32 seen = 0;
    for (u32 i = 1; i < n_tokens;) {
        u32 t = code[i], op = t & 0xffff;
        if (op == OP_END) break;
        if (op == OP_COMMENT) {
            i += 1 + ((t >> 16) & 0x7fff);
            continue;
        }
        u32 length = (t >> 24) & 0xf;
        if (op == OP_DEFI || op == OP_DEFB) return 0; /* neither shader has any */
        if (op == OP_DEF) {
            if (length != 5 || i + 5 >= n_tokens) return 0;
            u32 k = 0;
            while (k < 4 && memcmp(&code[i + 1], g_ff_defs[k], sizeof g_ff_defs[k])) k++;
            if (k == 4 || (seen & (1u << k))) return 0;
            seen |= 1u << k;
        }
        i += 1 + length;
    }
    return seen;
}

/* 1 if the code is FusionFix's stipple filter / its dof_coc (see the top of this file) */
int stipple_pass_is_ff_filter(const u32 *code, u32 n_tokens) {
    return defs_of(code, n_tokens) == 7;
}
int dof_pass_is_ff_pass(const u32 *code, u32 n_tokens) {
    return defs_of(code, n_tokens) == 15;
}

/* the pass a shader is FusionFix's shader of, or 0 */
static pass *pass_of(void *ps) {
    static u32 code[MAX_TOKENS];
    u32 size = 0;
    if (shader_get_function(ps, 0, &size) < 0 || size < 32 || size > sizeof code || (size & 3)) return 0;
    if (shader_get_function(ps, code, &size) < 0) return 0;
    u32 defs = defs_of(code, size / 4);
    return defs == 7 ? &g_stipple : defs == 15 ? &g_dof : 0;
}

/* ---------------------------------------------------------------- the device's SetPixelShader */
static long D3DCALL on_set_pixel_shader(void *dev, void *ps) {
    if (ps && (g_stipple.state == 1 || g_dof.state == 1)) {
        if (ps != g_stipple.ff_shader && ps != g_dof.ff_shader && g_window) {
            g_window--;                               /* FusionFix's post-processing: a shader not looked at yet? */
            u32 k = 0;
            while (k < NOT_IT_SLOTS && g_not_it[k] != ps) k++;
            if (k == NOT_IT_SLOTS) {
                pass *p = pass_of(ps);
                if (p && p->state == 1) {
                    if (p->ff_shader) com_release(p->ff_shader);   /* FusionFix made its shader anew */
                    com_add_ref(ps);
                    p->ff_shader = ps;
                } else {
                    g_not_it[g_not_it_next++ % NOT_IT_SLOTS] = ps;
                }
            }
        }
        pass *p = ps == g_stipple.ff_shader ? &g_stipple : ps == g_dof.ff_shader ? &g_dof : 0;
        if (p && p->state == 1) {
            p->drew = 1;
            /* when every pass in use has drawn, there is nothing more to look at this frame */
            if ((g_stipple.state != 1 || g_stipple.drew) && (g_dof.state != 1 || g_dof.drew)) g_window = 0;
            return g_set_pixel_shader(dev, p->ours);
        }
    }
    return g_set_pixel_shader(dev, ps);
}

/* the first time a pass is wanted: its shader, and (once for both) the mod's function in the device's table */
static void start(pass *p, void *dev) {
    p->state = 2;
    void **vt = *(void ***)dev;
    if (g_hook == 2) return;                          /* said already */
    if (dev_create_pixel_shader(dev, p->code, &p->ours) < 0 || !p->ours) {
        p->ours = 0;
        log_text("a pass's shader was not made - its part stays in the composite\r\n");
        return;
    }
    if (!g_hook) {
        u32 old;
        if (!VirtualProtect(vt + DEV_SET_PIXEL_SHADER, 4, PAGE_EXECUTE_READWRITE, &old)) {
            g_hook = 2;
            log_text("the device's SetPixelShader could not be followed - the stipple smoothing and the depth of "
                     "field stay in the composite\r\n");
            return;
        }
        g_set_pixel_shader = (d3d_fn_set_pixel_shader)vt[DEV_SET_PIXEL_SHADER];
        vt[DEV_SET_PIXEL_SHADER] = (void *)on_set_pixel_shader;
        VirtualProtect(vt + DEV_SET_PIXEL_SHADER, 4, old, &old);
        g_hook = 1;
    }
    p->state = 1;
}

/* ---------------------------------------------------------------- every frame (render thread)
   At the composite's setup, before FusionFix's post-processing. counts: the pass has something to draw this frame
   (so FusionFix's pass should run).
   Returns 0: no pass - the composite does this part;
           1: the pass is in use but did not draw the last frame - the composite does it this frame;
           2: the pass drew the last frame - the composite must not. */
static int pass_frame(pass *p, void *dev, int counts) {
    if (!p->state) start(p, dev);
    if (p->state != 1) return 0;
    p->drew_before = p->drew;
    p->drew = 0;
    g_window = WINDOW;
    if (!(++g_frames & 2047)) memset(g_not_it, 0, sizeof g_not_it);   /* addresses are used again: look anew */
    if (p->drew_before) {
        p->frames_without = 0;
        if (!p->first_logged) {
            p->first_logged = 1;
            log_text(p->drawn);
        }
        return 2;
    }
    if (counts && ++p->frames_without >= GIVE_UP_AFTER) {
        p->state = 2;                                 /* the mod's function stays, and passes its shader on */
        log_text(p->not_found);
        return 0;
    }
    return 1;
}

/* the stipple smoothing's pass. counts: FusionFix's Definition is known to be Off. */
int stipple_pass_frame(void *dev, int counts) {
    return pass_frame(&g_stipple, dev, counts);
}

/* the depth of field's pass. counts: FusionFix's Depth of Field is known not to be Off (its pass runs then). */
int dof_pass_frame(void *dev, int counts) {
    return pass_frame(&g_dof, dev, counts);
}

/* 1 once FusionFix's filter shader is known: from then on it is never drawn, the mod's is set in its place */
int stipple_pass_found(void) {
    return g_stipple.state == 1 && g_stipple.ff_shader != 0;
}
