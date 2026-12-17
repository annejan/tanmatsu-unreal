# SPDX-License-Identifier: CC0-1.0
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/port-kit/components)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(application)

# The engine's code, linked to run from PSRAM (main/psram_code/). Its bytes go
# into the app's read-only data right after the link, before the app's image.
get_property(ue_psram_script GLOBAL PROPERTY UE_PSRAM_SCRIPT)
if(ue_psram_script)
	get_property(ue_psram_fill GLOBAL PROPERTY UE_PSRAM_FILL)
	idf_build_get_property(exe EXECUTABLE)
	idf_build_get_property(python PYTHON)
	target_link_options(${exe} PRIVATE "-T" "${ue_psram_script}")
	set_property(TARGET ${exe} APPEND PROPERTY LINK_DEPENDS ${ue_psram_script} ${ue_psram_fill})
	add_custom_command(TARGET ${exe} POST_BUILD COMMAND ${python} ${ue_psram_fill} $<TARGET_FILE:${exe}> VERBATIM)
endif()
