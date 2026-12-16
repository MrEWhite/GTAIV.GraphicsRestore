/*
 * GTAIV.GraphicsRestore - core: FusionFix.
 *
 * The mod only starts when FusionFix is loaded (core.c). What every feature may need of it: where it is, which kind
 * of build it is, and its options. Its options come in two forms:
 *   FusionFix 5.x      its .ini (<FusionFix folder>\<FusionFix name>.ini) and its settings file (.cfg, shadows)
 *   newer FusionFix    ASI Settings: asked from FusionFix itself (ff_setting below)
 * The newer form is the one of FusionFix builds that export AsiSettings_GetApi (5.1.2 does not).
 */
#include "core.h"

HANDLE g_ff_module;
u32 g_ff_start, g_ff_end;
u8 g_ff_newer;
char g_ff_name[64];                                   /* file name without extension, e.g. "GTAIV.EFLC.FusionFix" */

/* ---------------------------------------------------------------- finding it */
void find_fusionfix(void) {
    g_ff_module = GetModuleHandleA(FUSIONFIX_ASI);
    g_ff_start = (u32)g_ff_module;
    g_ff_end = g_ff_start + module_size((const u8 *)g_ff_module);
    g_ff_newer = GetProcAddress(g_ff_module, "AsiSettings_GetApi") != 0;
    char path[400];
    path[GetModuleFileNameA(g_ff_module, path, sizeof path - 1)] = 0;
    u32 start = file_name_start(path), end = start;
    while (path[end]) end++;
    for (u32 i = start; path[i]; i++)
        if (path[i] == '.') end = i;                  /* the last dot of the file name: its extension */
    u32 k = 0;
    for (u32 i = start; i < end && k + 1 < sizeof g_ff_name; i++) g_ff_name[k++] = path[i];
    g_ff_name[k] = 0;
    log_text("FusionFix: ");
    log_text(path);
    log_text(g_ff_newer ? " (with ASI Settings: newer than 5.1.2)\r\n" : " (5.x)\r\n");
}

/* the folder of a module (0: the exe), with its trailing backslash */
void module_folder(HANDLE module, char *folder, u32 capacity) {
    folder[GetModuleFileNameA(module, folder, capacity - 1)] = 0;
    folder[file_name_start(folder)] = 0;
}

/* ---------------------------------------------------------------- newer versions: ASI Settings
   The table AsiSettings_GetApi returns (ASI Settings 1.x, FusionFixUtils asi_settings.h; cdecl functions, UTF-8
   strings): Get(id, buffer, size) writes a setting's value in effect as text, as its settings file has it, and
   returns the text's length (negative: an error). That is the value FusionFix itself uses, wherever its settings
   file is kept. The interface may not be used from DllMain: it is first asked once the game runs. */
typedef struct {
    u32 size;                                         /* of the table, as FusionFix was built */
    u32 version;                                      /* major * 1000 + minor; below 1000: drafts laid out as 1.0 */
    const char *plugin_id;
    i32 (*get)(const char *id, char *value, u32 value_size);
    i32 (*set)(const char *id, const char *value);
} asi_settings_api;

static const asi_settings_api *ff_settings(void) {
    static const asi_settings_api *api;
    static u8 failure_logged;
    if (api) return api;
    const asi_settings_api *(*get_api)(u32 host_version) =
        (const asi_settings_api *(*)(u32))GetProcAddress(g_ff_module, "AsiSettings_GetApi");
    const asi_settings_api *a = get_api ? get_api(1000) : 0;   /* 1000: ASI Settings 1.0 */
    u32 major = a ? (a->version < 1000 ? 1 : a->version / 1000) : 0;
    if (a && major == 1 && a->size >= sizeof(asi_settings_api) && a->get) {   /* 1.x, with Get and Set */
        api = a;
        log_text("FusionFix: its options are read through ASI Settings\r\n");
    } else if (!failure_logged) {
        failure_logged = 1;
        log_text("FusionFix: ASI Settings did not answer - its defaults are taken for its options until it does\r\n");
    }
    return api;
}

/* One of its settings as a whole number (a bool as 0 or 1), or 'fallback' (its default) when it can't be asked */
i32 ff_setting(const char *id, i32 fallback) {
    const asi_settings_api *api = ff_settings();
    char v[32];
    if (!api) return fallback;
    i32 n = api->get(id, v, sizeof v);
    if (n <= 0 || n >= (i32)sizeof v) return fallback;
    static const struct {
        const char *word;
        i32 value;
    } words[] = {{"true", 1}, {"false", 0}, {"on", 1}, {"off", 0}, {"yes", 1}, {"no", 0}};
    for (u32 w = 0; w < sizeof words / sizeof *words; w++) {
        const char *a = v, *b = words[w].word;
        while (*a && (*a | 0x20) == *b) {             /* | 0x20: a letter in lower case */
            a++;
            b++;
        }
        if (!*a && !*b) return words[w].value;
    }
    const char *p = v;                                /* not a word: a whole number, with or without a sign */
    int negative = *p == '-';
    if (*p == '-' || *p == '+') p++;
    if (*p < '0' || *p > '9') return fallback;
    i32 value = 0;
    while (*p >= '0' && *p <= '9') value = value * 10 + (*p++ - '0');
    return *p ? fallback : negative ? -value : value;
}

/* ---------------------------------------------------------------- 5.x: its settings file
   <FusionFix name>.cfg: where FusionFix 5.x keeps its menu's options (CSettings: [MAIN] Definition, [MISC]
   DepthOfField, [SHADOWS] ExtraNightShadows, ...), written on every change. Its .ini only holds the options that are
   not in the menu. Searched where FusionFix's CSettings searches, in its order: <FusionFix folder>, <exe folder>,
   %LOCALAPPDATA%\Rockstar Games\GTA IV\, %LOCALAPPDATA%\<FusionFix name>\, Documents\<FusionFix name>\. FusionFix
   takes the first one it can write to (and has made it by now), so a read-only file is passed over. */
char g_ff_cfg_path[400];

/* <dir><sub><FusionFix name>.cfg: 1, and g_ff_cfg_path set, if it is there and can be written to */
static int try_ff_cfg(const char *dir, const char *sub) {
    char p[400];
    p[0] = 0;
    str_append(p, sizeof p, dir);
    str_append(p, sizeof p, sub);
    str_append(p, sizeof p, g_ff_name);
    str_append(p, sizeof p, ".cfg");
    u32 attributes = GetFileAttributesA(p);
    if (attributes == 0xffffffffu || (attributes & 0x11)) return 0;   /* missing, read-only or a folder */
    g_ff_cfg_path[0] = 0;
    str_append(g_ff_cfg_path, sizeof g_ff_cfg_path, p);
    return 1;
}

void ff_find_cfg(void) {
    char dir[400], env[300];
    module_folder(g_ff_module, dir, sizeof dir);
    if (try_ff_cfg(dir, "")) return;
    module_folder(0, dir, sizeof dir);
    if (try_ff_cfg(dir, "")) return;
    if (GetEnvironmentVariableA("LOCALAPPDATA", env, sizeof env - 40)) {
        if (try_ff_cfg(env, "\\Rockstar Games\\GTA IV\\")) return;
        char sub[100] = "\\";
        str_append(sub, sizeof sub, g_ff_name);
        str_append(sub, sizeof sub, "\\");
        if (try_ff_cfg(env, sub)) return;
    }
    if (GetEnvironmentVariableA("USERPROFILE", env, sizeof env - 40)) {
        char sub[120] = "\\Documents\\";
        str_append(sub, sizeof sub, g_ff_name);
        str_append(sub, sizeof sub, "\\");
        if (try_ff_cfg(env, sub)) return;
    }
}

/* ---------------------------------------------------------------- its .ini (5.x) */
/* <FusionFix folder>\<FusionFix name>.ini */
void ff_ini_path(char *p, u32 capacity) {
    module_folder(g_ff_module, p, capacity);
    str_append(p, capacity, g_ff_name);
    str_append(p, capacity, ".ini");
}
