/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cancelled requests reach the mini-redirector, and names below an open file are complete
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/* long is not LONG on the host */
#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostcheck.h>

static ULONG CancelLocks, ContextLocks;
static PRX_CONTEXT Cancelled;
static KIRQL Irql;

KIRQL NTAPI KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK Lock) { HOST_CHECK(Lock == &RxStrucSupSpinLock && !ContextLocks); ContextLocks = 1; return DISPATCH_LEVEL; }
VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL OldIrql) { HOST_CHECK(ContextLocks == 1); ContextLocks = 0; }
VOID NTAPI IoReleaseCancelSpinLock(KIRQL OldIrql) { HOST_CHECK(CancelLocks == 1 && !ContextLocks); CancelLocks = 0; Irql = OldIrql; }
KIRQL NTAPI KeGetCurrentIrql(VOID) { return Irql; }

VOID NTAPI RxDereferenceAndDeleteRxContext_Real(PRX_CONTEXT RxContext)
{
    HOST_CHECK(!ContextLocks);
    /* the last reference takes the context off the list of the active ones */
    HOST_CHECK_MSG(RxContext->ContextListEntry.Flink->Blink == &RxContext->ContextListEntry &&
                   RxContext->ContextListEntry.Blink->Flink == &RxContext->ContextListEntry, "not in the list");
    InterlockedDecrement((volatile LONG *)&RxContext->ReferenceCount);
}

static NTSTATUS NTAPI Cancel(PRX_CONTEXT RxContext)
{
    HOST_CHECK(Cancelled == NULL && !CancelLocks && !ContextLocks && Irql == PASSIVE_LEVEL);
    HOST_CHECK(BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED) && RxContext->ReferenceCount == 2);
    Cancelled = RxContext;
    return STATUS_SUCCESS;
}

static PRX_CONTEXT CancelIrp(PIRP Irp)
{
    Cancelled = NULL;
    CancelLocks = 1;
    Irql = DISPATCH_LEVEL;
    Irp->CancelIrql = PASSIVE_LEVEL;
    RxCancelRoutine(NULL, Irp);
    HOST_CHECK(!CancelLocks && !ContextLocks && Irql == PASSIVE_LEVEL);
    return Cancelled;
}

static ULONG Ended;

static NTSTATUS NTAPI End(PRX_CONTEXT RxContext)
{
    HOST_CHECK(!ContextLocks && BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_CANCELLED));
    Ended |= 1 << RxContext->SerialNumber;
    return STATUS_SUCCESS;
}

static VOID CheckShare(VOID)
{
    static RX_CONTEXT Contexts[3];
    static V_NET_ROOT Share, Other;
    static IRP Irp;
    ULONG i;

    InitializeListHead(&RxActiveContexts);
    HOST_CHECK(RxCancelNotifyChangeDirectoryRequestsForVNetRoot(&Share, FALSE) == STATUS_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Contexts); i++)
    {
        Contexts[i].CurrentIrp = &Irp;
        Contexts[i].SerialNumber = i;
        Contexts[i].ReferenceCount = 1;
        Contexts[i].MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
        Contexts[i].MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
        Contexts[i].pFcb = (PMRX_FCB)&Irp;
        Contexts[i].NotifyChangeDirectory.pVNetRoot = (PMRX_V_NET_ROOT)(i == 1 ? &Other : &Share);
        Contexts[i].MRxCancelRoutine = End;
        InsertTailList(&RxActiveContexts, &Contexts[i].ContextListEntry);
    }
    Ended = 0;
    HOST_CHECK(RxCancelNotifyChangeDirectoryRequestsForVNetRoot(&Share, FALSE) == STATUS_FILES_OPEN && Ended == 0);
    HOST_CHECK(RxCancelNotifyChangeDirectoryRequestsForVNetRoot(&Share, TRUE) == STATUS_SUCCESS && Ended == 5);
    HOST_CHECK(RxCancelNotifyChangeDirectoryRequestsForVNetRoot(&Share, FALSE) == STATUS_SUCCESS);
}

/* closing a folder ends its own watches and no others, one that is only on its way to the mini-redirector included */
static VOID CheckFolder(VOID)
{
    static RX_CONTEXT Contexts[8];
    static FOBX Folder, Other;
    static IRP Irp;
    PLIST_ENTRY Entry;
    ULONG i, Count = 0;

    InitializeListHead(&RxActiveContexts);
    for (i = 0; i < RTL_NUMBER_OF(Contexts); i++)
    {
        Contexts[i].CurrentIrp = &Irp;
        Contexts[i].SerialNumber = i;
        Contexts[i].ReferenceCount = 1;
        Contexts[i].MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
        Contexts[i].MinorFunction = i == 2 ? IRP_MN_QUERY_DIRECTORY : IRP_MN_NOTIFY_CHANGE_DIRECTORY;
        Contexts[i].pFobx = (PMRX_FOBX)(i == 1 ? &Other : &Folder);
        Contexts[i].MRxCancelRoutine = i == 4 ? NULL : End;
        InsertTailList(&RxActiveContexts, &Contexts[i].ContextListEntry);
    }
    SetFlag(Contexts[5].Flags, RX_CONTEXT_FLAG_CANCELLED);
    Irql = PASSIVE_LEVEL;
    RxCancelNotifyChangeDirectoryRequestsForFobx(&Folder);
    HOST_CHECK_MSG(Ended == 0xC9, "ended %x", (unsigned)Ended);
    for (i = 0; i < RTL_NUMBER_OF(Contexts); i++)
    {
        HOST_CHECK(Contexts[i].ReferenceCount == 1);
        HOST_CHECK_MSG(BooleanFlagOn(Contexts[i].Flags, RX_CONTEXT_FLAG_CANCELLED) == (i != 1 && i != 2), "request %u",
                       (unsigned)i);
    }
    for (Entry = RxActiveContexts.Flink; Entry != &RxActiveContexts && Count < 20; Entry = Entry->Flink)
        Count++;
    HOST_CHECK_MSG(Count == RTL_NUMBER_OF(Contexts), "%u requests in the list", (unsigned)Count);
}

/* closing a file ends its own locks that wait, and no lock that the server answers at once, nor an unlock */
static VOID CheckLocks(VOID)
{
    static RX_CONTEXT Contexts[7];
    static IO_STACK_LOCATION Stacks[RTL_NUMBER_OF(Contexts)];
    static IRP Irps[RTL_NUMBER_OF(Contexts)];
    static FOBX File, Other;
    ULONG i;

    InitializeListHead(&RxActiveContexts);
    for (i = 0; i < RTL_NUMBER_OF(Contexts); i++)
    {
        Stacks[i].Flags = i == 2 ? SL_FAIL_IMMEDIATELY | SL_EXCLUSIVE_LOCK : i == 0 ? SL_EXCLUSIVE_LOCK : 0;
        Contexts[i].CurrentIrp = &Irps[i];
        Contexts[i].CurrentIrpSp = &Stacks[i];
        Contexts[i].SerialNumber = i;
        Contexts[i].ReferenceCount = 1;
        Contexts[i].MajorFunction = IRP_MJ_LOCK_CONTROL;
        Contexts[i].MinorFunction = i == 3 ? IRP_MN_UNLOCK_SINGLE : IRP_MN_LOCK;
        Contexts[i].pFobx = (PMRX_FOBX)(i == 1 ? &Other : &File);
        Contexts[i].MRxCancelRoutine = i == 4 ? NULL : End;
        InsertTailList(&RxActiveContexts, &Contexts[i].ContextListEntry);
    }
    /* answered, and still in the list: the IRP belongs to the I/O manager again */
    Contexts[6].CurrentIrp = NULL;
    Contexts[6].CurrentIrpSp = NULL;
    Ended = 0;
    Irql = PASSIVE_LEVEL;
    RxCancelNotifyChangeDirectoryRequestsForFobx(&File);
    HOST_CHECK(Ended == 0);
    RxCancelWaitingLocksForFobx(&File);
    HOST_CHECK_MSG(Ended == 0x21, "ended %x", (unsigned)Ended);
    for (i = 0; i < RTL_NUMBER_OF(Contexts); i++)
    {
        HOST_CHECK(Contexts[i].ReferenceCount == 1);
        HOST_CHECK_MSG(BooleanFlagOn(Contexts[i].Flags, RX_CONTEXT_FLAG_CANCELLED) == (i == 0 || i == 4 || i == 5), "request %u", (unsigned)i);
    }

    /* the caller hears that nothing was locked, or that it took the lock back itself, or that it has the lock */
    Contexts[0].IoStatusBlock.Status = STATUS_CANCELLED;
    HOST_CHECK(RxLowIoLockControlShellCompletion(&Contexts[0]) == STATUS_RANGE_NOT_LOCKED && Irps[0].IoStatus.Status == STATUS_RANGE_NOT_LOCKED);
    Irps[4].Cancel = TRUE;
    Contexts[4].IoStatusBlock.Status = STATUS_CANCELLED;
    HOST_CHECK(RxLowIoLockControlShellCompletion(&Contexts[4]) == STATUS_CANCELLED && Irps[4].IoStatus.Status == STATUS_CANCELLED);
    Contexts[5].IoStatusBlock.Status = STATUS_SUCCESS;
    HOST_CHECK(RxLowIoLockControlShellCompletion(&Contexts[5]) == STATUS_SUCCESS && Irps[5].IoStatus.Status == STATUS_SUCCESS);
    Contexts[1].IoStatusBlock.Status = STATUS_CANCELLED;
    HOST_CHECK(RxLowIoLockControlShellCompletion(&Contexts[1]) == STATUS_CANCELLED);
}

VOID NTAPI RxAssert(PVOID Assert, PVOID File, ULONG Line, PVOID Message)
{
    HOST_CHECK_MSG(FALSE, "assertion %s, line %u", (char *)Assert, (unsigned)Line);
    exit(1);
}

static BOOLEAN NoMemory;
static SIZE_T Asked;

PVOID NTAPI _RxAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Bytes, ULONG Tag)
{
    /* room for a prefix that is written past the end of what was asked for */
    Asked = Bytes;
    return NoMemory ? NULL : malloc(Bytes + 64);
}

static UNICODE_STRING Name(PCWSTR Text, size_t Chars)
{
    UNICODE_STRING String = { (USHORT)(Chars * sizeof(WCHAR)), (USHORT)(Chars * sizeof(WCHAR)), malloc(Chars * sizeof(WCHAR) + 1) };

    memcpy(String.Buffer, Text, Chars * sizeof(WCHAR));
    return String;
}

static NTSTATUS Below(PRX_CONTEXT RxContext, PCWSTR Path, PCWSTR Asked, size_t AskedChars, PUNICODE_STRING Full)
{
    static NET_ROOT NetRoot;
    static V_NET_ROOT Share;
    static SRV_OPEN SrvOpen;
    static FOBX Fobx;
    static FCB Fcb;
    NET_ROOT_TYPE Type = NET_ROOT_WILD;
    UNICODE_STRING String = Name(Asked, AskedChars);
    NTSTATUS Status;

    RtlZeroMemory(RxContext, sizeof(*RxContext));
    NetRoot.Type = NET_ROOT_DISK;
    Share.NetRoot = &NetRoot;
    Share.PrefixEntry.Prefix = Name(L"\\;:0\\nas\\data", 13);
    SrvOpen.pVNetRoot = (PMRX_V_NET_ROOT)&Share;
    Fobx.NodeTypeCode = RDBSS_NTC_FOBX;
    Fobx.pSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    Fcb.FcbTableEntry.Path = Name(Path, wcslen(Path));
    Full->Buffer = NULL;
    Full->Length = 0;
    Status = RxCanonicalizeRelativeName(RxContext, &Fcb, &Fobx, &String, Full, &Type);
    HOST_CHECK(NT_SUCCESS(Status) ? Type == NET_ROOT_DISK && RxContext->Create.CanonicalNameBuffer == Full->Buffer
                                  : RxContext->Create.CanonicalNameBuffer == NULL);
    free(String.Buffer);
    free(Share.PrefixEntry.Prefix.Buffer);
    free(Fcb.FcbTableEntry.Path.Buffer);
    return Status;
}

/* "." and ".." name nothing on a server, nor does a name that is not there */
static VOID CheckParts(VOID)
{
    static const struct { PCWSTR Name; BOOLEAN Bad; } Names[] =
    {
        { L"\\." , TRUE }, { L"\\..", TRUE }, { L"\\dir\\.", TRUE }, { L"\\dir\\..", TRUE }, { L"\\dir\\.\\a.txt", TRUE },
        { L"\\dir\\..\\a.txt", TRUE }, { L"\\dir\\\\a.txt", TRUE }, { L"\\.\\a", TRUE }, { L"\\..\\a", TRUE },
        { L"", FALSE }, { L"\\", FALSE }, { L"\\a", FALSE }, { L"\\a\\b", FALSE }, { L"\\.a", FALSE }, { L"\\..a", FALSE },
        { L"\\a.", FALSE }, { L"\\a..", FALSE }, { L"\\...", FALSE }, { L"\\.git\\a", FALSE }, { L"\\dir\\.x", FALSE },
        { L"\\dir\\a.txt", FALSE }, { L"\\a:b", FALSE }, { L"\\a::$DATA", FALSE }, { L"\\dir\\a.b:c.d", FALSE },
    };
    RX_CONTEXT Context;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        /* what is behind the name in memory is not part of it */
        static const WCHAR Behind[] = { L'.', L'x' };
        ULONG k;

        for (k = 0; k < RTL_NUMBER_OF(Behind); k++)
        {
            WCHAR Buffer[32];
            UNICODE_STRING Name = { (USHORT)(wcslen(Names[i].Name) * sizeof(WCHAR)), sizeof(Buffer), Buffer };
            ULONG j;

            for (j = 0; j < RTL_NUMBER_OF(Buffer); j++)
                Buffer[j] = j < Name.Length / sizeof(WCHAR) ? Names[i].Name[j] : Behind[k];
            Status = RxCanonicalizeFileNameByServerSpecs(&Context, &Name);
            HOST_CHECK_MSG(Status == (Names[i].Bad ? STATUS_OBJECT_PATH_SYNTAX_BAD : STATUS_MORE_PROCESSING_REQUIRED),
                           "name %u, %u behind it: %x", (unsigned)i, (unsigned)k, (unsigned)Status);
        }
    }
}

static ULONG Lookups;

NTSTATUS RxFindOrConstructVirtualNetRoot(PRX_CONTEXT RxContext, PIRP Irp, PUNICODE_STRING Name, NET_ROOT_TYPE Type, PUNICODE_STRING Rest)
{
    Lookups++;
    return STATUS_BAD_NETWORK_PATH;
}

BOOLEAN NTAPI FsRtlDoesNameContainWildCards(PUNICODE_STRING Name) { return FALSE; }

/* a name below an open folder does not begin at the share, also when a separator is all there is */
static VOID CheckSeparators(VOID)
{
    static const struct { PCWSTR Name; BOOLEAN Bad; } Names[] =
    {
        { L"\\", TRUE }, { L"\\a", TRUE }, { L"\\a\\", TRUE }, { L"\\\\", TRUE }, { L"a", FALSE }, { L"a\\", FALSE }, { L"", FALSE },
    };
    static RX_CONTEXT Context;
    static IO_STACK_LOCATION Stack;
    static IO_SECURITY_CONTEXT Security;
    static ACCESS_STATE Access;
    static FILE_OBJECT File, Folder;
    static NET_ROOT NetRoot;
    static V_NET_ROOT Share;
    static SRV_OPEN SrvOpen;
    static FOBX Fobx;
    static FCB Fcb;
    static IRP Irp;
    WCHAR Buffer[8];
    NTSTATUS Status;
    ULONG i;

    Share.NetRoot = &NetRoot;
    RtlInitUnicodeString(&Share.PrefixEntry.Prefix, L"\\;:0\\nas\\data");
    SrvOpen.pVNetRoot = (PMRX_V_NET_ROOT)&Share;
    Fobx.NodeTypeCode = RDBSS_NTC_FOBX;
    Fobx.pSrvOpen = (PMRX_SRV_OPEN)&SrvOpen;
    NodeType(&Fcb) = RDBSS_NTC_STORAGE_TYPE_DIRECTORY;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    RtlInitUnicodeString(&Fcb.FcbTableEntry.Path, L"\\dir");
    Folder.FsContext = &Fcb;
    Folder.FsContext2 = &Fobx;
    File.RelatedFileObject = &Folder;
    Security.AccessState = &Access;
    Stack.FileObject = &File;
    Stack.Parameters.Create.SecurityContext = &Security;
    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        RtlZeroMemory(&Context, sizeof(Context));
        Context.CurrentIrp = &Irp;
        Context.CurrentIrpSp = &Stack;
        File.FileName.Buffer = Buffer;
        File.FileName.Length = (USHORT)(wcslen(Names[i].Name) * sizeof(WCHAR));
        File.FileName.MaximumLength = sizeof(Buffer);
        memcpy(Buffer, Names[i].Name, File.FileName.Length);
        Lookups = 0;
        Status = RxCommonCreate(&Context, &Irp);
        HOST_CHECK_MSG(Status == (Names[i].Bad ? STATUS_INVALID_PARAMETER : STATUS_BAD_NETWORK_PATH) && Lookups == !Names[i].Bad,
                       "name %u: %x, %u lookups", (unsigned)i, (unsigned)Status, (unsigned)Lookups);
        free(Context.Create.CanonicalNameBuffer);
    }
}

static VOID CheckNames(VOID)
{
    static const struct { PCWSTR Path, Asked, Full; } Names[] =
    {
        { L"\\dir", L"a.txt", L"\\;:0\\nas\\data\\dir\\a.txt" },
        { L"\\dir\\sub", L"x\\y", L"\\;:0\\nas\\data\\dir\\sub\\x\\y" },
        { L"\\dir", L"", L"\\;:0\\nas\\data\\dir" },
        { L"", L"a.txt", L"\\;:0\\nas\\data\\a.txt" },
        { L"\\", L"a.txt", L"\\;:0\\nas\\data\\a.txt" },
        { L"", L"", L"\\;:0\\nas\\data" },
    };
    static WCHAR Long[UNICODE_STRING_MAX_CHARS];
    RX_CONTEXT Context;
    UNICODE_STRING Full;
    FOBX Fobx = { 0 };
    FCB Fcb = { 0 };
    NET_ROOT_TYPE Type;
    ULONG i, Fits;

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        HOST_CHECK(Below(&Context, Names[i].Path, Names[i].Asked, wcslen(Names[i].Asked), &Full) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Full.Length == wcslen(Names[i].Full) * sizeof(WCHAR) && !memcmp(Full.Buffer, Names[i].Full, Full.Length),
                       "name %u", (unsigned)i);
        free(Full.Buffer);
    }

    HOST_CHECK(!NT_SUCCESS(Below(&Context, L"\\dir", L"\\a.txt", 6, &Full)));
    HOST_CHECK(!NT_SUCCESS(Below(&Context, L"\\dir", L"\\", 1, &Full)));
    NoMemory = TRUE;
    HOST_CHECK(Below(&Context, L"\\dir", L"a.txt", 5, &Full) == STATUS_INSUFFICIENT_RESOURCES);
    NoMemory = FALSE;

    /* the longest name that a string holds, and one character more */
    for (i = 0; i < RTL_NUMBER_OF(Long); i++)
        Long[i] = L'n';
    Fits = UNICODE_STRING_MAX_CHARS - 13 - 4 - 1;
    HOST_CHECK(Below(&Context, L"\\dir", Long, Fits, &Full) == STATUS_SUCCESS);
    HOST_CHECK(Full.Length == UNICODE_STRING_MAX_CHARS * sizeof(WCHAR) && Full.Buffer[Full.Length / sizeof(WCHAR) - 1] == L'n');
    free(Full.Buffer);
    HOST_CHECK(Below(&Context, L"\\dir", Long, Fits + 1, &Full) == STATUS_INVALID_PARAMETER);

    /* a connection to a share is opened too, and is no folder */
    Fobx.NodeTypeCode = RDBSS_NTC_V_NETROOT;
    HOST_CHECK(RxCanonicalizeRelativeName(&Context, &Fcb, &Fobx, &Full, &Full, &Type) == STATUS_INVALID_PARAMETER);
}

/* a complete name gets the session in front of it, for which there may be no room */
static VOID CheckLongName(VOID)
{
    static const PCWSTR Start = L"\\nas\\data\\";
    static WCHAR Long[UNICODE_STRING_MAX_CHARS];
    const ULONG Prefix = 4, First = (ULONG)wcslen(Start);
    UNICODE_STRING Name, Full;
    IO_STACK_LOCATION Stack = { 0 };
    RX_CONTEXT Context;
    NET_ROOT_TYPE Type;
    NTSTATUS Status;
    IRP Irp = { 0 };
    ULONG i, Chars;

    for (i = 0; i < RTL_NUMBER_OF(Long); i++)
        Long[i] = i < First ? Start[i] : L'n';
    Name.Buffer = Long;
    for (Chars = UNICODE_STRING_MAX_CHARS - 8; Chars <= UNICODE_STRING_MAX_CHARS; Chars++)
    {
        RtlZeroMemory(&Context, sizeof(Context));
        Context.CurrentIrp = &Irp;
        Context.CurrentIrpSp = &Stack;
        Name.Length = Name.MaximumLength = (USHORT)(Chars * sizeof(WCHAR));
        Full.Buffer = NULL;
        Full.Length = 0;
        Status = RxFirstCanonicalize(&Context, &Name, &Full, &Type);
        if (Chars + Prefix > UNICODE_STRING_MAX_CHARS)
        {
            HOST_CHECK_MSG(Status == STATUS_OBJECT_PATH_INVALID && Context.Create.CanonicalNameBuffer == NULL,
                           "%u characters: %x, %u bytes for them", (unsigned)Chars, (unsigned)Status, (unsigned)Asked);
            continue;
        }
        HOST_CHECK(Status == STATUS_SUCCESS && Type == NET_ROOT_DISK);
        HOST_CHECK(Full.Length == (Chars + Prefix) * sizeof(WCHAR) && Asked >= Full.Length);
        HOST_CHECK(!memcmp(Full.Buffer, L"\\;:0", Prefix * sizeof(WCHAR)) &&
                   !memcmp(Full.Buffer + Prefix, Long, Name.Length));
        free(Full.Buffer);
    }
}

int main(void)
{
    static RX_CONTEXT Contexts[3];
    static IRP Irps[3], Stranger;
    ULONG Count, i;

    for (Count = 0; Count <= RTL_NUMBER_OF(Contexts); Count++)
    {
        InitializeListHead(&RxActiveContexts);
        for (i = 0; i < Count; i++)
        {
            RtlZeroMemory(&Contexts[i], sizeof(Contexts[i]));
            Contexts[i].CurrentIrp = &Irps[i];
            Contexts[i].ReferenceCount = 1;
            Contexts[i].MRxCancelRoutine = Cancel;
            InsertTailList(&RxActiveContexts, &Contexts[i].ContextListEntry);
        }
        HOST_CHECK(CancelIrp(&Stranger) == NULL);
        for (i = 0; i < Count; i++)
        {
            HOST_CHECK_MSG(CancelIrp(&Irps[i]) == &Contexts[i], "request %u of %u", (unsigned)i + 1, (unsigned)Count);
            HOST_CHECK(CancelIrp(&Irps[i]) == NULL);
            HOST_CHECK(Contexts[i].ReferenceCount == 1);
        }
    }
    CheckFolder();
    CheckLocks();
    CheckShare();
    CheckParts();
    CheckSeparators();
    CheckNames();
    CheckLongName();
    return HOST_CHECK_DONE();
}
