# tas/lire.py <log.txt> [elf] : who holds the heap at the end, and what each gained since the first report (tas/tas.cpp)
import re, subprocess, sys
log = open(sys.argv[1], errors='replace').read().split('\n'); elf = sys.argv[2] if len(sys.argv) > 2 else 'sm2vita-tas.elf'
for l in log:
    if '[HEAP]' in l and 'held in' in l or 'STAT] memory' in l: print(l[:170])
last = [l for l in log if '[HEAP] largest' in l][-1:] + [l for l in log if '[HEAP] gained' in l][-1:]
main = re.search(r'main at (0x[0-9a-f]+)', '\n'.join(log)); nm = subprocess.run(['../../tools/vitasdk/bin/arm-vita-eabi-nm', '-C', elf], capture_output=True, text=True).stdout
at = int(re.search(r'^([0-9a-f]+) t LoadOptions\(\)$', nm, re.M)[1], 16); shift = (int(main[1], 16) & ~1) - (at & ~1)
for l in last:
    print('---', l.split('[HEAP] ')[1].split()[0], '(KB, blocks, gained KB, who)')
    items = [x.split(':') for x in l.split('[HEAP] ')[1].split()[1:] if x.count(':') == 3]
    for a in items:
        o = subprocess.run(['../../tools/vitasdk/bin/arm-vita-eabi-addr2line', '-Cfie', elf, hex((int(a[0], 16) & ~1) - shift - 2)], capture_output=True, text=True).stdout.split('\n')
        fr = [(o[i], o[i + 1].split('/')[-1]) for i in range(0, len(o) - 1, 2)]
        fr = [f for f in fr if not re.search(r'new_allocator|allocator_traits|_M_allocate|stl_|bits/|std::', f[0] + f[1])] or fr[-1:]
        print(f"{a[1]:>7s} {a[2]:>6s} {a[3]:>6s}  " + ' < '.join(f'{n[:60]} {w}' for n, w in fr[:3]))
