#!/usr/bin/env python3
"""Port GTA IV 1.0.4.0 lamp / streetlight shadowing into FusionFix's deferred_lighting.fxc.

Usage: python patch_shadows.py <FusionFix deferred_lighting.fxc> <output.fxc>

For the three shadowed local-light shaders (ps 14 spot/point, 15 volume-less, 17 textured)
the shadow lookup is replaced with the exact 1.0.4.0 math:
  * 4-tap rotated filter with 1.0.4.0's fixed tap offsets and tap clamping
  * 1.0.4.0 paraboloid mapping (0.5 / -0.5 scale, 0.501953125 centre)
  * 1.0.4.0 fixed 0.1 normal offset
and ps 14 gets the 1.0.4.0 ambient occlusion curve back, with FusionFix's kept beside it: register c199.x,
which the mod sets for every shadowed light (lamps.c), picks 1.0.4.0's (0) or FusionFix's (1, the mod's
ShadowLightOcclusionFix option).
Everything else (G-buffer decoding, log depth, atlas placement, FusionFix markers) is kept.
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d3d9 import parse_fxc, instructions, disasm, tokens  # noqa: E402
from asm9 import asm  # noqa: E402

LOCAL_LIGHTS = (14, 15, 17)
SCRATCH = ('r12', 'r13', 'r14', 'r15', 'r16', 'r17')
NEW_CONSTS = ('c100', 'c101', 'c102', 'c103', 'c104', 'c105')
# .x: 0 = 1.0.4.0's ambient occlusion curve, 1 = FusionFix's. No shader of the game, FusionFix or the mod reads c199
# from the device (build_stipple.py's programs define a c199 of their own, which stays inside them).
OCCLUSION_SWITCH = 'c199'

DEFS = [
    'def c100, 3, 4.27199984, 0, 0',                                   # per-pixel noise
    'def c101, 0.159154937, 0.5, 6.28318548, -3.14159274',             # wrap angle to [-pi, pi]
    'def c102, 0.0078125, -0.0078125, 0.005859375, 0.999511719',       # taps 1-2, upper clamp
    'def c103, -0.00390625, 0.00390625, -0.001953125, 0.00048828125',  # taps 3-4, lower clamp
    'def c104, 0.100000001, 1, 0, 0.25',                               # normal offset, lit, unlit, weight
    'def c105, 0.5, 0.501953125, 0, 0',                                # AO curve, paraboloid centre
]


class Code:
    """One pixel shader as an editable list of (text, tokens)."""

    def __init__(self, blob):
        toks = tokens(blob)
        ins = list(instructions(blob))
        self.header = toks[:ins[0][0]]
        text = [line.strip() for line in disasm(blob, 'ps')[1:]]
        assert len(text) == len(ins)
        self.items = [(line, [tok] + list(p)) for (_, tok, p), line in zip(ins, text)]
        end = ins[-1][0] + 1 + len(ins[-1][2])
        self.footer = toks[end:]
        assert self.footer == [0x0000ffff], 'unexpected data after the shader'

    @property
    def lines(self):
        return [line for line, _ in self.items]

    def find_all(self, pattern):
        return [i for i, line in enumerate(self.lines) if re.fullmatch(pattern, line)]

    def find_one(self, pattern):
        hits = self.find_all(pattern)
        if len(hits) != 1:
            raise ValueError(f'expected one match for {pattern!r}, found {len(hits)}')
        return hits[0]

    def block(self, start):
        depth, middle = 0, None
        for i in range(start, len(self.items)):
            head = self.lines[i].split(' ')[0]
            if head.startswith('if'):
                depth += 1
            elif head == 'else' and depth == 1:
                middle = i
            elif head == 'endif':
                depth -= 1
                if depth == 0:
                    return start, middle, i
        raise ValueError('unterminated if block')

    def const(self, name):
        for line in self.lines:
            if line.startswith(f'def {name},'):
                return [float(v) for v in line.split(',')[1:]]
        raise ValueError(f'{name} is not defined')

    def replace(self, start, stop, lines):
        self.items[start:stop] = [(line, asm(line)) for line in lines]

    def blob(self):
        toks = list(self.header)
        for _, t in self.items:
            toks += t
        toks += self.footer
        return struct.pack(f'<{len(toks)}I', *toks)


def reg(operand):
    return re.match(r'-?(r\d+)', operand).group(1)


def kernel(uv, hemi, dist, out):
    """1.0.4.0's rotated 4-tap lookup. uv: register holding the paraboloid UV in .xy."""
    code = [
        'dp2add r12.x, vPos, c100, c100.z',
        'mad r12.x, r12.x, c101.x, c101.y',
        'frc r12.x, r12.x',
        'mad r12.x, r12.x, c101.z, c101.w',
        'sincos r13.xy, r12.x',
        f'mad r14, r13.xyyx, c102.xyzz, {uv}.xyxy',
        f'mad r15, r13.xyyx, c103.xyzz, {uv}.xyxy',
        'max r14, r14, c103.w', 'min r14, r14, c102.w',
        'max r15, r15, c103.w', 'min r15, r15, c102.w',
        'mad r14, r14, c77.w, c77.xyxy',
        'mad r15, r15, c77.w, c77.xyxy',
    ]
    for ch, coord in zip('xyzw', ('r14', 'r14.zwzw', 'r15', 'r15.zwzw')):
        code += [f'texld r16, {coord}, s14', f'dp2add r17.{ch}, r16, {hemi}, c104.z']
    code += [f'mad r17, {dist}, c66.w, r17', 'cmp r17, r17, c104.y, c104.z', f'dp4 {out}, r17, c104.w']
    return code


def strip_perspective(c):
    """FusionFix's newer (dev) builds add to the shadowed local lights its perspective shadows and its shadow fade,
    both for its own night-shadow slots (c205 = (fade, perspective), set per light): r26 keeps the light-space
    position, a block under "if c205.y > 0" maps it with a perspective projection instead of the paraboloid, and
    after the filter the shadow is faded by max(r27.z, c205.x). The 1.0.4.0 lamp shadows are 1.0.4.0's paraboloid
    maps without either, so these lines are taken out (each one as expected, or nothing is changed); what is left
    is the 5.1.2 program. Returns the number of lines taken out (0 for 5.1.2 programs)."""
    L = c.lines
    if not any(l.startswith('def c202, 5, -4, 1, 0') for l in L):
        assert not any(re.search(r'\bc205\b', l) for l in L), 'c205 without the perspective lines'
        return 0
    drop = [i for i, l in enumerate(L) if l == 'def c202, 5, -4, 1, 0']
    keep_pos = [i for i, l in enumerate(L) if re.fullmatch(r'mov r26\.xyz, r\d+\.xyz', l)]
    assert len(drop) == 1 and len(keep_pos) == 1
    drop += keep_pos
    i = c.find_one(r'mov r27\.z, c110\.w')
    assert L[i + 1] == 'mov r27.y, c205.y' and L[i + 2] == 'if_lt c110.w, r27.y'
    start, middle, stop = c.block(i + 2)
    assert middle is None
    drop += list(range(i, stop + 1))
    j = c.find_one(r'max r27\.w, r27\.z, c205\.x')
    m0 = re.fullmatch(r'add r19\.w, c110\.y, -(r\d+\.[xyzw])', L[j - 1])
    assert m0 and L[j + 1] == f'mad {m0.group(1)}, r19.w, r27.w, {m0.group(1)}'
    drop += [j - 1, j, j + 1]
    c.items = [it for k, it in enumerate(c.items) if k not in set(drop)]
    rest = '\n'.join(c.lines)
    for r in ('c202', 'c205', 'r26', 'r27', 'r28'):
        assert not re.search(rf'\b{r}\b', rest), f'{r} still used'
    return len(set(drop))


def patch_local(blob, index):
    c = Code(blob)
    stripped = strip_perspective(c)
    text = '\n'.join(c.lines)
    for r in SCRATCH:
        assert not re.search(rf'\b{r}\b', text), f'{r} already used'
    for k in NEW_CONSTS:
        assert not re.search(rf'\b{k}\b', text), f'{k} already used'

    # The filter block FusionFix switches on c221.x
    start, middle, stop = c.block(c.find_one(r'if_eq -c221\.x_abs, c221\.x_abs'))
    then = c.lines[start + 1:middle]
    out = re.fullmatch(r'dp4 (r\d+\.[xyzw]), r\d+, c\d+\.\w', then[-1]).group(1)
    dists = {re.fullmatch(r'mad r\d+, (r\d+\.[xyzw]), c66\.w, r\d+', l).group(1)
             for l in then if re.fullmatch(r'mad r\d+, r\d+\.[xyzw], c66\.w, r\d+', l)}
    hemis = {l.split(', ')[2] for l in then if l.startswith('dp2add ') and ', vPos' not in l}
    uvs = {reg(l.split(', ')[3]) for l in then if l.startswith('mad_sat ') and len(l.split(', ')) == 4}
    assert len(dists) == len(hemis) == len(uvs) == 1, (dists, hemis, uvs)
    dist, hemi, uv = dists.pop(), hemis.pop(), uvs.pop()

    # Paraboloid mapping right before the block: uv.xy = uv.xy * (0.5, -0.5) + 0.5
    def comps(operand):
        name, _, sw = operand.partition('.')
        sw = (sw or 'xyzw') + (sw or 'xyzw')[-1] * 4
        v = c.const(name)
        return [v['xyzw'.index(ch)] for ch in sw[:4]]
    m = []
    for i in range(start):
        mm = re.fullmatch(rf'mad {uv}\.xy, {uv}, (c\d+(?:\.\w+)?), (c\d+\.[xyzw])', c.lines[i])
        if mm and comps(mm.group(1))[:2] == [0.5, -0.5] and comps(mm.group(2))[0] == 0.5:
            m.append((i, mm.group(1)))
    assert len(m) == 1, f'paraboloid mapping not found ({len(m)})'
    c.replace(m[0][0], m[0][0] + 1, [f'mad {uv}.xy, {uv}, {m[0][1]}, c105.y'])

    # The filter itself
    c.replace(start, stop + 1, kernel(uv, hemi, dist, out))

    # Normal offset: FusionFix scales c77.z by 17.0667; 1.0.4.0 used a fixed 0.1
    i = c.find_one(r'mov r20\.x, c77\.z')
    assert re.fullmatch(r'mul r20\.xy, r20\.x, c\d+\.xy', c.lines[i + 1])
    off = c.lines[i + 2]
    assert re.fullmatch(r'mad r\d+\.xyz, r\d+, r20\.x, r\d+', off), off
    c.replace(i, i + 3, [off.replace('r20.x', 'c104.x')])
    assert not re.search(r'\br20\b', '\n'.join(c.lines)), 'r20 still referenced'

    # Ambient occlusion (ps 14): FusionFix dims a shadowed light like an unshadowed one, by sat(ao + 0.5); 1.0.4.0
    # dims it by sat(ao*ao*0.5 + ao), which leaves next to nothing where the baked occlusion is strong (tunnels).
    # 1.0.4.0's is worked out as before, FusionFix's line is kept (into r12, free after the filter), and the switch
    # picks one: "cmp" passes 1.0.4.0's value through untouched when the switch is 0.
    if index == 14:
        i = c.find_one(r'add_sat r\d+\.[xyzw], r\d+\.[xyzw], c\d+\.[xyzw]')
        dst_, src_, kk = re.fullmatch(r'add_sat (r\d+\.[xyzw]), (r\d+\.[xyzw]), (c\d+\.[xyzw])', c.lines[i]).groups()
        name, comp = kk.split('.')
        assert c.const(name)['xyzw'.index(comp)] == 0.5
        assert not re.search(rf'\b{OCCLUSION_SWITCH}\b', '\n'.join(c.lines)), f'{OCCLUSION_SWITCH} already used'
        c.replace(i, i + 1, [f'mul {dst_}, {src_}, {src_}', f'mad_sat {dst_}, {dst_}, c105.x, {src_}',
                             f'add_sat r12.x, {src_}, {kk}',
                             f'cmp {dst_}, -{OCCLUSION_SWITCH}.x, {dst_}, r12.x'])

    # Constants go after the existing defs (FusionFix's c219 marker stays first)
    j = next(i for i, l in enumerate(c.lines) if l.startswith('dcl'))
    c.replace(j, j, DEFS)
    return c.blob(), dict(uv=uv, hemi=hemi, dist=dist, out=out, stripped=stripped)


def rebuild(data, new_code):
    """Swap pixel-shader bytecode inside the rgxa container, keeping everything else."""
    shaders, _ = parse_fxc(data)
    out, pos = bytearray(), 0
    for s in shaders:
        if not s.code:
            continue
        at = data.index(s.code, pos)
        if s.stage == 'ps' and s.index in new_code:
            code = new_code[s.index]
            assert data[at - 4:at] == struct.pack('<HH', len(s.code), len(s.code))
            assert len(code) < 0x10000
            out += data[pos:at - 4] + struct.pack('<HH', len(code), len(code)) + code
        else:
            out += data[pos:at + len(s.code)]
        pos = at + len(s.code)
    out += data[pos:]
    return bytes(out)


def patch(data):
    shaders, _ = parse_fxc(data)
    ps = {s.index: s for s in shaders if s.stage == 'ps'}
    new, found = {}, {}
    for i in LOCAL_LIGHTS:
        names = {p[3] for p in ps[i].params}
        assert {'gShadowZSamplerCache', 'dShadowOffsetScale', 'dShadowParam0123'} <= names, f'ps{i} is not a shadowed light'
        new[i], found[i] = patch_local(ps[i].code, i)
    return rebuild(data, new), found


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    source = open(sys.argv[1], 'rb').read()
    try:
        result, found = patch(source)
    except (AssertionError, ValueError, KeyError, AttributeError) as error:
        sys.exit(f'Not patched: this file does not match the expected FusionFix shader layout ({error})')
    open(sys.argv[2], 'wb').write(result)
    for i, regs in found.items():
        print(f'ps{i}: {regs}')
    print(f'Wrote {sys.argv[2]} ({len(source)} -> {len(result)} bytes)')
