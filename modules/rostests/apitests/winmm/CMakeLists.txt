
add_executable(winmm_apitest defaultchange.c mapper.c openfirst.c startupdefault.c TimeApiHeader.c TimeApiHeaderCxx.cpp testlist.c)
add_executable(winmm_apitest avitime.c defaultchange.c mapper.c openfirst.c soundformat.c startupdefault.c testlist.c wavefile.c)
target_link_libraries(winmm_apitest wine uuid)
set_module_type(winmm_apitest win32cui)
add_importlibs(winmm_apitest winmm setupapi ole32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET winmm_apitest)
