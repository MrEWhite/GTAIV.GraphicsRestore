/*
 * GTAIV.GraphicsRestore - core: Direct3D 9, as far as the mod uses it.
 *
 * The mod is built without the DirectX SDK: a Direct3D object is a pointer to its table of functions (VT, core.h),
 * and each method the mod calls has its slot number and a small function here. The game's device wrapper
 * ([17ed8d8]) has the same table layout as IDirect3DDevice9, so the device functions work on it too.
 */
#ifndef GR_D3D9_H
#define GR_D3D9_H
#include "core.h"

#define D3DCALL __attribute__((stdcall))

/* ---------------------------------------------------------------- slots */
enum {                                                /* IUnknown: every object */
    COM_QUERY_INTERFACE = 0,
    COM_ADD_REF = 1,
    COM_RELEASE = 2,
};
enum {                                                /* IDirect3DDevice9 */
    DEV_CREATE_TEXTURE = 23,
    DEV_CREATE_RENDER_TARGET = 28,
    DEV_CREATE_DEPTH_STENCIL_SURFACE = 29,
    DEV_SET_RENDER_TARGET = 37,
    DEV_SET_DEPTH_STENCIL_SURFACE = 39,
    DEV_SET_VIEWPORT = 47,
    DEV_GET_VIEWPORT = 48,
    DEV_SET_RENDER_STATE = 57,
    DEV_GET_RENDER_STATE = 58,
    DEV_SET_TEXTURE = 65,
    DEV_GET_SAMPLER_STATE = 68,
    DEV_SET_SAMPLER_STATE = 69,
    DEV_SET_SCISSOR_RECT = 75,
    DEV_GET_SCISSOR_RECT = 76,
    DEV_DRAW_PRIMITIVE = 81,
    DEV_DRAW_INDEXED_PRIMITIVE = 82,
    DEV_DRAW_PRIMITIVE_UP = 83,
    DEV_DRAW_INDEXED_PRIMITIVE_UP = 84,
    DEV_CREATE_PIXEL_SHADER = 106,
    DEV_SET_PIXEL_SHADER = 107,
    DEV_GET_PIXEL_SHADER = 108,
    DEV_SET_PIXEL_SHADER_CONSTANT_F = 109,
};
enum {                                                /* IDirect3DTexture9 */
    TEX_GET_LEVEL_DESC = 17,
    TEX_GET_SURFACE_LEVEL = 18,
    TEX_LOCK_RECT = 19,
    TEX_UNLOCK_RECT = 20,
};
enum {                                                /* IDirect3DPixelShader9 */
    SHADER_GET_FUNCTION = 4,
};

/* ---------------------------------------------------------------- values */
enum {                                                /* D3DFORMAT */
    D3DFMT_A8R8G8B8 = 21,
    D3DFMT_D24S8 = 75,
    D3DFMT_R16F = 111,
    D3DFMT_A16B16G16R16F = 113,
    D3DFMT_DXT1 = 0x31545844,
    D3DFMT_INTZ = 0x5a544e49,
};
enum {                                                /* D3DRENDERSTATETYPE */
    D3DRS_ALPHATESTENABLE = 15,
    D3DRS_ALPHABLENDENABLE = 27,
    D3DRS_MULTISAMPLEMASK = 162,
    D3DRS_COLORWRITEENABLE = 168,
    D3DRS_COLORWRITEENABLE1 = 190,
    D3DRS_COLORWRITEENABLE2 = 191,
};
#define D3DPOOL_MANAGED 1

typedef struct {                                      /* D3DSURFACE_DESC */
    u32 format, type, usage, pool, multisample_type, multisample_quality, width, height;
} d3d_surface_desc;
typedef struct {                                      /* D3DVIEWPORT9 */
    u32 x, y, width, height;
    float min_z, max_z;
} d3d_viewport;
typedef struct {                                      /* RECT */
    i32 left, top, right, bottom;
} d3d_rect;
typedef struct {                                      /* D3DLOCKED_RECT */
    i32 pitch;
    u8 *bits;
} d3d_locked_rect;

/* ---------------------------------------------------------------- method types (also for the methods the mod
   puts functions of its own in front of) */
typedef long (D3DCALL *d3d_fn_set_render_target)(void *, u32 index, void *surface);
typedef long (D3DCALL *d3d_fn_set_depth_stencil_surface)(void *, void *surface);
typedef long (D3DCALL *d3d_fn_set_render_state)(void *, u32 state, u32 value);
typedef long (D3DCALL *d3d_fn_set_pixel_shader)(void *, void *shader);
typedef long (D3DCALL *d3d_fn_set_pixel_shader_constant_f)(void *, u32 first, const float *values, u32 count);
typedef long (D3DCALL *d3d_fn_draw_primitive)(void *, u32 type, u32 start, u32 count);
typedef long (D3DCALL *d3d_fn_draw_indexed_primitive)(void *, u32 type, i32 base, u32 min_index, u32 vertices,
                                                      u32 start, u32 count);
typedef long (D3DCALL *d3d_fn_draw_primitive_up)(void *, u32 type, u32 count, const void *data, u32 stride);
typedef long (D3DCALL *d3d_fn_draw_indexed_primitive_up)(void *, u32 type, u32 min_index, u32 vertices, u32 count,
                                                         const void *indices, u32 index_format, const void *data,
                                                         u32 stride);

/* ---------------------------------------------------------------- calls */
static inline long com_query_interface(void *object, const void *iid, void **out) {
    return ((long (D3DCALL *)(void *, const void *, void **))VT(object, COM_QUERY_INTERFACE))(object, iid, out);
}
static inline u32 com_add_ref(void *object) {
    return ((u32 (D3DCALL *)(void *))VT(object, COM_ADD_REF))(object);
}
static inline u32 com_release(void *object) {
    return ((u32 (D3DCALL *)(void *))VT(object, COM_RELEASE))(object);
}

static inline long dev_create_texture(void *dev, u32 width, u32 height, u32 levels, u32 usage, u32 format, u32 pool,
                                      void **out) {
    return ((long (D3DCALL *)(void *, u32, u32, u32, u32, u32, u32, void **, void *))VT(dev, DEV_CREATE_TEXTURE))(
        dev, width, height, levels, usage, format, pool, out, 0);
}
/* a multisampled render target (not lockable) or depth-stencil surface (not discarded), 'samples' samples */
static inline long dev_create_render_target(void *dev, u32 width, u32 height, u32 format, u32 samples, void **out) {
    return ((long (D3DCALL *)(void *, u32, u32, u32, u32, u32, BOOL, void **, void *))VT(
        dev, DEV_CREATE_RENDER_TARGET))(dev, width, height, format, samples, 0, 0, out, 0);
}
static inline long dev_create_depth_stencil_surface(void *dev, u32 width, u32 height, u32 format, u32 samples,
                                                    void **out) {
    return ((long (D3DCALL *)(void *, u32, u32, u32, u32, u32, BOOL, void **, void *))VT(
        dev, DEV_CREATE_DEPTH_STENCIL_SURFACE))(dev, width, height, format, samples, 0, 0, out, 0);
}
static inline long dev_get_viewport(void *dev, d3d_viewport *viewport) {
    return ((long (D3DCALL *)(void *, void *))VT(dev, DEV_GET_VIEWPORT))(dev, viewport);
}
static inline long dev_set_viewport(void *dev, const d3d_viewport *viewport) {
    return ((long (D3DCALL *)(void *, const void *))VT(dev, DEV_SET_VIEWPORT))(dev, viewport);
}
static inline long dev_get_scissor_rect(void *dev, d3d_rect *rect) {
    return ((long (D3DCALL *)(void *, void *))VT(dev, DEV_GET_SCISSOR_RECT))(dev, rect);
}
static inline long dev_set_scissor_rect(void *dev, const d3d_rect *rect) {
    return ((long (D3DCALL *)(void *, const void *))VT(dev, DEV_SET_SCISSOR_RECT))(dev, rect);
}
static inline long dev_set_render_state(void *dev, u32 state, u32 value) {
    return ((d3d_fn_set_render_state)VT(dev, DEV_SET_RENDER_STATE))(dev, state, value);
}
static inline long dev_get_render_state(void *dev, u32 state, u32 *value) {
    return ((long (D3DCALL *)(void *, u32, u32 *))VT(dev, DEV_GET_RENDER_STATE))(dev, state, value);
}
static inline long dev_set_sampler_state(void *dev, u32 sampler, u32 state, u32 value) {
    return ((long (D3DCALL *)(void *, u32, u32, u32))VT(dev, DEV_SET_SAMPLER_STATE))(dev, sampler, state, value);
}
static inline long dev_get_sampler_state(void *dev, u32 sampler, u32 state, u32 *value) {
    return ((long (D3DCALL *)(void *, u32, u32, u32 *))VT(dev, DEV_GET_SAMPLER_STATE))(dev, sampler, state, value);
}
static inline long dev_set_texture(void *dev, u32 sampler, void *texture) {
    return ((long (D3DCALL *)(void *, u32, void *))VT(dev, DEV_SET_TEXTURE))(dev, sampler, texture);
}
/* the pixel shader now set, with a reference of its own (com_release) */
static inline long dev_get_pixel_shader(void *dev, void **shader) {
    return ((long (D3DCALL *)(void *, void **))VT(dev, DEV_GET_PIXEL_SHADER))(dev, shader);
}
static inline long dev_set_pixel_shader_constant_f(void *dev, u32 first, const float *values, u32 count) {
    return ((d3d_fn_set_pixel_shader_constant_f)VT(dev, DEV_SET_PIXEL_SHADER_CONSTANT_F))(dev, first, values, count);
}

static inline long tex_get_level_desc(void *texture, u32 level, d3d_surface_desc *desc) {
    return ((long (D3DCALL *)(void *, u32, void *))VT(texture, TEX_GET_LEVEL_DESC))(texture, level, desc);
}
/* the level's surface, with a reference of its own (com_release) */
static inline long tex_get_surface_level(void *texture, u32 level, void **surface) {
    return ((long (D3DCALL *)(void *, u32, void **))VT(texture, TEX_GET_SURFACE_LEVEL))(texture, level, surface);
}
static inline long tex_lock_rect(void *texture, u32 level, d3d_locked_rect *locked) {
    return ((long (D3DCALL *)(void *, u32, void *, void *, u32))VT(texture, TEX_LOCK_RECT))(
        texture, level, locked, 0, 0);
}
static inline long tex_unlock_rect(void *texture, u32 level) {
    return ((long (D3DCALL *)(void *, u32))VT(texture, TEX_UNLOCK_RECT))(texture, level);
}

static inline long dev_create_pixel_shader(void *dev, const u32 *code, void **shader) {
    return ((long (D3DCALL *)(void *, const u32 *, void **))VT(dev, DEV_CREATE_PIXEL_SHADER))(dev, code, shader);
}
/* a shader's code: with data 0, *size becomes its size in bytes */
static inline long shader_get_function(void *shader, void *data, u32 *size) {
    return ((long (D3DCALL *)(void *, void *, u32 *))VT(shader, SHADER_GET_FUNCTION))(shader, data, size);
}

#endif
