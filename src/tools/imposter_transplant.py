"""1.0.4.0 imposter programs (tree imposter generation) in the shipped shader files.

1.0.4.0 renders tree imposters with technique groups 'imposter' and 'imposterdeferred' (old bfd030 == ce d8b610,
same calls). FusionFix/1.2.0.59 programs for those techniques cut leaves by an alpha threshold (imposter_draw) or a
2x2 ordered dither on alpha*1.6 (imposterdeferred_draw), and write a log depth; 1.0.4.0 cuts them with the 4x4
StippleTexture pattern from alpha. The sun shadow draws trees as these imposters, so this decides the shape of
every tree shadow. Here every imposter_draw / imposterdeferred_draw(skinned) pass gets the 1.0.4.0 vs+ps and the
1.0.4.0 pass states; nothing else in the file changes. impostershadow_draw is unused by both exes (no such
technique group string) and is left alone.
Usage: python imposter_transplant.py <output folder> <FusionFix win32_30 folder> <1.0.4.0 win32_30_nv8 folder>
(changes the output folder's files in place, and adds FusionFix's files it changes that are not there yet)
"""
import os, sys, glob, shutil
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d3d9 import parse_fxc
import wd_transplant as W

TECHS = ('imposter_draw', 'imposterdeferred_draw', 'imposterdeferred_drawskinned')


def transplant(cur_data, old_data):
    fsh, frest = parse_fxc(cur_data)
    osh, orest = parse_fxc(old_data)
    assert W.write_container(fsh, frest) == cur_data
    tstart, ftech = W.find_techniques(frest)
    assert W.write_techniques(ftech) == frest[tstart:]
    otd = dict((n, p) for n, p in W.find_techniques(orest)[1])
    names = W.variable_names(frest[:tstart])
    oprog = {(s.stage, s.index): s for s in osh}
    shaders = list(fsh); added = {}; changed = []

    def add(stage, index):
        if (stage, index) in added: return added[(stage, index)]
        s = oprog[(stage, index)]
        assert s.code
        for q in s.params: assert q[3] in names, f'{q[3]} not declared'
        ni = sum(1 for x in shaders if x.stage == stage)
        shaders.append(type(s)(stage, ni, list(s.params), s.code)); added[(stage, index)] = ni
        return ni
    for name, passes in ftech:
        if name not in TECHS: continue
        if name not in otd: changed.append((name, 'NO 1.0.4.0 TECHNIQUE')); continue
        assert len(otd[name]) == len(passes)
        for k, p in enumerate(passes):
            ovs, ops, oprm = otd[name][k]
            p[0], p[1] = add('vs', ovs), add('ps', ops)
            p[2] = [list(x) for x in oprm]
            changed.append((name, k, ovs, ops, p[0], p[1]))
    shaders.sort(key=lambda s: (s.stage != 'vs', s.index))
    return W.write_container(shaders, frest[:tstart] + W.write_techniques(ftech)), changed


def verify(cur_data, old_data, new_data):
    fsh, frest = parse_fxc(cur_data); nsh, nrest = parse_fxc(new_data); osh, orest = parse_fxc(old_data)
    ft = W.find_techniques(frest)[1]; nt = W.find_techniques(nrest)[1]; ot = dict(W.find_techniques(orest)[1])
    assert frest[:W.find_techniques(frest)[0]] == nrest[:W.find_techniques(nrest)[0]]
    np_ = {(s.stage, s.index): s for s in nsh}; op = {(s.stage, s.index): s for s in osh}
    for s in fsh: assert np_[(s.stage, s.index)].code == s.code and np_[(s.stage, s.index)].params == s.params
    n = 0
    for (fn, fp), (nn, npp) in zip(ft, nt):
        assert fn == nn and len(fp) == len(npp)
        for k, (a, b) in enumerate(zip(fp, npp)):
            if fn in TECHS and fn in ot:
                o = ot[fn][k]
                assert [tuple(x) for x in b[2]] == [tuple(x) for x in o[2]]
                assert np_[('vs', b[0])].code == op[('vs', o[0])].code and np_[('ps', b[1])].code == op[('ps', o[1])].code
                assert np_[('vs', b[0])].params == op[('vs', o[0])].params and np_[('ps', b[1])].params == op[('ps', o[1])].params
                n += 1
            else:
                assert (a[0], a[1]) == (b[0], b[1]) and [tuple(x) for x in a[2]] == [tuple(x) for x in b[2]]
    return n


if __name__ == '__main__':
    pkg_dir, ff_dir, old_dir = sys.argv[1:4]
    total = 0
    for path in sorted(glob.glob(os.path.join(ff_dir, '*.fxc'))):
        name = os.path.basename(path)[:-4]
        cur_path = os.path.join(pkg_dir, name + '.fxc')
        src = cur_path if os.path.exists(cur_path) else path
        cur = open(src, 'rb').read()
        try: _, T = W.find_techniques(parse_fxc(cur)[1])
        except Exception: continue
        if not any(n in TECHS for n, _ in T): continue
        oldp = os.path.join(old_dir, W.SUBSTITUTE.get(name, name) + '.fxc')
        assert os.path.exists(oldp), name
        old = open(oldp, 'rb').read()
        new, ch = transplant(cur, old)
        bad = [c for c in ch if len(c) == 2]
        n = verify(cur, old, new)
        open(cur_path, 'wb').write(new)
        total += n
        print(name, 'from', 'package' if src == cur_path else 'FusionFix', 'passes', n, bad or '')
    print('total passes', total)
