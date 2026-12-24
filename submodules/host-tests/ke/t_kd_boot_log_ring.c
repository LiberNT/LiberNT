/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The boot log grows the shared print ring before its writer starts, so a burst between two polls is kept
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ntos/kd64/kdlog.c"
#include <hostrt.h>
#include <stdio.h>
#include <strings.h>

const GUID GUID_IO_VOLUME_LOCK, GUID_IO_VOLUME_DISMOUNT, GUID_IO_VOLUME_UNLOCK,
           GUID_IO_VOLUME_LOCK_FAILED, GUID_IO_VOLUME_DISMOUNT_FAILED, GUID_IO_VOLUME_MOUNT;
PDRIVER_OBJECT IopRootDriverObject;

static BOOLEAN VolumePresent;
static unsigned GrowCalls, ThreadsStarted, GrowCallsAtThreadStart;

void HostDebugPrint(const char *Format, ...)
{
    (void)Format;
}

ULONG __cdecl DbgPrint(PCSTR Format, ...)
{
    (void)Format;
    return 0;
}

VOID NTAPI KdpGrowPrintLog(VOID)
{
    GrowCalls++;
}

BOOLEAN NTAPI IoSetThreadHardErrorMode(BOOLEAN EnableHardErrors)
{
    (void)EnableHardErrors;
    return TRUE;
}

NTSTATUS NTAPI ZwCreateFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                            PIO_STATUS_BLOCK IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes,
                            ULONG ShareAccess, ULONG CreateDisposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength)
{
    (void)DesiredAccess; (void)ObjectAttributes; (void)IoStatusBlock; (void)AllocationSize; (void)FileAttributes;
    (void)ShareAccess; (void)CreateDisposition; (void)CreateOptions; (void)EaBuffer; (void)EaLength;
    if (!VolumePresent)
        return STATUS_OBJECT_PATH_NOT_FOUND;
    *FileHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                          PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
{
    (void)FileHandle; (void)DesiredAccess; (void)ObjectAttributes; (void)IoStatusBlock; (void)ShareAccess; (void)OpenOptions;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwQueryVolumeInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FsInformation,
                                            ULONG Length, FS_INFORMATION_CLASS FsInformationClass)
{
    (void)FileHandle; (void)IoStatusBlock; (void)FsInformation; (void)Length; (void)FsInformationClass;
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION HandleInformation)
{
    (void)Handle; (void)DesiredAccess; (void)ObjectType; (void)AccessMode; (void)Object; (void)HandleInformation;
    return STATUS_INVALID_HANDLE;
}

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                                    HANDLE ProcessHandle, PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine, PVOID StartContext)
{
    (void)DesiredAccess; (void)ObjectAttributes; (void)ProcessHandle; (void)ClientId; (void)StartRoutine; (void)StartContext;
    *ThreadHandle = (HANDLE)2;
    ThreadsStarted++;
    GrowCallsAtThreadStart = GrowCalls;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetInformationThread(HANDLE ThreadHandle, THREADINFOCLASS ThreadInformationClass,
                                      PVOID ThreadInformation, ULONG ThreadInformationLength)
{
    (void)ThreadHandle; (void)ThreadInformationClass; (void)ThreadInformation; (void)ThreadInformationLength;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    (void)Handle;
    return STATUS_SUCCESS;
}

static void Start(const char *Name, BOOLEAN Present, PSTR Boot, PSTR Hal, unsigned WantThreads)
{
    LOADER_PARAMETER_BLOCK LoaderBlock;

    memset(&LoaderBlock, 0, sizeof(LoaderBlock));
    LoaderBlock.ArcBootDeviceName = Boot;
    LoaderBlock.ArcHalDeviceName = Hal;
    VolumePresent = Present;
    KdpBootLogPath[0] = ANSI_NULL;
    KdpBootLogName[0] = ANSI_NULL;
    KdpBootLogHandle = NULL;
    KdpBootLogOpenedOnce = FALSE;
    KdpBootLogThreadStarted = FALSE;
    GrowCalls = ThreadsStarted = GrowCallsAtThreadStart = 0;
    KdInitializeBootLog(&LoaderBlock);
    HOST_CHECK_MSG(ThreadsStarted == WantThreads, "%s: %u writer threads started, expected %u", Name, ThreadsStarted, WantThreads);
    if (WantThreads)
        HOST_CHECK_MSG(GrowCallsAtThreadStart == 1, "%s: print ring grown %u times before the writer started, expected 1",
                       Name, GrowCallsAtThreadStart);
}

int main(void)
{
    Start("disk boot", TRUE, "multi(0)disk(0)rdisk(0)partition(2)", "multi(0)disk(0)rdisk(0)partition(2)", 1);
    Start("RAM disk boot, the stick mounts later", FALSE, "ramdisk(0)", "multi(0)disk(0)rdisk(1)partition(1)", 1);
    Start("disk boot, the volume mounts later", FALSE, "multi(0)disk(0)rdisk(0)partition(2)",
          "multi(0)disk(0)rdisk(0)partition(2)", 1);
    return HOST_CHECK_DONE();
}
