/*
 * GTAIV.GraphicsRestore - stipple: the game's original stipple (the all_stips dot patterns) in FusionFix's shaders.
 *
 * GTA IV cuts pixels away in a dot pattern (stipple) where something is see-through: objects fading in and out (the
 * fade, globalScalars.x), leaves, grass, hair, fences (the texture's alpha), and their shadows. In 1.2.0.59 about
 * 500 material programs pick an 8x8 dot pattern from the 32x32 StippleTexture, all_stips (16 patterns, by how
 * see-through the pixel is), at the pixel's position on the screen, and cut the pixel where the pattern is dark.
 * FusionFix took that out of its shaders: for the fade it either cuts nothing or uses a 2x2 dither, for leaves and
 * other alpha a hard cut at 0.3125 (with a 2x2 dither on top for trees, grass and hair), for shadows an
 * interleaved-gradient noise; and its stipple.wtd is no longer all_stips (it is a lookup texture of its own, read by
 * its final composite).
 *
 * The mod's Stipple folder holds FusionFix's material shaders with 1.2.0.59's stipple put back
 * (tools/build_stipple.py: in every program 1.2.0.59 stipples, its stipple cut, with the same values, and
 * FusionFix's cuts that took its place switched off with it; FusionFix's own other cuts stay). The shaders do it
 * when the device constant c198.x is 1 (no other shader of the game or FusionFix uses c198); with 0 they are exactly
 * FusionFix's. Two sets: for FusionFix 5.1.2 and for its newer (dev) builds, whose shaders differ.
 *
 * The mod puts all_stips (core/all_stips.c) on sampler 10, where 1.2.0.59 has its StippleTexture, with 1.2.0.59's
 * sampler states for it (point filtering, wrap: see "sampler 10's states" below), and c198.x = 1:
 *   - wherever the game puts its StippleTexture there: the game binds it as a global texture of its effects
 *     (ac7570, from three places: when it is loaded, after a device reset, and a render callback), right then,
 *     through the game's device wrapper, so that the wrapper's records stay true;
 *   - except for the final composite (92f570, called once per frame from 92f553): FusionFix's composite reads its
 *     own StippleTexture there (its lookup texture), so it gets it back, with c198.x = 0, for the composite only,
 *     and all_stips again after it.
 * The tree imposter generation (shadows/trees.c) puts all_stips there for its own draw, and puts back what was there.
 *
 * The size of the dots (Scale): 1.2.0.59 reads the pattern at the pixel's position / 8, so a dot is a screen pixel
 * at any resolution. The shaders take the 1 / 8 from c198.y: 0.125, or with Scale = 1 that divided by the number of
 * screen pixels in a 720p screen's pixel (height / 720), so a dot is as large on the screen as on the Xbox 360's
 * 720p screen - but only while the game draws into a target as large as the screen: shadow maps, reflections and
 * tree imposters keep a dot a texel. The mod follows the wrapper's SetRenderTarget for that (render target 0).
 *
 * The phone's edge is left out (not 1.2.0.59): the game softens it by drawing the phone four more times, a little to
 * each side, with a fade of 0.25 (5c0190 - 5c0293, in the phone's draw 5bfcd0), and 1.2.0.59 stipples those like any
 * other fading object - a rim of dots. For these four draws c198.x is 0, so they are FusionFix's: a smooth rim.
 *
 * Settings ([Stipple] in GTAIV.GraphicsRestore.ini, read once at start-up):
 *   Enabled            1: the original stipple (it needs the Stipple folder's files)   0: the mod changes nothing
 *                      (the default: FusionFix's stipple)
 *   Scale              0: a dot is a screen pixel, as 1.2.0.59      1: a dot is a 720p screen's pixel, as the 360's
 */
#include "stipple.h"
#include "../core/d3d9.h"
#include "stipple_files.h"
#include "../shadows/shadows.h"

#define SET_STIPPLE       0xac7570    /* sets the StippleTexture global: push [esp+4]; push [154e010]; call 437460 */
#define VAR_SET           0x437460    /* grcEffect global variable set (id, texture): binds it at once */
#define STIPPLE_VAR       0x154e010   /* the StippleTexture global's id */
#define GAME_STIPPLE      0x15b0e8c   /* the game's StippleTexture (FusionFix's file): a grcTexturePC */
#define GRC_TEXTURE_PC    0xfca72c    /* its vtable; the Direct3D texture at +0x18 */
#define GLOBALS_HELD      0x17ed918   /* not 0: 437460 does not bind (a display list is being recorded) */
#define VAR_PS_SAMPLER    0x18deeee   /* + 48 * id: a global texture's pixel sampler (0xffff: none) */
#define COMPOSITE_CALL    0x92f553    /* the call of the composite's setup and draw */
#define COMPOSITE         0x92f570
#define WRAPPER           0x17ed8d8   /* the game's device wrapper; the real device at +0x11ac */
#define SWITCH            198         /* c198: (1 = the original stipple, 1 / (8 x the dots' size in pixels), 0, 0) */
#define WRAPPER_VTABLE    0xfca26c    /* the wrapper's methods; SetRenderTarget is the game's 4216d0 */
#define WRAPPER_SET_RT    0x4216d0
#define GBUFFER_TARGET    0x154e170   /* the game's G-buffer 0 (grcRenderTargetPC): as large as the screen */
#define SURFACE_GET_DESC  12          /* IDirect3DSurface9::GetDesc */
#define SAMPLER           10
#define PHONE_EDGE_BEGIN  0x5c01ad    /* the phone's draw: call ac6ef0 (fade 0.25), before its four edge draws */
#define PHONE_EDGE_END    0x5c028e    /* and call ac6ef0 (fade 1) after them */
#define SET_FADE          0xac6ef0    /* sets globalScalars.x (cdecl, one float) */
#define SAMPLER_SET       0x437c40    /* the game's texture and sampler state set (437460 calls it) */
#define STATE_CACHE       0x1b4bc70   /* + 0x34 * sampler + 4 * n: the states that set last asked for */
#define WRAPPER_SET_STATE 0x421c23    /* the wrapper's SetSamplerState, from where it looks at its table */
#define WRAPPER_STATES    0x17edda8   /* + 4 * (16 * sampler + state): the states the wrapper last passed on */
#define STATE_IDS         0x106b3ec   /* + 4 * n: the Direct3D sampler state of n */

static u8 g_active;                                   /* installed, with the shaders in place */
static u8 g_ours_on;                                  /* all_stips is on sampler 10 for the scene */
static u8 g_swapped;                                  /* the composite has FusionFix's texture for now */
volatile u32 g_stipple_binds, g_stipple_bind_failures;
static volatile u8 g_status_due;

int stipple_enabled(void) {
    return GetPrivateProfileIntA("Stipple", "Enabled", 0, g_ini_path) != 0;
}

/* ---------------------------------------------------------------- the Stipple folder's files
   Copied by the user into the game's update folder (the mod cannot load them itself); checked at start-up only. A
   file counts as in place when it is the Stipple folder's for FusionFix 5.1.2 or for the dev builds, or the Shadows
   folder's (its files have the original stipple in them too). */
static const char *g_first_missing;
static u32 g_n_release, g_n_dev, g_n_shadows;

/* how many of the files are in place, counted by where they are from; the first that is not */
static u32 stipple_files_in_place(void) {
    u32 count = 0;
    g_first_missing = 0;
    g_n_release = g_n_dev = g_n_shadows = 0;
    for (u32 i = 0; i < N_STIPPLE_FILES; i++) {
        u32 size, hash;
        int ok = update_file(g_stipple_files[i].path, &size, &hash);
        if (ok && mod_file_is(&g_stipple_files[i], size, hash)) {
            g_n_release++;
        } else if (ok && mod_file_is(&g_stipple_dev_files[i], size, hash)) {
            g_n_dev++;
        } else if (ok && shadows_file_is(g_stipple_files[i].path, size, hash)) {
            g_n_shadows++;
        } else {
            if (!g_first_missing) g_first_missing = g_stipple_files[i].path;
            continue;
        }
        count++;
    }
    return count;
}

/* 1 if the file is the Stipple folder's (either set), as shipped */
int stipple_file_is(const char *path, u32 size, u32 hash) {
    return mod_file_listed(g_stipple_files, g_stipple_dev_files, N_STIPPLE_FILES, path, size, hash);
}

/* logs which of the files are in place and what the user has to copy; returns how many are */
static u32 check_stipple_files(int enabled) {
    u32 n = stipple_files_in_place();
    if (enabled && n == N_STIPPLE_FILES) {
        log_text("the files of the mod's Stipple folder are in the game's update folder (");
        if (g_n_release) {
            log_dec(g_n_release);
            log_text(" for FusionFix 5.1.2");
        }
        if (g_n_dev) {
            log_text(g_n_release ? ", " : "");
            log_dec(g_n_dev);
            log_text(" for its dev builds");
        }
        if (g_n_shadows) {
            log_text(g_n_release || g_n_dev ? ", " : "");
            log_dec(g_n_shadows);
            log_text(" the Shadows folder's");
        }
        log_text(")\r\n");
        if (g_ff_newer && g_n_release) {
            log_text("the Stipple folder: files for FusionFix 5.1.2 with a newer FusionFix - copy the Stipple "
                     "folder's \"FusionFix dev\" update folder instead\r\n");
        } else if (!g_ff_newer && g_n_dev) {
            log_text("the Stipple folder: files for FusionFix's dev builds with FusionFix 5.x - copy the Stipple "
                     "folder's \"FusionFix 5.1.2\" update folder instead\r\n");
        }
    } else if (enabled) {
        log_text("the mod's Stipple folder: ");
        log_dec(N_STIPPLE_FILES - n);
        log_text(" of its ");
        log_dec(N_STIPPLE_FILES);
        log_text(" files missing from the game's update folder or another version (the first: update\\");
        log_text(g_first_missing);
        log_text(") - copy the Stipple folder's update folder for your FusionFix into the game folder");
        log_text(n ? "; the others have the original stipple\r\n"
                   : "; without them the stipple stays FusionFix's\r\n");
    } else if (g_n_release || g_n_dev) {
        log_text("the mod's Stipple folder: ");
        log_dec(g_n_release + g_n_dev);
        log_text(" of its files are in the game's update folder - they work as FusionFix's own while Enabled = 0\r\n");
    }
    return n;
}

void stipple_off(void) {
    log_text("Enabled = 0: the stipple is left as it is - FusionFix's own\r\n");
    check_stipple_files(0);
}

/* ---------------------------------------------------------------- sampler 10 (render thread) */
static void *wrapper(void) {
    return *(void **)CE(WRAPPER);
}

/* the real Direct3D device, or 0 while the wrapper records into a command buffer (all_stips is made with it) */
static void *real_device(void) {
    u8 *w = (u8 *)wrapper();
    if (!w || *(u32 *)(w + 0x11b4) > 3) return 0;     /* +0x11b4: the room left in its command buffer (0: none) */
    return *(void **)(w + 0x11ac);
}

/* the Direct3D texture of the game's StippleTexture (FusionFix's), or 0 */
static void *game_texture(void) {
    const u8 *t = *(const u8 *const *)CE(GAME_STIPPLE);
    if (!t || *(const u32 *)t != CE(GRC_TEXTURE_PC)) return 0;
    return *(void *const *)(t + 0x18);
}

/* through the wrapper, as the game sets textures: sampler 10 and the switch */
static float g_switch[4] = {0.0f, 0.125f, 0.0f, 0.0f};   /* c198 as the device has it: (on, 0.125 or scaled, 0, 0) */
static void send_switch(void *w) {
    dev_set_pixel_shader_constant_f(w, SWITCH, g_switch, 1);
}
static void put(void *texture, float on) {
    void *w = wrapper();
    dev_set_texture(w, SAMPLER, texture);
    g_switch[0] = on;
    send_switch(w);
}

/* ---------------------------------------------------------------- the dots' size (Scale = 1)
   In front of the wrapper's SetRenderTarget: c198.y for the target the game draws into from now on. */
static u8 g_scale;
typedef long (D3DCALL *fn_set_render_target)(void *, u32, void *);
static fn_set_render_target g_set_render_target;
typedef u32 (__attribute__((thiscall)) *fn_target_size)(void *);

/* c198.y for a render target: 1 / 8 for a dot a pixel, less for the larger dots of a target as large as the
   screen (the screen's size is G-buffer 0's: grcRenderTarget's virtual functions 8 and 9, width and height) */
static float dot_step(void *surface) {
    void *screen = *(void **)CE(GBUFFER_TARGET);
    d3d_surface_desc d;
    if (!screen || ((long (D3DCALL *)(void *, void *))VT(surface, SURFACE_GET_DESC))(surface, &d) < 0) return 0.125f;
    u32 w = ((fn_target_size)VT(screen, 8))(screen), h = ((fn_target_size)VT(screen, 9))(screen);
    if (d.width != w || d.height != h) return 0.125f; /* not the screen's size: a dot a texel, as 1.2.0.59 */
    float s = pixels_per_720p(h);
    return s == 1.0f ? 0.125f : 0.125f / s * CELL_NUDGE;
}

/* the wrapper's SetRenderTarget: the game's own, then the dots' size for the new render target 0 */
static long D3DCALL on_set_render_target(void *w, u32 index, void *surface) {
    long result = g_set_render_target(w, index, surface);
    if (index == 0 && surface) {
        float step = dot_step(surface);
        if (step != g_switch[1]) {
            g_switch[1] = step;
            send_switch(w);
        }
    }
    return result;
}

void *stipple_render_target_hook(void) {
    return g_set_render_target ? (void *)on_set_render_target : 0;
}

/* ---------------------------------------------------------------- sampler 10's states
   The game's set (437c40) gives a texture's sampler the states its effect variable was declared with. 1.2.0.59
   declares the StippleTexture with point filtering and wrap: a pixel reads one dot of all_stips. FusionFix's
   gta_im.fxc declares it with linear filtering and clamp, for its own lookup texture, and that is what sampler 10
   has in a game with FusionFix: all_stips read like that gives every dot four pixels.
   So all_stips goes on sampler 10 with 1.2.0.59's states, and FusionFix's texture gets back the states that were
   there. Two tables have to stay true, as with the game's own set:
     - the wrapper's (17edda8): the value it last passed on to the device (it drops a call that repeats it);
     - the set's (1b4bc70): the value it last asked for, so that it only asks for what changes; the game fills it
       with 0xcd bytes when it no longer knows. */
enum { STATE_ADDRESS_U = 0, STATE_ADDRESS_V = 1, STATE_MAG = 4, STATE_MIN = 5, STATE_MIP = 6 };   /* n in 1b4bc70 */
static const u8 g_state_n[] = {STATE_ADDRESS_U, STATE_ADDRESS_V, STATE_MAG, STATE_MIN, STATE_MIP};
#define N_STATES sizeof g_state_n
#define D3DTADDRESS_WRAP 1
#define D3DTEXF_POINT    1
static const u8 g_original_states[N_STATES] = {D3DTADDRESS_WRAP, D3DTADDRESS_WRAP,
                                               D3DTEXF_POINT, D3DTEXF_POINT, D3DTEXF_POINT};
#define WRAPPER_UNKNOWN 0xfffffffeu                   /* in the wrapper's table: nothing passed on yet */
#define SET_UNKNOWN     0xcdcdcdcdu                   /* in the set's table */
static u32 g_game_states[N_STATES];                   /* what the device had when all_stips went on */
static u8 g_states_saved;

/* where the two tables keep sampler 10's state n (the set's table has 0x34 bytes, 13 values, a sampler) */
static u32 *wrapper_state(u32 n) {
    return (u32 *)CE(WRAPPER_STATES) + SAMPLER * 16 + ((const u32 *)CE(STATE_IDS))[n];
}
static u32 *set_state(u32 n) {
    return (u32 *)CE(STATE_CACHE) + 13 * SAMPLER + n;
}

/* 1.2.0.59's states for all_stips; what the device had is kept for put_game_states */
static void put_original_states(void) {
    void *w = wrapper();
    for (u32 i = 0; i < N_STATES; i++) {
        u32 n = g_state_n[i];
        g_game_states[i] = *wrapper_state(n);
        dev_set_sampler_state(w, SAMPLER, ((const u32 *)CE(STATE_IDS))[n], g_original_states[i]);
        *set_state(n) = g_original_states[i];
    }
    g_states_saved = 1;
}

/* the states sampler 10 had before, for FusionFix's texture */
static void put_game_states(void) {
    if (!g_states_saved) return;
    g_states_saved = 0;
    void *w = wrapper();
    for (u32 i = 0; i < N_STATES; i++) {
        u32 n = g_state_n[i], value = g_game_states[i];
        if (value == WRAPPER_UNKNOWN) {               /* never set: the game sets it when it next needs it */
            *set_state(n) = SET_UNKNOWN;
            continue;
        }
        dev_set_sampler_state(w, SAMPLER, ((const u32 *)CE(STATE_IDS))[n], value);
        *set_state(n) = value;
    }
}

/* all_stips on sampler 10, with its states and the switch on */
static void put_ours(void) {
    void *ours = all_stips_texture(real_device());
    if (!ours) {
        g_stipple_bind_failures++;
        return;
    }
    put(ours, 1.0f);
    put_original_states();
    g_ours_on = 1;
    if (!g_stipple_binds++) {
        g_status_due = 1;
        background_start();                           /* for the log line */
    }
}

/* in place of ac7570: the game's own set (it binds FusionFix's texture to sampler 10), then all_stips in its place */
__attribute__((used)) void stipple_set_global(void *texture) {
    ((void (*)(u32, void *))CE(VAR_SET))(*(u32 *)CE(STIPPLE_VAR), texture);
    if (!g_active || g_swapped) return;               /* not during the composite */
    if (*(u32 *)CE(GLOBALS_HELD)) return;             /* the game did not bind it now */
    u32 id = *(u32 *)CE(STIPPLE_VAR);
    if (!texture || !id || texture != *(void **)CE(GAME_STIPPLE)) return;
    if (*(u16 *)(CE(VAR_PS_SAMPLER) + 48 * id) != SAMPLER) return;   /* not where the shaders read it */
    put_ours();
}

__attribute__((naked, used)) static void set_stipple_thunk(void) {
    __asm__ volatile("pushl 4(%esp)\n\t"              /* the texture (cdecl, as ac7570) */
                     "calll _stipple_set_global\n\t"
                     "addl $4, %esp\n\t"
                     "retl");
}

/* around the composite: FusionFix's texture and c198 = 0 for it, all_stips again after it */
__attribute__((used)) void stipple_before_composite(void) {
    if (!g_ours_on) return;
    void *ff = game_texture();
    if (!ff) return;                                  /* never: then all_stips stays, as it has been */
    put(ff, 0.0f);
    put_game_states();
    g_ours_on = 0;
    g_swapped = 1;
}

__attribute__((used)) void stipple_after_composite(void) {
    if (!g_swapped) return;
    g_swapped = 0;
    put_ours();
}

/* the phone's four edge draws: FusionFix's, without the stipple (c198.x = 0 for them) */
static u8 g_phone_edge;                               /* c198.x is 0 for the phone's edge now */
__attribute__((used)) void stipple_phone_edge(u32 begin) {
    if (begin ? !g_ours_on : !g_phone_edge) return;
    g_phone_edge = (u8)begin;
    g_switch[0] = begin ? 0.0f : 1.0f;
    send_switch(wrapper());
}

u32 g_set_fade;
__attribute__((naked, used)) static void phone_edge_begin_thunk(void) {
    __asm__ volatile("pushl 4(%esp)\n\t"              /* the fade (cdecl, as ac6ef0) */
                     "calll *_g_set_fade\n\t"
                     "addl $4, %esp\n\t"
                     "pushal\n\t"
                     "pushl $1\n\t"
                     "calll _stipple_phone_edge\n\t"
                     "addl $4, %esp\n\t"
                     "popal\n\t"
                     "retl");
}
__attribute__((naked, used)) static void phone_edge_end_thunk(void) {
    __asm__ volatile("pushal\n\t"
                     "pushl $0\n\t"
                     "calll _stipple_phone_edge\n\t"
                     "addl $4, %esp\n\t"
                     "popal\n\t"
                     "jmpl *_g_set_fade");             /* the game's call, with its argument and return */
}

u32 g_composite;
__attribute__((naked, used)) static void composite_thunk(void) {
    __asm__ volatile("pushal\n\t"
                     "calll _stipple_before_composite\n\t"
                     "popal\n\t"
                     "calll *_g_composite\n\t"         /* ecx: the post-processing object, as the game passed it */
                     "pushal\n\t"
                     "calll _stipple_after_composite\n\t"
                     "popal\n\t"
                     "retl");
}

/* background thread: the log line of the first time all_stips went on (the render thread does not write files) */
void stipple_background(void) {
    if (!g_status_due) return;
    g_status_due = 0;
    log_text("stipple: all_stips on sampler 10 (the original stipple is drawn)");
    if (g_stipple_bind_failures) log_text(" - it could not be put there at first: the texture was not made yet");
    log_text("\r\n");
    log_flush();
}

/* ---------------------------------------------------------------- start-up */
static const u8 g_set_stipple_code[] = {
    0xff, 0x74, 0x24, 0x04,                           /* push [esp+4]       (the texture) */
    0xff, 0x35,                                       /* push [154e010]     (the StippleTexture id; the address */
};                                                    /*                     is checked apart: the exe may move) */

/* the game's sampler state set keeps its table and its list of states where the mod expects them */
static int sampler_set_as_expected(void) {
    static const u8 table_use[] = {0x6b, 0xff, 0x34,              /* imul edi, edi, 0x34 */
                                   0x0f, 0xb6, 0xc0,              /* movzx eax, al */
                                   0x81, 0xc7};                   /* add edi, 1b4bc70 */
    static const u8 ids_use[] = {0xff, 0xb6};                     /* push [esi + 106b3ec] */
    static const u8 wrapper_use[] = {0x39, 0x34, 0x85};           /* cmp [4 * eax + 17edda8], esi */
    if (!expect_code(SAMPLER_SET + 0xeb, table_use, sizeof table_use, "sampler state table") ||
        *(const u32 *)CE(SAMPLER_SET + 0xeb + sizeof table_use) != CE(STATE_CACHE) ||
        !expect_code(SAMPLER_SET + 0x10e, ids_use, sizeof ids_use, "sampler state list") ||
        *(const u32 *)CE(SAMPLER_SET + 0x10e + sizeof ids_use) != CE(STATE_IDS) ||
        !expect_code(WRAPPER_SET_STATE + 26, wrapper_use, sizeof wrapper_use, "wrapper sampler states") ||
        *(const u32 *)CE(WRAPPER_SET_STATE + 26 + sizeof wrapper_use) != CE(WRAPPER_STATES))
        return 0;
    const u32 *ids = (const u32 *)CE(STATE_IDS);      /* D3DSAMP_ADDRESSU 1, ADDRESSV 2, MAGFILTER 5, MINFILTER 6, */
    return ids[STATE_ADDRESS_U] == 1 && ids[STATE_ADDRESS_V] == 2 && ids[STATE_MAG] == 5 && ids[STATE_MIN] == 6 &&
           ids[STATE_MIP] == 7;                       /* MIPFILTER 7 */
}

int stipple_init(void) {
    u32 n = check_stipple_files(1);
    if (!n) {
        log_text("stipple: none of the Stipple folder's files are in place - nothing to do\r\n");
        return 0;
    }
    if (!expect_code(SET_STIPPLE, g_set_stipple_code, sizeof g_set_stipple_code, "StippleTexture set") ||
        *(const u32 *)CE(SET_STIPPLE + sizeof g_set_stipple_code) != CE(STIPPLE_VAR) ||
        !calls_to(SET_STIPPLE + sizeof g_set_stipple_code + 4, VAR_SET) || !calls_to(COMPOSITE_CALL, COMPOSITE) ||
        !sampler_set_as_expected()) {
        log_text("stipple: the game's code is not as expected (another version or another mod)\r\n");
        return 0;
    }
    g_composite = CE(COMPOSITE);
    g_active = 1;
    patch_jmp(SET_STIPPLE, (void *)set_stipple_thunk);
    patch_call(COMPOSITE_CALL, (void *)composite_thunk);
    static const u8 fade_quarter[] = {0xc7, 0x04, 0x24, 0x00, 0x00, 0x80, 0x3e};   /* mov dword [esp], 0.25 */
    static const u8 fade_one[] = {0xc7, 0x04, 0x24, 0x00, 0x00, 0x80, 0x3f};       /* mov dword [esp], 1.0 */
    if (expect_code(PHONE_EDGE_BEGIN - sizeof fade_quarter, fade_quarter, sizeof fade_quarter, "phone edge fade") &&
        expect_code(PHONE_EDGE_END - sizeof fade_one, fade_one, sizeof fade_one, "phone edge fade end") &&
        calls_to(PHONE_EDGE_BEGIN, SET_FADE) && calls_to(PHONE_EDGE_END, SET_FADE)) {
        g_set_fade = CE(SET_FADE);
        patch_call(PHONE_EDGE_BEGIN, (void *)phone_edge_begin_thunk);
        patch_call(PHONE_EDGE_END, (void *)phone_edge_end_thunk);
        log_text("stipple: the phone's edge is left out (FusionFix's smooth rim)\r\n");
    } else {
        log_text("stipple: the phone's draw is not as expected - its edge is stippled, as in 1.2.0.59\r\n");
    }
    g_scale = GetPrivateProfileIntA("Stipple", "Scale", 0, g_ini_path) != 0;
    log_text("Scale = ");
    log_dec(g_scale);
    if (!g_scale) {
        log_text(": a dot is a screen pixel, as 1.2.0.59\r\n");
    } else if (*(u32 *)CE(WRAPPER_VTABLE + 4 * DEV_SET_RENDER_TARGET) != CE(WRAPPER_SET_RT)) {
        g_scale = 0;
        log_text(": the device wrapper's SetRenderTarget is not the game's (another mod) - a dot stays a screen "
                 "pixel\r\n");
    } else {
        void *mine = (void *)on_set_render_target;
        g_set_render_target = (fn_set_render_target)CE(WRAPPER_SET_RT);
        write_code(WRAPPER_VTABLE + 4 * DEV_SET_RENDER_TARGET, &mine, 4);
        log_text(": a dot is a 720p screen's pixel, as the Xbox 360's, where the game draws at the screen's size\r\n");
    }
    log_text("stipple: installed\r\n");
    return 1;
}
