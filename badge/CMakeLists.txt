# The badge build of SurrealEngine: no GPU, widgets, OpenAL or video.
# On a PC: cmake -S badge -B build32 -DCMAKE_BUILD_TYPE=Release  (32-bit, like the ESP32-P4)
cmake_minimum_required(VERSION 3.15)
project(BadgeUnreal C CXX)
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
option(BADGE_32BIT "Build for 32-bit x86" ON)
if(BADGE_32BIT)
	add_compile_options(-fno-pie -m32 -msse2 -mfpmath=sse)
	add_link_options(-m32)
endif()

# Upstream's own file list, less what the badge replaces.
file(READ ${ROOT}/CMakeLists.txt UPSTREAM)
string(REGEX MATCH "set\\(SURREALCOMMON_SOURCES[^)]*\\)" LIST_TEXT "${UPSTREAM}")
string(REGEX MATCHALL "SurrealEngine/[A-Za-z0-9_/]+\\.cpp" SOURCES "${LIST_TEXT}")
list(FILTER SOURCES EXCLUDE REGEX "/(RenderDevice|Audio|Video|UI|Editor|Commandlet|Compiler)/|GameWindow|LauncherSettings|App\\.cpp|/Main[A-Z]|CrashReporter")
list(TRANSFORM SOURCES PREPEND ${ROOT}/)

add_executable(badge-unreal Main.cpp Capture.cpp SimdRow.cpp SimdWater.cpp Platform.cpp Script.cpp SoftRenderDevice.cpp MaskClipper.cpp DrawQueue.cpp MipCache.cpp ${SOURCES}
	${ROOT}/Thirdparty/MurmurHash3/MurmurHash3.cpp ${ROOT}/Thirdparty/miniz/miniz.c
	${ROOT}/Thirdparty/kissfft/kiss_fft.c ${ROOT}/Thirdparty/kissfft/kiss_fftr.c)
target_include_directories(badge-unreal PRIVATE shim . ${ROOT}/SurrealEngine ${ROOT}/Thirdparty ${ROOT}/Thirdparty/miniz)
target_compile_definitions(badge-unreal PRIVATE SURREAL_BADGE UNIX _UNIX)
target_compile_options(badge-unreal PRIVATE -w -g1 -ffunction-sections -fdata-sections)
target_link_options(badge-unreal PRIVATE -Wl,--gc-sections -pthread -no-pie)
set_target_properties(badge-unreal PROPERTIES CXX_STANDARD 20)
target_precompile_headers(badge-unreal PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${ROOT}/SurrealEngine/Precomp.h>)
