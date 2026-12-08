
add_executable(lnttheme_apitest lnttheme.c testlist.c)
set_module_type(lnttheme_apitest win32cui)
add_importlibs(lnttheme_apitest uxtheme advapi32 shell32 user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET lnttheme_apitest)
