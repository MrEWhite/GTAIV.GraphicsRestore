/*
 * GTAIV.GraphicsRestore - grass: the game's grass and other scattered objects at any View Distance and Detail
 * Distance as they are at the game's default 25 and 31.
 *
 * GTA IV scatters small objects over the ground around the camera while it runs: grass, bushes, flowers, litter
 * (procedural objects, procedural.dat). Above the default sliders - View Distance 25 and Detail Distance 31, which
 * are also what the consoles have - much of the grass is missing, and the higher the Detail Distance the more.
 *
 * Why. The plant code (16fb6a0) keeps the ground triangles that have a corner within a radius of the camera and
 * fills each with objects. The radius is half the Detail Distance in metres plus 20 (c87760): 40 m at Detail
 * Distance 31, 75 m at 100. It has room for 512 triangles, and the object manager (1683290) for 512 objects, which
 * is about what the 40 m circle takes. In a larger circle the 512 are used up by triangles anywhere in it, most of
 * them far away, and the ground near the camera stays bare. (The View Distance has no part in that.)
 * The objects themselves are drawn like every other object: as far as their model's draw distance times the view's
 * scale, which has the View Distance in it, and fading out over the Detail Distance in metres beyond that.
 *
 * What the mod does, for these objects only:
 *   placing   the plant code's radius is worked out from Detail Distance 31, whatever the slider says: the two
 *             instructions that read the Detail Distance for it (c87760, c87156) read the mod's value instead.
 *   drawing   where the game works out how far away an object is drawn and how it fades (ae7990 for the world's
 *             objects, aebdf0 / aebff0 for those the interior scan finds), a procedural object - one with the flag
 *             c08de0 sets when it places it, and nothing else sets - gets the view's scale and the fade distance of
 *             View Distance 25 and Detail Distance 31. Every other object runs the game's own instruction.
 * So the same objects stand in the same places, are drawn as far and fade the same as at 25 and 31. Everything else
 * in the game follows the sliders as before. With the sliders at 25 and 31 the mod's values are the game's.
 *
 * The values of 25 and 31 are worked out as the game works out its own, at the same moments:
 *   - when the game applies its settings (59eef0, 59f200), or adjusts them for -autoconfig (9667c0), it turns the
 *     two settings into the View Distance scale (118d838) and the Detail Distance in metres (103f714, through
 *     aebd70). The mod stands in front of the three calls of aebd70 and does the same sums for 25 and 31.
 *   - for every view the game draws (render phase), 8f76c0 multiplies the View Distance scale with the viewport's
 *     and the phase's own factors; the mod stands in front of its call (8f78cb) and does the same with its scale.
 *   - the phase keeps that product for the scan of the world's objects (ae4b87: phase+0x8ec, times 103f6c4,
 *     into phase+0x934); the mod does the same with its product.
 * Each time the mod first checks that its sum is the game's: it has to give the game's own result, bit for bit
 * (for the settings: for one of the 100 values a setting can have). Only then does it use its sum for 25 and 31.
 * Otherwise (the game's code is not what it is taken for) the game's value is used and the log says so. All sums
 * are the game's: the same single-precision instructions with the same operands in the same order (f32_mul and
 * f32_add below; the C code only passes the floats around, as their 32 bits, and never does arithmetic on them).
 *
 * Settings ([Grass] in GTAIV.GraphicsRestore.ini, read once at start-up):
 *   Enabled            1: as above                      0: the mod changes nothing (the default)
 * No files are needed.
 */
#include "grass.h"

/* ---------------------------------------------------------------- the game */
/* The game keeps View Distance and Detail Distance as settings 0 to 99: the menu's number - 1. */
#define REFERENCE_VIEW    24          /* View Distance 25 */
#define REFERENCE_DETAIL  30          /* Detail Distance 31 */
#define N_SETTINGS        100

#define VIEW_SCALE        0x118d838   /* the View Distance as a scale: 0.725 + setting x 1.275 / 99 */
#define DETAIL_METRES     0x103f714   /* the Detail Distance in metres: 10 + setting x 100 / 99 */
#define SET_DETAIL        0xaebd70    /* cdecl (float metres): stores DETAIL_METRES, then the plant radius (c87760) */
#define SETTING_STEP      0xfe8714    /* the constants of those sums: 1 / 99, */
#define VIEW_RANGE        0xfe8924    /* 1.275, */
#define VIEW_BASE         0xfe8888    /* 0.725, */
#define DETAIL_RANGE      0xfe8bb0    /* 100, */
#define DETAIL_BASE       0xfe8b08    /* 10 */
#define AUTOCONFIG_FACTOR 0x1037964   /* -autoconfig: what the settings are multiplied with (9667c0) */
#define SETTING_MAX       0xfe8bac    /* 99: the most a setting can be after that */

#define PHASE_SCALE       0x8f76c0    /* thiscall view manager (viewport, phase, float out[3]): out[1] is the scale */
#define PHASE_SCALE_CALL  0x8f78cb    /* its call; the result goes to phase+0x8e8 .. phase+0x8f0 */
#define SCALE_STORE       0xae4b87    /* mulss xmm0, [103f6c4]: phase+0x8ec (in xmm0) on its way to phase+0x934 */
#define SCALE_UNIT        0x103f6c4   /* 1.0 */

/* the calls of SET_DETAIL: from the settings (two functions) and from -autoconfig */
#define SETTINGS_CALL_1   0x59ef56
#define SETTINGS_CALL_2   0x59f45c
#define AUTOCONFIG_CALL   0x96694a
/* the plant code's two reads of DETAIL_METRES: movss xmm0, [103f714] */
#define PLANT_RADIUS_1    0xc87760
#define PLANT_RADIUS_2    0xc87156

/* Every instruction of the game that is checked or replaced here has one form, 8 bytes long: F3 0F <opcode> <modrm>
   and four bytes (an address, or an offset from a register) - a movss, mulss or addss with a float in memory. */
#define INSTRUCTION_BYTES 8

/* ---------------------------------------------------------------- single-precision arithmetic, as the game does it
   A float is kept as its 32 bits (f32), and worked on only by the instructions the game's code uses, so a sum made
   here comes out bit for bit as the game's does. (The plugin's C code is compiled to use the x87 unit for floats,
   which rounds differently; this file has no float arithmetic in C.) Two results are the same when their bits
   are. */
typedef u32 f32;
#define GAME_F32(address) (*(const f32 *)CE(address)) /* a float in the game's memory, at a game address */
#define F32_AT(pointer)   (*(const f32 *)(pointer))   /* and at a pointer */
#define F32_ZERO          0u                          /* 0.0 */

/* a * b: mulss */
__attribute__((naked)) static f32 __cdecl f32_mul(f32 a, f32 b) {
    __asm__ volatile("movss 4(%esp), %xmm0\n\t"
                     "mulss 8(%esp), %xmm0\n\t"
                     "movd %xmm0, %eax\n\t"
                     "retl");
}
/* a + b: addss */
__attribute__((naked)) static f32 __cdecl f32_add(f32 a, f32 b) {
    __asm__ volatile("movss 4(%esp), %xmm0\n\t"
                     "addss 8(%esp), %xmm0\n\t"
                     "movd %xmm0, %eax\n\t"
                     "retl");
}
/* a whole number as a float: cvtsi2ss (the game's cvtdq2ps gives the same) */
__attribute__((naked)) static f32 __cdecl f32_from_int(i32 n) {
    __asm__ volatile("cvtsi2ssl 4(%esp), %xmm0\n\t"
                     "movd %xmm0, %eax\n\t"
                     "retl");
}
/* a > b, as "comiss a, b; ja" decides it (never with a value that is not a number) */
__attribute__((naked)) static int __cdecl f32_above(f32 a, f32 b) {
    __asm__ volatile("movss 4(%esp), %xmm0\n\t"
                     "xorl %eax, %eax\n\t"
                     "comiss 8(%esp), %xmm0\n\t"
                     "seta %al\n\t"
                     "retl");
}

/* the whole part of a float (for the log only): cvttss2si */
__attribute__((naked)) static i32 __cdecl f32_whole(f32 a) {
    __asm__ volatile("cvttss2sil 4(%esp), %eax\n\t"
                     "retl");
}

/* ---------------------------------------------------------------- the log
   These lines are written while the game runs, from its own threads: the mod's background thread writes the log's
   file, so the game never waits for it. */

/* x.xx */
static void log_hundredths(f32 value) {
    u32 h = (u32)f32_whole(f32_add(f32_mul(value, 0x42c80000 /* 100.0 */), 0x3f000000 /* 0.5 */));
    log_dec(h / 100);
    log_text(".");
    log_dec(h / 10 % 10);
    log_dec(h % 10);
}

/* a line, the first time only ('said' remembers) */
static void log_once(u8 *said, const char *line) {
    if (*said) return;
    *said = 1;
    background_start();
    log_text(line);
    log_flush();
}

/* ---------------------------------------------------------------- View Distance 25 and Detail Distance 31
   What the game's settings code makes of them. g_grass_ref_detail is read by the game's plant code and by the
   thunks below; it starts as the game's own value, and stays that until the game applies its settings. */
f32 g_grass_ref_detail;                               /* DETAIL_METRES for Detail Distance 31 */
static f32 g_ref_view_scale;                          /* VIEW_SCALE for View Distance 25 */
static u8 g_ref_known;                                /* the game has applied its settings since the mod started */

/* A setting (0 to 99) as the game's sums take it: as it is, or with -autoconfig (9667c0) times its factor and kept
   within 0 to 99. */
static f32 setting_value(i32 setting, int autoconfig) {
    f32 value = f32_from_int(setting);
    if (!autoconfig) return value;
    f32 scaled = f32_mul(value, GAME_F32(AUTOCONFIG_FACTOR));
    if (f32_above(scaled, GAME_F32(SETTING_MAX))) return GAME_F32(SETTING_MAX);
    if (f32_above(F32_ZERO, scaled)) return F32_ZERO;
    return scaled;
}
/* the game's sums (59eef0..59ef51, the same in 59f200 and 9667c0): setting / 99 x range + base */
static f32 view_scale_of(f32 setting) {
    return f32_add(f32_mul(f32_mul(setting, GAME_F32(SETTING_STEP)), GAME_F32(VIEW_RANGE)), GAME_F32(VIEW_BASE));
}
static f32 detail_metres_of(f32 setting) {
    return f32_add(f32_mul(f32_mul(setting, GAME_F32(SETTING_STEP)), GAME_F32(DETAIL_RANGE)), GAME_F32(DETAIL_BASE));
}

/* The game's setting (0 to 99) of which 'sum' makes 'value' - adjusted as -autoconfig does if 'autoconfig' - or -1
   when there is none: then the sum is not the game's. 'guess' is tried first. */
static i32 setting_of(f32 value, f32 (*sum)(f32 setting), int autoconfig, i32 guess) {
    for (i32 n = -1; n < N_SETTINGS; n++) {
        i32 setting = n < 0 ? guess : n;
        if (sum(setting_value(setting, autoconfig)) == value) return setting;
    }
    return -1;
}

/* the log's line about the game's two settings and what the grass gets in their place */
static void log_settings(i32 view, i32 detail, f32 metres) {
    background_start();
    log_text("grass: View Distance ");
    log_dec((u32)view + 1);
    log_text(", Detail Distance ");
    log_dec((u32)detail + 1);
    log_text(" - placed and drawn as at 25 and 31: view scale ");
    log_hundredths(g_ref_view_scale);
    log_text(" for ");
    log_hundredths(GAME_F32(VIEW_SCALE));
    log_text(", ");
    log_hundredths(g_grass_ref_detail);
    log_text(" m for ");
    log_hundredths(metres);
    log_text(" m\r\n");
    log_flush();
}

/* The game has just stored its View Distance scale and is about to store 'metres', its Detail Distance: both made
   from its settings by the sums above, adjusted as -autoconfig does if 'autoconfig'. The mod's values for 25 and 31
   are made the same way - but only once both of the game's values are found to be what the mod's sums make of two
   settings. Otherwise the mod's values are the game's own. */
static void set_reference(int autoconfig, f32 metres) {
    static i32 view = REFERENCE_VIEW, detail = REFERENCE_DETAIL;   /* the game's settings as the log last had them */
    static u8 said_settings, said_autoconfig, said_unexpected;
    i32 view_now = setting_of(GAME_F32(VIEW_SCALE), view_scale_of, autoconfig, view);
    i32 detail_now = setting_of(metres, detail_metres_of, autoconfig, detail);
    g_ref_known = 1;
    if (view_now < 0 || detail_now < 0) {
        g_ref_view_scale = GAME_F32(VIEW_SCALE);
        g_grass_ref_detail = metres;
        log_once(&said_unexpected, "grass: the game's View Distance and Detail Distance are not worked out as "
                                   "expected - the grass follows the sliders\r\n");
        return;
    }
    g_ref_view_scale = view_scale_of(setting_value(REFERENCE_VIEW, autoconfig));
    g_grass_ref_detail = detail_metres_of(setting_value(REFERENCE_DETAIL, autoconfig));
    if (autoconfig) {                                 /* it adjusts again and again: said once */
        log_once(&said_autoconfig, "grass: -autoconfig adjusts the two distances - the grass is placed and drawn as "
                                   "at 25 and 31 with the same adjustment\r\n");
        return;
    }
    if (said_settings && view_now == view && detail_now == detail) return;   /* the log has them */
    said_settings = 1;
    view = view_now;
    detail = detail_now;
    log_settings(view, detail, metres);
}

/* in front of the game's calls of SET_DETAIL; 'metres' is the call's argument */
__attribute__((used)) void grass_reference_from_settings(const f32 *metres) {
    set_reference(0, *metres);
}
__attribute__((used)) void grass_reference_from_autoconfig(const f32 *metres) {
    set_reference(1, *metres);
}

/* ---------------------------------------------------------------- the scale of each render phase
   For every phase the mod has seen: what the game made of the View Distance scale for it, and what it would have
   made of View Distance 25's. The thunks look a phase up while the game scans its objects, on any thread; the
   entries are filled in on the game's main thread only, by the two functions below.
   A phase's entry is found by the phase's address. Phases come and go (a television, the phone's camera), so when
   all entries are taken the one that was filled in longest ago gets the new phase. */
typedef struct {
    u32 phase;                                        /* the phase's address; 0: no phase (never matches) */
    f32 game_scale;                                   /* phase+0x934 as the game last worked it out */
    f32 ref_scale;                                    /* the same for View Distance 25 */
    f32 game_base;                                    /* phase+0x8ec as the game last worked it out */
    f32 ref_base;                                     /* the same for View Distance 25 */
    u32 filled;                                       /* g_fills when the base was last worked out */
} phase_reference;
_Static_assert(sizeof(phase_reference) == 24 && __builtin_offsetof(phase_reference, game_scale) == 4 &&
                   __builtin_offsetof(phase_reference, ref_scale) == 8,
               "grass_scale_address below reads these fields by their offsets");
#define MAX_PHASES 128
phase_reference g_grass_phases[MAX_PHASES];
phase_reference *g_grass_phases_end = g_grass_phases; /* past the last entry in use */
static phase_reference g_no_phase;                    /* an entry of no phase, for before the first look-up */
phase_reference *g_grass_last_phase = &g_no_phase;    /* the entry looked up last: mostly the one asked for next */
static u32 g_fills;                                   /* how often a base was filled in: the entries' clock */

static phase_reference *phase_entry(u32 phase) {
    for (phase_reference *p = g_grass_phases; p < g_grass_phases_end; p++)
        if (p->phase == phase) return p;
    return 0;
}

/* The phase's entry with its base filled in. A new phase gets its address last, so that a thread looking it up
   finds the entry complete or not at all. */
static void fill_phase_base(u32 phase, f32 game_base, f32 ref_base) {
    phase_reference *p = phase_entry(phase);
    if (p) {
        p->game_base = game_base;
        p->ref_base = ref_base;
        p->filled = ++g_fills;
        return;
    }
    if (g_grass_phases_end < g_grass_phases + MAX_PHASES) {
        p = g_grass_phases_end;
    } else {                                          /* all taken: the one filled in longest ago */
        p = g_grass_phases;
        for (phase_reference *q = g_grass_phases; q < g_grass_phases_end; q++)
            if (g_fills - q->filled > g_fills - p->filled) p = q;
        p->phase = 0;
    }
    p->game_scale = F32_ZERO;                         /* no scale yet: grass_on_scale_stored works them out */
    p->ref_scale = F32_ZERO;
    p->game_base = game_base;
    p->ref_base = ref_base;
    p->filled = ++g_fills;
    p->phase = phase;
    if (p == g_grass_phases_end) g_grass_phases_end = p + 1;
}

/* the game's product (8f76d7..8f7773), with 'view_scale' as the View Distance scale: the viewport's factor times
   it, times three more factors of the viewport and the phase; with the manager's field-of-view correction on,
   the correction 8f76c0 worked out (out[2]) times all that */
static f32 phase_scale_of(const u8 *manager, const u8 *viewport, const u8 *phase, const f32 *out, f32 view_scale) {
    f32 scale = f32_mul(F32_AT(viewport + 0x410), view_scale);
    scale = f32_mul(scale, F32_AT(viewport + 0x41c));
    scale = f32_mul(scale, F32_AT(phase + 0x8d4));
    scale = f32_mul(scale, F32_AT(phase + 0x8e0));
    return manager[0x452] ? f32_mul(out[2], scale) : scale;
}

/* After the game's 8f76c0 for a phase. call[0]: the view manager (its View Distance scale at +0x48), call[2..4]:
   the function's arguments viewport, phase and out. */
__attribute__((used)) void grass_on_phase_scale(const u32 *call) {
    const u8 *manager = (const u8 *)call[0], *viewport = (const u8 *)call[2], *phase = (const u8 *)call[3];
    const f32 *out = (const f32 *)call[4];
    f32 ref_base = out[1];                            /* the game's own, unless the mod's sum is known to be right */
    if (phase_scale_of(manager, viewport, phase, out, F32_AT(manager + 0x48)) == out[1]) {
        if (g_ref_known) ref_base = phase_scale_of(manager, viewport, phase, out, g_ref_view_scale);
    } else {
        static u8 said;
        log_once(&said, "grass: a view's scale is not worked out as expected - grass in it is drawn as far as the "
                        "View Distance slider says\r\n");
    }
    fill_phase_base((u32)phase, out[1], ref_base);
}

/* Before the game works out phase+0x934 from phase+0x8ec (ae4b7c..ae4b92: times 103f6c4): the same for View
   Distance 25, if phase+0x8ec is still what 8f76c0 last made for the phase. */
__attribute__((used)) void grass_on_scale_stored(const u8 *phase) {
    phase_reference *p = phase_entry((u32)phase);
    if (!p) return;
    f32 base = F32_AT(phase + 0x8ec), unit = GAME_F32(SCALE_UNIT);
    f32 game_scale = f32_mul(base, unit);
    p->ref_scale = base == p->game_base ? f32_mul(p->ref_base, unit) : game_scale;
    p->game_scale = game_scale;
}

/* The address of the scale to use for a procedural object in the phase in eax (returned in eax; changes the flags
   and nothing else): the mod's for View Distance 25 when it has one for the phase and the phase's own scale is
   still the one it was worked out for, otherwise the phase's own. */
__attribute__((naked, used)) void grass_scale_address(void) {
    __asm__ volatile("pushl %ecx\n\t"
                     "movl _g_grass_last_phase, %ecx\n\t"
                     "cmpl %eax, (%ecx)\n\t"               /* the phase looked up last? */
                     "je 3f\n\t"
                     "movl $_g_grass_phases, %ecx\n"
                     "1:\n\t"
                     "cmpl _g_grass_phases_end, %ecx\n\t"
                     "jae 4f\n\t"
                     "cmpl %eax, (%ecx)\n\t"
                     "je 2f\n\t"
                     "addl $24, %ecx\n\t"                  /* sizeof(phase_reference) */
                     "jmp 1b\n"
                     "2:\n\t"
                     "movl %ecx, _g_grass_last_phase\n"
                     "3:\n\t"
                     "pushl %edx\n\t"
                     "movl 4(%ecx), %edx\n\t"              /* game_scale */
                     "cmpl %edx, 0x934(%eax)\n\t"
                     "popl %edx\n\t"
                     "jne 4f\n\t"
                     "leal 8(%ecx), %eax\n\t"              /* ref_scale */
                     "popl %ecx\n\t"
                     "retl\n"
                     "4:\n\t"                              /* no entry, or another scale by now: the phase's own */
                     "addl $0x934, %eax\n\t"
                     "popl %ecx\n\t"
                     "retl");
}

/* ---------------------------------------------------------------- in front of the game's functions
   The game's callers were compiled knowing exactly which registers these functions change, so the mod's C code
   runs with every register and flag saved and put back. */
#define SAVE_ALL                                                                                                    \
    "pushfl\n\t"                                                                                                    \
    "pushal\n\t"                                                                                                    \
    "subl $128, %esp\n\t"                                                                                           \
    "movups %xmm0, (%esp)\n\t"                                                                                      \
    "movups %xmm1, 16(%esp)\n\t"                                                                                    \
    "movups %xmm2, 32(%esp)\n\t"                                                                                    \
    "movups %xmm3, 48(%esp)\n\t"                                                                                    \
    "movups %xmm4, 64(%esp)\n\t"                                                                                    \
    "movups %xmm5, 80(%esp)\n\t"                                                                                    \
    "movups %xmm6, 96(%esp)\n\t"                                                                                    \
    "movups %xmm7, 112(%esp)\n\t"
#define RESTORE_ALL                                                                                                 \
    "movups (%esp), %xmm0\n\t"                                                                                      \
    "movups 16(%esp), %xmm1\n\t"                                                                                    \
    "movups 32(%esp), %xmm2\n\t"                                                                                    \
    "movups 48(%esp), %xmm3\n\t"                                                                                    \
    "movups 64(%esp), %xmm4\n\t"                                                                                    \
    "movups 80(%esp), %xmm5\n\t"                                                                                    \
    "movups 96(%esp), %xmm6\n\t"                                                                                    \
    "movups 112(%esp), %xmm7\n\t"                                                                                   \
    "addl $128, %esp\n\t"                                                                                           \
    "popal\n\t"                                                                                                     \
    "popfl\n\t"
#define SAVED_BYTES "164"                             /* what SAVE_ALL puts on the stack: 4 + 32 + 128 bytes */

/* in place of the game's calls of SET_DETAIL: the mod's part, given where the call's argument is (the metres:
   above what was saved and the return address), then the game's function */
u32 g_grass_set_detail;                               /* CE(SET_DETAIL) */
__attribute__((naked, used)) static void settings_detail_thunk(void) {
    __asm__ volatile(SAVE_ALL
                     "leal " SAVED_BYTES "+4(%esp), %eax\n\t"
                     "pushl %eax\n\t"
                     "calll _grass_reference_from_settings\n\t"
                     "addl $4, %esp\n\t"
                     RESTORE_ALL
                     "jmpl *_g_grass_set_detail");
}
__attribute__((naked, used)) static void autoconfig_detail_thunk(void) {
    __asm__ volatile(SAVE_ALL
                     "leal " SAVED_BYTES "+4(%esp), %eax\n\t"
                     "pushl %eax\n\t"
                     "calll _grass_reference_from_autoconfig\n\t"
                     "addl $4, %esp\n\t"
                     RESTORE_ALL
                     "jmpl *_g_grass_set_detail");
}

/* in place of the game's call of PHASE_SCALE: the game's function with the same arguments, then the mod's part */
u32 g_grass_phase_scale;                              /* CE(PHASE_SCALE) */
__attribute__((naked, used)) static void phase_scale_thunk(void) {
    __asm__ volatile("pushl %ecx\n\t"                      /* the view manager, for the mod's part */
                     "pushl 16(%esp)\n\t"                  /* out, phase, viewport: the call's arguments again */
                     "pushl 16(%esp)\n\t"
                     "pushl 16(%esp)\n\t"
                     "calll *_g_grass_phase_scale\n\t"     /* (it takes them off the stack) */
                     SAVE_ALL
                     "leal " SAVED_BYTES "(%esp), %eax\n\t" /* the manager, the return address, the arguments */
                     "pushl %eax\n\t"
                     "calll _grass_on_phase_scale\n\t"
                     "addl $4, %esp\n\t"
                     RESTORE_ALL
                     "leal 4(%esp), %esp\n\t"              /* the manager (lea: the flags stay) */
                     "retl $12");
}

/* in place of the instruction at SCALE_STORE (the phase in esi): the mod's part, then the instruction (a copy) */
u32 g_grass_scale_store;                              /* the copy of the instruction, which goes on at ae4b8f */
__attribute__((naked, used)) static void scale_store_thunk(void) {
    __asm__ volatile(SAVE_ALL
                     "pushl %esi\n\t"
                     "calll _grass_on_scale_stored\n\t"
                     "addl $4, %esp\n\t"
                     RESTORE_ALL
                     "jmpl *_g_grass_scale_store");
}

/* ---------------------------------------------------------------- the instructions that read the two values
   Where the game works out how far an object is drawn and how it fades, it reads the Detail Distance in metres
   (103f714) and the phase's scale (phase+0x934). Each of these 15 instructions (8 bytes: movss, mulss or addss
   with the value as its second operand) becomes a jump to a fork, a few bytes of code made at start-up:
       is the object a procedural object?
       no:  the game's instruction (a copy of it), and back to what follows it
       yes: to the instruction's thunk below - the same instruction with the mod's value, and back
   An ordinary object costs the test and two jumps. A procedural object has flag 0x200000 at +0x24 (bit 0x20 of
   the byte at +0x26), which c08de0 sets when the object manager places one and nothing else sets. The flags
   register is free at each of the 15 (the next instruction that reads it is always after one that sets it).
   Each instruction has a thunk and an entry in g_reads below, in the same order: a thunk's 'index' is its
   instruction's place in g_reads, and g_grass_after[index] where the game goes on after it. */
#define N_READS 15
u32 g_grass_after[N_READS];                           /* where the game goes on after each instruction */

/* <instruction> [103f714], <xmm>  ->  with the metres of Detail Distance 31 */
#define DETAIL_THUNK(name, index, instruction, xmm)                                                                 \
    __attribute__((naked, used)) static void name(void) {                                                           \
        __asm__ volatile(instruction " _g_grass_ref_detail, %" xmm "\n\t"                                           \
                         "jmpl *_g_grass_after+4*" #index);                                                         \
    }

/* <instruction> [<phase>+0x934], <xmm>  ->  with the phase's scale for View Distance 25 */
#define SCALE_THUNK(name, index, instruction, phase, xmm)                                                           \
    __attribute__((naked, used)) static void name(void) {                                                           \
        __asm__ volatile("pushl %eax\n\t"                                                                           \
                         "movl %" phase ", %eax\n\t"                                                                \
                         "calll _grass_scale_address\n\t"                                                           \
                         instruction " (%eax), %" xmm "\n\t"                                                        \
                         "popl %eax\n\t"                                                                            \
                         "jmpl *_g_grass_after+4*" #index);                                                         \
    }

/* ae7990: the world's objects (one object and the first phase a call) */
SCALE_THUNK(world_scale, 0, "movss", "edx", "xmm2")          /* ae7b12: the draw distance = scale x the model's */
DETAIL_THUNK(world_far_detail, 1, "movss", "xmm0")           /* ae7b3a: objects drawn further than 300 m */
DETAIL_THUNK(world_fade, 2, "movss", "xmm2")                 /* ae7bff: the fade distance */
DETAIL_THUNK(world_fade_again, 3, "movss", "xmm2")           /* ae7dcd: the same, read again */
SCALE_THUNK(world_scale_again, 4, "movss", "eax", "xmm0")    /* ae7def: the draw distance again */
/* aebdf0 and aebff0: the objects the interior scan finds (one object and one phase a call) */
SCALE_THUNK(scan_far_scale, 5, "movss", "edi", "xmm1")       /* aebf9d: objects drawn further than 300 m */
DETAIL_THUNK(scan_far_detail, 6, "addss", "xmm0")            /* aebfb2 */
DETAIL_THUNK(scan_fade_distance, 7, "movss", "xmm0")         /* aebff7: the fade distance */
SCALE_THUNK(scan_scale, 8, "mulss", "ebx", "xmm0")           /* aec03a: the draw distance = the model's x scale */
DETAIL_THUNK(scan_detail, 9, "movss", "xmm3")                /* aec0c1 */
SCALE_THUNK(scan_scale_lod, 10, "mulss", "ebx", "xmm0")      /* aec0e8 */
SCALE_THUNK(scan_scale_visible, 11, "mulss", "ebx", "xmm0")  /* aec13f */
DETAIL_THUNK(scan_detail_again, 12, "movss", "xmm3")         /* aec216 */
SCALE_THUNK(scan_scale_fade, 13, "mulss", "ebx", "xmm0")     /* aec234 */
DETAIL_THUNK(scan_fade, 14, "movss", "xmm1")                 /* aec286: the fade */

/* the 15 instructions: F3 0F <opcode> <modrm> and four bytes, the address 103f714 or the offset 0x934 */
enum { DETAIL, SCALE };
static const struct {
    u32 at;
    u8 opcode, modrm, reads;
    void (*thunk)(void);
} g_reads[] = {
    {0xae7b12, 0x10, 0x92, SCALE, world_scale},         /* movss xmm2, [edx+0x934] */
    {0xae7b3a, 0x10, 0x05, DETAIL, world_far_detail},   /* movss xmm0, [103f714] */
    {0xae7bff, 0x10, 0x15, DETAIL, world_fade},         /* movss xmm2, [103f714] */
    {0xae7dcd, 0x10, 0x15, DETAIL, world_fade_again},   /* movss xmm2, [103f714] */
    {0xae7def, 0x10, 0x80, SCALE, world_scale_again},   /* movss xmm0, [eax+0x934] */
    {0xaebf9d, 0x10, 0x8F, SCALE, scan_far_scale},      /* movss xmm1, [edi+0x934] */
    {0xaebfb2, 0x58, 0x05, DETAIL, scan_far_detail},    /* addss xmm0, [103f714] */
    {0xaebff7, 0x10, 0x05, DETAIL, scan_fade_distance}, /* movss xmm0, [103f714] */
    {0xaec03a, 0x59, 0x83, SCALE, scan_scale},          /* mulss xmm0, [ebx+0x934] */
    {0xaec0c1, 0x10, 0x1D, DETAIL, scan_detail},        /* movss xmm3, [103f714] */
    {0xaec0e8, 0x59, 0x83, SCALE, scan_scale_lod},      /* mulss xmm0, [ebx+0x934] */
    {0xaec13f, 0x59, 0x83, SCALE, scan_scale_visible},  /* mulss xmm0, [ebx+0x934] */
    {0xaec216, 0x10, 0x1D, DETAIL, scan_detail_again},  /* movss xmm3, [103f714] */
    {0xaec234, 0x59, 0x83, SCALE, scan_scale_fade},     /* mulss xmm0, [ebx+0x934] */
    {0xaec286, 0x10, 0x0D, DETAIL, scan_fade},          /* movss xmm1, [103f714] */
};
_Static_assert(sizeof g_reads / sizeof *g_reads == N_READS, "one entry for each thunk above");

/* The fork's test. The object is in esi at 14 of the 15. At aebff7, the first instruction after aebff0's
   "sub esp, 8", it is not yet: it is the function's first argument, above those 8 bytes and the return address. */
#define OBJECT_ON_STACK 0xaebff7
static const u8 g_test_esi[4] = {0xF6, 0x46, 0x26, 0x20};       /* test byte [esi+0x26], 0x20 */
static const u8 g_test_stack[10] = {0x50,                       /* push eax */
                                    0x8B, 0x44, 0x24, 0x10,     /* mov eax, [esp+0x10]: the object */
                                    0xF6, 0x40, 0x26, 0x20,     /* test byte [eax+0x26], 0x20 */
                                    0x58};                      /* pop eax (the flags stay) */
#define FORK_BYTES 32                                 /* room for one: the test, a jne, the instruction, a jmp */
_Static_assert(sizeof g_test_stack + 6 + INSTRUCTION_BYTES + 5 <= FORK_BYTES, "the longest fork fits");

/* The bytes of a jump with a 32-bit distance from 'code' to 'to': a jmp (E9, 5 bytes) or a jne (0F 85, 6 bytes).
   Returns how many. */
enum { JMP, JNE };
static u32 jump_bytes(u8 *code, int kind, u32 to) {
    u32 n = kind == JNE ? 2 : 1;
    code[0] = kind == JNE ? 0x0F : 0xE9;
    if (kind == JNE) code[1] = 0x85;
    u32 rel = to - (u32)(code + n + 4);
    memcpy(code + n, &rel, 4);
    return n + 4;
}

/* the fork of the instruction g_reads[i], written at 'code' */
static void make_fork(u8 *code, u32 i) {
    u32 at = g_reads[i].at;
    u32 n = at == OBJECT_ON_STACK ? sizeof g_test_stack : sizeof g_test_esi;
    memcpy(code, at == OBJECT_ON_STACK ? g_test_stack : g_test_esi, n);
    n += jump_bytes(code + n, JNE, (u32)g_reads[i].thunk);           /* procedural: the mod's instruction */
    memcpy(code + n, (const void *)CE(at), INSTRUCTION_BYTES);       /* otherwise the game's own */
    n += INSTRUCTION_BYTES;
    jump_bytes(code + n, JMP, CE(at + INSTRUCTION_BYTES));           /* and back */
}

/* ---------------------------------------------------------------- start-up */
int grass_enabled(void) {
    return GetPrivateProfileIntA("Grass", "Enabled", 0, g_ini_path) != 0;
}

void grass_off(void) {
    log_text("Enabled = 0: the grass is left as it is - placed and drawn by the View Distance and Detail Distance "
             "sliders\r\n");
}

/* the INSTRUCTION_BYTES bytes of such an instruction: F3 0F <opcode> <modrm> <four bytes> */
static void instruction_bytes(u8 *code, u8 opcode, u8 modrm, u32 last) {
    code[0] = 0xF3;
    code[1] = 0x0F;
    code[2] = opcode;
    code[3] = modrm;
    memcpy(code + 4, &last, 4);
}

/* placing: the reference values, and the plant code's radius from the mod's Detail Distance */
static int install_placing(void) {
    u8 plant_read[INSTRUCTION_BYTES];
    instruction_bytes(plant_read, 0x10, 0x05, CE(DETAIL_METRES));   /* movss xmm0, [103f714] */
    if (!calls_to(SETTINGS_CALL_1, SET_DETAIL) || !calls_to(SETTINGS_CALL_2, SET_DETAIL) ||
        !calls_to(AUTOCONFIG_CALL, SET_DETAIL) ||
        !expect_code(PLANT_RADIUS_1, plant_read, INSTRUCTION_BYTES, "plant radius") ||
        !expect_code(PLANT_RADIUS_2, plant_read, INSTRUCTION_BYTES, "plant radius"))
        return 0;
    g_grass_ref_detail = GAME_F32(DETAIL_METRES);
    g_grass_set_detail = CE(SET_DETAIL);
    patch_call(SETTINGS_CALL_1, (void *)settings_detail_thunk);
    patch_call(SETTINGS_CALL_2, (void *)settings_detail_thunk);
    patch_call(AUTOCONFIG_CALL, (void *)autoconfig_detail_thunk);
    u32 reference = (u32)&g_grass_ref_detail;         /* in place of 103f714, the instructions' last four bytes */
    write_code(PLANT_RADIUS_1 + 4, &reference, 4);
    write_code(PLANT_RADIUS_2 + 4, &reference, 4);
    return 1;
}

/* drawing: each phase's scale for View Distance 25, and the 15 instructions */
static int install_drawing(void) {
    u8 store[INSTRUCTION_BYTES];
    instruction_bytes(store, 0x59, 0x05, CE(SCALE_UNIT));           /* mulss xmm0, [103f6c4] */
    if (!calls_to(PHASE_SCALE_CALL, PHASE_SCALE) ||
        !expect_code(SCALE_STORE, store, INSTRUCTION_BYTES, "phase scale"))
        return 0;
    for (u32 i = 0; i < N_READS; i++) {
        u8 code[INSTRUCTION_BYTES];
        instruction_bytes(code, g_reads[i].opcode, g_reads[i].modrm,
                          g_reads[i].reads == DETAIL ? CE(DETAIL_METRES) : 0x934);
        if (!expect_code(g_reads[i].at, code, INSTRUCTION_BYTES, "draw distance")) return 0;
    }
    /* the copies of the game's instructions first: nothing is changed when the memory cannot be had */
    u8 *forks = VirtualAlloc(0, N_READS * FORK_BYTES, MEM_COMMIT_RESERVE, PAGE_EXECUTE_READWRITE);
    g_grass_scale_store = (u32)function_head_copy(SCALE_STORE, INSTRUCTION_BYTES);
    if (!forks || !g_grass_scale_store) return 0;
    for (u32 i = 0; i < N_READS; i++) {
        make_fork(forks + i * FORK_BYTES, i);
        g_grass_after[i] = CE(g_reads[i].at + INSTRUCTION_BYTES);
    }
    FlushInstructionCache(GetCurrentProcess(), forks, N_READS * FORK_BYTES);
    g_grass_phase_scale = CE(PHASE_SCALE);
    patch_call(PHASE_SCALE_CALL, (void *)phase_scale_thunk);
    patch_jmp_over(SCALE_STORE, INSTRUCTION_BYTES, (void *)scale_store_thunk);
    for (u32 i = 0; i < N_READS; i++) patch_jmp_over(g_reads[i].at, INSTRUCTION_BYTES, forks + i * FORK_BYTES);
    return 1;
}

int grass_init(void) {
    if (!install_placing()) {
        log_text("grass: code not as expected - nothing changed\r\n");
        return 0;
    }
    log_text("grass: placed as at Detail Distance 31, whatever the slider says\r\n");
    if (install_drawing())
        log_text("grass: drawn and faded as at View Distance 25 and Detail Distance 31\r\n");
    else
        log_text("grass: code not as expected - drawn as far as the sliders say\r\n");
    return 1;
}
