
spec2def(odbc32_widedrv.dll driver.spec)
add_library(odbc32_widedrv MODULE
    driver.c
    ${CMAKE_CURRENT_BINARY_DIR}/odbc32_widedrv.def)
set_module_type(odbc32_widedrv win32dll)
add_importlibs(odbc32_widedrv msvcrt kernel32 ntdll)
add_rostests_file(TARGET odbc32_widedrv)

spec2def(odbc32_ansidrv.dll ansidrv.spec)
add_library(odbc32_ansidrv MODULE
    ansidrv.c
    ${CMAKE_CURRENT_BINARY_DIR}/odbc32_ansidrv.def)
set_module_type(odbc32_ansidrv win32dll)
add_importlibs(odbc32_ansidrv msvcrt kernel32 ntdll)
add_rostests_file(TARGET odbc32_ansidrv)

add_executable(odbc32_apitest AnsiDriver.c AnsiNames.c ConnectString.c PassedText.c WideDriver.c register.c testlist.c)
set_module_type(odbc32_apitest win32cui)
add_importlibs(odbc32_apitest odbc32 advapi32 msvcrt kernel32)
add_dependencies(odbc32_apitest odbc32_ansidrv odbc32_widedrv)
add_rostests_file(TARGET odbc32_apitest)
