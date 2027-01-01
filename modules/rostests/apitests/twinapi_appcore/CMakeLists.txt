add_executable(twinapi_appcore_apitest
    AppNotify.c
    testlist.c)
set_module_type(twinapi_appcore_apitest win32cui)
target_link_libraries(twinapi_appcore_apitest ${PSEH_LIB})
add_importlibs(twinapi_appcore_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET twinapi_appcore_apitest)
