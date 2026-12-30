/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The system service with the most parameters, seventeen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifndef AUDIT_ALLOW_NO_PRIVILEGE
#define AUDIT_ALLOW_NO_PRIVILEGE 0x1
#endif

#define NODES 2

NTSYSCALLAPI
NTSTATUS
NTAPI
NtAccessCheckByTypeResultListAndAuditAlarmByHandle(
    _In_ PUNICODE_STRING SubsystemName,
    _In_opt_ PVOID HandleId,
    _In_ HANDLE ClientToken,
    _In_ PUNICODE_STRING ObjectTypeName,
    _In_ PUNICODE_STRING ObjectName,
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_opt_ PSID PrincipalSelfSid,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ AUDIT_EVENT_TYPE AuditType,
    _In_ ULONG Flags,
    _In_reads_opt_(ObjectTypeListLength) POBJECT_TYPE_LIST ObjectTypeList,
    _In_ ULONG ObjectTypeListLength,
    _In_ PGENERIC_MAPPING GenericMapping,
    _In_ BOOLEAN ObjectCreation,
    _Out_writes_(ObjectTypeListLength) PACCESS_MASK GrantedAccess,
    _Out_writes_(ObjectTypeListLength) PNTSTATUS AccessStatus,
    _Out_ PBOOLEAN GenerateOnClose);

static UNICODE_STRING Subsystem = RTL_CONSTANT_STRING(L"LiberNT tests");
static UNICODE_STRING TypeName = RTL_CONSTANT_STRING(L"Thing");
static UNICODE_STRING ObjectName = RTL_CONSTANT_STRING(L"Something");
static GENERIC_MAPPING Mapping = {1, 2, 4, 7};
static GUID Guids[NODES] =
{
    {0x12345678, 0x1234, 0x5678, {1, 2, 3, 4, 5, 6, 7, 8}},
    {0x23456789, 0x2345, 0x6789, {2, 3, 4, 5, 6, 7, 8, 9}},
};

static
HANDLE
OpenClient(VOID)
{
    SECURITY_QUALITY_OF_SERVICE Quality = {sizeof(Quality), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE};
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Process, Client = NULL;
    NTSTATUS Status;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_DUPLICATE, &Process);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return NULL;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Attributes.SecurityQualityOfService = &Quality;
    Status = NtDuplicateToken(Process, TOKEN_QUERY, &Attributes, FALSE, TokenImpersonation, &Client);
    ok_ntstatus(Status, STATUS_SUCCESS);
    NtClose(Process);
    return NT_SUCCESS(Status) ? Client : NULL;
}

START_TEST(AccessCheckAuditByHandle)
{
    static SID_IDENTIFIER_AUTHORITY WorldAuthority = {SECURITY_WORLD_SID_AUTHORITY};
    OBJECT_TYPE_LIST Types[NODES] = {{0, 0, &Guids[0]}, {1, 0, &Guids[1]}};
    ULONG SidBuffer[SECURITY_MAX_SID_SIZE / sizeof(ULONG)], AclBuffer[32];
    PSID World = SidBuffer;
    PACL Dacl = (PACL)AclBuffer;
    SECURITY_DESCRIPTOR Descriptor;
    ACCESS_MASK Granted[NODES];
    NTSTATUS Results[NODES], Status;
    HANDLE Client = OpenClient();
    BOOLEAN Generate;
    ULONG I;

    if (Client == NULL)
        return;

    ok_ntstatus(RtlInitializeSid(World, &WorldAuthority, 1), STATUS_SUCCESS);
    *RtlSubAuthoritySid(World, 0) = SECURITY_WORLD_RID;
    ok_ntstatus(RtlCreateAcl(Dacl, sizeof(AclBuffer), ACL_REVISION), STATUS_SUCCESS);
    ok_ntstatus(RtlAddAccessAllowedAce(Dacl, ACL_REVISION, 1, World), STATUS_SUCCESS);
    ok_ntstatus(RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION), STATUS_SUCCESS);
    ok_ntstatus(RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Dacl, FALSE), STATUS_SUCCESS);
    ok_ntstatus(RtlSetOwnerSecurityDescriptor(&Descriptor, World, FALSE), STATUS_SUCCESS);
    ok_ntstatus(RtlSetGroupSecurityDescriptor(&Descriptor, World, FALSE), STATUS_SUCCESS);

#define CHECK_ACCESS(Desired, GrantedAccess, Results, Generate) \
    NtAccessCheckByTypeResultListAndAuditAlarmByHandle(&Subsystem, NULL, Client, &TypeName, &ObjectName, &Descriptor, NULL, \
                                                       Desired, AuditEventObjectAccess, AUDIT_ALLOW_NO_PRIVILEGE, Types, NODES, \
                                                       &Mapping, FALSE, GrantedAccess, Results, Generate)

    memset(Granted, 0x55, sizeof(Granted));
    memset(Results, 0x55, sizeof(Results));
    Generate = 0x55;
    Status = CHECK_ACCESS(1, Granted, Results, &Generate);
    ok_ntstatus(Status, STATUS_SUCCESS);
    for (I = 0; I < NODES; ++I)
    {
        ok_hex(Granted[I], 1);
        ok_ntstatus(Results[I], STATUS_SUCCESS);
    }
    ok_int(Generate, FALSE);

    memset(Results, 0x55, sizeof(Results));
    Generate = 0x55;
    Status = CHECK_ACCESS(2, Granted, Results, &Generate);
    ok_ntstatus(Status, STATUS_SUCCESS);
    for (I = 0; I < NODES; ++I)
        ok_ntstatus(Results[I], STATUS_ACCESS_DENIED);
    ok_int(Generate, FALSE);

    ok_ntstatus(CHECK_ACCESS(1, NULL, Results, &Generate), STATUS_ACCESS_VIOLATION);
    ok_ntstatus(CHECK_ACCESS(1, Granted, NULL, &Generate), STATUS_ACCESS_VIOLATION);
    ok_ntstatus(CHECK_ACCESS(1, Granted, Results, NULL), STATUS_ACCESS_VIOLATION);
#undef CHECK_ACCESS

    NtClose(Client);
}
