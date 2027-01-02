add_executable(certutil_apitest
    EncodeDecode.c
    UrlCache.c
    testlist.c)

target_include_directories(certutil_apitest PRIVATE ${LIBERNT_SOURCE_DIR}/modules/rostests/apitests/include)
set_module_type(certutil_apitest win32cui)
add_importlibs(certutil_apitest ws2_32 msvcrt kernel32)
add_rostests_file(TARGET certutil_apitest)
