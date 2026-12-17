"""Replace FusionFix's cascaded sun-shadow lookup with GTA IV 1.0.4.0's warped-map lookup.

The 1.0.4.0 lookup is a literal transplant of deferred_lighting ps1 from 1.0.4.0 (its lines
5-14 and 23-63), with its registers renamed to registers that are free in the target shader
and its constants moved to registers no shader uses:

  c180-c183  sun shadow matrix rows (1.0.4.0 c60-c63)          set every frame by the plugin
  c184       (0, 0, 0.125, -1/512)  (1.0.4.0 gShadowParam0123)  set by the plugin
  c185.x     shadow map size 2560   (1.0.4.0 shadowmap_res)     set by the plugin
  c186-c192  1.0.4.0's literal constants (def)
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d3d9 import parse_fxc, disasm, instructions, tokens  # noqa: E402
from asm9 import asm  # noqa: E402

PER_FRAME = ('c180', 'c181', 'c182', 'c183', 'c184', 'c185')
DEFS = [
    'def c186, -0.25, 1, -1, 0',                              # 1.0.4.0 c0
    'def c187, 0.25, 256, -127.999992, 9.99999975e-06',       # 1.0.4.0 c2
    'def c188, 1.33333337, 9.99999975e-05, 512, 1.52587891e-05',  # 1.0.4.0 c3
    'def c189, 0, 256, 1.89999998, 0.100000001',              # 1.0.4.0 c4
    'def c190, 0.159154937, 0.5, 6.28318548, -3.14159274',    # 1.0.4.0 c5
    'def c191, 0.5, 2, 3, 7.13800001',                        # 1.0.4.0 c6
    'def c192, 0.75, -0.5, 0.5, 1',                           # 1.0.4.0 c9
]
OLD_CONST = {'c0': 'c186', 'c2': 'c187', 'c3': 'c188', 'c4': 'c189', 'c5': 'c190', 'c6': 'c191', 'c9': 'c192',
             'c57': 'c184', 'c60': 'c180', 'c61': 'c181', 'c62': 'c182', 'c63': 'c183', 'c66': 'c185'}

# 1.0.4.0 deferred_lighting ps1, lines 5-14 and 23-63. Inputs: r0.yzw world position, r3.xyz normal.
# Output: r2.x. Lines tagged N are the screen-position noise, replaced per shader family.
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
add r1.y, r1.y, c6.y
rcp r1.y, r1.y
mul r0.yz, r0, r1.y
mad r2.xy, r0.yzzw, c6.x, c6.x
N mov r1.zw, c6
N mul r0.yz, r1.xzw, c44.xxyw
N dp2add r0.y, v0, r0.yzzw, c4.x
mad r0.y, r0.y, c5.x, c5.y
frc r0.y, r0.y
mad r0.y, r0.y, c5.z, c5.w
sincos r4.xy, r0.y
mul r5, r4.yxxy, c0.xxyz
mul r4, r4.yxxy, c9.xxyz
add r2.z, -r2.y, c9.w
rcp r0.y, c66.x
mul r0.y, r0.y, c6.z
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
mov r0.y, c6.x
mad r2, r0.y, -r0.w, r5
cmp r2, r2, c0.y, c0.w
dp4 r0.y, r2, c2.x
lrp r2.x, r1.x, c9.w, r0.y
""".strip().split('\n')

# Noise: angle seed into r0.y from the screen position, as each 1.0.4.0 shader family did.
NOISE = {
    # deferred lighting: texcoord v0 times the screen size (literal 1.0.4.0 code)
    'v0': ['mov r1.zw, c6', 'mul r0.yz, r1.xzw, c44.xxyw', 'dp2add r0.y, v0, r0.yzzw, c4.x'],
    # forward shaders: 1.0.4.0 used (vPos / size) * size = vPos
    'vPos': ['dp2add r0.y, vPos, c6.zwzw, c4.x'],
    # water: (v0.xy + (1/width, -1/height)) / v0.z times the screen size; RES = currentResolution c66
    'v0proj': ['rcp r1.z, RES.x', 'rcp r1.w, RES.y', 'add r1.z, v0.x, r1.z', 'add r1.w, v0.y, -r1.w',
               'rcp r6.x, v0.z', 'mul r1.zw, r1, r6.x', 'mul r6.xy, c6.zwzw, c44.xyxy',
               'mul r1.zw, r1, r6.xyxy', 'add r0.y, r1.z, r1.w'],
}

OLD_REGS = ('r0', 'r1', 'r2', 'r3', 'r4', 'r5', 'r6')
REG = re.compile(r'\b(r\d+)(?:\.([xyzw]+))?')


class Code:
    def __init__(self, blob):
        toks = tokens(blob)
        ins = list(instructions(blob))
        self.header = toks[:ins[0][0]]
        text = [l.strip() for l in disasm(blob, 'ps')[1:]]
        self.items = [(line, [tok] + list(p)) for (_, tok, p), line in zip(ins, text)]
        end = ins[-1][0] + 1 + len(ins[-1][2])
        self.footer = toks[end:]
        assert self.footer == [0x0000ffff]

    @property
    def lines(self):
        return [l for l, _ in self.items]

    def blob(self):
        t = list(self.header)
        for _, tk in self.items:
            t += tk
        t += self.footer
        return struct.pack(f'<{len(t)}I', *t)


def dst_src(line):
    """(dest register, dest mask, [(src register, swizzle-for-each-dest-component)]) for plain ALU lines."""
    head, _, rest = line.partition(' ')
    args = [a.strip() for a in rest.split(',')] if rest.strip() else []
    return head, args


def comps_read(arg, mask, op):
    """Registers/components read by one source operand, given the destination mask."""
    m = re.match(r'-?(r\d+|v\d+|vPos)(?:_abs)?(?:\.([xyzw]+))?(?:_abs)?', arg)
    if not m:
        return None, set()
    reg, sw = m.group(1), (m.group(2) or 'xyzw')
    sw = sw + sw[-1] * (4 - len(sw))
    if op in ('dp3',):
        used = {0, 1, 2}
    elif op in ('dp4', 'texld', 'texldl', 'texldb', 'texldp', 'texkill'):
        used = {0, 1, 2, 3}
    elif op == 'dp2add':
        used = {0, 1}
    elif op in ('nrm',):
        used = {0, 1, 2}
    elif op in ('rcp', 'rsq', 'log', 'exp', 'sincos', 'pow'):
        used = {0}           # scalar ops read one component (the swizzle's first)
    elif op.startswith('if') or op.startswith('break') or op == 'cmp' and not mask:
        used = {0}
    else:
        used = {'xyzw'.index(c) for c in (mask or 'xyzw')}
    return reg, {sw[i] for i in used}


def accesses(line):
    """(reads, writes): sets of (register, component) for temporaries r#."""
    head, args = dst_src(line)
    op = head.split('_')[0]
    reads, writes = set(), set()
    if not args or op in ('def', 'dcl'):
        return reads, writes
    no_dest = op in ('if', 'else', 'endif', 'rep', 'endrep', 'break', 'breakp', 'texkill', 'loop', 'endloop')
    srcs = args if no_dest else args[1:]
    mask = ''
    if not no_dest:
        d = re.match(r'(r\d+|oC\d+|oDepth|o\w+)(?:\.([xyzw]+))?', args[0])
        if d and d.group(1).startswith('r'):
            mask = d.group(2) or 'xyzw'
            writes = {(d.group(1), c) for c in mask}
        elif d:
            mask = d.group(2) or 'xyzw'
    if op == 'sincos':
        mask_for_read = 'x'
    else:
        mask_for_read = mask
    for a in srcs:
        reg, comps = comps_read(a, mask_for_read, op)
        if reg and reg.startswith('r'):
            reads |= {(reg, c) for c in comps}
    return reads, writes


def rename(line, regmap, constmap):
    def r(m):
        name = m.group(0)
        return regmap.get(name, name)
    line = re.sub(r'\br\d+\b', r, line)
    line = re.sub(r'\bc\d+\b', lambda m: constmap.get(m.group(0), m.group(0)), line)
    return line


def block_range(lines, start):
    depth = 0
    for i in range(start, len(lines)):
        h = lines[i].split(' ')[0]
        if h.startswith('if'):
            depth += 1
        elif h == 'endif':
            depth -= 1
            if depth == 0:
                return start, i
    raise ValueError('unterminated if')


def transform_inputs(lines, row_regs, kind):
    """Find a mul/mad/mad chain reading rows c60/c61/c62 (.xyw); return (start index, register, (x, y, z) components).
    The chain's three lines may have other lines between them (FusionFix's newer builds compute a depth alongside,
    in another register), as long as those lines do not write the chain's register."""
    def next_mad(j0, reg, mask):
        for j in range(j0, min(j0 + 4, len(lines))):
            n = re.fullmatch(rf'mad {reg}\.{mask}, (.+), (.+), {reg}', lines[j])
            if n:
                return j, n
            w = re.match(r'\w+ (r\d+)', lines[j])
            if w and w.group(1) == reg:
                return None
        return None
    for i in range(len(lines) - 2):
        m = re.fullmatch(r'mul (r\d+)\.(\w+), (.+), (.+)', lines[i])
        if not m:
            continue
        a, b = m.group(3), m.group(4)
        if not (re.fullmatch(r'c61\.\w+', a) or re.fullmatch(r'c61\.\w+', b)):
            continue
        y = b if a.startswith('c61') else a
        f1 = next_mad(i + 1, m.group(1), m.group(2))
        f2 = next_mad(f1[0] + 1, m.group(1), m.group(2)) if f1 else None
        if not (f1 and f2):
            continue
        n1, n2 = f1[1], f2[1]
        x = n1.group(2) if n1.group(1).startswith('c60') else n1.group(1)
        z = n2.group(2) if n2.group(1).startswith('c62') else n2.group(1)
        if not (n1.group(1).startswith('c60') or n1.group(2).startswith('c60')):
            continue
        # FusionFix always transforms the normal into r22; the position chain is the other one
        if (kind == 'nrm') != (m.group(1) == 'r22'):
            continue
        regs = {re.match(r'(-?)([rv]\d+)\.([xyzw])$', s).group(2) for s in (x, y, z)}
        if len(regs) != 1 or any(s.startswith('-') for s in (x, y, z)):
            raise ValueError(f'unexpected {kind} transform operands {x} {y} {z}')
        comp = tuple(s.split('.')[1] for s in (x, y, z))
        return i, regs.pop(), comp
    return None


def patch_ps(blob, noise):
    c = Code(blob)
    L = c.lines
    text = '\n'.join(L)
    for k in PER_FRAME + tuple(d.split()[1][:-1] for d in DEFS):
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
    # each input is copied at its own transform; the lookup runs once both are copied
    ins = max(pos[0], nrm[0])
    first = min(pos[0], nrm[0])
    assert ins < r218[0]

    removed = set(range(r218[0], r218[1] + 1)) | set(range(r221[0], r221[1] + 1))
    kept = [i for i in range(len(L)) if i not in removed]

    # registers that kept code touches between the insertion point and the lrp, or that are live at ins
    def live_after(i0):
        live, killed = set(), set()
        for j in kept:
            if j < i0:
                continue
            r, w = accesses(L[j]) if j != lrp else (set(), set())
            live |= {x for x in r if x not in killed}
            killed |= w
        return {x[0] for x in live}
    touched = set()
    for j in kept:
        if first <= j <= lrp:
            rr, ww = accesses(L[j])
            touched |= {x[0] for x in rr | ww}
    busy = live_after(first) | touched | {pos[1], nrm[1]}
    free = [f'r{k}' for k in range(32) if f'r{k}' not in busy]
    assert len(free) >= 7, f'only {len(free)} free temporaries'
    regmap = dict(zip(OLD_REGS, free[:7]))

    # removed blocks must not feed kept code (other than the replaced lrp)
    wr = set()
    for j in range(r218[0], len(L)):
        rd, wt = accesses(L[j])
        if j in removed:
            wr |= wt
            continue
        if j == lrp:
            wr -= {(out.split('.')[0], out.split('.')[1])}
            continue
        hit = rd & wr
        assert not hit, f'kept line {j} "{L[j]}" reads {sorted(hit)} written only in removed code'
        wr -= wt

    T = regmap
    copy_pos = f'mov {T["r0"]}.yzw, {pos[1]}.x{"".join(pos[2])}'
    copy_nrm = f'mov {T["r3"]}.xyz, {nrm[1]}.{"".join(nrm[2])}{nrm[2][2]}'
    block = []
    for line in OLD_LOOKUP:
        if line.startswith('N '):
            continue
        if line.startswith('mad r0.y, r0.y, c5.x, c5.y'):
            block += [rename(n, regmap, OLD_CONST).replace('RES', 'c66') for n in NOISE[noise]]
        block.append(rename(line, regmap, OLD_CONST))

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
            m = f'mov {out}, {T["r2"]}.x'
            new.append((m, asm(m)))
            continue
        new.append((line, tk))
    # constants before the first dcl, keeping FusionFix's marker def first
    j = next(i for i, (l, _) in enumerate(new) if l.startswith('dcl'))
    new[j:j] = [(d, asm(d)) for d in DEFS]
    if noise in ('vPos',) and not any(l.startswith('dcl vPos') for l, _ in new):
        raise ValueError('vPos not declared')
    c.items = new
    inserted = [copy_pos, copy_nrm] + block + [f'mov {out}, {T["r2"]}.x']
    return c.blob(), dict(pos=pos, nrm=nrm, out=out, temps=regmap, inserted_at=ins, inserted=inserted)


def noise_kind(lines):
    i = next(k for k, l in enumerate(lines) if l.startswith('if_eq -c221.x_abs'))
    j = next(k for k in range(i, len(lines)) if lines[k].startswith('sincos'))
    pre = ' '.join(lines[i + 1:j])
    if 'vPos' in pre:
        return 'vPos'
    if 'rcp' in pre and 'v0.z' in pre:
        return 'v0proj'
    if 'v0' in pre and 'c44' in pre:
        return 'v0'
    raise ValueError('unknown noise source: ' + pre)


# ---------------------------------------------------------------------------------------------
# Sun shadow casters (vertex shaders): 1.0.4.0's warped projection (shadowZDir mode 1)
#   c248-c251  sun shadow matrix rows / translation      set by the plugin
#   c252       (0, 0, 0.125, -1/512)                      set by the plugin
#   c253       current section direction (dx, dy, 0, 0)   set by the plugin for each section
#   c254       (0.5, 2, 0, 0)                             def
VS_DEF = 'def c254, 0.5, 2, 0, 0'


class VCode(Code):
    def __init__(self, blob):
        toks = tokens(blob)
        ins = list(instructions(blob))
        self.header = toks[:ins[0][0]]
        text = [l.strip() for l in disasm(blob, 'vs')[1:]]
        self.items = [(line, [tok] + list(p)) for (_, tok, p), line in zip(ins, text)]
        end = ins[-1][0] + 1 + len(ins[-1][2])
        self.footer = toks[end:]
        assert self.footer == [0x0000ffff]


def caster_chain(L):
    """Index and world-position register of the cascade transform mul/mad/mad/add with c60-c63 (full 4-vectors)."""
    hits = []
    for i in range(len(L) - 3):
        m = re.fullmatch(r'mul (r\d+), (r\d+)\.y, c61', L[i])
        if not m:
            continue
        t, w = m.group(1), m.group(2)
        a = re.fullmatch(rf'mad {t}, {w}\.x, c60, {t}', L[i + 1])
        b = re.fullmatch(rf'mad (r\d+), {w}\.z, c62, {t}', L[i + 2])
        if a and b and re.fullmatch(rf'add {b.group(1)}, {b.group(1)}, c63', L[i + 3]):
            hits.append((i, w))
    return hits


def patch_caster_vs(blob):
    c = VCode(blob)
    L = c.lines
    text = '\n'.join(L)
    for k in ('c248', 'c249', 'c250', 'c251', 'c252', 'c253', 'c254'):
        assert not re.search(rf'\b{k}\b', text), f'{k} already used'
    chains = caster_chain(L)
    assert len(chains) == 1, f'{len(chains)} cascade transforms'
    i, w = chains[0]
    o0 = [j for j, l in enumerate(L) if re.match(r'\w+ o0(\.\w+)?,', l)]
    assert o0 and min(o0) > i + 3, 'position output not after the transform'
    used = set(re.findall(r'\br(\d+)\b', text))
    free = [f'r{k}' for k in range(32) if str(k) not in used]
    assert len(free) >= 2
    T, U = free[:2]
    warp = [f'mul {T}.xyz, {w}.y, c249', f'mad {T}.xyz, {w}.x, c248, {T}', f'mad {T}.xyz, {w}.z, c250, {T}',
            f'add {T}.xyz, {T}, c251',
            f'mul {U}.z, {T}.z, c252.w', f'mov {T}.w, c254.x', f'mov {U}.xy, c252.z',
            f'mul {U}.xyz, {T}.xyw, {U}', f'max {U}.w, {U}.z, c254.z',
            f'mul {T}.xy, {U}, c253', f'add {T}.x, {T}.y, {T}.x', f'add {T}.x, {T}.x, c254.y']
    final = [f'mov o0.xy, {U}', f'mov o0.z, {U}.w', f'mov o0.w, {T}.x']
    new = []
    for j, (line, tk) in enumerate(c.items):
        if j == i:
            new += [(x, asm(x)) for x in warp]
        if j in o0:
            continue
        new.append((line, tk))
    new += [(x, asm(x)) for x in final]
    k = next(j for j, (l, _) in enumerate(new) if l.startswith('dcl'))
    new.insert(k, (VS_DEF, asm(VS_DEF)))
    c.items = new
    return c.blob(), dict(world=w, temps=(T, U), removed=[L[j] for j in o0])


# ---------------------------------------------------------------------------------------------
# Vertex shaders that read the sun map per sample (volumetrics, lit particles)
VS_DEF2 = 'def c255, 1, -1, 0, 0'


def vs_accesses(line):
    return accesses(line)


def patch_reader_vs(blob):
    c = VCode(blob)
    L = c.lines
    text = '\n'.join(L)
    for k in ('c248', 'c249', 'c250', 'c251', 'c252', 'c254', 'c255'):
        assert not re.search(rf'\b{k}\b', text), f'{k} already used'
    used = set(re.findall(r'\br(\d+)\b', text))
    free = [f'r{k}' for k in range(32) if str(k) not in used]
    assert len(free) >= 2
    A, B = free[:2]
    samples = []
    i = 0
    while i < len(L) - 3:
        m = (re.fullmatch(r'mul (r\d+)\.(xyz|yzw), ([rv]\d+)\.([xyzw]), c61\.(?:xyw|xxyw)', L[i]) or
             re.fullmatch(r'mul (r\d+)\.(xyz|yzw), c61\.(?:xyw|xxyw), ([rv]\d+)\.([xyzw])', L[i]))
        if not m:
            i += 1; continue
        dst, mask, preg, py = m.group(1), m.group(2), m.group(3), m.group(4)
        def term(line, row):
            a = (re.fullmatch(rf'mad {dst}\.{mask}, {preg}\.([xyzw]), {row}\.\w+, {dst}', line) or
                 re.fullmatch(rf'mad {dst}\.{mask}, {row}\.\w+, {preg}\.([xyzw]), {dst}', line))
            return a
        n1, n2 = term(L[i + 1], 'c60'), term(L[i + 2], 'c62')
        assert n1 and n2, f'unexpected transform at {i}: {L[i:i + 3]}'
        # find the texldl from s3 and the depth difference that follows it
        t = next(k for k in range(i, min(len(L), i + 30)) if re.match(r'texldl (r\d+), \S+, (s\d+)', L[k]))
        tex, smp = re.match(r'texldl (r\d+), \S+, (s\d+)', L[t]).groups()
        d = next(k for k in range(t, min(len(L), t + 6)) if re.fullmatch(rf'add (r\d+\.[xyzw]), r\d+\.[xyzw], -{tex}\.x', L[k]))
        R = re.match(r'add (r\d+\.[xyzw]),', L[d]).group(1)
        assert re.match(r'slt ', L[d + 1]), L[d + 1]
        samples.append((i, d, preg, (n1.group(1), py, n2.group(1)), R, smp))
        i = d + 1
    assert samples, 'no sun samples found'

    def old_sample(P, comp, R, smp):
        px, py, pz = comp
        return [f'mul {A}.xyz, {P}.{py}, c249', f'mad {A}.xyz, {P}.{px}, c248, {A}', f'mad {A}.xyz, {P}.{pz}, c250, {A}',
                f'add {A}.xyz, {A}, c251',
                f'mul {B}.z, {A}.z, c252.w',
                f'mul {A}.xy, {A}, c252.z',
                f'max {B}.w, {A}.x_abs, {A}.y_abs',
                f'add {B}.w, {B}.w, c254.y',
                f'rcp {B}.w, {B}.w',
                f'mul {A}.xy, {A}, {B}.w',
                f'mad {A}.xy, {A}, c254.x, c254.x',
                f'mad {A}.z, {A}.y, c255.y, c255.x',
                f'mov {A}.w, c255.z',
                f'texldl {A}, {A}.xzww, {smp}',
                f'mad {R}, c254.x, {B}.z, -{A}.x']

    # removed FusionFix lines must not feed later code (other than through R)
    removed = set()
    for (i0, d, *_ ) in samples:
        removed |= set(range(i0, d + 1))
    for (i0, d, P, comp, R, smp) in samples:
        wr = set()
        for j in range(i0, d + 1):
            wr |= accesses(L[j])[1]
        wr -= {(R.split('.')[0], R.split('.')[1])}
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
    new[k:k] = [(VS_DEF, asm(VS_DEF)), (VS_DEF2, asm(VS_DEF2))]
    c.items = new
    return c.blob(), dict(samples=len(samples), temps=(A, B))
