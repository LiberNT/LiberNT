/*
 * PROJECT:     LiberNT package index
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Layout of the package index in the registry and the calls that read it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define APPX_INDEX_ROOT L"SOFTWARE\\LiberNT\\AppModel"
#define APPX_INDEX_PACKAGES APPX_INDEX_ROOT L"\\Packages"
#define APPX_INDEX_USERS APPX_INDEX_ROOT L"\\Users"

#define APPX_VALUE_STATE L"State"
#define APPX_VALUE_PATH L"Path"
#define APPX_VALUE_PUBLISHER L"Publisher"
#define APPX_VALUE_DISPLAY_NAME L"DisplayName"
#define APPX_VALUE_PUBLISHER_DISPLAY_NAME L"PublisherDisplayName"
#define APPX_VALUE_DESCRIPTION L"Description"
#define APPX_VALUE_LOGO L"Logo"
#define APPX_VALUE_MANIFEST_HASH L"ManifestHash"
/* Only the packages whose files the service extracted, and deletes with their last user, have this value */
#define APPX_VALUE_BLOCK_MAP_HASH L"BlockMapHash"
#define APPX_VALUE_INSTALL_TIME L"InstallTime"

#define APPX_KEY_APPLICATIONS L"Applications"
#define APPX_VALUE_EXECUTABLE L"Executable"
#define APPX_VALUE_ENTRY_POINT L"EntryPoint"

#define APPX_STATE_PENDING 1
#define APPX_STATE_READY 2
/* Was ready, and its files are complete for as long as its folder keeps its name */
#define APPX_STATE_REMOVING 3

#define APPX_FULL_NAME_SIZE 128
#define APPX_FAMILY_NAME_SIZE 65
/* Long enough for a full name and for the text of any SID */
#define APPX_INDEX_NAME_SIZE 192
#define APPX_PATH_SIZE 32768
#define APPX_BLOCK_MAP_HASH_SIZE 32

typedef struct _APPX_NAME_LIST
{
    ULONG Count;
    ULONG Capacity;
    WCHAR Names[ANYSIZE_ARRAY][APPX_INDEX_NAME_SIZE];
} APPX_NAME_LIST, *PAPPX_NAME_LIST;

VOID AppxIndexFree(_In_opt_ PVOID Memory);

LONG AppxIndexListKeys(_In_ PCWSTR Path, _Outptr_ PAPPX_NAME_LIST *List);
LONG AppxIndexListUser(_In_ PCWSTR Sid, _Outptr_ PAPPX_NAME_LIST *List);
LONG AppxIndexCurrentUser(_Out_writes_(APPX_INDEX_NAME_SIZE) PWSTR Sid);
BOOL AppxIndexHasUser(_In_ PCWSTR Sid, _In_ PCWSTR FullName);
LONG AppxIndexReadString(_In_ PCWSTR FullName, _In_ PCWSTR Value, _Outptr_ PWSTR *Data);
LONG AppxIndexReadApplication(_In_ PCWSTR FullName, _In_ PCWSTR Id, _In_ PCWSTR Value, _Outptr_ PWSTR *Data);
LONG AppxIndexReadBlockMapHash(_In_ PCWSTR FullName, _Out_writes_(APPX_BLOCK_MAP_HASH_SIZE) PBYTE Hash);
LONG AppxIndexReadInstallTime(_In_ PCWSTR Sid, _In_ PCWSTR FullName, _Out_ PULONGLONG Time);
DWORD AppxIndexReadState(_In_ PCWSTR Root, _In_opt_ PCWSTR Sid, _In_ PCWSTR FullName);

DWORD AppxFinalPath(_In_ HANDLE File, _Out_writes_(APPX_PATH_SIZE) PWSTR Path);

ULONGLONG AppxNameVersion(_In_ PCWSTR FullName);
BOOL AppxNameFamily(_In_ PCWSTR FullName, _Out_writes_(APPX_FAMILY_NAME_SIZE) PWSTR Family);
BOOL AppxNameSameSlot(_In_ PCWSTR First, _In_ PCWSTR Second);

#ifdef __cplusplus
}
#endif
