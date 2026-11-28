
spec2def(msvcr120_app.dll msvcr120_app.spec)

add_library(msvcr120_app MODULE
    ${CMAKE_CURRENT_BINARY_DIR}/msvcr120_app_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcr120_app.def)

set_module_type(msvcr120_app win32dll ENTRYPOINT 0)
target_link_libraries(msvcr120_app wine)
add_importlibs(msvcr120_app msvcrt kernel32 ntdll)
add_cd_file(TARGET msvcr120_app DESTINATION reactos/system32 FOR all)
