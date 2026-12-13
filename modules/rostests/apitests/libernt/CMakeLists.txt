
list(APPEND SOURCE
    imageroot.c
    setupfont.c
    stagedir.c
    timezone.c
    testlist.c
    ${REACTOS_SOURCE_DIR}/base/setup/libernt/updstage.c)

add_executable(libernt_apitest ${SOURCE})
set_module_type(libernt_apitest win32cui)
add_importlibs(libernt_apitest user32 gdi32 dwmapi advapi32 msvcrt kernel32)
add_rostests_file(TARGET libernt_apitest)
add_rostests_file(TARGET libernt)
