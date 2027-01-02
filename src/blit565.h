// Konversi + skala satu baris RGB565 -> XRGB8888, Assembly ARMv6 (ARM1136: N95/N82/E72).
// Dua piksel per putaran, diselang-seling agar pipeline tidak menunggu hasil ldrh.
#ifndef NPSX_BLIT565_H
#define NPSX_BLIT565_H
extern "C" void npsx_row565(TUint32* dst, const TUint16* src, TUint32 u, TUint32 du, TInt n);

__asm__(
    ".pushsection .text\n"
    ".align 2\n"
    ".code 32\n"
    ".global npsx_row565\n"
    ".type npsx_row565, %function\n"
    "npsx_row565:\n"
    "  stmfd sp!, {r4-r10, lr}\n"
    "  ldr   r4, [sp, #32]\n"          // n
    "  subs  r4, r4, #2\n"
    "  blt   2f\n"
    "1:\n"
    "  mov   r5, r2, lsr #16\n"
    "  add   r2, r2, r3\n"
    "  mov   r6, r2, lsr #16\n"
    "  add   r2, r2, r3\n"
    "  add   r5, r1, r5, lsl #1\n"
    "  add   r6, r1, r6, lsl #1\n"
    "  ldrh  r5, [r5]\n"
    "  ldrh  r6, [r6]\n"
    "  subs  r4, r4, #2\n"             // flag dipakai bge di bawah
    "  and   r7, r5, #0xF800\n"
    "  and   r8, r6, #0xF800\n"
    "  and   r9, r5, #0x07E0\n"
    "  and   r10, r6, #0x07E0\n"
    "  and   r5, r5, #0x1F\n"
    "  and   r6, r6, #0x1F\n"
    "  mov   r7, r7, lsl #8\n"
    "  mov   r8, r8, lsl #8\n"
    "  orr   r7, r7, r9, lsl #5\n"
    "  orr   r8, r8, r10, lsl #5\n"
    "  orr   r7, r7, r5, lsl #3\n"
    "  orr   r8, r8, r6, lsl #3\n"
    "  stmia r0!, {r7, r8}\n"
    "  bge   1b\n"
    "2:\n"
    "  adds  r4, r4, #2\n"             // sisa 1 piksel?
    "  beq   3f\n"
    "  mov   r5, r2, lsr #16\n"
    "  add   r5, r1, r5, lsl #1\n"
    "  ldrh  r5, [r5]\n"
    "  and   r7, r5, #0xF800\n"
    "  and   r9, r5, #0x07E0\n"
    "  and   r5, r5, #0x1F\n"
    "  mov   r7, r7, lsl #8\n"
    "  orr   r7, r7, r9, lsl #5\n"
    "  orr   r7, r7, r5, lsl #3\n"
    "  str   r7, [r0]\n"
    "3:\n"
    "  ldmfd sp!, {r4-r10, pc}\n"
    ".size npsx_row565, . - npsx_row565\n"
    ".popsection\n"
);
#endif
