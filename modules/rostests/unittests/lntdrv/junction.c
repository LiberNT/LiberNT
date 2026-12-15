/*
 * PROJECT:     LiberNT Driver Installer - Unit-tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create a directory junction for the download folder tests
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <winioctl.h>
#include <strsafe.h>
#include <ndk/umtypes.h>
#include <ndk/iotypes.h>

BOOL
LntdrvTestCreateJunction(PCWSTR Directory, PCWSTR DosTarget)
{
    UCHAR Buffer[FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) + 2 * MAX_PATH * sizeof(WCHAR)];
    PREPARSE_DATA_BUFFER Reparse = (PREPARSE_DATA_BUFFER)Buffer;
    WCHAR NtTarget[MAX_PATH];
    USHORT TargetLength;
    DWORD Returned;
    HANDLE Handle;
    BOOL Set;

    if (FAILED(StringCchPrintfW(NtTarget, ARRAYSIZE(NtTarget), L"\\??\\%s", DosTarget)) ||
        !CreateDirectoryW(Directory, NULL))
    {
        return FALSE;
    }
    TargetLength = (USHORT)(wcslen(NtTarget) * sizeof(WCHAR));
    Handle = CreateFileW(Directory, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    ZeroMemory(Buffer, sizeof(Buffer));
    Reparse->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    Reparse->MountPointReparseBuffer.SubstituteNameLength = TargetLength;
    Reparse->MountPointReparseBuffer.PrintNameOffset = TargetLength + sizeof(WCHAR);
    CopyMemory(Reparse->MountPointReparseBuffer.PathBuffer, NtTarget, TargetLength);
    Reparse->ReparseDataLength = (USHORT)(FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) -
                                          FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) +
                                          TargetLength + 2 * sizeof(WCHAR));
    Set = DeviceIoControl(Handle, FSCTL_SET_REPARSE_POINT, Reparse,
                          FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) + Reparse->ReparseDataLength,
                          NULL, 0, &Returned, NULL);
    CloseHandle(Handle);
    return Set;
}
