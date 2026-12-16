# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build host C tests that include real LiberNT sources, against the real SDK, DDK and NDK headers
# COPYRIGHT:   Copyright 2026 LiberNT
#
# The headers come from the source tree and from the target build (REACTOS_BINARY_DIR), which generates wdm.h,
# ntddk.h, ntifs.h, ntdef.h and the message headers. The headers that use the C type long are mirrored with long
# made 32-bit, as Windows has it (lp64mirror.cmake); include/hostprelude.h gives the compiler what MinGW predefines,
# include/intrin.h the Microsoft intrinsics, and hostrt.c a weak default for every kernel routine.

set(HOSTWDK_DIR ${CMAKE_CURRENT_LIST_DIR})
set(REACTOS_BINARY_DIR "" CACHE PATH "Target build directory, for the headers it generates")
set(HOSTWDK_TARGET_NTDDI "0x0A000010" CACHE STRING "NTDDI_VERSION of the target build")
set(HOSTWDK_KERNEL_DEFINES "" CACHE STRING "Definitions of the target's kernel build, separated by |")

if(NOT EXISTS "${REACTOS_BINARY_DIR}/sdk/include/ddk/wdm.h")
    message(STATUS "hostwdk: no target build headers in '${REACTOS_BINARY_DIR}', the C host tests are not built")
    function(host_c_test)
    endfunction()
    return()
endif()

set(Root ${REACTOS_HOST_SOURCE_ROOT})
set(Build ${REACTOS_BINARY_DIR})
# The include order of the target build, without its C library
set(HOSTWDK_HEADER_DIRS
    ${Build}/sdk/include/psdk ${Build}/sdk/include/ddk ${Build}/sdk/include/xdk ${Build}/sdk/include/libernt
    ${Root}/sdk/include/psdk ${Root}/sdk/include/ddk ${Root}/sdk/include/ndk ${Root}/sdk/include/libernt
    ${Root}/sdk/include/libernt/libs ${Root}/sdk/include ${Build}/sdk/include/libernt/mc ${Root}/sdk/include/vcruntime)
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

# The include directories of the kernel's own build (ntos/ntos.cmake), and those of its definitions that describe the
# target rather than the debugger, the sanitizer or the compiler's exception support
set(HOSTWDK_NTOS_INCLUDES ${Root}/ntos ${Build}/ntos ${Root}/ntos/include ${Build}/ntos/include ${Build}/ntos/include/internal
    ${Root}/sdk/lib/drivers/arblib ${Root}/sdk/lib/cmlib ${Root}/sdk/include/libernt/drivers ${Root}/ntos/mm/arch/amd64
    ${Build}/sdk/lib/ci ${Root}/sdk/lib/apisets)
string(REPLACE "|" ";" HOSTWDK_NTOS_DEFINES "${HOSTWDK_KERNEL_DEFINES}")
list(FILTER HOSTWDK_NTOS_DEFINES INCLUDE REGEX
    "^(_NTOSKRNL_|_NTSYSTEM_|EX_LEGACY_PUSH_LOCKS|CONFIG_SMP|NVS|KERNEL_STACK_SCALE|_M_X64|_WIN32_WINNT|WINVER|VER_PRODUCT[A-Z_]*)(=|$)")
if(NOT HOSTWDK_NTOS_DEFINES)
    message(STATUS "hostwdk: no kernel definitions from the target build, the kernel host tests are not built")
endif()

function(hostwdk_flags TARGET)
    set(After "")
    foreach(Dir IN LISTS HOSTWDK_HEADER_DIRS)
        list(APPEND After "SHELL:-idirafter ${Dir}")
    endforeach()
    target_include_directories(${TARGET} BEFORE PRIVATE ${HOSTWDK_DIR}/include ${HOSTWDK_MIRROR})
    target_compile_definitions(${TARGET} PRIVATE __REACTOS__ _M_AMD64 _WIN64 _AMD64_ DBG=1 NTDDI_VERSION=${HOSTWDK_TARGET_NTDDI})
    target_compile_options(${TARGET} PRIVATE -std=gnu11 -fshort-wchar -fms-extensions -fno-strict-aliasing -mcx16 -g -O1
        -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unknown-pragmas
        -Wno-missing-braces -Wno-multichar -Wno-pragma-pack -Wno-attributes -Wno-unused-value
        -Werror=implicit-function-declaration -Werror=incompatible-pointer-types -Werror=int-conversion
        "SHELL:-include ${HOSTWDK_DIR}/include/hostprelude.h" "SHELL:-iquote ${Root}" ${After})
endfunction()

add_library(hostwdk_rt OBJECT ${HOSTWDK_DIR}/hostrt.c)
hostwdk_flags(hostwdk_rt)

# host_c_test(NAME <test name> SOURCE <test.c> [NTOS] [INCLUDES <dirs>] [DEFINES <defs>] [OPTIONS <flags>] [LIBS <libs>]
#             [SOURCES <more .c>] [TIMEOUT <seconds>])
# The test #includes the source it checks; routines it only references resolve to nothing and fault if called.
# NTOS builds it with the include directories and definitions of the kernel.
function(host_c_test)
    cmake_parse_arguments(T "NTOS" "NAME;SOURCE;TIMEOUT" "INCLUDES;DEFINES;OPTIONS;LIBS;SOURCES" ${ARGN})
    if(T_NTOS AND NOT HOSTWDK_NTOS_DEFINES)
        return()
    endif()
    string(REPLACE "." "_" Target ${T_NAME})
    add_executable(${Target} ${T_SOURCE} ${T_SOURCES} $<TARGET_OBJECTS:hostwdk_rt>)
    if(T_NTOS)
        list(APPEND T_INCLUDES ${HOSTWDK_NTOS_INCLUDES})
        list(APPEND T_DEFINES ${HOSTWDK_NTOS_DEFINES})
    endif()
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
