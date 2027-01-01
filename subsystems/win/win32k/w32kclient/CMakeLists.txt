
add_library(w32kclient STATIC
    d3dkmt.c
    dpi.c
    userview.c
    w32kclient.c)

set_wine_module(w32kclient)
target_compile_definitions(w32kclient PRIVATE __WINESRC__ _W32KCLIENT_ _USER32_)
add_dependencies(w32kclient psdk)
