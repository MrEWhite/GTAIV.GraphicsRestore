/*
 * GTAIV.GraphicsRestore - shadows: 1.0.4.0's six shadow render targets.
 *
 *   SHADOW_MAP_0 / SHADOW_MAP_0_ALIAS     the sun shadow map, 5 x 5 tiles (depth, and the copy the lighting reads)
 *   SHADOW_MAP_COLOUR_CACHE               the lamp atlas: up to 8 x 8 lamp maps of one tile each
 *   SHADOW_MAP_COLOUR_HEMI_CUBE           4 x 1 tiles
 *   SHADOW_MAP_DEPTH_POINT / COLOUR_POINT  the map a lamp phase renders into, one tile
 * A tile's size follows Shadow Quality (1.0.4.0 975cd0 decides it and calls create_shadow_targets); the targets
 * are made again when it changes (shadow_targets_per_frame).
 *
 * Also here: 1.2.0.59's own shadow maps - its lamp maps share these names, so it is kept from making them
 * (keep_ce_off_lamp_maps); its cascade maps, which nothing uses any more, are made tiny (free_unused_ce_maps).
 */
#include "shadows_internal.h"

typedef void *(__attribute__((thiscall)) *fn_desc_ctor)(void *, void *);                      /* 42d4b0 */
typedef void *(__attribute__((thiscall)) *fn_create_rt)(void *, const char *, i32, i32, i32, i32, void *);

void *g_rt[RT_COUNT];
static void *g_retired_rt[RT_COUNT];                  /* the previous targets, released a few frames later */
static u32 g_retired_frame, g_retired_pending;
static u32 g_current_frame;
static i32 g_shadow_quality = -1;

/* releases a render target the way 1.0.4.0 9749e0 releases the previous targets (974a13..) and 1.2.0.59 92c960
   releases its own: reference count at +0xa, destroyed at 0 if its type (+8) is 2 or 4 */
static void rt_release(void *rt) {
    if (!rt) return;
    u16 *ref = (u16 *)((u8 *)rt + 0xa);
    if (*ref == 0) return;
    if (--*ref == 0) {
        u8 type = *((u8 *)rt + 8);
        if (type == 2 || type == 4) ((void (__attribute__((thiscall)) *)(void *, i32))VT(rt, 0))(rt, 1);
    }
}

static void *create_rt(const char *name, const u8 *desc, u32 w, u32 h, u32 bits_per_pixel) {
    void *factory = *(void **)CE(0x17f5630);          /* grcTextureFactoryPC (1.0.4.0 [175b524]) */
    return ((fn_create_rt)VT(factory, 0x38 / 4))(factory, name, 3, w, h, bits_per_pixel, (void *)desc);
}

static u32 rt_width(void *rt) {
    return rt ? ((u32 (__attribute__((thiscall)) *)(void *))VT(rt, 0x20 / 4))(rt) : 0;
}

/* 1.0.4.0 9749e0 (cdecl), called by the transplanted 975cd0: the same targets, sizes, formats and descriptor
   fields, created in the same order. Its arguments are the size of a tile, the sun targets' bits per pixel and a
   third one that 9749e0 only remembers, to tell whether anything changed (975cd0 passes 32 and 8). The previous
   targets are released a few frames later (shadow_targets_per_frame), because render commands already queued may
   still use them; 1.0.4.0 released them at once from its device-reset callback. */
void create_shadow_targets(u32 tile, u32 sun_bits_per_pixel, u32 third) {
    *old_global(0x12b4257) = 0;
    if (*(u32 *)old_global(OLD_TILE_SIZE) == tile && *(u32 *)old_global(0x12b4290) == sun_bits_per_pixel &&
        *(u32 *)old_global(0x12b425c) == third && g_rt[RT_SUN_DEPTH])
        return;                                       /* nothing changed */
    if (g_retired_pending)
        for (int i = 0; i < RT_COUNT; i++) rt_release(g_retired_rt[i]);
    for (int i = 0; i < RT_COUNT; i++) {
        g_retired_rt[i] = g_rt[i];
        g_rt[i] = 0;
    }
    g_retired_frame = g_current_frame;
    g_retired_pending = 1;
    *(u32 *)old_global(0x12b4290) = sun_bits_per_pixel;
    *(u32 *)old_global(OLD_TILE_SIZE) = tile;
    *(u32 *)old_global(0x12b425c) = third;

    u8 d[0x40];                                       /* render target descriptor (1.0.4.0 409540 = 42d4b0) */
    memset(d, 0, sizeof d);
    ((fn_desc_ctor)CE(0x42d4b0))(d, 0);
    d[0x0] = 1;
    *(u32 *)(d + 0x4) = 0;
    d[0x12] = 1;
    *(u32 *)(d + 0x14) = 0;
    *(u32 *)(d + 0x2c) = 8;
    d[0x10] = 0;
    g_rt[RT_LAMP_ATLAS] = create_rt("SHADOW_MAP_COLOUR_CACHE", d, 8 * tile, 8 * tile, 0x20);
    d[0x10] = 1;
    g_rt[RT_HEMI_CUBE] = create_rt("SHADOW_MAP_COLOUR_HEMI_CUBE", d, 4 * tile, tile, 0x20);
    *(u32 *)(d + 0x14) = 0;
    d[0x12] = 1;
    d[0x0] = 1;
    d[0x11] = 1;
    d[0x8] = 1;
    d[0x10] = 1;
    *(u32 *)(d + 0xc) = 1;
    d[0x25] = 1;
    *(u32 *)(d + 0x2c) = 0xe;
    g_rt[RT_SUN_DEPTH] = create_rt("SHADOW_MAP_0", d, 5 * tile, 5 * tile, sun_bits_per_pixel);
    *(u32 *)(d + 0x2c) = 4;
    g_rt[RT_SUN_MAP] = create_rt("SHADOW_MAP_0_ALIAS", d, 5 * tile, 5 * tile, sun_bits_per_pixel);

    u32 point = tile;
    /* Lamp shadows need [ec4dc0] not 1/2/3 and at least 0x16800000 bytes of video memory (1.0.4.0 974cd0..974cf4).
       1.2.0.59 has the same test as the tail of 925290, from 92529c; its head adds "Shadow Quality >= 2", which
       1.0.4.0 does not have. */
    if (((u8 (*)(void))CE(0x92529c))()) {
        *old_global(OLD_LAMPS_SUPPORTED) = 1;
    } else {
        *old_global(OLD_LAMPS_SUPPORTED) = 0;
        *(u32 *)old_global(OLD_TILE_SIZE) = 1;
        point = 0x10;
    }
    *(u32 *)(d + 0x2c) = 0xe;
    g_rt[RT_POINT_DEPTH] = create_rt("SHADOW_MAP_DEPTH_POINT", d, point, point, 0x20);
    *(u32 *)(d + 0x2c) = 8;
    g_rt[RT_POINT_COLOUR] = create_rt("SHADOW_MAP_COLOUR_POINT", d, point, point, 0x20);

    *(void **)old_global(OLD_LAMP_ATLAS) = g_rt[RT_LAMP_ATLAS];
    *(void **)old_global(OLD_HEMI_CUBE) = g_rt[RT_HEMI_CUBE];
    *(void **)old_global(OLD_SUN_DEPTH) = g_rt[RT_SUN_DEPTH];
    *(void **)old_global(OLD_SUN_MAP) = g_rt[RT_SUN_MAP];
    *(void **)old_global(OLD_POINT_DEPTH) = g_rt[RT_POINT_DEPTH];
    *(void **)old_global(OLD_POINT_COLOUR) = g_rt[RT_POINT_COLOUR];
    u32 w = rt_width(g_rt[RT_SUN_DEPTH]);
    *(u32 *)old_global(0x12bfa04) = w;
    *(u32 *)old_global(0x12bfb14) = w;
    u32 t = *(u32 *)old_global(OLD_TILE_SIZE);
    for (u32 a = 0x12bc5f4; a < 0x12bd6f4; a += 0x110) *(u32 *)old_global(a) = t;   /* every light entry */
    for (u32 a = 0x12bfc24; a < 0x12c3c24; a += 0x100) *(u32 *)old_global(a) = t;   /* every static slot */

    /* the targets 1.0.4.0 gave the phases when it created them (96bfa4.., 96c00b..) */
    if (g_sun_phase) {
        *(void **)((u8 *)g_sun_phase + 0x890) = g_rt[RT_SUN_MAP];
        *(void **)((u8 *)g_sun_phase + 0x898) = g_rt[RT_SUN_DEPTH];
    }
    for (u32 i = 0; i < g_lamp_phase_count; i++) {
        *(void **)((u8 *)g_lamp_phases[i] + 0x890) = g_rt[RT_POINT_COLOUR];
        *(void **)((u8 *)g_lamp_phases[i] + 0x898) = g_rt[RT_POINT_DEPTH];
    }

    int ok = 1;
    for (int i = 0; i < RT_COUNT; i++)
        if (!g_rt[i]) ok = 0;
    log_text("shadow targets: tile ");
    log_dec(tile);
    log_text(", sun map ");
    log_dec(5 * tile);
    log_text(", lamp atlas ");
    log_dec(8 * tile);
    log_text(", lamp maps ");
    log_dec(point);
    log_text(*old_global(OLD_LAMPS_SUPPORTED) ? " (lamp shadows supported)"
                                              : " (lamp shadows NOT supported by this device)");
    log_text(ok ? " - created\r\n" : " - CREATION FAILED\r\n");
    log_flush();
}

/* ---------------------------------------------------------------- 1.2.0.59's own shadow maps
   1.2.0.59 still creates the shadow maps of the shadow system the 1.0.4.0 one replaces. The render target factory
   (1.2.0.59 438e00) looks a target up by name first: a second CreateRenderTarget with a name that exists already
   gives back that same target, made again at the new size. So:
     lamps: 1.2.0.59's 925430 creates SHADOW_MAP_COLOUR_CACHE, SHADOW_MAP_COLOUR_HEMI_CUBE, SHADOW_MAP_DEPTH_POINT
       and SHADOW_MAP_COLOUR_POINT, the same names as 1.0.4.0's (create_shadow_targets). They are one set of
       targets, and whoever creates them last sets their size. 925430 runs at start-up (926250) and from the
       device-reset callback 9256f0, which makes the maps again when the night shadow resolution changed (a new
       Shadow Density step): the 1.0.4.0 lamp shadows would then render into maps of 1.2.0.59's size.
       keep_ce_off_lamp_maps makes both calls of 925430 do nothing, so the four maps belong to the 1.0.4.0 system
       alone. Nothing else of 1.2.0.59 uses its pointers to them ([119cff0], [119cff4], [119cfec],
       [119cfe8]): their readers are 1.2.0.59's lamp phases and lamp lighting functions (never created or called)
       and the bindings the mod points at 1.0.4.0's atlas.
     sun cascades: 92c840 (called from 92ca00 and 92d4a0) creates CASCADE_TARGET_D24 and CASCADE_TARGET_R32,
       twice the cascade size 92d2d0 (2048 at Very High; FusionFix removes the doubling unless its
       HighResolutionShadows is on), and CASCADE_ATLAS, 4 x 1 cascades (8192 x 2048; doubled by HighResolutionShadows)
       - 4 bytes a pixel, about 96 MB with FusionFix's defaults. These names are 1.2.0.59's alone and nothing draws
       into them or reads them any more (1.2.0.59's cascade phase is never created; its sun lighting setup is
       replaced; the cascade atlas binding at ac22eb is pointed at SHADOW_MAP_0). The two calls of 92d2d0 that
       size them (92ca05, 92d63f) get 1 instead of the cascade size (and still 0 when shadows are off), so they are
       made as small as 1.2.0.59 makes them with shadows off: 1 x 1 (2 x 2 with HighResolutionShadows or without
       FusionFix) and 4 x 1. The on/off flag [1036ad0] is set as before.
   None of the changed bytes is inside a FusionFix code pattern (5.1.2, nor its current development source). */
static u32 g_unused_maps_freed;

/* 925430 (cdecl, the same three arguments as create_shadow_targets; the callers remove them) for its two callers:
   nothing */
static void ce_lamp_maps_none(u32 tile, u32 sun_bits_per_pixel, u32 third) {
    (void)tile;
    (void)sun_bits_per_pixel;
    (void)third;
}

/* called by install(), after everything else is in place */
void keep_ce_off_lamp_maps(void) {
    if (!calls_to(0x92572f, 0x925430) || !calls_to(0x926569, 0x925430)) {
        log_text("1.2.0.59's lamp map creation not as expected - it may resize the 1.0.4.0 lamp maps\r\n");
        return;
    }
    patch_call(0x92572f, (void *)ce_lamp_maps_none);
    patch_call(0x926569, (void *)ce_lamp_maps_none);
    log_text("lamp shadow maps: 1.0.4.0's only (1.2.0.59 no longer makes or resizes them)\r\n");
}

/* 92d2d0 for the two calls that size the cascade maps: 1 while cascade shadows are on, 0 when they are off */
static u32 cascade_size_unused(void) {
    return ((u32 (*)(void))CE(0x92d2d0))() ? 1 : 0;
}

/* called by install(), after everything else is in place */
void free_unused_ce_maps(void) {
    if (!calls_to(0x92ca05, 0x92d2d0) || !calls_to(0x92d63f, 0x92d2d0)) {
        log_text("1.2.0.59's unused cascade shadow maps: code not as expected - left as they are\r\n");
        return;
    }
    patch_call(0x92ca05, (void *)cascade_size_unused);
    patch_call(0x92d63f, (void *)cascade_size_unused);
    g_unused_maps_freed = 1;
    log_text("1.2.0.59's unused cascade shadow maps: made as small as with shadows off\r\n");
}

/* for the status line: the sizes those maps have now */
static void log_rt_size(void *rt) {
    if (!rt) {
        log_text(" none");
        return;
    }
    log_text(" ");
    log_dec(rt_width(rt));
    log_text("x");
    log_dec(((u32 (__attribute__((thiscall)) *)(void *))VT(rt, 0x24 / 4))(rt));   /* GetHeight */
}
void log_unused_ce_maps(void) {
    if (!g_unused_maps_freed) return;
    static const u32 maps[3] = {0x11a1b88, 0x11a1b8c, 0x11a1b90};             /* cascade D24, R32, atlas */
    log_text(", 1.2.0.59's unused cascade maps now");
    for (u32 i = 0; i < 3; i++) log_rt_size(*(void **)CE(maps[i]));
}

/* ---------------------------------------------------------------- per frame (shadows_per_frame) */
void shadow_targets_per_frame(u32 frame) {
    g_current_frame = frame;
    if (g_retired_pending && frame - g_retired_frame > 4) {   /* no command queued before can use them any more */
        for (int i = 0; i < RT_COUNT; i++) {
            rt_release(g_retired_rt[i]);
            g_retired_rt[i] = 0;
        }
        g_retired_pending = 0;
    }
    /* Shadow Quality changed (or first frame): 1.0.4.0 975cd0 turns shadows on or off, picks the tile size, makes
       the targets (through create_shadow_targets) and sets up the light entries. */
    i32 q = *(i32 *)CE(CE_PREF_SHADOW_QUALITY);       /* == 1.0.4.0 [fc3d04]; Very High = 4 */
    if (q == g_shadow_quality) return;
    g_shadow_quality = q;
    *(i32 *)old_global(OLD_SHADOW_QUALITY) = q;
    ((void (*)(void))OLD_FN(975CD0))();
}
