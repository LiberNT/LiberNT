/*
 * PROJECT:     LiberNT NTFS FS library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check and repair an NTFS volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define NTOS_MODE_USER
#include <ndk/umtypes.h>
#include <ndk/exfuncs.h>
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>
#include <ndk/setypes.h>
#include <fmifs/fmifs.h>
#include <stdio.h>

#include <ntfslib_new.h>
#include <ntfs_um.h>

#define NDEBUG
#include <debug.h>

static
VOID
NtfsCheckPrint(
    IN PFMIFSCALLBACK Callback,
    IN PCSTR Format,
    ...)
{
    TEXTOUTPUT TextOut;
    CHAR TextBuf[256];
    va_list Args;

    if (!Callback)
        return;

    va_start(Args, Format);
    _vsnprintf(TextBuf, sizeof(TextBuf) - 1, Format, Args);
    va_end(Args);
    TextBuf[sizeof(TextBuf) - 1] = ANSI_NULL;

    TextOut.Lines = 1;
    TextOut.Output = TextBuf;
    Callback(OUTPUT, 0, &TextOut);
}

typedef struct _NTFS_CHECK_CONTEXT
{
    PFMIFSCALLBACK Callback;
    BOOLEAN Verbose;
    BOOLEAN Changed;
    ULONG Reported;
} NTFS_CHECK_CONTEXT, *PNTFS_CHECK_CONTEXT;

static
BOOLEAN
NtfsCheckEventIsRepair(
    IN NtfsCheckEvent Event)
{
    switch (Event)
    {
        case NtfsCheckLostClustersFreed:
        case NtfsCheckUsedClustersClaimed:
        case NtfsCheckIndexEntryFixed:
        case NtfsCheckIndexEntryRemoved:
        case NtfsCheckRecordFreed:
        case NtfsCheckRecordBitmapFixed:
        case NtfsCheckNameRelinked:
        case NtfsCheckCrossLinkResolved:
        case NtfsCheckLostAndFound:
        case NtfsCheckFileRecovered:
        case NtfsCheckAttributeListFixed:
        case NtfsCheckDataAttributeInserted:
        case NtfsCheckLostNameRemoved:
        case NtfsCheckIndexRebuilt:
            return TRUE;
        default:
            return FALSE;
    }
}

static
VOID
NtfsCheckReport(
    IN PVOID Context,
    IN NtfsCheckEvent Event,
    IN UINT64 Argument1,
    IN UINT64 Argument2)
{
    PNTFS_CHECK_CONTEXT Check = (PNTFS_CHECK_CONTEXT)Context;

    if (NtfsCheckEventIsRepair(Event))
        Check->Changed = TRUE;
    if (Event != NtfsCheckLostClusters && !Check->Verbose && Check->Reported >= 32)
        return;
    Check->Reported++;

    switch (Event)
    {
        case NtfsCheckRecordCorrupt:
            NtfsCheckPrint(Check->Callback, "File record segment %I64X is corrupt.\n", Argument1);
            break;
        case NtfsCheckRecordBitmap:
            NtfsCheckPrint(Check->Callback,
                             Argument2 ? "File record segment %I64X is in use but marked free in the MFT bitmap.\n"
                                       : "File record segment %I64X is free but marked in use in the MFT bitmap.\n",
                             Argument1);
            break;
        case NtfsCheckBadRunList:
            NtfsCheckPrint(Check->Callback,
                             "Attribute type 0x%I64x in file record segment %I64X has an invalid mapping pairs array.\n",
                             Argument2, Argument1);
            break;
        case NtfsCheckClusterOutOfRange:
            NtfsCheckPrint(Check->Callback,
                             "File record segment %I64X refers to cluster 0x%I64x beyond the end of the volume.\n",
                             Argument1, Argument2);
            break;
        case NtfsCheckCrossLinked:
            NtfsCheckPrint(Check->Callback,
                             "File record segment %I64X shares cluster 0x%I64x with another file.\n",
                             Argument1, Argument2);
            break;
        case NtfsCheckIndexCorrupt:
            NtfsCheckPrint(Check->Callback,
                             "Index $I30 of file %I64X is corrupt at VCN 0x%I64x.\n",
                             Argument1, Argument2);
            break;
        case NtfsCheckIndexBadEntry:
            NtfsCheckPrint(Check->Callback,
                             "An index entry in index $I30 of file %I64X points to unused or stale file 0x%I64x.\n",
                             Argument1, Argument2);
            break;
        case NtfsCheckIndexStaleEntry:
            NtfsCheckPrint(Check->Callback,
                             "An index entry in index $I30 of file %I64X has a stale reference 0x%I64x.\n",
                             Argument1, Argument2);
            break;
        case NtfsCheckIndexEntryFixed:
            NtfsCheckPrint(Check->Callback,
                             "Corrected %I64u index entries in index $I30 of file %I64X.\n",
                             Argument2, Argument1);
            break;
        case NtfsCheckIndexEntryRemoved:
            NtfsCheckPrint(Check->Callback,
                             "Deleted the index entry for file 0x%I64x from index $I30 of file %I64X.\n",
                             Argument2, Argument1);
            break;
        case NtfsCheckNameNotIndexed:
            NtfsCheckPrint(Check->Callback,
                             "A name of file %I64X is missing from its parent index.\n",
                             Argument1);
            break;
        case NtfsCheckUsedClustersFree:
            NtfsCheckPrint(Check->Callback,
                             "Clusters 0x%I64x to 0x%I64x are in use but marked free in the volume bitmap.\n",
                             Argument1, Argument1 + Argument2 - 1);
            break;
        case NtfsCheckLostClusters:
            NtfsCheckPrint(Check->Callback,
                             "%I64u clusters are marked allocated in the volume bitmap but not in use.\n",
                             Argument1);
            break;
        case NtfsCheckUsedClustersClaimed:
            NtfsCheckPrint(Check->Callback,
                             "Marked clusters 0x%I64x to 0x%I64x as in use in the volume bitmap.\n",
                             Argument1, Argument1 + Argument2 - 1);
            break;
        case NtfsCheckRecordFreed:
            NtfsCheckPrint(Check->Callback, "Deleted corrupt file record segment %I64X.\n", Argument1);
            break;
        case NtfsCheckRecordBitmapFixed:
            NtfsCheckPrint(Check->Callback, "Corrected %I64u bits in the MFT bitmap.\n", Argument1);
            break;
        case NtfsCheckNameRelinked:
            NtfsCheckPrint(Check->Callback,
                             "Recovered orphaned file %I64X into directory file %I64X.\n",
                             Argument1, Argument2);
            break;
        case NtfsCheckLostClustersFreed:
            NtfsCheckPrint(Check->Callback,
                             "Freed clusters 0x%I64x to 0x%I64x in the volume bitmap.\n",
                             Argument1, Argument1 + Argument2 - 1);
            break;
        case NtfsCheckCrossLinkResolved:
            NtfsCheckPrint(Check->Callback,
                             "Moved the shared clusters of file %I64X to cluster 0x%I64x.\n",
                             Argument1, Argument2);
            break;
        case NtfsCheckLostAndFound:
            NtfsCheckPrint(Check->Callback,
                             "Recovering the remaining unindexed files. Lost and found is located at \\found.%03I64u\n",
                             Argument2);
            break;
        case NtfsCheckFileRecovered:
            NtfsCheckPrint(Check->Callback,
                             "Recovered file %I64X into directory file %I64X.\n",
                             Argument1, Argument2);
            break;
        case NtfsCheckAttributeListBad:
            NtfsCheckPrint(Check->Callback,
                             "%I64u attribute list entries in file %I64X refer to corrupt or unused file record segments.\n",
                             Argument2, Argument1);
            break;
        case NtfsCheckAttributeListFixed:
            NtfsCheckPrint(Check->Callback,
                             "Deleted %I64u corrupt attribute list entries in file %I64X.\n",
                             Argument2, Argument1);
            break;
        case NtfsCheckDataAttributeInserted:
            NtfsCheckPrint(Check->Callback, "Inserting data attribute into file %I64X.\n", Argument1);
            break;
        case NtfsCheckLostNameRemoved:
            NtfsCheckPrint(Check->Callback,
                             "Removed %I64u names of file %I64X that belonged to a deleted directory or another file.\n",
                             Argument2, Argument1);
            break;
        case NtfsCheckIndexRebuilt:
            NtfsCheckPrint(Check->Callback, "Rebuilt index $I30 of file %I64X.\n", Argument1);
            break;
        case NtfsCheckIndexNameMissing:
            NtfsCheckPrint(Check->Callback,
                             "An index entry in index $I30 of file %I64X names file 0x%I64x, which does not have that name.\n",
                             Argument1, Argument2);
            break;
    }
}

static
NTSTATUS
NtfsCheckControl(
    IN HANDLE Handle,
    IN ULONG Code,
    OUT PVOID Output,
    IN ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatusBlock;

    return NtFsControlFile(Handle, NULL, NULL, NULL, &IoStatusBlock, Code, NULL, 0, Output, OutputLength);
}

static BOOLEAN NtfsIsSystemVolume(IN HANDLE Volume);
static BOOLEAN NtfsLockForCheck(IN HANDLE Handle, IN BOOLEAN System);

static
BOOLEAN
NtfsNeedsOnlineScanOnly(
    IN HANDLE Handle)
{
    PNtfsVolume Volume = NULL;
    ULONG BytesPerSector = 0;
    USHORT Flags = 0;
    BOOLEAN Locked;
    NTSTATUS Status;

    /* A volume in use is marked dirty on the disk, and the lock puts its own flags back. */
    Locked = NtfsLockForCheck(Handle, NtfsIsSystemVolume(Handle));

    Status = NtfsDiskInitializeUm(Handle, &BytesPerSector);
    if (NT_SUCCESS(Status))
    {
        NtfsSetReadOnlyMode(TRUE);
        Status = NtfsProbePartitionAndOpenVolume(BytesPerSector, &Volume);
        NtfsSetReadOnlyMode(FALSE);
    }
    if (NT_SUCCESS(Status))
        Status = NtfsVolumeQueryFlags(Volume, &Flags);
    if (Volume)
        NtfsVolumeDestroy(Volume);
    if (Locked)
        NtfsCheckControl(Handle, FSCTL_UNLOCK_VOLUME, NULL, 0);
    return NT_SUCCESS(Status) && (Flags & VOL_DIRTY) && !NtfsVolumeNeedsStartupRepair(Flags);
}

static
BOOLEAN
NtfsVolumeMountedReadOnly(
    IN HANDLE Handle)
{
    struct
    {
        FILE_FS_ATTRIBUTE_INFORMATION Info;
        WCHAR Name[16];
    } Attributes;
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    Status = NtQueryVolumeInformationFile(Handle,
                                          &IoStatusBlock,
                                          &Attributes,
                                          sizeof(Attributes),
                                          FileFsAttributeInformation);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW)
        return FALSE;
    return (Attributes.Info.FileSystemAttributes & FILE_READ_ONLY_VOLUME) != 0;
}

static
NTSTATUS
NtfsQueryObjectName(
    IN HANDLE Handle,
    OUT POBJECT_NAME_INFORMATION Name,
    IN ULONG Length)
{
    ULONG Needed;

    return NtQueryObject(Handle, ObjectNameInformation, Name, Length, &Needed);
}

static
BOOLEAN
NtfsIsSystemVolume(
    IN HANDLE Volume)
{
    static UNICODE_STRING SystemRoot = RTL_CONSTANT_STRING(L"\\SystemRoot");
    struct
    {
        OBJECT_NAME_INFORMATION Info;
        WCHAR Buffer[300];
    } VolumeName, RootName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE Root;
    NTSTATUS Status;
    USHORT Length;

    InitializeObjectAttributes(&ObjectAttributes, &SystemRoot, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Root,
                        FILE_READ_ATTRIBUTES,
                        &ObjectAttributes,
                        &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_DIRECTORY_FILE);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = NtfsQueryObjectName(Root, &RootName.Info, sizeof(RootName));
    NtClose(Root);
    if (NT_SUCCESS(Status))
        Status = NtfsQueryObjectName(Volume, &VolumeName.Info, sizeof(VolumeName));
    if (!NT_SUCCESS(Status))
        return FALSE;

    Length = VolumeName.Info.Name.Length;
    return Length != 0 &&
           RtlPrefixUnicodeString(&VolumeName.Info.Name, &RootName.Info.Name, TRUE) &&
           (RootName.Info.Name.Length == Length ||
            RootName.Info.Name.Buffer[Length / sizeof(WCHAR)] == OBJ_NAME_PATH_SEPARATOR);
}

/* A native program starts in the system directory, and that handle alone keeps the system volume from being locked. */
static
VOID
NtfsReleaseCurrentDirectory(VOID)
{
    PCURDIR CurrentDirectory;
    HANDLE Handle;

    RtlAcquirePebLock();
    CurrentDirectory = &NtCurrentPeb()->ProcessParameters->CurrentDirectory;
    Handle = CurrentDirectory->Handle;
    CurrentDirectory->Handle = NULL;
    RtlReleasePebLock();
    if (Handle)
        NtClose(Handle);
}

static
BOOLEAN
NtfsLockForCheck(
    IN HANDLE Handle,
    IN BOOLEAN System)
{
    NTSTATUS Status;

    if (System && NtCurrentPeb()->ImageSubsystem == IMAGE_SUBSYSTEM_NATIVE)
    {
        /* The devices start beside the boot, and each driver they load is an open file on this volume */
        Status = NtSerializeBoot();
        if (!NT_SUCCESS(Status))
            DPRINT1("The device start could not be waited for (Status 0x%08lx)\n", Status);
        NtfsReleaseCurrentDirectory();
    }
    return NT_SUCCESS(NtfsCheckControl(Handle, FSCTL_LOCK_VOLUME, NULL, 0));
}

/* The caller keeps the volume locked: the mounted file system still holds what the repair replaced. */
static
VOID
NtfsRestartSystem(VOID)
{
    BOOLEAN Enabled;
    NTSTATUS Status;

    Status = RtlAdjustPrivilege(SE_SHUTDOWN_PRIVILEGE, TRUE, FALSE, &Enabled);
    if (NT_SUCCESS(Status))
        Status = NtShutdownSystem(ShutdownReboot);
    /* FIXME: a system that cannot restart goes on with the metadata it read before the repair. */
    if (!NT_SUCCESS(Status))
        DPRINT1("The system could not be restarted after the repair (Status 0x%08lx)\n", Status);
}

BOOLEAN
NTAPI
NtfsChkdsk(
    IN PUNICODE_STRING DriveRoot,
    IN PFMIFSCALLBACK Callback,
    IN BOOLEAN FixErrors,
    IN BOOLEAN Verbose,
    IN BOOLEAN CheckOnlyIfDirty,
    IN BOOLEAN ScanDrive,
    IN PVOID pUnknown1,
    IN PVOID pUnknown2,
    IN PVOID pUnknown3,
    IN PVOID pUnknown4,
    IN PULONG ExitStatus)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    NTFS_CHECK_CONTEXT Check;
    NtfsCheckResult Result = { 0 };
    PNtfsVolume Volume = NULL;
    HANDLE Handle;
    ULONG BytesPerSector = 0;
    ULONG DirtyMask = 0;
    USHORT Flags = 0;
    BOOLEAN Locked = FALSE;
    BOOLEAN System = FALSE;
    BOOLEAN Restart;
    BOOLEAN Dirty;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(ScanDrive);
    UNREFERENCED_PARAMETER(pUnknown1);
    UNREFERENCED_PARAMETER(pUnknown2);
    UNREFERENCED_PARAMETER(pUnknown3);
    UNREFERENCED_PARAMETER(pUnknown4);

    *ExitStatus = (ULONG)STATUS_DISK_CORRUPT_ERROR;
    RtlZeroMemory(&Check, sizeof(Check));
    Check.Callback = Callback;
    Check.Verbose = Verbose;

    InitializeObjectAttributes(&ObjectAttributes, DriveRoot, 0, NULL, NULL);
    Status = NtOpenFile(&Handle,
                        FILE_GENERIC_READ | (FixErrors ? FILE_GENERIC_WRITE : 0) | SYNCHRONIZE,
                        &ObjectAttributes,
                        &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                        FILE_SYNCHRONOUS_IO_ALERT);
    if (!NT_SUCCESS(Status))
    {
        NtfsCheckPrint(Callback, "Unable to open the volume (status 0x%08lx).\n", Status);
        return FALSE;
    }

    Status = NtfsCheckControl(Handle, FSCTL_IS_VOLUME_DIRTY, &DirtyMask, sizeof(DirtyMask));
    Dirty = NT_SUCCESS(Status) && (DirtyMask & VOLUME_IS_DIRTY);
    if (CheckOnlyIfDirty && NT_SUCCESS(Status) && !Dirty)
    {
        NtClose(Handle);
        *ExitStatus = (ULONG)STATUS_SUCCESS;
        return TRUE;
    }
    if (CheckOnlyIfDirty && Dirty && !FixErrors)
    {
        if (NtfsVolumeMountedReadOnly(Handle))
        {
            NtfsCheckPrint(Callback, "The volume is mounted read-only, so it cannot be repaired at startup.\n");
            NtClose(Handle);
            *ExitStatus = (ULONG)STATUS_SUCCESS;
            return TRUE;
        }
        if (NtfsNeedsOnlineScanOnly(Handle))
        {
            NtfsCheckPrint(Callback, "The volume needs an online scan, which is not run at startup.\n");
            NtClose(Handle);
            *ExitStatus = (ULONG)STATUS_SUCCESS;
            return TRUE;
        }
        NtfsCheckPrint(Callback, "The volume is dirty.\n");
        NtClose(Handle);
        return TRUE;
    }

    if (FixErrors)
    {
        System = NtfsIsSystemVolume(Handle);
        Locked = NtfsLockForCheck(Handle, System);
        if (!Locked)
            NtfsCheckPrint(Callback, "The volume is in use, so problems will be reported but not fixed.\n");
    }

    Status = NtfsDiskInitializeUm(Handle, &BytesPerSector);
    if (NT_SUCCESS(Status))
    {
        NtfsSetReadOnlyMode(Locked ? FALSE : TRUE);
        Status = NtfsProbePartitionAndOpenVolume(BytesPerSector, &Volume);
        NtfsSetReadOnlyMode(FALSE);
    }
    if (NT_SUCCESS(Status) && NT_SUCCESS(NtfsVolumeQueryFlags(Volume, &Flags)) && (Flags & VOL_DIRTY))
        Dirty = TRUE;
    if (NT_SUCCESS(Status))
    {
        NtfsCheckPrint(Callback, "Checking file records, indexes and the volume bitmap...\n");
        Status = NtfsVolumeCheck(Volume, Locked, NtfsCheckReport, &Check, &Result);
    }
    if (NT_SUCCESS(Status) && Locked && Dirty && Result.Errors == 0)
        Status = NtfsVolumeSetFlags(Volume, 0, VOL_DIRTY | VOL_FULL_CHKDSK | VOL_ONLINE_SCAN);

    /* An online scan is not run at startup, so problems that stay after a repair cannot restart the system forever. */
    Restart = Locked && System && Check.Changed;
    if (Restart && (!NT_SUCCESS(Status) || Result.Errors != 0))
        NtfsVolumeSetFlags(Volume, VOL_DIRTY | VOL_ONLINE_SCAN, VOL_FULL_CHKDSK);

    if (Volume)
        NtfsVolumeDestroy(Volume);
    if (Restart)
    {
        NtfsCheckPrint(Callback, "\r\nLiberNT has finished checking your disk.\r\nPlease wait while your computer restarts.\r\n");
        NtfsRestartSystem();
    }
    if (Locked)
    {
        /* The files the system runs from stay mapped through this mount. */
        if (!System)
            NtfsCheckControl(Handle, FSCTL_DISMOUNT_VOLUME, NULL, 0);
        NtfsCheckControl(Handle, FSCTL_UNLOCK_VOLUME, NULL, 0);
    }
    NtClose(Handle);

    if (!NT_SUCCESS(Status))
    {
        NtfsCheckPrint(Callback, "The volume could not be checked (status 0x%08lx).\n", Status);
        return FALSE;
    }

    NtfsCheckPrint(Callback, "%I64u file records processed.\n", Result.FileRecords);
    NtfsCheckPrint(Callback, "%I64u index entries processed in %I64u directories.\n",
                     Result.IndexEntries, Result.Directories);
    if (Result.ClaimedClusters)
        NtfsCheckPrint(Callback, "%I64u clusters in use were marked allocated.\n", Result.ClaimedClusters);
    if (Result.FreedClusters)
        NtfsCheckPrint(Callback, "%I64u clusters were returned to free space.\n", Result.FreedClusters);
    if (Result.Errors)
    {
        NtfsCheckPrint(Callback, "Problems were found on the volume.\n");
        return TRUE;
    }

    NtfsCheckPrint(Callback, "No problems were found on the volume.\n");
    *ExitStatus = (ULONG)STATUS_SUCCESS;
    return TRUE;
}
