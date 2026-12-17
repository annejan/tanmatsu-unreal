#!/bin/sh
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-3.0-or-later
#
# What does the drawing cost on the badge, without the badge? Draws captured
# pictures with badge/SoftRenderDevice.cpp as the badge's compiler makes it, in
# the simulator: instructions and cache misses of each function. The same on
# the PC makes the picture; the first number of both is the sum of its pixels.
#   BADGE_CAPTURE=240:f240.bin badge-unreal <game folder> Unreal 242
#   tools/rvsim/run.sh f240.bin ...     (SOURCE=<other SoftRenderDevice.cpp>)
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
GCC=${RV_GCC:-$(ls -d "$HOME"/.espressif/tools/tools/riscv32-esp-elf/esp-15*/riscv32-esp-elf/bin | tail -1)/riscv32-esp-elf-g++}
src=$ROOT/tools/rvsim; engine=$ROOT/SurrealEngine; out=${OUT:-$ROOT/build/rvsim.d}
SOURCE=${SOURCE:-$engine/badge/SoftRenderDevice.cpp}
mkdir -p "$out/gen"
{ echo "#pragma once"; sed -n '/^enum class TextureFormat/,/^};/p' "$engine/SurrealEngine/Packages/Engine/Resources/Textures/UBitmap.h"; } > "$out/gen/TextureFormat.h"
{ echo "#pragma once"; sed -n "$(grep -n 'PF_Translucent *= 0x' "$engine/SurrealEngine/Packages/Engine/Resources/Level/UModel.h" | cut -d: -f1),/^};/p" "$engine/SurrealEngine/Packages/Engine/Resources/Level/UModel.h" | sed '1i enum { PF_Invisible = 1, PF_Masked = 2,'; } > "$out/gen/PolyFlags.h"
INC="-I $src/shim -I $out/gen -I $engine/badge/shim -I $engine/badge -I $engine/SurrealEngine"
COMMON="-std=gnu++20 -g -O2 -w -DSURREAL_BADGE -DNOSSE -DESP_PLATFORM -include $src/shim/Precomp.h"
[ "$out/rvsim" -nt "$src/rvsim.c" ] || gcc -O2 -fno-strict-aliasing -o "$out/rvsim" "$src/rvsim.c" -lm
MARCH=${RV_MARCH:--march=rv32imafc_zicsr_zifencei_zaamo_zalrsc_xesploop_xespv2p1}
"$GCC" $MARCH -mabi=ilp32f -c "$engine/badge/SimdRow.S" -o "$out/SimdRow.o"
"$GCC" $MARCH -mabi=ilp32f -c "$engine/badge/SimdWater.S" -o "$out/SimdWater.o"
"$GCC" $COMMON $MARCH -mabi=ilp32f -fsigned-char -fno-math-errno -fno-jump-tables -ffunction-sections -fno-threadsafe-statics \
    "$out/SimdRow.o" "$out/SimdWater.o" "$engine/badge/SimdWater.cpp" $engine/badge/SimdRow.cpp -DSURREAL_BADGE_SIMD -nostartfiles -Wl,-Ttext-segment=0x10000000 -Wl,--gc-sections -Wl,-e,_start --specs=nosys.specs $INC "$src/replay.cpp" "$SOURCE" "$engine/SurrealEngine/Math/mat.cpp" -o "$out/replay.elf" > "$out/rv.log" 2>&1 || { grep -E 'error|undefined' "$out/rv.log" | head -20; exit 1; }
"${GCC%g++}objdump" -d "$out/replay.elf" | grep "esp\." > "$out/pie.txt"
export RVSIM_PIE=pie.txt
g++ $COMMON -m32 -msse2 -mfpmath=sse $INC "$engine/badge/SimdRow.cpp" "$src/replay.cpp" "$SOURCE" "$engine/SurrealEngine/Math/mat.cpp" -o "$out/replay"
cd "$out"
for frame; do
    name=$(basename "$frame" .bin)
    echo "== $name: $(./replay "$frame" "$name.ppm")"
    ./rvsim replay.elf "$frame" > "$name.txt"; mv rvsim.ppm "$name-rv.ppm"
    grep -v '^F' "$name.txt" | tr '\n' ' '; echo
    grep '^F' "$name.txt" | sort -k2 -rn | head -"${TOP:-14}" | "${GCC%g++}c++filt" | sed 's/SoftRenderDevice:://g; s/(.*//' | cut -c1-110
done
