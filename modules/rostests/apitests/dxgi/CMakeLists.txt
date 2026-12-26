
add_executable(dxgi_apitest
    adapter_removal.c
    dxgi.c
    format_support.cpp
    texture_dimensions.cpp
    composition.cpp
    composition_damage.cpp
    composition_source.cpp
    hwnd_source.cpp
    hwnd_damage.cpp
    window_read.cpp
    frameless_present.c
    composition_lifetime.cpp
    completion_event.cpp
    driver_error.cpp
    held_frame.c
    no_compositor.c
    removed_state.cpp
    nt_open_bundle.cpp
    adapter_flags.cpp
    status_events.cpp
    subresource_surface.cpp
    swapchain_methods.cpp
    swapchain_rules.cpp
    swapchain_size.cpp
    memory_query_cost.cpp
    mode_matching.cpp
    d3d11_level9.cpp
    factory_opengl.cpp
    shared_fence.cpp
    fence_neighbors.cpp
    shared_name.cpp
    gpu_priority.cpp
    kmt_outputdupl.cpp
    offer_resources.cpp
    output_desc.cpp
    output_rules.cpp
    feature_support.cpp
    share_rules.cpp
    shared_dimensions.cpp
    keyedmutex_kill.cpp kmt_gamma.cpp
    d3d10_bindings.cpp
    d3d10_create.cpp
    copy_regions.cpp
    adapter_outputs.cpp
    control_over_frame.cpp
    counters.cpp
    query_order.cpp
    buffer_copy.cpp
    copy_depth_stencil.cpp
    volume_readback.cpp
    wait_vblank.cpp
    window_cloak.cpp
    window_frames.cpp
    dwm_render.cpp
    viewport_levels.cpp
    sampler_default.cpp
    umd_version.cpp
    software_adapter.cpp
    render_only.cpp
    render_stop.cpp
    first_adapter.cpp
    adapter_topology.cpp
    swapchain_upload.cpp
    present_options.cpp
    tearing_present.cpp
    factory_media.cpp
    present_interval.cpp
    window_across_displays.cpp
    detached_output.cpp
    duplicated_outputs.cpp
    testlist.c)

target_include_directories(dxgi_apitest PRIVATE ${REACTOS_SOURCE_DIR}/base/system/dwm)
set_module_type(dxgi_apitest win32cui)
add_importlibs(dxgi_apitest user32 gdi32 advapi32 setupapi cfgmgr32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET dxgi_apitest)
