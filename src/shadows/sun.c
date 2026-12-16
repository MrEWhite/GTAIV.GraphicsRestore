/*
 * GTAIV.GraphicsRestore - shadows: the sun shadow, and the render phase class all 1.0.4.0 shadow phases use.
 *
 * 1.2.0.59 renders the sun shadow with a cascade phase (CRenderPhaseCascadeShadows). 1.0.4.0 used one
 * CRenderPhaseWarpShadow(viewport, -1, 1) for the sun, and 1.2.0.59 still has that class (it uses it for lamps).
 * The mod creates the sun phase as that class (sun_phase_ctor) and gives it a copy of its vtable in which the
 * slots that do the work run 1.0.4.0's code (fill_phase_vtable); the 16 lamp phases (lamps.c) use the same table.
 * In the deferred lighting, 1.2.0.59's sun shadow setup is replaced by 1.0.4.0's (sun_lighting), and for the
 * 1.0.4.0 phases the shadow cull is 1.0.4.0's (shadow_cull).
 *
 * 1.2.0.59's own shadow phases are never created, so its shadow list draws (ae3de0, ae3310, and the facet test
 * ae4db0 they call) never run; the 1.0.4.0 phases draw with the transplanted 86e7c0 / 86dbb0 / 869b20.
 */
#include "shadows_internal.h"

void *g_phase_vtable[1 + PHASE_VTABLE_SLOTS];         /* [0] is the RTTI pointer in front of the table */
void *g_sun_phase;
fn_cull g_ce_cull_rest;

/* ---------------------------------------------------------------- the phase's virtual functions
   Slot 3 updates the phase and builds its lists, 4 sets it up for the frame, 8 renders it (queues the draw
   commands); 7 runs between them. 1.0.4.0's own functions: ba1420, ba1700, ba1900, ba1a10. Each first runs the
   module's per-frame update. */
__attribute__((thiscall)) static void phase_update(void *ph) {
    log_first_call(STEP_SUN_PHASE_UPDATE, "sun phase v3");
    shadows_per_frame();
    ((fn_vfunc0)OLD_FN(BA1420))(ph);
}
__attribute__((thiscall)) static void phase_setup(void *ph, void *a) {
    log_first_call(STEP_SUN_PHASE_SETUP, "sun phase v4");
    shadows_per_frame();
    ((fn_vfunc1)OLD_FN(BA1700))(ph, a);
}
__attribute__((thiscall)) static void phase_slot7(void *ph) {
    log_first_call(STEP_SUN_PHASE_SLOT7, "sun phase v7");
    shadows_per_frame();
    ((fn_vfunc0)OLD_FN(BA1900))(ph);
}
/* The render commands of the phase run between device_states_begin and device_states_end (device_states.c), which
   put 1.0.4.0's Direct3D states in place for them and restore the game's afterwards. Whether people inside vehicles
   are drawn is set for the phase first (vehicles.c). */
__attribute__((thiscall)) static void phase_render(void *ph) {
    log_first_call(STEP_SUN_PHASE_RENDER, "sun phase v8");
    shadows_per_frame();
    set_occupants_for_phase(ph);
    int guard = g_device_states_ok && *old_global(OLD_SUN_SHADOWS_ON) &&
                *(i32 *)((u8 *)ph + 0x938) != -1;     /* ba1a10 renders nothing otherwise */
    if (guard) queue_render_callback(device_states_begin, 0);
    ((fn_vfunc0)OLD_FN(BA1A10))(ph);
    if (guard) queue_render_callback(device_states_end, 0);
    lamp_models_after_phase();
}

/* the 1.2.0.59 CRenderPhaseWarpShadow vtable with slots 3, 4, 7 and 8 running 1.0.4.0's code */
void fill_phase_vtable(void *ph) {
    if (g_phase_vtable[1]) return;
    void **ce_vt = *(void ***)ph;
    for (u32 i = 0; i < 1 + PHASE_VTABLE_SLOTS; i++) g_phase_vtable[i] = ce_vt[(i32)i - 1];
    g_phase_vtable[1 + 3] = (void *)phase_update;
    g_phase_vtable[1 + 4] = (void *)phase_setup;
    g_phase_vtable[1 + 7] = (void *)phase_slot7;
    g_phase_vtable[1 + 8] = (void *)phase_render;
}

/* Replaces the call of CRenderPhaseCascadeShadows::ctor(viewport) at b00cf2 (thiscall, ret 4). */
__attribute__((thiscall)) void *sun_phase_ctor(void *mem, void *vp) {
    ((fn_warp_ctor)CE(0xd77990))(mem, vp, -1, 1);    /* 1.0.4.0 96bf8a: WarpShadow(viewport, -1, 1) */
    fill_phase_vtable(mem);
    *(void ***)mem = &g_phase_vtable[1];
    /* 1.0.4.0 96bfa4..96bfbc (8c3e20 / 8c3e40): the phase's targets; they may exist already */
    *(void **)((u8 *)mem + 0x890) = *(void **)old_global(OLD_SUN_MAP);
    *(void **)((u8 *)mem + 0x898) = *(void **)old_global(OLD_SUN_DEPTH);
    *((u8 *)mem + 0x894) = 0;
    *((u8 *)mem + 0x89c) = 0;
    g_sun_phase = mem;
    log_text("sun phase created (CRenderPhaseWarpShadow -1, 1.0.4.0 code)\r\n");
    log_flush();
    return mem;
}

/* ---------------------------------------------------------------- deferred lighting */

/* Replaces 1.2.0.59's sun shadow lighting setup 92d7f0 (cdecl, no arguments). */
void sun_lighting(void) {
    log_first_call(STEP_SUN_LIGHTING, "sun lighting setup");
    ((void (*)(void))OLD_FN(97A5E0))();              /* 1.0.4.0: ShadowMatrix and ShadowParam* */
    void *alias = *(void **)old_global(OLD_SUN_MAP);  /* 1.0.4.0 97a9f0: the sun map to both samplers */
    if (alias) {
        ((fn_set_tex)CE(0x924750))(*(u32 *)CE(0x11a1bc0), &alias);
        ((fn_set_tex)CE(0x924750))(*(u32 *)CE(0x11a1bb8), &alias);
    }
}

/* 1.0.4.0 8906c0: this lighting pass binds SHADOW_MAP_0 where 1.2.0.59 binds its CASCADE_ATLAS (call 92d2f0 at
   ac22eb). */
void *sun_depth_map(void) {
    return *(void **)old_global(OLD_SUN_DEPTH);
}

/* ---------------------------------------------------------------- which objects go into a shadow */

/* Replaces 1.2.0.59's shadow cull ae67a0 (cdecl entity, phase, arg; 0 = into the phase's lists), which the game
   calls for every object and every phase, on its worker threads. The sun and the lamp phases (the phases with the
   mod's vtable) use 1.0.4.0's cull 86b250; with FusionFixShadows = 1 lamp phases first leave out the vehicles and
   people FusionFix's options keep out (vehicles.c). Every other phase goes on to 1.2.0.59's own code with a jump,
   the arguments as they are: the common case takes a few instructions. */
__attribute__((noinline)) static u8 cull_1040_phase(void *ent, void *phase, u32 arg) {
    if (phase == g_sun_phase) {
        log_first_call(STEP_SUN_CULL, "sun cull");
    } else {
        log_first_call(STEP_LAMP_CULL, "lamp cull");
        if (g_settings.fusionfix && ent && vehicle_left_out_of_lamp_shadow(ent, phase)) return 1;
    }
    return ((fn_cull)OLD_FN(86B250))(ent, phase, arg);
}
u8 shadow_cull(void *ent, void *phase, u32 arg) {
    if (phase && *(void *const *)phase == (void *)&g_phase_vtable[1]) return cull_1040_phase(ent, phase, arg);
    return g_ce_cull_rest(ent, phase, arg);
}
