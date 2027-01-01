/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Integer file handles and counted file transfers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

C_ASSERT(sizeof(HFILE) == sizeof(LONG));

HFILE
WINAPI
_lcreat(LPCSTR Path, INT Attributes)
{
    HANDLE File;

    File = CreateFileA(Path,
                       GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL,
                       CREATE_ALWAYS,
                       Attributes & FILE_ATTRIBUTE_VALID_FLAGS,
                       NULL);
    return HandleToLong(File);
}

HFILE
WINAPI
_lopen(LPCSTR Path, INT Mode)
{
    DWORD Access, Share;

    switch (Mode & (OF_WRITE | OF_READWRITE))
    {
        case OF_READ:
            Access = GENERIC_READ;
            break;
        case OF_WRITE:
            Access = GENERIC_WRITE;
            break;
        default:
            Access = GENERIC_READ | GENERIC_WRITE;
            break;
    }

    switch (Mode & (OF_SHARE_EXCLUSIVE | OF_SHARE_DENY_WRITE | OF_SHARE_DENY_NONE))
    {
        case OF_SHARE_EXCLUSIVE:
            Share = 0;
            break;
        case OF_SHARE_DENY_WRITE:
            Share = FILE_SHARE_READ;
            break;
        case OF_SHARE_DENY_READ:
            Share = FILE_SHARE_WRITE;
            break;
        default:
            Share = FILE_SHARE_READ | FILE_SHARE_WRITE;
            break;
    }

    /* OF_CREATE belongs to OpenFile. Windows always opens an existing file here. */
    return HandleToLong(CreateFileA(Path, Access, Share, NULL, OPEN_EXISTING, 0, NULL));
}

HFILE
WINAPI
_lclose(HFILE File)
{
    return CloseHandle(LongToHandle(File)) ? 0 : HFILE_ERROR;
}

LONG
WINAPI
_llseek(HFILE File, LONG Offset, INT Origin)
{
    return (LONG)SetFilePointer(LongToHandle(File), Offset, NULL, Origin);
}

LONG
WINAPI
_hread(HFILE File, LPVOID Buffer, LONG Count)
{
    DWORD Done;

    if (!ReadFile(LongToHandle(File), Buffer, Count, &Done, NULL))
        return HFILE_ERROR;
    return (LONG)Done;
}

LONG
WINAPI
_hwrite(HFILE File, LPCCH Buffer, LONG Count)
{
    HANDLE Handle = LongToHandle(File);
    DWORD Done;

    if (!Count)
        return SetEndOfFile(Handle) ? 0 : HFILE_ERROR;
    if (!WriteFile(Handle, Buffer, Count, &Done, NULL))
        return HFILE_ERROR;
    return (LONG)Done;
}
