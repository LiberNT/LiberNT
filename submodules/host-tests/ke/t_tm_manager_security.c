/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which rights a transaction manager gives the system, administrators and others when the kernel makes it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/tm/tm.c"
#include <hostrt.h>

typedef struct _SID_BUFFER
{
    ULONG Words[8];
} SID_BUFFER;

static SID_BUFFER System, Administrators, Users, Authenticated, World, Own;
PSID SeLocalSystemSid = &System;
PSID SeAliasAdminsSid = &Administrators;

static SECURITY_DESCRIPTOR Supplied;
static PSECURITY_DESCRIPTOR Passed;
static ULONG PassedAttributes;
static int Created;

NTSTATUS NTAPI ObCreateObjectType(PUNICODE_STRING TypeName, POBJECT_TYPE_INITIALIZER Initializer, PVOID Reserved,
                                  POBJECT_TYPE *ObjectType)
{
    *ObjectType = (POBJECT_TYPE)1;
    return STATUS_SUCCESS;
}

/* The tables of the namespaces are not used, and the pool of the run time library is the heap */
VOID NTAPI RtlInitializeGenericTableAvl(PRTL_AVL_TABLE Table, PRTL_AVL_COMPARE_ROUTINE CompareRoutine,
                                        PRTL_AVL_ALLOCATE_ROUTINE AllocateRoutine, PRTL_AVL_FREE_ROUTINE FreeRoutine,
                                        PVOID TableContext)
{
}

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }
PVOID NTAPI RtlpAllocateMemory(ULONG Bytes, ULONG Tag) { return malloc(Bytes); }
VOID NTAPI RtlpFreeMemory(PVOID Memory, ULONG Tag) { free(Memory); }

/* What the creation asks of the object manager is recorded, and no object is made */
NTSTATUS NTAPI ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES ObjectAttributes,
                              KPROCESSOR_MODE AccessMode, PVOID ParseContext, ULONG BodySize, ULONG PagedPoolCharge,
                              ULONG NonPagedPoolCharge, PVOID *Object)
{
    Created++;
    Passed = ObjectAttributes ? ObjectAttributes->SecurityDescriptor : NULL;
    PassedAttributes = ObjectAttributes ? ObjectAttributes->Attributes : 0;
    return STATUS_INSUFFICIENT_RESOURCES;
}

static VOID MakeSid(SID_BUFFER *Sid, UCHAR Authority, UCHAR Count, ULONG First, ULONG Second)
{
    SID_IDENTIFIER_AUTHORITY Identifier = { { 0, 0, 0, 0, 0, Authority } };

    HOST_CHECK(RtlInitializeSid(Sid, &Identifier, Count) == STATUS_SUCCESS);
    *RtlSubAuthoritySid(Sid, 0) = First;
    if (Count > 1)
        *RtlSubAuthoritySid(Sid, 1) = Second;
}

/* What the descriptor allows a token that holds this one SID. An object without a list of its own allows everything */
static ACCESS_MASK Allowed(PSECURITY_DESCRIPTOR Descriptor, PSID Sid)
{
    BOOLEAN Present = FALSE, Defaulted;
    ACCESS_MASK Mask = 0;
    PACL Dacl = NULL;
    ULONG Index;

    if (Descriptor == NULL)
        return TRANSACTIONMANAGER_ALL_ACCESS;
    if (!NT_SUCCESS(RtlGetDaclSecurityDescriptor(Descriptor, &Present, &Dacl, &Defaulted)) || !Present || Dacl == NULL)
        return TRANSACTIONMANAGER_ALL_ACCESS;
    for (Index = 0; Index < Dacl->AceCount; Index++)
    {
        PACCESS_ALLOWED_ACE Ace;

        if (!NT_SUCCESS(RtlGetAce(Dacl, Index, (PVOID *)&Ace)))
            break;
        if (Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && RtlEqualSid(&Ace->SidStart, Sid))
            Mask |= Ace->Mask;
    }
    return Mask;
}

/* The sum above is the whole answer only for a list that refuses nothing */
static BOOLEAN OnlyAllows(PSECURITY_DESCRIPTOR Descriptor)
{
    BOOLEAN Present = FALSE, Defaulted;
    PACL Dacl = NULL;
    ULONG Index;

    if (Descriptor == NULL ||
        !NT_SUCCESS(RtlGetDaclSecurityDescriptor(Descriptor, &Present, &Dacl, &Defaulted)) || !Present || Dacl == NULL)
        return FALSE;
    for (Index = 0; Index < Dacl->AceCount; Index++)
    {
        PACE_HEADER Ace;

        if (!NT_SUCCESS(RtlGetAce(Dacl, Index, (PVOID *)&Ace)) || Ace->AceType != ACCESS_ALLOWED_ACE_TYPE)
            return FALSE;
    }
    return TRUE;
}

static NTSTATUS Create(KPROCESSOR_MODE Caller, POBJECT_ATTRIBUTES ObjectAttributes)
{
    HANDLE Handle;
    NTSTATUS Status;

    Passed = NULL;
    PassedAttributes = 0;
    Created = 0;
    KeGetCurrentThread()->PreviousMode = Caller;
    Status = NtCreateTransactionManager(&Handle, TRANSACTIONMANAGER_ALL_ACCESS, ObjectAttributes, NULL,
                                        TRANSACTION_MANAGER_VOLATILE, 0);
    KeGetCurrentThread()->PreviousMode = KernelMode;
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && Created == 1);
    return Status;
}

static VOID CheckRights(const char *Maker)
{
    PSID Owner = NULL;
    BOOLEAN Defaulted;
    ACCESS_MASK Mask;

    HOST_CHECK_MSG(OnlyAllows(Passed), "%s: no list of rights that are allowed", Maker);
    Mask = Allowed(Passed, &System);
    HOST_CHECK_MSG(Mask == TRANSACTIONMANAGER_ALL_ACCESS, "%s: the system is allowed 0x%x", Maker, (unsigned)Mask);
    Mask = Allowed(Passed, &Administrators);
    HOST_CHECK_MSG(Mask == TRANSACTIONMANAGER_QUERY_INFORMATION, "%s: administrators are allowed 0x%x", Maker, (unsigned)Mask);
    Mask = Allowed(Passed, &Users);
    HOST_CHECK_MSG(Mask == 0, "%s: users are allowed 0x%x", Maker, (unsigned)Mask);
    Mask = Allowed(Passed, &Authenticated);
    HOST_CHECK_MSG(Mask == 0, "%s: authenticated users are allowed 0x%x", Maker, (unsigned)Mask);
    Mask = Allowed(Passed, &World);
    HOST_CHECK_MSG(Mask == 0, "%s: everyone is allowed 0x%x", Maker, (unsigned)Mask);
    Mask = Allowed(Passed, &Own);
    HOST_CHECK_MSG(Mask == 0, "%s: an account is allowed 0x%x", Maker, (unsigned)Mask);
    /* An owner may read and rewrite the list, so the owner is the system and not a group of users */
    HOST_CHECK_MSG(Passed != NULL && NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Passed, &Owner, &Defaulted)) &&
                   Owner != NULL && RtlEqualSid(Owner, &System), "%s: the owner is not the system", Maker);
}

int main(void)
{
    static KPROCESS Process;
    OBJECT_ATTRIBUTES Attributes;

    MakeSid(&System, 5, 1, 18, 0);
    MakeSid(&Administrators, 5, 2, 32, 544);
    MakeSid(&Users, 5, 2, 32, 545);
    MakeSid(&Authenticated, 5, 1, 11, 0);
    MakeSid(&World, 1, 1, 0, 0);
    MakeSid(&Own, 5, 2, 21, 1001);
    KeGetCurrentThread()->ApcState.Process = &Process;
    HOST_CHECK(TmpInitSystem());

    Create(KernelMode, NULL);
    CheckRights("kernel");

    /* The registry and the file system ask for a kernel handle and name no descriptor */
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Create(KernelMode, &Attributes);
    HOST_CHECK(PassedAttributes == OBJ_KERNEL_HANDLE);
    HOST_CHECK(Attributes.SecurityDescriptor == NULL);
    CheckRights("kernel with attributes");

    /* A descriptor that the caller names is kept */
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, &Supplied);
    Create(KernelMode, &Attributes);
    HOST_CHECK(Passed == &Supplied);

    /* A program's manager is made as the program asks */
    Create(UserMode, NULL);
    HOST_CHECK(Passed == NULL);
    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Create(UserMode, &Attributes);
    HOST_CHECK(Passed == NULL);

    return HOST_CHECK_DONE();
}
