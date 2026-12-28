include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/applications/kbswitch)

list(APPEND SOURCE
    LayoutId.c
    ${REACTOS_SOURCE_DIR}/base/applications/kbswitch/klid.c
    testlist.c)

add_definitions(-DUNICODE -D_UNICODE)
add_executable(kbswitch_unittest ${SOURCE})
set_module_type(kbswitch_unittest win32cui)
add_importlibs(kbswitch_unittest advapi32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET kbswitch_unittest)
