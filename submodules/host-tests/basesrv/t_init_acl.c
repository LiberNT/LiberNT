/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed ACL is released exactly once, and the session and server initialization stop before any shared state is published
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

typedef int NTSTATUS;
typedef void *HANDLE;
typedef void *PSID;
typedef unsigned long ULONG;
typedef unsigned long *PULONG;
typedef unsigned char UCHAR;
typedef unsigned long ACCESS_MASK;
typedef struct ACL { int unused; } ACL, *PACL;
typedef struct ACCESS_ALLOWED_ACE { int unused; } ACCESS_ALLOWED_ACE;
typedef struct UNICODE_STRING { void *Buffer; } UNICODE_STRING;
typedef struct OBJECT_ATTRIBUTES { int unused; } OBJECT_ATTRIBUTES;
typedef struct BASE_STATIC_SERVER_DATA
{
    UNICODE_STRING WindowsDirectory;
    UNICODE_STRING WindowsSystemDirectory;
    UNICODE_STRING NamedObjectDirectory;
    void *IniFileMapping;
} BASE_STATIC_SERVER_DATA;
typedef struct KEY_VALUE_PARTIAL_INFORMATION
{
    ULONG Type;
    UCHAR Data[4];
} KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;
typedef struct SID_IDENTIFIER_AUTHORITY { UCHAR Value[6]; } SID_IDENTIFIER_AUTHORITY;

#define NTAPI
#define OUT
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_NO_MEMORY -1
#define STATUS_INVALID_ACL -2
#define STATUS_UNSUCCESSFUL -3
#define STATUS_BUFFER_TOO_SMALL -4
#define NT_SUCCESS(s) ((s) >= 0)
#define ASSERT(s) ((void)0)

#define SECURITY_CREATOR_SID_AUTHORITY 1
#define SECURITY_NT_AUTHORITY 2
#define SECURITY_WORLD_SID_AUTHORITY 3
#define SECURITY_LOCAL_SYSTEM_RID 1
#define SECURITY_WORLD_RID 2
#define SECURITY_RESTRICTED_CODE_RID 3
#define SECURITY_BUILTIN_DOMAIN_RID 4
#define DOMAIN_ALIAS_RID_ADMINS 5
#define SECURITY_CREATOR_OWNER_RID 6
#define ACL_REVISION2 2
#define DIRECTORY_QUERY 0x1
#define DIRECTORY_TRAVERSE 0x2
#define DIRECTORY_CREATE_OBJECT 0x4
#define DIRECTORY_CREATE_SUBDIRECTORY 0x8
#define DIRECTORY_ALL_ACCESS 0x10
#define READ_CONTROL 0x20
#define GENERIC_ALL 0x40
#define OBJECT_INHERIT_ACE 0x1
#define CONTAINER_INHERIT_ACE 0x2
#define INHERIT_ONLY_ACE 0x4
#define REG_DWORD 4
#define OBJ_CASE_INSENSITIVE 1
#define KeyValuePartialInformation 1
#define SystemObjectSecurityMode 1
#define SM_REG_KEY L"Session Manager"

static void *BaseSrvHeap;
static void *BaseSrvSharedHeap;
static BASE_STATIC_SERVER_DATA *BaseStaticServerData;
static void *BaseSrvIniFileMapping;
static ULONG SessionId;
static ULONG ProtectionMode;
static int UnicodeFreeCount;
static int Sentinel;
static int SidStorage[16];
static int SidCount;
static int SidFreeCount;
static int HeapAllocationCalls;
static int FailHeapAllocationCall;
static int CreateAclCalls;
static int FailCreateAclCall;
static int AddAceCalls;
static int FailAddAceCall;
static int DescriptorCalls;
static int PublishedSections;
static int UnknownFreeCount;
static int DoubleFreeCount;
static int HeapFreeCalls;

#define MAX_TRACKED_BLOCKS 16
static void *TrackedBlocks[MAX_TRACKED_BLOCKS];
static int TrackedBlockFreed[MAX_TRACKED_BLOCKS];
static int TrackedBlockCount;

static void *track_block(void *block)
{
    TrackedBlocks[TrackedBlockCount] = block;
    TrackedBlockFreed[TrackedBlockCount] = 0;
    ++TrackedBlockCount;
    return block;
}

static void reset_blocks(void)
{
    int i;

    for (i = 0; i < TrackedBlockCount; ++i)
    {
        if (!TrackedBlockFreed[i]) free(TrackedBlocks[i]);
    }
    TrackedBlockCount = 0;
}

static void reset_state(void)
{
    reset_blocks();
    SidCount = 0;
    SidFreeCount = 0;
    HeapAllocationCalls = 0;
    FailHeapAllocationCall = 0;
    CreateAclCalls = 0;
    FailCreateAclCall = 0;
    AddAceCalls = 0;
    FailAddAceCall = 0;
    DescriptorCalls = 0;
    PublishedSections = 0;
    UnknownFreeCount = 0;
    DoubleFreeCount = 0;
    HeapFreeCalls = 0;
    UnicodeFreeCount = 0;
}

static void *allocate_heap(void *heap, int flags, size_t size)
{
    (void)heap;
    (void)flags;
    ++HeapAllocationCalls;
    if (HeapAllocationCalls == FailHeapAllocationCall) return NULL;
    return track_block(malloc(size ? size : 1));
}

static void free_heap(void *heap, int flags, void *block)
{
    int i;

    (void)heap;
    (void)flags;
    if (!block) return;
    ++HeapFreeCalls;
    for (i = 0; i < TrackedBlockCount; ++i)
    {
        if (TrackedBlocks[i] == block)
        {
            if (TrackedBlockFreed[i])
            {
                ++DoubleFreeCount;
            }
            else
            {
                TrackedBlockFreed[i] = 1;
                free(block);
            }
            return;
        }
    }
    ++UnknownFreeCount;
}

static int create_acl(void *acl, unsigned long size, unsigned long revision)
{
    (void)acl;
    (void)size;
    (void)revision;
    ++CreateAclCalls;
    return CreateAclCalls == FailCreateAclCall ? STATUS_INVALID_ACL : STATUS_SUCCESS;
}

static int add_ace(void)
{
    ++AddAceCalls;
    return AddAceCalls == FailAddAceCall ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
}

static int set_dacl(void *descriptor, int present, void *dacl, int defaulted)
{
    (void)descriptor;
    (void)present;
    (void)dacl;
    (void)defaulted;
    ++DescriptorCalls;
    return STATUS_SUCCESS;
}

#define RtlAllocateHeap(heap, flags, size) allocate_heap((heap), (flags), (size))
#define RtlFreeHeap(heap, flags, block) free_heap((heap), (flags), (block))
#define RtlCreateAcl(acl, size, revision) create_acl((acl), (size), (revision))
#define RtlAddAccessAllowedAce(...) add_ace()
#define RtlAddAccessAllowedAceEx(...) add_ace()
#define RtlSetDaclSecurityDescriptor(descriptor, present, dacl, defaulted) \
    set_dacl((descriptor), (present), (dacl), (defaulted))
#define RtlAllocateAndInitializeSid(authority, count, s0, s1, s2, s3, s4, s5, s6, s7, sid) \
    ((void)(authority), (*(sid) = &SidStorage[++SidCount]), STATUS_SUCCESS)
#define RtlFreeSid(sid) (++SidFreeCount)
#define RtlLengthSid(sid) 8
#define RtlFreeUnicodeString(...) (++UnicodeFreeCount)
#define RtlInitUnicodeString(...) ((void)0)
#define InitializeObjectAttributes(...) ((void)0)
#define NtOpenKey(...) STATUS_UNSUCCESSFUL
#define NtQueryValueKey(...) STATUS_UNSUCCESSFUL
#define NtClose(...) ((void)0)
#define NtQuerySystemInformation(...) STATUS_UNSUCCESSFUL
#define BaseInitializeStaticServerData(...) initialize()

#include "basesrv_acl_code.h"

/* The allocations BaseInitializeStaticServerData made before it asks for the ACLs, then what it does with their status */
static int initialize(void)
{
    void *BnoSd = track_block(malloc(16));
    int Status;
    PACL BnoDacl = NULL, BnoRestrictedDacl = NULL;

    BaseStaticServerData = track_block(malloc(sizeof(*BaseStaticServerData)));
    BaseStaticServerData->WindowsDirectory.Buffer = track_block(malloc(1));
    BaseStaticServerData->WindowsSystemDirectory.Buffer = track_block(malloc(1));
    BaseStaticServerData->NamedObjectDirectory.Buffer = track_block(malloc(1));
    BaseSrvIniFileMapping = track_block(malloc(1));
#include "basesrv_init_code.inc"
    ++PublishedSections;
    return Status;
}

static int server_initialize(void)
{
    int Status;
#include "basesrv_server_code.inc"
    return Status;
}

enum
{
    InitialAllocationFailure,
    InitialCreationFailure,
    RestrictedAllocationFailure,
    RestrictedCreationFailure,
    InitialAceFailure,
    RestrictedAceFailure,
    NoFailure,
    ModeCount = NoFailure
};

static const char *ModeNames[] =
{
    "initial ACL allocation failure",
    "initial ACL creation failure",
    "restricted ACL allocation failure",
    "restricted ACL creation failure",
    "initial ACL ACE failure",
    "restricted ACL ACE failure",
    "success"
};

static void set_failure(int mode)
{
    if (mode == InitialAllocationFailure) FailHeapAllocationCall = 1;
    if (mode == RestrictedAllocationFailure) FailHeapAllocationCall = 2;
    if (mode == InitialCreationFailure) FailCreateAclCall = 1;
    if (mode == RestrictedCreationFailure) FailCreateAclCall = 2;
    if (mode == InitialAceFailure) FailAddAceCall = 3;
    if (mode == RestrictedAceFailure) FailAddAceCall = 6;
}

static int expected_status(int mode)
{
    if (mode == InitialAllocationFailure || mode == RestrictedAllocationFailure) return STATUS_NO_MEMORY;
    if (mode == InitialCreationFailure || mode == RestrictedCreationFailure) return STATUS_INVALID_ACL;
    if (mode == InitialAceFailure || mode == RestrictedAceFailure) return STATUS_BUFFER_TOO_SMALL;
    return STATUS_SUCCESS;
}

static int expected_acl_frees(int mode)
{
    if (mode == InitialAllocationFailure) return 0;
    if (mode == InitialCreationFailure || mode == RestrictedAllocationFailure || mode == InitialAceFailure) return 1;
    if (mode == RestrictedCreationFailure || mode == RestrictedAceFailure) return 2;
    return 0;
}

static void CheckCreate(int mode)
{
    PACL dacl = (PACL)&Sentinel;
    PACL restricted = (PACL)&Sentinel;
    int status, expect_frees;

    reset_state();
    set_failure(mode);
    status = CreateBaseAcls(&dacl, &restricted);
    expect_frees = expected_acl_frees(mode);
    HOST_CHECK_MSG(status == expected_status(mode), "%s, create: status %d, expected %d", ModeNames[mode], status, expected_status(mode));
    HOST_CHECK_MSG(HeapFreeCalls == expect_frees, "%s, create: %d heap frees, expected %d", ModeNames[mode], HeapFreeCalls, expect_frees);
    HOST_CHECK_MSG(DoubleFreeCount == 0 && UnknownFreeCount == 0, "%s, create: %d double frees, %d frees of unknown blocks", ModeNames[mode], DoubleFreeCount, UnknownFreeCount);
    HOST_CHECK_MSG(mode != NoFailure ? (dacl == NULL && restricted == NULL) : (dacl != NULL && restricted != NULL),
                   "%s, create: DACLs left as %p and %p", ModeNames[mode], (void *)dacl, (void *)restricted);
}

static void CheckInitialize(int mode)
{
    int status, expect_frees, expect_descriptors = mode == NoFailure;

    reset_state();
    set_failure(mode);
    status = initialize();
    expect_frees = expected_acl_frees(mode) + (mode == NoFailure ? 0 : 6);
    HOST_CHECK_MSG(status == expected_status(mode), "%s, initialize: status %d, expected %d", ModeNames[mode], status, expected_status(mode));
    HOST_CHECK_MSG(HeapFreeCalls == expect_frees, "%s, initialize: %d heap frees, expected %d", ModeNames[mode], HeapFreeCalls, expect_frees);
    HOST_CHECK_MSG(DescriptorCalls == expect_descriptors, "%s, initialize: descriptor set %d times, expected %d", ModeNames[mode], DescriptorCalls, expect_descriptors);
    HOST_CHECK_MSG(PublishedSections == expect_descriptors, "%s, initialize: sections published %d times, expected %d", ModeNames[mode], PublishedSections, expect_descriptors);
    HOST_CHECK_MSG(UnicodeFreeCount == (mode == NoFailure ? 0 : 3), "%s, initialize: %d unicode strings freed, expected %d", ModeNames[mode], UnicodeFreeCount, mode == NoFailure ? 0 : 3);
    HOST_CHECK_MSG(DoubleFreeCount == 0 && UnknownFreeCount == 0, "%s, initialize: %d double frees, %d frees of unknown blocks", ModeNames[mode], DoubleFreeCount, UnknownFreeCount);
}

static void CheckServerInitialize(int mode)
{
    int status;

    reset_state();
    set_failure(mode);
    status = server_initialize();
    HOST_CHECK_MSG(status == expected_status(mode), "%s, server initialize: status %d, expected %d", ModeNames[mode], status, expected_status(mode));
    HOST_CHECK_MSG(DoubleFreeCount == 0 && UnknownFreeCount == 0, "%s, server initialize: %d double frees, %d frees of unknown blocks", ModeNames[mode], DoubleFreeCount, UnknownFreeCount);
}

int main(void)
{
    int mode;

    for (mode = 0; mode <= ModeCount; ++mode)
    {
        CheckCreate(mode);
        CheckInitialize(mode);
        CheckServerInitialize(mode);
    }
    reset_state();
    return HOST_CHECK_DONE();
}
