/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Create a directory junction for the Remote Desktop server tests
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <winioctl.h>
#include <ndk/umtypes.h>
#include <ndk/iotypes.h>

BOOL
RdpTestCreateJunction(PCWSTR Directory, PCWSTR NtTarget)
{
    UCHAR Buffer[FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) + 2 * MAX_PATH * sizeof(WCHAR)];
    PREPARSE_DATA_BUFFER Reparse = (PREPARSE_DATA_BUFFER)Buffer;
    USHORT TargetLength = (USHORT)(wcslen(NtTarget) * sizeof(WCHAR));
    DWORD Returned;
    HANDLE Handle;
    BOOL Set;

    if (TargetLength > MAX_PATH * sizeof(WCHAR) || !CreateDirectoryW(Directory, NULL))
        return FALSE;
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
