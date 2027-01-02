
add_definitions(-D_KERNEL32_ -D_KERNELBASE_)

if(ARCH STREQUAL "arm64")
    set(LOADER_ALIAS arm64/alias.c)
else()
    set(LOADER_ALIAS alias.c)
endif()

if(ARCH STREQUAL "amd64")
    add_asm_files(LOADER_RAISE amd64/raise.S)
else()
    set(LOADER_RAISE raise.c)
endif()

add_library(kernelbase_loader activation.c loader.c ${LOADER_ALIAS} ${LOADER_RAISE})
target_link_libraries(kernelbase_loader PRIVATE pseh)
add_dependencies(kernelbase_loader psdk)
