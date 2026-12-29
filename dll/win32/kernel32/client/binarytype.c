/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The type of a program file, and the exports left of the 16-bit support
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "include/process.h"

#define NDEBUG
#include <debug.h>

/* What Windows 11 sets where there is no virtual DOS machine. No header has a name for it */
#define BASEP_ERROR_NO_VDM 16385

BOOLEAN
BasepHasExtension(
    _In_ PCUNICODE_STRING Name,
    _In_ PCUNICODE_STRING Extension)
{
    UNICODE_STRING End;

    ASSERT(Extension->Length != 0);
    if (Name->Length < Extension->Length)
        return FALSE;
    End.Length = End.MaximumLength = Extension->Length;
    End.Buffer = Name->Buffer + (Name->Length - Extension->Length) / sizeof(WCHAR);
    return RtlEqualUnicodeString(&End, Extension, TRUE);
}

/* The DOS type a file without any program header gets from its extension, or 0 */
static
DWORD
BasepDosProgramType(
    _In_ PCUNICODE_STRING Name)
{
    static const struct
    {
        UNICODE_STRING Extension;
        DWORD Type;
    } Types[] =
    {
        { RTL_CONSTANT_STRING(L".exe"), SCS_DOS_BINARY },
        { RTL_CONSTANT_STRING(L".com"), SCS_DOS_BINARY },
        { RTL_CONSTANT_STRING(L".pif"), SCS_PIF_BINARY }
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Types); i++)
    {
        if (BasepHasExtension(Name, &Types[i].Extension))
            return Types[i].Type;
    }
    return 0;
}

BOOLEAN
BasepIsDosProgramName(
    _In_ PCUNICODE_STRING Name)
{
    return BasepDosProgramType(Name) != 0;
}

BOOLEAN
BasepIsWideMachine(
    _In_ USHORT Machine)
{
    switch (Machine)
    {
        case IMAGE_FILE_MACHINE_AMD64:
        case IMAGE_FILE_MACHINE_ARM64:
        case IMAGE_FILE_MACHINE_IA64:
        case IMAGE_FILE_MACHINE_RISCV64:
        case IMAGE_FILE_MACHINE_ALPHA64:
            return TRUE;
    }
    return FALSE;
}

/* An image that is a program, not a DLL, for a machine this system runs */
BOOLEAN
BasepIsProgramImage(
    _In_ const SECTION_IMAGE_INFORMATION *Image)
{
    return (Image->ImageCharacteristics & IMAGE_FILE_EXECUTABLE_IMAGE) && !(Image->ImageCharacteristics & IMAGE_FILE_DLL) &&
           BasepIsSupportedMachine(Image->Machine);
}

/* Opens a program and makes an image section of it. File is NULL when the program cannot be opened */
NTSTATUS
BasepOpenProgram(
    _In_ PCUNICODE_STRING NtName,
    _Out_ PHANDLE File,
    _Out_ PHANDLE Section)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    *File = *Section = NULL;
    InitializeObjectAttributes(&Attributes, (PUNICODE_STRING)NtName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(File, SYNCHRONIZE | FILE_READ_DATA | FILE_EXECUTE | FILE_READ_ATTRIBUTES, &Attributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
    if (!NT_SUCCESS(Status))
    {
        /* A program may be run without the right to read it */
        Status = NtOpenFile(File, SYNCHRONIZE | FILE_EXECUTE, &Attributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_DELETE,
                            FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
    }
    if (!NT_SUCCESS(Status))
    {
        *File = NULL;
        return Status;
    }
    Status = NtCreateSection(Section, SECTION_QUERY | SECTION_MAP_READ, NULL, NULL, PAGE_EXECUTE, SEC_IMAGE, *File);
    if (Status == STATUS_INVALID_IMAGE_HASH)
    {
        /* The signature policy of this process covers what it loads, not what it starts */
        Status = NtCreateSection(Section, SECTION_QUERY | SECTION_MAP_READ, NULL, NULL, PAGE_READONLY, SEC_IMAGE_NO_EXECUTE, *File);
    }
    if (!NT_SUCCESS(Status))
        *Section = NULL;
    return Status;
}

BOOL
WINAPI
GetBinaryTypeW(
    LPCWSTR lpApplicationName,
    LPDWORD lpBinaryType)
{
    SECTION_IMAGE_INFORMATION Image;
    HANDLE File, Section;
    UNICODE_STRING Name;
    DWORD Type = 0;
    NTSTATUS Status;

    if (!RtlDosPathNameToNtPathName_U(lpApplicationName, &Name, NULL, NULL))
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }

    Status = BasepOpenProgram(&Name, &File, &Section);
    if (!File)
    {
        RtlFreeUnicodeString(&Name);
        BaseSetLastNTError(Status);
        return FALSE;
    }
    if (NT_SUCCESS(Status))
    {
        Status = NtQuerySection(Section, SectionImageInformation, &Image, sizeof(Image), NULL);
        NtClose(Section);
        if (NT_SUCCESS(Status) && BasepIsProgramImage(&Image))
        {
            if (Image.SubSystemType == IMAGE_SUBSYSTEM_POSIX_CUI)
                Type = SCS_POSIX_BINARY;
            else
                Type = BasepIsWideMachine(Image.Machine) ? SCS_64BIT_BINARY : SCS_32BIT_BINARY;
            NtClose(File);
            RtlFreeUnicodeString(&Name);
            *lpBinaryType = Type;
            return TRUE;
        }
    }
    else if (Status == STATUS_INVALID_IMAGE_PROTECT || Status == STATUS_INVALID_IMAGE_NE_FORMAT ||
             Status == STATUS_INVALID_IMAGE_LE_FORMAT || Status == STATUS_INVALID_IMAGE_WIN_16)
    {
        Type = SCS_DOS_BINARY;
    }
    else if (Status == STATUS_INVALID_IMAGE_NOT_MZ)
    {
        Type = BasepDosProgramType(&Name);
    }
    NtClose(File);
    RtlFreeUnicodeString(&Name);
    if (!Type)
    {
        SetLastError(ERROR_BAD_EXE_FORMAT);
        return FALSE;
    }
    *lpBinaryType = Type;
    return TRUE;
}

BOOL
WINAPI
GetBinaryTypeA(
    LPCSTR lpApplicationName,
    LPDWORD lpBinaryType)
{
    UNICODE_STRING Name;
    BOOL Result;

    if (!lpApplicationName)
        return GetBinaryTypeW(NULL, lpBinaryType);
    if (!Basep8BitStringToDynamicUnicodeString(&Name, lpApplicationName))
        return FALSE;
    Result = GetBinaryTypeW(Name.Buffer, lpBinaryType);
    RtlFreeUnicodeString(&Name);
    return Result;
}

/* There is no virtual DOS machine any more. These only give the answers a program gets without one */

BOOL
WINAPI
CmdBatNotification(
    IN ULONG Value)
{
    UNREFERENCED_PARAMETER(Value);
    return FALSE;
}

VOID
WINAPI
ExitVDM(
    BOOL IsWow,
    ULONG WowTask)
{
    UNREFERENCED_PARAMETER(IsWow);
    UNREFERENCED_PARAMETER(WowTask);
}

BOOL
WINAPI
GetNextVDMCommand(
    PVDM_COMMAND_INFO CommandInfo)
{
    if (!CommandInfo)
        SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

DWORD
WINAPI
GetVDMCurrentDirectories(
    DWORD BufferSize,
    PCHAR Buffer)
{
    UNREFERENCED_PARAMETER(BufferSize);
    UNREFERENCED_PARAMETER(Buffer);
    SetLastError(ERROR_INVALID_PARAMETER);
    return 0;
}

BOOL
WINAPI
SetVDMCurrentDirectories(
    DWORD BufferSize,
    PCHAR Buffer)
{
    UNREFERENCED_PARAMETER(Buffer);
    if (!BufferSize)
        return TRUE;
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

BOOL
WINAPI
RegisterConsoleVDM(
    DWORD Flags,
    HANDLE StartEvent,
    HANDLE EndEvent,
    HANDLE ErrorEvent,
    DWORD Reserved1,
    LPDWORD Reserved2,
    PVOID *StateBuffer,
    PVOID Reserved3,
    DWORD Reserved4,
    COORD Size,
    PVOID *Buffer)
{
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(StartEvent);
    UNREFERENCED_PARAMETER(EndEvent);
    UNREFERENCED_PARAMETER(ErrorEvent);
    UNREFERENCED_PARAMETER(Reserved1);
    UNREFERENCED_PARAMETER(Reserved2);
    UNREFERENCED_PARAMETER(StateBuffer);
    UNREFERENCED_PARAMETER(Reserved3);
    UNREFERENCED_PARAMETER(Reserved4);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Buffer);
    SetLastError(BASEP_ERROR_NO_VDM);
    return FALSE;
}

BOOL
WINAPI
VDMConsoleOperation(
    DWORD Operation,
    LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Operation);
    UNREFERENCED_PARAMETER(Parameter);
    SetLastError(BASEP_ERROR_NO_VDM);
    return FALSE;
}

BOOL
WINAPI
VDMOperationStarted(
    BOOL IsWow)
{
    UNREFERENCED_PARAMETER(IsWow);
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

BOOL
WINAPI
RegisterWowBaseHandlers(
    PVOID Handlers)
{
    UNREFERENCED_PARAMETER(Handlers);
    return FALSE;
}

DWORD
WINAPI
RegisterWowExec(
    HWND Window)
{
    UNREFERENCED_PARAMETER(Window);
    return STATUS_NOT_FOUND;
}
