
list(APPEND SOURCE
    AtlThunk.c
    testlist.c)

add_executable(atlthunk_apitest ${SOURCE})
set_module_type(atlthunk_apitest win32cui)
add_importlibs(atlthunk_apitest atlthunk msvcrt kernel32 ntdll)
add_rostests_file(TARGET atlthunk_apitest)
