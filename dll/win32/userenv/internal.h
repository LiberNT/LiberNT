/*
 *  ReactOS kernel
 *  Copyright (C) 2004 ReactOS Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */
/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/userenv/internal.h
 * PURPOSE:         internal stuff
 * PROGRAMMER:      Eric Kohl
 * COPYRIGHT:       Copyright 2026 LiberNT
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
