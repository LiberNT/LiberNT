# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Generate a traceable copy of the AMD64 interrupt dispatch routine
# COPYRIGHT:   Copyright 2026 LiberNT

file(READ "${SOURCE}" TRAP_ASSEMBLY)
set(FUNCTION_START "FUNC KiInterruptDispatch\n")
string(FIND "${TRAP_ASSEMBLY}" "${FUNCTION_START}" BEGIN)
if(BEGIN LESS 0)
    message(FATAL_ERROR "Unable to find KiInterruptDispatch")
endif()
string(LENGTH "${FUNCTION_START}" PREFIX_LENGTH)
math(EXPR BEGIN "${BEGIN} + ${PREFIX_LENGTH}")
string(SUBSTRING "${TRAP_ASSEMBLY}" ${BEGIN} -1 INTERRUPT_DISPATCH)
string(FIND "${INTERRUPT_DISPATCH}" "\nENDFUNC" END)
if(END LESS 0)
    message(FATAL_ERROR "Unable to find the end of KiInterruptDispatch")
endif()
string(SUBSTRING "${INTERRUPT_DISPATCH}" 0 ${END} INTERRUPT_DISPATCH)

# Replace privileged operations with trace entries. Keep the original control flow.
string(REPLACE "inc dword ptr gs:[PcInterruptCount];" "inc dword ptr [rip + InterruptCount]" INTERRUPT_DISPATCH "${INTERRUPT_DISPATCH}")
string(REPLACE "mov cr8, rax" "Record 1, eax" INTERRUPT_DISPATCH "${INTERRUPT_DISPATCH}")
string(REPLACE "\n    sti\n" "\n    Record 2, 0\n" INTERRUPT_DISPATCH "${INTERRUPT_DISPATCH}")
string(REPLACE "\n    cli\n" "\n    Record 4, 0\n" INTERRUPT_DISPATCH "${INTERRUPT_DISPATCH}")
string(REPLACE "\n    wrmsr\n" "\n    Record 5, ecx\n" INTERRUPT_DISPATCH "${INTERRUPT_DISPATCH}")
string(REPLACE "mov dword ptr [APIC_EOI], 0" "Record 5, 0xb0" INTERRUPT_DISPATCH "${INTERRUPT_DISPATCH}")
configure_file("${FIXTURE}" "${OUTPUT}" @ONLY)
