
list(APPEND SOURCE
    FilterRenderService.c
    testlist.c)

add_executable(evr_apitest ${SOURCE})
target_link_libraries(evr_apitest strmiids mfuuid dxguid uuid)
set_module_type(evr_apitest win32cui)
add_importlibs(evr_apitest ole32 msvcrt kernel32)
add_rostests_file(TARGET evr_apitest)
