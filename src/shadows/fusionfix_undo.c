/*
 * GTAIV.GraphicsRestore - shadows: FusionFix's changes to what casts shadows, undone (FusionFixShadows = 0).
 *
 * FusionFix changes the lights, models and scans the 1.0.4.0 shadow system takes in. With FusionFixShadows = 0 each
 * is put back to the game's own, so the shadows are 1.0.4.0's through and through; with 1 only the tree models are
 * (the tree models and the tree models' flags: FusionFix's changes to them break the 1.0.4.0 tree shadows).
 * Nothing here touches FusionFix's code or the bytes it changed: the game's values are worked out again further on,
 * or taken from the game's own copy of them on the stack, whichever FusionFix version is loaded.
 *
 *   vehicle lights    StoreStaticShadow (abcc50) for the 5 vehicle light calls (a3de90 / a3e070): the arguments the
 *                     game passed. FusionFix 5.x clears the shadow flag of the player's headlights (Extra Night
 *                     Shadows below "Lampposts and Headlights") and of the traffic's (always); newer versions also make
 *                     the player's headlights reach further and shine brighter, and give the traffic's headlights near
 *                     the camera a shadow (a3e059, the call that has none).
 *   car ground shadow its intensity, worked out again as the game does (a3dd30): FusionFix 5.x triples it while its
 *                     headlight shadows are on.
 *   lamp lights       the shadow flags of the lights of models (c1e5be..c1e611): newer FusionFix versions keep one
 *                     shadow per lamppost or traffic-light fixture and change the streetlights' flags by their
 *                     Streetlight Shadows option; 5.x removes the lamppost lights' at Extra Night Shadows Off.
 *   sun and interiors HandleMLOObjectsInScan (ae5f00): newer FusionFix versions send the sun phase through the
 *                     interior scan of the light shadows, so people and props inside interiors cast sun shadows.
 *   model flags       CBaseModelInfo::setFlags (9daee0): ExtraDynamicShadows (its .ini, default 2) lets hundreds of
 *                     models cast shadows that the game marks as casting none. 9 of them (ag_bigandbushy, azalea,
 *                     bholly, c_fern) are tree models, which the 1.0.4.0 sun shadow already draws as tree imposters:
 *                     as full models as well they cast a second, solid shadow. Their flags are the game's again
 *                     with FusionFixShadows = 1 as well.
 *   tree models       CModelInfoStore::allocateBaseModel (9dbd20): DynamicShadowsForTrees (default 1) makes trees
 *                     full models, which break the 1.0.4.0 tree shadows (batched trees and imposters, trees.c);
 *                     undone with FusionFixShadows = 1 as well.
 *   (FusionFix's replacement lamp models and its stipple texture: lamp_models.c and trees.c.)
 */
#include "shadows_internal.h"

static int from_fusionfix(u32 address) {
    return address >= g_ff_start && address < g_ff_end;
}

/* How far above a FusionFix hook function's call the game's call is looked for: past the hook function's own
   frame, which is up to 0x478 bytes of locals (its DynamicShadowsForTrees hook, 5.1.2 and newer) */
#define HOOK_FRAME_DWORDS 1024

/* The game's call that FusionFix's hook function was called for: 'ret' (that call's return address) found above
   sp, where the hook function's caller - the game - left it with its arguments above it; 0 if not found. Only used
   when the return address at sp[0] is inside FusionFix. */
static u32 *game_call_above(u32 *sp, u32 ret) {
    u32 top;
    __asm__("movl %%fs:4, %0" : "=r"(top));           /* TEB StackBase: never read past it */
    for (u32 k = 1; k < HOOK_FRAME_DWORDS && (u32)(sp + k + 1) <= top; k++)
        if (sp[k] == ret) return sp + k;
    return 0;
}

/* ---------------------------------------------------------------- vehicle lights and the car ground shadow */

/* The game's calls of StoreStaticShadow (abcc50; cdecl, 16 arguments: light attributes, type, flags, ...,
   shadow tracking id) for vehicle lights: where each returns to, and where the flags it pushes are (push imm32). */
#define GROUND_SHADOW_RETURN 0xa3de86
static const struct {
    u32 ret, flags_push;
    u8 no_shadow;                                     /* the call without a shadow: its tracking id is 0 */
} g_vehicle_light_calls[] = {
    {0xa3dfef, 0xa3dfe1, 0},                          /* player's headlights, 0x504 */
    {0xa3e004, 0xa3dff6, 0},                          /* traffic's headlights, 0x104 */
    {0xa3e05e, 0xa3e050, 1},                          /* vehicle light without a shadow, 0x100 */
    {0xa3e1cf, 0xa3e1c1, 0},                          /* player's headlight (second function), 0x504 */
    {0xa3e1e4, 0xa3e1d6, 0},                          /* traffic's headlight (second function), 0x104 */
};
#define N_VEHICLE_LIGHT_CALLS (sizeof g_vehicle_light_calls / sizeof *g_vehicle_light_calls)

static int vehicle_light_call(u32 ret) {
    for (u32 i = 0; i < N_VEHICLE_LIGHT_CALLS; i++)
        if (ret == CE(g_vehicle_light_calls[i].ret)) return (int)i;
    return -1;
}

/* For a call from FusionFix's hook function, which made its own call with copies of the game's arguments: the game's
   vehicle light call it was made for, and the game's arguments ('game'), or -1. In the order of the table, the first
   call whose return address, where game_call_above finds it (the nearest above sp), has the light attributes and
   position of this call after it. One pass over the stack finds where each return address is first: a word outside
   the range of the five is passed over at once (vehicle lights at night in traffic make many such calls a frame). */
static int wrapped_vehicle_light_call(u32 *sp, const u32 **game) {
    u32 *first[N_VEHICLE_LIGHT_CALLS] = {0};
    u32 lo = 0xffffffffu, hi = 0;                     /* the lowest and the highest of the return addresses */
    for (u32 i = 0; i < N_VEHICLE_LIGHT_CALLS; i++) {
        u32 ret = CE(g_vehicle_light_calls[i].ret);
        lo = ret < lo ? ret : lo;
        hi = ret > hi ? ret : hi;
    }
    u32 span = hi - lo, missing = (1u << N_VEHICLE_LIGHT_CALLS) - 1, top;
    __asm__("movl %%fs:4, %0" : "=r"(top));           /* TEB StackBase: never read past it */
    for (u32 k = 1; missing && k < HOOK_FRAME_DWORDS && (u32)(sp + k + 1) <= top; k++) {
        if (sp[k] - lo > span) continue;
        for (u32 i = 0; i < N_VEHICLE_LIGHT_CALLS; i++)
            if ((missing >> i & 1) && sp[k] == CE(g_vehicle_light_calls[i].ret)) {
                first[i] = sp + k;
                missing &= ~(1u << i);
            }
    }
    for (u32 i = 0; i < N_VEHICLE_LIGHT_CALLS; i++) {
        const u32 *at = first[i];
        if (at && at[1] == sp[1] && at[6] == sp[6]) { /* the same light attributes and position */
            *game = at;
            return (int)i;
        }
    }
    return -1;
}

/* the address 'r' returns to, followed through a "jmp rel32" there: a hook on the call instruction itself (as
   FusionFix's on the call at a3e059) runs the call from a copy that jumps back to the game */
static u32 through_jump(u32 r) {
    const u8 *p = (const u8 *)r;
    if (p[0] != 0xE9) return r;
    i32 rel;
    memcpy(&rel, p + 1, 4);
    return r + 5 + (u32)rel;
}

/* The intensity the game gives the car's ground shadow (a3dd30, 1.2.0.59 a3dd9e..a3de14, the same instructions in the
   same order): the cached direction [12e23e0] dotted with the vector at [frame+0x10], at least 0, times the
   function's argument at [frame+0x24] and the time-of-day factor (timecycle value at [15e8920 + 0x210 * buffer]
   between [103ccc8] and [103cccc], clamped to 0..[fe88e8]). 'frame' is that function's ebp. */
u32 g_gs_direction, g_gs_buffer, g_gs_timecycle, g_gs_range, g_gs_max;   /* CE(...) of those globals */
__attribute__((naked, used)) static void ground_shadow_intensity(u32 frame, float *result) {
    __asm__ volatile("pushl %ebx\n\t"
                     "movl 8(%esp), %ebx\n\t"             /* frame */
                     "movl 0x10(%ebx), %edx\n\t"
                     "movl _g_gs_direction, %eax\n\t"
                     "movss (%eax), %xmm1\n\t"
                     "movss 4(%eax), %xmm0\n\t"
                     "movss 8(%eax), %xmm4\n\t"
                     "xorps %xmm3, %xmm3\n\t"
                     "movss 4(%edx), %xmm2\n\t"
                     "mulss %xmm0, %xmm2\n\t"
                     "movss (%edx), %xmm0\n\t"
                     "mulss %xmm1, %xmm0\n\t"
                     "addss %xmm0, %xmm2\n\t"
                     "movss 8(%edx), %xmm0\n\t"
                     "mulss %xmm4, %xmm0\n\t"
                     "addss %xmm0, %xmm2\n\t"
                     "comiss %xmm3, %xmm2\n\t"
                     "ja 1f\n\t"
                     "movaps %xmm3, %xmm2\n"
                     "1:\n\t"
                     "movl _g_gs_buffer, %eax\n\t"
                     "movl (%eax), %eax\n\t"
                     "movl _g_gs_range, %ecx\n\t"
                     "movss 4(%ecx), %xmm0\n\t"
                     "imull $0x210, %eax, %eax\n\t"
                     "addl _g_gs_timecycle, %eax\n\t"
                     "movss (%eax), %xmm4\n\t"
                     "subss (%ecx), %xmm4\n\t"
                     "subss (%ecx), %xmm0\n\t"
                     "divss %xmm0, %xmm4\n\t"
                     "comiss %xmm4, %xmm3\n\t"
                     "ja 2f\n\t"
                     "movl _g_gs_max, %eax\n\t"
                     "movss (%eax), %xmm3\n\t"
                     "comiss %xmm3, %xmm4\n\t"
                     "ja 2f\n\t"
                     "movaps %xmm4, %xmm3\n"
                     "2:\n\t"
                     "mulss 0x24(%ebx), %xmm2\n\t"
                     "mulss %xmm3, %xmm2\n\t"
                     "movl 12(%esp), %eax\n\t"
                     "movss %xmm2, (%eax)\n\t"
                     "popl %ebx\n\t"
                     "retl");
}
u32 g_gs_threshold;                                   /* CE(0xfe870c): the game stores the shadow above this */

/* Called at the start of StoreStaticShadow with the registers the call left (pushal frame: f[0] edi, f[1] esi,
   f[2] ebp, ...; f[8] the return address, f[9..24] the 16 arguments). Returns 1 when the call is to be left out,
   as the game would not have made it. */
__attribute__((used)) int store_shadow_hook(u32 *f) {
    u32 *sp = f + 8;
    u32 r = sp[0];
    if (r == CE(GROUND_SHADOW_RETURN)) {              /* the game's own call (FusionFix 5.x changed the value before) */
        float v;
        ground_shadow_intensity(f[2], &v);
        float threshold;
        memcpy(&threshold, (const void *)g_gs_threshold, 4);
        if (!(v > threshold)) return 1;               /* comiss / jbe at a3de18: no call */
        memcpy(&sp[8], &v, 4);
        return 0;
    }
    const u32 *game = 0;                              /* the game's arguments, when FusionFix's hook copied them */
    int call = vehicle_light_call(through_jump(r));
    if (call < 0 && from_fusionfix(r)) call = wrapped_vehicle_light_call(sp, &game);
    if (call < 0) return 0;
    log_first_call(STEP_VEHICLE_LIGHT, "vehicle light as the game adds it (FusionFixShadows = 0)");
    if (game) {
        for (u32 i = 1; i <= 16; i++) sp[i] = game[i];
    } else {                                          /* changed in place: flags (and the tracking id) */
        sp[3] = *(const u32 *)(CE(g_vehicle_light_calls[call].flags_push) + 1);
        if (g_vehicle_light_calls[call].no_shadow) sp[16] = 0;
    }
    return 0;
}

/* The first 10 bytes of abcc50 jump here; store_shadow_hook sees the registers and the stack as they were at the
   call, then the call goes on in a copy of those bytes and the rest of abcc50 (g_store_shadow_rest), or returns
   at once (cdecl: the caller removes the arguments). */
u32 g_store_shadow_rest;
__attribute__((naked, used)) static void store_shadow_detour(void) {
    __asm__ volatile("pushal\n\t"
                     "pushl %esp\n\t"
                     "calll _store_shadow_hook\n\t"
                     "addl $4, %esp\n\t"
                     "testl %eax, %eax\n\t"
                     "popal\n\t"
                     "jne 1f\n\t"
                     "jmpl *_g_store_shadow_rest\n"
                     "1:\n\t"
                     "retl");
}

/* ---------------------------------------------------------------- lamp lights
   At c1e61b (after FusionFix's hook at c1e615, in place of "mov dword ptr [esp+0x4c], 0" and 3 nops): the light's
   flags as c1e5be..c1e611 make them - 1, | 2 (static shadow) if [ebp+0x34] and the effect's flags (edi+0x4c) have
   0x4000, | 4 (dynamic shadow) if [ebp+0x38] and 0x8000, | 8 for 0x80000, | 0x10 for 0x100000 - in ecx and
   [esp+0x18], then the replaced instruction, and the flags that "test cl, 6" at c1e618 leaves for c1e623. */
__attribute__((naked, used)) static void lamp_light_flags(void) {
    __asm__ volatile("movl 0x4c(%edi), %eax\n\t"
                     "movl $1, %ecx\n\t"
                     "cmpb $0, 0x34(%ebp)\n\t"
                     "je 1f\n\t"
                     "testl $0x4000, %eax\n\t"
                     "je 1f\n\t"
                     "movl $3, %ecx\n"
                     "1:\n\t"
                     "cmpb $0, 0x38(%ebp)\n\t"
                     "je 2f\n\t"
                     "testl $0x8000, %eax\n\t"
                     "je 2f\n\t"
                     "orl $4, %ecx\n"
                     "2:\n\t"
                     "testl $0x80000, %eax\n\t"
                     "je 3f\n\t"
                     "orl $8, %ecx\n"
                     "3:\n\t"
                     "testl $0x100000, %eax\n\t"
                     "je 4f\n\t"
                     "orl $0x10, %ecx\n"
                     "4:\n\t"
                     "movl %ecx, 0x1c(%esp)\n\t"           /* the caller's [esp+0x18] */
                     "movl $0, 0x50(%esp)\n\t"             /* the caller's [esp+0x4c] */
                     "testb $6, %cl\n\t"
                     "retl");
}

/* ---------------------------------------------------------------- the sun and interiors
   HandleMLOObjectsInScan (ae5f00; cdecl entity, ?, phase). For the sun phase, its own copy of ae5f00..ae5f22 and of
   the game's branch at ae5f24 ("cmp [phase+0x3c], 0; jne ae5f63": the sun phase is of type 1), going on in the game's
   code at ae5f63 or ae5f88, so whatever was changed at ae5f24..ae5f33 does not apply to it. Every other phase runs
   the function as it is (g_mlo_scan_rest: a copy of its first 6 bytes). */
u32 g_mlo_scan_rest, g_mlo_at_ae5f63, g_mlo_at_ae5f88, g_model_infos;
__attribute__((naked, used)) static void mlo_scan_thunk(void) {
    __asm__ volatile("movl 0xc(%esp), %eax\n\t"
                     "testl %eax, %eax\n\t"
                     "je 9f\n\t"
                     "cmpl _g_sun_phase, %eax\n\t"
                     "jne 9f\n\t"
                     "pushl %esi\n\t"                      /* ae5f00 */
                     "pushl %edi\n\t"
                     "movl 0xc(%esp), %edi\n\t"
                     "movswl 0x2e(%edi), %eax\n\t"
                     "movl _g_model_infos, %ecx\n\t"
                     "movl (%ecx,%eax,4), %ecx\n\t"
                     "movl %ecx, 0xc(%esp)\n\t"
                     "movl (%ecx), %eax\n\t"
                     "movl 0xc(%eax), %eax\n\t"
                     "calll *%eax\n\t"
                     "movl 0x14(%esp), %esi\n\t"
                     "cmpb $2, %al\n\t"                    /* ae5f20 */
                     "jne 1f\n\t"
                     "cmpl $0, 0x3c(%esi)\n\t"             /* ae5f24 as in the game */
                     "je 2f\n\t"
                     "jmpl *_g_mlo_at_ae5f63\n"
                     "1:\n\t"
                     "jmpl *_g_mlo_at_ae5f88\n"
                     "2:\n\t"                              /* a phase of type 0 (never the sun): back to the start */
                     "movl %edi, 0xc(%esp)\n\t"
                     "popl %edi\n\t"
                     "popl %esi\n"
                     "9:\n\t"
                     "jmpl *_g_mlo_scan_rest");
}

/* ---------------------------------------------------------------- model flags and tree models */

/* setFlags (9daee0; cdecl model, flags, ?) called from FusionFix's ExtraDynamicShadows hook on the game's call at
   9d7622: the flags become the game's again (its arguments are above the call's return address, 9d7627). With
   FusionFixShadows = 1 only a tree model's: flag 8 in the game's flags, which the game sets for every model it makes
   an instance (tree) model (9d75c9). */
__attribute__((used)) void model_flags_hook(u32 *sp) {
    if (!from_fusionfix(sp[0])) return;
    u32 *game = game_call_above(sp, CE(0x9d7627));
    if (game && game[1] == sp[1] && (!g_settings.fusionfix || (game[2] & 8))) sp[2] = game[2];
}
u32 g_set_flags_rest;
__attribute__((naked, used)) static void model_flags_thunk(void) {
    __asm__ volatile("pushal\n\t"
                     "leal 32(%esp), %eax\n\t"
                     "pushl %eax\n\t"
                     "calll _model_flags_hook\n\t"
                     "addl $4, %esp\n\t"
                     "popal\n\t"
                     "jmpl *_g_set_flags_rest");
}

/* allocateBaseModel (9dbd20; cdecl name) called by FusionFix's DynamicShadowsForTrees hook on the game's call of
   allocateInstanceModel (9dbd90) at 9d75d5: the instance model the game asked for is allocated instead. The
   nearest of the two calls' return addresses above the hook function, with the same name after it, is the call
   being made (9d75c7: the game asked for a base model). */
__attribute__((used)) int base_model_hook(u32 *sp) {
    if (!from_fusionfix(sp[0])) return 0;
    u32 top;
    __asm__("movl %%fs:4, %0" : "=r"(top));
    for (u32 k = 1; k + 1 < HOOK_FRAME_DWORDS && (u32)(sp + k + 2) <= top; k++) {
        if (sp[k + 1] != sp[1]) continue;
        if (sp[k] == CE(0x9d75c7)) return 0;
        if (sp[k] == CE(0x9d75da)) return 1;
    }
    return 0;
}
u32 g_alloc_base_rest, g_alloc_instance;
__attribute__((naked, used)) static void base_model_thunk(void) {
    __asm__ volatile("pushal\n\t"
                     "leal 32(%esp), %eax\n\t"
                     "pushl %eax\n\t"
                     "calll _base_model_hook\n\t"
                     "addl $4, %esp\n\t"
                     "testl %eax, %eax\n\t"
                     "popal\n\t"
                     "jne 1f\n\t"
                     "jmpl *_g_alloc_base_rest\n"
                     "1:\n\t"
                     "jmpl *_g_alloc_instance");
}

/* ---------------------------------------------------------------- start-up */

/* "jmp thunk" and nops over the first n bytes (whole instructions, as expected) of the game's function at 'at';
   returns the copy of those bytes that goes on with the function, or 0 when they are not as expected */
static u32 hook_head(u32 at, const u8 *expected, u32 n, void *thunk, const char *what) {
    if (!expect_code(at, expected, n, what)) return 0;
    u32 rest = (u32)function_head_copy(at, n);
    if (!rest) return 0;
    u8 jmp[16] = {0xE9};
    u32 rel = (u32)thunk - (CE(at) + 5);
    memcpy(jmp + 1, &rel, 4);
    for (u32 i = 5; i < n; i++) jmp[i] = 0x90;
    write_code(at, jmp, n);
    return rest;
}

/* Trees as full models (DynamicShadowsForTrees) are undone whatever FusionFixShadows says: 1.0.4.0's sun shadow
   draws trees as batched trees and tree imposters, and full tree models break the tree shadows. So are the shadows
   ExtraDynamicShadows gives tree models (model_flags_hook): those would be drawn on top of the imposters'. */
static void install_tree_models_undo(void) {
    u8 alloc_base[5] = {0xA1, 0, 0, 0, 0}, alloc_instance[5] = {0xA1, 0, 0, 0, 0};
    u32 base_count = CE(0x103ad68), instance_count = CE(0x103ad74);
    memcpy(alloc_base + 1, &base_count, 4);
    memcpy(alloc_instance + 1, &instance_count, 4);
    g_alloc_instance = CE(0x9dbd90);
    if (expect_code(0x9dbd90, alloc_instance, 5, "instance model allocation") &&
        (g_alloc_base_rest = hook_head(0x9dbd20, alloc_base, 5, (void *)base_model_thunk, "base model allocation")))
        log_text("tree models: the game's (FusionFix's DynamicShadowsForTrees undone, as the 1.0.4.0 tree shadows "
                 "need)\r\n");
    static const u8 set_flags[8] = {0xFF, 0x74, 0x24, 0x08, 0xFF, 0x74, 0x24, 0x08};
    if ((g_set_flags_rest = hook_head(0x9daee0, set_flags, 8, (void *)model_flags_thunk, "model flags")))
        log_text(g_settings.fusionfix
                     ? "model shadow flags: the game's for tree models (FusionFix's ExtraDynamicShadows undone for "
                       "them), FusionFix's for the rest\r\n"
                     : "model shadow flags: the game's (FusionFix's ExtraDynamicShadows undone)\r\n");
}

void install_fusionfix_undo(void) {
    install_tree_models_undo();
    if (g_settings.fusionfix) {
        log_text("FusionFix's other changes to what casts shadows: kept (FusionFixShadows = 1)\r\n");
        return;
    }
    /* vehicle lights and the car ground shadow */
    static const u8 store_shadow[10] = {0xFF, 0x74, 0x24, 0x40, 0xF3, 0x0F, 0x10, 0x44, 0x24, 0x38};
    static const u8 ground_shadow[4] = {0x0F, 0x2F, 0x15, 0};   /* comiss xmm2, [threshold] at a3de18 */
    static const u8 pushes[5][5] = {{0x68, 0x04, 0x05, 0, 0}, {0x68, 0x04, 0x01, 0, 0}, {0x68, 0x00, 0x01, 0, 0},
                                    {0x68, 0x04, 0x05, 0, 0}, {0x68, 0x04, 0x01, 0, 0}};
    int ok = expect_code(0xa3de18, ground_shadow, 3, "car ground shadow") &&
             *(const u32 *)CE(0xa3de1b) == CE(0xfe870c) && calls_to(0xa3de81, 0xabcc50);
    for (u32 i = 0; ok && i < N_VEHICLE_LIGHT_CALLS; i++)
        ok = expect_code(g_vehicle_light_calls[i].flags_push, pushes[i], 5, "vehicle light flags");
    g_gs_direction = CE(0x12e23e0);
    g_gs_buffer = CE(0x1174790);
    g_gs_timecycle = CE(0x15e8920);
    g_gs_range = CE(0x103ccc8);
    g_gs_max = CE(0xfe88e8);
    g_gs_threshold = CE(0xfe870c);
    if (ok) ok = (g_store_shadow_rest = hook_head(0xabcc50, store_shadow, 10, (void *)store_shadow_detour,
                                                  "StoreStaticShadow")) != 0;
    log_text(ok ? "vehicle lights and the car ground shadow: as the game adds them\r\n"
                : "vehicle lights: code not as expected - FusionFix's changes to them stay\r\n");

    /* lamp lights */
    static const u8 flags_tail[8] = {0xC7, 0x44, 0x24, 0x4C, 0, 0, 0, 0};
    static const u8 flags_head[13] = {0x80, 0x7D, 0x34, 0x00, 0xB9, 0x01, 0, 0, 0, 0x89, 0x4C, 0x24, 0x18};
    if (expect_code(0xc1e5be, flags_head, 13, "lamp light flags") &&
        expect_code(0xc1e61b, flags_tail, 8, "lamp light flags")) {
        u8 call[8] = {0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90};
        u32 rel = (u32)lamp_light_flags - (CE(0xc1e61b) + 5);
        memcpy(call + 1, &rel, 4);
        write_code(0xc1e61b, call, 8);
        log_text("lamp lights: their shadow flags as the game sets them\r\n");
    }

    /* the sun and interiors */
    u8 mlo[0x24] = {0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x0F, 0xBF, 0x47, 0x2E, 0x8B, 0x0C, 0x85, 0, 0, 0, 0, 0x89,
                    0x4C, 0x24, 0x0C, 0x8B, 0x01, 0x8B, 0x40, 0x0C, 0xFF, 0xD0, 0x8B, 0x74, 0x24, 0x14, 0x3C, 0x02,
                    0x75, 0x64};
    g_model_infos = CE(CE_MODEL_INFOS);
    memcpy(mlo + 13, &g_model_infos, 4);
    g_mlo_at_ae5f63 = CE(0xae5f63);
    g_mlo_at_ae5f88 = CE(0xae5f88);
    if (expect_code(0xae5f00, mlo, sizeof mlo, "interior scan") &&
        (g_mlo_scan_rest = hook_head(0xae5f00, mlo, 6, (void *)mlo_scan_thunk, "interior scan")))
        log_text("sun phase and interiors: as the game scans them\r\n");

}
