
add_executable(wofutil_apitest wofutil.c testlist.c)
target_link_libraries(wofutil_apitest wine)
set_module_type(wofutil_apitest win32cui)
add_importlibs(wofutil_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET wofutil_apitest)
