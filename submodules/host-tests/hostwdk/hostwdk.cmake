# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build host C tests that include real LiberNT sources, against the real SDK, DDK and NDK headers
# COPYRIGHT:   Copyright 2026 LiberNT
#
# The headers come from the source tree and from the target build (LIBERNT_BINARY_DIR), which generates wdm.h,
# ntddk.h, ntifs.h, ntdef.h and the message headers. The headers that use the C type long are mirrored with long
# made 32-bit, as Windows has it (lp64mirror.cmake); include/hostprelude.h gives the compiler what MinGW predefines,
# include/intrin.h the Microsoft intrinsics, and hostrt.c a weak default for every kernel routine.

set(HOSTWDK_DIR ${CMAKE_CURRENT_LIST_DIR})
# A test runs on the host, so it is built for the architecture of the host: the sources and headers see its definitions
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64|ARM64)$")
    set(HOSTWDK_ARCH arm64)
else()
    set(HOSTWDK_ARCH amd64)
endif()
set(HOSTWDK_amd64_DEFINES _M_AMD64 _M_X64 _AMD64_)
set(HOSTWDK_arm64_DEFINES _M_ARM64 _ARM64_)
# The architectures no host has. Their sources tell them by the names of the Microsoft compiler: with the names of the
# host's own compiler, __arm__ for one, the headers of the host C library would lay out their types for that processor.
set(HOSTWDK_OTHER_ARCHS riscv64 arm ppc)
set(HOSTWDK_riscv64_DEFINES _M_RISCV64=100 _RISCV64_)
set(HOSTWDK_arm_DEFINES _M_ARM=7 _M_ARMT=7 _M_THUMB=7 _ARM_)
set(HOSTWDK_ppc_DEFINES _M_PPC=100 _PPC_)
set(HOSTWDK_32BIT_ARCHS arm ppc)
set(LIBERNT_BINARY_DIR "" CACHE PATH "Target build directory, for the headers it generates")
set(HOSTWDK_TARGET_NTDDI "0x0A000010" CACHE STRING "NTDDI_VERSION of the target build")
include(${HOSTWDK_DIR}/components.cmake)
foreach(Component IN LISTS HOSTWDK_COMPONENTS)
    set(HOSTWDK_${Component}_DEFINES "" CACHE STRING "Definitions of ${Component} in the target build, separated by |")
    set(HOSTWDK_${Component}_INCLUDES "" CACHE STRING "Include directories of ${Component} in the target build, separated by |")
    set(HOSTWDK_${Component}_PCH "" CACHE STRING "Precompiled headers of ${Component} in the target build, separated by |")
    set(HOSTWDK_${Component}_SOURCE_DIR "" CACHE PATH "Source directory of ${Component} in the target build")
    set(Unused "${HOSTWDK_${Component}_DEFINES}${HOSTWDK_${Component}_INCLUDES}${HOSTWDK_${Component}_PCH}${HOSTWDK_${Component}_SOURCE_DIR}")
endforeach()

# host_extract(<output> SOURCE <file> [FUNCTIONS <names>] [BLOCKS <first line> <last line> ...] [FROM <first line>])
# Copies functions and blocks of lines of a real source into <output> at build time (extract.cmake), for a test that
# cannot include the whole file: an architecture-specific source, or code a cross compiler builds.
function(host_extract OUTPUT)
    cmake_parse_arguments(E "" "SOURCE;FROM" "FUNCTIONS;BLOCKS" ${ARGN})
    add_custom_command(OUTPUT ${OUTPUT}
        COMMAND ${CMAKE_COMMAND} -DSOURCE=${E_SOURCE} -DOUTPUT=${OUTPUT} "-DFUNCTIONS=${E_FUNCTIONS}" "-DBLOCKS=${E_BLOCKS}"
                "-DFROM=${E_FROM}" -P ${HOSTWDK_DIR}/extract.cmake
        DEPENDS ${E_SOURCE} ${HOSTWDK_DIR}/extract.cmake
        VERBATIM)
endfunction()

if(NOT EXISTS "${LIBERNT_BINARY_DIR}/sdk/include/ddk/wdm.h")
    message(STATUS "hostwdk: no target build headers in '${LIBERNT_BINARY_DIR}', the C host tests are not built")
    function(host_c_test)
    endfunction()
    function(host_resources)
    endfunction()
    return()
endif()

set(Root ${LIBERNT_HOST_SOURCE_ROOT})
set(Build ${LIBERNT_BINARY_DIR})
# The include order of the target build, without its C library
set(HOSTWDK_HEADER_DIRS
    ${Build}/sdk/include/psdk ${Build}/sdk/include/ddk ${Build}/sdk/include/xdk ${Build}/sdk/include/libernt
    ${Root}/sdk/include/psdk ${Root}/sdk/include/ddk ${Root}/sdk/include/ndk ${Root}/sdk/include/libernt
    ${Root}/sdk/include/libernt/libs ${Root}/sdk/include ${Build}/sdk/include/libernt/mc ${Root}/sdk/include/vcruntime
    ${Build}/sdk/include ${Build}/sdk/include/dxsdk ${Root}/sdk/include/dxsdk)
set(HOSTWDK_MIRROR ${CMAKE_BINARY_DIR}/hostwdk-mirror)

# Mirror again whenever a header of those directories changes
set(MirrorInputs "")
foreach(Dir ${Build}/sdk/include/psdk ${Build}/sdk/include/ddk ${Build}/sdk/include/xdk ${Build}/sdk/include/libernt
            ${Root}/sdk/include/psdk ${Root}/sdk/include/ddk ${Root}/sdk/include/ndk ${Root}/sdk/include/libernt
            ${Root}/ntos/include/internal/arm64 ${Root}/ntos/include/internal/arm ${Root}/ntos/include/internal/riscv64
            ${Root}/ntos/include/internal/powerpc)
    file(GLOB_RECURSE Headers CONFIGURE_DEPENDS "${Dir}/*.h")
    list(APPEND MirrorInputs ${Headers})
endforeach()
# macOS keeps the low 4 GB unmapped, so the shared user data page is a variable of hostrt there
set(HOSTWDK_SHARED_USER_DATA "")
if(APPLE)
    set(HOSTWDK_SHARED_USER_DATA "((ULONG_PTR)HostSharedUserPage)")
endif()
set(HOSTWDK_NO_X86 OFF)
set(HOSTWDK_NO_ARM64 OFF)
if(NOT HOSTWDK_ARCH STREQUAL amd64)
    set(HOSTWDK_NO_X86 ON)
endif()
if(NOT HOSTWDK_ARCH STREQUAL arm64)
    set(HOSTWDK_NO_ARM64 ON)
endif()
string(SHA256 MirrorKey "${MirrorInputs}${HOSTWDK_SHARED_USER_DATA}")
foreach(Header IN LISTS MirrorInputs ITEMS ${HOSTWDK_DIR}/lp64mirror.cmake)
    file(TIMESTAMP "${Header}" Stamp "%s" UTC)
    string(APPEND MirrorKey "${Stamp}")
endforeach()
string(SHA256 MirrorKey "${MirrorKey}")
if(NOT EXISTS "${HOSTWDK_MIRROR}/.key" OR NOT EXISTS "${HOSTWDK_MIRROR}/wdm.h")
    set(OldKey "")
else()
    file(READ "${HOSTWDK_MIRROR}/.key" OldKey)
endif()
if(NOT OldKey STREQUAL MirrorKey)
    message(STATUS "hostwdk: mirroring the headers that use long")
    execute_process(COMMAND ${CMAKE_COMMAND}
        "-DDIRS=${Build}/sdk/include/psdk;${Build}/sdk/include/ddk;${Build}/sdk/include/xdk;${Build}/sdk/include/libernt;${Root}/sdk/include/psdk;${Root}/sdk/include/ddk;${Root}/sdk/include/ndk;${Root}/sdk/include/libernt;${Root}/sdk/include/libernt/libs"
        -DOUT=${HOSTWDK_MIRROR} -DKERNEL_DIR=${Root}/ntos/include "-DSHARED_USER_DATA=${HOSTWDK_SHARED_USER_DATA}" -DNO_X86=${HOSTWDK_NO_X86} -DNO_ARM64=${HOSTWDK_NO_ARM64} -P ${HOSTWDK_DIR}/lp64mirror.cmake
        RESULT_VARIABLE Result)
    if(Result)
        message(FATAL_ERROR "hostwdk: mirroring the headers failed")
    endif()
    file(WRITE "${HOSTWDK_MIRROR}/.key" "${MirrorKey}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${HOSTWDK_DIR}/lp64mirror.cmake)
# Sources also include mirrored headers by their SDK directory, as <psdk/winnt.h> or <ndk/rtlfuncs.h>
foreach(Dir ${Build}/sdk/include/psdk ${Root}/sdk/include/psdk ${Root}/sdk/include/ndk ${Root}/sdk/include/libernt)
    get_filename_component(Sub ${Dir} NAME)
    file(GLOB Headers RELATIVE ${Dir} ${Dir}/*.h ${Dir}/arm64/*.h ${Dir}/arm/*.h ${Dir}/riscv64/*.h ${Dir}/ppc/*.h)
    foreach(Header IN LISTS Headers)
        if(EXISTS ${HOSTWDK_MIRROR}/${Header} AND NOT EXISTS ${HOSTWDK_MIRROR}/${Sub}/${Header})
            string(REGEX REPLACE "[^/]+$" "" Up "${Header}")
            string(REGEX REPLACE "[^/]+/" "../" Up "${Up}")
            file(WRITE ${HOSTWDK_MIRROR}/${Sub}/${Header} "#include \"${Up}../${Header}\"\n")
        endif()
    endforeach()
endforeach()

# A component's own include directories and definitions, without those every target of the build shares (the SDK,
# its C library and exception support) and those the host cannot honour (the sanitizer, native SEH, its architecture)
set(HOSTWDK_SHARED_INCLUDES "/sdk/include(/(crt|ucrt|ddk|ndk|psdk|xdk|vcruntime|winrt|dxsdk|libernt|libernt/libs|libernt/mc|reactos|reactos/libs|reactos/mc))?/?$|/sdk/lib/pseh/include/?$|/include/c[+][+](/|$)")
set(HOSTWDK_UNSUPPORTED_DEFINES "^(KERNEL_UBSAN|USE_COMPILER_EXCEPTIONS|_USE_NATIVE_SEH|_SEH_ENABLE_TRACE|__x86_64__|_M_AMD64|_AMD64_|__aarch64__|__arm64__|_M_ARM64|_ARM64_|_GLIBCXX_[A-Z_]*|_GCC_SAL_CHECK_RETURN|MINGW_HAS_SECURE_API|_CRT_SUPPRESS_RESTRICT|_NEW_DELETE_OPERATORS_|ZY[A-Z_]*)(=|$)")

# hostwdk_flags(<target> [<arch>])
function(hostwdk_flags TARGET)
    set(ARCH ${HOSTWDK_ARCH})
    if(ARGC GREATER 1)
        set(ARCH ${ARGV1})
    endif()
    set(After "")
    foreach(Dir IN LISTS HOSTWDK_HEADER_DIRS)
        list(APPEND After "SHELL:-idirafter ${Dir}")
    endforeach()
    set(ArchDirs ${HOSTWDK_DIR}/${ARCH})
    set(Width _WIN64)
    if(ARCH IN_LIST HOSTWDK_OTHER_ARCHS)
        list(APPEND ArchDirs ${HOSTWDK_DIR}/other)
    endif()
    if(ARCH IN_LIST HOSTWDK_32BIT_ARCHS)
        # The pointers stay those of the host, and the types as wide as a pointer with them
        list(APPEND ArchDirs ${HOSTWDK_DIR}/other/32bit)
        set(Width HOST_32BIT_SOURCE)
    endif()
    target_include_directories(${TARGET} BEFORE PRIVATE ${HOSTWDK_DIR}/include ${ArchDirs} ${HOSTWDK_MIRROR})
    target_include_directories(${TARGET} PRIVATE ${Root}/sdk/lib/rtl/${ARCH})
    target_compile_definitions(${TARGET} PRIVATE __LIBERNT__ ${HOSTWDK_${ARCH}_DEFINES} ${Width} DBG=1 NTDDI_VERSION=${HOSTWDK_TARGET_NTDDI})
    # -O0: a guarded block returns through sigsetjmp, so every local its handler reads must live in memory
    if(HOSTWDK_ARCH STREQUAL amd64)
        target_compile_options(${TARGET} PRIVATE -mcx16 -mxsave -mxsaves -mxsaveopt)
    elseif(NOT ARCH STREQUAL arm64)
        # NDK headers also tell ARM64 by the compiler's own name for it
        target_compile_options(${TARGET} PRIVATE -U__aarch64__)
    endif()
    if(APPLE)
        target_include_directories(${TARGET} PRIVATE ${HOSTWDK_DIR}/apple)
        # ucontext.h asks for _XOPEN_SOURCE, which hides the rest of the C library without _DARWIN_C_SOURCE
        target_compile_definitions(${TARGET} PRIVATE HOST_SHARED_USER_PAGE _XOPEN_SOURCE=500 _DARWIN_C_SOURCE)
    endif()
    target_compile_options(${TARGET} PRIVATE
        $<$<COMPILE_LANGUAGE:C>:-std=gnu11> "$<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17;-fno-exceptions;-fno-rtti;-fpermissive>"
        -fshort-wchar -fms-extensions -fno-strict-aliasing -g -O0
        -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unknown-pragmas
        -Wno-missing-braces -Wno-multichar -Wno-pragma-pack -Wno-attributes -Wno-unused-value
        $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration> $<$<COMPILE_LANGUAGE:C>:-Werror=int-conversion>
        "SHELL:-include ${HOSTWDK_DIR}/include/hostprelude.h" "SHELL:-iquote ${Root}" ${After})
    # A 32-bit source may take a ULONG for a ULONG_PTR, the same type there but not here: a warning, as such a store is wider
    if(NOT ARCH IN_LIST HOSTWDK_32BIT_ARCHS)
        target_compile_options(${TARGET} PRIVATE $<$<COMPILE_LANGUAGE:C>:-Werror=incompatible-pointer-types>)
    else()
        target_compile_options(${TARGET} PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wno-error=incompatible-pointer-types>)
    endif()
endfunction()

foreach(Arch amd64 arm64 ${HOSTWDK_OTHER_ARCHS})
    set(ArchSource ${HOSTWDK_DIR}/${Arch}/hostarch.c)
    if(Arch IN_LIST HOSTWDK_OTHER_ARCHS)
        set(ArchSource ${HOSTWDK_DIR}/other/hostarch.c)
    endif()
    add_library(hostwdk_rt_${Arch} OBJECT EXCLUDE_FROM_ALL ${HOSTWDK_DIR}/hostrt.c ${ArchSource})
    hostwdk_flags(hostwdk_rt_${Arch} ${Arch})
    # The thread sanitizer sees only the interlocked operations it compiled
    add_library(hostwdk_rt_${Arch}_tsan OBJECT EXCLUDE_FROM_ALL ${HOSTWDK_DIR}/hostrt.c ${ArchSource})
    hostwdk_flags(hostwdk_rt_${Arch}_tsan ${Arch})
    target_compile_options(hostwdk_rt_${Arch}_tsan PRIVATE -O1 -fsanitize=thread)
endforeach()

# host_c_test(NAME <test name> SOURCE <test.c> [COMPONENT <target>] [INCLUDES <dirs>] [DEFINES <defs>] [OPTIONS <flags>] [LIBS <libs>]
#             [SOURCES <more .c>] [TIMEOUT <seconds>] [ARCH amd64|arm64|riscv64|arm|ppc] [CASES <names>])
# The test #includes the source it checks; routines it only references resolve to nothing and fault if called.
# COMPONENT builds it with the include directories, definitions and precompiled headers of that target of the main build
# (components.cmake).
# ARCH is for a source of one architecture: the test sees the definitions and layouts of that architecture on every host,
# and the processor of hostwdk/<arch>. A source of an architecture no host has goes between <hostasmsource.h> and
# <hostasmsourceend.h>, which hand its asm statements to HostInstruction; a test replaces the routines of
# hostwdk/other/hostarch.c it wants to watch. The pointers of a 32-bit one stay as wide as those of the host.
# CASES registers one test per name, <test name>.<case>, which runs the program with that argument.
function(host_c_test)
    cmake_parse_arguments(T "" "NAME;SOURCE;TIMEOUT;COMPONENT;ARCH" "INCLUDES;DEFINES;OPTIONS;LIBS;SOURCES;CASES" ${ARGN})
    if(NOT T_ARCH)
        set(T_ARCH ${HOSTWDK_ARCH})
    endif()
    if(T_COMPONENT)
        if(NOT T_COMPONENT IN_LIST HOSTWDK_COMPONENTS)
            message(FATAL_ERROR "hostwdk: ${T_NAME}: add ${T_COMPONENT} to components.cmake")
        endif()
        if(NOT HOSTWDK_${T_COMPONENT}_DEFINES AND HOSTWDK_${T_COMPONENT}_LIKE)
            foreach(Dir IN LISTS HOSTWDK_${T_COMPONENT}_DIRS)
                list(APPEND T_INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/${Dir})
            endforeach()
            list(APPEND T_DEFINES ${HOSTWDK_${T_COMPONENT}_OWN_DEFINES})
            set(T_COMPONENT ${HOSTWDK_${T_COMPONENT}_LIKE})
            set(T_ARCH amd64)
        endif()
        if(NOT HOSTWDK_${T_COMPONENT}_DEFINES)
            message(STATUS "hostwdk: ${T_NAME}: no ${T_COMPONENT} in the target build, not built")
            return()
        endif()
        string(REPLACE "|" ";" Defines "${HOSTWDK_${T_COMPONENT}_DEFINES}")
        list(FILTER Defines EXCLUDE REGEX "${HOSTWDK_UNSUPPORTED_DEFINES}")
        string(REPLACE "|" ";" Includes "${HOSTWDK_${T_COMPONENT}_INCLUDES}")
        list(FILTER Includes EXCLUDE REGEX "${HOSTWDK_SHARED_INCLUDES}")
        foreach(Dir IN LISTS Includes)
            # Wine's variants of SDK headers come after the SDK, unless the target puts them first
            if(Dir MATCHES "/sdk/include/wine/?$" AND HOSTWDK_${T_COMPONENT}_INCLUDES MATCHES "/sdk/include/psdk[|].*/sdk/include/wine")
                list(APPEND T_OPTIONS "SHELL:-idirafter ${Dir}")
                continue()
            endif()
            # The directories of the architecture of the target build, for a test of another one
            string(REGEX REPLACE "/(amd64|arm64)(/|$)" "/${T_ARCH}\\2" ArchDir "${Dir}")
            if(ArchDir STREQUAL Dir OR IS_DIRECTORY "${ArchDir}")
                list(APPEND T_INCLUDES "${ArchDir}")
            endif()
        endforeach()
        list(APPEND T_DEFINES ${Defines})
        string(REPLACE "|" ";" Headers "${HOSTWDK_${T_COMPONENT}_PCH}")
        foreach(Header IN LISTS Headers)
            if(NOT IS_ABSOLUTE "${Header}")
                set(Header "${HOSTWDK_${T_COMPONENT}_SOURCE_DIR}/${Header}")
            endif()
            list(APPEND T_OPTIONS "SHELL:-include ${Header}")
        endforeach()
    endif()
    string(REPLACE "." "_" Target ${T_NAME})
    set(Runtime hostwdk_rt_${T_ARCH})
    if("-fsanitize=thread" IN_LIST T_OPTIONS)
        set(Runtime ${Runtime}_tsan)
    endif()
    add_executable(${Target} ${T_SOURCE} ${T_SOURCES} $<TARGET_OBJECTS:${Runtime}>)
    hostwdk_flags(${Target} ${T_ARCH})
    if(T_INCLUDES)
        target_include_directories(${Target} BEFORE PRIVATE ${T_INCLUDES})
    endif()
    if(NOT T_ARCH STREQUAL amd64)
        target_include_directories(${Target} BEFORE PRIVATE ${HOSTWDK_MIRROR}/kernel)
    endif()
    target_compile_definitions(${Target} PRIVATE ${T_DEFINES})
    target_compile_options(${Target} PRIVATE ${T_OPTIONS})
    if(APPLE)
        set_target_properties(${Target} PROPERTIES RULE_LAUNCH_LINK "${HOSTWDK_DIR}/link-unresolved.sh <TARGET>")
    else()
        target_link_options(${Target} PRIVATE -no-pie -Wl,--unresolved-symbols=ignore-all)
    endif()
    target_link_libraries(${Target} PRIVATE ${T_LIBS})
    if(NOT T_TIMEOUT)
        set(T_TIMEOUT 60)
    endif()
    if(NOT T_CASES)
        add_test(NAME ${T_NAME} COMMAND ${Target})
        set_tests_properties(${T_NAME} PROPERTIES TIMEOUT ${T_TIMEOUT})
    endif()
    foreach(Case IN LISTS T_CASES)
        add_test(NAME ${T_NAME}.${Case} COMMAND ${Target} ${Case})
        set_tests_properties(${T_NAME}.${Case} PROPERTIES TIMEOUT ${T_TIMEOUT})
    endforeach()
endfunction()

# host_resources(<test name> <script.rc> [<definitions>])
# Compiles the whole resource script with the language definitions given, for which HOSTWDK_WINDRES has to be found; the test reads its strings through <hostres.h>.
find_program(HOSTWDK_WINDRES NAMES llvm-windres)
find_program(HOSTWDK_RC_CLANG NAMES clang)
function(host_resources Test Script)
    string(REPLACE "." "_" Target ${Test})
    if(NOT TARGET ${Target})
        return()
    endif()
    get_filename_component(Dir ${Script} DIRECTORY)
    file(GLOB Languages CONFIGURE_DEPENDS ${Dir}/lang/*.rc ${Dir}/*.h)
    set(Output ${CMAKE_CURRENT_BINARY_DIR}/${Target}.res)
    set(Flags -I ${Dir} -I ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine)
    foreach(Header IN LISTS HOSTWDK_HEADER_DIRS ITEMS ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/crt)
        list(APPEND Flags -I ${Header})
    endforeach()
    foreach(Define __LIBERNT__ RC_INVOKED ${ARGN})
        list(APPEND Flags -D${Define})
    endforeach()
    add_custom_command(OUTPUT ${Output}
        COMMAND ${HOSTWDK_WINDRES} --target=x86_64-w64-mingw32 -O res --preprocessor=${HOSTWDK_RC_CLANG}
                --preprocessor-arg=--target=x86_64-w64-mingw32 --preprocessor-arg=-E --preprocessor-arg=-nostdlibinc
                --preprocessor-arg=-xc-header ${Flags} ${Script} ${Output}
        DEPENDS ${Script} ${Languages}
        VERBATIM)
    target_sources(${Target} PRIVATE ${Output})
    target_compile_definitions(${Target} PRIVATE "HOST_RESOURCES=\"${Output}\"")
endfunction()
