
add_executable(winmm_apitest defaultchange.c mapper.c mcidrivers.c midisynth.c openfirst.c startupdefault.c volume.c testlist.c)
target_link_libraries(winmm_apitest wine uuid)
set_module_type(winmm_apitest win32cui)
add_importlibs(winmm_apitest winmm setupapi ole32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET winmm_apitest)
