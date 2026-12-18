# libxmp-lite: the module player of libxmp with the XM, MOD, S3M and IT
# loaders only, as upstream's lite/ build makes it (lite/src/Makefile and
# lite/src/loaders/Makefile). Unreal's music is S3M and IT. Built for size:
# AppFS has little room left.

set(X ${CMAKE_CURRENT_LIST_DIR}/libxmp)

if(NOT EXISTS ${X}/src/player.c)
    message(FATAL_ERROR "libxmp is missing. Run: git submodule update --init")
endif()

set(xmp_srcs
    ${X}/src/virtual.c
    ${X}/src/format.c
    ${X}/src/period.c
    ${X}/src/player.c
    ${X}/src/read_event.c
    ${X}/src/misc.c
    ${X}/src/dataio.c
    ${X}/src/lfo.c
    ${X}/src/scan.c
    ${X}/src/control.c
    ${X}/src/filter.c
    ${X}/src/effects.c
    ${X}/src/flow.c
    ${X}/src/mixer.c
    ${X}/src/mix_all.c
    ${X}/src/load_helpers.c
    ${X}/src/load.c
    ${X}/src/filetype.c
    ${X}/src/hio.c
    ${X}/src/smix.c
    ${X}/src/memio.c
    ${X}/src/rng.c
    ${X}/src/win32.c
    ${X}/src/loaders/common.c
    ${X}/src/loaders/itsex.c
    ${X}/src/loaders/sample.c
    ${X}/src/loaders/xm_load.c
    ${X}/src/loaders/mod_load.c
    ${X}/src/loaders/s3m_load.c
    ${X}/src/loaders/it_load.c
)

idf_component_register(
    SRCS ${xmp_srcs}
    INCLUDE_DIRS libxmp/include
)

target_compile_definitions(${COMPONENT_LIB} PUBLIC LIBXMP_STATIC)
target_compile_definitions(${COMPONENT_LIB} PRIVATE LIBXMP_CORE_PLAYER HAVE_POWF)
target_compile_options(${COMPONENT_LIB} PRIVATE -w -Os)
# The mixer runs for each sample: built for speed (19.8% of core 1 with -Os in Chizra)
set_source_files_properties(${X}/src/mixer.c ${X}/src/mix_all.c ${X}/src/virtual.c ${X}/src/player.c ${X}/src/effects.c ${X}/src/lfo.c ${X}/src/period.c
	TARGET_DIRECTORY ${COMPONENT_LIB} PROPERTIES COMPILE_OPTIONS "-O2")
