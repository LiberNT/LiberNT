add_executable(lnttheme_apitest lnttheme.c testlist.c)
set_module_type(lnttheme_apitest win32cui)
add_importlibs(lnttheme_apitest uxtheme advapi32 shell32 dwmapi user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET lnttheme_apitest)

spec2def(lnttheme_hold.dll hold.spec)
add_library(lnttheme_hold MODULE
    hold.c
    ${CMAKE_CURRENT_BINARY_DIR}/lnttheme_hold.def)
set_module_type(lnttheme_hold win32dll)
add_importlibs(lnttheme_hold user32 msvcrt kernel32)
add_dependencies(lnttheme_apitest lnttheme_hold)
add_rostests_file(TARGET lnttheme_hold)
