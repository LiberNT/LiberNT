/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared helpers for the UNC (network share) API tests
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#ifndef _UNC_APITEST_SHARE_H_
#define _UNC_APITEST_SHARE_H_

#include <strsafe.h>
#include <winreg.h>
#include <winnetwk.h>

/*
 * The test share is selected with the APITEST_UNC_SHARE environment variable:
 * a UNC root such as \\server\share, without a trailing backslash. Nothing is
 * compiled in, so the same binary runs unchanged against whatever share host
 * the machine can reach. The share must be reachable with the credentials of
 * the test account (the account's saved credentials or the system's SMB client
 * configuration) and contain these entries:
 *
 *   hello.txt           39 bytes
 *   with spaces.txt     any size
 *   random-1m.bin       1048576 bytes
 *   sub\note.txt
 *   sub\empty-dir\      an empty directory
 *
 * The tests that write create apitest-unc-*.tmp files in the share root and
 * remove them again; they skip when the share is read-only.
 * APITEST_UNC_USER names an account whose password the test does not know; it
 * is used for the logon failure path only.
 * LNT_SMB_USER and LNT_SMB_PASSWORD name the test account. Without them the
 * tests use whatever the system signs in with.
 */

#define UNC_SHARE_ENV          L"APITEST_UNC_SHARE"
#define UNC_USER_ENV           L"APITEST_UNC_USER"
#define UNC_SCRATCH_PREFIX     L"apitest-unc-"
#define UNC_HELLO_SIZE         39
#define UNC_RANDOM_1M_SIZE     1048576
#define UNC_SIZE_UNKNOWN       ((DWORD)-1)

/* Returns the share root without a trailing backslash, or FALSE when unset */
static inline
BOOL
UncShareRoot(
    _Out_writes_(Count) LPWSTR Buffer,
    _In_ DWORD Count)
{
    DWORD Length;

    if (!GetEnvironmentVariableW(UNC_SHARE_ENV, Buffer, Count) || Buffer[0] == 0)
        return FALSE;

    Length = (DWORD)wcslen(Buffer);
    while (Length > 3 && Buffer[Length - 1] == L'\\')
    {
        Length--;
        Buffer[Length] = 0;
    }

    /* The root must be \\server\share: two leading backslashes and one more */
    if (Buffer[0] != L'\\' || Buffer[1] != L'\\' || wcsrchr(Buffer + 2, L'\\') == NULL)
        return FALSE;

    return TRUE;
}

/* Copies the server part (\\server) of the share root into Buffer */
static inline
BOOL
UncServer(
    _Out_writes_(Count) LPWSTR Buffer,
    _In_ DWORD Count)
{
    LPWSTR Separator;

    if (!UncShareRoot(Buffer, Count))
        return FALSE;

    Separator = wcsrchr(Buffer + 2, L'\\');
    if (Separator == NULL)
        return FALSE;
    *Separator = 0;
    return TRUE;
}

/* Builds root\Relative */
static inline
BOOL
UncJoin(
    _Out_writes_(Count) LPWSTR Buffer,
    _In_ DWORD Count,
    _In_ LPCWSTR Relative)
{
    HRESULT Result;

    if (!UncShareRoot(Buffer, Count))
        return FALSE;

    Result = StringCchCatW(Buffer, Count, L"\\");
    if (SUCCEEDED(Result))
        Result = StringCchCatW(Buffer, Count, Relative);
    return SUCCEEDED(Result);
}

/* Builds root\<unique scratch name>; the name is unique to this call */
static inline
BOOL
UncScratchPath(
    _Out_writes_(Count) LPWSTR Buffer,
    _In_ DWORD Count,
    _In_ LPCWSTR Tag)
{
    WCHAR Root[MAX_PATH];
    HRESULT Result;

    if (!UncShareRoot(Root, _countof(Root)))
        return FALSE;

    Result = StringCchPrintfW(Buffer, Count, L"%s\\%s%s-%lu-%lu.tmp", Root, UNC_SCRATCH_PREFIX, Tag,
                              (DWORD)GetCurrentProcessId(), (DWORD)GetTickCount());
    return SUCCEEDED(Result);
}

/* Whether the share accepts writes: creates and removes one scratch file */
static inline
BOOL
UncShareIsWritable(
    _In_z_ LPCWSTR Root)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    HRESULT Result;

    Result = StringCchPrintfW(Path, _countof(Path), L"%s\\%s%s-%lu-%lu.tmp", Root, UNC_SCRATCH_PREFIX, L"probe",
                              (DWORD)GetCurrentProcessId(), (DWORD)GetTickCount());
    if (FAILED(Result))
        return FALSE;

    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    CloseHandle(File);
    DeleteFileW(Path);
    return TRUE;
}

/* Call once at the start of every UNC test; prints the skip line when unset */
static inline
BOOL
UncHaveShare(
    _Out_writes_(Count) LPWSTR Root,
    _In_ DWORD Count)
{
    if (!UncShareRoot(Root, Count))
    {
        skip("Set APITEST_UNC_SHARE to a share root such as \\\\server\\share to run this test\n");
        return FALSE;
    }
    return TRUE;
}

/* Signs in and holds it until UncSignOut: a client drops a sign-in that nothing uses */
static inline
BOOL
UncSignIn(
    _In_z_ LPCWSTR Root)
{
    WCHAR User[128], Password[128];
    NETRESOURCEW Resource = { 0 };
    DWORD Error;

    if (!GetEnvironmentVariableW(L"LNT_SMB_USER", User, _countof(User)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_PASSWORD", Password, _countof(Password)))
    {
        return FALSE;
    }
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpRemoteName = (LPWSTR)Root;
    Error = WNetAddConnection2W(&Resource, Password, User, CONNECT_TEMPORARY);
    ok(Error == NO_ERROR, "The sign-in to %ls failed: %lu\n", Root, Error);
    return Error == NO_ERROR;
}

static inline
VOID
UncSignOut(
    _In_z_ LPCWSTR Root)
{
    DWORD Error = WNetCancelConnection2W(Root, 0, FALSE);

    ok(Error == NO_ERROR, "The sign-out from %ls failed: %lu\n", Root, Error);
}

/* A letter that no drive has and that no drive is remembered with, or 0 */
static inline
WCHAR
UncFreeLetter(VOID)
{
    DWORD Drives = GetLogicalDrives();
    WCHAR Letter, Key[] = L"Network\\?";
    HKEY Network;

    for (Letter = L'Z'; Letter > L'D'; Letter--)
    {
        Key[8] = Letter;
        if (Drives & (1u << (Letter - L'A')))
            continue;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, Key, 0, KEY_READ, &Network) != ERROR_SUCCESS)
            return Letter;
        RegCloseKey(Network);
    }
    return UNICODE_NULL;
}

#endif /* _UNC_APITEST_SHARE_H_ */
