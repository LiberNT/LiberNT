include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/drivers/base/kdnet)

add_executable(kdnet_unittest RemoteKey.c testlist.c)
set_module_type(kdnet_unittest win32cui)
add_importlibs(kdnet_unittest msvcrt kernel32 ntdll)
add_rostests_file(TARGET kdnet_unittest)
