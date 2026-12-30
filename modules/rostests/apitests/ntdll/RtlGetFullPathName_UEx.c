/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test for RtlGetFullPathName_UEx
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define UNTOUCHED_PART ((PWSTR)(ULONG_PTR)0x1111)

static
VOID
CheckFullPath(
    _In_ PCWSTR FileName,
    _In_ ULONG Size,
    _In_ NTSTATUS ExpectedStatus,
    _In_ ULONG ExpectedBytes,
    _In_opt_ PCWSTR ExpectedPath,
    _In_ LONG ExpectedPart)
{
    WCHAR Buffer[MAX_PATH];
    PWSTR Part = UNTOUCHED_PART;
    ULONG Bytes = 0xDEADBEEF;
    ULONG Length;
    NTSTATUS Status;

    ok(Size <= sizeof(Buffer), "Size %lu too big\n", Size);
    RtlFillMemory(Buffer, sizeof(Buffer), 0x55);
    Status = RtlGetFullPathName_UEx(FileName, Size, Buffer, &Part, &Bytes);
    ok(Status == ExpectedStatus, "'%S' %lu: status 0x%lx, expected 0x%lx\n", FileName, Size, Status, ExpectedStatus);
    ok(Bytes == ExpectedBytes, "'%S' %lu: %lu bytes, expected %lu\n", FileName, Size, Bytes, ExpectedBytes);
    if (ExpectedPart < 0)
        ok(Part == NULL, "'%S' %lu: file part %p, expected NULL\n", FileName, Size, Part);
    else
        ok(Part == Buffer + ExpectedPart, "'%S' %lu: file part %p, expected %p\n", FileName, Size, Part, Buffer + ExpectedPart);
    if (ExpectedPath)
        ok(wcscmp(Buffer, ExpectedPath) == 0, "'%S' %lu: '%S', expected '%S'\n", FileName, Size, Buffer, ExpectedPath);
    else if (Size == 0 || !NT_SUCCESS(ExpectedStatus))
        ok(Buffer[0] == 0x5555, "'%S' %lu: buffer written (0x%x)\n", FileName, Size, Buffer[0]);
    else
        ok(Buffer[0] == UNICODE_NULL, "'%S' %lu: buffer starts with 0x%x\n", FileName, Size, Buffer[0]);

    Length = RtlGetFullPathName_U(FileName, Size, Buffer, NULL);
    ok(Length == ExpectedBytes, "'%S' %lu: RtlGetFullPathName_U returned %lu, expected %lu\n", FileName, Size, Length, ExpectedBytes);
}

#define LARGE_BUFFER_SIZE 0x20000
#define FILL_BYTE 0x55

static
VOID
CheckLargeSize(
    _In_ PCWSTR FileName,
    _In_ ULONG Size,
    _In_ PCWSTR ExpectedPath)
{
    const ULONG ExpectedBytes = (ULONG)(wcslen(ExpectedPath) * sizeof(WCHAR));
    const ULONG ExpectedCleared = min(Size, MAXUSHORT);
    PUCHAR Buffer;
    ULONG Bytes = 0xDEADBEEF;
    ULONG Offset;
    NTSTATUS Status;

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, LARGE_BUFFER_SIZE);
    if (!Buffer)
    {
        skip("Out of memory\n");
        return;
    }

    RtlFillMemory(Buffer, LARGE_BUFFER_SIZE, FILL_BYTE);
    Status = RtlGetFullPathName_UEx(FileName, Size, (PWSTR)Buffer, NULL, &Bytes);
    ok(Status == STATUS_SUCCESS, "'%S' 0x%lx: status 0x%lx\n", FileName, Size, Status);
    ok(Bytes == ExpectedBytes, "'%S' 0x%lx: %lu bytes, expected %lu\n", FileName, Size, Bytes, ExpectedBytes);
    ok(RtlEqualMemory(Buffer, ExpectedPath, ExpectedBytes), "'%S' 0x%lx: wrong path\n", FileName, Size);

    for (Offset = ExpectedBytes; Offset < LARGE_BUFFER_SIZE && Buffer[Offset] == 0; Offset++);
    ok(Offset == ExpectedCleared, "'%S' 0x%lx: cleared up to 0x%lx, expected 0x%lx\n", FileName, Size, Offset, ExpectedCleared);

    for (; Offset < LARGE_BUFFER_SIZE && Buffer[Offset] == FILL_BYTE; Offset++);
    ok(Offset == LARGE_BUFFER_SIZE, "'%S' 0x%lx: written at 0x%lx\n", FileName, Size, Offset);

    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
}

static
VOID
CheckLongestPath(
    _In_ PCWSTR Prefix,
    _In_ PCWSTR Directory,
    _In_ ULONG FullBytes,
    _In_ NTSTATUS ExpectedStatus)
{
    static const ULONG Sizes[] = { 0, 2, 20, 22, 24, 0xFFFA, 0xFFFC, 0xFFFE, LARGE_BUFFER_SIZE };
    const ULONG PrefixChars = (ULONG)wcslen(Prefix);
    const ULONG DirectoryChars = (ULONG)wcslen(Directory);
    const ULONG NameChars = FullBytes / sizeof(WCHAR) - DirectoryChars;
    PWSTR FileName, Buffer;
    ULONG Index, Bytes, ExpectedBytes;
    NTSTATUS Status;

    FileName = RtlAllocateHeap(RtlGetProcessHeap(), 0, (PrefixChars + NameChars + 1) * sizeof(WCHAR));
    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, LARGE_BUFFER_SIZE);
    if (FileName && Buffer)
    {
        RtlCopyMemory(FileName, Prefix, PrefixChars * sizeof(WCHAR));
        for (Index = 0; Index < NameChars; Index++) FileName[PrefixChars + Index] = L'a';
        FileName[PrefixChars + NameChars] = UNICODE_NULL;

        for (Index = 0; Index < _countof(Sizes); Index++)
        {
            ExpectedBytes = 0;
            if (NT_SUCCESS(ExpectedStatus))
            {
                ExpectedBytes = FullBytes;
                if (Sizes[Index] <= FullBytes) ExpectedBytes += sizeof(UNICODE_NULL);
            }

            Bytes = 0xDEADBEEF;
            Status = RtlGetFullPathName_UEx(FileName, Sizes[Index], Buffer, NULL, &Bytes);
            ok(Status == ExpectedStatus, "'%S' 0x%lx, size 0x%lx: status 0x%lx, expected 0x%lx\n",
               Prefix, FullBytes, Sizes[Index], Status, ExpectedStatus);
            ok(Bytes == ExpectedBytes, "'%S' 0x%lx, size 0x%lx: 0x%lx bytes, expected 0x%lx\n",
               Prefix, FullBytes, Sizes[Index], Bytes, ExpectedBytes);
        }
    }
    else
    {
        skip("Out of memory\n");
    }

    if (Buffer) RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    if (FileName) RtlFreeHeap(RtlGetProcessHeap(), 0, FileName);
}

static
VOID
CheckLongestPaths(
    _In_ PCWSTR Prefix,
    _In_ PCWSTR Directory)
{
    CheckLongestPath(Prefix, Directory, 0xFFFA, STATUS_SUCCESS);
    CheckLongestPath(Prefix, Directory, 0xFFFC, STATUS_SUCCESS);
    CheckLongestPath(Prefix, Directory, 0xFFFE, STATUS_OBJECT_NAME_INVALID);
    CheckLongestPath(Prefix, Directory, 0x10000, STATUS_OBJECT_NAME_INVALID);
}

START_TEST(RtlGetFullPathName_UEx)
{
    static const ULONG LargeSizes[] = { 0xFFFE, 0xFFFF, 0x10000, 0x10001, 0x1FFFE, 0x20000 };
    ULONG Index;
    WCHAR Buffer[MAX_PATH], Directory[MAX_PATH];
    WCHAR Variable[] = L"=Q:", Drive[] = L"Q:";
    ULONG Length;
    PWSTR Part = UNTOUCHED_PART;
    ULONG Bytes = 0xDEADBEEF;
    NTSTATUS Status;

    CheckFullPath(L"C:\\dir\\file.txt", sizeof(Buffer), STATUS_SUCCESS, 30, L"C:\\dir\\file.txt", 7);
    CheckFullPath(L"C:\\dir\\file.txt", 32, STATUS_SUCCESS, 30, L"C:\\dir\\file.txt", 7);
    CheckFullPath(L"C:\\dir\\file.txt", 30, STATUS_SUCCESS, 32, NULL, -1);
    CheckFullPath(L"C:\\dir\\file.txt", 10, STATUS_SUCCESS, 32, NULL, -1);
    CheckFullPath(L"C:\\dir\\file.txt", 0, STATUS_SUCCESS, 32, NULL, -1);
    CheckFullPath(L"C:\\a\\b\\..\\c.txt", sizeof(Buffer), STATUS_SUCCESS, 20, L"C:\\a\\c.txt", 5);
    CheckFullPath(L"C:\\dir\\", sizeof(Buffer), STATUS_SUCCESS, 14, L"C:\\dir\\", -1);
    CheckFullPath(L"", sizeof(Buffer), STATUS_OBJECT_NAME_INVALID, 0, NULL, -1);
    CheckFullPath(L"CON", sizeof(Buffer), STATUS_SUCCESS, 14, L"\\\\.\\CON", -1);
    CheckFullPath(L"C:\\dir\\nul", sizeof(Buffer), STATUS_SUCCESS, 14, L"\\\\.\\nul", -1);
    CheckFullPath(L"CON", 8, STATUS_SUCCESS, 16, NULL, -1);
    CheckFullPath(L"\\\\server\\share\\x.txt", sizeof(Buffer), STATUS_SUCCESS, 40, L"\\\\server\\share\\x.txt", 15);
    CheckFullPath(L"\\\\?\\C:\\x.txt", sizeof(Buffer), STATUS_SUCCESS, 24, L"\\\\?\\C:\\x.txt", 7);

    Status = RtlGetFullPathName_UEx(L"C:\\dir\\file.txt", sizeof(Buffer), Buffer, NULL, &Bytes);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Bytes == 30, "%lu bytes\n", Bytes);

    Status = RtlGetFullPathName_UEx(L"C:\\dir\\file.txt", sizeof(Buffer), Buffer, &Part, NULL);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Part == Buffer + 7, "File part %p, expected %p\n", Part, Buffer + 7);

    for (Index = 0; Index < _countof(LargeSizes); Index++)
    {
        CheckLargeSize(L"C:\\dir\\file.txt", LargeSizes[Index], L"C:\\dir\\file.txt");
        CheckLargeSize(L"C:\\a\\b\\..\\c.txt", LargeSizes[Index], L"C:\\a\\c.txt");
        CheckLargeSize(L"CON", LargeSizes[Index], L"\\\\.\\CON");
    }

    Length = GetCurrentDirectoryW(_countof(Directory) - 1, Directory);
    if (Length != 0 && Length < _countof(Directory) - 1)
    {
        if (Directory[Length - 1] != L'\\') wcscat(Directory, L"\\");
        CheckLongestPaths(L"", Directory);

        if (Directory[0] == L'Q')
        {
            Variable[1] = L'P';
            Drive[0] = L'P';
        }
        ok(SetEnvironmentVariableW(Variable, L"C:\\Windows"), "Error %lu\n", GetLastError());
        CheckLongestPaths(Drive, L"C:\\Windows\\");
        SetEnvironmentVariableW(Variable, NULL);
    }
    else
    {
        skip("No usable current directory\n");
    }
}
