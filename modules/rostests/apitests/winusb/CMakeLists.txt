list(APPEND SOURCE
    Cancel.c
    Device.c
    helpers.c
    ShortQueue.c
    Transfer.c
    testlist.c)

add_executable(winusb_apitest ${SOURCE})
target_link_libraries(winusb_apitest wine uuid)
set_module_type(winusb_apitest win32cui)
add_importlibs(winusb_apitest winusb setupapi cfgmgr32 newdev msvcrt kernel32 ntdll)
add_rostests_file(TARGET winusb_apitest)
add_rostests_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/winusb_tablet.inf)
