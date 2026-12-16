/*
 * GTAIV.GraphicsRestore - msaa: the Xbox 360's 2x MSAA G-buffer, under FusionFix's Vulkan (DXVK).
 *
 * The 360 draws its G-buffer (the deferred pass: G-buffer 0, 1, 2 and the depth-stencil) with 2x MSAA, then copies
 * sample 0 of each into the textures the lighting reads - the lighting and everything after it see a G-buffer
 * without MSAA - and before that runs an edge pass on RT0: where the pixel's second sample differs from its first
 * more than it differs from a blend with one of 4 neighbours, it writes that neighbour's code into G-buffer 2's
 * alpha; the final composite blends those pixels half and half with that neighbour (the mask blend 1.2.0.59's
 * composite still has, which on PC blends every drawn pixel with one neighbour: the static blur). That is the
 * 360's anti-aliasing: smooth geometry edges at 720p with nothing else blurred.
 *
 * Here: while the game draws its G-buffer (render target 3 = the stencil buffer target, with G-buffer 0-2 and the
 * G-buffer depth bound), the device draws into 2x targets of the mod's own instead (the wrapper's SetRenderTarget /
 * SetDepthStencilSurface pass them on in place of the game's); when the game moves on, the mod puts DXVK's work so
 * far on the queue and runs the copies and the edge pass on the GPU (vk_resolve.c: Vulkan, on DXVK's device and
 * queue, through DXVK's interop), then binds the game's targets again. 4 extra G-buffer targets at 2x, and Vulkan
 * copies of one of them whole and of the others a band at a time (vk_resolve.c): about 390 MB of video memory at
 * 3840x2160 with FusionFix 5.1.2, about 500 MB with its dev builds (their fourth target is four times the size).
 * Per frame: the copies (about half a millisecond of GPU time at 3840x2160) and one wait on the render thread for
 * DXVK's command thread to catch up (FlushRenderingCommands, as FusionFix's upscalers do).
 * The composite's mask blend is the Definition folder's (definition.c, c197.w): MSAA needs that folder's file,
 * rage_postfx.fxc, which the Msaa folder has too. With [Definition] Enabled = 0 the composite's setup is followed
 * for the edge blend alone.
 * Device reset: the 2x targets are the device's (default pool), released in the game's device-lost callbacks and
 * made again at the next G-buffer.
 *
 * Alpha-to-mask (the 360's, for the alpha-cut and fading draws of this pass): alpha_to_mask.c.
 *
 * Settings ([Msaa] in GTAIV.GraphicsRestore.ini, read once at start-up):
 *   Enabled                    1: the 360's 2x MSAA (FusionFix's Graphics API Vulkan only)   0: nothing is changed
 *   AlphaToMask                1: the 360's alpha-to-mask (the Msaa folder's files)   0: off (alpha_to_mask.c)
 *   AlphaToMaskScale           0: its dither per screen pixel       1: per 720p screen's pixel, as the 360's
 *   EdgeBlurWithDefinitionOn   1: the edge blend with Definition On too (the 360 has no Definition option; without
 *                              it the MSAA G-buffer has no anti-aliasing)   0: only with Definition Off
 */
#include "msaa.h"
#include "../core/d3d9.h"
#include "vk_resolve.h"
#include "../definition/definition.h"
#include "../stipple/stipple.h"

#define WRAPPER_VTABLE    0xfca26c    /* the methods of the game's device wrapper */
#define WRAPPER_SET_RT    0x4216d0    /* its SetRenderTarget */
#define WRAPPER_SET_DS    0x421710    /* its SetDepthStencilSurface */
#define WRAPPER           0x17ed8d8   /* the game's device wrapper; the real device at +0x11ac */
#define GBUFFER_TARGETS   0x154e170   /* grcRenderTargetPC: G-buffer 0, 1, 2, 3 (depth), stencil buffer, back Z */
#define REGISTER_CALLBACKS 0x4232f0   /* grcDevice: registers a device-lost and a device-reset functor (cdecl) */

typedef unsigned long long u64;
typedef i32 (VKR_API *fn_wait_idle)(void *);          /* vkQueueWaitIdle */

/* DXVK's interop interfaces (dxvk_interop.h), reached through QueryInterface: the device's
   (ID3D9VkInteropDevice) and a texture's or surface's (ID3D9VkInteropTexture) */
enum {
    INTEROP_GET_VULKAN_HANDLES = 3,                   /* device: instance, physical device, device */
    INTEROP_GET_SUBMISSION_QUEUE = 4,                 /* device: queue, its index and family */
    INTEROP_FLUSH_RENDERING_COMMANDS = 6,             /* device: everything drawn so far onto the queue (it waits) */
    INTEROP_LOCK_SUBMISSION_QUEUE = 7,
    INTEROP_RELEASE_SUBMISSION_QUEUE = 8,
    INTEROP_GET_VULKAN_IMAGE_INFO = 3,                /* texture: image, layout, VkImageCreateInfo */
};
static void interop_call(void *interop, u32 slot) {   /* the methods without arguments */
    ((void (D3DCALL *)(void *))VT(interop, slot))(interop);
}
static void interop_vulkan_handles(void *interop, void **instance, void **physical_device, void **device) {
    ((void (D3DCALL *)(void *, void **, void **, void **))VT(interop, INTEROP_GET_VULKAN_HANDLES))(
        interop, instance, physical_device, device);
}
static void interop_submission_queue(void *interop, void **queue, u32 *index, u32 *family) {
    ((void (D3DCALL *)(void *, void **, u32 *, u32 *))VT(interop, INTEROP_GET_SUBMISSION_QUEUE))(
        interop, queue, index, family);
}
static long interop_image_info(void *interop_texture, u64 *image, u32 *layout, u32 *create_info) {
    return ((long (D3DCALL *)(void *, u64 *, u32 *, u32 *))VT(interop_texture, INTEROP_GET_VULKAN_IMAGE_INFO))(
        interop_texture, image, layout, create_info);
}

/* the two interfaces' ids */
static const u8 IID_INTEROP_DEVICE[16] = {0x89, 0x4b, 0xaa, 0x2e, 0x07, 0x01, 0xdb, 0x4b,
                                          0x87, 0xf7, 0x0f, 0x54, 0x1c, 0x49, 0x3c, 0xe0};
static const u8 IID_INTEROP_TEXTURE[16] = {0xf5, 0x44, 0x63, 0xd5, 0x35, 0x8d, 0xfd, 0x46,
                                           0x80, 0x6d, 0x94, 0xc3, 0x51, 0xb4, 0x72, 0xc1};

static d3d_fn_set_render_target g_set_render_target;            /* the wrapper's methods (or another mod's) */
static d3d_fn_set_depth_stencil_surface g_set_depth_stencil;
static u8 g_edge_with_definition_on = 1;
static u8 g_given_up;                                 /* something failed: the game's own G-buffer from then on */
static u8 g_swapped;                                  /* the 2x targets are bound for the game's G-buffer */
static u8 g_resolved;                                 /* this frame's G-buffer was resolved (the composite asks) */
static u8 g_callbacks;                                /* device-lost callback registered */
/* The G-buffer's parts, in the order the game binds them: render targets 0-3, then the depth-stencil. */
enum { GB_0, GB_1, GB_2, GB_STENCIL_BUFFER, GB_COLOUR_COUNT, GB_DEPTH = GB_COLOUR_COUNT, GB_COUNT };
static void *g_bound_rt[GB_COLOUR_COUNT], *g_bound_depth; /* what the game has bound (as the game sees it) */

/* the game's G-buffer: textures (as last seen), their level-0 surfaces; index 0-2 G-buffer 0-2, 3 the stencil
   buffer target (render target 3), 4 the G-buffer depth */
static void *g_tex[GB_COUNT], *g_surf[GB_COUNT];
static u32 g_w, g_h;                                  /* its size */
/* the mod's 2x ("ms": multisampled) targets, and the Vulkan side: DXVK's interop, its queue, the resolve pass */
static void *g_ms[GB_COLOUR_COUNT], *g_ms_depth;
static void *g_interop, *g_queue;
static vkr *g_vkr;
static u32 g_frames_resolved;

int msaa_enabled(void) {
    return GetPrivateProfileIntA("Msaa", "Enabled", 1, g_ini_path) != 0;
}

static void *real_device(void) {
    u8 *w = *(u8 **)CE(WRAPPER);
    return w ? *(void **)(w + 0x11ac) : 0;
}

/* something the mod needs is not there: says why, once, and leaves the game's G-buffer alone from then on */
static void give_up(const char *why) {
    log_text("msaa: ");
    log_text(why);
    log_text(" - the game's own G-buffer from now on (no MSAA)\r\n");
    log_flush();
    g_given_up = 1;
}

/* ---------------------------------------------------------------- resources */
/* the resolve pass and the 2x targets, released (made again by make_targets) */
static void release_targets(void) {
    if (g_vkr) {
        /* nothing on the GPU may still use the pass: the queue is waited for (only here: a size change or a reset) */
        if (g_interop) {
            interop_call(g_interop, INTEROP_LOCK_SUBMISSION_QUEUE);
            HANDLE vk = GetModuleHandleA("vulkan-1.dll");
            fn_wait_idle wait = vk ? (fn_wait_idle)GetProcAddress(vk, "vkQueueWaitIdle") : 0;
            if (wait && g_queue) wait(g_queue);
            vkr_destroy(g_vkr);
            interop_call(g_interop, INTEROP_RELEASE_SUBMISSION_QUEUE);
        }
        g_vkr = 0;
    }
    for (u32 k = 0; k < GB_COLOUR_COUNT; k++)
        if (g_ms[k]) {
            com_release(g_ms[k]);
            g_ms[k] = 0;
        }
    if (g_ms_depth) {
        com_release(g_ms_depth);
        g_ms_depth = 0;
    }
}

/* the game's device-lost callback (render thread, before the device is reset): the 2x targets are released */
static void __attribute__((fastcall)) on_device_lost(void) {
    g_swapped = 0;
    a2m_lost();
    release_targets();
    for (u32 k = 0; k < GB_COUNT; k++) g_tex[k] = g_surf[k] = 0;
    log_text("msaa: device lost - the 2x targets released\r\n");
}
/* after the reset there is nothing to do: the targets are made again at the next G-buffer */
static void __attribute__((fastcall)) on_device_reset(void) {}
/* The game keeps such callbacks as functors (a function without arguments, and a thunk the game calls with the
   functor) and takes a pair of them: one for the device lost, one for its reset. */
static void __attribute__((cdecl)) functor_thunk(void **functor) {
    ((void (__attribute__((fastcall)) *)(void))functor[0])();
}
typedef struct {
    void *function, *unused, *callee, *thunk;
} functor0;
typedef void (__attribute__((cdecl)) *fn_register)(functor0, functor0);

/* the Vulkan image behind a Direct3D texture or surface, with its sample count and size; 0 if DXVK does not say */
static int image_of(void *resource, vkr_image *out, u32 *samples, u32 *w, u32 *h) {
    void *interop_texture = 0;
    if (com_query_interface(resource, IID_INTEROP_TEXTURE, &interop_texture) < 0 || !interop_texture) return 0;
    u64 image = 0;
    u32 layout = 0, create_info[24];                  /* a VkImageCreateInfo, as 32-bit words */
    memset(create_info, 0, sizeof create_info);
    create_info[0] = 14;                              /* VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, no pNext */
    long hr = interop_image_info(interop_texture, &image, &layout, create_info);
    com_release(interop_texture);
    if (hr < 0 || !image) return 0;
    out->image = image;
    out->layout = layout;
    out->format = create_info[4];                     /* format */
    *w = create_info[5];                              /* extent.width */
    *h = create_info[6];                              /* extent.height */
    *samples = create_info[10];                       /* samples */
    return 1;
}

static const char *const g_names[GB_COUNT] = {"G-buffer 0", "G-buffer 1", "G-buffer 2", "stencil buffer",
                                              "G-buffer depth"};

/* The game's G-buffer as it is now; 1 if it changed since the last look (also the first time). */
static int look_at_gbuffer(void) {
    static const u32 target_index[GB_COUNT] = {0, 1, 2, 4, 3};   /* where each is in the game's list of them */
    int changed = 0;
    for (u32 k = 0; k < GB_COUNT; k++) {
        u8 *rt = *(u8 **)CE(GBUFFER_TARGETS + 4 * target_index[k]);
        void *tex = rt ? *(void **)(rt + 0x34) : 0;   /* grcRenderTargetPC: its Direct3D texture */
        if (tex != g_tex[k]) {
            changed = 1;
            g_tex[k] = tex;
            g_surf[k] = 0;
            void *level = 0;
            if (tex && tex_get_surface_level(tex, 0, &level) >= 0 && level) {
                g_surf[k] = level;                    /* the texture keeps it: the pointer stays good */
                com_release(level);
            }
        }
    }
    return changed;
}

/* Makes the 2x targets and the resolve pass for the G-buffer as it is; 0 (and gives up) when it cannot. */
static int make_targets(void) {
    void *dev = real_device();
    d3d_surface_desc d;
    /* G-buffer 0-2 are 8-bit (the edge pass and its code in G-buffer 2's alpha count on it); the stencil buffer
       target is R16F in FusionFix 5.1.2 and A16B16G16R16F in its dev builds: its 2x target takes its format */
    static const u32 want_format[GB_COUNT] = {D3DFMT_A8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_R16F,
                                              D3DFMT_INTZ};
    u32 ms_format[GB_COLOUR_COUNT] = {D3DFMT_A8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_R16F};
    for (u32 k = 0; k < GB_COUNT; k++) {
        if (!g_tex[k] || !g_surf[k] || tex_get_level_desc(g_tex[k], 0, &d) < 0) {
            give_up("a G-buffer texture is missing");
            return 0;
        }
        if (k == GB_STENCIL_BUFFER && d.format == D3DFMT_A16B16G16R16F) {
            ms_format[GB_STENCIL_BUFFER] = d.format;
        } else if (d.format != want_format[k]) {
            log_text("msaa: ");
            log_text(g_names[k]);
            log_text(" has format ");
            log_hex(d.format);
            log_text(", not the expected one\r\n");
            give_up("the G-buffer is not as expected");
            return 0;
        }
        if (k == 0) {
            g_w = d.width;
            g_h = d.height;
        } else if (d.width != g_w || d.height != g_h) {
            give_up("the G-buffer textures differ in size");
            return 0;
        }
    }
    if (!g_interop) {
        if (com_query_interface(dev, IID_INTEROP_DEVICE, &g_interop) < 0 || !g_interop) {
            g_interop = 0;
            give_up("no DXVK interop: FusionFix's Graphics API is not Vulkan");
            return 0;
        }
        log_text("msaa: DXVK's interop found (Graphics API Vulkan)\r\n");
    }
    if (!g_callbacks) {
        g_callbacks = 1;
        functor0 lost = {(void *)on_device_lost, 0, 0, (void *)functor_thunk};
        functor0 reset = {(void *)on_device_reset, 0, 0, (void *)functor_thunk};
        ((fn_register)CE(REGISTER_CALLBACKS))(lost, reset);
    }
    /* the 2x targets: as the game's G-buffer, D24S8 for the depth (DXVK makes INTZ and D24S8 the same Vulkan format;
       it cannot make INTZ multisampled) */
    for (u32 k = 0; k < GB_COLOUR_COUNT; k++)
        if (dev_create_render_target(dev, g_w, g_h, ms_format[k], 2, &g_ms[k]) < 0 || !g_ms[k]) {
            g_ms[k] = 0;
            release_targets();
            give_up("a 2x render target could not be made (video memory?)");
            return 0;
        }
    if (dev_create_depth_stencil_surface(dev, g_w, g_h, D3DFMT_D24S8, 2, &g_ms_depth) < 0 || !g_ms_depth) {
        g_ms_depth = 0;
        release_targets();
        give_up("the 2x depth-stencil surface could not be made (video memory?)");
        return 0;
    }
    /* their Vulkan images, and the G-buffer textures' */
    vkr_targets t;
    memset(&t, 0, sizeof t);
    t.width = g_w;
    t.height = g_h;
    u32 samples, w, h;
    for (u32 k = 0; k < GB_COUNT; k++) {
        int colour = k < GB_COLOUR_COUNT;
        vkr_image *ms = colour ? &t.ms[k] : &t.ms_depth, *dst = colour ? &t.dst[k] : &t.dst_depth;
        int ok = image_of(colour ? g_ms[k] : g_ms_depth, ms, &samples, &w, &h) && samples == 2 && w == g_w && h == g_h;
        ok = ok && image_of(g_tex[k], dst, &samples, &w, &h) && samples == 1 && w == g_w && h == g_h;
        if (!ok || ms->format != dst->format) {
            log_text("msaa: ");
            log_text(g_names[k]);
            log_text(": Vulkan formats ");
            log_dec(ms->format);
            log_text(" / ");
            log_dec(dst->format);
            release_targets();
            give_up(" - the 2x target and the G-buffer texture's Vulkan images do not go together");
            return 0;
        }
    }
    void *inst = 0, *phys = 0, *vdev = 0;
    u32 queue_index = 0, family = 0;
    interop_vulkan_handles(g_interop, &inst, &phys, &vdev);
    interop_submission_queue(g_interop, &g_queue, &queue_index, &family);
    HANDLE vk = GetModuleHandleA("vulkan-1.dll");
    vkr_get_proc get_proc = vk ? (vkr_get_proc)GetProcAddress(vk, "vkGetInstanceProcAddr") : 0;
    if (!inst || !phys || !vdev || !g_queue || !get_proc) {
        release_targets();
        give_up("DXVK's Vulkan handles or vulkan-1.dll missing");
        return 0;
    }
    const char *why;
    g_vkr = vkr_create(inst, phys, vdev, family, get_proc, &t, &why);
    if (!g_vkr) {
        log_text("msaa: the resolve pass could not be made: ");
        log_text(why);
        log_text("\r\n");
        release_targets();
        give_up("Vulkan");
        return 0;
    }
    log_text("msaa: 2x G-buffer targets made, ");
    log_dec(g_w);
    log_text("x");
    log_dec(g_h);
    log_text(" (Vulkan formats ");
    for (u32 k = 0; k < GB_COLOUR_COUNT; k++) {
        log_dec(t.ms[k].format);
        log_text(", ");
    }
    log_dec(t.ms_depth.format);
    log_text("; layouts ");
    log_dec(t.ms[0].layout);
    log_text("/");
    log_dec(t.dst[0].layout);
    log_text("; resolve copies ");
    log_dec((u32)(vkr_memory(g_vkr) >> 20));
    log_text(" MB)\r\n");
    a2m_device(dev);
    log_flush();
    return 1;
}

/* ---------------------------------------------------------------- the G-buffer pass */
/* the four render targets and the depth-stencil, through the wrapper's own methods (w: the wrapper) */
static void bind(void *w, void *const rt[GB_COLOUR_COUNT], void *ds) {
    void *dev = real_device();
    d3d_viewport vp;
    d3d_rect sc;
    dev_get_viewport(dev, &vp);                       /* SetRenderTarget(0) resets them: keep the game's */
    dev_get_scissor_rect(dev, &sc);
    for (u32 k = 0; k < GB_COLOUR_COUNT; k++) g_set_render_target(w, k, rt[k]);
    g_set_depth_stencil(w, ds);
    dev_set_viewport(dev, &vp);
    dev_set_scissor_rect(dev, &sc);
}

/* the game set render target 3 to the stencil buffer target: its G-buffer pass begins when the others are bound */
static void begin_pass(void *w) {
    if (look_at_gbuffer() && (g_vkr || g_ms[0])) release_targets();
    for (u32 k = 0; k < GB_COLOUR_COUNT; k++)
        if (!g_surf[k] || g_bound_rt[k] != g_surf[k]) return;
    if (!g_surf[GB_DEPTH] || g_bound_depth != g_surf[GB_DEPTH]) return;
    if (!g_vkr && !make_targets()) return;
    bind(w, g_ms, g_ms_depth);
    a2m_begin(real_device(), g_h);
    g_swapped = 1;
}

/* the game moves on from its G-buffer: the copies and the edge pass, then the game's targets again */
static void end_pass(void *w) {
    g_swapped = 0;
    a2m_end(real_device());
    interop_call(g_interop, INTEROP_FLUSH_RENDERING_COMMANDS);   /* the G-buffer onto the queue */
    interop_call(g_interop, INTEROP_LOCK_SUBMISSION_QUEUE);
    int ok = vkr_submit(g_vkr, g_queue);
    interop_call(g_interop, INTEROP_RELEASE_SUBMISSION_QUEUE);
    bind(w, g_bound_rt, g_bound_depth);
    if (!ok) {
        give_up("the resolve pass could not be put on the queue");
        return;
    }
    g_resolved = 1;
    if (++g_frames_resolved == 1) {
        log_text("msaa: first G-buffer resolved\r\n");
        log_flush();
    }
}

/* The wrapper's SetRenderTarget and SetDepthStencilSurface, in front of the game's own.
   While the 2x targets are bound: the game binding one of its G-buffer targets again gets the 2x one again; anything
   else means it has moved on, so the pass ends. Otherwise: render target 3 becoming the stencil buffer target is
   where the game's G-buffer pass begins. */
static long D3DCALL on_set_render_target(void *wrapper, u32 index, void *surface) {
    if (index < GB_COLOUR_COUNT) g_bound_rt[index] = surface;
    if (g_swapped) {
        if (index < GB_COLOUR_COUNT && surface == g_surf[index])
            return g_set_render_target(wrapper, index, g_ms[index]);
        end_pass(wrapper);
        return g_set_render_target(wrapper, index, surface);
    }
    long result = g_set_render_target(wrapper, index, surface);
    if (index == GB_STENCIL_BUFFER && surface && !g_given_up) begin_pass(wrapper);
    return result;
}

static long D3DCALL on_set_depth_stencil(void *wrapper, void *surface) {
    g_bound_depth = surface;
    if (g_swapped) {
        if (surface == g_surf[GB_DEPTH]) return g_set_depth_stencil(wrapper, g_ms_depth);
        end_pass(wrapper);
    }
    return g_set_depth_stencil(wrapper, surface);
}

/* once a frame, from the composite's setup (definition.c): the edge blend's c197.w - 0 none (this frame's G-buffer
   was not resolved), 1 whatever Definition is, 2 only with Definition Off (the shader asks FusionFix's c223.z) */
int msaa_edge_blend(void) {
    int r = g_resolved ? (g_edge_with_definition_on ? 1 : 2) : 0;
    g_resolved = 0;
    return r;
}

/* ---------------------------------------------------------------- start-up */
/* puts fn into the wrapper's method table; *orig: what was there */
static void hook_slot(u32 slot, void *fn, void *orig) {
    *(void **)orig = *(void **)CE(WRAPPER_VTABLE + 4 * slot);
    write_code(WRAPPER_VTABLE + 4 * slot, &fn, 4);
}

int msaa_init(void) {
    g_edge_with_definition_on = GetPrivateProfileIntA("Msaa", "EdgeBlurWithDefinitionOn", 1, g_ini_path) != 0;
    log_text("EdgeBlurWithDefinitionOn = ");
    log_dec(g_edge_with_definition_on);
    log_text("\r\n");
    if (!definition_composite_ready()) {
        log_text("msaa: the edge blend is drawn by rage_postfx.fxc - copy the Msaa folder's update folder for your "
                 "FusionFix into the game folder ([Definition] Enabled can stay 0)\r\n");
        return 0;
    }
    a2m_init();
    u32 set_rt = *(u32 *)CE(WRAPPER_VTABLE + 4 * DEV_SET_RENDER_TARGET);   /* the game's, or the stipple's own */
    if ((set_rt != CE(WRAPPER_SET_RT) && set_rt != (u32)stipple_render_target_hook()) ||
        *(u32 *)CE(WRAPPER_VTABLE + 4 * DEV_SET_DEPTH_STENCIL_SURFACE) != CE(WRAPPER_SET_DS))
        log_text("msaa: the device wrapper's SetRenderTarget / SetDepthStencilSurface are another mod's already - "
                 "called in turn\r\n");
    hook_slot(DEV_SET_RENDER_TARGET, (void *)on_set_render_target, &g_set_render_target);
    hook_slot(DEV_SET_DEPTH_STENCIL_SURFACE, (void *)on_set_depth_stencil, &g_set_depth_stencil);
    log_text("msaa: installed - the G-buffer is drawn with 2x MSAA when FusionFix's Graphics API is Vulkan\r\n");
    return 1;
}
