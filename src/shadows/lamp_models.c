/*
 * GTAIV.GraphicsRestore - shadows: FusionFix's replacement lamp models cast shadows as 1.0.4.0's originals did.
 *
 * With FusionFixShadows = 0 (default; settings.c). With 1, FusionFix's models are drawn as they are.
 *
 * What FusionFix changed
 *   FusionFix 5.1.2 replaces 37 of the lamp models in pc\data\maps\props\roadside\lamppost.img (BM_NYlamp*,
 *   BM_wall_light_*, CJ_NYLAMP*, CJ_DM_LIGHT_1, NY_MAN_FD_LAMP1, BM_FOUNT_LAMP; the img is the same in 1.0.4.0 and
 *   1.2.0.59). The geometry is unchanged; the shaders are not. Every piece that used gta_default, gta_normal,
 *   gta_spec or gta_normal_spec (draw bucket 0) now uses gta_normal_spec_reflect_emissive with emissivity 0 (draw
 *   bucket 4), so the bulbs can light up and the pieces stay out of night shadows: 1.0.4.0's lamp shadows draw
 *   buckets 0 and 3, never 4 (their phase flags have no 0x800). Three smaller changes reach shadows too:
 *   BM_NYlamp7_c's two alpha pieces became cutout (bucket 1 -> 3, now in every shadow) and BM_wall_light_02_n's bulb
 *   went from bucket 4 to 5 (no longer in the sun shadow). The rest (alpha <-> emissive-alpha slots swapped,
 *   buckets 1 and 5) never reaches a shadow.
 *
 * What is done here
 *   lamp_models.h has, per shader slot of each of those models, the original bucket and FusionFix's
 *   (tools/gen_lamp_models.py, from the original lamppost.img and FusionFix's GTAIV.EFLC.FusionFix.img).
 *   Every object the 1.0.4.0 list draw (86dbb0, sun and lamps alike) hands to its draw function goes through
 *   lamp_models_draw. For one of these models, a draw of bucket B is replaced by what the original model would
 *   draw in bucket B: for each bucket b the wanted pieces have in FusionFix's model, one draw of bucket b, with the
 *   other pieces of bucket b moved for that one draw to bucket 1 (never drawn into a shadow) by a render-thread
 *   command before it and put back by one after it. Pieces are only ever taken out of a draw, never added to a
 *   bucket the model does not have, so the engine's draw code is used as it is.
 *   The model must be FusionFix's as listed (shader count and buckets checked every time, on both threads);
 *   anything else - the original models, another version - is drawn as before, and the log says which it is.
 *   (FusionFix builds after 5.1.2 no longer replace the 25 BM_NYlamp, CJ_NYLAMP and BM_FOUNT_LAMP models: those
 *   are the game's originals there; the 12 they still replace are 5.1.2's.)
 */
#include "shadows_internal.h"
#include "lamp_models.h"

#define EXCLUDED_BUCKET 1                             /* bucket 1 (alpha) is never drawn into a shadow */

/* one "take these pieces out of bucket b" step; static, as the render thread runs it a frame later */
typedef struct {
    const struct lamp_model *m;
    i16 model_index;
    u8 bucket;                                        /* b */
    u8 active;                                        /* render thread: pieces moved, to be put back */
    u32 slots;                                        /* the pieces (shader slots) taken out */
} patch_desc;

typedef struct {
    const struct lamp_model *m;
    patch_desc desc[8][8];                            /* [wanted bucket B][drawn bucket b] */
    u8 logged;
} model_state;

static model_state g_state[N_LAMP_MODELS];
static u8 g_model_lookup[0x8000];                     /* by model index: 0 unknown, 1 not ours, 2 + i = g_state[i] */
static volatile u8 g_patches_queued;                  /* main thread: a take-out was queued at some time */
static u32 g_patches_active;                          /* render thread: take-outs not yet put back */

/* the shader slots of a model (1.2.0.59 8dcbf0: fragment type +0xb4, else the drawable behind +0xc; shader group
   at drawable +8: shader pointers at +8, count at +0xc; a shader's draw bucket is its byte +9) */
static u8 **model_shaders(i16 model_index, u32 *count) {
    if (model_index < 0) return 0;
    u8 *mi = ((u8 **)CE(CE_MODEL_INFOS))[model_index];
    if (!mi) return 0;
    u8 *drawable = 0;
    u8 *frag = *(u8 **)(mi + 8);
    if (frag) drawable = *(u8 **)(frag + 0xb4);
    else if (*(u8 ***)(mi + 0xc)) drawable = **(u8 ***)(mi + 0xc);
    if (!drawable) return 0;
    u8 *group = *(u8 **)(drawable + 8);
    if (!group) return 0;
    *count = *(u16 *)(group + 0xc);
    return *(u8 ***)(group + 8);
}

/* FusionFix's model as listed? exact: buckets as listed; main thread (strict = 0): a piece may be in bucket 1 for
   a draw of ours that the render thread is running */
static int is_ff_model(const struct lamp_model *m, i16 model_index, int strict) {
    u32 n;
    u8 **sh = model_shaders(model_index, &n);
    if (!sh || n != m->slots) return 0;
    for (u32 s = 0; s < n; s++) {
        if (!sh[s]) return 0;
        u8 b = sh[s][9];
        if (b != m->ff[s] && (strict || b != EXCLUDED_BUCKET)) return 0;
    }
    return 1;
}

/* the game's original model? (its buckets as lamppost.img has them; nothing of ours moves pieces of an original) */
static int is_original_model(const struct lamp_model *m, i16 model_index) {
    u32 n;
    u8 **sh = model_shaders(model_index, &n);
    if (!sh || n != m->slots) return 0;
    for (u32 s = 0; s < n; s++)
        if (!sh[s] || sh[s][9] != m->orig[s]) return 0;
    return 1;
}

/* ---------------------------------------------------------------- render thread */
static void patch_put_back(u32 arg) {
    patch_desc *d = (patch_desc *)arg;
    if (!d->active) return;
    d->active = 0;
    g_patches_active--;
    u32 n;
    u8 **sh = model_shaders(d->model_index, &n);
    if (!sh || n != d->m->slots) return;
    for (u32 s = 0; s < n; s++)
        if ((d->slots & (1u << s)) && sh[s]) sh[s][9] = d->m->ff[s];
}

static void patch_take_out(u32 arg) {
    patch_desc *d = (patch_desc *)arg;
    log_first_call(STEP_LAMP_MODEL_PATCH, "lamp model piece patch");
    patch_put_back(arg);                              /* only if its put-back command could not be made last time */
    if (!is_ff_model(d->m, d->model_index, 1)) return;
    u32 n;
    u8 **sh = model_shaders(d->model_index, &n);
    for (u32 s = 0; s < n; s++)
        if (d->slots & (1u << s)) sh[s][9] = EXCLUDED_BUCKET;
    d->active = 1;
    g_patches_active++;
}

/* after a shadow phase: nothing stays moved, even if a put-back command could not be made */
static void put_all_back(u32 unused) {
    (void)unused;
    for (u32 i = 0; g_patches_active && i < N_LAMP_MODELS; i++)
        for (u32 a = 0; a < 8; a++)
            for (u32 b = 0; b < 8; b++)
                if (g_state[i].desc[a][b].active) patch_put_back((u32)&g_state[i].desc[a][b]);
}
void lamp_models_after_phase(void) {
    if (g_patches_queued) queue_render_callback(put_all_back, 0);
}

/* ---------------------------------------------------------------- main thread (list draw) */
typedef u32 (__attribute__((thiscall)) *fn_entity_draw)(void *ent, u32 bucket, u32 mode, u32 alpha, i32 last);

static model_state *lookup(void *ent) {
    i16 idx = ENTITY_MODEL_INDEX(ent);
    if (idx < 0) return 0;
    u8 k = g_model_lookup[idx];
    if (k == 1) return 0;
    if (k >= 2) return &g_state[k - 2];
    u8 *mi = ((u8 **)CE(CE_MODEL_INFOS))[idx];
    u32 hash = mi ? *(u32 *)(mi + 0x3c) : 0;
    for (u32 i = 0; i < N_LAMP_MODELS; i++)
        if (hash && g_lamp_models[i].hash == hash) {
            g_state[i].m = &g_lamp_models[i];
            g_model_lookup[idx] = (u8)(2 + i);
            return &g_state[i];
        }
    g_model_lookup[idx] = 1;
    return 0;
}

static void draw_with_patch(void *ent, fn_entity_draw draw, model_state *st, i16 idx, u32 want, u32 b, const u32 *a) {
    const struct lamp_model *m = st->m;
    /* pieces of bucket b the original does not draw in bucket want */
    u32 out = 0;
    for (u32 s = 0; s < m->slots; s++)
        if (m->ff[s] == b && m->orig[s] != want) out |= 1u << s;
    patch_desc *d = &st->desc[want][b];
    if (out) {
        d->m = m;
        d->model_index = idx;
        d->bucket = (u8)b;
        d->slots = out;
        g_patches_queued = 1;
        queue_render_callback(patch_take_out, (u32)d);
    }
    draw(ent, b, a[1], a[2], (i32)a[3]);
    if (out) queue_render_callback(patch_put_back, (u32)d);
}

/* called for every object the transplanted list draw draws (ent, its 4 arguments: bucket, mode, alpha, -1) */
__attribute__((used)) void lamp_models_draw(void *ent, const u32 *a) {
    fn_entity_draw draw = (fn_entity_draw)(*(void ***)ent)[0x8c / 4];
    u32 want = a[0];
    /* the list draw asks for buckets 0 (lists 0, 1), 4 (list 5) and 3 (lists 2, 7); none of the pieces wanted in
       those is in bucket 1 in FusionFix's models, so bucket 1 is free to park pieces in (lamp_models.h checked) */
    model_state *st = !g_settings.fusionfix && (want == 0 || want == 3 || want == 4) ? lookup(ent) : 0;
    i16 idx = ENTITY_MODEL_INDEX(ent);
    if (!st || !is_ff_model(st->m, idx, 0)) {
        u32 n;
        if (st && !st->logged && model_shaders(idx, &n)) {   /* loaded, and not as listed */
            st->logged = 1;
            log_text("lamp model ");
            log_text(st->m->name);
            log_text(is_original_model(st->m, idx)
                         ? ": the game's original (FusionFix's dev builds no longer replace it) - casts shadows as "
                           "in 1.0.4.0\r\n"
                         : ": neither the game's original nor FusionFix 5.1.2's replacement (another version) - "
                           "drawn as it is\r\n");
        }
        draw(ent, a[0], a[1], a[2], (i32)a[3]);
        return;
    }
    const struct lamp_model *m = st->m;
    if (!st->logged) {
        st->logged = 1;
        log_text("lamp model ");
        log_text(m->name);
        log_text(": FusionFix's replacement, drawn into shadows as the original\r\n");
    }
    log_first_call(STEP_LAMP_MODEL_DRAW, "lamp model drawn as the original");
    /* the draw of the wanted bucket itself, always (as the list draw would make it), then one per other bucket
       that FusionFix moved wanted pieces to */
    draw_with_patch(ent, draw, st, idx, want, want, a);
    u32 done = 1u << want;
    for (u32 s = 0; s < m->slots; s++) {
        u32 b = m->ff[s];
        if (m->orig[s] != want || (done & (1u << b))) continue;
        done |= 1u << b;
        draw_with_patch(ent, draw, st, idx, want, b, a);
    }
}

/* the list draw's "call [vtable+0x8c]" sites (1.0.4.0 86e112 for lists 0, 1, 5 and 86ddf6 for lists 2 and 7) call
   this instead: ecx = the object, the 4 arguments on the stack (thiscall, ret 16) */
__attribute__((naked, used)) void lamp_models_thunk(void) {
    __asm__ volatile("pushal\n\t"
                     "leal 36(%esp), %eax\n\t"
                     "pushl %eax\n\t"
                     "pushl %ecx\n\t"
                     "calll _lamp_models_draw\n\t"
                     "addl $8, %esp\n\t"
                     "popal\n\t"
                     "retl $16");
}

/* 86e104: mov eax,[ebp+10h] / mov edx,[esi] / mov edx,[edx+8Ch] / push eax / mov ecx,esi / call edx
   -> the same up to "push eax", then mov ecx,esi / call lamp_models_thunk / 5 nops (86e107..86e113)
   86ddec: mov eax,[esi] / mov edx,[eax+8Ch] / mov ecx,esi / call edx
   -> mov ecx,esi / call lamp_models_thunk / 5 nops (86ddec..86ddf7; 86ddec is a jump target, the rest are not) */
int install_lamp_models(void) {
    static const u8 site_a[13] = {0x8B, 0x16, 0x8B, 0x92, 0x8C, 0, 0, 0, 0x50, 0x8B, 0xCE, 0xFF, 0xD2};
    static const u8 site_b[12] = {0x8B, 0x06, 0x8B, 0x90, 0x8C, 0, 0, 0, 0x8B, 0xCE, 0xFF, 0xD2};
    u8 *a = OLD_CODE_AT(86DBB0, 0x86e107);
    u8 *b = OLD_CODE_AT(86DBB0, 0x86ddec);
    if (memcmp(a, site_a, sizeof site_a) || memcmp(b, site_b, sizeof site_b)) {
        log_text("lamp model draw spots not as expected - FusionFix's lamp models cast shadows as they are\r\n");
        return 0;
    }
    u8 na[13] = {0x50, 0x8B, 0xCE, 0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90};
    u32 rel = (u32)lamp_models_thunk - (u32)(a + 8);
    memcpy(na + 4, &rel, 4);
    u8 nb[12] = {0x8B, 0xCE, 0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90};
    rel = (u32)lamp_models_thunk - (u32)(b + 7);
    memcpy(nb + 3, &rel, 4);
    memcpy(a, na, sizeof na);
    memcpy(b, nb, sizeof nb);
    FlushInstructionCache(GetCurrentProcess(), a, sizeof na);
    FlushInstructionCache(GetCurrentProcess(), b, sizeof nb);
    return 1;
}
