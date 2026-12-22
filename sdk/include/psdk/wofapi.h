/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows Overlay Filter (WOF) user-mode API
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef WOFAPI_H
#define WOFAPI_H

#ifdef __cplusplus
extern "C" {
#endif

BOOL WINAPI WofShouldCompressBinaries(_In_ LPCWSTR Volume, _Out_ PULONG Algorithm);
HRESULT WINAPI WofGetDriverVersion(_In_ HANDLE FileOrVolumeHandle, _In_ ULONG Provider, _Out_ PULONG WofVersion);
HRESULT WINAPI WofSetFileDataLocation(_In_ HANDLE FileHandle, _In_ ULONG Provider, _In_ PVOID ExternalFileInfo, _In_ ULONG Length);
HRESULT WINAPI WofIsExternalFile(_In_ LPCWSTR FilePath, _Out_opt_ PBOOL IsExternalFile, _Out_opt_ PULONG Provider, _Out_opt_ PVOID ExternalFileInfo, _Inout_opt_ PULONG BufferLength);

typedef BOOL (CALLBACK *WofEnumEntryProc)(_In_ const PVOID EntryInfo, _In_opt_ PVOID UserData);
typedef BOOL (CALLBACK *WofEnumFilesProc)(_In_ PCWSTR FilePath, _In_ PVOID ExternalFileInfo, _In_opt_ PVOID UserData);

HRESULT WINAPI WofEnumEntries(_In_ PCWSTR VolumeName, _In_ ULONG Provider, _In_ WofEnumEntryProc EnumProc, _In_opt_ PVOID UserData);

#define WOF_PROVIDER_WIM 0x00000001
#define WOF_PROVIDER_FILE 0x00000002

#define WIM_PROVIDER_HASH_SIZE 20

#define WIM_BOOT_OS_WIM 0x00000001
#define WIM_BOOT_NOT_OS_WIM 0x00000000

#define WIM_ENTRY_FLAG_NOT_ACTIVE 0x00000001
#define WIM_ENTRY_FLAG_SUSPENDED 0x00000002

#define WIM_EXTERNAL_FILE_INFO_FLAG_NOT_ACTIVE WIM_ENTRY_FLAG_NOT_ACTIVE
#define WIM_EXTERNAL_FILE_INFO_FLAG_SUSPENDED WIM_ENTRY_FLAG_SUSPENDED

typedef struct _WIM_ENTRY_INFO
{
    DWORD WimEntryInfoSize;
    DWORD WimType;
    LARGE_INTEGER DataSourceId;
    GUID WimGuid;
    PCWSTR WimPath;
    DWORD WimIndex;
    DWORD Flags;
} WIM_ENTRY_INFO, *PWIM_ENTRY_INFO;

typedef struct _WIM_EXTERNAL_FILE_INFO
{
    LARGE_INTEGER DataSourceId;
    UCHAR ResourceHash[WIM_PROVIDER_HASH_SIZE];
    ULONG Flags;
} WIM_EXTERNAL_FILE_INFO, *PWIM_EXTERNAL_FILE_INFO;

HRESULT WINAPI WofWimAddEntry(_In_ PCWSTR VolumeName, _In_ PCWSTR WimPath, _In_ DWORD WimType, _In_ DWORD WimIndex, _Out_ PLARGE_INTEGER DataSourceId);
HRESULT WINAPI WofWimEnumFiles(_In_ PCWSTR VolumeName, _In_ LARGE_INTEGER DataSourceId, _In_ WofEnumFilesProc EnumProc, _In_opt_ PVOID UserData);
HRESULT WINAPI WofWimSuspendEntry(_In_ PCWSTR VolumeName, _In_ LARGE_INTEGER DataSourceId);
HRESULT WINAPI WofWimRemoveEntry(_In_ PCWSTR VolumeName, _In_ LARGE_INTEGER DataSourceId);
HRESULT WINAPI WofWimUpdateEntry(_In_ PCWSTR VolumeName, _In_ LARGE_INTEGER DataSourceId, _In_ PCWSTR NewWimPath);

#define FILE_PROVIDER_COMPRESSION_XPRESS4K 0x00000000
#define FILE_PROVIDER_COMPRESSION_LZX 0x00000001
#define FILE_PROVIDER_COMPRESSION_XPRESS8K 0x00000002
#define FILE_PROVIDER_COMPRESSION_XPRESS16K 0x00000003

typedef struct _WOF_FILE_COMPRESSION_INFO_V0
{
    ULONG Algorithm;
} WOF_FILE_COMPRESSION_INFO_V0, *PWOF_FILE_COMPRESSION_INFO_V0;

typedef struct _WOF_FILE_COMPRESSION_INFO_V1
{
    ULONG Algorithm;
    ULONG Flags;
} WOF_FILE_COMPRESSION_INFO_V1, *PWOF_FILE_COMPRESSION_INFO_V1;

typedef WOF_FILE_COMPRESSION_INFO_V1 WOF_FILE_COMPRESSION_INFO;
typedef PWOF_FILE_COMPRESSION_INFO_V1 PWOF_FILE_COMPRESSION_INFO;

HRESULT WINAPI WofFileEnumFiles(_In_ PCWSTR VolumeName, _In_ ULONG Algorithm, _In_ WofEnumFilesProc EnumProc, _In_opt_ PVOID UserData);

#ifdef __cplusplus
}
#endif

#endif /* WOFAPI_H */
