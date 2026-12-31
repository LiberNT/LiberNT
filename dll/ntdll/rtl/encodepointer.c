/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hiding the value of a pointer behind the process or system cookie
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#define RTLP_POINTER_BITS (RTL_BITS_OF(ULONG_PTR))

static
ULONG_PTR
RtlpRotatePointerRight(
    _In_ ULONG_PTR Value,
    _In_ ULONG Count)
{
    Count %= RTLP_POINTER_BITS;
    if (Count == 0) return Value;

    return (Value >> Count) | (Value << (RTLP_POINTER_BITS - Count));
}

static
ULONG
RtlpGetProcessCookie(VOID)
{
    static ULONG Cookie;
    ULONG Value = ReadULongAcquire(&Cookie);
    NTSTATUS Status;

    if (Value != 0) return Value;

    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessCookie, &Value, sizeof(Value), NULL);
    if (!NT_SUCCESS(Status)) RtlRaiseStatus(Status);

    WriteULongRelease(&Cookie, Value);
    return Value;
}

PVOID
NTAPI
RtlEncodePointer(
    _In_ PVOID Pointer)
{
    ULONG Cookie = RtlpGetProcessCookie();

    return (PVOID)RtlpRotatePointerRight((ULONG_PTR)Pointer ^ Cookie, Cookie);
}

PVOID
NTAPI
RtlDecodePointer(
    _In_ PVOID Pointer)
{
    ULONG Cookie = RtlpGetProcessCookie();

    return (PVOID)(RtlpRotatePointerRight((ULONG_PTR)Pointer, 0 - Cookie) ^ Cookie);
}

PVOID
NTAPI
RtlEncodeSystemPointer(
    _In_ PVOID Pointer)
{
    ULONG Cookie = SharedUserData->Cookie;

    return (PVOID)RtlpRotatePointerRight((ULONG_PTR)Pointer ^ Cookie, Cookie);
}

PVOID
NTAPI
RtlDecodeSystemPointer(
    _In_ PVOID Pointer)
{
    ULONG Cookie = SharedUserData->Cookie;

    return (PVOID)(RtlpRotatePointerRight((ULONG_PTR)Pointer, 0 - Cookie) ^ Cookie);
}
