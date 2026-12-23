/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A network folder is reachable before a window shows it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

/* Whether a path can keep its caller waiting for another computer. It asks nothing but the local list of drives. */
static __inline BOOL
LntIsSlowPath(PCWSTR Path)
{
    static const WCHAR Redirector[] = L"\\Device\\LanmanRedirector\\";
    WCHAR Drive[] = { Path[0], L':', 0 }, Target[MAX_PATH];

    if (PathIsUNCW(Path))
        return TRUE;
    return Path[0] && Path[1] == L':' && QueryDosDeviceW(Drive, Target, _countof(Target)) &&
           !_wcsnicmp(Target, Redirector, _countof(Redirector) - 1);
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
