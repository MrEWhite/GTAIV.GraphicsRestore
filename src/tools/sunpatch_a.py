"""Approach A: FusionFix's cascaded sun-shadow lookups replaced by GTA IV 1.0.4.0's warped-map lookup,
reading the engine's own shadow globals (the transplanted 1.0.4.0 engine code sets them).

The lookup is a literal transplant of 1.0.4.0's deferred_lighting ps1 as the game ran it (win32_30_nv8,
the variant the 1.0.4.0 capture matched): lines 24-33 and 42-89. It differs from the plain win32_30
variant in two places, both kept here: the filter radius comes from gShadowParam14151617.w (the map size)
and a low-resolution fallback follows the filter (map size <= 1000 and shadow > 0.5 -> lit).

Engine globals are bound by name. Each patched program reads them at the registers its own parameter
table gives; a parameter the program does not declare yet is added at a free register.
1.0.4.0's literal constants go to c186-c193 (def).
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from asm9 import asm  # noqa: E402
from sunpatch import Code, VCode, accesses, block_range, transform_inputs  # noqa: E402

DEFS = [
    'def c186, 0.25, 256, -127.999992, 9.99999975e-06',       # 1.0.4.0 c1
    'def c187, -0.25, 1, -1, 0',                              # 1.0.4.0 c2
    'def c188, 1.33333337, 9.99999975e-05, 512, 1.52587891e-05',  # 1.0.4.0 c3
    'def c189, 0, 256, 1.89999998, 0.100000001',              # 1.0.4.0 c4
    'def c190, 0.159154937, 0.5, 6.28318548, -3.14159274',    # 1.0.4.0 c5
    'def c191, 1000, 0.0199999996, 0.00999999978, 4',         # 1.0.4.0 c6
    'def c192, 0.5, 2, 3, 7.13800001',                        # 1.0.4.0 c7
    'def c193, 0.75, -0.5, 0.5, 1',                           # 1.0.4.0 c9
]
LITERALS = {'c1': 'c186', 'c2': 'c187', 'c3': 'c188', 'c4': 'c189', 'c5': 'c190', 'c6': 'c191', 'c7': 'c192',
            'c9': 'c193'}
# engine globals: 1.0.4.0 register -> (parameter name, row)
GLOBALS = {'c56': ('gShadowParam14151617', 0), 'c57': ('gShadowParam0123', 0), 'c44': ('globalScreenSize', 0),
           'c60': ('gShadowMatrix', 0), 'c61': ('gShadowMatrix', 1), 'c62': ('gShadowMatrix', 2),
           'c63': ('gShadowMatrix', 3)}
# FusionFix's (single) register for each engine global the lookup reads
CANON = {'gShadowParam14151617': 56, 'gShadowParam0123': 57, 'globalScreenSize': 44, 'gShadowMatrix': 60}
PTYPE = {'gShadowParam14151617': 5, 'gShadowParam0123': 5, 'globalScreenSize': 5, 'gShadowMatrix': 9}
SIZE = {5: 1, 9: 4}
# globals whose meaning changed (FusionFix cascades -> 1.0.4.0): kept FusionFix code must not read them
SHADOW_PARAMS = ('gShadowMatrix', 'gShadowParam0123', 'gShadowParam4567', 'gShadowParam891113',
                 'gShadowParam14151617', 'gShadowParam18192021', 'gFacetCentre')

# 1.0.4.0 win32_30_nv8 deferred_lighting ps1, lines 24-33 and 42-89.
# Inputs: r0.yzw world position, r3.xyz normal. Output: r0.y. N = screen-position noise (per family).
OLD_LOOKUP = """
mul r1.xyz, r0.z, c61
mad r1.xyz, r0.y, c60, r1
mad r0.yzw, r0.w, c62.xxyz, r1.xxyz
add r0.yzw, r0, c63.xxyz
add r1.xyz, r0.yzw, c4.xxyw
dp3 r1.x, r1, r1
mul_sat r1.x, r1.x, c3.w
rsq r1.y, r1.x
rcp r1.y, r1.y
mad r1.y, r1.y, c4.z, c4.w
mul r2.xyz, r3.y, c61
mad r2.xyz, r3.x, c60, r2
mad r2.xyz, r3.z, c62, r2
mad r0.yzw, r2.xxyz, r1.y, r0
mul r0.w, r0.w, c57.w
mov r1.yz, c57.z
mul r0.yz, r0, r1
max r1.y, r0.y_abs, r0.z_abs
add r1.y, r1.y, c7.y
rcp r1.y, r1.y
mul r0.yz, r0, r1.y
mad r2.xy, r0.yzzw, c7.x, c7.x
N mov r1.zw, c7
N mul r0.yz, r1.xzw, c44.xxyw
N dp2add r0.y, v0, r0.yzzw, c4.x
mad r0.y, r0.y, c5.x, c5.y
frc r0.y, r0.y
mad r0.y, r0.y, c5.z, c5.w
sincos r4.xy, r0.y
mul r5, r4.yxxy, c2.xxyz
mul r4, r4.yxxy, c9.xxyz
add r2.z, -r2.y, c9.w
rcp r0.y, c56.w
mul r0.y, r0.y, c7.z
mad r1.yz, r5.xzw, r0.y, r2.xxzw
mad r2.yw, r5.xxzy, r0.y, r2.xxz
texld r5, r2.ywzw, s15
mov r5.w, r5.x
texld r6, r1.yzzw, s15
mov r5.x, r6.x
mad r1.yz, r4.xxyw, r0.y, r2.xxzw
mad r0.yz, r4.xzw, r0.y, r2.xxzw
texld r2, r0.yzzw, s15
mov r5.z, r2.x
texld r2, r1.yzzw, s15
mov r5.y, r2.x
mov r0.y, c7.x
mad r2, r0.y, -r0.w, r5
cmp r2, r2, c2.y, c2.w
dp4 r0.y, r2, c1.x
lrp r2.x, r1.x, c9.w, r0.y
add r0.y, -r2.x, c7.x
cmp r0.y, r0.y, c2.w, c2.y
mov r1.x, c6.x
add r0.z, r1.x, -c56.w
cmp r0.z, r0.z, c2.y, c2.w
mul r0.y, r0.y, r0.z
cmp r0.y, -r0.y, r2.x, c9.w
""".strip().split('\n')

# Noise angle seed into r0.y, literally as each 1.0.4.0 shader family computed it.
NOISE = {
    # deferred lighting: texcoord v0 times (3, 7.138) * screen size
    'v0': ['mov r1.zw, c7', 'mul r0.yz, r1.xzw, c44.xxyw', 'dp2add r0.y, v0, r0.yzzw, c4.x'],
    # forward shaders: (vPos / size) . ((3, 7.138) * size)
    'vPos': ['mul r6.xy, c44.zwzw, vPos', 'mov r6.zw, c7', 'mul r6.zw, r6, c44.xyxy',
             'dp2add r0.y, r6, r6.zwzw, c4.x'],
    # water: ((v0.xy + (1/res.x, -1/res.y)) / v0.z) . ((3, 7.138) * size); RES = currentResolution
    'v0proj': ['rcp r6.y, RES.y', 'mov r6.y, -r6.y', 'rcp r6.x, RES.x', 'add r6.xy, r6, v0',
               'rcp r6.z, v0.z', 'mul r6.xy, r6, r6.z', 'mov r1.zw, c7', 'mul r1.zw, r1, c44.xyxy',
               'dp2add r0.y, r6, r1.zwzw, c4.x'],
}
OLD_REGS = ('r0', 'r1', 'r2', 'r3', 'r4', 'r5', 'r6')


def used_consts(lines):
    out = set()
    for l in lines:
        if l.startswith('def'):
            out.add(int(l.split()[1].rstrip(',')[1:]))
        for m in re.finditer(r'\bc(\d+)\b', l):
            out.add(int(m.group(1)))
        for m in re.finditer(r'c\[a0\.\w \+ (\d+)\]|c\[aL(?:\.\w)? \+ (\d+)\]', l):
            return None  # relative addressing: refuse to pick registers blindly
    return out


def resolve(params, lines, stage, extra_names=()):
    """Map 1.0.4.0 global registers to this program's registers; returns (regmap, new params)."""
    params = list(params)
    by_name = {q[3]: q for q in params}
    taken = set()
    for q in params:
        if q[0] in SIZE:
            taken |= set(range(q[2], q[2] + SIZE[q[0]]))
        elif q[0] in (2, 3, 4):     # float / float2 / float3 (arrays possible): be conservative
            taken |= set(range(q[2], q[2] + 16)) if q[0] == 3 else {q[2]}
    code = used_consts(lines)
    assert code is not None, 'relative constant addressing in program'
    taken |= code
    # registers FusionFix sets directly on the device, never use them
    taken |= set(range(208, 224)) if stage == 'ps' else set(range(227, 239))
    taken |= set(range(186, 194))
    regmap = {}
    for old, (name, row) in sorted(GLOBALS.items()):
        if name not in by_name:
            # engine globals have ONE register for every program (the first declaration wins): add the
            # parameter at FusionFix's register for it, never elsewhere (an earlier version put c48 elsewhere, which broke c44 everywhere)
            size = SIZE[PTYPE[name]]
            base = CANON[name]
            assert all(x not in taken for x in range(base, base + size)), f'{name} register c{base} busy'
            q = (PTYPE[name], 0, base, name)
            params.append(q)
            by_name[name] = q
            taken |= set(range(base, base + size))
        q = by_name[name]
        assert q[0] == PTYPE[name], f'{name} has type {q[0]}'
        assert q[2] == CANON[name], f'{name} declared at c{q[2]}, engine global register is c{CANON[name]}'
        regmap[old] = f'c{q[2] + row}'
    for name in extra_names:
        assert name in by_name, f'{name} not declared'
    return regmap, params


def rename(line, regmap, constmap):
    line = re.sub(r'\br\d+\b', lambda m: regmap.get(m.group(0), m.group(0)), line)
    return re.sub(r'\bc\d+\b', lambda m: constmap.get(m.group(0), m.group(0)), line)


def shadow_regs(params):
    out = set()
    for q in params:
        if q[3] in SHADOW_PARAMS:
            out |= {f'c{r}' for r in range(q[2], q[2] + SIZE.get(q[0], 1))}
    return out


def patch_ps(blob, params, noise):
    c = Code(blob)
    L = c.lines
    text = '\n'.join(L)
    for d in DEFS:
        k = d.split()[1][:-1]
        assert not re.search(rf'\b{k}\b', text), f'{k} already used'

    lrp = [i for i, l in enumerate(L) if re.fullmatch(r'lrp r\d+\.[xyzw], r20\.y, c110\.y, r20\.x', l)]
    assert len(lrp) == 1, 'final lrp not found'
    lrp = lrp[0]
    out = re.match(r'lrp (r\d+\.[xyzw])', L[lrp]).group(1)
    b218 = [i for i, l in enumerate(L) if l.startswith('if_eq -c218.z_abs')]
    b221 = [i for i, l in enumerate(L) if l.startswith('if_eq -c221.x_abs')]
    assert len(b218) == 1 and len(b221) == 1
    r218, r221 = block_range(L, b218[0]), block_range(L, b221[0])
    assert r218[1] < r221[0] < r221[1] < lrp
    pos = transform_inputs(L, None, 'pos')
    nrm = transform_inputs(L, None, 'nrm')
    assert pos and nrm, 'input transforms not found'
    ins, first = max(pos[0], nrm[0]), min(pos[0], nrm[0])
    assert ins < r218[0]
    removed = set(range(r218[0], r218[1] + 1)) | set(range(r221[0], r221[1] + 1))
    kept = [i for i in range(len(L)) if i not in removed]

    # FusionFix's own cascade transforms (pos/nrm chains) read gShadowMatrix; they stay only as
    # inputs we copy from, so find every kept line that reads a shadow global
    # FusionFix's cascade selection before the blocks stays in place as dead code (as in the tested
    # approach-B build). Taint check: nothing derived from a shadow global may reach an output,
    # a texkill or flow control, except through the replaced lrp (which becomes our result).
    sregs = shadow_regs(params)
    taint = set()
    for j in kept:
        line = L[j]
        rd, wt = accesses(line)
        if j == lrp:
            taint -= {tuple(out.split('.'))}
            continue
        bad = bool(rd & taint) or any(r in sregs for r in re.findall(r'\bc\d+\b', line))
        head = line.split(' ')[0]
        dst = line.split(' ')[1].rstrip(',') if ' ' in line else ''
        if bad:
            assert not (dst.startswith('o') or head.startswith(('if', 'break', 'texkill', 'rep', 'loop'))), \
                f'kept line {j} "{line}" passes cascade-derived data on'
            taint |= wt
        else:
            taint -= wt

    def regs_of(lines):
        s = set()
        for l in lines:
            r, w = accesses(l)
            s |= {x[0] for x in r | w}
        return s
    busy = set()
    for j in kept:
        if first <= j <= lrp:
            busy |= regs_of([L[j]])
    # live across the insertion point
    live, killed = set(), set()
    for j in kept:
        if j < first:
            continue
        r, w = accesses(L[j]) if j != lrp else (set(), set())
        live |= {x for x in r if x not in killed}
        killed |= w
    busy |= {x[0] for x in live} | {pos[1], nrm[1]}
    free = [f'r{k}' for k in range(32) if f'r{k}' not in busy]
    assert len(free) >= 7, f'only {len(free)} free temporaries'
    tmap = dict(zip(OLD_REGS, free[:7]))

    # removed blocks must not feed kept code (other than the replaced lrp)
    wr = set()
    for j in range(r218[0], len(L)):
        rd, wt = accesses(L[j])
        if j in removed:
            wr |= wt
            continue
        if j == lrp:
            wr -= {tuple(out.split('.'))}
            continue
        hit = rd & wr
        assert not hit, f'kept line {j} "{L[j]}" reads {sorted(hit)} written only in removed code'
        wr -= wt

    gmap, new_params = resolve(params, L, 'ps', ('currentResolution',) if noise == 'v0proj' else ())
    res = None
    if noise == 'v0proj':
        res = f'c{next(q[2] for q in new_params if q[3] == "currentResolution")}'
    cmap = dict(LITERALS)
    cmap.update(gmap)
    copy_pos = f'mov {tmap["r0"]}.yzw, {pos[1]}.x{"".join(pos[2])}'
    copy_nrm = f'mov {tmap["r3"]}.xyz, {nrm[1]}.{"".join(nrm[2])}{nrm[2][2]}'
    block = []
    for line in OLD_LOOKUP:
        if line.startswith('N '):
            continue
        if line == 'mad r0.y, r0.y, c5.x, c5.y':
            for n in NOISE[noise]:
                block.append(rename(n.replace('RES', 'cRES'), tmap, cmap).replace('cRES', res or 'cRES'))
        block.append(rename(line, tmap, cmap))
    assert not any('cRES' in b for b in block)
    final = f'mov {out}, {tmap["r0"]}.y'

    new = []
    for i, (line, tk) in enumerate(c.items):
        if i in removed:
            continue
        if i == pos[0]:
            new.append((copy_pos, asm(copy_pos)))
        if i == nrm[0]:
            new.append((copy_nrm, asm(copy_nrm)))
        if i == ins:
            new += [(b, asm(b)) for b in block]
        if i == lrp:
            new.append((final, asm(final)))
            continue
        new.append((line, tk))
    j = next(i for i, (l, _) in enumerate(new) if l.startswith('dcl'))
    new[j:j] = [(d, asm(d)) for d in DEFS]
    if noise == 'vPos' and not any(l.startswith('dcl vPos') for l, _ in new):
        raise ValueError('vPos not declared')
    c.items = new
    inserted = [copy_pos, copy_nrm] + block + [final]
    return c.blob(), new_params, dict(pos=pos, nrm=nrm, out=out, temps=tmap, globals=gmap, inserted=inserted,
                                      inserted_at=ins)


# ---------------------------------------------------------------------------------------------
# Vertex shaders that read the sun map per sample (volumetrics, lit particles): 1.0.4.0's sample
# (deferred_lighting vs16 loop body), engine registers.
VS_DEFS = ['def c254, 0.5, 2, 0, 0', 'def c255, 1, -1, 0, 0']


def patch_reader_vs(blob, params):
    c = VCode(blob)
    L = c.lines
    text = '\n'.join(L)
    for k in ('c254', 'c255'):
        assert not re.search(rf'\b{k}\b', text), f'{k} already used'
    by = {q[3]: q for q in params}
    assert by['gShadowMatrix'][0] == 9 and by['gShadowParam0123'][0] == 5
    m0 = by['gShadowMatrix'][2]
    rows = [f'c{m0 + k}' for k in range(4)]
    p0123 = f'c{by["gShadowParam0123"][2]}'
    used = set(re.findall(r'\br(\d+)\b', text))
    free = [f'r{k}' for k in range(32) if str(k) not in used]
    assert len(free) >= 2
    A, B = free[:2]
    samples = []
    i = 0
    R1 = rows[1]
    while i < len(L) - 3:
        m = (re.fullmatch(rf'mul (r\d+)\.(xyz|yzw), ([rv]\d+)\.([xyzw]), {R1}\.(?:xyw|xxyw)', L[i]) or
             re.fullmatch(rf'mul (r\d+)\.(xyz|yzw), {R1}\.(?:xyw|xxyw), ([rv]\d+)\.([xyzw])', L[i]))
        if not m:
            i += 1
            continue
        dst, mask, preg, py = m.group(1), m.group(2), m.group(3), m.group(4)

        def term(line, row):
            return (re.fullmatch(rf'mad {dst}\.{mask}, {preg}\.([xyzw]), {row}\.\w+, {dst}', line) or
                    re.fullmatch(rf'mad {dst}\.{mask}, {row}\.\w+, {preg}\.([xyzw]), {dst}', line))
        n1, n2 = term(L[i + 1], rows[0]), term(L[i + 2], rows[2])
        assert n1 and n2, f'unexpected transform at {i}: {L[i:i + 3]}'
        t = next(k for k in range(i, min(len(L), i + 30)) if re.match(r'texldl (r\d+), \S+, (s\d+)', L[k]))
        tex, smp = re.match(r'texldl (r\d+), \S+, (s\d+)', L[t]).groups()
        d = next(k for k in range(t, min(len(L), t + 6))
                 if re.fullmatch(rf'add (r\d+\.[xyzw]), r\d+\.[xyzw], -{tex}\.x', L[k]))
        R = re.match(r'add (r\d+\.[xyzw]),', L[d]).group(1)
        assert re.match(r'slt ', L[d + 1]), L[d + 1]
        samples.append((i, d, preg, (n1.group(1), py, n2.group(1)), R, smp))
        i = d + 1
    assert samples, 'no sun samples found'

    def old_sample(P, comp, R, smp):
        px, py, pz = comp
        return [f'mul {A}.xyz, {P}.{py}, {rows[1]}', f'mad {A}.xyz, {P}.{px}, {rows[0]}, {A}',
                f'mad {A}.xyz, {P}.{pz}, {rows[2]}, {A}', f'add {A}.xyz, {A}, {rows[3]}',
                f'mul {B}.z, {A}.z, {p0123}.w',
                f'mul {A}.xy, {A}, {p0123}.z',
                f'max {B}.w, {A}.x_abs, {A}.y_abs',
                f'add {B}.w, {B}.w, c254.y',
                f'rcp {B}.w, {B}.w',
                f'mul {A}.xy, {A}, {B}.w',
                f'mad {A}.xy, {A}, c254.x, c254.x',
                f'mad {A}.z, {A}.y, c255.y, c255.x',
                f'mov {A}.w, c255.z',
                f'texldl {A}, {A}.xzww, {smp}',
                f'mad {R}, c254.x, {B}.z, -{A}.x']

    removed = set()
    for (i0, d, *_) in samples:
        removed |= set(range(i0, d + 1))
    for (i0, d, P, comp, R, smp) in samples:
        wr = set()
        for j in range(i0, d + 1):
            wr |= accesses(L[j])[1]
        wr -= {tuple(R.split('.'))}
        for j in range(d + 1, len(L)):
            if j in removed:
                wr -= accesses(L[j])[1]
                continue
            rd, wt = accesses(L[j])
            hit = rd & wr
            assert not hit, f'line {j} "{L[j]}" reads {sorted(hit)} written only in a replaced lookup'
            wr -= wt
            if not wr:
                break
    # kept code must not read changed shadow globals
    sregs = shadow_regs(params)
    for j, l in enumerate(L):
        if j in removed:
            continue
        hit = [r for r in re.findall(r'\bc\d+\b', l) if r in sregs]
        assert not hit, f'kept line {j} "{l}" reads shadow global {hit}'
    new = []
    starts = {s[0]: s for s in samples}
    skip_to = -1
    for j, (line, tk) in enumerate(c.items):
        if j <= skip_to:
            continue
        if j in starts:
            i0, d, P, comp, R, smp = starts[j]
            new += [(x, asm(x)) for x in old_sample(P, comp, R, smp)]
            skip_to = d
            continue
        new.append((line, tk))
    k = next(j for j, (l, _) in enumerate(new) if l.startswith('dcl'))
    new[k:k] = [(x, asm(x)) for x in VS_DEFS]
    c.items = new
    return c.blob(), dict(samples=len(samples), temps=(A, B))
