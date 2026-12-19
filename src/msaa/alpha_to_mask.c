/*
 * GTAIV.GraphicsRestore - msaa: the Xbox 360's alpha-to-mask, in the 2x MSAA G-buffer (msaa.c).
 *
 * The 360 draws its alpha-cut and fading G-buffer draws - leaves, fences, grass, objects fading in and out - with
 * alpha-to-mask into its 2x G-buffer instead of cutting whole pixels: the pixel's alpha (1.2.0.59's oC0.w: the
 * texture's alpha x the vertex colour's alpha x the fade, globalScalars.x; trees: saturate(4 x the texture's alpha) x
 * the fade) covers sample s where  alpha >= (s + 1) / 2 - o / 8,  o = 3, 1, 0, 2 by the pixel's (x, y) parity (its
 * RB_COLORCONTROL offsets 0x87, from the Xenia traces), with no alpha test; its tree shader also spreads the leaves'
 * colour over their see-through edges (the most of the texture at the pixel and 1/64 away in u and v). Those
 * samples, averaged by the edge pass, give the soft-edged foliage of the 360. FusionFix's Tree Alpha option (c221.w)
 * moves the trees' ramp by as much as it moves FusionFix's own leaf cut; at Console (and above, which only its
 * OverrideTreeAlpha can set) the ramp is the 360's (tools/build_a2m.py).
 *
 * Direct3D 9 has no way for a shader to pick the samples it covers, so the mod draws each such draw twice, one sample
 * each (D3DRS_MULTISAMPLEMASK 1, then 2, or the other way round), with c138 = (1, the sample's 0.5 or 1.0, h, 0): the
 * Msaa folder's shaders (tools/build_a2m.py: FusionFix's, or the Stipple folder's, with the 360's cut put in) then cut
 * where the 360 leaves the sample uncovered, and switch their own alpha cuts and stipple off; alpha test off for those
 * draws. With c138 = 0 - every other draw, and always without MSAA - the shaders are exactly the ones they were made
 * from (checked for every program by the build), so the files change nothing for the mod's other features or
 * without MSAA.
 * h in c138.z is 0.5 / the size of a cell of the 360's 2x2 dither in screen pixels: 0.5 for a cell a pixel, or with
 * AlphaToMaskScale = 1 a cell the size of a 720p screen's pixel (height / 720 pixels), as on the 360's 720p screen.
 *
 * Which draws: in the G-buffer pass, those with no blending, RT0 alpha not written (colour write 7) and RT1 written
 * whole, or RT1 alpha not written and RT2 whole: the alpha-tested and the fading draws, the 360's alpha-to-mask draws
 * (found by comparing the game's draws with the traces; hair and decals are the 360's ordinary cuts and blends), and
 * only with a program that has the 360's cut (its definition of c126 in its code: other programs are drawn once, as
 * they were).
 * The states are the real (DXVK's) device's, followed through its SetRenderState and SetPixelShader and read again at
 * each G-buffer's start.
 *
 * Cost: those draws twice (the 360 shades them once per sample too); a few state calls per such draw. Nothing else.
 *
 * Settings ([Msaa]):  AlphaToMask   1: the 360's alpha-to-mask (it needs the Msaa folder's files)   0: off
 */
#include "msaa.h"
#include "../core/d3d9.h"
#include "msaa_files.h"
#include "../shadows/shadows.h"

#define SWITCH            138         /* c138: (1, the sample's alpha base, h, 0) for the 360's cut, 0 otherwise */

static u8 g_wanted;                                   /* AlphaToMask = 1 and the files are in place */
static u8 g_hooked;                                   /* the device's methods are followed */
static u8 g_pass;                                     /* in the 2x G-buffer pass */
/* the device's own methods, called directly (the mod's functions below are in front of them in its table) */
static d3d_fn_set_render_state g_set_render_state;
static d3d_fn_set_pixel_shader g_set_pixel_shader;
static d3d_fn_set_pixel_shader_constant_f g_set_constant;
static d3d_fn_draw_primitive g_draw;
static d3d_fn_draw_indexed_primitive g_draw_indexed;
static d3d_fn_draw_primitive_up g_draw_up;
static d3d_fn_draw_indexed_primitive_up g_draw_indexed_up;

/* the states as the game has set them, and (g_dev_...) as the device has them now (they differ only within the pass,
   after an alpha-to-mask draw: alpha test, sample mask and c138 are put back at the next other draw or the pass's
   end) */
static u32 g_alpha_test, g_alpha_blend, g_sample_mask;
static u32 g_colour_write[3];                         /* render targets 0, 1, 2 (bits: red, green, blue, alpha) */
static void *g_pixel_shader;
static u32 g_dev_alpha_test, g_dev_sample_mask;
static u8 g_scale;                                    /* AlphaToMaskScale */
static float g_half_step = 0.5f;                      /* c138.z: 0.5 / the dither cell's size in pixels */
static u8 g_dev_sample;                               /* 0: c138 = 0; 1 or 2: c138 for that sample (mask 1 or 2) */
static u32 g_draws_doubled, g_passes_with;            /* for the log: this pass's such draws, the passes with any */

/* ---------------------------------------------------------------- the Msaa folder's files (start-up) */
int msaa_file_is(const char *path, u32 size, u32 hash) {
    return mod_file_listed(g_msaa_files, g_msaa_dev_files, N_MSAA_FILES, path, size, hash);
}

/* 1 when every file is the Msaa folder's (either set; the Stipple folder's files are the same as its) or the Shadows
   folder's (they have the 360's cut too) */
static int files_in_place(void) {
    u32 n_release = 0, n_dev = 0, n_shadows = 0, n_missing = 0;
    const char *first_missing = 0;
    for (u32 i = 0; i < N_MSAA_FILES; i++) {
        u32 size, hash;
        int ok = update_file(g_msaa_files[i].path, &size, &hash);
        int release = ok && mod_file_is(&g_msaa_files[i], size, hash);
        int dev = ok && mod_file_is(&g_msaa_dev_files[i], size, hash);
        if (release || dev) {
            if (release && !dev) n_release++;
            else if (dev && !release) n_dev++;
        } else if (ok && shadows_file_is(g_msaa_files[i].path, size, hash)) {
            n_shadows++;
        } else {
            n_missing++;
            if (!first_missing) first_missing = g_msaa_files[i].path;
        }
    }
    if (n_missing) {
        log_text("alpha-to-mask: ");
        log_dec(n_missing);
        log_text(" of the Msaa folder's ");
        log_dec(N_MSAA_FILES);
        log_text(" files missing from the game's update folder or another version (the first: update\\");
        log_text(first_missing);
        log_text(") - copy the Msaa folder's update folder for your FusionFix into the game folder (before the "
                 "Shadows folder's, if you use it); alpha-to-mask is off, MSAA works without it\r\n");
        return 0;
    }
    log_text("alpha-to-mask: the files of the mod's Msaa folder are in the game's update folder (");
    const char *sep = "";
    if (n_release) {
        log_dec(n_release);
        log_text(" for FusionFix 5.1.2");
        sep = ", ";
    }
    if (n_dev) {
        log_text(sep);
        log_dec(n_dev);
        log_text(" for its dev builds");
        sep = ", ";
    }
    if (n_shadows) {
        log_text(sep);
        log_dec(n_shadows);
        log_text(" the Shadows folder's");
    }
    log_text(")\r\n");
    if (g_ff_newer && n_release) {
        log_text("the Msaa folder: files for FusionFix 5.1.2 with a newer FusionFix - copy the Msaa folder's "
                 "\"FusionFix dev\" update folder instead\r\n");
    } else if (!g_ff_newer && n_dev) {
        log_text("the Msaa folder: files for FusionFix's dev builds with FusionFix 5.x - copy the Msaa folder's "
                 "\"FusionFix 5.1.2\" update folder instead\r\n");
    }
    return 1;
}

int a2m_init(void) {
    int on = GetPrivateProfileIntA("Msaa", "AlphaToMask", 1, g_ini_path) != 0;
    log_text("AlphaToMask = ");
    log_dec((u32)on);
    log_text("\r\n");
    if (!on) {
        log_text("alpha-to-mask: off (AlphaToMask = 0) - the alpha cuts and stipple are as without MSAA\r\n");
        return 0;
    }
    g_scale = GetPrivateProfileIntA("Msaa", "AlphaToMaskScale", 0, g_ini_path) != 0;
    log_text("AlphaToMaskScale = ");
    log_dec(g_scale);
    log_text(g_scale ? ": a cell of the dither is a 720p screen's pixel, as the Xbox 360's\r\n"
                     : ": a cell of the dither is a screen pixel\r\n");
    g_wanted = (u8)files_in_place();
    return g_wanted;
}

/* ---------------------------------------------------------------- the programs with the 360's cut (render thread) */
/* def c126, 8, 2, 0.125, 4: build_a2m.py's constants, in every program it changed and in no other */
static const u32 g_marker[6] = {0x05000051, 0xa00f007e, 0x41000000, 0x40000000, 0x3e000000, 0x40800000};
#define MAX_PROGRAMS 2048
static struct {
    void *shader;
    u8 has_cut;
} g_programs[MAX_PROGRAMS];                           /* a hash table by the shader's address */
static u32 g_code[16384];

/* 1 if the shader's code has the marker */
static int has_cut(void *ps) {
    u32 n = 0;
    if (shader_get_function(ps, 0, &n) < 0 || !n || n > sizeof g_code) return 0;
    if (shader_get_function(ps, g_code, &n) < 0) return 0;
    for (u32 i = 0; i + 6 <= n / 4; i++)
        if (g_code[i] == g_marker[0] && g_code[i + 1] == g_marker[1] && g_code[i + 2] == g_marker[2] &&
            g_code[i + 3] == g_marker[3] && g_code[i + 4] == g_marker[4] && g_code[i + 5] == g_marker[5])
            return 1;
    return 0;
}

/* once per program (its pointer; a program made later at a freed one's address keeps the first answer: drawn twice,
   a program without the cut draws the same as once) */
static int program_has_cut(void *ps) {
    if (!ps) return 0;
    u32 hash = (((u32)ps >> 4) * 2654435761u) >> 21;  /* 11 bits: MAX_PROGRAMS slots */
    for (u32 k = 0; k < MAX_PROGRAMS; k++) {
        u32 i = (hash + k) & (MAX_PROGRAMS - 1);
        if (g_programs[i].shader == ps) return g_programs[i].has_cut;
        if (!g_programs[i].shader) {
            g_programs[i].shader = ps;
            g_programs[i].has_cut = (u8)has_cut(ps);
            return g_programs[i].has_cut;
        }
    }
    return has_cut(ps);                               /* never: more programs than the game has */
}

/* ---------------------------------------------------------------- the device (render thread) */
/* From now on the device draws only sample 'sample' (1 or 2: the sample mask's bit), with the 360's cut for it: the
   first sample is covered from alpha 0.5, the second from 1.0 (less the dither). */
static void set_sample(void *dev, u8 sample) {
    float on[4] = {1.0f, sample == 1 ? 0.5f : 1.0f, g_half_step, 0.0f};
    g_set_constant(dev, SWITCH, on, 1);
    g_set_render_state(dev, D3DRS_MULTISAMPLEMASK, sample);
    g_dev_sample_mask = sample;
    g_dev_sample = sample;
}

/* the game's states back on the device */
static void put_back(void *dev) {
    if (g_dev_sample) {
        static const float zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        g_set_constant(dev, SWITCH, zero, 1);
        g_dev_sample = 0;
    }
    if (g_dev_sample_mask != g_sample_mask) {
        g_set_render_state(dev, D3DRS_MULTISAMPLEMASK, g_sample_mask);
        g_dev_sample_mask = g_sample_mask;
    }
    if (g_dev_alpha_test != g_alpha_test) {
        g_set_render_state(dev, D3DRS_ALPHATESTENABLE, g_alpha_test);
        g_dev_alpha_test = g_alpha_test;
    }
}

/* 1 if the draw about to be made is one the 360 draws with alpha-to-mask (see the top of this file) */
static int is_alpha_to_mask_draw(void) {
    enum { RGB = 7, RGBA = 15 };                      /* colour write masks */
    u32 rt0 = g_colour_write[0] & RGBA, rt1 = g_colour_write[1] & RGBA, rt2 = g_colour_write[2] & RGBA;
    if (g_alpha_blend || rt0 != RGB) return 0;
    int alpha_tested = rt1 == RGBA, fading = rt1 == RGB && rt2 == RGBA;
    return (alpha_tested || fading) && program_has_cut(g_pixel_shader);
}

/* before a draw: 1 if it is an alpha-to-mask draw (the device then draws its first sample), 0 to draw it as it is */
static int before_draw(void *dev) {
    if (!g_pass) return 0;
    if (!is_alpha_to_mask_draw()) {
        put_back(dev);
        return 0;
    }
    if (g_dev_alpha_test) {
        g_set_render_state(dev, D3DRS_ALPHATESTENABLE, 0);
        g_dev_alpha_test = 0;
    }
    /* which sample first: sample 1 after any other draw; after another alpha-to-mask draw the sample that one
       ended on, as it is (it is set again only if the game changed the mask meanwhile, which it never does) */
    if (!g_dev_sample) set_sample(dev, 1);
    else if (g_dev_sample_mask != g_dev_sample) set_sample(dev, g_dev_sample);
    g_draws_doubled++;
    return 1;
}

/* between the two draws of an alpha-to-mask draw */
static void other_sample(void *dev) {
    set_sample(dev, g_dev_sample == 1 ? 2 : 1);
}

static long D3DCALL on_set_render_state(void *dev, u32 state, u32 value) {
    switch (state) {
    case D3DRS_ALPHATESTENABLE: g_alpha_test = g_dev_alpha_test = value; break;
    case D3DRS_ALPHABLENDENABLE: g_alpha_blend = value; break;
    case D3DRS_MULTISAMPLEMASK: g_sample_mask = g_dev_sample_mask = value; break;
    case D3DRS_COLORWRITEENABLE: g_colour_write[0] = value; break;
    case D3DRS_COLORWRITEENABLE1: g_colour_write[1] = value; break;
    case D3DRS_COLORWRITEENABLE2: g_colour_write[2] = value; break;
    }
    return g_set_render_state(dev, state, value);
}

static long D3DCALL on_set_pixel_shader(void *dev, void *ps) {
    g_pixel_shader = ps;
    return g_set_pixel_shader(dev, ps);
}

/* The four draw methods: an alpha-to-mask draw is made twice, once per sample; any other draw as it is. */
static long D3DCALL on_draw(void *dev, u32 type, u32 start, u32 count) {
    if (!before_draw(dev)) return g_draw(dev, type, start, count);
    long first = g_draw(dev, type, start, count);
    other_sample(dev);
    long second = g_draw(dev, type, start, count);
    return first < 0 ? first : second;
}

static long D3DCALL on_draw_indexed(void *dev, u32 type, i32 base, u32 min_index, u32 vertices, u32 start,
                                    u32 count) {
    if (!before_draw(dev)) return g_draw_indexed(dev, type, base, min_index, vertices, start, count);
    long first = g_draw_indexed(dev, type, base, min_index, vertices, start, count);
    other_sample(dev);
    long second = g_draw_indexed(dev, type, base, min_index, vertices, start, count);
    return first < 0 ? first : second;
}

static long D3DCALL on_draw_up(void *dev, u32 type, u32 count, const void *data, u32 stride) {
    if (!before_draw(dev)) return g_draw_up(dev, type, count, data, stride);
    long first = g_draw_up(dev, type, count, data, stride);
    other_sample(dev);
    long second = g_draw_up(dev, type, count, data, stride);
    return first < 0 ? first : second;
}

static long D3DCALL on_draw_indexed_up(void *dev, u32 type, u32 min_index, u32 vertices, u32 count,
                                       const void *indices, u32 index_format, const void *data, u32 stride) {
    if (!before_draw(dev))
        return g_draw_indexed_up(dev, type, min_index, vertices, count, indices, index_format, data, stride);
    long first = g_draw_indexed_up(dev, type, min_index, vertices, count, indices, index_format, data, stride);
    other_sample(dev);
    long second = g_draw_indexed_up(dev, type, min_index, vertices, count, indices, index_format, data, stride);
    return first < 0 ? first : second;
}

/* puts 'mine' into slot 'slot' of the device's method table; *orig: what was there. 0 if the table cannot be
   written to */
static int replace(void **vt, u32 slot, void *mine, void **orig) {
    u32 old;
    if (!VirtualProtect(vt + slot, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    *orig = vt[slot];
    vt[slot] = mine;
    VirtualProtect(vt + slot, 4, old, &old);
    return 1;
}

/* the first time the 2x targets are made: the device's methods are followed from then on */
void a2m_device(void *dev) {
    if (!g_wanted || g_hooked) return;
    void **vt = *(void ***)dev;
    g_set_constant = (d3d_fn_set_pixel_shader_constant_f)vt[DEV_SET_PIXEL_SHADER_CONSTANT_F];
    int ok = replace(vt, DEV_SET_RENDER_STATE, (void *)on_set_render_state, (void **)&g_set_render_state) &&
             replace(vt, DEV_SET_PIXEL_SHADER, (void *)on_set_pixel_shader, (void **)&g_set_pixel_shader) &&
             replace(vt, DEV_DRAW_PRIMITIVE, (void *)on_draw, (void **)&g_draw) &&
             replace(vt, DEV_DRAW_INDEXED_PRIMITIVE, (void *)on_draw_indexed, (void **)&g_draw_indexed) &&
             replace(vt, DEV_DRAW_PRIMITIVE_UP, (void *)on_draw_up, (void **)&g_draw_up) &&
             replace(vt, DEV_DRAW_INDEXED_PRIMITIVE_UP, (void *)on_draw_indexed_up, (void **)&g_draw_indexed_up);
    if (!ok) {                                        /* VirtualProtect refused: whatever was replaced, put back */
        void *mine[6] = {(void *)on_set_render_state, (void *)on_set_pixel_shader, (void *)on_draw,
                         (void *)on_draw_indexed,     (void *)on_draw_up,          (void *)on_draw_indexed_up};
        void *orig[6] = {(void *)g_set_render_state, (void *)g_set_pixel_shader, (void *)g_draw,
                         (void *)g_draw_indexed,     (void *)g_draw_up,          (void *)g_draw_indexed_up};
        static const u32 slots[6] = {DEV_SET_RENDER_STATE,       DEV_SET_PIXEL_SHADER,  DEV_DRAW_PRIMITIVE,
                                     DEV_DRAW_INDEXED_PRIMITIVE, DEV_DRAW_PRIMITIVE_UP, DEV_DRAW_INDEXED_PRIMITIVE_UP};
        for (u32 i = 0; i < 6; i++)
            if (orig[i] && vt[slots[i]] == mine[i]) {
                void *unused;
                replace(vt, slots[i], orig[i], &unused);
            }
        g_wanted = 0;
        log_text("alpha-to-mask: the device's methods could not be followed (VirtualProtect) - off\r\n");
        return;
    }
    g_hooked = 1;
    log_text("alpha-to-mask: on - the alpha-tested and fading G-buffer draws are drawn as the 360's\r\n");
}

/* the 2x targets were just bound for the game's G-buffer: the states as the device has them */
void a2m_begin(void *dev, u32 height) {
    if (!g_hooked) return;
    float s = g_scale ? pixels_per_720p(height) : 1.0f;
    g_half_step = s == 1.0f ? 0.5f : 0.5f / s * CELL_NUDGE;
    dev_get_render_state(dev, D3DRS_ALPHATESTENABLE, &g_alpha_test);
    dev_get_render_state(dev, D3DRS_ALPHABLENDENABLE, &g_alpha_blend);
    dev_get_render_state(dev, D3DRS_MULTISAMPLEMASK, &g_sample_mask);
    dev_get_render_state(dev, D3DRS_COLORWRITEENABLE, &g_colour_write[0]);
    dev_get_render_state(dev, D3DRS_COLORWRITEENABLE1, &g_colour_write[1]);
    dev_get_render_state(dev, D3DRS_COLORWRITEENABLE2, &g_colour_write[2]);
    g_dev_alpha_test = g_alpha_test;
    g_dev_sample_mask = g_sample_mask;
    void *ps = 0;
    dev_get_pixel_shader(dev, &ps);
    if (ps) com_release(ps);
    g_pixel_shader = ps;
    static const float zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    g_set_constant(dev, SWITCH, zero, 1);                  /* 0 as the shaders' other draws need it */
    g_dev_sample = 0;
    g_draws_doubled = 0;
    g_pass = 1;
}

/* the game moves on from its G-buffer: its states back */
void a2m_end(void *dev) {
    if (!g_pass) return;
    g_pass = 0;
    put_back(dev);
    if (g_draws_doubled && ++g_passes_with == 1) {
        log_text("alpha-to-mask: first G-buffer with alpha-to-mask draws (");
        log_dec(g_draws_doubled);
        log_text(" drawn once per sample)\r\n");
        log_flush();
    }
}

/* device lost: nothing is drawn until the next G-buffer, whose start reads the states again */
void a2m_lost(void) {
    g_pass = 0;
    g_dev_sample = 0;
}
