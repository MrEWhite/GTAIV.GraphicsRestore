"""Builds the SPIR-V of the MSAA resolve (msaa/msaa_spirv.h): the Xbox 360's G-buffer copies after its 2x MSAA
G-buffer pass, as one full-screen pass.

  - every G-buffer target's sample 0 (360: COPY rtN sample 0), into the game's G-buffer textures;
  - the edge pass (360 shader 09C1B02004A5BCB9, constants c254 = (8, 4, 0.5, 1), c255.x = 1/255) on RT0: tf0 = RT0's
    sample 0 copy (8-bit, bilinear, clamped), tf1 = RT0's 2-sample average copy (COPY sample 4 = samples 0+1, 8-bit):
        d  = |avg - s0|^2,  d_t = |avg - (tap_t + s0) * 0.5|^2 for the taps A (-0.5,-1.5), B (1.5,-0.5),
             C (0.5,1.5), D (-1.5,0.5) (texels),  m = min d_t
        code = (m >= dA) + 2 (m >= dB) + 4 (m >= dC) + 8 (m >= dD), times 1/255 when d > m, else 0
    written as G-buffer 2's alpha (360: oC2.w into RT2 before its sample 0 copy).
Samples: sample 0 is Direct3D/Vulkan sample 0. The 2-sample average is rounded to 8 bits (round half up), as the
360's copy into an 8-bit texture; a bilinear tap at these half-texel offsets is the mean of 4 texels.
Push constant: ivec2 (width - 1, height - 1), for clamping.
"""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from spirv import Module  # noqa: E402

UC, IN, OUT, PC, FN = 0, 1, 3, 9, 7


def vertex():
    m = Module()
    m.emit('cap', 'Capability', 1)                                    # Shader
    m.emit('mem', 'MemoryModel', 0, 1)                                # Logical GLSL450
    i32, f32 = m.int(), m.float()
    v4 = m.vec(f32, 4)
    vi = m.var(i32, IN)
    pos = m.var(v4, OUT)
    m.emit('deco', 'Decorate', vi, 11, 42)                            # BuiltIn VertexIndex
    m.emit('deco', 'Decorate', pos, 11, 0)                            # BuiltIn Position
    main = m.id()
    m.emit('entry', 'EntryPoint', 0, main, *m.string('main'), vi, pos)
    void = m.void()
    m.emit('code', 'Function', void, main, 0, m.fn(void))
    m.emit('code', 'Label', m.id())
    i = m.op('Load', i32, vi)
    x = m.op('BitwiseAnd', i32, m.op('ShiftLeftLogical', i32, i, m.ci(1)), m.ci(2))
    y = m.op('BitwiseAnd', i32, i, m.ci(2))
    fx = m.op('FSub', f32, m.op('FMul', f32, m.op('ConvertSToF', f32, x), m.cf(2.0)), m.cf(1.0))
    fy = m.op('FSub', f32, m.op('FMul', f32, m.op('ConvertSToF', f32, y), m.cf(2.0)), m.cf(1.0))
    p = m.op('CompositeConstruct', v4, fx, fy, m.cf(0.0), m.cf(1.0))
    m.emit('code', 'Store', pos, p)
    m.emit('code', 'Return')
    m.emit('code', 'FunctionEnd')
    return m.words()


def fragment():
    m = Module()
    m.emit('cap', 'Capability', 1)
    glsl = m.id()
    m.emit('ext', 'ExtInstImport', glsl, *m.string('GLSL.std.450'))
    m.emit('mem', 'MemoryModel', 0, 1)
    i32, f32, b = m.int(), m.float(), m.bool()
    v2i, v4, v2f = m.vec(i32, 2), m.vec(f32, 4), m.vec(f32, 2)
    img = m.image_ms()
    tex = [m.var(img, UC) for _ in range(4)]
    outs = [m.var(v4, OUT) for _ in range(4)]
    fc = m.var(v4, IN)
    blk = m.type('pcblock', 'TypeStruct', v2i, i32)
    pcv = m.var(blk, PC)
    for k in range(4):
        m.emit('deco', 'Decorate', tex[k], 34, 0)                     # DescriptorSet 0
        m.emit('deco', 'Decorate', tex[k], 33, k)                     # Binding k
        m.emit('deco', 'Decorate', outs[k], 30, k)                    # Location k
    m.emit('deco', 'Decorate', fc, 11, 15)                            # BuiltIn FragCoord
    m.emit('deco', 'Decorate', blk, 2)                                # Block
    m.emit('deco', 'MemberDecorate', blk, 0, 35, 0)                   # Offset 0: the last texel (width - 1, height - 1)
    m.emit('deco', 'MemberDecorate', blk, 1, 35, 8)                   # Offset 8: the first row of the band being drawn
    main = m.id()
    m.emit('entry', 'EntryPoint', 4, main, *m.string('main'), *outs, fc)
    m.emit('exec', 'ExecutionMode', main, 7)                          # OriginUpperLeft
    void = m.void()
    m.emit('code', 'Function', void, main, 0, m.fn(void))
    m.emit('code', 'Label', m.id())

    def ext(rt, inst, *args):
        return m.op('ExtInst', rt, glsl, inst, *args)

    fcv = m.op('Load', v4, fc)
    p = m.op('ConvertFToS', v2i, m.op('VectorShuffle', v2f, fcv, fcv, 0, 1))
    maxc = m.op('Load', v2i, m.op('AccessChain', m.ptr(PC, v2i), pcv, m.ci(0)))
    imgs = [m.op('Load', img, t) for t in tex]

    def fetch(k, coord, sample):
        return m.op('ImageFetch', v4, imgs[k], coord, 0x40, m.ci(sample))

    # images 1-3 hold only the band being drawn, from its first row (push constant) at their row 0
    band = m.op('Load', i32, m.op('AccessChain', m.ptr(PC, i32), pcv, m.ci(1)))
    pb = m.op('ISub', v2i, p, m.op('CompositeConstruct', v2i, m.ci(0), band))
    s0 = fetch(0, p, 0)
    s1 = fetch(0, p, 1)
    m.emit('code', 'Store', outs[0], s0)
    m.emit('code', 'Store', outs[1], fetch(1, pb, 0))
    m.emit('code', 'Store', outs[3], fetch(3, pb, 0))
    g2 = fetch(2, pb, 0)
    # the 2-sample average in 8 bits: floor((a + b) / 2 + 0.5) / 255, a and b the samples' 8-bit values
    c255 = m.ccomp(v4, *[m.cf(255.0)] * 4)
    half = m.ccomp(v4, *[m.cf(0.5)] * 4)
    a = m.op('FMul', v4, s0, c255)
    bb = m.op('FMul', v4, s1, c255)
    avg = m.op('FDiv', v4, ext(v4, 8, m.op('FAdd', v4, m.op('FMul', v4, m.op('FAdd', v4, a, bb), half), half)),
               c255)
    zero2 = m.ccomp(v2i, m.ci(0), m.ci(0))

    def texel(dx, dy):
        c = m.op('IAdd', v2i, p, m.ccomp(v2i, m.ci(dx), m.ci(dy)))
        return fetch(0, ext(v2i, 45, c, zero2, maxc), 0)              # SClamp: clamp to the edge

    def tap(ox, oy):                                                  # bilinear at a half-texel offset
        x0, y0 = int(ox - 0.5), int(oy - 0.5)
        t00, t10, t01, t11 = texel(x0, y0), texel(x0 + 1, y0), texel(x0, y0 + 1), texel(x0 + 1, y0 + 1)
        s = m.op('FAdd', v4, m.op('FAdd', v4, t00, t10), m.op('FAdd', v4, t01, t11))
        return m.op('VectorTimesScalar', v4, s, m.cf(0.25))

    taps = [tap(-0.5, -1.5), tap(1.5, -0.5), tap(0.5, 1.5), tap(-1.5, 0.5)]   # A B C D
    e = m.op('FSub', v4, avg, s0)
    d = m.op('Dot', f32, e, e)
    dt = []
    for t in taps:
        r = m.op('FSub', v4, avg, m.op('VectorTimesScalar', v4, m.op('FAdd', v4, t, s0), m.cf(0.5)))
        dt.append(m.op('Dot', f32, r, r))
    mn = ext(f32, 37, ext(f32, 37, dt[2], dt[3]), ext(f32, 37, dt[0], dt[1]))   # FMin
    code = None
    for k, w in enumerate((1.0, 2.0, 4.0, 8.0)):
        sel = m.op('Select', f32, m.op('FOrdGreaterThanEqual', b, mn, dt[k]), m.cf(w), m.cf(0.0))
        code = sel if code is None else m.op('FAdd', f32, code, sel)
    edge = m.op('Select', f32, m.op('FOrdGreaterThan', b, d, mn), m.cf(1.0 / 255.0), m.cf(0.0))
    alpha = m.op('FMul', f32, edge, code)
    o2 = m.op('CompositeConstruct', v4, m.op('CompositeExtract', f32, g2, 0), m.op('CompositeExtract', f32, g2, 1),
              m.op('CompositeExtract', f32, g2, 2), alpha)
    m.emit('code', 'Store', outs[2], o2)
    m.emit('code', 'Return')
    m.emit('code', 'FunctionEnd')
    return m.words()


def c_array(name, words):
    lines = [f'static const u32 {name}[{len(words)}] = {{']
    for i in range(0, len(words), 8):
        lines.append('    ' + ', '.join('0x%08x' % w for w in words[i:i + 8]) + ',')
    lines.append('};')
    return '\n'.join(lines)


if __name__ == '__main__':
    v, f = vertex(), fragment()
    hdr = ['/* GTAIV.GraphicsRestore - msaa: SPIR-V of the resolve pass (made by tools/spv/build_msaa_spv.py; see it for',
           '   what the shaders do). */', c_array('g_spv_vertex', v), c_array('g_spv_fragment', f), '']
    open(sys.argv[1], 'w').write('\n'.join(hdr))
    import struct
    open(sys.argv[1] + '.vert.spv', 'wb').write(struct.pack('<%dI' % len(v), *v))
    open(sys.argv[1] + '.frag.spv', 'wb').write(struct.pack('<%dI' % len(f), *f))
    print(len(v), len(f))
