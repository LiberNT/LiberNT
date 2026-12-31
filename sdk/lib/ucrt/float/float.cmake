
list(APPEND UCRT_FLOAT_SOURCES
    float/fenv.c
)

if(ARCH STREQUAL "loongarch64")
    set_property(SOURCE float/fenv.c APPEND PROPERTY COMPILE_DEFINITIONS UCRT_FENV_HW_HEADER="loongarch64.h")
endif()
