include_guard(GLOBAL)

find_package(PkgConfig REQUIRED)
pkg_check_modules(VideoFFmpeg REQUIRED IMPORTED_TARGET GLOBAL libavcodec libavutil libswscale)

# Static FFmpeg can pass bare library names (e.g. vpx.lib) through pkg-config.
# Keep the package's search paths available to link.exe for those dependencies.
if(MSVC AND "--static" IN_LIST PKG_CONFIG_ARGN)
	target_link_directories(PkgConfig::VideoFFmpeg INTERFACE
		${VideoFFmpeg_LIBRARY_DIRS} "${VideoFFmpeg_libavcodec_LIBDIR}")
endif()
