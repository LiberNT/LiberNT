# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Boot bare-metal ARM harness images in QEMU and pass when each exits through semihosting with PASS
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake -DQEMU=<qemu> [-DMACHINE=<machine and processor>] -DIMAGE_1=<elf> -DWHAT_1=<case> [-DIMAGE_2=<elf> -DWHAT_2=<case> ...] -P arm_qemu_semihost.cmake

if(NOT DEFINED MACHINE)
    set(MACHINE virt -cpu cortex-a15)
endif()
set(Failed 0)
set(Case 1)
while(DEFINED IMAGE_${Case})
    execute_process(COMMAND ${QEMU} -M ${MACHINE} -m 128M -nographic -nic none -semihosting -kernel ${IMAGE_${Case}}
        TIMEOUT 20 RESULT_VARIABLE Result OUTPUT_VARIABLE Output ERROR_VARIABLE Error)
    set(Output "${Output}${Error}")
    if(Result STREQUAL "0" AND Output MATCHES "PASS")
        message("PASS ${WHAT_${Case}}")
    else()
        if(NOT Result MATCHES "^[0-9]+$")
            set(Output "${Output}\n(no bugcheck or dispatch: the abort entry never left the exception)")
        endif()
        message("FAIL ${WHAT_${Case}}\n${Output}")
        math(EXPR Failed "${Failed} + 1")
    endif()
    math(EXPR Case "${Case} + 1")
endwhile()
if(Failed)
    message(FATAL_ERROR "${Failed} cases failed")
endif()
