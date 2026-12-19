add_executable(wevtapi_apitest ChannelEnum.c ChannelConfig.c LogInfo.c ChannelQuery.c testlist.c)
set_module_type(wevtapi_apitest win32cui)
add_importlibs(wevtapi_apitest wevtapi advapi32 msvcrt kernel32)
add_rostests_file(TARGET wevtapi_apitest)
