/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare the extended kernel module list with the image files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
BOOL
ReadHeaders(
    _In_ PCSTR ModulePath,
    _Out_ PIMAGE_NT_HEADERS64 Headers)
{
    static const CHAR Root[] = "\\SystemRoot\\";
    CHAR Path[MAX_PATH + 256];
    IMAGE_DOS_HEADER Dos;
    HANDLE File;
    DWORD Read;
    BOOL Found;

    if (_strnicmp(ModulePath, Root, sizeof(Root) - 1) != 0)
        return FALSE;
    GetWindowsDirectoryA(Path, MAX_PATH);
    lstrcatA(Path, "\\");
#ifndef _WIN64
    if (_strnicmp(ModulePath + sizeof(Root) - 1, "system32\\", 9) == 0)
    {
        lstrcatA(Path, "Sysnative\\");
        lstrcatA(Path, ModulePath + sizeof(Root) - 1 + 9);
    }
    else
#endif
    lstrcatA(Path, ModulePath + sizeof(Root) - 1);

    File = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Found = ReadFile(File, &Dos, sizeof(Dos), &Read, NULL) && Read == sizeof(Dos) &&
            SetFilePointer(File, Dos.e_lfanew, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
            ReadFile(File, Headers, sizeof(*Headers), &Read, NULL) && Read == sizeof(*Headers) &&
            Headers->Signature == IMAGE_NT_SIGNATURE &&
            Headers->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    CloseHandle(File);
    return Found;
}

START_TEST(SystemModuleInfoEx)
{
    PRTL_PROCESS_MODULE_INFORMATION_EX Info;
    IMAGE_NT_HEADERS64 Headers;
    PUCHAR Buffer;
    ULONG Size = 0, Compared = 0, Count, Index;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemModuleInformationEx, NULL, 0, &Size);
    ok_ntstatus(Status, STATUS_INFO_LENGTH_MISMATCH);
    Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (Buffer == NULL)
    {
        skip("No memory\n");
        return;
    }
    Status = NtQuerySystemInformation(SystemModuleInformationEx, Buffer, Size, &Size);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Count = NT_SUCCESS(Status) ? Size / sizeof(*Info) : 0;
    Info = (PRTL_PROCESS_MODULE_INFORMATION_EX)Buffer;

    for (Index = 0; Index < Count; Index++, Info++)
    {
        PCSTR Name = (PCSTR)Info->BaseInfo.FullPathName;

        if (!ReadHeaders(Name, &Headers))
            continue;
        Compared++;
        ok(Info->TimeDateStamp == 0, "%s: time stamp %08lx\n", Name, Info->TimeDateStamp);
        ok(Info->ImageCheckSum == Headers.OptionalHeader.CheckSum, "%s: checksum %08lx, file %08lx\n",
           Name, Info->ImageCheckSum, Headers.OptionalHeader.CheckSum);
        ok(Info->DefaultBase == NULL, "%s: default base %p\n", Name, Info->DefaultBase);
    }
    ok(Compared > 10, "Only %lu of %lu modules compared\n", Compared, Count);
    trace("%lu of %lu modules compared\n", Compared, Count);
    HeapFree(GetProcessHeap(), 0, Buffer);
}
