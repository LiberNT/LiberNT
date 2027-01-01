/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the token classes that only the system may set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <tlhelp32.h>

#define POLICY_LENGTH 30

#ifndef PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY
#define PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY 0x0002000E
#endif
#define TEST_PRIVATE_NAMESPACE 0x10000
#define TEST_NO_CHILD_PROCESS 0x80000
#define TEST_NO_CHILD_PROCESS_UNLESS_SECURE 0x100000

static BOOLEAN
SetPrivilege(ULONG Privilege, BOOLEAN Enable)
{
    BOOLEAN Old;

    return NT_SUCCESS(RtlAdjustPrivilege(Privilege, Enable, TRUE, &Old));
}

static BOOLEAN
BorrowSystemToken(VOID)
{
    PROCESSENTRY32W Entry = {sizeof(Entry)};
    HANDLE Snapshot, Process, Token, Copy;
    BOOLEAN Old, Found = FALSE;
    BOOL More;

    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &Old);
    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    for (More = Process32FirstW(Snapshot, &Entry); More && !Found; More = Process32NextW(Snapshot, &Entry))
    {
        Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Entry.th32ProcessID);
        if (!Process)
            continue;
        if (OpenProcessToken(Process, TOKEN_DUPLICATE, &Token))
        {
            if (DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Copy))
            {
                Found = SetThreadToken(NULL, Copy) && SetPrivilege(SE_TCB_PRIVILEGE, TRUE) && SetPrivilege(SE_SECURITY_PRIVILEGE, TRUE);
                if (!Found)
                    SetThreadToken(NULL, NULL);
                CloseHandle(Copy);
            }
            CloseHandle(Token);
        }
        CloseHandle(Process);
    }
    CloseHandle(Snapshot);
    return Found;
}

static HANDLE
Copy(HANDLE Token, TOKEN_TYPE Type)
{
    HANDLE New = NULL;

    ok(DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, Type, &New), "DuplicateTokenEx failed %lu\n", GetLastError());
    return New;
}

static HANDLE
CopyOwn(VOID)
{
    HANDLE Thread = NULL, New;

    ok(OpenThreadToken(GetCurrentThread(), TOKEN_DUPLICATE, TRUE, &Thread), "OpenThreadToken failed %lu\n", GetLastError());
    New = Copy(Thread, TokenPrimary);
    CloseHandle(Thread);
    return New;
}

static ULONG
Flags(HANDLE Token)
{
    static ULONG64 Buffer[4096];
    ULONG Size;
    NTSTATUS Status = NtQueryInformationToken(Token, TokenAccessInformation, Buffer, sizeof(Buffer), &Size);

    ok(Status == STATUS_SUCCESS, "TokenAccessInformation returned 0x%lx\n", Status);
    return ((PTOKEN_ACCESS_INFORMATION)Buffer)->Flags;
}

static ULONG
ModifiedId(HANDLE Token)
{
    TOKEN_STATISTICS Data = {{0}};
    ULONG Size;
    NTSTATUS Status = NtQueryInformationToken(Token, TokenStatistics, &Data, sizeof(Data), &Size);

    ok(Status == STATUS_SUCCESS, "TokenStatistics returned 0x%lx\n", Status);
    return Data.ModifiedId.LowPart;
}

static VOID
TestFlagArguments(ULONG Class)
{
    HANDLE Token = CopyOwn(), Weak = NULL;
    ULONG64 Space[2] = {1};
    ULONG Length, Id = ModifiedId(Token);
    NTSTATUS Status;

    for (Length = 0; Length <= sizeof(Space); Length++)
    {
        if (Length == sizeof(ULONG)) continue;
        Status = NtSetInformationToken(Token, Class, Space, Length);
        ok(Status == STATUS_INFO_LENGTH_MISMATCH, "class %lu with %lu bytes returned 0x%lx\n", Class, Length, Status);
    }
    Status = NtSetInformationToken(Token, Class, NULL, sizeof(ULONG));
    ok(Status == STATUS_ACCESS_VIOLATION, "class %lu without a buffer returned 0x%lx\n", Class, Status);
    Status = NtSetInformationToken(Token, Class, (PUCHAR)Space + 1, sizeof(ULONG));
    ok(Status == STATUS_DATATYPE_MISALIGNMENT, "class %lu unaligned returned 0x%lx\n", Class, Status);
    Status = NtSetInformationToken(NULL, Class, Space, sizeof(ULONG));
    ok(Status == STATUS_INVALID_HANDLE, "class %lu without a token returned 0x%lx\n", Class, Status);

    ok(DuplicateHandle(GetCurrentProcess(), Token, GetCurrentProcess(), &Weak, TOKEN_ALL_ACCESS & ~TOKEN_ADJUST_DEFAULT, FALSE, 0),
       "DuplicateHandle failed %lu\n", GetLastError());
    Status = NtSetInformationToken(Weak, Class, Space, sizeof(ULONG));
    ok(Status == STATUS_ACCESS_DENIED, "class %lu without the right returned 0x%lx\n", Class, Status);
    CloseHandle(Weak);

    SetPrivilege(SE_TCB_PRIVILEGE, FALSE);
    Status = NtSetInformationToken(Token, Class, Space, sizeof(ULONG));
    ok(Status == STATUS_PRIVILEGE_NOT_HELD, "class %lu without the privilege returned 0x%lx\n", Class, Status);
    SetPrivilege(SE_TCB_PRIVILEGE, TRUE);

    ok(ModifiedId(Token) == Id, "class %lu modified the token it refused\n", Class);
    CloseHandle(Token);
}

static VOID
TestPrivateNameSpace(VOID)
{
    static const ULONG Values[] = {1, 1, 0, 0, 2, 0x80000000, 0};
    HANDLE Token = CopyOwn(), Second;
    ULONG Index, Value, Size, Id;
    NTSTATUS Status;

    TestFlagArguments(TokenPrivateNameSpace);

    for (Index = 0; Index < RTL_NUMBER_OF(Values); Index++)
    {
        Id = ModifiedId(Token);
        Value = Values[Index];
        Status = NtSetInformationToken(Token, TokenPrivateNameSpace, &Value, sizeof(Value));
        ok(Status == STATUS_SUCCESS, "[%lu] set returned 0x%lx\n", Index, Status);
        ok(ModifiedId(Token) != Id, "[%lu] the modified id stayed\n", Index);

        Value = 0xdead;
        Status = NtQueryInformationToken(Token, TokenPrivateNameSpace, &Value, sizeof(Value), &Size);
        ok(Status == STATUS_SUCCESS, "[%lu] query returned 0x%lx\n", Index, Status);
        ok(Value == (Values[Index] != 0), "[%lu] value %lu\n", Index, Value);
        ok(((Flags(Token) & TEST_PRIVATE_NAMESPACE) != 0) == (Values[Index] != 0), "[%lu] flags 0x%lx\n", Index, Flags(Token));

        Second = Copy(Token, Index & 1 ? TokenImpersonation : TokenPrimary);
        Status = NtQueryInformationToken(Second, TokenPrivateNameSpace, &Value, sizeof(Value), &Size);
        ok(Status == STATUS_SUCCESS, "[%lu] query of a copy returned 0x%lx\n", Index, Status);
        ok(Value == (Values[Index] != 0), "[%lu] value %lu in a copy\n", Index, Value);
        CloseHandle(Second);
    }
    CloseHandle(Token);
}

/* The token of a process that was started with a child process policy */
static HANDLE
RestrictedToken(DWORD Policy)
{
    STARTUPINFOEXW Startup = {{sizeof(Startup)}};
    PROCESS_INFORMATION Process;
    WCHAR Application[MAX_PATH];
    HANDLE Token = NULL, New = NULL;
    SIZE_T Size = 0;
    BOOL Success;

    GetModuleFileNameW(NULL, Application, RTL_NUMBER_OF(Application));
    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size);
    ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &Policy, sizeof(Policy), NULL, NULL),
       "UpdateProcThreadAttribute failed %lu\n", GetLastError());
    Success = CreateProcessW(Application, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                             &Startup.StartupInfo, &Process);
    ok(Success, "CreateProcessW failed %lu\n", GetLastError());
    if (Success)
    {
        ok(OpenProcessToken(Process.hProcess, TOKEN_ALL_ACCESS, &Token), "OpenProcessToken failed %lu\n", GetLastError());
        New = Copy(Token, TokenPrimary);
        CloseHandle(Token);
        TerminateProcess(Process.hProcess, 0);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Startup.lpAttributeList);
    return New;
}

static VOID
TestChildProcessFlags(VOID)
{
    static const ULONG Ignored[] = {1, 2, 4, 0x80000, 0xffffffff};
    static const struct { DWORD Policy; ULONG Flags; } Cases[] =
    {
        {1, TEST_NO_CHILD_PROCESS},
        {4, 0},
        {5, TEST_NO_CHILD_PROCESS | TEST_NO_CHILD_PROCESS_UNLESS_SECURE},
    };
    const ULONG Mask = TEST_NO_CHILD_PROCESS | TEST_NO_CHILD_PROCESS_UNLESS_SECURE;
    ULONG Index, Try, Value, Size, Id;
    HANDLE Token;
    NTSTATUS Status;

    TestFlagArguments(TokenChildProcessFlags);

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        Token = RestrictedToken(Cases[Index].Policy);
        if (!Token) continue;

        ok((Flags(Token) & Mask) == Cases[Index].Flags, "policy %lu gave 0x%lx\n", Cases[Index].Policy, Flags(Token));
        Status = NtQueryInformationToken(Token, TokenChildProcessFlags, &Value, sizeof(Value), &Size);
        ok(Status == STATUS_INVALID_INFO_CLASS, "query returned 0x%lx\n", Status);

        Id = ModifiedId(Token);
        for (Try = 0; Try < RTL_NUMBER_OF(Ignored); Try++)
        {
            Value = Ignored[Try];
            Status = NtSetInformationToken(Token, TokenChildProcessFlags, &Value, sizeof(Value));
            ok(Status == STATUS_SUCCESS, "0x%lx returned 0x%lx\n", Value, Status);
        }
        ok((Flags(Token) & Mask) == Cases[Index].Flags, "other values changed policy %lu to 0x%lx\n", Cases[Index].Policy, Flags(Token));
        ok(ModifiedId(Token) == Id, "other values modified the token\n");

        Value = 0;
        Status = NtSetInformationToken(Token, TokenChildProcessFlags, &Value, sizeof(Value));
        ok(Status == STATUS_SUCCESS, "0 returned 0x%lx\n", Status);
        ok((Flags(Token) & Mask) == (Cases[Index].Flags & ~TEST_NO_CHILD_PROCESS), "0 changed policy %lu to 0x%lx\n",
           Cases[Index].Policy, Flags(Token));
        ok((ModifiedId(Token) != Id) == ((Cases[Index].Flags & TEST_NO_CHILD_PROCESS) != 0), "policy %lu: wrong modified id\n",
           Cases[Index].Policy);
        CloseHandle(Token);
    }
}

static VOID
CheckPolicy(HANDLE Token, const UCHAR *Expected, PCSTR What)
{
    ULONG Buffer[16];
    ULONG Size = 0;
    NTSTATUS Status = NtQueryInformationToken(Token, TokenAuditPolicy, Buffer, sizeof(Buffer), &Size);

    ok(Status == STATUS_SUCCESS, "%s: query returned 0x%lx\n", What, Status);
    ok(Size == POLICY_LENGTH, "%s: length %lu\n", What, Size);
    ok(RtlEqualMemory(Buffer, Expected, POLICY_LENGTH), "%s: another policy came back\n", What);
}

static VOID
TestAuditPolicy(VOID)
{
    static const ULONG Lengths[] = {0, 1, 29, 30, 31, 40};
    static const UCHAR None[POLICY_LENGTH] = {0};
    DECLSPEC_ALIGN(8) UCHAR Policy[40], Other[40];
    HANDLE Token, Early, Late, Weak = NULL, Filtered = NULL;
    PUCHAR Pages;
    ULONG Index, Id;
    NTSTATUS Status;

    for (Index = 0; Index < sizeof(Policy); Index++)
    {
        Policy[Index] = (UCHAR)(Index * 17 + 1);
        Other[Index] = 0x22;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Lengths); Index++)
    {
        Token = CopyOwn();
        CheckPolicy(Token, None, "a fresh token");
        Early = Copy(Token, TokenPrimary);
        Id = ModifiedId(Token);
        Status = NtSetInformationToken(Token, TokenAuditPolicy, Policy, Lengths[Index]);
        ok(Status == STATUS_SUCCESS, "length %lu returned 0x%lx\n", Lengths[Index], Status);
        ok(ModifiedId(Token) != Id, "length %lu: the modified id stayed\n", Lengths[Index]);
        CheckPolicy(Token, Policy, "a set policy");

        Id = ModifiedId(Token);
        Status = NtSetInformationToken(Token, TokenAuditPolicy, Other, POLICY_LENGTH);
        ok(Status == STATUS_INVALID_PARAMETER, "a second policy returned 0x%lx\n", Status);
        ok(ModifiedId(Token) == Id, "a refused policy modified the token\n");
        CheckPolicy(Token, Policy, "a refused policy");

        Late = Copy(Token, Index & 1 ? TokenImpersonation : TokenPrimary);
        CheckPolicy(Late, Policy, "a later copy");
        Status = NtSetInformationToken(Late, TokenAuditPolicy, Other, POLICY_LENGTH);
        ok(Status == STATUS_INVALID_PARAMETER, "a second policy in a copy returned 0x%lx\n", Status);
        CloseHandle(Late);
        ok(CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL, &Filtered), "CreateRestrictedToken failed %lu\n", GetLastError());
        CheckPolicy(Filtered, Policy, "a filtered token");
        CloseHandle(Filtered);

        CheckPolicy(Early, None, "an earlier copy");
        Status = NtSetInformationToken(Early, TokenAuditPolicy, Other, POLICY_LENGTH);
        ok(Status == STATUS_SUCCESS, "an earlier copy returned 0x%lx\n", Status);
        CheckPolicy(Early, Other, "a set earlier copy");
        CloseHandle(Early);
        CloseHandle(Token);
    }

    for (Index = 0; Index <= POLICY_LENGTH; Index += POLICY_LENGTH)
    {
        Token = CopyOwn();
        Status = NtSetInformationToken(Token, TokenAuditPolicy, NULL, Index);
        ok(Status == STATUS_SUCCESS, "no policy with length %lu returned 0x%lx\n", Index, Status);
        CheckPolicy(Token, None, "no policy");
        Status = NtSetInformationToken(Token, TokenAuditPolicy, Policy, POLICY_LENGTH);
        ok(Status == STATUS_INVALID_PARAMETER, "a policy after none returned 0x%lx\n", Status);
        CloseHandle(Token);
    }

    Token = CopyOwn();
    for (Index = 0; Index <= POLICY_LENGTH; Index += POLICY_LENGTH)
    {
        Status = NtSetInformationToken(Token, TokenAuditPolicy, Policy + 1, Index);
        ok(Status == STATUS_DATATYPE_MISALIGNMENT, "unaligned with length %lu returned 0x%lx\n", Index, Status);
        Status = NtSetInformationToken(NULL, TokenAuditPolicy, Policy, Index);
        ok(Status == STATUS_INVALID_HANDLE, "no token with length %lu returned 0x%lx\n", Index, Status);
    }
    Status = NtSetInformationToken(NULL, TokenAuditPolicy, Policy + 1, 0);
    ok(Status == STATUS_INVALID_HANDLE, "unaligned and empty without a token returned 0x%lx\n", Status);
    Status = NtSetInformationToken(NULL, TokenAuditPolicy, Policy + 1, POLICY_LENGTH);
    ok(Status == STATUS_DATATYPE_MISALIGNMENT, "unaligned without a token returned 0x%lx\n", Status);

    ok(DuplicateHandle(GetCurrentProcess(), Token, GetCurrentProcess(), &Weak, TOKEN_ALL_ACCESS & ~TOKEN_ADJUST_DEFAULT, FALSE, 0),
       "DuplicateHandle failed %lu\n", GetLastError());
    Status = NtSetInformationToken(Weak, TokenAuditPolicy, Policy, POLICY_LENGTH);
    ok(Status == STATUS_ACCESS_DENIED, "without the right: 0x%lx\n", Status);
    CloseHandle(Weak);

    Pages = VirtualAlloc(NULL, 2 * PAGE_SIZE, MEM_RESERVE, PAGE_NOACCESS);
    ok(VirtualAlloc(Pages, PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE) != NULL, "VirtualAlloc failed %lu\n", GetLastError());
    for (Index = 0; Index <= POLICY_LENGTH; Index += POLICY_LENGTH)
    {
        Status = NtSetInformationToken(Token, TokenAuditPolicy, Pages + PAGE_SIZE - 28, Index);
        ok(Status == STATUS_ACCESS_VIOLATION, "28 readable bytes with length %lu returned 0x%lx\n", Index, Status);
        Status = NtSetInformationToken(Token, TokenAuditPolicy, Pages + PAGE_SIZE, Index);
        ok(Status == STATUS_ACCESS_VIOLATION, "no readable bytes with length %lu returned 0x%lx\n", Index, Status);
    }
    CheckPolicy(Token, None, "a policy that could not be read");

    SetPrivilege(SE_TCB_PRIVILEGE, FALSE);
    Status = NtSetInformationToken(Token, TokenAuditPolicy, Pages + PAGE_SIZE, POLICY_LENGTH);
    ok(Status == STATUS_PRIVILEGE_NOT_HELD, "without the privilege: 0x%lx\n", Status);
    Status = NtSetInformationToken(Token, TokenAuditPolicy, Policy + 1, 0);
    ok(Status == STATUS_PRIVILEGE_NOT_HELD, "unaligned and empty without the privilege: 0x%lx\n", Status);
    SetPrivilege(SE_TCB_PRIVILEGE, TRUE);

    RtlFillMemory(Pages, PAGE_SIZE, 0x5a);
    Status = NtSetInformationToken(Token, TokenAuditPolicy, Pages + PAGE_SIZE - 32, 0);
    ok(Status == STATUS_SUCCESS, "32 readable bytes returned 0x%lx\n", Status);
    CheckPolicy(Token, Pages, "a policy at the end of a page");
    Status = NtSetInformationToken(Token, TokenAuditPolicy, Pages + PAGE_SIZE, POLICY_LENGTH);
    ok(Status == STATUS_INVALID_PARAMETER, "an unreadable second policy returned 0x%lx\n", Status);
    Status = NtSetInformationToken(Token, TokenAuditPolicy, Policy + 1, 0);
    ok(Status == STATUS_INVALID_PARAMETER, "an unaligned and empty second policy returned 0x%lx\n", Status);

    VirtualFree(Pages, 0, MEM_RELEASE);
    CloseHandle(Token);
}

static NTSTATUS
SetLevel(HANDLE Token, ULONG Level)
{
    static SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    ULONG Sid[SECURITY_MAX_SID_SIZE / sizeof(ULONG)];
    TOKEN_MANDATORY_LABEL Label = {{Sid, SE_GROUP_INTEGRITY}};

    RtlInitializeSid(Sid, &Authority, 1);
    *RtlSubAuthoritySid(Sid, 0) = Level;
    return NtSetInformationToken(Token, TokenIntegrityLevel, &Label, sizeof(Label));
}

static ULONG
Level(HANDLE Token)
{
    ULONG64 Buffer[(sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE) / sizeof(ULONG64) + 1];
    ULONG Size;
    NTSTATUS Status = NtQueryInformationToken(Token, TokenIntegrityLevel, Buffer, sizeof(Buffer), &Size);

    ok(Status == STATUS_SUCCESS, "TokenIntegrityLevel returned 0x%lx\n", Status);
    return NT_SUCCESS(Status) ? *RtlSubAuthoritySid(((PTOKEN_MANDATORY_LABEL)Buffer)->Label.Sid, 0) : MAXULONG;
}

static VOID
TestIntegrityLevel(VOID)
{
    static const ULONG Levels[] =
    {
        SECURITY_MANDATORY_UNTRUSTED_RID, SECURITY_MANDATORY_LOW_RID, SECURITY_MANDATORY_LOW_RID + 1,
        SECURITY_MANDATORY_MEDIUM_RID, SECURITY_MANDATORY_HIGH_RID, SECURITY_MANDATORY_SYSTEM_RID,
        SECURITY_MANDATORY_SYSTEM_RID + 1, SECURITY_MANDATORY_PROTECTED_PROCESS_RID
    };
    ULONG Index, Trusted, Id;
    NTSTATUS Status, Expected;
    HANDLE Token;

    for (Trusted = 0; Trusted <= 1; Trusted++)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Levels); Index++)
        {
            Token = CopyOwn();
            Status = SetLevel(Token, SECURITY_MANDATORY_LOW_RID);
            ok(Status == STATUS_SUCCESS, "lowering returned 0x%lx\n", Status);
            Id = ModifiedId(Token);

            if (Levels[Index] > SECURITY_MANDATORY_SYSTEM_RID) Expected = STATUS_INVALID_LABEL;
            else if (Levels[Index] > SECURITY_MANDATORY_LOW_RID && !Trusted) Expected = STATUS_PRIVILEGE_NOT_HELD;
            else Expected = STATUS_SUCCESS;

            if (!Trusted) SetPrivilege(SE_TCB_PRIVILEGE, FALSE);
            Status = SetLevel(Token, Levels[Index]);
            if (!Trusted) SetPrivilege(SE_TCB_PRIVILEGE, TRUE);

            ok(Status == Expected, "level 0x%lx, privilege %lu: 0x%lx, expected 0x%lx\n", Levels[Index], Trusted, Status, Expected);
            ok(Level(Token) == (NT_SUCCESS(Expected) ? Levels[Index] : SECURITY_MANDATORY_LOW_RID),
               "level 0x%lx, privilege %lu: the token is at 0x%lx\n", Levels[Index], Trusted, Level(Token));
            ok((ModifiedId(Token) != Id) == NT_SUCCESS(Expected), "level 0x%lx, privilege %lu: wrong modified id\n", Levels[Index], Trusted);
            CloseHandle(Token);
        }
    }
}

START_TEST(NtSetInformationTokenTcb)
{
    if (!BorrowSystemToken())
    {
        skip("No system process lends its token\n");
        return;
    }

    TestPrivateNameSpace();
    TestChildProcessFlags();
    TestAuditPolicy();
    TestIntegrityLevel();
    SetThreadToken(NULL, NULL);
}
