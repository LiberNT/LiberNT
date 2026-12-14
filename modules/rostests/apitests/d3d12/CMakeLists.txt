
list(APPEND SOURCE
    allocator.cpp
    barrier.cpp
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
    device.cpp
    devlevel.cpp
    dred.cpp
    emptyclient.cpp
    factory.cpp
    fencekill.cpp
    mesh.cpp
    feedback.cpp
    features.cpp
    formatsupport.cpp
    heapdesc.cpp
    heaps.cpp
    interfaces.cpp
    nulloutput.cpp
    packedyuv.cpp
    pipeline.cpp
    pipelib.cpp
    placedres.cpp
    presentwait.cpp
    psodesc.cpp
    queryheap.cpp
    queue.cpp
    queuedesc.cpp
    raster.cpp
    relaxed.cpp
    renderpass.cpp
    resdesc.cpp
    rootblob.cpp
    rootsig.cpp
    rsserial.cpp
    rootstate.cpp
    sharedfence.cpp
    sampler.cpp
    shaders.cpp
    stablepower.cpp
    swapchain.cpp
    swapformat.cpp
    swizzle.cpp
    tier_dispatch.cpp
    topology.cpp
    uav.cpp
    uavclear.cpp
    util.cpp
    versions.cpp
    viewdesc.cpp
    video.cpp
    viewinst.cpp
    vkinstance.cpp
    vkswapchain.cpp
    vrs.cpp
    testlist.c)

set_source_files_properties(ddibuild.cpp PROPERTIES COMPILE_FLAGS "-UD3D_UMD_INTERFACE_VERSION -DD3D_UMD_INTERFACE_VERSION=0x11000")
add_executable(d3d12_apitest ${SOURCE})
set_module_type(d3d12_apitest win32cui)
target_compile_definitions(d3d12_apitest PRIVATE WIDL_EXPLICIT_AGGREGATE_RETURNS)
target_link_libraries(d3d12_apitest uuid dxguid cpprt)
add_importlibs(d3d12_apitest d3d12 dxgi user32 gdi32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET d3d12_apitest)

spec2def(vkhardware.dll vkhardware.spec)
add_library(vkhardware MODULE vkhardware.c ${CMAKE_CURRENT_BINARY_DIR}/vkhardware.def)
set_module_type(vkhardware win32dll ENTRYPOINT 0)
add_importlibs(vkhardware msvcrt kernel32)
add_dependencies(d3d12_apitest vkhardware)
add_rostests_file(TARGET vkhardware)
