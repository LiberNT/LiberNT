
add_executable(net_apitest CmdKeyCommand.c NetServiceCommand.c NetStartCommand.c NetStartWait.c NetUseCommand.c NetUserCommand.c testlist.c)
set_module_type(net_apitest win32cui)
target_include_directories(net_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/applications/network/net)
add_importlibs(net_apitest netapi32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET net_apitest)
