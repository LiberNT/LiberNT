
spec2def(msvcr120_app.dll msvcr120_app.spec)

add_library(msvcr120_app MODULE
    ${CMAKE_CURRENT_BINARY_DIR}/msvcr120_app_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcr120_app.def)

if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/msvcr120_app_stubs.c PROPERTIES COMPILE_OPTIONS "-fno-builtin")
endif()

set_module_type(msvcr120_app win32dll ENTRYPOINT 0)
target_link_libraries(msvcr120_app wine)
add_importlibs(msvcr120_app msvcrt kernel32 ntdll)
add_cd_file(TARGET msvcr120_app DESTINATION reactos/system32 FOR all)
