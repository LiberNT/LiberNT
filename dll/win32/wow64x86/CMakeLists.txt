spec2def(wow64x86.dll wow64x86.spec)

if(ARCH STREQUAL "riscv64")
    set(WOW64X86_JIT_SRC
        x86_jit_riscv64.c
        ${REACTOS_SOURCE_DIR}/sdk/lib/x86jit/x86jit_riscv64.c)
elseif(ARCH STREQUAL "arm64")
    set(WOW64X86_JIT_SRC
        x86_jit_arm64.c
        ${REACTOS_SOURCE_DIR}/sdk/lib/x86jit/x86jit_arm64.c)
elseif(ARCH STREQUAL "amd64")
    set(WOW64X86_JIT_SRC
        x86_jit_amd64.c
        ${REACTOS_SOURCE_DIR}/sdk/lib/x86jit/x86jit_amd64.c)
else()
    set(WOW64X86_JIT_SRC x86_jit_alpha64.c)
endif()

add_library(wow64x86 MODULE
    wow64x86.c
    x86_interp.c
    ${WOW64X86_JIT_SRC}
    ${CMAKE_CURRENT_BINARY_DIR}/wow64x86.def)

set_module_type(wow64x86 win32dll ENTRYPOINT DllMain 12)
target_include_directories(wow64x86 PRIVATE ${REACTOS_SOURCE_DIR}/ntoskrnl/include)
target_compile_options(wow64x86 PRIVATE -O2)
target_link_libraries(wow64x86 ${PSEH_LIB})
add_importlibs(wow64x86 wow64 ntdll)
add_dependencies(wow64x86 wow64 xdk)
add_cd_file(TARGET wow64x86 DESTINATION reactos/system32 FOR all)
