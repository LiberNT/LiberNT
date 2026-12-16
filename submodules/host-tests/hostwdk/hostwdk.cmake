# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build host C tests that include real LiberNT sources against the host WDK stand-ins
# COPYRIGHT:   Copyright 2026 LiberNT

set(HOSTWDK_DIR ${CMAKE_CURRENT_LIST_DIR})
set(HOSTWDK_GENERATED ${CMAKE_BINARY_DIR}/hostwdk)
set(HOSTWDK_BUGCODES ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/mc/bugcodes.mc)
execute_process(COMMAND ${CMAKE_COMMAND} -DIN=${HOSTWDK_BUGCODES} -DOUT=${HOSTWDK_GENERATED}/bugcodes.h -P ${HOSTWDK_DIR}/mc2h.cmake)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${HOSTWDK_BUGCODES} ${HOSTWDK_DIR}/mc2h.cmake)

function(hostwdk_flags TARGET)
    set(Root ${REACTOS_HOST_SOURCE_ROOT})
    target_include_directories(${TARGET} BEFORE PRIVATE ${HOSTWDK_DIR}/include ${HOSTWDK_GENERATED})
    target_compile_definitions(${TARGET} PRIVATE __REACTOS__ _M_AMD64 _WIN64 _AMD64_ DBG=1)
    target_compile_options(${TARGET} PRIVATE -std=gnu11 -fshort-wchar -fno-strict-aliasing -g -O1
        -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unknown-pragmas
        -Wno-missing-braces -Wno-multichar -Wno-pragma-pack
        -Werror=implicit-function-declaration -Werror=incompatible-pointer-types -Werror=int-conversion
        "SHELL:-iquote ${Root}"
        "SHELL:-idirafter ${Root}/sdk/include/ddk" "SHELL:-idirafter ${Root}/sdk/include/psdk"
        "SHELL:-idirafter ${Root}/sdk/include/libernt" "SHELL:-idirafter ${Root}/sdk/include"
        "SHELL:-idirafter ${Root}/sdk/include/ndk" "SHELL:-idirafter ${Root}/sdk/include/vcruntime")
endfunction()

add_library(hostwdk_rt OBJECT ${HOSTWDK_DIR}/hostrt.c)
hostwdk_flags(hostwdk_rt)

# host_c_test(NAME <test name> SOURCE <test.c> [INCLUDES <dirs>] [DEFINES <defs>] [OPTIONS <flags>] [LIBS <libs>] [SOURCES <more .c>])
# The test #includes the source it checks; routines it only references resolve to nothing and fault if called.
function(host_c_test)
    cmake_parse_arguments(T "" "NAME;SOURCE;TIMEOUT" "INCLUDES;DEFINES;OPTIONS;LIBS;SOURCES" ${ARGN})
    string(REPLACE "." "_" Target ${T_NAME})
    add_executable(${Target} ${T_SOURCE} ${T_SOURCES} $<TARGET_OBJECTS:hostwdk_rt>)
    if(T_INCLUDES)
        target_include_directories(${Target} BEFORE PRIVATE ${T_INCLUDES})
    endif()
    hostwdk_flags(${Target})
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
