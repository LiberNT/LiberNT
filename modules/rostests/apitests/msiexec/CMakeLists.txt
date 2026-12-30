
add_executable(msiexec_apitest packageerror.c repair.c restart.c testlist.c repair.rc)
set_module_type(msiexec_apitest win32cui)
add_importlibs(msiexec_apitest msi ole32 user32 msvcrt kernel32)
add_rostests_file(TARGET msiexec_apitest)

function(add_repair_fixture name version product)
    set(target msiexec_repair_${name})
    add_library(${target} MODULE version.rc)
    set_module_type(${target} win32dll ENTRYPOINT 0)
    target_compile_definitions(${target} PRIVATE FILE_MAJOR=${version} PRODUCT_MAJOR=${product})
    add_dependencies(msiexec_apitest ${target})
    set_property(SOURCE repair.rc APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/${target}.dll)
endfunction()

add_repair_fixture(source 2 2)
add_repair_fixture(older 1 1)
add_repair_fixture(equal 2 1)
add_repair_fixture(newer 3 1)
