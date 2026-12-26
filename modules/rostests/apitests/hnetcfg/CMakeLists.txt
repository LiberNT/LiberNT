
add_executable(hnetcfg_apitest FirewallElevation.c FirewallRules.c testlist.c)
set_module_type(hnetcfg_apitest win32cui)
target_link_libraries(hnetcfg_apitest uuid)
add_importlibs(hnetcfg_apitest ole32 oleaut32 user32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET hnetcfg_apitest)
