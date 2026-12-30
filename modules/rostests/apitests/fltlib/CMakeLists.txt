add_executable(fltlib_apitest FilterCreate.c)
set_module_type(fltlib_apitest win32cui)
add_importlibs(fltlib_apitest fltlib advapi32 msvcrt kernel32)
add_rostests_file(TARGET fltlib_apitest)
