"""The two shadow effects of the Shadows folder that keep 1.0.4.0's own passes:
  shadowZ.fxc          the sun's forced casters: techniques wd_draw, wd_drawskinned
  shadowSmartBlit.fxc  the shadow map blits: techniques rewarp, clearf, shadblit, processfaceted (1.2.0.59 never
                       looks processfaceted up; the mod does, for the 1.0.4.0 shadows)
FusionFix's file, with those techniques' passes running 1.0.4.0's programs (appended) and 1.0.4.0's pass states;
everything else as FusionFix's.
Usage: python shadow_effects.py <FusionFix win32_30 folder> <1.0.4.0 win32_30_nv8 folder> <output folder>"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d3d9 import parse_fxc  # noqa: E402
import wd_transplant as W  # noqa: E402

TECHNIQUES = {
    'shadowZ': ('wd_draw', 'wd_drawskinned'),
    'shadowSmartBlit': ('rewarp', 'clearf', 'shadblit', 'processfaceted'),
}


def transplant(ff_data, old_data, techniques):
    fsh, frest = parse_fxc(ff_data)
    osh, orest = parse_fxc(old_data)
    assert W.write_container(fsh, frest) == ff_data, 'container round trip failed'
    tstart, ftech = W.find_techniques(frest)
    assert W.write_techniques(ftech) == frest[tstart:]
    otd = dict(W.find_techniques(orest)[1])
    names = W.variable_names(frest[:tstart])
    oprog = {(s.stage, s.index): s for s in osh}
    shaders = list(fsh)
    added = {}

    def add(stage, index):
        if (stage, index) not in added:
            s = oprog[(stage, index)]
            for q in s.params:
                assert q[3] in names, f'{q[3]} is not declared by the FusionFix file'
            new_index = sum(1 for x in shaders if x.stage == stage)
            shaders.append(type(s)(stage, new_index, list(s.params), s.code))
            added[(stage, index)] = new_index
        return added[(stage, index)]

    for name, passes in ftech:
        if name not in techniques:
            continue
        assert len(otd[name]) == len(passes), f'{name}: pass count differs'
        for k, p in enumerate(passes):
            ovs, ops, oprm = otd[name][k]
            p[0], p[1], p[2] = add('vs', ovs), add('ps', ops), [tuple(x) for x in oprm]
    shaders.sort(key=lambda s: (s.stage != 'vs', s.index))
    return W.write_container(shaders, frest[:tstart] + W.write_techniques(ftech))


if __name__ == '__main__':
    ff_dir, old_dir, out_dir = sys.argv[1:4]
    os.makedirs(out_dir, exist_ok=True)
    for name, techniques in TECHNIQUES.items():
        ff = open(os.path.join(ff_dir, name + '.fxc'), 'rb').read()
        old = open(os.path.join(old_dir, name + '.fxc'), 'rb').read()
        open(os.path.join(out_dir, name + '.fxc'), 'wb').write(transplant(ff, old, techniques))
        print(name, ', '.join(techniques))
