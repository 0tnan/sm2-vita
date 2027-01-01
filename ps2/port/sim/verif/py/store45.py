# store45.py <debug elf> <sym> <run>... : the stores of registers in ee_state: which ones, where, with what upper half
import sys
exec(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/ops45.py').read().split("op=collections.Counter()")[0])
R=collections.Counter(); W=collections.Counter(); N=collections.Counter(); both=collections.Counter(); st=0
cls=lambda k,n: ('s0-s7,fp' if n in list(range(16,24))+[30] else 'sp' if n==29 else 'ra' if n==31 else 'v0,v1' if n in(2,3) else 'a0-a3' if n<8 else 't0-t3' if n<12 else 't4-t9,at') if k=='gpr' else k+(' s' if k=='fpr' and n>=20 else ' args' if k=='fpr' and 12<=n<20 else ' t' if k=='fpr' else '')
for a,k in c.items():
    w=where.get(a) or ['?']; g=[x for x in w if x.startswith('ee_code')]
    if not g or '?' in g[-1]: continue
    f,l=g[-1].split(':'); l=int(l); L=lines(f); t=L[l-1].strip()
    m=re.match(r's->(gpr|fpr|hi|lo|fcsr|fpacc)(?:\[(\d+)\])?\S* = (.*);',t)
    if not m: continue
    st+=k; r=cls(m[1],int(m[2] or 0)); R[r]+=k
    j=l; 
    while j<len(L) and re.match(r'\s*(s->(gpr|fpr|hi|lo|fcsr|fpacc)|EE_DEAD)',L[j]): j+=1
    n=L[j].strip()
    place='before a direct call' if re.match(r'(ee_ret r =|return) f_',n) else 'before an indirect call' if 'ee_call' in n else 'before a return' if n.startswith('return EE_RET(') and '0x' not in n else 'exit to the host' if n.startswith('return') else 'on an edge' if n.startswith(('goto','q -=','if(','h','{')) else 'inside'
    W[place]+=k; both[r,place]+=k
    if m[1]=='gpr': N['upper half from the sign' if '(int64_t)(int32_t)' in m[3] else '32 bits' if '.w[0]' in t.split('=')[0] else '64 bits']+=k
print('stores: %.1f %% of the game code'%(100*st/game))
for T in (R,W,N): 
    for x,k in T.most_common(): print('  %5.2f %%  %s'%(100*k/game,x))
    print()
for x,k in both.most_common(16): print('  %5.2f %%  %s, %s'%(100*k/game,*x))
