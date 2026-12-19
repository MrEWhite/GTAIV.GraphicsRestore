/*
 * GTAIV.GraphicsRestore.asi - the Xbox 360's 2x MSAA for GTA IV 1.2.0.59 (Steam) with FusionFix, and other
 * graphics features restored: 1.2.0.59's Definition Off blur, depth of field and stipple, 1.0.4.0's shadows.
 *
 * core.c: the plugin's entry point, the log, the background thread, the path of the settings file, the checks of
 * the mod's files in the game folder, the code-patching helpers and the crash log. The features live in their own
 * folders and are started at the bottom of this file (start), each only with its [Section] Enabled = 1:
 *   shadows/     1.0.4.0's shadow system: sun, lamps, headlights, vehicles, trees      (shadows/shadows.c)
 *   definition/  1.2.0.59's Definition Off blur and depth of field                     (definition/definition.c)
 *   stipple/     the game's original stipple                                           (stipple/stipple.c)
 *   msaa/        the Xbox 360's 2x MSAA G-buffer, edge blend and alpha-to-mask         (msaa/msaa.c)
 *   grass/       the grass at any View Distance and Detail Distance as at 25 and 31    (grass/grass.c)
 */
#include "core.h"
#include "../shadows/shadows.h"
#include "../definition/definition.h"
#include "../stipple/stipple.h"
#include "../msaa/msaa.h"
#include "../grass/grass.h"

int _fltused = 0;                                     /* tells the linker floating point is used (no C runtime) */

/* ---------------------------------------------------------------- C library */
void *memcpy(void *d, const void *s, unsigned n) {
    u8 *a = d;
    const u8 *b = s;
    while (n--) *a++ = *b++;
    return d;
}
void *memset(void *d, int c, unsigned n) {
    u8 *a = d;
    while (n--) *a++ = (u8)c;
    return d;
}
void *memmove(void *d, const void *s, unsigned n) {
    u8 *a = d;
    const u8 *b = s;
    if (a < b) {
        while (n--) *a++ = *b++;
    } else {
        a += n;
        b += n;
        while (n--) *--a = *--b;
    }
    return d;
}
int memcmp(const void *x, const void *y, unsigned n) {
    const u8 *a = x, *b = y;
    for (; n; n--, a++, b++)
        if (*a != *b) return *a - *b;
    return 0;
}

/* ---------------------------------------------------------------- spin locks
   For the log only, so they are almost never contended: the holder copies a line of text, or (the background
   thread) writes the file. max_ms 0: wait as long as it takes; otherwise give up after max_ms milliseconds and
   return 0 - the crash paths must not wait forever for a lock their own thread may be holding. */
static int lock_take(volatile long *lock, u32 max_ms) {
    u32 start = 0;
    for (u32 tries = 1; __atomic_exchange_n(lock, 1, __ATOMIC_ACQUIRE); tries++) {
        if (tries % 64) {                             /* 63 quick tries, then let other threads run */
            __asm__ volatile("pause");
            continue;
        }
        if (max_ms) {
            u32 now = GetTickCount();
            if (tries == 64) start = now;
            else if (now - start >= max_ms) return 0;
        }
        Sleep(tries < 64 * 64 ? 0 : 1);               /* let the holder run (1 ms naps once it takes long) */
    }
    return 1;
}
static void lock_give(volatile long *lock) {
    __atomic_store_n(lock, 0, __ATOMIC_RELEASE);
}

/* ---------------------------------------------------------------- log */
char g_plugin_dir[300];
static char g_log_path[340];
static char g_log_text[1 << 20];
static volatile u32 g_log_len;                        /* the text so far; what is in it never changes again */
static volatile long g_log_lock;                      /* adding text */
static volatile long g_file_lock;                     /* writing the file */
static volatile u8 g_log_dirty;                       /* the background thread has text to write */
static volatile u8 g_background_running;
static volatile u32 g_log_lock_ms;                    /* the crash log's limit on waiting for the lock (0: no limit) */

/* adds n characters; text that does not fit any more is dropped */
static void log_add(const char *s, u32 n) {
    int locked = lock_take(&g_log_lock, g_log_lock_ms);
    u32 len = g_log_len;
    if (n > sizeof g_log_text - 1 - len) n = sizeof g_log_text - 1 - len;
    memcpy(g_log_text + len, s, n);
    __atomic_store_n(&g_log_len, len + n, __ATOMIC_RELEASE);
    if (locked) lock_give(&g_log_lock);
}
void log_text(const char *s) {
    u32 n = 0;
    while (s[n]) n++;
    log_add(s, n);
}
void log_hex(u32 v) {
    char b[11] = "0x";
    for (int i = 0; i < 8; i++) b[2 + i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15];
    b[10] = 0;
    log_text(b);
}
void log_dec(u32 v) {
    char b[12];
    int n = 11;
    b[n] = 0;
    do {
        b[--n] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    log_text(b + n);
}

/* the whole text into the file; the background thread and the crash paths take turns */
static void log_write_file(u32 lock_ms) {
    int locked = lock_take(&g_file_lock, lock_ms);
    u32 n = __atomic_load_n(&g_log_len, __ATOMIC_ACQUIRE);
    HANDLE f = CreateFileA(g_log_path, 0x40000000 /* GENERIC_WRITE */, 1 /* FILE_SHARE_READ */, 0,
                           2 /* CREATE_ALWAYS */, 0x80 /* FILE_ATTRIBUTE_NORMAL */, 0);
    if (f != (HANDLE)(long)-1) {
        u32 w;
        WriteFile(f, g_log_text, n, &w, 0);
        CloseHandle(f);
    }
    if (locked) lock_give(&g_file_lock);
}
void log_flush(void) {
    if (g_background_running) g_log_dirty = 1;       /* written within a quarter of a second, off the game's threads */
    else log_write_file(0);                           /* start-up: nothing waits for it yet */
}
void log_flush_now(void) {
    log_write_file(2000);                             /* waits up to 2 s for a write of the background thread */
}

/* ---------------------------------------------------------------- the background thread */
static u32 __stdcall background_main(void *unused) {
    (void)unused;
    for (;;) {
        Sleep(250);
        shadows_background();
        definition_background();
        stipple_background();
        if (g_log_dirty) {
            g_log_dirty = 0;                          /* before the write: text added during it is written next time */
            log_write_file(0);
        }
    }
}
void background_start(void) {
    static volatile u8 started;                       /* features may ask from different game threads */
    if (__atomic_exchange_n(&started, 1, __ATOMIC_ACQ_REL)) return;
    HANDLE t = CreateThread(0, 0, background_main, 0, 0, 0);
    if (!t) {
        log_text("background thread could not be started - the log is written by the game's threads\r\n");
        return;
    }
    CloseHandle(t);
    g_background_running = 1;
}

/* ---------------------------------------------------------------- files */
char g_ini_path[340];

void str_append(char *d, u32 cap, const char *a) {
    u32 n = 0;
    while (d[n]) n++;
    while (*a && n + 1 < cap) d[n++] = *a++;
    d[n] = 0;
}
u32 file_name_start(const char *path) {
    u32 start = 0;
    for (u32 i = 0; path[i]; i++)
        if (path[i] == '\\' || path[i] == '/') start = i + 1;
    return start;
}

/* size and FNV-1a hash of a file; 0 if it cannot be read */
static int file_fnv1a(const char *path, u32 *size, u32 *hash) {
    HANDLE f = CreateFileA(path, 0x80000000 /* GENERIC_READ */, 1 /* FILE_SHARE_READ */, 0, 3 /* OPEN_EXISTING */,
                           0x80 /* FILE_ATTRIBUTE_NORMAL */, 0);
    if (f == (HANDLE)(long)-1) return 0;
    static u8 buffer[0x10000];
    u32 h = 2166136261u, n = 0, got = 0;              /* FNV-1a's start value */
    while (ReadFile(f, buffer, sizeof buffer, &got, 0) && got) {
        for (u32 i = 0; i < got; i++) h = (h ^ buffer[i]) * 16777619u;   /* and its prime */
        n += got;
    }
    CloseHandle(f);
    *size = n;
    *hash = h;
    return 1;
}

/* the game's update folder files, as read so far (the features' lists share most of their files) */
int update_file(const char *path, u32 *size, u32 *hash) {
    static struct {
        const char *path;
        u32 size, hash;
        u8 readable;
    } seen[256];
    static u32 n_seen;
    for (u32 i = 0; i < n_seen; i++) {
        const char *a = seen[i].path, *b = path;
        while (*a && *a == *b) a++, b++;
        if (*a || *b) continue;
        *size = seen[i].size;
        *hash = seen[i].hash;
        return seen[i].readable;
    }
    char full[400];
    full[GetModuleFileNameA(0, full, sizeof full - 1)] = 0;
    full[file_name_start(full)] = 0;                  /* the game folder */
    str_append(full, sizeof full, "update\\");
    str_append(full, sizeof full, path);
    *size = *hash = 0;
    int readable = file_fnv1a(full, size, hash);
    if (n_seen < sizeof seen / sizeof *seen) {
        seen[n_seen].path = path;                     /* the lists are constants: the pointer stays good */
        seen[n_seen].size = *size;
        seen[n_seen].hash = *hash;
        seen[n_seen].readable = (u8)readable;
        n_seen++;
    }
    return readable;
}

int mod_file_listed(const mod_file *release, const mod_file *dev, u32 n, const char *path, u32 size, u32 hash) {
    for (u32 i = 0; i < n; i++) {
        const char *a = release[i].path, *b = path;
        while (*a && *a == *b) a++, b++;
        if (!*a && !*b) return mod_file_is(&release[i], size, hash) || mod_file_is(&dev[i], size, hash);
    }
    return 0;
}

int file_changed(const char *path, file_stamp *s) {
    u32 data[9];                                      /* WIN32_FILE_ATTRIBUTE_DATA */
    u32 now[4] = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};   /* no such file */
    if (GetFileAttributesExA(path, 0 /* GetFileExInfoStandard */, data)) {
        now[0] = data[5];                             /* ftLastWriteTime */
        now[1] = data[6];
        now[2] = data[8];                             /* nFileSizeLow, nFileSizeHigh */
        now[3] = data[7];
    }
    if (s->known && s->written_lo == now[0] && s->written_hi == now[1] && s->size_lo == now[2] &&
        s->size_hi == now[3])
        return 0;
    s->written_lo = now[0];
    s->written_hi = now[1];
    s->size_lo = now[2];
    s->size_hi = now[3];
    s->known = 1;
    return 1;
}

/* ---------------------------------------------------------------- addresses */
u32 g_ce_delta;

u32 module_size(const u8 *m) {
    return *(const u32 *)(m + *(const u32 *)(m + 0x3c) + 0x50);   /* PE header -> SizeOfImage */
}

/* ---------------------------------------------------------------- checking and patching the game's code */
int expect_code(u32 at, const u8 *bytes, u32 n, const char *what) {
    const u8 *p = (const u8 *)CE(at);
    for (u32 i = 0; i < n; i++)
        if (p[i] != bytes[i]) {
            log_text("unexpected code at ");
            log_hex(at);
            log_text(" (");
            log_text(what);
            log_text(") - changed by another mod, or not the 1.2.0.59 Steam exe (found");
            for (u32 k = 0; k < n; k++) {
                log_text(" ");
                log_text((const char[3]){"0123456789abcdef"[p[k] >> 4], "0123456789abcdef"[p[k] & 15], 0});
            }
            log_text(")\r\n");
            return 0;
        }
    return 1;
}
u32 call_destination(u32 at) {
    const u8 *c = (const u8 *)CE(at);
    if (c[0] != 0xE8) return 0;
    i32 rel;
    memcpy(&rel, c + 1, 4);
    return CE(at) + 5 + (u32)rel;
}
int calls_to(u32 at, u32 to) {
    return call_destination(at) == CE(to);
}
void write_code(u32 at, const void *bytes, u32 n) {
    u32 old;
    void *p = (void *)CE(at);
    VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old);
    memcpy(p, bytes, n);
    VirtualProtect(p, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, n);
}
void patch_jmp(u32 at, void *dest) {
    u8 b[5] = {0xE9};
    u32 rel = (u32)dest - (CE(at) + 5);
    memcpy(b + 1, &rel, 4);
    write_code(at, b, 5);
}
void patch_jmp_over(u32 at, u32 n, void *dest) {
    u8 b[16] = {0xE9};
    u32 rel = (u32)dest - (CE(at) + 5);
    memcpy(b + 1, &rel, 4);
    for (u32 i = 5; i < n; i++) b[i] = 0x90;
    write_code(at, b, n);
}
void patch_call(u32 at, void *dest) {
    u8 b[5] = {0xE8};
    u32 rel = (u32)dest - (CE(at) + 5);
    memcpy(b + 1, &rel, 4);
    write_code(at, b, 5);
}

/* A copy of the n bytes at 'at' (at most 11: whole instructions that run the same anywhere) followed by a jump to
   what comes after them. Of a function's first bytes: calling the copy runs the function as it was. 0 if no
   memory could be had. The copies share one page. */
u8 *function_head_copy(u32 at, u32 n) {
    static u8 *page;
    static u32 used;
    if (!page || used + 16 > 4096) {
        page = VirtualAlloc(0, 4096, MEM_COMMIT_RESERVE, PAGE_EXECUTE_READWRITE);
        used = 0;
        if (!page) return 0;
    }
    u8 *t = page + used;
    used += 16;
    memcpy(t, (void *)CE(at), n);
    t[n] = 0xE9;
    u32 rel = CE(at + n) - (u32)(t + n + 5);
    memcpy(t + n + 1, &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), t, 16);
    return t;
}

/* ---------------------------------------------------------------- crash log
   If the game crashes inside the mod, inside code the mod put into the game or inside the game itself, the
   exception, the registers and the code addresses found on the stack are written to the log. The game's own
   crash handling (or FusionFix's) then runs as usual. */
static u8 *g_exe_base;
static u32 g_exe_size;
static HANDLE g_plugin_base;
static u32 g_plugin_size;
volatile u32 g_first_calls;                          /* bits of log_first_call */

void log_first_call_now(u32 bit, const char *what) {
    if (g_first_calls & bit) return;
    g_first_calls |= bit;
    log_text("first call: ");
    log_text(what);
    log_text(" (thread ");
    log_dec(GetCurrentThreadId());
    log_text(")\r\n");
    log_flush();
}

/* writes where an address is; 1 if it is inside code the mod cares about, 2 inside another module */
static int describe_address(u32 a) {
    if (a >= (u32)g_exe_base && a < (u32)g_exe_base + g_exe_size) {
        log_text("GTAIV.exe ");
        log_hex(a - g_ce_delta);
        return 1;
    }
    if (shadows_describe(a)) return 1;
    if (a >= (u32)g_plugin_base && a < (u32)g_plugin_base + g_plugin_size) {
        log_text(GR_NAME ".asi +");
        log_hex(a - (u32)g_plugin_base);
        return 1;
    }
    HANDLE m = 0;
    if (GetModuleHandleExA(6 /* FROM_ADDRESS | UNCHANGED_REFCOUNT */, (const void *)a, &m) && m) {
        char n[300];
        n[GetModuleFileNameA(m, n, sizeof n - 1)] = 0;
        log_text(n + file_name_start(n));
        log_text(" +");
        log_hex(a - (u32)m);
        return 2;
    }
    log_hex(a);
    return 0;
}

static volatile long g_crash_count;

/* Windows' pointer probes (IsBadReadPtr and the like) read memory that may not be there and catch the access
   violation themselves. Something in the game's shutdown calls them with stale pointers; the vectored handler
   sees those exceptions before they are caught, and they are not crashes, so they are not logged. The start of
   each probe function in kernel32.dll and kernelbase.dll; the faulting read is within its first 0x100 bytes. */
#define N_PROBES 14
static u32 g_probe_start[N_PROBES];
static void find_pointer_probes(void) {
    static const char *const names[] = {"IsBadReadPtr", "IsBadWritePtr", "IsBadHugeReadPtr", "IsBadHugeWritePtr",
                                        "IsBadCodePtr", "IsBadStringPtrA", "IsBadStringPtrW"};
    static const char *const dlls[] = {"kernel32.dll", "kernelbase.dll"};
    u32 k = 0;
    for (u32 d = 0; d < 2; d++) {
        HANDLE m = GetModuleHandleA(dlls[d]);
        for (u32 i = 0; i < 7; i++) g_probe_start[k++] = m ? (u32)GetProcAddress(m, names[i]) : 0;
    }
}
static int in_pointer_probe(u32 a) {
    for (u32 i = 0; i < N_PROBES; i++)
        if (g_probe_start[i] && a >= g_probe_start[i] && a < g_probe_start[i] + 0x100) return 1;
    return 0;
}

/* Windows exception codes */
#define EXC_BREAKPOINT             0x80000003u
#define EXC_ACCESS_VIOLATION       0xC0000005u
#define EXC_ILLEGAL_INSTRUCTION    0xC000001Du
#define EXC_PRIVILEGED_INSTRUCTION 0xC0000096u
#define EXC_STACK_OVERFLOW         0xC00000FDu
#define EXC_INT_DIVIDE_BY_ZERO     0xC0000094u
#define EXC_ARRAY_BOUNDS_EXCEEDED  0xC000008Cu
#define EXC_NONCONTINUABLE         0xC0000025u
#define EXC_STACK_BUFFER_OVERRUN   0xC0000409u
/* where the registers are in a 32-bit CONTEXT */
enum { CTX_EDI = 0x9c, CTX_ESI = 0xa0, CTX_EBX = 0xa4, CTX_EDX = 0xa8, CTX_ECX = 0xac, CTX_EAX = 0xb0,
       CTX_EBP = 0xb4, CTX_ESP = 0xc4 };

static int is_crash(u32 code) {
    return code == EXC_ACCESS_VIOLATION || code == EXC_ILLEGAL_INSTRUCTION || code == EXC_PRIVILEGED_INSTRUCTION ||
           code == EXC_STACK_OVERFLOW || code == EXC_INT_DIVIDE_BY_ZERO || code == EXC_ARRAY_BOUNDS_EXCEEDED ||
           code == EXC_NONCONTINUABLE || code == EXC_STACK_BUFFER_OVERRUN;
}

static void log_register(const char *name, const u8 *ctx, u32 offset) {
    log_text(name);
    log_hex(*(const u32 *)(ctx + offset));
}

static long __stdcall on_exception(void *info) {
    u32 *rec = ((u32 **)info)[0];                     /* EXCEPTION_RECORD: [0] code, [3] address, [4].. parameters */
    u8 *ctx = ((u8 **)info)[1];                       /* CONTEXT */
    u32 code = rec[0];
    if (code == EXC_BREAKPOINT) {                     /* int3: only ours (padding reached = runaway code) */
        u32 a = rec[3];
        if (!shadows_owns(a) && !(a >= (u32)g_plugin_base && a < (u32)g_plugin_base + g_plugin_size)) return 0;
    } else if (!is_crash(code)) {
        return 0;                                     /* C++ exceptions, debugger events, ... */
    }
    if (code == EXC_ACCESS_VIOLATION && in_pointer_probe(rec[3])) {   /* caught by the probe itself */
        static volatile long once;
        if (!once++) {
            log_text("(an access violation inside a Windows pointer probe such as IsBadReadPtr, at ");
            describe_address(rec[3]);
            log_text(", caught by the probe itself - not a crash; such probes are not logged)\r\n");
            log_flush();
        }
        return 0;
    }
    if (++g_crash_count > 6) return 0;                /* a crash that repeats does not fill the log */
    g_log_lock_ms = 100;                              /* never wait forever: this thread may hold the lock already */
    log_text("\r\nEXCEPTION ");
    log_hex(code);
    log_text(" thread ");
    log_dec(GetCurrentThreadId());
    log_text(" at ");
    describe_address(rec[3]);
    if (code == EXC_ACCESS_VIOLATION && rec[4] >= 2) {
        log_text(rec[5] == 0 ? " reading " : rec[5] == 1 ? " writing " : " executing ");
        log_hex(rec[6]);
    }
    log_register("\r\n  eax ", ctx, CTX_EAX);
    log_register(" ebx ", ctx, CTX_EBX);
    log_register(" ecx ", ctx, CTX_ECX);
    log_register(" edx ", ctx, CTX_EDX);
    log_register("\r\n  esi ", ctx, CTX_ESI);
    log_register(" edi ", ctx, CTX_EDI);
    log_register(" ebp ", ctx, CTX_EBP);
    log_register(" esp ", ctx, CTX_ESP);
    log_text("\r\n  steps reached ");
    log_hex(g_first_calls);
    log_text("\r\n  stack:\r\n");
    u32 *sp = (u32 *)*(u32 *)(ctx + CTX_ESP);
    u32 shown = 0;
    u32 stack_top;
    __asm__("movl %%fs:4, %0" : "=r"(stack_top));     /* TEB StackBase: never read past it */
    u32 words = sp && (u32)sp < stack_top ? (stack_top - (u32)sp) / 4 : 0;
    if (words > 384) words = 384;                     /* looks at the nearest 384 stack words, shows up to 40 */
    for (u32 i = 0; i < words && shown < 40; i++) {
        u32 v = sp[i];
        if ((v >= (u32)g_exe_base && v < (u32)g_exe_base + g_exe_size) || shadows_owns(v) ||
            (v >= (u32)g_plugin_base && v < (u32)g_plugin_base + g_plugin_size)) {
            log_text("    [esp+");
            log_hex(i * 4);
            log_text("] ");
            describe_address(v);
            log_text("\r\n");
            shown++;
        }
    }
    shadows_crash_info();
    log_flush_now();
    return 0;                                         /* let the game / FusionFix handle it as usual */
}

/* ---------------------------------------------------------------- start */

/* Which features are on ([<Feature>] Enabled), read in DllMain before anything is changed. */
static u8 g_shadows_on, g_definition_on, g_stipple_feature_on, g_msaa_on, g_grass_on;

/* Starts every feature that is on: the composite first (MSAA draws its edge blend there), the stipple before MSAA
   (both stand in front of the wrapper's SetRenderTarget; MSAA has to be the outer one). The mod needs FusionFix
   (its shaders are FusionFix's, changed), so it does nothing without it. */
static void start(void) {
    if (!GetModuleHandleA(FUSIONFIX_ASI)) {
        log_text("FusionFix (" FUSIONFIX_ASI ") is not loaded - the mod is inactive and changes nothing\r\n");
        log_flush();
        return;
    }
    find_pointer_probes();
    AddVectoredExceptionHandler(1, on_exception);
    find_fusionfix();
    /* MSAA's edge blend is drawn by the Definition folder's composite */
    if (g_definition_on || g_msaa_on) {
        log_text("[definition]\r\n");
        if (!definition_init()) log_text("definition: NOT installed - FusionFix's Definition runs unchanged\r\n");
    }
    if (g_stipple_feature_on) {
        log_text("[stipple]\r\n");
        if (!stipple_init()) log_text("stipple: NOT installed - FusionFix's stipple runs unchanged\r\n");
    }
    if (g_msaa_on) {
        log_text("[msaa]\r\n");
        if (!msaa_init()) log_text("msaa: NOT installed - the game's own G-buffer, without MSAA\r\n");
    }
    if (g_shadows_on) {
        log_text("[shadows]\r\n");
        if (!shadows_init()) log_text("shadows: NOT installed - the game's own shadows run unchanged\r\n");
    }
    if (g_grass_on) {
        log_text("[grass]\r\n");
        if (!grass_init()) log_text("grass: NOT installed - the game's own grass runs unchanged\r\n");
    }
    log_flush();
}

/* Every feature can be turned off in the ini; with all of them off the mod changes nothing at all in the game. */
static int any_feature_enabled(void) {
    g_shadows_on = (u8)shadows_enabled();
    g_definition_on = (u8)definition_enabled();
    g_stipple_feature_on = (u8)stipple_enabled();
    g_msaa_on = (u8)msaa_enabled();
    g_grass_on = (u8)grass_enabled();
    if (!g_msaa_on) log_text("[msaa]\r\nEnabled = 0: the game's own G-buffer, without MSAA\r\n");
    if (!g_definition_on && !g_msaa_on) {
        log_text("[definition]\r\n");
        definition_off();
    }
    if (!g_stipple_feature_on) {
        log_text("[stipple]\r\n");
        stipple_off();
    }
    if (!g_shadows_on) {
        log_text("[shadows]\r\n");
        shadows_off();
    }
    if (!g_grass_on) {
        log_text("[grass]\r\n");
        grass_off();
    }
    return g_shadows_on || g_definition_on || g_stipple_feature_on || g_msaa_on || g_grass_on;
}

/* When the mod is loaded before FusionFix (another folder, another loader), the decision is put off until every
   plugin has been loaded and nothing of the game has run yet: the C runtime's call of WinMain (401290) at df932d.
   The call is put back as it was before WinMain runs. */
#define CRT_WINMAIN_CALL 0xdf932d
#define WINMAIN          0x401290
#define EXE_TIMESTAMP    0x63D3E735                   /* the 1.2.0.59 Steam exe's (PE header TimeDateStamp) */
#define EXE_PREFERRED_BASE 0x400000                   /* where disassemblers show the exe (core.h) */
typedef int (__stdcall *fn_winmain)(HANDLE, HANDLE, char *, int);
static int __stdcall start_before_winmain(HANDLE instance, HANDLE previous, char *command_line, int show) {
    patch_call(CRT_WINMAIN_CALL, (void *)CE(WINMAIN));
    log_text("every plugin loaded: ");
    start();
    return ((fn_winmain)CE(WINMAIN))(instance, previous, command_line, show);
}

/* ---------------------------------------------------------------- entry point */
BOOL __stdcall DllMain(HANDLE self, u32 reason, void *reserved) {
    (void)reserved;
    if (reason == 0) {                                /* DLL_PROCESS_DETACH: the game is closing */
        if (g_background_running) log_write_file(100);   /* lines the background thread had not written yet */
        return 1;
    }
    if (reason != 1) return 1;                        /* DLL_PROCESS_ATTACH */
    DisableThreadLibraryCalls(self);
    g_plugin_dir[GetModuleFileNameA(self, g_plugin_dir, sizeof g_plugin_dir - 1)] = 0;
    g_plugin_dir[file_name_start(g_plugin_dir)] = 0;   /* keep the folder */
    str_append(g_ini_path, sizeof g_ini_path, g_plugin_dir);
    str_append(g_ini_path, sizeof g_ini_path, GR_NAME ".ini");
    str_append(g_log_path, sizeof g_log_path, g_plugin_dir);
    str_append(g_log_path, sizeof g_log_path, GR_NAME ".log");
    log_text(GR_NAME " " GR_VERSION " (the Xbox 360's MSAA and other restored graphics, for 1.2.0.59)\r\n");

    u8 *exe = (u8 *)GetModuleHandleA(0);
    u32 timestamp = *(u32 *)(exe + *(u32 *)(exe + 0x3c) + 8);   /* PE header -> TimeDateStamp */
    if (timestamp != EXE_TIMESTAMP) {
        log_text("not GTA IV 1.2.0.59 (Steam) - inactive\r\n");
        log_flush();
        return 1;
    }
    /* the former name of this mod: both would patch the same code */
    if (GetModuleHandleA("GTAIV.ShadowRestore.asi")) {
        log_text("GTAIV.ShadowRestore.asi (the old name of this mod) is also loaded - delete it and "
                 "GTAIV.ShadowRestore.ini; inactive until then\r\n");
        log_flush();
        return 1;
    }
    g_ce_delta = (u32)exe - EXE_PREFERRED_BASE;
    g_exe_base = exe;
    g_exe_size = module_size(exe);
    g_plugin_base = self;
    g_plugin_size = module_size((const u8 *)self);
    if (!any_feature_enabled()) {
        log_text("every feature is off - the mod changes nothing\r\n");
        log_flush();
        return 1;
    }

    if (GetModuleHandleA(FUSIONFIX_ASI) || !calls_to(CRT_WINMAIN_CALL, WINMAIN)) {
        start();
    } else {
        patch_call(CRT_WINMAIN_CALL, (void *)start_before_winmain);
        log_text("FusionFix is not loaded yet: the mod starts once every plugin is loaded\r\n");
        log_flush();
    }
    return 1;
}
