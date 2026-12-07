
add_executable(bcdedit_apitest bcdedit.c testlist.c)
set_module_type(bcdedit_apitest win32cui)
add_importlibs(bcdedit_apitest advapi32 msvcrt kernel32)
add_rostests_file(TARGET bcdedit_apitest)
