/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DOS device maps
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

#define OBP_DEVICE_MAP_TAG 'mDbO'

ULONG ObpLUIDDeviceMapsDisabled;
ULONG ObpLUIDDeviceMapsEnabled;

/* THE MAP A PROCESS CARRIES **************************************************/

static
VOID
ObpReferenceDeviceMapBy(
    _In_ PDEVICE_MAP DeviceMap,
    _In_ LONG Count)
{
    LONG_PTR Was = InterlockedExchangeAddSizeT(&DeviceMap->ReferenceCount, Count);

    ASSERT(Was > 0);
    ASSERT(Was + Count > 0);
    DBG_UNREFERENCED_LOCAL_VARIABLE(Was);
}

static
PDEVICE_MAP
ObpReferenceProcessDeviceMap(
    _In_ PEPROCESS Process)
{
    EX_FAST_REF OldValue;
    PDEVICE_MAP DeviceMap;
    ULONG Cached;

    OldValue = ExAcquireFastReference(&Process->DeviceMap);
    DeviceMap = ExGetObjectFastReference(OldValue);
    Cached = ExGetCountFastReference(OldValue);

    if (DeviceMap == NULL || Cached > 1) return DeviceMap;

    if (Cached == 1)
    {
        /* That was the last cached one; buy a batch for whoever comes next */
        ObpReferenceDeviceMapBy(DeviceMap, MAX_FAST_REFS);
        if (!ExInsertFastReference(&Process->DeviceMap, DeviceMap))
            ObpReferenceDeviceMapBy(DeviceMap, -(LONG)MAX_FAST_REFS);

        return DeviceMap;
    }

    /* Nothing was cached, so hold the field still and charge one directly */
    PspLockProcessSecurityShared(Process);

    DeviceMap = ExGetObjectFastReference(Process->DeviceMap);
    if (DeviceMap != NULL) ObpReferenceDeviceMapBy(DeviceMap, 1);

    PspUnlockProcessSecurityShared(Process);
    return DeviceMap;
}

/*
 * Takes one reference from the caller and gives back the one the field held,
 * for the caller to release.
 */
static
PDEVICE_MAP
ObpSwapProcessDeviceMap(
    _In_ PEPROCESS Process,
    _In_opt_ PDEVICE_MAP DeviceMap)
{
    EX_FAST_REF OldValue;
    PDEVICE_MAP OldDeviceMap;
    ULONG Cached;

    if (DeviceMap != NULL) ObpReferenceDeviceMapBy(DeviceMap, MAX_FAST_REFS);

    PspLockProcessSecurityExclusive(Process);
    OldValue = ExSwapFastReference(&Process->DeviceMap, DeviceMap);
    PspUnlockProcessSecurityExclusive(Process);

    OldDeviceMap = ExGetObjectFastReference(OldValue);
    Cached = ExGetCountFastReference(OldValue);

    /* Give back the references nobody took out of the field */
    if (OldDeviceMap != NULL && Cached != 0)
        ObpReferenceDeviceMapBy(OldDeviceMap, -(LONG)Cached);

    return OldDeviceMap;
}

/* ATTACHING A MAP TO A DIRECTORY *********************************************/

/*
 * Gives the directory a map, or finds the one it already carries, and hands
 * the caller one reference on it.
 */
static
NTSTATUS
ObpAttachMapToDirectory(
    _In_ HANDLE DirectoryHandle,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ BOOLEAN BecomeSystemMap,
    _In_ BOOLEAN AlwaysPermanent,
    _Outptr_ PDEVICE_MAP *Map)
{
    POBJECT_DIRECTORY Directory, GlobalDirectory;
    PDEVICE_MAP Fresh, Chosen;
    BOOLEAN Permanent;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(DirectoryHandle,
                                       DIRECTORY_TRAVERSE,
                                       ObpDirectoryObjectType,
                                       AccessMode,
                                       (PVOID *)&Directory,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    Fresh = ExAllocatePoolWithTag(PagedPool, sizeof(*Fresh), OBP_DEVICE_MAP_TAG);
    if (Fresh == NULL)
    {
        ObDereferenceObject(Directory);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(Fresh, sizeof(*Fresh));
    Fresh->ReferenceCount = 1;
    Fresh->DosDevicesDirectory = Directory;

    KeAcquireGuardedMutex(&ObpDeviceMapLock);

    Chosen = Directory->DeviceMap;
    if (Chosen == NULL)
    {
        Directory->DeviceMap = Fresh;
        Chosen = Fresh;
        Fresh = NULL;
    }
    else
    {
        ObpReferenceDeviceMapBy(Chosen, 1);
    }

    if (BecomeSystemMap) ObSystemDeviceMap = Chosen;

    GlobalDirectory = (ObSystemDeviceMap != NULL) ?
                      ObSystemDeviceMap->DosDevicesDirectory : NULL;

    /* Everything that is not the system map reaches the global names via it */
    Permanent = AlwaysPermanent;
    if (GlobalDirectory != NULL && GlobalDirectory != Directory)
    {
        Chosen->GlobalDosDevicesDirectory = GlobalDirectory;
        Chosen->GlobalDeviceMap = ObSystemDeviceMap;
        Permanent = TRUE;
    }

    KeReleaseGuardedMutex(&ObpDeviceMapLock);

    /* The map outlives the handle it was set up through, and so must its
     * directory, whose only other anchor is that handle */
    if (Permanent) ObpSetPermanentObject(Directory, TRUE);

    /* The directory already had a map, so the one we built is surplus and the
     * reference the map would have owned goes back */
    if (Fresh != NULL)
    {
        ExFreePoolWithTag(Fresh, OBP_DEVICE_MAP_TAG);
        ObDereferenceObject(Directory);
    }

    *Map = Chosen;
    return STATUS_SUCCESS;
}

/* LUID MAPPED DEVICES ********************************************************/

static
NTSTATUS
ObpSetCurrentProcessDeviceMap(VOID)
{
    PEPROCESS Self = PsGetCurrentProcess();
    LUID SystemLuid = SYSTEM_LUID;
    PDEVICE_MAP Chosen, Previous;
    PACCESS_TOKEN Token;
    NTSTATUS Status;
    LUID LogonId;

    PAGED_CODE();

    Token = PsReferencePrimaryToken(Self);
    if (Token == NULL) return STATUS_NO_TOKEN;

    Status = SeQueryAuthenticationIdToken(Token, &LogonId);
    if (NT_SUCCESS(Status))
    {
        if (RtlEqualLuid(&LogonId, &SystemLuid))
            Chosen = ObSystemDeviceMap;
        else if (!NT_SUCCESS(SeGetTokenDeviceMap(Token, &Chosen)))
            Chosen = NULL;

        if (Chosen == NULL)
        {
            Status = STATUS_OBJECT_PATH_INVALID;
        }
        else
        {
            ObpReferenceDeviceMapBy(Chosen, 1);
            Previous = ObpSwapProcessDeviceMap(Self, Chosen);
            if (Previous != NULL) ObfDereferenceDeviceMap(Previous);
        }
    }

    PsDereferencePrimaryToken(Token);
    return Status;
}

/*
 * While impersonating, the map that applies is the one of the logon session
 * being impersonated, not the one the process was started with.
 */
static
PDEVICE_MAP
ObpImpersonationDeviceMap(VOID)
{
    SECURITY_IMPERSONATION_LEVEL Level;
    BOOLEAN CopyOnOpen, EffectiveOnly;
    LUID SystemLuid = SYSTEM_LUID;
    PDEVICE_MAP Chosen = NULL;
    PACCESS_TOKEN Token;
    LUID LogonId;

    PAGED_CODE();

    if (!PsGetCurrentThread()->ActiveImpersonationInfo) return NULL;

    Token = PsReferenceImpersonationToken(PsGetCurrentThread(),
                                          &CopyOnOpen,
                                          &EffectiveOnly,
                                          &Level);
    if (Token == NULL) return NULL;

    if (NT_SUCCESS(SeQueryAuthenticationIdToken(Token, &LogonId)))
    {
        if (RtlEqualLuid(&LogonId, &SystemLuid))
            Chosen = ObSystemDeviceMap;
        else if (!NT_SUCCESS(SeGetTokenDeviceMap(Token, &Chosen)))
            Chosen = NULL;

        if (Chosen != NULL) ObpReferenceDeviceMapBy(Chosen, 1);
    }

    PsDereferenceImpersonationToken(Token);
    return Chosen;
}

PDEVICE_MAP
NTAPI
ObpReferenceDeviceMap(VOID)
{
    PEPROCESS Self = PsGetCurrentProcess();
    PDEVICE_MAP Chosen;

    if (ObpLUIDDeviceMapsEnabled != 0)
    {
        Chosen = ObpImpersonationDeviceMap();
        if (Chosen != NULL) return Chosen;

        /* Make sure the process carries a map before falling back onto it */
        if (ExGetObjectFastReference(Self->DeviceMap) == NULL &&
            !NT_SUCCESS(ObpSetCurrentProcessDeviceMap()))
        {
            return NULL;
        }
    }

    return ObpReferenceProcessDeviceMap(Self);
}

/* LOGON SESSION DIRECTORIES **************************************************/

static
NTSTATUS
ObpBuildLogonDirectoryDescriptor(
    _Out_ PSECURITY_DESCRIPTOR Descriptor,
    _Outptr_ PACL *Dacl,
    _In_ PSID User,
    _In_ PSID Group)
{
    const ACCESS_MASK Full = DIRECTORY_ALL_ACCESS;
    const UCHAR Inherit = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
    ULONG Size;
    PACL Acl;
    NTSTATUS Status;

    *Dacl = NULL;

    Size = sizeof(ACL) +
           4 * FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) +
           RtlLengthSid(SeLocalSystemSid) +
           RtlLengthSid(SeAliasAdminsSid) +
           RtlLengthSid(User) +
           RtlLengthSid(SeCreatorOwnerSid);

    Acl = ExAllocatePoolWithTag(PagedPool, Size, OBP_DEVICE_MAP_TAG);
    if (Acl == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = RtlCreateAcl(Acl, Size, ACL_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAceEx(Acl, ACL_REVISION, Inherit, Full, SeLocalSystemSid);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAceEx(Acl, ACL_REVISION, Inherit, Full, SeAliasAdminsSid);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAceEx(Acl, ACL_REVISION, 0, Full, User);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAceEx(Acl, ACL_REVISION, Inherit | INHERIT_ONLY_ACE,
                                          GENERIC_ALL, SeCreatorOwnerSid);
    if (NT_SUCCESS(Status))
        Status = RtlCreateSecurityDescriptor(Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlSetDaclSecurityDescriptor(Descriptor, TRUE, Acl, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetOwnerSecurityDescriptor(Descriptor, User, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetGroupSecurityDescriptor(Descriptor, Group, FALSE);

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Acl, OBP_DEVICE_MAP_TAG);
        return Status;
    }

    *Dacl = Acl;
    return STATUS_SUCCESS;
}

static
NTSTATUS
ObpOpenLogonDirectoryParent(
    _Out_ PHANDLE Parent)
{
    UCHAR AclBuffer[sizeof(ACL) + FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + SECURITY_MAX_SID_SIZE];
    PACL Acl = (PACL)AclBuffer;
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;
    HANDLE Session;
    NTSTATUS Status;

    *Parent = NULL;

    RtlInitUnicodeString(&Name, L"\\Sessions\\0");
    InitializeObjectAttributes(&ObjectAttributes, &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_OPENIF | OBJ_PERMANENT | OBJ_KERNEL_HANDLE,
                               NULL, NULL);
    Status = ZwCreateDirectoryObject(&Session, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;

    Status = RtlCreateAcl(Acl, sizeof(AclBuffer), ACL_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_ALL, SeLocalSystemSid);
    if (NT_SUCCESS(Status))
        Status = RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Acl, FALSE);

    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&Name, L"DosDevices");
        InitializeObjectAttributes(&ObjectAttributes, &Name,
                                   OBJ_CASE_INSENSITIVE | OBJ_OPENIF | OBJ_PERMANENT | OBJ_KERNEL_HANDLE,
                                   Session, &Descriptor);
        Status = ZwCreateDirectoryObject(Parent, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
    }

    ZwClose(Session);
    return Status;
}

NTSTATUS
NTAPI
ObpCreateLogonDeviceMap(
    _In_ PLUID LogonId,
    _In_ PSID User,
    _In_ PSID Group,
    _Outptr_ PDEVICE_MAP *DeviceMap)
{
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name, Target;
    WCHAR Buffer[sizeof("00000000-00000000")];
    HANDLE Parent, Directory, Link;
    PACL Dacl;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(RtlValidSid(User) && RtlValidSid(Group));

    *DeviceMap = NULL;

    Status = RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"%08lx-%08lx",
                                LogonId->HighPart, LogonId->LowPart);
    if (!NT_SUCCESS(Status)) return Status;

    Status = ObpOpenLogonDirectoryParent(&Parent);
    if (!NT_SUCCESS(Status)) return Status;

    Status = ObpBuildLogonDirectoryDescriptor(&Descriptor, &Dacl, User, Group);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Parent);
        return Status;
    }

    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&ObjectAttributes, &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_OPENIF | OBJ_KERNEL_HANDLE,
                               Parent, &Descriptor);
    Status = ZwCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
    ExFreePoolWithTag(Dacl, OBP_DEVICE_MAP_TAG);
    ZwClose(Parent);
    if (!NT_SUCCESS(Status)) return Status;

    RtlInitUnicodeString(&Name, L"Global");
    RtlInitUnicodeString(&Target, L"\\GLOBAL??");
    InitializeObjectAttributes(&ObjectAttributes, &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_OPENIF | OBJ_PERMANENT | OBJ_KERNEL_HANDLE,
                               Directory, NULL);
    Status = ZwCreateSymbolicLinkObject(&Link, SYMBOLIC_LINK_ALL_ACCESS, &ObjectAttributes, &Target);
    if (NT_SUCCESS(Status))
    {
        ZwClose(Link);
        Status = ObSetDirectoryDeviceMap(DeviceMap, Directory);
    }

    ZwClose(Directory);
    ASSERT(!NT_SUCCESS(Status) || (*DeviceMap)->GlobalDosDevicesDirectory != NULL);
    return Status;
}

typedef struct _OBP_LINK_NAME
{
    struct _OBP_LINK_NAME *Next;
    UNICODE_STRING Name;
} OBP_LINK_NAME, *POBP_LINK_NAME;

/* The links of a logon session are permanent, so its end has to let them go */
VOID
NTAPI
ObpCleanupLogonDeviceMap(
    _In_ PDEVICE_MAP DeviceMap)
{
    static const UNICODE_STRING LinkType = RTL_CONSTANT_STRING(L"SymbolicLink");
    OBJECT_ATTRIBUTES ObjectAttributes;
    POBJECT_DIRECTORY_INFORMATION Info;
    POBP_LINK_NAME Names = NULL, Entry;
    BOOLEAN Restart = TRUE;
    HANDLE Directory, Link;
    ULONG Context = 0;
    PVOID Buffer;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DeviceMap != ObSystemDeviceMap);

    Status = ObOpenObjectByPointer(DeviceMap->DosDevicesDirectory,
                                   OBJ_KERNEL_HANDLE,
                                   NULL,
                                   DIRECTORY_QUERY,
                                   ObpDirectoryObjectType,
                                   KernelMode,
                                   &Directory);
    if (!NT_SUCCESS(Status)) return;

    Buffer = ExAllocatePoolWithTag(PagedPool, PAGE_SIZE, OBP_DEVICE_MAP_TAG);
    if (Buffer == NULL)
    {
        ZwClose(Directory);
        return;
    }

    Info = Buffer;
    while (NT_SUCCESS(ZwQueryDirectoryObject(Directory, Buffer, PAGE_SIZE, TRUE, Restart, &Context, NULL)))
    {
        Restart = FALSE;
        if (!RtlEqualUnicodeString(&Info->TypeName, &LinkType, TRUE)) continue;

        Entry = ExAllocatePoolWithTag(PagedPool, sizeof(*Entry) + Info->Name.Length, OBP_DEVICE_MAP_TAG);
        if (Entry == NULL) break;

        Entry->Name.Buffer = (PWCHAR)(Entry + 1);
        Entry->Name.Length = Info->Name.Length;
        Entry->Name.MaximumLength = Info->Name.Length;
        RtlCopyMemory(Entry->Name.Buffer, Info->Name.Buffer, Info->Name.Length);
        Entry->Next = Names;
        Names = Entry;
    }

    ExFreePoolWithTag(Buffer, OBP_DEVICE_MAP_TAG);

    while (Names != NULL)
    {
        Entry = Names;
        Names = Entry->Next;

        InitializeObjectAttributes(&ObjectAttributes, &Entry->Name,
                                   OBJ_CASE_INSENSITIVE | OBJ_OPENLINK | OBJ_KERNEL_HANDLE,
                                   Directory, NULL);
        if (NT_SUCCESS(ZwOpenSymbolicLinkObject(&Link, DELETE, &ObjectAttributes)))
        {
            ZwMakeTemporaryObject(Link);
            ZwClose(Link);
        }

        ExFreePoolWithTag(Entry, OBP_DEVICE_MAP_TAG);
    }

    ZwClose(Directory);
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
ObSetDeviceMap(
    _In_opt_ PEPROCESS Process,
    _In_ HANDLE DirectoryHandle)
{
    PDEVICE_MAP Map, Previous;
    NTSTATUS Status;

    /* Without a process this establishes the system map on the current one */
    Status = ObpAttachMapToDirectory(DirectoryHandle,
                                     KeGetPreviousMode(),
                                     (Process == NULL),
                                     FALSE,
                                     &Map);
    if (!NT_SUCCESS(Status)) return Status;

    Previous = ObpSwapProcessDeviceMap((Process != NULL) ? Process :
                                       PsGetCurrentProcess(), Map);
    if (Previous != NULL) ObfDereferenceDeviceMap(Previous);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ObSetDirectoryDeviceMap(
    _Outptr_ PDEVICE_MAP *DeviceMap,
    _In_ HANDLE DirectoryHandle)
{
    return ObpAttachMapToDirectory(DirectoryHandle, KernelMode, FALSE, TRUE,
                                   DeviceMap);
}

VOID
NTAPI
ObDereferenceDeviceMap(
    _In_ PEPROCESS Process)
{
    PDEVICE_MAP Previous = ObpSwapProcessDeviceMap(Process, NULL);

    if (Previous != NULL) ObfDereferenceDeviceMap(Previous);
}

VOID
FASTCALL
ObfDereferenceDeviceMap(
    _In_ PDEVICE_MAP DeviceMap)
{
    POBJECT_DIRECTORY Directory;
    LONG_PTR Seen = *(volatile LONG_PTR *)&DeviceMap->ReferenceCount;
    LONG_PTR Was;
    PVOID DriveObject;
    ULONG Index;

    /* Anything but the last reference is given back without the lock, so a map
     * can only ever reach zero with the lock held */
    while (Seen > 1)
    {
        Was = InterlockedCompareExchangeSizeT(&DeviceMap->ReferenceCount,
                                              Seen - 1,
                                              Seen);
        if (Was == Seen) return;
        Seen = Was;
    }

    KeAcquireGuardedMutex(&ObpDeviceMapLock);

    Was = InterlockedDecrementSizeT(&DeviceMap->ReferenceCount);
    ASSERT(Was >= 0);
    if (Was != 0)
    {
        KeReleaseGuardedMutex(&ObpDeviceMapLock);
        return;
    }

    Directory = DeviceMap->DosDevicesDirectory;
    Directory->DeviceMap = NULL;
    ObpForgetDriveLetters(DeviceMap);

    KeReleaseGuardedMutex(&ObpDeviceMapLock);

    for (Index = 0; Index < RTL_NUMBER_OF(DeviceMap->DriveObject); Index++)
    {
        DriveObject = ObFastReplaceObject(&DeviceMap->DriveObject[Index], NULL);
        if (DriveObject != NULL) ObDereferenceObject(DriveObject);
    }

    /* The directory was kept alive for the map's sake and can go with it */
    ObMakeTemporaryObject(Directory);
    ObDereferenceObject(Directory);
    ExFreePoolWithTag(DeviceMap, OBP_DEVICE_MAP_TAG);
}

VOID
NTAPI
ObInheritDeviceMap(
    _In_opt_ PEPROCESS Parent,
    _In_ PEPROCESS Process)
{
    PDEVICE_MAP Inherited, Previous;

    /* With a map per logon session a process finds its own through its token */
    if (Parent != NULL && ObpLUIDDeviceMapsEnabled != 0) return;

    if (Parent != NULL)
    {
        Inherited = ObpReferenceProcessDeviceMap(Parent);
    }
    else
    {
        Inherited = ObSystemDeviceMap;
        if (Inherited != NULL) ObpReferenceDeviceMapBy(Inherited, 1);
    }

    if (Inherited == NULL) return;

    Previous = ObpSwapProcessDeviceMap(Process, Inherited);
    if (Previous != NULL) ObfDereferenceDeviceMap(Previous);
}

ULONG
NTAPI
ObIsLUIDDeviceMapsEnabled(VOID)
{
    return ObpLUIDDeviceMapsEnabled;
}

/* Picks the map whose drive letters answer for the named process. */
static
PDEVICE_MAP
ObpMapForQuery(
    _In_opt_ PEPROCESS Process)
{
    if (Process == NULL || Process == PsGetCurrentProcess())
        return ObpReferenceDeviceMap();

    return ObpReferenceProcessDeviceMap(Process);
}

NTSTATUS
NTAPI
ObQueryDeviceMapInformation(
    _In_opt_ PEPROCESS Process,
    _Out_ PPROCESS_DEVICEMAP_INFORMATION DeviceMapInfo,
    _In_ ULONG Flags)
{
    PROCESS_DEVICEMAP_INFORMATION Answer;
    PDEVICE_MAP Chosen, Global;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Merge;
    ULONG Letter;
    ULONG Bit;

    PAGED_CODE();

    if ((Flags & ~PROCESS_LUID_DOSDEVICES_ONLY) != 0)
        return STATUS_INVALID_PARAMETER;

    Merge = ((Flags & PROCESS_LUID_DOSDEVICES_ONLY) == 0);

    Chosen = ObpMapForQuery(Process);
    if (Chosen == NULL) return STATUS_END_OF_FILE;

    Global = NULL;
    if (Chosen->GlobalDosDevicesDirectory != NULL)
        Global = Chosen->GlobalDosDevicesDirectory->DeviceMap;

    Answer.Query.DriveMap = Chosen->DriveMap;

    for (Letter = 0; Letter < RTL_NUMBER_OF(Answer.Query.DriveType); Letter++)
    {
        Bit = 1u << Letter;
        Answer.Query.DriveType[Letter] = Chosen->DriveType[Letter];

        if (!Merge || Global == NULL) continue;
        if ((Answer.Query.DriveMap & Bit) != 0) continue;
        if ((Global->DriveMap & Bit) == 0) continue;

        /* A letter this map does not define is answered from the global one,
         * which never lends out a network or a still undecided drive */
        if (Global->DriveType[Letter] == DOSDEVICE_DRIVE_REMOTE ||
            Global->DriveType[Letter] == DOSDEVICE_DRIVE_CALCULATE)
        {
            continue;
        }

        Answer.Query.DriveType[Letter] = Global->DriveType[Letter];
        Answer.Query.DriveMap |= Bit;
    }

    ObfDereferenceDeviceMap(Chosen);

    _SEH2_TRY
    {
        RtlCopyMemory(&DeviceMapInfo->Query,
                      &Answer.Query,
                      sizeof(Answer.Query));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

/* EOF */
