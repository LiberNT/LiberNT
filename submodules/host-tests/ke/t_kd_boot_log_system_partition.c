/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A RAM disk boot keeps its boot log on the system partition, which outlives the RAM disk
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd64/kdlog.c"
#include <hostrt.h>
#include <stdio.h>
#include <strings.h>

const GUID GUID_IO_VOLUME_LOCK, GUID_IO_VOLUME_DISMOUNT, GUID_IO_VOLUME_UNLOCK,
           GUID_IO_VOLUME_LOCK_FAILED, GUID_IO_VOLUME_DISMOUNT_FAILED, GUID_IO_VOLUME_MOUNT;
PDRIVER_OBJECT IopRootDriverObject;

static const char *Writable[2];
static char Opened[160];
static BOOLEAN ThreadStarted;

void HostDebugPrint(const char *Format, ...)
{
    (void)Format;
}

ULONG __cdecl DbgPrint(PCSTR Format, ...)
{
    (void)Format;
    return 0;
}

/* Only the volumes in Writable are mounted: opening the log anywhere else fails as an absent volume does */
NTSTATUS NTAPI ZwCreateFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                            PIO_STATUS_BLOCK IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes,
                            ULONG ShareAccess, ULONG CreateDisposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength)
{
    char Name[160];
    ULONG Index;

    (void)DesiredAccess; (void)IoStatusBlock; (void)AllocationSize; (void)FileAttributes; (void)ShareAccess;
    (void)CreateDisposition; (void)CreateOptions; (void)EaBuffer; (void)EaLength;
    for (Index = 0; Index < ObjectAttributes->ObjectName->Length / sizeof(WCHAR) && Index + 1 < sizeof(Name); Index++)
        Name[Index] = (char)ObjectAttributes->ObjectName->Buffer[Index];
    Name[Index] = 0;
    for (Index = 0; Index < RTL_NUMBER_OF(Writable) && Writable[Index]; Index++)
    {
        if (!strcasecmp(Name, Writable[Index]))
        {
            strcpy(Opened, Name);
            *FileHandle = (HANDLE)1;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_PATH_NOT_FOUND;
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
    ThreadStarted = TRUE;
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

static void Expect(const char *Name, PSTR Boot, PSTR Hal, const char *Stick, const char *Want)
{
    LOADER_PARAMETER_BLOCK LoaderBlock;
    char RamDisk[128];

    memset(&LoaderBlock, 0, sizeof(LoaderBlock));
    LoaderBlock.ArcBootDeviceName = Boot;
    LoaderBlock.ArcHalDeviceName = Hal;
    snprintf(RamDisk, sizeof(RamDisk), "\\ArcName\\%s\\lastboot.log", Boot);
    Writable[0] = Stick ? Stick : RamDisk;
    Writable[1] = Stick ? RamDisk : NULL;
    Opened[0] = 0;
    KdpBootLogPath[0] = ANSI_NULL;
    KdpBootLogName[0] = ANSI_NULL;
    KdpBootLogHandle = NULL;
    KdpBootLogOpenedOnce = FALSE;
    KdpBootLogThreadStarted = FALSE;
    ThreadStarted = FALSE;
    KdInitializeBootLog(&LoaderBlock);
    if (!Opened[0] && ThreadStarted)
        snprintf(Opened, sizeof(Opened), "pending %s", KdpBootLogPath);
    HOST_CHECK_MSG(!strcasecmp(Opened, Want), "%s: the log went to \"%s\", expected \"%s\"", Name, Opened, Want);
}

int main(void)
{
    Expect("RAM disk boot, the stick mounts later", "ramdisk(0)", "multi(0)disk(0)rdisk(1)partition(1)", NULL,
           "pending \\ArcName\\multi(0)disk(0)rdisk(1)partition(1)\\lastboot.log");
    Expect("RAM disk boot, the stick is already mounted", "ramdisk(0)", "multi(0)disk(0)rdisk(1)partition(1)",
           "\\ArcName\\multi(0)disk(0)rdisk(1)partition(1)\\lastboot.log",
           "\\ArcName\\multi(0)disk(0)rdisk(1)partition(1)\\lastboot.log");
    Expect("RAM disk boot that is its own system partition", "ramdisk(0)", "ramdisk(0)", NULL,
           "\\ArcName\\ramdisk(0)\\lastboot.log");
    Expect("disk boot", "multi(0)disk(0)rdisk(0)partition(2)", "multi(0)disk(0)rdisk(0)partition(1)",
           "\\ArcName\\multi(0)disk(0)rdisk(0)partition(1)\\lastboot.log",
           "\\ArcName\\multi(0)disk(0)rdisk(0)partition(2)\\lastboot.log");
    return HOST_CHECK_DONE();
}
