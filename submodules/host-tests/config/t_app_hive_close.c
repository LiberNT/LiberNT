/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The thread that closes the last key of an application hive unloads it, unless it may not wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/config/cmhiveload.c"
#include "ntos/config/cmkeyobject.c"
#include <hostrt.h>

VOID NTAPI CmpAcquireLoadHiveLock(VOID) __attribute__((weak));
VOID NTAPI CmpReleaseLoadHiveLock(VOID) __attribute__((weak));

LIST_ENTRY CmpHiveListHead;
EX_PUSH_LOCK CmpHiveListHeadLock, CmpLoadHiveLock;
static CMHIVE AppHive;
static CM_KEY_CONTROL_BLOCK RootBlock, SubBlock;
static CM_KEY_BODY RootBody[2], SubBody[6];
static ULONG Shared, Exclusive, ExclusiveTaken, Flushes;
static BOOLEAN Unloaded, Destroyed, ApcsOff;
static PWORK_QUEUE_ITEM Queued;

BOOLEAN NTAPI KeAreAllApcsDisabled(VOID) { return ApcsOff; }
BOOLEAN NTAPI CmpTestRegistryLock(VOID) { return Shared + Exclusive != 0; }
VOID NTAPI CmpLockRegistry(VOID) { Shared++; }

VOID NTAPI CmpLockRegistryExclusive(VOID)
{
    HOST_CHECK_MSG(Shared + Exclusive == 0, "the exclusive lock is taken over another one");
    Exclusive++;
    ExclusiveTaken++;
}

VOID NTAPI CmpUnlockRegistry(VOID)
{
    HOST_CHECK(Shared + Exclusive != 0);
    if (Exclusive != 0) Exclusive--; else Shared--;
}

VOID NTAPI CmpReferenceHive(PCMHIVE Hive) { HOST_CHECK(Hive->ReferenceCount > 0); Hive->ReferenceCount++; }

VOID NTAPI CmpDereferenceHive(PCMHIVE Hive)
{
    HOST_CHECK(Hive->ReferenceCount > 0);
    if (--Hive->ReferenceCount != 0) return;
    RemoveEntryList(&Hive->HiveList);
    Destroyed = TRUE;
}

VOID NTAPI DelistKeyBodyFromKCB(PCM_KEY_BODY Body, BOOLEAN LockHeld)
{
    PCM_KEY_CONTROL_BLOCK Kcb = Body->KeyControlBlock;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Kcb->KeyBodyArray); i++)
    {
        if (Kcb->KeyBodyArray[i] != Body) continue;
        Kcb->KeyBodyArray[i] = NULL;
        return;
    }
    RemoveEntryList(&Body->KeyBodyList);
}

VOID NTAPI CmpDereferenceKeyControlBlock(PCM_KEY_CONTROL_BLOCK Kcb)
{
    HOST_CHECK(CmpTestRegistryLock() && Kcb->RefCount != 0);
    Kcb->RefCount--;
}

ULONG NTAPI CmpEnumerateOpenSubKeys(PCM_KEY_CONTROL_BLOCK Kcb, BOOLEAN Remove, BOOLEAN Dereference)
{
    HOST_CHECK(Kcb == &RootBlock && Remove && !Dereference && Exclusive == 1);
    if (SubBlock.RefCount != 0) return 1;
    if (SubBlock.ParentKcb != NULL)
    {
        SubBlock.ParentKcb = NULL;
        RootBlock.RefCount--;
    }
    return 0;
}

NTSTATUS NTAPI CmpFlushHiveToDisk(PCMHIVE Hive, BOOLEAN Truncate)
{
    HOST_CHECK(Hive == &AppHive && Exclusive == 1);
    Flushes++;
    return STATUS_SUCCESS;
}

VOID NTAPI CmpCleanupKeyBodyContexts(PCM_KEY_BODY Body) { HOST_CHECK(Body->KeyControlBlock != NULL); }
VOID NTAPI CmpTransUnbindKeyBody(PCM_KEY_BODY Body) { HOST_CHECK(Body->KeyControlBlock != NULL); }
VOID NTAPI CmpRemoveKeyControlBlock(PCM_KEY_CONTROL_BLOCK Kcb) { HOST_CHECK(Kcb == &RootBlock && Kcb->Delete); }
VOID NTAPI CmpSignalUnloadEvents(PCMHIVE Hive) { HOST_CHECK(Hive == &AppHive); }
VOID NTAPI CmpUnregisterAppHive(PCMHIVE Hive) { HOST_CHECK(Hive == &AppHive && !Unloaded); Unloaded = TRUE; }

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Type)
{
    HOST_CHECK(Queued == NULL);
    Queued = Item;
}

static PVOID NTAPI NoCell(PHHIVE Hive, HCELL_INDEX Cell) { return NULL; }

static void Load(ULONG Roots, ULONG Subs)
{
    static HBASE_BLOCK Base;
    ULONG i;

    RtlZeroMemory(&AppHive, sizeof(AppHive));
    RtlZeroMemory(&RootBlock, sizeof(RootBlock));
    RtlZeroMemory(&SubBlock, sizeof(SubBlock));
    InitializeListHead(&RootBlock.KeyBodyListHead);
    InitializeListHead(&SubBlock.KeyBodyListHead);
    Unloaded = Destroyed = ApcsOff = FALSE;
    Queued = NULL;
    ExclusiveTaken = Flushes = 0;
    InitializeListHead(&CmpHiveListHead);
    InsertTailList(&CmpHiveListHead, &AppHive.HiveList);
    AppHive.Flags = CMHIVE_FLAG_APPLICATION_HIVE;
    AppHive.ReferenceCount = 1;
    AppHive.RootKcb = &RootBlock;
    AppHive.Hive.BaseBlock = &Base;
    AppHive.Hive.GetCellRoutine = (PVOID)NoCell;
    RootBlock.KeyHive = SubBlock.KeyHive = &AppHive.Hive;
    RootBlock.RefCount = 1 + Roots + (Subs != 0);
    SubBlock.RefCount = Subs;
    if (Subs != 0) SubBlock.ParentKcb = &RootBlock;
    for (i = 0; i < Roots; i++)
    {
        RootBody[i].Type = CM_KEY_BODY_TYPE;
        RootBody[i].KeyControlBlock = &RootBlock;
        RootBlock.KeyBodyArray[i] = &RootBody[i];
    }
    for (i = 0; i < Subs; i++)
    {
        SubBody[i].Type = CM_KEY_BODY_TYPE;
        SubBody[i].KeyControlBlock = &SubBlock;
        if (i < RTL_NUMBER_OF(SubBlock.KeyBodyArray)) SubBlock.KeyBodyArray[i] = &SubBody[i];
        else InsertTailList(&SubBlock.KeyBodyListHead, &SubBody[i].KeyBodyList);
    }
}

static void Expect(const char *When, BOOLEAN Gone, BOOLEAN Worker)
{
    HOST_CHECK_MSG(Destroyed == Gone, "%s: the hive is %s", When, Destroyed ? "gone" : "still loaded");
    HOST_CHECK_MSG((Queued != NULL) == Worker, "%s: %s", When, Queued ? "left to a worker" : "no worker");
    HOST_CHECK_MSG(Unloaded == Gone && Flushes == Gone, "%s: unloaded %d, %u flushes", When, Unloaded, Flushes);
    HOST_CHECK_MSG(Exclusive == 0, "%s: the registry stays locked", When);
}

static NTSTATUS LinkStatus;
static ULONG FilesOpened;

NTSTATUS NTAPI CmpInitHiveFromFile(PCUNICODE_STRING Name, PCUNICODE_STRING Link, ULONG HiveFlags, PCMHIVE *Hive, PBOOLEAN New, ULONG CheckFlags, BOOLEAN ForceAccessCheck)
{
    FilesOpened++;
    *Hive = &AppHive;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI CmpLinkHiveToMaster(PUNICODE_STRING Name, HANDLE Root, PCMHIVE Hive, BOOLEAN Allocate, PSECURITY_DESCRIPTOR Descriptor)
{
    HOST_CHECK(Hive == &AppHive && Exclusive == 1);
    CmpDeleteKeyObject(&RootBody[0]);
    return LinkStatus;
}

NTSTATUS NTAPI CmpDestroyHive(PCMHIVE Hive)
{
    HOST_CHECK_MSG(Hive->ReferenceCount == 1, "the hive is freed with %d references", Hive->ReferenceCount - 1);
    Hive->ReferenceCount = 1;
    CmpDereferenceHive(Hive);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI CmpRegisterAppHive(PCMHIVE Hive, PEPROCESS Owner, PCMHIVE TrustClass)
{
    HOST_CHECK(Hive == &AppHive && TrustClass == NULL);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

static void LoadAppHive(BOOLEAN WithKey, NTSTATUS Link)
{
    UNICODE_STRING Key = RTL_CONSTANT_STRING(L"\\REGISTRY\\A\\{1}"), File = RTL_CONSTANT_STRING(L"\\??\\C:\\a.hiv");
    OBJECT_ATTRIBUTES Target, Source;
    PCM_KEY_BODY Body = NULL;
    NTSTATUS Status;

    Load(1, 0);
    AppHive.Flags = 0;
    LinkStatus = Link;
    FilesOpened = 0;
    InitializeObjectAttributes(&Target, &Key, 0, NULL, NULL);
    InitializeObjectAttributes(&Source, &File, 0, NULL, NULL);
    Status = CmpLoadHiveAtName(&Target, &Source, REG_APP_HIVE | REG_PROCESS_PRIVATE, KernelMode, NULL, NULL, NULL, WithKey ? &Body : NULL);
    HOST_CHECK_MSG(Status == Link, "the load returned 0x%08x", (unsigned)Status);
    HOST_CHECK(FilesOpened == 1);
    HOST_CHECK(Body == (WithKey && NT_SUCCESS(Link) ? &RootBody[1] : NULL));
}

NTSTATUS NTAPI ObOpenObjectByName(POBJECT_ATTRIBUTES Attributes, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PACCESS_STATE State, ACCESS_MASK Access, PVOID Context, PHANDLE Handle)
{
    HOST_CHECK(Shared + Exclusive == 0 && Queued == NULL);
    RootBody[1].Type = CM_KEY_BODY_TYPE;
    RootBody[1].KeyControlBlock = &RootBlock;
    RootBlock.KeyBodyArray[1] = &RootBody[1];
    RootBlock.RefCount++;
    *Handle = &RootBody[1];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    *Object = Handle;
    return STATUS_SUCCESS;
}

static void RunWorker(const char *When)
{
    PWORK_QUEUE_ITEM Item = Queued;

    if (Item == NULL) return;
    Queued = NULL;
    Item->WorkerRoutine(Item->Parameter);
    Expect(When, TRUE, FALSE);
}

int main(void)
{
    ULONG i;

    Load(1, 0);
    CmpDeleteKeyObject(&RootBody[0]);
    Expect("last root key", TRUE, FALSE);

    Load(2, 0);
    CmpDeleteKeyObject(&RootBody[0]);
    Expect("first of two root keys", FALSE, FALSE);
    CmpDeleteKeyObject(&RootBody[1]);
    Expect("second of two root keys", TRUE, FALSE);

    Load(1, RTL_NUMBER_OF(SubBody));
    for (i = 0; i < RTL_NUMBER_OF(SubBody); i++)
        CmpDeleteKeyObject(&SubBody[i]);
    Expect("subkeys below an open root key", FALSE, FALSE);
    HOST_CHECK_MSG(ExclusiveTaken == 0, "closing a subkey locked the whole registry %u times", ExclusiveTaken);
    CmpDeleteKeyObject(&RootBody[0]);
    Expect("root key after its subkeys", TRUE, FALSE);

    Load(1, 2);
    CmpDeleteKeyObject(&RootBody[0]);
    Expect("root key before its subkeys", FALSE, FALSE);
    CmpDeleteKeyObject(&SubBody[0]);
    Expect("one subkey left", FALSE, FALSE);
    CmpDeleteKeyObject(&SubBody[1]);
    Expect("last subkey", TRUE, FALSE);

    Load(1, 0);
    CmpLockRegistry();
    CmpDeleteKeyObject(&RootBody[0]);
    CmpUnlockRegistry();
    Expect("the closer holds the registry lock", FALSE, TRUE);
    RunWorker("worker after the registry lock");

    Load(1, 0);
    ApcsOff = TRUE;
    CmpDeleteKeyObject(&RootBody[0]);
    Expect("the closer may not wait for the file", FALSE, TRUE);
    ApcsOff = FALSE;
    RunWorker("worker after a guarded region");

    HOST_CHECK_MSG(CmpAcquireLoadHiveLock != NULL, "nothing tells whose thread loads a hive");
    if (CmpAcquireLoadHiveLock != NULL)
    {
        Load(1, 0);
        CmpAcquireLoadHiveLock();
        CmpDeleteKeyObject(&RootBody[0]);
        CmpReleaseLoadHiveLock();
        Expect("the closer loads a hive", FALSE, TRUE);
        RunWorker("worker after the load");
    }

    Load(1, 0);
    AppHive.Flags = 0;
    CmpDeleteKeyObject(&RootBody[0]);
    Expect("an ordinary hive", FALSE, FALSE);

    LoadAppHive(TRUE, STATUS_SUCCESS);
    Expect("a load that gives a key", FALSE, FALSE);
    HOST_CHECK_MSG(AppHive.ReferenceCount == 1, "%d references are left after the load", AppHive.ReferenceCount - 1);
    CmpDeleteKeyObject(&RootBody[1]);
    Expect("the key of that load", TRUE, FALSE);

    LoadAppHive(FALSE, STATUS_SUCCESS);
    Expect("a load that gives no key", TRUE, FALSE);

    LoadAppHive(TRUE, STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(Queued == NULL, "a failed load leaves a worker with a freed hive");
    HOST_CHECK(Destroyed);
    return HOST_CHECK_DONE();
}
