/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs RtlTokenMembership under the tokens it asks about
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndk/psfuncs.h>
#include <ndk/sefuncs.h>

#ifndef PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY
#define PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY ProcThreadAttributeValue(15, FALSE, TRUE, FALSE)
#endif
#ifndef PROCESS_CREATION_ALL_APPLICATION_PACKAGES_OPT_OUT
#define PROCESS_CREATION_ALL_APPLICATION_PACKAGES_OPT_OUT 0x01
#endif
#ifndef SE_TCB_PRIVILEGE
#define SE_TCB_PRIVILEGE 7
#endif

/* For which flags a token is a member: one bit for every value from 0 to 3 */
#define NEVER 0x0
#define ALWAYS 0xF
#define WITH_ANY_FLAG 0xE
#define WITH_LPAC_FLAG 0xC

static SID Everyone = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};

/* What NtSetInformationToken takes for TokenSecurityAttributes */
typedef struct
{
    UNICODE_STRING Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    PULONG64 Values;
} TOKEN_ATTRIBUTE;

typedef struct
{
    USHORT Version;
    USHORT Reserved;
    ULONG AttributeCount;
    TOKEN_ATTRIBUTE *Attributes;
} TOKEN_ATTRIBUTES;

typedef struct
{
    TOKEN_ATTRIBUTES *Attributes;
    PULONG Operations;
} TOKEN_ATTRIBUTES_AND_OPERATIONS;

#define TOKEN_ATTRIBUTE_ADD 2

/* What the user-mode function says about the token of the thread, which it opens as that thread, and about a handle to it */
static
VOID
CheckUserMode(
    _In_ PCSTR Test,
    _In_ HANDLE Token,
    _In_ NTSTATUS OfThread,
    _In_ ULONG Members)
{
    ULONG Flags;
    BOOLEAN Member;
    NTSTATUS Status;

    for (Flags = 0; Flags <= CTMF_VALID_FLAGS; Flags++)
    {
        Member = 0xa5;
        Status = RtlCheckTokenMembershipEx(NULL, &Everyone, Flags, &Member);
        ok(Status == OfThread, "%s, thread, flags %lu: status %08lx, expected %08lx\n", Test, Flags, Status, OfThread);
        ok(Member == (NT_SUCCESS(OfThread) ? (Members >> Flags) & 1 : 0), "%s, thread, flags %lu: member %u\n", Test, Flags, Member);

        Member = 0xa5;
        Status = RtlCheckTokenMembershipEx(Token, &Everyone, Flags, &Member);
        ok(Status == STATUS_SUCCESS, "%s, handle, flags %lu: status %08lx\n", Test, Flags, Status);
        ok(Member == ((Members >> Flags) & 1), "%s, handle, flags %lu: member %u\n", Test, Flags, Member);
    }
}

static
VOID
RunAs(
    _In_ PCSTR Test,
    _In_ HANDLE Token,
    _In_ SECURITY_IMPERSONATION_LEVEL Level,
    _In_ NTSTATUS OfThread,
    _In_ ULONG Members)
{
    SECURITY_QUALITY_OF_SERVICE Qos = {sizeof(Qos), Level, SECURITY_STATIC_TRACKING, FALSE};
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Copy, None = NULL;
    NTSTATUS Status;
    DWORD Error;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Attributes.SecurityQualityOfService = &Qos;
    Status = NtDuplicateToken(Token, TOKEN_IMPERSONATE | TOKEN_QUERY, &Attributes, FALSE, TokenImpersonation, &Copy);
    ok(Status == STATUS_SUCCESS, "%s: NtDuplicateToken %08lx\n", Test, Status);
    if (!NT_SUCCESS(Status)) return;

    Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Copy, sizeof(Copy));
    ok(Status == STATUS_SUCCESS, "%s: ThreadImpersonationToken %08lx\n", Test, Status);
    if (NT_SUCCESS(Status))
    {
        if (Members != WITH_LPAC_FLAG) CheckUserMode(Test, Copy, OfThread, Members);
        Error = KmtRunKernelTest(Test);
        Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &None, sizeof(None));
        ok(Status == STATUS_SUCCESS, "%s: back to the process %08lx\n", Test, Status);
        ok(Error == ERROR_SUCCESS, "%s: error %lu\n", Test, Error);
    }
    NtClose(Copy);
}

/* A system without the services that containers need cannot start a process in one, but can mark a token */
static
VOID
RunAsMarked(
    _In_ HANDLE Container)
{
    ULONG Add = TOKEN_ATTRIBUTE_ADD;
    ULONG64 Yes = 1;
    TOKEN_ATTRIBUTE Mark = {RTL_CONSTANT_STRING(L"WIN://NOALLAPPPKG"), CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64, 0, 0, 1, &Yes};
    TOKEN_ATTRIBUTES List = {CLAIM_SECURITY_ATTRIBUTES_INFORMATION_VERSION_V1, 0, 1, &Mark};
    TOKEN_ATTRIBUTES_AND_OPERATIONS Change = {&List, &Add};
    BOOLEAN Enabled;
    NTSTATUS Status;

    Status = RtlAdjustPrivilege(SE_TCB_PRIVILEGE, TRUE, FALSE, &Enabled);
    ok(Status == STATUS_SUCCESS, "SeTcbPrivilege: %08lx\n", Status);
    Status = NtSetInformationToken(Container, TokenSecurityAttributes, &Change, sizeof(Change));
    ok(Status == STATUS_SUCCESS, "TokenSecurityAttributes: %08lx\n", Status);
    if (NT_SUCCESS(Status)) RunAs("RtlTokenMembershipLpac", Container, SecurityImpersonation, STATUS_ACCESS_DENIED, WITH_LPAC_FLAG);
}

static
VOID
RunFiltered(
    _In_ PCSTR Test,
    _In_ HANDLE Token,
    _In_opt_ PTOKEN_GROUPS Disabled,
    _In_opt_ PTOKEN_GROUPS Restricting,
    _In_ NTSTATUS OfThread,
    _In_ ULONG Members)
{
    HANDLE Filtered;
    NTSTATUS Status;

    Status = NtFilterToken(Token, 0, Disabled, NULL, Restricting, &Filtered);
    ok(Status == STATUS_SUCCESS, "%s: NtFilterToken %08lx\n", Test, Status);
    if (!NT_SUCCESS(Status)) return;
    RunAs(Test, Filtered, SecurityImpersonation, OfThread, Members);
    NtClose(Filtered);
}

static
VOID
RunAsLessPrivileged(
    _In_ HANDLE Container,
    _In_ PSID Package,
    _In_ PSID_AND_ATTRIBUTES Capability)
{
    SECURITY_CAPABILITIES Capabilities = {Package, Capability, 1, 0};
    DWORD OptOut = PROCESS_CREATION_ALL_APPLICATION_PACKAGES_OPT_OUT;
    ULONG64 List[32];
    SIZE_T Size = sizeof(List);
    STARTUPINFOEXW Startup = {{sizeof(Startup)}};
    PROCESS_INFORMATION Process;
    WCHAR Program[MAX_PATH];
    HANDLE Token;
    BOOL Result;

    Startup.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)List;
    Result = InitializeProcThreadAttributeList(Startup.lpAttributeList, 2, 0, &Size);
    ok(Result, "InitializeProcThreadAttributeList: %lu, %Iu bytes\n", GetLastError(), Size);
    if (!Result) return;
    Result = UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
                                       &Capabilities, sizeof(Capabilities), NULL, NULL);
    ok(Result, "PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES: %lu\n", GetLastError());
    Result = UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY,
                                       &OptOut, sizeof(OptOut), NULL, NULL);
    ok(Result, "PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY: %lu\n", GetLastError());

    GetSystemDirectoryW(Program, MAX_PATH);
    wcscat(Program, L"\\cmd.exe");
    Result = CreateProcessW(Program, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                            NULL, NULL, &Startup.StartupInfo, &Process);
    ok(Result || GetLastError() == ERROR_GEN_FAILURE, "CreateProcess: %lu\n", GetLastError());
    if (!Result)
    {
        RunAsMarked(Container);
    }
    else
    {
        Result = OpenProcessToken(Process.hProcess, TOKEN_DUPLICATE | TOKEN_QUERY, &Token);
        ok(Result, "OpenProcessToken: %lu\n", GetLastError());
        if (Result)
        {
            RunAs("RtlTokenMembershipLpac", Token, SecurityImpersonation, STATUS_ACCESS_DENIED, WITH_LPAC_FLAG);
            CloseHandle(Token);
        }
        TerminateProcess(Process.hProcess, 0);
        WaitForSingleObject(Process.hProcess, INFINITE);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
}

START_TEST(RtlTokenMembership)
{
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_APP_PACKAGE_AUTHORITY};
    ULONG PackageBuffer[SECURITY_MAX_SID_SIZE / sizeof(ULONG)], CapabilityBuffer[SECURITY_MAX_SID_SIZE / sizeof(ULONG)];
    SID_AND_ATTRIBUTES Capability = {CapabilityBuffer, SE_GROUP_ENABLED};
    SID Nobody = {SID_REVISION, 1, {SECURITY_NULL_SID_AUTHORITY}, {SECURITY_NULL_RID}};
    struct
    {
        ULONG GroupCount;
        SID_AND_ATTRIBUTES Groups[2];
    } List = {1, {{&Everyone, 0}, {&Nobody, 0}}};
    C_ASSERT(FIELD_OFFSET(TOKEN_GROUPS, Groups) == sizeof(PVOID));
    HANDLE Process, Container;
    NTSTATUS Status;
    ULONG i;

    RtlInitializeSid(PackageBuffer, &Authority, SECURITY_APP_PACKAGE_RID_COUNT);
    *RtlSubAuthoritySid(PackageBuffer, 0) = SECURITY_APP_PACKAGE_BASE_RID;
    for (i = 1; i < SECURITY_APP_PACKAGE_RID_COUNT; i++)
        *RtlSubAuthoritySid(PackageBuffer, i) = i;
    RtlInitializeSid(CapabilityBuffer, &Authority, 2);
    *RtlSubAuthoritySid(CapabilityBuffer, 0) = SECURITY_CAPABILITY_BASE_RID;
    *RtlSubAuthoritySid(CapabilityBuffer, 1) = SECURITY_CAPABILITY_INTERNET_CLIENT;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &Process);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = NtCreateLowBoxToken(&Container, Process, TOKEN_ALL_ACCESS, NULL, PackageBuffer, 1, &Capability, 0, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        RunAs("RtlTokenMembership", Container, SecurityImpersonation, STATUS_ACCESS_DENIED, WITH_ANY_FLAG);
        RunAsLessPrivileged(Container, PackageBuffer, &Capability);
        NtClose(Container);
    }
    RunAs("RtlTokenMembershipLevel", Process, SecurityIdentification, STATUS_BAD_IMPERSONATION_LEVEL, ALWAYS);
    RunFiltered("RtlTokenMembershipDenied", Process, (PTOKEN_GROUPS)&List, NULL, STATUS_SUCCESS, NEVER);
    List.GroupCount = 2;
    RunFiltered("RtlTokenMembershipRestricted", Process, NULL, (PTOKEN_GROUPS)&List, STATUS_ACCESS_DENIED, ALWAYS);
    NtClose(Process);
}
