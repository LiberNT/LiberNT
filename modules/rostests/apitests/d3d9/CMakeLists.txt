list(APPEND SOURCE adapter_identity.c alpha_reference.c autogen_mips.c clip_planes.c createflags.c createwindow.c debug_exports.c dxgi_identity.c d3dx_imports.c exmodes.c fullscreen_rules.c fullscreen_window.c garbage_floats.c garbage_states.c hal_render.c hardening.c lockable.c lockable_depth.c present_interval.c presentparams.c primitive_types.c queries.c swapchain_resize.c translation.c updatetexture.c testlist.c)

add_executable(d3d9_apitest ${SOURCE})
target_link_libraries(d3d9_apitest wine)
set_module_type(d3d9_apitest win32cui)
add_importlibs(d3d9_apitest d3d9 gdi32 user32 version msvcrt kernel32)
add_rostests_file(TARGET d3d9_apitest)

foreach(version 0xF000 0x10000 0x11000 0x11001)
    add_library(d3d9_umd_layout_${version} OBJECT umd_layout.c)
    target_compile_definitions(d3d9_umd_layout_${version} PRIVATE TEST_UMD_VERSION=${version})
    add_dependencies(d3d9_umd_layout_${version} psdk)
    add_dependencies(d3d9_apitest d3d9_umd_layout_${version})
endforeach()
