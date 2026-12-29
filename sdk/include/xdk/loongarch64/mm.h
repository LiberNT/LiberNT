/*
 * PROJECT:     LiberNT DDK
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Declare the LoongArch64 system and user address limits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

extern NTKERNELAPI PVOID MmHighestUserAddress;
extern NTKERNELAPI PVOID MmSystemRangeStart;
extern NTKERNELAPI ULONG_PTR MmUserProbeAddress;

#define MM_LOWEST_USER_ADDRESS ((PVOID)(ULONG_PTR)0x10000)
#define MM_HIGHEST_USER_ADDRESS MmHighestUserAddress
#define MM_SYSTEM_RANGE_START MmSystemRangeStart

#ifdef _LOCAL_COPY_USER_PROBE_ADDRESS_
extern ULONG_PTR _LOCAL_COPY_USER_PROBE_ADDRESS_;
#define MM_USER_PROBE_ADDRESS _LOCAL_COPY_USER_PROBE_ADDRESS_
#else
#define MM_USER_PROBE_ADDRESS MmUserProbeAddress
#endif
