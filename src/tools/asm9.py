"""Tiny D3D9 SM3 assembler for the instruction syntax produced by d3d9.py."""
import struct
from d3d9 import OPS, CMP, USAGE

OPNUM = {v: k for k, v in OPS.items() if k not in (41, 45)}
SW = 'xyzw'


def _reg(name):
    if name == 'vPos': return 17, 0
    if name == 'vFace': return 17, 1
    if name == 'oDepth': return 9, 0
    if name.startswith('oC'): return 8, int(name[2:])
    kind = {'r': 0, 'v': 1, 'c': 2, 's': 10, 'o': 6, 'i': 7, 'b': 14}[name[0]]
    return kind, int(name[1:])


def _regbits(kind, num):
    return 0x80000000 | ((kind & 7) << 28) | ((kind >> 3) << 11) | num


def dst_token(text, mod=0):
    name, _, mask = text.partition('.')
    bits = 0xf if not mask else sum(1 << SW.index(ch) for ch in mask)
    return _regbits(*_reg(name)) | (bits << 16) | (mod << 20)


def src_token(text):
    mod = 0
    if text.startswith('-'):
        mod, text = 1, text[1:]
    name, _, sw = text.partition('.')
    if name.endswith('_abs'):
        name, mod = name[:-4], (12 if mod == 1 else 11)
    if sw.endswith('_abs'):
        sw, mod = sw[:-4], (12 if mod == 1 else 11)
    sw = sw or 'xyzw'
    sw = sw + sw[-1] * (4 - len(sw))
    swbits = sum(SW.index(ch) << (2 * i) for i, ch in enumerate(sw))
    return _regbits(*_reg(name)) | (swbits << 16) | (mod << 24)


def asm(line):
    """Assemble one instruction (or def) into a list of tokens."""
    line = line.strip()
    head, _, rest = line.partition(' ')
    args = [a.strip() for a in rest.split(',')] if rest.strip() else []
    if head == 'def':
        vals = [struct.unpack('<I', struct.pack('<f', float(v)))[0] for v in args[1:]]
        return [81 | (5 << 24), dst_token(args[0])] + vals
    if head == 'dcl':                                # a misc input with no usage: dcl vPos.xy, dcl vFace
        return [31 | (2 << 24), 0x80000000, dst_token(args[0])]
    if head in ('dcl_2d', 'dcl_cube', 'dcl_volume'): # a sampler: dcl_2d s0
        kind = {'dcl_2d': 2, 'dcl_cube': 3, 'dcl_volume': 4}[head]
        return [31 | (2 << 24), 0x80000000 | (kind << 27), dst_token(args[0])]
    if head.startswith('dcl_'):                      # an input or output with its usage: dcl_texcoord1 v1.xyz
        word = head[4:]
        usage = word.rstrip('0123456789')
        index = int(word[len(usage):] or 0)
        return [31 | (2 << 24), 0x80000000 | USAGE.index(usage) | (index << 16), dst_token(args[0])]
    parts = head.split('_')
    name, flags = parts[0], parts[1:]
    ctrl, mod = 0, 0
    for f in flags:
        if f == 'sat': mod |= 1
        elif f == 'pp': mod |= 2
        else:
            ctrl = {v[1:]: k for k, v in CMP.items()}[f]
    op = 41 if (name == 'if' and ctrl) else OPNUM[name]
    if name in ('if', 'else', 'endif'):
        params = [src_token(a) for a in args]
    else:
        params = [dst_token(args[0], mod)] + [src_token(a) for a in args[1:]]
    return [op | (ctrl << 16) | (len(params) << 24)] + params
