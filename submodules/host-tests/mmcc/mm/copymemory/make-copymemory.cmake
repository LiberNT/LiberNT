# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     Extract the kernel copy routine for the host fixture
# COPYRIGHT:   Copyright 2026 LiberNT

file(READ "${SOURCE}" CODE)
string(FIND "${CODE}" "NTSTATUS\nNTAPI\nMmCopyMemory(" BEGIN)
string(FIND "${CODE}" "NTSTATUS\nNTAPI\nMmMapUserAddressesToPage(" END)
if(BEGIN LESS 0 OR END LESS_EQUAL BEGIN)
    message(FATAL_ERROR "Cannot locate MmCopyMemory in ${SOURCE}")
endif()
math(EXPR LENGTH "${END} - ${BEGIN}")
string(SUBSTRING "${CODE}" ${BEGIN} ${LENGTH} COPY_ROUTINE)
configure_file("${CMAKE_CURRENT_LIST_DIR}/copymemory-fixture.c.in" "${OUTPUT}" @ONLY)
