
add_host_tool(mkdrvdb mkdrvdb.c)
target_include_directories(mkdrvdb PRIVATE ${REACTOS_SOURCE_DIR}/sdk/include)
if(NOT MSVC)
    target_compile_options(mkdrvdb PRIVATE "-fshort-wchar")
endif()

target_link_libraries(mkdrvdb PRIVATE host_includes inflibhost unicode)
