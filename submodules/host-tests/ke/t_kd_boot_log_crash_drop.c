/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The crash-time boot log gives up on a disk that failed once and says so, so the debugger stays usable
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd64/kdlog.c"
#include <hostrt.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

const GUID GUID_IO_VOLUME_LOCK, GUID_IO_VOLUME_DISMOUNT, GUID_IO_VOLUME_UNLOCK,
           GUID_IO_VOLUME_LOCK_FAILED, GUID_IO_VOLUME_DISMOUNT_FAILED, GUID_IO_VOLUME_MOUNT;
PDRIVER_OBJECT IopRootDriverObject;

static unsigned PrepareCalls, WriteCalls, FlushCalls, Messages;
static NTSTATUS PrepareStatus, WriteStatus, FlushStatus;
static char LastMessage[256];
static ULONG64 ExtentBuffer[8];

void HostDebugPrint(const char *Format, ...)
{
    (void)Format;
}

ULONG __cdecl DbgPrint(PCSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(LastMessage, sizeof(LastMessage), Format, Arguments);
    va_end(Arguments);
    Messages++;
    return 0;
}

PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

ULONG KdpCopyPrintBufferFrom(PULONG64 Position, PCHAR Buffer, ULONG Length, PULONG64 Lost)
{
    ULONG Copied = min(Length, 700);

    memset(Buffer, 'x', Copied);
    *Position += Copied;
    *Lost = 0;
    return Copied;
}

static NTSTATUS NTAPI FakePrepare(PVOID Context)
{
    (void)Context;
    PrepareCalls++;
    return PrepareStatus;
}

static NTSTATUS NTAPI FakeWrite(PVOID Context, ULONG64 Offset, PHYSICAL_ADDRESS Buffer, ULONG Length)
{
    (void)Context; (void)Offset; (void)Buffer;
    HOST_CHECK(Length != 0 && Length % 512 == 0);
    WriteCalls++;
    return WriteStatus;
}

static NTSTATUS NTAPI FakeFlush(PVOID Context)
{
    (void)Context;
    FlushCalls++;
    return FlushStatus;
}

static void Start(NTSTATUS Prepare, NTSTATUS Write, NTSTATUS Flush)
{
    static int Context;
    PRETRIEVAL_POINTERS_BUFFER Extents = (PRETRIEVAL_POINTERS_BUFFER)ExtentBuffer;

    memset(ExtentBuffer, 0, sizeof(ExtentBuffer));
    Extents->ExtentCount = 1;
    Extents->StartingVcn.QuadPart = 0;
    Extents->Extents[0].NextVcn.QuadPart = 64;
    Extents->Extents[0].Lcn.QuadPart = 100;

    memset(&KdpBootLogStates[0], 0, sizeof(KdpBootLogStates[0]));
    KdpBootLogStates[0].ReserveEnd = 64 * 4096;
    KdpBootLogStates[0].Extents = Extents;
    KdpBootLogPublished = &KdpBootLogStates[0];
    KdpBootLogSectorSize = 512;
    KdpBootLogClusterSize = 4096;
    KdpBootLogPartitionOffset.QuadPart = 1024 * 1024;
    if (KdpBootLogCrashBuffer == NULL)
        KdpBootLogCrashBuffer = aligned_alloc(PAGE_SIZE, KDP_BOOT_LOG_RESERVE_SIZE + PAGE_SIZE);
    strcpy(KdpBootLogName, "\\Device\\Test\\bootlog.txt");

    memset(&KdpBootLogStorage, 0, sizeof(KdpBootLogStorage));
    KdpBootLogStorage.Version = ROS_STORAGE_DUMP_INTERFACE_VERSION;
    KdpBootLogStorage.Size = sizeof(KdpBootLogStorage);
    KdpBootLogStorage.Context = &Context;
    KdpBootLogStorage.BytesPerSector = 512;
    KdpBootLogStorage.MaximumTransferLength = 64 * 1024;
    KdpBootLogStorage.Prepare = FakePrepare;
    KdpBootLogStorage.WriteRoutine = FakeWrite;
    KdpBootLogStorage.Flush = FakeFlush;
    KdpBootLogStorageReady = TRUE;
    KdpBootLogStoragePrepared = FALSE;

    PrepareCalls = WriteCalls = FlushCalls = Messages = 0;
    LastMessage[0] = 0;
    PrepareStatus = Prepare;
    WriteStatus = Write;
    FlushStatus = Flush;
}

static void PrepareTimeoutIsNotRetried(void)
{
    Start(STATUS_IO_TIMEOUT, STATUS_SUCCESS, STATUS_SUCCESS);
    HOST_CHECK(KdpWriteBootLogAtCrash(NULL, NULL) == STATUS_IO_TIMEOUT);
    HOST_CHECK(KdpWriteBootLogAtCrash(NULL, NULL) == STATUS_IO_TIMEOUT);
    HOST_CHECK(KdpWriteBootLogAtCrash(NULL, NULL) == STATUS_IO_TIMEOUT);
    HOST_CHECK(PrepareCalls == 1);
    HOST_CHECK(WriteCalls == 0);
    HOST_CHECK(Messages == 1);
    HOST_CHECK(strstr(LastMessage, "c00000b5") != NULL);
}

static void WriteFailureIsNotRetried(void)
{
    Start(STATUS_SUCCESS, STATUS_IO_DEVICE_ERROR, STATUS_SUCCESS);
    HOST_CHECK(KdpWriteBootLogAtCrash(NULL, NULL) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(KdpWriteBootLogAtCrash(NULL, NULL) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(PrepareCalls == 1);
    HOST_CHECK(WriteCalls == 1);
    HOST_CHECK(FlushCalls == 0);
    HOST_CHECK(Messages == 1);
    HOST_CHECK(strstr(LastMessage, "c0000185") != NULL);
}

static void FlushFailureIsNotRetried(void)
{
    Start(STATUS_SUCCESS, STATUS_SUCCESS, STATUS_IO_TIMEOUT);
    HOST_CHECK(KdpWriteBootLogAtCrash(NULL, NULL) == STATUS_IO_TIMEOUT);
    HOST_CHECK(KdpWriteBootLogAtCrash(NULL, NULL) == STATUS_IO_TIMEOUT);
    HOST_CHECK(PrepareCalls == 1);
    HOST_CHECK(WriteCalls == 1);
    HOST_CHECK(FlushCalls == 1);
    HOST_CHECK(Messages == 1);
}

static void WorkingDiskIsWrittenEachTime(void)
{
    Start(STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS);
    HOST_CHECK(KdpWriteBootLogAtCrash(NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(KdpWriteBootLogAtCrash(NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(PrepareCalls == 1);
    HOST_CHECK(WriteCalls == 2);
    HOST_CHECK(FlushCalls == 2);
    HOST_CHECK(Messages == 0);
}

/* Each case runs in a process of its own: the log state is not reset between crashes */
static BOOLEAN Run(void (*Test)(void))
{
    int Result = 1;
    pid_t Child;

    fflush(stdout);
    Child = fork();
    if (Child == 0)
    {
        Test();
        exit(HOST_CHECK_DONE() != 0);
    }

    return (Child > 0) && (waitpid(Child, &Result, 0) == Child) && WIFEXITED(Result) && (WEXITSTATUS(Result) == 0);
}

int main(void)
{
    BOOLEAN Prepare = Run(PrepareTimeoutIsNotRetried);
    BOOLEAN Write = Run(WriteFailureIsNotRetried);
    BOOLEAN Flush = Run(FlushFailureIsNotRetried);
    BOOLEAN Working = Run(WorkingDiskIsWrittenEachTime);

    HOST_CHECK(Prepare);
    HOST_CHECK(Write);
    HOST_CHECK(Flush);
    HOST_CHECK(Working);
    return HOST_CHECK_DONE();
}
