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
            ${Root}/sdk/include/psdk ${Root}/sdk/include/ddk ${Root}/sdk/include/ndk ${Root}/sdk/include/libernt)
    file(GLOB_RECURSE Headers CONFIGURE_DEPENDS "${Dir}/*.h")
    list(APPEND MirrorInputs ${Headers})
endforeach()
string(SHA256 MirrorKey "${MirrorInputs}")
foreach(Header IN LISTS MirrorInputs)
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
        -DOUT=${HOSTWDK_MIRROR} -P ${HOSTWDK_DIR}/lp64mirror.cmake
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
    file(GLOB Headers RELATIVE ${Dir} ${Dir}/*.h)
    foreach(Header IN LISTS Headers)
        if(EXISTS ${HOSTWDK_MIRROR}/${Header} AND NOT EXISTS ${HOSTWDK_MIRROR}/${Sub}/${Header})
            file(WRITE ${HOSTWDK_MIRROR}/${Sub}/${Header} "#include \"../${Header}\"\n")
        endif()
    endforeach()
endforeach()

# A component's own include directories and definitions, without those every target of the build shares (the SDK,
# its C library and exception support) and those the host cannot honour (the sanitizer, native SEH)
set(HOSTWDK_SHARED_INCLUDES "/sdk/include(/(crt|ddk|ndk|psdk|xdk|vcruntime|winrt|dxsdk|libernt|libernt/libs|libernt/mc|reactos|reactos/libs|reactos/mc))?/?$|/sdk/lib/pseh/include/?$|/include/c[+][+](/|$)")
set(HOSTWDK_UNSUPPORTED_DEFINES "^(KERNEL_UBSAN|USE_COMPILER_EXCEPTIONS|_USE_NATIVE_SEH|_SEH_ENABLE_TRACE|__x86_64__|_GLIBCXX_[A-Z_]*|_GCC_SAL_CHECK_RETURN|MINGW_HAS_SECURE_API|_CRT_SUPPRESS_RESTRICT|_NEW_DELETE_OPERATORS_|ZY[A-Z_]*)(=|$)")

function(hostwdk_flags TARGET)
    set(After "")
    foreach(Dir IN LISTS HOSTWDK_HEADER_DIRS)
        list(APPEND After "SHELL:-idirafter ${Dir}")
    endforeach()
    target_include_directories(${TARGET} BEFORE PRIVATE ${HOSTWDK_DIR}/include ${HOSTWDK_MIRROR})
    target_include_directories(${TARGET} PRIVATE ${Root}/sdk/lib/rtl/amd64)
    target_compile_definitions(${TARGET} PRIVATE __LIBERNT__ _M_AMD64 _WIN64 _AMD64_ DBG=1 NTDDI_VERSION=${HOSTWDK_TARGET_NTDDI})
    # -O0: a guarded block returns through sigsetjmp, so every local its handler reads must live in memory
    target_compile_options(${TARGET} PRIVATE
        $<$<COMPILE_LANGUAGE:C>:-std=gnu11> "$<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17;-fno-exceptions;-fno-rtti;-fpermissive>"
        -fshort-wchar -fms-extensions -fno-strict-aliasing -mcx16 -g -O0
        -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unknown-pragmas
        -Wno-missing-braces -Wno-multichar -Wno-pragma-pack -Wno-attributes -Wno-unused-value
        $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration> $<$<COMPILE_LANGUAGE:C>:-Werror=incompatible-pointer-types> $<$<COMPILE_LANGUAGE:C>:-Werror=int-conversion>
        "SHELL:-include ${HOSTWDK_DIR}/include/hostprelude.h" "SHELL:-iquote ${Root}" ${After})
endfunction()

add_library(hostwdk_rt OBJECT ${HOSTWDK_DIR}/hostrt.c)
hostwdk_flags(hostwdk_rt)

# host_c_test(NAME <test name> SOURCE <test.c> [COMPONENT <target>] [INCLUDES <dirs>] [DEFINES <defs>] [OPTIONS <flags>] [LIBS <libs>]
#             [SOURCES <more .c>] [TIMEOUT <seconds>])
# The test #includes the source it checks; routines it only references resolve to nothing and fault if called.
# COMPONENT builds it with the include directories, definitions and precompiled headers of that target of the main build
# (components.cmake).
function(host_c_test)
    cmake_parse_arguments(T "" "NAME;SOURCE;TIMEOUT;COMPONENT" "INCLUDES;DEFINES;OPTIONS;LIBS;SOURCES" ${ARGN})
    if(T_COMPONENT)
        if(NOT T_COMPONENT IN_LIST HOSTWDK_COMPONENTS)
            message(FATAL_ERROR "hostwdk: ${T_NAME}: add ${T_COMPONENT} to components.cmake")
        endif()
        if(NOT HOSTWDK_${T_COMPONENT}_DEFINES)
            message(STATUS "hostwdk: ${T_NAME}: no ${T_COMPONENT} in the target build, not built")
            return()
        endif()
        string(REPLACE "|" ";" Defines "${HOSTWDK_${T_COMPONENT}_DEFINES}")
        list(FILTER Defines EXCLUDE REGEX "${HOSTWDK_UNSUPPORTED_DEFINES}")
        string(REPLACE "|" ";" Includes "${HOSTWDK_${T_COMPONENT}_INCLUDES}")
        list(FILTER Includes EXCLUDE REGEX "${HOSTWDK_SHARED_INCLUDES}")
        list(APPEND T_INCLUDES ${Includes})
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
    add_executable(${Target} ${T_SOURCE} ${T_SOURCES} $<TARGET_OBJECTS:hostwdk_rt>)
    hostwdk_flags(${Target})
    if(T_INCLUDES)
        target_include_directories(${Target} BEFORE PRIVATE ${T_INCLUDES})
    endif()
    target_compile_definitions(${Target} PRIVATE ${T_DEFINES})
    target_compile_options(${Target} PRIVATE ${T_OPTIONS})
    target_link_options(${Target} PRIVATE -no-pie -Wl,--unresolved-symbols=ignore-all)
    target_link_libraries(${Target} PRIVATE ${T_LIBS})
    add_test(NAME ${T_NAME} COMMAND ${Target})
    if(NOT T_TIMEOUT)
        set(T_TIMEOUT 60)
    endif()
    set_tests_properties(${T_NAME} PROPERTIES TIMEOUT ${T_TIMEOUT})
endfunction()
