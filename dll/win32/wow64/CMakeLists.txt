spec2def(wow64.dll wow64.spec ADD_IMPORTLIB)

if(MSVC AND ARCH STREQUAL "amd64")
    add_asm_files(wow64_asm amd64/syscall.s)
elseif(MSVC AND ARCH STREQUAL "arm64")
    add_asm_files(wow64_asm arm64/syscall.s)
elseif(ARCH STREQUAL "riscv64")
    add_asm_files(wow64_asm riscv64/syscall.S)
elseif(ARCH STREQUAL "alpha")
    set(wow64_asm alpha/syscall.c)
endif()

add_library(wow64 MODULE
    alpc.c
    file.c
    process.c
    registry.c
    rossyscall.c
    security.c
    sync.c
    syscall.c
    system.c
    virtual.c
    ${wow64_asm}
    ${CMAKE_CURRENT_BINARY_DIR}/wow64_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/wow64.def)

set_module_type(wow64 win32dll ENTRYPOINT DllMain 12)
target_compile_definitions(wow64 PRIVATE __WINESRC__)
if(ARCH STREQUAL "riscv64" OR ARCH STREQUAL "alpha")
    target_compile_definitions(wow64 PRIVATE WOW64_ASM_FILE)
endif()
if(ARCH STREQUAL "alpha")
    target_link_libraries(wow64 pseh)
endif()
target_include_directories(wow64 PRIVATE ${LIBERNT_SOURCE_DIR}/ntos/include)
add_importlibs(wow64 ntdll)
add_dependencies(wow64 xdk)
add_cd_file(TARGET wow64 DESTINATION libernt/system32 FOR all)
set_wine_module(wow64)
