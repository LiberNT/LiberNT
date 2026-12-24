
add_executable(dmloader_apitest DefaultCollection.c testlist.c)
set_module_type(dmloader_apitest win32cui)
target_link_libraries(dmloader_apitest dxguid uuid)
add_importlibs(dmloader_apitest ole32 advapi32 user32 msvcrt kernel32)
add_rostests_file(TARGET dmloader_apitest)
