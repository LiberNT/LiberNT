# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build of the hypervisor engine tests, which compile the engine's own sources
# COPYRIGHT:   Copyright 2026 LiberNT

cmake_minimum_required(VERSION 3.16)
project(hypervisor_host_tests C)
enable_testing()

if(NOT DEFINED REACTOS_HOST_SOURCE_ROOT)
    get_filename_component(REACTOS_HOST_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
endif()
set(HV_ROOT ${REACTOS_HOST_SOURCE_ROOT}/ntos/hypervisor)

# The engine is x86-64 code that uses its instructions directly
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    foreach(TEST cpuid halt_poll sleep_timer svm_debug_exit svm_halt)
        add_executable(hypervisor_${TEST} t_${TEST}.c)
        target_include_directories(hypervisor_${TEST} PRIVATE
            include ${HV_ROOT} ${HV_ROOT}/compat ${HV_ROOT}/amd64 ${HV_ROOT}/amd64/io ${HV_ROOT}/amd64/intel
            ${HV_ROOT}/amd64/amd ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/psdk)
        target_compile_definitions(hypervisor_${TEST} PRIVATE DBG=1
            "HVVP_SOURCE=\"${HV_ROOT}/amd64/hvvp.c\"" "SVM_SOURCE=\"${HV_ROOT}/amd64/amd/svm.c\""
            "VMCB_SOURCE=\"${HV_ROOT}/amd64/amd/vmcb.c\"")
        # A local the engine forgets to set holds a pattern, never a lucky zero
        target_compile_options(hypervisor_${TEST} PRIVATE -std=gnu11 -fms-extensions -fshort-wchar -fno-pie -Wall
            -ftrivial-auto-var-init=pattern
            -Werror -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -g -O1)
        # The engine's other routines are only referenced: a call to one ends the test with a fault
        target_link_options(hypervisor_${TEST} PRIVATE -no-pie -Wl,--unresolved-symbols=ignore-all)
        add_test(NAME hypervisor.${TEST} COMMAND hypervisor_${TEST})
        set_tests_properties(hypervisor.${TEST} PROPERTIES TIMEOUT 20)
    endforeach()

    # Compiled against the kernel's own headers, which the main build provides
    if(COMMAND host_c_test)
        host_c_test(NAME hypervisor.pci_screen SOURCE t_pci_screen.c COMPONENT ntoskrnl
                    INCLUDES ${HV_ROOT} ${HV_ROOT}/compat ${HV_ROOT}/amd64 ${HV_ROOT}/amd64/io ${HV_ROOT}/amd64/intel
                             ${HV_ROOT}/amd64/amd)
    endif()
endif()
