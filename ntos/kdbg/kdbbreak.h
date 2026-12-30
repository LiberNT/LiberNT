/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User breakpoint lifetime across debugger stops
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifdef KDBG

BOOLEAN
MmDbgTranslateUserAddress(
    _In_ PEPROCESS Process,
    _In_ ULONG_PTR Address,
    _Out_ PULONG64 Physical,
    _In_ BOOLEAN Pin);

VOID
MmDbgReleasePage(
    _In_ ULONG Frame);

VOID
KdbReleaseBreakPointPages(VOID);

VOID
KdbProcessExit(
    _In_ PEPROCESS Process);

BOOLEAN
KdbIsUserBreakPointTrap(
    _In_ NTSTATUS Code);

VOID
KdbCopyUserPage(
    _Out_writes_bytes_(PAGE_SIZE) PVOID Target,
    _In_reads_bytes_(PAGE_SIZE) PVOID Source,
    _In_ ULONG Frame);
#else
#define KdbCopyUserPage(Target, Source, Frame) RtlCopyMemory(Target, Source, PAGE_SIZE)
#endif
