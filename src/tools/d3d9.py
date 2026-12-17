"""Minimal RAGE .fxc (rgxa) container reader and D3D9 shader model 3 disassembler."""
import struct

OPS = {0: 'nop', 1: 'mov', 2: 'add', 3: 'sub', 4: 'mad', 5: 'mul', 6: 'rcp', 7: 'rsq', 8: 'dp3', 9: 'dp4',
       10: 'min', 11: 'max', 12: 'slt', 13: 'sge', 14: 'exp', 15: 'log', 16: 'lit', 17: 'dst', 18: 'lrp',
       19: 'frc', 20: 'm4x4', 21: 'm4x3', 22: 'm3x4', 23: 'm3x3', 24: 'm3x2', 25: 'call', 26: 'callnz',
       27: 'loop', 28: 'ret', 29: 'endloop', 30: 'label', 31: 'dcl', 32: 'pow', 33: 'crs', 34: 'sgn',
       35: 'abs', 36: 'nrm', 37: 'sincos', 38: 'rep', 39: 'endrep', 40: 'if', 41: 'if', 42: 'else',
       43: 'endif', 44: 'break', 45: 'break', 46: 'mova', 47: 'defb', 48: 'defi', 65: 'texkill',
       66: 'texld', 80: 'cnd', 81: 'def', 88: 'cmp', 90: 'dp2add', 91: 'dsx', 92: 'dsy', 93: 'texldd',
       94: 'setp', 95: 'texldl', 96: 'breakp'}
CMP = {1: '_gt', 2: '_eq', 3: '_ge', 4: '_lt', 5: '_ne', 6: '_le'}
USAGE = ['position', 'blendweight', 'blendindices', 'normal', 'psize', 'texcoord', 'tangent', 'binormal',
         'tessfactor', 'positiont', 'color', 'fog', 'depth', 'sample']
NO_DEST = {'if', 'else', 'endif', 'rep', 'endrep', 'loop', 'endloop', 'break', 'breakp', 'call',
           'callnz', 'ret', 'label', 'nop'}


class Shader:
    def __init__(self, stage, index, params, code):
        self.stage, self.index, self.params, self.code = stage, index, params, code


def parse_fxc(data):
    assert data[:4] == b'rgxa', 'not a rgxa file'
    pos = 4
    shaders = []
    for stage in ('vs', 'ps'):
        count = data[pos]
        pos += 1
        for i in range(count):
            npar = data[pos]
            pos += 1
            params = []
            for _ in range(npar):
                ptype, extra, reg, nlen = data[pos], data[pos + 1], struct.unpack_from('<H', data, pos + 2)[0], data[pos + 4]
                pos += 5
                name = data[pos:pos + nlen - 1].decode('latin1')
                pos += nlen
                params.append((ptype, extra, reg, name))
            size = struct.unpack_from('<H', data, pos)[0]
            pos += 4
            code = data[pos:pos + size]
            pos += size
            shaders.append(Shader(stage, i, params, code))
    return shaders, data[pos:]


def tokens(code):
    return list(struct.unpack('<%dI' % (len(code) // 4), code))


def instructions(code):
    """Yield (offset, opcode_token, [param tokens]) skipping version, comments and end."""
    t = tokens(code)
    i = 1
    while i < len(t):
        tok = t[i]
        op = tok & 0xffff
        if tok == 0x0000ffff:
            break
        if op == 0xfffe:
            i += 1 + ((tok >> 16) & 0x7fff)
            continue
        n = (tok >> 24) & 0xf
        yield i, tok, t[i + 1:i + 1 + n]
        i += 1 + n


def regtype(tok):
    return ((tok >> 28) & 7) | (((tok >> 11) & 3) << 3)


def regname(tok, stage):
    ty, n = regtype(tok), tok & 0x7ff
    if ty == 0: return f'r{n}'
    if ty == 1: return f'v{n}'
    if ty == 2: return f'c{n}'
    if ty == 3: return f'a{n}' if stage == 'vs' else f't{n}'
    if ty == 4: return ['oPos', 'oFog', 'oPts'][n]
    if ty == 6: return f'o{n}'
    if ty == 7: return f'i{n}'
    if ty == 8: return f'oC{n}'
    if ty == 9: return 'oDepth'
    if ty == 10: return f's{n}'
    if ty == 14: return f'b{n}'
    if ty == 15: return 'aL'
    if ty == 17: return ['vPos', 'vFace'][n]
    if ty == 19: return f'p{n}'
    return f'?{ty}_{n}'


SW = 'xyzw'


def src(params, k, stage):
    tok = params[k]
    s = regname(tok, stage)
    used = 1
    if tok & (1 << 13):
        a = params[k + 1]
        s = s[0] + f'[{regname(a, stage)}.{SW[(a >> 16) & 3]} + {tok & 0x7ff}]'
        used = 2
    sw = ''.join(SW[(tok >> (16 + 2 * j)) & 3] for j in range(4))
    if sw != 'xyzw':
        if len(set(sw)) == 1: sw = sw[0]
        else:
            while len(sw) > 1 and sw[-1] == sw[-2]: sw = sw[:-1]
        s += '.' + sw
    mod = (tok >> 24) & 0xf
    if mod == 1: s = '-' + s
    elif mod == 11: s = s + '_abs'
    elif mod == 12: s = '-' + s + '_abs'
    elif mod == 13: s = '!' + s
    elif mod: s += f'_mod{mod}'
    return s, used


def dst(tok, stage):
    s = regname(tok, stage)
    mask = (tok >> 16) & 0xf
    if mask != 0xf:
        s += '.' + ''.join(SW[j] for j in range(4) if mask & (1 << j))
    return s


def disasm(code, stage):
    out = []
    ver = tokens(code)[0]
    out.append(f'{stage}_{(ver >> 8) & 0xff}_{ver & 0xff}')
    indent = 0
    for _, tok, p in instructions(code):
        op = tok & 0xffff
        name = OPS.get(op, f'op{op}')
        ctrl = (tok >> 16) & 0xff
        if name in ('endif', 'endrep', 'endloop', 'else'):
            indent -= 1
        pad = '  ' * max(indent, 0)
        if name == 'def':
            vals = struct.unpack('<4f', struct.pack('<4I', *p[1:5]))
            line = f'def {regname(p[0], stage)}, ' + ', '.join(f'{v:.9g}' for v in vals)
        elif name == 'defi':
            line = f'defi {regname(p[0], stage)}, ' + ', '.join(str(struct.unpack("<i", struct.pack("<I", v))[0]) for v in p[1:5])
        elif name == 'defb':
            line = f'defb {regname(p[0], stage)}, {p[1]}'
        elif name == 'dcl':
            d, r = p[0], p[1]
            if regtype(r) == 10:
                kind = {2: '_2d', 3: '_cube', 4: '_volume'}.get((d >> 27) & 0xf, '')
                line = f'dcl{kind} {dst(r, stage)}'
            elif regtype(r) == 17:
                line = f'dcl {dst(r, stage)}'
            else:
                u, ui = d & 0x1f, (d >> 16) & 0xf
                line = f'dcl_{USAGE[u]}{ui or ""} {dst(r, stage)}'
        else:
            if op in (41, 45, 94):
                name += CMP.get(ctrl, '')
            if op == 66:
                name += {1: 'p', 2: 'b'}.get(ctrl, '')
            args = []
            k = 0
            if name.split('_')[0] not in NO_DEST and p:
                mod = (p[0] >> 20) & 0xf
                if mod & 1: name += '_sat'
                if mod & 2: name += '_pp'
                args.append(dst(p[0], stage))
                k = 1
            while k < len(p):
                s, used = src(p, k, stage)
                args.append(s)
                k += used
            line = name + ' ' + ', '.join(args)
        out.append(pad + line)
        if name.startswith(('if', 'rep', 'loop', 'else')):
            indent += 1
    return out


def parse_techniques(rest):
    """Technique table at the end of an rgxa container: [count] then per technique
    [nlen][name\\0][npasses] per pass [vs][ps][nparams] per param [u32 type][u32 value].
    Located by trying offsets until a parse ends exactly at the end of the data."""
    import struct as _s
    def attempt(p):
        n = rest[p]; p += 1; out = []
        for _ in range(n):
            nl = rest[p]; p += 1
            name = rest[p:p + nl]
            if nl < 2 or name[-1:] != b'\0' or not all(32 <= c < 127 for c in name[:-1]): return None
            p += nl; np_ = rest[p]; p += 1; passes = []
            for _ in range(np_):
                vs, ps, npar = rest[p], rest[p + 1], rest[p + 2]; p += 3
                prm = [_s.unpack_from('<II', rest, p + 8 * k) for k in range(npar)]; p += 8 * npar
                passes.append((vs, ps, prm))
            out.append((name[:-1].decode(), passes))
            if p > len(rest): return None
        return out if p == len(rest) else None
    for p in range(len(rest) - 1, -1, -1):
        try:
            r = attempt(p)
        except IndexError:
            r = None
        if r: return r
    return None
