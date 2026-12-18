# SPDX-License-Identifier: GPL-3.0-or-later
set(SRCS "main.c" "entry.c" "font8x8.c")
# Debug builds time the panel's refreshes (refresh_watch.c): the light-blue blinks
if(NOT CONFIG_LOG_DEFAULT_LEVEL_NONE)
	list(APPEND SRCS "refresh_watch.c")
endif()
if(UE_PSRAM_CODE_KB)
	list(APPEND SRCS "psram_code/psram_code.c" "psram_code/psram_image.c")
endif()
idf_component_register(
	SRCS ${SRCS}
	PRIV_REQUIRES esp_app_format esp_driver_dma esp_timer esp_mm fatfs nvs_flash badge-bsp unreal
		tpk_display tpk_sdlog tpk_crashlog tpk_profiler tpk_audio
	INCLUDE_DIRS "."
)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=exit"
	"-Wl,-e,ue_call_start_cpu0" "-Wl,-u,ue_call_start_cpu0") # entry.c
if(NOT CONFIG_LOG_DEFAULT_LEVEL_NONE)
	target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=dw_gdma_channel_enable_ctrl") # refresh_watch.c
endif()

# make PSRAM_CODE_KB=<n>: the engine's code runs from PSRAM (psram_code/), with
# n KB of room for it in flash; fill_image.py prints how much is unused.
if(UE_PSRAM_CODE_KB)
	target_compile_definitions(${COMPONENT_LIB} PRIVATE UE_PSRAM_CODE_KB=${UE_PSRAM_CODE_KB})
	configure_file(psram_code/psram_code.ld.in ${CMAKE_CURRENT_BINARY_DIR}/psram_code.ld @ONLY)
	target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,-u,ue_psram_load" "-Wl,-u,ue_psram_image")
	set_property(GLOBAL PROPERTY UE_PSRAM_SCRIPT ${CMAKE_CURRENT_BINARY_DIR}/psram_code.ld)
	set_property(GLOBAL PROPERTY UE_PSRAM_FILL ${CMAKE_CURRENT_LIST_DIR}/psram_code/fill_image.py)
endif()
