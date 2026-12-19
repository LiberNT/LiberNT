/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel shims for the registry security-cache locking test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef int BOOLEAN;
typedef void VOID;
typedef void *PVOID;
typedef uint32_t HCELL_INDEX;
typedef void *PSECURITY_DESCRIPTOR;
typedef uint32_t SECURITY_INFORMATION;
typedef SECURITY_INFORMATION *PSECURITY_INFORMATION;
typedef int POOL_TYPE;
typedef struct _GENERIC_MAPPING
{
    ULONG Dummy;
} GENERIC_MAPPING, *PGENERIC_MAPPING;

#define NTAPI
#define CMAPI
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define _Out_writes_bytes_opt_(x)
#define _In_reads_bytes_(x)
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(Status) ((Status) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)-1)
#define STATUS_NO_SECURITY_ON_OBJECT ((NTSTATUS)-2)
#define STATUS_KEY_DELETED ((NTSTATUS)-3)
#define STATUS_ACCESS_DENIED ((NTSTATUS)-4)
#define HCELL_NIL ((HCELL_INDEX)0xffffffffu)
#ifndef NULL
#define NULL ((void *)0)
#endif
#define TAG_CMSD 0x434d5344U
#define REG_NOTIFY_CHANGE_SECURITY 8
#define ASSERT(x) do { if (!(x)) return STATUS_INSUFFICIENT_RESOURCES; } while (0)
#define CONTAINING_RECORD(Address, Type, Field) \
    ((Type *)((char *)(Address) - offsetof(Type, Field)))

typedef struct _SECURITY_DESCRIPTOR_RELATIVE
{
    ULONG Bytes[4];
} SECURITY_DESCRIPTOR_RELATIVE;

typedef struct _CM_KEY_SECURITY_CACHE
{
    HCELL_INDEX Cell;
    SECURITY_DESCRIPTOR_RELATIVE Descriptor;
} CM_KEY_SECURITY_CACHE, *PCM_KEY_SECURITY_CACHE;

typedef struct _HHIVE
{
    ULONG Dummy;
    int ReadOnly;
} HHIVE, *PHHIVE;

typedef struct _CMHIVE
{
    HHIVE Hive;
    ULONG SecurityLock;
} CMHIVE, *PCMHIVE;

typedef struct _CM_KEY_NODE
{
    HCELL_INDEX Security;
} CM_KEY_NODE, *PCM_KEY_NODE;

typedef struct _CM_KEY_CONTROL_BLOCK
{
    PCM_KEY_SECURITY_CACHE CachedSecurity;
    PHHIVE KeyHive;
    HCELL_INDEX KeyCell;
    BOOLEAN Delete;
    struct _CM_KEY_CONTROL_BLOCK *ParentKcb;
} CM_KEY_CONTROL_BLOCK, *PCM_KEY_CONTROL_BLOCK;

typedef struct _CM_KEY_BODY
{
    PCM_KEY_CONTROL_BLOCK KeyControlBlock;
} CM_KEY_BODY, *PCM_KEY_BODY;

static BOOLEAN CmpRegistryLockCreated = TRUE;
static int SharedLockDepth;
static int ExclusiveLockDepth;
static int SharedAcquires;
static int ExclusiveAcquires;
static int CacheCalls;
static int ExclusiveDepthAtCache = -1;
static int AttachCalls;
static int AssignCalls;
static int AttachSeq;
static int AssignSeq;
static int UnlockAfterAttachSeq;
static int EventSequence;
static int AssignExclusiveDepth = -1;
static CMHIVE TestCmHive;
static CM_KEY_NODE TestNode;
static CM_KEY_SECURITY_CACHE TestCached;

static BOOLEAN CmpTestRegistryLock(VOID)
{
    return TRUE;
}

static BOOLEAN CmpTestRegistryLockExclusive(VOID)
{
    return FALSE;
}

static void CmpLockHiveSecurityShared(PHHIVE Hive)
{
    (void)Hive;
    SharedLockDepth++;
    SharedAcquires++;
}

static void CmpUnlockHiveSecurityShared(PHHIVE Hive)
{
    (void)Hive;
    SharedLockDepth--;
}

static void CmpLockHiveSecurity(PHHIVE Hive)
{
    (void)Hive;
    ExclusiveLockDepth++;
    ExclusiveAcquires++;
}

static void CmpUnlockHiveSecurity(PHHIVE Hive)
{
    (void)Hive;
    ExclusiveLockDepth--;
    if (AttachCalls != 0 && UnlockAfterAttachSeq == 0)
        UnlockAfterAttachSeq = ++EventSequence;
}

static void *HvGetCell(PHHIVE Hive, HCELL_INDEX Cell)
{
    (void)Hive;
    (void)Cell;
    return &TestNode;
}

static void HvReleaseCell(PHHIVE Hive, HCELL_INDEX Cell)
{
    (void)Hive;
    (void)Cell;
}

static PCM_KEY_SECURITY_CACHE CmpGetSecurityCacheEntry(PCMHIVE Hive, HCELL_INDEX Cell)
{
    (void)Hive;
    (void)Cell;
    CacheCalls++;
    ExclusiveDepthAtCache = ExclusiveLockDepth;
    return &TestCached;
}

static NTSTATUS CmpTransPrepareWrite(PCM_KEY_BODY KeyBody)
{
    (void)KeyBody;
    return STATUS_SUCCESS;
}

static ULONG RtlLengthSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor)
{
    (void)Descriptor;
    return sizeof(SECURITY_DESCRIPTOR_RELATIVE);
}

static PVOID ExAllocatePoolZero(POOL_TYPE PoolType, size_t Size, ULONG Tag)
{
    (void)PoolType;
    (void)Tag;
    return calloc(1, Size);
}

static VOID ExFreePool(PVOID Block)
{
    free(Block);
}

static PVOID RtlCopyMemory(PVOID Destination, const VOID *Source, size_t Length)
{
    return memcpy(Destination, Source, Length);
}

static NTSTATUS SeSetSecurityDescriptorInfoEx(PSECURITY_DESCRIPTOR ObjectSecurityDescriptor,
                                              PSECURITY_INFORMATION SecurityInformation,
                                              PSECURITY_DESCRIPTOR SecurityDescriptor,
                                              PSECURITY_DESCRIPTOR *Working,
                                              ULONG AutoInheritFlags,
                                              POOL_TYPE PoolType,
                                              PGENERIC_MAPPING GenericMapping)
{
    (void)ObjectSecurityDescriptor;
    (void)SecurityInformation;
    (void)SecurityDescriptor;
    (void)Working;
    (void)AutoInheritFlags;
    (void)PoolType;
    (void)GenericMapping;
    return STATUS_SUCCESS;
}

static NTSTATUS CmpAttachSecurityCell(PHHIVE Hive,
                                      HCELL_INDEX KeyCell,
                                      PVOID Descriptor,
                                      ULONG Length,
                                      HCELL_INDEX *SecurityCell)
{
    (void)Hive;
    (void)KeyCell;
    (void)Descriptor;
    (void)Length;
    AttachCalls++;
    AttachSeq = ++EventSequence;
    *SecurityCell = 99;
    return STATUS_SUCCESS;
}

static VOID CmpAssignSecurityToKcb(PCM_KEY_CONTROL_BLOCK Kcb, HCELL_INDEX SecurityCell, BOOLEAN KeyLockHeld)
{
    (void)SecurityCell;
    (void)KeyLockHeld;
    AssignCalls++;
    AssignSeq = ++EventSequence;
    AssignExclusiveDepth = ExclusiveLockDepth;
    Kcb->CachedSecurity = &TestCached;
}

static VOID CmpTouchKey(PHHIVE Hive, HCELL_INDEX Cell)
{
    (void)Hive;
    (void)Cell;
}

static VOID CmpReportNotify(PCM_KEY_CONTROL_BLOCK Kcb, PHHIVE Hive, HCELL_INDEX Cell, ULONG Action)
{
    (void)Kcb;
    (void)Hive;
    (void)Cell;
    (void)Action;
}

static void ResetState(void)
{
    (void)CmpRegistryLockCreated;
    SharedLockDepth = 0;
    ExclusiveLockDepth = 0;
    SharedAcquires = 0;
    ExclusiveAcquires = 0;
    CacheCalls = 0;
    ExclusiveDepthAtCache = -1;
    AttachCalls = 0;
    AssignCalls = 0;
    AttachSeq = 0;
    AssignSeq = 0;
    UnlockAfterAttachSeq = 0;
    EventSequence = 0;
    AssignExclusiveDepth = -1;
    memset(&TestCmHive, 0, sizeof(TestCmHive));
    memset(&TestNode, 0, sizeof(TestNode));
    memset(&TestCached, 0, sizeof(TestCached));
    TestNode.Security = 42;
}
