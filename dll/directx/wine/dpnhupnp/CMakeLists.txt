
spec2def(dpnhupnp.dll dpnhupnp.spec)

list(APPEND SOURCE
    main.c
    ${CMAKE_CURRENT_BINARY_DIR}/dpnhupnp_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/dpnhupnp.def)

add_library(dpnhupnp MODULE ${SOURCE} version.rc)
set_module_type(dpnhupnp win32dll)
target_compile_definitions(dpnhupnp PRIVATE __WINESRC__)
target_link_libraries(dpnhupnp wine wine_dll_register wine_dll_canunload)
add_importlibs(dpnhupnp msvcrt kernel32 ntdll)
add_cd_file(TARGET dpnhupnp DESTINATION reactos/system32 FOR all)
set_wine_module(dpnhupnp)
