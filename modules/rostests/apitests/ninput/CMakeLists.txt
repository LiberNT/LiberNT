list(APPEND SOURCE
    common.c
    contracts.c
    gestures.c
    inertia.c
    torture.c
    testlist.c)

add_executable(ninput_apitest ${SOURCE})
set_module_type(ninput_apitest win32cui)
add_importlibs(ninput_apitest user32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET ninput_apitest)
