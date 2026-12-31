add_executable(cleanmgr_apitest sagerun.c testlist.c)
set_module_type(cleanmgr_apitest win32cui)
add_importlibs(cleanmgr_apitest advapi32 msvcrt kernel32)
add_rostests_file(TARGET cleanmgr_apitest)
