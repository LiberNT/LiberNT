include_directories(${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include)

list(APPEND SOURCE
    complete.c
    testlist.c)

add_executable(cmd_unittest ${SOURCE})
target_link_libraries(cmd_unittest wine ${PSEH_LIB})
set_module_type(cmd_unittest win32cui)
add_importlibs(cmd_unittest msvcrt kernel32)
add_rostests_file(TARGET cmd_unittest)
