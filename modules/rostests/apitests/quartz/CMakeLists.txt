
list(APPEND SOURCE
    FilterGraphPosition.c
    testlist.c)

add_executable(quartz_apitest ${SOURCE})
target_link_libraries(quartz_apitest strmiids uuid)
set_module_type(quartz_apitest win32cui)
add_importlibs(quartz_apitest ole32 msvcrt kernel32)
add_rostests_file(TARGET quartz_apitest)
