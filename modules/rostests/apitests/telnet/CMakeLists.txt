
include_directories(
    ${REACTOS_SOURCE_DIR}/base/applications/network/telnet
    ${REACTOS_SOURCE_DIR}/base/applications/network/telnet/src)

add_executable(telnet_apitest
    KeyDefOwnership.cpp
    testlist.c)

set_module_type(telnet_apitest win32cui)
target_link_libraries(telnet_apitest cpprt)
set_target_cpp_properties(telnet_apitest WITH_EXCEPTIONS)
add_importlibs(telnet_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET telnet_apitest)
