# SPDX-License-Identifier: GPL-3.0-or-later
# SurrealEngine (the fork's branch "tanmatsu") for the ESP32-P4: the same
# sources as badge/CMakeLists.txt, with port/ in place of badge/Main.cpp.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../SurrealEngine)
file(READ ${ROOT}/CMakeLists.txt UPSTREAM)
string(REGEX MATCH "set\\(SURREALCOMMON_SOURCES[^)]*\\)" LIST_TEXT "${UPSTREAM}")
string(REGEX MATCHALL "SurrealEngine/[A-Za-z0-9_/]+\\.cpp" SOURCES "${LIST_TEXT}")
list(FILTER SOURCES EXCLUDE REGEX "/(RenderDevice|Audio|Video|UI|Editor|Commandlet|Compiler)/|GameWindow|LauncherSettings|App\\.cpp|/Main[A-Z]|CrashReporter")
list(TRANSFORM SOURCES PREPEND ${ROOT}/)
idf_component_register(
	SRCS port/ue_test.cpp port/ue_input.cpp port/ue_libc.c
		${ROOT}/badge/Platform.cpp ${ROOT}/badge/Script.cpp ${ROOT}/badge/SoftRenderDevice.cpp ${ROOT}/badge/SimdRow.cpp ${ROOT}/badge/SimdRow.S ${ROOT}/badge/SimdWater.cpp ${ROOT}/badge/SimdWater.S ${ROOT}/badge/MaskClipper.cpp ${ROOT}/badge/DrawQueue.cpp ${ROOT}/badge/MipCache.cpp ${ROOT}/badge/Audio.cpp ${SOURCES}
		${ROOT}/Thirdparty/MurmurHash3/MurmurHash3.cpp ${ROOT}/Thirdparty/miniz/miniz.c
		${ROOT}/Thirdparty/kissfft/kiss_fft.c ${ROOT}/Thirdparty/kissfft/kiss_fftr.c
	INCLUDE_DIRS port
	PRIV_INCLUDE_DIRS ${ROOT}/badge/shim ${ROOT}/badge ${ROOT}/SurrealEngine ${ROOT}/Thirdparty ${ROOT}/Thirdparty/miniz
	PRIV_REQUIRES esp_mm esp_lcd badge-bsp esp_timer heap lwip pthread fatfs tpk_display tpk_badge_hid tpk_sdlog tpk_crashlog tpk_profiler tpk_audio libxmp
	LDFRAGMENTS linker.lf
)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_cache_msync")
target_compile_definitions(${COMPONENT_LIB} PRIVATE SURREAL_BADGE SURREAL_BADGE_SIMD BADGE_XMP UNIX _UNIX PATH_MAX=1024)
target_compile_options(${COMPONENT_LIB} PRIVATE -w -fsigned-char -fno-math-errno $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20>)
target_precompile_headers(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${ROOT}/SurrealEngine/Precomp.h>)
# This libstdc++ makes a mutex in internal RAM for each shared_ptr, and crashes when that is full.
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-D_GLIBCXX_HAVE_ATOMIC_LOCK_POLICY>)
# What runs in each frame is built for speed, the rest for size.
foreach(src ${SOURCES} ${ROOT}/badge/SoftRenderDevice.cpp ${ROOT}/badge/MaskClipper.cpp ${ROOT}/badge/Audio.cpp)
	if(src MATCHES "/(Render|Light|VM|Collision|Math|badge)/|/GC/|Package/NameString")
		set_source_files_properties(${src} TARGET_DIRECTORY ${COMPONENT_LIB} PROPERTIES COMPILE_OPTIONS "-O2")
	endif()
endforeach()
