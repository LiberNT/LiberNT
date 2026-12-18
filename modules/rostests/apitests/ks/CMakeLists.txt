
add_executable(ks_apitest JackInfo.c KsCreate2.c SizedList.c SoftwareBus.c StreamingDevice.c VolumeNodes.c WaveRTPin.c testlist.c)
target_link_libraries(ks_apitest wine uuid)
set_module_type(ks_apitest win32cui)
add_importlibs(ks_apitest advapi32 setupapi cfgmgr32 user32 ole32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET ks_apitest)
