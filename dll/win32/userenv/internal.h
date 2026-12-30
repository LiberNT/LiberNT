/*
 * PROJECT:     LiberNT User Environment
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Functions and data that the source files share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

extern HINSTANCE hInstance;
extern SID_IDENTIFIER_AUTHORITY LocalSystemAuthority;

/* directory.c */
BOOL
CopyDirectory(
    _In_ LPCWSTR lpDestinationPath,
    _In_ LPCWSTR lpSourcePath,
    _In_ BOOL bKeepExisting);

BOOL
CreateDirectoryPath(
    _In_ LPCWSTR lpPathName,
    _In_opt_ LPSECURITY_ATTRIBUTES lpSecurityAttributes);

BOOL
RemoveDirectoryPath(
    _In_ LPCWSTR lpPathName);

/* gpolicy.c */
VOID
InitializeGPNotifications(VOID);

VOID
UninitializeGPNotifications(VOID);

/* misc.c */
PWSTR
AppendBackslash(
    _Inout_ PWSTR Path);

PSECURITY_DESCRIPTOR
CreateDefaultSecurityDescriptor(VOID);

VOID
__cdecl
ReportError(
    _In_ DWORD dwFlags,
    _In_ PCWSTR Format,
    ...);

/* profile.c */
BOOL
AppendSystemPostfix(
    _Inout_ LPWSTR lpName,
    _In_ DWORD dwMaxLength);

/* registry.c */
BOOL
CreateUserHive(
    _In_ LPCWSTR lpKeyName,
    _In_ LPCWSTR lpProfilePath);

/* setup.c */
BOOL
UpdateUsersShellFolderSettings(
    _In_ LPCWSTR lpUserProfilePath,
    _In_ HKEY hUserKey);

/* sid.c */
BOOL
GetUserSidStringFromToken(
    _In_ HANDLE hToken,
    _Out_ PUNICODE_STRING SidString);

/* userpath.c */
BOOL
AppendUserPath(
    _Inout_ PWSTR *Environment,
    _In_ LPWSTR lpName,
    _In_ LPWSTR lpValue,
    _In_ BOOL bExpand);
