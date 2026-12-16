/*
 * GTAIV.GraphicsRestore - shadows: loading 1.0.4.0's own shadow code.
 *
 * transplant_blob.h holds machine code copied from the 1.0.4.0 exe (generated, and checked instruction by
 * instruction against the original, by tools/build_all_blob.py and tools/verify_blob.py):
 *   tp_code        the code of every 1.0.4.0 shadow function the mod runs
 *   tp_pool        the read-only constants that code uses (floats, tables)
 *   tp_priv_init   the initial values of 1.0.4.0's shadow variables
 *   tp_fixes       every address inside tp_code and what it has to point to in this process
 * load_old_code() copies them into memory and fills in every address: 1.2.0.59 engine functions and variables
 * (at their 1.2.0.59 addresses), other places in tp_code, our private copy of the shadow variables (so the old
 * code never touches 1.2.0.59's own shadow state), the constants, and the adapters below. transplant_symbols.h
 * gives the offset of each 1.0.4.0 function in tp_code (TP_OLD_<1.0.4.0 address>), used through OLD_FN().
 *
 * Adapters (tp_*): where the 1.0.4.0 code calls something that works differently in 1.2.0.59, the call goes to
 * one of these instead. This file has the general ones; trees.c, vehicles.c and render_targets.c have the rest.
 */
#include "shadows_internal.h"
#include "transplant_blob.h"

u8 *g_old_code;
static u8 *g_old_pool;
u8 *g_old_data;

/* our copy of the 1.0.4.0 shadow variable at the 1.0.4.0 address 'old'; 0 if it is not one of them */
u8 *old_global(u32 old) {
    for (u32 i = 0; i < sizeof tp_priv_ranges / sizeof *tp_priv_ranges; i++)
        if (old >= tp_priv_ranges[i].lo && old < tp_priv_ranges[i].hi)
            return g_old_data + tp_priv_ranges[i].off + (old - tp_priv_ranges[i].lo);
    return 0;
}

/* ---------------------------------------------------------------- adapters */

/* 1.0.4.0 passes a render command to the submit function in ECX; 1.2.0.59's (499e30) takes it on the stack. */
u32 g_ce_submit_command;
__attribute__((naked, used)) void tp_submit_ecx(void) {
    __asm__ volatile("pushl %ecx\n\t"
                     "calll *_g_ce_submit_command\n\t"
                     "addl $4, %esp\n\t"
                     "retl");
}

/* Calls the transplanted code makes that have nothing to do in 1.2.0.59 (they registered callbacks 1.2.0.59
   handles itself). */
__attribute__((naked, used)) void tp_stub_thiscall_ret16(void) {
    __asm__ volatile("retl $16");
}
__attribute__((naked, used)) void tp_stub_cdecl(void) {
    __asm__ volatile("retl");
}

/* 1.0.4.0 869b20, the facet test of the list draw (cdecl bucket, mask -> al), byte for byte. Like the original it
   changes only eax and ecx: the transplanted list draw 86dbb0 keeps values in edx across this call (the entity at
   86dc8b, the list at 86dd68, the entity type at 86e061/86e0aa/86e0e5). A C function would not keep edx, and then
   the draw's "not a vehicle" tests fail and vehicles are drawn inside the shader-pass brackets. */
__attribute__((naked, used)) void tp_facet_old(void) {
    __asm__ volatile("movl 4(%esp), %ecx\n\t"
                     "cmpl $-1, %ecx\n\t"
                     "jne 1f\n\t"
                     "movb $1, %al\n\t"
                     "retl\n"
                     "1:\n\t"
                     "movl $1, %eax\n\t"
                     "shll %cl, %eax\n\t"
                     "testl %eax, 8(%esp)\n\t"
                     "setne %al\n\t"
                     "retl");
}

/* EndPass (1.0.4.0 416dc0 = 1.2.0.59 42eb40) and BeginPass (416d80 = 42eb00) for the transplanted code. 1.2.0.59's
   EndPass reads the current pass ([17f58e4]) without checking it, and it was found null once (in a crash log).
   With no current pass (or technique) there is nothing to end (or begin), so the call is skipped and counted;
   the status line reports the counts. */
u32 g_ce_end_pass, g_ce_begin_pass, g_ce_current_pass, g_ce_current_technique;
volatile u32 g_end_pass_skips, g_begin_pass_skips;
__attribute__((naked, used)) void tp_end_pass(void) {
    __asm__ volatile("movl _g_ce_current_pass, %eax\n\t"
                     "cmpl $0, (%eax)\n\t"
                     "je 1f\n\t"
                     "jmp *_g_ce_end_pass\n"
                     "1:\n\t"
                     "lock incl _g_end_pass_skips\n\t"
                     "retl");
}
__attribute__((naked, used)) void tp_begin_pass(void) {
    __asm__ volatile("movl _g_ce_current_technique, %eax\n\t"
                     "cmpl $0, (%eax)\n\t"
                     "je 1f\n\t"
                     "jmp *_g_ce_begin_pass\n"
                     "1:\n\t"
                     "lock incl _g_begin_pass_skips\n\t"
                     "retl $4");
}

/* 1.0.4.0 c9c571: the C runtime's atan, double precision, argument and result in xmm0 (its SSE2 calling form);
   1.2.0.59 has no function with that calling form. */
__attribute__((naked, used)) void tp_atan_d(void) {
    __asm__ volatile("subl $8, %esp\n\t"
                     "movsd %xmm0, (%esp)\n\t"
                     "fldl (%esp)\n\t"
                     "fld1\n\t"
                     "fpatan\n\t"
                     "fstpl (%esp)\n\t"
                     "movsd (%esp), %xmm0\n\t"
                     "addl $8, %esp\n\t"
                     "retl");
}

/* Calls into 1.0.4.0 code that only the lamp side may reach, from places only the sun side uses, go here
   (none are expected; this stops the game instead of running code in a state it was never written for). */
__attribute__((used)) void tp_trap_hit(u32 ret) {
    log_text("FATAL: 1.0.4.0 lamp-only code was reached from the sun phase (return address ");
    log_hex(ret);
    log_text("). The game is closed to avoid undefined behaviour - please send this log.\r\n");
    log_flush_now();
    ExitProcess(1);
}
__attribute__((naked, used)) void tp_trap(void) {
    __asm__ volatile("pushl (%esp)\n\t"
                     "calll _tp_trap_hit");
}

/* ---------------------------------------------------------------- loading */

/* what the 4 bytes at a tp_fixes entry must hold (the kinds the generator writes) */
enum {
    FIX_CE_ADDRESS = 1,                               /* the 1.2.0.59 address val */
    FIX_CE_REL,                                       /* a call or jump to the 1.2.0.59 address val */
    FIX_OLD_CODE_ADDRESS,                             /* the place val in the 1.0.4.0 code */
    FIX_OLD_CODE_REL,                                 /* a call or jump to the place val in the 1.0.4.0 code */
    FIX_OLD_VARIABLE,                                 /* the 1.0.4.0 shadow variable at val in our copy */
    FIX_CONSTANT,                                     /* the constant at val in the pool */
    FIX_TRAP_ADDRESS,                                 /* tp_trap (lamp-only code reached from the sun side) */
    FIX_TRAP_REL,                                     /* a call or jump to tp_trap */
    FIX_ADAPTER_ADDRESS,                              /* the adapter number val (syms below) */
    FIX_ADAPTER_REL,                                  /* a call or jump to the adapter number val */
};

int load_old_code(void) {
    g_old_code = VirtualAlloc(0, sizeof tp_code, MEM_COMMIT_RESERVE, PAGE_EXECUTE_READWRITE);
    g_old_pool = VirtualAlloc(0, sizeof tp_pool, MEM_COMMIT_RESERVE, PAGE_READWRITE);
    g_old_data = VirtualAlloc(0, sizeof tp_priv_init, MEM_COMMIT_RESERVE, PAGE_READWRITE);
    if (!g_old_code || !g_old_pool || !g_old_data) {
        log_text("cannot allocate memory for the transplanted code\r\n");
        return 0;
    }
    memcpy(g_old_code, tp_code, sizeof tp_code);
    memcpy(g_old_pool, tp_pool, sizeof tp_pool);
    memcpy(g_old_data, tp_priv_init, sizeof tp_priv_init);

    u32 syms[TP_NSYMS];                               /* the adapters, by the numbers the generator gave them */
    syms[TP_SYM_SUBMIT_ECX] = (u32)tp_submit_ecx;
    syms[TP_SYM_STUB_THISCALL_RET16] = (u32)tp_stub_thiscall_ret16;
    syms[TP_SYM_STUB_CDECL] = (u32)tp_stub_cdecl;
    syms[TP_SYM_LAMP_RT_CREATE] = (u32)create_shadow_targets;
    syms[TP_SYM_ATAN_D] = (u32)tp_atan_d;
    syms[TP_SYM_CLOCK_HOUR] = (u32)tp_clock_hour;
    syms[TP_SYM_TREE_BEGIN] = (u32)tp_tree_begin;
    syms[TP_SYM_FACET_OLD] = (u32)tp_facet_old;
    syms[TP_SYM_TREE_ITEM] = (u32)tp_tree_item;
    syms[TP_SYM_TREE_END] = (u32)tp_tree_end;
    syms[TP_SYM_END_PASS] = (u32)tp_end_pass;
    syms[TP_SYM_BEGIN_PASS] = (u32)tp_begin_pass;
    g_ce_submit_command = CE(0x499e30);
    g_ce_end_pass = CE(0x42eb40);
    g_ce_begin_pass = CE(0x42eb00);
    g_ce_current_pass = CE(0x17f58e4);
    g_ce_current_technique = CE(0x17f58e0);

    for (u32 i = 0; i < sizeof tp_fixes / sizeof *tp_fixes; i++) {
        const tp_fix *f = &tp_fixes[i];
        u8 *at = g_old_code + f->off;
        u32 v;
        u32 rel_from = (u32)(at + 4);                 /* a rel32 operand counts from the end of the instruction */
        switch (f->kind) {
        case FIX_CE_ADDRESS: v = CE(f->val); break;
        case FIX_CE_REL: v = CE(f->val) - rel_from; break;
        case FIX_OLD_CODE_ADDRESS: v = (u32)(g_old_code + f->val); break;
        case FIX_OLD_CODE_REL: v = (u32)(g_old_code + f->val) - rel_from; break;
        case FIX_OLD_VARIABLE: v = (u32)(g_old_data + f->val); break;
        case FIX_CONSTANT: v = (u32)(g_old_pool + f->val); break;
        case FIX_TRAP_ADDRESS: v = (u32)tp_trap; break;
        case FIX_TRAP_REL: v = (u32)tp_trap - rel_from; break;
        case FIX_ADAPTER_ADDRESS: v = syms[f->val]; break;
        case FIX_ADAPTER_REL: v = syms[f->val] - rel_from; break;
        default: log_text("bad fixup kind\r\n"); return 0;
        }
        memcpy(at, &v, 4);
    }
    FlushInstructionCache(GetCurrentProcess(), g_old_code, sizeof tp_code);
    return 1;
}

/* ---------------------------------------------------------------- crash log */
int shadows_owns(u32 a) {
    return g_old_code && a >= (u32)g_old_code && a < (u32)g_old_code + sizeof tp_code;
}
int shadows_describe(u32 a) {
    if (!shadows_owns(a)) return 0;
    log_text("1.0.4.0 code +");
    log_hex(a - (u32)g_old_code);
    return 1;
}
