
add_executable(mf_apitest PMPSession.c testlist.c)
set_module_type(mf_apitest win32cui)
target_link_libraries(mf_apitest uuid mfuuid)
add_importlibs(mf_apitest mfplat msvcrt kernel32)
add_rostests_file(TARGET mf_apitest)
