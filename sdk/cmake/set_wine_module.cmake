
# FIXME: CORE-5743

function(set_wine_module TARGET)
    include_directories(BEFORE
        ${LIBERNT_SOURCE_DIR}/sdk/include/wine
        ${LIBERNT_BINARY_DIR}/sdk/include/wine)
endfunction()

# FIXME: Replace this call with set_wine_module
function(set_wine_module_FIXME TARGET)
    include_directories(BEFORE
        ${LIBERNT_SOURCE_DIR}/sdk/include/wine
        ${LIBERNT_BINARY_DIR}/sdk/include/wine)
    target_compile_definitions(${TARGET} PRIVATE __WINESRC__)
endfunction()
