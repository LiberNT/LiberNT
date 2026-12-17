
include_directories(
    ${REACTOS_SOURCE_DIR}/base/setup/libernt
    ${REACTOS_SOURCE_DIR}/base/setup/lib
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/zlib
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/drivers
    ${REACTOS_SOURCE_DIR}/sdk/lib/tzlib)

list(APPEND SOURCE
    imageroot.c
    package.c
    setupfont.c
    setupstrings.c
    stagedir.c
    timezone.c
    testlist.c
    ${REACTOS_SOURCE_DIR}/base/setup/libernt/updstage.c
    ${REACTOS_SOURCE_DIR}/base/setup/libernt/updzip.c)

add_executable(libernt_apitest ${SOURCE})
set_module_type(libernt_apitest win32cui)
target_link_libraries(libernt_apitest zlib libwimcore)
add_importlibs(libernt_apitest user32 gdi32 dwmapi advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET libernt_apitest)
add_rostests_file(TARGET libernt)
