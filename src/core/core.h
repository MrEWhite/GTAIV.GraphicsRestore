/*
 * GTAIV.GraphicsRestore - core
 *
 * What every part of the mod shares: basic types, the Windows functions it uses, the log file, the settings file,
 * the check of the mod's files in the game folder, game addresses and the helpers that check and patch the game's
 * code. Every feature folder (shadows/, definition/, stipple/, msaa/, grass/) includes this; Direct3D 9 is in
 * d3d9.h.
 *
 * Game addresses
 *   The mod is written for the GTA IV 1.2.0.59 Steam exe, also called CE ("Complete Edition") in this source.
 *   Every address in the source is the address in that exe when it is loaded at its preferred base 0x400000,
 *   which is how disassemblers show it. Windows may load the exe elsewhere, so code reaches an address through
 *   CE(address), which adds the distance the exe was moved. Addresses of 1.0.4.0 (the version whose graphics are
 *   restored) appear in comments as "1.0.4.0 xxxxxx" and are never used directly.
 */
#ifndef GR_CORE_H
#define GR_CORE_H

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef int i32;
typedef short i16;
typedef void *HANDLE;
typedef int BOOL;

#define GR_NAME    "GTAIV.GraphicsRestore"
#define GR_VERSION "0.3.0"
#define FUSIONFIX_ASI "GTAIV.EFLC.FusionFix.asi"    /* the mod only starts when FusionFix is loaded */

/* ---------------------------------------------------------------- Windows (kernel32) */
__declspec(dllimport) HANDLE __stdcall GetModuleHandleA(const char *);
__declspec(dllimport) u32 __stdcall GetPrivateProfileIntA(const char *, const char *, i32, const char *);
__declspec(dllimport) BOOL __stdcall WritePrivateProfileStringA(const char *, const char *, const char *,
                                                                const char *);
__declspec(dllimport) u32 __stdcall GetFileAttributesA(const char *);
__declspec(dllimport) BOOL __stdcall GetFileAttributesExA(const char *, u32, void *);
__declspec(dllimport) u32 __stdcall GetEnvironmentVariableA(const char *, char *, u32);
__declspec(dllimport) u32 __stdcall GetModuleFileNameA(HANDLE, char *, u32);
__declspec(dllimport) BOOL __stdcall GetModuleHandleExA(u32, const void *, HANDLE *);
__declspec(dllimport) void *__stdcall GetProcAddress(HANDLE, const char *);
__declspec(dllimport) BOOL __stdcall VirtualProtect(void *, u32, u32, u32 *);
__declspec(dllimport) void *__stdcall VirtualAlloc(void *, u32, u32, u32);
__declspec(dllimport) HANDLE __stdcall CreateFileA(const char *, u32, u32, void *, u32, u32, HANDLE);
__declspec(dllimport) BOOL __stdcall WriteFile(HANDLE, const void *, u32, u32 *, void *);
__declspec(dllimport) BOOL __stdcall ReadFile(HANDLE, void *, u32, u32 *, void *);
__declspec(dllimport) BOOL __stdcall CloseHandle(HANDLE);
__declspec(dllimport) BOOL __stdcall DisableThreadLibraryCalls(HANDLE);
__declspec(dllimport) BOOL __stdcall FlushInstructionCache(HANDLE, const void *, u32);
__declspec(dllimport) HANDLE __stdcall GetCurrentProcess(void);
__declspec(dllimport) u32 __stdcall GetCurrentThreadId(void);
__declspec(dllimport) void __stdcall ExitProcess(u32);
__declspec(dllimport) void *__stdcall AddVectoredExceptionHandler(u32, long (__stdcall *)(void *));
__declspec(dllimport) HANDLE __stdcall CreateThread(void *, u32, u32 (__stdcall *)(void *), void *, u32, u32 *);
__declspec(dllimport) void __stdcall Sleep(u32);
__declspec(dllimport) u32 __stdcall GetTickCount(void);

/* VirtualAlloc / VirtualProtect values */
#define MEM_COMMIT_RESERVE      0x3000
#define PAGE_READWRITE          0x04
#define PAGE_EXECUTE_READWRITE  0x40

/* ---------------------------------------------------------------- C library (the plugin uses no C runtime) */
void *memcpy(void *dest, const void *src, unsigned n);
void *memset(void *dest, int value, unsigned n);
void *memmove(void *dest, const void *src, unsigned n);
int memcmp(const void *a, const void *b, unsigned n);

/* ---------------------------------------------------------------- log: GTAIV.GraphicsRestore.log, by the plugin */
/* The text is kept in memory (any thread may add to it) and the whole file is rewritten by log_flush(). While the
   game runs, the background thread does the writing, so no game thread ever waits for the disk; before it runs,
   and for a crash (log_flush_now), the file is written at once. */
extern char g_plugin_dir[300];                       /* folder of the plugin, with a trailing backslash */
void log_text(const char *text);
void log_hex(u32 value);                             /* 0x0000abcd */
void log_dec(u32 value);
void log_flush(void);
void log_flush_now(void);                            /* crash and fatal-error paths only: writes before returning */
/* The steps of the mod that are logged the first time they run: one bit each ("steps reached" in the crash log). */
enum {
    STEP_SUN_PHASE_UPDATE = 1,                        /* the sun phase's virtual functions 3, 4, 7 and 8 */
    STEP_SUN_PHASE_SETUP = 2,
    STEP_SUN_PHASE_SLOT7 = 4,
    STEP_SUN_PHASE_RENDER = 8,
    STEP_SUN_LIGHTING = 16,
    STEP_SUN_CULL = 32,
    STEP_SUN_INIT = 64,
    STEP_PER_FRAME = 128,
    STEP_LAMP_CULL = 256,
    STEP_LAMP_MODEL_PATCH = 512,
    STEP_LAMP_MODEL_DRAW = 1024,
    STEP_VEHICLE_LIGHT = 2048,
};
extern volatile u32 g_first_calls;                    /* the steps reached so far */
void log_first_call_now(u32 bit, const char *what);
/* Logs "first call: <what>" the first time it is called with this step's bit. Cheap enough for code that runs for
   every object: only a bit test once the step has been logged. */
static inline void log_first_call(u32 bit, const char *what) {
    if (!(g_first_calls & bit)) log_first_call_now(bit, what);
}

/* ---------------------------------------------------------------- the background thread
   A thread of the mod's own for everything that touches files while the game runs: it writes the log and, about 4
   times a second, runs each feature's background function (shadows_background, definition_background,
   stipple_background). Started by the first feature that needs it once the game runs (background_start, any
   thread, once); game threads never wait for it. */
void background_start(void);

/* ---------------------------------------------------------------- files */
extern char g_ini_path[340];                          /* GTAIV.GraphicsRestore.ini, set before any feature starts */
void str_append(char *dest, u32 capacity, const char *text);   /* appends, never past capacity - 1 */
u32 file_name_start(const char *path);                /* index of the file name: just past the last \ or / */
/* A file's last write time and size, to notice when it was changed. */
typedef struct {
    u32 written_lo, written_hi, size_lo, size_hi;
    u8 known;
} file_stamp;
/* 1 the first time, and then whenever the file was written to, created or deleted since the last call */
int file_changed(const char *path, file_stamp *stamp);

/* ---------------------------------------------------------------- the mod's files in the game's update folder
   The shaders and texts a feature needs are files the game loads itself: the user copies them from the feature's
   folder of the download into the game's update folder, and the feature checks at start-up that they are there as
   shipped. Each feature has the list of its files (<feature>_files.h, made by tools/gen_files_list*.py). */
typedef struct {
    const char *path;                                 /* from the update folder, e.g. common\shaders\win32_30\x.fxc */
    u32 size, hash;                                   /* FNV-1a of the whole file */
} mod_file;
/* The file update\<path> of the game folder as it is now: 1 with its size and hash, 0 if it cannot be read.
   Start-up only (it reads the whole file); a file is read once, however many features ask about it. */
int update_file(const char *path, u32 *size, u32 *hash);
static inline int mod_file_is(const mod_file *f, u32 size, u32 hash) {
    return f->size == size && f->hash == hash;
}
/* 1 if 'path' is in a feature's list (its n files, in the versions for FusionFix 5.1.2 and for its dev builds) and
   (size, hash) is either version of it */
int mod_file_listed(const mod_file *release, const mod_file *dev, u32 n, const char *path, u32 size, u32 hash);

/* ---------------------------------------------------------------- the 720p scale
   For the options that draw a pattern as large as it is on a 720p screen ([Stipple] Scale, [Msaa]
   AlphaToMaskScale). */
/* how many screen pixels a pixel of a 720p screen is, for a screen this high (1 to 7) */
static inline float pixels_per_720p(u32 height) {
    float scale = (float)height / 720.0f;
    return scale < 1.0f ? 1.0f : scale > 7.0f ? 7.0f : scale;
}
/* the factor a scaled pixel position is nudged up by, so that a whole pixel never lands on the edge of two cells
   by rounding */
#define CELL_NUDGE 1.00006103515625f                  /* 1 + 2^-14 */

/* ---------------------------------------------------------------- game addresses */
extern u32 g_ce_delta;                                /* where the exe was loaded - 0x400000 */
#define CE(address) ((u32)(address) + g_ce_delta)     /* 1.2.0.59 address -> address in this process */
#define VT(object, slot) ((*(void ***)(object))[slot]) /* entry 'slot' of the object's virtual function table */
u32 module_size(const u8 *module);                    /* SizeOfImage of a loaded module */

/* ---------------------------------------------------------------- checking and patching the game's code */
/* expect_code: 1 if the bytes at 'at' are 'bytes'; otherwise logs where they differ and returns 0. */
int expect_code(u32 at, const u8 *bytes, u32 n, const char *what);
/* where the 5-byte call (E8 rel32) at 'at' goes, as an address in this process; 0 if there is no such call */
u32 call_destination(u32 at);
/* 1 if there is a call at 'at' to the game address 'to' (both as a disassembler shows them) */
int calls_to(u32 at, u32 to);
/* These write over the game's code (addresses as above). */
void write_code(u32 at, const void *bytes, u32 n);
void patch_jmp(u32 at, void *dest);                   /* 5-byte jmp dest */
void patch_jmp_over(u32 at, u32 n, void *dest);       /* jmp dest and nops over n bytes (whole instructions, 5 to 16) */
void patch_call(u32 at, void *dest);                  /* 5-byte call dest */
/* A copy of the n bytes at 'at' (at most 11: whole instructions that run the same anywhere), then a jump to what
   comes after them - of a function's first bytes: the function as it was. 0: no memory. Start-up only. */
u8 *function_head_copy(u32 at, u32 n);

/* ---------------------------------------------------------------- the game's original stipple texture
   all_stips (all_stips.c); render thread only */
void *all_stips_texture(void *real_device);           /* made the first time (0: could not be made) */

/* ---------------------------------------------------------------- FusionFix (fusionfix.c) */
extern HANDLE g_ff_module;                            /* FusionFix (always loaded when the mod runs) */
extern u32 g_ff_start, g_ff_end;                      /* its code range */
extern u8 g_ff_newer;                                 /* a FusionFix build after 5.1.2 (ASI Settings) */
extern char g_ff_name[64];                            /* its file name without extension */
void find_fusionfix(void);                            /* start-up, before any feature */
void module_folder(HANDLE module, char *folder, u32 capacity);   /* a module's folder (0: the exe), with its \ */
void ff_ini_path(char *path, u32 capacity);           /* 5.x: <FusionFix folder>\<FusionFix name>.ini */
/* 5.x: its settings file (<FusionFix name>.cfg, where its menu's options are kept): ff_find_cfg sets g_ff_cfg_path
   ("" while it is not found); it looks at files: background thread or start-up only */
extern char g_ff_cfg_path[400];
void ff_find_cfg(void);
/* newer versions: one of its options as a whole number (a bool as 0 or 1), or 'fallback' (its default) when it
   can't be asked. Not from DllMain; it may wait for FusionFix's settings lock: background thread only. */
i32 ff_setting(const char *id, i32 fallback);

#endif
