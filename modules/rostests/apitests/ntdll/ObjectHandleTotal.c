/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a refused handle duplication gives the type's handle total back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef HANDLE (WINAPI *PPOWER_CREATE_REQUEST)(PREASON_CONTEXT);

static
BOOLEAN
QueryHandleTotal(
    _In_ HANDLE Handle,
    _Out_ PULONG Total)
{
    ULONG_PTR Buffer[512 / sizeof(ULONG_PTR)];
    POBJECT_TYPE_INFORMATION Type = (POBJECT_TYPE_INFORMATION)Buffer;
    NTSTATUS Status;

    Status = NtQueryObject(Handle, ObjectTypeInformation, Buffer, sizeof(Buffer), NULL);
    ok(Status == STATUS_SUCCESS, "ObjectTypeInformation returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    *Total = Type->TotalNumberOfHandles;
    return TRUE;
}

START_TEST(ObjectHandleTotal)
{
    PPOWER_CREATE_REQUEST pPowerCreateRequest;
    REASON_CONTEXT Context = { 0 };
    HANDLE Request, Duplicate;
    ULONG Before = 0, After = 0, Attempt, Index;
    NTSTATUS Status;

    pPowerCreateRequest = (PPOWER_CREATE_REQUEST)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "PowerCreateRequest");
    if (!pPowerCreateRequest)
    {
        skip("PowerCreateRequest is not exported\n");
        return;
    }

    Context.Version = POWER_REQUEST_CONTEXT_VERSION;
    Context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
    Context.Reason.SimpleReasonString = L"LiberNT handle total test";
    Request = pPowerCreateRequest(&Context);
    ok(Request != NULL && Request != INVALID_HANDLE_VALUE, "PowerCreateRequest failed: %lu\n", GetLastError());
    if (Request == NULL || Request == INVALID_HANDLE_VALUE)
        return;

    for (Attempt = 0; Attempt < 3; Attempt++)
    {
        if (!QueryHandleTotal(Request, &Before))
            break;
        for (Index = 0; Index < 64; Index++)
        {
            Duplicate = NULL;
            Status = NtDuplicateObject(NtCurrentProcess(), Request, NtCurrentProcess(), &Duplicate,
                                       0, 0, DUPLICATE_SAME_ACCESS);
            if (NT_SUCCESS(Status))
                NtClose(Duplicate);
        }
        if (!QueryHandleTotal(Request, &After) || After == Before)
            break;
    }
    ok(After == Before, "the power request type's handle total went from %lu to %lu over 64 duplications\n", Before, After);

    NtClose(Request);
}
