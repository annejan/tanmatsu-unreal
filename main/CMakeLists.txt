# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(
	SRCS "main.c"
	PRIV_REQUIRES esp_app_format esp_timer fatfs nvs_flash badge-bsp unreal
		tpk_display tpk_sdlog tpk_crashlog tpk_profiler
	INCLUDE_DIRS "."
)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=exit")
