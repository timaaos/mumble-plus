# This target can also run independently of the full client and server build.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
	cmake_minimum_required(VERSION 3.28)
	project(MumblePlusVideoTests LANGUAGES CXX)
	set(CMAKE_CXX_STANDARD 20)
	set(CMAKE_CXX_STANDARD_REQUIRED ON)
	enable_testing()
	option(video-codec "Test native VP8 encoding and decoding" ON)
endif()

find_package(Qt6 6.6 COMPONENTS Multimedia Widgets Concurrent Test REQUIRED)

add_executable(TestVideoPreview
	TestVideoPreview.cpp
	../../mumble/VideoPreview.cpp
	../../mumble/VideoPreview.h
)
set_target_properties(TestVideoPreview PROPERTIES AUTOMOC ON)
target_include_directories(TestVideoPreview PRIVATE ../../mumble ../..)
target_link_libraries(TestVideoPreview PRIVATE Qt6::Multimedia Qt6::Widgets Qt6::Concurrent Qt6::Test)
add_test(NAME TestVideoPreview COMMAND $<TARGET_FILE:TestVideoPreview>)

if(video-codec)
	if(NOT TARGET PkgConfig::VideoFFmpeg)
		find_package(PkgConfig REQUIRED)
		pkg_check_modules(VideoFFmpeg REQUIRED IMPORTED_TARGET libavcodec libavutil libswscale)
	endif()
	target_sources(TestVideoPreview PRIVATE ../../mumble/VideoEncoder.cpp)
	target_compile_definitions(TestVideoPreview PRIVATE USE_VIDEO_CODEC VIDEO_TEST_TOOLS)
	target_link_libraries(TestVideoPreview PRIVATE PkgConfig::VideoFFmpeg)
	if(TARGET Opus::opus)
		target_link_libraries(TestVideoPreview PRIVATE Opus::opus)
	else()
		find_package(PkgConfig REQUIRED)
		pkg_check_modules(ScreenOpus REQUIRED IMPORTED_TARGET opus)
		target_link_libraries(TestVideoPreview PRIVATE PkgConfig::ScreenOpus)
	endif()
endif()
