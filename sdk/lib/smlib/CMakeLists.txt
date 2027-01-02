add_definitions(-D_NTSYSTEM_)

include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys)

list(APPEND SOURCE
    smclient.c
    precomp.h)

add_library(smlib ${SOURCE})
add_pch(smlib precomp.h SOURCE)
add_dependencies(smlib psdk)
