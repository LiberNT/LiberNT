list(APPEND SOURCE
    adapteridentity.cpp
    displayconfig.cpp
    kmcallbacks.cpp
    kmt.cpp
    trace.cpp)

add_library(rxcommon ${SOURCE})
set_property(TARGET rxcommon PROPERTY CXX_STANDARD 20)
set_property(TARGET rxcommon PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(rxcommon PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${REACTOS_SOURCE_DIR}/sdk/include/ddk)
target_compile_definitions(rxcommon PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(rxcommon cppstl)
add_dependencies(rxcommon psdk d3d_idl_headers)
