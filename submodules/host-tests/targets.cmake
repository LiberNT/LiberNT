# PROJECT:     ReactOS host-native tests
# FILE:        submodules/host-tests/targets.cmake
# PURPOSE:     Optional host-native test build and execution targets
#
# SPDX-FileCopyrightText: 2026 Ahmed ARIF
# SPDX-License-Identifier: GPL-3.0-only

get_filename_component(HOST_TEST_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
set(HOST_TEST_BUILD_DIR "${LIBERNT_BINARY_DIR}/host-tests" CACHE PATH "Native host test build directory")
set(HOST_TEST_JOBS 4 CACHE STRING "Parallel jobs for native host tests")
function(host_test_probe_compiler Compiler Extension Result)
    set(ProbeSource "${CMAKE_BINARY_DIR}/host-test-compiler-probe.${Extension}")
    set(ProbeBinary "${CMAKE_BINARY_DIR}/host-test-compiler-probe")
    file(WRITE "${ProbeSource}" "int main(void) { return 0; }\n")
    execute_process(COMMAND "${Compiler}" -fms-extensions -fsanitize=address,undefined "${ProbeSource}" -o "${ProbeBinary}"
                    RESULT_VARIABLE ProbeCompile OUTPUT_QUIET ERROR_QUIET)
    set(ProbeValid OFF)
    if(ProbeCompile EQUAL 0)
        execute_process(COMMAND "${ProbeBinary}" RESULT_VARIABLE ProbeRun OUTPUT_QUIET ERROR_QUIET)
        if(ProbeRun EQUAL 0)
            set(ProbeValid ON)
        endif()
    endif()
    file(REMOVE "${ProbeSource}" "${ProbeBinary}")
    set(${Result} ${ProbeValid} PARENT_SCOPE)
endfunction()

function(host_test_select_compiler Language Extension Variable)
    set(Candidates "")
    string(REPLACE ":" ";" HostTestPath "$ENV{PATH}")
    foreach(Dir IN LISTS HostTestPath)
        foreach(Name IN LISTS ARGN)
            if(EXISTS "${Dir}/${Name}" AND NOT IS_DIRECTORY "${Dir}/${Name}")
                list(APPEND Candidates "${Dir}/${Name}")
            endif()
        endforeach()
    endforeach()
    if(Candidates)
        list(REMOVE_DUPLICATES Candidates)
    endif()

    foreach(Candidate IN LISTS Candidates)
        host_test_probe_compiler("${Candidate}" "${Extension}" HostTestCompilerValid)
        if(HostTestCompilerValid)
            set(${Variable} "${Candidate}" CACHE FILEPATH "Native host test ${Language} compiler" FORCE)
            return()
        endif()
    endforeach()
    # No candidate builds the probe: fall back to the first one, so a platform without a
    # host-test toolchain configures exactly as before and only the host-test build fails.
    if(Candidates)
        list(GET Candidates 0 HostTestFirstCandidate)
        set(${Variable} "${HostTestFirstCandidate}" CACHE FILEPATH "Native host test ${Language} compiler" FORCE)
    endif()
endfunction()

if(NOT HOST_TEST_C_COMPILER AND HOST_TOOLS_C_COMPILER)
    host_test_probe_compiler("${HOST_TOOLS_C_COMPILER}" c HostTestCompilerValid)
    if(HostTestCompilerValid)
        set(HOST_TEST_C_COMPILER "${HOST_TOOLS_C_COMPILER}" CACHE FILEPATH "Native host test C compiler")
    endif()
endif()
if(NOT HOST_TEST_C_COMPILER)
    host_test_select_compiler(C c HOST_TEST_C_COMPILER cc clang gcc)
endif()
if(NOT HOST_TEST_CXX_COMPILER AND HOST_TOOLS_CXX_COMPILER)
    host_test_probe_compiler("${HOST_TOOLS_CXX_COMPILER}" cpp HostTestCompilerValid)
    if(HostTestCompilerValid)
        set(HOST_TEST_CXX_COMPILER "${HOST_TOOLS_CXX_COMPILER}" CACHE FILEPATH "Native host test C++ compiler")
    endif()
endif()
if(NOT HOST_TEST_CXX_COMPILER)
    # A plain c++ is the distro default whatever the C compiler is; follow the flavor of the
    # selected C compiler instead so one suite run comes from one toolchain.
    execute_process(COMMAND "${HOST_TEST_C_COMPILER}" --version
                    OUTPUT_VARIABLE HOST_TEST_C_VERSION
                    ERROR_QUIET OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(HOST_TEST_C_VERSION MATCHES "clang")
        set(HOST_TEST_CXX_NAMES clang++ c++ g++)
    else()
        set(HOST_TEST_CXX_NAMES g++ c++ clang++)
    endif()
    host_test_select_compiler(CXX cpp HOST_TEST_CXX_COMPILER ${HOST_TEST_CXX_NAMES})
endif()
include(${HOST_TEST_SOURCE_DIR}/hostwdk/components.cmake)
set(HOST_TEST_COMPONENT_ARGS "")
foreach(Component IN LISTS HOSTWDK_COMPONENTS)
    list(APPEND HOST_TEST_COMPONENT_ARGS
        "-DHOSTWDK_${Component}_DEFINES:STRING=$<$<TARGET_EXISTS:${Component}>:$<JOIN:$<TARGET_PROPERTY:${Component},COMPILE_DEFINITIONS>,|>>"
        "-DHOSTWDK_${Component}_INCLUDES:STRING=$<$<TARGET_EXISTS:${Component}>:$<$<BOOL:${CMAKE_INCLUDE_CURRENT_DIR}>:$<TARGET_PROPERTY:${Component},BINARY_DIR>|$<TARGET_PROPERTY:${Component},SOURCE_DIR>|>$<JOIN:$<TARGET_PROPERTY:${Component},INCLUDE_DIRECTORIES>,|>>"
        "-DHOSTWDK_${Component}_PCH:STRING=$<$<TARGET_EXISTS:${Component}>:$<JOIN:$<TARGET_PROPERTY:${Component},PRECOMPILE_HEADERS>,|>>"
        "-DHOSTWDK_${Component}_SOURCE_DIR:STRING=$<$<TARGET_EXISTS:${Component}>:$<TARGET_PROPERTY:${Component},SOURCE_DIR>>")
endforeach()

add_custom_target(host_tests_build
    COMMAND ${CMAKE_COMMAND}
            -DBUILD_DIR=${HOST_TEST_BUILD_DIR}
            -DC_COMPILER=${HOST_TEST_C_COMPILER}
            -DCXX_COMPILER=${HOST_TEST_CXX_COMPILER}
            -P ${HOST_TEST_SOURCE_DIR}/reset-if-compiler-changed.cmake
    COMMAND ${CMAKE_COMMAND} -E env
            --unset=CC --unset=CXX --unset=CFLAGS --unset=CXXFLAGS --unset=LDFLAGS
            --unset=CMAKE_TOOLCHAIN_FILE
            ${CMAKE_COMMAND}
            -S ${HOST_TEST_SOURCE_DIR}
            -B ${HOST_TEST_BUILD_DIR} -G Ninja
            -DCMAKE_C_COMPILER:FILEPATH=${HOST_TEST_C_COMPILER}
            -DCMAKE_CXX_COMPILER:FILEPATH=${HOST_TEST_CXX_COMPILER}
            -DBUILD_TESTING:BOOL=ON
            -DLIBERNT_BINARY_DIR:PATH=${LIBERNT_BINARY_DIR}
            -DHOSTWDK_TARGET_NTDDI:STRING=${LIBERNT_TARGET_NTDDI}
            -DLIBERPY_FULL_DICTIONARY:FILEPATH=${LIBERPY_FULL_DICTIONARY}
            ${HOST_TEST_COMPONENT_ARGS}
    COMMAND ${CMAKE_COMMAND} --build ${HOST_TEST_BUILD_DIR} --parallel ${HOST_TEST_JOBS}
    USES_TERMINAL VERBATIM)

if(TARGET cmd)
    add_dependencies(host_tests_build cmd)
endif()

if(TARGET msado15_idlheader)
    add_dependencies(host_tests_build msado15_idlheader)

if(TARGET combase_idlheader)
    add_dependencies(host_tests_build combase_idlheader wineheaders)
endif()
endif()

if(TARGET wshom_idlheader)
    add_dependencies(host_tests_build wshom_idlheader)
endif()

if(TARGET rpcrt4_epm_c_header)
    add_dependencies(host_tests_build rpcrt4_epm_c_header)
endif()

if(TARGET wlanapi_wlansvc_c_header)
    add_dependencies(host_tests_build wlanapi_wlansvc_c_header)
endif()

if(TARGET bugcodes)
    add_dependencies(host_tests_build bugcodes)
endif()

if(TARGET sacmsg)
    add_dependencies(host_tests_build sacmsg)
endif()

if(TARGET services_svcctl_s_header)
    add_dependencies(host_tests_build services_svcctl_s_header)
endif()

# ntos/hal/armcommon/acpi/halacpi.c includes the generated names of PCI devices
add_custom_target(host_tests_pci_tables DEPENDS ${LIBERNT_BINARY_DIR}/hal/arch/common/pci_classes.h
    ${LIBERNT_BINARY_DIR}/hal/arch/common/pci_vendors.h)
add_dependencies(host_tests_build host_tests_pci_tables)

if(TARGET dnsapi_dnsrslvr_c_header)
    add_dependencies(host_tests_build dnsapi_dnsrslvr_c_header)
endif()

if(TARGET combase_comlaunch_c_header)
    add_dependencies(host_tests_build combase_idlheader combase_comlaunch_c_header)
endif()

if(TARGET lsasrv_lsa_s_header)
    add_dependencies(host_tests_build lsasrv_lsa_s_header)
endif()

if(TARGET samsrv_sam_s_header)
    add_dependencies(host_tests_build samsrv_sam_s_header)
endif()

if(TARGET jscript_jsdisp_header)
    add_dependencies(host_tests_build jscript_idlheader jscript_jsdisp_header)
endif()

if(TARGET umpnpmgr_rpc_headers)
    add_dependencies(host_tests_build umpnpmgr_rpc_headers)
endif()

if(TARGET dhcpcsvc_rpc_headers)
    add_dependencies(host_tests_build dhcpcsvc_rpc_headers)
endif()

if(TARGET eventlog_eventlogrpc_s_header)
    add_dependencies(host_tests_build eventlog_eventlogrpc_s_header)
endif()

if(TARGET saxreader_extensions_idlheader)
    add_dependencies(host_tests_build saxreader_extensions_idlheader)
endif()

if(TARGET windows_gaming_input_private_idl)
    add_dependencies(host_tests_build windows_gaming_input_private_idl)
endif()

if(TARGET dxsdk)
    add_dependencies(host_tests_build dxsdk)
endif()

if(TARGET wineheaders)
    add_dependencies(host_tests_build wineheaders)
endif()

if(TARGET advapi32_rpc_headers)
    add_dependencies(host_tests_build advapi32_rpc_headers)
endif()

if(TARGET reactos_idls)
    add_dependencies(host_tests_build reactos_idls)
endif()

if(TARGET msi_idlheader)
    add_dependencies(host_tests_build msi_idlheader msi_winemsi_s_header)
endif()

add_custom_target(host_tests
    COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${HOST_TEST_BUILD_DIR}
            --output-on-failure --parallel ${HOST_TEST_JOBS}
    DEPENDS host_tests_build
    USES_TERMINAL VERBATIM)
