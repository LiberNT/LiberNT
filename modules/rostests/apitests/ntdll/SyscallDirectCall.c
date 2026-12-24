/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test direct calls of ntdll system services from x64 code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <direct_call.h>

#define CALL(Name, ...) DIRECT_CALL_FUNCTION(L"ntdll.dll", Name, __VA_ARGS__)

static VOID
TestObjects(VOID)
{
    OBJECT_BASIC_INFORMATION Object;
    MUTANT_BASIC_INFORMATION Mutant;
    HANDLE Handle = NULL, Copy = NULL;
    MEMORY_BASIC_INFORMATION Memory;
    SIZE_T Length = 0;
    NTSTATUS Status;

    Status = CALL("NtCreateMutant", PTR(&Handle), LONG_ARGUMENT(MUTANT_ALL_ACCESS), 0, BYTE_ARGUMENT(TRUE));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_ntstatus(NtQueryMutant(Handle, MutantBasicInformation, &Mutant, sizeof(Mutant), NULL), STATUS_SUCCESS);
        ok(Mutant.OwnedByCaller, "Argument 4 of 4 is lost\n");
        NtReleaseMutant(Handle, NULL);
        NtClose(Handle);
    }

    Status = CALL("NtCreateEvent", PTR(&Handle), LONG_ARGUMENT(EVENT_ALL_ACCESS), 0,
                  LONG_ARGUMENT(NotificationEvent), BYTE_ARGUMENT(TRUE));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok(WaitForSingleObject(Handle, 0) == WAIT_OBJECT_0, "Argument 5 of 5 is lost\n");

    Status = CALL("NtQueryVirtualMemory", PTR(NtCurrentProcess()), PTR(&Memory), LONG_ARGUMENT(MemoryBasicInformation),
                  PTR(&Memory), sizeof(Memory), PTR(&Length));
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Length == sizeof(Memory), "Argument 6 of 6: got length %Iu\n", Length);

    Status = CALL("NtDuplicateObject", PTR(NtCurrentProcess()), PTR(Handle), PTR(NtCurrentProcess()), PTR(&Copy),
                  LONG_ARGUMENT(SYNCHRONIZE), LONG_ARGUMENT(0), LONG_ARGUMENT(DUPLICATE_CLOSE_SOURCE));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        NtClose(Handle);
        return;
    }
    ok_ntstatus(NtSetEvent(Copy, NULL), STATUS_ACCESS_DENIED);
    Status = NtQueryObject(Copy, ObjectBasicInformation, &Object, sizeof(Object), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Object.HandleCount == 1, "Argument 7 of 7: got %lu handles\n", Object.HandleCount);
    NtClose(Copy);
}

static VOID
TestMailslotAndPipe(VOID)
{
    UNICODE_STRING MailslotName, PipeName;
    FILE_MAILSLOT_QUERY_INFORMATION Mailslot;
    FILE_PIPE_LOCAL_INFORMATION Pipe;
    OBJECT_ATTRIBUTES Attributes;
    LARGE_INTEGER Timeout;
    IO_STATUS_BLOCK Iosb;
    WCHAR Buffer[80];
    NTSTATUS Status;
    HANDLE Handle = NULL;

    StringCchPrintfW(Buffer, RTL_NUMBER_OF(Buffer), L"\\??\\MAILSLOT\\SyscallDirectCall%lu", GetCurrentProcessId());
    RtlInitUnicodeString(&MailslotName, Buffer);
    InitializeObjectAttributes(&Attributes, &MailslotName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Timeout.QuadPart = -1230000;
    Status = CALL("NtCreateMailslotFile", PTR(&Handle), LONG_ARGUMENT(GENERIC_READ | SYNCHRONIZE), PTR(&Attributes),
                  PTR(&Iosb), LONG_ARGUMENT(FILE_SYNCHRONOUS_IO_NONALERT), LONG_ARGUMENT(0), LONG_ARGUMENT(321),
                  PTR(&Timeout));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = NtQueryInformationFile(Handle, &Iosb, &Mailslot, sizeof(Mailslot), FileMailslotQueryInformation);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok(Mailslot.MaximumMessageSize == 321, "Argument 7 of 8: got %lu\n", Mailslot.MaximumMessageSize);
        ok(Mailslot.ReadTimeout.QuadPart == -1230000, "Argument 8 of 8: got %I64d\n", Mailslot.ReadTimeout.QuadPart);
        NtClose(Handle);
    }

    StringCchPrintfW(Buffer, RTL_NUMBER_OF(Buffer), L"\\??\\PIPE\\SyscallDirectCall%lu", GetCurrentProcessId());
    RtlInitUnicodeString(&PipeName, Buffer);
    InitializeObjectAttributes(&Attributes, &PipeName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = CALL("NtCreateNamedPipeFile", PTR(&Handle), LONG_ARGUMENT(GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE),
                  PTR(&Attributes), PTR(&Iosb), LONG_ARGUMENT(FILE_SHARE_READ | FILE_SHARE_WRITE),
                  LONG_ARGUMENT(FILE_CREATE), LONG_ARGUMENT(FILE_SYNCHRONOUS_IO_NONALERT),
                  LONG_ARGUMENT(FILE_PIPE_MESSAGE_TYPE), LONG_ARGUMENT(FILE_PIPE_MESSAGE_MODE),
                  LONG_ARGUMENT(FILE_PIPE_QUEUE_OPERATION), LONG_ARGUMENT(3), LONG_ARGUMENT(8192),
                  LONG_ARGUMENT(12288), PTR(&Timeout));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = NtQueryInformationFile(Handle, &Iosb, &Pipe, sizeof(Pipe), FilePipeLocalInformation);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Pipe.NamedPipeType == FILE_PIPE_MESSAGE_TYPE, "Argument 8 of 14: got %lu\n", Pipe.NamedPipeType);
    ok(Pipe.MaximumInstances == 3, "Argument 11 of 14: got %lu\n", Pipe.MaximumInstances);
    ok(Pipe.InboundQuota == 8192, "Argument 12 of 14: got %lu\n", Pipe.InboundQuota);
    ok(Pipe.OutboundQuota == 12288, "Argument 13 of 14: got %lu\n", Pipe.OutboundQuota);
    NtClose(Handle);
}

static VOID
TestLockedFile(
    _In_ HANDLE File)
{
    LARGE_INTEGER Offset, Length;
    ULONG Key = 0x1234, OtherKey = 0x4321;
    IO_STATUS_BLOCK Iosb;
    CHAR Buffer[4];
    NTSTATUS Status;

    Offset.QuadPart = 0;
    Length.QuadPart = 16;
    Status = CALL("NtLockFile", PTR(File), 0, 0, 0, PTR(&Iosb), PTR(&Offset), PTR(&Length), LONG_ARGUMENT(Key),
                  BYTE_ARGUMENT(TRUE), BYTE_ARGUMENT(TRUE));
    ok_ntstatus(Status, STATUS_SUCCESS);

    Offset.QuadPart = 4;
    Iosb.Information = 0;
    Status = CALL("NtWriteFile", PTR(File), 0, 0, 0, PTR(&Iosb), PTR("abcd"), LONG_ARGUMENT(4), PTR(&Offset),
                  PTR(&Key));
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Iosb.Information == 4, "Argument 7 of 9: got %Iu\n", Iosb.Information);
    Status = CALL("NtWriteFile", PTR(File), 0, 0, 0, PTR(&Iosb), PTR("wxyz"), LONG_ARGUMENT(4), PTR(&Offset),
                  PTR(&OtherKey));
    ok_ntstatus(Status, STATUS_FILE_LOCK_CONFLICT);

    memset(Buffer, 0, sizeof(Buffer));
    Status = CALL("NtReadFile", PTR(File), 0, 0, 0, PTR(&Iosb), PTR(Buffer), LONG_ARGUMENT(4), PTR(&Offset), PTR(&Key));
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(!memcmp(Buffer, "abcd", 4), "Argument 8 of 9: got %.4s\n", Buffer);
    Status = CALL("NtReadFile", PTR(File), 0, 0, 0, PTR(&Iosb), PTR(Buffer), LONG_ARGUMENT(4), PTR(&Offset),
                  PTR(&OtherKey));
    ok_ntstatus(Status, STATUS_FILE_LOCK_CONFLICT);

    Offset.QuadPart = 0;
    Status = CALL("NtUnlockFile", PTR(File), PTR(&Iosb), PTR(&Offset), PTR(&Length), LONG_ARGUMENT(Key));
    ok_ntstatus(Status, STATUS_SUCCESS);
}

static VOID
TestFiles(VOID)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    UNICODE_STRING NtPath, Name;
    PFILE_DIRECTORY_INFORMATION Entry;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    ULONG64 Buffer[80] = { 0 };
    NTSTATUS Status;
    HANDLE File = NULL;
    ULONG i;

    GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    ok(GetTempFileNameW(Directory, L"sdc", 0, Path) != 0, "GetTempFileNameW failed, error %lu\n", GetLastError());
    ok(RtlDosPathNameToNtPathName_U(Path, &NtPath, NULL, NULL), "RtlDosPathNameToNtPathName_U failed\n");
    InitializeObjectAttributes(&Attributes, &NtPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = CALL("NtCreateFile", PTR(&File), LONG_ARGUMENT(GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE | DELETE),
                  PTR(&Attributes), PTR(&Iosb), 0, LONG_ARGUMENT(FILE_ATTRIBUTE_NORMAL), LONG_ARGUMENT(0),
                  LONG_ARGUMENT(FILE_OPEN), LONG_ARGUMENT(FILE_SYNCHRONOUS_IO_NONALERT | FILE_DELETE_ON_CLOSE), 0,
                  LONG_ARGUMENT(0));
    ok_ntstatus(Status, STATUS_SUCCESS);
    RtlFreeUnicodeString(&NtPath);
    if (NT_SUCCESS(Status))
    {
        TestLockedFile(File);
        NtClose(File);
        ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "Argument 9 of 11 is lost\n");
    }

    GetWindowsDirectoryW(Directory, RTL_NUMBER_OF(Directory));
    File = CreateFileW(Directory, FILE_LIST_DIRECTORY | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    RtlInitUnicodeString(&Name, L"System32");
    Entry = (PFILE_DIRECTORY_INFORMATION)Buffer;
    for (i = 0; i < 3; i++)
    {
        Status = CALL("NtQueryDirectoryFile", PTR(File), 0, 0, 0, PTR(&Iosb), PTR(Buffer),
                      LONG_ARGUMENT(sizeof(Buffer)), LONG_ARGUMENT(FileDirectoryInformation), BYTE_ARGUMENT(TRUE),
                      PTR(&Name), BYTE_ARGUMENT(i == 2));
        ok_ntstatus(Status, i == 1 ? STATUS_NO_MORE_FILES : STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(Entry->FileNameLength == Name.Length && !_wcsnicmp(Entry->FileName, Name.Buffer, 8),
               "Argument 10 of 11: got a name of %lu bytes\n", Entry->FileNameLength);
        }
    }
    CloseHandle(File);
}

static VOID
TestSection(VOID)
{
    MEMORY_BASIC_INFORMATION Memory;
    LARGE_INTEGER Size, Offset;
    PVOID Base = NULL;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;
    HANDLE Section = NULL;

    Size.QuadPart = 0x20000;
    Status = CALL("NtCreateSection", PTR(&Section), LONG_ARGUMENT(SECTION_ALL_ACCESS), 0, PTR(&Size),
                  LONG_ARGUMENT(PAGE_READWRITE), LONG_ARGUMENT(SEC_COMMIT), 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Offset.QuadPart = 0x10000;
    Status = CALL("NtMapViewOfSection", PTR(Section), PTR(NtCurrentProcess()), PTR(&Base), 0, 0, PTR(&Offset),
                  PTR(&ViewSize), LONG_ARGUMENT(ViewUnmap), LONG_ARGUMENT(0), LONG_ARGUMENT(PAGE_READONLY));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(ViewSize == 0x10000, "Argument 7 of 10: got %Ix\n", ViewSize);
        ok(VirtualQuery(Base, &Memory, sizeof(Memory)) != 0, "VirtualQuery failed, error %lu\n", GetLastError());
        ok(Memory.Protect == PAGE_READONLY, "Argument 10 of 10: got %lx\n", Memory.Protect);
        NtUnmapViewOfSection(NtCurrentProcess(), Base);
    }
    NtClose(Section);
}

static VOID
TestAccessCheck(VOID)
{
    static GUID Guids[2] = { { 1 }, { 2 } };
    OBJECT_TYPE_LIST Types[2] = { { ACCESS_OBJECT_GUID, 0, &Guids[0] }, { ACCESS_PROPERTY_SET_GUID, 0, &Guids[1] } };
    GENERIC_MAPPING Mapping = { 1, 2, 4, 7 };
    ACCESS_MASK Granted[3] = { 0xCCCCCCCC, 0xCCCCCCCC, 0xCCCCCCCC };
    NTSTATUS Results[3] = { 0x0CCCCCCC, 0x0CCCCCCC, 0x0CCCCCCC };
    SID_IDENTIFIER_AUTHORITY World = { SECURITY_WORLD_SID_AUTHORITY };
    SECURITY_DESCRIPTOR Descriptor;
    HANDLE ProcessToken, Token;
    UNICODE_STRING Name;
    UCHAR GenerateOnClose = 0xCC;
    NTSTATUS Status;
    SID Everyone = { SID_REVISION, 1 };

    Everyone.IdentifierAuthority = World;
    RtlInitUnicodeString(&Name, L"SyscallDirectCall");
    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Descriptor, &Everyone, FALSE);
    RtlSetGroupSecurityDescriptor(&Descriptor, &Everyone, FALSE);
    RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, NULL, FALSE);
    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &ProcessToken),
       "OpenProcessToken failed, error %lu\n", GetLastError());
    ok(DuplicateToken(ProcessToken, SecurityImpersonation, &Token), "DuplicateToken failed, error %lu\n",
       GetLastError());
    Status = CALL("NtAccessCheckByTypeResultListAndAuditAlarmByHandle", PTR(&Name), 0x1234, PTR(Token), PTR(&Name),
                  PTR(&Name), PTR(&Descriptor), 0, LONG_ARGUMENT(5), LONG_ARGUMENT(AuditEventDirectoryServiceAccess),
                  LONG_ARGUMENT(AUDIT_ALLOW_NO_PRIVILEGE), PTR(Types), LONG_ARGUMENT(2), PTR(&Mapping),
                  BYTE_ARGUMENT(FALSE), PTR(Granted), PTR(Results), PTR(&GenerateOnClose));
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Granted[0] == 5 && Granted[1] == 5 && Granted[2] == 0xCCCCCCCC, "Argument 15 of 17: got %lx, %lx, %lx\n",
       Granted[0], Granted[1], Granted[2]);
    ok(Results[0] == STATUS_SUCCESS && Results[1] == STATUS_SUCCESS && Results[2] == 0x0CCCCCCC,
       "Argument 16 of 17: got %lx, %lx, %lx\n", Results[0], Results[1], Results[2]);
    ok(GenerateOnClose == FALSE, "Argument 17 of 17: got %x\n", GenerateOnClose);
    CloseHandle(Token);
    CloseHandle(ProcessToken);
}

START_TEST(SyscallDirectCall)
{
    TestSection();
    TestObjects();
    TestMailslotAndPipe();
    TestFiles();
    TestAccessCheck();
}
