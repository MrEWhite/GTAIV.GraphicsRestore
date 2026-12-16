/*
 * GTAIV.GraphicsRestore - shadows: vehicles and the people in them in shadows.
 *
 * 1.0.4.0's list draw (86dbb0, transplanted) decides about vehicles for the sun and for the lamps alike: no vehicles
 * between 20:00 and 06:00 (its hour test, tp_clock_hour), and nobody sitting inside a vehicle (its occupant test).
 * The sun shadow always keeps these rules.
 *
 * With FusionFixShadows = 1, lamp and headlight shadows follow FusionFix's options (fusionfix.c), as FusionFix makes
 * them in 1.2.0.59's own shadows:
 *   - Vehicle Night Shadows adds the vehicles, also at night (night_vehicles_draw); a vehicle then stays out of the
 *     shadow of a light mounted on it, and with 5.x headlight shadows also the player's car and the people in it.
 *   - people inside vehicles are drawn into lamp shadows: in 5.x with Vehicle Night Shadows, in newer versions always.
 *   - 5.x "Lampposts and Headlights": no vehicles and nobody inside one in lamp shadows.
 *   - newer versions: a vehicle and the people in it stay out of the shadow of its own headlights; for the other
 *     lights outside (not in an interior, not on a vehicle), Streetlight Shadows "Scenery" (and "Off") leaves people
 *     and vehicles out, "Scenery and people" vehicles and the people inside them.
 * vehicle_left_out_of_lamp_shadow (called by the shadow cull, sun.c) applies those rules.
 */
#include "shadows_internal.h"

/* ---------------------------------------------------------------- the hour test
   1.0.4.0 473dd0 returns the game hour (the override [107ad8c] if it is not -1, else [107ad84]; 1.2.0.59 [1295854]
   and [1295848]). Its only caller is the vehicle test of the list draw (86dfe5: hour >= 20 or < 6 -> vehicles are
   not drawn). For the draws of Vehicle Night Shadows (below; 1.2.0.59's list draw, which FusionFix's draws go
   through, has no hour test) it reports noon. */
static u8 g_drawing_night_vehicles;                   /* main thread: inside night_vehicles_draw */
__attribute__((used)) u32 tp_clock_hour(void) {
    if (g_drawing_night_vehicles) return 12;
    i32 o = *(i32 *)CE(0x1295854);
    return o != -1 ? (u32)o : *(u32 *)CE(0x1295848);
}

/* ---------------------------------------------------------------- people inside vehicles
   The list draw's occupant test (1.0.4.0 86e010..86e02d, with 1.2.0.59's field offsets):
     cmp edx, 3; jne 86e02e                              not a ped: drawn
     test byte [esi+0x26c], 4; je 86e02e                 not in a vehicle: drawn
     test dword [esi+0x270], 0x10000000; je 86e114       in a vehicle: left out, unless that flag is set
   The last test (86e01e, 10 bytes) becomes "call occupant_test" and a 5-byte nop. occupant_test makes the same
   test or, while people inside vehicles are drawn into the phase being drawn (g_occupants_drawn), leaves ZF clear,
   so that the je is not taken (86e02e sets its own flags first). set_occupants_for_phase decides it before each
   shadow phase queues its draws (sun.c phase_render), on the main thread, which also runs the phase's list draws. */
u8 g_occupants_drawn;
__attribute__((naked, used)) static void occupant_test(void) {
    __asm__ volatile("cmpb $0, _g_occupants_drawn\n\t"
                     "jne 1f\n\t"                         /* drawn: ZF is clear */
                     "testl $0x10000000, 0x270(%esi)\n"
                     "1:\n\t"
                     "retl");
}
/* FusionFix draws people inside vehicles into lamp shadows: 5.x with Vehicle Night Shadows (its hook at ae3736),
   newer versions always (with the exclusions of vehicle_left_out_of_lamp_shadow) */
void set_occupants_for_phase(void *phase) {
    g_occupants_drawn = g_settings.fusionfix && is_lamp_phase(phase) && (g_ff_newer || g_vehicle_night_shadows);
}

/* ---------------------------------------------------------------- Vehicle Night Shadows, as in FusionFix
   FusionFix (nightshadows.ixx), in the per-bucket shadow draw of a lamp phase (bucket argument -1), after the
   technique group is set and before list 2, when bVehicleNightShadows: pushes the forced technique 'wd_local',
   draws entity lists 0 and 1 (no pass, mode 0, bucket -1) and pops it. Here the lists are drawn by the transplanted
   1.0.4.0 list draw, at every hour (tp_clock_hour) as 1.2.0.59's draws them. The place is
   1.0.4.0 86eab7 ("cmp byte [esp+0xf],0; pop ebp; je 86eadc") in the per-bucket draw 86e7c0, the same place as
   FusionFix's ae4236 in 1.2.0.59's ae3de0 (which the mod's phases do not use). */
static i32 g_wd_local = -1;
typedef void *(__attribute__((thiscall)) *fn_push_ctor)(void *, i32);
__attribute__((used)) void night_vehicles_draw(u32 bucket, u32 arg, u32 flag) {
    if (flag || !g_vehicle_night_shadows) return;
    if (g_wd_local < 0) g_wd_local = ((i32 (*)(const char *))CE(0x42ef30))("wd_local");   /* registerTechniqueGroup */
    void *(*alloc)(u32, u32) = (void *(*)(u32, u32))CE(0x8dc3a0);     /* render command allocation */
    void (*submit)(void *) = (void (*)(void *))CE(0x499e30);
    void *c = alloc(0xc, 0);                          /* CShaderFx_PushForcedTechnique (ctor 8dc290, vtable e81d2c) */
    if (c) c = ((fn_push_ctor)CE(0x8dc290))(c, g_wd_local);
    submit(c);
    g_drawing_night_vehicles = 1;
    ((void (*)(u32, u32, u32, u32, u32))OLD_FN(86DBB0))(bucket, 0, 0, 0, arg);
    ((void (*)(u32, u32, u32, u32, u32))OLD_FN(86DBB0))(bucket, 1, 0, 0, arg);
    g_drawing_night_vehicles = 0;
    u32 *q = alloc(8, 0);                             /* CShaderFx_PopForcedTechnique (vtable ea76c4), as ae427a */
    if (q) {
        u32 *ctr = (u32 *)CE(0x10327a0);
        q[0] = CE(0xe7e048);
        q[1] ^= (q[1] ^ *ctr) & 0x3fff;
        (*ctr)++;
        q[0] = CE(0xea76c4);
    }
    submit(q);
}
/* "cmp byte [esp+0xf],0; pop ebp" at 86eab7 becomes "pop ebp; call night_vehicles_thunk", which calls
   night_vehicles_draw(bucket = edi, list argument = esi, flag = [esp+0xf]: 0 in lamp phases) and then makes the
   compare, whose flags the je after the call reads. */
__attribute__((naked, used)) void night_vehicles_thunk(void) {
    __asm__ volatile("pushal\n\t"
                     "movzbl 0x2f(%esp), %eax\n\t"
                     "pushl %eax\n\t"
                     "pushl %esi\n\t"
                     "pushl %edi\n\t"
                     "calll _night_vehicles_draw\n\t"
                     "addl $12, %esp\n\t"
                     "popal\n\t"
                     "cmpb $0, 0xf(%esp)\n\t"
                     "retl");
}

/* ---------------------------------------------------------------- start-up: the two places in the 1.0.4.0 code */
int install_vehicles(void) {
    static const u8 night_site[8] = {0x80, 0x7C, 0x24, 0x0F, 0x00, 0x5D, 0x74, 0x1D};   /* 86eab7 */
    static const u8 occupant_site[30] = {0x83, 0xFA, 0x03, 0x75, 0x19,                    /* 86e010 */
                                         0xF6, 0x86, 0x6C, 0x02, 0x00, 0x00, 0x04, 0x74, 0x10,
                                         0xF7, 0x86, 0x70, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10,
                                         0x0F, 0x84, 0xE6, 0x00, 0x00, 0x00};
    u8 *v = OLD_CODE_AT(86E7C0, 0x86eab7);
    u8 *t = OLD_CODE_AT(86DBB0, 0x86e01e);
    if (memcmp(v, night_site, sizeof night_site) ||
        memcmp(OLD_CODE_AT(86DBB0, 0x86e010), occupant_site, sizeof occupant_site)) {
        log_text("list draw code not as expected - nothing was patched.\r\n");
        return 0;
    }
    u32 rel = (u32)night_vehicles_thunk - (u32)(v + 6);
    v[0] = 0x5D;                                      /* pop ebp */
    v[1] = 0xE8;                                      /* call night_vehicles_thunk */
    memcpy(v + 2, &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), v, 6);
    static const u8 nop5[5] = {0x0F, 0x1F, 0x44, 0x00, 0x00};
    rel = (u32)occupant_test - (u32)(t + 5);
    t[0] = 0xE8;                                      /* call occupant_test */
    memcpy(t + 1, &rel, 4);
    memcpy(t + 5, nop5, 5);
    FlushInstructionCache(GetCurrentProcess(), t, 10);
    return 1;
}

/* ---------------------------------------------------------------- which vehicles stay out of a lamp shadow */

/* the vehicle's driver or one of its 8 passengers (vehicle +0xf50) */
static int occupant_of(const u8 *vehicle, const void *ent) {
    void *const *occupants = (void *const *)(vehicle + 0xf50);
    for (int i = 0; i < 9; i++)
        if (occupants[i] == ent) return 1;
    return 0;
}

/* FusionFix 5.x's hook at ae3736, at "Lampposts and Headlights + Vehicle Night Shadows": lamp phases leave out the
   player's vehicle and everyone in it while its lights are on and not broken, so its own headlights do not shadow
   it. */
static int player_car_left_out(void *ent) {
    u8 *car = ((u8 *(*)(void))CE(0x93f1c0))();       /* CPlayer::findPlayerCar */
    if (!car || !car[0xf15]) return 0;                /* lights off */
    u32 type = *(u32 *)(car + 0x1304);
    if (type == 0 && car[0x1190] && car[0x1191]) return 0;     /* automobile, both headlights broken */
    if (type == 1 && (car[0x1190] || car[0x1191])) return 0;   /* bike, headlight broken */
    return ent == car || occupant_of(car, ent);
}

/* A vehicle is left out of the shadow of a light mounted on it (its own headlights): the phase's light position
   (1.0.4.0 entry +0xc0, the one the lamp scan uses) lies inside the vehicle's model box (model info +0x20 min,
   +0x30 max) grown by 0.5 m, in the vehicle's frame (matrix at [ent+0x20]: rows right, forward, up; position at
   +0x30). Only with FusionFixShadows = 1, whose options bring vehicles into lamp shadows at night. People in the
   vehicle are not affected. */
static int lit_by_own_light(void *ent, u32 li) {
    if (ENTITY_TYPE(ent) != ENTITY_VEHICLE) return 0;
    const float *m = *(const float **)((u8 *)ent + 0x20);
    i32 mi_idx = ENTITY_MODEL_INDEX(ent);
    if (!m || mi_idx < 0) return 0;
    const u8 *mi = ((u8 **)CE(CE_MODEL_INFOS))[mi_idx];
    if (!mi) return 0;
    static u8 *entries;                               /* the light entries (old_global searches its ranges) */
    if (!entries) entries = old_global(OLD_LIGHT_ENTRIES);
    const float *P = (const float *)(entries + li * 0x110 + 0xc0);
    float d[3] = {P[0] - m[12], P[1] - m[13], P[2] - m[14]};
    const float *lo = (const float *)(mi + 0x20), *hi = (const float *)(mi + 0x30);
    float l[3];                                       /* light position in the vehicle's frame */
    int in_box = 1;
    for (int k = 0; k < 3; k++) {
        l[k] = d[0] * m[4 * k] + d[1] * m[4 * k + 1] + d[2] * m[4 * k + 2];
        if (l[k] < lo[k] - 0.5f || l[k] > hi[k] + 0.5f) in_box = 0;
    }
    if (in_box) return 1;
    /* 1.2.0.59 puts a car's headlight shadow light at (middle of the two headlights, y of the vehicle's bounding
       box from its virtual function +0x64, headlight height) in the car's frame (a3fca5..a3fd98, also a3ff30 and
       a40280). That box comes from the physics bounds and can reach past the model box, so match that rule too. */
    void **vt = *(void ***)ent;
    const float *bb = ((const float *(__attribute__((thiscall)) *)(void *))vt[0x64 / 4])(ent);
    if (bb && l[1] > bb[1] - 0.5f && l[1] < bb[1] + 0.5f && l[0] > -3.0f && l[0] < 3.0f && l[2] > -1.5f &&
        l[2] < 4.0f)
        return 1;
    return 0;
}

/* 1 if the object stays out of this lamp phase's shadow before 1.0.4.0's own cull is asked (sun.c) */
int vehicle_left_out_of_lamp_shadow(void *ent, void *phase) {
    if (!g_settings.fusionfix) return 0;              /* 1.0.4.0: its own cull and list draw decide */
    u32 light = *(u32 *)((u8 *)phase + 0x940) & 15;
    u32 type = ENTITY_TYPE(ent);
    int in_vehicle = type == ENTITY_PED && PED_IN_VEHICLE(ent);
    if (g_ff_newer) {                                 /* nightshadows.ixx SetUpExclusions / IsExcluded */
        if (lit_by_own_light(ent, light)) return 1;
        const lamp_light *l = &g_lamp_lights[light];
        if (l->vehicle) return ent == l->vehicle || occupant_of(l->vehicle, ent);
        if (!l->outdoor) return 0;                    /* Streetlight Shadows is about lights outside */
        if (g_streetlight_casters < 3 && (type == ENTITY_VEHICLE || in_vehicle)) return 1;
        return g_streetlight_casters < 2 && type == ENTITY_PED;
    }
    if (g_vehicle_night_shadows) {
        if (g_ff_headlights && player_car_left_out(ent)) return 1;
        return lit_by_own_light(ent, light);
    }
    return type == ENTITY_VEHICLE || in_vehicle;      /* "Lampposts and Headlights": no vehicles, no one inside one */
}
