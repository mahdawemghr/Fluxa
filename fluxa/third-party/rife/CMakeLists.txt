# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#
# RIFE frame interpolation (rife-ncnn-vulkan sources + ncnn), built as the static library fluxa-rife.
# Added from fluxa/fluxa.cmake only when <repo>/ncnn exists (see scripts/windows/fetch_ncnn.ps1).

find_package(Vulkan REQUIRED)

# ncnn (2022) declares an old cmake_minimum_required that CMake 4 rejects; applies to this folder only
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

# ncnn: GPU inference on Vulkan, built from source with the options RIFE was benchmarked with
include(${CMAKE_CURRENT_LIST_DIR}/ncnn_options.cmake)
set(NCNN_OPENMP OFF CACHE BOOL "" FORCE)      # GPU inference only; avoids shipping an OpenMP runtime
set(NCNN_SHARED_LIB OFF CACHE BOOL "" FORCE)
# RIFE runs on the GPU, so ncnn's CPU kernels are never used. Build only the baseline CPU code:
# old ncnn's XOP / AVX-512 variants do not compile with clang-cl, and none of them are needed.
set(NCNN_RUNTIME_CPU OFF CACHE BOOL "" FORCE)
set(NCNN_AVX OFF CACHE BOOL "" FORCE)
set(NCNN_AVX2 OFF CACHE BOOL "" FORCE)
set(NCNN_AVX512 OFF CACHE BOOL "" FORCE)
set(NCNN_AVXVNNI OFF CACHE BOOL "" FORCE)
set(NCNN_XOP OFF CACHE BOOL "" FORCE)
set(NCNN_F16C OFF CACHE BOOL "" FORCE)
set(NCNN_FMA OFF CACHE BOOL "" FORCE)
add_subdirectory(${FLUXA_NCNN_DIR} ${CMAKE_CURRENT_BINARY_DIR}/ncnn EXCLUDE_FROM_ALL)

# RIFE shaders: turned into C headers at build time (same macro as rife-ncnn-vulkan)
macro(fluxa_rife_add_shader SHADER_SRC)
	get_filename_component(SHADER_SRC_NAME_WE ${SHADER_SRC} NAME_WE)
	set(SHADER_COMP_HEADER ${CMAKE_CURRENT_BINARY_DIR}/${SHADER_SRC_NAME_WE}.comp.hex.h)
	add_custom_command(
		OUTPUT ${SHADER_COMP_HEADER}
		COMMAND ${CMAKE_COMMAND} -DSHADER_SRC=${CMAKE_CURRENT_SOURCE_DIR}/${SHADER_SRC} -DSHADER_COMP_HEADER=${SHADER_COMP_HEADER} -P "${CMAKE_CURRENT_SOURCE_DIR}/generate_shader_comp_header.cmake"
		DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${SHADER_SRC}
		COMMENT "RIFE shader ${SHADER_SRC_NAME_WE}.comp"
		VERBATIM
	)
	set_source_files_properties(${SHADER_COMP_HEADER} PROPERTIES GENERATED TRUE)
	list(APPEND FLUXA_RIFE_SHADER_HEADERS ${SHADER_COMP_HEADER})
endmacro()

fluxa_rife_add_shader(rife_preproc.comp)
fluxa_rife_add_shader(rife_postproc.comp)
fluxa_rife_add_shader(rife_preproc_tta.comp)
fluxa_rife_add_shader(rife_postproc_tta.comp)
fluxa_rife_add_shader(rife_flow_tta_avg.comp)
fluxa_rife_add_shader(rife_v2_flow_tta_avg.comp)
fluxa_rife_add_shader(rife_v4_flow_tta_avg.comp)
fluxa_rife_add_shader(rife_flow_tta_temporal_avg.comp)
fluxa_rife_add_shader(rife_v2_flow_tta_temporal_avg.comp)
fluxa_rife_add_shader(rife_v4_flow_tta_temporal_avg.comp)
fluxa_rife_add_shader(rife_out_tta_temporal_avg.comp)
fluxa_rife_add_shader(rife_v4_timestep.comp)
fluxa_rife_add_shader(rife_v4_timestep_tta.comp)
fluxa_rife_add_shader(warp.comp)
fluxa_rife_add_shader(warp_pack4.comp)
fluxa_rife_add_shader(warp_pack8.comp)

add_custom_target(fluxa-rife-shaders DEPENDS ${FLUXA_RIFE_SHADER_HEADERS})

add_library(fluxa-rife STATIC
	rife.cpp
	warp.cpp
	${CMAKE_CURRENT_LIST_DIR}/../../src/rife_interpolator.cpp
)
add_dependencies(fluxa-rife fluxa-rife-shaders)
target_include_directories(fluxa-rife
	PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_LIST_DIR}
	PUBLIC ${CMAKE_CURRENT_LIST_DIR}/../../include)
target_link_libraries(fluxa-rife PRIVATE ncnn Vulkan::Vulkan)
