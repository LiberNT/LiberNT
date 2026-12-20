/*
 * PROJECT:     LiberNT Windows Overlay Filter utilities
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WOF-backed file and WIM overlay management API
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winioctl.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <ndk/rtlfuncs.h>
#include <wofapi.h>
#include "wofioctl.h"

typedef struct _WOF_BACKING_BUFFER
{
    WOF_EXTERNAL_INFO Wof;
    union
    {
        WIM_PROVIDER_EXTERNAL_INFO Wim;
        FILE_PROVIDER_EXTERNAL_INFO_V1 File;
    };
} WOF_BACKING_BUFFER, *PWOF_BACKING_BUFFER;

#define WOF_OVERLAY_BUFFER_START 4096
#define WOF_OVERLAY_BUFFER_MAXIMUM (16 * 1024 * 1024)

static
HRESULT
WofHresultFromLastError(VOID)
{
    return HRESULT_FROM_WIN32(GetLastError());
}

static
HRESULT
WofOpenVolume(
    _In_ PCWSTR VolumeName,
    _Out_ PHANDLE VolumeHandle)
{
    WCHAR MountPoint[MAX_PATH];
    WCHAR Volume[MAX_PATH];
    SIZE_T Length;

    *VolumeHandle = INVALID_HANDLE_VALUE;
    if (!VolumeName)
        return E_INVALIDARG;
    if (!GetVolumePathNameW(VolumeName, MountPoint, ARRAYSIZE(MountPoint)) ||
        !GetVolumeNameForVolumeMountPointW(MountPoint, Volume, ARRAYSIZE(Volume)))
    {
        return WofHresultFromLastError();
    }

    Length = wcslen(Volume);
    ASSERT(Length > 0);
    ASSERT(Volume[Length - 1] == L'\\');
    Volume[Length - 1] = UNICODE_NULL;

    *VolumeHandle = CreateFileW(Volume,
                                GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL,
                                OPEN_EXISTING,
                                0,
                                NULL);
    if (*VolumeHandle == INVALID_HANDLE_VALUE)
        return WofHresultFromLastError();
    return S_OK;
}

static
HRESULT
WofOverlayControl(
    _In_ PCWSTR VolumeName,
    _In_ DWORD ControlCode,
    _In_ LARGE_INTEGER DataSourceId)
{
    struct
    {
        WOF_EXTERNAL_INFO Wof;
        LARGE_INTEGER DataSourceId;
    } Input;
    HANDLE Volume;
    DWORD Bytes;
    HRESULT hr;

    C_ASSERT(sizeof(WIM_PROVIDER_REMOVE_OVERLAY_INPUT) == sizeof(LARGE_INTEGER));
    C_ASSERT(sizeof(WIM_PROVIDER_SUSPEND_OVERLAY_INPUT) == sizeof(LARGE_INTEGER));

    hr = WofOpenVolume(VolumeName, &Volume);
    if (FAILED(hr))
        return hr;

    Input.Wof.Version = WOF_CURRENT_VERSION;
    Input.Wof.Provider = WOF_PROVIDER_WIM;
    Input.DataSourceId = DataSourceId;
    if (!DeviceIoControl(Volume, ControlCode, &Input, sizeof(Input), NULL, 0, &Bytes, NULL))
        hr = WofHresultFromLastError();
    CloseHandle(Volume);
    return hr;
}

BOOL
WINAPI
WofShouldCompressBinaries(
    _In_ LPCWSTR Volume,
    _Out_ PULONG Algorithm)
{
    UNREFERENCED_PARAMETER(Volume);

    /* TODO: report the Compact OS state of the volume once LiberNT has a WOF file provider */
    *Algorithm = FILE_PROVIDER_COMPRESSION_XPRESS4K;
    return FALSE;
}

HRESULT
WINAPI
WofGetDriverVersion(
    _In_ HANDLE FileOrVolumeHandle,
    _In_ ULONG Provider,
    _Out_ PULONG WofVersion)
{
    WOF_EXTERNAL_INFO Input;
    WOF_VERSION_INFO Output;
    DWORD Bytes;

    Input.Version = WOF_CURRENT_VERSION;
    Input.Provider = Provider;
    if (!DeviceIoControl(FileOrVolumeHandle,
                         FSCTL_GET_WOF_VERSION,
                         &Input,
                         sizeof(Input),
                         &Output,
                         sizeof(Output),
                         &Bytes,
                         NULL))
    {
        return WofHresultFromLastError();
    }

    ASSERT(Bytes == sizeof(Output));
    *WofVersion = Output.WofVersion;
    return S_OK;
}

HRESULT
WINAPI
WofSetFileDataLocation(
    _In_ HANDLE FileHandle,
    _In_ ULONG Provider,
    _In_ PVOID ExternalFileInfo,
    _In_ ULONG Length)
{
    WOF_BACKING_BUFFER Input;
    DWORD InputLength;
    DWORD Bytes;

    if (!ExternalFileInfo)
        return E_INVALIDARG;

    ZeroMemory(&Input, sizeof(Input));
    Input.Wof.Version = WOF_CURRENT_VERSION;
    Input.Wof.Provider = Provider;
    switch (Provider)
    {
        case WOF_PROVIDER_FILE:
        {
            PWOF_FILE_COMPRESSION_INFO_V1 Info = ExternalFileInfo;

            if (Length != sizeof(WOF_FILE_COMPRESSION_INFO_V0) &&
                Length != sizeof(WOF_FILE_COMPRESSION_INFO_V1))
            {
                return E_INVALIDARG;
            }
            Input.File.Version = FILE_PROVIDER_CURRENT_VERSION;
            Input.File.Algorithm = Info->Algorithm;
            if (Length == sizeof(WOF_FILE_COMPRESSION_INFO_V1))
                Input.File.Flags = Info->Flags;
            InputLength = FIELD_OFFSET(WOF_BACKING_BUFFER, File) + sizeof(Input.File);
            break;
        }

        case WOF_PROVIDER_WIM:
        {
            PWIM_EXTERNAL_FILE_INFO Info = ExternalFileInfo;

            if (Length != sizeof(WIM_EXTERNAL_FILE_INFO))
                return E_INVALIDARG;
            Input.Wim.Version = WIM_PROVIDER_CURRENT_VERSION;
            Input.Wim.Flags = Info->Flags;
            Input.Wim.DataSourceId = Info->DataSourceId;
            CopyMemory(Input.Wim.ResourceHash, Info->ResourceHash, sizeof(Input.Wim.ResourceHash));
            InputLength = FIELD_OFFSET(WOF_BACKING_BUFFER, Wim) + sizeof(Input.Wim);
            break;
        }

        default:
            return E_INVALIDARG;
    }

    ASSERT(InputLength <= sizeof(Input));
    if (!DeviceIoControl(FileHandle, FSCTL_SET_EXTERNAL_BACKING, &Input, InputLength, NULL, 0, &Bytes, NULL))
        return WofHresultFromLastError();
    return S_OK;
}

HRESULT
WINAPI
WofIsExternalFile(
    _In_ LPCWSTR FilePath,
    _Out_opt_ PBOOL IsExternalFile,
    _Out_opt_ PULONG Provider,
    _Out_opt_ PVOID ExternalFileInfo,
    _Inout_opt_ PULONG BufferLength)
{
    WOF_BACKING_BUFFER Backing;
    union
    {
        WOF_FILE_COMPRESSION_INFO_V1 File;
        WIM_EXTERNAL_FILE_INFO Wim;
    } Info;
    ULONG InfoLength;
    HANDLE File;
    DWORD Bytes;
    DWORD Error;
    BOOL Result;

    if (!FilePath || (ExternalFileInfo && !BufferLength))
        return E_INVALIDARG;

    File = CreateFileW(FilePath,
                       FILE_READ_ATTRIBUTES,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL,
                       OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS,
                       NULL);
    if (File == INVALID_HANDLE_VALUE)
        return WofHresultFromLastError();

    Result = DeviceIoControl(File, FSCTL_GET_EXTERNAL_BACKING, NULL, 0, &Backing, sizeof(Backing), &Bytes, NULL);
    Error = GetLastError();
    CloseHandle(File);

    if (!Result)
    {
        if (Error != ERROR_OBJECT_NOT_EXTERNALLY_BACKED)
            return HRESULT_FROM_WIN32(Error);
        if (IsExternalFile)
            *IsExternalFile = FALSE;
        if (Provider)
            *Provider = 0;
        return S_OK;
    }

    if (Bytes < sizeof(Backing.Wof))
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

    ZeroMemory(&Info, sizeof(Info));
    switch (Backing.Wof.Provider)
    {
        case WOF_PROVIDER_FILE:
            if (Bytes < FIELD_OFFSET(WOF_BACKING_BUFFER, File) + sizeof(Backing.File))
                return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            Info.File.Algorithm = Backing.File.Algorithm;
            Info.File.Flags = Backing.File.Flags;
            InfoLength = sizeof(Info.File);
            break;

        case WOF_PROVIDER_WIM:
            if (Bytes < FIELD_OFFSET(WOF_BACKING_BUFFER, Wim) + sizeof(Backing.Wim))
                return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            Info.Wim.DataSourceId = Backing.Wim.DataSourceId;
            CopyMemory(Info.Wim.ResourceHash, Backing.Wim.ResourceHash, sizeof(Info.Wim.ResourceHash));
            Info.Wim.Flags = Backing.Wim.Flags;
            InfoLength = sizeof(Info.Wim);
            break;

        default:
            InfoLength = 0;
            break;
    }

    if (IsExternalFile)
        *IsExternalFile = TRUE;
    if (Provider)
        *Provider = Backing.Wof.Provider;
    if (BufferLength)
    {
        if (ExternalFileInfo && *BufferLength >= InfoLength)
            CopyMemory(ExternalFileInfo, &Info, InfoLength);
        *BufferLength = InfoLength;
    }
    return S_OK;
}

HRESULT
WINAPI
WofEnumEntries(
    _In_ PCWSTR VolumeName,
    _In_ ULONG Provider,
    _In_ WofEnumEntryProc EnumProc,
    _In_opt_ PVOID UserData)
{
    WOF_EXTERNAL_INFO Input;
    PUCHAR Buffer = NULL;
    DWORD BufferSize;
    DWORD Bytes = 0;
    DWORD Offset;
    HANDLE Volume;
    HRESULT hr;

    if (Provider != WOF_PROVIDER_WIM || !EnumProc)
        return E_INVALIDARG;

    hr = WofOpenVolume(VolumeName, &Volume);
    if (FAILED(hr))
        return hr;

    Input.Version = WOF_CURRENT_VERSION;
    Input.Provider = WOF_PROVIDER_WIM;
    for (BufferSize = WOF_OVERLAY_BUFFER_START; ; BufferSize *= 2)
    {
        DWORD Error;

        Buffer = HeapAlloc(GetProcessHeap(), 0, BufferSize);
        if (!Buffer)
        {
            hr = E_OUTOFMEMORY;
            break;
        }
        if (DeviceIoControl(Volume, FSCTL_ENUM_OVERLAY, &Input, sizeof(Input), Buffer, BufferSize, &Bytes, NULL))
            break;
        Error = GetLastError();
        HeapFree(GetProcessHeap(), 0, Buffer);
        Buffer = NULL;
        if ((Error != ERROR_INSUFFICIENT_BUFFER && Error != ERROR_MORE_DATA) ||
            BufferSize >= WOF_OVERLAY_BUFFER_MAXIMUM)
        {
            hr = HRESULT_FROM_WIN32(Error);
            break;
        }
    }
    CloseHandle(Volume);
    if (FAILED(hr))
        return hr;

    ASSERT(Bytes <= BufferSize);
    for (Offset = 0; Bytes != 0 && Offset <= Bytes - sizeof(WIM_PROVIDER_OVERLAY_ENTRY); )
    {
        PWIM_PROVIDER_OVERLAY_ENTRY Overlay = (PWIM_PROVIDER_OVERLAY_ENTRY)(Buffer + Offset);
        WIM_ENTRY_INFO Entry;

        if (Overlay->WimFileNameOffset < sizeof(*Overlay) ||
            Overlay->WimFileNameOffset >= Bytes - Offset)
        {
            hr = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            break;
        }

        Entry.WimEntryInfoSize = sizeof(Entry);
        Entry.WimType = Overlay->WimType;
        Entry.DataSourceId = Overlay->DataSourceId;
        Entry.WimGuid = Overlay->WimGuid;
        Entry.WimPath = (PCWSTR)((PUCHAR)Overlay + Overlay->WimFileNameOffset);
        Entry.WimIndex = Overlay->WimIndex;
        Entry.Flags = Overlay->Flags;
        if (!EnumProc(&Entry, UserData) || !Overlay->NextEntryOffset)
            break;
        if (Overlay->NextEntryOffset > Bytes - Offset)
        {
            hr = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            break;
        }
        Offset += Overlay->NextEntryOffset;
    }

    HeapFree(GetProcessHeap(), 0, Buffer);
    return hr;
}

HRESULT
WINAPI
WofWimAddEntry(
    _In_ PCWSTR VolumeName,
    _In_ PCWSTR WimPath,
    _In_ DWORD WimType,
    _In_ DWORD WimIndex,
    _Out_ PLARGE_INTEGER DataSourceId)
{
    UNREFERENCED_PARAMETER(VolumeName);
    UNREFERENCED_PARAMETER(WimPath);
    UNREFERENCED_PARAMETER(WimType);
    UNREFERENCED_PARAMETER(WimIndex);
    UNREFERENCED_PARAMETER(DataSourceId);

    /* TODO: FSCTL_ADD_OVERLAY; the form of the WIM path it expects is undocumented (INFO_NEEDED) */
    return E_NOTIMPL;
}

HRESULT
WINAPI
WofWimUpdateEntry(
    _In_ PCWSTR VolumeName,
    _In_ LARGE_INTEGER DataSourceId,
    _In_ PCWSTR NewWimPath)
{
    UNREFERENCED_PARAMETER(VolumeName);
    UNREFERENCED_PARAMETER(DataSourceId);
    UNREFERENCED_PARAMETER(NewWimPath);

    /* TODO: FSCTL_UPDATE_OVERLAY; the form of the WIM path it expects is undocumented (INFO_NEEDED) */
    return E_NOTIMPL;
}

HRESULT
WINAPI
WofWimSuspendEntry(
    _In_ PCWSTR VolumeName,
    _In_ LARGE_INTEGER DataSourceId)
{
    return WofOverlayControl(VolumeName, FSCTL_SUSPEND_OVERLAY, DataSourceId);
}

HRESULT
WINAPI
WofWimRemoveEntry(
    _In_ PCWSTR VolumeName,
    _In_ LARGE_INTEGER DataSourceId)
{
    return WofOverlayControl(VolumeName, FSCTL_REMOVE_OVERLAY, DataSourceId);
}

HRESULT
WINAPI
WofWimEnumFiles(
    _In_ PCWSTR VolumeName,
    _In_ LARGE_INTEGER DataSourceId,
    _In_ WofEnumFilesProc EnumProc,
    _In_opt_ PVOID UserData)
{
    UNREFERENCED_PARAMETER(VolumeName);
    UNREFERENCED_PARAMETER(DataSourceId);
    UNREFERENCED_PARAMETER(EnumProc);
    UNREFERENCED_PARAMETER(UserData);

    /* TODO: walk FSCTL_ENUM_EXTERNAL_BACKING for the files of this WIM data source */
    return E_NOTIMPL;
}

HRESULT
WINAPI
WofFileEnumFiles(
    _In_ PCWSTR VolumeName,
    _In_ ULONG Algorithm,
    _In_ WofEnumFilesProc EnumProc,
    _In_opt_ PVOID UserData)
{
    UNREFERENCED_PARAMETER(VolumeName);
    UNREFERENCED_PARAMETER(Algorithm);
    UNREFERENCED_PARAMETER(EnumProc);
    UNREFERENCED_PARAMETER(UserData);

    /* TODO: walk FSCTL_ENUM_EXTERNAL_BACKING for the files the file provider compressed */
    return E_NOTIMPL;
}
