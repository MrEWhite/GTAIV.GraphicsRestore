"""A tiny SPIR-V module builder (only what the MSAA resolve shaders need)."""
import struct

OP = dict(Capability=17, ExtInstImport=11, MemoryModel=14, EntryPoint=15, ExecutionMode=16, Decorate=71,
          MemberDecorate=72, TypeVoid=19, TypeBool=20, TypeInt=21, TypeFloat=22, TypeVector=23, TypeImage=25,
          TypeStruct=30, TypePointer=32, TypeFunction=33, Constant=43, ConstantComposite=44, Variable=59,
          Function=54, Label=248, Return=253, FunctionEnd=56, Load=61, Store=62, AccessChain=65,
          VectorShuffle=79, CompositeConstruct=80, CompositeExtract=81, ConvertFToS=110, ConvertSToF=111,
          IAdd=128, FAdd=129, ISub=130, FSub=131, FMul=133, FDiv=136, IMul=132, Dot=148, VectorTimesScalar=142, Select=169,
          ShiftLeftLogical=196, BitwiseAnd=199, FOrdGreaterThan=186, FOrdGreaterThanEqual=190, ExtInst=12,
          ImageFetch=95, SLessThan=177, IEqual=170, Source=3, Name=5)


class Module:
    def __init__(self):
        self.next = 1
        self.sections = {k: [] for k in ('cap', 'ext', 'mem', 'entry', 'exec', 'debug', 'deco', 'types', 'code')}
        self.cache = {}

    def id(self):
        i = self.next
        self.next += 1
        return i

    def emit(self, section, op, *words):
        self.sections[section].append([((len(words) + 1) << 16) | OP[op]] + [w & 0xffffffff for w in words])

    @staticmethod
    def string(s):
        b = s.encode() + b'\0'
        b += b'\0' * (-len(b) % 4)
        return list(struct.unpack('<%dI' % (len(b) // 4), b))

    def type(self, key, op, *args):
        if key not in self.cache:
            i = self.id()
            self.emit('types', op, i, *args)
            self.cache[key] = i
        return self.cache[key]

    # types
    def void(self): return self.type('void', 'TypeVoid')
    def bool(self): return self.type('bool', 'TypeBool')
    def int(self): return self.type('int', 'TypeInt', 32, 1)
    def float(self): return self.type('float', 'TypeFloat', 32)
    def vec(self, t, n): return self.type(('vec', t, n), 'TypeVector', t, n)
    def ptr(self, sc, t): return self.type(('ptr', sc, t), 'TypePointer', sc, t)
    def fn(self, ret): return self.type(('fn', ret), 'TypeFunction', ret)
    def image_ms(self): return self.type('imgms', 'TypeImage', self.float(), 1, 0, 0, 1, 1, 0)

    def typed(self, key, op, t, *args):           # result type first, then the result id (constants)
        if key not in self.cache:
            i = self.id()
            self.emit('types', op, t, i, *args)
            self.cache[key] = i
        return self.cache[key]

    def const(self, t, bits):
        return self.typed(('c', t, bits), 'Constant', t, bits)

    def cf(self, v): return self.const(self.float(), struct.unpack('<I', struct.pack('<f', v))[0])
    def ci(self, v): return self.const(self.int(), v & 0xffffffff)

    def ccomp(self, t, *parts):
        return self.typed(('cc', t) + parts, 'ConstantComposite', t, *parts)

    def var(self, t, sc):
        i = self.id()
        self.emit('types', 'Variable', self.ptr(sc, t), i, sc)
        return i

    def op(self, op, rtype, *args):
        i = self.id()
        self.emit('code', op, rtype, i, *args)
        return i

    def words(self, bound_check=True):
        out = [0x07230203, 0x00010000, 0, self.next, 0]
        for k in ('cap', 'ext', 'mem', 'entry', 'exec', 'debug', 'deco', 'types', 'code'):
            for ins in self.sections[k]:
                out += ins
        return out
