
include_directories(
    ${REACTOS_SOURCE_DIR}/dll/directx/wine/dpwsockx)

add_executable(dpwsockx_apitest OverlappedDrain.c testlist.c)
target_link_libraries(dpwsockx_apitest dxguid wine)
set_module_type(dpwsockx_apitest win32cui)
add_importlibs(dpwsockx_apitest ws2_32 msvcrt kernel32)
add_rostests_file(TARGET dpwsockx_apitest)
