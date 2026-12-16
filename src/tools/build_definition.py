"""Build rage_postfx.fxc for the Definition feature: FusionFix's file with 1.2.0.59's Definition Off stipple
smoothing put back into the composite passes FusionFix rewrote, its sample spacing scaled with the screen height.

Usage: python build_definition.py <FusionFix rage_postfx.fxc> <output rage_postfx.fxc>
       python build_definition.py --pass <output stipple_pass_code.h>
       python build_definition.py --dof-pass <output dof_pass_code.h>

What is inserted (right after the composite's first read of the scene, "texld r3, v0, s2", so FusionFix's motion
blur and everything after it run on the result, as 1.2.0.59's motion blur ran on its filtered colour):

  The 1.2.0.59 composite (rage_postfx ps12/14/16/18/24/26/28) reads 4 bilinear taps of the scene at
  TexelSize * (-0.5,-1.5), (1.5,-0.5), (0.5,1.5), (-1.5,0.5) and calls the pixel an outlier when
      (lum(centre) - mean)^2 >= sum over the taps of (lum(tap) - mean)^2      (lum: 0.2125, 0.7154, 0.0721)
  An outlier (a stipple dot, a speck) becomes the average of the 4 taps; any other pixel is its G-buffer mask
  blend: on PC every drawn pixel (material alpha 1, mask code 256) is blended half and half with tap D - the
  "static blur". With Definition On (dofBlur.w != 0) the game bypasses all of it. Both are kept here exactly, each
  with its own switch; the depth of field share is not (FusionFix handles depth of field itself).
  Definition: FusionFix replaces the game's Definition option (PREF_DOF) with its own (MAIN.Definition, which also
  makes cutscenes follow the menu instead of 1.2.0.59's forced Off). The game's value no longer changes, so the
  block asks FusionFix's: it hands its shaders the setting in c223.z every frame (grcSetup::BeginDraw; 1 On, 0 Off).

  Scaling: each tap of the 720p original is a bilinear read = the average of a 2x2 texel box. At screen height H
  (s = H / 720) the mod gives every tap as the average of the box of 2s x 2s texels at s * offset, made of up to
  3 x 3 bilinear reads with exact weights (definition.c computes them). At 720p it is one read of weight 1 at the
  original offset: the same instructions and values as 1.2.0.59.

  720p test (StippleFilterScale = 2): a pixel is tested as the 720p pixel it would be part of on a 720p screen: the
  centre compared with the taps is the average of the box of s x s texels round the pixel (up to 2 x 2 bilinear
  reads), where 1.2.0.59 compares the pixel itself. The taps are the scaled ones, read round the pixel, so the box
  moves with the pixel (no grid: no blocks). A pixel that fails becomes the taps' average; the others stay.

Constants (set by the mod right before the composite draw, definition.c; no other shader uses c143-c147 and
c150-c197):
  c143 + slot             the 720p test's centre reads (x, y, weight, 0), slots 1-3 only when c147.y != 0
  c147                    (720p test on, its K >= 2, 0, 0)
  c150 + slot             the static blur's tap D reads, as below; c197 (K >= 2, K = 3, on, 0) for them
  c160 + 9 * tap + slot   (x offset in texels, y offset in texels, weight, 0); slot 0: always; slots 1-3 (K >= 2):
                          read only when c196.x != 0; slots 4-8 (K = 3): only when c196.y != 0
  c196                    (K >= 2, K = 3, on, on in the pass) for the stipple smoothing: z switches it in the
                          composite, w in the pass of its own (pass_program), never both
  c223.z                  FusionFix's Definition setting (from FusionFix: 1 On, the whole block is skipped)
  c106                    the game's dofBlur (FusionFix's own depth of field is handed zeros, see below)
  c107                    (on, K >= 2, K = 3, outliers too) for the depth of field: w = 1 when its taps are not
                          the stipple smoothing's (then an outlier, the stipple taps' average, is blended too)
  c108/c109, c114/c115,   the depth of field's reads along one axis, for the tap offsets -1.5, -0.5, 0.5 and 1.5:
  c116/c117, c121/c122    (position 0, 1, 2, 0) in texels and (weight 0, 1, 2, 0); a tap reads every pair
  c124                    (halo fix on, 1, 31/64, -31/64): every read counts by its own blur against the pixel's;
                          z, w: how far from the read its distances are read, in texels (dof_tap_lines)
  c123                    (depth of field on in its own pass, the edge blend there as c197.w, the static blur
                          there as c197.z, 0): read by dof_pass_program only
  All off (c196.z = c197.z = c107.x = 0) leave FusionFix's composite exactly as it was (r3 is copied by cmp).

Depth of field (c107.x != 0, which the mod sets from FusionFix's Depth of Field menu: any setting but Off, as its own
pass; 1.2.0.59 draws it with Definition Off only, the mod whatever Definition is): 1.2.0.59's. Every pixel that is not
an outlier is blended with the average of the 4 taps by f^2, f = min(dofBlur.z, lerp(dofBlur.y, dofBlur.z,
max(d - dofDist.w - dofDist.y / 2, 0) / dofDist.z)), d the pixel's distance - 1.2.0.59's operations in its order
(ps12: "lrp r3.xyz" spelled out as mul/mad, as it does). The taps have their own reads (c108-c122), per pixel at
1.2.0.59's offsets (K = 1) or spread like the others (K up to 3); f^2 = 0 reads nothing and leaves the pixel as it
was. With the halo fix (c124.x != 0, not 1.2.0.59) every read of a tap counts only as far as the place it is read
from is blurred itself (dof_tap_lines). The distance is FusionFix's: its log depth (c209), read from s1, which
FusionFix binds to its copy of the depth from before the transparent objects (EnablePreAlphaDepth, so the depth of
field works through windows), measured
along the view ray when its volumetric fog is on (c210.y), as its own depth of field pass does (dof_coc: v1 the view
ray, the composite's texcoord1).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from d3d9 import parse_fxc, disasm  # noqa: E402
from asm9 import asm  # noqa: E402
import sunpatch  # noqa: E402
import wd_transplant  # noqa: E402

PASSES = (12, 14, 24, 26, 28)           # the composite programs FusionFix rewrote (16 and 18 are 1.2.0.59's own)
ANCHOR = 'texld r3, v0, s2'
NEEDED_DEFS = ('def c1, 0, 0.212500006, 0.715399981, 0.0720999986', 'def c2, 0.25, 1, 0.5, 0')
FREE_TEMPS = list(range(16, 19)) + list(range(21, 32))
TAP_REG = ('r21', 'r22', 'r23', 'r27')  # taps A, B, C, D (1.2.0.59's r3, r4, r5, r6)
BASE = 160
CONTROL = 'c196'
CENTRE_BASE = 143                       # c143-c146: the 720p test's centre reads
CENTRE = 'c147'                         # (720p test on, K >= 2, 0, 0)
DEFINITION = 'c223.z'                   # FusionFix's Definition setting, set by FusionFix every frame
STATIC_BASE = 150
STATIC_CONTROL = 'c197'
DOF_BLUR = 'c106'                       # the game's dofBlur (the effect's is handed zeros for FusionFix's pass)
DOF_CONTROL = 'c107'                    # (on, K >= 2, K = 3, 0)
DOF_AXIS = {-1.5: ('c108', 'c109'), -0.5: ('c114', 'c115'), 0.5: ('c116', 'c117'), 1.5: ('c121', 'c122')}
DOF_DEF = 'def c14, 9.99999997e-07, 0, 0, 0'   # FusionFix's dof_coc 1e-6, in a register no composite reads
DOF_HALO = 'c124'                       # (halo fix on, 1, 31/64, -31/64)
DOF_PASS = 'c123.x'                     # the depth of field's switch in its own pass (dof_pass_program); the
                                        # composite programs do not read c123
DOF_PASS_EDGE = 'c123.y'                # that pass's edge blend (as c197.w) and
DOF_PASS_STATIC = 'c123.z'              # static blur (as c197.z), drawn there in front of the depth of field
MAP_MENU = 'c221.z'                     # FusionFix: not 0 while its map menu blurs the background
TAPS = ((-0.5, -1.5), (1.5, -0.5), (0.5, 1.5), (-1.5, 0.5))   # A, B, C, D: 1.2.0.59's offsets in texels
EDGE_CONTROL = 'c197.w'                 # the 2x MSAA edge blend: 0 off, 1 on, 2 on with Definition Off only
# 1.2.0.59's composite constants for the mask blend (its c4, c3 and c7), in registers no composite reads
EDGE_DEFS = ('def c125, -0.5, -1.5, 1.5, 0.5', 'def c126, 0, 2, 4, 8', 'def c127, 256, 2, 4, 8')
OURS = ([f'c{n}' for n in list(range(CENTRE_BASE, 148)) + list(range(STATIC_BASE, 198)) + [106, 107, 14, 123, 124]] +
        [c for pair in DOF_AXIS.values() for c in pair] + ['c125', 'c126', 'c127'])


def tap_lines(t):
    """tap t of the stipple smoothing into its register: its 1, 4 or 9 weighted reads (c160 + 9 * t + slot), around
    the position in r16"""
    acc = TAP_REG[t]
    c = lambda slot: f'c{BASE + 9 * t + slot}'  # noqa: E731
    out = [f'mad r24.xy, c76, {c(0)}, r16',
           'texld r25, r24, s2',
           f'mul {acc}.xyz, r25, {c(0)}.z',
           f'if_ne {CONTROL}.x, c1.x']
    for slot in (1, 2, 3):
        out += [f'mad r24.xy, c76, {c(slot)}, r16', 'texld r25, r24, s2', f'mad {acc}.xyz, r25, {c(slot)}.z, {acc}']
    out.append(f'if_ne {CONTROL}.y, c1.x')
    for slot in (4, 5, 6, 7, 8):
        out += [f'mad r24.xy, c76, {c(slot)}, r16', 'texld r25, r24, s2', f'mad {acc}.xyz, r25, {c(slot)}.z, {acc}']
    out += ['endif', 'endif',
            # 1.2.0.59: a tap whose squared length is infinite counts as black
            f'dp3 r26.x, {acc}, {acc}', 'rcp r26.x, r26.x', f'cmp {acc}.xyz, -r26.x_abs, c1.x, {acc}']
    return out


def static_lines():
    """1.2.0.59's static blur: with the G-buffer mask code of every drawn pixel in the last bucket (material alpha 1),
    the pixel is blended half and half with tap D (-1.5, 0.5); taps at c150 + slot, scaled like the others."""
    acc = 'r17'
    c = lambda slot: f'c{STATIC_BASE + slot}'  # noqa: E731
    out = [f'mad r24.xy, c76, {c(0)}, v0', 'texld r25, r24, s2', f'mul {acc}.xyz, r25, {c(0)}.z',
           f'if_ne {STATIC_CONTROL}.x, c1.x']
    for slot in (1, 2, 3):
        out += [f'mad r24.xy, c76, {c(slot)}, v0', 'texld r25, r24, s2', f'mad {acc}.xyz, r25, {c(slot)}.z, {acc}']
    out.append(f'if_ne {STATIC_CONTROL}.y, c1.x')
    for slot in (4, 5, 6, 7, 8):
        out += [f'mad r24.xy, c76, {c(slot)}, v0', 'texld r25, r24, s2', f'mad {acc}.xyz, r25, {c(slot)}.z, {acc}']
    out += ['endif', 'endif',
            f'dp3 r26.x, {acc}, {acc}', 'rcp r26.x, r26.x', f'cmp {acc}.xyz, -r26.x_abs, c1.x, {acc}',
            # 1.2.0.59's mask resolve with only tap D weighted: (centre * 0.5 + tap D * 0.5) / (0.5 + 0.5)
            'dp3 r26.x, r3, r3', 'rcp r26.x, r26.x', 'cmp r16.xyz, -r26.x_abs, c1.x, r3',
            'mul r18.xyz, r16, c2.z', f'mad r18.xyz, {acc}, c2.z, r18']
    return out


def f2_lines(d, out):
    """1.2.0.59's f^2 of distance d (register.component) into out (register.component); uses r26.yzw"""
    return [f'add r26.y, {d}, -c78.w', 'mov r26.w, c2.z', 'mad r26.y, c78.y, -r26.w, r26.y',
            'max r26.y, r26.y, c1.x', 'rcp r26.z, c78.z', 'mul r26.y, r26.y, r26.z',
            f'lrp r26.z, r26.y, {DOF_BLUR}.z, {DOF_BLUR}.y', f'min r26.y, {DOF_BLUR}.z, r26.z',
            f'mul {out}, r26.y, r26.y']


def dof_tap_lines(t, halo):
    """tap t for the depth of field: the reads along x of its x offset times those along y of its y offset, from
    c108-c122; one constant register per instruction.
    Halo fix (halo, not 1.2.0.59): a read counts only as far as the place it is read from is blurred itself: by
    w = sat(c124.y * f^2 there / f^2 of the pixel) (r28.w = c124.y / the pixel's f^2, both distances straight
    ahead); the rest of the read is the pixel itself (r3). A sharp object in front of a blurred background then
    lends the background nothing of itself - no halo round it - and one that is blurred a little lends a little, as
    much as the background lends it; reads as far or further count whole (w = 1).
    A read is a bilinear one, of up to 2 x 2 texels, and FusionFix's depth sampler a point sampler, so the distance
    is read at the texels the read covers, 31/64 of a texel (c124.z, w) from it along both axes (r18 = TexelSize *
    (z, z, z, w)): at the two ends of one diagonal - a texel of every column and every row - and, with fewer than
    3 x 3 reads a tap (K < 3, c107.z = 0: each read is a larger share of the tap), at the other diagonal's too.
    The nearest of them counts (the smallest log depth: FusionFix's c209.z is far / near, above 1)."""
    (px, wx), (py, wy) = DOF_AXIS[TAPS[t][0]], DOF_AXIS[TAPS[t][1]]
    acc = TAP_REG[t]

    def read(i, j, first, all_four=False):
        out = [f'mov r24.x, {px}.{"xyz"[i]}', f'mov r24.y, {py}.{"xyz"[j]}']
        out += ['mad r24.xy, c76, r24, v0', 'texld r25, r24, s2']
        if halo:
            out += ['add r30.xy, r24, r18', 'add r31.xy, r24, -r18']
            out += ['texld r30, r30.xyxy, s1', 'texld r31, r31.xyxy, s1', 'min r31.x, r31.x, r30.x']
            if all_four:
                out += [f'if_eq {DOF_CONTROL}.z, c1.x',
                        'add r30.xy, r24, r18.zwzw', 'texld r30, r30.xyxy, s1', 'min r31.x, r31.x, r30.x',
                        'add r30.xy, r24, -r18.zwzw', 'texld r30, r30.xyxy, s1', 'min r31.x, r31.x, r30.x',
                        'endif']
            out += ['pow r31.x, c209.z_abs, r31.x', 'mul r31.x, r31.x, c209.w']
            out += f2_lines('r31.x', 'r30.x')
            out += ['mul_sat r30.x, r30.x, r28.w', 'lrp r25.xyz, r30.x, r25, r3']
        out += [f'mov r26.x, {wx}.{"xyz"[i]}', f'mul r26.x, r26.x, {wy}.{"xyz"[j]}',
                f'mul {acc}.xyz, r25, r26.x' if first else f'mad {acc}.xyz, r25, r26.x, {acc}']
        return out
    out = read(0, 0, True, True) + [f'if_ne {DOF_CONTROL}.y, c1.x']
    for i, j in ((0, 1), (1, 0), (1, 1)):
        out += read(i, j, False, True)
    out.append(f'if_ne {DOF_CONTROL}.z, c1.x')
    for i, j in ((0, 2), (1, 2), (2, 0), (2, 1), (2, 2)):
        out += read(i, j, False)
    out += ['endif', 'endif',
            f'dp3 r26.x, {acc}, {acc}', 'rcp r26.x, r26.x', f'cmp {acc}.xyz, -r26.x_abs, c1.x, {acc}']
    return out


def dof_lines(switch=DOF_CONTROL + '.x'):
    """1.2.0.59's depth of field share on r3 (the pixel as the Definition Off part left it), with FusionFix's
    distance; an outlier (r29.x >= 0, already the stipple taps' average) only when c107.w != 0 (its taps are not the
    depth of field's: 1.2.0.59 gives an outlier the average of the very taps its depth of field blends with).
    Drawn when 'switch' is not 0: the composite's is c107.x; the pass's (dof_pass_program) c123.x."""
    out = [f'if_ne {switch}, c1.x',
           'texld r25, v0, s1',                     # FusionFix: log depth (pre-alpha copy when it has one)
           'pow r26.x, c209.z_abs, r25.x', 'mul r16.x, r26.x, c209.w', 'mov r28.x, r16.x',   # straight ahead
           'if_ne -c210.y_abs, c210.y_abs',         # FusionFix's volumetric fog: the distance along the view ray
           'mad r26.xyz, v1, -r16.x, c14.x', 'dp3 r26.x, r26, r26', 'rsq r26.x, r26.x', 'rcp r16.x, r26.x',
           'endif',
           # 1.2.0.59: mad r0.x, d, -dofDist.w; mad r0.x, dofDist.y, -0.5, r0.x; max; * 1 / dofDist.z; lrp; min; ^2
           'add r16.y, r16.x, -c78.w', 'mov r26.y, c2.z', 'mad r16.y, c78.y, -r26.y, r16.y',
           'max r16.y, r16.y, c1.x', 'rcp r16.z, c78.z', 'mul r16.y, r16.y, r16.z',
           f'lrp r16.z, r16.y, {DOF_BLUR}.z, {DOF_BLUR}.y', f'min r16.y, {DOF_BLUR}.z, r16.z',
           'mul r16.x, r16.y, r16.y',
           'if_ne r16.x, c1.x',
           'mov r26.w, c2.y', f'cmp r16.w, r29.x, {DOF_CONTROL}.w, r26.w',   # outlier: c107.w; otherwise 1
           'if_ne r16.w, c1.x']
    out.append(f'if_ne {DOF_HALO}.x, c1.x')          # the halo fix: every read weighed (not 1.2.0.59)
    out += f2_lines('r28.x', 'r28.y')               # the pixel's f^2, straight ahead
    out += ['max r28.y, r28.y, c14.x', 'rcp r28.w, r28.y', f'mul r28.w, r28.w, {DOF_HALO}.y',
            f'mul r18, c76.xyxy, {DOF_HALO}.zzzw']
    for t in range(4):
        out += dof_tap_lines(t, True)
    out.append('else')                              # 1.2.0.59's
    for t in range(4):
        out += dof_tap_lines(t, False)
    out.append('endif')
    out += ['mul r16.y, r16.x, c2.x',               # 1.2.0.59: f^2 / 4 for each tap, 1 - f^2 for the pixel
            'add r16.z, -r16.x, c2.y',
            'mul r17.xyz, r21, r16.y', 'mad r17.xyz, r3, r16.z, r17', 'mad r17.xyz, r22, r16.y, r17',
            'mad r17.xyz, r23, r16.y, r17', 'mad r3.xyz, r27, r16.y, r17',
            'endif', 'endif', 'endif']
    return out


def centre_lines():
    """Where the taps are read around - the pixel (v0) - and the centre the test compares, guarded the same way as
    the taps (1.2.0.59's r7), for its luminance: the pixel itself, or with the 720p test (c147.x != 0) the average
    of the box of s x s texels round it, c143-c146 its reads (c147.y: K >= 2)."""
    out = ['mov r16.xy, v0',
           f'if_ne {CENTRE}.x, c1.x',
           f'mad r24.xy, c76, c{CENTRE_BASE}, v0', 'texld r25, r24, s2', f'mul r17.xyz, r25, c{CENTRE_BASE}.z',
           f'if_ne {CENTRE}.y, c1.x']
    for slot in (1, 2, 3):
        out += [f'mad r24.xy, c76, c{CENTRE_BASE + slot}, v0', 'texld r25, r24, s2',
                f'mad r17.xyz, r25, c{CENTRE_BASE + slot}.z, r17']
    out += ['endif',
            'dp3 r26.x, r17, r17', 'rcp r26.x, r26.x', 'cmp r28.xyz, -r26.x_abs, c1.x, r17',
            'else',
            'dp3 r26.x, r3, r3', 'rcp r26.x, r26.x', 'cmp r28.xyz, -r26.x_abs, c1.x, r3',
            'endif']
    return out


def edge_lines(control=EDGE_CONTROL):
    """The Xbox 360's 2x MSAA edge blend ('control' != 0; with 2, only while Definition is Off; the composite's
    control is c197.w, the depth of field pass's c123.y): 1.2.0.59's mask
    blend, which the 360 runs on the edge codes its edge pass writes into G-buffer 2's alpha (the mod's MSAA writes
    them there the same way): code k (GBuffer2.w * 256 = k * 256 / 255) picks the bucket (0,2] tap A, (2,4] B,
    (4,8] C, (8,256] D, and the pixel becomes (pixel * 0.5 + that tap * 0.5) / (0.5 + 0.5); code 0 leaves it alone.
    1.2.0.59's instructions in its order with its constants (c125-c127 = its c4, c3, c7), the taps per pixel (an
    MSAA edge is a screen pixel's) - bilinear reads at the 4 offsets times TexelSize - guarded as it guards them."""
    out = [f'if_ne {control}, c1.x',
           f'add r26.x, {control}, -c2.y', f'mul r26.x, r26.x, {DEFINITION}',   # 2 and Definition On: skip
           'if_eq r26.x, c1.x',
           'mad r24.xy, c76, c125, v0', 'texld r21, r24, s2',             # A (-0.5, -1.5)
           'mad r24.xy, c76, c125.zxzw, v0', 'texld r22, r24, s2',        # B (1.5, -0.5)
           'mad r24.xy, c76, c125.wzzw, v0', 'texld r23, r24, s2',        # C (0.5, 1.5)
           'mad r24.xy, c76, c125.ywzw, v0', 'texld r27, r24, s2']        # D (-1.5, 0.5)
    for acc in ('r21', 'r22', 'r23', 'r27'):
        out += [f'dp3 r26.x, {acc}, {acc}', 'rcp r26.x, r26.x', f'cmp {acc}.xyz, -r26.x_abs, c1.x, {acc}']
    out += ['dp3 r26.x, r3, r3', 'rcp r26.x, r26.x', 'cmp r17.xyz, -r26.x_abs, c1.x, r3',   # the pixel (r7)
            'texld r26, v0, s0',                    # G-buffer 2: the edge code in alpha
            'mov r26.z, c127.x',                    # 256
            'mad r30, r26.w, -r26.z, c126', 'cmp r30, r30, c2.y, c2.w',
            'mad r16, r26.w, -c127.x, c127.yzwx', 'cmp r16, r16, -c2.y, -c2.w',
            'add r30, r30, r16', 'mul r30, r30, c125.x',
            'dp4 r16.x, r30, c2.y', 'add r16.x, r16.x, c125.w', 'rcp r16.x, r16.x',
            'mul r26.xzw, r21.xyyz, r30.x', 'mad r18.xyz, r17, c125.w, r26.xzw',
            'mad r18.xyz, r22, r30.y, r18', 'mad r18.xyz, r23, r30.z, r18', 'mad r18.xyz, r27, r30.w, r18',
            'mul r18.xyz, r16.x, r18',
            'endif', 'endif']
    return out


def stipple_lines(switch):
    """1.2.0.59's stipple smoothing of the pixel in r3, when c196.<switch> is not 0: r29.x >= 0 for an outlier (the
    pixel's brightness stands out from the taps' mean more than the taps differ among themselves) and r31 the taps'
    average, in 1.2.0.59's order. The composite's switch is c196.z; the pass's (pass_program) c196.w."""
    out = [f'if_ne {CONTROL}.{switch}, c1.x']
    out += centre_lines()
    for t in range(4):
        out += tap_lines(t)
    out += [
        'dp3 r29.x, r28, c1.yzw',
        'dp3 r30.x, r21, c1.yzw', 'dp3 r30.y, r22, c1.yzw', 'dp3 r30.z, r23, c1.yzw', 'dp3 r30.w, r27, c1.yzw',
        'dp4 r29.y, r30, c2.x',                     # mean
        'add r30, r30, -r29.y',
        'dp4 r29.z, r30, r30',                      # spread of the taps
        'add r29.x, r29.x, -r29.y',
        'mad r29.x, r29.x, r29.x, -r29.z',          # >= 0: outlier
        'mul r31.xyz, r21, c2.x', 'mad r31.xyz, r22, c2.x, r31', 'mad r31.xyz, r23, c2.x, r31',
        'mad r31.xyz, r27, c2.x, r31',              # the 4-tap average, in 1.2.0.59's order
        'endif']
    return out


def pass_program():
    """The stipple smoothing as a pass of its own (definition/stipple_pass.c draws it in place of FusionFix's stipple
    filter, in FusionFix's pass before the composite): the same test and the same reads as in the composite, on
    the scene FusionFix hands its filter (s2), with the composite's constants; switch c196.w, and only with
    Definition Off (c223.z = 0) - otherwise the pixel as it is. Output alpha 1, as FusionFix's filter."""
    out = ['ps_3_0'] + list(NEEDED_DEFS) + ['dcl_texcoord v0.xy', 'dcl_2d s2']
    out += ['texld r3, v0, s2',                     # the pixel
            'mov r24.zw, c1.x',                     # the read position's unused components, set once
            'mov r31.xyz, r3', 'mov r29.x, -c2.y',  # not an outlier (no test made)
            f'if_eq {DEFINITION}, c1.x']            # Definition Off (FusionFix's setting)
    out += stipple_lines('w')
    out += ['endif',
            'cmp oC0.xyz, r29.x, r31, r3',          # outlier: the average; otherwise the pixel
            'mov oC0.w, c2.y']
    return out


def dof_pass_program():
    """The depth of field as a pass of its own (definition/passes.c draws it in place of FusionFix's depth of field
    pass, dof_coc, before the composite, so that the composite's motion blur reads the blurred picture): the same
    code as in the composite, on the scene (s2) and the depth (s1) FusionFix hands its pass, with the composite's
    constants; switch c123.x. No pixel counts as an outlier here (the stipple smoothing has been drawn before).
    The depth of field comes after the MSAA edge blend and the static blur, as in the composite: the pass draws
    those two first, on the pixel (the composite's code; switches c123.y and c123.z, G-buffer 2 on s0 as FusionFix's
    passes have it), and the composite leaves them out when this pass has drawn (definition.c).
    As FusionFix's pass does: while its map menu blurs the background (c221.z), its blurred picture (s8) instead;
    output alpha 1."""
    out = ['ps_3_0'] + list(NEEDED_DEFS) + [DOF_DEF] + list(EDGE_DEFS)
    out += ['dcl_texcoord v0.xy', 'dcl_texcoord1 v1.xyz', 'dcl_2d s0', 'dcl_2d s1', 'dcl_2d s2', 'dcl_2d s8']
    out += ['texld r3, v0, s2',                     # the pixel
            'mov r24.zw, c1.x',                     # the read position's unused components, set once
            'mov r18.xyz, r3',                      # the pixel without the edge blend or the static blur
            'mov r29.x, -c2.y']                     # not an outlier
    out += edge_lines(DOF_PASS_EDGE)
    out += [f'if_eq {DEFINITION}, c1.x',            # Definition Off (FusionFix's setting)
            f'if_ne {DOF_PASS_STATIC}, c1.x']
    out += static_lines()
    out += ['endif', 'endif',
            'mov r3.xyz, r18']                      # the pixel as those two left it
    out += dof_lines(DOF_PASS)
    out += ['texld r25, v0, s8',                    # FusionFix's blurred picture, for its map menu
            f'cmp oC0.xyz, -{MAP_MENU}_abs, r3, r25',
            'mov oC0.w, c2.y']
    return out


# the two pass programs: the option that writes each, its C array, what it draws, the function that gives its text
PASS_HEADERS = {
    '--pass': ('g_stipple_pass_code', 'the stipple smoothing', 'pass_program'),
    '--dof-pass': ('g_dof_pass_code', 'the depth of field', 'dof_pass_program'),
}


def write_pass_header(option, path):
    """a pass program assembled, as a C array (definition/stipple_pass_code.h, dof_pass_code.h); returns its
    instruction count"""
    import struct
    name, what, function = PASS_HEADERS[option]
    lines = globals()[function]()
    tokens = [0xffff0300]
    for l in lines[1:]:
        tokens += asm(l)
    tokens.append(0x0000ffff)
    blob = struct.pack('<%dI' % len(tokens), *tokens)
    assert [x.strip() for x in disasm(blob, 'ps')] == lines, 'round trip'
    with open(path, 'w', newline='\n') as o:
        o.write('/* Generated by tools/build_definition.py %s: %s as a pass of its own (ps_3_0, %d\n'
                '   instructions; its text is %s there). Not to be edited by hand. */\n'
                % (option, what, len(lines) - 1, function + '()'))
        o.write('static const u32 %s[%d] = {' % (name, len(tokens)))
        for i, t in enumerate(tokens):
            o.write(('\n    ' if i % 8 == 0 else ' ') + '0x%08x,' % t)
        o.write('\n};\n')
    return len(lines) - 1


def block():
    """everything put into a composite program, right after it reads the pixel (r3)"""
    out = ['mov r24.zw, c1.x',                      # the read position's unused components, set once
           'mov r18.xyz, r3',                       # the pixel without the static blur
           'mov r31.xyz, r3', 'mov r29.x, -c2.y',   # not an outlier (no test made)
           ] + edge_lines() + [
           f'if_eq {DEFINITION}, c1.x',             # Definition Off (FusionFix's setting)
           f'if_ne {STATIC_CONTROL}.z, c1.x']
    out += static_lines()
    out.append('endif')
    out += stipple_lines('z')
    out += ['endif',
            'cmp r3.xyz, r29.x, r31, r18']          # outlier: the average; otherwise the (statically blurred) pixel
    out += dof_lines()                              # then the depth of field (FusionFix's menu, not Definition)
    return out


def patch_program(code):
    """one composite program with block() put in; checks first that the program uses none of the registers and
    constants the block needs, and afterwards that the result disassembles to exactly the intended text"""
    c = sunpatch.Code(code)
    lines = c.lines
    for d in NEEDED_DEFS:
        assert d in lines, d
    used = {int(tok[1:]) for l in lines for tok in l.replace(',', ' ').replace('.', ' ').split()
            if tok.startswith('r') and tok[1:].isdigit()}
    assert not used & set(FREE_TEMPS), used & set(FREE_TEMPS)
    for l in lines:                                  # no shader constant of ours is defined or read already
        for n in OURS:
            assert f'{n},' not in l + ',' and f'{n}.' not in l and not l.endswith(n), (n, l)
        assert not l.startswith(('def c223', 'def c209', 'def c210', 'def c78', 'def c76')), l   # read from the device
        assert 'v1' not in l.replace(',', ' ').replace('.', ' ').split() and not l.startswith('dcl_texcoord1'), l
    at = lines.index(ANCHOR)
    assert lines.count(ANCHOR) == 1
    vdcl = lines.index('dcl_texcoord v0.xy')         # the view ray, texcoord1 of the composite's vertex shader
    head = [(DOF_DEF, asm(DOF_DEF))] + [(d, asm(d)) for d in EDGE_DEFS]
    assert 'dcl_2d s0' in lines                      # FusionFix's composite declares G-buffer 2's sampler (unread)
    new = [(l, asm(l)) for l in block()]
    dcl = [('dcl_texcoord1 v1.xyz', asm('dcl_texcoord1 v1.xyz'))]
    c.items = head + c.items[:vdcl + 1] + dcl + c.items[vdcl + 1:at + 1] + new + c.items[at + 1:]
    blob = c.blob()
    # the new program disassembles back to exactly the intended text
    back = [l.strip() for l in disasm(blob, 'ps')[1:]]
    assert back == ([DOF_DEF] + list(EDGE_DEFS) + lines[:vdcl + 1] + ['dcl_texcoord1 v1.xyz'] +
                    lines[vdcl + 1:at + 1] +
                    [l for l, _ in new] + lines[at + 1:]), 'round trip'
    return blob, len(new) + 2 + len(EDGE_DEFS)


def build(src, dst):
    """FusionFix's rage_postfx.fxc (src) with every composite program patched, written to dst"""
    data = open(src, 'rb').read()
    shaders, rest = parse_fxc(data)
    assert wd_transplant.write_container(shaders, rest) == data
    report = []
    for s in shaders:
        if s.stage == 'ps' and s.index in PASSES:
            s.code, n = patch_program(s.code)
            report.append((s.index, n, len(s.code)))
    assert [r[0] for r in report] == list(PASSES)
    out = wd_transplant.write_container(shaders, rest)
    open(dst, 'wb').write(out)
    return report


if __name__ == '__main__':
    if sys.argv[1] in PASS_HEADERS:                 # build_definition.py --pass / --dof-pass <header>
        print('pass: %d instructions' % write_pass_header(sys.argv[1], sys.argv[2]))
        sys.exit(0)
    for r in build(sys.argv[1], sys.argv[2]):
        print('ps%d: %d instructions added, %d bytes' % r)
