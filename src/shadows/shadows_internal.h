/*
 * GTAIV.GraphicsRestore - shadows: declarations shared by the files of this folder.
 *
 * Files
 *   shadows.c          start-up: checks every place in the game's code that is changed, then changes them;
 *                      the per-frame update, the background work and the status line
 *   settings.c         the [Shadows] options of GTAIV.GraphicsRestore.ini, read at start
 *   transplant.c       loads 1.0.4.0's own shadow code (transplant_blob.h) and links it to 1.2.0.59
 *   render_targets.c   the six shadow render targets of 1.0.4.0; 1.2.0.59's own kept apart or made tiny
 *   sun.c              the sun shadow: its render phase, lighting setup and object cull
 *   lamps.c            lamp and headlight shadows: 16 lamp phases, light selection, per-light lighting
 *   vehicles.c         vehicles and the people in them in shadows: 1.0.4.0's rules, FusionFix's for lamp shadows
 *   lamp_models.c      FusionFix's replacement lamp models cast shadows as the originals
 *   fusionfix_undo.c   FusionFix's changes to what casts shadows, undone (FusionFixShadows = 0)
 *   device_states.c    puts 1.0.4.0's Direct3D render and sampler states in place for every shadow phase
 *   trees.c            tree shadows: tree batches and the tree pictures ("imposters") the sun shadow draws
 *   fusionfix.c        FusionFix's shadow options (finding FusionFix and reading options in general: core)
 *   menu.c             the Shadow Density slider in the Graphics menu
 *   game_files.c       the files of the mod's Shadows folder (shaders, menu text): are they in place?
 *
 * How the shadow system is restored
 *   1.0.4.0's shadow code is copied out of the 1.0.4.0 exe (tools/build_all_blob.py) together with a list of
 *   every address in it. At start-up transplant.c fills those addresses in for 1.2.0.59: calls into the engine go to
 *   the matching 1.2.0.59 functions, 1.0.4.0's own shadow variables get a private copy, and a few calls go to the
 *   small adapters of this folder (tp_* functions). The rest of this folder connects that code to 1.2.0.59:
 *   it creates 1.0.4.0's render phases and targets, and replaces 1.2.0.59's shadow functions with calls into it.
 *
 * Threads
 *   The game builds the shadow phases' object lists on worker threads (the cull, shadow_cull), queues their draw
 *   commands on the main thread (the phases' render functions and the 1.0.4.0 list draw) and runs those commands
 *   on its render thread (render callbacks: device_states.c, lamp_models.c, trees.c). Whatever touches files or
 *   FusionFix's settings while the game runs is done on the mod's own background thread (shadows_background), so
 *   no game thread ever waits for a disk or a lock.
 *
 * Address names
 *   CE_*   1.2.0.59 addresses (use with CE(...))
 *   OLD_*  1.0.4.0 addresses of shadow variables (use with old_global(...), which returns our private copy)
 */
#ifndef GR_SHADOWS_INTERNAL_H
#define GR_SHADOWS_INTERNAL_H
#include "shadows.h"
#include "transplant_symbols.h"

/* ---------------------------------------------------------------- addresses used by several files */
#define CE_PREF_SHADOW_DENSITY 0x1160ea8   /* preference: Night Shadows 0-3 in 1.2.0.59, Shadow Density 0-16 here */
#define CE_PREF_SHADOW_QUALITY 0x1160eac   /* menu preference: Shadow Quality, 0 (off) to 4 (Very High) */
#define CE_MODEL_INFOS         0x1295cd8   /* model info pointers, by model index */
#define CE_DEVICE_WRAPPER      0x17ed8d8   /* pointer to the game's Direct3D device wrapper */

#define OLD_SHADOW_COUNT      0xfc3d00     /* number of lamp/headlight shadows (Shadow Density) */
#define OLD_SHADOW_QUALITY    0xfc3d04     /* Shadow Quality */
#define OLD_SUN_SHADOWS_ON    0xeb0564     /* sun shadows enabled */
#define OLD_POINT_COLOUR      0x12b4360    /* render target SHADOW_MAP_COLOUR_POINT */
#define OLD_POINT_DEPTH       0x12b4364    /* render target SHADOW_MAP_DEPTH_POINT */
#define OLD_SUN_DEPTH         0x12b4368    /* render target SHADOW_MAP_0 */
#define OLD_SUN_MAP           0x12b436c    /* render target SHADOW_MAP_0_ALIAS (the sun map the lighting reads) */
#define OLD_LAMP_ATLAS        0x12b4330    /* render target SHADOW_MAP_COLOUR_CACHE (all lamp maps in one) */
#define OLD_HEMI_CUBE         0x12b4264    /* render target SHADOW_MAP_COLOUR_HEMI_CUBE */
#define OLD_TILE_SIZE         0x12b4338    /* size of one lamp map (the "tile") */
#define OLD_LAMPS_SUPPORTED   0x12b4373    /* device can do lamp shadows */
#define OLD_LIGHT_ENTRIES     0x12bc5f0    /* the 16 lamp phases' light entries, 0x110 bytes each (lamps.c) */

/* ---------------------------------------------------------------- game objects (1.2.0.59) */
/* an entity's type: bits 6-9 of its +0x28 */
#define ENTITY_TYPE(ent) ((*(const u32 *)((const u8 *)(ent) + 0x28) >> 6) & 15)
#define ENTITY_VEHICLE 2
#define ENTITY_PED     3
#define ENTITY_MODEL_INDEX(ent) (*(const i16 *)((const u8 *)(ent) + 0x2e))
#define PED_IN_VEHICLE(ped) ((*((const u8 *)(ped) + 0x26c) & 4) != 0)   /* sitting in a vehicle */

/* ---------------------------------------------------------------- engine function types (1.2.0.59) */
typedef void *(__attribute__((thiscall)) *fn_warp_ctor)(void *, void *, i32, i32);   /* d77990 WarpShadow phase */
typedef void *(__attribute__((thiscall)) *fn_create_eff)(void *, const char *, i32, i32);      /* [17f5a04] vt 1 */
typedef void (__attribute__((thiscall)) *fn_load_eff)(void *, const char *, i32, i32, i32, i32, i32, i32, i32);
typedef void (__attribute__((thiscall)) *fn_vfunc0)(void *);
typedef void (__attribute__((thiscall)) *fn_vfunc1)(void *, void *);
typedef void (*fn_set_tex)(u32 handle, void **tex);  /* 924750: shader variable <- texture */
typedef u8 (*fn_cull)(void *, void *, u32);           /* shadow cull: entity, phase, arg; 0 = into the shadow */

/* ---------------------------------------------------------------- settings.c */
/* The [Shadows] options of GTAIV.GraphicsRestore.ini (read at start); every default is 1.0.4.0's behaviour. */
typedef struct {
    u8 fusionfix;                                     /* FusionFixShadows (0): FusionFix's options and changes */
    u8 tree_imposters_1040;                           /* TreeImpostersAs1040 (1) */
    u8 tree_stipple_1040;                             /* TreeStippleAs1040 (1) */
    u8 occlusion_fix;                                 /* ShadowLightOcclusionFix (0): 0 or 1, nothing else */
} shadow_settings;
extern shadow_settings g_settings;
void read_settings(void);                             /* at start-up, once the 1.0.4.0 code is loaded */

/* ---------------------------------------------------------------- transplant.c */
extern u8 *g_old_code;                                /* the 1.0.4.0 code, linked to 1.2.0.59 */
extern u8 *g_old_data;                                /* private copies of 1.0.4.0's shadow variables */
u8 *old_global(u32 old_address);                      /* our copy of the 1.0.4.0 variable at old_address */
#define OLD_FN(fn) ((void *)(g_old_code + TP_OLD_##fn)) /* 1.0.4.0 function, e.g. OLD_FN(978B60) */
/* the bytes at 1.0.4.0 address 'old' in the copy of the 1.0.4.0 function 'fn' (for patching that copy) */
#define OLD_CODE_AT(fn, old) ((u8 *)OLD_FN(fn) + ((old) - 0x##fn))
int load_old_code(void);
extern volatile u32 g_end_pass_skips, g_begin_pass_skips;

/* ---------------------------------------------------------------- render_targets.c */
enum { RT_LAMP_ATLAS, RT_HEMI_CUBE, RT_SUN_DEPTH, RT_SUN_MAP, RT_POINT_DEPTH, RT_POINT_COLOUR, RT_COUNT };
extern void *g_rt[RT_COUNT];
void create_shadow_targets(u32 tile, u32 sun_bits_per_pixel, u32 third);   /* called by the 1.0.4.0 code */
void shadow_targets_per_frame(u32 frame);             /* Shadow Quality changes; old targets released */
void keep_ce_off_lamp_maps(void);                     /* 1.2.0.59 no longer makes or resizes the lamp maps */
void free_unused_ce_maps(void);                       /* 1.2.0.59's unused cascade maps made tiny */
void log_unused_ce_maps(void);                        /* their sizes, for the status line */

/* ---------------------------------------------------------------- sun.c */
#define PHASE_VTABLE_SLOTS 24
extern void *g_phase_vtable[1 + PHASE_VTABLE_SLOTS];  /* phases point at &g_phase_vtable[1] */
extern void *g_sun_phase;
extern fn_cull g_ce_cull_rest;                        /* 1.2.0.59's cull for every other phase */
void fill_phase_vtable(void *phase);
__attribute__((thiscall)) void *sun_phase_ctor(void *mem, void *viewport);
void sun_lighting(void);
void *sun_depth_map(void);
u8 shadow_cull(void *ent, void *phase, u32 arg);

/* ---------------------------------------------------------------- lamps.c */
#define N_LAMP_PHASES 16
extern void *g_lamp_phases[N_LAMP_PHASES];
extern u32 g_lamp_phase_count;
extern u32 g_after_lamp_phases;
typedef struct {                                      /* a lamp phase's light, for newer FusionFix's rules */
    u8 *vehicle;                                      /* the vehicle it belongs to (headlights), or 0 */
    u8 outdoor;                                       /* in no interior, and not a vehicle light */
} lamp_light;
extern lamp_light g_lamp_lights[N_LAMP_PHASES];
void note_lamp_lights(void);                           /* fills g_lamp_lights (light_selection) */
int is_lamp_phase(const void *phase);
void lamp_phase_thunk(void);
void light_selection(void);
i32 lamp_shadow_slot(i32 id, i32 stat, u32 flags);
void lamp_shadow_vars(i32 slot);
void send_occlusion_switch(void);                     /* render thread, per light with a shadow */
void copy_light_entries(void);

/* ---------------------------------------------------------------- vehicles.c */
u32 tp_clock_hour(void);                              /* called by the 1.0.4.0 code */
void set_occupants_for_phase(void *phase);            /* people inside vehicles drawn into this phase or not */
int install_vehicles(void);                           /* patches the 1.0.4.0 draw code; 0 = not as expected */
int vehicle_left_out_of_lamp_shadow(void *ent, void *lamp_phase);   /* FusionFixShadows = 1 only */

/* ---------------------------------------------------------------- lamp_models.c */
int install_lamp_models(void);                        /* patches the 1.0.4.0 list draw; 0 = not as expected */
void lamp_models_after_phase(void);                   /* after a phase's draw commands are queued */

/* ---------------------------------------------------------------- device_states.c */
extern u8 g_states_applied, g_device_states_ok, g_set_texture_ok;
extern volatile u32 g_states_phases, g_states_skipped;
void *wrapper_device(void);
void device_states_begin(u32 unused);
void device_states_end(u32 unused);
void queue_render_callback(void (*fn)(u32), u32 arg); /* fn(arg) on the render thread, in order with the draws */
int check_device_wrapper(void);

/* ---------------------------------------------------------------- trees.c */
extern u8 g_stipple_on;
extern volatile u32 g_stipple_swaps, g_stipple_failures;
void tp_tree_begin(u32 batch);                        /* called by the 1.0.4.0 code */
void tp_tree_item(u32 batch, void *matrix, u32 b);
void tp_tree_end(u32 batch);
void imposter_render(u32 a, u32 b);

/* ---------------------------------------------------------------- fusionfix.c */
extern u32 g_ff_high_res;                             /* HighResolutionNightShadows (its .ini) */
/* what its night shadow options turn on; 1.0.4.0's values with FusionFixShadows = 0 */
extern u8 g_lamps_outdoors, g_ff_headlights, g_vehicle_night_shadows, g_streetlight_casters;
void read_ff_night_shadow_options(void);              /* reads them now (first frame, tests) */
void poll_ff_night_shadow_options(void);              /* background thread: reads them when they may have changed */
void apply_ff_night_shadow_options(void);             /* main thread, once a frame: takes over the values read */
void read_ff_high_res(void);                          /* start-up */
void report_ff_shadow_options(void);                  /* background thread, once */

/* ---------------------------------------------------------------- fusionfix_undo.c */
void install_fusionfix_undo(void);                    /* trees always, the rest with FusionFixShadows = 0 */

/* ---------------------------------------------------------------- menu.c */
extern u8 g_density_slider;                           /* the Shadow Density option is installed (0-16) */
void install_shadow_density_option(void);
void forget_density_conversion(void);                 /* Enabled = 0 */

/* ---------------------------------------------------------------- game_files.c */
void check_shadow_files(int enabled);                 /* start-up: logs whether they go with the Enabled option */

/* ---------------------------------------------------------------- shadows.c */
void shadows_per_frame(void);
u8 *function_head_copy(u32 at, u32 n);                /* a game function's first n bytes, then a jump to the rest */

#endif
