
add_executable(dbgprint trace.c)
set_module_type(dbgprint win32cui UNICODE)
add_importlibs(dbgprint msvcrt kernel32 ntdll)
add_cd_file(TARGET dbgprint DESTINATION libernt/system32 FOR all)
