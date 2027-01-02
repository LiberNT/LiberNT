list(APPEND SOURCE
    alias_barrier.cpp
    allocator.cpp
    barrier.cpp
    blend_rules.cpp
    coverage.cpp
    budget.cpp
    bgwork.cpp
    blend.cpp
    bundle.cpp
    capsuse.cpp
    cmdsig.cpp
    committed.cpp
    composition.cpp
    contexts.cpp
    createlayout.cpp
    ddibuild.cpp
    descheap.cpp
    descriptor_tables.cpp
    device.cpp
    devlevel.cpp
    driver_parts.cpp
    evict_queued.cpp
    held_queue.cpp
    dred.cpp
    emptyclient.cpp
    factory.cpp
    fencekill.cpp
    clear_formats.cpp
    clip_cull.cpp
    removedfence.cpp
    shader_root_signature.cpp
    so_declarations.cpp
    so_streams.cpp
    so_values.cpp
    stage_linkage.cpp
    line_modes.cpp
    index_fetch.cpp
    input_layouts.cpp
    list_rules.cpp
    depth_views.cpp
    resolve.cpp
    mesh.cpp
    feedback.cpp
    features.cpp
    formatsupport.cpp
    heapdesc.cpp
    heaps.cpp
    heaps_parallel.cpp
    interfaces.cpp
    legacy_barriers.cpp
    nulloutput.cpp
    packedyuv.cpp
    pipeline.cpp
    pipelib.cpp
    placedres.cpp
    planar.cpp predication.cpp
    present_data.cpp
    presentwait.cpp
    psodesc.cpp
    queryheap.cpp
    queue.cpp
    queuedesc.cpp
    raster.cpp
    relaxed.cpp
    renderpass.cpp
    resdesc.cpp
    resource_formats.cpp
    rootblob.cpp
    rootsig.cpp
    rsserial.cpp
    rootstate.cpp
    creation_states.cpp
    footprints.cpp
    forced_samples.cpp
    depth_rules.cpp
    shared_shapes.cpp
    hull_index.cpp
    sharedfence.cpp
    sample_rate.cpp
    indexed_resources.cpp
    indirect_args.cpp
    sampler.cpp
    sampling.cpp sampling_lod.cpp
    shaderops.cpp so_stages.cpp
    shaders.cpp
    removed_calls.cpp
    stablepower.cpp
    swapchain.cpp
    swapformat.cpp
    swizzle.cpp
    tier_dispatch.cpp
    topology.cpp
    uav.cpp
    uavclear.cpp
    typed_load.cpp
    util.cpp
    versions.cpp
    viewdesc.cpp
    vertex_fetch.cpp
    video.cpp
    viewinst.cpp
    vkinstance.cpp
    clear_state.cpp
    raytracing.cpp
    state_objects.cpp
    shading_rates.cpp
    vkswapchain.cpp
    vrs.cpp
    warp.cpp
    word_views.cpp
    testlist.c)

set_source_files_properties(alias_barrier.cpp ddibuild.cpp driver_parts.cpp present_data.cpp PROPERTIES COMPILE_FLAGS "-UD3D_UMD_INTERFACE_VERSION -DD3D_UMD_INTERFACE_VERSION=0x11000")
add_executable(d3d12_apitest ${SOURCE})
set_module_type(d3d12_apitest win32cui)
target_compile_definitions(d3d12_apitest PRIVATE WIDL_EXPLICIT_AGGREGATE_RETURNS)
set_source_files_properties(legacy_barriers.cpp PROPERTIES COMPILE_FLAGS "-UD3D_UMD_INTERFACE_VERSION -DD3D_UMD_INTERFACE_VERSION=0x11000")
target_link_libraries(d3d12_apitest uuid dxguid cpprt)
add_importlibs(d3d12_apitest d3d12 dxgi d3dcompiler_47 user32 gdi32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET d3d12_apitest)

spec2def(vkhardware.dll vkhardware.spec)
add_library(vkhardware MODULE vkhardware.c ${CMAKE_CURRENT_BINARY_DIR}/vkhardware.def)
set_module_type(vkhardware win32dll ENTRYPOINT 0)
add_importlibs(vkhardware user32 msvcrt kernel32)
add_dependencies(d3d12_apitest vkhardware)
add_rostests_file(TARGET vkhardware)
