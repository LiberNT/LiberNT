/*
 * PROJECT:     ReactOS Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NT6+ Firmware API
 * COPYRIGHT:   Copyright 2023-2024 Ratin Gao <ratin@knsoft.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

#define SMBIOS_TYPE_MEMORY_DEVICE 17
#define SMBIOS_TYPE_END           127

/* Two bytes that need not be aligned */
#define READ_USHORT(Address) ((USHORT)((Address)[0] | ((Address)[1] << 8)))

static DWORD
BasepFirmwareTables(SYSTEM_FIRMWARE_TABLE_ACTION Action, DWORD Provider, DWORD Table, PVOID Buffer, DWORD Size)
{
    const ULONG Header = FIELD_OFFSET(SYSTEM_FIRMWARE_TABLE_INFORMATION, TableBuffer);
    PSYSTEM_FIRMWARE_TABLE_INFORMATION Information;
    ULONG Returned;
    DWORD Length;
    NTSTATUS Status;

    if (Size > MAXULONG - Header)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    Information = RtlAllocateHeap(RtlGetProcessHeap(), 0, max(Header + Size, sizeof(*Information)));
    if (!Information)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }

    Information->ProviderSignature = Provider;
    Information->Action = Action;
    Information->TableID = Table;
    Information->TableBufferLength = Size;
    Status = NtQuerySystemInformation(SystemFirmwareTableInformation, Information, Header + Size, &Returned);
    Length = (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL) ? Information->TableBufferLength : 0;

    if (NT_SUCCESS(Status) && Buffer)
    {
        ASSERT(Length <= Size);
        _SEH2_TRY
        {
            RtlCopyMemory(Buffer, Information->TableBuffer, Length);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    RtlFreeHeap(RtlGetProcessHeap(), 0, Information);
    BaseSetLastNTError(Status);
    return Length;
}

UINT
WINAPI
EnumSystemFirmwareTables(DWORD FirmwareTableProviderSignature, PVOID pFirmwareTableBuffer, DWORD BufferSize)
{
    return BasepFirmwareTables(SystemFirmwareTable_Enumerate, FirmwareTableProviderSignature, 0,
                               pFirmwareTableBuffer, BufferSize);
}

UINT
WINAPI
GetSystemFirmwareTable(DWORD FirmwareTableProviderSignature, DWORD FirmwareTableID,
                       PVOID pFirmwareTableBuffer, DWORD BufferSize)
{
    return BasepFirmwareTables(SystemFirmwareTable_Get, FirmwareTableProviderSignature, FirmwareTableID,
                               pFirmwareTableBuffer, BufferSize);
}

static BOOLEAN
BasepMemoryDeviceSize(const UCHAR *Entry, PULONGLONG Kilobytes)
{
    USHORT Size;
    ULONG Extended;

    if (Entry[1] < 0x0e)
        return FALSE;
    Size = READ_USHORT(Entry + 0x0c);
    if (Size == 0xffff)
        return FALSE;
    if (Size == 0x7fff)
    {
        if (Entry[1] < 0x20)
            return FALSE;
        Extended = READ_USHORT(Entry + 0x1c) | ((ULONG)READ_USHORT(Entry + 0x1e) << 16);
        if (Extended & 0x80000000)
            return FALSE;
        *Kilobytes = (ULONGLONG)Extended * 1024;
    }
    else if (Size & 0x8000)
    {
        *Kilobytes = Size & 0x7fff;
    }
    else
    {
        *Kilobytes = (ULONGLONG)Size * 1024;
    }
    return TRUE;
}

static BOOLEAN
BasepSumMemoryDevices(const UCHAR *Entry, const UCHAR *End, PULONGLONG Kilobytes)
{
    const UCHAR *Strings;
    ULONGLONG Device;

    *Kilobytes = 0;
    while (Entry < End)
    {
        if (End - Entry < 4 || Entry[1] < 4 || Entry[1] > End - Entry)
            return FALSE;
        for (Strings = Entry + Entry[1]; End - Strings >= 2 && (Strings[0] || Strings[1]); Strings++);
        if (End - Strings < 2)
            return FALSE;
        if (Entry[0] == SMBIOS_TYPE_END)
            break;
        if (Entry[0] == SMBIOS_TYPE_MEMORY_DEVICE)
        {
            if (!BasepMemoryDeviceSize(Entry, &Device) || Device > MAXULONGLONG - *Kilobytes)
                return FALSE;
            *Kilobytes += Device;
        }
        Entry = Strings + 2;
    }
    return *Kilobytes != 0;
}

BOOL
WINAPI
GetPhysicallyInstalledSystemMemory(PULONGLONG TotalMemoryInKilobytes)
{
    const DWORD Header = 8;
    MEMORYSTATUSEX Memory = { sizeof(Memory) };
    ULONGLONG Kilobytes;
    DWORD Size, Returned, TableSize, Error = ERROR_INVALID_DATA;
    PUCHAR Buffer;

    if (!TotalMemoryInKilobytes)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Size = GetSystemFirmwareTable('RSMB', 0, NULL, 0);
    if (!Size)
        return FALSE;
    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (!Buffer)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    Returned = GetSystemFirmwareTable('RSMB', 0, Buffer, Size);
    if (!Returned)
    {
        Error = GetLastError();
    }
    else if (Returned <= Size && Returned >= Header)
    {
        RtlCopyMemory(&TableSize, Buffer + 4, sizeof(TableSize));
        if (TableSize <= Returned - Header &&
            BasepSumMemoryDevices(Buffer + Header, Buffer + Header + TableSize, &Kilobytes))
        {
            if (!GlobalMemoryStatusEx(&Memory))
                Error = GetLastError();
            else if (Kilobytes >= Memory.ullTotalPhys / 1024)
                Error = ERROR_SUCCESS;
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);

    if (Error)
    {
        SetLastError(Error);
        return FALSE;
    }
    *TotalMemoryInKilobytes = Kilobytes;
    return TRUE;
}

static BOOL
BasepFirmwareName(PCWSTR Name, PCWSTR Guid, PUNICODE_STRING NameString, LPGUID Vendor)
{
    UNICODE_STRING GuidString;
    NTSTATUS Status;

    if (!Name || !Guid)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    RtlInitUnicodeString(&GuidString, Guid);
    Status = RtlGUIDFromString(&GuidString, Vendor);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    RtlInitUnicodeString(NameString, Name);
    return TRUE;
}

_Success_(return > 0)
DWORD
WINAPI
GetFirmwareEnvironmentVariableExW(LPCWSTR lpName, LPCWSTR lpGuid, PVOID pBuffer, DWORD nSize, PDWORD pdwAttribubutes)
{
    UNICODE_STRING Name;
    ULONG Length = nSize;
    NTSTATUS Status;
    GUID Vendor;

    if (!BasepFirmwareName(lpName, lpGuid, &Name, &Vendor))
        return 0;
    Status = NtQuerySystemEnvironmentValueEx(&Name, &Vendor, pBuffer, &Length, pdwAttribubutes);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return 0;
    }
    return Length;
}

DWORD
WINAPI
GetFirmwareEnvironmentVariableW(LPCWSTR lpName, LPCWSTR lpGuid, PVOID pBuffer, DWORD nSize)
{
    return GetFirmwareEnvironmentVariableExW(lpName, lpGuid, pBuffer, nSize, NULL);
}

BOOL
WINAPI
SetFirmwareEnvironmentVariableExW(LPCWSTR lpName, LPCWSTR lpGuid, PVOID pValue, DWORD nSize, DWORD dwAttributes)
{
    UNICODE_STRING Name;
    NTSTATUS Status;
    GUID Vendor;

    if (!BasepFirmwareName(lpName, lpGuid, &Name, &Vendor))
        return FALSE;
    Status = NtSetSystemEnvironmentValueEx(&Name, &Vendor, pValue, nSize, dwAttributes);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
SetFirmwareEnvironmentVariableW(LPCWSTR lpName, LPCWSTR lpGuid, PVOID pValue, DWORD nSize)
{
    return SetFirmwareEnvironmentVariableExW(lpName, lpGuid, pValue, nSize,
                                             VARIABLE_ATTRIBUTE_NON_VOLATILE |
                                             VARIABLE_ATTRIBUTE_BOOTSERVICE_ACCESS |
                                             VARIABLE_ATTRIBUTE_RUNTIME_ACCESS);
}

static BOOL
BasepFirmwareNamesToUnicode(LPCSTR Name, LPCSTR Guid, PUNICODE_STRING NameW, PUNICODE_STRING GuidW)
{
    NTSTATUS Status;

    if (!Name || !Guid)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!RtlCreateUnicodeStringFromAsciiz(NameW, Name))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Status = RtlCreateUnicodeStringFromAsciiz(GuidW, Guid) ? STATUS_SUCCESS : STATUS_NO_MEMORY;
    if (!NT_SUCCESS(Status))
    {
        RtlFreeUnicodeString(NameW);
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

_Success_(return > 0)
DWORD
WINAPI
GetFirmwareEnvironmentVariableExA(LPCSTR lpName, LPCSTR lpGuid, PVOID pBuffer, DWORD nSize, PDWORD pdwAttribubutes)
{
    UNICODE_STRING Name, Guid;
    DWORD Length;

    if (!BasepFirmwareNamesToUnicode(lpName, lpGuid, &Name, &Guid))
        return 0;
    Length = GetFirmwareEnvironmentVariableExW(Name.Buffer, Guid.Buffer, pBuffer, nSize, pdwAttribubutes);
    RtlFreeUnicodeString(&Name);
    RtlFreeUnicodeString(&Guid);
    return Length;
}

DWORD
WINAPI
GetFirmwareEnvironmentVariableA(LPCSTR lpName, LPCSTR lpGuid, PVOID pBuffer, DWORD nSize)
{
    return GetFirmwareEnvironmentVariableExA(lpName, lpGuid, pBuffer, nSize, NULL);
}

BOOL
WINAPI
SetFirmwareEnvironmentVariableExA(LPCSTR lpName, LPCSTR lpGuid, PVOID pValue, DWORD nSize, DWORD dwAttributes)
{
    UNICODE_STRING Name, Guid;
    BOOL Result;

    if (!BasepFirmwareNamesToUnicode(lpName, lpGuid, &Name, &Guid))
        return FALSE;
    Result = SetFirmwareEnvironmentVariableExW(Name.Buffer, Guid.Buffer, pValue, nSize, dwAttributes);
    RtlFreeUnicodeString(&Name);
    RtlFreeUnicodeString(&Guid);
    return Result;
}

BOOL
WINAPI
SetFirmwareEnvironmentVariableA(LPCSTR lpName, LPCSTR lpGuid, PVOID pValue, DWORD nSize)
{
    return SetFirmwareEnvironmentVariableExA(lpName, lpGuid, pValue, nSize,
                                             VARIABLE_ATTRIBUTE_NON_VOLATILE |
                                             VARIABLE_ATTRIBUTE_BOOTSERVICE_ACCESS |
                                             VARIABLE_ATTRIBUTE_RUNTIME_ACCESS);
}

BOOL
WINAPI
GetFirmwareType(PFIRMWARE_TYPE FirmwareType)
{
    SYSTEM_BOOT_ENVIRONMENT_INFORMATION Environment;
    NTSTATUS Status;

    if (!FirmwareType)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = NtQuerySystemInformation(SystemBootEnvironmentInformation, &Environment, sizeof(Environment), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    *FirmwareType = Environment.FirmwareType;
    return TRUE;
}
