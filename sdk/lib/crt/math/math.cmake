
include_directories(libm_sse2)
if(ARCH STREQUAL "i386")
    include_directories(math/i386)
else()
    include_directories(math/generic)
endif()

list(APPEND LIBCNTPR_MATH_SOURCE
    math/_chgsignf.c
    math/_dclass.c
    math/_dsign.c
    math/_dtest.c
    math/_dpcomp.c
    math/_dnorm.c
    math/_dpoly.c
    math/_dscale.c
    math/_dsin.c
    math/_dlog.c
    math/_dunscale.c
    math/_d_int.c
    math/_fdclass.c
    math/_fdsign.c
    math/_fdtest.c
    math/_finite.c
    math/_finitef.c
    math/_isnan.c
    math/_isnanf.c
    math/_invoke_matherr.c
    math/abs.c
    math/div.c
    math/fdim.c
    math/fmax.c
    math/fmin.c
    math/labs.c
    math/nextafter.c
    math/nan.c
    math/nextafterf.c
    math/nexttowardf.c
    math/scalbn.c
    math/scalbnf.c
    math/sincos.c
)

if(ARCH STREQUAL "i386")
    list(APPEND LIBCNTPR_MATH_SOURCE
        math/i386/exp2f.c
    )
else()
    list(APPEND LIBCNTPR_MATH_SOURCE
        math/exp2f.c
    )
endif()

if(ARCH STREQUAL "i386")
    list(APPEND LIBCNTPR_MATH_SOURCE
        math/fabs.c
        math/i386/fabsf.c
        math/round.c
        math/roundf.c
        math/i386/ci.c
        math/i386/cicos.c
        math/i386/cilog.c
        math/i386/cipow.c
        math/i386/cisin.c
        math/i386/cisqrt.c
        math/i386/ldexp.c
        math/i386/libm_sse2.c
        math/i386/set_statfp.c
        math/libm_sse2/_handle_error.c
        math/libm_sse2/fma3_available.c
        math/libm_sse2/acos.c
        math/libm_sse2/asin.c
        math/libm_sse2/atan.c
        math/libm_sse2/remainder_piby2.c
        math/libm_sse2/exp_core.c
        math/libm_sse2/exp_special.c
        math/libm_sse2/exp2.c
        math/libm_sse2/log_core.c
        math/libm_sse2/log_special.c
        math/libm_sse2/log_256_lead_tail_table.c
        math/libm_sse2/log_F_inv_qword_table.c
        math/libm_sse2/pow_core.c
        math/libm_sse2/pow_special.c
        math/libm_sse2/pow_log_F_inv_tables.c
        math/libm_sse2/two_to_jby64_table.c
        math/libm_sse2/two_to_jby64_head_tail_table.c
        math/log10.c
        math/trig.c
        math/trunc.c
        math/truncf.c
    )
    set_source_files_properties(math/libm_sse2/acos.c PROPERTIES COMPILE_DEFINITIONS acos=__libm_sse2_core_acos)
    set_source_files_properties(math/libm_sse2/asin.c PROPERTIES COMPILE_DEFINITIONS asin=__libm_sse2_core_asin)
    set_source_files_properties(math/libm_sse2/atan.c PROPERTIES COMPILE_DEFINITIONS atan=__libm_sse2_core_atan)
    set_source_files_properties(math/log10.c PROPERTIES COMPILE_DEFINITIONS log10=__libm_sse2_core_log10)
    set_source_files_properties(math/trig.c PROPERTIES COMPILE_DEFINITIONS "sin=__libm_sse2_core_sin;cos=__libm_sse2_core_cos;tan=__libm_sse2_core_tan")
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
        set_source_files_properties(
            math/i386/set_statfp.c math/libm_sse2/_handle_error.c math/libm_sse2/acos.c
            math/libm_sse2/asin.c math/libm_sse2/atan.c math/libm_sse2/remainder_piby2.c
            math/libm_sse2/exp_core.c math/libm_sse2/exp_special.c math/libm_sse2/exp2.c math/libm_sse2/log_core.c math/libm_sse2/log_special.c math/libm_sse2/pow_core.c math/libm_sse2/pow_special.c math/log10.c math/trig.c
            PROPERTIES COMPILE_OPTIONS "-msse2;-mfpmath=sse")
    endif()
    # The 32-bit Windows ucrtbase computes pow through x87-flavored
    # semantics; the amd64 build keeps exact SSE2 behavior. The value is
    # arch-semantic and must reach every compiler: the shared sources test
    # it as an ordinary constant, so it has to be defined everywhere.
    set_source_files_properties(
        math/libm_sse2/pow_special.c math/libm_sse2/pow_core.c
        math/libm_sse2/exp_core.c math/libm_sse2/exp_special.c math/libm_sse2/exp2.c
        math/libm_sse2/log_core.c math/libm_sse2/log_special.c
        PROPERTIES COMPILE_DEFINITIONS UCRT_X87_MATH=1)
    list(APPEND LIBCNTPR_MATH_ASM_SOURCE
        math/i386/alldiv_asm.s
        math/i386/alldvrm_asm.s
        math/i386/allmul_asm.s
        math/i386/allrem_asm.s
        math/i386/allshl_asm.s
        math/i386/allshr_asm.s
        math/i386/atan_asm.s
        math/i386/atan2_asm.s
        math/i386/aulldiv_asm.s
        math/i386/aulldvrm_asm.s
        math/i386/aullrem_asm.s
        math/i386/aullshr_asm.s
        math/i386/ceil_asm.s
        math/i386/cos_asm.s
        # math/i386/fabs_asm.s # FIXME
        math/i386/floor_asm.s
        math/i386/ftol_asm.s
        math/i386/ftol2_asm.s
        math/i386/ftol2_sse_asm.s
        math/i386/ftoul2_legacy_asm.s
        math/i386/log_asm.s
        math/i386/log10_asm.s
        math/i386/pow_asm.s
        math/i386/sin_asm.s
        math/i386/sqrt_asm.s
        math/i386/statfp87_asm.s
        math/i386/tan_asm.s
    )
    list(APPEND CRT_MATH_ASM_SOURCE
        math/i386/ceilf.S
        math/i386/floorf.S
        math/i386/trigx87_asm.s
    )
    list(APPEND CRT_MATH_SOURCE
        math/_hypotf.c
        math/fmod.c
        math/fmodf.c
        math/i386/libm_crt.c
        math/ldexp.c
        math/logb.c
    )
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
        set_source_files_properties(
            math/i386/libm_crt.c math/ldexp.c
            math/ieee754/j0_y0.c math/ieee754/j1_y1.c math/ieee754/jn_yn.c
            math/bessel01.c math/jn_yn.c
            PROPERTIES COMPILE_OPTIONS "-msse2;-mfpmath=sse")
    endif()
elseif(ARCH STREQUAL "amd64")
    list(APPEND LIBCNTPR_MATH_SOURCE
        math/amd64/_set_statfp.c
        math/amd64/round.c
        math/amd64/roundf.c
        math/amd64/trunc.c
        math/amd64/truncf.c
        # math/libm_sse2/_chgsign.c
        # math/libm_sse2/_chgsignf.c
        # math/libm_sse2/_copysign.c
        # math/libm_sse2/_copysignf.c
        # math/libm_sse2/_finite.c
        # math/libm_sse2/_finitef.c
        math/libm_sse2/_handle_error.c
        math/libm_sse2/acos.c
        math/libm_sse2/acosf.c
        math/libm_sse2/asin.c
        math/libm_sse2/asinf.c
        math/libm_sse2/atan.c
        math/libm_sse2/atan2.c
        math/libm_sse2/atan2f.c
        math/libm_sse2/atanf.c
        # math/libm_sse2/cabs.c
        # math/libm_sse2/cabsf.c
        math/libm_sse2/ceil.c
        math/libm_sse2/ceilf.c
        math/libm_sse2/cosh.c
        math/libm_sse2/coshf.c
        math/libm_sse2/exp_special.c
        math/libm_sse2/exp2.c
        math/libm_sse2/floor.c
        math/libm_sse2/floorf.c
        math/libm_sse2/fma3_available.c
        math/libm_sse2/hypot.c
        math/libm_sse2/hypotf.c
        math/libm_sse2/L2_by_pi_bits.c
        math/libm_sse2/ldexp.c
        # math/libm_sse2/ldexpf.c
        math/libm_sse2/log_128_lead_tail_table.c
        math/libm_sse2/log_256_lead_tail_table.c
        math/libm_sse2/log_F_inv_dword_table.c
        math/libm_sse2/log_F_inv_qword_table.c
        math/libm_sse2/log_special.c
        math/libm_sse2/log10_128_lead_tail_table.c
        math/libm_sse2/log10_256_lead_tail_table.c
        math/libm_sse2/logb.c
        math/libm_sse2/logbf.c
        math/libm_sse2/Lsincos_array.c
        math/libm_sse2/Lsincosf_array.c
        math/libm_sse2/modf.c
        math/libm_sse2/modff.c
        math/libm_sse2/pow_special.c
        math/powf.c
        # math/libm_sse2/remainder.c
        math/libm_sse2/remainder_piby2.c
        # math/libm_sse2/remainder_piby2f.c
        # math/libm_sse2/remainderf.c
        math/libm_sse2/sincos_special.c
        math/libm_sse2/sinh.c
        math/libm_sse2/sinhf.c
        math/libm_sse2/sqrt.c
        math/libm_sse2/sqrtf.c
        math/libm_sse2/tan.c
        math/libm_sse2/tanf.c
        math/libm_sse2/tanh.c
        math/libm_sse2/tanhf.c
        math/libm_sse2/two_to_jby64_head_tail_table.c
        math/libm_sse2/two_to_jby64_table.c
    )
    list(APPEND LIBCNTPR_MATH_ASM_SOURCE
        math/libm_sse2/fm.inc
        math/libm_sse2/cos.asm
        math/libm_sse2/cosf.asm
        math/libm_sse2/exp.asm
        math/libm_sse2/expf.asm
        math/amd64/fabs.S
        math/amd64/fabsf.S
        math/libm_sse2/fmod.asm
        math/libm_sse2/fmodf.asm
        math/libm_sse2/log.asm
        math/libm_sse2/log10.asm
        math/libm_sse2/pow.asm
        math/libm_sse2/remainder_piby2_forAsm.asm
        math/libm_sse2/remainder_piby2_forFMA3.asm
        math/libm_sse2/remainder_piby2f_forAsm.asm
        math/libm_sse2/remainder_piby2f_forC.asm
        math/libm_sse2/sin.asm
        math/libm_sse2/sinf.asm
    )
    # The exact SSE2 build: the x87-divergent behavior of the shared
    # composition sources constant-folds away (the i386 build injects =1).
    set_source_files_properties(
        math/libm_sse2/exp_special.c math/libm_sse2/exp2.c
        math/libm_sse2/log_special.c math/libm_sse2/pow_special.c
        PROPERTIES COMPILE_DEFINITIONS UCRT_X87_MATH=0)
else()
    # Portable C math is the fallback; only FP status access depends on the ISA.
    list(APPEND LIBCNTPR_MATH_SOURCE
        math/atan.c
        math/${ARCH}/_set_statfp.c
        math/libm_sse2/_handle_error.c
        math/libm_sse2/atan2.c
        math/ceil.c
        math/exp.c
        math/fabs.c
        math/floor.c
        math/fmod.c
        math/logb.c
        math/log.c
        math/log10.c
        math/pow.c
        math/libm_sse2/remainder_piby2.c
        math/round.c
        math/roundf.c
        math/sqrt.c
        math/trig.c
        math/trunc.c
        math/truncf.c
        math/cosf.c
        math/powf.c
        math/sinf.c
        math/sqrtf.c
    )
    list(APPEND CRT_MATH_SOURCE
        math/acosf.c
        math/asinf.c
        math/atan2f.c
        math/atanf.c
        math/ceilf.c
        math/libm_sse2/cosh.c
        math/libm_sse2/coshf.c
        math/expf.c
        math/fabsf.c
        math/floorf.c
        math/fmodf.c
        math/libm_sse2/hypot.c
        math/libm_sse2/hypotf.c
        math/ldexp.c
        math/modff.c
        math/libm_sse2/sinh.c
        math/libm_sse2/sinhf.c
        math/tanf.c
        math/libm_sse2/tanh.c
        math/libm_sse2/tanhf.c
        math/libm_sse2/two_to_jby64_head_tail_table.c
        math/libm_sse2/two_to_jby64_table.c
    )
endif()

if(ARCH STREQUAL "arm")
    list(APPEND LIBCNTPR_MATH_SOURCE
        math/arm/rt_srsh.c)
endif()

if(NOT ARCH STREQUAL "i386")
    list(APPEND CRT_MATH_SOURCE
        math/_copysignf.c
        math/log10f.c
        math/stubs.c
    )
endif()

if(NOT ARCH STREQUAL "amd64")
    list(APPEND CRT_MATH_SOURCE
        math/acos.c
        math/asin.c
        math/cosf.c
        math/exp2.c
        math/modf.c
        math/s_modf.c
    )
endif()

if(ARCH STREQUAL "i386")
    list(APPEND CRT_MATH_SOURCE
        math/hypot.c
        math/libm_sse2/cosh.c
        math/libm_sse2/coshf.c
        math/libm_sse2/sinh.c
        math/libm_sse2/sinhf.c
        math/libm_sse2/tanh.c
        math/libm_sse2/tanhf.c
    )
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
        set_source_files_properties(
            math/libm_sse2/cosh.c math/libm_sse2/coshf.c
            math/libm_sse2/sinh.c math/libm_sse2/sinhf.c
            math/libm_sse2/tanh.c math/libm_sse2/tanhf.c
            PROPERTIES COMPILE_OPTIONS "-msse2;-mfpmath=sse")
    endif()
endif()

list(APPEND CRT_MATH_SOURCE
    ${LIBCNTPR_MATH_SOURCE}
    math/adjust.c
    math/bessel01.c
    math/cabs.c
    math/fdivbug.c
    math/fma.c
    math/fmaf.c
    math/frexp.c
    math/huge_val.c
    math/ieee754/j0_y0.c
    math/ieee754/j1_y1.c
    math/ieee754/jn_yn.c
    math/jn_yn.c
    math/ldiv.c
    math/logf.c
    math/powf.c
)
list(REMOVE_DUPLICATES CRT_MATH_SOURCE)

if(ARCH STREQUAL "amd64")
    set(fma_use_runtime_fma3_precedence "1")
    set(fma_hardware_absent_nan_unquieted "1")
else()
    set(fma_use_runtime_fma3_precedence "0")
    set(fma_hardware_absent_nan_unquieted "0")
endif()
if(ARCH STREQUAL "amd64" OR ARCH STREQUAL "i386")
    set(fma_use_fma3_hardware_state "1")
else()
    set(fma_use_fma3_hardware_state "0")
endif()
set_source_files_properties(math/fma.c math/fmaf.c
    PROPERTIES COMPILE_DEFINITIONS "FMA_USE_RUNTIME_FMA3_PRECEDENCE=${fma_use_runtime_fma3_precedence};FMA_USE_FMA3_HARDWARE_STATE=${fma_use_fma3_hardware_state};FMA_HARDWARE_ABSENT_NAN_UNQUIETED=${fma_hardware_absent_nan_unquieted}")

list(APPEND CRT_MATH_ASM_SOURCE
    ${LIBCNTPR_MATH_ASM_SOURCE}
)

if(ARCH STREQUAL "i386")
    list(REMOVE_ITEM CRT_MATH_SOURCE
        math/acos.c
        math/exp2.c
        math/i386/ldexp.c
    )
    list(REMOVE_ITEM CRT_MATH_ASM_SOURCE
        math/i386/cos_asm.s
        math/i386/log_asm.s
        math/i386/log10_asm.s
        math/i386/pow_asm.s
        math/i386/sin_asm.s
        math/i386/sqrt_asm.s
        math/i386/tan_asm.s
    )
endif()

if(ARCH STREQUAL "i386")
    list(APPEND ATAN2_ASM_SOURCE math/i386/atan2_asm.s)
elseif(ARCH STREQUAL "amd64")
    list(APPEND ATAN2_SOURCE math/_invoke_matherr.c math/amd64/_set_statfp.c math/libm_sse2/_handle_error.c math/libm_sse2/atan2.c)
else()
    # Portable C math is the fallback; only FP status access depends on the ISA.
    list(APPEND ATAN2_SOURCE
        math/_invoke_matherr.c
        math/${ARCH}/_set_statfp.c
        math/libm_sse2/_handle_error.c
        math/libm_sse2/atan2.c)
endif()

if(ARCH STREQUAL "i386")
    set(sinh_overflow_flags "AMD_F_INEXACT|AMD_F_OVERFLOW")
    set(tanh_saturated_flags "AMD_F_INEXACT")
else()
    set(sinh_overflow_flags "AMD_F_OVERFLOW")
    set(tanh_saturated_flags "0")
endif()
set_source_files_properties(math/libm_sse2/sinh.c
    PROPERTIES COMPILE_DEFINITIONS "SINH_OVERFLOW_FLAGS=${sinh_overflow_flags}")
set_source_files_properties(math/libm_sse2/tanh.c
    PROPERTIES COMPILE_DEFINITIONS "TANH_SATURATED_FLAGS=${tanh_saturated_flags}")

add_asm_files(atan2_asm ${ATAN2_ASM_SOURCE})
add_library(atan2 ${ATAN2_SOURCE} ${atan2_asm})
set_target_properties(atan2 PROPERTIES LINKER_LANGUAGE "C")
add_dependencies(atan2 asm)
