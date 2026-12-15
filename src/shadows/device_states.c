/*
 * GTAIV.GraphicsRestore - shadows: 1.0.4.0's Direct3D render and sampler states for every shadow phase.
 *
 * RAGE's device wrapper ([17ed8d8]; 1.0.4.0 [15d6e50]) remembers the last value it passed on for every render state
 * (table at 17ed9a8, 0xfffffffe = not known) and sampler state (17edda8 + 4 * (sampler * 16 + state)), and drops a
 * call that sets the value it remembers. Code that talks to the real device ([wrapper + 0x11ac]) directly, as
 * FusionFix's post-processing and overlays do, changes the device behind those tables, so a value the shadow
 * code asks for may never reach the device.
 * Captures showed it: in 1.0.4.0 every shadow draw ran with ALPHAFUNC NOTEQUAL, DESTBLENDALPHA ONE, BLENDFACTOR 0
 * and the stipple sampler (s10) point/wrap; in 1.2.0.59 with ALPHAFUNC ALWAYS or GREATER, DESTBLENDALPHA ZERO,
 * SHADEMODE FLAT, s10 linear/clamp and s0 MAXANISOTROPY 1 - none of them set anywhere in those frames.
 *
 * So at the start of every 1.0.4.0 shadow phase (on the render thread, device_states_begin):
 *   1. every state the wrapper has a value for is put on the device with that value;
 *   2. the states 1.0.4.0 never changes within a frame get 1.0.4.0's values (all 1.0.4.0 captures agree on them),
 *      in the wrapper's table too;
 *   3. states no RAGE code sets get the Direct3D 9 defaults (1.0.4.0 never set them).
 * At the end of the phase (device_states_end) every state the phase did not set itself is put back as it was, on
 * the device and in the wrapper's tables, so the rest of the frame runs exactly as before.
 */
#include "shadows_internal.h"
#include "../core/d3d9.h"

/* the device wrapper (1.2.0.59) */
#define CE_DEVICE_WRAPPER  0x17ed8d8   /* pointer to it */
#define CE_RS_CACHE        0x17ed9a8   /* remembered render states */
#define CE_SS_CACHE        0x17edda8   /* remembered sampler states */

#define RS_UNKNOWN 0xfffffffeu

/* 1.0.4.0's values of the RAGE-managed render states it never changes within a frame (9 captures, all equal) */
static const u8 g_old_rs_id[] = {8, 25, 53, 54, 171, 175, 186, 187, 192, 193, 195, 206, 207, 208, 209};
static const u32 g_old_rs_value[] = {3, 6, 1, 1, 1, 0, 1, 1, 15, 0, 0, 0, 2, 2, 1};
/* render states no RAGE code sets (no entry in the state table 1111978 / 1.0.4.0 f93808): Direct3D 9 defaults */
static const u8 g_default_rs_id[] = {9, 16, 26, 28, 29, 48, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 145,
                                     151, 156, 161, 162, 167, 176, 184, 194, 198, 199, 200, 201, 202, 203, 204, 205};
static const u32 g_default_rs_value[] = {2, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1,
                                         0, 0, 1, 0xffffffffu, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
/* 1.0.4.0's sampler states it never changes within a frame: {sampler, state, value} (9 captures, all equal).
   MAXANISOTROPY (10) is left to the game's setting (the wrapper's value). */
static const u8 g_old_sampler_states[][3] = {
    {0, 9, 0},   {0, 11, 0},  {0, 13, 13},
    {1, 9, 0},   {1, 11, 0},  {1, 13, 13},
    {2, 4, 0},   {2, 9, 0},   {2, 11, 0},  {2, 13, 13},
    {3, 3, 1},   {3, 4, 0},   {3, 8, 0},   {3, 9, 0},   {3, 11, 0},  {3, 13, 13},
    {4, 3, 1},   {4, 4, 0},   {4, 8, 0},   {4, 9, 0},   {4, 11, 0},  {4, 13, 13},
    {5, 3, 1},   {5, 4, 0},   {5, 8, 0},   {5, 9, 0},   {5, 11, 0},  {5, 13, 13},
    {6, 3, 1},   {6, 4, 0},   {6, 8, 0},   {6, 9, 0},   {6, 11, 0},  {6, 13, 13},
    {10, 1, 1},  {10, 2, 1},  {10, 3, 1},  {10, 4, 0},  {10, 5, 1},  {10, 6, 1},  {10, 7, 1},  {10, 8, 0},
    {10, 9, 0},  {10, 11, 0}, {10, 13, 13},
    {12, 1, 3},  {12, 2, 3},  {12, 3, 1},  {12, 4, 0},  {12, 5, 1},  {12, 6, 1},  {12, 7, 0},  {12, 8, 0},
    {12, 9, 0},  {12, 11, 0}, {12, 13, 13},
    {14, 1, 3},  {14, 2, 3},  {14, 3, 1},  {14, 4, 0},  {14, 5, 1},  {14, 6, 1},  {14, 7, 1},  {14, 8, 0},
    {14, 9, 0},  {14, 11, 0}, {14, 13, 13},
    {15, 1, 3},  {15, 2, 3},  {15, 3, 1},  {15, 4, 0},  {15, 5, 1},  {15, 6, 1},  {15, 7, 1},  {15, 8, 0},
    {15, 9, 0},  {15, 11, 0}, {15, 13, 13}};

/* A state is named by a key: a render state by its number (below 0x100), a sampler state by
   0x100 + sampler * 16 + state. */
#define SAMPLER_KEY(sampler, state) (0x100 + (sampler) * 16 + (state))
#define KEY_COUNT 0x200                               /* keys are below this: render states < 0x100, samplers 0-15 */
static int is_render_state(u32 key) {
    return key < 0x100;
}
static u32 key_sampler(u32 key) {
    return (key - 0x100) >> 4;
}
static u32 key_sampler_state(u32 key) {
    return (key - 0x100) & 15;
}
/* the wrapper's remembered value of a state */
static u32 *wrapper_value(u32 key) {
    return is_render_state(key) ? (u32 *)CE(CE_RS_CACHE) + key : (u32 *)CE(CE_SS_CACHE) + (key - 0x100);
}
static long device_get(void *d, u32 key, u32 *value) {
    return is_render_state(key) ? dev_get_render_state(d, key, value)
                                : dev_get_sampler_state(d, key_sampler(key), key_sampler_state(key), value);
}
static long device_set(void *d, u32 key, u32 value) {
    return is_render_state(key) ? dev_set_render_state(d, key, value)
                                : dev_set_sampler_state(d, key_sampler(key), key_sampler_state(key), value);
}

/* one state the phase start changed or looked at */
typedef struct {
    u16 key;
    u8 touched_cache, did_set;
    u32 saved_dev, saved_cache, set_cache;
    u32 dev_now;                                      /* the device's value as the phase start left it so far */
} saved_state;
#define SAVED_MAX 512
static saved_state g_saved[SAVED_MAX];
static u32 g_saved_count;
static u16 g_saved_slot[KEY_COUNT];                   /* key -> 1 + its index in g_saved; 0 = not saved in this phase */
u8 g_states_applied;                                  /* device_states_begin ran (and device_states_end must) */
u8 g_device_states_ok;                                /* the wrapper code is as expected: the guard is used */
u8 g_set_texture_ok;                                  /* the wrapper's SetTexture is as expected (trees.c) */
volatile u32 g_states_phases, g_states_skipped;

/* the saved entry of a key (found through g_saved_slot: no search), or 0 */
static saved_state *find_saved(u32 key) {
    u32 slot = g_saved_slot[key];
    return slot ? &g_saved[slot - 1] : 0;
}

/* forgets the states saved for the last phase */
static void forget_saved(void) {
    for (u32 i = 0; i < g_saved_count; i++) g_saved_slot[g_saved[i].key] = 0;
    g_saved_count = 0;
}

/* the real Direct3D device, or 0 while the wrapper records into a command buffer */
void *wrapper_device(void) {
    u8 *w = *(u8 **)CE(CE_DEVICE_WRAPPER);
    if (!w || *(u32 *)(w + 0x11b4) > 3) return 0;
    return *(void **)(w + 0x11ac);
}

/* Puts 'want' on the device (if it is not there) and, with set_cache, into the wrapper's table; the first time a
   state is seen during a phase start, its device and table values are saved. The device is asked for a state's
   value only that first time: the phase start is the only code using the device until it returns, so afterwards
   the value is the one asked for then, or the one it set since (a Set that succeeded). */
static void put_state(void *d, u32 key, u32 want, int set_cache) {
    if (key >= KEY_COUNT) return;                     /* never: all callers pass keys below 0x200 */
    u32 *cache = wrapper_value(key);
    saved_state *r = find_saved(key);
    if (!r) {
        u32 dev = 0;
        if (device_get(d, key, &dev) < 0 || g_saved_count >= SAVED_MAX) return;
        r = &g_saved[g_saved_count++];
        g_saved_slot[key] = (u16)g_saved_count;
        r->key = (u16)key;
        r->saved_dev = dev;
        r->dev_now = dev;
        r->saved_cache = *cache;
        r->touched_cache = 0;
        r->did_set = 0;
    }
    if (set_cache) {
        *cache = want;
        r->touched_cache = 1;
    }
    r->set_cache = *cache;
    if (r->dev_now != want) {
        r->did_set = 1;
        if (device_set(d, key, want) >= 0) r->dev_now = want;
    }
}

__attribute__((used)) void device_states_begin(u32 unused) {
    (void)unused;
    forget_saved();
    g_states_applied = 0;
    void *d = wrapper_device();
    if (!d || !g_device_states_ok) {
        g_states_skipped++;
        return;
    }
    g_states_applied = 1;
    g_states_phases++;
    const u32 *rc = (const u32 *)CE(CE_RS_CACHE), *sc = (const u32 *)CE(CE_SS_CACHE);
    for (u32 s = 0; s < 255; s++)                     /* 1. what the wrapper believes is set */
        if (rc[s] != RS_UNKNOWN) put_state(d, s, rc[s], 0);
    for (u32 i = 0; i < 16 * 16; i++)
        if ((i & 15) && (i & 15) <= 13 && sc[i] != RS_UNKNOWN) put_state(d, SAMPLER_KEY(0, i), sc[i], 0);
    for (u32 i = 0; i < sizeof g_old_rs_id; i++)      /* 2. 1.0.4.0's values */
        put_state(d, g_old_rs_id[i], g_old_rs_value[i], 1);
    for (u32 i = 0; i < sizeof g_default_rs_id; i++)  /* 3. Direct3D defaults */
        put_state(d, g_default_rs_id[i], g_default_rs_value[i], 1);
    for (u32 i = 0; i < sizeof g_old_sampler_states / sizeof *g_old_sampler_states; i++)
        put_state(d, SAMPLER_KEY(g_old_sampler_states[i][0], g_old_sampler_states[i][1]),
                  g_old_sampler_states[i][2], 1);
}

__attribute__((used)) void device_states_end(u32 unused) {
    (void)unused;
    if (!g_states_applied) return;
    g_states_applied = 0;
    void *d = wrapper_device();
    if (!d) g_states_skipped++;                       /* the wrapper's tables still go back */
    for (u32 i = 0; i < g_saved_count; i++) {
        saved_state *r = &g_saved[i];
        u32 *cache = wrapper_value(r->key);
        if (*cache != r->set_cache) continue;         /* the phase set it itself: keep */
        if (r->touched_cache) *cache = r->saved_cache;
        if (!r->did_set || !d) continue;              /* the device had the right value already: untouched */
        device_set(d, r->key, r->saved_dev);
    }
    forget_saved();
}

/* queues fn(arg) as a render-thread callback command (1.0.4.0 86a330), in order with the phase's draw commands */
void queue_render_callback(void (*fn)(u32), u32 arg) {
    ((void (*)(void *, u32 *))OLD_FN(86A330))((void *)fn, &arg);
}

/* The wrapper code all this depends on: SetRenderState (4219b6) and SetSamplerState (421c23), with the absolute
   addresses of the tables put in; and SetTexture (421ae0, the part from 421b26) for trees.c. */
int check_device_wrapper(void) {
    u8 rs[] = {0x56, 0x8B, 0x74, 0x24, 0x0C, 0x57, 0x8B, 0x7C, 0x24, 0x14, 0xC7, 0x82, 0xB4, 0x11, 0, 0, 0, 0, 0, 0,
               0x39, 0x3C, 0xB5, 0, 0, 0, 0, 0x75, 0x07, 0x5F, 0x33, 0xC0, 0x5E, 0xC2, 0x0C, 0x00,
               0x89, 0x3C, 0xB5, 0, 0, 0, 0, 0x8B, 0x82, 0xAC, 0x11, 0, 0, 0x57, 0x8B, 0x08, 0x56, 0x50, 0xFF, 0x91,
               0xE4, 0, 0, 0};
    u8 ss[] = {0x8B, 0x44, 0x24, 0x08, 0xC1, 0xE0, 0x04, 0x03, 0x44, 0x24, 0x0C, 0x56, 0x8B, 0x74, 0x24, 0x14,
               0xC7, 0x82, 0xB4, 0x11, 0, 0, 0, 0, 0, 0, 0x39, 0x34, 0x85, 0, 0, 0, 0, 0x75, 0x06, 0x33, 0xC0, 0x5E,
               0xC2, 0x10, 0x00, 0x56, 0xFF, 0x74, 0x24, 0x14, 0x89, 0x34, 0x85, 0, 0, 0, 0, 0x8B, 0x82, 0xAC, 0x11,
               0, 0, 0xFF, 0x74, 0x24, 0x14, 0x8B, 0x08, 0x50, 0xFF, 0x91, 0x14, 0x01, 0, 0};
    u8 tx[] = {0x56, 0x8B, 0x74, 0x24, 0x0C, 0x57, 0x8B, 0x7C, 0x24, 0x14, 0xC7, 0x82, 0xB4, 0x11, 0, 0, 0, 0, 0, 0,
               0x39, 0x3C, 0xB5, 0, 0, 0, 0, 0x75, 0x07, 0x5F, 0x33, 0xC0, 0x5E, 0xC2, 0x0C, 0x00,
               0x89, 0x3C, 0xB5, 0, 0, 0, 0, 0x8B, 0x82, 0xAC, 0x11, 0, 0, 0x57, 0x8B, 0x08, 0x56, 0x50, 0xFF, 0x91,
               0x04, 0x01, 0, 0};
    u32 a = CE(CE_RS_CACHE), b = CE(CE_SS_CACHE), c = CE(0x17f21a8);   /* c: the wrapper's texture table */
    memcpy(rs + 23, &a, 4);
    memcpy(rs + 39, &a, 4);
    memcpy(ss + 29, &b, 4);
    memcpy(ss + 49, &b, 4);
    memcpy(tx + 23, &c, 4);
    memcpy(tx + 39, &c, 4);
    if (memcmp((const void *)CE(0x4219b6), rs, sizeof rs) || memcmp((const void *)CE(0x421c23), ss, sizeof ss)) {
        log_text("device wrapper code not as expected - shadow-phase device states NOT matched to 1.0.4.0\r\n");
        return 0;
    }
    g_set_texture_ok = !memcmp((const void *)CE(0x421b26), tx, sizeof tx);
    return 1;
}
