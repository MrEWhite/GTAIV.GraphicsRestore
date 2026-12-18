"""Build the Stipple feature's shaders: FusionFix's material shaders with 1.2.0.59's stipple put back, switched on
by the mod (c198.x = 1, set while the game's StippleTexture is 1.2.0.59's all_stips on sampler 10).
The size of the dots is the mod's too: 1.2.0.59 reads the pattern at vPos * 0.125 (8 screen pixels a cell); here the
0.125 is c198.y, which the mod sets to 0.125 (1.2.0.59's, a dot a pixel) or to less (a dot the size of a 720p pixel).

Usage: python build_stipple.py <1.2.0.59 shader folder> <FusionFix (or Shadows) shader folder> <output folder>

1.2.0.59 cuts pixels with its stipple texture (all_stips, 32x32: 16 cells of 8x8 screen-pixel patterns): in about
500 material programs a level sat(S) (S: the fade c39.x, the texture's alpha, or their product) picks a cell,
level = sat(S) * 3.996 (row floor(level), column floor(frac(level) * 4)), and the pixel is cut where the cell's
pattern is dark at (vPos mod 8). FusionFix took this out of its programs: removed it (the fade), or put in its
place an alpha test (alpha < 0.3125), a 2x2 ordered dither or an interleaved-gradient noise.

For every 1.2.0.59 program with the stipple cut, FusionFix's program of the same index gets
  * 1.2.0.59's stipple cut, with the same S (found in FusionFix's program as the same computation, by symb.py)
    at the same place in the program's branches, inside  if_ne c198.x, 0  (the mod's switch);
  * FusionFix's cuts that took its place switched off with it: texkill X becomes
        cmp A, -c198.x, X, 0   texkill A          (c198.x = 1: no cut; 0: FusionFix's cut as it was)
    FusionFix's cuts that are its own additions (the log-depth clip on c209) stay.
Checked for every program, symbolically (symb.py, exact): with c198 = 0 the program cuts and outputs exactly what
FusionFix's does; with c198 = 1 it outputs the same and cuts what FusionFix's does without the replaced cuts plus
1.2.0.59's stipple cut, the same operations on the same values. The new program also disassembles back to the
intended text.
New registers: temps unused by the program; c199 = (3.996, 4, 0.125, 0.25) and c159 = (0, -1, -0, 0) defined in the
program (no shader of the game or FusionFix uses c159 or c199; c199.z is 1.2.0.59's 0.125, kept though c198.y
stands in for it); c198 = (switch, 0.125 or the scaled one, 0, 0) from the device (no shader uses it either).
(The Shadows folder's lamp lighting reads the device's c199 as a switch of its own, patch_shadows.py. A constant
defined in a program belongs to that program alone, so the c199 defined here and the device's never meet.)
"""
import glob
import os
import struct
import sys

sys.setrecursionlimit(20000)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import symb  # noqa: E402
from symb import NODES, node, f32  # noqa: E402
from d3d9 import parse_fxc, disasm  # noqa: E402
from asm9 import asm  # noqa: E402
import sunpatch  # noqa: E402
import wd_transplant  # noqa: E402

L3996 = f32(3.99600005)
K, Z, T = 'c199', 'c159', 'c198'
DEFS = ('def c199, 3.99600005, 4, 0.125, 0.25', 'def c159, 0, -1, -0, 0')
ON = {'c198': (f32(1.0), f32(0.125), 0, 0)}
OFF = {'c198': (0, 0, 0, 0)}


def programs(path):
    sh, rest = parse_fxc(open(path, 'rb').read())
    return sh, rest


def text(code):
    return [l.strip() for l in disasm(code, 'ps')]


def uses_s10_read(e):
    return symb.uses(e, lambda n: n[0] in ('texldl', 'texld') and n[1] == 's10')


def vanilla_stipple(lines):
    """(path, kill node, S) of 1.2.0.59's stipple cut, and its other cuts as {(path, vec)}"""
    P = symb.Program(lines)
    _, kills = P.run_all()
    st = [(i, p, v) for i, p, v in kills if uses_s10_read(v)]
    assert len(st) == 1, ('stipple cuts', len(st))
    i, p, v = st[0]
    S = None
    for x in symb.walk(v):
        n = NODES[x]
        if n[0] == 'mul' and any(NODES[k][0] == 'lit' and NODES[k][1] == L3996 for k in n[1:]):
            sats = [k for k in n[1:] if NODES[k][0] == 'sat']
            if sats:
                assert S is None or S == NODES[sats[0]][1]
                S = NODES[sats[0]][1]
    assert S is not None
    others = {(pp, vv) for ii, pp, vv in kills if ii != i}
    return p, v, S, others


OUR_DEFS = {'c199': (f32(3.99600005), f32(4.0), f32(0.125), f32(0.25)), 'c159': (0, f32(-1.0), 0x80000000, 0)}


def operand_for(regs, S, inputs=None, defs=None):
    """an operand text holding S at this point (a device constant, an input, a temp, a literal value of the
    program's defs or ours, negated if need be), or None"""
    n = NODES[S]
    if n[0] == 'c':
        return 'c%d.%s' % (n[1], n[2])
    if n[0] == 'lit':
        for table in (defs or {}, OUR_DEFS):
            for r, vals in sorted(table.items()):
                for c, v in zip('xyzw', vals):
                    if v == n[1]:
                        return '%s.%s' % (r, c)
                    if v == n[1] ^ 0x80000000:
                        return '-%s.%s' % (r, c)
        return None
    if n[0] == 'in' and inputs:
        regs_in = [r for r, sem in inputs.items() if sem == n[1]]
        if len(regs_in) == 1:
            return '%s.%s' % (regs_in[0], n[2])
    for r, comps in regs.items():
        if r.startswith('r'):
            for c, e in zip('xyzw', comps):
                if e == S:
                    return '%s.%s' % (r, c)
    return None


def source_for(regs, S, a, b, inputs, defs):
    """(lines computing S into a.x first, operand) for S at this point: S itself held by the device, an input or a
    temp, or built by adds and multiplies from values held (FusionFix's program may keep S's parts but not S;
    intermediate values in b.z, b.w, b.y, b.x, which the stipple lines write only after reading a.x); None if not"""
    o = operand_for(regs, S, inputs, defs)
    if o:
        return [], o
    scratch = ['%s.%s' % (b, c) for c in 'zwyx']
    lines = []

    def build(e, depth, dest):
        o = operand_for(regs, e, inputs, defs)
        if o:
            return o
        n = NODES[e]
        if depth == 0 or n[0] not in ('mul', 'add'):
            return None
        ops = []
        for kid in n[1:]:
            k = operand_for(regs, kid, inputs, defs)
            if not k:
                if not scratch:
                    return None
                k = build(kid, depth - 1, scratch.pop(0))
                if not k:
                    return None
            ops.append(k)
        lines.append(f'{n[0]} {dest}, {ops[0]}, {ops[1]}')
        return dest
    if build(S, 3, f'{a}.x'):
        return lines, f'{a}.x'
    return None


def template(src, a, b, pre=()):
    """1.2.0.59's stipple cut of level sat(src), in temps a, b (its instructions, in the order the shader compiler
    gave them in 1.2.0.59's programs)"""
    return [f'if_ne {T}.x, {Z}.x'] + list(pre) + [
            f'mov_sat {a}.x, {src}',
            f'mul {a}.x, {a}.x, {K}.x',
            f'frc {a}.y, {a}.x',
            f'mul {a}.z, {a}.y, {K}.y',
            f'frc {a}.w, {a}.z',
            f'add {b}.xy, {a}.zxzw, -{a}.wyzw',
            f'mul {a}.xy, {T}.y, vPos',
            f'frc {a}.xy, {a}_abs',
            f'cmp {a}.xy, vPos, {a}, -{a}',
            f'mul {a}.xy, {a}, {K}.w',
            f'mad {a}.xy, {b}, {K}.w, {a}',
            f'mov {a}.zw, {Z}.x',
            f'texldl {a}, {a}, s10',
            f'cmp {a}, -{a}.y, {Z}.y, {Z}.z',
            f'texkill {a}',
            'endif']


def kept(v):
    """FusionFix's own cuts (not in place of the stipple): its log-depth clip (c209)"""
    return symb.uses(v, lambda n: n[0] == 'c' and n[1] == 209)


def is_zero_vec(v):
    return all(NODES[k][0] == 'lit' and (NODES[k][1] & 0x7fffffff) == 0 for k in NODES[v][1:])


def kill_set(kills):
    return {(p, v) for _, p, v in kills if not is_zero_vec(v)}


def outputs(regs):
    return {r: tuple(v) for r, v in regs.items() if r.startswith('o')}


def free_temps(lines, n):
    used = set()
    for l in lines:
        for tok in l.replace(',', ' ').replace('.', ' ').replace('-', ' ').replace('_abs', ' ').split():
            if tok.startswith('r') and tok[1:].isdigit():
                used.add(int(tok[1:]))
    free = [r for r in range(31, -1, -1) if r not in used]
    assert len(free) >= n, 'no free temps'
    return ['r%d' % r for r in free[:n]]


def patch(vlines, code):
    """FusionFix's program (blob) with the stipple put back; returns (new blob, report)"""
    vpath, vkill, S, vothers = vanilla_stipple(vlines)
    c = sunpatch.Code(code)
    flines = ['ps_3_0'] + c.lines
    for l in flines:
        for r in ('c159', 'c198', 'c199'):
            assert r + ',' not in l + ',' and r + '.' not in l and not l.endswith(r), (r, l)
    if any(l.startswith(('texld', 'texldl')) and l.endswith('s10') for l in flines):
        return None, 'reads s10 already (a 1.0.4.0 program): left as it is'
    F = symb.Program(flines)
    fregs, fkills = F.run_all()
    # where FusionFix's program has S, on 1.2.0.59's branch path
    where = []

    def at(i, regs, path):
        if where:
            return
        if node('path', *[x for cc in path for x in cc]) != vpath:
            return
        op = symb.split_ops(flines[i])[0]
        if op.startswith(('if', 'else', 'endif', 'rep', 'loop', 'endrep', 'endloop', 'break')):
            return
        o = source_for(regs, S, a, b, F.inputs, F.defs)
        if o:
            where.append((i, o))
    a, b = free_temps(flines, 2)
    if NODES[S][0] == 'c' and vpath == node('path'):
        where.append((0, ([], operand_for({}, S))))
    else:
        F.run_all(on_step=at)
    assert where, 'S not found in FusionFix\'s program on the same path'
    ins_after, (pre, src) = where[0]
    # FusionFix's cuts: its own (kept) and those in place of the stipple (switched with c198)
    van_all = vothers | {(vpath, vkill)}
    replaced = [(i, p, v) for i, p, v in fkills if (p, v) not in vothers and not kept(v) and not is_zero_vec(v)]
    for i, p, v in fkills:
        if (p, v) not in vothers and kept(v):
            assert not symb.uses(v, lambda n: n[0] == 'vPos'), 'a kept cut reads vPos'
    new_items = []
    if not any(l.startswith('dcl_2d s10') for l in flines):
        raise AssertionError('no dcl_2d s10')
    defs_at = 0                                         # the defs go first
    for d in DEFS:
        new_items.append((defs_at, d))
    rep_lines = {i for i, _, _ in replaced}
    out = []
    items = c.items
    for k, (l, tk) in enumerate(items):
        li = k + 1                                      # index in flines
        if k == 0:
            for d in DEFS:
                out.append((d, asm(d)))
        if li in rep_lines:
            x = symb.split_ops(l)[1][0]
            for nl in (f'cmp {a}, -{T}.x, {x}, {Z}.x', f'texkill {a}'):
                out.append((nl, asm(nl)))
        else:
            out.append((l, tk))
        if li == ins_after:
            for nl in template(src, a, b, pre):
                out.append((nl, asm(nl)))
    if ins_after == 0:                                  # S from the device: right after the dcl lines
        k0 = max(k for k, (l, _) in enumerate(out) if l.startswith(('def', 'dcl')))
        out = out[:k0 + 1] + [(nl, asm(nl)) for nl in template(src, a, b, pre)] + out[k0 + 1:]
    c.items = out
    blob = c.blob()
    back = [l.strip() for l in disasm(blob, 'ps')[1:]]
    assert back == [l for l, _ in out], 'round trip'
    # the checks
    nlines = ['ps_3_0'] + back
    r_off, k_off = symb.Program(nlines, OFF).run_all()
    r_on, k_on = symb.Program(nlines, ON).run_all()
    assert outputs(r_off) == outputs(fregs) and outputs(r_on) == outputs(fregs), 'outputs changed'
    assert kill_set(k_off) == kill_set(fkills), 'cuts with the switch off differ from FusionFix\'s'
    want_on = (kill_set(fkills) - {(p, v) for _, p, v in replaced}) | {(vpath, vkill)}
    assert kill_set(k_on) == want_on, 'cuts with the switch on differ'
    nins = sum(1 for l in back if not l.startswith(('def', 'dcl')))
    return blob, '%d cut(s) replaced, %d kept, stipple after line %d (%s), %d instructions' % (
        len(replaced), sum(1 for _, p, v in fkills if (p, v) not in vothers and kept(v)), ins_after, src, nins)


def build(vdir, fdir, odir, only=None):
    os.makedirs(odir, exist_ok=True)
    report = []
    for vf in sorted(glob.glob(os.path.join(vdir, '*.fxc'))):
        name = os.path.basename(vf)
        if only and name not in only:
            continue
        ff = os.path.join(fdir, name)
        if not os.path.exists(ff):
            continue
        vsh, _ = programs(vf)
        vprog = {s.index: text(s.code) for s in vsh if s.stage == 'ps' and s.code}
        stip = {i for i, L in vprog.items() if any(l.startswith('texldl') and l.endswith('s10') for l in L)}
        if not stip:
            continue
        data = open(ff, 'rb').read()
        fsh, rest = parse_fxc(data)
        assert wd_transplant.write_container(fsh, rest) == data
        changed = 0
        for s in fsh:
            if s.stage == 'ps' and s.index in stip and s.code:
                try:
                    blob, msg = patch(vprog[s.index], s.code)
                except AssertionError as e:
                    report.append((name, s.index, 'FAILED: %s' % e))
                    continue
                if blob:
                    s.code = blob
                    changed += 1
                report.append((name, s.index, msg))
        if changed:
            open(os.path.join(odir, name), 'wb').write(wd_transplant.write_container(fsh, rest))
    return report


if __name__ == '__main__':
    for r in build(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:] or None):
        print('%s ps%d: %s' % r)
