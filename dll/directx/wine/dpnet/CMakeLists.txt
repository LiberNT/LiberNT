
spec2def(dpnet.dll dpnet.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    address.c
    client.c
    dpnet_main.c
    lobbiedapp.c
    peer.c
    server.c
    threadpool.c
    ${CMAKE_CURRENT_BINARY_DIR}/dpnet_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dpnet.def)

add_library(dpnet MODULE ${SOURCE} version.rc rsrc.rc)
add_idl_reg_scripts(dpnet registry dpnet.idl)
set_module_type(dpnet win32dll)
target_compile_definitions(dpnet PRIVATE __WINESRC__)
target_link_libraries(dpnet uuid dxguid wine wine_dll_register wine_dll_canunload)
add_importlibs(dpnet ole32 advapi32 ws2_32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dpnet DESTINATION reactos/system32 FOR all)
set_wine_module(dpnet)
