# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise Fast486 MMX PMADDWD boundary and wrapping arithmetic
# COPYRIGHT:   Copyright 2026 LiberNT

host_extract("${CMAKE_CURRENT_BINARY_DIR}/pmaddwd_code.h"
    SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/fast486/pentium_mmx.c"
    BLOCKS "static __inline VOID MmxEnter" "static __inline USHORT SatU16"
    FROM "FAST486_OPCODE_HANDLER(Fast486ExtOpcodeMmx)")

add_executable(fast486_pmaddwd t_pmaddwd.c "${CMAKE_CURRENT_BINARY_DIR}/pmaddwd_code.h")
target_compile_options(fast486_pmaddwd PRIVATE -std=gnu11 -g -O2 -Wall -fsanitize=undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
target_link_options(fast486_pmaddwd PRIVATE -fsanitize=undefined)
target_include_directories(fast486_pmaddwd PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME fast486.pmaddwd COMMAND fast486_pmaddwd)
set_tests_properties(fast486.pmaddwd PROPERTIES TIMEOUT 30)
