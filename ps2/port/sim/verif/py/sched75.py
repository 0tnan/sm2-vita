"""sched75.py <listes.bin>... : ways to share a display list between the two geometry threads, on lists timed on the console
(option listes=1, Ee_SubSystem.cpp FinishTwin). Mean end of a list, ms."""
import sys, struct
def load(path):
    w = struct.unpack('<%dI' % (len(open(path,'rb').read())//4), open(path,'rb').read()); i = 0; L = []
    while i + 12 < len(w):
        assert w[i] == 0x5453494C, i
        n = w[i+1]; h = dict(zip('head twin first scan firstEnd twinEnd partEnd exp0 exp1 total'.split(), w[i+2:i+12]))
        p = [w[i+12+k*5:i+17+k*5] for k in range(n)]
        h['parts'] = [dict(place=x[0], cost=x[1], qw=x[2] & 0x7FFFFFFF, whole=x[2] >> 31, first=x[3], programs=x[4] & 0xFFFF, entry=x[4] >> 16) for x in p]
        L.append(h); i += 12 + 5*n
    return L
same = lambda a, b: a['programs'] == b['programs'] and abs(a['qw'] - b['qw']) <= b['qw'] // 16
def keep(prev, cur):
    """costs kept, as KeepGroupCosts"""
    kept = [p['cost'] for p in cur['parts']]
    if prev is None: return kept
    nxt = 0
    for i, p in enumerate(cur['parts']):
        for k in range(nxt, min(len(prev['parts']), nxt + 8)):
            if same(p, prev['parts'][k]): kept[i] = (prev['kept'][k]*5 + p['cost']*3 + 4)//8; nxt = k + 1; break
    return kept
def choose(prev, bias, rate):
    """ChooseTwinPlace: index in prev"""
    k = prev['kept']; total = prev['head'] + sum(k); best = total - total//8 + bias; at = None; first = prev['head']
    for i in range(1, len(k)):
        first += k[i-1]; second = total - first + rate*i
        longest = max(first, second + bias)
        if longest < best and not prev['parts'][i]['whole']: best = longest; at = i
    return at
def spares(prev, at, most, us):
    out = []; s = 0; a = 0; i = at
    while i > 1 and len(out) < most and a < 2*us:
        i -= 1; s += prev['kept'][i]; a += prev['kept'][i]; p = prev['parts'][i]
        if p['place'] & 0xFFFF or p['whole'] or p['place'] >> 16 == prev['parts'][at]['place'] >> 16 or s < 2*us/most: continue
        out.append(p['place']); s = 0
    return out[::-1]
def index(cur, place):
    for i, p in enumerate(cur['parts']):
        if p['place'] >= place: return i
    return len(cur['parts'])
def run(cur, T, P, rate, save=40):
    """T: index where the second half starts, P: indices of the spare parts. End of the list, and signed gap of the two"""
    c = [p['cost'] for p in cur['parts']]; A = [cur['head']]
    for x in c: A.append(A[-1] + x)
    n = len(c)
    if T >= n: return A[n], 0, 0
    S = rate*T + save*len(P) + (A[n] - A[T]); limit = T; done = 0
    for i in range(len(P) - 1, -1, -1):
        if A[P[i]] <= S: break
        S += A[limit] - A[P[i]]; limit = P[i]; done += 1
    return max(A[limit], S), A[limit] - S, done
def online(prev, cur, bias, rate, most, step, reach):
    """the second thread decides on its way: what is left comes from the list before, from the same part on"""
    k = prev['kept']; pp = prev['parts']; left = [0]*(len(k) + 1)
    for i in range(len(k) - 1, -1, -1): left[i] = left[i+1] + k[i]
    per = sum(k)/max(1, sum(p['qw'] for p in pp)); acc = cur['head']; nxt = 0; P = []; since = 0; parts = cur['parts']
    for i, p in enumerate(parts):
        # at the start of part i: acc = foreseen time of what is before
        d = acc - (left[min(nxt, len(k))] + rate*i)
        group = not p['place'] & 0xFFFF
        if i and d >= bias and not p['whole']: return i, P
        if i and group and not p['whole'] and d >= bias - 2*reach and since >= step and len(P) < 64: P.append(i); since = 0
        cost = None
        for j in range(nxt, min(len(pp), nxt + 32)):
            if same(p, pp[j]): cost = k[j]; nxt = j + 1; break
        if cost is None: cost = p['qw']*per
        acc += cost; since += cost
    return len(parts), P
def thin(P, most): return P[-most:]
for path in sys.argv[1:] if __name__ == "__main__" else []:
    L = load(path); prev = None; R = {}; real = []; ideal = []; big = []
    for cur in L:
        cur['kept'] = keep(prev, cur)
        rate = cur['scan']/max(1, cur['twin'])
        if prev:
            add = lambda name, r: R.setdefault(name, []).append(r)
            real.append(max(cur['firstEnd'], cur['partEnd']))
            total = cur['head'] + sum(p['cost'] for p in cur['parts']); ideal.append((total + rate*len(cur['parts'])/2)/2); big.append(max(p['cost'] for p in cur['parts']))
            at = choose(prev, 0, rate)
            if at: add('halves (before)', run(cur, index(cur, prev['parts'][at]['place']), [], rate))
            for most, us in ((5, 6000), (6, 10000), (10, 6000), (12, 10000)):
                at = choose(prev, us, rate)
                if at:
                    T = index(cur, prev['parts'][at]['place']); P = sorted({index(cur, x) for x in spares(prev, at, most, us)}); P = [x for x in P if 0 < x < T]
                    add('spares %d, %d us' % (most, us), run(cur, T, P, rate))
            for bias, step, reach, most in ((0, 0, 0, 0), (3000, 1200, 5000, 8), (6000, 1200, 8000, 12), (8000, 800, 10000, 20)):
                T, P = online(prev, cur, bias, rate, most, step, reach); add('on the way, bias %d, step %d, %d parts' % (bias, step, most), run(cur, T, thin(P, most) if most else [], rate))
        prev = cur
    m = lambda v: sum(v)/len(v)/1000
    print('%s: %d lists, real %.2f, ideal %.2f, longest part %.2f' % (path, len(L), m(real), m(ideal), m(big)))
    for name, r in R.items(): print('   %-46s end %.2f | first later by %.2f, second later by %.2f | %.1f parts' % (name, m([x[0] for x in r]), m([max(0, x[1]) for x in r]), m([max(0, -x[1]) for x in r]), sum(x[2] for x in r)/len(r)))
