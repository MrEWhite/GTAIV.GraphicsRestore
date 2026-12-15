/*
 * GTAIV.GraphicsRestore - shadows: the Shadow Density slider in the Graphics menu.
 *
 * 1.2.0.59 turned 1.0.4.0's Shadow Density slider (0-16, the number of lamp and headlight shadows) into a 4-step
 * "Night Shadows" list, but kept the same preference (PREF_SHADOW_DENSITY, [1160ea8], menu row label MO_SHADOWDEN).
 * The mod gives the row back its 1.0.4.0 form and moves it under Vehicle Density (MO_CARS):
 *   - after every frontend menu file load (1.2.0.59 5be150 calls 5be250 at 5be1be): the row gets slider scaler 17
 *     (values 0-16) and the Vehicle Density row's slider display, and scaler table entry 17 is set. The table and
 *     the screens are found through the operands of the instructions at 8b8124 and 8bb635, so when FusionFix moved
 *     them, its copies are the ones changed.
 *   - settings load and save clamp the value to 0-16 instead of 0-3 (8b97f3, 8be976: cmp eax,3 -> cmp eax,16; with a
 *     FusionFix build after 5.1.2, which made that limit 4, the value goes around FusionFix's limit instead)
 *   - the old step (Off/Medium/High/Very High, and FusionFix's Ultra -> 0/8/12/16/16) is converted once, after the
 *     first settings load with the mod (8b97ff); GTAIV.GraphicsRestore.ini [Internal] remembers that it was done
 *   - the number beside the slider shows the value 0-16
 *   - the 5 callers of the night shadow resolution query 925e70 get the resolution of the 4-step level they expect
 * FusionFix's own menu rows, preferences and XML files are not touched, and neither are its hooks (on 5be150,
 * 925e70 and the menu functions). FusionFix builds after 5.1.2 make Night Shadows 5 steps (0-4, "Ultra") and set the
 * row back to 5 steps each time a screen is filled; the mod sets it again inside the game's fill (8b5e61), after
 * FusionFix's edit.
 */
#include "shadows_internal.h"

/* the game's menu screens (73 of them): 0x18 bytes each, +0x10 their rows, +0x14 the number of rows */
#define MENU_SCREENS        73
#define SCREEN_SIZE         0x18
#define SCREEN_ROWS         0x10
#define SCREEN_ROW_COUNT    0x14
/* a menu row: 22 bytes, +1 its label (up to 16 characters), +0x12 its preference (short), +0x14 its scaler,
   +0x15 how its slider is shown */
#define ROW_SIZE            22
#define ROW_LABEL           1
#define ROW_PREF            0x12
#define ROW_SCALER          0x14
#define ROW_SLIDER_DISPLAY  0x15
#define SCALER_0_TO_16      17                         /* 1.0.4.0's Shadow Density scaler */

#define CE_PREFS            0x1160c48                  /* i32 preference values, by preference id */
#define CE_CURRENT_SCREEN   0x1160c40

u8 g_density_slider;                                   /* installed: the preference holds 0-16 */
static u32 g_density_converted;
static u32 g_density_rows_fixed;                       /* screens changed so far */

static int row_label_is(const u8 *row, const char *label) {
    const char *l = (const char *)row + ROW_LABEL;
    for (int i = 0; i < 16; i++) {
        if (l[i] != label[i]) return 0;
        if (!label[i]) return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- the menu row */

/* On every screen that has both rows: Shadow Density becomes a 0-16 slider shown like Vehicle Density's, and moves
   to just below Vehicle Density. */
static void fix_density_rows(void) {
    u8 *screen0_rows;                                  /* address of the rows field of screen 0 */
    i32 *scalers;
    memcpy(&screen0_rows, (u8 *)CE(0x8bb635) + 3, 4); /* mov esi, [8*eax + screens.rows] */
    memcpy(&scalers, (u8 *)CE(0x8b8124) + 3, 4);      /* mov ecx, [4*eax + scalers] */
    u8 *screens = screen0_rows - SCREEN_ROWS;
    for (u32 sc = 0; sc < MENU_SCREENS; sc++) {
        u8 *screen = screens + sc * SCREEN_SIZE;
        u8 *rows = *(u8 **)(screen + SCREEN_ROWS);
        u32 n = *(u16 *)(screen + SCREEN_ROW_COUNT);
        if (!rows || n < 2 || n > 64) continue;
        i32 density = -1, cars = -1;                   /* row numbers of MO_SHADOWDEN and MO_CARS */
        for (u32 r = 0; r < n; r++) {
            u8 *row = rows + r * ROW_SIZE;
            if (row_label_is(row, "MO_SHADOWDEN")) density = (i32)r;
            else if (row_label_is(row, "MO_CARS")) cars = (i32)r;
        }
        if (density < 0 || cars < 0) continue;
        u8 moved[ROW_SIZE];
        memcpy(moved, rows + density * ROW_SIZE, ROW_SIZE);
        short pref;
        memcpy(&pref, moved + ROW_PREF, 2);
        moved[ROW_SCALER] = SCALER_0_TO_16;
        moved[ROW_SLIDER_DISPLAY] = rows[cars * ROW_SIZE + ROW_SLIDER_DISPLAY];
        if (pref >= 0 && pref < 4096) scalers[pref] = SCALER_0_TO_16;
        if (density < cars) {                          /* above Vehicle Density: the rows in between move up */
            memmove(rows + density * ROW_SIZE, rows + (density + 1) * ROW_SIZE, (u32)(cars - density) * ROW_SIZE);
            memcpy(rows + cars * ROW_SIZE, moved, ROW_SIZE);
        } else if (density > cars + 1) {               /* further below: the rows in between move down */
            memmove(rows + (cars + 2) * ROW_SIZE, rows + (cars + 1) * ROW_SIZE, (u32)(density - cars - 1) * ROW_SIZE);
            memcpy(rows + (cars + 1) * ROW_SIZE, moved, ROW_SIZE);
        } else {                                       /* already just below */
            memcpy(rows + density * ROW_SIZE, moved, ROW_SIZE);
        }
        g_density_rows_fixed++;
    }
}

/* 1.2.0.59 prints the number beside a slider only for three hard-coded rows (8bdbff..8bdc7b: MO_VIEWDIST,
   MO_DETAIL, MO_CARS print their preference value + 1); any other slider row printed preference 0 + 1.
   At 8bdc74 ("mov eax, [4*edi + prefs]; inc eax") the number now comes from here: Shadow Density prints its value
   0-16, every other row exactly what the game printed. */
__attribute__((used)) u32 slider_number(u32 id, u32 row_offset) {
    i32 *prefs = (i32 *)CE(CE_PREFS);
    u8 *screen0_rows;
    memcpy(&screen0_rows, (u8 *)CE(0x8bb635) + 3, 4);
    u32 sc = *(u32 *)CE(CE_CURRENT_SCREEN);
    if (sc < MENU_SCREENS) {
        u8 *rows = *(u8 **)(screen0_rows + sc * SCREEN_SIZE);
        if (rows && row_label_is(rows + row_offset, "MO_SHADOWDEN")) {
            short pref;
            memcpy(&pref, rows + row_offset + ROW_PREF, 2);
            if (pref >= 0) return (u32)prefs[pref];
        }
    }
    return (u32)(prefs[id] + 1);
}

/* called at 8bdc74 in place of the 8 bytes there: edi = preference id, ebx = offset of the row; result in eax */
__attribute__((naked, used)) static void slider_number_thunk(void) {
    __asm__ volatile("pushl %ecx\n\t"
                     "pushl %edx\n\t"
                     "pushl %ebx\n\t"
                     "pushl %edi\n\t"
                     "calll _slider_number\n\t"
                     "addl $8, %esp\n\t"
                     "popl %edx\n\t"
                     "popl %ecx\n\t"
                     "retl");
}

/* FusionFix builds after 5.1.2 edit the rows again each time a screen is filled (its FillMenu, a hook on 8b5e30, sets
   the Night Shadows row back to 5 steps before the game's fill runs). The game's fill allocates first (8b5e61, call
   401210), before it reads the rows: the rows are set again there, after FusionFix's edit. */
__attribute__((used)) void *fill_alloc(u32 size) {
    void *p = ((void *(*)(u32))CE(0x401210))(size);
    fix_density_rows();
    return p;
}

/* called at 5be1be in place of the call to 5be250, the end of the frontend menu file load */
static void after_menu_load(void) {
    ((void (*)(void))CE(0x5be250))();
    u32 before = g_density_rows_fixed;
    fix_density_rows();
    log_text("menu file read: Shadow Density slider set on ");
    log_dec(g_density_rows_fixed - before);
    log_text(" screen(s)\r\n");
    log_flush();
}

/* ---------------------------------------------------------------- the saved value */

/* once, right after the settings file is read (8b97ec..8b97fa): the old step becomes 0/8/12/16 (Ultra 16) */
static void convert_density_once(void) {
    if (g_density_converted) return;
    g_density_converted = 1;
    if (GetPrivateProfileIntA("Internal", "ShadowDensityConverted", 0, g_ini_path)) return;
    {   /* converted already under the mod's former name: carry the mark over, do not convert again */
        char old_ini[340] = {0};
        str_append(old_ini, sizeof old_ini, g_plugin_dir);
        str_append(old_ini, sizeof old_ini, "GTAIV.ShadowRestore.ini");
        if (GetPrivateProfileIntA("Internal", "ShadowDensityConverted", 0, old_ini)) {
            WritePrivateProfileStringA("Internal", "ShadowDensityConverted", "1", g_ini_path);
            log_text("Shadow Density: already converted under GTAIV.ShadowRestore - mark copied to " GR_NAME
                     ".ini\r\n");
            log_flush();
            return;
        }
    }
    i32 *value = (i32 *)CE(CE_PREF_SHADOW_DENSITY), old_step = *value;   /* 4: FusionFix's Ultra */
    if (old_step >= 0 && old_step <= 4) *value = old_step == 0 ? 0 : old_step == 1 ? 8 : old_step == 2 ? 12 : 16;
    WritePrivateProfileStringA("Internal", "ShadowDensityConverted", "1", g_ini_path);
    log_text("Shadow Density: converted the old Night Shadows step ");
    log_dec((u32)old_step);
    log_text(" to Shadow Density ");
    log_dec((u32)*value);
    log_text(" (once)\r\n");
    log_flush();
}

/* Enabled = 0 (shadows.c): the game's Night Shadows option is FusionFix's again. The mark of the conversion above is
   removed (also one carried over from the mod's former name), so that turning the shadows on again converts the
   step saved by then once more. Only the mod's own ini files are written. */
void forget_density_conversion(void) {
    char old_ini[340] = {0};
    str_append(old_ini, sizeof old_ini, g_plugin_dir);
    str_append(old_ini, sizeof old_ini, "GTAIV.ShadowRestore.ini");
    const char *inis[2] = {g_ini_path, old_ini};
    for (u32 i = 0; i < 2; i++) {
        if (!GetPrivateProfileIntA("Internal", "ShadowDensityConverted", 0, inis[i])) continue;
        WritePrivateProfileStringA("Internal", "ShadowDensityConverted", 0, inis[i]);   /* 0: the key is removed */
        log_text("Shadow Density: the conversion mark is removed from ");
        log_text(inis[i] + file_name_start(inis[i]));
        log_text(" - the game reads a saved Shadow Density above Night Shadows' last step as Off: set Night Shadows "
                 "again in the Graphics menu\r\n");
    }
}

/* FusionFix with 5 Night Shadows steps (builds after 5.1.2) has changed the load's limit 3 to 4 (8b97f5); the mod
   leaves that byte as it is and reads the value through here instead (in place of mov eax, [density] at 8b97ec),
   with the cmovg after the compare made a nop: 0-16 stays, above 16 becomes 0 - as the 5.1.2 path's cmp eax, 16. */
__attribute__((used)) i32 density_load_value(void) {
    i32 v = *(i32 *)CE(CE_PREF_SHADOW_DENSITY);
    return v > 16 ? 0 : v;
}
__attribute__((naked, used)) static void density_load_thunk(void) {
    __asm__ volatile("pushl %ecx\n\t"
                     "pushl %edx\n\t"
                     "calll _density_load_value\n\t"
                     "popl %edx\n\t"
                     "popl %ecx\n\t"
                     "ret");
}

/* called at 8b97ff in place of the call to 8c4650, which follows the settings load */
u32 g_ce_after_settings_load;                          /* 8c4650 */
__attribute__((used)) void convert_density_once_c(void) { convert_density_once(); }
__attribute__((naked, used)) static void density_thunk(void) {
    __asm__ volatile("pushal\n\t"
                     "calll _convert_density_once_c\n\t"
                     "popal\n\t"
                     "jmp *_g_ce_after_settings_load");
}

/* ---------------------------------------------------------------- night shadow resolution */

/* 925e70 for its 1.2.0.59 callers: the night shadow resolution of the 4-step level. With FusionFix, 925e70 is
   FusionFix's replacement (nightshadows.ixx GetNightShadowQuality: 0/256/512/1024, x2 with
   HighResolutionNightShadows, read at start-up: fusionfix.c); it is worked out here from the level, because
   FusionFix's function would take the 0-16 value as out of range. */
static u32 night_shadow_resolution(void) {
    const u8 *f = (const u8 *)CE(0x925e70);
    if (f[0] == 0x8B && f[1] == 0x0D) return ((u32 (*)(void))CE(0x925e70))();   /* the game's own: it only tests > 0 */
    i32 density = *(i32 *)CE(CE_PREF_SHADOW_DENSITY);
    u32 level = density <= 0 ? 0 : density <= 8 ? 1 : density <= 12 ? 2 : 3;
    u32 resolution = level == 0 ? 0 : level == 1 ? 256 : level == 2 ? 512 : 1024;
    return resolution * (g_ff_high_res ? 2 : 1);
}

/* ---------------------------------------------------------------- start-up (shadows.c) */
/* Checks every place of the game's code above; changes them only if all are as expected. */
void install_shadow_density_option(void) {
    static const u32 resolution_calls[5] = {0x59f044, 0x8b5b59, 0x924e1f, 0x925700, 0x926542};
    /* the addresses of the preferences inside these instructions move with the exe (it can load at another base) */
    /* load: mov eax, [density]; xor ecx, ecx; cmp eax, 3; cmovg eax, ecx; push ebx; mov [density], eax; call
       save: mov eax, [density]; xor ecx, ecx; push 0x134; cmp eax, 3; cmovg eax, ecx */
    u8 settings_load[] = {0xA1, 0, 0, 0, 0, 0x33, 0xC9, 0x83, 0xF8, 0x03, 0x0F, 0x4F, 0xC1, 0x53, 0xA3, 0, 0, 0, 0,
                          0xE8};
    u8 settings_save[] = {0xA1, 0, 0, 0, 0, 0x33, 0xC9, 0x68, 0x34, 0x01, 0x00, 0x00, 0x83, 0xF8, 0x03, 0x0F, 0x4F,
                          0xC1};
    u8 slider_code[] = {0x8B, 0x04, 0xBD, 0, 0, 0, 0, 0x40};   /* mov eax, [4*edi + prefs]; inc eax */
    u32 density = CE(CE_PREF_SHADOW_DENSITY), prefs = CE(CE_PREFS);
    memcpy(settings_load + 1, &density, 4);
    memcpy(settings_load + 15, &density, 4);
    memcpy(settings_save + 1, &density, 4);
    memcpy(slider_code + 3, &prefs, 4);
    /* FusionFix builds after 5.1.2 change the limit 3 to 4 (Night Shadows "Ultra"), before the mod starts */
    u8 limit = *(const u8 *)CE(0x8b97f5);
    if (limit == 4 && *(const u8 *)CE(0x8be978) == 4) settings_load[9] = settings_save[14] = 4;
    int ok = expect_code(0x8b97ec, settings_load, sizeof settings_load, "settings load") &&
             expect_code(0x8be96a, settings_save, sizeof settings_save, "settings save") &&
             expect_code(0x8bdc74, slider_code, sizeof slider_code, "slider number");
    for (u32 i = 0; ok && i < 5; i++)
        if (!calls_to(resolution_calls[i], 0x925e70)) {
            log_text("night shadow resolution call not found - Shadow Density option not installed\r\n");
            ok = 0;
        }
    if (ok && !calls_to(0x5be1be, 0x5be250)) {
        log_text("menu loader call not found - Shadow Density option not installed\r\n");
        ok = 0;
    }
    if (ok && !calls_to(0x8b97ff, 0x8c4650)) {
        log_text("settings load call not found - Shadow Density option not installed\r\n");
        ok = 0;
    }
    if (ok && settings_load[9] == 4 && !calls_to(0x8b5e61, 0x401210)) {
        log_text("menu fill not as expected - Shadow Density option not installed\r\n");
        ok = 0;
    }
    if (!ok) {
        log_text("Shadow Density menu option NOT installed (see the line above): the number of lamp and headlight "
                 "shadows follows the Night Shadows steps (Off 0, Medium 8, High 12, higher 16)\r\n");
        return;
    }
    if (settings_load[9] == 4) {                      /* FusionFix's limit 4 stays; the value goes around it */
        static const u8 nop3[3] = {0x0F, 0x1F, 0x00};
        patch_call(0x8b97ec, (void *)density_load_thunk);   /* settings load: mov eax, [density] -> call */
        write_code(0x8b97f6, nop3, 3);                /* cmovg eax, ecx */
        write_code(0x8be979, nop3, 3);                /* settings save: cmovg eax, ecx */
        patch_call(0x8b5e61, (void *)fill_alloc);
    } else {
        u8 sixteen = 16;
        write_code(0x8b97f5, &sixteen, 1);            /* settings load: cmp eax, 3 -> cmp eax, 16 */
        write_code(0x8be978, &sixteen, 1);            /* settings save */
    }
    g_ce_after_settings_load = CE(0x8c4650);
    patch_call(0x8b97ff, (void *)density_thunk);
    for (u32 i = 0; i < 5; i++) patch_call(resolution_calls[i], (void *)night_shadow_resolution);
    patch_call(0x5be1be, (void *)after_menu_load);
    u8 call_slider[8] = {0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90};   /* call slider_number_thunk; 3 nops */
    u32 slider_rel = (u32)slider_number_thunk - (CE(0x8bdc74) + 5);
    memcpy(call_slider + 1, &slider_rel, 4);
    write_code(0x8bdc74, call_slider, 8);
    fix_density_rows();                               /* in case the frontend menu file was read already */
    g_density_slider = 1;
    log_text("Shadow Density menu option installed (0-16, under Vehicle Density)\r\n");
}
