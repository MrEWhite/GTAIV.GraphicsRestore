"""Give FusionFix's material shaders back their 1.0.4.0 sun-shadow casters.

For every technique named wd_* (but not FusionFix's own wd_local_*, which its vehicle night shadows use),
the 1.0.4.0 vertex and pixel programs of the same technique pass are appended to the FusionFix container
and the pass is pointed at them. FusionFix's own programs stay in place, untouched, so nothing else that
shares them changes.

Pass render states: the 1.0.4.0 programs output the texture alpha in oC0.w and rely on fixed-function alpha
test to cut the holes in fences, railings, foliage etc. FusionFix's passes force ALPHATESTENABLE and
ALPHABLENDENABLE off (its own programs clip in the shader), which turned every cutout caster into a solid
sheet. So each pass gets the 1.0.4.0 pass states. Where 1.0.4.0's pass leaves alpha test/blend to the engine,
the state 1.0.4.0 had at draw time is written into the pass (captured from 1.0.4.0's sun pass: every
wd_* caster draw had alpha test on, ALPHAFUNC NOTEQUAL, ALPHAREF 0, blend on, SRCALPHA/INVSRCALPHA, ADD),
because 1.2.0.59's engine state differs (ALPHAFUNC ALWAYS). RAGE's EndPass (ce 42c8f0) puts every state a
pass set back to the engine's cached value, so these never leak to other draws.

FusionFix still declares every variable the 1.0.4.0 programs use (checked), so the engine binds
facetMask, gShadowParam*, gShadowMatrix etc. by name exactly as 1.0.4.0 did.
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d3d9 import parse_fxc  # noqa: E402

# files whose wd_* techniques are not material casters (forced effects) -- handled elsewhere
SKIP = {'shadowZ', 'shadowZDir', 'shadowSmartBlit'}
# FusionFix files without a 1.0.4.0 counterpart: take the casters of this 1.0.4.0 file
SUBSTITUTE = {'gta_trees_extended': 'gta_trees'}


def find_techniques(rest):
    """(start offset, techniques) of the technique table at the end of the variable data."""
    def attempt(p):
        start = p
        n = rest[p]; p += 1; out = []
        for _ in range(n):
            nl = rest[p]; p += 1
            name = rest[p:p + nl]
            if nl < 2 or name[-1:] != b'\0' or not all(32 <= c < 127 for c in name[:-1]):
                return None
            p += nl
            np_ = rest[p]; p += 1
            passes = []
            for _ in range(np_):
                vs, ps, npar = rest[p], rest[p + 1], rest[p + 2]; p += 3
                prm = [struct.unpack_from('<II', rest, p + 8 * k) for k in range(npar)]; p += 8 * npar
                passes.append([vs, ps, prm])
            out.append([name[:-1].decode(), passes])
            if p > len(rest):
                return None
        return (start, out) if p == len(rest) and out else None
    for p in range(len(rest) - 1, -1, -1):
        try:
            r = attempt(p)
        except (IndexError, struct.error):
            r = None
        if r:
            return r
    raise ValueError('technique table not found')


def write_techniques(techs):
    out = bytearray([len(techs)])
    for name, passes in techs:
        nb = name.encode() + b'\0'
        out += bytes([len(nb)]) + nb + bytes([len(passes)])
        for vs, ps, prm in passes:
            out += bytes([vs, ps, len(prm)])
            for t, v in prm:
                out += struct.pack('<II', t, v)
    return bytes(out)


def write_program(params, code):
    out = bytearray([len(params)])
    for ptype, extra, reg, name in params:
        nb = name.encode('latin1') + b'\0'
        out += bytes([ptype, extra]) + struct.pack('<H', reg) + bytes([len(nb)]) + nb
    assert len(code) < 0x10000
    out += struct.pack('<HH', len(code), len(code)) + code
    return bytes(out)


def write_container(shaders, rest):
    out = bytearray(b'rgxa')
    for stage in ('vs', 'ps'):
        progs = [s for s in shaders if s.stage == stage]
        assert len(progs) < 256 and [s.index for s in progs] == list(range(len(progs)))
        out.append(len(progs))
        for s in progs:
            out += write_program(s.params, s.code)
    return bytes(out + rest)


# RAGE pass state ids (index into ce 1111978): 3 ALPHATESTENABLE, 4 SRCBLEND, 5 DESTBLEND, 8 ALPHAREF,
# 9 ALPHAFUNC, 10 ALPHABLENDENABLE, 23 BLENDOP
ENGINE_ALPHA_STATES = [(3, 1), (9, 6), (8, 0), (10, 1), (4, 5), (5, 6), (23, 1)]


def pass_states(old_prm):
    """The render states for a transplanted pass: 1.0.4.0's, plus its engine alpha state if the pass left it open."""
    old_prm = [tuple(x) for x in old_prm]
    if any(t in (3, 10) for t, _ in old_prm):
        return old_prm
    return old_prm + ENGINE_ALPHA_STATES


def variable_names(rest):
    return {m.group().decode() for m in re.finditer(rb'[A-Za-z_][A-Za-z0-9_]*', rest)}


def transplant(ff_data, old_data):
    """Return (new container, report) with every material wd_* pass running the 1.0.4.0 programs."""
    fsh, frest = parse_fxc(ff_data)
    osh, orest = parse_fxc(old_data)
    # the writer must reproduce FusionFix's container byte for byte before any change
    assert write_container(fsh, frest) == ff_data, 'container round trip failed'
    tstart, ftech = find_techniques(frest)
    assert write_techniques(ftech) == frest[tstart:]
    _, otech = find_techniques(orest)
    otd = dict((n, p) for n, p in otech)
    names = variable_names(frest[:tstart])
    oprog = {(s.stage, s.index): s for s in osh}
    shaders = list(fsh)
    added = {}

    def add(stage, index):
        if (stage, index) in added:
            return added[(stage, index)]
        s = oprog[(stage, index)]
        assert s.code, f'1.0.4.0 {stage}{index} is empty'
        for q in s.params:
            assert q[3] in names, f'{q[3]} is not declared by the FusionFix file'
        new_index = sum(1 for x in shaders if x.stage == stage)
        shaders.append(type(s)(stage, new_index, list(s.params), s.code))
        added[(stage, index)] = new_index
        return new_index

    changed = []
    for name, passes in ftech:
        if not name.startswith('wd_') or name.startswith('wd_local'):
            continue
        assert name in otd, f'technique {name} missing in 1.0.4.0'
        assert len(otd[name]) == len(passes), f'{name}: pass count differs'
        for k, p in enumerate(passes):
            ovs, ops, oprm = otd[name][k]
            p[0], p[1] = add('vs', ovs), add('ps', ops)
            p[2] = pass_states(oprm)
            changed.append((name, k, ovs, ops, p[0], p[1]))
    # vs programs must precede ps programs in the list
    shaders.sort(key=lambda s: (s.stage != 'vs', s.index))
    new_rest = frest[:tstart] + write_techniques(ftech)
    return write_container(shaders, new_rest), changed


def verify(ff_data, old_data, new_data):
    """Independent check of a transplanted container."""
    fsh, frest = parse_fxc(ff_data)
    nsh, nrest = parse_fxc(new_data)
    osh, orest = parse_fxc(old_data)
    ft = find_techniques(frest)[1]
    nt = find_techniques(nrest)[1]
    ot = dict((n, p) for n, p in find_techniques(orest)[1])
    assert frest[:find_techniques(frest)[0]] == nrest[:find_techniques(nrest)[0]], 'variables changed'
    # every FusionFix program is still there, unchanged, at its index
    nprog = {(s.stage, s.index): s for s in nsh}
    oprog = {(s.stage, s.index): s for s in osh}
    for s in fsh:
        t = nprog[(s.stage, s.index)]
        assert t.code == s.code and t.params == s.params
    assert len(ft) == len(nt)
    n = 0
    for (fname, fp), (nname, np_) in zip(ft, nt):
        assert fname == nname and len(fp) == len(np_)
        for k, (a, b) in enumerate(zip(fp, np_)):
            if fname.startswith('wd_') and not fname.startswith('wd_local'):
                o = ot[fname][k]
                assert [tuple(x) for x in b[2]] == pass_states(o[2]), 'pass states are not 1.0.4.0\'s'
                if not any(t in (3, 10) for t, _ in o[2]):
                    assert dict(b[2])[3] == 1 and dict(b[2])[10] == 1 and dict(b[2])[9] == 6
                for stage, i_new, i_old in (('vs', b[0], o[0]), ('ps', b[1], o[1])):
                    assert nprog[(stage, i_new)].code == oprog[(stage, i_old)].code
                    assert nprog[(stage, i_new)].params == oprog[(stage, i_old)].params
                n += 1
            else:
                assert (a[0], a[1]) == (b[0], b[1]) and a[2] == b[2], 'non-wd pass changed'
    return n


if __name__ == '__main__':
    import glob
    ff_dir, old_dir = sys.argv[1:3]
    for path in sorted(glob.glob(os.path.join(ff_dir, '*.fxc'))):
        name = os.path.basename(path)[:-4]
        if name in SKIP:
            continue
        src = os.path.join(old_dir, SUBSTITUTE.get(name, name) + '.fxc')
        if not os.path.exists(src):
            continue
        ff, old = open(path, 'rb').read(), open(src, 'rb').read()
        new, changed = transplant(ff, old)
        if changed:
            print(name, len(changed), verify(ff, old, new))
