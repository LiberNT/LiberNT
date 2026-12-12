/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Filter Manager callback data extension routine test driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <fltkernel.h>

#define NDEBUG
#include <debug.h>

#include "fltmgr_extras.h"

static KMT_MESSAGE_HANDLER TestMessageHandler;

static WCHAR ServicePath[260];
static PDRIVER_OBJECT TestDriverObject;
static PFLT_FILTER Filter;
static LONG CreateChecked, ReadChecked;
static PFLT_INSTANCE OtherInstance, OwnInstance;

static const GUID TestActivity = { 0x5a6b7c8d, 0x1234, 0x4321, { 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87 } };

static
BOOLEAN
IsTestFile(
    _In_ PFLT_CALLBACK_DATA Data)
{
    static const WCHAR Suffix[] = L"FltMgrExtras.tmp";
    PFILE_OBJECT FileObject = Data->Iopb->TargetFileObject;
    USHORT SuffixLength = sizeof(Suffix) - sizeof(WCHAR);
    UNICODE_STRING Tail;

    if (FileObject == NULL || FileObject->FileName.Length < SuffixLength)
        return FALSE;
    Tail.Buffer = (PWCHAR)((PUCHAR)FileObject->FileName.Buffer + FileObject->FileName.Length - SuffixLength);
    Tail.Length = Tail.MaximumLength = SuffixLength;
    return RtlCompareUnicodeString(&Tail, &(UNICODE_STRING){ SuffixLength, SuffixLength, (PWCHAR)Suffix }, TRUE) == 0;
}

static
VOID
CheckIrpData(
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects)
{
    IO_PRIORITY_INFO Info;
    COPY_INFORMATION Copy;
    PFLT_CALLBACK_DATA Other = NULL;
    GUID Guid;
    ULONG Offset;
    NTSTATUS Status;

    ok(Data->Flags & FLTFL_CALLBACK_DATA_IRP_OPERATION, "not an IRP operation\n");

    ok_eq_hex(FltGetActivityIdCallbackData(Data, &Guid), STATUS_NOT_FOUND);
    ok_eq_hex(FltSetActivityIdCallbackData(Data, &TestActivity), STATUS_SUCCESS);
    RtlZeroMemory(&Guid, sizeof(Guid));
    ok_eq_hex(FltGetActivityIdCallbackData(Data, &Guid), STATUS_SUCCESS);
    ok(IsEqualGUID(&Guid, &TestActivity), "another activity identifier\n");

    ok_eq_int(FltGetIoPriorityHintFromCallbackData(Data), IoPriorityNormal);
    ok_eq_int(FltGetIoPriorityHint(Data), IoPriorityNormal);
    ok_eq_hex(FltSetIoPriorityHintIntoCallbackData(Data, IoPriorityVeryLow), STATUS_SUCCESS);
    ok_eq_int(FltGetIoPriorityHintFromCallbackData(Data), IoPriorityVeryLow);
    ok_eq_int(FltGetIoPriorityHint(Data), IoPriorityVeryLow);
    IoInitializePriorityInfo(&Info);
    ok_eq_hex(FltRetrieveIoPriorityInfo(Data, NULL, NULL, &Info), STATUS_SUCCESS);
    ok_eq_int(Info.IoPriority, IoPriorityVeryLow);
    ok_eq_hex(FltSetIoPriorityHintIntoCallbackData(Data, IoPriorityNormal), STATUS_SUCCESS);

    Offset = 0x5555;
    ok_eq_hex(FltGetFsZeroingOffset(Data, &Offset), STATUS_NOT_FOUND);
    ok_eq_ulong(Offset, 0x5555UL);
    ok_eq_hex(FltSetFsZeroingOffset(Data, 0x200), STATUS_NOT_FOUND);

    RtlFillMemory(&Copy, sizeof(Copy), 0x55);
    ok_eq_hex(FltGetCopyInformationFromCallbackData(Data, &Copy), STATUS_NOT_FOUND);
    ok(FltGetIoAttributionHandleFromCallbackData(Data) == NULL, "an attribution handle\n");

    Status = FltAllocateCallbackData(FltObjects->Instance, FltObjects->FileObject, &Other);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_hex(Other->Flags, FLTFL_CALLBACK_DATA_IRP_OPERATION | FLTFL_CALLBACK_DATA_GENERATED_IO);
        ok_eq_hex(FltPropagateIrpExtension(Data, Other, 0), STATUS_INVALID_PARAMETER);
        FltFreeCallbackData(Other);
    }
    ok_eq_hex(FltPropagateIrpExtension(Data, Data, 0), STATUS_SUCCESS);
}

static
VOID
CheckRedirectionForOperation(
    _In_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects)
{
    BOOLEAN ThisIo = 0x55, AllIo = 0x55, Expected = 0x55;
    NTSTATUS Status;

    ok_eq_hex(FltpTraceRedirectedFileIo(FltObjects->FileObject, Data), STATUS_SUCCESS);
    ok_eq_hex(FltIsIoRedirectionAllowedForOperation(Data, FltObjects->Instance, &ThisIo, &AllIo), STATUS_NOT_SUPPORTED);
    ok(ThisIo == 0x55 && AllIo == 0x55, "the outputs were written for the same volume\n");
    if (OtherInstance == NULL)
        return;
    Status = FltIsIoRedirectionAllowedForOperation(Data, OtherInstance, &ThisIo, &AllIo);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(ThisIo == TRUE || ThisIo == FALSE, "this I/O: %u\n", ThisIo);
    ok_eq_hex(FltIsIoRedirectionAllowed(FltObjects->Instance, OtherInstance, &Expected), STATUS_SUCCESS);
    ok_eq_uint(AllIo, Expected);
    ThisIo = 0x55;
    ok_eq_hex(FltIsIoRedirectionAllowedForOperation(Data, OtherInstance, &ThisIo, NULL), STATUS_SUCCESS);
    ok(ThisIo == TRUE || ThisIo == FALSE, "this I/O without all: %u\n", ThisIo);
}

static const GUID OpenReparseEcp =
    { 0x323eb6a8, 0xaffd, 0x4d95, { 0x82, 0x30, 0x86, 0x3b, 0xce, 0x09, 0xd3, 0x7a } };

static
VOID
CheckOpenReparse(
    _In_ PFLT_CALLBACK_DATA Data)
{
    static OPEN_REPARSE_LIST_ENTRY Entry;
    PECP_LIST EcpList = NULL, Copy = NULL;
    PVOID Context = NULL;
    ULONG Size = 0;
    PLIST_ENTRY Head;
    POPEN_REPARSE_LIST_ENTRY Copied;

    if (Data->Iopb->MajorFunction != IRP_MJ_CREATE)
    {
        ok_eq_hex(FltAddOpenReparseEntry(Filter, Data, &Entry), STATUS_INVALID_PARAMETER_2);
        ok_eq_hex(FltAllocateExtraCreateParameterList(Filter, 0, &Copy), STATUS_SUCCESS);
        if (Copy != NULL)
        {
            ok_eq_hex(FltCopyOpenReparseList(Filter, Data, Copy), STATUS_INVALID_PARAMETER_2);
            FltFreeExtraCreateParameterList(Filter, Copy);
        }
        return;
    }

    RtlZeroMemory(&Entry, sizeof(Entry));
    Entry.ReparseTag = IO_REPARSE_TAG_SYMLINK;
    Entry.Flags = OPEN_REPARSE_POINT_TAG_ENCOUNTERED | OPEN_REPARSE_POINT_REPARSE_IF_CHILD_EXISTS |
                  OPEN_REPARSE_POINT_VERSION_EX;
    Entry.ReparseGuid = TestActivity;
    Entry.Size = 0x40;
    Entry.RemainingLength = 0x12;
    ok_eq_hex(FltAddOpenReparseEntry(Filter, Data, &Entry), STATUS_SUCCESS);
    ok_eq_hex(FltGetEcpListFromCallbackData(Filter, Data, &EcpList), STATUS_SUCCESS);
    ok(EcpList != NULL, "no ECP list\n");
    if (EcpList == NULL)
        return;
    ok_eq_hex(FltFindExtraCreateParameter(Filter, EcpList, &OpenReparseEcp, &Context, &Size), STATUS_SUCCESS);
    ok_eq_ulong(Size, (ULONG)sizeof(OPEN_REPARSE_LIST));
    Head = Context;
    ok(Head != NULL && Head->Flink == &Entry.OpenReparseListEntry && Head->Blink == &Entry.OpenReparseListEntry,
       "the entry is not the only one in the list\n");

    ok_eq_hex(FltAllocateExtraCreateParameterList(Filter, 0, &Copy), STATUS_SUCCESS);
    if (Copy != NULL)
    {
        ok_eq_hex(FltCopyOpenReparseList(Filter, Data, Copy), STATUS_SUCCESS);
        Context = NULL;
        ok_eq_hex(FltFindExtraCreateParameter(Filter, Copy, &OpenReparseEcp, &Context, &Size), STATUS_SUCCESS);
        Head = Context;
        if (Head != NULL && !IsListEmpty(Head))
        {
            Copied = CONTAINING_RECORD(Head->Flink, OPEN_REPARSE_LIST_ENTRY, OpenReparseListEntry);
            ok(Copied != &Entry, "the entry itself was linked\n");
            ok(Head->Flink->Flink == Head, "more than one copy\n");
            ok_eq_hex(Copied->ReparseTag, IO_REPARSE_TAG_SYMLINK);
            ok_eq_hex(Copied->Flags, OPEN_REPARSE_POINT_REPARSE_IF_CHILD_EXISTS | OPEN_REPARSE_POINT_VERSION_EX);
            ok(IsEqualGUID(&Copied->ReparseGuid, &TestActivity), "another GUID\n");
            ok_eq_uint(Copied->Size, (USHORT)sizeof(OPEN_REPARSE_LIST_ENTRY));
            ok_eq_uint(Copied->RemainingLength, 0x12);
        }
        else
        {
            ok(FALSE, "no copy\n");
        }
        FltFreeOpenReparseList(Filter, Copy);
        if (Head != NULL)
            ok(IsListEmpty(Head), "the copies were not freed\n");
        FltFreeExtraCreateParameterList(Filter, Copy);
    }

    FltRemoveOpenReparseEntry(Filter, Data, &Entry);
    Context = NULL;
    ok_eq_hex(FltFindExtraCreateParameter(Filter, EcpList, &OpenReparseEcp, &Context, NULL), STATUS_SUCCESS);
    Head = Context;
    ok(Head != NULL && IsListEmpty(Head), "the entry is still listed\n");
}

#define LOCK_BAD_MINOR_OFFSET  0x7000
#define LOCK_UNLOCK_ALL_OFFSET 0x8000

static PFILE_LOCK TestLock;
static LONG LockCalls, LockIrpCalls, LockRoutineCalls;
static FLT_PREOP_CALLBACK_STATUS LastLockResult;
static PFLT_CALLBACK_DATA PendedLockData;
static PVOID LockRoutineContext;
static NTSTATUS LockRoutineStatus;
static LONGLONG LockRoutineLength;
static UCHAR TestLockContext;

static
NTSTATUS
FLTAPI
TestCompleteLock(
    _In_opt_ PVOID Context,
    _In_ PFLT_CALLBACK_DATA CallbackData)
{
    NTSTATUS Status = CallbackData->IoStatus.Status;

    InterlockedIncrement(&LockRoutineCalls);
    LockRoutineContext = Context;
    LockRoutineStatus = Status;
    LockRoutineLength = CallbackData->Iopb->Parameters.LockControl.Length->QuadPart;
    if (CallbackData == PendedLockData)
    {
        PendedLockData = NULL;
        FltCompletePendedPreOperation(CallbackData, FLT_PREOP_COMPLETE, NULL);
    }
    return Status;
}

static
VOID
CheckLocksAndOplocks(
    _In_ PFLT_CALLBACK_DATA Data)
{
    PFILE_OBJECT FileObject = Data->Iopb->TargetFileObject;
    OPLOCK Oplock;
    FILE_LOCK StackLock;
    PFILE_LOCK Lock;
    LARGE_INTEGER Offset, Length;
    IO_STATUS_BLOCK IoStatus;

    Oplock = (OPLOCK)(ULONG_PTR)1;
    FltInitializeOplock(&Oplock);
    ok(Oplock == (OPLOCK)(ULONG_PTR)1, "the oplock was written: %p\n", Oplock);
    Oplock = NULL;
    FltInitializeOplock(&Oplock);
    ok(Oplock == NULL, "the oplock is %p\n", Oplock);
    ok_eq_uint(FltCurrentOplock(&Oplock), FALSE);
    ok_eq_uint(FltCurrentOplockH(&Oplock), FALSE);
    ok_eq_uint(FltCurrentBatchOplock(&Oplock), FALSE);
    ok_eq_uint(FltOplockIsFastIoPossible(&Oplock), TRUE);
    ok_eq_uint(FltOplockKeysEqual(FileObject, FileObject), TRUE);
    FltUninitializeOplock(&Oplock);
    ok(Oplock == NULL, "the oplock is %p after uninitializing\n", Oplock);

    FltInitializeFileLock(&StackLock);
    ok_eq_uint(FltCheckLockForReadAccess(&StackLock, Data), TRUE);
    FltUninitializeFileLock(&StackLock);

    Lock = FltAllocateFileLock(TestCompleteLock, NULL);
    ok(Lock != NULL, "no file lock with a completion routine\n");
    if (Lock != NULL)
    {
        ok_eq_uint(FltCheckLockForWriteAccess(Lock, Data), TRUE);
        FltFreeFileLock(Lock);
    }

    Lock = FltAllocateFileLock(NULL, NULL);
    ok(Lock != NULL, "no file lock\n");
    if (Lock == NULL)
        return;
    ok_eq_uint(FltCheckLockForReadAccess(Lock, Data), TRUE);
    ok_eq_uint(FltCheckLockForWriteAccess(Lock, Data), TRUE);
    Offset.QuadPart = Data->Iopb->Parameters.Read.ByteOffset.QuadPart;
    Length.QuadPart = Data->Iopb->Parameters.Read.Length;
    ok_eq_uint(FsRtlFastLock(Lock, FileObject, &Offset, &Length, PsInitialSystemProcess, 0, TRUE, TRUE, &IoStatus, NULL,
                             FALSE), TRUE);
    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
    ok_eq_uint(FltCheckLockForReadAccess(Lock, Data), FltGetRequestorProcess(Data) == PsInitialSystemProcess);
    ok_eq_uint(FltCheckLockForWriteAccess(Lock, Data), FltGetRequestorProcess(Data) == PsInitialSystemProcess);
    FltFreeFileLock(Lock);
}

static volatile LONG QueryMode, QueryCreates;

#define OPLOCK_MODE_OFF      0
#define OPLOCK_MODE_BREAK    1
#define OPLOCK_MODE_NONE     2
#define OPLOCK_MODE_CHECK    3
#define OPLOCK_MODE_ATOMIC   4

static OPLOCK TestOplock;
static volatile LONG OplockMode;
static ULONG OplockOpenCount;
static LONG OplockWaitCalls, OplockPrePostCalls, OplockWrongContext;
static NTSTATUS OplockWaitStatus;
static NTSTATUS OplockCreateStatus;
static FLT_PREOP_CALLBACK_STATUS LastFsctrlResult, LastCreateResult, LastWriteResult;
static FLT_PREOP_CALLBACK_STATUS NoOplockResults[3];
static NTSTATUS NoOplockStatus[3];
static BOOLEAN LastSharedRequest;
static UCHAR TestOplockContext;

static
VOID
FLTAPI
OplockWaitComplete(
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_opt_ PVOID Context)
{
    NTSTATUS Status = CallbackData->IoStatus.Status;

    if (Context != &TestOplockContext)
        InterlockedIncrement(&OplockWrongContext);
    OplockWaitStatus = Status;
    InterlockedIncrement(&OplockWaitCalls);
    FltCompletePendedPreOperation(CallbackData, NT_SUCCESS(Status) ? FLT_PREOP_SUCCESS_NO_CALLBACK : FLT_PREOP_COMPLETE,
                                  NULL);
}

static
VOID
FLTAPI
OplockPrePost(
    _In_ PFLT_CALLBACK_DATA CallbackData,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(CallbackData);

    if (Context != &TestOplockContext)
        InterlockedIncrement(&OplockWrongContext);
    InterlockedIncrement(&OplockPrePostCalls);
}

static
FLT_PREOP_CALLBACK_STATUS
NoPostCallback(
    _In_ FLT_PREOP_CALLBACK_STATUS Status)
{
    return Status == FLT_PREOP_SUCCESS_WITH_CALLBACK ? FLT_PREOP_SUCCESS_NO_CALLBACK : Status;
}

static volatile LONG BypassMode;
static NTSTATUS BypassResults[4];

NTSYSAPI
NTSTATUS
NTAPI
ZwNotifyChangeDirectoryFile(
    _In_ HANDLE FileHandle,
    _In_opt_ HANDLE Event,
    _In_opt_ PIO_APC_ROUTINE ApcRoutine,
    _In_opt_ PVOID ApcContext,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ ULONG CompletionFilter,
    _In_ BOOLEAN WatchTree);

static PNOTIFY_SYNC NotifySync;
static LIST_ENTRY NotifyList;
static volatile LONG NotifyMode, NotifyCalls;
static UNICODE_STRING NotifyDirectory = RTL_CONSTANT_STRING(L"\\NotifyFltMgrExtras.tmp");

static
FLT_PREOP_CALLBACK_STATUS
FLTAPI
PreDirectoryControl(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _Flt_CompletionContext_Outptr_ PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(FltObjects);

    *CompletionContext = NULL;
    if (!NotifyMode || !IsTestFile(Data) || Data->Iopb->MinorFunction != IRP_MN_NOTIFY_CHANGE_DIRECTORY)
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    InterlockedIncrement(&NotifyCalls);
    FltNotifyFilterChangeDirectory(NotifySync, &NotifyList, Data->Iopb->TargetFileObject, (PSTRING)&NotifyDirectory,
                                   FALSE, FALSE, Data->Iopb->Parameters.DirectoryControl.NotifyDirectory.CompletionFilter,
                                   Data, NULL, NULL, NULL);
    return FLT_PREOP_PENDING;
}

static
FLT_PREOP_CALLBACK_STATUS
FLTAPI
PreFsControl(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _Flt_CompletionContext_Outptr_ PVOID *CompletionContext)
{
    ULONG Code;

    *CompletionContext = NULL;
    if (BypassMode && IsTestFile(Data) && Data->Iopb->MinorFunction == IRP_MN_USER_FS_REQUEST &&
        Data->Iopb->Parameters.FileSystemControl.Common.FsControlCode == FSCTL_MANAGE_BYPASS_IO)
    {
        UNICODE_STRING Reason = RTL_CONSTANT_STRING(L"FltMgrExtras veto");
        UNICODE_STRING Empty = { 0, 0, NULL };

        PFS_BPIO_INPUT Input = Data->Iopb->Parameters.FileSystemControl.Buffered.SystemBuffer;

        BypassResults[0] = FltVetoBypassIo(Data, FltObjects, STATUS_NOT_SUPPORTED, &Reason);
        Input->Operation = FS_BPIO_OP_ENABLE;
        BypassResults[1] = FltVetoBypassIo(Data, FltObjects, STATUS_SUCCESS, &Reason);
        BypassResults[2] = FltVetoBypassIo(Data, FltObjects, STATUS_NOT_SUPPORTED, &Empty);
        BypassResults[3] = FltVetoBypassIo(Data, FltObjects, STATUS_NOT_SUPPORTED, &Reason);
        Data->IoStatus.Status = STATUS_SUCCESS;
        Data->IoStatus.Information = Data->Iopb->Parameters.FileSystemControl.Buffered.OutputBufferLength;
        return FLT_PREOP_COMPLETE;
    }
    if (OplockMode == OPLOCK_MODE_OFF || !IsTestFile(Data) || Data->Iopb->MinorFunction != IRP_MN_USER_FS_REQUEST)
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    Code = Data->Iopb->Parameters.FileSystemControl.Common.FsControlCode;
    if (Code != FSCTL_REQUEST_BATCH_OPLOCK && Code != FSCTL_REQUEST_OPLOCK_LEVEL_2 &&
        Code != FSCTL_OPLOCK_BREAK_ACK_NO_2 && Code != FSCTL_OPLOCK_BREAK_ACKNOWLEDGE &&
        Code != FSCTL_REQUEST_OPLOCK && Code != FSCTL_REQUEST_FILTER_OPLOCK)
    {
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    LastSharedRequest = FltOplockIsSharedRequest(Data);
    LastFsctrlResult = FltOplockFsctrl(&TestOplock, Data, OplockOpenCount);
    return NoPostCallback(LastFsctrlResult);
}

static PFILE_OBJECT CopySource, CopyDestination;
static LONG CopyReadBytes, CopyWriteBytes;

static VOID
CheckCopyInformation(PFLT_CALLBACK_DATA Data, PFILE_OBJECT Target, BOOLEAN Read)
{
    COPY_INFORMATION Info;
    NTSTATUS Status;
    LARGE_INTEGER Offset;
    ULONG Length;
    LONG Position;

    if (Target == NULL || Target != (Read ? CopySource : CopyDestination))
        return;

    ok(FLT_IS_IRP_OPERATION(Data), "copy did not issue an IRP\n");
    ok_eq_int(Data->RequestorMode, KernelMode);
    Status = FltGetCopyInformationFromCallbackData(Data, &Info);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Offset = Read ? Data->Iopb->Parameters.Read.ByteOffset : Data->Iopb->Parameters.Write.ByteOffset;
    Length = Read ? Data->Iopb->Parameters.Read.Length : Data->Iopb->Parameters.Write.Length;
    Position = InterlockedExchangeAdd(Read ? &CopyReadBytes : &CopyWriteBytes, Length);
    ok_eq_pointer(Info.SourceFileObject, CopySource);
    ok(Info.SourceFileOffset == PAGE_SIZE + Position, "source offset %I64d\n", Info.SourceFileOffset);
    ok(Offset.QuadPart == (Read ? PAGE_SIZE : 2 * PAGE_SIZE) + Position, "target offset %I64d\n", Offset.QuadPart);
}

static
FLT_PREOP_CALLBACK_STATUS
FLTAPI
PreWrite(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _Flt_CompletionContext_Outptr_ PVOID *CompletionContext)
{
    CheckCopyInformation(Data, FltObjects->FileObject, FALSE);

    *CompletionContext = NULL;
    if (OplockMode == OPLOCK_MODE_OFF || !IsTestFile(Data))
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    if (!FLT_IS_IRP_OPERATION(Data))
        return FLT_PREOP_DISALLOW_FASTIO;
    if (OplockMode == OPLOCK_MODE_NONE)
    {
        NoOplockResults[0] = FltCheckOplockEx(&TestOplock, Data, 0, &TestOplockContext, OplockWaitComplete,
                                              OplockPrePost);
        NoOplockStatus[0] = Data->IoStatus.Status;
        NoOplockResults[1] = FltOplockBreakH(&TestOplock, Data, 0, &TestOplockContext, OplockWaitComplete,
                                             OplockPrePost);
        NoOplockStatus[1] = Data->IoStatus.Status;
        NoOplockResults[2] = FltOplockBreakToNoneEx(&TestOplock, Data, 0, &TestOplockContext, OplockWaitComplete,
                                                    OplockPrePost);
        NoOplockStatus[2] = Data->IoStatus.Status;
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (OplockMode == OPLOCK_MODE_CHECK)
        LastWriteResult = FltCheckOplock(&TestOplock, Data, &TestOplockContext, OplockWaitComplete, OplockPrePost);
    else
        LastWriteResult = FltOplockBreakToNone(&TestOplock, Data, &TestOplockContext, OplockWaitComplete,
                                               OplockPrePost);
    return NoPostCallback(LastWriteResult);
}

static volatile LONG QocMode;
static NTSTATUS QocRequest[4], QocRetrieve[6], QocReadRequest;
static ULONG QocSize[6];
static PVOID QocPlain;
static ULONG QocPlainSize;

static
FLT_POSTOP_CALLBACK_STATUS
FLTAPI
PostCreate(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_opt_ PVOID CompletionContext,
    _In_ FLT_POST_OPERATION_FLAGS Flags)
{
    static const ULONG Classes[6] = { QoCFileStatInformation, QoCFileLxInformation, QoCFileEaInformation,
                                      QoCFileUsnInformation, QoCFileSecurityInformation, 0x20 };
    ULONG Index;
    PVOID Info;

    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);

    if (CompletionContext == NULL)
        return FLT_POSTOP_FINISHED_PROCESSING;
    for (Index = 0; Index < RTL_NUMBER_OF(Classes); Index++)
    {
        Info = NULL;
        QocRetrieve[Index] = FltRetrieveFileInfoOnCreateCompletionEx(Filter, Data, Classes[Index], &QocSize[Index],
                                                                     &Info);
    }
    QocPlain = FltRetrieveFileInfoOnCreateCompletion(Filter, Data, QoCFileStatInformation, &QocPlainSize);
    return FLT_POSTOP_FINISHED_PROCESSING;
}

static
FLT_PREOP_CALLBACK_STATUS
FLTAPI
PreCreate(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _Flt_CompletionContext_Outptr_ PVOID *CompletionContext)
{
    *CompletionContext = NULL;
    if (QocMode && IsTestFile(Data))
    {
        QocRequest[0] = FltRequestFileInfoOnCreateCompletion(Filter, Data, QoCFileSecurityInformation);
        QocRequest[1] = FltRequestFileInfoOnCreateCompletion(Filter, Data, QoCFileStatInformation | QoCFileLxInformation |
                                                                               QoCFileEaInformation | QoCFileUsnInformation);
        QocRequest[2] = FltRequestSecurityInfoOnCreateCompletion(Filter, Data, OWNER_SECURITY_INFORMATION |
                                                                                   DACL_SECURITY_INFORMATION);
        QocRequest[3] = FltRequestFileInfoOnCreateCompletion(Filter, Data, QoCFileStatInformation);
        *CompletionContext = (PVOID)1;
        return FLT_PREOP_SYNCHRONIZE;
    }
    if (QueryMode && IsTestFile(Data))
        InterlockedIncrement(&QueryCreates);
    if (OplockMode == OPLOCK_MODE_ATOMIC && IsTestFile(Data) &&
        (Data->Iopb->Parameters.Create.Options & (FILE_RESERVE_OPFILTER | FILE_OPEN_REQUIRING_OPLOCK | FILE_RANDOM_ACCESS)))
    {
        LastCreateResult = FltOplockFsctrl(&TestOplock, Data, OplockOpenCount);
        OplockCreateStatus = Data->IoStatus.Status;
        return NoPostCallback(LastCreateResult);
    }
    if (OplockMode == OPLOCK_MODE_BREAK && IsTestFile(Data))
    {
        LastCreateResult = FltCheckOplock(&TestOplock, Data, &TestOplockContext, OplockWaitComplete, OplockPrePost);
        OplockCreateStatus = Data->IoStatus.Status;
        return NoPostCallback(LastCreateResult);
    }
    if (IsTestFile(Data) && InterlockedCompareExchange(&CreateChecked, 1, 0) == 0)
    {
        CheckIrpData(Data, FltObjects);
        CheckOpenReparse(Data);
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

static volatile LONG ReissueMode, ReissuePreReads, ReissueCalls, ReissueReissuedFlag;
static NTSTATUS ReissueBefore, ReissueAfter;
static ULONG_PTR ReissueInfoBefore, ReissueInfoAfter;

static
FLT_POSTOP_CALLBACK_STATUS
FLTAPI
PostRead(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_opt_ PVOID CompletionContext,
    _In_ FLT_POST_OPERATION_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(CompletionContext);
    UNREFERENCED_PARAMETER(Flags);

    if (ReissueMode && InterlockedIncrement(&ReissueCalls) == 1)
    {
        ReissueBefore = Data->IoStatus.Status;
        ReissueInfoBefore = Data->IoStatus.Information;
        Data->Iopb->Parameters.Read.ByteOffset.QuadPart = 512;
        ReissuePreReads = 0;
        FltReissueSynchronousIo(FltObjects->Instance, Data);
        ReissueAfter = Data->IoStatus.Status;
        ReissueInfoAfter = Data->IoStatus.Information;
        ReissueReissuedFlag = FLT_IS_REISSUED_IO(Data) ? 1 : 0;
    }
    return FLT_POSTOP_FINISHED_PROCESSING;
}

static
FLT_PREOP_CALLBACK_STATUS
FLTAPI
PreRead(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _Flt_CompletionContext_Outptr_ PVOID *CompletionContext)
{
    CheckCopyInformation(Data, FltObjects->FileObject, TRUE);
    *CompletionContext = NULL;
    if (QocMode && IsTestFile(Data))
    {
        ULONG Size;
        PVOID Info;

        QocReadRequest = FltRequestFileInfoOnCreateCompletion(Filter, Data, QoCFileStatInformation);
        QocRetrieve[5] = FltRetrieveFileInfoOnCreateCompletionEx(Filter, Data, QoCFileStatInformation, &Size, &Info);
        return FLT_PREOP_SUCCESS_NO_CALLBACK;
    }
    if (ReissueMode && IsTestFile(Data))
    {
        InterlockedIncrement(&ReissuePreReads);
        return FLT_IS_IRP_OPERATION(Data) ? FLT_PREOP_SYNCHRONIZE : FLT_PREOP_DISALLOW_FASTIO;
    }
    if (IsTestFile(Data) && InterlockedCompareExchange(&ReadChecked, 1, 0) == 0)
    {
        CheckIrpData(Data, FltObjects);
        CheckRedirectionForOperation(Data, FltObjects);
        CheckOpenReparse(Data);
        CheckLocksAndOplocks(Data);
    }
    return FLT_PREOP_SUCCESS_NO_CALLBACK;
}

static
FLT_PREOP_CALLBACK_STATUS
FLTAPI
PreLockControl(
    _Inout_ PFLT_CALLBACK_DATA Data,
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _Flt_CompletionContext_Outptr_ PVOID *CompletionContext)
{
    FLT_PREOP_CALLBACK_STATUS Result;
    UCHAR Minor;

    UNREFERENCED_PARAMETER(FltObjects);

    *CompletionContext = NULL;
    if (TestLock == NULL || !IsTestFile(Data))
        return FLT_PREOP_SUCCESS_NO_CALLBACK;

    InterlockedIncrement(&LockCalls);
    if (FLT_IS_IRP_OPERATION(Data))
        InterlockedIncrement(&LockIrpCalls);
    Minor = Data->Iopb->MinorFunction;
    if (Data->Iopb->Parameters.LockControl.ByteOffset.QuadPart == LOCK_BAD_MINOR_OFFSET)
        Data->Iopb->MinorFunction = 0x7f;
    else if (Data->Iopb->Parameters.LockControl.ByteOffset.QuadPart == LOCK_UNLOCK_ALL_OFFSET)
        Data->Iopb->MinorFunction = IRP_MN_UNLOCK_ALL;
    Result = FltProcessFileLock(TestLock, Data, &TestLockContext);
    Data->Iopb->MinorFunction = Minor;
    if (Result == FLT_PREOP_PENDING)
        PendedLockData = Data;
    LastLockResult = Result;
    return Result;
}

static
NTSTATUS
FLTAPI
InstanceSetup(
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_ FLT_INSTANCE_SETUP_FLAGS Flags,
    _In_ DEVICE_TYPE VolumeDeviceType,
    _In_ FLT_FILESYSTEM_TYPE VolumeFilesystemType)
{
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(VolumeFilesystemType);

    return VolumeDeviceType == FILE_DEVICE_DISK_FILE_SYSTEM ? STATUS_SUCCESS : STATUS_FLT_DO_NOT_ATTACH;
}

static
NTSTATUS
FLTAPI
InstanceQueryTeardown(
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_ FLT_INSTANCE_QUERY_TEARDOWN_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);

    return STATUS_SUCCESS;
}

static CONST FLT_OPERATION_REGISTRATION Operations[] =
{
    { IRP_MJ_CREATE, 0, PreCreate, PostCreate },
    { IRP_MJ_READ, 0, PreRead, PostRead },
    { IRP_MJ_LOCK_CONTROL, 0, PreLockControl, NULL },
    { IRP_MJ_FILE_SYSTEM_CONTROL, 0, PreFsControl, NULL },
    { IRP_MJ_DIRECTORY_CONTROL, 0, PreDirectoryControl, NULL },
    { IRP_MJ_WRITE, 0, PreWrite, NULL },
    { IRP_MJ_OPERATION_END }
};

static CONST FLT_REGISTRATION Registration =
{
    sizeof(FLT_REGISTRATION),
    FLT_REGISTRATION_VERSION,
    0,
    NULL,
    Operations,
    NULL,
    InstanceSetup,
    InstanceQueryTeardown,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL
};

static
NTSTATUS
WriteInstanceRegistry(VOID)
{
    static WCHAR InstanceName[] = L"FltMgrExtras Instance";
    static WCHAR Altitude[] = L"370129";
    WCHAR Path[320];
    ULONG Flags = 0;
    ULONG Features = SUPPORTED_FS_FEATURES_BYPASS_IO;
    NTSTATUS Status;

    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, ServicePath, L"SupportedFeatures", REG_DWORD, &Features,
                                   sizeof(Features));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances", ServicePath);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"DefaultInstance", REG_SZ, InstanceName,
                                   sizeof(InstanceName));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances\\%ls", ServicePath, InstanceName);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Altitude", REG_SZ, Altitude, sizeof(Altitude));
    if (!NT_SUCCESS(Status))
        return Status;
    return RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Flags", REG_DWORD, &Flags, sizeof(Flags));
}

static
VOID
TestNonIrpData(VOID)
{
    ULONG64 Storage[(sizeof(FLT_CALLBACK_DATA) + sizeof(ULONG64) - 1) / sizeof(ULONG64)];
    PFLT_CALLBACK_DATA Data = (PFLT_CALLBACK_DATA)Storage;
    FLT_IO_PARAMETER_BLOCK Iopb;
    IO_PRIORITY_INFO Info;
    COPY_INFORMATION Copy;
    GUID Guid = TestActivity;
    LPCGUID Original = NULL;
    ULONG Offset = 0x5555;

    RtlZeroMemory(Storage, sizeof(Storage));
    RtlZeroMemory(&Iopb, sizeof(Iopb));
    Data->Flags = FLTFL_CALLBACK_DATA_FAST_IO_OPERATION;
    *(PFLT_IO_PARAMETER_BLOCK *)&Data->Iopb = &Iopb;

    ok_eq_hex(FltGetActivityIdCallbackData(Data, &Guid), STATUS_NOT_SUPPORTED);
    ok_eq_hex(FltSetActivityIdCallbackData(Data, &TestActivity), STATUS_NOT_SUPPORTED);
    ok_eq_hex(FltPropagateActivityIdToThread(Data, &Guid, &Original), STATUS_NOT_SUPPORTED);
    ok(Original == NULL, "the original identifier was written\n");
    ok_eq_hex(FltGetFsZeroingOffset(Data, &Offset), STATUS_INVALID_PARAMETER);
    ok_eq_ulong(Offset, 0x5555UL);
    ok_eq_hex(FltSetFsZeroingOffset(Data, 0x200), STATUS_INVALID_PARAMETER);
    ok_eq_hex(FltSetFsZeroingOffsetRequired(Data), STATUS_INVALID_PARAMETER);
    RtlFillMemory(&Copy, sizeof(Copy), 0x55);
    ok_eq_hex(FltGetCopyInformationFromCallbackData(Data, &Copy), STATUS_INVALID_PARAMETER);
    ok(FltGetIoAttributionHandleFromCallbackData(Data) == NULL, "an attribution handle\n");
    ok_eq_hex(FltSetIoPriorityHintIntoCallbackData(Data, IoPriorityLow), STATUS_SUCCESS);
    ok_eq_int(FltGetIoPriorityHintFromCallbackData(Data), IoPriorityNormal);
    IoInitializePriorityInfo(&Info);
    ok_eq_hex(FltRetrieveIoPriorityInfo(Data, NULL, NULL, &Info), STATUS_SUCCESS);
    ok_eq_int(Info.IoPriority, IoPriorityNormal);
    IoInitializePriorityInfo(&Info);
    ok_eq_hex(FltRetrieveIoPriorityInfo(NULL, NULL, PsGetCurrentThread(), &Info), STATUS_SUCCESS);
    ok_eq_int(Info.IoPriority, IoPriorityNormal);
    ok_eq_hex(FltPropagateIrpExtension(Data, Data, 0), STATUS_INVALID_PARAMETER);
}

static
VOID
TestThreadAndFile(
    _In_ PFILE_OBJECT FileObject)
{
    PETHREAD Thread = PsGetCurrentThread();
    IO_PRIORITY_INFO Input, Output, Current;
    ULONG Read;

    ok_eq_int(FltGetIoPriorityHintFromThread(Thread), IoPriorityNormal);
    ok_eq_hex(FltSetIoPriorityHintIntoThread(Thread, IoPriorityLow), STATUS_SUCCESS);
    ok_eq_int(FltGetIoPriorityHintFromThread(Thread), IoPriorityLow);
    ok_eq_hex(FltSetIoPriorityHintIntoThread(Thread, MaxIoPriorityTypes), STATUS_INVALID_PARAMETER);
    ok_eq_hex(FltSetIoPriorityHintIntoThread(Thread, IoPriorityNormal), STATUS_SUCCESS);

    ok_eq_int(FltGetIoPriorityHintFromFileObject(FileObject), IoPriorityNormal);
    ok_eq_hex(FltSetIoPriorityHintIntoFileObject(FileObject, IoPriorityHigh), STATUS_SUCCESS);
    ok_eq_int(FltGetIoPriorityHintFromFileObject(FileObject), IoPriorityHigh);
    ok_eq_hex(FltSetIoPriorityHintIntoFileObject(FileObject, MaxIoPriorityTypes), STATUS_INVALID_PARAMETER);
    ok_eq_hex(FltSetIoPriorityHintIntoFileObject(FileObject, IoPriorityNormal), STATUS_SUCCESS);

    IoInitializePriorityInfo(&Current);
    ok_eq_hex(FltRetrieveIoPriorityInfo(NULL, NULL, Thread, &Current), STATUS_SUCCESS);
    Input = Current;
    Input.IoPriority = IoPriorityLow;
    RtlFillMemory(&Output, sizeof(Output), 0x55);
    Output.Size = sizeof(Output);
    ok_eq_hex(FltApplyPriorityInfoThread(&Input, &Output, Thread), STATUS_SUCCESS);
    ok_eq_ulong(Output.Size, (ULONG)sizeof(Output));
    ok_eq_ulong(Output.ThreadPriority, Current.ThreadPriority);
    ok_eq_int(Output.IoPriority, IoPriorityNormal);
    ok_eq_ulong(Output.PagePriority, Current.PagePriority);
    ok_eq_int(FltGetIoPriorityHintFromThread(Thread), IoPriorityLow);
    Read = 0xFF;
    ZwQueryInformationThread(NtCurrentThread(), ThreadIoPriority, &Read, sizeof(Read), NULL);
    ok_eq_ulong(Read, (ULONG)IoPriorityLow);
    ok_eq_hex(FltApplyPriorityInfoThread(&Output, NULL, Thread), STATUS_SUCCESS);
    ok_eq_int(FltGetIoPriorityHintFromThread(Thread), IoPriorityNormal);
}

static
UCHAR
InstanceStackSize(
    _In_ PFLT_INSTANCE Instance)
{
    PFLT_VOLUME Volume = NULL;
    PDEVICE_OBJECT Device = NULL;
    UCHAR StackSize = 0;

    if (NT_SUCCESS(FltGetVolumeFromInstance(Instance, &Volume)))
    {
        if (NT_SUCCESS(FltGetDeviceObject(Volume, &Device)))
        {
            StackSize = (UCHAR)Device->StackSize;
            ObDereferenceObject(Device);
        }
        FltObjectDereference(Volume);
    }
    return StackSize;
}

static
VOID
TestRedirection(
    _In_ PFLT_INSTANCE First,
    _In_ PFLT_INSTANCE Second)
{
    BOOLEAN Allowed = 0x55, Modified = 0x55;
    UCHAR FirstSize = InstanceStackSize(First), SecondSize = InstanceStackSize(Second);

    ok(FirstSize != 0 && SecondSize != 0, "stack sizes %u %u\n", FirstSize, SecondSize);
    ok_eq_hex(FltIsIoRedirectionAllowed(First, First, &Allowed), STATUS_NOT_SUPPORTED);
    ok_eq_uint(Allowed, 0x55);
    ok_eq_hex(FltAdjustDeviceStackSizeForIoRedirection(First, First, &Modified), STATUS_NOT_SUPPORTED);
    ok_eq_uint(Modified, 0x55);

    ok_eq_hex(FltIsIoRedirectionAllowed(First, Second, &Allowed), STATUS_SUCCESS);
    ok_eq_uint(Allowed, FirstSize >= SecondSize);
    ok_eq_hex(FltIsIoRedirectionAllowed(Second, First, &Allowed), STATUS_SUCCESS);
    ok_eq_uint(Allowed, SecondSize >= FirstSize);

    ok_eq_hex(FltAdjustDeviceStackSizeForIoRedirection(First, Second, &Modified), STATUS_SUCCESS);
    ok_eq_uint(Modified, FirstSize < SecondSize);
    ok_eq_uint(InstanceStackSize(First), FirstSize < SecondSize ? SecondSize : FirstSize);
    ok_eq_hex(FltIsIoRedirectionAllowed(First, Second, &Allowed), STATUS_SUCCESS);
    ok_eq_uint(Allowed, TRUE);
    ok_eq_hex(FltAdjustDeviceStackSizeForIoRedirection(First, Second, NULL), STATUS_SUCCESS);
}

static
VOID
TestInstances(VOID)
{
    PFLT_INSTANCE Instances[16];
    PFLT_VOLUME Volumes[16];
    ULONG Count = 0, Index, Other;
    NTSTATUS Status;

    OtherInstance = NULL;
    Status = FltEnumerateInstances(NULL, Filter, Instances, RTL_NUMBER_OF(Instances), &Count);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    for (Index = 0; Index < Count; Index++)
    {
        Volumes[Index] = NULL;
        if (NT_SUCCESS(FltGetVolumeFromInstance(Instances[Index], &Volumes[Index])))
            FltObjectDereference(Volumes[Index]);
    }
    ok(Count >= 2, "%lu instances\n", Count);
    for (Other = 1; Other < Count; Other++)
    {
        if (Volumes[Other] != Volumes[0])
        {
            TestRedirection(Instances[0], Instances[Other]);
            break;
        }
    }
    for (Index = 0; Index < Count; Index++)
        FltObjectDereference(Instances[Index]);
}

static
VOID
PickOtherInstance(
    _In_ PFILE_OBJECT FileObject)
{
    PFLT_INSTANCE Instances[16];
    PFLT_VOLUME Own = NULL, Volume;
    ULONG Count = 0, Index;

    OtherInstance = NULL;
    OwnInstance = NULL;
    if (!NT_SUCCESS(FltGetVolumeFromFileObject(Filter, FileObject, &Own)))
        return;
    if (NT_SUCCESS(FltEnumerateInstances(NULL, Filter, Instances, RTL_NUMBER_OF(Instances), &Count)))
    {
        for (Index = 0; Index < Count; Index++)
        {
            if (OtherInstance == NULL && NT_SUCCESS(FltGetVolumeFromInstance(Instances[Index], &Volume)))
            {
                if (Volume != Own)
                    OtherInstance = Instances[Index];
                FltObjectDereference(Volume);
                if (OtherInstance == Instances[Index])
                    continue;
            }
            if (OwnInstance == NULL && NT_SUCCESS(FltGetVolumeFromInstance(Instances[Index], &Volume)))
            {
                if (Volume == Own)
                    OwnInstance = Instances[Index];
                FltObjectDereference(Volume);
                if (OwnInstance == Instances[Index])
                    continue;
            }
            FltObjectDereference(Instances[Index]);
        }
    }
    FltObjectDereference(Own);
    ok(OtherInstance != NULL, "no instance on another volume\n");
}

static
VOID
TestFlushAndQuota(
    _In_ PFLT_INSTANCE Instance,
    _In_ PFILE_OBJECT FileObject,
    _In_ HANDLE File)
{
    static const ULONG Types[] = { 0, FLT_FLUSH_TYPE_FLUSH_AND_PURGE, FLT_FLUSH_TYPE_FILE_DATA_ONLY, FLT_FLUSH_TYPE_NO_SYNC,
                                   FLT_FLUSH_TYPE_DATA_SYNC_ONLY, 0x10 };
    ULONG64 Storage[(sizeof(FLT_CALLBACK_DATA) + sizeof(ULONG64) - 1) / sizeof(ULONG64)];
    PFLT_CALLBACK_DATA Fake = (PFLT_CALLBACK_DATA)Storage;
    UCHAR List[64], Quota[256];
    SID Sid = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { SECURITY_LOCAL_SYSTEM_RID } };
    PFILE_GET_QUOTA_INFORMATION Entry = (PFILE_GET_QUOTA_INFORMATION)List;
    IO_STATUS_BLOCK IoStatus, ZwIoStatus;
    NTSTATUS Expected;
    ULONG Index, Returned;

    ok_eq_hex(FltFlushBuffers(Instance, FileObject), STATUS_SUCCESS);
    for (Index = 0; Index < RTL_NUMBER_OF(Types); Index++)
        ok_eq_hex(FltFlushBuffers2(Instance, FileObject, Types[Index], NULL), STATUS_SUCCESS);
    RtlZeroMemory(Storage, sizeof(Storage));
    Fake->Flags = FLTFL_CALLBACK_DATA_FAST_IO_OPERATION;
    ok_eq_hex(FltFlushBuffers2(Instance, FileObject, 0, Fake), STATUS_INVALID_PARAMETER);

    RtlZeroMemory(List, sizeof(List));
    IoStatus.Information = 0x5555;
    ok_eq_hex(FltQueryQuotaInformationFile(Instance, FileObject, &IoStatus, Quota, sizeof(Quota), FALSE, List, 4, NULL,
                                           TRUE, NULL), STATUS_QUOTA_LIST_INCONSISTENT);
    ok_eq_ulongptr(IoStatus.Information, 0);
    Entry->NextEntryOffset = 0x16;
    Entry->SidLength = sizeof(Sid);
    RtlCopyMemory(&Entry->Sid, &Sid, sizeof(Sid));
    IoStatus.Information = 0x5555;
    ok_eq_hex(FltQueryQuotaInformationFile(Instance, FileObject, &IoStatus, Quota, sizeof(Quota), FALSE, List,
                                           sizeof(List), NULL, TRUE, NULL), STATUS_QUOTA_LIST_INCONSISTENT);
    ok_eq_ulongptr(IoStatus.Information, 0);
    Entry->NextEntryOffset = 0x18;
    RtlZeroMemory(List + 0x18, sizeof(List) - 0x18);
    IoStatus.Information = 0x5555;
    ok_eq_hex(FltQueryQuotaInformationFile(Instance, FileObject, &IoStatus, Quota, sizeof(Quota), FALSE, List,
                                           sizeof(List), NULL, TRUE, NULL), STATUS_QUOTA_LIST_INCONSISTENT);
    ok_eq_ulongptr(IoStatus.Information, 0x18);

    Entry->NextEntryOffset = 0;
    Expected = ZwQueryQuotaInformationFile(File, &ZwIoStatus, Quota, sizeof(Quota), FALSE, List, 0x14, NULL, TRUE);
    IoStatus.Information = 0x5555;
    Returned = 0x5555;
    ok_eq_hex(FltQueryQuotaInformationFile(Instance, FileObject, &IoStatus, Quota, sizeof(Quota), FALSE, List, 0x14, NULL,
                                           TRUE, &Returned), Expected);
    ok_eq_ulongptr(IoStatus.Information, 0x5555);
    if (!NT_SUCCESS(Expected))
        ok_eq_ulong(Returned, 0x5555UL);

    Sid.Revision = 9;
    ok_eq_hex(FltQueryQuotaInformationFile(Instance, FileObject, &IoStatus, Quota, sizeof(Quota), FALSE, NULL, 0,
                                           (PULONG)&Sid, TRUE, NULL), STATUS_INVALID_SID);
    Expected = ZwQueryQuotaInformationFile(File, &ZwIoStatus, Quota, sizeof(Quota), FALSE, NULL, 0, NULL, TRUE);
    ok_eq_hex(FltQueryQuotaInformationFile(Instance, FileObject, &IoStatus, Quota, sizeof(Quota), FALSE, NULL, 0, NULL,
                                           TRUE, NULL), Expected);
    RtlZeroMemory(Quota, sizeof(Quota));
    Expected = ZwSetQuotaInformationFile(File, &ZwIoStatus, Quota, sizeof(FILE_QUOTA_INFORMATION));
    ok_eq_hex(FltSetQuotaInformationFile(Instance, FileObject, Quota, sizeof(FILE_QUOTA_INFORMATION)), Expected);
}

static
VOID
TestPipeAndMailslot(VOID)
{
    UNICODE_STRING PipeName = RTL_CONSTANT_STRING(L"\\Device\\NamedPipe\\FltMgrExtrasPipe");
    UNICODE_STRING SlotName = RTL_CONSTANT_STRING(L"\\Device\\Mailslot\\FltMgrExtrasSlot");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    IO_DRIVER_CREATE_CONTEXT Context;
    FILE_PIPE_LOCAL_INFORMATION Pipe;
    FILE_MAILSLOT_QUERY_INFORMATION Slot;
    LARGE_INTEGER Timeout;
    PFILE_OBJECT FileObject = NULL;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    Timeout.QuadPart = -10000000LL;
    InitializeObjectAttributes(&Attributes, &PipeName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    IoStatus.Information = 0x5555;
    Status = FltCreateNamedPipeFile(Filter, NULL, &Handle, &FileObject, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                                    &Attributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_CREATE,
                                    FILE_SYNCHRONOUS_IO_NONALERT, FILE_PIPE_MESSAGE_TYPE, FILE_PIPE_MESSAGE_MODE,
                                    FILE_PIPE_QUEUE_OPERATION, 3, 4096, 8192, &Timeout, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatus.Information, FILE_CREATED);
    ok(FileObject != NULL, "no file object for the pipe\n");
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&Pipe, sizeof(Pipe));
        Status = ZwQueryInformationFile(Handle, &IoStatus, &Pipe, sizeof(Pipe), FilePipeLocalInformation);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_ulong(Pipe.NamedPipeType, FILE_PIPE_MESSAGE_TYPE);
        ok_eq_ulong(Pipe.NamedPipeConfiguration, FILE_PIPE_FULL_DUPLEX);
        ok_eq_ulong(Pipe.MaximumInstances, 3UL);
        ok_eq_ulong(Pipe.CurrentInstances, 1UL);
        ok_eq_ulong(Pipe.InboundQuota, 4096UL);
        ok_eq_ulong(Pipe.OutboundQuota, 8192UL);
        ok_eq_ulong(Pipe.NamedPipeState, FILE_PIPE_LISTENING_STATE);
        ok_eq_ulong(Pipe.NamedPipeEnd, FILE_PIPE_SERVER_END);
        if (FileObject)
            ObDereferenceObject(FileObject);
        ZwClose(Handle);
    }
    IoInitializeDriverCreateContext(&Context);
    Context.DeviceObjectHint = (PDEVICE_OBJECT)TestDriverObject->DeviceObject;
    Handle = (HANDLE)1;
    ok_eq_hex(FltCreateNamedPipeFile(Filter, NULL, &Handle, NULL, GENERIC_READ, &Attributes, &IoStatus, FILE_SHARE_READ,
                                     FILE_CREATE, 0, 0, 0, 0, 1, 0, 0, NULL, &Context), STATUS_INVALID_PARAMETER);
    ok(Handle == NULL, "the handle is %p\n", Handle);
    IoInitializeDriverCreateContext(&Context);
    Context.Size = 2;
    ok_eq_hex(FltCreateNamedPipeFile(Filter, NULL, &Handle, NULL, GENERIC_READ, &Attributes, &IoStatus, FILE_SHARE_READ,
                                     FILE_CREATE, 0, 0, 0, 0, 1, 0, 0, NULL, &Context), STATUS_INVALID_PARAMETER);

    InitializeObjectAttributes(&Attributes, &SlotName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    FileObject = NULL;
    IoStatus.Information = 0x5555;
    Status = FltCreateMailslotFile(Filter, NULL, &Handle, &FileObject, GENERIC_READ | SYNCHRONIZE, &Attributes,
                                   &IoStatus, FILE_SYNCHRONOUS_IO_NONALERT, 1024, 256, &Timeout, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatus.Information, FILE_CREATED);
    ok(FileObject != NULL, "no file object for the mailslot\n");
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&Slot, sizeof(Slot));
        Status = ZwQueryInformationFile(Handle, &IoStatus, &Slot, sizeof(Slot), FileMailslotQueryInformation);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_ulong(Slot.MaximumMessageSize, 256UL);
        ok_eq_ulong(Slot.MailslotQuota, 1024UL);
        ok_eq_ulong(Slot.NextMessageSize, MAXULONG);
        ok_eq_ulong(Slot.MessagesAvailable, 0UL);
        ok_eq_longlong(Slot.ReadTimeout.QuadPart, -10000000LL);
        if (FileObject)
            ObDereferenceObject(FileObject);
        ZwClose(Handle);
    }
    IoInitializeDriverCreateContext(&Context);
    Context.DeviceObjectHint = (PDEVICE_OBJECT)TestDriverObject->DeviceObject;
    ok_eq_hex(FltCreateMailslotFile(Filter, NULL, &Handle, NULL, GENERIC_READ, &Attributes, &IoStatus, 0, 0, 0, &Timeout,
                                    &Context), STATUS_INVALID_PARAMETER);
}

static
NTSTATUS
LockRange(
    _In_ HANDLE File,
    _In_ HANDLE Event,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ LONGLONG Offset,
    _In_ BOOLEAN FailImmediately)
{
    LARGE_INTEGER ByteOffset, Length;

    ByteOffset.QuadPart = Offset;
    Length.QuadPart = 16;
    IoStatus->Status = 0x5555;
    IoStatus->Information = 0x5555;
    if (Event != NULL)
        ZwClearEvent(Event);
    return ZwLockFile(File, Event, NULL, NULL, IoStatus, &ByteOffset, &Length, 0, FailImmediately, TRUE);
}

static
NTSTATUS
UnlockRange(
    _In_ HANDLE File,
    _In_ LONGLONG Offset)
{
    LARGE_INTEGER ByteOffset, Length;
    IO_STATUS_BLOCK IoStatus;

    ByteOffset.QuadPart = Offset;
    Length.QuadPart = 16;
    return ZwUnlockFile(File, &IoStatus, &ByteOffset, &Length, 0);
}

static
VOID
TestFileLock(
    _In_ PFILE_LOCK Lock,
    _In_ BOOLEAN WithRoutine)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\LockFltMgrExtras.tmp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus, Waiter;
    LARGE_INTEGER Timeout;
    HANDLE First, Second, Event;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&Event, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        FltFreeFileLock(Lock);
        return;
    }
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&First, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_OVERWRITE_IF, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE,
                          NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Event);
        FltFreeFileLock(Lock);
        return;
    }
    Status = ZwCreateFile(&Second, GENERIC_READ | GENERIC_WRITE, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN, FILE_NON_DIRECTORY_FILE,
                          NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(First);
        ZwClose(Event);
        FltFreeFileLock(Lock);
        return;
    }

    LockCalls = LockIrpCalls = LockRoutineCalls = 0;
    LockRoutineContext = NULL;
    LockRoutineStatus = 0x5555;
    LockRoutineLength = 0;
    PendedLockData = NULL;
    TestLock = Lock;

    Status = LockRange(First, NULL, &IoStatus, 0, TRUE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
    ok_eq_long(LockCalls, 1L);
    ok_eq_long(LockIrpCalls, 0L);
    ok_eq_int(LastLockResult, FLT_PREOP_COMPLETE);
    Status = LockRange(Second, Event, &IoStatus, 0, TRUE);
    if (Status == STATUS_PENDING)
        ZwWaitForSingleObject(Event, FALSE, NULL);
    ok_eq_hex(Status, STATUS_LOCK_NOT_GRANTED);
    ok_eq_hex(IoStatus.Status, STATUS_LOCK_NOT_GRANTED);
    ok_eq_long(LockCalls, 2L);
    ok_eq_long(LockIrpCalls, 0L);

    Status = LockRange(Second, Event, &Waiter, 0, FALSE);
    ok_eq_hex(Status, STATUS_PENDING);
    ok_eq_hex(Waiter.Status, 0x5555);
    ok_eq_long(LockCalls, 4L);
    ok_eq_long(LockIrpCalls, 1L);
    ok_eq_int(LastLockResult, FLT_PREOP_PENDING);
    ok_eq_long(LockRoutineCalls, 0L);
    Status = UnlockRange(First, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(LockCalls, 5L);
    ok_eq_long(LockRoutineCalls, WithRoutine ? 1L : 0L);
    Timeout.QuadPart = -50000000LL;
    Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Waiter.Status, STATUS_SUCCESS);
    if (WithRoutine)
    {
        ok_eq_hex(LockRoutineStatus, STATUS_SUCCESS);
        ok(LockRoutineContext == &TestLockContext, "the routine got context %p\n", LockRoutineContext);
        ok_eq_longlong(LockRoutineLength, 16LL);
    }

    ok_eq_hex(LockRange(First, NULL, &IoStatus, 0, TRUE), STATUS_LOCK_NOT_GRANTED);
    ok_eq_hex(UnlockRange(First, 0), STATUS_RANGE_NOT_LOCKED);
    ok_eq_hex(UnlockRange(Second, 0), STATUS_SUCCESS);
    ok_eq_hex(LockRange(First, NULL, &IoStatus, LOCK_BAD_MINOR_OFFSET, TRUE), STATUS_INVALID_DEVICE_REQUEST);
    ok_eq_hex(IoStatus.Status, STATUS_INVALID_DEVICE_REQUEST);
    ok_eq_int(LastLockResult, FLT_PREOP_COMPLETE);
    ok_eq_hex(LockRange(First, NULL, &IoStatus, 0x100, TRUE), STATUS_SUCCESS);
    ok_eq_hex(UnlockRange(First, LOCK_UNLOCK_ALL_OFFSET), STATUS_SUCCESS);
    ok_eq_int(LastLockResult, FLT_PREOP_COMPLETE);
    Status = LockRange(Second, Event, &IoStatus, 0x100, TRUE);
    if (Status == STATUS_PENDING)
        ZwWaitForSingleObject(Event, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(UnlockRange(Second, 0x100), STATUS_SUCCESS);
    ok_eq_long(LockCalls, 13L);
    ok_eq_long(LockIrpCalls, 1L);
    ok_eq_long(LockRoutineCalls, WithRoutine ? 1L : 0L);

    ok_eq_hex(LockRange(First, NULL, &IoStatus, 0x200, TRUE), STATUS_SUCCESS);
    Status = LockRange(Second, Event, &Waiter, 0x200, FALSE);
    ok_eq_hex(Status, STATUS_PENDING);
    ok_eq_int(LastLockResult, FLT_PREOP_PENDING);
    TestLock = NULL;
    FltFreeFileLock(Lock);
    Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Waiter.Status, STATUS_RANGE_NOT_LOCKED);
    ok_eq_long(LockRoutineCalls, WithRoutine ? 2L : 0L);
    if (WithRoutine)
        ok_eq_hex(LockRoutineStatus, STATUS_RANGE_NOT_LOCKED);

    ZwClose(Second);
    ZwClose(First);
    ZwClose(Event);
}

static
VOID
TestFileLocks(VOID)
{
    PFILE_LOCK Lock;

    Lock = FltAllocateFileLock(TestCompleteLock, NULL);
    ok(Lock != NULL, "no file lock with a completion routine\n");
    if (Lock != NULL)
        TestFileLock(Lock, TRUE);
    Lock = FltAllocateFileLock(NULL, NULL);
    ok(Lock != NULL, "no file lock\n");
    if (Lock != NULL)
        TestFileLock(Lock, FALSE);
}

typedef struct _OPLOCK_ACK
{
    HANDLE File;
    HANDLE BreakEvent;
    NTSTATUS BreakWait;
    NTSTATUS Status;
} OPLOCK_ACK, *POPLOCK_ACK;

static
VOID
NTAPI
AcknowledgeBreak(
    _In_ PVOID Context)
{
    POPLOCK_ACK Ack = Context;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -50000000LL;
    Ack->BreakWait = ZwWaitForSingleObject(Ack->BreakEvent, FALSE, &Timeout);
    Ack->Status = ZwFsControlFile(Ack->File, NULL, NULL, NULL, &IoStatus, FSCTL_OPLOCK_BREAK_ACK_NO_2, NULL, 0, NULL, 0);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
NTSTATUS
OpenOplockFileWithAccess(
    _Out_ PHANDLE File,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Disposition,
    _In_ ULONG Options)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\OplockFltMgrExtras.tmp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    *File = NULL;
    return ZwCreateFile(File, Access, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, Disposition,
                        FILE_NON_DIRECTORY_FILE | Options, NULL, 0);
}

static
NTSTATUS
OpenOplockFile(
    _Out_ PHANDLE File,
    _In_ ULONG Disposition,
    _In_ ULONG Options)
{
    return OpenOplockFileWithAccess(File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, Disposition, Options);
}

static
NTSTATUS
RequestOplock(
    _In_ HANDLE File,
    _In_opt_ HANDLE Event,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ ULONG Code)
{
    IoStatus->Status = 0x5555;
    IoStatus->Information = 0x5555;
    if (Event != NULL)
        ZwClearEvent(Event);
    return ZwFsControlFile(File, Event, NULL, NULL, IoStatus, Code, NULL, 0, NULL, 0);
}

static
VOID
BreakBatchByOpen(
    _In_ HANDLE First,
    _In_ HANDLE Event,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Disposition,
    _In_ ULONG_PTR Expected)
{
    IO_STATUS_BLOCK IoStatus, Grant;
    LARGE_INTEGER Timeout;
    HANDLE File;
    NTSTATUS Status;

    Timeout.QuadPart = -50000000LL;
    Status = RequestOplock(First, Event, &Grant, FSCTL_REQUEST_BATCH_OPLOCK);
    ok_eq_hex(Status, STATUS_PENDING);
    if (Status != STATUS_PENDING)
        return;
    Status = OpenOplockFileWithAccess(&File, Access, Disposition, FILE_SYNCHRONOUS_IO_NONALERT | FILE_COMPLETE_IF_OPLOCKED);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(OplockCreateStatus, STATUS_OPLOCK_BREAK_IN_PROGRESS);
    if (NT_SUCCESS(Status))
        ZwClose(File);
    Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Grant.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Grant.Information, Expected);
    Status = RequestOplock(First, NULL, &IoStatus, FSCTL_OPLOCK_BREAK_ACK_NO_2);
    if (Status == STATUS_PENDING)
        ZwWaitForSingleObject(First, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);
}

typedef struct _CACHE_ACK
{
    HANDLE File;
    HANDLE BreakEvent;
    PREQUEST_OPLOCK_OUTPUT_BUFFER Broken;
    NTSTATUS BreakWait;
    NTSTATUS Status;
} CACHE_ACK, *PCACHE_ACK;

static
VOID
NTAPI
AcknowledgeCacheBreak(
    _In_ PVOID Context)
{
    PCACHE_ACK Ack = Context;
    REQUEST_OPLOCK_INPUT_BUFFER Input;
    REQUEST_OPLOCK_OUTPUT_BUFFER Output;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -50000000LL;
    Ack->BreakWait = ZwWaitForSingleObject(Ack->BreakEvent, FALSE, &Timeout);
    RtlZeroMemory(&Input, sizeof(Input));
    RtlZeroMemory(&Output, sizeof(Output));
    Input.StructureVersion = REQUEST_OPLOCK_CURRENT_VERSION;
    Input.StructureLength = sizeof(Input);
    Input.RequestedOplockLevel = 0;
    Input.Flags = REQUEST_OPLOCK_INPUT_FLAG_ACK;
    Output.StructureVersion = REQUEST_OPLOCK_CURRENT_VERSION;
    Output.StructureLength = sizeof(Output);
    Ack->Status = ZwFsControlFile(Ack->File, NULL, NULL, NULL, &IoStatus, FSCTL_REQUEST_OPLOCK, &Input, sizeof(Input),
                                  &Output, sizeof(Output));
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
TestCacheAndFilterOplocks(
    _In_ HANDLE First,
    _In_ HANDLE Second,
    _In_ HANDLE Event)
{
    REQUEST_OPLOCK_INPUT_BUFFER Input;
    REQUEST_OPLOCK_OUTPUT_BUFFER Output;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus, Grant;
    LARGE_INTEGER Timeout, Offset;
    HANDLE Thread, File;
    CACHE_ACK Ack;
    UCHAR Byte = 0;
    LONG Waits = OplockWaitCalls, PrePosts = OplockPrePostCalls;
    NTSTATUS Status;

    Timeout.QuadPart = -50000000LL;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    RtlZeroMemory(&Input, sizeof(Input));
    RtlZeroMemory(&Output, sizeof(Output));
    Input.StructureVersion = REQUEST_OPLOCK_CURRENT_VERSION;
    Input.StructureLength = sizeof(Input);
    Input.RequestedOplockLevel = OPLOCK_LEVEL_CACHE_READ | OPLOCK_LEVEL_CACHE_HANDLE;
    Input.Flags = REQUEST_OPLOCK_INPUT_FLAG_REQUEST;
    Output.StructureVersion = REQUEST_OPLOCK_CURRENT_VERSION;
    Output.StructureLength = sizeof(Output);
    OplockOpenCount = 0;
    OplockMode = OPLOCK_MODE_CHECK;
    ZwClearEvent(Event);
    Grant.Status = 0x5555;
    Status = ZwFsControlFile(First, Event, NULL, NULL, &Grant, FSCTL_REQUEST_OPLOCK, &Input, sizeof(Input), &Output,
                             sizeof(Output));
    ok_eq_hex(Status, STATUS_PENDING);
    ok_eq_int(LastFsctrlResult, FLT_PREOP_PENDING);
    ok_eq_uint(LastSharedRequest, TRUE);
    ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
    Ack.File = First;
    Ack.BreakEvent = Event;
    Ack.Broken = &Output;
    Ack.BreakWait = 0x5555;
    Ack.Status = 0x5555;
    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, &Attributes, NULL, NULL, AcknowledgeCacheBreak, &Ack);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Offset.QuadPart = 0;
        Status = ZwWriteFile(Second, NULL, NULL, NULL, &IoStatus, &Byte, 1, &Offset, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_int(LastWriteResult, FLT_PREOP_SUCCESS_WITH_CALLBACK);
        ok_eq_long(OplockWaitCalls - Waits, 0L);
        ok_eq_long(OplockPrePostCalls - PrePosts, 0L);
        ZwWaitForSingleObject(Thread, FALSE, NULL);
        ZwClose(Thread);
        ok_eq_hex(Ack.BreakWait, STATUS_SUCCESS);
        ok_eq_hex(Grant.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Grant.Information, sizeof(Output));
        ok_eq_ulong(Output.OriginalOplockLevel, (ULONG)(OPLOCK_LEVEL_CACHE_READ | OPLOCK_LEVEL_CACHE_HANDLE));
        ok_eq_ulong(Output.NewOplockLevel, 0UL);
        ok_eq_ulong(Output.Flags, (ULONG)REQUEST_OPLOCK_OUTPUT_FLAG_ACK_REQUIRED);
        ok_eq_hex(Ack.Status, STATUS_SUCCESS);
        ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);
    }

    OplockMode = OPLOCK_MODE_BREAK;
    OplockOpenCount = 1;
    Status = RequestOplock(First, Event, &Grant, FSCTL_REQUEST_FILTER_OPLOCK);
    ok_eq_hex(Status, STATUS_PENDING);
    ok_eq_int(LastFsctrlResult, FLT_PREOP_PENDING);
    ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
    Status = OpenOplockFileWithAccess(&File, GENERIC_WRITE | SYNCHRONIZE, FILE_OPEN,
                                      FILE_SYNCHRONOUS_IO_NONALERT | FILE_COMPLETE_IF_OPLOCKED);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_int(LastCreateResult, FLT_PREOP_SUCCESS_WITH_CALLBACK);
    ok_eq_hex(OplockCreateStatus, STATUS_OPLOCK_BREAK_IN_PROGRESS);
    if (NT_SUCCESS(Status))
        ZwClose(File);
    Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Grant.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Grant.Information, FILE_OPLOCK_BROKEN_TO_NONE);
    ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
    Status = RequestOplock(First, NULL, &IoStatus, FSCTL_OPLOCK_BREAK_ACK_NO_2);
    if (Status == STATUS_PENDING)
        ZwWaitForSingleObject(First, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);
}

static
VOID
TestOplockCancel(
    _In_ HANDLE First,
    _In_ HANDLE Event)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus, Grant, Write;
    LARGE_INTEGER Timeout, Offset;
    HANDLE File, WriteEvent;
    LONG Waits, PrePosts;
    UCHAR Byte = 0;
    NTSTATUS Status;

    Timeout.QuadPart = -50000000LL;
    OplockOpenCount = 1;
    OplockMode = OPLOCK_MODE_BREAK;
    Status = RequestOplock(First, Event, &Grant, FSCTL_REQUEST_BATCH_OPLOCK);
    ok_eq_hex(Status, STATUS_PENDING);
    Status = ZwCancelIoFile(First, &IoStatus);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
    Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Grant.Status, STATUS_CANCELLED);
    ok_eq_ulongptr(Grant.Information, 0);
    ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&WriteEvent, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = RequestOplock(First, Event, &Grant, FSCTL_REQUEST_BATCH_OPLOCK);
    ok_eq_hex(Status, STATUS_PENDING);
    Status = OpenOplockFileWithAccess(&File, GENERIC_WRITE, FILE_OPEN, FILE_COMPLETE_IF_OPLOCKED);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(OplockCreateStatus, STATUS_OPLOCK_BREAK_IN_PROGRESS);
    if (NT_SUCCESS(Status))
    {
        Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Grant.Information, FILE_OPLOCK_BROKEN_TO_LEVEL_2);
        Waits = OplockWaitCalls;
        PrePosts = OplockPrePostCalls;
        OplockMode = OPLOCK_MODE_CHECK;
        Offset.QuadPart = 0;
        Write.Status = 0x5555;
        Status = ZwWriteFile(File, WriteEvent, NULL, NULL, &Write, &Byte, 1, &Offset, NULL);
        ok_eq_hex(Status, STATUS_PENDING);
        ok_eq_int(LastWriteResult, FLT_PREOP_PENDING);
        ok_eq_long(OplockWaitCalls - Waits, 0L);
        ok_eq_long(OplockPrePostCalls - PrePosts, 1L);
        Status = ZwCancelIoFile(File, &IoStatus);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = ZwWaitForSingleObject(WriteEvent, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_hex(Write.Status, STATUS_CANCELLED);
        ok_eq_long(OplockWaitCalls - Waits, 1L);
        ok_eq_hex(OplockWaitStatus, STATUS_CANCELLED);
        OplockMode = OPLOCK_MODE_BREAK;
        Status = RequestOplock(First, NULL, &IoStatus, FSCTL_OPLOCK_BREAK_ACK_NO_2);
        if (Status == STATUS_PENDING)
            ZwWaitForSingleObject(First, FALSE, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);
        ZwClose(File);
    }
    ZwClose(WriteEvent);
}

static
VOID
TestAtomicOplocks(
    _In_ HANDLE Event)
{
    REQUEST_OPLOCK_INPUT_BUFFER Input;
    REQUEST_OPLOCK_OUTPUT_BUFFER Output;
    IO_STATUS_BLOCK Grant;
    LARGE_INTEGER Timeout;
    HANDLE File;
    NTSTATUS Status;

    Timeout.QuadPart = -10000000LL;
    OplockOpenCount = 1;
    OplockMode = OPLOCK_MODE_ATOMIC;
    OplockCreateStatus = 0x5555;
    Status = OpenOplockFileWithAccess(&File, FILE_READ_DATA | SYNCHRONIZE, FILE_OPEN, FILE_RESERVE_OPFILTER);
    ok_eq_hex(Status, STATUS_OPLOCK_NOT_GRANTED);
    ok_eq_int(LastCreateResult, FLT_PREOP_COMPLETE);
    ok_eq_hex(OplockCreateStatus, STATUS_OPLOCK_NOT_GRANTED);
    ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);
    if (NT_SUCCESS(Status))
    {
        Status = RequestOplock(File, Event, &Grant, FSCTL_REQUEST_FILTER_OPLOCK);
        ok(0, "the filter oplock reservation was granted: %lx\n", Status);
        OplockMode = OPLOCK_MODE_OFF;
        FltUninitializeOplock(&TestOplock);
        ZwWaitForSingleObject(Event, FALSE, &Timeout);
        ZwClose(File);
        FltInitializeOplock(&TestOplock);
    }

    OplockMode = OPLOCK_MODE_ATOMIC;
    OplockCreateStatus = 0x5555;
    Status = OpenOplockFileWithAccess(&File, FILE_READ_DATA | SYNCHRONIZE, FILE_OPEN, FILE_OPEN_REQUIRING_OPLOCK);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_int(LastCreateResult, FLT_PREOP_SUCCESS_WITH_CALLBACK);
    ok_eq_hex(OplockCreateStatus, STATUS_SUCCESS);
    ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&Input, sizeof(Input));
        RtlZeroMemory(&Output, sizeof(Output));
        Input.StructureVersion = REQUEST_OPLOCK_CURRENT_VERSION;
        Input.StructureLength = sizeof(Input);
        Input.RequestedOplockLevel = OPLOCK_LEVEL_CACHE_READ | OPLOCK_LEVEL_CACHE_HANDLE;
        Input.Flags = REQUEST_OPLOCK_INPUT_FLAG_REQUEST;
        Output.StructureVersion = REQUEST_OPLOCK_CURRENT_VERSION;
        Output.StructureLength = sizeof(Output);
        OplockOpenCount = 0;
        ZwClearEvent(Event);
        Grant.Status = 0x5555;
        Status = ZwFsControlFile(File, Event, NULL, NULL, &Grant, FSCTL_REQUEST_OPLOCK, &Input, sizeof(Input),
                                 &Output, sizeof(Output));
        ok_eq_hex(Status, STATUS_PENDING);
        ok_eq_int(LastFsctrlResult, FLT_PREOP_PENDING);
        ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
        OplockMode = OPLOCK_MODE_OFF;
        FltUninitializeOplock(&TestOplock);
        Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_hex(Grant.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Grant.Information, sizeof(Output));
        ZwClose(File);
        FltInitializeOplock(&TestOplock);
    }
    OplockMode = OPLOCK_MODE_ATOMIC;
    Status = OpenOplockFileWithAccess(&File, FILE_READ_DATA | SYNCHRONIZE, FILE_OPEN, FILE_RANDOM_ACCESS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_int(LastCreateResult, FLT_PREOP_SUCCESS_WITH_CALLBACK);
    ok_eq_hex(OplockCreateStatus, STATUS_SUCCESS);
    ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);
    if (NT_SUCCESS(Status))
        ZwClose(File);

    OplockOpenCount = 2;
    Status = OpenOplockFileWithAccess(&File, FILE_READ_DATA | SYNCHRONIZE, FILE_OPEN, FILE_OPEN_REQUIRING_OPLOCK);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_int(LastCreateResult, FLT_PREOP_SUCCESS_WITH_CALLBACK);
    ok_eq_hex(OplockCreateStatus, STATUS_SUCCESS);
    ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
    if (NT_SUCCESS(Status))
    {
        OplockMode = OPLOCK_MODE_OFF;
        ZwClose(File);
        FltUninitializeOplock(&TestOplock);
        FltInitializeOplock(&TestOplock);
    }

    OplockOpenCount = 1;
    OplockMode = OPLOCK_MODE_ATOMIC;
    Status = OpenOplockFileWithAccess(&File, FILE_READ_DATA | SYNCHRONIZE, FILE_OPEN, FILE_OPEN_REQUIRING_OPLOCK);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
    if (NT_SUCCESS(Status))
    {
        HANDLE Other;

        OplockMode = OPLOCK_MODE_BREAK;
        OplockCreateStatus = 0x5555;
        Status = OpenOplockFileWithAccess(&Other, GENERIC_WRITE | SYNCHRONIZE, FILE_OPEN,
                                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_COMPLETE_IF_OPLOCKED);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_int(LastCreateResult, FLT_PREOP_SUCCESS_WITH_CALLBACK);
        ok_eq_hex(OplockCreateStatus, STATUS_SUCCESS);
        ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
        if (NT_SUCCESS(Status))
            ZwClose(Other);
        RtlZeroMemory(&Input, sizeof(Input));
        RtlZeroMemory(&Output, sizeof(Output));
        Input.StructureVersion = REQUEST_OPLOCK_CURRENT_VERSION;
        Input.StructureLength = sizeof(Input);
        Input.RequestedOplockLevel = OPLOCK_LEVEL_CACHE_READ | OPLOCK_LEVEL_CACHE_HANDLE;
        Input.Flags = REQUEST_OPLOCK_INPUT_FLAG_REQUEST;
        Output.StructureVersion = REQUEST_OPLOCK_CURRENT_VERSION;
        Output.StructureLength = sizeof(Output);
        OplockOpenCount = 0;
        ZwClearEvent(Event);
        Grant.Status = 0x5555;
        Status = ZwFsControlFile(File, Event, NULL, NULL, &Grant, FSCTL_REQUEST_OPLOCK, &Input, sizeof(Input),
                                 &Output, sizeof(Output));
        ok_eq_hex(Status, STATUS_PENDING);
        ok_eq_int(LastFsctrlResult, FLT_PREOP_PENDING);
        ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
        OplockMode = OPLOCK_MODE_OFF;
        FltUninitializeOplock(&TestOplock);
        Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_hex(Grant.Status, STATUS_SUCCESS);
        ZwClose(File);
        FltInitializeOplock(&TestOplock);
    }
    OplockMode = OPLOCK_MODE_OFF;
}

static
VOID
TestOplocks(VOID)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus, Grant;
    LARGE_INTEGER Timeout, Offset;
    HANDLE First, SyncFile, Second, Third, Event, Thread;
    OPLOCK_ACK Ack;
    UCHAR Byte = 0;
    NTSTATUS Status;

    TestOplock = NULL;
    FltInitializeOplock(&TestOplock);
    Timeout.QuadPart = -50000000LL;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&Event, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = OpenOplockFile(&First, FILE_OVERWRITE_IF, FILE_DELETE_ON_CLOSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = OpenOplockFile(&SyncFile, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (First == NULL || SyncFile == NULL)
    {
        if (First != NULL)
            ZwClose(First);
        if (SyncFile != NULL)
            ZwClose(SyncFile);
        ZwClose(Event);
        return;
    }

    OplockOpenCount = 1;
    OplockMode = OPLOCK_MODE_BREAK;
    Status = RequestOplock(SyncFile, NULL, &IoStatus, FSCTL_REQUEST_BATCH_OPLOCK);
    ok_eq_hex(Status, STATUS_OPLOCK_NOT_GRANTED);
    ok_eq_hex(IoStatus.Status, 0x5555);
    ok_eq_int(LastFsctrlResult, FLT_PREOP_COMPLETE);
    ok_eq_uint(LastSharedRequest, FALSE);

    Status = RequestOplock(First, Event, &Grant, FSCTL_REQUEST_BATCH_OPLOCK);
    ok_eq_hex(Status, STATUS_PENDING);
    ok_eq_hex(Grant.Status, 0x5555);
    ok_eq_int(LastFsctrlResult, FLT_PREOP_PENDING);
    ok_eq_uint(LastSharedRequest, FALSE);
    ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
    ok_eq_uint(FltCurrentBatchOplock(&TestOplock), TRUE);

    Status = OpenOplockFile(&Second, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT | FILE_COMPLETE_IF_OPLOCKED);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_int(LastCreateResult, FLT_PREOP_SUCCESS_WITH_CALLBACK);
    ok_eq_hex(OplockCreateStatus, STATUS_OPLOCK_BREAK_IN_PROGRESS);
    ok_eq_long(OplockWaitCalls, 0L);
    ok_eq_long(OplockPrePostCalls, 0L);
    Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Grant.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Grant.Information, FILE_OPLOCK_BROKEN_TO_LEVEL_2);
    ok_eq_uint(FltCurrentBatchOplock(&TestOplock), TRUE);
    Status = RequestOplock(First, NULL, &IoStatus, FSCTL_OPLOCK_BREAK_ACK_NO_2);
    if (Status == STATUS_PENDING)
        ZwWaitForSingleObject(First, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
    ok_eq_int(LastFsctrlResult, FLT_PREOP_COMPLETE);
    ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);

    Status = RequestOplock(First, Event, &Grant, FSCTL_REQUEST_BATCH_OPLOCK);
    ok_eq_hex(Status, STATUS_PENDING);
    Ack.File = First;
    Ack.BreakEvent = Event;
    Ack.BreakWait = 0x5555;
    Ack.Status = 0x5555;
    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, &Attributes, NULL, NULL, AcknowledgeBreak, &Ack);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = OpenOplockFile(&Third, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_int(LastCreateResult, FLT_PREOP_PENDING);
        ok_eq_long(OplockWaitCalls, 1L);
        ok_eq_long(OplockPrePostCalls, 1L);
        ok_eq_hex(OplockWaitStatus, STATUS_SUCCESS);
        ok_eq_long(OplockWrongContext, 0L);
        ZwWaitForSingleObject(Thread, FALSE, NULL);
        ZwClose(Thread);
        ok_eq_hex(Ack.BreakWait, STATUS_SUCCESS);
        ok_eq_hex(Ack.Status, STATUS_SUCCESS);
        ok_eq_hex(Grant.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Grant.Information, FILE_OPLOCK_BROKEN_TO_LEVEL_2);
        ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);
        if (NT_SUCCESS(Status))
            ZwClose(Third);
    }

    BreakBatchByOpen(First, Event, FILE_READ_DATA | SYNCHRONIZE, FILE_OPEN, FILE_OPLOCK_BROKEN_TO_LEVEL_2);
    BreakBatchByOpen(First, Event, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, FILE_OVERWRITE_IF,
                     FILE_OPLOCK_BROKEN_TO_NONE);

    OplockOpenCount = 0;
    Status = RequestOplock(First, Event, &Grant, FSCTL_REQUEST_OPLOCK_LEVEL_2);
    ok_eq_hex(Status, STATUS_PENDING);
    ok_eq_int(LastFsctrlResult, FLT_PREOP_PENDING);
    ok_eq_uint(LastSharedRequest, TRUE);
    ok_eq_uint(FltCurrentOplock(&TestOplock), TRUE);
    Offset.QuadPart = 0;
    if (Second != NULL)
    {
        Status = ZwWriteFile(Second, NULL, NULL, NULL, &IoStatus, &Byte, 1, &Offset, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_int(LastWriteResult, FLT_PREOP_SUCCESS_WITH_CALLBACK);
    }
    Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Grant.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Grant.Information, FILE_OPLOCK_BROKEN_TO_NONE);
    ok_eq_uint(FltCurrentOplock(&TestOplock), FALSE);
    ok_eq_long(OplockWaitCalls, 1L);
    ok_eq_long(OplockPrePostCalls, 1L);

    if (Second != NULL)
        TestCacheAndFilterOplocks(First, Second, Event);

    TestOplockCancel(First, Event);

    OplockMode = OPLOCK_MODE_NONE;
    if (Second != NULL)
    {
        Status = ZwWriteFile(Second, NULL, NULL, NULL, &IoStatus, &Byte, 1, &Offset, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_int(NoOplockResults[0], FLT_PREOP_SUCCESS_WITH_CALLBACK);
        ok_eq_int(NoOplockResults[1], FLT_PREOP_SUCCESS_WITH_CALLBACK);
        ok_eq_int(NoOplockResults[2], FLT_PREOP_SUCCESS_WITH_CALLBACK);
        ok_eq_hex(NoOplockStatus[0], STATUS_SUCCESS);
        ok_eq_hex(NoOplockStatus[1], STATUS_SUCCESS);
        ok_eq_hex(NoOplockStatus[2], STATUS_SUCCESS);
        ok_eq_long(OplockWaitCalls, 2L);
        ok_eq_long(OplockPrePostCalls, 2L);
        ZwClose(Second);
    }
    OplockMode = OPLOCK_MODE_OFF;
    TestAtomicOplocks(Event);

    ZwClose(SyncFile);
    ZwClose(First);
    ZwClose(Event);
    FltUninitializeOplock(&TestOplock);
}

static
VOID
TestFastIoMdl(
    _In_ PFLT_INSTANCE Instance)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\MdlFltMgrExtras.tmp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    PFILE_OBJECT FileObject;
    PUCHAR Buffer;
    PMDL Mdl;
    HANDLE File;
    BOOLEAN Result;
    ULONG Index;
    NTSTATUS Status;

    Buffer = ExAllocatePoolZero(NonPagedPoolNx, PAGE_SIZE, 'xEtF');
    ok(Buffer != NULL, "no buffer\n");
    if (Buffer == NULL)
        return;
    for (Index = 0; Index < PAGE_SIZE; Index++)
        Buffer[Index] = (UCHAR)(Index * 7);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, 'xEtF');
        return;
    }
    Offset.QuadPart = 0;
    Status = ZwWriteFile(File, NULL, NULL, NULL, &IoStatus, Buffer, PAGE_SIZE, &Offset, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer, 16, &Offset, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        IoStatus.Status = 0x5555;
        IoStatus.Information = 0x5555;
        Mdl = (PMDL)(ULONG_PTR)1;
        Result = FltFastIoMdlRead(Instance, FileObject, NULL, 512, 0, &Mdl, &IoStatus);
        ok_eq_uint(Result, FALSE);
        ok_eq_hex(IoStatus.Status, STATUS_INVALID_PARAMETER);
        ok_eq_ulongptr(IoStatus.Information, 0);
        ok(Mdl == (PMDL)(ULONG_PTR)1, "the MDL chain was written: %p\n", Mdl);

        Mdl = NULL;
        Offset.QuadPart = 512;
        IoStatus.Status = 0x5555;
        Result = FltFastIoMdlRead(Instance, FileObject, &Offset, 512, 0, &Mdl, &IoStatus);
        ok_eq_uint(Result, FALSE);
        ok_eq_hex(IoStatus.Status, STATUS_FLT_DISALLOW_FAST_IO);
        ok_eq_ulongptr(IoStatus.Information, 0);
        ok(Mdl == NULL, "the MDL chain is %p\n", Mdl);

        Offset.QuadPart = 1024;
        IoStatus.Status = 0x5555;
        Result = FltFastIoPrepareMdlWrite(Instance, FileObject, &Offset, 256, 0, &Mdl, &IoStatus);
        ok_eq_uint(Result, FALSE);
        ok_eq_hex(IoStatus.Status, STATUS_FLT_DISALLOW_FAST_IO);
        ok_eq_ulongptr(IoStatus.Information, 0);
        ok(Mdl == NULL, "the MDL chain is %p\n", Mdl);
        ObDereferenceObject(FileObject);
    }
    ZwClose(File);
    ExFreePoolWithTag(Buffer, 'xEtF');
}

static
VOID
TestBypassIoVeto(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\BypassFltMgrExtras.tmp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    FS_BPIO_INPUT Input;
    PFS_BPIO_OUTPUT Output;
    HANDLE File;
    NTSTATUS Status;
    ULONG Index;

    Output = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Output), 'xEtF');
    ok(Output != NULL, "no buffer\n");
    if (Output == NULL)
        return;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Output, 'xEtF');
        return;
    }

    BypassMode = 1;
    RtlZeroMemory(&Input, sizeof(Input));
    Input.Operation = FS_BPIO_OP_DISABLE;
    RtlFillMemory(Output, sizeof(*Output), 0x55);
    for (Index = 0; Index < RTL_NUMBER_OF(BypassResults); Index++)
        BypassResults[Index] = 0x5555;
    Status = ZwFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_MANAGE_BYPASS_IO, &Input, sizeof(Input), Output,
                             sizeof(*Output));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatus.Information, sizeof(*Output));
    ok_eq_hex(BypassResults[0], STATUS_NOT_SUPPORTED);
    ok_eq_hex(BypassResults[1], STATUS_INVALID_PARAMETER_3);
    ok_eq_hex(BypassResults[2], STATUS_INVALID_PARAMETER_4);
    ok_eq_hex(BypassResults[3], STATUS_SUCCESS);
    ok_eq_ulong((ULONG)Output->Operation, (ULONG)FS_BPIO_OP_ENABLE);
    ok_eq_ulong((ULONG)Output->OutFlags, 0UL);
    ok_eq_ulonglong(Output->Reserved1, 0ULL);
    ok_eq_ulonglong(Output->Reserved2, 0ULL);
    ok_eq_hex(Output->Enable.OpStatus, STATUS_NOT_SUPPORTED);
    ok_eq_uint(Output->Enable.FailingDriverNameLen, 19);
    ok(RtlEqualMemory(Output->Enable.FailingDriverName, L"Kmtest-FltMgrExtras", 19 * sizeof(WCHAR)),
       "the failing driver is %.19ls\n", Output->Enable.FailingDriverName);
    ok_eq_uint(Output->Enable.FailureReasonLen, 17);
    ok(RtlEqualMemory(Output->Enable.FailureReason, L"FltMgrExtras veto", 17 * sizeof(WCHAR)),
       "the failure reason is %.17ls\n", Output->Enable.FailureReason);
    BypassMode = 0;
    ZwClose(File);
    ExFreePoolWithTag(Output, 'xEtF');
}

static const GUID TagGuid = { 0x1b2c3d4e, 0x5f60, 0x4718, { 0x92, 0xa3, 0xb4, 0xc5, 0xd6, 0xe7, 0xf8, 0x09 } };
static const GUID OtherTagGuid = { 0x2b2c3d4e, 0x5f60, 0x4718, { 0x92, 0xa3, 0xb4, 0xc5, 0xd6, 0xe7, 0xf8, 0x09 } };
#define TEST_REPARSE_TAG 0x0000BEEF

static
NTSTATUS
QueryReparse(
    _In_ HANDLE File,
    _Out_writes_bytes_(512) PREPARSE_GUID_DATA_BUFFER Buffer,
    _Out_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    RtlFillMemory(Buffer, 512, 0x55);
    IoStatus.Information = 0x5555;
    Status = ZwFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_GET_REPARSE_POINT, NULL, 0, Buffer, 512);
    *Information = IoStatus.Information;
    return Status;
}

static
VOID
TestTagFile(
    _In_ PFLT_INSTANCE Instance)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\TagFltMgrExtras.tmp");
    static const GUID NullGuid = { 0 };
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    PREPARSE_GUID_DATA_BUFFER Buffer;
    PFILE_OBJECT FileObject;
    ULONG_PTR Information;
    UCHAR Data[6] = "hello";
    HANDLE File;
    NTSTATUS Status;

    Buffer = ExAllocatePoolZero(NonPagedPoolNx, 512, 'xEtF');
    ok(Buffer != NULL, "no buffer\n");
    if (Buffer == NULL)
        return;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, 'xEtF');
        return;
    }
    Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_hex(FltTagFile(Instance, FileObject, TEST_REPARSE_TAG, NULL, Data, 6), STATUS_INVALID_PARAMETER);
        ok_eq_hex(FltTagFile(Instance, FileObject, TEST_REPARSE_TAG, (GUID *)&NullGuid, Data, 6),
                  STATUS_INVALID_PARAMETER);
        ok_eq_hex(FltUntagFile(Instance, FileObject, TEST_REPARSE_TAG, NULL), STATUS_INVALID_PARAMETER);
        ok_eq_hex(FltTagFileEx(Instance, FileObject, TEST_REPARSE_TAG, NULL, Data, 6, 0, NULL, 0),
                  STATUS_INVALID_PARAMETER);
        ok_eq_hex(FltTagFileEx(Instance, FileObject, TEST_REPARSE_TAG, (GUID *)&TagGuid, Data, 6, TEST_REPARSE_TAG,
                               NULL, 0), STATUS_INVALID_PARAMETER);
        Status = QueryReparse(File, Buffer, &Information);
        ok(!NT_SUCCESS(Status), "an untagged file has a reparse point: %lx\n", Status);

        Status = FltTagFile(Instance, FileObject, TEST_REPARSE_TAG, (GUID *)&TagGuid, Data, 6);
        if (NT_SUCCESS(Status))
        {
            ok_eq_hex(QueryReparse(File, Buffer, &Information), STATUS_SUCCESS);
            ok_eq_ulongptr(Information, REPARSE_GUID_DATA_BUFFER_HEADER_SIZE + 6);
            ok_eq_ulong(Buffer->ReparseTag, (ULONG)TEST_REPARSE_TAG);
            ok_eq_uint(Buffer->ReparseDataLength, 6);
            ok_eq_uint(Buffer->Reserved, 0);
            ok(IsEqualGUID(&Buffer->ReparseGuid, &TagGuid), "the reparse GUID differs\n");
            ok(RtlEqualMemory(Buffer->GenericReparseBuffer.DataBuffer, Data, 6), "the reparse data differs\n");
            ok(!NT_SUCCESS(FltUntagFile(Instance, FileObject, TEST_REPARSE_TAG, (GUID *)&OtherTagGuid)),
               "a tag with another GUID was removed\n");
            ok_eq_hex(FltUntagFile(Instance, FileObject, TEST_REPARSE_TAG, (GUID *)&TagGuid), STATUS_SUCCESS);
            ok_eq_hex(QueryReparse(File, Buffer, &Information), STATUS_NOT_A_REPARSE_POINT);
        }
        else
        {
            Status = QueryReparse(File, Buffer, &Information);
            ok(!NT_SUCCESS(Status), "a refused tag left a reparse point: %lx\n", Status);
        }
        ObDereferenceObject(FileObject);
    }
    ZwClose(File);
    ExFreePoolWithTag(Buffer, 'xEtF');
}

static
VOID
TestQueryByName(
    _In_ PFLT_INSTANCE Instance)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\QueryFltMgrExtras.tmp");
    UNICODE_STRING Missing = RTL_CONSTANT_STRING(L"\\SystemRoot\\MissingFltMgrExtras.tmp");
    OBJECT_ATTRIBUTES Attributes, MissingAttributes;
    IO_DRIVER_CREATE_CONTEXT Context;
    FILE_STAT_INFORMATION Standard;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    UCHAR Data[100] = { 0 };
    UCHAR Big[256];
    HANDLE File;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    InitializeObjectAttributes(&MissingAttributes, &Missing, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Offset.QuadPart = 0;
    Status = ZwWriteFile(File, NULL, NULL, NULL, &IoStatus, Data, sizeof(Data), &Offset, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);

    QueryMode = 1;
    QueryCreates = 0;
    RtlFillMemory(&Standard, sizeof(Standard), 0x55);
    IoStatus.Information = 0x5555;
    Status = FltQueryInformationByName(Filter, NULL, &Attributes, &IoStatus, &Standard, sizeof(Standard),
                                       FileStatInformation, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatus.Information, sizeof(FILE_STAT_INFORMATION));
    ok_eq_longlong(Standard.EndOfFile.QuadPart, 100LL);
    ok_eq_ulong(Standard.NumberOfLinks, 1UL);
    ok_eq_hex(Standard.FileAttributes, FILE_ATTRIBUTE_ARCHIVE);
    ok_eq_long(QueryCreates, 1L);
    QueryCreates = 0;
    RtlFillMemory(&Standard, sizeof(Standard), 0x55);
    IoStatus.Information = 0x5555;
    Status = FltQueryInformationByName(Filter, Instance, &Attributes, &IoStatus, &Standard, sizeof(Standard),
                                       FileStatInformation, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatus.Information, sizeof(FILE_STAT_INFORMATION));
    ok_eq_longlong(Standard.EndOfFile.QuadPart, 100LL);
    ok_eq_long(QueryCreates, 0L);
    IoInitializeDriverCreateContext(&Context);
    Context.DeviceObjectHint = (PDEVICE_OBJECT)TestDriverObject->DeviceObject;
    ok_eq_hex(FltQueryInformationByName(Filter, NULL, &Attributes, &IoStatus, &Standard, sizeof(Standard),
                                        FileStatInformation, &Context), STATUS_INVALID_PARAMETER);
    IoStatus.Status = 0x5555;
    Status = FltQueryInformationByName(Filter, NULL, &Attributes, &IoStatus, &Standard, sizeof(Standard) - 1,
                                       FileStatInformation, NULL);
    ok_eq_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_eq_hex(IoStatus.Status, STATUS_BUFFER_OVERFLOW);
    IoStatus.Status = 0x5555;
    Status = FltQueryInformationByName(Filter, NULL, &MissingAttributes, &IoStatus, &Standard, sizeof(Standard),
                                       FileStatInformation, NULL);
    ok_eq_hex(Status, STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_hex(IoStatus.Status, STATUS_OBJECT_NAME_NOT_FOUND);
    {
        HANDLE Other = NULL;

        IoInitializeDriverCreateContext(&Context);
        Context.DeviceObjectHint = (PDEVICE_OBJECT)TestDriverObject->DeviceObject;
        Status = IoCreateFileEx(&Other, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &IoStatus, NULL, 0,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
                                FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0, CreateFileTypeNone, NULL,
                                IO_NO_PARAMETER_CHECKING, &Context);
        ok_eq_hex(Status, STATUS_INVALID_DEVICE_OBJECT_PARAMETER);
        if (NT_SUCCESS(Status))
            ZwClose(Other);
        IoStatus.Status = 0x5555;
        Status = IoQueryInformationByName(&Attributes, &IoStatus, Big, sizeof(Big), FileStatInformation,
                                          IO_NO_PARAMETER_CHECKING, &Context);
        ok_eq_hex(Status, STATUS_INVALID_DEVICE_OBJECT_PARAMETER);
        ok_eq_hex(IoStatus.Status, STATUS_INVALID_DEVICE_OBJECT_PARAMETER);
        IoStatus.Status = 0x5555;
        IoStatus.Information = 0x5555;
        RtlFillMemory(Big, sizeof(Big), 0x55);
        Status = IoQueryInformationByName(&Attributes, &IoStatus, Big, 16, FileStatInformation,
                                          IO_NO_PARAMETER_CHECKING, NULL);
        ok_eq_hex(Status, STATUS_BUFFER_OVERFLOW);
        ok_eq_hex(IoStatus.Status, STATUS_BUFFER_OVERFLOW);
        ok_eq_ulongptr(IoStatus.Information, 0);
        ok(Big[0] == 0x55 && Big[15] == 0x55, "the short buffer was written: %02x %02x\n", Big[0], Big[15]);
        IoStatus.Status = 0x5555;
        Status = IoQueryInformationByName(&Attributes, &IoStatus, Big, sizeof(Big), FileStandardInformation,
                                          IO_NO_PARAMETER_CHECKING, NULL);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        ok_eq_hex(IoStatus.Status, 0x5555);



        Status = IoQueryInformationByName(&Attributes, &IoStatus, Big, sizeof(Big), FileBasicInformation,
                                          IO_NO_PARAMETER_CHECKING, NULL);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    }
    IoStatus.Status = 0x5555;
    ok_eq_hex(FltQueryInformationByName(Filter, NULL, &Attributes, &IoStatus, &Standard, sizeof(Standard),
                                        FileStandardInformation, NULL), STATUS_INVALID_PARAMETER);
    ok_eq_hex(IoStatus.Status, 0x5555);
    QueryMode = 0;
    ZwClose(File);
}

static
VOID
TestReissue(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\ReissueFltMgrExtras.tmp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    PUCHAR Buffer;
    HANDLE File;
    NTSTATUS Status;

    Buffer = ExAllocatePoolZero(NonPagedPoolNx, 1024, 'xEtF');
    ok(Buffer != NULL, "no buffer\n");
    if (Buffer == NULL)
        return;
    RtlFillMemory(Buffer, 512, 0xAA);
    RtlFillMemory(Buffer + 512, 512, 0xBB);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, 'xEtF');
        return;
    }
    Offset.QuadPart = 0;
    Status = ZwWriteFile(File, NULL, NULL, NULL, &IoStatus, Buffer, 1024, &Offset, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);

    RtlZeroMemory(Buffer, 64);
    ReissueCalls = 0;
    ReissueMode = 1;
    IoStatus.Status = 0x5555;
    Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer, 16, &Offset, NULL);
    ReissueMode = 0;
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(IoStatus.Information, 16);
    ok_eq_long(ReissueCalls, 1L);
    ok_eq_hex(ReissueBefore, STATUS_SUCCESS);
    ok_eq_ulongptr(ReissueInfoBefore, 16);
    ok_eq_hex(ReissueAfter, STATUS_SUCCESS);
    ok_eq_ulongptr(ReissueInfoAfter, 16);
    ok_eq_long(ReissuePreReads, 0L);
    ok_eq_long(ReissueReissuedFlag, 0L);
    ok(Buffer[0] == 0xBB && Buffer[15] == 0xBB, "the reissued read returned %02x..%02x\n", Buffer[0], Buffer[15]);
    ZwClose(File);
    ExFreePoolWithTag(Buffer, 'xEtF');
}

static
VOID
TestNotifyChange(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\NotifyFltMgrExtras.tmp");
    UNICODE_STRING Target = RTL_CONSTANT_STRING(L"\\NotifyFltMgrExtras.tmp\\child.txt");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus, Notify;
    PFILE_NOTIFY_INFORMATION Record;
    PFILE_OBJECT FileObject;
    LARGE_INTEGER Timeout;
    HANDLE Directory, Event;
    PUCHAR Buffer;
    NTSTATUS Status;

    Buffer = ExAllocatePoolZero(NonPagedPoolNx, 512, 'xEtF');
    ok(Buffer != NULL, "no buffer\n");
    if (Buffer == NULL)
        return;
    FsRtlNotifyInitializeSync(&NotifySync);
    InitializeListHead(&NotifyList);
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&Event, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&Directory, FILE_LIST_DIRECTORY | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN_IF,
                          FILE_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(Directory, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        NotifyCalls = 0;
        NotifyMode = 1;
        Notify.Status = 0x5555;
        Notify.Information = 0x5555;
        Status = ZwNotifyChangeDirectoryFile(Directory, Event, NULL, NULL, &Notify, Buffer, 512,
                                             FILE_NOTIFY_CHANGE_FILE_NAME, FALSE);
        ok_eq_hex(Status, STATUS_PENDING);
        ok_eq_long(NotifyCalls, 1L);
        ok_eq_hex(Notify.Status, 0x5555);
        FsRtlNotifyFullReportChange(NotifySync, &NotifyList, (PSTRING)&Target, (USHORT)(NotifyDirectory.Length + sizeof(WCHAR)),
                                    NULL, NULL, FILE_NOTIFY_CHANGE_FILE_NAME, FILE_ACTION_ADDED, NULL);
        Timeout.QuadPart = -50000000LL;
        Status = ZwWaitForSingleObject(Event, FALSE, &Timeout);
        Record = (PFILE_NOTIFY_INFORMATION)Buffer;
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_hex(Notify.Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Notify.Information, FIELD_OFFSET(FILE_NOTIFY_INFORMATION, FileName) + 18);
        ok_eq_ulong(Record->NextEntryOffset, 0UL);
        ok_eq_ulong(Record->Action, (ULONG)FILE_ACTION_ADDED);
        ok_eq_ulong(Record->FileNameLength, 18UL);
        ok(RtlEqualMemory(Record->FileName, L"child.txt", 18), "the record names %.9ls\n", Record->FileName);
        NotifyMode = 0;
        if (NT_SUCCESS(ObReferenceObjectByHandle(Directory, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL)))
        {
            FsRtlNotifyCleanup(NotifySync, &NotifyList, FileObject);
            ObDereferenceObject(FileObject);
            ObDereferenceObject(FileObject);
        }
        ZwClose(Directory);
    }
    ZwClose(Event);
    FsRtlNotifyUninitializeSync(&NotifySync);
    ExFreePoolWithTag(Buffer, 'xEtF');
}

static
VOID
TestQueryOnCreate(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\QocFltMgrExtras.tmp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    UCHAR Data[100] = { 0 };
    HANDLE File, Second;
    NTSTATUS Status;
    ULONG Index;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Offset.QuadPart = 0;
    Status = ZwWriteFile(File, NULL, NULL, NULL, &IoStatus, Data, sizeof(Data), &Offset, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);

    for (Index = 0; Index < 6; Index++)
    {
        QocRetrieve[Index] = 0x5555;
        QocSize[Index] = 0x5555;
    }
    QocMode = 1;
    Status = ZwCreateFile(&Second, GENERIC_READ | SYNCHRONIZE, &Attributes, &IoStatus, NULL, 0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(QocRequest[0], STATUS_INVALID_PARAMETER_3);
    ok_eq_hex(QocRequest[1], STATUS_SUCCESS);
    ok_eq_hex(QocRequest[2], STATUS_SUCCESS);
    ok_eq_hex(QocRequest[3], STATUS_SUCCESS);
    for (Index = 0; Index < 6; Index++)
    {
        ok(QocRetrieve[Index] == STATUS_NOT_SUPPORTED, "class %lu: %lx\n", Index, QocRetrieve[Index]);
        ok(QocSize[Index] == 0, "class %lu: size %lu\n", Index, QocSize[Index]);
    }
    ok(QocPlain == NULL, "information without a file system answer: %p\n", QocPlain);
    ok_eq_ulong(QocPlainSize, 0UL);
    if (NT_SUCCESS(Status))
    {
        QocRetrieve[5] = 0x5555;
        Status = ZwReadFile(Second, NULL, NULL, NULL, &IoStatus, Data, 16, &Offset, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_hex(QocReadRequest, STATUS_INVALID_PARAMETER_2);
        ok_eq_hex(QocRetrieve[5], STATUS_NOT_SUPPORTED);
        ZwClose(Second);
    }
    QocMode = 0;
    ZwClose(File);
}

typedef struct {
    HANDLE Handle;
    PFILE_OBJECT Object;
} COPY_TEST_SOURCE;

static VOID NTAPI
TestCopyInformation(PVOID Context)
{
    COPY_TEST_SOURCE *Source = Context;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\FltMgrExtras-copy.tmp");
    UNICODE_STRING Routine = RTL_CONSTANT_STRING(L"NtCopyFileChunk");
    NTSTATUS (NTAPI *Copy)(HANDLE, HANDLE, HANDLE, PIO_STATUS_BLOCK, ULONG, PLARGE_INTEGER,
                           PLARGE_INTEGER, PULONG, PULONG, ULONG);
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io = {0};
    LARGE_INTEGER From, To;
    HANDLE Destination;
    PFILE_OBJECT FileObject;
    PUCHAR Buffer;
    ULONG Index;
    const ULONG Length = 33 * PAGE_SIZE;
    NTSTATUS Status;

    Copy = (PVOID)MmGetSystemRoutineAddress(&Routine);
    if (skip(Copy != NULL, "NtCopyFileChunk unavailable\n"))
        goto done;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&Destination, FILE_READ_DATA | FILE_WRITE_DATA | DELETE | SYNCHRONIZE,
                          &Attributes, &Io, NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_CREATE,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_DELETE_ON_CLOSE | FILE_NO_INTERMEDIATE_BUFFERING,
                          NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto done;
    Status = ObReferenceObjectByHandle(Destination, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto close;

    Buffer = ExAllocatePoolWithTag(NonPagedPoolNx, Length, 'xEtF');
    ok(Buffer != NULL, "no copy buffer\n");
    if (Buffer == NULL)
        goto dereference;
    From.QuadPart = PAGE_SIZE;
    To.QuadPart = 2 * PAGE_SIZE;
    for (Index = 0; Index < Length; Index++)
        Buffer[Index] = (UCHAR)(Index * 17 + Index / PAGE_SIZE);
    Status = ZwWriteFile(Source->Handle, NULL, NULL, NULL, &Io, Buffer, Length, &From, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Io.Information, Length);
    if (NT_SUCCESS(Status) && Io.Information == Length)
    {
        CopyReadBytes = CopyWriteBytes = 0;
        CopySource = Source->Object;
        CopyDestination = FileObject;
        Status = Copy(Source->Handle, Destination, NULL, &Io, Length, &From, &To, NULL, NULL, 0);
        if (Status == STATUS_PENDING)
        {
            Status = ZwWaitForSingleObject(Destination, FALSE, NULL);
            if (NT_SUCCESS(Status))
                Status = Io.Status;
        }
        CopySource = CopyDestination = NULL;
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_ulongptr(Io.Information, Length);
        ok_eq_long(CopyReadBytes, (LONG)Length);
        ok_eq_long(CopyWriteBytes, (LONG)Length);
        for (ULONG Which = 0; Which < 2; Which++)
        {
            HANDLE VerifyFile = Which == 0 ? Source->Handle : Destination;
            PLARGE_INTEGER Offset = Which == 0 ? &From : &To;
            RtlFillMemory(Buffer, Length, 0xef);
            Status = ZwReadFile(VerifyFile, NULL, NULL, NULL, &Io, Buffer, Length, Offset, NULL);
            ok_eq_hex(Status, STATUS_SUCCESS);
            ok_eq_ulongptr(Io.Information, Length);
            if (!NT_SUCCESS(Status) || Io.Information != Length)
                continue;
            for (Index = 0; Index < Length; Index++)
                if (Buffer[Index] != (UCHAR)(Index * 17 + Index / PAGE_SIZE))
                    break;
            ok(Index == Length, "%s content differs at byte %lu\n",
               Which == 0 ? "source" : "destination", Index);
        }
    }
    ExFreePoolWithTag(Buffer, 'xEtF');
dereference:
    ObDereferenceObject(FileObject);
close:
    ZwClose(Destination);
done:
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
TestRun(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\FltMgrExtras.tmp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT FileObject;
    LARGE_INTEGER ByteOffset;
    PUCHAR Buffer;
    HANDLE File;
    NTSTATUS Status;

    Status = WriteInstanceRegistry();
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = FltRegisterFilter(TestDriverObject, &Registration, &Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        Filter = NULL;
        return;
    }
    Status = FltStartFiltering(Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);

    TestNonIrpData();
    TestInstances();
    TestPipeAndMailslot();

    Buffer = ExAllocatePoolZero(NonPagedPoolNx, PAGE_SIZE, 'xEtF');
    ok(Buffer != NULL, "no buffer\n");
    if (Buffer == NULL)
    {
        FltUnregisterFilter(Filter);
        Filter = NULL;
        return;
    }

    CreateChecked = ReadChecked = 0;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_NO_INTERMEDIATE_BUFFERING | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            PickOtherInstance(FileObject);
            ByteOffset.QuadPart = 0;
            Status = ZwWriteFile(File, NULL, NULL, NULL, &IoStatus, Buffer, 512, &ByteOffset, NULL);
            ok_eq_hex(Status, STATUS_SUCCESS);
            Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer, 512, &ByteOffset, NULL);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (OtherInstance != NULL)
            {
                FltObjectDereference(OtherInstance);
                OtherInstance = NULL;
            }
            if (OwnInstance != NULL)
            {
                TestFlushAndQuota(OwnInstance, FileObject, File);
                TestFastIoMdl(OwnInstance);
                TestTagFile(OwnInstance);
                TestQueryByName(OwnInstance);
                {
                    UCHAR Info[256];
                    ULONG Size;

                    Size = sizeof(Info);
                    RtlFillMemory(Info, sizeof(Info), 0x55);
                    Status = FltMupGetProviderInfoFromFileObject(OwnInstance, FileObject, 1, Info, &Size);
                    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
                    ok_eq_ulong(Size, (ULONG)sizeof(Info));
                    ok(Info[0] == 0x55, "the buffer was written\n");
                    Size = sizeof(Info);
                    Status = FltMupGetProviderInfoFromFileObject(OwnInstance, FileObject, 2, Info, &Size);
                    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
                    ok_eq_ulong(Size, (ULONG)sizeof(Info));
                    Size = 0;
                    Status = FltMupGetProviderInfoFromFileObject(OwnInstance, FileObject, 1, Info, &Size);
                    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
                    ok_eq_ulong(Size, 0UL);
                }
                FltObjectDereference(OwnInstance);
                OwnInstance = NULL;
            }
            {
                COPY_TEST_SOURCE Source = { File, FileObject };
                HANDLE Thread;
                OBJECT_ATTRIBUTES ThreadAttributes;
                InitializeObjectAttributes(&ThreadAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
                Status = PsCreateSystemThread(&Thread, SYNCHRONIZE, &ThreadAttributes, NULL, NULL,
                                              TestCopyInformation, &Source);
                ok_eq_hex(Status, STATUS_SUCCESS);
                if (NT_SUCCESS(Status))
                {
                    ZwWaitForSingleObject(Thread, FALSE, NULL);
                    ZwClose(Thread);
                }
            }
            TestThreadAndFile(FileObject);
            ObDereferenceObject(FileObject);
        }
        ZwClose(File);
    }
    ExFreePoolWithTag(Buffer, 'xEtF');
    TestFileLocks();
    TestOplocks();
    TestBypassIoVeto();
    TestReissue();
    TestNotifyChange();
    TestQueryOnCreate();
    ok_eq_long(CreateChecked, 1L);
    ok_eq_long(ReadChecked, 1L);

    FltUnregisterFilter(Filter);
    Filter = NULL;
}

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);

    TestDriverObject = DriverObject;
    if (RegistryPath->Length >= sizeof(ServicePath))
        return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;

    *DeviceName = L"FltMgrExtras";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    if (Filter != NULL)
    {
        FltUnregisterFilter(Filter);
        Filter = NULL;
    }
}

static
NTSTATUS
TestMessageHandler(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG ControlCode,
    IN PVOID Buffer OPTIONAL,
    IN SIZE_T InLength,
    IN OUT PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    if (ControlCode != IOCTL_FLTEXTRAS_RUN)
        return STATUS_NOT_SUPPORTED;

    TestRun();
    return STATUS_SUCCESS;
}
