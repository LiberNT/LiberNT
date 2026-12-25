
add_executable(vulkan-1_apitest descriptor_variable_count.c draw_dispatch.c driver_objects.c software_present.c testlist.c driver_objects.rc)
target_link_libraries(vulkan-1_apitest wine)
set_module_type(vulkan-1_apitest win32cui)
add_importlibs(vulkan-1_apitest psapi advapi32 user32 msvcrt kernel32)
add_rostests_file(TARGET vulkan-1_apitest)

add_library(vulkan-1_testdriver MODULE driver_objects_driver.c)
set_module_type(vulkan-1_testdriver win32dll)
add_importlibs(vulkan-1_testdriver msvcrt kernel32)
add_dependencies(vulkan-1_apitest vulkan-1_testdriver)
set_property(SOURCE driver_objects.rc APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/vulkan-1_testdriver.dll)
