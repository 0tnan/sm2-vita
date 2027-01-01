/* Four numbers at a time with VFP, on the Vita: the PS2 cuts toward zero, and NEON can only round to nearest.
 * Checked against one number after the other, bit for bit, with random and extreme numbers (opstest.py). */
#ifndef VFP4_H
#define VFP4_H
#include <arm_neon.h>
/* One field of three q registers, for VFP (s registers: the rounding mode counts there). gcc names a q register by its
 * two halves only: ee_num makes a number of "d6", and s12 to s15 are the four fields of d6 and d7. */
__asm__(".altmacro\n"
        ".macro ee_num sym, reg\n\t.set \\sym, 0\n\t.irpc c, \\reg\n\t.ifnc \\c, d\n\t.set \\sym, \\sym * 10 + \\c\n\t.endif\n\t.endr\n\t.endm\n"
        ".macro ee_emit3 op, x, y, z\n\t\\op s\\x, s\\y, s\\z\n\t.endm\n"
        ".macro ee_emit2 op, x, y\n\t\\op s\\x, s\\y\n\t.endm\n"
        ".macro ee_s3 op, x, i, y, j, z, k\n\tee_num ee_x, \\x\n\tee_num ee_y, \\y\n\tee_num ee_z, \\z\n\tee_emit3 \\op, %(2 * ee_x + \\i), %(2 * ee_y + \\j), %(2 * ee_z + \\k)\n\t.endm\n"
        ".macro ee_s2 op, x, i, y, j\n\tee_num ee_x, \\x\n\tee_num ee_y, \\y\n\tee_emit2 \\op, %(2 * ee_x + \\i), %(2 * ee_y + \\j)\n\t.endm\n");
#define EE_S3(op, x, i, y, j, z, k) __asm__("ee_s3 " op ", %e0, %c3, %e1, %c4, %e2, %c5" : "+t"(x) : "t"(y), "t"(z), "i"(i), "i"(j), "i"(k))
#define EE_S2(op, x, i, y, j) __asm__("ee_s2 " op ", %e0, %c2, %e1, %c3" : "+t"(x) : "t"(y), "i"(i), "i"(j))
/* x.i = y.i op z.i (or z.bc), for the fields of the mask */
#define EE_SM(op, x, y, z, mask, bc) do { \
	if((mask) & 8) EE_S3(op, x, 0, y, 0, z, (bc) < 0 ? 0 : (bc) & 3); \
	if((mask) & 4) EE_S3(op, x, 1, y, 1, z, (bc) < 0 ? 1 : (bc) & 3); \
	if((mask) & 2) EE_S3(op, x, 2, y, 2, z, (bc) < 0 ? 2 : (bc) & 3); \
	if((mask) & 1) EE_S3(op, x, 3, y, 3, z, (bc) < 0 ? 3 : (bc) & 3); } while(0)
#define EE_ANY(x) __asm__("" : "=t"(x)) /* whatever is there */
#endif
