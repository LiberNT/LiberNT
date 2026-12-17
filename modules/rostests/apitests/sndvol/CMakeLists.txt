
add_executable(sndvol_apitest mixer.c testlist.c)
set_module_type(sndvol_apitest win32cui)
target_link_libraries(sndvol_apitest uuid)
add_importlibs(sndvol_apitest ole32 gdi32 user32 msvcrt kernel32)
add_rostests_file(TARGET sndvol_apitest)
