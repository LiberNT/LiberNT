/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Symbolic link objects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

POBJECT_TYPE ObpSymbolicLinkObjectType = NULL;

/* Observed on Windows 11: the longest path, in bytes, a symbolic link may turn into */
#define OBP_MAX_REPARSE_PATH 0xFFF0

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * A name of the shape "C:" in a DOS devices directory is a drive letter, and
 * the index it stands for is kept one higher so that zero means "not a drive".
 */
static
ULONG
ObpDriveIndexFromName(
    _In_ PUNICODE_STRING Name)
{
    WCHAR Letter;

    if (Name->Length != 2 * sizeof(WCHAR)) return 0;
    if (Name->Buffer[1] != L':') return 0;

    Letter = RtlUpcaseUnicodeChar(Name->Buffer[0]);
    if (Letter < L'A' || Letter > L'Z') return 0;

    return (ULONG)(Letter - L'A') + 1;
}

/* Reads back what kind of medium a drive letter's target turned out to be. */
static
UCHAR
ObpDriveTypeOfDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    switch (DeviceObject->DeviceType)
    {
        case FILE_DEVICE_CD_ROM:
        case FILE_DEVICE_CD_ROM_FILE_SYSTEM:
            return DOSDEVICE_DRIVE_CDROM;

        case FILE_DEVICE_NETWORK:
        case FILE_DEVICE_NETWORK_FILE_SYSTEM:
            return DOSDEVICE_DRIVE_REMOTE;

        case FILE_DEVICE_VIRTUAL_DISK:
            return DOSDEVICE_DRIVE_RAMDISK;

        case FILE_DEVICE_DISK:
        case FILE_DEVICE_DISK_FILE_SYSTEM:
        case FILE_DEVICE_FILE_SYSTEM:
            if (DeviceObject->Characteristics & FILE_REMOVABLE_MEDIA)
                return DOSDEVICE_DRIVE_REMOVABLE;

            return DOSDEVICE_DRIVE_FIXED;

        default:
            return DOSDEVICE_DRIVE_UNKNOWN;
    }
}

/* The device a link target names, referenced for the caller, or nothing when the target names no device. */
static
PDEVICE_OBJECT
ObpReferenceTargetDevice(
    _In_ PUNICODE_STRING Target)
{
    PDEVICE_OBJECT DeviceObject = NULL;
    NTSTATUS Status;
    PVOID Object;

    UNICODE_STRING Parent = *Target;
    UNICODE_STRING Leaf;
    POBJECT_DIRECTORY Directory;
    OBP_LOOKUP_CONTEXT Context;
    USHORT Index;

    if (Parent.Length <= sizeof(WCHAR)) return NULL;

    /* Split the target into the directory that holds it and its own name */
    for (Index = Parent.Length / sizeof(WCHAR); Index > 0; Index--)
    {
        if (Parent.Buffer[Index - 1] == OBJ_NAME_PATH_SEPARATOR) break;
    }

    if (Index <= 1) return NULL;

    Leaf.Buffer = &Parent.Buffer[Index];
    Leaf.Length = Parent.Length - (Index * sizeof(WCHAR));
    Leaf.MaximumLength = Leaf.Length;
    if (Leaf.Length == 0) return NULL;

    Parent.Length = (Index - 1) * sizeof(WCHAR);
    Parent.MaximumLength = Parent.Length;

    Status = ObReferenceObjectByName(&Parent,
                                     OBJ_CASE_INSENSITIVE,
                                     NULL,
                                     0,
                                     ObpDirectoryObjectType,
                                     KernelMode,
                                     NULL,
                                     (PVOID *)&Directory);
    if (!NT_SUCCESS(Status)) return NULL;

    ObpInitializeLookupContext(&Context);
    Object = ObpLookupEntryDirectory(Directory, &Leaf, OBJ_CASE_INSENSITIVE,
                                     FALSE, &Context);
    if (Object != NULL &&
        ObpGetObjectTypeFromHeader(OBJECT_TO_OBJECT_HEADER(Object)) ==
        IoDeviceObjectType)
    {
        DeviceObject = Object;
        ObReferenceObject(DeviceObject);
    }

    ObpReleaseLookupContext(&Context);
    ObDereferenceObject(Directory);

    return DeviceObject;
}

/*
 * Works out what a drive letter points at. Until the target resolves, the
 * letter is published as still to be worked out rather than as nothing.
 */
static
UCHAR
ObpResolveDriveType(
    _In_ POBJECT_SYMBOLIC_LINK SymbolicLink)
{
    PDEVICE_OBJECT DeviceObject = ObpReferenceTargetDevice(&SymbolicLink->LinkTarget);
    UCHAR DriveType;

    if (DeviceObject == NULL) return DOSDEVICE_DRIVE_CALCULATE;

    DriveType = ObpDriveTypeOfDevice(DeviceObject);
    ObDereferenceObject(DeviceObject);

    return DriveType;
}

/* Publishes a drive letter in the device map of the directory holding it. */
/* How many device maps other than the system one define each drive letter; ObpDeviceMapLock guards it */
static ULONG ObpLocalDriveCount[26];

NTSTATUS
NTAPI
ObIsDosDeviceLocallyMapped(
    _In_ ULONG DriveIndex,
    _Out_ PBOOLEAN LocallyMapped)
{
    PAGED_CODE();

    if (DriveIndex - 1 >= RTL_NUMBER_OF(ObpLocalDriveCount))
        return STATUS_INVALID_PARAMETER;

    KeAcquireGuardedMutex(&ObpDeviceMapLock);
    *LocallyMapped = (BOOLEAN)(ObpLocalDriveCount[DriveIndex - 1] != 0);
    KeReleaseGuardedMutex(&ObpDeviceMapLock);

    return STATUS_SUCCESS;
}

VOID
NTAPI
ObpForgetDriveLetters(
    _In_ PDEVICE_MAP DeviceMap)
{
    ULONG Index;

    ASSERT(ObpDeviceMapLock.Owner == KeGetCurrentThread());
    ASSERT(DeviceMap != ObSystemDeviceMap);

    for (Index = 0; Index < RTL_NUMBER_OF(ObpLocalDriveCount); Index++)
    {
        if (!(DeviceMap->DriveMap & (1u << Index))) continue;

        ASSERT(ObpLocalDriveCount[Index] != 0);
        ObpLocalDriveCount[Index]--;
    }
}

VOID
NTAPI
ObpCreateSymbolicLinkName(
    _In_ POBJECT_SYMBOLIC_LINK SymbolicLink)
{
    POBJECT_HEADER Header = OBJECT_TO_OBJECT_HEADER(SymbolicLink);
    POBJECT_HEADER_NAME_INFO NameInfo;
    OBP_LOOKUP_CONTEXT Context;
    PVOID DriveObject = NULL;
    PDEVICE_MAP DeviceMap;
    BOOLEAN Named;
    UCHAR DriveType;
    ULONG Index;

    NameInfo = ObpReferenceNameInfo(Header);
    if (NameInfo == NULL) return;

    if (NameInfo->Directory == NULL)
    {
        ObpDereferenceNameInfo(NameInfo);
        return;
    }

    Index = ObpDriveIndexFromName(&NameInfo->Name);

    if (Index != 0 && ReadPointerNoFence((PVOID *)&NameInfo->Directory->DeviceMap) != NULL)
    {
        /* Resolving the target goes through device maps itself, so it is done before the map lock is taken */
        DriveType = ObpResolveDriveType(SymbolicLink);

        KeAcquireGuardedMutex(&ObpDeviceMapLock);

        /* A link already taken out of its directory had its letter withdrawn, so it is not published */
        ObpInitializeLookupContext(&Context);
        Named = (ObpLookupEntryDirectory(NameInfo->Directory,
                                         &NameInfo->Name,
                                         0,
                                         FALSE,
                                         &Context) == SymbolicLink);
        ObpReleaseLookupContext(&Context);

        DeviceMap = NameInfo->Directory->DeviceMap;
        if (Named && DeviceMap != NULL)
        {
            /* A device that the map keeps for the letter is of the link that had it before */
            DriveObject = ObFastReplaceObject(&DeviceMap->DriveObject[Index - 1], NULL);
            SymbolicLink->DosDeviceDriveIndex = Index;
            DeviceMap->DriveType[Index - 1] = DriveType;
            if (DeviceMap != ObSystemDeviceMap && !(DeviceMap->DriveMap & (1u << (Index - 1))))
                ObpLocalDriveCount[Index - 1]++;
            DeviceMap->DriveMap |= 1u << (Index - 1);
        }

        KeReleaseGuardedMutex(&ObpDeviceMapLock);
        if (DriveObject != NULL) ObDereferenceObject(DriveObject);
    }

    ObpDereferenceNameInfo(NameInfo);
}

static
BOOLEAN
ObpIsDriveLetterReplaced(
    _In_ POBJECT_HEADER_NAME_INFO NameInfo,
    _In_ POBJECT_SYMBOLIC_LINK SymbolicLink,
    _In_ ULONG Index)
{
    OBP_LOOKUP_CONTEXT Context;
    PVOID Object;
    BOOLEAN Replaced;

    ObpInitializeLookupContext(&Context);
    Object = ObpLookupEntryDirectory(NameInfo->Directory,
                                     &NameInfo->Name,
                                     OBJ_CASE_INSENSITIVE,
                                     FALSE,
                                     &Context);
    Replaced = Object != NULL && Object != SymbolicLink &&
               ObpGetObjectTypeFromHeader(OBJECT_TO_OBJECT_HEADER(Object)) == ObpSymbolicLinkObjectType &&
               ((POBJECT_SYMBOLIC_LINK)Object)->DosDeviceDriveIndex == Index;
    ObpReleaseLookupContext(&Context);

    return Replaced;
}

/*
 * Keeps the device behind a drive letter in the device map, so that a path
 * below the letter goes to the device without being built anew.
 */
VOID
NTAPI
ObpKeepDriveObject(
    _In_ POBJECT_SYMBOLIC_LINK SymbolicLink)
{
    UNICODE_STRING Target = SymbolicLink->LinkTarget;
    POBJECT_HEADER_NAME_INFO NameInfo;
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_MAP DeviceMap;
    PVOID Previous;
    ULONG Index;

    PAGED_CODE();

    if (Target.Length != 0 &&
        Target.Buffer[Target.Length / sizeof(WCHAR) - 1] == OBJ_NAME_PATH_SEPARATOR)
    {
        Target.Length -= sizeof(WCHAR);
    }

    DeviceObject = ObpReferenceTargetDevice(&Target);
    if (DeviceObject == NULL) return;

    NameInfo = ObpReferenceNameInfo(OBJECT_TO_OBJECT_HEADER(SymbolicLink));
    if (NameInfo != NULL)
    {
        KeAcquireGuardedMutex(&ObpDeviceMapLock);

        DeviceMap = (NameInfo->Directory != NULL) ? NameInfo->Directory->DeviceMap : NULL;
        Index = SymbolicLink->DosDeviceDriveIndex;
        ASSERT(Index <= RTL_NUMBER_OF(DeviceMap->DriveObject));

        /* A link whose name is already gone has no letter left. The map may also be a new one without the
         * letter, or another link of the same name may have published it */
        if (Index != 0 && DeviceMap != NULL && (DeviceMap->DriveMap & (1u << (Index - 1))) &&
            !ObpIsDriveLetterReplaced(NameInfo, SymbolicLink, Index))
        {
            ASSERT(DeviceMap->DriveMap & (1u << (Index - 1)));

            /* The map takes over the reference on the device */
            Previous = ObFastReplaceObject(&DeviceMap->DriveObject[Index - 1], DeviceObject);
            DeviceObject = Previous;
        }

        KeReleaseGuardedMutex(&ObpDeviceMapLock);
        ObpDereferenceNameInfo(NameInfo);
    }

    if (DeviceObject != NULL) ObDereferenceObject(DeviceObject);
}

VOID
NTAPI
ObpDeleteSymbolicLinkName(
    _In_ POBJECT_SYMBOLIC_LINK SymbolicLink)
{
    POBJECT_HEADER Header = OBJECT_TO_OBJECT_HEADER(SymbolicLink);
    POBJECT_HEADER_NAME_INFO NameInfo;
    PVOID DriveObject = NULL;
    PDEVICE_MAP DeviceMap;
    ULONG Index;

    NameInfo = ObpReferenceNameInfo(Header);
    if (NameInfo == NULL) return;

    /* Read under the lock a late publish takes, so the two cannot miss each other */
    KeAcquireGuardedMutex(&ObpDeviceMapLock);

    DeviceMap = (NameInfo->Directory != NULL) ?
                NameInfo->Directory->DeviceMap : NULL;

    Index = SymbolicLink->DosDeviceDriveIndex;
    if (Index != 0 && DeviceMap != NULL && (DeviceMap->DriveMap & (1u << (Index - 1))) &&
        !ObpIsDriveLetterReplaced(NameInfo, SymbolicLink, Index))
    {
        DriveObject = ObFastReplaceObject(&DeviceMap->DriveObject[Index - 1], NULL);
        DeviceMap->DriveType[Index - 1] = DOSDEVICE_DRIVE_UNKNOWN;
        DeviceMap->DriveMap &= ~(1u << (Index - 1));
        if (DeviceMap != ObSystemDeviceMap)
        {
            ASSERT(ObpLocalDriveCount[Index - 1] != 0);
            ObpLocalDriveCount[Index - 1]--;
        }
    }

    SymbolicLink->DosDeviceDriveIndex = 0;

    KeReleaseGuardedMutex(&ObpDeviceMapLock);

    if (DriveObject != NULL) ObDereferenceObject(DriveObject);
    ObpDereferenceNameInfo(NameInfo);
}

/* OBJECT TYPE METHODS ********************************************************/

VOID
NTAPI
ObpDeleteSymbolicLink(
    _In_ PVOID ObjectBody)
{
    POBJECT_SYMBOLIC_LINK SymbolicLink = ObjectBody;
    if (SymbolicLink->LinkTargetObject != NULL)
    {
        ObDereferenceObject(SymbolicLink->LinkTargetObject);
        SymbolicLink->LinkTargetObject = NULL;
    }

    if (SymbolicLink->LinkTarget.Buffer != NULL)
    {
        ExFreePoolWithTag(SymbolicLink->LinkTarget.Buffer, TAG_SYMLINK_TARGET);
        RtlInitEmptyUnicodeString(&SymbolicLink->LinkTarget, NULL, 0);
    }
}

/*
 * Resolving a link means handing the lookup a whole new path: the target with
 * whatever of the original path was left over appended to it.
 */
static
NTSTATUS
ObpBuildReparsePath(
    _In_ PUNICODE_STRING Target,
    _In_ PUNICODE_STRING Remaining,
    _Inout_ PUNICODE_STRING FullPath)
{
    UNICODE_STRING Rest = *Remaining;
    ULONG Length, Maximum;
    PWCHAR Buffer;

    /* A target that ends on a separator already supplies the one the rest of the path starts with */
    if (Target->Length != 0 && Rest.Length != 0 &&
        Target->Buffer[Target->Length / sizeof(WCHAR) - 1] == OBJ_NAME_PATH_SEPARATOR &&
        Rest.Buffer[0] == OBJ_NAME_PATH_SEPARATOR)
    {
        Rest.Buffer++;
        Rest.Length -= sizeof(WCHAR);
    }

    /* What is left of the path still carries its own separator */
    Length = Target->Length + Rest.Length;

    if (Length > OBP_MAX_REPARSE_PATH) return STATUS_NAME_TOO_LONG;

    /* The name buffer is freed by its length, so a replacement must never come
     * out exactly the size the lookaside hands out */
    Maximum = Length + sizeof(UNICODE_NULL);
    if (Maximum == OBP_NAME_LOOKASIDE_MAX_SIZE)
        Maximum += sizeof(UNICODE_NULL);

    Buffer = ExAllocatePoolWithTag(PagedPool, Maximum, OB_NAME_TAG);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(Buffer, Target->Buffer, Target->Length);
    if (Rest.Length != 0)
    {
        RtlCopyMemory(&Buffer[Target->Length / sizeof(WCHAR)],
                      Rest.Buffer,
                      Rest.Length);
    }

    Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;

    ObpFreeObjectNameBuffer(FullPath);

    FullPath->Buffer = Buffer;
    FullPath->Length = (USHORT)Length;
    FullPath->MaximumLength = (USHORT)Maximum;

    Remaining->Buffer = NULL;
    Remaining->Length = 0;
    Remaining->MaximumLength = 0;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ObpParseSymbolicLink(
    _In_ PVOID ParsedObject,
    _In_ PVOID ObjectType,
    _Inout_ PACCESS_STATE AccessState,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ ULONG Attributes,
    _Inout_ PUNICODE_STRING FullPath,
    _Inout_ PUNICODE_STRING RemainingName,
    _Inout_opt_ PVOID Context,
    _In_opt_ PSECURITY_QUALITY_OF_SERVICE SecurityQos,
    _Out_ PVOID *NextObject)
{
    POBJECT_SYMBOLIC_LINK SymbolicLink = ParsedObject;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(AccessState);
    UNREFERENCED_PARAMETER(AccessMode);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(SecurityQos);

    PAGED_CODE();

    *NextObject = NULL;

    /* A caller after the link itself, rather than after what it points at,
     * is at the end of the path and says so by type or by attribute */
    if (RemainingName->Length == 0 &&
        (ObjectType == ObpSymbolicLinkObjectType ||
         (Attributes & OBJ_OPENLINK)))
    {
        *NextObject = ParsedObject;
        return STATUS_SUCCESS;
    }

    /* A link that already knows its target object short-circuits the walk */
    if (SymbolicLink->LinkTargetObject != NULL &&
        SymbolicLink->LinkTargetRemaining.Length == 0 &&
        RemainingName->Length == 0)
    {
        ObReferenceObject(SymbolicLink->LinkTargetObject);
        *NextObject = SymbolicLink->LinkTargetObject;
        return STATUS_REPARSE_OBJECT;
    }

    Status = ObpBuildReparsePath(&SymbolicLink->LinkTarget,
                                 RemainingName,
                                 FullPath);
    if (!NT_SUCCESS(Status)) return Status;

    return STATUS_REPARSE;
}

NTSTATUS
NTAPI
ObpParseSymbolicLinkEx(
    _In_ PVOID ParsedObject,
    _In_ PVOID ObjectType,
    _Inout_ PACCESS_STATE AccessState,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ ULONG Attributes,
    _Inout_ PUNICODE_STRING FullPath,
    _Inout_ PUNICODE_STRING RemainingName,
    _Inout_opt_ PVOID Context,
    _In_opt_ PSECURITY_QUALITY_OF_SERVICE SecurityQos,
    _In_ POB_EXTENDED_PARSE_PARAMETERS ExtendedParameters,
    _Out_ PVOID *NextObject)
{
    UNREFERENCED_PARAMETER(ExtendedParameters);
    return ObpParseSymbolicLink(ParsedObject, ObjectType, AccessState,
                                AccessMode, Attributes, FullPath, RemainingName,
                                Context, SecurityQos, NextObject);
}

/* SYSTEM CALLS ***************************************************************/

NTSTATUS
NTAPI
NtCreateSymbolicLinkObject(
    _Out_ PHANDLE LinkHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ PUNICODE_STRING LinkTarget)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    POBJECT_SYMBOLIC_LINK SymbolicLink;
    UNICODE_STRING Captured;
    USHORT Stored;
    NTSTATUS Status;
    HANDLE Handle;
    PWCHAR Buffer;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        /* Unlike other objects, a link cannot be created without attributes from user mode */
        if (ObjectAttributes == NULL) return STATUS_ACCESS_VIOLATION;

        _SEH2_TRY
        {
            ProbeForWriteHandle(LinkHandle);
            Captured = ProbeForReadUnicodeString(LinkTarget);
            if (Captured.Length != 0)
                ProbeForRead(Captured.Buffer, Captured.Length, sizeof(WCHAR));
            if (Captured.MaximumLength > Captured.Length + sizeof(UNICODE_NULL))
                ProbeForRead(Captured.Buffer, Captured.MaximumLength, sizeof(WCHAR));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        Captured = *LinkTarget;
    }

    /* The target is judged before the name, so a malformed one fails whatever the name */
    if (Captured.Length > Captured.MaximumLength || Captured.MaximumLength == 0)
        return STATUS_INVALID_PARAMETER;

    /* An empty target names the namespace root, which is how GLOBALROOT works */
    if (Captured.Length > MAXUSHORT - sizeof(UNICODE_NULL))
        return STATUS_NAME_TOO_LONG;

    /* The link keeps a copy of its target, terminated only when the caller's
     * own buffer had the room for a terminator */
    Stored = (Captured.MaximumLength >= Captured.Length + sizeof(UNICODE_NULL)) ?
             Captured.Length + sizeof(UNICODE_NULL) : Captured.Length;

    /* Strings after the first terminator are kept too: DefineDosDevice stacks earlier targets there */
    if (Captured.MaximumLength > Stored)
        Stored = Captured.MaximumLength & ~(sizeof(WCHAR) - 1);

    Buffer = ExAllocatePoolWithTag(PagedPool,
                                   max(Stored, Captured.Length + sizeof(UNICODE_NULL)),
                                   TAG_SYMLINK_TARGET);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        RtlCopyMemory(Buffer,
                      Captured.Buffer,
                      (Stored > Captured.Length + sizeof(UNICODE_NULL)) ? Stored : Captured.Length);
        Status = STATUS_SUCCESS;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_SYMLINK_TARGET);
        return Status;
    }

    Buffer[Captured.Length / sizeof(WCHAR)] = UNICODE_NULL;

    Status = ObCreateObject(PreviousMode,
                            ObpSymbolicLinkObjectType,
                            ObjectAttributes,
                            PreviousMode,
                            NULL,
                            sizeof(OBJECT_SYMBOLIC_LINK),
                            0,
                            0,
                            (PVOID *)&SymbolicLink);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_SYMLINK_TARGET);
        return Status;
    }

    KeQuerySystemTime(&SymbolicLink->CreationTime);
    SymbolicLink->LinkTarget.Buffer = Buffer;
    SymbolicLink->LinkTarget.Length = Captured.Length;
    SymbolicLink->LinkTarget.MaximumLength = Stored;
    RtlInitEmptyUnicodeString(&SymbolicLink->LinkTargetRemaining, NULL, 0);
    SymbolicLink->LinkTargetObject = NULL;
    SymbolicLink->DosDeviceDriveIndex = 0;

    Status = ObInsertObject(SymbolicLink,
                            NULL,
                            DesiredAccess,
                            0,
                            NULL,
                            &Handle);
    if (!NT_SUCCESS(Status)) return Status;

    _SEH2_TRY
    {
        *LinkHandle = Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtOpenSymbolicLinkObject(
    _Out_ PHANDLE LinkHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    NTSTATUS Status;
    HANDLE Handle;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(LinkHandle);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObOpenObjectByName(ObjectAttributes,
                                ObpSymbolicLinkObjectType,
                                PreviousMode,
                                NULL,
                                DesiredAccess,
                                NULL,
                                &Handle);

    /* The handle is always reported, so a caller that primed its variable
     * sees it cleared rather than left behind */
    _SEH2_TRY
    {
        *LinkHandle = NT_SUCCESS(Status) ? Handle : NULL;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtQuerySymbolicLinkObject(
    _In_ HANDLE LinkHandle,
    _Inout_ PUNICODE_STRING LinkTarget,
    _Out_opt_ PULONG ResultLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    POBJECT_SYMBOLIC_LINK SymbolicLink;
    UNICODE_STRING Captured;
    NTSTATUS Status;
    ULONG Needed, Wanted;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteUnicodeString(LinkTarget);
            Captured = *LinkTarget;
            if (Captured.MaximumLength != 0)
            {
                ProbeForWrite(Captured.Buffer,
                              Captured.MaximumLength,
                              sizeof(WCHAR));
            }

            if (ResultLength != NULL) ProbeForWriteUlong(ResultLength);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        Captured = *LinkTarget;
    }

    Status = ObReferenceObjectByHandle(LinkHandle,
                                       SYMBOLIC_LINK_QUERY,
                                       ObpSymbolicLinkObjectType,
                                       PreviousMode,
                                       (PVOID *)&SymbolicLink,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    /* What the link reports it needs is the copy it keeps, terminator and all */
    Needed = SymbolicLink->LinkTarget.MaximumLength;

    /* Asking for the length as well asks for the whole stored copy, terminator
     * and all; asking only for the string takes the characters on their own */
    Wanted = (ResultLength != NULL) ? Needed : SymbolicLink->LinkTarget.Length;

    _SEH2_TRY
    {
        if (Captured.MaximumLength < Wanted)
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            RtlCopyMemory(Captured.Buffer,
                          SymbolicLink->LinkTarget.Buffer,
                          Wanted);

            LinkTarget->Length = SymbolicLink->LinkTarget.Length;
            Status = STATUS_SUCCESS;
        }

        if (ResultLength != NULL) *ResultLength = Needed;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ObDereferenceObject(SymbolicLink);
    return Status;
}

/* EOF */
