"""The Vita's versions of the PS2 float operations (ee_cl, ee_vop, ee_vopm, ee_fdiv, ee_fmax: NEON and VFP on four
numbers, ee_ops.h, vfp4.h) against the plain ones (-DEE_PLAIN), in Unicorn, on random and extreme numbers.
    ../../.venv/bin/python -I opstest.py [tries of each]        about 15 s for 60"""
import itertools, os, random, struct, subprocess, sys, tempfile
E = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, E)
from a9ee import *
D = tempfile.mkdtemp(); V = os.path.join(E, "../../tools/vitasdk/bin/arm-vita-eabi-gcc")
o = ['#include "ee_ops.h"', '#include "ee_rt.h"', 'ee_ret ee_bail(ee_state* s, uint32_t pc, int32_t q){return 0;}',
     'void* memcpy(void*d,const void*s,__SIZE_TYPE__ n){char*a=d;const char*b=s;while(n--)*a++=*b++;return d;}']
def add(b): o.append('void t%d(ee_state* s) { %s }' % (len(o) - 4, b))
for op, mask, bc in itertools.product(range(7), (15, 14, 8, 4, 2, 1, 9, 6, 11), (-1, 0, 1, 2, 3, 4)):
    if op in (5, 6) and bc == 4 and mask not in (15, 14): continue
    for cfs, cft in ((1, 1), (0, 1), (1, 0), (0, 0)) if mask in (15, 14) else ((1, 1),):
        for dst in ('&s->vf[3]', '&s->vf[1]', '&s->vf[2]', '&s->vacc') if mask in (15, 14, 9) else ('&s->vf[3]',):
            if dst == '&s->vacc' and op > 4: continue
            add('ee_vop(s, %s, %d, %d, &s->vf[1], &s->vf[2], %d, %s, %d, %d, %d);' % (dst, op, mask, bc, 'ee_f(s->q)' if bc == 4 else '0', cfs, cft, dst == '&s->vf[3]' and mask in (15, 9)))
for sub, mask, dst, fl in itertools.product((0, 1), (14, 8, 12, 2), ('&s->vf[3]', '&s->vf[1]'), (0, 1)):
    add('ee_vopm(s, %s, %d, %d, &s->vf[1], &s->vf[2], %d);' % (dst, sub, mask, fl))
for x in itertools.product(range(3), range(3)):
    add('s->fpr[5] = ee_b(ee_cl(ee_f(s->fpr[%d])) + ee_cl(ee_f(s->fpr[%d])));' % x)
    add('s->fpr[5] = ee_b(ee_cl(ee_f(s->fpr[%d])) * ee_cl(ee_f(s->fpr[%d]))); s->fpr[6] = ee_cl(ee_f(s->fpr[%d])) < ee_cl(ee_f(s->fpr[%d]));' % (x + x))
    add('s->fpr[5] = ee_b(ee_fdiv(ee_f(s->fpr[%d]), ee_f(s->fpr[%d]))); s->fpr[6] = ee_b(ee_fmax(ee_f(s->fpr[%d]), ee_f(s->fpr[%d])));' % (x + x))
for x in range(3): add('s->fpr[5] = ee_b(ee_cvtwf(ee_f(s->fpr[%d])));' % x)
N = len(o) - 4
open(D + '/ut.c', 'w').write('\n'.join(o) + '\n')
F = [V] + '-O2 -ffp-contract=off -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -fno-math-errno -fno-strict-aliasing -fno-tree-loop-distribute-patterns -DEE_RAM_REG -ffixed-s28 -ffixed-s29 -ffixed-s30 -ffixed-s31 -ffixed-r9 -w -nostdlib -Wl,-Ttext=0x10000 -Wl,-e,t0 -Wl,--unresolved-symbols=ignore-all'.split() + ['-I', E, D + '/ut.c', '-lgcc']
for p in [subprocess.Popen(F + x) for x in (['-DEE_PLAIN', '-o', D + '/plain.elf'], ['-o', D + '/vita.elf'])]: assert p.wait() == 0
random.seed(5)
src = [l for l in open(D + '/ut.c') if l.startswith('void t')]
SP=[0,0x80000000,0x7F800000,0xFF800000,0x7FC00000,0xFFC00001,0x7F800001,0x7FFFFFFF,0xFFFFFFFF,0x7F7FFFFF,0xFF7FFFFF,0x00000001,0x807FFFFF,0x00800000,0x3F800000,0xBF800000,0x7F000000,0x00FFFFFF]
def val():
    r=random.random()
    return random.choice(SP) if r<.25 else random.getrandbits(32) if r<.4 else struct.unpack('<I',struct.pack('<f',random.uniform(-1000,1000)))[0]
def vm(elf):
    segs,syms=load_elf(elf); uc=Uc(UC_ARCH_ARM,UC_MODE_THUMB); uc.ctl_set_cpu_model(A.UC_CPU_ARM_CORTEX_A9); uc.mem_map(0x10000,0x800000)
    for v,b,_ in segs: uc.mem_write(v,b)
    uc.mem_map(STATE,0x10000); uc.mem_map(RET,0x1000)
    uc.reg_write(A.UC_ARM_REG_C1_C0_2,uc.reg_read(A.UC_ARM_REG_C1_C0_2)|(0xF<<20)); uc.reg_write(A.UC_ARM_REG_FPEXC,0x40000000)
    return uc,syms
E1,E2=vm(D+'/plain.elf'),vm(D+'/vita.elf'); bad=0; NN=[0]; worst={}
for t in range(N):
    for k in range(int((sys.argv+["60"])[1])):
        st=b''.join(struct.pack('<I',val()) for _ in range(STATE_SIZE//4)); r=[]
        for uc,sy in (E1,E2):
            uc.mem_write(STATE,st); uc.reg_write(A.UC_ARM_REG_FPSCR,(3<<22)|(1<<24)); uc.reg_write(A.UC_ARM_REG_SP,STATE+0xF000); uc.reg_write(A.UC_ARM_REG_R0,STATE); uc.reg_write(A.UC_ARM_REG_LR,RET|1)
            for i in (14,15): uc.reg_write(A.UC_ARM_REG_D0+i,(0x7F7FFFFF7F7FFFFF,0xFF7FFFFFFF7FFFFF)[i-14])
            uc.emu_start(sy['t%d'%t],RET); r.append(bytes(uc.mem_read(STATE,STATE_SIZE)))
        if r[0]!=r[1]: # two NaNs: which of the two operands is given back was gcc's choice
            u=[bytearray(x) for x in r]; nn=0
            for i in range(0,STATE_SIZE,4):
                p,q=(struct.unpack_from('<I',x,i)[0] for x in u)
                if p!=q and (p&0x7FFFFFFF)>0x7F800000 and (q&0x7FFFFFFF)>0x7F800000: u[0][i:i+4]=u[1][i:i+4]; nn=1
            if nn: u[0][1444:1448]=u[1][1444:1448]; NN[0]+=1
            r=[bytes(x) for x in u]
        if r[0]!=r[1]:
            bad+=1
            if t not in worst:
                w=[i for i in range(0,STATE_SIZE,4) if r[0][i:i+4]!=r[1][i:i+4]]; g=lambda b,o:[b[o+i:o+i+4][::-1].hex() for i in range(0,16,4)]
                worst[t]=(src[t].strip(),w[:4],'a',g(st,864),'b',g(st,880),'acc',g(st,1376),'old',g(r[0],w[0]&~15),'new',g(r[1],w[0]&~15))
print(NN[0],'with two NaNs;',N,'tests x',(sys.argv+["60"])[1],':',bad,'different, in',len(worst),'tests')
for v in list(worst.values())[:8]: print(*v)
