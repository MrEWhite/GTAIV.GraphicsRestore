"""Build the MSAA feature's alpha-to-mask into FusionFix's material shaders (or the Stipple / Shadows folders' versions
of them): the Xbox 360's alpha-to-mask for the G-buffer draws it uses it on, switched on by the mod (c138).

Usage: python build_a2m.py <1.2.0.59 shader folder> <source shader folder> <output folder> [files...]

The 360 draws its alpha-tested and fading G-buffer draws with alpha-to-mask into its 2x MSAA G-buffer: the pixel's
RT0 alpha (oC0.w: the texture's alpha x the vertex colour's alpha x the fade, globalScalars.x - the value 1.2.0.59's
programs write to oC0.w) covers sample s when  alpha >= (s + 1) / 2 - o / 8,  o the 2x2 dither offset of the pixel
(RB_COLORCONTROL offsets 0x87: o = 3, 1, 0, 2 for (x, y) parity (0,0), (1,0), (0,1), (1,1)); no other cut (the
360's alpha test is off for those draws). The mod draws each such draw twice, one sample each (D3DRS_MULTISAMPLEMASK)
with c138 = (1, base, h, 0), base 0.5 for sample 0 and 1.0 for sample 1, and c138 = 0 for every other draw; h is
0.5 for the 360's dither per screen pixel, or less for a dither cell the size of a 720p pixel (the parity is then
that of floor(pixel * 2h): frc(pixel * h) is below 0.5 or not).

For every program of a deferred technique (deferred_draw, deferred_drawskinned, deferredbs_*: the G-buffer's), the
program gets, where its own computation holds the 360's alpha (found as the same computation, symb.py), on its top
level path:
    if_ne c138.x, 0:  alpha + o / 8 - base,  texkill
and each of its own cuts that is not FusionFix's log-depth clip (c209) - FusionFix's alpha cuts and dithers, and the
Stipple folder's stipple - is switched off with c138:  texkill X  becomes  cmp t, -c138.x, X, 0  texkill t.
Trees (gta_trees ps1, the 360's tree shader 2F49D706): the 360's tree alpha is sat(4 * texture alpha) x fade, and its
colour the maximum of the texture at the pixel and 4 neighbours 1/64 away in u and v (it spreads the leaves' colour
over their transparent edges): with c138 on, oC0.xyz is that (only with alpha-to-mask on; oC0.w is not written in
those draws). FusionFix's Tree Alpha option (c221.w, m: PC 0.625, PC+ 1, Console 4, or its OverrideTreeAlpha) keeps
a leaf where sat(m * texture alpha) >= 0.3125, i.e. where the texture alpha is at least 0.3125 / m; at Console that is
0.078125. With alpha-to-mask the 360's ramp is moved by as much as FusionFix moves that cut:
    sat(4 * texture alpha - s) x fade,  s = 4 * (0.3125 / m - 0.078125) = 1.25 / m - 0.3125
for m below 4. From m = 4 (Console) up it is the 360's sat(4 * texture alpha) x fade itself, chosen by a compare: so
Console is the 360's to the bit whatever the GPU's reciprocal gives, and a larger m (only OverrideTreeAlpha can set
one) never moves the ramp the other way, where s below -0.125 would let the dither cover fully transparent texels,
which FusionFix cuts at any m. With c138 off (AlphaToMask = 0, or MSAA off) the program is FusionFix's own, the
option as FusionFix has it.
Checked for every program, symbolically (symb.py, exact): with c138 = 0 the program cuts and outputs exactly what the
source program does; with c138 on (base 0.5 and 1.0) it outputs the same (trees: oC0.xyz the 360's) and cuts what the
source program does without the switched cuts plus the alpha-to-mask cut, the expected operations on the 360's alpha.
New registers: temps unused by the program; c125 = (0, 0.5, 4, 3), c126 = (8, 2, 0.125, 4), c127 = (1/64, -1/64,
0, 0) defined in the program (no shader of the game or FusionFix uses c125-c127 or c138); c138 from the device. The
trees' c127.w is 0.3125, and they also read FusionFix's c221.w, which its own tree program reads in the same draws.
"""
import glob
import os
import struct
import sys

sys.setrecursionlimit(20000)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import symb  # noqa: E402
from symb import NODES, node, f32  # noqa: E402
from d3d9 import parse_fxc, parse_techniques, disasm  # noqa: E402
from asm9 import asm  # noqa: E402
import sunpatch  # noqa: E402
import wd_transplant  # noqa: E402
from build_stipple import source_for, operand_for, free_temps, kill_set, outputs, is_zero_vec  # noqa: E402

SW = 'c138'
DEFS = ('def c125, 0, 0.5, 4, 3', 'def c126, 8, 2, 0.125, 4', 'def c127, 0.015625, -0.015625, 0, 0')
OUR_DEFS = {'c125': (0, f32(0.5), f32(4.0), f32(3.0)), 'c126': (f32(8.0), f32(2.0), f32(0.125), f32(4.0)),
            'c127': (f32(0.015625), f32(-0.015625), 0, 0)}
TREE_DEFS = DEFS[:2] + ('def c127, 0.015625, -0.015625, 0, 0.3125',)   # the trees' c127.w: FusionFix's 0.3125
TREE_OUR_DEFS = dict(OUR_DEFS, c127=(f32(0.015625), f32(-0.015625), 0, f32(0.3125)))
OFF = {SW: (0, 0, 0, 0)}
ON = {0.5: {SW: (f32(1.0), f32(0.5), f32(0.5), 0)}, 1.0: {SW: (f32(1.0), f32(1.0), f32(0.5), 0)}}
TREES = {('gta_trees.fxc', 1), ('gta_trees_extended.fxc', 1)}
VANILLA_OF = {'gta_trees_extended.fxc': 'gta_trees.fxc'}   # FusionFix's trees with normal and specular maps: the
                                                          # game's trees otherwise (the same deferred program layout)


def text(code):
    return [l.strip() for l in disasm(code, 'ps')[1:]]


def deferred_programs(techs):
    """the pixel programs of the G-buffer's techniques (not the decals' deferredalphaclip ones only)"""
    out = set()
    for name, passes in techs:
        if name.startswith('deferred') and not name.startswith('deferredalphaclip'):
            out |= {p[1] for p in passes}
    return out


def kept(v):
    """FusionFix's own cuts kept with alpha-to-mask: its log-depth clip (c209)"""
    return symb.uses(v, lambda n: n[0] == 'c' and n[1] == 209)


def a2m_lines(src, a, b, pre):
    """the alpha-to-mask cut on the 360's alpha (src, after the lines pre), in temps a and b"""
    return [f'if_ne {SW}.x, c125.x'] + list(pre) + ([f'mov {a}.x, {src}'] if src != f'{a}.x' else []) + [
        f'mul {b}.xy, vPos, {SW}.z',            # x/2, y/2 (or less: a cell of more pixels)
        f'frc {b}.xy, {b}',
        f'add {b}.xy, {b}, -c125.y',
        f'cmp {b}.xy, {b}, c125.y, c125.x',     # fx, fy: 0 or 0.5
        f'mad {b}.z, {b}.x, -c125.z, c125.w',   # 3 - 4 fx
        f'mad {b}.w, {b}.x, c126.x, -c125.w',   # 8 fx - 3
        f'mul {b}.w, {b}.w, {b}.y',             # fy (8 fx - 3)
        f'mad {b}.z, {b}.w, c126.y, {b}.z',     # o = 3, 1, 0, 2
        f'mad {a}.x, {b}.z, c126.z, {a}.x',     # alpha + o / 8
        f'add {a}.x, {a}.x, -{SW}.y',           # - base: >= 0 covers the sample
        f'texkill {a}.x',
        'endif']


def expected_kill(S, a, b, device):
    """the a2m cut's operand as symb builds it from S (the same lines run from a register holding S)"""
    lines = ['ps_3_0'] + list(DEFS) + ['dcl vPos.xy'] + a2m_lines(f'{a}.x', a, b, [])[1:-2]
    P = symb.Program(lines, device)
    regs = {a: [S] * 4}
    for i in P.body:
        P.step(regs, i)
    return node('vec', *[regs[a][0]] * 4)          # texkill a.x: symb reads the x mask as a replicated x


TREE_ALPHA = 'c221.w_abs'                         # FusionFix's Tree Alpha multiplier (its program uses |c221.w|)


def tree_alpha_ops(o, a, b):
    """the trees' alpha from the texture alpha o, into a.x (b: a temp, free until the alpha-to-mask cut writes it)"""
    return [f'rcp {b}.x, {TREE_ALPHA}',             # 1 / m
            f'mul {b}.x, {b}.x, c126.w',            # 4 / m
            f'mad {b}.x, {b}.x, c127.w, -c127.w',   # s = 0.3125 * 4 / m - 0.3125
            f'mad_sat {b}.y, {o}, c126.w, -{b}.x',  # sat(4 * alpha - s): the ramp moved with FusionFix's cut
            f'mul_sat {a}.x, {o}, c126.w',          # sat(4 * alpha): the 360's
            f'add {b}.z, {TREE_ALPHA}, -c126.w',    # m - 4
            f'cmp {a}.x, {b}.z, {a}.x, {b}.y',      # m >= 4 (Console): the 360's; below, the moved ramp
            f'mul {a}.x, {a}.x, c39.x']             # x fade


def tree_alpha_lines(regs, texa_node, inputs, defs, a, b):
    """the trees' alpha (tree_alpha_ops) on the program's texture alpha, into a.x"""
    o = operand_for(regs, texa_node, inputs, defs)
    if not o:
        return None
    return tree_alpha_ops(o, a, b), f'{a}.x'


def tree_alpha_node(texa_node):
    """the value tree_alpha_ops makes from texa_node, as symb builds it"""
    P = symb.Program(['ps_3_0'] + list(TREE_DEFS) + tree_alpha_ops('r30.x', 'r28', 'r29'))
    regs = {'r30': [texa_node] * 4}
    for i in P.body:
        P.step(regs, i)
    return regs['r28'][0]


def patch(vlines, code, is_trees):
    c = sunpatch.Code(code)
    flines = ['ps_3_0'] + c.lines
    for l in flines:
        for r in ('c125', 'c126', 'c127', SW):
            assert r + ',' not in l + ',' and r + '.' not in l and not l.endswith(r), (r, l)
    F = symb.Program(flines)
    fregs, fkills = F.run_all()
    V = symb.Program(vlines)
    vregs, _ = V.run_all()
    S = vregs['oC0'][3]                                 # the 360's alpha (1.2.0.59's oC0.w)
    texa = None
    if is_trees:
        # FusionFix's tree program scales the texture alpha by its Tree Alpha option, |c221.w|
        assert any(l.startswith('mul_sat ') and l.endswith(', ' + TREE_ALPHA) for l in flines), 'Tree Alpha (c221.w)'
        n = NODES[S]                                   # 1.2.0.59's trees: mul(texld(s0).w, c39.x)
        assert n[0] == 'mul'
        texa = [k for k in n[1:] if NODES[k][0] == 'texld'][0]
        S = tree_alpha_node(texa)
    a, b, d = free_temps(flines, 3)
    defs = dict(F.defs)
    defs.update(TREE_OUR_DEFS if is_trees else OUR_DEFS)
    where = []

    def at(i, regs, path):
        if where or path:                               # the top level only: every pixel runs it
            return
        op = symb.split_ops(flines[i])[0]
        if op.startswith(('if', 'else', 'endif', 'rep', 'loop', 'endrep', 'endloop', 'break')):
            return
        if is_trees:
            o = tree_alpha_lines(regs, texa, F.inputs, defs, a, b)
        else:
            o = source_for(regs, S, a, b, F.inputs, defs)
        if o:
            where.append((i, o))
    F.run_all(on_step=at)
    if not where:
        o = (tree_alpha_lines({}, texa, F.inputs, defs, a, b) if is_trees
             else source_for({}, S, a, b, F.inputs, defs))
        if o:
            where.append((0, o))
    assert where, 'the 360\'s alpha not found on the top level path'
    ins_after, (pre, src) = where[0]
    switched = [(i, p, v) for i, p, v in fkills if not kept(v) and not is_zero_vec(v)]
    out = []
    sw_lines = {i for i, _, _ in switched}
    for k, (l, tk) in enumerate(c.items):
        li = k + 1
        if k == 0:
            for dl in (TREE_DEFS if is_trees else DEFS):
                out.append((dl, asm(dl)))
            if 'dcl vPos.xy' not in flines:
                out.append(('dcl vPos.xy', asm('dcl vPos.xy')))
        if li in sw_lines:
            x = symb.split_ops(l)[1][0]
            for nl in (f'cmp {d}, -{SW}.x, {x}, c125.x', f'texkill {d}'):
                out.append((nl, asm(nl)))
        elif is_trees and l.startswith(('mov oC0, ', 'mov oC0.xyz, ')):
            dest, colour = l[4:].split(', ')
            tl = [f'mov {d}, {colour}',
                  f'if_ne {SW}.x, c125.x']
            for off in ('c127.xz', 'c127.yz', 'c127.zx', 'c127.zy'):
                tl += [f'add {b}.xy, v0, {off}', f'texld {b}, {b}, s0', f'max {d}.xyz, {d}, {b}']
            tl += ['endif', f'mov {dest}, {d}']
            for nl in tl:
                out.append((nl, asm(nl)))
        else:
            out.append((l, tk))
        if li == ins_after:
            for nl in a2m_lines(src, a, b, pre):
                out.append((nl, asm(nl)))
    if ins_after == 0:
        k0 = max(k for k, (l, _) in enumerate(out) if l.startswith(('def', 'dcl')))
        out = out[:k0 + 1] + [(nl, asm(nl)) for nl in a2m_lines(src, a, b, pre)] + out[k0 + 1:]
    c.items = out
    blob = c.blob()
    back = [l.strip() for l in disasm(blob, 'ps')[1:]]
    if back != [l for l, _ in out]:
        diff = [(x, y) for x, y in zip(back, [l for l, _ in out]) if x != y][:3]
        raise AssertionError('round trip %s %d %d' % (diff, len(back), len(out)))
    # the checks
    nlines = ['ps_3_0'] + back
    r_off, k_off = symb.Program(nlines, OFF).run_all()
    assert outputs(r_off) == outputs(fregs), 'outputs changed with the switch off'
    assert kill_set(k_off) == kill_set(fkills), 'cuts with the switch off differ'
    for base, dev in ON.items():
        r_on, k_on = symb.Program(nlines, dev).run_all()
        want_out = outputs(fregs)
        if is_trees:
            got = outputs(r_on)
            fo = fregs['oC0']
            coord = node('vec', *symb.Program(nlines).src({}, 'v0'))
            # the dilated colour: max over the centre (FusionFix's oC0) and the 4 taps
            for k in range(3):
                assert got['oC0'][k] != fo[k] and symb.uses(got['oC0'][k], lambda n: n[0] == 'max'), 'trees colour'
            assert got['oC0'][3] == fo[3], 'trees alpha'
            want_out = dict(want_out)
            want_out['oC0'] = got['oC0']
            assert {r: v for r, v in got.items() if r != 'oC0'} == {r: v for r, v in want_out.items() if r != 'oC0'}
        else:
            assert outputs(r_on) == want_out, 'outputs changed with the switch on'
        want = (kill_set(fkills) - {(p, v) for _, p, v in switched}) | {(node('path'), expected_kill(S, a, b, dev))}
        if kill_set(k_on) != want:
            print('GOT', [(symb.show(p,3), symb.show(v,8)) for p, v in kill_set(k_on) - want]); print('WANT', [(symb.show(p,3), symb.show(v,8)) for p, v in want - kill_set(k_on)])
            raise AssertionError('cuts with the switch on differ')
    nins = sum(1 for l in back if not l.startswith(('def', 'dcl')))
    return blob, '%d cut(s) switched, %d kept, alpha-to-mask after line %d (%s)%s, %d instructions' % (
        len(switched), sum(1 for _, p, v in fkills if kept(v)), ins_after, src, ', 360 tree colour' if is_trees else '',
        nins)


def build(vdir, sdir, odir, only=None):
    os.makedirs(odir, exist_ok=True)
    report = []
    for sf in sorted(glob.glob(os.path.join(sdir, '*.fxc'))):
        name = os.path.basename(sf)
        if only and name not in only:
            continue
        vf = os.path.join(vdir, VANILLA_OF.get(name, name))
        if not os.path.exists(vf):
            continue
        data = open(sf, 'rb').read()
        fsh, rest = parse_fxc(data)
        techs = parse_techniques(rest) or []
        progs = deferred_programs(techs)
        if not progs:
            continue
        assert wd_transplant.write_container(fsh, rest) == data
        vsh, _ = parse_fxc(open(vf, 'rb').read())
        vprog = {s.index: ['ps_3_0'] + text(s.code) for s in vsh if s.stage == 'ps' and s.code}
        changed = 0
        for s in fsh:
            if s.stage == 'ps' and s.index in progs and s.code and s.index in vprog:
                vregs, _ = symb.Program(vprog[s.index]).run_all()
                if 'oC0' not in vregs:
                    report.append((name, s.index, 'no RT0 output: left as it is'))
                    continue
                try:
                    blob, msg = patch(vprog[s.index], s.code, (name, s.index) in TREES)
                except (AssertionError, IndexError, ValueError, KeyError) as e:
                    report.append((name, s.index, 'FAILED: %s' % e))
                    continue
                s.code = blob
                changed += 1
                report.append((name, s.index, msg))
        if changed:
            open(os.path.join(odir, name), 'wb').write(wd_transplant.write_container(fsh, rest))
    return report


if __name__ == '__main__':
    for r in build(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:] or None):
        print('%s ps%d: %s' % r)
