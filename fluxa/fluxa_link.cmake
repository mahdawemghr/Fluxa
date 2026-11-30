# SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
#
# Links Fluxa's optional parts into the `chiaki` target. Included from gui/CMakeLists.txt after
# the target exists. Uses the plain target_link_libraries signature, like the rest of that file.

if(FLUXA_HAVE_RIFE)
	# swscale (colour conversion) is not among the FFmpeg parts Chiaki-ng itself needs
	find_package(FFMPEG REQUIRED COMPONENTS swscale)
	target_link_libraries(chiaki fluxa-rife FFMPEG::swscale)
	target_compile_definitions(chiaki PRIVATE FLUXA_HAVE_RIFE)

	# Offline test of the frame generator (no PS5 needed). Not part of the normal build:
	#   cmake --build build --target fluxa-framegen-test
	add_executable(fluxa-framegen-test EXCLUDE_FROM_ALL
		${CMAKE_CURRENT_LIST_DIR}/tests/fluxa_test.cpp
		${CMAKE_CURRENT_LIST_DIR}/src/frame_gen.cpp
		${CMAKE_CURRENT_LIST_DIR}/src/frame_stats.cpp
		${CMAKE_CURRENT_LIST_DIR}/src/live_state.cpp
		${CMAKE_CURRENT_LIST_DIR}/src/frame_processor.cpp
		${CMAKE_CURRENT_LIST_DIR}/src/qml_bridge.cpp
		${CMAKE_CURRENT_LIST_DIR}/src/network_test.cpp
		${CMAKE_CURRENT_LIST_DIR}/src/gpu_test.cpp
		${CMAKE_CURRENT_LIST_DIR}/include/fluxa/gpu_test.h
		${CMAKE_CURRENT_LIST_DIR}/include/fluxa/network_test.h
		${CMAKE_CURRENT_LIST_DIR}/include/fluxa/qml_bridge.h
	)
	target_compile_definitions(fluxa-framegen-test PRIVATE FLUXA_HAVE_RIFE)
	target_include_directories(fluxa-framegen-test PRIVATE ${FLUXA_INCLUDE_DIR})
	target_link_libraries(fluxa-framegen-test chiaki-lib fluxa-rife FFMPEG::swscale FFMPEG::avcodec FFMPEG::avutil Qt::Core Qt::Gui)
endif()


