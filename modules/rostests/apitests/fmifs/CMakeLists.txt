
list(APPEND SOURCE
    FormatEx.c
    testlist.c)

add_executable(fmifs_apitest ${SOURCE})
set_module_type(fmifs_apitest win32cui)
add_importlibs(fmifs_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET fmifs_apitest)
