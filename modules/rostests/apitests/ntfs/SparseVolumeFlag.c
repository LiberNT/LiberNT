/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An NTFS volume that takes sparse files reports FILE_SUPPORTS_SPARSE_FILES
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <winioctl.h>
#include <strsafe.h>

static BOOL
TakesSparseFile(PCWSTR Root)
{
    WCHAR File[MAX_PATH];
    HANDLE Handle = INVALID_HANDLE_VALUE;
    DWORD Returned;
    UINT Try;
    BOOL Sparse;

    for (Try = 0; Try < 100 && Handle == INVALID_HANDLE_VALUE; Try++)
    {
        StringCchPrintfW(File, ARRAYSIZE(File), L"%ssparseflag-%lu-%u.bin", Root, GetCurrentProcessId(), Try);
        Handle = CreateFileW(File, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (Handle == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
            return FALSE;
    }
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Sparse = DeviceIoControl(Handle, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Returned, NULL);
    CloseHandle(Handle);
    return Sparse;
}

START_TEST(SparseVolumeFlag)
{
    WCHAR Root[] = L"A:\\", FileSystem[MAX_PATH + 1];
    DWORD Drives = GetLogicalDrives(), Flags;
    int Volumes = 0;

    for (; Root[0] <= L'Z'; Root[0]++)
    {
        if (!(Drives & (1 << (Root[0] - L'A'))) || GetDriveTypeW(Root) != DRIVE_FIXED)
            continue;
        Flags = 0;
        if (!GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, FileSystem, ARRAYSIZE(FileSystem)) ||
            wcscmp(FileSystem, L"NTFS") != 0)
            continue;
        trace("%ls flags 0x%08lx\n", Root, Flags);
        if (!TakesSparseFile(Root))
            continue;
        ok((Flags & FILE_SUPPORTS_SPARSE_FILES) != 0, "%ls takes sparse files but reports flags 0x%08lx\n", Root, Flags);
        Volumes++;
    }
    if (Volumes == 0)
        skip("No NTFS volume takes a sparse file\n");
}
