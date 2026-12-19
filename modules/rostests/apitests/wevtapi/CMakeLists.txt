add_executable(wevtapi_apitest ChannelEnum.c testlist.c)
set_module_type(wevtapi_apitest win32cui)
add_importlibs(wevtapi_apitest wevtapi msvcrt kernel32)
add_rostests_file(TARGET wevtapi_apitest)
