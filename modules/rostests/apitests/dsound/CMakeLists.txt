
add_executable(dsound_apitest caps.c testlist.c)
set_module_type(dsound_apitest win32cui)
target_link_libraries(dsound_apitest dxguid uuid)
add_importlibs(dsound_apitest dsound ole32 user32 msvcrt kernel32)
add_rostests_file(TARGET dsound_apitest)
