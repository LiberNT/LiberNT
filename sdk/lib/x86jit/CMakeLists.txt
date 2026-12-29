
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/fast486)

add_library(x86jit STATIC
    x86jit.h
    x86jit_alpha64.c
    x86jit_tier1.c
    x86jit_tier2.c
    x86jit_riscv64.c
    x86jit_arm64.c
    x86jit_amd64.c
    x86jit_alpha64.h
    x86jit_tier2.h
    x86jit_riscv64.h
    x86jit_arm64.h
    x86jit_amd64.h
    alpha64_emit.h
    amd64_emit.h
    arm64_emit.h
    riscv64_emit.h)

target_link_libraries(x86jit fast486)
