// SimdWater::Step with the vector instructions of the ESP32-P4. SimdWater.cpp has the same in C++. All numbers fit.

	// a0 pressure, a1 velocity, a2 line, a3 above, a4 below, a5 count
	.section .text.SimdWaterStep, "ax"
	.global SimdWaterStep
	.type SimdWaterStep, @function
	.align 2
SimdWaterStep:
	li t3, 15
	esp.movx.w.sar t3
	mv a6, a5
	la a7, SimdWaterConstants
	la t4, SimdWaterDamp
	esp.vld.128.ip q7, t4, 0
	li t3, 14
	li t4, 2
	addi a2, a2, -16
	esp.vld.128.ip q0, a2, 16 // Before
	esp.vld.128.ip q1, a2, 16 // These 8
1:
	mv a5, a7
	esp.vld.128.ip q2, a2, 16 // After
	esp.movx.w.sar.bytes t3
	esp.src.q q3, q0, q1      // To the left
	esp.movx.w.sar.bytes t4
	esp.src.q q4, q1, q2      // To the right
	esp.vld.128.ip q5, a3, 16
	esp.vld.128.ip q6, a4, 16
	esp.vadd.s16 q3, q3, q4
	esp.vadd.s16 q5, q5, q6
	esp.vld.128.ip q6, a5, 16
	esp.vld.128.ip q4, a1, 0
	esp.vmul.s16 q3, q3, q6
	esp.vmul.s16 q5, q5, q6
	esp.vld.128.ip q6, a5, 16
	esp.vadd.s16 q3, q3, q5
	esp.vld.128.ip q5, a5, 16
	esp.vsub.s16 q3, q3, q1
	esp.vadd.s16 q4, q4, q3
	esp.vmin.s16 q4, q4, q6
	esp.vld.128.ip q6, a5, 16
	esp.vmax.s16 q4, q4, q5
	esp.vld.128.ip q5, a5, 16
	esp.vadd.s16 q3, q1, q4
	esp.vmin.s16 q3, q3, q6
	esp.vld.128.ip q6, a5, 16
	esp.vmax.s16 q3, q3, q5
	esp.vld.128.ip q5, a5, 16
	esp.vmul.s16 q6, q3, q6   // The spring
	esp.vmul.s16 q0, q3, q7
	esp.vsub.s16 q4, q4, q6
	esp.vsub.s16 q3, q3, q0
	esp.vmul.s16 q6, q4, q5
	esp.orq q0, q1, q1
	esp.vst.128.ip q3, a0, 16
	esp.vsub.s16 q4, q4, q6
	esp.orq q1, q2, q2
	addi a6, a6, -1
	esp.vst.128.ip q4, a1, 16
	bnez a6, 1b
	ret
	.size SimdWaterStep, . - SimdWaterStep
