add_executable(fsutil_apitest
    file.c
    volume.c
    testlist.c)

target_include_directories(fsutil_apitest PRIVATE ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include)
set_module_type(fsutil_apitest win32cui)
add_importlibs(fsutil_apitest msvcrt kernel32)
add_rostests_file(TARGET fsutil_apitest)
