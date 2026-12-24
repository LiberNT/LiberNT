# Microsoft D3D9On12 and D3D12TranslationLayer, both MIT

remove_definitions(-DD3D_UMD_INTERFACE_VERSION=${REACTOS_WDDM_EFFECTIVE_UMD_INTERFACE_VERSION})
add_definitions(-DD3D_UMD_INTERFACE_VERSION=${REACTOS_WDDM_TARGET_UMD_INTERFACE_VERSION})

function(d3d9on12_vendored _target)
    set_property(TARGET ${_target} PROPERTY CXX_STANDARD 20)
    set_property(TARGET ${_target} PROPERTY CXX_STANDARD_REQUIRED ON)
    set_target_cpp_properties(${_target} WITH_EXCEPTIONS WITH_RTTI)
    target_compile_options(${_target} PRIVATE -w)
    target_compile_definitions(${_target} PUBLIC
        WIDL_EXPLICIT_AGGREGATE_RETURNS SUPPORTS_DXBC_PARSE D3DX12_NO_STATE_OBJECT_HELPERS DYNAMIC_LOAD_DXCORE=1)
    target_include_directories(${_target} BEFORE PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/compat)
    target_include_directories(${_target} PUBLIC
        ${REACTOS_SOURCE_DIR}/sdk/lib/atl
        ${REACTOS_SOURCE_DIR}/sdk/include/ddk)
    target_link_libraries(${_target} cppstl)
    add_dependencies(${_target} psdk d3d_idl_headers)
endfunction()

file(GLOB TRANSLATION_SOURCE CONFIGURE_DEPENDS translationlayer/src/*.cpp translationlayer/DxbcParser/src/*.cpp)
add_library(d3d12translationlayer ${TRANSLATION_SOURCE} compat/threadpoolenv.cpp)
target_include_directories(d3d12translationlayer PUBLIC
    translationlayer/include
    translationlayer/external
    translationlayer/DxbcParser/include)
d3d9on12_vendored(d3d12translationlayer)

file(GLOB SHADERCONV_SOURCE CONFIGURE_DEPENDS ShaderConverter/ShaderConv/*.cpp ShaderConverter/ShaderBinary/*.cpp)
add_library(d3d9on12_shaderconv ${SHADERCONV_SOURCE})
target_include_directories(d3d9on12_shaderconv PUBLIC ShaderConverter/Inc PRIVATE ShaderConverter/ShaderConv)
d3d9on12_vendored(d3d9on12_shaderconv)
target_link_libraries(d3d9on12_shaderconv d3d12translationlayer)

spec2def(d3d9on12.dll d3d9on12.spec)
file(GLOB D3D9ON12_SOURCE CONFIGURE_DEPENDS src/*.cpp)
add_library(d3d9on12 MODULE
    ${D3D9ON12_SOURCE}
    compat/DxbcSigner.cpp
    version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/d3d9on12.def)
target_include_directories(d3d9on12 PRIVATE include interface)
d3d9on12_vendored(d3d9on12)
set_module_type(d3d9on12 win32dll)
target_link_libraries(d3d9on12 d3d9on12_shaderconv d3d12translationlayer cppstl cpprt atl_classes uuid dxguid)
add_delay_importlibs(d3d9on12 d3dcompiler_47 dxcore)
add_importlibs(d3d9on12 d3d12 dxgi user32 gdi32 advapi32 ole32 oleaut32 ucrtbase msvcrt kernel32 ntdll)
add_cd_file(TARGET d3d9on12 DESTINATION reactos/system32 FOR all)
