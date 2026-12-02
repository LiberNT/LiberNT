include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/setup/libernt)

list(APPEND SOURCE
    detect.c
    ${REACTOS_SOURCE_DIR}/base/setup/libernt/appsdetect.c
    testlist.c)

add_executable(oobeapps_unittest ${SOURCE})
target_link_libraries(oobeapps_unittest wine ${PSEH_LIB})
set_module_type(oobeapps_unittest win32cui)
add_importlibs(oobeapps_unittest advapi32 msvcrt kernel32)
add_rostests_file(TARGET oobeapps_unittest)
