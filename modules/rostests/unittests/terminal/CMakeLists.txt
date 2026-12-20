
set(terminal_dir ${REACTOS_SOURCE_DIR}/base/applications/terminal)
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${terminal_dir})

list(APPEND SOURCE
    Environment.cpp
    Profiles.cpp
    VtScreen.cpp
    Win32Input.cpp
    ${terminal_dir}/vt.cpp
    ${terminal_dir}/json.cpp
    ${terminal_dir}/settings.cpp
    ${terminal_dir}/session.cpp
    ${terminal_dir}/view.cpp
    ${terminal_dir}/window.cpp
    ${terminal_dir}/settingsui.cpp
    ${terminal_dir}/main.cpp
    testlist.c)

add_executable(terminal_unittest ${SOURCE})
set_property(TARGET terminal_unittest PROPERTY CXX_STANDARD 17)
set_property(TARGET terminal_unittest PROPERTY CXX_STANDARD_REQUIRED ON)
if(MSVC)
    set_target_cpp_properties(terminal_unittest WITH_EXCEPTIONS)
endif()
target_compile_definitions(terminal_unittest PRIVATE UNICODE _UNICODE)
target_link_libraries(terminal_unittest shellframe cppstl cpprt uuid)
set_module_type(terminal_unittest win32cui)
add_importlibs(terminal_unittest user32 gdi32 gdiplus shell32 shlwapi comctl32 comdlg32 dwmapi uxtheme ole32 advapi32 userenv msvcrt kernel32 ntdll)
add_rostests_file(TARGET terminal_unittest)
