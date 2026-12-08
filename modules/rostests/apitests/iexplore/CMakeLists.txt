
add_executable(iexplore_apitest DesktopIcon.c Registration.c testlist.c)
set_module_type(iexplore_apitest win32cui)
add_importlibs(iexplore_apitest shell32 ole32 shlwapi advapi32 user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET iexplore_apitest)
