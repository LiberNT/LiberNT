
list(APPEND CRT_FLOAT_SOURCE
    ${LIBCNTPR_FLOAT_SOURCE}
    float/chgsign.c
    float/_controlfp_s.c
    float/copysign.c
    float/fpclass.c
    #float/fpecode.c
    float/scalb.c
)

if(ARCH STREQUAL "i386")
    if(NOT MSVC)
        # Loading the argument into x87 would quiet a signaling NaN before classification.
        set_source_files_properties(float/fpclass.c PROPERTIES COMPILE_OPTIONS "-mno-80387")
    endif()
    list(APPEND CRT_FLOAT_SOURCE
        float/i386/clearfp.c
        float/i386/cntrlfp.c
        float/i386/fpreset.c
        float/i386/statfp.c
    )
    # The i386 exp2f subnormal path clears the rounding flags the computation
    # raised before re-raising the exact oracle combination; the freestanding
    # composition needs the same provider.
    list(APPEND LIBCNTPR_FLOAT_SOURCE
        float/i386/clearfp.c
    )
elseif(ARCH STREQUAL "amd64")
    list(APPEND CRT_FLOAT_SOURCE
        float/amd64/_clearfp.c
        float/amd64/_control87.c
        float/amd64/_controlfp.c
        float/amd64/_fpreset.c
        float/amd64/_statusfp.c
        float/amd64/machfpcw.c
    )
    list(APPEND CRT_FLOAT_ASM_SOURCE
        float/amd64/getsetfpcw.S
    )
elseif(ARCH STREQUAL "arm")
    list(APPEND CRT_FLOAT_SOURCE
        float/arm/fpscr.c
    )
    list(APPEND LIBCNTPR_FLOAT_SOURCE
        float/arm/fpscr.c
    )
endif()
