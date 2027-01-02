include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/shell/cmd)

list(APPEND SOURCE
    complete.c
    ${REACTOS_SOURCE_DIR}/base/shell/cmd/complete.c
    testlist.c)

add_executable(cmd_unittest ${SOURCE})
target_compile_definitions(cmd_unittest PRIVATE UNICODE _UNICODE)
target_link_libraries(cmd_unittest wine ${PSEH_LIB})
set_module_type(cmd_unittest win32cui)
add_importlibs(cmd_unittest advapi32 msvcrt kernel32)
add_rostests_file(TARGET cmd_unittest)
