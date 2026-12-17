"""Build the FusionFix shader files for the 1.0.4.0 shadow port, approach A (transplanted engine code).

Usage: python build_shaders_a.py <FusionFix win32_30 folder> <1.0.4.0 win32_30_nv8 folder> <output folder>

Per file:
  * sun lookups (programs sampling gShadowZSamplerDir): 1.0.4.0 lookup on the engine's shadow globals
  * deferred_lighting ps36 (sun shadow-only pass): the 1.0.4.0 program, FusionFix's tag kept
  * per-vertex sun readers (volumetrics, lit particles): 1.0.4.0 sample on the engine's globals
  * lamp lookups (deferred_lighting ps14/15/17): 1.0.4.0 filter (patch_shadows)
  * material casters (wd_* techniques): the 1.0.4.0 programs (wd_transplant)
  * shadowZDir.fxc (the forced sun caster effect): the 1.0.4.0 file, copied whole
"""
import glob
import os
import re
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d3d9 import parse_fxc, disasm, instructions  # noqa: E402
from asm9 import asm  # noqa: E402
import sunpatch  # noqa: E402
import sunpatch_a  # noqa: E402
import patch_shadows  # noqa: E402
import wd_transplant  # noqa: E402

READERS = {('deferred_lighting', 16), ('gta_rmptfx_litsprite', 0), ('gta_rmptfx_litsprite', 1),
           ('gta_rmptfx_litsprite', 2), ('gta_rmptfx_litsprite', 3)}
COPY_OLD = ('shadowZDir.fxc',)


def ps36(ff_code, old_code):
    """1.0.4.0's sun shadow-only pass verbatim, with FusionFix's identification tag in front."""
    ff = [l.strip() for l in disasm(ff_code, 'ps')[1:]]
    tag = [l for l in ff if l.startswith('def c219,')]
    assert len(tag) == 1
    old = [l.strip() for l in disasm(old_code, 'ps')[1:]]
    assert not any(re.search(r'\bc219\b', l) for l in old)
    c = sunpatch.Code(old_code)
    c.items = [(tag[0], asm(tag[0]))] + c.items
    return c.blob()


def build(ff_dir, old_dir, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    report = {'sun_ps': 0, 'readers': 0, 'ps36': 0, 'lamps': 0, 'wd_passes': 0, 'params_added': 0, 'files': []}
    old_dl = parse_fxc(open(os.path.join(old_dir, 'deferred_lighting.fxc'), 'rb').read())[0]
    for path in sorted(glob.glob(os.path.join(ff_dir, '*.fxc'))):
        name = os.path.basename(path)[:-4]
        if name + '.fxc' in COPY_OLD:
            continue
        data = open(path, 'rb').read()
        shaders, rest = parse_fxc(data)
        assert wd_transplant.write_container(shaders, rest) == data
        changed = False
        orig = {(s.stage, s.index): list(s.params) for s in shaders}
        for s in shaders:
            if not s.code:
                continue
            names = {q[3] for q in s.params}
            if s.stage == 'ps' and 'gShadowZSamplerDir' in names:
                if name == 'deferred_lighting' and s.index == 36:
                    old = [x for x in old_dl if x.stage == 'ps' and x.index == 36][0]
                    for q in old.params:
                        assert q[3] in wd_transplant.variable_names(rest), q
                    s.code, s.params = ps36(s.code, old.code), list(old.params)
                    report['ps36'] += 1
                else:
                    L = [l.strip() for l in disasm(s.code, 'ps')[1:]]
                    n0 = len(s.params)
                    s.code, s.params, _ = sunpatch_a.patch_ps(s.code, s.params, sunpatch.noise_kind(L))
                    report['params_added'] += len(s.params) - n0
                    report['sun_ps'] += 1
                changed = True
            elif s.stage == 'ps' and name == 'deferred_lighting' and s.index in patch_shadows.LOCAL_LIGHTS:
                s.code, _ = patch_shadows.patch_local(s.code, s.index)
                report['lamps'] += 1
                changed = True
            elif s.stage == 'vs' and (name, s.index) in READERS:
                s.code, _ = sunpatch_a.patch_reader_vs(s.code, s.params)
                report['readers'] += 1
                changed = True
        # parameters this build adds must name variables the effect declares
        for s in shaders:
            for q in s.params:
                if q not in orig[(s.stage, s.index)]:
                    assert q[3] in wd_transplant.variable_names(rest), f'{name}: {q[3]} undeclared'
        data2 = wd_transplant.write_container(shaders, rest)
        old_path = os.path.join(old_dir, wd_transplant.SUBSTITUTE.get(name, name) + '.fxc')
        if name not in wd_transplant.SKIP and os.path.exists(old_path):
            old_data = open(old_path, 'rb').read()
            data3, wd = wd_transplant.transplant(data2, old_data)
            if wd:
                assert wd_transplant.verify(data2, old_data, data3) == len(wd)
                report['wd_passes'] += len(wd)
                data2, changed = data3, True
        if changed:
            # every program still parses as complete shader bytecode
            for s in parse_fxc(data2)[0]:
                if s.code:
                    list(instructions(s.code))
            open(os.path.join(out_dir, name + '.fxc'), 'wb').write(data2)
            report['files'].append(name)
    for n in COPY_OLD:
        shutil.copyfile(os.path.join(old_dir, n), os.path.join(out_dir, n))
        report['files'].append(n[:-4])
    return report


if __name__ == '__main__':
    r = build(*sys.argv[1:4])
    print({k: v for k, v in r.items() if k != 'files'}, len(r['files']), 'files')
