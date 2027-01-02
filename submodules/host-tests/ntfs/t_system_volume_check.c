/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The startup check locks the volume the system runs from, and restarts the system after it repaired that volume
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

static PEB TestPeb;
#undef NtCurrentPeb
#define NtCurrentPeb() (&TestPeb)
#include "sdk/lib/fslib/ntfslib/chkdsk.c"
#include <hostcheck.h>

#define VOLUME ((HANDLE)(ULONG_PTR)4)
#define ROOT ((HANDLE)(ULONG_PTR)8)
#define DIRECTORY ((HANDLE)(ULONG_PTR)12)
#define NO_REPAIR NtfsCheckLostClusters

typedef struct _CASE
{
    const char *Name;
    BOOLEAN System;
    NtfsCheckEvent Repair;
    UINT64 ErrorsLeft;
    USHORT FlagsLeft;
} CASE;

static const CASE Cases[] =
{
    { "clean system volume", TRUE, NO_REPAIR, 0, 0 },
    { "lost clusters", TRUE, NtfsCheckLostClustersFreed, 0, 0 },
    { "file record bitmap", TRUE, NtfsCheckRecordBitmapFixed, 0, 0 },
    { "data attribute", TRUE, NtfsCheckDataAttributeInserted, 0, 0 },
    { "errors that stay", TRUE, NtfsCheckIndexEntryFixed, 1, VOL_DIRTY | VOL_ONLINE_SCAN },
    { "errors nothing repairs", TRUE, NO_REPAIR, 1, VOL_DIRTY | VOL_FULL_CHKDSK },
    { "data volume", FALSE, NtfsCheckLostClustersFreed, 0, 0 },
};

static const CASE *Case;
static USHORT Flags;
static BOOLEAN DirectoryOpen, DevicesStarting, Locked, VolumeOpen, LibraryOpen, ReadOnly, Fixing;
static ULONG Restarts, Dismounts, Unlocks;
static RTL_USER_PROCESS_PARAMETERS Parameters;

VOID NTAPI RtlAcquirePebLock(VOID) { }
VOID NTAPI RtlReleasePebLock(VOID) { }

NTSTATUS NTAPI NtOpenFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io, ULONG Share, ULONG Options)
{
    BOOLEAN Root = Attributes->ObjectName->Buffer[1] == L'S';

    *Handle = Root ? ROOT : VOLUME;
    if (!Root)
        VolumeOpen = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    if (Handle == DIRECTORY)
        DirectoryOpen = FALSE;
    if (Handle == VOLUME)
        VolumeOpen = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryObject(HANDLE Handle, OBJECT_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG Needed)
{
    POBJECT_NAME_INFORMATION Name = Information;
    PCWSTR Text = Handle == ROOT ? L"\\Device\\HarddiskVolume2\\Windows" :
                  Case->System ? L"\\Device\\HarddiskVolume2" : L"\\Device\\HarddiskVolume20";
    USHORT Count = 0;

    Name->Name.Buffer = (PWSTR)(Name + 1);
    for (; Text[Count]; Count++)
        Name->Name.Buffer[Count] = Text[Count];
    Name->Name.Length = Name->Name.MaximumLength = Count * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI RtlPrefixUnicodeString(PCUNICODE_STRING Prefix, PCUNICODE_STRING String, BOOLEAN IgnoreCase)
{
    return Prefix->Length <= String->Length && !memcmp(Prefix->Buffer, String->Buffer, Prefix->Length);
}

NTSTATUS NTAPI NtFsControlFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID ApcContext, PIO_STATUS_BLOCK Io, ULONG Code,
                               PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    HOST_CHECK(Handle == VOLUME && VolumeOpen);
    switch (Code)
    {
        case FSCTL_IS_VOLUME_DIRTY:
            *(PULONG)Output = Flags & VOL_DIRTY ? VOLUME_IS_DIRTY : 0;
            return STATUS_SUCCESS;
        case FSCTL_LOCK_VOLUME:
            if (Case->System && (DirectoryOpen || DevicesStarting))
                return STATUS_ACCESS_DENIED;
            Locked = TRUE;
            return STATUS_SUCCESS;
        case FSCTL_DISMOUNT_VOLUME:
            Dismounts++;
            return STATUS_SUCCESS;
        case FSCTL_UNLOCK_VOLUME:
            Unlocks++;
            Locked = FALSE;
            return STATUS_SUCCESS;
    }
    return STATUS_INVALID_DEVICE_REQUEST;
}

NTSTATUS NTAPI NtQueryVolumeInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Information, ULONG Length, FS_INFORMATION_CLASS Class)
{
    HOST_CHECK(Handle == VOLUME && Class == FileFsAttributeInformation);
    memset(Information, 0, Length);
    return STATUS_SUCCESS;
}

/* The drivers that load for the devices are files in use on the system volume */
NTSTATUS NTAPI NtSerializeBoot(VOID)
{
    HOST_CHECK(Case->System && !Locked);
    DevicesStarting = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlAdjustPrivilege(ULONG Privilege, BOOLEAN Enable, BOOLEAN Client, PBOOLEAN Enabled)
{
    HOST_CHECK(Privilege == SE_SHUTDOWN_PRIVILEGE && Enable);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtShutdownSystem(SHUTDOWN_ACTION Action)
{
    HOST_CHECK(Action == ShutdownReboot);
    HOST_CHECK_MSG(Locked && !LibraryOpen && !Dismounts, "%s: the restart does not hold the finished volume", Case->Name);
    Restarts++;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsDiskInitializeUm(HANDLE Handle, PULONG BytesPerSector) { *BytesPerSector = 512; return STATUS_SUCCESS; }
VOID NtfsSetReadOnlyMode(BOOLEAN Enable) { ReadOnly = Enable; }
NTSTATUS NtfsProbePartitionAndOpenVolume(ULONG BytesPerSector, PNtfsVolume *Volume)
{
    HOST_CHECK(ReadOnly == (!Locked || !Fixing));
    LibraryOpen = TRUE;
    *Volume = (PNtfsVolume)&Flags;
    return STATUS_SUCCESS;
}
VOID NtfsVolumeDestroy(PNtfsVolume Volume) { LibraryOpen = FALSE; }
NTSTATUS NtfsVolumeQueryFlags(PNtfsVolume Volume, PUSHORT Value)
{
    /* The mounted file system keeps its mark on the disk until the volume is locked */
    *Value = Locked ? Flags : VOL_DIRTY;
    return STATUS_SUCCESS;
}
BOOLEAN NtfsVolumeNeedsStartupRepair(USHORT Value)
{
    return (Value & VOL_DIRTY) && (Value & (VOL_FULL_CHKDSK | VOL_ONLINE_SCAN)) != VOL_ONLINE_SCAN;
}
NTSTATUS NtfsVolumeSetFlags(PNtfsVolume Volume, USHORT Set, USHORT Clear)
{
    HOST_CHECK(Locked && LibraryOpen);
    Flags = (Flags & ~Clear) | Set;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsVolumeCheck(PNtfsVolume Volume, BOOLEAN Repair, PNtfsCheckCallback Report, PVOID Context, PNtfsCheckResult Result)
{
    ULONG Index;

    HOST_CHECK_MSG(Repair && Locked, "%s: the volume is checked but not repaired", Case->Name);
    memset(Result, 0, sizeof(*Result));
    Result->Errors = Case->ErrorsLeft;
    if (!Repair)
        return STATUS_SUCCESS;
    /* More findings than the report prints, so the repair comes after its limit */
    for (Index = 0; Index < 40; Index++)
        Report(Context, NtfsCheckIndexStaleEntry, 5, Index);
    Report(Context, Case->Repair, 5, 1);
    return STATUS_SUCCESS;
}

static BOOLEAN NTAPI Output(CALLBACKCOMMAND Command, ULONG Modifier, PVOID Argument) { return TRUE; }

int main(void)
{
    UNICODE_STRING Drive = RTL_CONSTANT_STRING(L"\\??\\C:");
    ULONG Index;

    TestPeb.ProcessParameters = &Parameters;
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        ULONG Exit = ~0U;
        BOOLEAN Restart;

        Case = &Cases[Index];
        Restart = Case->System && Case->Repair != NO_REPAIR;
        TestPeb.ImageSubsystem = IMAGE_SUBSYSTEM_NATIVE;
        Parameters.CurrentDirectory.Handle = DIRECTORY;
        DirectoryOpen = DevicesStarting = TRUE;
        Flags = VOL_DIRTY | VOL_FULL_CHKDSK;
        Locked = FALSE;
        Restarts = Dismounts = Unlocks = 0;
        Fixing = TRUE;

        HOST_CHECK(NtfsChkdsk(&Drive, Output, TRUE, FALSE, TRUE, FALSE, NULL, NULL, NULL, NULL, &Exit));
        HOST_CHECK_MSG(Restarts == Restart, "%s: %u restarts", Case->Name, Restarts);
        HOST_CHECK_MSG(Dismounts == !Case->System, "%s: %u dismounts", Case->Name, Dismounts);
        HOST_CHECK_MSG(Flags == Case->FlagsLeft, "%s: the volume flags are 0x%04x", Case->Name, Flags);
        HOST_CHECK_MSG(Unlocks == 1 && !Locked && !VolumeOpen && !LibraryOpen, "%s: the volume stays open", Case->Name);
        HOST_CHECK(DirectoryOpen == !Case->System && DevicesStarting == !Case->System);
        HOST_CHECK((Parameters.CurrentDirectory.Handle != NULL) == DirectoryOpen);
        HOST_CHECK((Exit == 0) == (Case->ErrorsLeft == 0));
    }

    /* autochk asks this before it repairs: problems a repair left behind must not start another one at each boot */
    for (Index = 0; Index < 2; Index++)
    {
        ULONG Exit = ~0U;

        Case = &Cases[0];
        Parameters.CurrentDirectory.Handle = DIRECTORY;
        DirectoryOpen = DevicesStarting = TRUE;
        Flags = Index ? VOL_DIRTY : VOL_DIRTY | VOL_ONLINE_SCAN;
        Unlocks = 0;
        Fixing = FALSE;
        HOST_CHECK(NtfsChkdsk(&Drive, Output, FALSE, FALSE, TRUE, FALSE, NULL, NULL, NULL, NULL, &Exit));
        HOST_CHECK_MSG((Exit == 0) == (Index == 0), "flags 0x%04x: exit 0x%08x", Flags, Exit);
        HOST_CHECK(Unlocks == 1 && !Locked && !VolumeOpen && !LibraryOpen);
    }
    return HOST_CHECK_DONE();
}
