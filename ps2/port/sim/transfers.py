# transfers.py <log a> <log b> : first image transfers that differ between two runs
import re, sys
def read(p): return [re.search(r'\[TRACE\] transfer (.*)', l)[1] for l in open(p, errors='replace') if '[TRACE] transfer' in l]
a, b = read(sys.argv[1]), read(sys.argv[2]); n = min(len(a), len(b)); shown = 0
print(len(a), len(b), 'transfers')
for i in range(n):
    if a[i] != b[i]:
        print(i, '|', a[i], '|', b[i]); shown += 1
        if shown == 15: break
A, B = set(a[:n]), set(b[:n]); print('only in a: %d, only in b: %d' % (len(A - B), len(B - A)))
