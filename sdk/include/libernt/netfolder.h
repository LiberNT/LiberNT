/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A network folder is reachable before a window shows it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

/* Whether a path can keep its caller waiting for another computer. It asks nothing but the local list of drives, where a
 * letter can stand for a folder of another letter. */
static __inline BOOL
LntIsSlowPath(PCWSTR Path)
{
    static const PCWSTR Networks[] = { L"\\Device\\LanmanRedirector\\", L"\\Device\\nfs41_driver\\", L"\\??\\UNC\\" };
    WCHAR Drive[] = { Path[0], L':', 0 }, Target[MAX_PATH];
    UINT Letters, i;

    if (PathIsUNCW(Path))
        return TRUE;
    if (!Path[0] || Path[1] != L':')
        return FALSE;
    for (Letters = 0; Letters < 26; Letters++)
    {
        if (!QueryDosDeviceW(Drive, Target, sizeof(Target) / sizeof(Target[0])))
            return GetLastError() == ERROR_INSUFFICIENT_BUFFER;
        for (i = 0; i < sizeof(Networks) / sizeof(Networks[0]); i++)
        {
            if (!_wcsnicmp(Target, Networks[i], wcslen(Networks[i])))
                return TRUE;
        }
        if (_wcsnicmp(Target, L"\\??\\", 4) || !Target[4] || Target[5] != L':')
            return FALSE;
        Drive[0] = Target[4];
    }
    return FALSE;
}

/* The same for a path that is about to be opened: a link on the way can lead to another computer. No link is followed. */
static __inline BOOL
LntMayLeaveComputer(PCWSTR Path)
{
    WCHAR Part[MAX_PATH];
    DWORD Attributes;
    UINT i;

    if (LntIsSlowPath(Path))
        return TRUE;
    if (!Path[0] || Path[1] != L':' || Path[2] != L'\\')
        return FALSE;
    for (i = 0; i < 3; i++)
        Part[i] = Path[i];
    for (;; i++)
    {
        if (i == sizeof(Part) / sizeof(Part[0]))
            return TRUE;
        Part[i] = 0;
        if (i > 3 && (!Path[i] || Path[i] == L'\\'))
        {
            Attributes = GetFileAttributesW(Part);
            if (Attributes == INVALID_FILE_ATTRIBUTES)
                return FALSE;
            if (Attributes & FILE_ATTRIBUTE_REPARSE_POINT)
                return TRUE;
        }
        if (!Path[i])
            return FALSE;
        Part[i] = Path[i];
    }
}

/* For a caller that cannot wait: a file of another computer counts as there, and whoever opens it finds out. */
static __inline BOOL
LntPathMayExist(PCWSTR Path)
{
    return LntIsSlowPath(Path) || GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

#define LNT_CONNECT_NETWORK_FOLDER_ENTRY "LntConnectNetworkFolder"

/* Asks for an account where the server wants one and tells the user of any other error. A path that is not on the
 * network is none of its business: NO_ERROR. ERROR_CANCELLED when the user gave up. */
EXTERN_C DWORD WINAPI LntConnectNetworkFolder(HWND Owner, PCWSTR Path);
typedef DWORD (WINAPI *PLNT_CONNECT_NETWORK_FOLDER)(HWND Owner, PCWSTR Path);

#define LNT_REACH_NETWORK_FOLDER_ENTRY "LntReachNetworkFolder"

/* The owner for a logon window, or NULL where nobody waits for the folder any more */
typedef HWND (WINAPI *PLNT_NETWORK_OWNER)(PVOID Context);

/* The same for a server, a share or a folder, but every error is the caller's to show. Meant for a thread that can wait. */
EXTERN_C DWORD WINAPI LntReachNetworkFolder(PCWSTR Path, PLNT_NETWORK_OWNER GetOwner, PVOID Context);
typedef DWORD (WINAPI *PLNT_REACH_NETWORK_FOLDER)(PCWSTR Path, PLNT_NETWORK_OWNER GetOwner, PVOID Context);
