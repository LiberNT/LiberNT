add_executable(lowdepth_apitest LowDepthModes.c testlist.c)
target_link_libraries(lowdepth_apitest wine)
set_module_type(lowdepth_apitest win32cui)
# Windows shows the 16 and 8 bit modes to programs of an earlier subsystem version only
set_subsystem(lowdepth_apitest console 5.01)
add_importlibs(lowdepth_apitest gdi32 user32 msvcrt kernel32)
add_rostests_file(TARGET lowdepth_apitest)
