
spec2def(msvcp120_app.dll msvcp120_app.spec)

add_library(msvcp120_app MODULE
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp120_app_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcp120_app.def)

set_module_type(msvcp120_app win32dll ENTRYPOINT 0)
target_link_libraries(msvcp120_app wine)
add_importlibs(msvcp120_app msvcrt kernel32 ntdll)
add_cd_file(TARGET msvcp120_app DESTINATION reactos/system32 FOR all)
