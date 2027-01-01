/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test LdrVerifyImageMatchesChecksum
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ok_named(Name, Value, Expected) do { \
    ULONG Value_ = (ULONG)(Value); \
    ok(Value_ == (ULONG)(Expected), "%s: %s is 0x%lx, expected 0x%lx\n", Name, #Value, Value_, (ULONG)(Expected)); \
} while (0)

static ULONG Imports;
static WCHAR Path[MAX_PATH];

static
USHORT
Sum(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    ULONG Result = 0, Offset;

    for (Offset = 0; Offset < Length; Offset++)
    {
        Result += (Offset & 1) ? Data[Offset] << 8 : Data[Offset];
        Result = (Result & 0xFFFF) + (Result >> 16);
    }
    return (USHORT)Result;
}

static
VOID
NTAPI
CountImport(
    _In_ PVOID Context,
    _In_ PCHAR Name)
{
    ok_ptr(Context, &Imports);
    ok(Name != NULL && Name[0] != ANSI_NULL, "No name\n");
    Imports++;
}

static
VOID
NTAPI
FailImport(
    _In_ PVOID Context,
    _In_ PCHAR Name)
{
    RaiseException(0xE0000001, 0, 0, NULL);
}

static
HANDLE
WriteImage(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    HANDLE File;
    DWORD Written;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Could not create the file, error %lu\n", GetLastError());
    WriteFile(File, Data, Length, &Written, NULL);
    CloseHandle(File);

    File = CreateFileW(Path, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Could not open the file, error %lu\n", GetLastError());
    return File;
}

START_TEST(LdrVerifyImageMatchesChecksum)
{
    static const struct
    {
        PCSTR Name;
        ULONG Trim;
        ULONG Add;
        BOOLEAN Clear;
        BOOLEAN BadSignature;
        BOOLEAN BadByte;
        NTSTATUS Status;
    } Files[] =
    {
        { "matching", 0, 0, FALSE, FALSE, FALSE, STATUS_SUCCESS },
        { "no checksum", 0, 0, TRUE, FALSE, FALSE, STATUS_SUCCESS },
        { "odd length", 1, 0, FALSE, FALSE, FALSE, STATUS_SUCCESS },
        { "one too high", 0, 1, FALSE, FALSE, FALSE, STATUS_IMAGE_CHECKSUM_MISMATCH },
        { "high half differs", 0, 0x10000, FALSE, FALSE, FALSE, STATUS_IMAGE_CHECKSUM_MISMATCH },
        { "changed byte", 0, 0, FALSE, FALSE, TRUE, STATUS_IMAGE_CHECKSUM_MISMATCH },
        { "no image", 0, 0, FALSE, TRUE, FALSE, STATUS_INVALID_IMAGE_FORMAT },
        { "no image and no checksum", 0, 0, TRUE, TRUE, FALSE, STATUS_INVALID_IMAGE_FORMAT },
    };
    PIMAGE_NT_HEADERS Headers;
    WCHAR Source[MAX_PATH];
    USHORT Characteristics;
    ULONG Index, Length;
    PUCHAR Data;
    HANDLE File;
    DWORD Read;

    GetSystemDirectoryW(Source, _countof(Source));
    wcscat(Source, L"\\version.dll");
    GetTempPathW(_countof(Path), Path);
    wcscat(Path, L"lntcksum.bin");

    File = CreateFileW(Source, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Could not open the source, error %lu\n", GetLastError());
    Length = GetFileSize(File, NULL);
    Data = HeapAlloc(GetProcessHeap(), 0, Length);
    ok(ReadFile(File, Data, Length, &Read, NULL) && Read == Length, "Could not read the source\n");
    Headers = (PIMAGE_NT_HEADERS)(Data + ((PIMAGE_DOS_HEADER)Data)->e_lfanew);

    Characteristics = 0x7777;
    ok_ntstatus(LdrVerifyImageMatchesChecksum(File, NULL, NULL, &Characteristics), STATUS_SUCCESS);
    ok_hex(Characteristics, Headers->FileHeader.Characteristics);

    Characteristics = 0x7777;
    Imports = 0;
    ok_ntstatus(LdrVerifyImageMatchesChecksum(File, CountImport, &Imports, &Characteristics), STATUS_SUCCESS);
    ok_hex(Characteristics, Headers->FileHeader.Characteristics);
    ok(Imports != 0, "No import was reported\n");

    Characteristics = 0x7777;
    ok_ntstatus(LdrVerifyImageMatchesChecksum(File, FailImport, NULL, &Characteristics), STATUS_IMAGE_CHECKSUM_MISMATCH);
    ok_hex(Characteristics, 0x7777);
    CloseHandle(File);

    File = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok_ntstatus(LdrVerifyImageMatchesChecksum(File, NULL, NULL, &Characteristics), STATUS_ACCESS_DENIED);
    CloseHandle(File);

    for (Index = 0; Index < _countof(Files); Index++)
    {
        ULONG FileLength = Length - Files[Index].Trim;

        Headers->Signature = Files[Index].BadSignature ? 0 : IMAGE_NT_SIGNATURE;
        Headers->OptionalHeader.CheckSum = 0;
        if (!Files[Index].Clear)
            Headers->OptionalHeader.CheckSum = Sum(Data, FileLength) + FileLength + Files[Index].Add;
        if (Files[Index].BadByte)
            Data[0x400] ^= 1;

        File = WriteImage(Data, FileLength);
        Characteristics = 0x7777;
        ok_named(Files[Index].Name, LdrVerifyImageMatchesChecksum(File, NULL, NULL, &Characteristics), Files[Index].Status);
        ok_named(Files[Index].Name, Characteristics, NT_SUCCESS(Files[Index].Status) ? Headers->FileHeader.Characteristics : 0x7777);
        ok_named(Files[Index].Name, LdrVerifyImageMatchesChecksum((HANDLE)((ULONG_PTR)File | 1), NULL, NULL, NULL), STATUS_SUCCESS);
        CloseHandle(File);

        if (Files[Index].BadByte)
            Data[0x400] ^= 1;
    }

    DeleteFileW(Path);
    HeapFree(GetProcessHeap(), 0, Data);
}
