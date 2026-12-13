add_executable(dcomp_apitest
    composition_minimize.c
    composition_modechange.c
    composition_present.c
    dwm_exports.c
    noredirection.c
    surface_handle.c
    target_lifetime.c
    visual.c
    visual_tree.c
    testlist.c)

set_module_type(dcomp_apitest win32cui)
target_link_libraries(dcomp_apitest uuid dxguid)
add_importlibs(dcomp_apitest psapi user32 gdi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET dcomp_apitest)
