/*
 * GTAIV.GraphicsRestore - msaa: the resolve pass in Vulkan (vk_resolve.c), on DXVK's Vulkan device.
 *
 * Portable C (no Windows or game code), so that a test on another system can run it against a Vulkan driver.
 */
#ifndef GR_VK_RESOLVE_H
#define GR_VK_RESOLVE_H

typedef unsigned long long vkr_u64;
typedef unsigned int vkr_u32;

#if defined(_WIN32) && !defined(_WIN64)
#define VKR_API __attribute__((stdcall))
#else
#define VKR_API
#endif

typedef void (*vkr_void_fn)(void);
typedef vkr_void_fn (VKR_API *vkr_get_proc)(void *object, const char *name);

typedef struct {
    vkr_u64 image;                                     /* VkImage */
    vkr_u32 layout;                                    /* the layout it is in outside DXVK's work (DXVK's own) */
    vkr_u32 format;                                    /* VkFormat */
} vkr_image;

/* the targets of one G-buffer size */
typedef struct {
    vkr_u32 width, height;
    vkr_image ms[4];                                   /* the 2x targets the game drew into: RT0-RT3 */
    vkr_image ms_depth;                                /* the 2x depth-stencil */
    vkr_image dst[4];                                  /* the game's G-buffer textures 0, 1, 2 and the stencil buffer */
    vkr_image dst_depth;                               /* the game's G-buffer depth texture */
} vkr_targets;

typedef struct vkr vkr;

/* Makes the resolve pass for these targets: own 2x copies of the colour targets (DXVK's cannot be read by a
   shader), views, the pipeline and a command buffer recorded once. 0 on failure, with *why a short reason.
   gipa: vkGetInstanceProcAddr. queue_family: DXVK's submission queue's. */
vkr *vkr_create(void *instance, void *physical_device, void *device, vkr_u32 queue_family, vkr_get_proc gipa,
                const vkr_targets *t, const char **why);
/* Puts the pass on the queue (the caller holds DXVK's submission queue lock and has flushed DXVK's work first).
   1 on success. */
int vkr_submit(vkr *r, void *queue);
/* 1 if the pass was recorded for exactly these targets (images and layouts) */
int vkr_matches(const vkr *r, const vkr_targets *t);
/* Destroys it (the caller makes sure the GPU no longer runs it: queue idle). */
void vkr_destroy(vkr *r);
/* GPU memory of its own images (one whole 2x target and three a band high), in bytes */
vkr_u64 vkr_memory(const vkr *r);

/* The screen is resolved in this many bands (see vk_resolve.c): more bands, smaller copies, more commands. */
#define VKR_BANDS 8

#endif
