"""Symbolic evaluation of ps_3_0 programs (disassembly text from d3d9.disasm), for comparing what two programs
compute: every register component becomes an expression over the program's inputs (by declared semantic), device
constants, literal values (local defs, as float32 bits) and texture reads.

Expressions are hash-consed: a node is the hash of its operation and its operands' hashes, so the same computation
in two programs has the same node. Exact by construction: two nodes are equal only for the same operations on the
same operands; the only rewriting is the operand order of the commutative add/mul/min/max (IEEE add and multiply
are exactly commutative) and negation / abs folded into literal values. Evaluation stops at the first
flow-control instruction.
"""
import hashlib
import re
import struct

COMP = 'xyzw'
FLOW = {'if', 'if_lt', 'if_gt', 'if_ge', 'if_le', 'if_eq', 'if_ne', 'ifc', 'else', 'endif', 'loop', 'endloop',
        'rep', 'endrep', 'break', 'breakc', 'break_lt', 'break_gt', 'break_ge', 'break_le', 'break_eq', 'break_ne',
        'call', 'callnz', 'ret', 'label'}
NODES = {}                                         # hash -> (op, operands...) for printing / walking


def node(op, *kids):
    h = hashlib.blake2b(repr((op,) + kids).encode(), digest_size=12).hexdigest()
    if h not in NODES:
        NODES[h] = (op,) + kids
    return h


def f32(v):
    return struct.unpack('<I', struct.pack('<f', v))[0]


def lit(bits):
    return node('lit', bits)


def is_lit(e):
    return NODES[e][0] == 'lit'


def neg(e):
    n = NODES[e]
    if n[0] == 'lit':
        return lit(n[1] ^ 0x80000000)
    if n[0] == 'neg':
        return n[1]
    return node('neg', e)


def absval(e):
    n = NODES[e]
    if n[0] == 'lit':
        return lit(n[1] & 0x7fffffff)
    return node('abs', e)


class Operand:
    __slots__ = ('neg', 'reg', 'swz', 'abs')

    def __init__(self, text):
        t = text.strip()
        self.neg = t.startswith('-')
        if self.neg:
            t = t[1:]
        self.abs = t.endswith('_abs')
        if self.abs:
            t = t[:-4]
        m = re.fullmatch(r'([A-Za-z]+\d*)(?:\.([xyzw]{1,4}))?', t)
        assert m, text
        self.reg = m.group(1)
        s = m.group(2) or 'xyzw'
        self.swz = (s + s[-1] * 4)[:4]


def split_ops(line):
    parts = line.split(None, 1)
    return parts[0], ([a.strip() for a in parts[1].split(',')] if len(parts) > 1 else [])


class Program:
    def __init__(self, lines, device=None):
        self.device = device or {}                 # device constant 'c198' -> 4 float32 bit values
        self.lines = [l.strip() for l in lines if l.strip()]
        self.defs, self.inputs, self.samplers = {}, {}, {}
        for l in self.lines:
            if l.startswith(('defi ', 'defb ')):
                continue
            if l.startswith('def '):
                _, a = split_ops(l)
                self.defs[a[0]] = tuple(f32(float(x)) for x in a[1:5])
            elif l.startswith('dcl'):
                op, a = split_ops(l)
                reg = a[0].split('.')[0] if a else ''
                if reg.startswith('v'):
                    self.inputs[reg] = op
                elif reg.startswith('s'):
                    self.samplers[reg] = op
        self.body = [i for i, l in enumerate(self.lines) if not l.startswith(('def', 'dcl', 'ps_', 'vs_'))]

    def src(self, regs, text):
        o = Operand(text)
        out = []
        for c in o.swz:
            r, k = o.reg, COMP.index(c)
            if r in regs:
                e = regs[r][k]
            elif r in self.defs:
                e = lit(self.defs[r][k])
            elif r in self.device:
                e = lit(self.device[r][k])
            elif r.startswith('c'):
                e = node('c', int(r[1:]), c)
            elif r in ('vPos', 'vFace'):
                e = node(r, c)
            elif r.startswith('v'):
                e = node('in', self.inputs.get(r, r), c)
            else:
                e = node('undef', r, c)
            if o.abs:
                e = absval(e)
            if o.neg:
                e = neg(e)
            out.append(e)
        return out

    def step(self, regs, i):
        """applies line i to regs (dict reg -> 4 nodes); returns False at flow control"""
        l = self.lines[i]
        op, args = split_ops(l)
        if op in FLOW:
            return False
        if op == 'texkill':
            return True
        sat = op.endswith('_sat')
        if sat:
            op = op[:-4]
        dreg, _, mask = args[0].partition('.')
        mask = mask or 'xyzw'
        s = [self.src(regs, a) for a in args[1:]]
        res = compute(op, s, args)
        if sat:
            res = [node('sat', e) for e in res]
        cur = list(regs.get(dreg, [node('undef', dreg, c) for c in COMP]))
        for c in mask:
            cur[COMP.index(c)] = res[COMP.index(c)]
        regs[dreg] = cur
        return True

    def run(self, on_step=None):
        """evaluates the body until flow control; on_step(i, regs) after each line (texkill included).
        Returns (regs, index of the first line not evaluated)."""
        regs = {}
        for i in self.body:
            if not self.step(regs, i):
                return regs, i
            if on_step:
                on_step(i, regs)
        return regs, len(self.lines)

    def run_all(self, on_step=None):
        """evaluates the whole body, flow control included. if/else/endif: the registers after endif are
        sel(condition, then, else) where they differ; a loop's (rep/loop) written registers are opaque values
        (per loop and register) inside and after it. Returns (regs, kills): kills is a list of
        (line, path, operand vec node), path the node of the enclosing conditions. on_step(i, regs, path)."""
        regs, kills, stack, path = {}, [], [], ()
        loops = 0                                       # loops are named by their order (not their line)
        body = self.body
        k = 0
        while k < len(body):
            i = body[k]
            op, args = split_ops(self.lines[i])
            if op.startswith('if'):
                if op == 'if':
                    cond = node('ifb', args[0])
                    static = None
                else:
                    a, b = (self.src(regs, x)[0] for x in args)
                    cond = node(op, a, b)
                    static = static_compare(op, a, b)
                if static is None:
                    stack.append(['if', cond, {r: list(v) for r, v in regs.items()}, None])
                    path = path + ((cond, 1),)
                elif static:
                    stack.append(['static', None, None, None])
                else:                                   # not taken: on at its else, or past its endif
                    j = match(body, self.lines, k)
                    if split_ops(self.lines[body[j]])[0] == 'else':
                        stack.append(['static', None, None, None])
                    k = j
            elif op == 'else' and stack[-1][0] == 'static':
                k = match(body, self.lines, k)          # the taken branch ended: past the endif
                stack.pop()
            elif op == 'endif' and stack[-1][0] == 'static':
                stack.pop()
            elif op == 'else':
                fr = stack[-1]
                fr[3] = regs
                regs = {r: list(v) for r, v in fr[2].items()}
                path = path[:-1] + ((fr[1], 0),)
            elif op == 'endif':
                fr = stack.pop()
                cond, before, then = fr[1], fr[2], fr[3]
                if then is None:                    # no else: the else branch is "before"
                    then, other = regs, before
                else:
                    other = regs
                merged = {}
                for r in set(then) | set(other):
                    tv = then.get(r, [node('undef', r, c) for c in COMP])
                    ov = other.get(r, [node('undef', r, c) for c in COMP])
                    merged[r] = [t if t == o else node('sel', cond, t, o) for t, o in zip(tv, ov)]
                regs = merged
                path = path[:-1]
            elif op in ('rep', 'loop'):
                depth, j = 1, k + 1
                written = set()
                while depth:
                    o2, a2 = split_ops(self.lines[body[j]])
                    if o2 in ('rep', 'loop'):
                        depth += 1
                    elif o2 in ('endrep', 'endloop'):
                        depth -= 1
                    elif a2 and o2 not in FLOW and o2 != 'texkill':
                        written.add(a2[0].split('.')[0])
                    j += 1
                loops += 1
                for r in written:
                    regs[r] = [node('loop', loops, r, c) for c in COMP]
                stack.append(['loop', node('loopat', loops), written, None])
                path = path + ((node('loopat', loops), 1),)
            elif op in ('endrep', 'endloop'):
                fr = stack.pop()
                for r in fr[2]:
                    regs[r] = [node('afterloop', fr[1], r, c) for c in COMP]
                path = path[:-1]
            elif op.startswith('break'):
                pass
            elif op in ('call', 'callnz', 'ret', 'label'):
                raise ValueError('subroutines are not handled: ' + self.lines[i])
            elif op == 'texkill':
                kills.append((i, node('path', *[x for c in path for x in c]), node('vec', *self.src(regs, args[0]))))
            else:
                self.step(regs, i)
            if on_step:
                on_step(i, regs, path)
            k += 1
        assert not stack, 'unbalanced flow control'
        return regs, kills

def static_compare(op, a, b):
    """the result of if_<comp> a, b when both are literal values, else None"""
    na, nb = NODES[a], NODES[b]
    if na[0] != 'lit' or nb[0] != 'lit':
        return None
    x = struct.unpack('<f', struct.pack('<I', na[1]))[0]
    y = struct.unpack('<f', struct.pack('<I', nb[1]))[0]
    return {'if_gt': x > y, 'if_lt': x < y, 'if_ge': x >= y, 'if_le': x <= y, 'if_eq': x == y, 'if_ne': x != y}[op]


def match(body, lines, k):
    """from the if (or else) at body[k]: the index in body of its else (if any, from an if) or its endif"""
    depth, j = 0, k + 1
    start = split_ops(lines[body[k]])[0]
    while True:
        o = split_ops(lines[body[j]])[0]
        if o.startswith('if'):
            depth += 1
        elif o == 'endif':
            if depth == 0:
                return j
            depth -= 1
        elif o == 'else' and depth == 0 and start != 'else':
            return j
        j += 1


def compute(op, s, args):
    if op == 'mov':
        return s[0]
    if op in ('add', 'mul', 'min', 'max'):
        return [node(op, *sorted((a, b))) for a, b in zip(s[0], s[1])]
    if op == 'mad':
        return [node('mad', *sorted((a, b)), c) for a, b, c in zip(*s)]
    if op in ('frc', 'rcp', 'rsq', 'log', 'exp', 'abs'):
        return [node(op, e) for e in s[0]]
    if op == 'cmp':
        out = []
        for a, b, c in zip(*s):
            n = NODES[a]
            if n[0] == 'lit':
                v = struct.unpack('<f', struct.pack('<I', n[1]))[0]
                out.append(b if v >= 0 else c)
            else:
                out.append(node('cmp', a, b, c))
        return out
    if op == 'lrp':
        return [node(op, a, b, c) for a, b, c in zip(*s)]
    if op == 'dp3':
        return [node('dp3', *(s[0][:3] + s[1][:3]))] * 4
    if op == 'dp4':
        return [node('dp4', *(s[0] + s[1]))] * 4
    if op == 'dp2add':
        return [node('dp2add', s[0][0], s[0][1], s[1][0], s[1][1], s[2][0])] * 4
    if op in ('texld', 'texldl', 'texldp', 'texldb'):
        coord = node('vec', *s[0])
        return [node(op, args[-1], coord, c) for c in COMP]
    flat = node('vec', *[x for v in s for x in v])
    return [node(op, flat, c) for c in COMP]


def walk(e, seen=None):
    """all nodes reachable from e"""
    if seen is None:
        seen = set()
    stack = [e]
    while stack:
        x = stack.pop()
        if x in seen:
            continue
        seen.add(x)
        for k in NODES[x][1:]:
            if isinstance(k, str) and k in NODES:
                stack.append(k)
    return seen


def uses(e, pred):
    return any(pred(NODES[x]) for x in walk(e))


def show(e, depth=6):
    n = NODES[e]
    if n[0] == 'lit':
        return repr(struct.unpack('<f', struct.pack('<I', n[1]))[0])
    if n[0] in ('c', 'vPos', 'in', 'undef', 'vFace'):
        return ''.join(str(x) for x in n[1:]) if n[0] != 'c' else 'c%d.%s' % n[1:]
    if depth == 0:
        return '...'
    kids = [show(k, depth - 1) if isinstance(k, str) and k in NODES else str(k) for k in n[1:]]
    return '%s(%s)' % (n[0], ', '.join(kids))
