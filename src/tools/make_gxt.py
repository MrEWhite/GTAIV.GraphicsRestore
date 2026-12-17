"""Write a GTA IV GXT (Jenkins keys, UTF-16, single main table) as read by FusionFix's cStringContainer: the
Shadows folder's american9.gxt, the name of the mod's Shadow Density menu option.
Usage: python make_gxt.py <output .gxt>"""
import struct, sys
def jenkins(s):
    h = 0
    for ch in s.lower().encode('latin1'):
        h = (h + ch) & 0xffffffff; h = (h + (h << 10)) & 0xffffffff; h ^= h >> 6
    h = (h + (h << 3)) & 0xffffffff; h ^= h >> 11; h = (h + (h << 15)) & 0xffffffff
    return h
def build(entries):
    data = b''; keys = []
    for k, v in entries:
        keys.append((len(data), jenkins(k))); data += v.encode('utf-16-le') + b'\0\0'
    tkey = b''.join(struct.pack('<II', off, h) for off, h in keys)
    return struct.pack('<HH', 4, 16) + b'TKEY' + struct.pack('<I', len(tkey)) + tkey + b'TDAT' + struct.pack('<I', len(data)) + data
if __name__ == '__main__':
    open(sys.argv[1], 'wb').write(build([('MO_SHADOWDEN', 'Shadow Density')]))
