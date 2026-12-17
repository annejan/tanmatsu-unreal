// SimdRow::Draw with the vector instructions of the ESP32-P4: see SimdRow.h. SimdRow.cpp has the same in C++.
// These instructions take only the registers x8 to x15 and x24 to x31. On this chip esp.vmul.u16 gives 65535 when the
// result does not fit. Here every result fits, so mask before a multiplication, not after it.

	.macro const reg
	esp.vld.128.ip \reg, a5, 16
	.endm

	// reg = base + step * lane; q7 = the lanes times 256. Reads the job at a0, which goes from member to member.
	.macro ramp reg, temp, base, step, next
	esp.vldbc.16.ip \temp, a0, (\step) - (\base)
	esp.vldbc.16.ip \reg, a0, (\next) - (\step)
	esp.vmul.s16 \reg, \reg, q7
	esp.vadd.s16 \reg, \reg, \temp
	.endm

	.macro channel color, light, next, fog
	.if \fog
	ramp q5, q6, \light, \light + 16, \light + 8
	.else
	ramp q5, q6, \light, \light + 16, \next
	.endif
	esp.vmul.u16 \color, \color, q5
	.if \fog
	ramp q5, q6, \light + 8, \light + 24, \next
	esp.vadd.s16 \color, \color, q5
	.endif
	.endm

	// color = color + old * (1 - color); q2 = old, 8 bits; q6 = 1
	.macro over color
	esp.vsub.s16 q5, q6, \color
	esp.vmul.u16 q2, q2, q5
	esp.vadd.s16 \color, \color, q2
	.endm

	// a0 job, a1 colour, a2 depth, a3 count, a4 first (count and first in 8 pixels)
	.macro row name, blended, fog
	.section .text.\name, "ax"
	.global \name
	.type \name, @function
	.align 2
\name:
	li t5, 8
	mv a7, a0
	esp.movx.w.sar t5
	// The light of the row between the corners
	lw t3, 448(a7)
	lw t4, 452(a7)
	lw t5, 456(a7)
	lw t6, 460(a7)
	esp.vld.128.ip q0, t3, 0
	esp.vld.128.ip q1, t4, 0
	esp.vld.128.ip q2, t5, 0
	esp.vld.128.ip q3, t6, 0
	addi a0, a7, 464
	esp.vldbc.16.ip q6, a0, 2
	esp.vsub.s16 q1, q1, q0
	esp.vsub.s16 q3, q3, q2
	esp.vldbc.16.ip q5, a0, 416 - 466
	esp.vmul.s16 q1, q1, q6
	esp.vmul.s16 q3, q3, q6
	mv a6, a3
	esp.vadd.s16 q0, q0, q1
	esp.vadd.s16 q2, q2, q3
	slli t5, a4, 5
	slli t6, a4, 2
	esp.vsub.s16 q2, q2, q0
	addi t4, a7, 352      // Lanes
	addi t0, a7, 480      // Masks
	esp.vmul.s16 q2, q2, q5
	esp.vst.128.ip q0, a0, 16
	lw a4, 488(a7)        // Texture
	add t4, t4, t5
	esp.vst.128.ip q2, a0, 0
	lw a3, 492(a7)        // Palette
	add t0, t0, t6
1:
	mv a5, a7
	addi a0, a7, 468
	esp.vld.128.ip q7, t4, 16
	// The place in the texture
	ramp q0, q2, 468, 470, 472
	ramp q1, q3, 472, 474, 416
	const q2
	const q3
	const q4
	const q5
	esp.vmul.u16 q0, q0, q2
	esp.andq q1, q1, q4
	esp.andq q0, q0, q3
	esp.vmul.u16 q1, q1, q5
	const q2
	const q4
	esp.orq q0, q0, q1
	const q5
	esp.vmul.u16 q1, q0, q2   // Which word of 4 texels
	esp.andq q0, q0, q5       // Which texel of the word
	esp.zero.q q3
	const q2                  // 255
	esp.vmul.u16 q0, q0, q4   // Its first bit
	esp.vzip.16 q0, q3
	esp.ldxq.32 q4, q1, a4, 0, 0
	esp.ldxq.32 q4, q1, a4, 1, 1
	esp.ldxq.32 q4, q1, a4, 2, 2
	esp.ldxq.32 q4, q1, a4, 3, 3
	esp.ldxq.32 q5, q1, a4, 0, 4
	esp.ldxq.32 q5, q1, a4, 1, 5
	esp.ldxq.32 q5, q1, a4, 2, 6
	esp.ldxq.32 q5, q1, a4, 3, 7
	esp.vsrd.32 q4, q4, q0
	esp.vsrd.32 q5, q5, q3
	esp.vunzip.16 q4, q5
	esp.andq q4, q4, q2
	esp.ldxq.32 q0, q4, a3, 0, 0
	esp.ldxq.32 q0, q4, a3, 1, 1
	esp.ldxq.32 q0, q4, a3, 2, 2
	esp.ldxq.32 q0, q4, a3, 3, 3
	esp.ldxq.32 q1, q4, a3, 0, 4
	esp.ldxq.32 q1, q4, a3, 1, 5
	esp.ldxq.32 q1, q4, a3, 2, 6
	esp.ldxq.32 q1, q4, a3, 3, 7
	// Red in q3, green in q4, blue in q0
	esp.vunzip.8 q0, q1
	const q5
	esp.andq q3, q0, q2
	esp.andq q4, q1, q2
	esp.vmul.u16 q0, q0, q5
	channel q3, 416, 418, \fog
	channel q4, 418, 420, \fog
	channel q0, 420, 476, \fog
	const q5
	esp.vmin.s16 q3, q3, q5
	esp.vmin.s16 q4, q4, q5
	esp.vmin.s16 q0, q0, q5
	.if \blended
	esp.vld.128.ip q1, a1, 0
	const q2
	const q7
	const q6
	esp.vmul.u16 q2, q1, q2
	esp.andq q2, q2, q7
	over q3
	const q2
	const q5
	esp.vmul.u16 q2, q1, q2
	esp.andq q2, q2, q5
	over q4
	const q2                  // Only the 5 bits of blue, or 8 times it does not fit
	esp.vld.128.ip q5, a5, 0
	esp.andq q2, q1, q2
	esp.vmul.u16 q2, q2, q5
	over q0
	.else
	addi a5, a5, 96
	.endif
	const q5
	const q6
	esp.vmul.u16 q3, q3, q5
	const q5
	const q7
	esp.andq q3, q3, q6
	esp.vmul.u16 q4, q4, q5
	const q5
	esp.andq q4, q4, q7
	esp.vmul.u16 q0, q0, q5
	esp.orq q3, q3, q4
	esp.vld.128.ip q7, t4, 16
	esp.orq q3, q3, q0
	ramp q6, q2, 476, 478, 478
	const q5
	lw t6, 0(t0)
	addi t0, t0, 4
	esp.xorq q6, q6, q5
	.if \blended
	esp.vld.128.ip q0, a2, 16
	esp.vcmp.gt.u16 q5, q0, q6
	esp.xorq q2, q3, q1
	esp.andq q2, q2, q5
	esp.xorq q3, q3, q2
	beqz t6, 2f
	esp.vld.128.ip q5, t6, 0
	esp.xorq q3, q3, q1
	esp.andq q3, q3, q5
	esp.xorq q3, q3, q1
2:
	.else
	beqz t6, 2f
	esp.vld.128.ip q5, t6, 0
	esp.vld.128.ip q1, a1, 0
	esp.vld.128.ip q2, a2, 0
	esp.xorq q3, q3, q1
	esp.xorq q6, q6, q2
	esp.andq q3, q3, q5
	esp.andq q6, q6, q5
	esp.xorq q3, q3, q1
	esp.xorq q6, q6, q2
2:
	esp.vst.128.ip q6, a2, 16
	.endif
	addi a6, a6, -1
	esp.vst.128.ip q3, a1, 16
	bnez a6, 1b
	ret
	.size \name, . - \name
	.endm

	row SimdRowOpaque, 0, 0
	row SimdRowOpaqueFog, 0, 1
	row SimdRowBlend, 1, 0
	row SimdRowBlendFog, 1, 1
