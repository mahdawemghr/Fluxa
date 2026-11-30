# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#
# Fluxa sources. Included from gui/CMakeLists.txt so the Fluxa code stays in this folder and
# only a few lines in upstream files need to know about it.

set(FLUXA_SOURCES
	${CMAKE_CURRENT_LIST_DIR}/include/fluxa/input_source.h
	${CMAKE_CURRENT_LIST_DIR}/include/fluxa/gpu_test.h
	${CMAKE_CURRENT_LIST_DIR}/src/gpu_test.cpp
	${CMAKE_CURRENT_LIST_DIR}/include/fluxa/network_test.h
	${CMAKE_CURRENT_LIST_DIR}/src/network_test.cpp
	${CMAKE_CURRENT_LIST_DIR}/include/fluxa/qml_bridge.h
	${CMAKE_CURRENT_LIST_DIR}/src/qml_bridge.cpp
	${CMAKE_CURRENT_LIST_DIR}/include/fluxa/live_state.h
	${CMAKE_CURRENT_LIST_DIR}/src/live_state.cpp
	${CMAKE_CURRENT_LIST_DIR}/include/fluxa/frame_stats.h
	${CMAKE_CURRENT_LIST_DIR}/src/frame_stats.cpp
	${CMAKE_CURRENT_LIST_DIR}/include/fluxa/frame_processor.h
	${CMAKE_CURRENT_LIST_DIR}/src/frame_processor.cpp
	${CMAKE_CURRENT_LIST_DIR}/include/fluxa/remote_play_source.h
	${CMAKE_CURRENT_LIST_DIR}/src/remote_play_source.cpp
	${CMAKE_CURRENT_LIST_DIR}/ui/fluxa_ui.qrc
)
set(FLUXA_INCLUDE_DIR ${CMAKE_CURRENT_LIST_DIR}/include)

# Optional: frame generation with RIFE (M2b). Needs ncnn in <repo>/ncnn, which
# scripts/windows/fetch_ncnn.ps1 downloads. Without it Fluxa builds and runs as pass-through only.
set(FLUXA_NCNN_DIR ${CMAKE_CURRENT_LIST_DIR}/../ncnn)
set(FLUXA_HAVE_RIFE OFF)
if(EXISTS ${FLUXA_NCNN_DIR}/CMakeLists.txt)
	set(FLUXA_HAVE_RIFE ON)
	list(APPEND FLUXA_SOURCES
		${CMAKE_CURRENT_LIST_DIR}/include/fluxa/rife_interpolator.h
		${CMAKE_CURRENT_LIST_DIR}/include/fluxa/frame_gen.h
		${CMAKE_CURRENT_LIST_DIR}/src/frame_gen.cpp
	)
	add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/third-party/rife ${CMAKE_BINARY_DIR}/fluxa-rife)
	message(STATUS "Fluxa: frame generation (RIFE) enabled")
else()
	message(STATUS "Fluxa: ncnn not found in ${FLUXA_NCNN_DIR}, frame generation disabled (run scripts/windows/fetch_ncnn.ps1)")
endif()



