
add_executable(vulkan-1_apitest descriptor_variable_count.c software_present.c testlist.c)
target_link_libraries(vulkan-1_apitest wine)
set_module_type(vulkan-1_apitest win32cui)
add_importlibs(vulkan-1_apitest psapi user32 msvcrt kernel32)
add_rostests_file(TARGET vulkan-1_apitest)
