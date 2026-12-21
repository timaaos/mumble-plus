find_package(Qt6 COMPONENTS Widgets REQUIRED)

add_executable(TestTitleBar TestTitleBar.cpp ../../mumble/TitleBar.cpp ../../mumble/TitleBar.h ../../../themes/DefaultTheme.qrc)
set_target_properties(TestTitleBar PROPERTIES AUTOMOC ON AUTORCC ON)
target_include_directories(TestTitleBar PRIVATE ../../mumble)
target_link_libraries(TestTitleBar PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME TestTitleBar COMMAND $<TARGET_FILE:TestTitleBar>)
