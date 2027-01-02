
spec2def(ucrtbase.dll ucrtbase.spec NO_DBG ADD_IMPORTLIB)

# Hack to replace the old CRT include directory with the UCRT include directory
get_property(INCLUDE_DIRS DIRECTORY . PROPERTY INCLUDE_DIRECTORIES)
list(REMOVE_ITEM INCLUDE_DIRS "${LIBERNT_SOURCE_DIR}/sdk/include/crt")
set_property(DIRECTORY . PROPERTY INCLUDE_DIRECTORIES ${INCLUDE_DIRS})
include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/ucrt)

add_compile_definitions(
    _UCRT
    _CORECRT_BUILD
    CRTDLL
)

add_library(ucrtbase SHARED
    complex.c
    except1_common.c
    printf.c
    scalbf.c
    stubs.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/acosh.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/acoshf.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/asinh.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/asinhf.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/atanh.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/atanhf.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/cbrt.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/cbrtf.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/copysign.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/copysignf.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/fdim.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/fmax.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/fmin.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/erf.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/erff.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/expm1.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/expm1f.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/log2.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/log1p.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/log1pf.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/remainder.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/remainderf.c
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/remquo.c
    ucrtbase_stubs.c
    ucrtbase.def
    ucrtbase.rc
)

# The Windows 11 UCRT returns a positive quiet NaN for remainder domain errors on
# i386 and amd64, and the negative indefinite NaN on ARM64. For remainderf it
# returns the positive quiet NaN on i386 and the negative indefinite NaN on the
# other architectures.
if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64")
    set(remainder_domain_nan QNANBITPATT_DP64)
else()
    set(remainder_domain_nan INDEFBITPATT_DP64)
endif()
if(ARCH STREQUAL "i386")
    set(remainderf_domain_nan QNANBITPATT_SP32)
else()
    set(remainderf_domain_nan INDEFBITPATT_SP32)
endif()
set_source_files_properties(${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/remainder.c
    PROPERTIES COMPILE_DEFINITIONS "REMAINDER_DOMAIN_NAN=${remainder_domain_nan}")
set_source_files_properties(${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/remainderf.c
    PROPERTIES COMPILE_DEFINITIONS "REMAINDERF_DOMAIN_NAN=${remainderf_domain_nan}")

set_source_files_properties(complex.c PROPERTIES COMPILE_OPTIONS "-fno-builtin")

if(ARCH STREQUAL "i386")
    target_sources(ucrtbase PRIVATE i386/scalb.c)
else()
    target_sources(ucrtbase PRIVATE scalb.c)
endif()

if(ARCH STREQUAL "i386")
    set(fp_strict_options "-ffp-contract=off;-msse2;-mfpmath=sse")
else()
    set(fp_strict_options "-ffp-contract=off")
endif()
foreach(fp_strict erf.c erff.c expm1.c expm1f.c asinh.c)
    set_source_files_properties(${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/${fp_strict}
        PROPERTIES COMPILE_OPTIONS "${fp_strict_options}")
endforeach()

if(ARCH STREQUAL "i386")
    set(expm1f_narrow_only_limit 709.782712893384)
else()
    set(expm1f_narrow_only_limit 0.0)
endif()
set_source_files_properties(${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/expm1f.c
    PROPERTIES COMPILE_DEFINITIONS "EXPM1F_NARROW_ONLY_LIMIT=${expm1f_narrow_only_limit}")
if(NOT ARCH STREQUAL "i386")
    set_source_files_properties(${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/expm1.c
        PROPERTIES COMPILE_DEFINITIONS "EXPM1_EXP_REPORT_LIMIT=-7.44034606813273060652e+02") # log(1.5 * 2^-1074)
endif()
if(ARCH STREQUAL "amd64")
    target_sources(ucrtbase PRIVATE
        amd64/dllmain.c
        amd64/except1.c
        amd64/fabs.c
        amd64/fmod.c
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/amd64/nearbyint.c
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/amd64/nearbyintf.c
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/amd64/rint.c
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/amd64/rintf.c
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/libm_sse2/pow_special.c
    )
    set_source_files_properties(${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/libm_sse2/pow_special.c
        PROPERTIES COMPILE_DEFINITIONS POW_ERRORS_UNREPORTED)
else()
    target_sources(ucrtbase PRIVATE
        fmod.c
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/nearbyint.c
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/nearbyintf.c
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/rint.c
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/math/rintf.c
    )
    if(ARCH STREQUAL "i386")
        target_sources(ucrtbase PRIVATE except1.c)
    else()
        target_sources(ucrtbase PRIVATE amd64/except1.c)
    endif()
endif()

if(NOT ARCH STREQUAL "amd64" AND NOT ARCH STREQUAL "i386")
    target_sources(ucrtbase PRIVATE fma3_unavailable.c)
endif()

if(ARCH STREQUAL "arm64" AND ARM64EC_RUNTIME)
    target_sources(ucrtbase PRIVATE arm64ec_memory.c)
    set_source_files_properties(arm64ec_memory.c PROPERTIES COMPILE_OPTIONS "-fno-builtin")
elseif(ARCH STREQUAL "arm64")
    set_target_properties(ucrtbase PROPERTIES LIBERNT_LSE_ATOMICS lse_atomics_um)
    if(NOT MSVC)
        target_link_libraries(ucrtbase loadconfig)
        target_link_options(ucrtbase PRIVATE -Wl,-u,_load_config_used)
    endif()
endif()

if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_compile_options(ucrtbase PRIVATE -Wno-builtin-declaration-mismatch -Wno-packed-not-aligned)
endif()

if(ARCH STREQUAL "amd64")
    set_entrypoint(ucrtbase UcrtbaseDllMain 12)
    target_link_libraries(ucrtbase msvcrt_handler4_ucrt)
else()
    set_entrypoint(ucrtbase __acrt_DllMain 12)
endif()

target_link_libraries(ucrtbase
    ucrt
    msvcrt_undname_ucrt
    msvcrt_shared
    crtmath
    vcruntime
    vcstartup
    chkstk
    wine
)

# Implicitly link executable consumers to vcstartup. DLLs provide their own
# entry points and must not receive the executable startup objects.
target_link_libraries(libucrtbase INTERFACE
    $<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:vcstartup>)

if(MSVC)
    target_link_libraries(ucrtbase runtmchk)
else()
    # For __cxa_guard_acquire / __cxa_guard_release
    target_link_libraries(ucrtbase libsupc++)
endif()

add_importlibs(ucrtbase kernel32 ntdll)

add_cd_file(TARGET ucrtbase DESTINATION libernt/system32 FOR all)
