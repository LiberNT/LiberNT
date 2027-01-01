
add_definitions(
    -DNO_RTL_INLINES
    -D_BLDR_
    -D_NTSYSTEM_)

set(NTOS_RTL_SOURCE_DIR "${LIBERNT_SOURCE_DIR}/sdk/lib/rtl")
include_directories(${NTOS_RTL_SOURCE_DIR} ${NTOS_RTL_SOURCE_DIR}/${ARCH})

if (CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    # Enable this again. CORE-17637
    add_compile_options(-Wunused-result)
endif()

list(APPEND SOURCE
    # ${NTOS_RTL_SOURCE_DIR}/assert.c   ## Requires a local implementation.
    ${NTOS_RTL_SOURCE_DIR}/bitset.c
    # ${NTOS_RTL_SOURCE_DIR}/bootstatus.c ## Requires a local implementation.
    ${NTOS_RTL_SOURCE_DIR}/calendar.c
    ${NTOS_RTL_SOURCE_DIR}/compression.c
    ${NTOS_RTL_SOURCE_DIR}/checksum.c
    # ${NTOS_RTL_SOURCE_DIR}/debug.c    ## Requires a local implementation.
    ${NTOS_RTL_SOURCE_DIR}/imagefile.c
    ${NTOS_RTL_SOURCE_DIR}/integer.c
    ## message.c
    # ${NTOS_RTL_SOURCE_DIR}/codepagetable.c ## Requires a local implementation.
    loadertext.c
    ## res.c    ## Optional? Needs SEH
    ${NTOS_RTL_SOURCE_DIR}/codepages.c
    ${NTOS_RTL_SOURCE_DIR}/computername.c
    ${NTOS_RTL_SOURCE_DIR}/counted.c
    ${NTOS_RTL_SOURCE_DIR}/guidtext.c
    ${NTOS_RTL_SOURCE_DIR}/numbertext.c
    ${NTOS_RTL_SOURCE_DIR}/stringbuffer.c
    ${NTOS_RTL_SOURCE_DIR}/textcompare.c
    ${NTOS_RTL_SOURCE_DIR}/xpress.c
    ${NTOS_RTL_SOURCE_DIR}/rtl.h)

list(APPEND SOURCE
    ${NTOS_RTL_SOURCE_DIR}/memory.c)
if(ARCH STREQUAL "arm64")
    list(APPEND SOURCE ${NTOS_RTL_SOURCE_DIR}/arm64/wordmatch.c)
else()
    list(APPEND SOURCE ${NTOS_RTL_SOURCE_DIR}/wordmatch.c)
endif()
if(NOT ARCH STREQUAL "amd64")
    list(APPEND SOURCE ${NTOS_RTL_SOURCE_DIR}/wordfill.c)
endif()

if(ARCH STREQUAL "i386")
    list(APPEND ASM_SOURCE ${NTOS_RTL_SOURCE_DIR}/i386/debug_asm.S)
elseif(ARCH STREQUAL "amd64")
    list(APPEND ASM_SOURCE ${NTOS_RTL_SOURCE_DIR}/amd64/debug_asm.S)
    list(APPEND SOURCE ${NTOS_RTL_SOURCE_DIR}/bitset64.c)
elseif(ARCH STREQUAL "arm")
    list(APPEND ASM_SOURCE ${NTOS_RTL_SOURCE_DIR}/arm/debug_asm.S)
elseif(ARCH STREQUAL "arm64")
    list(APPEND ASM_SOURCE ${NTOS_RTL_SOURCE_DIR}/arm64/debug_asm.S)
    list(APPEND SOURCE ${NTOS_RTL_SOURCE_DIR}/bitset64.c)
elseif(ARCH STREQUAL "riscv64")
    list(APPEND SOURCE ${NTOS_RTL_SOURCE_DIR}/bitset64.c)
endif()

add_asm_files(blrtl_asm ${ASM_SOURCE})
add_library(blrtl ${SOURCE} ${blrtl_asm})
add_pch(blrtl ${NTOS_RTL_SOURCE_DIR}/rtl.h SOURCE)
add_dependencies(blrtl psdk asm)
