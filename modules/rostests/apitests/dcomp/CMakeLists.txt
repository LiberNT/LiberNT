add_executable(dcomp_apitest
    child_target.c
    composition_minimize.c
    composition_modechange.c
    composition_present.c
    dwm_exports.c
    noredirection.c
    shared_visual_handle.c
    surface_handle.c
    surface_update.c
    target_lifetime.c
    visual.c
    visual_input.c
    visual_relative.c
    visual_tree.c
    winrt_composition.c
    winrt_expression.c
    winrt_updates.c
    testlist.c)

set_module_type(dcomp_apitest win32cui)
target_link_libraries(dcomp_apitest uuid dxguid)
add_importlibs(dcomp_apitest d3d11 psapi user32 gdi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET dcomp_apitest)
