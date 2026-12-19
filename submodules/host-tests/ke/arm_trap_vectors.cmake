# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Copy the ARMv7 exception vector code of trap.S, without its SEH directives, for a bare-metal harness
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake -DSOURCE=<ntos/ke/arm/trap.S> -DOUTPUT=<file> -P arm_trap_vectors.cmake

file(READ "${SOURCE}" Text)
string(FIND "${Text}" "\n/*\n * KiSystemStartup(" End)
if(End LESS 0)
    message(FATAL_ERROR "${SOURCE} has no KiSystemStartup to end the vector code at")
endif()
string(SUBSTRING "${Text}" 0 ${End} Text)
string(REGEX REPLACE "\n[ \t]*[.]seh_[^\n]*" "" Text "${Text}")
file(WRITE "${OUTPUT}.tmp" "${Text}\n")
file(COPY_FILE "${OUTPUT}.tmp" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.tmp")
