/**
 * lsse_particles_update
 * Original: 0x00011000 - 0x000110D7 (215 bytes, 56 insns)
 * CC: cdecl, 0 params, returns int_or_void
 * Frame: fpo_leaf
 */
void lsse_particles_update(void)
{
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;
    double _fca = 0.0, _fcb = 0.0;
    (void)_fca; (void)_fcb;

loc_00011000: ;
    PUSH32(esp, esi);
    ecx = MEM32(esp + 0xC);
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp ecx, 0 (32-bit) */
    if (CMP_LE(_fas, _fbs)) goto loc_000110D3; /* jle: less or equal (signed <=) */

loc_0001100D: ;
    edx = MEM32(esp + 0x10);
    esi = MEM32(esp + 8);
    _fb = (uint32_t)(0x1C) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    esi = esi + 0x1C;
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    eax = 0; /* xor self */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    xmm0 = XMM_ZERO(); /* xorps self = zero */
    xmm1 = XMM_MEM(0); /* movaps */
    goto loc_00011044;

loc_00011030: ;
    xmm2.f[0] = xmm2.f[0] - xmm3.f[0]; /* subss */
    MEMF(esi + -4) = xmm2.f[0]; /* movss */
    eax++;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fb = (_fa == 0x80000000u); /* inc result/SF/OF; CF unchanged */

loc_0001103A: ;
    _fb = (uint32_t)(0x20) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    esi = esi + 0x20;
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    ecx--;
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fb = (_fa == 0x7FFFFFFFu); /* dec result/SF/OF; CF unchanged */
    if ((_fa == 0)) goto loc_000110D5; /* je: equal / zero */

loc_00011044: ;
    xmm2 = XMM_SCALAR(MEMF(esi + -4)); /* movss */
    _fca = xmm0.f[0]; _fcb = xmm2.f[0]; /* ucomiss */
    if ((_fca >= _fcb)) goto loc_0001103A; /* jae: above or equal (unsigned >=) (xmm0.f[0] vs xmm2.f[0]) */

loc_0001104E: ;
    xmm3 = XMM_SCALAR(MEMF(edx + 0xC)); /* movss */
    xmm5 = XMM_SCALAR(MEMF(edx + 8)); /* movss */
    xmm5.f[0] = xmm5.f[0] * xmm3.f[0]; /* mulss */
    xmm5.f[0] = xmm5.f[0] + MEMF(esi + -8); /* addss */
    MEMF(esi + -8) = xmm5.f[0]; /* movss */
    xmm4 = XMM_ZERO(); /* xorps self = zero */
    XMM_LOAD_LOW(xmm4, edx); /* movlps */
    xmm7 = XMM_ZERO(); /* xorps self = zero */
    XMM_LOAD_LOW(xmm7, esi + -16); /* movlps */
    xmm6 = xmm3; /* movaps */
    xmm6 = XMM_SHUFFLE(xmm6, xmm3, 0); /* shufps */
    xmm4 = XMM_MUL(xmm4, xmm6); /* mulps */
    xmm4 = XMM_ADD(xmm4, xmm7); /* addps */
    XMM_STORE_LOW(esi + -16, xmm4); /* movlps */
    xmm7 = XMM_ZERO(); /* xorps self = zero */
    XMM_LOAD_LOW(xmm7, esi + -28); /* movlps */
    xmm6 = XMM_MUL(xmm6, xmm4); /* mulps */
    xmm6 = XMM_ADD(xmm6, xmm7); /* addps */
    XMM_STORE_LOW(esi + -28, xmm6); /* movlps */
    xmm5.f[0] = xmm5.f[0] * xmm3.f[0]; /* mulss */
    xmm5.f[0] = xmm5.f[0] + MEMF(esi + -20); /* addss */
    MEMF(esi + -20) = xmm5.f[0]; /* movss */
    xmm5 = XMM_SCALAR(MEMF(edx + 0x10)); /* movss */
    xmm6 = XMM_SHUFFLE(xmm6, xmm6, 0x55); /* shufps */
    _fca = xmm5.f[0]; _fcb = xmm6.f[0]; /* ucomiss */
    if ((_fca <= _fcb || (_fca != _fca || _fcb != _fcb))) goto loc_00011030; /* jbe: below or equal (unsigned <=) (xmm5.f[0] vs xmm6.f[0]) */

loc_000110B5: ;
    MEMF(esi + -24) = xmm5.f[0]; /* movss */
    xmm4 = XMM_SHUFFLE(xmm4, xmm4, 0x55); /* shufps */
    xmm4 = XMM_XOR(xmm4, xmm1); /* xorps */
    xmm4.f[0] = xmm4.f[0] * MEMF(edx + 0x14); /* mulss */
    MEMF(esi + -12) = xmm4.f[0]; /* movss */
    MEM8(esi) = MEM8(esi) | ((1) & 0xFFu);
    _fa = (uint32_t)(MEM8(esi)) & 0xFFu; _fas = (int32_t)(int8_t)(_fa); /* or result */
    goto loc_00011030;

loc_000110D3: ;
    eax = 0; /* xor self */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */

loc_000110D5: ;
    POP32(esp, esi);
    esp += 4; return; /* ret */

}


/**
 * lsse_boxes_overlap_count
 * Original: 0x000110E0 - 0x00011149 (105 bytes, 35 insns)
 * CC: cdecl, 0 params, returns int_or_void
 * Frame: fpo_leaf
 */
void lsse_boxes_overlap_count(void)
{
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;
    double _fca = 0.0, _fcb = 0.0;
    (void)_fca; (void)_fcb;

loc_000110E0: ;
    PUSH32(esp, esi);
    ecx = MEM32(esp + 0xC);
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp ecx, 0 (32-bit) */
    if (CMP_LE(_fas, _fbs)) goto loc_00011145; /* jle: less or equal (signed <=) */

loc_000110E9: ;
    edx = MEM32(esp + 0x10);
    esi = MEM32(esp + 8);
    xmm0 = XMM_SCALAR(MEMF(edx)); /* movss */
    _fb = (uint32_t)(0x14) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    esi = esi + 0x14;
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    eax = 0; /* xor self */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    goto loc_00011106;

loc_00011100: ;
    _fb = (uint32_t)(0x18) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    esi = esi + 0x18;
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    ecx--;
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fb = (_fa == 0x7FFFFFFFu); /* dec result/SF/OF; CF unchanged */
    if ((_fa == 0)) goto loc_00011147; /* je: equal / zero */

loc_00011106: ;
    _fca = xmm0.f[0]; _fcb = MEMF(esi + -8); /* ucomiss */
    if ((_fca > _fcb)) goto loc_00011100; /* ja: above (unsigned >) (xmm0.f[0] vs MEMF(esi + -8)) */

loc_0001110C: ;
    xmm1 = XMM_SCALAR(MEMF(esi + -20)); /* movss */
    _fca = xmm1.f[0]; _fcb = MEMF(edx + 0xC); /* ucomiss */
    if ((_fca > _fcb)) goto loc_00011100; /* ja: above (unsigned >) (xmm1.f[0] vs MEMF(edx + 0xC)) */

loc_00011117: ;
    xmm1 = XMM_SCALAR(MEMF(edx + 4)); /* movss */
    _fca = xmm1.f[0]; _fcb = MEMF(esi + -4); /* ucomiss */
    if ((_fca > _fcb)) goto loc_00011100; /* ja: above (unsigned >) (xmm1.f[0] vs MEMF(esi + -4)) */

loc_00011122: ;
    xmm1 = XMM_SCALAR(MEMF(esi + -16)); /* movss */
    _fca = xmm1.f[0]; _fcb = MEMF(edx + 0x10); /* ucomiss */
    if ((_fca > _fcb)) goto loc_00011100; /* ja: above (unsigned >) (xmm1.f[0] vs MEMF(edx + 0x10)) */

loc_0001112D: ;
    xmm1 = XMM_SCALAR(MEMF(edx + 8)); /* movss */
    _fca = xmm1.f[0]; _fcb = MEMF(esi); /* ucomiss */
    if ((_fca > _fcb)) goto loc_00011100; /* ja: above (unsigned >) (xmm1.f[0] vs MEMF(esi)) */

loc_00011137: ;
    xmm1 = XMM_SCALAR(MEMF(esi + -12)); /* movss */
    _fca = xmm1.f[0]; _fcb = MEMF(edx + 0x14); /* ucomiss */
    if ((_fca > _fcb)) goto loc_00011100; /* ja: above (unsigned >) (xmm1.f[0] vs MEMF(edx + 0x14)) */

loc_00011142: ;
    eax++;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fb = (_fa == 0x80000000u); /* inc result/SF/OF; CF unchanged */
    goto loc_00011100;

loc_00011145: ;
    eax = 0; /* xor self */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */

loc_00011147: ;
    POP32(esp, esi);
    esp += 4; return; /* ret */

}


/**
 * lsse_transform_points
 * Original: 0x00011150 - 0x00011522 (978 bytes, 231 insns)
 * CC: cdecl, 0 params, returns int_or_void
 * Frame: fpo_leaf
 */
void lsse_transform_points(void)
{
    uint32_t ebp = 0;
    ebp = g_ebp;  /* frameless: caller's frame */
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;
    ebp = g_seh_ebp; /* fpo_leaf: inherit caller's frame */

loc_00011150: ;
    PUSH32(esp, ebp);
    PUSH32(esp, ebx);
    PUSH32(esp, edi);
    PUSH32(esp, esi);
    _fb = (uint32_t)(0xEC) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* sub source, before the write */
    esp = esp - 0xEC;
    _fa = (uint32_t)(esp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sub result */
    eax = MEM32(esp + 0x10C);
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 0 (32-bit) */
    if (CMP_LE(_fas, _fbs)) goto loc_00011261; /* jle: less or equal (signed <=) */

loc_00011169: ;
    esi = MEM32(esp + 0x108);
    ebp = MEM32(esp + 0x104);
    ecx = MEM32(esp + 0x100);
    edi = 0; /* xor self */
    _fa = (uint32_t)(edi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(4) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 4 (32-bit) */
    if (CMP_AE(_fa, _fb)) goto loc_0001126C; /* jae: above or equal (unsigned >=) */

loc_00011189: ;
    _fb = (uint32_t)(edi) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* sub source, before the write */
    eax = eax - edi;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sub result */
    edx = edi + edi * 2;
    edx = ebp + edx * 4 + 8;
    edi = (uint32_t)(edi) << ((4) & 31u);
    _fa = (uint32_t)(edi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* shift result */
    esi = edi + esi + 0xC;
    /* nop */

loc_000111A0: ;
    xmm1 = XMM_SCALAR(MEMF(edx + -8)); /* movss */
    xmm2 = XMM_SCALAR(MEMF(edx + -4)); /* movss */
    xmm0 = XMM_SCALAR(MEMF(edx)); /* movss */
    xmm3 = XMM_SCALAR(MEMF(ecx + 0x10)); /* movss */
    xmm3.f[0] = xmm3.f[0] * xmm2.f[0]; /* mulss */
    xmm4 = XMM_SCALAR(MEMF(ecx)); /* movss */
    xmm4.f[0] = xmm4.f[0] * xmm1.f[0]; /* mulss */
    xmm4.f[0] = xmm4.f[0] + xmm3.f[0]; /* addss */
    xmm3 = XMM_SCALAR(MEMF(ecx + 0x20)); /* movss */
    xmm3.f[0] = xmm3.f[0] * xmm0.f[0]; /* mulss */
    xmm3.f[0] = xmm3.f[0] + xmm4.f[0]; /* addss */
    xmm3.f[0] = xmm3.f[0] + MEMF(ecx + 0x30); /* addss */
    MEMF(esi + -12) = xmm3.f[0]; /* movss */
    xmm3 = XMM_SCALAR(MEMF(ecx + 0x14)); /* movss */
    xmm3.f[0] = xmm3.f[0] * xmm2.f[0]; /* mulss */
    xmm4 = XMM_SCALAR(MEMF(ecx + 4)); /* movss */
    xmm4.f[0] = xmm4.f[0] * xmm1.f[0]; /* mulss */
    xmm4.f[0] = xmm4.f[0] + xmm3.f[0]; /* addss */
    xmm3 = XMM_SCALAR(MEMF(ecx + 0x24)); /* movss */
    xmm3.f[0] = xmm3.f[0] * xmm0.f[0]; /* mulss */
    xmm3.f[0] = xmm3.f[0] + xmm4.f[0]; /* addss */
    xmm3.f[0] = xmm3.f[0] + MEMF(ecx + 0x34); /* addss */
    MEMF(esi + -8) = xmm3.f[0]; /* movss */
    xmm3 = XMM_SCALAR(MEMF(ecx + 0x18)); /* movss */
    xmm3.f[0] = xmm3.f[0] * xmm2.f[0]; /* mulss */
    xmm4 = XMM_SCALAR(MEMF(ecx + 8)); /* movss */
    xmm4.f[0] = xmm4.f[0] * xmm1.f[0]; /* mulss */
    xmm4.f[0] = xmm4.f[0] + xmm3.f[0]; /* addss */
    xmm3 = XMM_SCALAR(MEMF(ecx + 0x28)); /* movss */
    xmm3.f[0] = xmm3.f[0] * xmm0.f[0]; /* mulss */
    xmm3.f[0] = xmm3.f[0] + xmm4.f[0]; /* addss */
    xmm3.f[0] = xmm3.f[0] + MEMF(ecx + 0x38); /* addss */
    MEMF(esi + -4) = xmm3.f[0]; /* movss */
    xmm2.f[0] = xmm2.f[0] * MEMF(ecx + 0x1C); /* mulss */
    xmm1.f[0] = xmm1.f[0] * MEMF(ecx + 0xC); /* mulss */
    xmm1.f[0] = xmm1.f[0] + xmm2.f[0]; /* addss */
    xmm0.f[0] = xmm0.f[0] * MEMF(ecx + 0x2C); /* mulss */
    xmm0.f[0] = xmm0.f[0] + xmm1.f[0]; /* addss */
    xmm0.f[0] = xmm0.f[0] + MEMF(ecx + 0x3C); /* addss */
    MEMF(esi) = xmm0.f[0]; /* movss */
    _fb = (uint32_t)(0xC) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    edx = edx + 0xC;
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    _fb = (uint32_t)(0x10) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    esi = esi + 0x10;
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    eax--;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fb = (_fa == 0x7FFFFFFFu); /* dec result/SF/OF; CF unchanged */
    if ((_fa != 0)) goto loc_000111A0; /* jne: not equal / not zero */

loc_00011261: ;
    _fb = (uint32_t)(0xEC) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    esp = esp + 0xEC;
    _fa = (uint32_t)(esp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    POP32(esp, esi);
    POP32(esp, edi);
    POP32(esp, ebx);
    POP32(esp, ebp);
    g_ebp = ebp; g_seh_ebp = ebp; esp += 4; return; /* ret */

loc_0001126C: ;
    ebx = eax;
    ebx = (uint32_t)(ebx) << ((4) & 31u);
    _fa = (uint32_t)(ebx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* shift result */
    _fb = (uint32_t)(esi) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    ebx = ebx + esi;
    _fa = (uint32_t)(ebx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    edx = eax + eax * 2;
    edx = ebp + edx * 4;
    esi = ebp;
    ebp = ecx + 0x40;
    _fa = (uint32_t)(MEM32(esp + 0x108)) & 0xFFFFFFFFu; _fb = (uint32_t)(edx) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp MEM32(esp + 0x108), edx (32-bit) */
    MEM8(esp) = (CMP_B(_fa, _fb)) ? 1 : 0; /* setb */
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fb = (uint32_t)(ebx) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp esi, ebx (32-bit) */
    esi = MEM32(esp + 0x108);
    SET_HI8(edx, (CMP_B(_fa, _fb)) ? 1 : 0); /* setb */
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fb = (uint32_t)(ebp) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp esi, ebp (32-bit) */
    SET_LO8(edx, (CMP_B(_fa, _fb)) ? 1 : 0); /* setb */
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fb = (uint32_t)(ebx) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp ecx, ebx (32-bit) */
    SET_LO8(ebx, (CMP_B(_fa, _fb)) ? 1 : 0); /* setb */
    _fa = (uint32_t)(MEM8(esp)) & 0xFFu; _fb = (uint32_t)(HI8(edx)) & 0xFFu;
    _fas = (int32_t)(int8_t)(_fa); _fbs = (int32_t)(int8_t)(_fb); /* test MEM8(esp), HI8(edx) (8-bit) */
    if (TEST_NZ(_fa, _fb)) goto loc_00011516; /* jne: not equal / not zero */

loc_000112A9: ;
    SET_LO8(edx, LO8(edx) & LO8(ebx));
    _fa = (uint32_t)(LO8(edx)) & 0xFFu; _fas = (int32_t)(int8_t)(_fa); /* and result */
    ebp = MEM32(esp + 0x104);
    if ((_fa != 0)) goto loc_00011189; /* jne: not equal / not zero */

loc_000112B8: ;
    edi = eax;
    edi = edi & 0x7FFFFFFC;
    _fa = (uint32_t)(edi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* and result */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x3C)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x2C)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0xD0, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x1C)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0xC0, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0xC)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0xB0, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x38)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0xA0, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x28)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0x90, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x18)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0x80, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 8)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0x70, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x34)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0x60, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x24)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0x50, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x14)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0x40, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 4)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0x30, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x30)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0x20, xmm0); /* movaps */
    xmm0 = XMM_SCALAR(MEMF(ecx + 0x20)); /* movss */
    xmm0 = XMM_SHUFFLE(xmm0, xmm0, 0); /* shufps */
    XMM_STORE(esp + 0x10, xmm0); /* movaps */
    xmm6 = XMM_SCALAR(MEMF(ecx + 0x10)); /* movss */
    xmm6 = XMM_SHUFFLE(xmm6, xmm6, 0); /* shufps */
    xmm7 = XMM_SCALAR(MEMF(ecx)); /* movss */
    xmm7 = XMM_SHUFFLE(xmm7, xmm7, 0); /* shufps */
    ebx = ebp + 0x2C;
    ebp = edi;
    edx = esi;
    /* nop */

loc_000113B0: ;
    xmm0 = XMM_SCALAR(MEMF(ebx + -8)); /* movss */
    xmm1 = XMM_SCALAR(MEMF(ebx + -20)); /* movss */
    xmm1 = XMM_UNPACK_LOW(xmm1, xmm0); /* unpcklps */
    xmm2 = XMM_SCALAR(MEMF(ebx + -32)); /* movss */
    xmm0 = XMM_SCALAR(MEMF(ebx + -44)); /* movss */
    xmm0 = XMM_UNPACK_LOW(xmm0, xmm2); /* unpcklps */
    xmm0 = XMM_MOVE_LOW_TO_HIGH(xmm0, xmm1); /* movlhps */
    xmm2 = XMM_SCALAR(MEMF(ebx + -40)); /* movss */
    xmm1 = XMM_SCALAR(MEMF(ebx + -4)); /* movss */
    xmm3 = XMM_SCALAR(MEMF(ebx + -16)); /* movss */
    xmm3 = XMM_UNPACK_LOW(xmm3, xmm1); /* unpcklps */
    xmm1 = XMM_SCALAR(MEMF(ebx + -28)); /* movss */
    xmm2 = XMM_UNPACK_LOW(xmm2, xmm1); /* unpcklps */
    xmm2 = XMM_MOVE_LOW_TO_HIGH(xmm2, xmm3); /* movlhps */
    xmm1 = XMM_SCALAR(MEMF(ebx)); /* movss */
    xmm3 = XMM_SCALAR(MEMF(ebx + -12)); /* movss */
    xmm3 = XMM_UNPACK_LOW(xmm3, xmm1); /* unpcklps */
    xmm4 = XMM_SCALAR(MEMF(ebx + -24)); /* movss */
    xmm1 = XMM_SCALAR(MEMF(ebx + -36)); /* movss */
    xmm1 = XMM_UNPACK_LOW(xmm1, xmm4); /* unpcklps */
    xmm1 = XMM_MOVE_LOW_TO_HIGH(xmm1, xmm3); /* movlhps */
    xmm3 = xmm2; /* movaps */
    xmm3 = XMM_MUL(xmm3, xmm6); /* mulps */
    xmm4 = xmm7; /* movaps */
    xmm4 = XMM_MUL(xmm4, xmm0); /* mulps */
    xmm4 = XMM_ADD(xmm4, xmm3); /* addps */
    xmm3 = XMM_MEM(esp + 0x10); /* movaps */
    xmm3 = XMM_MUL(xmm3, xmm1); /* mulps */
    xmm3 = XMM_ADD(xmm3, xmm4); /* addps */
    xmm3 = XMM_ADD(xmm3, XMM_MEM(esp + 0x20)); /* addps */
    MEMF(edx) = xmm3.f[0]; /* movss */
    xmm4 = xmm2; /* movaps */
    xmm4 = XMM_MUL(xmm4, XMM_MEM(esp + 0x40)); /* mulps */
    xmm5 = XMM_MEM(esp + 0x30); /* movaps */
    xmm5 = XMM_MUL(xmm5, xmm0); /* mulps */
    xmm5 = XMM_ADD(xmm5, xmm4); /* addps */
    xmm4 = XMM_MEM(esp + 0x50); /* movaps */
    xmm4 = XMM_MUL(xmm4, xmm1); /* mulps */
    xmm4 = XMM_ADD(xmm4, xmm5); /* addps */
    xmm4 = XMM_ADD(xmm4, XMM_MEM(esp + 0x60)); /* addps */
    MEMF(edx + 4) = xmm4.f[0]; /* movss */
    xmm5 = xmm4; /* movaps */
    xmm5 = XMM_SHUFFLE(xmm5, xmm3, 0x11); /* shufps */
    xmm5 = XMM_SHUFFLE(xmm5, xmm3, 0xE2); /* shufps */
    XMM_STORE_LOW(edx + 0x10, xmm5); /* movlps */
    xmm5 = xmm3; /* movaps */
    xmm5 = XMM_UNPACK_HIGH(xmm5, xmm4); /* unpckhps */
    XMM_STORE_LOW(edx + 0x20, xmm5); /* movlps */
    xmm4 = XMM_SHUFFLE(xmm4, xmm3, 0xFF); /* shufps */
    xmm4 = XMM_SHUFFLE(xmm4, xmm3, 0xE2); /* shufps */
    XMM_STORE_LOW(edx + 0x30, xmm4); /* movlps */
    xmm3 = xmm2; /* movaps */
    xmm3 = XMM_MUL(xmm3, XMM_MEM(esp + 0x80)); /* mulps */
    xmm4 = XMM_MEM(esp + 0x70); /* movaps */
    xmm4 = XMM_MUL(xmm4, xmm0); /* mulps */
    xmm4 = XMM_ADD(xmm4, xmm3); /* addps */
    xmm3 = XMM_MEM(esp + 0x90); /* movaps */
    xmm3 = XMM_MUL(xmm3, xmm1); /* mulps */
    xmm3 = XMM_ADD(xmm3, xmm4); /* addps */
    xmm2 = XMM_MUL(xmm2, XMM_MEM(esp + 0xC0)); /* mulps */
    xmm0 = XMM_MUL(xmm0, XMM_MEM(esp + 0xB0)); /* mulps */
    xmm0 = XMM_ADD(xmm0, xmm2); /* addps */
    xmm3 = XMM_ADD(xmm3, XMM_MEM(esp + 0xA0)); /* addps */
    MEMF(edx + 8) = xmm3.f[0]; /* movss */
    xmm1 = XMM_MUL(xmm1, XMM_MEM(esp + 0xD0)); /* mulps */
    xmm1 = XMM_ADD(xmm1, xmm0); /* addps */
    xmm1 = XMM_ADD(xmm1, XMM_MEM(esp)); /* addps */
    MEMF(edx + 0xC) = xmm1.f[0]; /* movss */
    xmm0 = xmm1; /* movaps */
    xmm0 = XMM_SHUFFLE(xmm0, xmm3, 0x11); /* shufps */
    xmm0 = XMM_SHUFFLE(xmm0, xmm3, 0xE2); /* shufps */
    XMM_STORE_LOW(edx + 0x18, xmm0); /* movlps */
    xmm0 = xmm3; /* movaps */
    xmm0 = XMM_UNPACK_HIGH(xmm0, xmm1); /* unpckhps */
    XMM_STORE_LOW(edx + 0x28, xmm0); /* movlps */
    xmm1 = XMM_SHUFFLE(xmm1, xmm3, 0xFF); /* shufps */
    xmm1 = XMM_SHUFFLE(xmm1, xmm3, 0xE2); /* shufps */
    XMM_STORE_LOW(edx + 0x38, xmm1); /* movlps */
    _fb = (uint32_t)(0x30) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    ebx = ebx + 0x30;
    _fa = (uint32_t)(ebx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    _fb = (uint32_t)(0x40) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    edx = edx + 0x40;
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    _fb = (uint32_t)(0xFFFFFFFCu) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    ebp = ebp + 0xFFFFFFFCu;
    _fa = (uint32_t)(ebp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    if ((_fa != 0)) goto loc_000113B0; /* jne: not equal / not zero */

loc_00011502: ;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(edi) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, edi (32-bit) */
    ebp = MEM32(esp + 0x104);
    if (CMP_NE(_fa, _fb)) goto loc_00011189; /* jne: not equal / not zero */

loc_00011511: ;
    goto loc_00011261;

loc_00011516: ;
    ebp = MEM32(esp + 0x104);
    goto loc_00011189;

}


/**
 * lsse_list_walk
 * Original: 0x00011530 - 0x00011566 (54 bytes, 23 insns)
 * CC: cdecl, 0 params, returns int_or_void
 * Frame: fpo_leaf
 */
void lsse_list_walk(void)
{
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;

loc_00011530: ;
    PUSH32(esp, edi);
    PUSH32(esp, esi);
    edx = MEM32(esp + 0x10);
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp edx, 0 (32-bit) */
    if ((((uint32_t)((uint32_t)(_fas) - (uint32_t)(_fbs)) >> 31) != 0)) goto loc_00011561; /* js: sign (negative) */

loc_0001153A: ;
    ecx = MEM32(esp + 0xC);
    esi = 0; /* xor self */
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */

loc_00011540: ;
    edx = (uint32_t)(edx) << ((4) & 31u);
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* shift result */
    eax = MEM32(ecx + edx + 4);
    edi = eax + esi;
    _fb = (uint32_t)(eax) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    eax = eax + eax;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    eax = eax ^ esi;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    _fa = (uint32_t)(MEM8(ecx + edx + 8)) & 0xFFu; _fb = (uint32_t)(1) & 0xFFu;
    _fas = (int32_t)(int8_t)(_fa); _fbs = (int32_t)(int8_t)(_fb); /* test MEM8(ecx + edx + 8), 1 (8-bit) */
    edx = MEM32(ecx + edx);
    if (TEST_NZ(_fa, _fb)) eax = edi; /* cmovne */
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp edx, 0 (32-bit) */
    esi = eax;
    if ((((uint32_t)((uint32_t)(_fa) - (uint32_t)(_fb)) >> 31) == 0)) goto loc_00011540; /* jns: not sign (positive) */

loc_0001155F: ;
    goto loc_00011563;

loc_00011561: ;
    eax = 0; /* xor self */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */

loc_00011563: ;
    POP32(esp, esi);
    POP32(esp, edi);
    esp += 4; return; /* ret */

}


/**
 * lsse_hash_bytes
 * Original: 0x00011570 - 0x000115A8 (56 bytes, 19 insns)
 * CC: cdecl, 0 params, returns int_or_void
 * Frame: fpo_leaf
 */
void lsse_hash_bytes(void)
{
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;

loc_00011570: ;
    PUSH32(esp, esi);
    ecx = MEM32(esp + 0xC);
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp ecx, 0 (32-bit) */
    if (CMP_LE(_fas, _fbs)) goto loc_000115A1; /* jle: less or equal (signed <=) */

loc_00011579: ;
    edx = MEM32(esp + 8);
    eax = 0x811C9DC5u;
    /* nop */
    /* nop */

loc_00011590: ;
    esi = ZX8(MEM8(edx));
    esi = esi ^ eax;
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    _fa = ((int64_t)(int32_t)(esi) * (int64_t)(int32_t)(0x1000193) != (int64_t)(int32_t)((uint32_t)(esi) * (uint32_t)(0x1000193)));
    eax = (uint32_t)((int32_t)esi * (int32_t)0x1000193);
    edx++;
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fb = (_fa == 0x80000000u); /* inc result/SF/OF; CF unchanged */
    ecx--;
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fb = (_fa == 0x7FFFFFFFu); /* dec result/SF/OF; CF unchanged */
    if ((_fa != 0)) goto loc_00011590; /* jne: not equal / not zero */

loc_0001159F: ;
    POP32(esp, esi);
    esp += 4; return; /* ret */

loc_000115A1: ;
    eax = 0x811C9DC5u;
    POP32(esp, esi);
    esp += 4; return; /* ret */

}

