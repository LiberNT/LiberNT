/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Derive the user probe boundary from the 48-bit LoongArch64 address space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MI_USER_PROBE_ADDRESS ((PVOID)((ULONG_PTR)MI_HIGHEST_USER_ADDRESS + 1))

#define MM_HIGHEST_VAD_ADDRESS ((PVOID)((ULONG_PTR)MM_HIGHEST_USER_ADDRESS - (16 * PAGE_SIZE)))
#define MI_MAX_ZERO_BITS 53

#define MM_HIGHEST_USER_ADDRESS_WOW64 0x7FFEFFFF
#define MM_HIGHEST_USER_ADDRESS_WOW64_LARGE 0xFFFEFFFF
#define MM_SYSTEM_RANGE_START_WOW64 0x80000000

#define MI_LA_FAULT_PRESENT 0x01
#define MI_LA_FAULT_WRITE 0x02
#define MI_LA_FAULT_EXECUTE 0x10
#define MI_IS_NOT_PRESENT_FAULT(Code) (!BooleanFlagOn((Code), MI_LA_FAULT_PRESENT))
#define MI_IS_WRITE_ACCESS(Code) BooleanFlagOn((Code), MI_LA_FAULT_WRITE)
#define MI_IS_INSTRUCTION_FETCH(Code) BooleanFlagOn((Code), MI_LA_FAULT_EXECUTE)
