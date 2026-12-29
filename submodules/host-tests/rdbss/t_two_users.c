/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sign-in sessions that use one share at the same time each get their own connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include <hostrt.h>

#define USERS 4

KMUTEX RxScavengerMutex, RxSerializationMutex;
ULONG ReadAheadGranularity;

static MINIRDR_DISPATCH Dispatch;
static RDBSS_DEVICE_OBJECT Device;
static RDBSS_SCAVENGER Scavenger;
static RX_PREFIX_TABLE Table;
static SRV_CALL Server;
static ULONG Asker, Asserts, Refused, Created;
static LONG TableHeld;
static PNET_ROOT GoesBad;
static PV_NET_ROOT Waited;
static BOOLEAN SomebodyWaits;

VOID NTAPI RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    printf("line %u: %s\n", (unsigned)LineNumber, (PCSTR)FailedAssertion);
    Asserts++;
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag) { return calloc(1, Bytes); }
VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag) { free(Memory); }

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    if (Resource == &Table.TableLock)
    {
        if (TableHeld != 0 && !Wait)
            return FALSE;
        HOST_CHECK(TableHeld == 0);
        TableHeld = -1;
    }
    return TRUE;
}

BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait)
{
    HOST_CHECK(Resource == &Table.TableLock && TableHeld >= 0);
    TableHeld++;
    return TRUE;
}

VOID NTAPI ExReleaseResourceLite(PERESOURCE Resource)
{
    if (Resource != &Table.TableLock)
        return;
    HOST_CHECK(TableHeld != 0);
    TableHeld = TableHeld < 0 ? 0 : TableHeld - 1;
}

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return Resource != &Table.TableLock || TableHeld < 0; }
ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return Resource != &Table.TableLock || TableHeld != 0; }
NTSTATUS NTAPI ExDeleteResourceLite(PERESOURCE Resource) { return STATUS_SUCCESS; }

BOOLEAN NTAPI SeTokenIsRestricted(PACCESS_TOKEN Token) { return FALSE; }

NTSTATUS NTAPI SeQueryAuthenticationIdToken(PACCESS_TOKEN Token, PLUID LogonId)
{
    LogonId->LowPart = *(PULONG)Token;
    LogonId->HighPart = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SeQuerySessionIdToken(PACCESS_TOKEN Token, PULONG SessionId)
{
    *SessionId = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI CreateVNetRoot(PMRX_CREATENETROOT_CONTEXT Context)
{
    Created++;
    if (SomebodyWaits)
    {
        Waited = (PV_NET_ROOT)Context->pVNetRoot;
        RxReferenceVNetRoot(Waited);
    }
    Context->VirtualNetRootStatus = Context->NetRootStatus = Asker == Refused ? STATUS_CONNECTION_DISCONNECTED : STATUS_SUCCESS;
    Context->Callback(Context);
    return STATUS_PENDING;
}

static VOID NTAPI ExtractNetRootName(PUNICODE_STRING Path, PMRX_SRV_CALL SrvCall, PUNICODE_STRING Name, PUNICODE_STRING Rest)
{
    RtlInitUnicodeString(Name, L"\\share");
}

static NTSTATUS NTAPI FinalizeVNetRoot(PMRX_V_NET_ROOT VNetRoot, PBOOLEAN Force) { return STATUS_SUCCESS; }
static NTSTATUS NTAPI FinalizeNetRoot(PMRX_NET_ROOT NetRoot, PBOOLEAN Force) { return STATUS_SUCCESS; }

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait) { return 0; }

/* the connection somebody waits for fails meanwhile */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PNET_ROOT Share = GoesBad;

    if (Share != NULL && Object != &RxScavengerMutex && Object != &RxSerializationMutex)
    {
        HOST_CHECK(TableHeld == 0);
        GoesBad = NULL;
        RxTransitionNetRoot(Share, Condition_Bad);
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI FsRtlCancellableWaitForSingleObject(PVOID Object, PLARGE_INTEGER Timeout, PIRP Request)
{
    return KeWaitForSingleObject(Object, Executive, KernelMode, FALSE, Timeout);
}

static PV_NET_ROOT Open(ULONG User, PCWSTR Path, NTSTATUS *Status)
{
    static ACCESS_STATE AccessState;
    static IO_SECURITY_CONTEXT Security;
    static IO_STACK_LOCATION Stack;
    static RX_CONTEXT Context;
    static IRP Irp;
    UNICODE_STRING Name, Rest;

    Asker = User;
    RtlZeroMemory(&Context, sizeof(Context));
    AccessState.SubjectSecurityContext.PrimaryToken = &Asker;
    Security.AccessState = &AccessState;
    NodeType(&Context) = RDBSS_NTC_RX_CONTEXT;
    Context.RxDeviceObject = &Device;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.Create.NtCreateParameters.SecurityContext = &Security;
    RtlInitUnicodeString(&Name, Path);
    *Status = RxFindOrConstructVirtualNetRoot(&Context, &Irp, &Name, NET_ROOT_DISK, &Rest);
    HOST_CHECK(TableHeld == 0);
    return NT_SUCCESS(*Status) ? (PV_NET_ROOT)Context.Create.pVNetRoot : NULL;
}

static PV_NET_ROOT OpenAt(ULONG Line, ULONG User, PCWSTR Path)
{
    PV_NET_ROOT Connection;
    NTSTATUS Status;

    Connection = Open(User, Path, &Status);
    HOST_CHECK_MSG(Connection != NULL, "line %u: user %u gets 0x%08x", (unsigned)Line, (unsigned)User, (unsigned)Status);
    HOST_CHECK_MSG(Connection != NULL && Connection->LogonId.LowPart == User, "line %u: user %u goes through the connection of user %u",
                   (unsigned)Line, (unsigned)User, Connection != NULL ? (unsigned)Connection->LogonId.LowPart : 0);
    return Connection;
}

static VOID Close(PV_NET_ROOT Connection)
{
    RxAcquirePrefixTableLockShared(&Table, TRUE);
    RxDereferenceVNetRoot(Connection, LHS_SharedLockHeld);
    RxReleasePrefixTableLock(&Table);
}

static VOID Start(VOID)
{
    ULONG i;

    RtlZeroMemory(&Table, sizeof(Table));
    Table.IsNetNameTable = Table.CaseInsensitiveMatch = TRUE;
    Table.TableSize = RX_PREFIX_TABLE_DEFAULT_LENGTH;
    InitializeListHead(&Table.MemberQueue);
    for (i = 0; i < RX_PREFIX_TABLE_DEFAULT_LENGTH; i++)
        InitializeListHead(&Table.HashBuckets[i]);

    RtlZeroMemory(&Server, sizeof(Server));
    NodeType(&Server) = RDBSS_NTC_SRVCALL;
    Server.NodeReferenceCount = 9;
    Server.Condition = Condition_Good;
    Server.RxDeviceObject = &Device;
    RtlInitUnicodeString(&Server.PrefixEntry.Prefix, L"\\server");
    RxAcquirePrefixTableLockExclusive(&Table, TRUE);
    RxPrefixTableInsertName(&Table, &Server.PrefixEntry, &Server, (PULONG)&Server.NodeReferenceCount, Server.PrefixEntry.Prefix.Length, NULL);
    RxReleasePrefixTableLock(&Table);
    Asserts = Refused = Created = 0;
    GoesBad = NULL;
    SomebodyWaits = FALSE;
}

/* every user opens and closes files in turn, in both orders */
static VOID CheckUsers(PCWSTR Path, BOOLEAN Backwards)
{
    PV_NET_ROOT Held[USERS + 1], Connection;
    LONG References[USERS + 1], ShareReferences = 0;
    PNET_ROOT Share = NULL;
    ULONG Round, i, User;

    Start();
    for (i = 1; i <= USERS; i++)
    {
        User = Backwards ? USERS + 1 - i : i;
        Held[User] = OpenAt(__LINE__, User, Path);
        if (Held[User] == NULL)
            return;
        Share = Held[User]->NetRoot;
        if (i == 1)
            ShareReferences = Share->NodeReferenceCount;
        HOST_CHECK_MSG(Share->NodeReferenceCount == ShareReferences + (LONG)i - 1, "%u connections, %d references on the share instead of %d",
                       (unsigned)i, (int)Share->NodeReferenceCount, (int)(ShareReferences + i - 1));
    }
    HOST_CHECK(Created == USERS && Share->NumberOfVirtualNetRoots == USERS);
    for (User = 1; User <= USERS; User++)
    {
        References[User] = Held[User]->NodeReferenceCount;
        HOST_CHECK_MSG(References[User] == 2, "user %u: %d references", (unsigned)User, (int)References[User]);
    }

    for (Round = 0; Round < 3; Round++)
    {
        for (i = 1; i <= USERS; i++)
        {
            User = Round & 1 ? USERS + 1 - i : i;
            Connection = OpenAt(__LINE__, User, Path);
            HOST_CHECK(Connection == Held[User]);
            /* without its own reference, a wrong connection would be freed here */
            if (Connection == Held[User])
                Close(Connection);
        }
    }
    for (User = 1; User <= USERS; User++)
        HOST_CHECK_MSG(Held[User]->NodeReferenceCount == References[User], "user %u: %d references at the end instead of %d",
                       (unsigned)User, (int)Held[User]->NodeReferenceCount, (int)References[User]);
    HOST_CHECK(Created == USERS && Share->NodeReferenceCount == ShareReferences + USERS - 1);
    HOST_CHECK_MSG(Asserts == 0, "%u assertions", (unsigned)Asserts);
}

/* one user's connection is removed by force while files are open through it; the others keep theirs */
static VOID CheckRemoved(ULONG Leaves)
{
    PV_NET_ROOT Held[USERS + 1], Connection;
    PNET_ROOT Share;
    LONG References;
    ULONG User;

    Start();
    for (User = 1; User <= USERS; User++)
    {
        Held[User] = OpenAt(__LINE__, User, L"\\server\\share\\file");
        if (Held[User] == NULL)
            return;
    }
    Share = Held[1]->NetRoot;
    References = Share->NodeReferenceCount;

    RxAcquirePrefixTableLockExclusive(&Table, TRUE);
    HOST_CHECK(!RxFinalizeVNetRoot(Held[Leaves], FALSE, TRUE));
    RxReleasePrefixTableLock(&Table);
    HOST_CHECK(Share->NumberOfVirtualNetRoots == USERS - 1 && Share->NodeReferenceCount == References);

    Connection = OpenAt(__LINE__, Leaves, L"\\server\\share\\file");
    HOST_CHECK(Connection != Held[Leaves]);
    HOST_CHECK(Share->NumberOfVirtualNetRoots == USERS && Share->NodeReferenceCount == References + 1);
    HOST_CHECK(Held[Leaves]->NodeReferenceCount == 2);

    RxAcquirePrefixTableLockExclusive(&Table, TRUE);
    RxDereferenceVNetRoot(Held[Leaves], LHS_ExclusiveLockHeld);
    RxReleasePrefixTableLock(&Table);
    HOST_CHECK_MSG(Share->NodeReferenceCount == References, "%d references on the share", (int)Share->NodeReferenceCount);
    Held[Leaves] = Connection;
    for (User = 1; User <= USERS; User++)
    {
        Connection = OpenAt(__LINE__, User, L"\\server\\share\\file");
        HOST_CHECK(Connection == Held[User]);
        HOST_CHECK_MSG(Connection->NodeReferenceCount == 3, "user %u: %d references", (unsigned)User, (int)Connection->NodeReferenceCount);
    }
    HOST_CHECK_MSG(Asserts == 0, "%u assertions", (unsigned)Asserts);
}

/* a second user who gets no connection takes nothing from the first */
static VOID CheckRefused(VOID)
{
    PV_NET_ROOT First, Again;
    LONG References;
    NTSTATUS Status;

    Start();
    First = OpenAt(__LINE__, 1, L"\\server\\share\\file");
    if (First == NULL)
        return;
    References = First->NetRoot->NodeReferenceCount;
    Refused = 2;
    HOST_CHECK(Open(2, L"\\server\\share\\file", &Status) == NULL && Status == STATUS_CONNECTION_DISCONNECTED);
    HOST_CHECK_MSG(First->NodeReferenceCount == 2, "%d references", (int)First->NodeReferenceCount);
    HOST_CHECK_MSG(First->NetRoot->NodeReferenceCount == References, "%d references on the share", (int)First->NetRoot->NodeReferenceCount);
    HOST_CHECK(First->NetRoot->NumberOfVirtualNetRoots == 1);
    Again = OpenAt(__LINE__, 1, L"\\server\\share\\file");
    HOST_CHECK(Again == First);
    Refused = 0;
    Again = OpenAt(__LINE__, 2, L"\\server\\share\\file");
    HOST_CHECK(Again != First);
    HOST_CHECK_MSG(Asserts == 0, "%u assertions", (unsigned)Asserts);
}

/* the refused connection is still there, because another open waited for it; the next try gets a new one */
static VOID CheckRefusedStays(VOID)
{
    PV_NET_ROOT Connection;
    NTSTATUS Status;

    Start();
    if (OpenAt(__LINE__, 1, L"\\server\\share\\file") == NULL)
        return;
    Refused = 2;
    SomebodyWaits = TRUE;
    HOST_CHECK(Open(2, L"\\server\\share\\file", &Status) == NULL && Status == STATUS_CONNECTION_DISCONNECTED);
    HOST_CHECK(Waited->Condition == Condition_Bad);
    Refused = 0;
    SomebodyWaits = FALSE;
    Connection = OpenAt(__LINE__, 2, L"\\server\\share\\file");
    HOST_CHECK(Connection != Waited);
    HOST_CHECK_MSG(Asserts == 0, "%u assertions", (unsigned)Asserts);
}

/* the share a second user waits for never comes */
static VOID CheckWaited(VOID)
{
    PV_NET_ROOT First;
    NTSTATUS Status;

    Start();
    First = OpenAt(__LINE__, 1, L"\\server\\share\\file");
    if (First == NULL)
        return;
    GoesBad = First->NetRoot;
    GoesBad->Condition = Condition_InTransition;
    HOST_CHECK(Open(2, L"\\server\\share\\file", &Status) == NULL);
    HOST_CHECK_MSG(Status == STATUS_BAD_NETWORK_PATH, "0x%08x", (unsigned)Status);
    HOST_CHECK(First->NodeReferenceCount == 2 && Created == 1);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    NodeType(&Dispatch) = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxCreateVNetRoot = CreateVNetRoot;
    Dispatch.MRxExtractNetRootName = ExtractNetRootName;
    Dispatch.MRxFinalizeVNetRoot = FinalizeVNetRoot;
    Dispatch.MRxFinalizeNetRoot = FinalizeNetRoot;
    Device.Dispatch = &Dispatch;
    Device.pRxNetNameTable = &Table;
    Device.pRdbssScavenger = &Scavenger;
    KeInitializeMutex(&RxScavengerMutex, 1);

    CheckUsers(L"\\server\\share\\file", FALSE);
    CheckUsers(L"\\server\\share\\file", TRUE);
    CheckUsers(L"\\;X:0\\server\\share\\file", FALSE);
    CheckRemoved(1);
    CheckRemoved(2);
    CheckRemoved(USERS);
    CheckRefused();
    CheckRefusedStays();
    CheckWaited();
    return HOST_CHECK_DONE();
}
