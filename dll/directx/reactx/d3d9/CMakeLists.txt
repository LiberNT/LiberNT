spec2def(d3d9.dll d3d9.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    adapter.cpp
    batch.cpp
    block.cpp
    buffer.cpp
    caps.cpp
    copy.cpp
    cursor.cpp
    declaration.cpp
    device.cpp
    draw.cpp
    enum.cpp
    ffpixel.cpp
    ffvertex.cpp
    formats.cpp
    hardware.cpp
    identity.cpp
    mapping.cpp
    modes.cpp
    palette.cpp
    perf.cpp
    present.cpp
    process.cpp
    psgp.cpp
    query.cpp
    reference.cpp
    runtime.cpp
    shader.cpp
    shadercheck.cpp
    shadervalidator.cpp
    shadervalidatorps.cpp
    shadervalidatorps1.cpp
    shadervalidatorvs.cpp
    state.cpp
    surface.cpp
    swapchain.cpp
    texture.cpp
    umd.cpp
    validate.cpp
    vertexvm.cpp)

add_library(rxd3d9core ${SOURCE})
# d3d9on12.h includes d3d12.h, whose structure returns must match the native D3D12 driver.
target_compile_definitions(rxd3d9core PUBLIC WIDL_EXPLICIT_AGGREGATE_RETURNS)
set_property(TARGET rxd3d9core PROPERTY CXX_STANDARD 20)
set_property(TARGET rxd3d9core PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(rxd3d9core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(rxd3d9core PRIVATE ${REACTOS_SOURCE_DIR}/dll/directx/d3d9on12/interface)
target_link_libraries(rxd3d9core rxcommon cppstl)
add_dependencies(rxd3d9core psdk d3d_idl_headers)

if(ARCH STREQUAL "i386")
    add_asm_files(d3d9_asm i386/vtable.S)
endif()

add_library(d3d9 MODULE
    main.cpp
    ${d3d9_asm}
    ${CMAKE_CURRENT_BINARY_DIR}/d3d9.def)

set_property(TARGET d3d9 PROPERTY CXX_STANDARD 20)
set_property(TARGET d3d9 PROPERTY CXX_STANDARD_REQUIRED ON)
set_module_type(d3d9 win32dll UNICODE)
target_link_libraries(d3d9 rxd3d9core rxcommon cppstl cpprt uuid dxguid)
add_importlibs(d3d9 user32 gdi32 comctl32 advapi32 version ucrtbase msvcrt kernel32 ntdll)
add_cd_file(TARGET d3d9 DESTINATION reactos/system32 FOR all)

# A geometry plug-in error unwinds through the caller as a C++ exception
set_source_files_properties(psgp.cpp PROPERTIES COMPILE_OPTIONS "-fexceptions")
