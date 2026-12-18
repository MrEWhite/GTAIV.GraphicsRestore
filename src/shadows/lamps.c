/*
 * GTAIV.GraphicsRestore - shadows: lamp and headlight shadows.
 *
 * 1.0.4.0 picks the lights that cast shadows each frame (light selection 978b60) and renders them with 16 lamp
 * phases (CRenderPhaseWarpShadow(viewport, i, 0)); phase i renders light entry i (OLD_LIGHT_ENTRIES): entry 0 the
 * static shadow of one light, which goes into the static cache, entries 1-15 the shadows rendered every frame (as
 * many as Shadow Density says, at most 15). The deferred lighting then asks, per light, for its shadow slot
 * (974fe0) and sets the shadow variables of that slot (97a780). 1.2.0.59 reworked all of this (8 phases, its own
 * selection 9277f0, its own lookup); the mod runs 1.0.4.0's code in all these places.
 *
 * With FusionFixShadows = 1, FusionFix's "Extra Night Shadows" Off (5.x) keeps lamp shadows to interiors, as in
 * FusionFix (fusionfix.c); with 0 lamps cast everywhere, as in 1.0.4.0.
 *
 * With ShadowLightOcclusionFix = 1 the lights that have a shadow are dimmed by baked ambient occlusion as FusionFix
 * dims them (send_occlusion_switch); with 0 as 1.0.4.0 does.
 */
#include "shadows_internal.h"
#include "../core/d3d9.h"

void *g_lamp_phases[N_LAMP_PHASES];
u32 g_lamp_phase_count;

static u8 is_interior(void) {
    return ((u8 (*)(void))CE(0xb96ab0))();            /* body of the IS_INTERIOR_SCENE script command (reads a flag) */
}

/* ---------------------------------------------------------------- the 16 lamp phases */

/* 1.0.4.0 96bfd5..96c03c: 16 lamp phases CRenderPhaseWarpShadow(viewport, i, 0), each given the point targets
   (8c3e20 / 8c3e40 = +0x890 / +0x898) and +0x894 = +0x89c = 0. They replace 1.2.0.59's 8 (b00d0b..b00d6a). */
static void *(__attribute__((thiscall)) *g_phase_list_add)(void *, void *);   /* b007d0 */
__attribute__((used)) void create_lamp_phases(void *vp, void *list) {
    g_lamp_phase_count = 0;
    g_phase_list_add = (void *)CE(0xb007d0);
    for (i32 i = 0; i < N_LAMP_PHASES; i++) {
        void *m = ((void *(*)(u32))CE(0x401210))(0x950);   /* operator new */
        if (!m) {
            log_text("lamp phase allocation failed\r\n");
            continue;
        }
        ((fn_warp_ctor)CE(0xd77990))(m, vp, i, 0);
        fill_phase_vtable(m);
        *(void ***)m = &g_phase_vtable[1];
        g_phase_list_add(list, m);
        *(void **)((u8 *)m + 0x890) = *(void **)old_global(OLD_POINT_COLOUR);
        *(void **)((u8 *)m + 0x898) = *(void **)old_global(OLD_POINT_DEPTH);
        *((u8 *)m + 0x894) = 0;
        *((u8 *)m + 0x89c) = 0;
        g_lamp_phases[g_lamp_phase_count++] = m;
    }
    log_text("lamp phases created: ");
    log_dec(g_lamp_phase_count);
    log_text(" (CRenderPhaseWarpShadow 0..15, 1.0.4.0 code)\r\n");
    log_flush();
}

/* Jumped to from b00d0b, where 1.2.0.59 starts creating its lamp phases (flag 0x4000 set; ebx = viewport,
   ebp = phase list); goes on at b00d6c, after them. */
u32 g_after_lamp_phases;
__attribute__((naked, used)) void lamp_phase_thunk(void) {
    __asm__ volatile("pushal\n\t"
                     "pushl %ebp\n\t"
                     "pushl %ebx\n\t"
                     "calll _create_lamp_phases\n\t"
                     "addl $8, %esp\n\t"
                     "popal\n\t"
                     "jmpl *_g_after_lamp_phases");
}

/* One of the 16 lamp phases: a phase with the mod's vtable (sun.c) that is not the sun phase. The shadow cull asks
   this for every object and every phase of the game, so it is a test, not a search through g_lamp_phases. */
int is_lamp_phase(const void *ph) {
    return ph && ph != g_sun_phase && *(void *const *)ph == (void *)&g_phase_vtable[1];
}

/* ---------------------------------------------------------------- light selection */

/* The vehicle at 'address', or 0 if no vehicle is there (the vehicle pool [12e22a4]: storage, flags, size, slot
   size; flag 0x80 = free slot) */
#define CE_VEHICLE_POOL 0x12e22a4
static u8 *vehicle_at(u32 address) {
    const u8 *pool = *(const u8 *const *)CE(CE_VEHICLE_POOL);
    if (!pool || !address) return 0;
    u32 storage = *(const u32 *)pool, size = *(const u32 *)(pool + 8), slot_size = *(const u32 *)(pool + 0xc);
    if (address < storage || !slot_size || (address - storage) % slot_size) return 0;
    u32 index = (address - storage) / slot_size;
    if (index >= size || ((*(const u8 *const *)(pool + 4))[index] & 0x80)) return 0;
    return (u8 *)address;
}

/* For newer FusionFix's rules (FusionFixShadows = 1; vehicles.c), as its nightshadows.ixx sets them up per shadow:
   the vehicle the light of each lamp phase belongs to (a headlight's tracking id is its vehicle's address, +1 for
   a single headlight), and whether the light is outside (its scene light has no interior and is not a vehicle
   light). The entries were just filled from the scene lights ([103eed8], [150e240] of them, 0x80 bytes each:
   flags +0x48, tracking id +0x60, interior +0x68); entry +0xed = in use, +0xf8 = tracking id. A phase's light is the
   first scene light with its tracking id; one pass over the scene lights finds them for all 16 phases, and stops
   once every one is found. */
lamp_light g_lamp_lights[N_LAMP_PHASES];
void note_lamp_lights(void) {
    const u8 *entries = old_global(OLD_LIGHT_ENTRIES);
    const u8 *lights = *(const u8 *const *)CE(0x103eed8);
    i32 count = *(const i32 *)CE(0x150e240);
    lamp_light found[N_LAMP_PHASES];
    u32 ids[N_LAMP_PHASES], wanted = 0;               /* wanted: phases whose scene light is still to be found */
    for (u32 i = 0; i < N_LAMP_PHASES; i++) {
        const u8 *e = entries + i * 0x110;
        ids[i] = e[0xed] ? *(const u32 *)(e + 0xf8) : 0;
        found[i].vehicle = ids[i] ? vehicle_at(ids[i] & ~1u) : 0;
        found[i].outdoor = 0;
        if (ids[i]) wanted |= 1u << i;
    }
    for (i32 k = 0; lights && wanted && k < count; k++) {
        const u8 *light = lights + k * 0x80;
        u32 id = *(const u32 *)(light + 0x60);
        for (u32 w = wanted; w; w &= w - 1) {
            u32 i = (u32)__builtin_ctz(w);
            if (ids[i] != id) continue;
            found[i].outdoor = *(const i32 *)(light + 0x68) == -1 && !(*(const u32 *)(light + 0x48) & 0x100);
            wanted &= ~(1u << i);
        }
    }
    for (u32 i = 0; i < N_LAMP_PHASES; i++) g_lamp_lights[i] = found[i];
}

/* Called where 1.2.0.59 calls its own light selection 9277f0 (at 5c2adb; 1.0.4.0 calls 978b60 at 48f743).
   [fc3d00] = the number of shadow lights: 1.0.4.0's Shadow Density slider, which 1.2.0.59 had turned into the
   4-step Night Shadows option and the mod turns back (menu.c). When that could not be done (a FusionFix version
   that changed the same code), the steps count as 1.0.4.0's slider would: Off 0, Medium 8, High 12, Very High (and
   above) 16. Runs once a frame on the main thread, so FusionFix's options read in the background are taken over
   here (fusionfix.c). */
void light_selection(void) {
    shadows_per_frame();
    apply_ff_night_shadow_options();
    i32 lv = *(i32 *)CE(CE_PREF_SHADOW_DENSITY), count;
    if (g_density_slider) count = lv < 0 ? 0 : lv > 16 ? 16 : lv;
    else count = lv <= 0 ? 0 : lv == 1 ? 8 : lv == 2 ? 12 : 16;
    if (!g_lamps_outdoors && !is_interior()) count = 0;  /* FusionFix 5.x "Extra Night Shadows" Off */
    *(i32 *)old_global(OLD_SHADOW_COUNT) = count;
    ((void (*)(void))OLD_FN(978B60))();
    if (g_settings.fusionfix && g_ff_newer) note_lamp_lights();
}

/* ---------------------------------------------------------------- deferred lighting, per light
   1.0.4.0 88cde4 / 890e9a: slot = 974fe0(light id, static slot, flags); if it is not -1, 97a780(slot) sets
   dShadowParam*, dShadowOffsetScale and dShadowMatrix. Called from 1.2.0.59's ac1237 / ac124a and ac2ab1 / ac2ac4. */
i32 lamp_shadow_slot(i32 id, i32 stat, u32 flags) {
    if (!g_lamps_outdoors && !is_interior()) return -1;   /* Extra Night Shadows Off (5.x): FusionFix's meaning */
    return ((i32 (*)(i32, i32, u32))OLD_FN(974FE0))(id, stat, flags);
}
void lamp_shadow_vars(i32 slot) {
    ((void (*)(i32))OLD_FN(97A780))(slot);
    send_occlusion_switch();
}

/* ShadowLightOcclusionFix (settings.c). The shader of the lights that have a shadow (the Shadows folder's
   deferred_lighting.fxc, pixel shader 14; tools/patch_shadows.py) dims the light by the surface's baked ambient
   occlusion with 1.0.4.0's curve when register c199.x is 0 and with FusionFix's when it is 1. c199 is no shader
   variable's register there, so the game never sets it, and no other shader reads it from the device (the material
   shaders with the original stipple have a c199 of their own, defined inside them, which the device's value never
   reaches). The mod sends it itself: for every light drawn with a shadow, right after the light's shadow variables
   and through the device wrapper, as the game sends its own constants (the wrapper puts it into its command buffer
   or passes it on, in order with the light's draw). Sent for 0 as well, so the register is never what something
   else left in it. */
#define OCCLUSION_SWITCH 199
void send_occlusion_switch(void) {
    static const float values[2][4] = {{0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}};
    void *wrapper = *(void **)CE(CE_DEVICE_WRAPPER);
    if (wrapper) dev_set_pixel_shader_constant_f(wrapper, OCCLUSION_SWITCH, values[g_settings.occlusion_fix], 1);
}

/* 1.0.4.0 974f60, called by the scene update (8736c0) where 1.2.0.59 calls its own copy 925b10 (at ae4f23): the 16
   light entries and the 64 static slots are copied into the half of their double buffers selected by [10079f8]
   (1.2.0.59 1174790); the lighting (974fe0 / 97a780) reads the other half. Without it no light finds its shadow. */
static void copy_dwords(u8 *d, const u8 *s, u32 n) {
    u32 *a = (u32 *)d;
    const u32 *b = (const u32 *)s;
    for (n /= 4; n--;) *a++ = *b++;
}
void copy_light_entries(void) {
    u32 a = *(u32 *)CE(0x1174790) & 1;
    copy_dwords(old_global(0x12bd800) + a * 0x1100, old_global(OLD_LIGHT_ENTRIES), 0x1100);
    copy_dwords(old_global(0x12b4450) + (a << 14), old_global(0x12bfc20), 0x4000);
}
