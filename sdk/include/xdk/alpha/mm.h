/*
 * PROJECT:     LiberNT Driver Development Kit
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Public Alpha64 memory address exports and aliases
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
$if (_NTDDK_)

#if defined(_NTOSKRNL_) || defined(_NTSYSTEM_) || defined(_BLDR_)
extern PVOID MmHighestUserAddress;
extern PVOID MmSystemRangeStart;
extern ULONG_PTR MmUserProbeAddress;
#else
extern const NTKERNELAPI PVOID MmHighestUserAddress;
extern const NTKERNELAPI PVOID MmSystemRangeStart;
extern const NTKERNELAPI ULONG_PTR MmUserProbeAddress;
#endif

#define MM_HIGHEST_USER_ADDRESS MmHighestUserAddress
#define MM_SYSTEM_RANGE_START MmSystemRangeStart

#if defined(_LOCAL_COPY_USER_PROBE_ADDRESS_)
#define MM_USER_PROBE_ADDRESS _LOCAL_COPY_USER_PROBE_ADDRESS_
extern ULONG_PTR _LOCAL_COPY_USER_PROBE_ADDRESS_;
#else
#define MM_USER_PROBE_ADDRESS MmUserProbeAddress
#endif

$endif
