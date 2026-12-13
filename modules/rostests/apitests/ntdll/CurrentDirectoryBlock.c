/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test where the process current directory path is kept
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CWD_HANDLE_BEFORE_BUFFER (FIELD_OFFSET(CWD_BLOCK_PROBE, Buffer) - FIELD_OFFSET(CWD_BLOCK_PROBE, Handle))

typedef struct _CWD_BLOCK_PROBE
{
    LONG ReferenceCount;
    HANDLE Handle;
    ULONG DismountCount;
    UNICODE_STRING Path;
    LONG Characteristics;
    DECLSPEC_ALIGN(8) WCHAR Buffer[2];
} CWD_BLOCK_PROBE;

static
VOID
CheckCurrentDirectory(
    _In_ PCSTR When)
{
    PRTL_USER_PROCESS_PARAMETERS Params = NtCurrentPeb()->ProcessParameters;
    PUCHAR Buffer = (PUCHAR)Params->CurrentDirectory.DosPath.Buffer;
    PUCHAR Block = (PUCHAR)Params;
    HANDLE Stored;

    ok(Buffer != NULL, "%s: no current directory buffer\n", When);
    if (!Buffer)
        return;

    ok(Buffer < Block || Buffer >= Block + Params->MaximumLength,
       "%s: current directory buffer %p inside the parameter block %p..%p\n", When, Buffer, Block,
       Block + Params->MaximumLength);

    ok(Params->CurrentDirectory.DosPath.MaximumLength == MAX_PATH * sizeof(WCHAR), "%s: current directory string has room for %u bytes\n",
       When, Params->CurrentDirectory.DosPath.MaximumLength);

    Stored = *(HANDLE *)(Buffer - CWD_HANDLE_BEFORE_BUFFER);
    ok(Stored == Params->CurrentDirectory.Handle, "%s: handle before the buffer %p, current directory handle %p\n",
       When, Stored, Params->CurrentDirectory.Handle);
}

START_TEST(CurrentDirectoryBlock)
{
    WCHAR Saved[MAX_PATH], Windows[MAX_PATH];

    CheckCurrentDirectory("startup");

    ok(GetCurrentDirectoryW(ARRAYSIZE(Saved), Saved) != 0, "GetCurrentDirectoryW failed: %lu\n", GetLastError());
    ok(GetWindowsDirectoryW(Windows, ARRAYSIZE(Windows)) != 0, "GetWindowsDirectoryW failed: %lu\n", GetLastError());
    ok(SetCurrentDirectoryW(Windows), "SetCurrentDirectoryW failed: %lu\n", GetLastError());
    CheckCurrentDirectory("after SetCurrentDirectory");
    ok(SetCurrentDirectoryW(Saved), "SetCurrentDirectoryW back failed: %lu\n", GetLastError());
    CheckCurrentDirectory("after restore");
}
