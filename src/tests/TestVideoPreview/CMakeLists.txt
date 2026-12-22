find_package(Qt6 6.6 COMPONENTS Multimedia MultimediaWidgets REQUIRED)

add_executable(TestVideoPreview
	TestVideoPreview.cpp
	../../mumble/VideoPreview.cpp
	../../mumble/VideoPreview.h
)
set_target_properties(TestVideoPreview PROPERTIES AUTOMOC ON)
target_include_directories(TestVideoPreview PRIVATE ../../mumble)
target_link_libraries(TestVideoPreview PRIVATE Qt6::Multimedia Qt6::MultimediaWidgets Qt6::Test)
add_test(NAME TestVideoPreview COMMAND $<TARGET_FILE:TestVideoPreview>)

if(video-codec)
	find_package(Qt6 COMPONENTS Concurrent REQUIRED)
	if(NOT TARGET PkgConfig::VideoFFmpeg)
		find_package(PkgConfig REQUIRED)
		pkg_check_modules(VideoFFmpeg REQUIRED IMPORTED_TARGET libavcodec libavutil libswscale)
	endif()
	target_sources(TestVideoPreview PRIVATE ../../mumble/VideoEncoder.cpp)
	target_compile_definitions(TestVideoPreview PRIVATE USE_VIDEO_CODEC)
	target_link_libraries(TestVideoPreview PRIVATE PkgConfig::VideoFFmpeg Qt6::Concurrent)
endif()
