/*
 * PROJECT:         LiberNT Kernel
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Internal crash dump declarations
 * COPYRIGHT:       Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <libernt/dump.h>

NTSTATUS NTAPI KeInitializeCrashDumpHeader(_In_ ULONG Type, _In_ ULONG Flags, _Out_writes_bytes_(BufferSize) PVOID Buffer, _In_ ULONG BufferSize, _Out_opt_ PULONG BufferNeeded);

ULONG
NTAPI
KeCapturePersistentThreadState(
    _In_ PCONTEXT Context,
    _In_opt_ PKTHREAD Thread,
    _In_ ULONG BugCheckCode,
    _In_ ULONG_PTR BugCheckParameter1,
    _In_ ULONG_PTR BugCheckParameter2,
    _In_ ULONG_PTR BugCheckParameter3,
    _In_ ULONG_PTR BugCheckParameter4,
    _Out_writes_bytes_(DUMP_TRIAGE_SIZE) PVOID Buffer);
