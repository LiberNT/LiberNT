
###############################################################################
# Global compile options
###############################################################################

# Use conforming swprintfs
remove_definitions(-D_CRT_NON_CONFORMING_SWPRINTFS)

if(MSVC AND LTCG)
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/GL->)
endif()

# Replace the global CRT include directory with the msvcrt include directory
get_property(INCLUDE_DIRS DIRECTORY . PROPERTY INCLUDE_DIRECTORIES)
list(REMOVE_ITEM INCLUDE_DIRS "${REACTOS_SOURCE_DIR}/sdk/include/crt")
set_property(DIRECTORY . PROPERTY INCLUDE_DIRECTORIES ${INCLUDE_DIRS})
include_directories(include)

# includes for wine code
include_directories(BEFORE ${REACTOS_SOURCE_DIR}/sdk/include/wine)

add_definitions(
    -D_CRTIMP=

    # Workarounds
    -DARRAY_SIZE=_countof
    -DI64_MIN=_I64_MIN
    -DI64_MAX=_I64_MAX
    -DUI64_MAX=_UI64_MAX
    -Dx87_asin=asin
    -Dmath_error=_invoke_matherr
    -Dasm_sqrt=sqrt
    -Dasm_sqrtf=sqrtf
)

if(ARCH STREQUAL "i386")
    add_definitions(
        -D__ASM_USE_THISCALL_WRAPPER
        -DRtlUnwind=__wine_RtlUnwind # See i386/__wine_RtlUnwind.s
    )
endif()

if(MSVC)
    add_compile_options(
        /wd4090 # 'function': different 'const' qualifiers
        /wd4146 # 'minus' operator applied to unsigned type, result still unsigned
        /wd4164 # 'function': intrinsic function not declared
        /wd4267 # 'conversion from 'size_t' to 'unsigned int', possible loss of data'
        /wd4723 # potential divide by 0
    )
    if(ARCH STREQUAL "amd64")
        add_compile_options(#msvcrt PRIVATE
            /wd4334 # 'result of 32-bit shift implicitly converted to 64 bits (was 64-bit shift intended?)'
        )
    endif()
endif()

if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    set_source_files_properties(math.c PROPERTIES COMPILE_OPTIONS "-Wno-incompatible-library-redeclaration")
    set_property(SOURCE except.c APPEND PROPERTY COMPILE_OPTIONS -Wno-unused-variable -Wno-unused-function)
    set_property(SOURCE string.c APPEND PROPERTY COMPILE_OPTIONS -Wno-unused-function)
elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(math.c PROPERTIES COMPILE_OPTIONS "-Wno-builtin-declaration-mismatch")
endif()

###############################################################################
# A static library shared with ucrtbase
###############################################################################

list(APPEND SHARED_SOURCE
    cpp.c
    except.c
    handler4.c
    undname.c
)

if(ARCH STREQUAL "i386")
    list(APPEND SHARED_SOURCE
        except_i386.c
    )
    list(APPEND SHARED_ASM_SOURCE
        i386/__wine_RtlUnwind.s
        i386/exception_ptr.s
        i386/inout.s
    )
elseif(ARCH STREQUAL "amd64")
    list(APPEND SHARED_SOURCE
        except_x86_64.c
    )
elseif(ARCH STREQUAL "arm")
    list(APPEND SHARED_SOURCE
        except_arm.c
    )
elseif(ARM64EC_RUNTIME)
    list(APPEND SHARED_SOURCE
        except_arm64ec.c
    )
elseif(ARCH STREQUAL "arm64")
    list(APPEND SHARED_SOURCE
        except_arm64.c
    )
elseif(ARCH STREQUAL "riscv64")
    list(APPEND SHARED_SOURCE
        except_riscv64.c
        fpu_riscv64.c
    )
elseif(ARCH STREQUAL "ppc")
    list(APPEND SHARED_SOURCE
        except_ppc.c
        fpu_ppc.c
    )
elseif(ARCH STREQUAL "loongarch64")
    list(APPEND SHARED_SOURCE
        except_loongarch64.c
        fpu_loongarch64.c
    )
endif()

# MSVC asm code
if(MSVC)
    if(ARCH STREQUAL "i386")
        list(APPEND SHARED_ASM_SOURCE
            i386/cpp_alias.s
            i386/cpp_vtables.s
            i386/except_i386_asm.s
        )
    elseif(ARCH STREQUAL "amd64")
        list(APPEND SHARED_ASM_SOURCE
            amd64/cpp_alias.s
            amd64/cpp_vtables.s
            amd64/except_x86_64.s
        )
    elseif(ARCH STREQUAL "arm64" AND NOT ARM64EC_RUNTIME)
        list(APPEND SHARED_ASM_SOURCE
            arm64/cpp_vtables.s
            arm64/except_arm64.s
        )
    endif()
endif()

if(ARCH STREQUAL "loongarch64")
    list(APPEND SHARED_ASM_SOURCE
        loongarch64/cpp_vtables.s
    )
endif()

add_asm_files(msvcrt_shared_asm ${SHARED_ASM_SOURCE})

add_library(msvcrt_shared
    ${SHARED_SOURCE}
    ${msvcrt_shared_asm}
    reactos/ucrt_tls_sup.c
)

target_compile_definitions(msvcrt_shared PRIVATE _MSVCR_VER=0 __UCRTSUPPORT__)
add_dependencies(msvcrt_shared psdk asm)

add_library(msvcrt_undname_ucrt undname.c)
target_compile_definitions(msvcrt_undname_ucrt PRIVATE _MSVCR_VER=0 __UCRTSUPPORT__ _UCRT)
add_dependencies(msvcrt_undname_ucrt psdk)

if(ARCH STREQUAL "amd64")
    add_library(msvcrt_handler4_ucrt handler4.c)
    target_compile_definitions(msvcrt_handler4_ucrt PRIVATE _MSVCR_VER=140 __UCRTSUPPORT__)
    add_dependencies(msvcrt_handler4_ucrt psdk)
endif()

###############################################################################
# A static library shared between msvcrt.dll msvcrt20.dll and msvcrt40.dll
###############################################################################

list(APPEND MSVCRT_SOURCE
    ${SHARED_SOURCE}
    ${msvcrt_shared_asm}
    reactos/legacy.c
    reactos/misc.c
    reactos/system.cpp
    concurrency.c
    console.c
    ctype.c
    data.c
    dir.c
    environ.c
    errno.c
    exit.c
    file.c
    heap.c
    locale.c
    lock.c
    main.c
    math.c
    mbcs.c
    misc.c
    process.c
    scanf.c
    sincos.c
    string.c
    thread.c
    time.c
    wcs.c
)

if(ARCH STREQUAL "arm64" AND NOT ARM64EC_RUNTIME)
    list(APPEND MSVCRT_ASM_SOURCE
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/string/arm64/strlen.S
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/string/arm64/strcpy.S
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/string/arm64/strchr.S
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/string/arm64/strrchr.S
    )
    # msvcrt.dll of Windows on ARM64 allocates from the process heap; its x64 and x86 ones keep a heap of their own
    set(MSVCRT_ARCH_ROUTINES MSVCRT_ARCH_STRLEN MSVCRT_ARCH_STRCPY MSVCRT_ARCH_STRCHR MSVCRT_ARCH_STRRCHR MSVCRT_ARCH_PROCESS_HEAP)
elseif(ARCH STREQUAL "riscv64")
    list(APPEND MSVCRT_SOURCE
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/string/riscv64/rvdispatch.c
    )
    list(APPEND MSVCRT_ASM_SOURCE
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/string/riscv64/rvscalar.S
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/string/riscv64/rvvector.S
    )
    set_source_files_properties(${REACTOS_SOURCE_DIR}/sdk/lib/crt/string/riscv64/rvdispatch.c
        PROPERTIES COMPILE_OPTIONS "-fno-builtin")
    set(MSVCRT_ARCH_ROUTINES MSVCRT_ARCH_STRLEN MSVCRT_ARCH_STRCPY MSVCRT_ARCH_STRCMP MSVCRT_ARCH_MEMCPY MSVCRT_ARCH_MEMSET MSVCRT_ARCH_MEMCMP)
elseif(ARCH STREQUAL "amd64")
    list(APPEND MSVCRT_ASM_SOURCE
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/mem/amd64/memset_asm.s
    )
    list(APPEND MSVCRT_SOURCE
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/mem/amd64/memset_nt.c
        ${REACTOS_SOURCE_DIR}/sdk/lib/crt/mem/amd64/memmove_nt.c
    )
    set(MSVCRT_ARCH_ROUTINES MSVCRT_ARCH_MEMSET)
endif()

add_asm_files(msvcrt_asm ${MSVCRT_ASM_SOURCE})
list(APPEND MSVCRT_SOURCE ${msvcrt_asm})

add_library(msvcrt_static
    ${MSVCRT_SOURCE}
)

target_compile_definitions(msvcrt_static PRIVATE _MSVCR_VER=0 ${MSVCRT_ARCH_ROUTINES})
add_dependencies(msvcrt_static psdk asm)
if(ARCH STREQUAL "riscv64")
    if(RISCV64_FAST_MISALIGNED_ACCESS)
        target_compile_options(msvcrt_static PRIVATE -mno-scalar-strict-align)
    endif()
    if(RISCV64_VECTOR)
        target_compile_definitions(msvcrt_static PRIVATE RV_CRT_RVA23)
        if(RISCV64_FAST_MISALIGNED_ACCESS)
            target_compile_definitions(msvcrt_static PRIVATE RV_CRT_FAST_UNALIGNED)
        endif()
    endif()
endif()

###############################################################################
# MSVCRT.DLL
###############################################################################

spec2def(msvcrt.dll msvcrt.spec ADD_IMPORTLIB)

add_library(msvcrt MODULE
    ${CMAKE_CURRENT_BINARY_DIR}/msvcrt_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/msvcrt.def
    msvcrt.rc
)

if(ARCH STREQUAL "arm64" AND ARM64EC_RUNTIME)
    target_sources(msvcrt PRIVATE arm64ec_memory.c)
    set_source_files_properties(arm64ec_memory.c PROPERTIES COMPILE_OPTIONS "-fno-builtin")
endif()

if(ARCH STREQUAL "i386")
    add_asm_files(msvcrt_x87_asm i386/x87.s)
    target_sources(msvcrt PRIVATE i386/math_x87.c ${msvcrt_x87_asm})
endif()

target_sources(msvcrt PRIVATE ${REACTOS_SOURCE_DIR}/sdk/lib/crt/math/bessel01.c)
set_source_files_properties(${REACTOS_SOURCE_DIR}/sdk/lib/crt/math/bessel01.c
    PROPERTIES COMPILE_DEFINITIONS MSVCRT_BESSEL_ERRORS)
if(ARCH STREQUAL "i386")
    set_property(SOURCE ${REACTOS_SOURCE_DIR}/sdk/lib/crt/math/bessel01.c
        APPEND PROPERTY COMPILE_DEFINITIONS BESSEL_MAX_ZERO=msvcrt_bessel_max_zero)
    if(NOT MSVC)
        set_source_files_properties(${REACTOS_SOURCE_DIR}/sdk/lib/crt/math/bessel01.c
            PROPERTIES COMPILE_OPTIONS "-msse2;-mfpmath=sse")
    endif()
endif()

target_compile_definitions(msvcrt PRIVATE _MSVCR_VER=0)
set_module_type(msvcrt win32dll ENTRYPOINT DllMain 12)
target_link_libraries(msvcrt msvcrt_static crtmath dbgrpt vcruntime wine chkstk ${PSEH_LIB})
add_importlibs(msvcrt kernel32 ntdll)
add_delay_importlibs(msvcrt user32 advapi32)

if(MSVC)
    # Silence warning C4102: export of deleting destructor "name"
    target_link_options(msvcrt PRIVATE "/ignore:4102")
    set_property(TARGET libmsvcrt APPEND PROPERTY STATIC_LIBRARY_OPTIONS "/ignore:4102")
endif()

add_cd_file(TARGET msvcrt DESTINATION reactos/system32 FOR all)

###############################################################################
# Import library
###############################################################################

# Let consumers of msvcrt have the right defines
target_compile_definitions(libmsvcrt INTERFACE _DLL __USE_CRTIMP)

# Link libmsvcrt to msvcrtex
target_link_libraries(libmsvcrt INTERFACE msvcrtex)

# Link GCC stack protector lib
if (STACK_PROTECTOR)
    target_link_libraries(libmsvcrt INTERFACE gcc_ssp_msvcrt)
    target_link_libraries(libmsvcrt INTERFACE libkernel32) # For OutputDebugStringA
endif()
