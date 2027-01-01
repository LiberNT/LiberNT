# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Modules take the in-tree __chkstk, which probes no deeper than the frame, ahead of the compiler runtime's
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake "-DCONFIGURE=<command that configures options/>" -DWORK=<dir> -DQEMU=<qemu-system-arm> -DIMAGE=<elf>
#       -P arm_stack_probe.cmake

cmake_minimum_required(VERSION 3.17)

set(Failures 0)
foreach(Target i386:i686 arm:arm arm64:aarch64)
    string(REPLACE ":" ";" Target ${Target})
    list(GET Target 0 Arch)
    list(GET Target 1 Triplet)
    execute_process(COMMAND ${CONFIGURE} -B ${WORK}/${Arch} -DARCH=${Arch} -DCMAKE_C_COMPILER_TARGET=${Triplet}-w64-mingw32
        RESULT_VARIABLE Result OUTPUT_QUIET ERROR_VARIABLE Error)
    if(NOT Result EQUAL 0)
        message("FAIL ${Arch}: ${Error}")
        math(EXPR Failures "${Failures} + 1")
        continue()
    endif()
    file(READ "${WORK}/${Arch}/modules.txt" Order)
    list(FIND Order chkstk Probe)
    set(Builtins -1)
    foreach(Library IN LISTS Order)
        if(Library MATCHES "/libclang_rt[.]builtins-[^/]*$")
            list(FIND Order "${Library}" Builtins)
        endif()
    endforeach()
    if(Probe GREATER_EQUAL 0 AND Builtins GREATER_EQUAL 0 AND Probe LESS Builtins)
        message("PASS ${Arch} modules link the in-tree __chkstk ahead of the compiler runtime (link order ${Order})")
    else()
        message("FAIL ${Arch} modules link the in-tree __chkstk ahead of the compiler runtime (link order ${Order})")
        math(EXPR Failures "${Failures} + 1")
    endif()
endforeach()

execute_process(COMMAND ${QEMU} -M virt -cpu cortex-a15 -m 256M -nographic -nic none -semihosting -kernel ${IMAGE}
    TIMEOUT 20 RESULT_VARIABLE Result OUTPUT_VARIABLE Output ERROR_VARIABLE Error)
set(Output "${Output}${Error}")
if(Result STREQUAL "0" AND Output MATCHES "PASS")
    message("PASS ARM32 in-tree __chkstk stays inside a frame that ends just above a guard section")
else()
    if(NOT Result MATCHES "^[0-9]+$")
        set(Output "(no result: the harness never reached its exit)")
    endif()
    message("FAIL ARM32 in-tree __chkstk stays inside a frame that ends just above a guard section\n${Output}")
    math(EXPR Failures "${Failures} + 1")
endif()
if(Failures)
    message(FATAL_ERROR "${Failures} checks failed")
endif()
