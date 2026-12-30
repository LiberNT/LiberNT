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
static BOOLEAN HardErrors = TRUE;
static BOOLEAN RootOpen;
static BOOLEAN SystemReadOnly;
static NTSTATUS QueryStatus;
static ULONG QueryLength = sizeof(FILE_FS_ATTRIBUTE_INFORMATION);
static BOOLEAN ProtectOnCreate;
static const char SystemRoot[] = "\\ArcName\\multi(0)disk(0)rdisk(1)partition(1)\\";
static const char SystemLog[] = "\\ArcName\\multi(0)disk(0)rdisk(1)partition(1)\\lastboot.log";
static const char RamLog[] = "\\ArcName\\ramdisk(0)\\lastboot.log";

BOOLEAN NTAPI IoSetThreadHardErrorMode(BOOLEAN EnableHardErrors)
{
    BOOLEAN Previous = HardErrors;

    HardErrors = EnableHardErrors;
    return Previous;
}

static BOOLEAN IsName(PCUNICODE_STRING Name, PCSTR Text)
{
    ULONG Index;

    if (Name->Length != strlen(Text) * sizeof(WCHAR))
        return FALSE;
    for (Index = 0; Index < Name->Length / sizeof(WCHAR); Index++)
        if (Name->Buffer[Index] != (WCHAR)Text[Index])
            return FALSE;
    return TRUE;
}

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
}

NTSTATUS NTAPI ZwCreateFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                            PIO_STATUS_BLOCK IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes,
                            ULONG ShareAccess, ULONG CreateDisposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength)
{
    PCUNICODE_STRING Name = ObjectAttributes->ObjectName;
    ULONG Index;

    (void)DesiredAccess; (void)IoStatusBlock; (void)AllocationSize; (void)FileAttributes; (void)ShareAccess;
    (void)CreateDisposition; (void)CreateOptions; (void)EaBuffer; (void)EaLength;
    if (IsName(Name, SystemLog))
    {
        HOST_CHECK_MSG(!SystemReadOnly, "attempted to create the log on a read-only volume");
        HOST_CHECK(!HardErrors);
        if (SystemReadOnly || ProtectOnCreate)
            return STATUS_MEDIA_WRITE_PROTECTED;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Writable) && Writable[Index]; Index++)
    {
        if (IsName(Name, Writable[Index]))
        {
            snprintf(Opened, sizeof(Opened), "%s", Writable[Index]);
            *FileHandle = (HANDLE)1;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_PATH_NOT_FOUND;
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                          PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
{
    (void)IoStatusBlock; (void)ShareAccess;
    if (IsName(ObjectAttributes->ObjectName, SystemRoot))
    {
        HOST_CHECK(DesiredAccess == (FILE_READ_ATTRIBUTES | SYNCHRONIZE));
        HOST_CHECK(OpenOptions & FILE_DIRECTORY_FILE);
        HOST_CHECK(!HardErrors);
        if (!SystemReadOnly && strcasecmp(Writable[0], SystemLog) != 0)
            return STATUS_OBJECT_PATH_NOT_FOUND;
        HOST_CHECK(!RootOpen);
        RootOpen = TRUE;
        *FileHandle = (HANDLE)3;
        return STATUS_SUCCESS;
    }
    if (IsName(ObjectAttributes->ObjectName, SystemLog))
        HOST_CHECK_MSG(!SystemReadOnly, "attempted to rotate a log on a read-only volume");
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwQueryVolumeInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FsInformation,
                                            ULONG Length, FS_INFORMATION_CLASS FsInformationClass)
{
    PFILE_FS_ATTRIBUTE_INFORMATION Attributes = FsInformation;

    if (FileHandle == (HANDLE)3)
    {
        HOST_CHECK(RootOpen);
        HOST_CHECK(FsInformationClass == FileFsAttributeInformation);
        if (!NT_SUCCESS(QueryStatus) && QueryStatus != STATUS_BUFFER_OVERFLOW)
            return QueryStatus;
        if (Length < sizeof(*Attributes))
            return STATUS_BUFFER_TOO_SMALL;
        Attributes->FileSystemAttributes = SystemReadOnly ? FILE_READ_ONLY_VOLUME : 0;
        IoStatusBlock->Information = QueryLength;
        return QueryStatus;
    }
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
    if (Handle == (HANDLE)3)
    {
        HOST_CHECK(RootOpen);
        RootOpen = FALSE;
    }
    return STATUS_SUCCESS;
}

static void Expect(const char *Name, PSTR Boot, PSTR Hal, const char *Stick, const char *Want)
{
    LOADER_PARAMETER_BLOCK LoaderBlock;
    static char RamDisk[128];
    BOOLEAN Previous = HardErrors;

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
    HOST_CHECK(HardErrors == Previous);
    HOST_CHECK(ThreadStarted);
    HOST_CHECK(!RootOpen);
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
    SystemReadOnly = TRUE;
    Expect("RAM disk boot from a read-only ISO", "ramdisk(0)", "multi(0)disk(0)rdisk(1)partition(1)", NULL, RamLog);
    SystemReadOnly = FALSE;
    QueryStatus = STATUS_NOT_SUPPORTED;
    Expect("writable volume without attribute queries", "ramdisk(0)", "multi(0)disk(0)rdisk(1)partition(1)", SystemLog, SystemLog);
    QueryStatus = STATUS_INVALID_INFO_CLASS;
    Expect("unsupported volume information class", "ramdisk(0)", "multi(0)disk(0)rdisk(1)partition(1)", SystemLog, SystemLog);
    QueryStatus = STATUS_INVALID_DEVICE_REQUEST;
    Expect("unsupported volume request", "ramdisk(0)", "multi(0)disk(0)rdisk(1)partition(1)", SystemLog, SystemLog);
    HardErrors = FALSE;
    QueryStatus = STATUS_DEVICE_NOT_READY;
    Expect("mounted volume not ready", "ramdisk(0)", "multi(0)disk(0)rdisk(1)partition(1)", SystemLog,
           "pending \\ArcName\\multi(0)disk(0)rdisk(1)partition(1)\\lastboot.log");
    QueryStatus = STATUS_BUFFER_OVERFLOW;
    QueryLength = 0;
    HOST_CHECK(KdpBootLogOpen() == STATUS_INFO_LENGTH_MISMATCH);
    HOST_CHECK(!RootOpen);
    HOST_CHECK(!HardErrors);
    QueryLength = sizeof(FILE_FS_ATTRIBUTE_INFORMATION);
    SystemReadOnly = TRUE;
    Opened[0] = 0;
    HOST_CHECK(KdpBootLogOpen() == STATUS_SUCCESS);
    HOST_CHECK(!strcmp(Opened, RamLog));
    HOST_CHECK(!RootOpen);
    HOST_CHECK(!HardErrors);
    SystemReadOnly = FALSE;
    QueryStatus = STATUS_SUCCESS;
    HardErrors = TRUE;
    ProtectOnCreate = TRUE;
    Expect("media became read-only after the query", "ramdisk(0)", "multi(0)disk(0)rdisk(1)partition(1)", SystemLog, RamLog);
    return HOST_CHECK_DONE();
}
