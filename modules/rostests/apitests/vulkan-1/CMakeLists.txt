
include_directories(${REACTOS_SOURCE_DIR}/submodules/mesa/include)

add_executable(vulkan-1_apitest descriptor_variable_count.c driver_objects.c loader.c software_present.c testlist.c driver_objects.rc)
target_link_libraries(vulkan-1_apitest wine)
set_module_type(vulkan-1_apitest win32cui)
add_importlibs(vulkan-1_apitest psapi advapi32 user32 msvcrt kernel32)
add_rostests_file(TARGET vulkan-1_apitest)

spec2def(vulkan-1_testdriver.dll driver_objects.spec)
add_library(vulkan-1_testdriver MODULE driver_objects_driver.c ${CMAKE_CURRENT_BINARY_DIR}/vulkan-1_testdriver.def)
set_module_type(vulkan-1_testdriver win32dll)
add_importlibs(vulkan-1_testdriver msvcrt kernel32)
foreach(_part driver layer)
    spec2def(vulkan-1_loader${_part}.dll loader_${_part}.spec)
    add_library(vulkan-1_loader${_part} MODULE loader_${_part}.c ${CMAKE_CURRENT_BINARY_DIR}/vulkan-1_loader${_part}.def)
    set_module_type(vulkan-1_loader${_part} win32dll)
    add_importlibs(vulkan-1_loader${_part} msvcrt kernel32)
endforeach()

add_dependencies(vulkan-1_apitest vulkan-1_testdriver vulkan-1_loaderdriver vulkan-1_loaderlayer)
set_property(SOURCE driver_objects.rc APPEND PROPERTY OBJECT_DEPENDS
    ${CMAKE_CURRENT_BINARY_DIR}/vulkan-1_testdriver.dll
    ${CMAKE_CURRENT_BINARY_DIR}/vulkan-1_loaderdriver.dll
    ${CMAKE_CURRENT_BINARY_DIR}/vulkan-1_loaderlayer.dll)
