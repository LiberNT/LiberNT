spec2def(netman.dll netman.spec)

list(APPEND SOURCE
    connection.cpp
    manager.cpp
    netman.cpp)

add_library(netman MODULE
    ${SOURCE}
    netman.rc
    ${CMAKE_CURRENT_BINARY_DIR}/netman.def)

set_module_type(netman win32dll UNICODE)
target_link_libraries(netman uuid cpprt atl_classes)
add_delay_importlibs(netman netshell setupapi)
add_importlibs(netman iphlpapi ole32 oleaut32 advapi32 user32 msvcrt kernel32 ntdll)
add_pch(netman netman.h SOURCE)
add_cd_file(TARGET netman DESTINATION reactos/system32 FOR all)
