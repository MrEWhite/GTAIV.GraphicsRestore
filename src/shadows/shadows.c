/*
 * GTAIV.GraphicsRestore - shadows: start-up and the per-frame update.
 *
 * shadows_init (called from DllMain) first checks every place in the game's code that the shadow system needs.
 * Only when all of them are as expected does it load 1.0.4.0's shadow code and change them; otherwise the log says
 * what differed and the game runs unchanged. A few optional parts (tree imposter size, device states, the Shadow
 * Density menu option, the treatment of 1.2.0.59's own shadow maps) are checked where they are installed and are
 * left out on their own when their code differs.
 *
 * The per-frame update runs from whichever of the shadow functions the game calls first in a frame (main thread).
 * The background work (shadows_background) runs on the mod's own thread (core.c), started in the first frame.
 */
#include "shadows_internal.h"

/* 1.0.4.0 shadow variables set up once (1.0.4.0 CShadows::Init 97b0a0 and its effects) */
#define OLD_TECHNIQUE_GROUP_WD       0x12b42e8
#define OLD_SHADOW_EFFECT_GROUP      0x12b429c
#define OLD_EFFECT_Z_POINT           0x12b42a4  /* _shadow_Z_Point */
#define OLD_EFFECT_Z_DIR             0x12b4258  /* _shadow_Z_Dir */
#define OLD_EFFECT_SMARTBLIT         0x12b4274  /* _shadow_smartblit_ */
#define OLD_TECHNIQUE_PROCESSFACETED 0x12b4310
/* the same effects in 1.2.0.59 */
#define CE_SHADOW_EFFECT_GROUP       0x119cff8
#define CE_EFFECT_Z_POINT            0x119cffc
#define CE_EFFECT_SMARTBLIT          0x119d000
/* 1.2.0.59's binding of its lamp atlas (render target SHADOW_MAP_COLOUR_CACHE), which 1.0.4.0's replaces */
#define CE_LAMP_ATLAS                0x119cff0

/* the 8 operands in 1.2.0.59's lamp phase scan (a8ba20) that read its own light entries (at 119f100): position
   x, y, z and radius, twice. They are pointed at the same fields of 1.0.4.0's entries, which 1.0.4.0's scan
   (8cd7d0) reads. */
static const u32 g_lamp_scan_sites[8] = {0xa8bb1b, 0xa8bb23, 0xa8bb2b, 0xa8bb33,
                                         0xa8bd86, 0xa8bd8e, 0xa8bd96, 0xa8bd9e};
static const u32 g_lamp_scan_ce_fields[4] = {0x119f1c0, 0x119f1c4, 0x119f1c8, 0x119f114};
static const u32 g_lamp_scan_old_fields[4] = {0x12bc6b0, 0x12bc6b4, 0x12bc6b8, 0x12bc604};

/* the places where the lighting binds the lamp atlas: two "push [119cff0]" and, at 926601 / 92660a, "cmp dword
   ptr [119cff0], 0" and "push 119cff0" (1.0.4.0 97a9f0: the atlas is the ShadowZTextureCache) */
static const u32 g_atlas_push_operands[2] = {0xac109c, 0xac29ed};
static const u32 g_atlas_cache_operands[2] = {0x926603, 0x92660b};

/* the calls that are redirected: where, and what they call in 1.2.0.59 */
static const struct {
    u32 at, to;
    const char *what;
} g_redirected_calls[] = {
    {0xb00cf2, 0x928390, "cascade phase constructor"},
    {0x5c2adb, 0x9277f0, "light selection"},
    {0xac1237, 0x925db0, "lamp slot 1"},
    {0xac124a, 0x9268b0, "lamp vars 1"},
    {0xac2ab1, 0x925db0, "lamp slot 2"},
    {0xac2ac4, 0x9268b0, "lamp vars 2"},
    {0xac22eb, 0x92d2f0, "sun map binding"},
    {0xb00d27, 0xd77990, "lamp phase constructor"},
    {0xae4f23, 0x925b10, "light entry copy"},
    {0xabd1bb, 0x928170, "static slot lookup"}};

/* ---------------------------------------------------------------- per frame (1.0.4.0 978c99..978d5a, sun part) */
static u32 g_last_frame = 0xffffffff, g_sun_initialised;
static volatile u32 g_frames_since_init;              /* read by the background thread */
static volatile u8 g_background_ready;                /* the first frame's work is done: shadows_background may run */
static void status_report(void);

/* 1.0.4.0 CShadows::Init and its effects, the first time the shadows run */
static void init_sun(void) {
    log_first_call(STEP_SUN_INIT, "sun init (1.0.4.0 CShadows::Init + effect)");
    ((void (*)(void))OLD_FN(97AAA0))();               /* 1.0.4.0 CShadows::Init (the sun defaults, exactly) */
    /* technique group 'wd' (1.0.4.0 97b0a0: 417160("wd") -> 12b42e8); 1.2.0.59 registered the same group at
       start-up (92d51f: 42ef30("wd") -> [1036a2c]). Read by the 1.0.4.0 per-bucket draw 86e7c0. */
    *(u32 *)old_global(OLD_TECHNIQUE_GROUP_WD) = *(u32 *)CE(0x1036a2c);
    *(i32 *)old_global(0x12b42a0) = -1;                /* as 1.0.4.0 97b48c */
    *(i32 *)old_global(0x12b4240) = -2;                /* as 1.0.4.0 97b496 */
    /* the _shadow_Z_Dir effect (1.0.4.0 97b15d..97b19b), which 1.2.0.59 no longer loads */
    void *factory = *(void **)CE(0x17f5a04);
    void *effect = ((fn_create_eff)VT(factory, 1))(factory, "_shadow_Z_Dir", 0, 0);
    if (effect) ((fn_load_eff)VT(effect, 3))(effect, "shadowZDir", 0, 0, 0, 0, 0, 0, 0);
    /* NOT added to 1.2.0.59's shadow effect group: that group's variables were registered at start-up for the
       effects in it then, so a late member has no entries and the lamp code's group SetTexture walks off the
       tables (a crash). 1.0.4.0 sets no group variable that shadowZDir uses (its programs read only facetMask,
       gBoneMtx, gWorld and the global gShadow* variables). */
    *(void **)old_global(OLD_EFFECT_Z_DIR) = effect;
    /* the effects 1.2.0.59 still loads */
    *(void **)old_global(OLD_SHADOW_EFFECT_GROUP) = *(void **)CE(CE_SHADOW_EFFECT_GROUP);
    *(void **)old_global(OLD_EFFECT_Z_POINT) = *(void **)CE(CE_EFFECT_Z_POINT);
    *(void **)old_global(OLD_EFFECT_SMARTBLIT) = *(void **)CE(CE_EFFECT_SMARTBLIT);
    /* 1.0.4.0 97b428..97b462: technique 'processfaceted' of _shadow_smartblit_ (1.2.0.59 never looks it up) */
    void *smartblit = *(void **)CE(CE_EFFECT_SMARTBLIT);
    const char *name = "processfaceted";
    typedef const char *(*fn_remap)(void *, const char *);
    fn_remap remap = *(fn_remap *)CE(0x17f597c);      /* technique name remap (1.0.4.0 [175b534]) */
    if (smartblit && remap) name = remap(smartblit, name);
    i32 technique = smartblit ? ((i32 (__attribute__((thiscall)) *)(void *, const char *, i32))CE(0x436770))
                                    (*(void **)((u8 *)smartblit + 0x18), name, 1)   /* 1.0.4.0 40ccc0 */
                              : 0;
    *(i32 *)old_global(OLD_TECHNIQUE_PROCESSFACETED) = technique;
    log_text("smartblit technique processfaceted = ");
    log_dec((u32)technique);
    log_text(technique ? "\r\n" : " (NOT FOUND)\r\n");
    log_text(effect ? "_shadow_Z_Dir loaded\r\n" : "_shadow_Z_Dir FAILED to load\r\n");
    log_flush();
}

void shadows_per_frame(void) {
    u32 frame = *(volatile u32 *)CE(0x1173604);       /* CTimer frame counter (8d0f82 adds 1 once per CTimer::Update) */
    if (frame == g_last_frame) return;
    g_last_frame = frame;
    if (!g_sun_initialised) {                         /* the first frame */
        g_sun_initialised = 1;
        background_start();                           /* from now on the log is written in the background */
        init_sun();
        if (g_settings.fusionfix) read_ff_night_shadow_options();   /* from now on read in the background */
        g_background_ready = 1;
    }
    shadow_targets_per_frame(frame);
    log_first_call(STEP_PER_FRAME, "per-frame update done");
    if (++g_frames_since_init == 600) status_report();   /* once, about 10 s in */
}

/* ---------------------------------------------------------------- background thread (core.c), about 4 times a second
   FusionFix's night shadow options, read again when they may have changed (FusionFixShadows = 1), and once, after
   the status line, the report of FusionFix's other shadow options. */
void shadows_background(void) {
    static u8 reported;
    if (!g_background_ready) return;
    if (g_settings.fusionfix) poll_ff_night_shadow_options();
    if (!reported && g_frames_since_init >= 600) {
        reported = 1;
        report_ff_shadow_options();
        log_flush();
    }
}

/* one status line, about 10 s after the first shadow frame */
static void status_report(void) {
    log_text("status after 600 frames: shadow phases with 1.0.4.0 device states ");
    log_dec(g_states_phases);
    log_text(", without (device busy recording) ");
    log_dec(g_states_skipped);
    if (g_stipple_on) {
        log_text(", tree imposter builds with the 1.0.4.0 StippleTexture ");
        log_dec(g_stipple_swaps);
        if (g_stipple_failures) {
            log_text(" (failed ");
            log_dec(g_stipple_failures);
            log_text(")");
        }
    }
    if (g_end_pass_skips || g_begin_pass_skips) {
        log_text(", pass guard skips ");
        log_dec(g_end_pass_skips);
        log_text("/");
        log_dec(g_begin_pass_skips);
    }
    log_unused_ce_maps();
    log_text("\r\n");
    log_flush();
}

/* ---------------------------------------------------------------- crash log (core.c calls this) */
void shadows_crash_info(void) {
    log_text("  blob at ");
    log_hex((u32)g_old_code);
    log_text(", priv at ");
    log_hex((u32)g_old_data);
    log_text(", sun phase ");
    log_hex((u32)g_sun_phase);
    log_text(", sun map ");
    log_hex((u32)g_rt[RT_SUN_MAP]);
    log_text(", lamp atlas ");
    log_hex((u32)g_rt[RT_LAMP_ATLAS]);
    log_text("\r\n");
}

/* ---------------------------------------------------------------- start-up: checks */

/* every place the sun, lamp and headlight shadows change, before anything is changed */
static int game_code_as_expected(void) {
    static const u8 site_light[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x5C};   /* 92d7f0 */
    static const u8 site_cull[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x48};    /* ae67a0 */
    static const u8 site_phases[] = {0x33, 0xFF, 0x8D, 0x49, 0x00};   /* b00d0b: xor edi, edi; lea ecx, [ecx] */
    static const u8 site_light_type[] = {0x8B, 0x81, 0x40, 0x09, 0x00, 0x00};   /* d783c0: mov eax, [ecx+0x940] */
    static const u8 push_mem[] = {0xFF, 0x35};        /* push dword ptr [imm32] */
    static const u8 cmp_mem[] = {0x83, 0x3D};         /* cmp dword ptr [imm32], imm8 */
    static const u8 push_imm[] = {0x68};              /* push imm32 */
    if (!expect_code(0x92d7f0, site_light, sizeof site_light, "sun lighting setup")) return 0;
    if (!expect_code(0xae67a0, site_cull, sizeof site_cull, "shadow cull")) return 0;
    if (!expect_code(0xb00d0b, site_phases, sizeof site_phases, "lamp phase creation")) return 0;
    if (!expect_code(0xd783c0, site_light_type, sizeof site_light_type, "lamp phase light type")) return 0;
    for (u32 i = 0; i < 2; i++)
        if (!expect_code(g_atlas_push_operands[i] - 2, push_mem, 2, "lamp atlas binding") ||
            *(u32 *)CE(g_atlas_push_operands[i]) != CE(CE_LAMP_ATLAS))
            return 0;
    if (!expect_code(0x926601, cmp_mem, 2, "cache binding") || *(u32 *)CE(0x926603) != CE(CE_LAMP_ATLAS) ||
        *(u8 *)CE(0x926607) != 0 || !expect_code(0x92660a, push_imm, 1, "cache binding") ||
        *(u32 *)CE(0x92660b) != CE(CE_LAMP_ATLAS))
        return 0;
    for (u32 i = 0; i < 8; i++)
        if (*(u32 *)CE(g_lamp_scan_sites[i]) != CE(g_lamp_scan_ce_fields[i & 3])) {
            log_text("lamp scan code differs - nothing was patched.\r\n");
            return 0;
        }
    for (u32 i = 0; i < sizeof g_redirected_calls / sizeof *g_redirected_calls; i++)
        if (!calls_to(g_redirected_calls[i].at, g_redirected_calls[i].to)) {
            log_text("unexpected call at ");
            log_hex(g_redirected_calls[i].at);
            log_text(" (");
            log_text(g_redirected_calls[i].what);
            log_text(") - nothing was patched.\r\n");
            return 0;
        }
    return 1;
}

/* ---------------------------------------------------------------- start-up: changes */

/* Tree imposters 64x64 as in 1.0.4.0 (b9b780 / b9cb50 create them 64x64, format 3); 1.2.0.59 sizes them by Shadow
   Quality (9322f0: 128, 128, 256, 256, else 512). The sun shadow draws trees as these pictures. */
static void install_tree_imposter_size(void) {
    static const u8 site_imposter_size[] = {0xA1};    /* mov eax, [1160eac] */
    static const u8 return_64[6] = {0xB8, 0x40, 0x00, 0x00, 0x00, 0xC3};   /* mov eax, 64; ret */
    if (g_settings.tree_imposters_1040 && expect_code(0x9322f0, site_imposter_size, 1, "tree imposter size") &&
        *(u32 *)CE(0x9322f1) == CE(CE_PREF_SHADOW_QUALITY)) {
        write_code(0x9322f0, return_64, 6);
        log_text("tree imposters: 64x64 as 1.0.4.0 (TreeImpostersAs1040 = 1)\r\n");
    } else {
        log_text("tree imposters: 1.2.0.59 size (128-512 by Shadow Quality)\r\n");
    }
}

/* 1.0.4.0's Direct3D states for every shadow phase (device_states.c; the shadows work without them), and for tree
   imposter generation, with 1.0.4.0's StippleTexture (trees.c): its render callback d8b610 (pushed at d8af96 and
   d8b4b6) becomes imposter_render. */
static void install_device_states(void) {
    static const u32 imposter_callback_pushes[2] = {0xd8af96, 0xd8b4b6};
    g_device_states_ok = (u8)check_device_wrapper();
    if (!g_device_states_ok) return;
    int ok = 1;
    for (u32 i = 0; i < 2; i++) {
        const u8 *c = (const u8 *)CE(imposter_callback_pushes[i]);
        if (c[0] != 0x68 || *(const u32 *)(c + 1) != CE(0xd8b610)) ok = 0;   /* push d8b610 */
    }
    if (ok) {
        for (u32 i = 0; i < 2; i++) {
            u32 v = (u32)(void *)imposter_render;
            write_code(imposter_callback_pushes[i] + 1, &v, 4);
        }
        log_text("tree imposter generation: 1.0.4.0 device states\r\n");
        if (!g_settings.tree_stipple_1040)
            log_text("tree imposter generation: FusionFix's StippleTexture (TreeStippleAs1040 = 0)\r\n");
        else if (!g_set_texture_ok)
            log_text("device wrapper SetTexture not as expected - imposters keep FusionFix's StippleTexture\r\n");
        else if (*(const u32 *)CE(0xfca72c) != CE(0x439c90) ||                 /* grcTexturePC vtable */
                 *(const u16 *)CE(0xac6777) != 0x35FF ||                       /* push [StippleTexture] */
                 *(const u32 *)CE(0xac6779) != CE(0x15b0e8c))                  /* (for ac7570) */
            log_text("StippleTexture global not as expected - imposters keep FusionFix's StippleTexture\r\n");
        else {
            g_stipple_on = 1;
            log_text("tree imposter generation: 1.0.4.0 StippleTexture (all_stips 32x32)\r\n");
        }
    } else {
        log_text("tree imposter generation callback not as expected - left as is\r\n");
    }
    log_text("shadow-phase device states: 1.0.4.0 values at the start of every 1.0.4.0 shadow phase\r\n");
}

/* A copy of the first n bytes (at most 11, whole instructions) of the game's function at 'at' followed by a jump
   back to the rest of it: calling the copy runs the function as it was. 0 if no memory could be had. The copies
   share one page. */
u8 *function_head_copy(u32 at, u32 n) {
    static u8 *page;
    static u32 used;
    if (!page || used + 16 > 4096) {
        page = VirtualAlloc(0, 4096, MEM_COMMIT_RESERVE, PAGE_EXECUTE_READWRITE);
        used = 0;
        if (!page) return 0;
    }
    u8 *t = page + used;
    used += 16;
    memcpy(t, (void *)CE(at), n);
    t[n] = 0xE9;
    u32 rel = CE(at + n) - (u32)(t + n + 5);
    memcpy(t + n + 1, &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), t, 16);
    return t;
}

/* the sun: 1.0.4.0's phase in place of the cascade phase, its lighting setup, and its cull for the 1.0.4.0 phases
   (g_ce_cull_rest, the rest of 1.2.0.59's cull, was made by install()) */
static void install_sun(void) {
    patch_call(0xb00cf2, (void *)sun_phase_ctor);     /* the cascade phase becomes 1.0.4.0's sun phase */
    patch_jmp(0x92d7f0, (void *)sun_lighting);
    patch_jmp(0xae67a0, (void *)shadow_cull);
    patch_call(0xac22eb, (void *)sun_depth_map);
}

/* lamps and headlights: 1.0.4.0's 16 lamp phases, light selection, light entries and per-light lighting */
static void install_lamps(void) {
    g_after_lamp_phases = CE(0xb00d6c);
    patch_jmp(0xb00d0b, (void *)lamp_phase_thunk);    /* 16 lamp phases in place of 1.2.0.59's 8 */
    patch_call(0x5c2adb, (void *)light_selection);
    patch_call(0xac1237, (void *)lamp_shadow_slot);
    patch_call(0xac124a, (void *)lamp_shadow_vars);
    patch_call(0xac2ab1, (void *)lamp_shadow_slot);
    patch_call(0xac2ac4, (void *)lamp_shadow_vars);
    patch_call(0xae4f23, (void *)copy_light_entries);
    patch_call(0xabd1bb, OLD_FN(974FB0));             /* static slot of a new light, by light id (1.0.4.0 88e8b4) */
    /* the light type of a lamp phase, from 1.0.4.0's entries (1.0.4.0 872538 calls ba1560): d783c0 itself, whose
       only caller is ae5f2c, so that a hook on that call (newer FusionFix versions) still reaches 1.0.4.0's */
    patch_jmp(0xd783c0, OLD_FN(BA1560));
    for (u32 i = 0; i < 8; i++) {                     /* lamp phase scan: position and radius from 1.0.4.0's entries */
        u32 v = (u32)old_global(g_lamp_scan_old_fields[i & 3]);
        write_code(g_lamp_scan_sites[i], &v, 4);
    }
    u32 atlas = (u32)old_global(OLD_LAMP_ATLAS);      /* the lighting binds 1.0.4.0's lamp atlas */
    for (u32 i = 0; i < 2; i++) {
        write_code(g_atlas_push_operands[i], &atlas, 4);
        write_code(g_atlas_cache_operands[i], &atlas, 4);
    }
}

static int install(void) {
    if (!game_code_as_expected()) return 0;
    if (!load_old_code()) return 0;
    g_ce_cull_rest = (fn_cull)function_head_copy(0xae67a0, 9);   /* every other phase goes on to 1.2.0.59's cull */
    if (!g_ce_cull_rest) {
        log_text("cannot allocate memory for a code copy - nothing was patched.\r\n");
        return 0;
    }
    /* changes to the 1.0.4.0 code copy (its bytes are fixed, so these checks hold) */
    if (!install_vehicles()) return 0;
    install_lamp_models();
    read_settings();
    if (!g_ff_newer) read_ff_high_res();              /* FusionFix 5.x's HighResolutionNightShadows (menu.c) */
    /* changes to the game's code */
    install_tree_imposter_size();
    install_device_states();
    install_sun();
    install_lamps();
    install_fusionfix_undo();
    install_shadow_density_option();
    /* 1.2.0.59's own shadow maps (render_targets.c): it no longer makes the lamp maps, which share their names with
       1.0.4.0's, and its unused cascade maps are made small. Last, so that this only happens when the 1.0.4.0
       system has been installed in full. */
    keep_ce_off_lamp_maps();
    free_unused_ce_maps();
    return 1;
}

/* ---------------------------------------------------------------- start (core.c, once FusionFix is loaded) */
int shadows_init(void) {
    check_shadow_files(1);
    if (!install()) return 0;
    log_text("shadows: installed\r\n");
    return 1;
}

/* [Shadows] Enabled = 0: nothing of the game is changed, so it draws FusionFix's own shadows. What the mod left
   behind when it was on is looked at: its files in the game's update folder (logged), and the conversion mark of
   the saved Shadow Density (removed). */
void shadows_off(void) {
    log_text("Enabled = 0: the shadows are left as they are - FusionFix's own\r\n");
    check_shadow_files(0);
    forget_density_conversion();
}
