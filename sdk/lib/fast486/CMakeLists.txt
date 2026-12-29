
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/fast486)

list(APPEND SOURCE
    debug.c
    fast486.c
    opcodes.c
    opgroups.c
    extraops.c
    common.c
    fpu.c
    pentium_mmx.c)

add_library(fast486 ${SOURCE})
add_dependencies(fast486 xdk)
