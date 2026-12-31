/*
 *  ReactOS kernel
 *  Copyright (C) 2003 ReactOS Team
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
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 * Copyright 2026 LiberNT
 */

#include <k32.h>
#include <windns.h>

#define NDEBUG
#include <debug.h>

#define CONTROL_KEY L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\ComputerName\\"
#define SERVICES_KEY L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"

static const UNICODE_STRING BasepActiveNameKey = RTL_CONSTANT_STRING(CONTROL_KEY L"ActiveComputerName");
static const UNICODE_STRING BasepPendingNameKey = RTL_CONSTANT_STRING(CONTROL_KEY L"ComputerName");
static const UNICODE_STRING BasepTcpipKey = RTL_CONSTANT_STRING(SERVICES_KEY L"Tcpip\\Parameters");
static const UNICODE_STRING BasepDnscacheKey = RTL_CONSTANT_STRING(SERVICES_KEY L"Dnscache\\Parameters");

static const UNICODE_STRING BasepComputerNameValue = RTL_CONSTANT_STRING(L"ComputerName");
static const UNICODE_STRING BasepHostnameValue = RTL_CONSTANT_STRING(L"Hostname");
static const UNICODE_STRING BasepDomainValue = RTL_CONSTANT_STRING(L"Domain");
static const UNICODE_STRING BasepNewHostnameValue = RTL_CONSTANT_STRING(L"NV Hostname");
static const UNICODE_STRING BasepNewDomainValue = RTL_CONSTANT_STRING(L"NV Domain");
static const UNICODE_STRING BasepAlternateValue = RTL_CONSTANT_STRING(L"AlternateComputerNames");

typedef enum _COMPUTER_NAME_TYPE
{
    PrimaryComputerName,
    AlternateComputerNames,
    AllComputerNames,
    ComputerNameTypeMax
} COMPUTER_NAME_TYPE;

/* Reads a string value; List is allocated and always ends with two NULs, Length counts neither */
static NTSTATUS
BasepReadNameValue(
    _In_ PCUNICODE_STRING KeyName,
    _In_ PCUNICODE_STRING ValueName,
    _In_ ULONG Type,
    _Outptr_ PWSTR *List,
    _Out_ PULONG Length)
{
    OBJECT_ATTRIBUTES Attributes = RTL_CONSTANT_OBJECT_ATTRIBUTES((PUNICODE_STRING)KeyName, OBJ_CASE_INSENSITIVE);
    PKEY_VALUE_PARTIAL_INFORMATION Value = NULL;
    ULONG Size = 0, Allocated = 0;
    NTSTATUS Status;
    HANDLE Key;

    *List = NULL;
    *Length = 0;
    Status = NtOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;

    do
    {
        if (Value)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Value);
        Allocated = max(Size, FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data[64 * sizeof(WCHAR)]));
        Value = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Allocated + 2 * sizeof(WCHAR));
        if (!Value)
        {
            NtClose(Key);
            return STATUS_NO_MEMORY;
        }
        Status = NtQueryValueKey(Key, (PUNICODE_STRING)ValueName, KeyValuePartialInformation, Value, Allocated, &Size);
    } while (Status == STATUS_BUFFER_OVERFLOW && Size > Allocated);
    NtClose(Key);

    if (NT_SUCCESS(Status) && Value->Type != Type)
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (!NT_SUCCESS(Status))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Value);
        return Status;
    }

    ASSERT(FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Value->DataLength <= Allocated);
    *Length = Value->DataLength / sizeof(WCHAR);
    RtlMoveMemory(Value, Value->Data, *Length * sizeof(WCHAR));
    *List = (PWSTR)Value;
    (*List)[*Length] = UNICODE_NULL;
    (*List)[*Length + 1] = UNICODE_NULL;
    if (Type == REG_SZ)
        *Length = (ULONG)wcslen(*List);
    return STATUS_SUCCESS;
}

static NTSTATUS
BasepWriteNameValue(
    _In_ PCUNICODE_STRING KeyName,
    _In_ PCUNICODE_STRING ValueName,
    _In_ ULONG Type,
    _In_reads_(Length) PCWSTR Data,
    _In_ ULONG Length)
{
    OBJECT_ATTRIBUTES Attributes = RTL_CONSTANT_OBJECT_ATTRIBUTES((PUNICODE_STRING)KeyName, OBJ_CASE_INSENSITIVE);
    NTSTATUS Status;
    HANDLE Key;

    Status = NtCreateKey(&Key, KEY_SET_VALUE, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtSetValueKey(Key, (PUNICODE_STRING)ValueName, 0, Type, (PVOID)Data, Length * sizeof(WCHAR));
    if (NT_SUCCESS(Status))
        NtFlushKey(Key);
    NtClose(Key);
    return Status;
}

static BOOL
BasepNameResult(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/* Runs a wide name function for an ANSI caller */
static BOOL
BasepGetAnsiName(
    _In_ BOOL (*Get)(ULONG_PTR Context, PWSTR Buffer, PDWORD Size),
    _In_ ULONG_PTR Context,
    _Out_writes_opt_(*Size) PSTR Buffer,
    _Inout_ PDWORD Size,
    _In_ DWORD TooSmall)
{
    DWORD Length = 0, Error;
    UNICODE_STRING Wide;
    ANSI_STRING Narrow;
    BOOL Result = FALSE;
    PWSTR Name;
    ULONG Needed;

    if (!Get(Context, NULL, &Length) && GetLastError() != TooSmall)
        return FALSE;
    Name = RtlAllocateHeap(RtlGetProcessHeap(), 0, (Length + 1) * sizeof(WCHAR));
    if (!Name)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (Get(Context, Name, &Length))
    {
        Error = GetLastError();
        RtlInitUnicodeString(&Wide, Name);
        Needed = RtlUnicodeStringToAnsiSize(&Wide);
        if (Needed > *Size || !Buffer)
        {
            *Size = Needed;
            Error = TooSmall;
        }
        else
        {
            RtlInitEmptyAnsiString(&Narrow, Buffer, (USHORT)min(*Size, MAXUSHORT));
            Result = NT_SUCCESS(RtlUnicodeStringToAnsiString(&Narrow, &Wide, FALSE));
            ASSERT(Result);
            *Size = Needed - 1;
        }
        SetLastError(Error);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Result;
}

/* Copies a name out with the size contract the name functions share */
static BOOL
BasepReturnName(
    _In_reads_(Length) PCWSTR Name,
    _In_ ULONG Length,
    _In_ ULONG Needed,
    _In_ BOOLEAN ClearSmallBuffer,
    _Out_writes_opt_(*Size) PWSTR Buffer,
    _Inout_ PDWORD Size)
{
    ASSERT(Needed > Length);
    if (*Size < Needed)
    {
        if (ClearSmallBuffer && *Size)
            Buffer[0] = UNICODE_NULL;
        *Size = Needed;
        SetLastError(ERROR_MORE_DATA);
        return FALSE;
    }
    RtlCopyMemory(Buffer, Name, Length * sizeof(WCHAR));
    Buffer[Length] = UNICODE_NULL;
    *Size = Length;
    return TRUE;
}

/* A cluster resource gives its programs the name of the cluster node in the environment */
static PWSTR
BasepReadClusterName(
    _In_ COMPUTER_NAME_FORMAT Format)
{
    static const PCWSTR Variables[] =
    {
        L"_CLUSTER_NETWORK_NAME_", L"_CLUSTER_NETWORK_HOSTNAME_", L"_CLUSTER_NETWORK_DOMAIN_", L"_CLUSTER_NETWORK_FQDN_"
    };
    PWSTR Name;
    DWORD Length;

    if (Format >= RTL_NUMBER_OF(Variables))
        return NULL;
    Length = GetEnvironmentVariableW(Variables[Format], NULL, 0);
    if (!Length)
        return NULL;
    Name = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Length * sizeof(WCHAR));
    if (Name && GetEnvironmentVariableW(Variables[Format], Name, Length) >= Length)
        Name[0] = UNICODE_NULL;
    return Name;
}

static NTSTATUS
BasepReadName(
    _In_ ULONG Format,
    _Inout_ PBOOLEAN Cluster,
    _Outptr_ PWSTR *Name,
    _Out_ PULONG Length)
{
    static const struct
    {
        PCUNICODE_STRING Key, Value;
    } Values[] =
    {
        { &BasepActiveNameKey, &BasepComputerNameValue },
        { &BasepTcpipKey, &BasepHostnameValue },
        { &BasepTcpipKey, &BasepDomainValue },
    };

    ASSERT(Format < RTL_NUMBER_OF(Values));
    if (*Cluster)
    {
        *Name = BasepReadClusterName(Format);
        if (*Name)
        {
            *Length = (ULONG)wcslen(*Name);
            return STATUS_SUCCESS;
        }
        *Cluster = FALSE;
    }
    return BasepReadNameValue(Values[Format].Key, Values[Format].Value, REG_SZ, Name, Length);
}

static BOOL
BasepGetFullName(
    _In_ BOOLEAN Cluster,
    _Out_writes_opt_(*Size) PWSTR Buffer,
    _Inout_ PDWORD Size)
{
    BOOLEAN DomainCluster = Cluster;
    ULONG HostLength, DomainLength, Length;
    PWSTR Host, Domain;
    BOOL Result = FALSE;
    NTSTATUS Status;

    Status = BasepReadName(ComputerNameDnsHostname, &Cluster, &Host, &HostLength);
    if (!NT_SUCCESS(Status))
    {
        *Size = 0;
        return BasepNameResult(Status);
    }

    /* The host and its dot are left in a buffer that has no room for the domain */
    if (*Size)
        Buffer[0] = UNICODE_NULL;
    if (*Size > HostLength)
    {
        RtlCopyMemory(Buffer, Host, HostLength * sizeof(WCHAR));
        Buffer[HostLength] = L'.';
    }
    if (*Size > HostLength + 1)
        Buffer[HostLength + 1] = UNICODE_NULL;
    RtlFreeHeap(RtlGetProcessHeap(), 0, Host);

    Status = BasepReadName(ComputerNameDnsDomain, &DomainCluster, &Domain, &DomainLength);
    if (!NT_SUCCESS(Status))
    {
        *Size = 0;
        return BasepNameResult(Status);
    }

    /* The dot of an empty domain is dropped but still counts in the size asked for */
    Length = HostLength + 1 + DomainLength;
    if (*Size <= Length)
    {
        *Size = Length + 1;
        SetLastError(ERROR_MORE_DATA);
    }
    else
    {
        RtlCopyMemory(&Buffer[HostLength + 1], Domain, DomainLength * sizeof(WCHAR));
        Buffer[Length] = UNICODE_NULL;
        if (!DomainLength)
            Buffer[HostLength] = UNICODE_NULL;
        *Size = DomainLength ? Length : HostLength;
        Result = TRUE;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Domain);
    return Result;
}

BOOL
WINAPI
GetComputerNameExW(COMPUTER_NAME_FORMAT NameType, LPWSTR lpBuffer, LPDWORD nSize)
{
    ULONG Format = NameType % ComputerNamePhysicalNetBIOS, Length;
    BOOLEAN Cluster = NameType < ComputerNamePhysicalNetBIOS;
    PWSTR Name = NULL;
    NTSTATUS Status;
    BOOL Result;

    if ((ULONG)NameType >= ComputerNameMax || !nSize || (*nSize && !lpBuffer))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (Format == ComputerNameDnsFullyQualified)
    {
        if (Cluster)
            Name = BasepReadClusterName(Format);
        if (!Name)
            return BasepGetFullName(Cluster, lpBuffer, nSize);
        Length = (ULONG)wcslen(Name);
    }
    else
    {
        Status = BasepReadName(Format, &Cluster, &Name, &Length);
        if (!NT_SUCCESS(Status))
            return BasepNameResult(Status);
    }

    Result = BasepReturnName(Name, Length, Length + 1, TRUE, lpBuffer, nSize);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Result;
}

static BOOL
BasepGetNameOfFormat(ULONG_PTR Context, PWSTR Buffer, PDWORD Size)
{
    return GetComputerNameExW((COMPUTER_NAME_FORMAT)Context, Buffer, Size);
}

BOOL
WINAPI
GetComputerNameExA(COMPUTER_NAME_FORMAT NameType, LPSTR lpBuffer, LPDWORD nSize)
{
    if ((ULONG)NameType >= ComputerNameMax || !nSize || (*nSize && !lpBuffer))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return BasepGetAnsiName(BasepGetNameOfFormat, NameType, lpBuffer, nSize, ERROR_MORE_DATA);
}

BOOL
WINAPI
GetComputerNameW(LPWSTR lpBuffer, LPDWORD lpnSize)
{
    BOOLEAN Cluster = TRUE;
    ULONG Length;
    NTSTATUS Status;
    PWSTR Name;
    BOOL Result;

    if (!lpnSize || (*lpnSize && !lpBuffer))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = BasepReadName(ComputerNameNetBIOS, &Cluster, &Name, &Length);
    if (!NT_SUCCESS(Status))
        return BasepNameResult(Status);

    /* Only the name of a cluster node clears a buffer that is too small */
    Result = BasepReturnName(Name, Length, Length + 1, Cluster, lpBuffer, lpnSize);
    if (!Result)
        SetLastError(ERROR_BUFFER_OVERFLOW);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Result;
}

BOOL
WINAPI
GetComputerNameA(LPSTR lpBuffer, LPDWORD lpnSize)
{
    if (GetComputerNameExA(ComputerNameNetBIOS, lpBuffer, lpnSize))
        return TRUE;
    if (GetLastError() == ERROR_MORE_DATA)
        SetLastError(ERROR_BUFFER_OVERFLOW);
    return FALSE;
}

BOOL
WINAPI
DnsHostnameToComputerNameW(LPCWSTR lpHostname, LPWSTR lpComputerName, LPDWORD nSize)
{
    WCHAR Name[MAX_COMPUTERNAME_LENGTH + 1];
    CHAR Oem[2 * MAX_COMPUTERNAME_LENGTH];
    UNICODE_STRING Label;
    ULONG Length, Written;
    BOOLEAN Lossy;

    if (!lpHostname || !nSize)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Length = (ULONG)min(wcscspn(lpHostname, L"."), MAX_COMPUTERNAME_LENGTH);
    RtlCopyMemory(Name, lpHostname, Length * sizeof(WCHAR));
    Name[Length] = UNICODE_NULL;
    RtlInitUnicodeString(&Label, Name);
    RtlUpcaseUnicodeString(&Label, &Label, FALSE);

    Lossy = !Length || !NT_SUCCESS(RtlUpcaseUnicodeToOemN(Oem, sizeof(Oem), &Written, Name, Length * sizeof(WCHAR)));
    if (!Lossy)
    {
        WCHAR Back[MAX_COMPUTERNAME_LENGTH];
        ULONG BackSize;

        Lossy = !NT_SUCCESS(RtlOemToUnicodeN(Back, sizeof(Back), &BackSize, Oem, Written)) ||
                BackSize != Length * sizeof(WCHAR) || memcmp(Back, Name, BackSize) != 0;
    }
    if (Lossy)
    {
        SetLastError(ERROR_INVALID_COMPUTERNAME);
        return FALSE;
    }

    if (*nSize <= Length)
    {
        *nSize = Length;
        SetLastError(ERROR_MORE_DATA);
        return FALSE;
    }
    RtlCopyMemory(lpComputerName, Name, (Length + 1) * sizeof(WCHAR));
    *nSize = Length;
    return TRUE;
}

BOOL
WINAPI
DnsHostnameToComputerNameA(LPCSTR lpHostname, LPSTR lpComputerName, LPDWORD nSize)
{
    WCHAR Name[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Length = RTL_NUMBER_OF(Name);
    UNICODE_STRING Hostname, Computer;
    ANSI_STRING Narrow;
    BOOL Result;

    if (!lpHostname || !nSize)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!RtlCreateUnicodeStringFromAsciiz(&Hostname, lpHostname))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Result = DnsHostnameToComputerNameW(Hostname.Buffer, Name, &Length);
    RtlFreeUnicodeString(&Hostname);
    if (!Result)
        return FALSE;

    RtlInitUnicodeString(&Computer, Name);
    Length = RtlUnicodeStringToAnsiSize(&Computer);
    if (!lpComputerName || *nSize < Length)
    {
        if (!lpComputerName)
            *nSize = Length - 1;
        else if (*nSize)
            lpComputerName[0] = (CHAR)Name[0];
        SetLastError(ERROR_MORE_DATA);
        return FALSE;
    }
    RtlInitEmptyAnsiString(&Narrow, lpComputerName, (USHORT)min(*nSize, MAXUSHORT));
    RtlUnicodeStringToAnsiString(&Narrow, &Computer, FALSE);
    *nSize = Length - 1;
    return TRUE;
}

static BOOL
BasepIsDnsName(
    _In_ PCWSTR Name,
    _In_ DNS_NAME_FORMAT Format)
{
    DNS_STATUS (WINAPI *Validate)(PCWSTR, DNS_NAME_FORMAT);
    DNS_STATUS Status = ERROR_INVALID_NAME;
    HMODULE Dns;
    PCWSTR Character;

    for (Character = Name; *Character; Character++)
    {
        if (*Character < L' ')
            return FALSE;
    }

    Dns = LoadLibraryW(L"dnsapi.dll");
    if (!Dns)
        return FALSE;
    Validate = (PVOID)GetProcAddress(Dns, "DnsValidateName_W");
    if (Validate)
        Status = Validate(Name, Format);
    FreeLibrary(Dns);
    return Status == ERROR_SUCCESS || Status == DNS_ERROR_NON_RFC_NAME || Status == DNS_ERROR_NUMERIC_NAME;
}

/* Finds a name in a list; Kept receives the length of the list without its last NUL */
static ULONG
BasepFindAlternateName(
    _In_ PCWSTR List,
    _In_ PCUNICODE_STRING Name,
    _Out_ PULONG Kept)
{
    ULONG Offset = 0, Found = MAXULONG;
    UNICODE_STRING Entry;

    while (List[Offset] != UNICODE_NULL)
    {
        RtlInitUnicodeString(&Entry, &List[Offset]);
        if (Found == MAXULONG && RtlEqualUnicodeString(&Entry, Name, TRUE))
            Found = Offset;
        Offset += Entry.Length / sizeof(WCHAR) + 1;
    }
    *Kept = Offset;
    return Found;
}

static DWORD
BasepReadAlternateNames(
    _Outptr_ PWSTR *List)
{
    ULONG Length;
    NTSTATUS Status;

    Status = BasepReadNameValue(&BasepDnscacheKey, &BasepAlternateValue, REG_MULTI_SZ, List, &Length);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
    {
        *List = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, 2 * sizeof(WCHAR));
        Status = *List ? STATUS_SUCCESS : STATUS_NO_MEMORY;
    }
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

/* A change that worked leaves this last error behind, one that failed leaves none */
static DWORD
BasepChangedNames(
    _In_ DWORD Error)
{
    if (Error == ERROR_SUCCESS)
        SetLastError(ERROR_MORE_DATA);
    return Error;
}

DWORD
WINAPI
AddLocalAlternateComputerNameW(LPCWSTR lpDnsFQHostname, ULONG ulFlags)
{
    UNICODE_STRING Name;
    PWSTR List, NewList;
    ULONG Kept, Length;
    NTSTATUS Status;
    DWORD Error;

    if (ulFlags || !lpDnsFQHostname || !NT_SUCCESS(RtlInitUnicodeStringEx(&Name, lpDnsFQHostname)))
        return ERROR_INVALID_PARAMETER;
    if (!wcscmp(lpDnsFQHostname, L"."))
        Error = ERROR_INVALID_COMPUTERNAME;
    else
        Error = BasepIsDnsName(lpDnsFQHostname, DnsNameHostnameFull) ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
    if (Error != ERROR_SUCCESS)
    {
        SetLastError(Error);
        return Error;
    }

    Error = BasepReadAlternateNames(&List);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (BasepFindAlternateName(List, &Name, &Kept) == MAXULONG)
    {
        Length = Name.Length / sizeof(WCHAR);
        NewList = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, (Kept + Length + 2) * sizeof(WCHAR));
        if (NewList)
        {
            RtlCopyMemory(NewList, List, Kept * sizeof(WCHAR));
            RtlCopyMemory(&NewList[Kept], Name.Buffer, Name.Length);
            Status = BasepWriteNameValue(&BasepDnscacheKey, &BasepAlternateValue, REG_MULTI_SZ, NewList, Kept + Length + 2);
            RtlFreeHeap(RtlGetProcessHeap(), 0, NewList);
            if (!NT_SUCCESS(Status))
                Error = RtlNtStatusToDosError(Status);
        }
        else
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, List);
    return BasepChangedNames(Error);
}

DWORD
WINAPI
RemoveLocalAlternateComputerNameW(LPCWSTR lpAltDnsFQHostname, ULONG ulFlags)
{
    UNICODE_STRING Name;
    ULONG Kept, Found, Length;
    NTSTATUS Status;
    PWSTR List;
    DWORD Error;

    if (ulFlags || !lpAltDnsFQHostname || !NT_SUCCESS(RtlInitUnicodeStringEx(&Name, lpAltDnsFQHostname)))
        return ERROR_INVALID_PARAMETER;
    if (!wcscmp(lpAltDnsFQHostname, L"."))
    {
        SetLastError(ERROR_INVALID_COMPUTERNAME);
        return ERROR_INVALID_COMPUTERNAME;
    }

    Error = BasepReadAlternateNames(&List);
    if (Error != ERROR_SUCCESS)
        return Error;
    Found = BasepFindAlternateName(List, &Name, &Kept);
    if (Found == MAXULONG)
    {
        Error = ERROR_NOT_FOUND;
    }
    else
    {
        Length = Name.Length / sizeof(WCHAR) + 1;
        ASSERT(Found + Length <= Kept);
        RtlMoveMemory(&List[Found], &List[Found + Length], (Kept + 1 - Found - Length) * sizeof(WCHAR));
        Status = BasepWriteNameValue(&BasepDnscacheKey, &BasepAlternateValue, REG_MULTI_SZ, List, Kept - Length + 1);
        if (!NT_SUCCESS(Status))
            Error = RtlNtStatusToDosError(Status);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, List);
    return BasepChangedNames(Error);
}

/* The primary name is followed by a NUL of its own, so its list ends one character later than a plain name */
static DWORD
BasepEnumeratePrimaryName(
    _Out_writes_opt_(*Size) PWSTR Buffer,
    _Inout_ PDWORD Size)
{
    DWORD Length = *Size ? *Size - 1 : 0;

    if (!GetComputerNameExW(ComputerNamePhysicalDnsFullyQualified, Buffer, &Length))
    {
        if (GetLastError() != ERROR_MORE_DATA)
            return GetLastError();
        *Size = Length + 1;
        return ERROR_MORE_DATA;
    }
    Buffer[Length + 1] = UNICODE_NULL;
    *Size = Length + 1;
    return ERROR_SUCCESS;
}

static DWORD
BasepEnumerateAllNames(
    _Out_writes_opt_(*Size) PWSTR Buffer,
    _Inout_ PDWORD Size)
{
    DWORD First = 0, Length, Error, LastError = GetLastError();
    UNICODE_STRING Nothing = { 0 };
    PWSTR Primary, Alternates;
    ULONG Second;

    GetComputerNameExW(ComputerNamePhysicalDnsFullyQualified, NULL, &First);
    if (GetLastError() != ERROR_MORE_DATA)
        return GetLastError();
    Primary = RtlAllocateHeap(RtlGetProcessHeap(), 0, First * sizeof(WCHAR));
    if (!Primary)
        return ERROR_NOT_ENOUGH_MEMORY;
    Length = First;
    if (!GetComputerNameExW(ComputerNamePhysicalDnsFullyQualified, Primary, &Length))
        Error = GetLastError();
    else
        Error = BasepReadAlternateNames(&Alternates);
    if (Error == ERROR_SUCCESS)
    {
        BasepFindAlternateName(Alternates, &Nothing, &Second);
        /* The primary name alone decides the last error, and the size when it does not fit */
        if (*Size >= First)
        {
            First = Length + 1;
            SetLastError(LastError);
        }
        if (*Size <= First + Second)
        {
            *Size = First + Second + 1;
            Error = ERROR_MORE_DATA;
        }
        else
        {
            RtlCopyMemory(Buffer, Primary, First * sizeof(WCHAR));
            RtlCopyMemory(&Buffer[First], Alternates, Second * sizeof(WCHAR));
            Buffer[First + Second] = UNICODE_NULL;
            *Size = First + Second;
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Alternates);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Primary);
    return Error;
}

static DWORD
BasepEnumerateAlternateNames(
    _Out_writes_opt_(*Size) PWSTR Buffer,
    _Inout_ PDWORD Size)
{
    UNICODE_STRING Nothing = { 0 };
    PWSTR Alternates;
    ULONG Length;
    DWORD Error;

    Error = BasepReadAlternateNames(&Alternates);
    if (Error != ERROR_SUCCESS)
        return Error;
    BasepFindAlternateName(Alternates, &Nothing, &Length);
    if (*Size <= Length)
    {
        *Size = Length + 1;
        Error = ERROR_MORE_DATA;
    }
    else
    {
        RtlCopyMemory(Buffer, Alternates, Length * sizeof(WCHAR));
        Buffer[Length] = UNICODE_NULL;
        *Size = Length;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Alternates);
    return Error;
}

DWORD
WINAPI
EnumerateLocalComputerNamesW(COMPUTER_NAME_TYPE NameType, ULONG ulFlags, LPWSTR lpDnsFQHostname, LPDWORD nSize)
{
    if ((ULONG)NameType >= ComputerNameTypeMax || ulFlags || !nSize || (*nSize && !lpDnsFQHostname))
        return ERROR_INVALID_PARAMETER;
    if (NameType == PrimaryComputerName)
        return BasepEnumeratePrimaryName(lpDnsFQHostname, nSize);
    if (NameType == AlternateComputerNames)
        return BasepEnumerateAlternateNames(lpDnsFQHostname, nSize);
    return BasepEnumerateAllNames(lpDnsFQHostname, nSize);
}

DWORD
WINAPI
EnumerateLocalComputerNamesA(COMPUTER_NAME_TYPE NameType, ULONG ulFlags, LPSTR lpDnsFQHostname, LPDWORD nSize)
{
    PWSTR Names = NULL;
    ULONG Length, Bytes;
    DWORD Error;

    if (!nSize || (*nSize && !lpDnsFQHostname))
        return ERROR_INVALID_PARAMETER;
    Length = *nSize;
    if (Length)
    {
        Names = RtlAllocateHeap(RtlGetProcessHeap(), 0, (SIZE_T)Length * sizeof(WCHAR));
        if (!Names)
            return ERROR_NOT_ENOUGH_MEMORY;
    }
    Error = EnumerateLocalComputerNamesW(NameType, ulFlags, Names, &Length);
    if (Error == ERROR_SUCCESS)
    {
        RtlUnicodeToMultiByteSize(&Bytes, Names, (Length + 1) * sizeof(WCHAR));
        if (*nSize < Bytes)
        {
            Length = Bytes;
            Error = ERROR_MORE_DATA;
        }
        else
        {
            RtlUnicodeToMultiByteN(lpDnsFQHostname, *nSize, &Bytes, Names, (Length + 1) * sizeof(WCHAR));
            Length = Bytes - 1;
        }
    }
    if (Error == ERROR_SUCCESS || Error == ERROR_MORE_DATA)
        *nSize = Length;
    if (Names)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Names);
    return Error;
}

/* Joins a host and its domain; the result has no dot when there is no domain */
static PWSTR
BasepJoinFullName(
    _In_ PCUNICODE_STRING HostValue,
    _In_ PCUNICODE_STRING DomainValue)
{
    PWSTR Host, Domain = NULL, Full = NULL;
    ULONG HostLength, DomainLength = 0;

    if (!NT_SUCCESS(BasepReadNameValue(&BasepTcpipKey, HostValue, REG_SZ, &Host, &HostLength)))
        return NULL;
    BasepReadNameValue(&BasepTcpipKey, DomainValue, REG_SZ, &Domain, &DomainLength);
    if (HostLength)
        Full = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, (HostLength + DomainLength + 2) * sizeof(WCHAR));
    if (Full)
    {
        RtlCopyMemory(Full, Host, HostLength * sizeof(WCHAR));
        if (DomainLength)
        {
            Full[HostLength] = L'.';
            RtlCopyMemory(&Full[HostLength + 1], Domain, DomainLength * sizeof(WCHAR));
        }
    }
    if (Domain)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Domain);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Host);
    return Full;
}

static BOOL
BasepIsNetbiosName(
    _In_ PCWSTR Name)
{
    SIZE_T Length = wcslen(Name), i;

    if (!Length || Length > MAX_COMPUTERNAME_LENGTH || Name[0] == L' ' || Name[Length - 1] == L' ')
        return FALSE;
    for (i = 0; i < Length; i++)
    {
        if (Name[i] < L' ' || wcschr(L"\"+,/:;<=>?[\\]|", Name[i]))
            return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
SetComputerNameExW(COMPUTER_NAME_FORMAT NameType, LPCWSTR lpBuffer)
{
    WCHAR Netbios[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Size = RTL_NUMBER_OF(Netbios);
    BOOL Valid = FALSE;
    NTSTATUS Status;

    if (lpBuffer)
    {
        if (NameType == ComputerNamePhysicalNetBIOS)
            Valid = BasepIsNetbiosName(lpBuffer);
        else if (NameType == ComputerNamePhysicalDnsHostname)
            Valid = BasepIsDnsName(lpBuffer, DnsNameHostnameLabel);
        else if (NameType == ComputerNamePhysicalDnsDomain)
            Valid = !*lpBuffer || BasepIsDnsName(lpBuffer, DnsNameDomain);
    }
    if (!Valid)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (NameType == ComputerNamePhysicalNetBIOS)
    {
        return BasepNameResult(BasepWriteNameValue(&BasepPendingNameKey, &BasepComputerNameValue, REG_SZ,
                                                   lpBuffer, (ULONG)wcslen(lpBuffer) + 1));
    }

    if (NameType == ComputerNamePhysicalDnsDomain)
    {
        Status = BasepWriteNameValue(&BasepTcpipKey, &BasepNewDomainValue, REG_SZ, lpBuffer, (ULONG)wcslen(lpBuffer) + 1);
    }
    else
    {
        if (!DnsHostnameToComputerNameW(lpBuffer, Netbios, &Size))
            return FALSE;
        Status = BasepWriteNameValue(&BasepTcpipKey, &BasepNewHostnameValue, REG_SZ, lpBuffer, (ULONG)wcslen(lpBuffer) + 1);
        if (NT_SUCCESS(Status))
            Status = BasepWriteNameValue(&BasepPendingNameKey, &BasepComputerNameValue, REG_SZ, Netbios, Size + 1);
    }
    if (NT_SUCCESS(Status))
        SetLastError(ERROR_SUCCESS);
    return BasepNameResult(Status);
}

BOOL
WINAPI
SetComputerNameExA(COMPUTER_NAME_FORMAT NameType, LPCSTR lpBuffer)
{
    UNICODE_STRING Name;
    BOOL Result;

    if (!RtlCreateUnicodeStringFromAsciiz(&Name, lpBuffer ? lpBuffer : ""))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Result = SetComputerNameExW(NameType, Name.Buffer);
    RtlFreeUnicodeString(&Name);
    return Result;
}

BOOL
WINAPI
SetComputerNameW(LPCWSTR lpComputerName)
{
    return SetComputerNameExW(ComputerNamePhysicalNetBIOS, lpComputerName);
}

BOOL
WINAPI
SetComputerNameA(LPCSTR lpComputerName)
{
    return SetComputerNameExA(ComputerNamePhysicalNetBIOS, lpComputerName);
}

DWORD
WINAPI
SetLocalPrimaryComputerNameW(LPCWSTR lpAltDnsFQHostname, ULONG ulFlags)
{
    UNICODE_STRING Name;
    PWSTR List, Previous[2];
    PCWSTR Domain;
    WCHAR Label[DNS_MAX_NAME_BUFFER_LENGTH];
    ULONG Kept, Found, i;
    SIZE_T Length;
    DWORD Error;

    if (ulFlags || !lpAltDnsFQHostname || !NT_SUCCESS(RtlInitUnicodeStringEx(&Name, lpAltDnsFQHostname)))
        return ERROR_INVALID_PARAMETER;
    Error = BasepReadAlternateNames(&List);
    if (Error != ERROR_SUCCESS)
        return Error;
    Found = BasepFindAlternateName(List, &Name, &Kept);
    RtlFreeHeap(RtlGetProcessHeap(), 0, List);
    Length = wcscspn(lpAltDnsFQHostname, L".");
    if (Found == MAXULONG || Length >= RTL_NUMBER_OF(Label))
        return ERROR_INVALID_PARAMETER;

    /* The name in use and the one that waits for the next start both stay reachable as alternate names */
    Previous[0] = BasepJoinFullName(&BasepHostnameValue, &BasepDomainValue);
    Previous[1] = BasepJoinFullName(&BasepNewHostnameValue, &BasepNewDomainValue);

    RtlCopyMemory(Label, lpAltDnsFQHostname, Length * sizeof(WCHAR));
    Label[Length] = UNICODE_NULL;
    Domain = lpAltDnsFQHostname[Length] ? &lpAltDnsFQHostname[Length + 1] : L"";
    if (!SetComputerNameExW(ComputerNamePhysicalDnsHostname, Label) || !SetComputerNameExW(ComputerNamePhysicalDnsDomain, Domain))
        Error = GetLastError();
    if (Error == ERROR_SUCCESS)
        Error = RemoveLocalAlternateComputerNameW(lpAltDnsFQHostname, 0);
    for (i = 0; i < RTL_NUMBER_OF(Previous); i++)
    {
        if (!Previous[i])
            continue;
        if (Error == ERROR_SUCCESS)
            Error = AddLocalAlternateComputerNameW(Previous[i], 0);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Previous[i]);
    }
    return Error;
}

static DWORD
BasepChangeNameA(
    _In_ DWORD (WINAPI *Change)(LPCWSTR Name, ULONG Flags),
    _In_opt_ PCSTR Name,
    _In_ ULONG Flags)
{
    UNICODE_STRING Wide;
    DWORD Error;

    if (!Name)
        return ERROR_INVALID_PARAMETER;
    if (!RtlCreateUnicodeStringFromAsciiz(&Wide, Name))
        return ERROR_NOT_ENOUGH_MEMORY;
    Error = Change(Wide.Buffer, Flags);
    RtlFreeUnicodeString(&Wide);
    return Error;
}

DWORD
WINAPI
AddLocalAlternateComputerNameA(LPCSTR lpDnsFQHostname, ULONG ulFlags)
{
    return BasepChangeNameA(AddLocalAlternateComputerNameW, lpDnsFQHostname, ulFlags);
}

DWORD
WINAPI
RemoveLocalAlternateComputerNameA(LPCSTR lpAltDnsFQHostname, ULONG ulFlags)
{
    return BasepChangeNameA(RemoveLocalAlternateComputerNameW, lpAltDnsFQHostname, ulFlags);
}

DWORD
WINAPI
SetLocalPrimaryComputerNameA(LPCSTR lpAltDnsFQHostname, ULONG ulFlags)
{
    return BasepChangeNameA(SetLocalPrimaryComputerNameW, lpAltDnsFQHostname, ulFlags);
}

/* EOF */
