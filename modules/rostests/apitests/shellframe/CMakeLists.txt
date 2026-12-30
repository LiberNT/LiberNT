
list(APPEND SOURCE
    DarkFrame.cpp
    GlassContent.cpp
    GlassText.cpp
    GlassTone.cpp
    testlist.c)

add_executable(shellframe_apitest ${SOURCE})
set_property(TARGET shellframe_apitest PROPERTY CXX_STANDARD 17)
set_property(TARGET shellframe_apitest PROPERTY CXX_STANDARD_REQUIRED ON)
target_link_libraries(shellframe_apitest shellframe cppstl cpprt uuid)
set_module_type(shellframe_apitest win32cui)
target_compile_definitions(shellframe_apitest PRIVATE UNICODE _UNICODE)
add_importlibs(shellframe_apitest advapi32 user32 gdi32 gdiplus shell32 shlwapi comctl32 dwmapi uxtheme ole32 msvcrt kernel32)
add_rostests_file(TARGET shellframe_apitest)
