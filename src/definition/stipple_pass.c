/*
 * GTAIV.GraphicsRestore - definition: the stipple smoothing as a pass of its own.
 *
 * 1.2.0.59 smooths the stipple in its final composite, and so the samples its motion blur takes along the movement
 * are of the picture before the smoothing: the dots come back while the picture moves. FusionFix's own stipple
 * filter is a pass of its own before the composite (its post-processing, in the composite's draw: it sets its
 * filter's pixel shader, draws the scene into a second target and hands that on), so everything after it - its
 * depth of field, the composite and its motion blur - reads the filtered picture.
 * With StippleFilter = 0 the mod's smoothing is drawn the same way: in FusionFix's pass, in place of FusionFix's
 * filter. The mod stands in front of the device's SetPixelShader, and when the shader being set is FusionFix's
 * stipple filter it sets its own (stipple_pass_code.h, made by tools/build_definition.py --pass: the composite's
 * very test and reads, on the composite's constants, switched by c196.w and drawn with Definition Off only -
 * otherwise it hands the picture on as it is).
 *
 * FusionFix's filter is known by its code: a ps_3_0 program of fewer than 512 tokens whose only constants are
 * c1 = (0, 0.2125, 0.7154, 0.0721), c2 = (0.25, 1, 0.5, 0) and c4 = (-0.5, -1.5, 1.5, 0.5) (5.1.2 and the dev builds
 * assemble it from the same text). A shader is looked at once, and only among the first shaders set after the
 * composite's setup, where FusionFix's post-processing runs (its filter is the first pass there, after a temporal
 * anti-aliasing resolve in the dev builds); the mod keeps a reference to the one it found, so its address stays that
 * shader's for as long as it is compared. Once found, a frame costs one compare for each shader set.
 *
 * The composite still smooths whenever the pass did not draw the frame before (definition.c: c196.z), so nothing is
 * lost when FusionFix leaves its pass out; and when the pass never draws with Definition Off (FusionFix's filter was
 * not known, or its pass does not run) the mod gives it up for good and says so: then all is as without the pass.
 */
#include "definition.h"
#include "../core/d3d9.h"
#include "stipple_pass_code.h"

#define WINDOW        16                              /* shaders looked at after each composite setup */
#define NOT_IT_SLOTS  32                              /* shaders known not to be the filter */
#define GIVE_UP_AFTER 120                             /* frames with Definition Off and no pass drawn */

/* shader code, as Direct3D 9 stores it: a version token, then instructions (opcode in the low 16 bits, the number
   of tokens that follow in bits 24-27; a comment has its length in bits 16-30 instead), then an end token */
#define PS_3_0        0xffff0300u
#define OP_DEFB       0x2fu
#define OP_DEFI       0x30u
#define OP_DEF        0x51u                           /* def cN, x, y, z, w: the register, then four floats */
#define OP_COMMENT    0xfffeu
#define OP_END        0xffffu
#define MAX_TOKENS    512                             /* FusionFix's filter has 180 */

static d3d_fn_set_pixel_shader g_set_pixel_shader;    /* the device's own */
static void *g_ours;                                  /* the mod's pass shader */
static void *g_ff_shader;                             /* FusionFix's filter (a reference is held), or 0 */
static void *g_not_it[NOT_IT_SLOTS];
static u32 g_not_it_next, g_window, g_frames_without, g_frames;
static u8 g_state;                                    /* 0 not tried, 1 in use, 2 given up */
static u8 g_drew, g_drew_before, g_first_logged;

/* 1 if the code is FusionFix's stipple filter (see above) */
int stipple_pass_is_ff_filter(const u32 *code, u32 n_tokens) {
    /* its three constants: the register, then the four floats' bits */
    static const u32 want[3][5] = {
        {0xa00f0001, 0x00000000, 0x3e59999a, 0x3f372474, 0x3d93a92a},   /* c1 = (0, 0.2125, 0.7154, 0.0721) */
        {0xa00f0002, 0x3e800000, 0x3f800000, 0x3f000000, 0x00000000},   /* c2 = (0.25, 1, 0.5, 0) */
        {0xa00f0004, 0xbf000000, 0xbfc00000, 0x3fc00000, 0x3f000000},   /* c4 = (-0.5, -1.5, 1.5, 0.5) */
    };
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
        if (op == OP_DEFI || op == OP_DEFB) return 0; /* the filter has none */
        if (op == OP_DEF) {
            if (length != 5 || i + 5 >= n_tokens) return 0;
            u32 k = 0;
            while (k < 3 && memcmp(&code[i + 1], want[k], sizeof want[k])) k++;
            if (k == 3 || (seen & (1u << k))) return 0;
            seen |= 1u << k;
        }
        i += 1 + length;
    }
    return seen == 7;
}

static int is_ff_filter(void *ps) {
    static u32 code[MAX_TOKENS];
    u32 size = 0;
    if (shader_get_function(ps, 0, &size) < 0 || size < 32 || size > sizeof code || (size & 3)) return 0;
    if (shader_get_function(ps, code, &size) < 0) return 0;
    return stipple_pass_is_ff_filter(code, size / 4);
}

static long D3DCALL on_set_pixel_shader(void *dev, void *ps) {
    if (ps && g_state == 1) {
        if (ps != g_ff_shader && g_window) {          /* FusionFix's post-processing: a shader not looked at yet? */
            g_window--;
            u32 k = 0;
            while (k < NOT_IT_SLOTS && g_not_it[k] != ps) k++;
            if (k == NOT_IT_SLOTS) {
                if (is_ff_filter(ps)) {
                    if (g_ff_shader) com_release(g_ff_shader);   /* FusionFix made its filter anew */
                    com_add_ref(ps);
                    g_ff_shader = ps;
                } else {
                    g_not_it[g_not_it_next++ % NOT_IT_SLOTS] = ps;
                }
            }
        }
        if (ps == g_ff_shader) {
            g_drew = 1;
            g_window = 0;                             /* found: nothing more to look at this frame */
            return g_set_pixel_shader(dev, g_ours);
        }
    }
    return g_set_pixel_shader(dev, ps);
}

/* 1 once FusionFix's filter shader is known: from then on it is never drawn, the mod's is set in its place */
int stipple_pass_found(void) { return g_state == 1 && g_ff_shader != 0; }

static void start(void *dev) {
    g_state = 2;
    void **vt = *(void ***)dev;
    if (dev_create_pixel_shader(dev, g_stipple_pass_code, &g_ours) < 0 || !g_ours) {
        g_ours = 0;
        log_text("stipple smoothing: its pass's shader was not made - it stays in the composite\r\n");
        return;
    }
    u32 old;
    if (!VirtualProtect(vt + DEV_SET_PIXEL_SHADER, 4, PAGE_EXECUTE_READWRITE, &old)) {
        log_text("stipple smoothing: the device's SetPixelShader could not be followed - it stays in the "
                 "composite\r\n");
        return;
    }
    g_set_pixel_shader = (d3d_fn_set_pixel_shader)vt[DEV_SET_PIXEL_SHADER];
    vt[DEV_SET_PIXEL_SHADER] = (void *)on_set_pixel_shader;
    VirtualProtect(vt + DEV_SET_PIXEL_SHADER, 4, old, &old);
    g_state = 1;
}

/* Every frame at the composite's setup, before FusionFix's post-processing (render thread). counts: FusionFix's
   Definition is known to be Off, so the pass has something to draw.
   Returns 0: no pass - the composite smooths, FusionFix's filter has to be off;
           1: the pass is in use but did not draw the last frame - the composite smooths this frame;
           2: the pass drew the last frame - the composite must not smooth. */
int stipple_pass_frame(void *dev, int counts) {
    if (!g_state) start(dev);
    if (g_state != 1) return 0;
    g_drew_before = g_drew;
    g_drew = 0;
    g_window = WINDOW;
    if (!(++g_frames & 1023)) memset(g_not_it, 0, sizeof g_not_it);   /* addresses are used again: look anew */
    if (g_drew_before) {
        g_frames_without = 0;
        if (!g_first_logged) {
            g_first_logged = 1;
            log_text("stipple smoothing: drawn as a pass of its own, in place of FusionFix's stipple filter\r\n");
        }
        return 2;
    }
    if (counts && ++g_frames_without >= GIVE_UP_AFTER) {
        g_state = 2;                                  /* the hook stays, and passes everything on */
        log_text("stipple smoothing: FusionFix's stipple filter pass was not found (it does not run, or its shader "
                 "is not the one known) - the smoothing stays in the composite\r\n");
        return 0;
    }
    return 1;
}
