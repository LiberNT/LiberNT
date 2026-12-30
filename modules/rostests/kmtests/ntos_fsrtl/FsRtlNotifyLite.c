/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Change notification through one list without a directory name
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef VOID (NTAPI *PCHANGE_LITE)(PNOTIFY_SYNC *, PLIST_ENTRY, PVOID, ULONG, ULONG, PIRP, PVOID, PVOID, PVOID);
typedef VOID (NTAPI *PREPORT_LITE)(PNOTIFY_SYNC *, PLIST_ENTRY, PUNICODE_STRING, PUNICODE_STRING, ULONG, ULONG, PVOID, PVOID, ULONG);

static KEVENT Completed;
static NTSTATUS CompletedStatus;
static ULONG_PTR CompletedInformation;
static volatile LONG Completions;

static
NTSTATUS
NTAPI
NotifyCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Context);

    CompletedStatus = Irp->IoStatus.Status;
    CompletedInformation = Irp->IoStatus.Information;
    InterlockedIncrement(&Completions);
    KeSetEvent(&Completed, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
PIRP
MakeNotifyIrp(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG CompletionFilter)
{
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    Irp = IoAllocateIrp(2, FALSE);
    if (Irp == NULL)
        return NULL;

    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->Tail.Overlay.OriginalFileObject = FileObject;
    Irp->RequestorMode = KernelMode;

    IoSetCompletionRoutine(Irp, NotifyCompletion, NULL, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Irp);

    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack->MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
    Stack->FileObject = FileObject;
    Stack->Parameters.NotifyDirectory.Length = 0;
    Stack->Parameters.NotifyDirectory.CompletionFilter = CompletionFilter;
    return Irp;
}

START_TEST(FsRtlNotifyLite)
{
    UNICODE_STRING ChangeName = RTL_CONSTANT_STRING(L"FsRtlNotifyFilterChangeDirectoryLite");
    UNICODE_STRING ReportName = RTL_CONSTANT_STRING(L"FsRtlNotifyFilterReportChangeLite");
    UNICODE_STRING Changed = RTL_CONSTANT_STRING(L"file.txt");
    PCHANGE_LITE pChange = MmGetSystemRoutineAddress(&ChangeName);
    PREPORT_LITE pReport = MmGetSystemRoutineAddress(&ReportName);
    PNOTIFY_SYNC Sync = NULL;
    FILE_OBJECT FileObject;
    LARGE_INTEGER Timeout;
    LIST_ENTRY List;
    NTSTATUS Status;
    ULONG Ccb = 0;
    PIRP Irp;

    if (!pChange || !pReport)
    {
        skip(FALSE, "lite change notification routines missing\n");
        return;
    }

    FsRtlNotifyInitializeSync(&Sync);
    InitializeListHead(&List);
    KeInitializeEvent(&Completed, NotificationEvent, FALSE);

    RtlZeroMemory(&FileObject, sizeof(FileObject));
    FileObject.Type = IO_TYPE_FILE;
    FileObject.Size = sizeof(FileObject);
    FileObject.FsContext2 = &Ccb;

    Irp = MakeNotifyIrp(&FileObject, FILE_NOTIFY_CHANGE_FILE_NAME);
    ok(Irp != NULL, "no IRP\n");
    if (Irp != NULL)
    {
        pChange(&Sync, &List, &Ccb, 0, FILE_NOTIFY_CHANGE_FILE_NAME, Irp, NULL, NULL, NULL);
        ok(!IsListEmpty(&List), "the watch is not on the list\n");
        ok_eq_long(Completions, 0L);

        pReport(&Sync, &List, &Changed, NULL, FILE_NOTIFY_CHANGE_SIZE, FILE_ACTION_MODIFIED, NULL, NULL, 0);
        ok_eq_long(Completions, 0L);

        pReport(&Sync, &List, &Changed, NULL, FILE_NOTIFY_CHANGE_FILE_NAME, FILE_ACTION_ADDED, NULL, NULL, 0);
        ok_eq_long(Completions, 0L);

        pReport(&Sync, &List, &Changed, NULL, FILE_NOTIFY_CHANGE_FILE_NAME, FILE_ACTION_ADDED, NULL, NULL, 1);
        Timeout.QuadPart = -10 * 1000 * 1000 * 2LL;
        Status = KeWaitForSingleObject(&Completed, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_long(Completions, 1L);
        ok_eq_hex(CompletedStatus, STATUS_NOTIFY_ENUM_DIR);
        ok_eq_ulongptr(CompletedInformation, (ULONG_PTR)0);

        if (Completions == 0)
            FsRtlNotifyCleanup(Sync, &List, &Ccb);

        ok(!IsListEmpty(&List), "the watch left the list with its request\n");
        IoFreeIrp(Irp);
    }

    FsRtlNotifyCleanup(Sync, &List, &Ccb);
    ok(IsListEmpty(&List), "the watch outlived its cleanup\n");

    KeClearEvent(&Completed);
    Completions = 0;
    Irp = MakeNotifyIrp(&FileObject, FILE_NOTIFY_CHANGE_FILE_NAME);
    ok(Irp != NULL, "no IRP\n");
    if (Irp != NULL)
    {
        pChange(&Sync, &List, &Ccb, 1, FILE_NOTIFY_CHANGE_FILE_NAME, Irp, NULL, NULL, NULL);
        ok(!IsListEmpty(&List), "the tree watch is not on the list\n");

        pReport(&Sync, &List, &Changed, NULL, FILE_NOTIFY_CHANGE_FILE_NAME, FILE_ACTION_ADDED, NULL, NULL, 0);
        ok_eq_long(Completions, 1L);
        if (Completions != 0)
            ok_eq_hex(CompletedStatus, STATUS_NOTIFY_ENUM_DIR);
        else
            FsRtlNotifyCleanup(Sync, &List, &Ccb);

        IoFreeIrp(Irp);
    }

    FsRtlNotifyCleanup(Sync, &List, &Ccb);
    ok(IsListEmpty(&List), "the tree watch outlived its cleanup\n");

    /* A watch of the whole tree at the root hears of a change two levels down, by the named routines too */
    {
        UNICODE_STRING Root = RTL_CONSTANT_STRING(L"\\");
        UNICODE_STRING Deep = RTL_CONSTANT_STRING(L"\\dir\\file.txt");

        KeClearEvent(&Completed);
        Completions = 0;
        Irp = MakeNotifyIrp(&FileObject, FILE_NOTIFY_CHANGE_FILE_NAME);
        ok(Irp != NULL, "no IRP\n");
        if (Irp != NULL)
        {
            FsRtlNotifyFullChangeDirectory(Sync, &List, &Ccb, (PSTRING)&Root, TRUE, FALSE,
                                           FILE_NOTIFY_CHANGE_FILE_NAME, Irp, NULL, NULL);
            ok(!IsListEmpty(&List), "the named watch is not on the list\n");

            FsRtlNotifyFullReportChange(Sync, &List, (PSTRING)&Deep, 5 * sizeof(WCHAR), NULL, NULL,
                                        FILE_NOTIFY_CHANGE_FILE_NAME, FILE_ACTION_ADDED, NULL);
            ok_eq_long(Completions, 1L);
            if (Completions != 0)
                ok_eq_hex(CompletedStatus, STATUS_NOTIFY_ENUM_DIR);
            else
                FsRtlNotifyCleanup(Sync, &List, &Ccb);

            IoFreeIrp(Irp);
        }

        FsRtlNotifyCleanup(Sync, &List, &Ccb);
        ok(IsListEmpty(&List), "the named watch outlived its cleanup\n");
    }
    FsRtlNotifyUninitializeSync(&Sync);
}
