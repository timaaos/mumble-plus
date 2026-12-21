add_executable(TestBundledThemes
	TestBundledThemes.cpp
	../../mumble/SkinColors.cpp
	../../mumble/ThemeInfo.cpp
	../../../themes/PaletteThemes.qrc
	../../../themes/DefaultTheme.qrc
)
set_target_properties(TestBundledThemes PROPERTIES AUTOMOC ON AUTORCC ON)
target_include_directories(TestBundledThemes PRIVATE ../../mumble)
find_package(Qt6 COMPONENTS Widgets Svg REQUIRED)
target_link_libraries(TestBundledThemes PRIVATE Qt6::Widgets Qt6::Svg Qt6::Test)
add_test(NAME TestBundledThemes COMMAND $<TARGET_FILE:TestBundledThemes>)
