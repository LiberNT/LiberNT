
# =============================================================================
# Clang/LLVM configuration for ReactOS (clang19+)
# =============================================================================

if(_REACTOS_CLANG_BUILD_CONFIG)

if(POLICY CMP0116)
    cmake_policy(SET CMP0116 NEW)
endif()

# =============================================================================
# Build Configuration (included from CMakeLists.txt after project())
# =============================================================================

# Show a note about ccache build
if(ENABLE_CCACHE)
    message("-- Enabling ccache build - done")
    set(CMAKE_C_USE_RESPONSE_FILE_FOR_INCLUDES OFF)
    set(CMAKE_CXX_USE_RESPONSE_FILE_FOR_INCLUDES OFF)
endif()

# PDB style debug info
if(NOT DEFINED SEPARATE_DBG)
    set(SEPARATE_DBG FALSE)
endif()

if(ARCH STREQUAL "i386")
    if(NOT DEFINED USE_PSEH3)
        set(USE_PSEH3 1)
    endif()
else()
    set(USE_PSEH3 0)
endif()

if(USE_PSEH3)
    add_definitions(-D_USE_PSEH3=1)
else()
    add_compile_options(-U_USE_PSEH3)
endif()

if(ARCH STREQUAL "loongarch64")
    set(USE_DUMMY_PSEH 1)
endif()

if(NOT DEFINED USE_DUMMY_PSEH)
    set(USE_DUMMY_PSEH 0)
endif()

if(USE_DUMMY_PSEH)
    add_definitions(-D_USE_DUMMY_PSEH=1)
endif()

# Clang implements native SEH for these targets.
if(NOT ARCH STREQUAL "i386")
    set(CLANG_NATIVE_SEH TRUE)
endif()

if(CLANG_NATIVE_SEH AND NOT USE_DUMMY_PSEH)
    add_definitions(-D_USE_NATIVE_SEH=1)
    # Native SEH must also cover loads and stores, not only calls. The MinGW
    # driver ignores -fasync-exceptions, so pass it directly to cc1.
    add_compile_options("$<$<COMPILE_LANGUAGE:C>:SHELL:-Xclang -fasync-exceptions>")
    add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<NOT:$<BOOL:$<TARGET_PROPERTY:WITH_CXX_EXCEPTIONS>>>>:SHELL:-Xclang -fasync-exceptions>")
    if(ARCH STREQUAL "arm64")
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:SHELL:-mllvm -aarch64-enable-compress-jump-tables=false>")
    endif()
    if(ARCH STREQUAL "arm")
        # FIXME: at -O2 block placement asserts on functions with handlers ("Unexpected block with un-analyzable fallthrough!"); drop this with the compiler fix
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:SHELL:-mllvm -disable-block-placement>")
    endif()
endif()

if(STACK_PROTECTOR)
    add_compile_options(-fstack-protector-strong)
endif()

# Compiler Core
add_compile_options(-pipe -fms-extensions -Wno-microsoft-anon-tag -fno-strict-aliasing -fno-common)

if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64")
    add_compile_options(-mlong-double-64)
endif()

# Prevent Clang from searching system library include directories, but keep
# Clang's builtin includes (intrinsics headers like xmmintrin.h, etc.)
# Use -nostdlibinc instead of -nostdinc so Clang's resource dir includes are preserved.
# The case for C++ is handled through the reactos_c++ INTERFACE library
add_compile_options("$<$<NOT:$<COMPILE_LANGUAGE:CXX>>:-nostdlibinc>")

# Add Clang's builtin include path for compiler-provided headers such as
# xmmintrin.h and mmintrin.h.  Keep it explicit because -nostdlibinc and
# -nobuiltininc are used below, but mark it as a system include so diagnostics
# from Clang's own headers don't pollute ReactOS builds.
execute_process(COMMAND ${CMAKE_C_COMPILER} -print-resource-dir OUTPUT_VARIABLE CLANG_RESOURCE_DIR OUTPUT_STRIP_TRAILING_WHITESPACE)
set(CLANG_RESOURCE_INCLUDE_FLAG "-isystem ${CLANG_RESOURCE_DIR}/include")

# Clang-specific options
add_compile_options(-fno-associative-math)

# disable "libcall optimization"
# see https://mudongliang.github.io/2020/12/02/undefined-reference-to-stpcpy.html
add_compile_options(-fno-builtin-stpcpy)

set(CMAKE_LINK_DEF_FILE_FLAG "")
set(CMAKE_STATIC_LIBRARY_SUFFIX ".a")
set(CMAKE_LINK_LIBRARY_SUFFIX "")
set(CMAKE_CREATE_WIN32_EXE "")
set(CMAKE_C_COMPILE_OPTIONS_PIC "")
set(CMAKE_CXX_COMPILE_OPTIONS_PIC "")
set(CMAKE_C_COMPILE_OPTIONS_PIE "")
set(CMAKE_CXX_COMPILE_OPTIONS_PIE "")
set(CMAKE_ASM_FLAGS_DEBUG "")
set(CMAKE_C_FLAGS_DEBUG "")
set(CMAKE_CXX_FLAGS_DEBUG "")

# Debugging
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
    if(SEPARATE_DBG)
        add_compile_options(-gdwarf-2 -ggdb)
    else()
        add_compile_options(-gdwarf-2 -gstrict-dwarf)
    endif()
endif()

# Tuning
if(ARCH STREQUAL "ppc")
    add_compile_options(-mcpu=${OARCH})
else()
    add_compile_options(-march=${OARCH} -mtune=${TUNE})
endif()

# Warnings, errors
add_compile_options(-Werror -Wall -Wpointer-arith "-Wno-error=#pragma-messages")

add_compile_options(-Wunused-comparison -Wunused-result)

# Optimizations
# FIXME: Revisit this to see if we even need these levels
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_compile_options(-O2 -DNDEBUG=)
    add_compile_options(-Wno-unused-variable)
    add_compile_options(-Wno-unused-but-set-variable)
else()
    if(OPTIMIZE STREQUAL "0")
        add_compile_options(-O0)
        # Unoptimized frames are several times larger, so kernel stacks are doubled.
        add_compile_definitions(KERNEL_STACK_SCALE=2)
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-fno-builtin-memcpy>")
        if(ARCH STREQUAL "i386")
            add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:SHELL:-mllvm -fast-isel=false>")
        endif()
    elseif(OPTIMIZE STREQUAL "1")
        add_compile_options(-Os)
    elseif(OPTIMIZE STREQUAL "2")
        add_compile_options(-Os)
    elseif(OPTIMIZE STREQUAL "3")
        add_compile_options(-Og)
    elseif(OPTIMIZE STREQUAL "4")
        add_compile_options(-O1)
    elseif(OPTIMIZE STREQUAL "5")
        add_compile_options(-O2)
    elseif(OPTIMIZE STREQUAL "6")
        add_compile_options(-O3)
    elseif(OPTIMIZE STREQUAL "7")
        add_compile_options(-Ofast)
    endif()
endif()

# Link-time code generation
if(LTCG)
    # Thin is the one that scales: each module keeps its own summary, so a
    # link reads what it needs instead of the whole program at once.
    add_compile_options(-flto=thin)
    add_link_options(-flto=thin)
endif()

if(ARCH STREQUAL "i386")
    add_compile_options(-fno-optimize-sibling-calls -fno-omit-frame-pointer -mstackrealign)
    # FIXME: this doesn't work. CMAKE_BUILD_TYPE is always "Debug"
    if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
        add_compile_options(-momit-leaf-frame-pointer)
    endif()
elseif(ARCH STREQUAL "arm64")
    add_compile_options(-fno-optimize-sibling-calls -fno-omit-frame-pointer)
    add_compile_options("$<$<NOT:$<COMPILE_LANGUAGE:ASM>>:-ffixed-x18>")
    add_compile_options("$<$<NOT:$<COMPILE_LANGUAGE:ASM>>:-mfix-cortex-a53-835769>")
    add_compile_options("$<$<NOT:$<COMPILE_LANGUAGE:ASM>>:-fno-builtin-memcpy;-fno-builtin-memmove;-fno-builtin-memset>")
    if(NOT ARM64EC_RUNTIME)
        add_compile_options("$<$<NOT:$<COMPILE_LANGUAGE:ASM>>:-moutline-atomics>")
    endif()
elseif(ARCH STREQUAL "loongarch64")
    add_compile_options(-mabi=lp64d -fno-builtin -fshort-wchar)
    if(CMAKE_C_COMPILER_TARGET STREQUAL "loongarch64-unknown-elf")
        add_compile_options(-Wshorten-64-to-32 -Werror=shorten-64-to-32)
    endif()
    add_compile_options(-Wno-unknown-attributes)
    add_compile_options("$<$<NOT:$<COMPILE_LANGUAGE:ASM>>:-fno-builtin-memcpy;-fno-builtin-memmove;-fno-builtin-memset>")
elseif(ARCH STREQUAL "riscv64")
    add_compile_options(-mabi=lp64 -mcmodel=medany -mno-relax)
    add_compile_options("$<$<NOT:$<COMPILE_LANGUAGE:ASM>>:-fno-builtin-memcpy;-fno-builtin-memmove;-fno-builtin-memset>")
elseif(ARCH STREQUAL "ppc")
    add_compile_options("$<$<NOT:$<COMPILE_LANGUAGE:ASM>>:-fno-builtin-memcpy;-fno-builtin-memmove;-fno-builtin-memset>")
endif()

# Other
if(ARCH STREQUAL "amd64")
    add_compile_options(-mcx16) # Generate CMPXCHG16
    add_definitions(-U_X86_ -UWIN32)
    add_compile_definitions("$<$<COMPILE_LANGUAGE:C,CXX>:DECLSPEC_HOTPATCH=__attribute__((__patchable_function_entry__(5)))>")
endif()

# Fix build with GLIBCXX + our c++ headers
add_definitions(-D_GLIBCXX_HAVE_BROKEN_VSWPRINTF)

# Fix build with UCRT headers
add_definitions(-D_CRT_SUPPRESS_RESTRICT)

# Alternative arch name
if(ARM64EC_RUNTIME)
    set(ARCH2 arm64ec)
elseif(ARCH STREQUAL "amd64")
    set(ARCH2 x86_64)
else()
    set(ARCH2 ${ARCH})
endif()

# llvm-dlltool machine flag
if(ARCH STREQUAL "i386")
    set(LLVM_DLLTOOL_MACHINE i386)
elseif(ARCH STREQUAL "amd64")
    set(LLVM_DLLTOOL_MACHINE i386:x86-64)
elseif(ARCH STREQUAL "arm")
    set(LLVM_DLLTOOL_MACHINE arm)
elseif(ARCH STREQUAL "arm64")
    if(ARM64EC_RUNTIME)
        set(LLVM_DLLTOOL_MACHINE arm64ec)
    else()
        set(LLVM_DLLTOOL_MACHINE arm64)
    endif()
elseif(ARCH STREQUAL "riscv64")
    set(LLVM_DLLTOOL_MACHINE riscv64)
elseif(ARCH STREQUAL "loongarch64")
    set(LLVM_DLLTOOL_MACHINE loongarch64)
elseif(ARCH STREQUAL "ppc")
    set(LLVM_DLLTOOL_MACHINE ppc)
endif()
set(_target_tool_triplet ${CMAKE_C_COMPILER_TARGET})

# Writing a PDB makes lld leave the COFF symbol table out of the image; -debug:symtab keeps it, so symz still packs
# the symbols of a build without DWARF into .symz and stamps the image checksum (the EFI applications have no
# other checksum step, and the boot manager refuses an image whose checksum does not match).
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(_pdb_name_flags "")
else()
    set(_pdb_name_flags "-Wl,--pdb= -Wl,-Xlink=/pdbaltpath:%_PDB% -Wl,-Xlink=-debug:symtab")
endif()

if(SEPARATE_DBG)
    # PDB style debug puts all dwarf debug info in a separate dbg file
    message(STATUS "Building separate debug symbols")
    file(MAKE_DIRECTORY ${REACTOS_BINARY_DIR}/symbols)
    if(CMAKE_GENERATOR STREQUAL "Ninja")
        # Those variables seems to be set but empty in newer CMake versions
        # and Ninja generator relies on them to generate PDB name, so unset them.
        unset(MSVC_C_ARCHITECTURE_ID)
        unset(MSVC_CXX_ARCHITECTURE_ID)
        set(CMAKE_DEBUG_SYMBOL_SUFFIX "")
        set(SYMBOL_FILE <TARGET_PDB>)
    else()
        set(SYMBOL_FILE <TARGET>)
    endif()

    get_target_property(SYMZ native-symz IMPORTED_LOCATION)
    set(strip_debug "${CMAKE_STRIP} --strip-debug <TARGET>")
    set(pack_symbols "${SYMZ} <TARGET> ${REACTOS_BINARY_DIR}/symbols/${SYMBOL_FILE}")

    set(CMAKE_C_LINK_EXECUTABLE
        "<CMAKE_C_COMPILER> -Wl,--start-group <CMAKE_C_LINK_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group"
        "${CMAKE_STRIP} --only-keep-debug <TARGET> -o ${REACTOS_BINARY_DIR}/symbols/${SYMBOL_FILE}"
        ${strip_debug}
        ${pack_symbols})
    set(CMAKE_CXX_LINK_EXECUTABLE
        "<CMAKE_CXX_COMPILER> -Wl,--start-group <CMAKE_CXX_LINK_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group"
        "${CMAKE_STRIP} --only-keep-debug <TARGET> -o ${REACTOS_BINARY_DIR}/symbols/${SYMBOL_FILE}"
        ${strip_debug}
        ${pack_symbols})
    set(CMAKE_C_CREATE_SHARED_LIBRARY
        "<CMAKE_C_COMPILER> -Wl,--start-group <CMAKE_SHARED_LIBRARY_C_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} <CMAKE_SHARED_LIBRARY_CREATE_C_FLAGS> -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group"
        "${CMAKE_STRIP} --only-keep-debug <TARGET> -o ${REACTOS_BINARY_DIR}/symbols/${SYMBOL_FILE}"
        ${strip_debug}
        ${pack_symbols})
    set(CMAKE_CXX_CREATE_SHARED_LIBRARY
        "<CMAKE_CXX_COMPILER> -Wl,--start-group <CMAKE_SHARED_LIBRARY_CXX_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} <CMAKE_SHARED_LIBRARY_CREATE_CXX_FLAGS> -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group"
        "${CMAKE_STRIP} --only-keep-debug <TARGET> -o ${REACTOS_BINARY_DIR}/symbols/${SYMBOL_FILE}"
        ${strip_debug}
        ${pack_symbols})
    set(CMAKE_RC_CREATE_SHARED_LIBRARY
        "<CMAKE_C_COMPILER> -shared -Wl,--start-group <CMAKE_SHARED_LIBRARY_C_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group"
        "${CMAKE_STRIP} --only-keep-debug <TARGET> -o ${REACTOS_BINARY_DIR}/symbols/${SYMBOL_FILE}"
        ${strip_debug}
        ${pack_symbols})
else()
    message(STATUS "Generating a dwarf-based build")
    set(CMAKE_C_LINK_EXECUTABLE "<CMAKE_C_COMPILER> -Wl,--start-group ${CMAKE_C_FLAGS} <CMAKE_C_LINK_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group")
    set(CMAKE_CXX_LINK_EXECUTABLE "<CMAKE_CXX_COMPILER> -Wl,--start-group ${CMAKE_CXX_FLAGS} <CMAKE_CXX_LINK_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group")
    set(CMAKE_C_CREATE_SHARED_LIBRARY "<CMAKE_C_COMPILER> -Wl,--start-group ${CMAKE_C_FLAGS} <CMAKE_SHARED_LIBRARY_C_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} <CMAKE_SHARED_LIBRARY_CREATE_C_FLAGS> -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group")
    set(CMAKE_CXX_CREATE_SHARED_LIBRARY "<CMAKE_CXX_COMPILER> -Wl,--start-group ${CMAKE_CXX_FLAGS} <CMAKE_SHARED_LIBRARY_CXX_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} <CMAKE_SHARED_LIBRARY_CREATE_CXX_FLAGS> -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group")
    set(CMAKE_RC_CREATE_SHARED_LIBRARY "<CMAKE_C_COMPILER> -shared -Wl,--start-group ${CMAKE_C_FLAGS} <CMAKE_SHARED_LIBRARY_C_FLAGS> <LINK_FLAGS> ${_pdb_name_flags} -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -Wl,--end-group")
endif()

if(ARCH STREQUAL "loongarch64")
    find_program(REACTOS_LA64_PYTHON NAMES python3 REQUIRED)
    set(_reactos_la64_link "${REACTOS_LA64_PYTHON} ${REACTOS_SOURCE_DIR}/sdk/cmake/loongarch64_link.py")
    set(CMAKE_C_LINK_EXECUTABLE "${_reactos_la64_link} exe <TARGET> <OBJECTS> <LINK_LIBRARIES> <LINK_FLAGS>")
    set(CMAKE_CXX_LINK_EXECUTABLE "${_reactos_la64_link} exe <TARGET> <OBJECTS> <LINK_LIBRARIES> <LINK_FLAGS>")
    set(CMAKE_C_CREATE_SHARED_LIBRARY "${_reactos_la64_link} dll <TARGET> <OBJECTS> <LINK_LIBRARIES> <LINK_FLAGS>")
    set(CMAKE_CXX_CREATE_SHARED_LIBRARY "${_reactos_la64_link} dll <TARGET> <OBJECTS> <LINK_LIBRARIES> <LINK_FLAGS>")
    set(CMAKE_C_CREATE_SHARED_MODULE "${_reactos_la64_link} dll <TARGET> <OBJECTS> <LINK_LIBRARIES> <LINK_FLAGS>")
    set(CMAKE_CXX_CREATE_SHARED_MODULE "${_reactos_la64_link} dll <TARGET> <OBJECTS> <LINK_LIBRARIES> <LINK_FLAGS>")
    set(CMAKE_RC_CREATE_SHARED_LIBRARY "${_reactos_la64_link} dll <TARGET> <OBJECTS> <LINK_LIBRARIES> <LINK_FLAGS>")
    set(CMAKE_RC_CREATE_SHARED_MODULE "${_reactos_la64_link} dll <TARGET> <OBJECTS> <LINK_LIBRARIES> <LINK_FLAGS>")
endif()

set(CMAKE_C_CREATE_SHARED_MODULE ${CMAKE_C_CREATE_SHARED_LIBRARY})
set(CMAKE_CXX_CREATE_SHARED_MODULE ${CMAKE_CXX_CREATE_SHARED_LIBRARY})
set(CMAKE_RC_CREATE_SHARED_MODULE ${CMAKE_RC_CREATE_SHARED_LIBRARY})

set(CMAKE_EXE_LINKER_FLAGS "${REACTOS_CLANG_BASE_LINKER_FLAGS} -Wl,--disable-stdcall-fixup,--gc-sections")
set(CMAKE_SHARED_LINKER_FLAGS "${REACTOS_CLANG_BASE_LINKER_FLAGS} -Wl,--disable-stdcall-fixup")
set(CMAKE_MODULE_LINKER_FLAGS "${REACTOS_CLANG_BASE_LINKER_FLAGS} -Wl,--disable-stdcall-fixup")

set(CMAKE_C_COMPILE_OBJECT "<CMAKE_C_COMPILER> <DEFINES> ${_compress_debug_sections_flag} ${CLANG_RESOURCE_INCLUDE_FLAG} <INCLUDES> <FLAGS> -o <OBJECT> -c <SOURCE>")
set(_reactos_cppstl_pre_include_flags "")
set(CMAKE_CXX_COMPILE_OBJECT "<CMAKE_CXX_COMPILER> <DEFINES>${_reactos_cppstl_pre_include_flags} ${CLANG_RESOURCE_INCLUDE_FLAG} <INCLUDES> <FLAGS> -o <OBJECT> -c <SOURCE>")
set(CMAKE_ASM_COMPILE_OBJECT "<CMAKE_ASM_COMPILER> ${_compress_debug_sections_flag} -x assembler-with-cpp -o <OBJECT> -I${REACTOS_SOURCE_DIR}/sdk/include/asm -I${REACTOS_BINARY_DIR}/sdk/include/asm <INCLUDES> <FLAGS> <DEFINES> -D__ASM__ -c <SOURCE>")

set(_rc_target_flag)
set(_rc_format coff)
set(RC_PREPROCESSOR_TARGET "--preprocessor-arg=--target=${CMAKE_C_COMPILER_TARGET}")
if(ARCH STREQUAL "i386")
    set(_rc_target_flag "--target=pe-i386")
elseif(ARCH STREQUAL "amd64")
    set(_rc_target_flag "--target=pe-x86-64")
elseif(ARCH STREQUAL "loongarch64")
    set(_rc_format res)
else()
    set(_rc_target_flag "--target=${CMAKE_C_COMPILER_TARGET}")
endif()

find_program(RCDEPS_PYTHON_EXECUTABLE NAMES python3 python REQUIRED NO_CMAKE_FIND_ROOT_PATH)
set(CMAKE_RC_COMPILE_OBJECT "<CMAKE_RC_COMPILER> ${_rc_target_flag} -O ${_rc_format} <INCLUDES> <FLAGS> -DRC_INVOKED -D__WIN32__=1 -D__FLAT__=1 ${I18N_DEFS} <DEFINES> <SOURCE> <OBJECT>"
    "\"${RCDEPS_PYTHON_EXECUTABLE}\" \"${REACTOS_SOURCE_DIR}/sdk/tools/rcdeps.py\" <OBJECT> <SOURCE> <INCLUDES>")

if(CMAKE_HOST_WIN32)
    list(GET CMAKE_RC_COMPILE_OBJECT 0 _rc_compile_command)
    list(GET CMAKE_RC_COMPILE_OBJECT 1 _rc_deps_command)
    set(CMAKE_RC_COMPILE_OBJECT "${_rc_deps_command} --compile ${_rc_compile_command}")
endif()

# We have to pass args to windres. one... by... one...
set(CMAKE_DEPFILE_FLAGS_RC "--preprocessor=\"${CMAKE_C_COMPILER}\" ${RC_PREPROCESSOR_TARGET} --preprocessor-arg=-E --preprocessor-arg=-nostdlibinc --preprocessor-arg=-xc-header --preprocessor-arg=-MMD --preprocessor-arg=-MF --preprocessor-arg=<OBJECT>.d --preprocessor-arg=-MT --preprocessor-arg=<OBJECT>")

# Optional 3rd parameter: stdcall stack bytes
function(set_entrypoint MODULE ENTRYPOINT)
    if(${ENTRYPOINT} STREQUAL "0")
        target_link_options(${MODULE} PRIVATE "-Wl,--entry=" "-Wl,-Xlink=/noentry" "-Wl,-Xlink=/dll")
    elseif(ARCH STREQUAL "i386")
        set(_entrysymbol _${ENTRYPOINT})
        if(${ARGC} GREATER 2)
            set(_entrysymbol ${_entrysymbol}@${ARGV2})
        endif()
        target_link_options(${MODULE} PRIVATE "-Wl,-entry,${_entrysymbol}")
    else()
        target_link_options(${MODULE} PRIVATE "-Wl,-entry,${ENTRYPOINT}")
    endif()
endfunction()

function(set_subsystem MODULE SUBSYSTEM)
    set(_version 10.00)
    if(ARGC GREATER 2 AND NOT "${ARGV2}" STREQUAL "")
        set(_version ${ARGV2})
    endif()
    target_link_options(${MODULE} PRIVATE "-Wl,--subsystem,${SUBSYSTEM}:${_version}")
endfunction()

function(set_image_base MODULE IMAGE_BASE)
    target_link_options(${MODULE} PRIVATE "-Wl,--image-base,${IMAGE_BASE}")
endfunction()

function(set_module_type_toolchain MODULE TYPE)
    if(ARCH STREQUAL "loongarch64")
        if(NOT TYPE IN_LIST KERNEL_MODULE_TYPES)
            target_compile_options(${MODULE} PRIVATE "$<$<COMPILE_LANGUAGE:C>:-fblocks;-D_USE_LA64_USER_PSEH>")
        endif()
        set_property(TARGET ${MODULE} APPEND PROPERTY LINK_DEPENDS
            "${REACTOS_SOURCE_DIR}/sdk/cmake/loongarch64_link.py"
            "${REACTOS_SOURCE_DIR}/sdk/tools/elf2pe/elf2pe.py")
    endif()

    # Set the PE image version numbers from the NT OS version ReactOS is based on
    target_link_options(${MODULE} PRIVATE
        -Wl,--major-image-version,${_NT_MAJOR} -Wl,--minor-image-version,0${_NT_MINOR} -Wl,--major-os-version,${_NT_MAJOR} -Wl,--minor-os-version,0${_NT_MINOR})

    if(ARCH MATCHES "^(i386|arm|arm64)$")
        set_property(TARGET ${MODULE} PROPERTY REACTOS_STACK_PROBE chkstk)
    endif()

    if(ARM64EC_RUNTIME AND NOT TYPE IN_LIST KERNEL_MODULE_TYPES)
        add_arm64ec_chpe_support(${MODULE})
    endif()

    if(NOT TYPE IN_LIST KERNEL_MODULE_TYPES)
        target_link_libraries(${MODULE} loadconfig)
        if(ARCH STREQUAL "i386")
            target_link_options(${MODULE} PRIVATE -Wl,-u,__load_config_used)
        else()
            target_link_options(${MODULE} PRIVATE -Wl,-u,_load_config_used)
        endif()
    endif()

    if(RISCV64_FAST_MISALIGNED_ACCESS AND NOT TYPE IN_LIST KERNEL_MODULE_TYPES)
        target_compile_options(${MODULE} PRIVATE -mno-scalar-strict-align)
    endif()

    if(ARCH STREQUAL "arm64" AND NOT ARM64EC_RUNTIME)
        if(TYPE IN_LIST KERNEL_MODULE_TYPES)
            set_target_properties(${MODULE} PROPERTIES REACTOS_LSE_ATOMICS lse_atomics_km)
        else()
            set_target_properties(${MODULE} PROPERTIES REACTOS_LSE_ATOMICS lse_atomics_um)
        endif()
    endif()

    # Clang's _setjmp builtin on x64 lowers to __intrinsic_setjmp which must be
    # statically linked (it captures the caller's frame, so a DLL export won't work).
    target_link_libraries(${MODULE} setjmp)

    if(TYPE IN_LIST KERNEL_MODULE_TYPES)
        if(${TYPE} STREQUAL "kmdfdriver")
            set(TYPE "wdmdriver")
        endif()

        target_link_options(${MODULE} PRIVATE
            -Wl,--exclude-all-symbols,-file-alignment=0x1000,-section-alignment=0x1000
            -Wl,/driver)

        # LLD accepts the MSVC-style /driver option, but it does not support
        # the older --wdmdriver spelling. pefixup still performs the section
        # characteristic fixups in the POST_BUILD step.

        # Place INIT &.rsrc section at the tail of the module, before .reloc
        add_linker_script(${MODULE} ${REACTOS_SOURCE_DIR}/sdk/cmake/init-section.lds)

        add_custom_command(TARGET ${MODULE} POST_BUILD
            COMMAND native-pefixup --${TYPE} $<TARGET_FILE:${MODULE}>)

        set_property(TARGET ${MODULE} APPEND PROPERTY LINK_DEPENDS $<TARGET_PROPERTY:native-pefixup,IMPORTED_LOCATION>)
    else()
        get_target_property(_target_type ${MODULE} TYPE)
        if(_target_type STREQUAL "MODULE_LIBRARY" OR _target_type STREQUAL "SHARED_LIBRARY" OR _target_type STREQUAL "EXECUTABLE")
            add_custom_command(TARGET ${MODULE} POST_BUILD
                COMMAND native-pefixup --checksum $<TARGET_FILE:${MODULE}>)

            set_property(TARGET ${MODULE} APPEND PROPERTY LINK_DEPENDS $<TARGET_PROPERTY:native-pefixup,IMPORTED_LOCATION>)
        endif()
    endif()
endfunction()

function(add_arm64ec_chpe_support MODULE)
    if(NOT ARM64EC_RUNTIME)
        return()
    endif()

    get_target_property(_chpe_added ${MODULE} REACTOS_ARM64EC_CHPE_ADDED)
    if(_chpe_added)
        return()
    endif()

    # Assembly-only targets otherwise have no language from which CMake can
    # choose the ARM64EC linker driver.
    get_target_property(_sources ${MODULE} SOURCES)
    set(_has_c_link_language FALSE)
    foreach(_source IN LISTS _sources)
        if(_source MATCHES "\\.(c|cc|cpp|cxx)$")
            set(_has_c_link_language TRUE)
        endif()
    endforeach()
    if(NOT _has_c_link_language)
        set_target_properties(${MODULE} PROPERTIES LINKER_LANGUAGE C)
    endif()

    target_sources(${MODULE} PRIVATE ${REACTOS_SOURCE_DIR}/sdk/lib/vcruntime/arm64ec/chpe.S)
    set_target_properties(${MODULE} PROPERTIES REACTOS_ARM64EC_CHPE_ADDED TRUE)
endfunction()

function(add_delay_importlibs _module)
    get_target_property(_module_type ${_module} TYPE)
    if(_module_type STREQUAL "STATIC_LIBRARY")
        message(FATAL_ERROR "Cannot add delay imports to a static library")
    endif()
    # LLD doesn't merge dlltool-generated .didat$N subsections correctly,
    # placing the delay-load IAT in read-only .rdata and causing access violations.
    # Use regular import libs + LLD's native --delayload flag instead.
    foreach(_lib ${ARGN})
        if("${_lib}" MATCHES "\\.(dll|drv)$")
            get_filename_component(_basename "${_lib}" NAME_WLE)
            set(_dllname "${_lib}")
        else()
            set(_basename "${_lib}")
            set(_dllname "${_lib}.dll")
        endif()
        target_link_libraries(${_module} lib${_basename})
        target_link_options(${_module} PRIVATE "-Wl,--delayload,${_dllname}")
    endforeach()
    target_link_libraries(${_module} delayimp)
endfunction()

if(NOT ARCH STREQUAL "i386")
    set(DECO_OPTION "-@")
endif()

function(fixup_load_config _target)
    add_custom_command(TARGET ${_target} POST_BUILD
        COMMAND native-pefixup --loadconfig "$<TARGET_FILE:${_target}>"
        COMMENT "Patching in LOAD_CONFIG")
    set_property(TARGET ${_target} APPEND PROPERTY LINK_DEPENDS
        $<TARGET_PROPERTY:native-pefixup,IMPORTED_LOCATION>)
endfunction()

function(generate_import_lib _libname _dllname _spec_file __version_arg __dbg_arg)
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${_libname}_implib.def
        COMMAND native-spec2def ${__version_arg} ${__dbg_arg} -n=${_dllname} -a=${ARCH2} ${ARGN} --implib -d=${CMAKE_CURRENT_BINARY_DIR}/${_libname}_implib.def ${CMAKE_CURRENT_SOURCE_DIR}/${_spec_file}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${_spec_file} native-spec2def)

    set(LIBRARY_PRIVATE_DIR ${CMAKE_CURRENT_BINARY_DIR}${CMAKE_FILES_DIRECTORY}/${_libname}.dir)
    if(ARCH STREQUAL "loongarch64")
        # llvm-dlltool has no LoongArch64 machine, and LoongArch64 images are
        # linked as ELF and assembled into a PE32+ file afterwards, so the
        # import library is an ELF archive of thunks rather than a COFF one.
        add_custom_command(
            OUTPUT ${LIBRARY_PRIVATE_DIR}/${_libname}.a
            COMMAND ${CMAKE_COMMAND} -E rm -f ${LIBRARY_PRIVATE_DIR}/${_libname}.a
            COMMAND ${REACTOS_LA64_PYTHON} ${REACTOS_SOURCE_DIR}/sdk/tools/def2elf/def2elf.py -d ${CMAKE_CURRENT_BINARY_DIR}/${_libname}_implib.def -o ${_libname}.a --ar ${CMAKE_AR}
            DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/${_libname}_implib.def ${REACTOS_SOURCE_DIR}/sdk/tools/def2elf/def2elf.py
            WORKING_DIRECTORY ${LIBRARY_PRIVATE_DIR})
    else()
        # llvm-dlltool uses short flags: -d (def), -k (kill-at), -l (output-lib), -m (machine)
        add_custom_command(
            OUTPUT ${LIBRARY_PRIVATE_DIR}/${_libname}.a
            COMMAND ${CMAKE_COMMAND} -E rm -f ${LIBRARY_PRIVATE_DIR}/${_libname}.a
            COMMAND ${CMAKE_DLLTOOL} -d ${CMAKE_CURRENT_BINARY_DIR}/${_libname}_implib.def -k -l ${_libname}.a -m ${LLVM_DLLTOOL_MACHINE} -t ${_libname}
            DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/${_libname}_implib.def
            WORKING_DIRECTORY ${LIBRARY_PRIVATE_DIR})
    endif()

    add_custom_target(${_libname}_implib_target DEPENDS ${LIBRARY_PRIVATE_DIR}/${_libname}.a)

    _add_library(${_libname} STATIC IMPORTED GLOBAL)
    set_target_properties(${_libname} PROPERTIES IMPORTED_LOCATION ${LIBRARY_PRIVATE_DIR}/${_libname}.a)
    add_dependencies(${_libname} ${_libname}_implib_target)

    # The aliases the -thunk exports of other DLLs import, in their own import library linked with this one
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${_libname}_thunks.def
        COMMAND native-spec2def ${__version_arg} ${__dbg_arg} -n=${_dllname} -a=${ARCH2} ${ARGN} --implib --thunk-imports -d=${CMAKE_CURRENT_BINARY_DIR}/${_libname}_thunks.def ${CMAKE_CURRENT_SOURCE_DIR}/${_spec_file}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${_spec_file} native-spec2def)
    if(ARCH STREQUAL "loongarch64")
        set(_thunk_tool ${REACTOS_SOURCE_DIR}/sdk/tools/def2elf/def2elf.py)
        set(_thunk_command ${REACTOS_LA64_PYTHON} ${_thunk_tool} -d ${CMAKE_CURRENT_BINARY_DIR}/${_libname}_thunks.def -o ${_libname}_thunks.a --ar ${CMAKE_AR})
    else()
        set(_thunk_tool ${CMAKE_DLLTOOL})
        set(_thunk_command ${CMAKE_DLLTOOL} -d ${CMAKE_CURRENT_BINARY_DIR}/${_libname}_thunks.def -l ${_libname}_thunks.a -m ${LLVM_DLLTOOL_MACHINE} -t ${_libname}_thunks)
    endif()
    add_custom_command(
        OUTPUT ${LIBRARY_PRIVATE_DIR}/${_libname}_thunks.a
        COMMAND ${CMAKE_COMMAND} -E rm -f ${LIBRARY_PRIVATE_DIR}/${_libname}_thunks.a
        COMMAND ${_thunk_command}
        DEPENDS ${_thunk_tool} ${CMAKE_CURRENT_BINARY_DIR}/${_libname}_thunks.def
        WORKING_DIRECTORY ${LIBRARY_PRIVATE_DIR})
    add_custom_target(${_libname}_thunks_implib_target DEPENDS ${LIBRARY_PRIVATE_DIR}/${_libname}_thunks.a)
    _add_library(${_libname}_thunks STATIC IMPORTED GLOBAL)
    set_target_properties(${_libname}_thunks PROPERTIES IMPORTED_LOCATION ${LIBRARY_PRIVATE_DIR}/${_libname}_thunks.a)
    add_dependencies(${_libname}_thunks ${_libname}_thunks_implib_target)
    set_property(TARGET ${_libname} APPEND PROPERTY INTERFACE_LINK_LIBRARIES ${_libname}_thunks)

endfunction()

function(spec2def _dllname _spec_file)
    cmake_parse_arguments(__spec2def "ADD_IMPORTLIB;NO_PRIVATE_WARNINGS;WITH_RELAY;WITH_DBG;NO_DBG" "VERSION" "" ${ARGN})

    get_filename_component(_file ${_dllname} NAME_WLE)

    if(NOT ${_spec_file} MATCHES ".*\\.spec")
        message(FATAL_ERROR "spec2def only takes spec files as input.")
    endif()

    if(__spec2def_WITH_RELAY)
        set(__with_relay_arg "--with-tracing")
    endif()

    if(__spec2def_VERSION)
        set(__version_arg "--version=0x${__spec2def_VERSION}")
    else()
        set(__version_arg "--version=${DLL_EXPORT_VERSION}")
    endif()

    if(__spec2def_WITH_DBG OR (DBG AND NOT __spec2def_NO_DBG))
        set(__dbg_arg "--dbg")
    endif()

    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${_file}.def ${CMAKE_CURRENT_BINARY_DIR}/${_file}_stubs.c
        COMMAND native-spec2def -n=${_dllname} -a=${ARCH2} -d=${CMAKE_CURRENT_BINARY_DIR}/${_file}.def -s=${CMAKE_CURRENT_BINARY_DIR}/${_file}_stubs.c ${__with_relay_arg} ${__version_arg} ${__dbg_arg} ${CMAKE_CURRENT_SOURCE_DIR}/${_spec_file}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${_spec_file} native-spec2def)

    set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/${_file}_stubs.c PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_OPTIONS -fno-builtin)

    if(__spec2def_ADD_IMPORTLIB)
        set(_extraflags)
        if(__spec2def_NO_PRIVATE_WARNINGS)
            set(_extraflags --no-private-warnings)
        endif()

        generate_import_lib(lib${_file} ${_dllname} ${_spec_file} ${_extraflags} "${__version_arg}" "${__dbg_arg}")
    endif()
endfunction()

macro(macro_mc FLAG FILE)
    set(COMMAND_MC ${CMAKE_MC_COMPILER} -u ${FLAG} -b -h ${CMAKE_CURRENT_BINARY_DIR}/ -r ${CMAKE_CURRENT_BINARY_DIR}/ ${FILE})
endmacro()

# PSEH lib, needed with mingw
set(PSEH_LIB "pseh")

function(CreateBootSectorTarget _target_name _asm_file _binary_file _base_address)
    set(_object_file ${_binary_file}.o)
    set(_preprocessed_file ${_binary_file}.pp.s)
    set(_preprocessed_depfile ${_preprocessed_file}.d)

    get_defines(_defines)
    get_includes(_includes)

    # Boot sector files are 16-bit real mode assembly. Assemble as ELF with
    # Clang/LLVM to avoid COFF's unsupported 16-bit relocations, then have LLD
    # emit the flat binary at the requested load address.

    # Step 1: Preprocess with Clang
    add_custom_command(
        OUTPUT ${_preprocessed_file}
        COMMAND ${CMAKE_ASM_COMPILER} -E -x assembler-with-cpp -MMD -MF ${_preprocessed_depfile} -MT ${_preprocessed_file} -o ${_preprocessed_file} -I${REACTOS_SOURCE_DIR}/sdk/include/asm -I${REACTOS_BINARY_DIR}/sdk/include/asm ${_includes} ${_defines} -D__ASM__ ${_asm_file}
        DEPENDS ${_asm_file}
        DEPFILE ${_preprocessed_depfile})

    # Step 2: Assemble with Clang (produces ELF objects)
    add_custom_command(
        OUTPUT ${_object_file}
        COMMAND ${CMAKE_ASM_COMPILER} -target i386-unknown-elf -x assembler -c ${_preprocessed_file} -o ${_object_file}
        DEPENDS ${_preprocessed_file})

    # Step 3: Link a flat binary at the expected real-mode load address
    add_custom_command(
        OUTPUT ${_binary_file}
        COMMAND ${CMAKE_LINKER} -m elf_i386 --image-base=0 -Ttext=0x${_base_address} --oformat=binary -o ${_binary_file} ${_object_file}
        DEPENDS ${_object_file})

    set_source_files_properties(${_object_file} ${_binary_file} PROPERTIES GENERATED TRUE)

    add_custom_target(${_target_name} ALL DEPENDS ${_binary_file})
endfunction()

function(add_asm16_bin _target _binary_file _base_address)
    set(_concatenated_asm_file ${CMAKE_CURRENT_BINARY_DIR}/${_target}.asm)
    set(_preprocessed_file ${CMAKE_CURRENT_BINARY_DIR}/${_target}.pp.s)
    set(_object_file ${CMAKE_CURRENT_BINARY_DIR}/${_target}.o)

    get_defines(_directory_defines)
    get_includes(_directory_includes)
    get_directory_property(_defines COMPILE_DEFINITIONS)

    foreach(_source_file ${ARGN})
        get_filename_component(_source_file_full_path ${_source_file} ABSOLUTE)
        get_source_file_property(_defines_semicolon_list ${_source_file_full_path} COMPILE_DEFINITIONS)
        foreach(_define ${_defines_semicolon_list})
            if(NOT ${_define} STREQUAL "NOTFOUND")
                list(APPEND _source_file_defines -D${_define})
            endif()
        endforeach()
        list(APPEND _source_file_list ${_source_file_full_path})
    endforeach()

    concatenate_files(${_concatenated_asm_file} ${_source_file_list})
    set_source_files_properties(${_concatenated_asm_file} PROPERTIES GENERATED TRUE)

    # 16-bit ASM: same 3-step approach as CreateBootSectorTarget

    # Step 1: Preprocess with Clang
    add_custom_command(
        OUTPUT ${_preprocessed_file}
        COMMAND ${CMAKE_ASM_COMPILER} -E -x assembler-with-cpp -o ${_preprocessed_file} -I${REACTOS_SOURCE_DIR}/sdk/include/asm -I${REACTOS_BINARY_DIR}/sdk/include/asm ${_directory_includes} ${_source_file_defines} ${_directory_defines} -D__ASM__ ${_concatenated_asm_file}
        DEPENDS ${_concatenated_asm_file})

    # Step 2: Assemble with Clang (produces ELF objects)
    add_custom_command(
        OUTPUT ${_object_file}
        COMMAND ${CMAKE_ASM_COMPILER} -target i386-unknown-elf -x assembler -c ${_preprocessed_file} -o ${_object_file}
        DEPENDS ${_preprocessed_file})

    # Step 3: Link a flat binary at the expected real-mode load address
    add_custom_command(
        OUTPUT ${_binary_file}
        COMMAND ${CMAKE_LINKER} -m elf_i386 --image-base=0 -Ttext=0x${_base_address} --oformat=binary -o ${_binary_file} ${_object_file}
        DEPENDS ${_object_file})

    add_custom_target(${_target} ALL DEPENDS ${_binary_file})
    set_target_properties(${_target} PROPERTIES BINARY_PATH ${_binary_file})
    add_clean_target(${_target})
endfunction()

function(allow_warnings __module)
    # We don't allow warnings in trunk, this needs to be reworked. See CORE-6959.
    #target_compile_options(${__module} PRIVATE "-Wno-error")
endfunction()

function(convert_asm_file _source_file _target_file)
    get_filename_component(_source_file_base_name ${_source_file} NAME_WE)
    get_filename_component(_source_file_full_path ${_source_file} ABSOLUTE)
    set(_preprocessed_asm_file ${CMAKE_CURRENT_BINARY_DIR}/${_target_file})
    add_custom_command(
        OUTPUT ${_preprocessed_asm_file}
        COMMAND native-asmpp ${_source_file_full_path} > ${_preprocessed_asm_file}
        DEPENDS native-asmpp ${_source_file_full_path})
endfunction()

function(convert_asm_files)
    foreach(_source_file ${ARGN})
        convert_asm_file(${_source_file} ${_source_file}.s)
    endforeach()
endfunction()

macro(add_asm_files _target)
    foreach(_source_file ${ARGN})
        get_filename_component(_extension ${_source_file} EXT)
        get_filename_component(_source_file_base_name ${_source_file} NAME_WE)
        if (${_extension} STREQUAL ".asm")
            convert_asm_file(${_source_file} ${_source_file}.s)
            list(APPEND ${_target} ${CMAKE_CURRENT_BINARY_DIR}/${_source_file}.s)
        elseif (${_extension} STREQUAL ".inc")
            convert_asm_file(${_source_file} ${_source_file}.h)
            list(APPEND ${_target} ${CMAKE_CURRENT_BINARY_DIR}/${_source_file}.h)
        else()
            list(APPEND ${_target} ${_source_file})
        endif()
    endforeach()
endmacro()

function(add_linker_script _target _linker_script_file)
    # lld does not support linker scripts in PE/COFF mode.
    # Linker script functionality must be handled via lld-compatible flags.
    # This function is intentionally a no-op for Clang/lld builds.
endfunction()

# Manage our C++ options
# we disable standard includes if we don't use the STL
add_compile_options("$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<NOT:$<IN_LIST:cppstl,$<TARGET_PROPERTY:LINK_LIBRARIES>>>>:-nostdlibinc>")
# we disable RTTI, unless said so
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:$<IF:$<BOOL:$<TARGET_PROPERTY:WITH_CXX_RTTI>>,-frtti,-fno-rtti>>")
# We disable exceptions, unless said so
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:$<IF:$<BOOL:$<TARGET_PROPERTY:WITH_CXX_EXCEPTIONS>>,-fexceptions,-fno-exceptions>>")

# Clang/LLVM runtime libraries

set(REACTOS_LIBCXX_ROOT
    "${REACTOS_BINARY_DIR}/${ARCH}-cxx-runtime" CACHE PATH
    "LLVM runtimes built against the SDK headers (see sdk/tools/cxx-runtime/build-cxx-runtime.py)")

if(ARCH STREQUAL "i386")
    set(_clang_builtins_name libclang_rt.builtins-i386.a)
elseif(ARCH STREQUAL "amd64")
    set(_clang_builtins_name libclang_rt.builtins-x86_64.a)
elseif(ARCH STREQUAL "arm")
    set(_clang_builtins_name libclang_rt.builtins-arm.a)
elseif(ARCH STREQUAL "arm64")
    set(_clang_builtins_name libclang_rt.builtins-aarch64.a)
elseif(ARCH STREQUAL "riscv64")
    set(_clang_builtins_name libclang_rt.builtins-riscv64.a)
elseif(ARCH STREQUAL "loongarch64")
    set(_clang_builtins_name libclang_rt.builtins-loongarch64.a)
elseif(ARCH STREQUAL "ppc")
    set(_clang_builtins_name libclang_rt.builtins-powerpcle.a)
else()
    message(FATAL_ERROR "Unsupported ARCH for the LLVM runtimes: ${ARCH}")
endif()

set(_clang_rt_builtins "${REACTOS_LIBCXX_ROOT}/lib/windows/${_clang_builtins_name}")
set(_llvm_libcxx "${REACTOS_LIBCXX_ROOT}/lib/libc++.a")
set(_llvm_libcxxabi "${REACTOS_LIBCXX_ROOT}/lib/libc++abi.a")
set(_llvm_libunwind "${REACTOS_LIBCXX_ROOT}/lib/libunwind.a")

if(NOT EXISTS "${_clang_rt_builtins}" OR NOT EXISTS "${_llvm_libcxx}" OR
   NOT EXISTS "${_llvm_libcxxabi}" OR NOT EXISTS "${_llvm_libunwind}" OR
   NOT EXISTS "${REACTOS_LIBCXX_ROOT}/include/c++/v1/__config_site")
    message(STATUS
        "Build the LLVM runtimes with sdk/tools/cxx-runtime/build-cxx-runtime.py, "
        "or set REACTOS_LIBCXX_ROOT to their install directory")
endif()

add_library(libgcc INTERFACE)
target_link_libraries(libgcc INTERFACE ${_clang_rt_builtins} libkernel32)
if(ARCH STREQUAL "arm64" AND NOT ARM64EC_RUNTIME)
    link_libraries("$<TARGET_PROPERTY:REACTOS_LSE_ATOMICS>")
endif()
if(ARCH MATCHES "^(i386|arm|arm64)$")
    link_libraries("$<TARGET_PROPERTY:REACTOS_STACK_PROBE>")
endif()
link_libraries(${_clang_rt_builtins})
add_link_options(-Wl,--allow-multiple-definition)
add_compile_options(
    "$<$<COMPILE_LANGUAGE:CXX>:-D__LARGE_MBSTATE_T>"
    "$<$<COMPILE_LANGUAGE:CXX>:-nostdinc++>"
    "$<$<COMPILE_LANGUAGE:CXX>:-nobuiltininc>")

add_library(libwinpthread INTERFACE)

add_library(libunwind STATIC IMPORTED GLOBAL)
set_target_properties(libunwind PROPERTIES IMPORTED_LOCATION ${_llvm_libunwind})
target_link_libraries(libunwind INTERFACE libkernel32 libntdll)

add_library(libsupc++ STATIC IMPORTED GLOBAL)
set_target_properties(libsupc++ PROPERTIES IMPORTED_LOCATION ${_llvm_libcxxabi})
target_link_libraries(libsupc++ INTERFACE libunwind ${_llvm_libcxx})
if(ARCH STREQUAL "loongarch64")
    target_link_libraries(libsupc++ INTERFACE "$<$<NOT:$<STREQUAL:$<TARGET_PROPERTY:NAME>,ucrtbase>>:oldnames;libucrtbase>")
else()
    target_link_libraries(libsupc++ INTERFACE oldnames libucrtbase)
endif()
if(ARM64EC_RUNTIME)
    target_link_libraries(libsupc++ INTERFACE chpe)
endif()

add_library(libstdc++ STATIC IMPORTED GLOBAL)
set_target_properties(libstdc++ PROPERTIES IMPORTED_LOCATION ${_llvm_libcxx})
target_link_libraries(libstdc++ INTERFACE libsupc++ oldnames libucrtbase)
string(APPEND _reactos_cppstl_pre_include_flags
    " -I${REACTOS_LIBCXX_ROOT}/include/c++/v1")
if(EXISTS "${REACTOS_SOURCE_DIR}/sdk/include/ucrt")
    target_include_directories(libstdc++ SYSTEM INTERFACE
        "$<$<COMPILE_LANGUAGE:CXX>:${REACTOS_SOURCE_DIR}/sdk/include/ucrt>")
endif()

set(CMAKE_CXX_COMPILE_OBJECT "<CMAKE_CXX_COMPILER> <DEFINES>${_reactos_cppstl_pre_include_flags} ${CLANG_RESOURCE_INCLUDE_FLAG} <INCLUDES> <FLAGS> -o <OBJECT> -c <SOURCE>")

# Create our alias libraries
add_library(cppstl ALIAS libstdc++)

else() # NOT _REACTOS_CLANG_BUILD_CONFIG

message(FATAL_ERROR "Use toolchain-clang.cmake as CMAKE_TOOLCHAIN_FILE")

endif() # _REACTOS_CLANG_BUILD_CONFIG
