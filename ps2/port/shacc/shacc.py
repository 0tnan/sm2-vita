# shacc.py : runs the console's own shader compiler (libshacccg.suprx, copied from
# the user's Vita, never redistributed) in Unicorn.
#   shacc.py <libshacccg.suprx> <out dir> <source.vp|source.fp>...
import os, re, struct, sys, time
from unicorn import *
from unicorn.arm_const import *
d = open(sys.argv[1], 'rb').read()
elf, ph, _, seg = struct.unpack_from('<4Q', d, 0x40)[0], struct.unpack_from('<Q', d, 0x48)[0], 0, struct.unpack_from('<Q', d, 0x58)[0]
entry, = struct.unpack_from('<I', d, elf + 24)
uc = Uc(UC_ARCH_ARM, UC_MODE_ARM); uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A9)
uc.reg_write(UC_ARM_REG_C1_C0_2, 0xF << 20); uc.reg_write(UC_ARM_REG_FPEXC, 1 << 30)
uc.mem_map(0x81000000, 0x400000)
HEAP, HEAPSZ, STACK, MISC = 0x90000000, 0x10000000, 0xA0000000, 0xB0000000
uc.mem_map(HEAP, HEAPSZ); uc.mem_map(STACK, 0x200000); uc.mem_map(MISC, 0x100000)
base = None
for i in range(struct.unpack_from('<H', d, elf + 44)[0]):
    p = struct.unpack_from('<8I', d, ph + 32 * i); s = struct.unpack_from('<4Q', d, seg + 32 * i)
    if p[0] != 1: continue
    assert s[2] == 1, 'compressed segment'
    uc.mem_write(p[2], d[s[0]:s[0] + p[4]]); base = base or p[2]
r32 = lambda a: struct.unpack('<I', uc.mem_read(a, 4))[0]
w32 = lambda a, v: uc.mem_write(a, struct.pack('<I', v & 0xFFFFFFFF))
def cs(a, n=1 << 30):
    out = b''
    while len(out) < n:
        b = bytes(uc.mem_read(a + len(out), min(64, n - len(out))))
        if b'\0' in b: return out + b[:b.index(b'\0')]
        out += b
    return out
R = [UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3]
def arg(i): return uc.reg_read(R[i]) if i < 4 else r32(uc.reg_read(UC_ARM_REG_SP) + 4 * (i - 4))
heap = [HEAP]; free = {}; sizes = {}
def malloc(n):
    n = max(16, n + 15 & ~15)
    if free.get(n): a = free[n].pop()
    else: a = heap[0]; heap[0] += n; assert heap[0] < HEAP + HEAPSZ, 'heap full'
    sizes[a] = n; return a
def mfree(a):
    if a: free.setdefault(sizes.pop(a), []).append(a)
def fmt(f, get32, get64):
    def one(m):
        flags, w, p, l, c = m.groups()
        if c == '%': return '%'
        w = str(get32()) if w == '*' else w or ''; p = '.' + str(get32()) if p == '.*' else p or ''
        if c == 's':
            q = get32(); return ('%' + flags + w + p + 's') % (cs(q, int(p[1:]) if p[1:] else 1 << 30).decode('latin1') if q else '(null)')
        if c == 'c': return chr(get32() & 255)
        if c in 'fgeEG': return ('%' + flags + w + p + c) % struct.unpack('<d', struct.pack('<Q', get64()))[0]
        v = get64() if l == 'll' else get32()
        if c in 'di' and v >> (63 if l == 'll' else 31): v -= 1 << (64 if l == 'll' else 32)
        return ('%' + flags + w + p + {'u': 'd', 'i': 'd', 'p': 'x'}.get(c, c)) % v
    return re.sub(r'%([-+ #0]*)(\d+|\*)?(\.\d+|\.\*)?(hh|h|ll|l|z)?([diuxXscpfgeEG%])', one, f)
def va(ptr):
    p = [ptr]
    def g(): p[0] += 4; return r32(p[0] - 4)
    def q(): p[0] = p[0] + 7 & ~7; p[0] += 8; return struct.unpack('<Q', uc.mem_read(p[0] - 8, 8))[0]
    return g, q
def snv():
    s = fmt(cs(arg(2)).decode('latin1'), *va(arg(3))).encode('latin1'); n = arg(1)
    if n: uc.mem_write(arg(0), s[:n - 1] + b'\0')
    return len(s)
def cmp(a, b): return (a > b) - (a < b)
def copy(): uc.mem_write(arg(0), bytes(uc.mem_read(arg(1), arg(2)))) if arg(2) else None; return arg(0)
def abort(): raise SystemExit('sceClibAbort, lr %08X' % uc.reg_read(UC_ARM_REG_LR))
def strncpy(): uc.mem_write(arg(0), cs(arg(1), arg(2)).ljust(arg(2), b'\0')); return arg(0)
def strlcat():
    a, b = cs(arg(0)), cs(arg(1)); uc.mem_write(arg(0), (a + b)[:arg(2) - 1] + b'\0'); return len(a) + len(b)
def strchr():
    s = cs(arg(0)) + b'\0'; i = s.find(bytes([arg(1) & 255])); return arg(0) + i if i >= 0 else 0
def zero64(i): uc.mem_write(arg(i), b'\0' * 8); return 0
F = {0x120AFC8C: lambda: 0, 0x46E7BE7B: lambda: 0, 0xDA6EC8EF: lambda: 0, 0x244E76D2: lambda: 0, 0x14E9DBD7: copy, 0x736753C8: copy, 0x2F2C6046: abort, 0x37691BF8: abort,
     0x5EA3B6CE: lambda: print('[vprintf]', fmt(cs(arg(0)).decode('latin1'), *va(arg(1)))) or 0, 0xFA26BC62: lambda: print('[printf]', cs(arg(0))) or 0, 0x614076B7: strchr,
     0x632980D7: lambda: (uc.mem_write(arg(0), bytes([arg(1) & 255]) * arg(2)) if arg(2) else None, arg(0))[1],
     0x660D1F6D: lambda: cmp(cs(arg(0), arg(2)), cs(arg(1), arg(2))), 0xA2FB4D9D: lambda: cmp(cs(arg(0)), cs(arg(1))), 0xB54C0BE4: lambda: cmp(cs(arg(0), arg(2)).lower(), cs(arg(1), arg(2)).lower()),
     0x9CC2BFDF: lambda: cmp(bytes(uc.mem_read(arg(0), arg(2))), bytes(uc.mem_read(arg(1), arg(2)))) if arg(2) else 0, 0x70CBC2D5: strlcat, 0xAC595E68: lambda: len(cs(arg(0), arg(1))),
     0xB110C123: lambda: 0, 0xB295EB61: lambda: MISC + 0x1000 + arg(0) * 4, 0xC458D60A: strncpy, 0xFA6BE467: snv,
     0x1282C436: lambda: zero64(1), 0x23F79274: lambda: zero64(0), 0x3A332F81: lambda: 0, 0xCD89F464: lambda: 0, 0xF2B238E2: lambda: zero64(1), 'malloc': lambda: malloc(arg(0)), 'free': lambda: mfree(arg(0))}
table = []
def stub(at, f):
    table.append(f); uc.mem_write(at, struct.pack('<2I', 0xEF000000 | len(table) - 1, 0xE12FFF1E)) # svc n; bx lr
info = base + (entry & 0x3FFFFFFF); et, eb, it, ib = struct.unpack('<4I', uc.mem_read(info + 36, 16)); et, eb, it, ib = (base + x for x in (et, eb, it, ib))
X = {}
while et < eb:
    size, _, _, nf, nv = struct.unpack('<5H', uc.mem_read(et, 10)); lib, nm, nids, ents = struct.unpack('<4I', uc.mem_read(et + 16, 16))
    for k in range(nf): X[r32(nids + 4 * k)] = r32(ents + 4 * k)
    et += size
guard = MISC + 0x10
while it < ib:
    size, _, _, nf, nv = struct.unpack('<5H', uc.mem_read(it, 10)); lib, nm, _, fn, fe, vn, ve = struct.unpack('<7I', uc.mem_read(it + 16, 28))
    for k in range(nf): stub(r32(fe + 4 * k), F[r32(fn + 4 * k)])
    for k in range(nv): # imported variable: table size << 4, then (type << 8 | 1, offset) for every reference
        a = r32(ve + 4 * k); n = (r32(a) >> 4) - 4; T = struct.unpack('<%dI' % (n // 4), uc.mem_read(a + 4, n))
        for ty, off in zip(T[::2], T[1::2]):
            assert ty in (0x2F01, 0x3001, 0x201), hex(ty)
            if ty == 0x201: w32(base + off, guard); continue
            x = guard >> 16 if ty == 0x3001 else guard & 0xFFFF; h, l = struct.unpack('<2H', uc.mem_read(base + off, 4))
            assert h & 0xFB70 == 0xF240, hex(h)
            uc.mem_write(base + off, struct.pack('<2H', h & 0xFBF0 | x >> 12 | (x >> 11 & 1) << 10, l & 0x8F00 | (x >> 8 & 7) << 12 | x & 255))
    it += size
def svc(u, no, _):
    pc = uc.reg_read(UC_ARM_REG_PC); r = table[r32(pc - 4) & 0xFFFFFF]()
    uc.reg_write(UC_ARM_REG_R0, (r or 0) & 0xFFFFFFFF)
uc.hook_add(UC_HOOK_INTR, svc)
def bad(u, acc, a, n, v, _):
    print('bad access %08X pc %08X lr %08X' % (a, uc.reg_read(UC_ARM_REG_PC), uc.reg_read(UC_ARM_REG_LR))); return False
uc.hook_add(UC_HOOK_MEM_INVALID, bad)
END = MISC + 0x20
def call(f, *a):
    for i, v in enumerate(a): uc.reg_write(R[i], v)
    uc.reg_write(UC_ARM_REG_SP, STACK + 0x1FF000); uc.reg_write(UC_ARM_REG_LR, END); uc.emu_start(f, END); return uc.reg_read(UC_ARM_REG_R0)
w32(guard, 0x5AFEC0DE); stub(MISC + 0x40, F['malloc']); stub(MISC + 0x50, F['free'])
if os.environ.get('V'): print({hex(k): hex(v) for k, v in X.items() if k in (0x935CD196, 0x79F8E492)})
print('module_start', hex(call(X[0x935CD196], 0, 0)))
call(X[0x6F01D573], MISC + 0x40, MISC + 0x50)
print('compiler', cs(call(X[0x7F430CCD])).decode())
SRC, OPT, CB, STR, OPEN = MISC + 0x100, MISC + 0x140, MISC + 0x200, MISC + 0x300, MISC + 0x60
uc.mem_write(OPEN, struct.pack('<3I', 0xE59F0000, 0xE12FFF1E, SRC)); uc.mem_write(STR, b'<built-in>\0'); uc.mem_write(STR + 32, b'main\0')
out = sys.argv[2]; os.makedirs(out, exist_ok=True); ok = 0
for path in sys.argv[3:]:
    text = open(path, 'rb').read(); t0 = time.time(); a = malloc(len(text) + 1); uc.mem_write(a, text + b'\0')
    uc.mem_write(SRC, struct.pack('<3I', STR, a, len(text)))
    call(X[0xA8C2C1C8], CB, 1); w32(CB, OPEN); call(X[0x3B58AFA0], OPT)
    w32(OPT, STR); w32(OPT + 4, 1 if path.endswith('.fp') else 0); w32(OPT + 8, STR + 32); w32(OPT + 44, 0); w32(OPT + 48, 1); w32(OPT + 56, 3)
    o = call(X[0x66814F35], OPT, CB, 0); name = os.path.basename(path)
    if not o: print('FAIL', name, 'no output'); continue
    pd, ps, nd, dg = struct.unpack('<4I', uc.mem_read(o, 16))
    for i in range(nd):
        lv, code, loc, msg = struct.unpack('<4I', uc.mem_read(dg + 16 * i, 16)); ln = struct.unpack('<3I', uc.mem_read(loc, 12)) if loc else (0, 0, 0)
        if lv or os.environ.get('V'): print('  %s %s:%d:%d: %s (%d)' % (['info', 'warning', 'ERROR'][lv], name, ln[1], ln[2], cs(msg).decode('latin1'), code))
    if pd: open(os.path.join(out, name.rsplit('.', 1)[0] + '.gxp'), 'wb').write(bytes(uc.mem_read(pd, ps))); ok += 1
    print('%s %s %d bytes, %.1f s' % ('ok  ' if pd else 'FAIL', name, ps if pd else 0, time.time() - t0)); call(X[0xAA82EF0C], o); mfree(a)
print(ok, 'of', len(sys.argv) - 3)
