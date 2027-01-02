/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Redirecting a thread on processors without support for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

/* TODO: only ARM64 can redirect a thread; the others report STATUS_NOT_IMPLEMENTED */
NTSTATUS
NTAPI
RtlpPrepareRemoteCall(
    _In_ HANDLE Process,
    _Inout_ PCONTEXT Context,
    _In_ PVOID CallSite,
    _In_ ULONG ArgumentCount,
    _In_reads_(ArgumentCount) PULONG_PTR Arguments,
    _In_ BOOLEAN PassContext,
    _In_ BOOLEAN AlreadySuspended)
{
    return STATUS_NOT_IMPLEMENTED;
}
