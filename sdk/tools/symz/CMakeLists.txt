
add_host_tool(symz
    symz.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/3rdparty/lzma/LzmaEnc.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/3rdparty/lzma/LzFind.c)
target_include_directories(symz PRIVATE
    ${LIBERNT_SOURCE_DIR}/sdk/lib/3rdparty/lzma
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt)
target_compile_definitions(symz PRIVATE _7ZIP_ST)
target_link_libraries(symz PRIVATE host_includes)
