include_directories(
    ${LIBERNT_SOURCE_DIR}/modules/rostests/apitests/include
    ${LIBERNT_SOURCE_DIR}/dll/win32/inputswitch)

list(APPEND SOURCE
    LayoutId.c
    ${LIBERNT_SOURCE_DIR}/dll/win32/inputswitch/klid.c
    testlist.c)

add_definitions(-DUNICODE -D_UNICODE)
add_executable(kbswitch_unittest ${SOURCE})
set_module_type(kbswitch_unittest win32cui)
add_importlibs(kbswitch_unittest advapi32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET kbswitch_unittest)
