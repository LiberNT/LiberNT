/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/dosdev.c
 * PURPOSE:         Dos device functions
 * PROGRAMMER:      Ariadne (ariadne@xs4all.nl)
 *                  Pierre Schweitzer
 * UPDATE HISTORY:
 *                  Created 01/11/98
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

#define DDD_VALID_FLAGS (DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | \
                         DDD_NO_BROADCAST_SYSTEM | DDD_LUID_BROADCAST_DRIVE)
#define DIRECTORY_QUERY_SIZE 0x1000

typedef struct _DEVICE_LIST
{
    PWSTR Buffer;
    ULONG Size;
    ULONG Used;
} DEVICE_LIST, *PDEVICE_LIST;

static NTSTATUS
BasepOpenDeviceDirectory(
    _In_ PCWSTR Name,
    _Out_ PHANDLE Directory)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtOpenDirectoryObject(Directory, DIRECTORY_QUERY, &Attributes);
}

static DWORD
BasepQueryDeviceTarget(
    _In_ PCWSTR Name,
    _Out_writes_to_(Size, return) PWSTR Buffer,
    _In_ ULONG Size)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING String, Target;
    HANDLE Directory, Link;
    ULONG Length = 0;
    NTSTATUS Status;

    Status = RtlInitUnicodeStringEx(&String, Name);
    if (NT_SUCCESS(Status))
        Status = BasepOpenDeviceDirectory(L"\\??", &Directory);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, Directory, NULL);
        Status = NtOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &Attributes);
        NtClose(Directory);
    }
    if (NT_SUCCESS(Status))
    {
        Target.Length = 0;
        Target.MaximumLength = (USHORT)(min(Size, UNICODE_STRING_MAX_CHARS) * sizeof(WCHAR));
        Target.Buffer = Buffer;
        Status = NtQuerySymbolicLinkObject(Link, &Target, &Length);
        NtClose(Link);
    }
    if (NT_SUCCESS(Status))
    {
        Length /= sizeof(WCHAR);
        if (!Length || Buffer[Length - 1] != UNICODE_NULL)
        {
            if (Length < Size)
                Buffer[Length] = UNICODE_NULL;
            Length++;
        }
        if (Length < Size)
        {
            Buffer[Length] = UNICODE_NULL;
            return Length + 1;
        }
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    BaseSetLastNTError(Status);
    return 0;
}

static NTSTATUS
BasepAppendDeviceNames(
    _In_ PCWSTR DirectoryName,
    _Inout_ PDEVICE_LIST List)
{
    static const UNICODE_STRING LinkType = RTL_CONSTANT_STRING(L"SymbolicLink");
    POBJECT_DIRECTORY_INFORMATION Entries, Entry;
    ULONG Context = 0, Length;
    BOOLEAN Restart = TRUE;
    HANDLE Directory;
    NTSTATUS Status;

    Status = BasepOpenDeviceDirectory(DirectoryName, &Directory);
    if (!NT_SUCCESS(Status))
        return Status;
    Entries = RtlAllocateHeap(RtlGetProcessHeap(), 0, DIRECTORY_QUERY_SIZE);
    if (!Entries)
    {
        NtClose(Directory);
        return STATUS_NO_MEMORY;
    }

    for (;;)
    {
        Status = NtQueryDirectoryObject(Directory, Entries, DIRECTORY_QUERY_SIZE, FALSE, Restart, &Context, NULL);
        Restart = FALSE;
        if (!NT_SUCCESS(Status))
            break;
        for (Entry = Entries; Entry->Name.Buffer; Entry++)
        {
            if (!RtlEqualUnicodeString(&Entry->TypeName, &LinkType, TRUE))
                continue;
            Length = Entry->Name.Length / sizeof(WCHAR);
            if (Length + 1 >= List->Size - List->Used)
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            RtlCopyMemory(&List->Buffer[List->Used], Entry->Name.Buffer, Entry->Name.Length);
            List->Used += Length;
            List->Buffer[List->Used++] = UNICODE_NULL;
            ASSERT(List->Used < List->Size);
        }
        if (!NT_SUCCESS(Status))
            break;
    }
    if (Status == STATUS_NO_MORE_ENTRIES)
        Status = STATUS_SUCCESS;

    RtlFreeHeap(RtlGetProcessHeap(), 0, Entries);
    NtClose(Directory);
    return Status;
}

static NTSTATUS
BasepIsGlobalDeviceDirectory(
    _Out_ PBOOLEAN Global)
{
    static const UNICODE_STRING GlobalName = RTL_CONSTANT_STRING(L"\\GLOBAL??");
    union
    {
        OBJECT_NAME_INFORMATION Information;
        UCHAR Bytes[sizeof(OBJECT_NAME_INFORMATION) + MAX_PATH * sizeof(WCHAR)];
    } Name;
    HANDLE Directory;
    NTSTATUS Status;

    Status = BasepOpenDeviceDirectory(L"\\??", &Directory);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtQueryObject(Directory, ObjectNameInformation, &Name, sizeof(Name), NULL);
    NtClose(Directory);
    if (NT_SUCCESS(Status))
        *Global = RtlEqualUnicodeString(&Name.Information.Name, &GlobalName, TRUE);
    return Status;
}

static DWORD
BasepListDevices(
    _Out_writes_to_(Size, return) PWSTR Buffer,
    _In_ ULONG Size)
{
    DEVICE_LIST List = { Buffer, Size, 0 };
    BOOLEAN Global;
    NTSTATUS Status;

    Status = Size ? BasepIsGlobalDeviceDirectory(&Global) : STATUS_BUFFER_TOO_SMALL;
    if (NT_SUCCESS(Status))
        Status = BasepAppendDeviceNames(L"\\??", &List);
    if (NT_SUCCESS(Status) && !Global)
        Status = BasepAppendDeviceNames(L"\\GLOBAL??", &List);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return 0;
    }
    List.Buffer[List.Used++] = UNICODE_NULL;
    ASSERT(List.Used <= Size);
    return List.Used;
}

DWORD
WINAPI
QueryDosDeviceW(LPCWSTR lpDeviceName, LPWSTR lpTargetPath, DWORD ucchMax)
{
    if (ucchMax && !lpTargetPath)
    {
        BaseSetLastNTError(STATUS_ACCESS_VIOLATION);
        return 0;
    }
    if (lpDeviceName)
        return BasepQueryDeviceTarget(lpDeviceName, lpTargetPath, ucchMax);
    return BasepListDevices(lpTargetPath, ucchMax);
}

DWORD
WINAPI
QueryDosDeviceA(LPCSTR lpDeviceName, LPSTR lpTargetPath, DWORD ucchMax)
{
    UNICODE_STRING Name = { 0 };
    DWORD Length = 0;
    PWSTR Target;
    ULONG Bytes;
    NTSTATUS Status;

    if (ucchMax && !lpTargetPath)
    {
        BaseSetLastNTError(STATUS_ACCESS_VIOLATION);
        return 0;
    }
    if (lpDeviceName && !Basep8BitStringToDynamicUnicodeString(&Name, lpDeviceName))
        return 0;

    Target = RtlAllocateHeap(RtlGetProcessHeap(), 0, max((SIZE_T)ucchMax, 1) * sizeof(WCHAR));
    if (Target)
    {
        Length = QueryDosDeviceW(Name.Buffer, Target, ucchMax);
        if (Length)
        {
            Status = RtlUnicodeToMultiByteN(lpTargetPath, ucchMax, &Bytes, Target, Length * sizeof(WCHAR));
            Length = Bytes;
            if (Status != STATUS_SUCCESS)
            {
                SetLastError(ERROR_INSUFFICIENT_BUFFER);
                Length = 0;
            }
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Target);
    }
    else
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    RtlFreeUnicodeString(&Name);
    return Length;
}

static VOID
BasepCaptureDeviceString(
    _Inout_ PCSR_CAPTURE_BUFFER CaptureBuffer,
    _In_ PCUNICODE_STRING String,
    _Out_ PUNICODE_STRING Captured)
{
    ASSERT(String->MaximumLength >= String->Length);
    CsrAllocateMessagePointer(CaptureBuffer, String->MaximumLength, (PVOID *)&Captured->Buffer);
    RtlCopyMemory(Captured->Buffer, String->Buffer, String->Length);
    Captured->Length = String->Length;
    Captured->MaximumLength = String->MaximumLength;
    if (Captured->MaximumLength > Captured->Length)
        Captured->Buffer[Captured->Length / sizeof(WCHAR)] = UNICODE_NULL;
}

static NTSTATUS
BasepDefineDevice(
    _In_ ULONG Flags,
    _In_ PCUNICODE_STRING Device,
    _In_ PCUNICODE_STRING Target)
{
    BASE_API_MESSAGE Message;
    PBASE_DEFINE_DOS_DEVICE Request = &Message.Data.DefineDosDeviceRequest;
    PCSR_CAPTURE_BUFFER CaptureBuffer;

    CaptureBuffer = CsrAllocateCaptureBuffer(Target->Buffer ? 2 : 1, (ULONG)Device->MaximumLength + Target->MaximumLength);
    if (!CaptureBuffer)
        return STATUS_NO_MEMORY;

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Flags = Flags;
    BasepCaptureDeviceString(CaptureBuffer, Device, &Request->DeviceName);
    if (Target->Buffer)
        BasepCaptureDeviceString(CaptureBuffer, Target, &Request->TargetPath);

    CsrClientCallServer((PCSR_API_MESSAGE)&Message, CaptureBuffer,
                        CSR_CREATE_API_NUMBER(BASESRV_SERVERDLL_INDEX, BasepDefineDosDevice), sizeof(*Request));
    CsrFreeCaptureBuffer(CaptureBuffer);
    return Message.Status;
}

static BOOL
BasepAreDefineFlagsValid(
    _In_ ULONG Flags,
    _In_opt_ PCWSTR Device,
    _In_opt_ PCWSTR Target)
{
    if (Flags & ~DDD_VALID_FLAGS)
        return FALSE;
    if ((Flags & DDD_EXACT_MATCH_ON_REMOVE) && !(Flags & DDD_REMOVE_DEFINITION))
        return FALSE;
    if (Flags & DDD_LUID_BROADCAST_DRIVE)
    {
        return Device && !Target && BaseStaticServerData->LUIDDeviceMapsEnabled &&
               !(Flags & (DDD_NO_BROADCAST_SYSTEM | DDD_EXACT_MATCH_ON_REMOVE | DDD_RAW_TARGET_PATH));
    }
    return Target || (Flags & DDD_REMOVE_DEFINITION);
}

BOOL
WINAPI
DefineDosDeviceW(DWORD dwFlags, LPCWSTR lpDeviceName, LPCWSTR lpTargetPath)
{
    UNICODE_STRING Device, Target = { 0 };
    BOOLEAN FreeTarget = FALSE;
    NTSTATUS Status;

    if (!BasepAreDefineFlagsValid(dwFlags, lpDeviceName, lpTargetPath))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!lpDeviceName)
        return TRUE;

    Status = RtlInitUnicodeStringEx(&Device, lpDeviceName);
    if (NT_SUCCESS(Status) && !Device.Length)
        Status = STATUS_OBJECT_NAME_INVALID;
    if (NT_SUCCESS(Status) && lpTargetPath)
    {
        if (dwFlags & DDD_RAW_TARGET_PATH)
        {
            Status = RtlInitUnicodeStringEx(&Target, lpTargetPath);
        }
        else
        {
            FreeTarget = RtlDosPathNameToNtPathName_U(lpTargetPath, &Target, NULL, NULL);
            Status = FreeTarget ? STATUS_SUCCESS : STATUS_OBJECT_NAME_INVALID;
        }
    }
    if (NT_SUCCESS(Status))
        Status = BasepDefineDevice(dwFlags, &Device, &Target);
    if (FreeTarget)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Target.Buffer);
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

BOOL
WINAPI
DefineDosDeviceA(DWORD dwFlags, LPCSTR lpDeviceName, LPCSTR lpTargetPath)
{
    UNICODE_STRING Device, Target = { 0 };
    BOOL Result = FALSE;

    if (!Basep8BitStringToDynamicUnicodeString(&Device, lpDeviceName ? lpDeviceName : ""))
        return FALSE;
    if (!lpTargetPath || Basep8BitStringToDynamicUnicodeString(&Target, lpTargetPath))
        Result = DefineDosDeviceW(dwFlags, Device.Buffer, Target.Buffer);
    RtlFreeUnicodeString(&Target);
    RtlFreeUnicodeString(&Device);
    return Result;
}

/* EOF */
