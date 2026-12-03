add_executable(certutil_apitest
    EncodeDecode.c
    testlist.c)

target_include_directories(certutil_apitest PRIVATE ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include)
set_module_type(certutil_apitest win32cui)
add_importlibs(certutil_apitest msvcrt kernel32)
add_rostests_file(TARGET certutil_apitest)
