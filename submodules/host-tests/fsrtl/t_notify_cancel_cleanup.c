/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cancellation of a directory notification outlives cleanup of its notify object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/fsrtl/dirnotify.c"
#include <hostrt.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define HOST_POOL_ALLOCATION_SIZE 0x20000

static PVOID NotifyAllocation;
static ULONG NotifyAllocationFrees;
static pthread_mutex_t CancelGateLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t CancelGateChanged = PTHREAD_COND_INITIALIZER;
static BOOLEAN CancelArrived;
static BOOLEAN CancelReleased;

PVOID
ExAllocatePoolWithTag(POOL_TYPE PoolType,
                      SIZE_T NumberOfBytes,
                      ULONG Tag)
{
    PVOID Block;

    UNREFERENCED_PARAMETER(PoolType);
    Block = mmap(NULL,
                 HOST_POOL_ALLOCATION_SIZE,
                 PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS,
                 -1,
                 0);
    if (Block == MAP_FAILED)
        return NULL;
    memset(Block, 0xA5, NumberOfBytes);
    if (Tag == FSRTL_NOTIFY_TAG && NumberOfBytes == sizeof(NOTIFY_CHANGE))
        NotifyAllocation = Block;
    return Block;
}

static
VOID
ProtectPoolAllocation(PVOID Block)
{
    if (Block == NotifyAllocation)
        NotifyAllocationFrees++;
    if (mprotect(Block, HOST_POOL_ALLOCATION_SIZE, PROT_NONE) != 0)
        HostFail("could not protect a pool allocation");
}

VOID
ExFreePoolWithTag(PVOID P,
                  ULONG Tag)
{
    UNREFERENCED_PARAMETER(Tag);
    ProtectPoolAllocation(P);
}

VOID
ExFreePool(PVOID P)
{
    ProtectPoolAllocation(P);
}

VOID
NTAPI
IoReleaseCancelSpinLock(KIRQL Irql)
{
    UNREFERENCED_PARAMETER(Irql);

    pthread_mutex_lock(&CancelGateLock);
    CancelArrived = TRUE;
    pthread_cond_broadcast(&CancelGateChanged);
    while (!CancelReleased)
        pthread_cond_wait(&CancelGateChanged, &CancelGateLock);
    pthread_mutex_unlock(&CancelGateLock);
}

BOOLEAN
NTAPI
IoCancelIrp(PIRP Irp)
{
    PDRIVER_CANCEL CancelRoutine;

    Irp->Cancel = TRUE;
    Irp->CancelIrql = PASSIVE_LEVEL;
    CancelRoutine = (PDRIVER_CANCEL)InterlockedExchangePointer((PVOID volatile *)&Irp->CancelRoutine,
                                                               NULL);
    if (CancelRoutine == NULL)
        return FALSE;

    CancelRoutine(IoGetCurrentIrpStackLocation(Irp)->DeviceObject, Irp);
    return TRUE;
}

static
VOID*
CancelThreadMain(PVOID Context)
{
    IoCancelIrp(Context);
    return NULL;
}

static
int
CancelCleanupChild(VOID)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT File;
    static UCHAR SystemBuffer[128];
    static WCHAR DirectoryName[] = L"\\";
    IO_STATUS_BLOCK Iosb;
    STRING FullDirectoryName;
    PNOTIFY_SYNC NotifySync = NULL;
    LIST_ENTRY NotifyList;
    PIO_STACK_LOCATION Stack;
    pthread_t CancelThread;
    PIRP Irp;
    int Result;

    InitializeListHead(&NotifyList);
    RtlZeroMemory(&Iosb, sizeof(Iosb));
    FullDirectoryName.Buffer = (PCHAR)DirectoryName;
    FullDirectoryName.Length = sizeof(DirectoryName) - sizeof(WCHAR);
    FullDirectoryName.MaximumLength = FullDirectoryName.Length;
    File.Flags = 0;
    File.FsContext = (PVOID)0x1000;

    Irp = HostAllocateIrp(1);
    Irp->AssociatedIrp.SystemBuffer = SystemBuffer;
    Irp->UserIosb = &Iosb;
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = &File;
    Stack->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack->MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
    Stack->Parameters.NotifyDirectory.Length = sizeof(SystemBuffer);

    FsRtlNotifyInitializeSync(&NotifySync);
    FsRtlNotifyFilterChangeDirectory(NotifySync,
                                     &NotifyList,
                                     (PVOID)0x2000,
                                     &FullDirectoryName,
                                     FALSE,
                                     FALSE,
                                     FILE_NOTIFY_CHANGE_SIZE,
                                     Irp,
                                     NULL,
                                     NULL,
                                     NULL);
    if (NotifyAllocation == NULL || Irp->CancelRoutine == NULL || HostCompletedIrps != 0)
        return 2;

    Result = pthread_create(&CancelThread, NULL, CancelThreadMain, Irp);
    if (Result != 0)
        return 3;

    pthread_mutex_lock(&CancelGateLock);
    while (!CancelArrived)
        pthread_cond_wait(&CancelGateChanged, &CancelGateLock);
    pthread_mutex_unlock(&CancelGateLock);

    FsRtlNotifyCleanup(NotifySync, &NotifyList, (PVOID)0x2000);

    pthread_mutex_lock(&CancelGateLock);
    CancelReleased = TRUE;
    pthread_cond_broadcast(&CancelGateChanged);
    pthread_mutex_unlock(&CancelGateLock);

    if (pthread_join(CancelThread, NULL) != 0)
        return 4;
    if (HostCompletedIrps != 1 || Iosb.Status != STATUS_CANCELLED || Iosb.Information != 0)
        return 5;
    if (NotifyAllocationFrees != 1)
        return 6;
    return 0;
}

static
int
ReportCompletionChild(VOID)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT File;
    static UCHAR SystemBuffer[128];
    static WCHAR DirectoryName[] = L"\\";
    static WCHAR TargetNameBuffer[] = L"\\a";
    IO_STATUS_BLOCK Iosb;
    STRING FullDirectoryName;
    STRING TargetName;
    USHORT FileNamePartLength;
    PNOTIFY_SYNC NotifySync = NULL;
    LIST_ENTRY NotifyList;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    InitializeListHead(&NotifyList);
    RtlZeroMemory(&Iosb, sizeof(Iosb));
    FullDirectoryName.Buffer = (PCHAR)DirectoryName;
    FullDirectoryName.Length = sizeof(DirectoryName) - sizeof(WCHAR);
    FullDirectoryName.MaximumLength = FullDirectoryName.Length;
    TargetName.Buffer = (PCHAR)TargetNameBuffer;
    TargetName.Length = sizeof(TargetNameBuffer) - sizeof(WCHAR);
    TargetName.MaximumLength = TargetName.Length;
    FileNamePartLength = sizeof(WCHAR);
    File.Flags = 0;
    File.FsContext = (PVOID)0x1000;

    Irp = HostAllocateIrp(1);
    Irp->AssociatedIrp.SystemBuffer = SystemBuffer;
    Irp->UserIosb = &Iosb;
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = &File;
    Stack->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack->MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
    Stack->Parameters.NotifyDirectory.Length = sizeof(SystemBuffer);

    FsRtlNotifyInitializeSync(&NotifySync);
    FsRtlNotifyFilterChangeDirectory(NotifySync,
                                     &NotifyList,
                                     (PVOID)0x2000,
                                     &FullDirectoryName,
                                     FALSE,
                                     FALSE,
                                     FILE_NOTIFY_CHANGE_SIZE,
                                     Irp,
                                     NULL,
                                     NULL,
                                     NULL);
    if (NotifyAllocation == NULL || Irp->CancelRoutine == NULL || HostCompletedIrps != 0)
        return 7;

    FsRtlNotifyReportChange(NotifySync,
                            &NotifyList,
                            &TargetName,
                            &FileNamePartLength,
                            FILE_NOTIFY_CHANGE_SIZE);
    if (HostCompletedIrps != 1 || Iosb.Status != STATUS_SUCCESS || Iosb.Information == 0)
        return 8;

    FsRtlNotifyCleanup(NotifySync, &NotifyList, (PVOID)0x2000);
    if (NotifyAllocationFrees != 1)
        return 9;
    return 0;
}

static
int
CancelReportChild(VOID)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT File;
    static UCHAR SystemBuffer[128];
    static UCHAR SystemBuffer2[128];
    static WCHAR DirectoryName[] = L"\\";
    static WCHAR TargetNameBuffer[] = L"\\a";
    static WCHAR NewTargetNameBuffer[] = L"\\b";
    IO_STATUS_BLOCK Iosb;
    IO_STATUS_BLOCK Iosb2;
    STRING FullDirectoryName;
    STRING TargetName;
    STRING NewTargetName;
    PNOTIFY_SYNC NotifySync = NULL;
    LIST_ENTRY NotifyList;
    PIO_STACK_LOCATION Stack;
    PIO_STACK_LOCATION Stack2;
    pthread_t CancelThread;
    PIRP Irp;
    PIRP Irp2;

    InitializeListHead(&NotifyList);
    RtlZeroMemory(&Iosb, sizeof(Iosb));
    RtlZeroMemory(&Iosb2, sizeof(Iosb2));
    FullDirectoryName.Buffer = (PCHAR)DirectoryName;
    FullDirectoryName.Length = sizeof(DirectoryName) - sizeof(WCHAR);
    FullDirectoryName.MaximumLength = FullDirectoryName.Length;
    TargetName.Buffer = (PCHAR)TargetNameBuffer;
    TargetName.Length = sizeof(TargetNameBuffer) - sizeof(WCHAR);
    TargetName.MaximumLength = TargetName.Length;
    NewTargetName.Buffer = (PCHAR)NewTargetNameBuffer;
    NewTargetName.Length = sizeof(NewTargetNameBuffer) - sizeof(WCHAR);
    NewTargetName.MaximumLength = NewTargetName.Length;
    File.Flags = 0;
    File.FsContext = (PVOID)0x1000;

    Irp = HostAllocateIrp(1);
    Irp->AssociatedIrp.SystemBuffer = SystemBuffer;
    Irp->UserIosb = &Iosb;
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = &File;
    Stack->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack->MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
    Stack->Parameters.NotifyDirectory.Length = sizeof(SystemBuffer);

    FsRtlNotifyInitializeSync(&NotifySync);
    FsRtlNotifyFilterChangeDirectory(NotifySync,
                                     &NotifyList,
                                     (PVOID)0x2000,
                                     &FullDirectoryName,
                                     FALSE,
                                     FALSE,
                                     FILE_NOTIFY_CHANGE_NAME,
                                     Irp,
                                     NULL,
                                     NULL,
                                     NULL);
    if (NotifyAllocation == NULL || Irp->CancelRoutine == NULL || HostCompletedIrps != 0)
        return 10;

    Irp2 = HostAllocateIrp(1);
    Irp2->AssociatedIrp.SystemBuffer = SystemBuffer2;
    Irp2->UserIosb = &Iosb2;
    Stack2 = IoGetCurrentIrpStackLocation(Irp2);
    Stack2->DeviceObject = &Device;
    Stack2->FileObject = &File;
    Stack2->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack2->MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
    Stack2->Parameters.NotifyDirectory.Length = sizeof(SystemBuffer2);
    FsRtlNotifyFilterChangeDirectory(NotifySync,
                                     &NotifyList,
                                     (PVOID)0x2000,
                                     &FullDirectoryName,
                                     FALSE,
                                     FALSE,
                                     FILE_NOTIFY_CHANGE_NAME,
                                     Irp2,
                                     NULL,
                                     NULL,
                                     NULL);
    if (Irp2->CancelRoutine == NULL || HostCompletedIrps != 0)
        return 16;

    FsRtlNotifyFullReportChange(NotifySync,
                                &NotifyList,
                                &TargetName,
                                (USHORT)sizeof(WCHAR),
                                NULL,
                                NULL,
                                FILE_NOTIFY_CHANGE_NAME,
                                FILE_ACTION_RENAMED_OLD_NAME,
                                NULL);
    if (HostCompletedIrps != 0)
        return 17;

    if (pthread_create(&CancelThread, NULL, CancelThreadMain, Irp) != 0)
        return 11;
    pthread_mutex_lock(&CancelGateLock);
    while (!CancelArrived)
        pthread_cond_wait(&CancelGateChanged, &CancelGateLock);
    pthread_mutex_unlock(&CancelGateLock);

    FsRtlNotifyFullReportChange(NotifySync,
                                &NotifyList,
                                &NewTargetName,
                                (USHORT)sizeof(WCHAR),
                                NULL,
                                NULL,
                                FILE_NOTIFY_CHANGE_NAME,
                                FILE_ACTION_RENAMED_NEW_NAME,
                                NULL);
    if (HostCompletedIrps != 1 || Iosb2.Status != STATUS_SUCCESS || Iosb2.Information == 0)
        return 12;

    pthread_mutex_lock(&CancelGateLock);
    CancelReleased = TRUE;
    pthread_cond_broadcast(&CancelGateChanged);
    pthread_mutex_unlock(&CancelGateLock);
    if (pthread_join(CancelThread, NULL) != 0)
        return 13;
    if (HostCompletedIrps != 2 || Iosb.Status != STATUS_CANCELLED || Iosb.Information != 0)
        return 14;

    FsRtlNotifyCleanup(NotifySync, &NotifyList, (PVOID)0x2000);
    if (NotifyAllocationFrees != 1)
        return 15;
    return 0;
}

static
int
CancelReportBufferedChild(VOID)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT File;
    static UCHAR SystemBuffer[128];
    static UCHAR SystemBuffer2[128];
    static WCHAR DirectoryName[] = L"\\";
    static WCHAR TargetNameBuffer[] = L"\\a";
    IO_STATUS_BLOCK Iosb;
    IO_STATUS_BLOCK Iosb2;
    STRING FullDirectoryName;
    STRING TargetName;
    USHORT FileNamePartLength;
    PNOTIFY_SYNC NotifySync = NULL;
    LIST_ENTRY NotifyList;
    PIO_STACK_LOCATION Stack;
    PIO_STACK_LOCATION Stack2;
    pthread_t CancelThread;
    PIRP Irp;
    PIRP Irp2;

    InitializeListHead(&NotifyList);
    RtlZeroMemory(&Iosb, sizeof(Iosb));
    RtlZeroMemory(&Iosb2, sizeof(Iosb2));
    FullDirectoryName.Buffer = (PCHAR)DirectoryName;
    FullDirectoryName.Length = sizeof(DirectoryName) - sizeof(WCHAR);
    FullDirectoryName.MaximumLength = FullDirectoryName.Length;
    TargetName.Buffer = (PCHAR)TargetNameBuffer;
    TargetName.Length = sizeof(TargetNameBuffer) - sizeof(WCHAR);
    TargetName.MaximumLength = TargetName.Length;
    FileNamePartLength = sizeof(WCHAR);
    File.Flags = 0;
    File.FsContext = (PVOID)0x1000;

    Irp = HostAllocateIrp(1);
    Irp->AssociatedIrp.SystemBuffer = SystemBuffer;
    Irp->UserIosb = &Iosb;
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = &File;
    Stack->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack->MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
    Stack->Parameters.NotifyDirectory.Length = sizeof(SystemBuffer);

    FsRtlNotifyInitializeSync(&NotifySync);
    FsRtlNotifyFilterChangeDirectory(NotifySync,
                                     &NotifyList,
                                     (PVOID)0x2000,
                                     &FullDirectoryName,
                                     FALSE,
                                     FALSE,
                                     FILE_NOTIFY_CHANGE_SIZE,
                                     Irp,
                                     NULL,
                                     NULL,
                                     NULL);
    if (NotifyAllocation == NULL || Irp->CancelRoutine == NULL || HostCompletedIrps != 0)
        return 30;

    if (pthread_create(&CancelThread, NULL, CancelThreadMain, Irp) != 0)
        return 31;
    pthread_mutex_lock(&CancelGateLock);
    while (!CancelArrived)
        pthread_cond_wait(&CancelGateChanged, &CancelGateLock);
    pthread_mutex_unlock(&CancelGateLock);

    FsRtlNotifyReportChange(NotifySync,
                            &NotifyList,
                            &TargetName,
                            &FileNamePartLength,
                            FILE_NOTIFY_CHANGE_SIZE);
    if (HostCompletedIrps != 0)
        return 32;

    pthread_mutex_lock(&CancelGateLock);
    CancelReleased = TRUE;
    pthread_cond_broadcast(&CancelGateChanged);
    pthread_mutex_unlock(&CancelGateLock);
    if (pthread_join(CancelThread, NULL) != 0)
        return 33;
    if (HostCompletedIrps != 1 || Iosb.Status != STATUS_CANCELLED || Iosb.Information != 0)
        return 34;

    Irp2 = HostAllocateIrp(1);
    Irp2->AssociatedIrp.SystemBuffer = SystemBuffer2;
    Irp2->UserIosb = &Iosb2;
    Stack2 = IoGetCurrentIrpStackLocation(Irp2);
    Stack2->DeviceObject = &Device;
    Stack2->FileObject = &File;
    Stack2->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack2->MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
    Stack2->Parameters.NotifyDirectory.Length = sizeof(SystemBuffer2);
    FsRtlNotifyFilterChangeDirectory(NotifySync,
                                     &NotifyList,
                                     (PVOID)0x2000,
                                     &FullDirectoryName,
                                     FALSE,
                                     FALSE,
                                     FILE_NOTIFY_CHANGE_SIZE,
                                     Irp2,
                                     NULL,
                                     NULL,
                                     NULL);
    if (HostCompletedIrps != 2 || Iosb2.Status != STATUS_SUCCESS || Iosb2.Information == 0)
        return 35;

    FsRtlNotifyCleanup(NotifySync, &NotifyList, (PVOID)0x2000);
    if (NotifyAllocationFrees != 1)
        return 36;
    return 0;
}

static
int
PrecancelledChild(VOID)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT File;
    static UCHAR SystemBuffer[128];
    static WCHAR DirectoryName[] = L"\\";
    IO_STATUS_BLOCK Iosb;
    STRING FullDirectoryName;
    PNOTIFY_SYNC NotifySync = NULL;
    LIST_ENTRY NotifyList;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    InitializeListHead(&NotifyList);
    RtlZeroMemory(&Iosb, sizeof(Iosb));
    FullDirectoryName.Buffer = (PCHAR)DirectoryName;
    FullDirectoryName.Length = sizeof(DirectoryName) - sizeof(WCHAR);
    FullDirectoryName.MaximumLength = FullDirectoryName.Length;
    File.Flags = 0;
    File.FsContext = (PVOID)0x1000;

    Irp = HostAllocateIrp(1);
    Irp->AssociatedIrp.SystemBuffer = SystemBuffer;
    Irp->UserIosb = &Iosb;
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->FileObject = &File;
    Stack->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack->MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
    Stack->Parameters.NotifyDirectory.Length = sizeof(SystemBuffer);
    Irp->Cancel = TRUE;

    FsRtlNotifyInitializeSync(&NotifySync);
    FsRtlNotifyFilterChangeDirectory(NotifySync,
                                     &NotifyList,
                                     (PVOID)0x2000,
                                     &FullDirectoryName,
                                     FALSE,
                                     FALSE,
                                     FILE_NOTIFY_CHANGE_SIZE,
                                     Irp,
                                     NULL,
                                     NULL,
                                     NULL);
    if (HostCompletedIrps != 1 || Iosb.Status != STATUS_CANCELLED || Iosb.Information != 0)
        return 20;
    if (Irp->CancelRoutine != NULL)
        return 21;

    FsRtlNotifyCleanup(NotifySync, &NotifyList, (PVOID)0x2000);
    if (HostCompletedIrps != 1)
        return 22;
    if (NotifyAllocationFrees != 1)
        return 23;
    return 0;
}

static
VOID
RunChildTest(int (*Child)(VOID),
             const char* CrashMessage,
             const char* FailureMessage)
{
    pid_t Pid = fork();
    int Status = 0;
    BOOLEAN Waited;

    HOST_CHECK(Pid >= 0);
    if (Pid == 0)
        _exit(Child());
    if (Pid < 0)
        return;
    Waited = waitpid(Pid, &Status, 0) == Pid;
    HOST_CHECK(Waited);
    if (!Waited)
        return;
    HOST_CHECK_MSG(WIFEXITED(Status), "%s", CrashMessage);
    if (WIFEXITED(Status))
    {
        HOST_CHECK_MSG(WEXITSTATUS(Status) == 0,
                       "%s: child status %d",
                       FailureMessage,
                       WEXITSTATUS(Status));
    }
}

int
main(VOID)
{
    RunChildTest(CancelCleanupChild,
                 "cleanup freed the notify object while its cancel routine still used it",
                 "cancel and cleanup did not complete the IRP exactly once as cancelled");
    RunChildTest(ReportCompletionChild,
                 "a reported directory notification crashed during completion",
                 "a reported directory notification was not completed exactly once");
    RunChildTest(CancelReportChild,
                 "a report racing notification cancellation crashed",
                 "cancellation lost or duplicated completion when it raced a report");
    RunChildTest(CancelReportBufferedChild,
                 "buffering a report racing notification cancellation crashed",
                 "a report racing cancellation was lost instead of buffered");
    RunChildTest(PrecancelledChild,
                 "a pre-cancelled notification crashed",
                 "a pre-cancelled notification was not completed exactly once");
    return HOST_CHECK_DONE();
}
