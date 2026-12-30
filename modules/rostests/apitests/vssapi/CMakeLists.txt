
list(APPEND SOURCE
    FreeSnapshotProperties.c
    testlist.c)

add_executable(vssapi_apitest ${SOURCE})
target_link_libraries(vssapi_apitest uuid)
set_module_type(vssapi_apitest win32cui)
add_importlibs(vssapi_apitest ole32 msvcrt kernel32)
add_rostests_file(TARGET vssapi_apitest)
