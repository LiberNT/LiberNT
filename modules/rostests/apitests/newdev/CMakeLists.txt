add_executable(newdev_apitest
    InstallDriverRestart.c
    protocol.c
    UninstallDriver.c
    UpdateDriver.c
    UpdateDriverRanking.c
    TpmIntelIdMatching.c
    testlist.c)

set_module_type(newdev_apitest win32cui)
add_importlibs(newdev_apitest newdev setupapi user32 msvcrt kernel32)
add_rostests_file(TARGET newdev_apitest)
add_rostests_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/newdev_winusb.inf)
