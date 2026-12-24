/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that 32-bit code can load GS and still enter the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef NTSTATUS (WINAPI *GS_ROUTINE)(VOID);

static const UCHAR ReloadGs[] =
{
    0x0F, 0xA8,                                     /* push gs */
    0x31, 0xC0,                                     /* xor eax, eax */
    0x8E, 0xE8,                                     /* mov gs, ax */
    0x0F, 0xA9,                                     /* pop gs */
    0x6A, 0x00,                                     /* push 0 */
    0xB8, 0x00, 0x00, 0x00, 0x00,                   /* mov eax, NtClose */
    0xFF, 0xD0,                                     /* call eax */
    0xC3                                            /* ret */
};

static const UCHAR CallWithNullGs[] =
{
    0x0F, 0xA8,                                     /* push gs */
    0x31, 0xC0,                                     /* xor eax, eax */
    0x8E, 0xE8,                                     /* mov gs, ax */
    0x6A, 0x00,                                     /* push 0 */
    0xB8, 0x00, 0x00, 0x00, 0x00,                   /* mov eax, NtClose */
    0xFF, 0xD0,                                     /* call eax */
    0x0F, 0xA9,                                     /* pop gs */
    0xC3                                            /* ret */
};

static const UCHAR ReadThroughNullGs[] =
{
    0x31, 0xC0,                                     /* xor eax, eax */
    0x8E, 0xE8,                                     /* mov gs, ax */
    0x65, 0xA1, 0x00, 0x00, 0x00, 0x00,             /* mov eax, gs:[0] */
    0xC3                                            /* ret */
};

static
VOID
SetTarget(
    _Inout_ PUCHAR Code,
    _In_ ULONG Offset)
{
    FARPROC Target = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtClose");

    RtlCopyMemory(Code + Offset, &Target, sizeof(Target));
}

START_TEST(Wow64GsSelector)
{
    PUCHAR Code;
    NTSTATUS Status;
    ULONG Round;

    Code = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    ok(Code != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
    if (!Code)
        return;

    for (Round = 0; Round < 3; Round++)
    {
        RtlCopyMemory(Code, ReloadGs, sizeof(ReloadGs));
        SetTarget(Code, 11);
        FlushInstructionCache(GetCurrentProcess(), Code, sizeof(ReloadGs));
        Status = ((GS_ROUTINE)Code)();
        ok(Status == STATUS_INVALID_HANDLE, "%lu: reloaded GS returned %lx\n", Round, Status);

        RtlCopyMemory(Code, CallWithNullGs, sizeof(CallWithNullGs));
        SetTarget(Code, 9);
        FlushInstructionCache(GetCurrentProcess(), Code, sizeof(CallWithNullGs));
        Status = ((GS_ROUTINE)Code)();
        ok(Status == STATUS_INVALID_HANDLE, "%lu: null GS returned %lx\n", Round, Status);

        RtlCopyMemory(Code, ReadThroughNullGs, sizeof(ReadThroughNullGs));
        FlushInstructionCache(GetCurrentProcess(), Code, sizeof(ReadThroughNullGs));
        Status = STATUS_SUCCESS;
        _SEH2_TRY
        {
            ((GS_ROUTINE)Code)();
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        ok(Status == STATUS_ACCESS_VIOLATION, "%lu: reading through a null GS returned %lx\n", Round, Status);
    }

    VirtualFree(Code, 0, MEM_RELEASE);
}
