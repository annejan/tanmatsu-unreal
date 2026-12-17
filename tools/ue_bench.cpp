// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// What instructions cost on this chip, in cycles, with all data in the first cache. Not in the build: to use it, add it to
// components/unreal/CMakeLists.txt and call ue_bench() at the start of ue_speed_test().
#include "SimdRow.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include "esp_cpu.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "tpk_sdlog.h"

static int16_t* Data;

#define BENCH(name, count, code) \
	{ \
		uint32_t best = 0xffffffff; \
		for (int i = 0; i < 20; i++) \
		{ \
			register int16_t* p asm("a0") = Data; \
			register int16_t* p2 asm("a4") = Data; \
			register int shift asm("a3") = 8; \
			const uint32_t t = esp_cpu_get_cycle_count(); \
			asm volatile("esp.movx.w.sar a3\n esp.zero.q q0\n esp.zero.q q1\n esp.zero.q q2\n esp.zero.q q3\n esp.zero.q q4\n .rept 50\n" code "\n.endr" \
				: "+r"(p), "+r"(p2), "+r"(shift) : : "a1", "a2", "a5", "a6", "a7", "t0", "t1", "t2", "ft0", "ft1", "ft2", "ft3", "memory"); \
			best = std::min<uint32_t>(best, esp_cpu_get_cycle_count() - t); \
		} \
		tpk_sdlog_printf("UE bench %-34s %.2f\n", name, best / (50.0 * count)); \
	}

extern "C" void ue_bench(void)
{
	Data = (int16_t*)heap_caps_aligned_calloc(128, 1, 4096, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
	if (!Data || !SimdRow::Works()) return;
	BENCH("nop", 4, "nop\nnop\nnop\nnop")
	BENCH("add, each needs the last", 4, "addi t0,t0,1\naddi t0,t0,1\naddi t0,t0,1\naddi t0,t0,1")
	BENCH("mul, each needs the last", 4, "mul t0,t0,t0\nmul t0,t0,t0\nmul t0,t0,t0\nmul t0,t0,t0")
	BENCH("lw", 4, "lw t0,0(a0)\nlw t1,4(a0)\nlw t0,8(a0)\nlw t1,12(a0)")
	BENCH("lw and use (2)", 2, "lw t0,0(a0)\nadd t1,t1,t0")
	BENCH("sw", 4, "sw t0,0(a0)\nsw t0,4(a0)\nsw t0,8(a0)\nsw t0,12(a0)")
	BENCH("sh", 4, "sh t0,0(a0)\nsh t0,2(a0)\nsh t0,4(a0)\nsh t0,6(a0)")
	BENCH("vadd, each needs the last", 4, "esp.vadd.s16 q0,q0,q1\nesp.vadd.s16 q0,q0,q1\nesp.vadd.s16 q0,q0,q1\nesp.vadd.s16 q0,q0,q1")
	BENCH("vadd, free", 4, "esp.vadd.s16 q0,q1,q1\nesp.vadd.s16 q2,q1,q1\nesp.vadd.s16 q3,q1,q1\nesp.vadd.s16 q4,q1,q1")
	BENCH("vmul, each needs the last", 4, "esp.vmul.s16 q0,q0,q1\nesp.vmul.s16 q0,q0,q1\nesp.vmul.s16 q0,q0,q1\nesp.vmul.s16 q0,q0,q1")
	BENCH("vmul, free", 4, "esp.vmul.s16 q0,q1,q1\nesp.vmul.s16 q2,q1,q1\nesp.vmul.s16 q3,q1,q1\nesp.vmul.s16 q4,q1,q1")
	BENCH("vmul.u16, free", 4, "esp.vmul.u16 q0,q1,q1\nesp.vmul.u16 q2,q1,q1\nesp.vmul.u16 q3,q1,q1\nesp.vmul.u16 q4,q1,q1")
	BENCH("vmul then vadd (2)", 2, "esp.vmul.s16 q0,q1,q1\nesp.vadd.s16 q2,q0,q1")
	BENCH("andq, each needs the last", 4, "esp.andq q0,q0,q1\nesp.andq q0,q0,q1\nesp.andq q0,q0,q1\nesp.andq q0,q0,q1")
	BENCH("vld.128", 4, "esp.vld.128.ip q0,a0,0\nesp.vld.128.ip q2,a0,0\nesp.vld.128.ip q3,a0,0\nesp.vld.128.ip q4,a0,0")
	BENCH("vld.128 and use (2)", 2, "esp.vld.128.ip q0,a0,0\nesp.vadd.s16 q2,q0,q1")
	BENCH("vldbc.16", 4, "esp.vldbc.16.ip q0,a0,0\nesp.vldbc.16.ip q2,a0,0\nesp.vldbc.16.ip q3,a0,0\nesp.vldbc.16.ip q4,a0,0")
	BENCH("vldbc.16 and use (2)", 2, "esp.vldbc.16.ip q0,a0,0\nesp.vadd.s16 q2,q0,q1")
	BENCH("vst.128", 4, "esp.vst.128.ip q0,a0,0\nesp.vst.128.ip q0,a0,0\nesp.vst.128.ip q0,a0,0\nesp.vst.128.ip q0,a0,0")
	BENCH("ldxq.32", 4, "esp.ldxq.32 q4,q1,a4,0,0\nesp.ldxq.32 q4,q1,a4,1,1\nesp.ldxq.32 q4,q1,a4,2,2\nesp.ldxq.32 q4,q1,a4,3,3")
	BENCH("vmul then ldxq.32 (2)", 2, "esp.vmul.u16 q1,q0,q0\nesp.ldxq.32 q4,q1,a4,0,0")
	BENCH("ldxq.32 then vadd (2)", 2, "esp.ldxq.32 q4,q1,a4,0,0\nesp.vadd.s16 q2,q4,q1")
	BENCH("vzip, vunzip", 4, "esp.vzip.16 q0,q2\nesp.vunzip.16 q0,q2\nesp.vzip.8 q3,q4\nesp.vunzip.8 q3,q4")
	BENCH("vsrd.32", 2, "esp.vsrd.32 q4,q3,q0\nesp.vsrd.32 q2,q3,q0")
	BENCH("movx.r.xacc-free: mv", 2, "mv t0,t1\nmv t1,t0")
	BENCH("fadd, each needs the last", 4, "fadd.s ft0,ft0,ft1\nfadd.s ft0,ft0,ft1\nfadd.s ft0,ft0,ft1\nfadd.s ft0,ft0,ft1")
	BENCH("fadd, free", 4, "fadd.s ft0,ft1,ft1\nfadd.s ft2,ft1,ft1\nfadd.s ft3,ft1,ft1\nfadd.s ft0,ft1,ft1")
	BENCH("fmul, each needs the last", 4, "fmul.s ft0,ft0,ft1\nfmul.s ft0,ft0,ft1\nfmul.s ft0,ft0,ft1\nfmul.s ft0,ft0,ft1")
	BENCH("fmadd, each needs the last", 2, "fmadd.s ft0,ft0,ft1,ft2\nfmadd.s ft0,ft0,ft1,ft2")
	BENCH("li 1.0; fdiv", 1, "lui t0,0x3f800\nfmv.w.x ft0,t0\nfmv.w.x ft1,t0\nfdiv.s ft2,ft0,ft1\nfmv.x.w t1,ft2")
	BENCH("the same with fadd", 1, "lui t0,0x3f800\nfmv.w.x ft0,t0\nfmv.w.x ft1,t0\nfadd.s ft2,ft0,ft1\nfmv.x.w t1,ft2")
	BENCH("fcvt.w.s", 4, "fcvt.w.s t0,ft0,rtz\nfcvt.w.s t1,ft0,rtz\nfcvt.w.s t0,ft0,rtz\nfcvt.w.s t1,ft0,rtz")
	BENCH("fcvt.w.s and use (2)", 2, "fcvt.w.s t0,ft0,rtz\nadd t1,t1,t0")
	BENCH("flw", 2, "flw ft0,0(a0)\nflw ft1,4(a0)")
	BENCH("branch taken", 1, "j 1f\nnop\n1:")
	BENCH("branch not taken", 1, "bnez zero, 2f\n2:")
	alignas(16) static int16_t corners[4][8];
	static SimdJob job;
	job.Setup(63, 63, 6, (const uint8_t*)Data, Data);
	for (int i = 0; i < 4; i++) { job.Corners[i] = corners[i]; for (int k = 0; k < 8; k++) corners[i][k] = 4096; }
	for (int kind = 0; kind < 8; kind++)
	{
		uint32_t best = 0xffffffff;
		job.Masks[0] = job.Masks[1] = kind & 4 ? SimdRow::Masks[0][8] : nullptr;
		for (int i = 0; i < 20; i++)
		{
			const uint32_t t = esp_cpu_get_cycle_count();
			SimdRow::Draw(job, (uint16_t*)Data + 1024, (uint16_t*)Data + 1280, 0, 2, kind & 1, kind & 2);
			best = std::min<uint32_t>(best, esp_cpu_get_cycle_count() - t);
		}
		tpk_sdlog_printf("UE bench 16 pixels%s%s%s: %u\n", kind & 1 ? ", blended" : "", kind & 2 ? ", fog" : "", kind & 4 ? ", masks" : "", (unsigned)best);
	}
	tpk_sdlog_sync();
}
