/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window stations and desktops
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include <ndk/sefuncs.h>
#include <pseh/pseh2.h>

#define NDEBUG
#include <debug.h>

#define W32K_DESKTOP_NAME_MAX (MAX_PATH * sizeof(WCHAR))
#define W32K_DEFAULT_DESKTOP_HEAP 0x300000UL

static const UNICODE_STRING W32kInteractiveName = RTL_CONSTANT_STRING(L"WinSta0");

static GENERIC_MAPPING W32kDesktopMapping =
{
    DESKTOP_ENUMERATE | DESKTOP_READOBJECTS | STANDARD_RIGHTS_READ,
    DESKTOP_CREATEMENU | DESKTOP_CREATEWINDOW | DESKTOP_HOOKCONTROL | DESKTOP_JOURNALPLAYBACK |
        DESKTOP_JOURNALRECORD | DESKTOP_WRITEOBJECTS | STANDARD_RIGHTS_WRITE,
    DESKTOP_SWITCHDESKTOP | STANDARD_RIGHTS_EXECUTE,
    DESKTOP_CREATEMENU | DESKTOP_CREATEWINDOW | DESKTOP_ENUMERATE | DESKTOP_HOOKCONTROL |
        DESKTOP_JOURNALPLAYBACK | DESKTOP_JOURNALRECORD | DESKTOP_READOBJECTS | DESKTOP_SWITCHDESKTOP |
        DESKTOP_WRITEOBJECTS | STANDARD_RIGHTS_REQUIRED
};

static GENERIC_MAPPING W32kWindowStationMapping =
{
    WINSTA_ENUMDESKTOPS | WINSTA_ENUMERATE | WINSTA_READATTRIBUTES | WINSTA_READSCREEN | STANDARD_RIGHTS_READ,
    WINSTA_ACCESSCLIPBOARD | WINSTA_CREATEDESKTOP | WINSTA_WRITEATTRIBUTES | STANDARD_RIGHTS_WRITE,
    WINSTA_ACCESSGLOBALATOMS | WINSTA_EXITWINDOWS | STANDARD_RIGHTS_EXECUTE,
    WINSTA_ALL_ACCESS | STANDARD_RIGHTS_REQUIRED
};

static
NTSTATUS
W32kCheckDesktopAccess(
    _In_ PVOID Desktop,
    _Inout_ PACCESS_STATE AccessState,
    _In_ KPROCESSOR_MODE AccessMode)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BOOLEAN MemoryAllocated;
    ACCESS_MASK Granted = 0;
    NTSTATUS AccessStatus = STATUS_ACCESS_DENIED;
    NTSTATUS Status;
    BOOLEAN Allowed;

    PAGED_CODE();
    ASSERT(AccessState != NULL);

    Status = ObGetObjectSecurity(Desktop, &Descriptor, &MemoryAllocated);
    if (!NT_SUCCESS(Status))
        return Status;

    SeLockSubjectContext(&AccessState->SubjectSecurityContext);
    Allowed = SeAccessCheck(Descriptor, &AccessState->SubjectSecurityContext, TRUE,
                            AccessState->RemainingDesiredAccess, AccessState->PreviouslyGrantedAccess, NULL,
                            &W32kDesktopMapping, AccessMode, &Granted, &AccessStatus);
    SeUnlockSubjectContext(&AccessState->SubjectSecurityContext);
    ObReleaseObjectSecurity(Descriptor, MemoryAllocated);

    if (!Allowed)
        return AccessStatus;

    AccessState->PreviouslyGrantedAccess |= Granted;
    AccessState->RemainingDesiredAccess &= ~(Granted | MAXIMUM_ALLOWED);
    return STATUS_SUCCESS;
}

static
VOID
W32kLastNameComponent(
    _In_ PCUNICODE_STRING Name,
    _Out_ PUNICODE_STRING Component)
{
    USHORT Index;

    ASSERT(Name->Length % sizeof(WCHAR) == 0);
    ASSERT(Name->Length <= Name->MaximumLength);

    *Component = *Name;
    for (Index = Name->Length / sizeof(WCHAR); Index != 0; Index--)
    {
        if (Name->Buffer[Index - 1] == OBJ_NAME_PATH_SEPARATOR)
        {
            Component->Buffer = &Name->Buffer[Index];
            Component->Length = (USHORT)(Name->Length - Index * sizeof(WCHAR));
            Component->MaximumLength = Component->Length;
            return;
        }
    }
}

static
PW32K_DESKTOP
W32kFindDesktopLocked(
    _In_ PW32K_WINSTA WindowStation,
    _In_ PCUNICODE_STRING Name)
{
    PLIST_ENTRY Entry;
    PW32K_DESKTOP Desktop;

    ASSERT(W32kIsUserLocked());

    for (Entry = WindowStation->Desktops.Flink; Entry != &WindowStation->Desktops; Entry = Entry->Flink)
    {
        Desktop = CONTAINING_RECORD(Entry, W32K_DESKTOP, WindowStationLink);
        ASSERT(Desktop->WindowStation == WindowStation);
        if (RtlEqualUnicodeString(&Desktop->Name, Name, TRUE))
            return Desktop;
    }

    return NULL;
}

NTSTATUS
NTAPI
W32kWindowStationOpen(
    _In_ PW32_OBJECT_OPEN_CALLOUT Parameters)
{
    UNREFERENCED_PARAMETER(Parameters);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kWindowStationOkToClose(
    _In_ PW32_OBJECT_OK_TO_CLOSE_CALLOUT Parameters)
{
    PAGED_CODE();

    if (Parameters->Mode == UserMode &&
        Parameters->Process == PsGetCurrentProcess() &&
        Parameters->Handle == PsGetProcessWin32WindowStation(Parameters->Process))
    {
        return STATUS_ACCESS_DENIED;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kWindowStationClose(
    _In_ PW32_OBJECT_CLOSE_CALLOUT Parameters)
{
    UNREFERENCED_PARAMETER(Parameters);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kWindowStationDelete(
    _In_ PW32_OBJECT_DELETE_CALLOUT Parameters)
{
    PW32K_WINSTA WindowStation = Parameters->Object;

    PAGED_CODE();
    ASSERT(WindowStation != NULL);

    W32kEnterUserExclusive();
    ASSERT(IsListEmpty(&WindowStation->Desktops));
    if (W32kSession.InteractiveWindowStation == WindowStation)
        W32kSession.InteractiveWindowStation = NULL;
    if (W32kFullCallbacks.WindowStationDelete != NULL)
        W32kFullCallbacks.WindowStationDelete(WindowStation);
    ASSERT(WindowStation->FullState == NULL);
    W32kLeaveUser();

    if (WindowStation->AtomTable != NULL)
    {
        RtlDestroyAtomTable(WindowStation->AtomTable);
        WindowStation->AtomTable = NULL;
    }
    if (WindowStation->UserSid != NULL)
    {
        ExFreePoolWithTag(WindowStation->UserSid, W32K_TAG_WINSTA_USER);
        WindowStation->UserSid = NULL;
        WindowStation->UserSidLength = 0;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kWindowStationParse(
    _In_ PW32_OBJECT_PARSE_CALLOUT Parameters)
{
    PW32K_WINSTA WindowStation = Parameters->ParseObject;
    PW32K_DESKTOP Desktop;
    UNICODE_STRING Name;
    NTSTATUS Status;
    USHORT Index;

    PAGED_CODE();
    ASSERT(WindowStation != NULL);
    ASSERT(Parameters->Found != NULL);

    *Parameters->Found = NULL;
    Name = *Parameters->RemainingName;

    if (Name.Length >= sizeof(WCHAR) && Name.Buffer[0] == OBJ_NAME_PATH_SEPARATOR)
    {
        Name.Buffer++;
        Name.Length -= sizeof(WCHAR);
        Name.MaximumLength -= sizeof(WCHAR);
    }

    if (Name.Length == 0)
    {
        if (Parameters->ObjectType != NULL && Parameters->ObjectType != ExWindowStationObjectType)
            return STATUS_OBJECT_TYPE_MISMATCH;

        *Parameters->Found = WindowStation;
        return STATUS_SUCCESS;
    }

    for (Index = 0; Index < Name.Length / sizeof(WCHAR); Index++)
    {
        if (Name.Buffer[Index] == OBJ_NAME_PATH_SEPARATOR)
            return STATUS_OBJECT_PATH_NOT_FOUND;
    }

    if (Parameters->ObjectType != NULL && Parameters->ObjectType != ExDesktopObjectType)
        return STATUS_OBJECT_TYPE_MISMATCH;

    W32kEnterUserShared();
    Desktop = W32kFindDesktopLocked(WindowStation, &Name);
    if (Desktop != NULL)
        ObReferenceObject(Desktop);
    W32kLeaveUser();

    if (Desktop == NULL)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    if (Parameters->AccessMode != KernelMode)
    {
        Status = W32kCheckDesktopAccess(Desktop, Parameters->AccessState, Parameters->AccessMode);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Desktop);
            return Status;
        }
    }

    *Parameters->Found = Desktop;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kDesktopOpen(
    _In_ PW32_OBJECT_OPEN_CALLOUT Parameters)
{
    UNREFERENCED_PARAMETER(Parameters);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kDesktopOkToClose(
    _In_ PW32_OBJECT_OK_TO_CLOSE_CALLOUT Parameters)
{
    PW32K_THREAD W32Thread;

    PAGED_CODE();

    if (Parameters->Mode != UserMode || Parameters->Process != PsGetCurrentProcess())
        return STATUS_SUCCESS;

    /* FIXME: only the calling thread's desktop is checked; CloseDesktop also fails for the other threads of the process */
    W32Thread = W32kGetCurrentThread();
    if (W32Thread != NULL && W32Thread->DesktopHandle == Parameters->Handle)
        return STATUS_ACCESS_DENIED;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kDesktopClose(
    _In_ PW32_OBJECT_CLOSE_CALLOUT Parameters)
{
    UNREFERENCED_PARAMETER(Parameters);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kDesktopDelete(
    _In_ PW32_OBJECT_DELETE_CALLOUT Parameters)
{
    PW32K_DESKTOP Desktop = Parameters->Object;
    PW32K_WINSTA WindowStation;

    PAGED_CODE();
    ASSERT(Desktop != NULL);

    W32kEnterUserExclusive();
    ASSERT(W32kSession.InputDesktop != Desktop);
    WindowStation = Desktop->WindowStation;
    if (WindowStation != NULL)
    {
        RemoveEntryList(&Desktop->WindowStationLink);
        Desktop->WindowStation = NULL;
    }
    W32kLeaveUser();

    if (W32kFullCallbacks.DesktopDelete != NULL)
    {
        W32kEnterUserExclusive();
        W32kFullCallbacks.DesktopDelete(Desktop);
        W32kLeaveUser();
    }
    W32kDestroyDesktopHeap(Desktop);
    if (Desktop->Name.Buffer != NULL)
    {
        ExFreePoolWithTag(Desktop->Name.Buffer, W32K_TAG_NAME);
        Desktop->Name.Buffer = NULL;
    }

    if (WindowStation != NULL)
        ObDereferenceObject(WindowStation);

    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kCaptureDescriptor(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Outptr_result_maybenull_ PSECURITY_DESCRIPTOR *Descriptor)
{
    PSECURITY_DESCRIPTOR Supplied = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    *Descriptor = NULL;
    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(ObjectAttributes, sizeof(*ObjectAttributes), sizeof(ULONG));
        Supplied = ObjectAttributes->SecurityDescriptor;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status) || Supplied == NULL)
        return Status;
    return SeCaptureSecurityDescriptor(Supplied, PreviousMode, PagedPool, TRUE, Descriptor);
}

static
NTSTATUS
W32kAssignChildDescriptor(
    _In_ PVOID Parent,
    _In_opt_ PSECURITY_DESCRIPTOR Explicit,
    _In_ BOOLEAN IsContainer,
    _In_ PGENERIC_MAPPING Mapping,
    _Outptr_ PSECURITY_DESCRIPTOR *Descriptor)
{
    SECURITY_SUBJECT_CONTEXT Subject;
    PSECURITY_DESCRIPTOR ParentDescriptor;
    BOOLEAN MemoryAllocated;
    NTSTATUS Status;

    PAGED_CODE();

    *Descriptor = NULL;
    Status = ObGetObjectSecurity(Parent, &ParentDescriptor, &MemoryAllocated);
    if (!NT_SUCCESS(Status))
        return Status;

    SeCaptureSubjectContext(&Subject);
    Status = SeAssignSecurity(ParentDescriptor, Explicit, Descriptor, IsContainer, &Subject, Mapping, PagedPool);
    SeReleaseSubjectContext(&Subject);
    ObReleaseObjectSecurity(ParentDescriptor, MemoryAllocated);
    ASSERT(!NT_SUCCESS(Status) || *Descriptor != NULL);
    return Status;
}

static
BOOLEAN
W32kIsSingleComponent(
    _In_ PCUNICODE_STRING Name)
{
    USHORT Index;

    if (Name->Length == 0)
        return FALSE;
    for (Index = 0; Index < Name->Length / sizeof(WCHAR); Index++)
    {
        if (Name->Buffer[Index] == OBJ_NAME_PATH_SEPARATOR)
            return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
W32kNameIsInDirectory(
    _In_ PVOID Directory,
    _In_ PCUNICODE_STRING Name,
    _Out_ PUNICODE_STRING Component)
{
    POBJECT_NAME_INFORMATION DirectoryName;
    UNICODE_STRING Parent;
    ULONG Length = 0;
    BOOLEAN Inside = FALSE;

    PAGED_CODE();

    RtlZeroMemory(Component, sizeof(*Component));
    W32kLastNameComponent(Name, Component);
    if (Component->Length == 0 || Component->Buffer == Name->Buffer)
        return FALSE;

    Parent.Buffer = Name->Buffer;
    Parent.Length = (USHORT)((Component->Buffer - Name->Buffer - 1) * sizeof(WCHAR));
    Parent.MaximumLength = Parent.Length;

    ObQueryNameString(Directory, NULL, 0, &Length);
    if (Length == 0)
        return FALSE;
    DirectoryName = ExAllocatePoolWithTag(PagedPool, Length, W32K_TAG_NAME);
    if (DirectoryName == NULL)
        return FALSE;
    if (NT_SUCCESS(ObQueryNameString(Directory, DirectoryName, Length, &Length)))
        Inside = RtlEqualUnicodeString(&Parent, &DirectoryName->Name, TRUE);
    ExFreePoolWithTag(DirectoryName, W32K_TAG_NAME);
    return Inside;
}

/* Captures the name of a window station the caller wants in the session's
 * own directory; any other target leaves Component without a buffer. */
static
NTSTATUS
W32kCaptureWindowStationTarget(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PULONG Attributes,
    _Out_ PUNICODE_STRING Component)
{
    UNICODE_STRING Captured;
    UNICODE_STRING Name = { 0 };
    UNICODE_STRING Last;
    PUNICODE_STRING ObjectName = NULL;
    HANDLE Root = NULL;
    PVOID Directory;
    PVOID RootObject;
    BOOLEAN Inside;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    RtlZeroMemory(Component, sizeof(*Component));
    *Attributes = 0;
    if (W32kSession.WindowStationsDirectory == NULL)
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(ObjectAttributes, sizeof(*ObjectAttributes), sizeof(ULONG));
        if (ObjectAttributes->Length != sizeof(*ObjectAttributes))
            _SEH2_YIELD(return STATUS_INVALID_PARAMETER);

        Root = ObjectAttributes->RootDirectory;
        *Attributes = ObjectAttributes->Attributes;
        ObjectName = ObjectAttributes->ObjectName;
        if (ObjectName != NULL)
        {
            if (PreviousMode != KernelMode)
                ProbeForRead(ObjectName, sizeof(*ObjectName), sizeof(ULONG));
            Captured = *ObjectName;
            if (Captured.Length != 0 && Captured.Length % sizeof(WCHAR) == 0 &&
                Captured.Length <= Captured.MaximumLength)
            {
                if (PreviousMode != KernelMode)
                    ProbeForRead(Captured.Buffer, Captured.Length, sizeof(WCHAR));
                Name.Buffer = ExAllocatePoolWithTag(PagedPool, Captured.Length, W32K_TAG_NAME);
                if (Name.Buffer == NULL)
                    _SEH2_YIELD(return STATUS_NO_MEMORY);
                RtlCopyMemory(Name.Buffer, Captured.Buffer, Captured.Length);
                Name.Length = Captured.Length;
                Name.MaximumLength = Captured.Length;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status) || Name.Buffer == NULL)
    {
        if (Name.Buffer != NULL)
            ExFreePoolWithTag(Name.Buffer, W32K_TAG_NAME);
        return Status;
    }

    Status = ObReferenceObjectByHandle(W32kSession.WindowStationsDirectory, 0, NULL, KernelMode, &Directory, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_NAME);
        return Status;
    }

    if (Root != NULL)
    {
        Inside = FALSE;
        if (NT_SUCCESS(ObReferenceObjectByHandle(Root, 0, NULL, PreviousMode, &RootObject, NULL)))
        {
            Inside = (RootObject == Directory) && W32kIsSingleComponent(&Name);
            ObDereferenceObject(RootObject);
        }
        Last = Name;
    }
    else
    {
        Inside = W32kNameIsInDirectory(Directory, &Name, &Last);
    }
    ObDereferenceObject(Directory);

    if (!Inside)
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_NAME);
        return STATUS_SUCCESS;
    }

    ASSERT(Last.Length != 0);
    ASSERT(Last.Buffer >= Name.Buffer);
    ASSERT(Last.Buffer + Last.Length / sizeof(WCHAR) == Name.Buffer + Name.Length / sizeof(WCHAR));
    RtlMoveMemory(Name.Buffer, Last.Buffer, Last.Length);
    Name.Length = Last.Length;
    *Component = Name;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kCreateWindowStationObject(
    _In_ KPROCESSOR_MODE ProbeMode,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE Handle)
{
    PW32K_WINSTA WindowStation;
    POBJECT_NAME_INFORMATION NameInfo;
    UNICODE_STRING Component;
    ULONG Length;
    NTSTATUS InsertStatus;
    NTSTATUS Status;

    PAGED_CODE();

    *Handle = NULL;
    Status = ObCreateObject(ProbeMode, ExWindowStationObjectType, ObjectAttributes, ProbeMode, NULL,
                            sizeof(W32K_WINSTA), 0, 0, (PVOID *)&WindowStation);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(WindowStation, sizeof(*WindowStation));
    WindowStation->SessionId = W32kSession.SessionId;
    InitializeListHead(&WindowStation->Desktops);

    Status = RtlCreateAtomTable(0, (PRTL_ATOM_TABLE *)&WindowStation->AtomTable);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(WindowStation);
        return Status;
    }

    ObReferenceObject(WindowStation);
    InsertStatus = ObInsertObject(WindowStation, NULL, DesiredAccess, 0, NULL, Handle);
    if (!NT_SUCCESS(InsertStatus))
    {
        ObDereferenceObject(WindowStation);
        *Handle = NULL;
        return InsertStatus;
    }

    if (InsertStatus != STATUS_OBJECT_NAME_EXISTS)
    {
        Length = 0;
        ObQueryNameString(WindowStation, NULL, 0, &Length);
        NameInfo = (Length != 0) ? ExAllocatePoolWithTag(PagedPool, Length, W32K_TAG_NAME) : NULL;
        if (NameInfo != NULL)
        {
            Status = ObQueryNameString(WindowStation, NameInfo, Length, &Length);
            if (NT_SUCCESS(Status))
            {
                W32kLastNameComponent(&NameInfo->Name, &Component);
                W32kEnterUserExclusive();
                if (W32kSession.InteractiveWindowStation == NULL &&
                    RtlEqualUnicodeString(&Component, &W32kInteractiveName, TRUE))
                {
                    WindowStation->Flags |= W32K_WINSTA_INTERACTIVE;
                    W32kSession.InteractiveWindowStation = WindowStation;
                }
                W32kLeaveUser();
            }
            ExFreePoolWithTag(NameInfo, W32K_TAG_NAME);
        }
    }

    ObDereferenceObject(WindowStation);
    return InsertStatus;
}

static
NTSTATUS
W32kOpenSessionWindowStation(
    _In_ PUNICODE_STRING Component,
    _In_ ULONG Attributes,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES KernelAttributes;
    HANDLE KernelHandle;
    PVOID WindowStation;
    NTSTATUS Status;

    PAGED_CODE();

    *Handle = NULL;
    InitializeObjectAttributes(&KernelAttributes, Component, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               W32kSession.WindowStationsDirectory, NULL);
    Status = ObOpenObjectByName(&KernelAttributes, ExWindowStationObjectType, KernelMode, NULL, 0, NULL,
                                &KernelHandle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(KernelHandle, 0, ExWindowStationObjectType, KernelMode, &WindowStation, NULL);
    ZwClose(KernelHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObOpenObjectByPointer(WindowStation, Attributes & OBJ_INHERIT, NULL, DesiredAccess,
                                   ExWindowStationObjectType, PreviousMode, Handle);
    ObDereferenceObject(WindowStation);
    return Status;
}

/* The window manager creates the window stations of its own directory, which
 * callers may not create objects in, as containers of the directory. */
static
NTSTATUS
W32kCreateSessionWindowStation(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ ULONG Attributes,
    _In_ PUNICODE_STRING Component,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES KernelAttributes;
    PSECURITY_DESCRIPTOR Captured;
    PSECURITY_DESCRIPTOR Assigned = NULL;
    PVOID Directory;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsSingleComponent(Component));

    *Handle = NULL;
    Status = W32kCaptureDescriptor(ObjectAttributes, PreviousMode, &Captured);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(W32kSession.WindowStationsDirectory, 0, NULL, KernelMode, &Directory, NULL);
    if (NT_SUCCESS(Status))
    {
        Status = W32kAssignChildDescriptor(Directory, Captured, TRUE, &W32kWindowStationMapping, &Assigned);
        ObDereferenceObject(Directory);
    }
    if (Captured != NULL)
        SeReleaseSecurityDescriptor(Captured, PreviousMode, TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Attributes & OBJ_OPENIF)
    {
        Status = W32kOpenSessionWindowStation(Component, Attributes, DesiredAccess, PreviousMode, Handle);
        if (Status != STATUS_OBJECT_NAME_NOT_FOUND)
        {
            SeDeassignSecurity(&Assigned);
            return NT_SUCCESS(Status) ? STATUS_OBJECT_NAME_EXISTS : Status;
        }
    }

    InitializeObjectAttributes(&KernelAttributes, Component, Attributes & (OBJ_INHERIT | OBJ_CASE_INSENSITIVE),
                               W32kSession.WindowStationsDirectory, Assigned);
    Status = W32kCreateWindowStationObject(KernelMode, &KernelAttributes, DesiredAccess, Handle);
    if (Status == STATUS_OBJECT_NAME_COLLISION && (Attributes & OBJ_OPENIF))
    {
        Status = W32kOpenSessionWindowStation(Component, Attributes, DesiredAccess, PreviousMode, Handle);
        if (NT_SUCCESS(Status))
            Status = STATUS_OBJECT_NAME_EXISTS;
    }
    SeDeassignSecurity(&Assigned);
    return Status;
}

static
HWINSTA
W32kCreateWindowStationService(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK DesiredAccess)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    UNICODE_STRING Component;
    HANDLE Handle;
    ULONG Attributes;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCaptureWindowStationTarget(ObjectAttributes, PreviousMode, &Attributes, &Component);
    if (NT_SUCCESS(Status) && Component.Buffer != NULL)
    {
        Status = W32kCreateSessionWindowStation(ObjectAttributes, PreviousMode, Attributes, &Component,
                                                DesiredAccess, &Handle);
        ExFreePoolWithTag(Component.Buffer, W32K_TAG_NAME);
    }
    else if (NT_SUCCESS(Status))
    {
        /* FIXME: a window station outside the session's directory is created with the caller's own rights */
        Status = W32kCreateWindowStationObject(PreviousMode, ObjectAttributes, DesiredAccess, &Handle);
    }

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    return (HWINSTA)Handle;
}

HWINSTA
NTAPI
NtUserCreateWindowStation(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG Reserved3,
    _In_ ULONG Reserved4,
    _In_ ULONG Reserved5,
    _In_ ULONG Reserved6,
    _In_ ULONG Reserved7,
    _In_ ULONG Reserved8)
{
    PAGED_CODE();
    /* TODO: the last six arguments of the Windows service are not taken */
    UNREFERENCED_PARAMETER(Reserved3);
    UNREFERENCED_PARAMETER(Reserved4);
    UNREFERENCED_PARAMETER(Reserved5);
    UNREFERENCED_PARAMETER(Reserved6);
    UNREFERENCED_PARAMETER(Reserved7);
    UNREFERENCED_PARAMETER(Reserved8);
    return W32kCreateWindowStationService(ObjectAttributes, DesiredAccess);
}

/* TODO: the last seven arguments of the Windows service are not taken */
HWINSTA
NTAPI
NtUserCreateWindowStationEx(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG Reserved3,
    _In_ ULONG Reserved4,
    _In_ ULONG Reserved5,
    _In_ ULONG Reserved6,
    _In_ ULONG Reserved7,
    _In_ ULONG Reserved8,
    _In_ ULONG Reserved9)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(Reserved3);
    UNREFERENCED_PARAMETER(Reserved4);
    UNREFERENCED_PARAMETER(Reserved5);
    UNREFERENCED_PARAMETER(Reserved6);
    UNREFERENCED_PARAMETER(Reserved7);
    UNREFERENCED_PARAMETER(Reserved8);
    UNREFERENCED_PARAMETER(Reserved9);
    return W32kCreateWindowStationService(ObjectAttributes, DesiredAccess);
}

HWINSTA
NTAPI
NtUserOpenWindowStation(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK DesiredAccess)
{
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObOpenObjectByName(ObjectAttributes, ExWindowStationObjectType, ExGetPreviousMode(), NULL,
                                DesiredAccess, NULL, &Handle);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }

    return (HWINSTA)Handle;
}

static
BOOL
W32kCloseUserObjectHandle(
    _In_ HANDLE Handle,
    _In_ POBJECT_TYPE Type)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PVOID Object;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(Handle, 0, Type, PreviousMode, &Object, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    ObDereferenceObject(Object);

    Status = ObCloseHandle(Handle, PreviousMode);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    return TRUE;
}

BOOL
NTAPI
NtUserCloseWindowStation(
    _In_ HWINSTA WindowStation)
{
    return W32kCloseUserObjectHandle(WindowStation, ExWindowStationObjectType);
}

HWINSTA
NTAPI
NtUserGetProcessWindowStation(VOID)
{
    HANDLE Handle;

    PAGED_CODE();

    Handle = PsGetProcessWin32WindowStation(PsGetCurrentProcess());
    if (Handle == NULL)
        W32kSetLastError(ERROR_INVALID_HANDLE);

    return (HWINSTA)Handle;
}

BOOL
NTAPI
NtUserSetProcessWindowStation(
    _In_ HWINSTA WindowStationHandle)
{
    OBJECT_HANDLE_INFORMATION HandleInformation;
    PW32K_PROCESS W32Process;
    PW32K_WINSTA WindowStation;
    PW32K_WINSTA Previous;
    NTSTATUS Status;

    PAGED_CODE();

    W32Process = W32kGetCurrentProcess();
    if (W32Process == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Status = ObReferenceObjectByHandle(WindowStationHandle, 0, ExWindowStationObjectType, ExGetPreviousMode(),
                                       (PVOID *)&WindowStation, &HandleInformation);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Previous = W32Process->WindowStation;
    W32Process->WindowStation = WindowStation;
    W32Process->WindowStationHandle = WindowStationHandle;
    W32Process->WindowStationAccess = HandleInformation.GrantedAccess;
    PsSetProcessWindowStation(PsGetCurrentProcess(), WindowStationHandle);
    W32kLeaveUser();

    if (Previous != NULL)
        ObDereferenceObject(Previous);

    return TRUE;
}

static
NTSTATUS
W32kCaptureDesktopName(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PHANDLE RootDirectory,
    _Out_ PULONG Attributes,
    _Out_ PUNICODE_STRING Name)
{
    UNICODE_STRING Captured;
    PUNICODE_STRING ObjectName;
    NTSTATUS Status = STATUS_SUCCESS;
    USHORT Index;

    PAGED_CODE();

    RtlZeroMemory(Name, sizeof(*Name));

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(ObjectAttributes, sizeof(*ObjectAttributes), sizeof(ULONG));

        if (ObjectAttributes->Length != sizeof(*ObjectAttributes))
            _SEH2_YIELD(return STATUS_INVALID_PARAMETER);

        *RootDirectory = ObjectAttributes->RootDirectory;
        *Attributes = ObjectAttributes->Attributes;
        ObjectName = ObjectAttributes->ObjectName;
        if (ObjectName == NULL)
            _SEH2_YIELD(return STATUS_OBJECT_NAME_INVALID);

        if (PreviousMode != KernelMode)
            ProbeForRead(ObjectName, sizeof(*ObjectName), sizeof(ULONG));

        Captured = *ObjectName;
        if (Captured.Length == 0 || Captured.Length % sizeof(WCHAR) != 0 ||
            Captured.Length > W32K_DESKTOP_NAME_MAX || Captured.Length > Captured.MaximumLength)
        {
            _SEH2_YIELD(return STATUS_OBJECT_NAME_INVALID);
        }

        if (PreviousMode != KernelMode)
            ProbeForRead(Captured.Buffer, Captured.Length, sizeof(WCHAR));

        Name->Buffer = ExAllocatePoolWithTag(PagedPool, Captured.Length, W32K_TAG_NAME);
        if (Name->Buffer == NULL)
            _SEH2_YIELD(return STATUS_NO_MEMORY);

        RtlCopyMemory(Name->Buffer, Captured.Buffer, Captured.Length);
        Name->Length = Captured.Length;
        Name->MaximumLength = Captured.Length;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        if (Name->Buffer != NULL)
            ExFreePoolWithTag(Name->Buffer, W32K_TAG_NAME);
        RtlZeroMemory(Name, sizeof(*Name));
        return Status;
    }

    for (Index = 0; Index < Name->Length / sizeof(WCHAR); Index++)
    {
        if (Name->Buffer[Index] == OBJ_NAME_PATH_SEPARATOR)
        {
            ExFreePoolWithTag(Name->Buffer, W32K_TAG_NAME);
            RtlZeroMemory(Name, sizeof(*Name));
            return STATUS_OBJECT_NAME_INVALID;
        }
    }

    return STATUS_SUCCESS;
}

HDESK
NTAPI
NtUserCreateDesktopEx(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ PUNICODE_STRING Device,
    _In_opt_ PVOID DevMode,
    _In_ DWORD Flags,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG HeapSize)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    OBJECT_ATTRIBUTES KernelAttributes;
    PW32K_WINSTA WindowStation;
    PW32K_DESKTOP Desktop;
    PW32K_DESKTOP Existing;
    PSECURITY_DESCRIPTOR Captured;
    PSECURITY_DESCRIPTOR Assigned;
    UNICODE_STRING Name;
    HANDLE RootDirectory;
    HANDLE Handle;
    ULONG Attributes;
    NTSTATUS Status;

    PAGED_CODE();
    /* TODO: a desktop on its own display device and mode */
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(DevMode);

    if (W32kIsJobRestricted(JOB_OBJECT_UILIMIT_DESKTOP))
    {
        /* FIXME: the last error of a call the job restricts stands in until measured */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }

    Status = W32kCaptureDesktopName(ObjectAttributes, PreviousMode, &RootDirectory, &Attributes, &Name);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }

    Status = ObReferenceObjectByHandle(RootDirectory, WINSTA_CREATEDESKTOP, ExWindowStationObjectType,
                                       PreviousMode, (PVOID *)&WindowStation, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_NAME);
        W32kSetLastNtError(Status);
        return NULL;
    }

    W32kEnterUserShared();
    Existing = W32kFindDesktopLocked(WindowStation, &Name);
    if (Existing != NULL)
        ObReferenceObject(Existing);
    W32kLeaveUser();

    if (Existing != NULL)
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_NAME);
        ObDereferenceObject(WindowStation);
        Status = ObOpenObjectByPointer(Existing, Attributes & OBJ_INHERIT, NULL, DesiredAccess,
                                       ExDesktopObjectType, PreviousMode, &Handle);
        ObDereferenceObject(Existing);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return NULL;
        }
        return (HDESK)Handle;
    }

    Status = W32kCaptureDescriptor(ObjectAttributes, PreviousMode, &Captured);
    if (NT_SUCCESS(Status))
    {
        Status = W32kAssignChildDescriptor(WindowStation, Captured, FALSE, &W32kDesktopMapping, &Assigned);
        if (Captured != NULL)
            SeReleaseSecurityDescriptor(Captured, PreviousMode, TRUE);
    }
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_NAME);
        ObDereferenceObject(WindowStation);
        W32kSetLastNtError(Status);
        return NULL;
    }

    InitializeObjectAttributes(&KernelAttributes, NULL, Attributes & OBJ_INHERIT, NULL, Assigned);
    Status = ObCreateObject(KernelMode, ExDesktopObjectType, &KernelAttributes, PreviousMode, NULL,
                            sizeof(W32K_DESKTOP), 0, 0, (PVOID *)&Desktop);
    SeDeassignSecurity(&Assigned);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_NAME);
        ObDereferenceObject(WindowStation);
        W32kSetLastNtError(Status);
        return NULL;
    }

    RtlZeroMemory(Desktop, sizeof(*Desktop));
    Desktop->SessionId = W32kSession.SessionId;
    Desktop->Flags = Flags;
    Desktop->HeapSize = (HeapSize != 0) ? HeapSize : W32K_DEFAULT_DESKTOP_HEAP;
    Desktop->Name = Name;
    InitializeListHead(&Desktop->WindowStationLink);

    Status = W32kCreateDesktopHeap(Desktop);
    if (NT_SUCCESS(Status) && W32kFullCallbacks.DesktopCreate != NULL)
    {
        W32kEnterUserExclusive();
        Status = W32kFullCallbacks.DesktopCreate(Desktop);
        W32kLeaveUser();
    }
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Desktop);
        ObDereferenceObject(WindowStation);
        W32kSetLastNtError(Status);
        return NULL;
    }

    W32kEnterUserExclusive();
    Existing = W32kFindDesktopLocked(WindowStation, &Name);
    if (Existing == NULL)
    {
        Desktop->WindowStation = WindowStation;
        InsertTailList(&WindowStation->Desktops, &Desktop->WindowStationLink);
    }
    else
    {
        ObReferenceObject(Existing);
    }
    W32kLeaveUser();

    if (Existing != NULL)
    {
        ObDereferenceObject(Desktop);
        ObDereferenceObject(WindowStation);
        Status = ObOpenObjectByPointer(Existing, Attributes & OBJ_INHERIT, NULL, DesiredAccess,
                                       ExDesktopObjectType, PreviousMode, &Handle);
        ObDereferenceObject(Existing);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return NULL;
        }
        return (HDESK)Handle;
    }

    Status = ObInsertObject(Desktop, NULL, DesiredAccess, 0, NULL, &Handle);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }

    return (HDESK)Handle;
}

HDESK
NTAPI
NtUserOpenDesktop(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ DWORD Flags,
    _In_ ACCESS_MASK DesiredAccess)
{
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();
    /* TODO: DF_ALLOWOTHERACCOUNTHOOK */
    UNREFERENCED_PARAMETER(Flags);

    Status = ObOpenObjectByName(ObjectAttributes, ExDesktopObjectType, ExGetPreviousMode(), NULL,
                                DesiredAccess, NULL, &Handle);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }

    return (HDESK)Handle;
}

HDESK
NTAPI
NtUserOpenInputDesktop(
    _In_ DWORD Flags,
    _In_ BOOL Inherit,
    _In_ ACCESS_MASK DesiredAccess)
{
    PW32K_DESKTOP Desktop;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Flags);

    W32kEnterUserShared();
    Desktop = W32kSession.InputDesktop;
    if (Desktop != NULL)
        ObReferenceObject(Desktop);
    W32kLeaveUser();

    if (Desktop == NULL)
    {
        /* FIXME: the error of an open without an input desktop is not settled against Windows 11 */
        W32kSetLastError(ERROR_INVALID_FUNCTION);
        return NULL;
    }

    Status = ObOpenObjectByPointer(Desktop, Inherit ? OBJ_INHERIT : 0, NULL, DesiredAccess,
                                   ExDesktopObjectType, ExGetPreviousMode(), &Handle);
    ObDereferenceObject(Desktop);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }

    return (HDESK)Handle;
}

BOOL
NTAPI
NtUserCloseDesktop(
    _In_ HDESK Desktop)
{
    return W32kCloseUserObjectHandle(Desktop, ExDesktopObjectType);
}

HDESK
NTAPI
NtUserGetThreadDesktop(
    _In_ DWORD ThreadId)
{
    PETHREAD Thread;
    PW32K_THREAD W32Thread;
    PW32K_DESKTOP Desktop = NULL;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kLookupSessionThread(ThreadId, &Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    W32kEnterUserShared();
    W32Thread = PsGetThreadWin32Thread(Thread);
    if (W32Thread != NULL && W32Thread->Desktop != NULL)
    {
        if (PsGetThreadProcess(Thread) == PsGetCurrentProcess())
        {
            Handle = W32Thread->DesktopHandle;
        }
        else
        {
            Desktop = W32Thread->Desktop;
            ObReferenceObject(Desktop);
        }
    }
    W32kLeaveUser();

    if (Desktop != NULL)
    {
        if (!ObFindHandleForObject(PsGetCurrentProcess(), Desktop, ExDesktopObjectType, NULL, &Handle))
            Handle = NULL;
        ObDereferenceObject(Desktop);
        if (Handle == NULL)
        {
            ObDereferenceObject(Thread);
            W32kSetLastError(ERROR_ACCESS_DENIED);
            return NULL;
        }
    }

    ObDereferenceObject(Thread);

    if (Handle == NULL)
    {
        /* FIXME: the error for a thread without a desktop is not measured */
        W32kSetLastError(ERROR_INVALID_HANDLE);
    }

    return (HDESK)Handle;
}

static
NTSTATUS
W32kOpenUserObjectByName(
    _In_ HANDLE Root,
    _In_ PUNICODE_STRING Name,
    _In_ POBJECT_TYPE Type,
    _Out_ PVOID *Object,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    HANDLE KernelHandle;
    NTSTATUS Status;

    PAGED_CODE();

    *Object = NULL;
    *Handle = NULL;
    InitializeObjectAttributes(&Attributes, Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Root, NULL);
    Status = ObOpenObjectByName(&Attributes, Type, KernelMode, NULL, 0, NULL, &KernelHandle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(KernelHandle, 0, Type, KernelMode, Object, NULL);
    ZwClose(KernelHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObOpenObjectByPointer(*Object, 0, NULL, MAXIMUM_ALLOWED, Type, UserMode, Handle);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(*Object);
        *Object = NULL;
    }
    return Status;
}

static
VOID
W32kReadStartupDesktop(
    _Out_writes_(Count) PWCHAR Buffer,
    _In_ ULONG Count)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    UNICODE_STRING DesktopInfo;
    PPEB Peb;
    ULONG Length;

    PAGED_CODE();
    ASSERT(Count != 0);

    Buffer[0] = UNICODE_NULL;
    Peb = PsGetProcessPeb(PsGetCurrentProcess());
    if (Peb == NULL)
        return;

    _SEH2_TRY
    {
        ProbeForRead(Peb, sizeof(*Peb), sizeof(ULONG_PTR));
        Parameters = Peb->ProcessParameters;
        if (Parameters != NULL)
        {
            ProbeForRead(Parameters, sizeof(*Parameters), sizeof(ULONG_PTR));
            DesktopInfo = Parameters->DesktopInfo;
            Length = min((ULONG)DesktopInfo.Length / sizeof(WCHAR), Count - 1);
            if (Length != 0 && DesktopInfo.Buffer != NULL)
            {
                ProbeForRead(DesktopInfo.Buffer, Length * sizeof(WCHAR), sizeof(WCHAR));
                RtlCopyMemory(Buffer, DesktopInfo.Buffer, Length * sizeof(WCHAR));
                Buffer[Length] = UNICODE_NULL;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Buffer[0] = UNICODE_NULL;
    }
    _SEH2_END;
}

static
ACCESS_MASK
W32kHandleGrantedAccess(
    _In_ HANDLE Handle,
    _In_ POBJECT_TYPE Type)
{
    OBJECT_HANDLE_INFORMATION HandleInformation;
    PVOID Object;

    PAGED_CODE();

    if (!NT_SUCCESS(ObReferenceObjectByHandle(Handle, 0, Type, UserMode, &Object, &HandleInformation)))
        return 0;
    ObDereferenceObject(Object);
    return HandleInformation.GrantedAccess;
}

BOOLEAN
NTAPI
W32kHasWindowStationAccess(
    _In_ ACCESS_MASK Access)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());
    ASSERT(Access != 0);

    if (W32Process == NULL)
        return FALSE;
    /* FIXME: csrss has no window station and passes; whether Windows lets it stands in until measured */
    if (W32Process->Flags & W32K_PROCESS_CSRSS)
        return TRUE;
    if (W32Process->WindowStation == NULL)
        return FALSE;
    return (W32Process->WindowStationAccess & Access) == Access;
}

BOOLEAN
NTAPI
W32kIsOnInputDesktop(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    return W32Thread != NULL && W32Thread->Desktop != NULL && W32Thread->Desktop == W32kGetInputDesktop();
}

VOID
W32kConnectThreadDesktop(
    _Inout_ PW32K_THREAD W32Thread)
{
    PW32K_PROCESS W32Process = W32Thread->Process;
    WCHAR Startup[MAX_PATH];
    UNICODE_STRING WindowStationName, DesktopName;
    PW32K_WINSTA WindowStation = NULL;
    PW32K_DESKTOP Desktop;
    HANDLE WindowStationHandle = NULL, DesktopHandle;
    ACCESS_MASK Access;
    PWCHAR Separator;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32Thread->Thread == PsGetCurrentThread());
    ASSERT(!W32kIsUserLocked());

    if (W32Thread->Desktop != NULL || (W32Process->Flags & W32K_PROCESS_CSRSS) ||
        W32kSession.WindowStationsDirectory == NULL)
    {
        return;
    }

    W32kReadStartupDesktop(Startup, RTL_NUMBER_OF(Startup));
    Separator = wcsrchr(Startup, OBJ_NAME_PATH_SEPARATOR);
    if (Separator != NULL)
    {
        *Separator = UNICODE_NULL;
        RtlInitUnicodeString(&WindowStationName, Startup);
        RtlInitUnicodeString(&DesktopName, Separator + 1);
    }
    else
    {
        RtlInitUnicodeString(&WindowStationName, NULL);
        RtlInitUnicodeString(&DesktopName, Startup);
    }
    if (DesktopName.Length == 0)
        RtlInitUnicodeString(&DesktopName, L"Default");

    W32kEnterUserExclusive();
    if (W32Process->StartupDesktop != NULL)
    {
        ObReferenceObject(W32Process->StartupDesktop);
        W32Thread->Desktop = W32Process->StartupDesktop;
        W32Thread->DesktopHandle = W32Process->StartupDesktopHandle;
        W32kPublishClientInfo(W32Thread);
        W32kLeaveUser();
        return;
    }
    WindowStation = W32Process->WindowStation;
    if (WindowStation != NULL)
        ObReferenceObject(WindowStation);
    W32kLeaveUser();

    if (WindowStation == NULL)
    {
        /* TODO: the noninteractive Service-0x<luid>$ window station of a service logon session */
        if (WindowStationName.Length == 0)
            WindowStationName = W32kInteractiveName;
        Status = W32kOpenUserObjectByName(W32kSession.WindowStationsDirectory, &WindowStationName,
                                          ExWindowStationObjectType, (PVOID *)&WindowStation, &WindowStationHandle);
        if (!NT_SUCCESS(Status))
            return;

        Access = W32kHandleGrantedAccess(WindowStationHandle, ExWindowStationObjectType);
        W32kEnterUserExclusive();
        if (W32Process->WindowStation == NULL)
        {
            ObReferenceObject(WindowStation);
            W32Process->WindowStation = WindowStation;
            W32Process->WindowStationHandle = WindowStationHandle;
            W32Process->WindowStationAccess = Access;
            PsSetProcessWindowStation(PsGetCurrentProcess(), WindowStationHandle);
            WindowStationHandle = NULL;
        }
        W32kLeaveUser();
        if (WindowStationHandle != NULL)
            ObCloseHandle(WindowStationHandle, UserMode);
    }

    Status = ObOpenObjectByPointer(WindowStation, OBJ_KERNEL_HANDLE, NULL, 0, ExWindowStationObjectType, KernelMode,
                                   &WindowStationHandle);
    ObDereferenceObject(WindowStation);
    if (!NT_SUCCESS(Status))
        return;
    Status = W32kOpenUserObjectByName(WindowStationHandle, &DesktopName, ExDesktopObjectType, (PVOID *)&Desktop,
                                      &DesktopHandle);
    ZwClose(WindowStationHandle);
    if (!NT_SUCCESS(Status))
        return;

    W32kEnterUserExclusive();
    if (W32Process->StartupDesktop == NULL)
    {
        W32Process->StartupDesktop = Desktop;
        W32Process->StartupDesktopHandle = DesktopHandle;
        DesktopHandle = NULL;
    }
    else
    {
        ObDereferenceObject(Desktop);
    }
    if (W32Thread->Desktop == NULL)
    {
        ObReferenceObject(W32Process->StartupDesktop);
        W32Thread->Desktop = W32Process->StartupDesktop;
        W32Thread->DesktopHandle = W32Process->StartupDesktopHandle;
        W32kPublishClientInfo(W32Thread);
    }
    W32kLeaveUser();
    if (DesktopHandle != NULL)
        ObCloseHandle(DesktopHandle, UserMode);
}

BOOL
NTAPI
NtUserSetThreadDesktop(
    _In_ HDESK DesktopHandle)
{
    PW32K_THREAD W32Thread;
    PW32K_DESKTOP Desktop;
    PW32K_DESKTOP Previous;
    NTSTATUS Status;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Status = ObReferenceObjectByHandle(DesktopHandle, 0, ExDesktopObjectType, ExGetPreviousMode(),
                                       (PVOID *)&Desktop, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Previous = W32Thread->Desktop;
    if (Previous != NULL && Previous != Desktop && W32kFullCallbacks.ThreadHoldsDesktop != NULL &&
        W32kFullCallbacks.ThreadHoldsDesktop(W32Thread))
    {
        W32kLeaveUser();
        ObDereferenceObject(Desktop);
        W32kSetLastError(ERROR_BUSY);
        return FALSE;
    }
    W32Thread->Desktop = Desktop;
    W32Thread->DesktopHandle = DesktopHandle;
    W32kPublishClientInfo(W32Thread);
    if (Previous != Desktop && W32kFullCallbacks.ThreadDesktopChanged != NULL)
        W32kFullCallbacks.ThreadDesktopChanged(W32Thread);
    W32kLeaveUser();

    if (Previous != NULL)
        ObDereferenceObject(Previous);

    return TRUE;
}

BOOL
NTAPI
NtUserSwitchDesktop(
    _In_ HDESK DesktopHandle,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    PW32K_DESKTOP Desktop;
    PW32K_DESKTOP Previous;
    NTSTATUS Status;

    PAGED_CODE();
    /* FIXME: the second and third arguments are not measured and are ignored */
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);

    if (W32kIsJobRestricted(JOB_OBJECT_UILIMIT_DESKTOP))
    {
        /* FIXME: the last error of a call the job restricts stands in until measured */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Status = ObReferenceObjectByHandle(DesktopHandle, DESKTOP_SWITCHDESKTOP, ExDesktopObjectType,
                                       ExGetPreviousMode(), (PVOID *)&Desktop, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();
    if (Desktop->WindowStation == NULL || !(Desktop->WindowStation->Flags & W32K_WINSTA_INTERACTIVE) ||
        ((Desktop->WindowStation->Flags & W32K_WINSTA_LOCKED) &&
         Desktop->WindowStation->LockProcessId != PsGetCurrentProcessId()))
    {
        W32kLeaveUser();
        ObDereferenceObject(Desktop);
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    /* TODO: move the input to the new input desktop: its foreground window, focus and cursor clip */
    Previous = W32kSession.InputDesktop;
    W32kSession.InputDesktop = Desktop;
    if (Previous != Desktop && W32kFullCallbacks.InputDesktopSwitched != NULL)
        W32kFullCallbacks.InputDesktopSwitched(Desktop);
    W32kLeaveUser();

    if (Previous != NULL)
        ObDereferenceObject(Previous);

    return TRUE;
}

PVOID
NTAPI
W32kGlobalAtomTableCallout(VOID)
{
    PW32K_PROCESS W32Process;
    PVOID Table = NULL;

    PAGED_CODE();

    W32Process = W32kGetCurrentProcess();
    if (W32Process == NULL)
        return NULL;

    /* FIXME: the table is handed out unreferenced; a concurrent SetProcessWindowStation can release it */
    W32kEnterUserShared();
    if (W32Process->WindowStation != NULL)
        Table = W32Process->WindowStation->AtomTable;
    W32kLeaveUser();

    return Table;
}

PVOID *
NTAPI
W32kWindowStationFullState(
    _In_ PW32K_WINSTA WindowStation)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(WindowStation != NULL);

    return &WindowStation->FullState;
}

/* The global atom table of the window station, which GlobalAddAtom and window property names share */
PVOID
NTAPI
W32kWindowStationAtomTable(
    _In_ PW32K_WINSTA WindowStation)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(WindowStation != NULL);

    return WindowStation->AtomTable;
}

typedef struct _W32K_NAME_BUILDER
{
    PWCHAR Buffer;
    ULONG Length;
    ULONG Capacity;
    ULONG Count;
} W32K_NAME_BUILDER, *PW32K_NAME_BUILDER;

static
NTSTATUS
W32kAddName(
    _Inout_ PW32K_NAME_BUILDER Builder,
    _In_ PCUNICODE_STRING Name)
{
    ULONG Needed = Name->Length + sizeof(WCHAR);
    ULONG Capacity;
    PWCHAR Buffer;

    ASSERT(Name->Length % sizeof(WCHAR) == 0);
    ASSERT(Builder->Length <= Builder->Capacity);

    if (Builder->Capacity - Builder->Length < Needed)
    {
        Capacity = max(Builder->Capacity, 256 * sizeof(WCHAR));
        while (Capacity - Builder->Length < Needed)
        {
            if (Capacity > MAXULONG / 2)
                return STATUS_NO_MEMORY;
            Capacity *= 2;
        }
        Buffer = ExAllocatePoolWithTag(PagedPool, Capacity, W32K_TAG_NAME);
        if (Buffer == NULL)
            return STATUS_NO_MEMORY;
        if (Builder->Buffer != NULL)
        {
            RtlCopyMemory(Buffer, Builder->Buffer, Builder->Length);
            ExFreePoolWithTag(Builder->Buffer, W32K_TAG_NAME);
        }
        Builder->Buffer = Buffer;
        Builder->Capacity = Capacity;
    }

    RtlCopyMemory((PUCHAR)Builder->Buffer + Builder->Length, Name->Buffer, Name->Length);
    Builder->Length += Name->Length;
    Builder->Buffer[Builder->Length / sizeof(WCHAR)] = UNICODE_NULL;
    Builder->Length += sizeof(WCHAR);
    Builder->Count++;
    return STATUS_SUCCESS;
}

static
BOOLEAN
W32kObjectAllows(
    _In_ PVOID Object,
    _In_ ACCESS_MASK Access,
    _In_ PGENERIC_MAPPING Mapping,
    _In_ PSECURITY_SUBJECT_CONTEXT Subject)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BOOLEAN MemoryAllocated;
    ACCESS_MASK Granted = 0;
    NTSTATUS AccessStatus = STATUS_ACCESS_DENIED;
    BOOLEAN Allowed;

    PAGED_CODE();

    if (!NT_SUCCESS(ObGetObjectSecurity(Object, &Descriptor, &MemoryAllocated)))
        return FALSE;
    if (Descriptor == NULL)
        return TRUE;
    SeLockSubjectContext(Subject);
    Allowed = SeAccessCheck(Descriptor, Subject, TRUE, Access, 0, NULL, Mapping, ExGetPreviousMode(), &Granted,
                            &AccessStatus);
    SeUnlockSubjectContext(Subject);
    ObReleaseObjectSecurity(Descriptor, MemoryAllocated);
    return Allowed;
}

static
NTSTATUS
W32kAddDesktopNames(
    _In_ HWINSTA Handle,
    _Inout_ PW32K_NAME_BUILDER Builder,
    _In_ PSECURITY_SUBJECT_CONTEXT Subject)
{
    PW32K_WINSTA WindowStation;
    PW32K_DESKTOP Desktop;
    PLIST_ENTRY Entry;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(Handle, WINSTA_ENUMDESKTOPS, ExWindowStationObjectType, ExGetPreviousMode(),
                                       (PVOID *)&WindowStation, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    W32kEnterUserShared();
    for (Entry = WindowStation->Desktops.Flink; Entry != &WindowStation->Desktops && NT_SUCCESS(Status);
         Entry = Entry->Flink)
    {
        Desktop = CONTAINING_RECORD(Entry, W32K_DESKTOP, WindowStationLink);
        ASSERT(Desktop->WindowStation == WindowStation);
        if (Desktop->Name.Length == 0 || !W32kObjectAllows(Desktop, DESKTOP_ENUMERATE, &W32kDesktopMapping, Subject))
            continue;
        Status = W32kAddName(Builder, &Desktop->Name);
    }
    W32kLeaveUser();
    ObDereferenceObject(WindowStation);
    return Status;
}

static
NTSTATUS
W32kAddWindowStationNames(
    _Inout_ PW32K_NAME_BUILDER Builder,
    _In_ PSECURITY_SUBJECT_CONTEXT Subject)
{
    static const UNICODE_STRING TypeName = RTL_CONSTANT_STRING(L"WindowStation");
    POBJECT_DIRECTORY_INFORMATION Info;
    PVOID WindowStation;
    HANDLE Handle;
    ULONG Context = 0;
    ULONG Returned;
    BOOLEAN Restart = TRUE;
    NTSTATUS Status;

    PAGED_CODE();

    if (W32kSession.WindowStationsDirectory == NULL)
        return STATUS_SUCCESS;

    Info = ExAllocatePoolWithTag(PagedPool, PAGE_SIZE, W32K_TAG_NAME);
    if (Info == NULL)
        return STATUS_NO_MEMORY;

    for (;;)
    {
        Status = ZwQueryDirectoryObject(W32kSession.WindowStationsDirectory, Info, PAGE_SIZE, TRUE, Restart, &Context,
                                        &Returned);
        Restart = FALSE;
        if (Status == STATUS_NO_MORE_ENTRIES)
        {
            Status = STATUS_SUCCESS;
            break;
        }
        if (!NT_SUCCESS(Status))
            break;
        if (!RtlEqualUnicodeString(&Info->TypeName, &TypeName, FALSE))
            continue;
        if (!NT_SUCCESS(W32kOpenUserObjectByName(W32kSession.WindowStationsDirectory, &Info->Name,
                                                 ExWindowStationObjectType, &WindowStation, &Handle)))
            continue;
        ObCloseHandle(Handle, UserMode);
        if (W32kObjectAllows(WindowStation, WINSTA_ENUMERATE, &W32kWindowStationMapping, Subject))
            Status = W32kAddName(Builder, &Info->Name);
        ObDereferenceObject(WindowStation);
        if (!NT_SUCCESS(Status))
            break;
    }

    ExFreePoolWithTag(Info, W32K_TAG_NAME);
    return Status;
}

NTSTATUS
NTAPI
NtUserBuildNameList(
    _In_opt_ HWINSTA WindowStation,
    _In_ ULONG Size,
    _Out_writes_bytes_(Size) PW32K_NAME_LIST UserList,
    _Out_ PULONG UserRequired)
{
    const ULONG Header = FIELD_OFFSET(W32K_NAME_LIST, Strings[1]);
    SECURITY_SUBJECT_CONTEXT Subject;
    W32K_NAME_BUILDER Builder = {0};
    ULONG Fit = 0;
    ULONG Name;
    NTSTATUS Status;

    PAGED_CODE();

    if (Size <= Header)
        return STATUS_INVALID_HANDLE;

    SeCaptureSubjectContext(&Subject);
    if (WindowStation != NULL)
        Status = W32kAddDesktopNames(WindowStation, &Builder, &Subject);
    else
        Status = W32kAddWindowStationNames(&Builder, &Subject);
    SeReleaseSubjectContext(&Subject);

    if (NT_SUCCESS(Status))
    {
        while (Fit < Builder.Length)
        {
            for (Name = Fit; Builder.Buffer[Name / sizeof(WCHAR)] != UNICODE_NULL; Name += sizeof(WCHAR))
                NOTHING;
            Name += sizeof(WCHAR);
            if (Name > Size - Header)
                break;
            Fit = Name;
        }
        if (Fit < Builder.Length)
            Status = STATUS_BUFFER_TOO_SMALL;

        _SEH2_TRY
        {
            ProbeForWrite(UserList, Size, sizeof(ULONG));
            ProbeForWrite(UserRequired, sizeof(*UserRequired), sizeof(ULONG));
            UserList->Size = Header + Fit;
            UserList->Count = Builder.Count;
            if (Fit != 0)
                RtlCopyMemory(UserList->Strings, Builder.Buffer, Fit);
            UserList->Strings[Fit / sizeof(WCHAR)] = UNICODE_NULL;
            *UserRequired = Header + Builder.Length;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    if (Builder.Buffer != NULL)
        ExFreePoolWithTag(Builder.Buffer, W32K_TAG_NAME);
    return Status;
}

static
NTSTATUS
W32kReferenceWindowStationOrDesktop(
    _In_ HANDLE Handle,
    _Out_ PVOID *Object,
    _Out_ PBOOLEAN IsDesktop,
    _Out_opt_ POBJECT_HANDLE_INFORMATION HandleInfo)
{
    POBJECT_TYPE Type;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(Handle, 0, NULL, ExGetPreviousMode(), Object, HandleInfo);
    if (!NT_SUCCESS(Status))
        return Status;
    Type = ObGetObjectType(*Object);
    if (Type != ExWindowStationObjectType && Type != ExDesktopObjectType)
    {
        ObDereferenceObject(*Object);
        *Object = NULL;
        return STATUS_OBJECT_TYPE_MISMATCH;
    }
    *IsDesktop = (Type == ExDesktopObjectType);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kQueryWindowStationName(
    _In_ PVOID WindowStation,
    _Out_writes_bytes_to_(Capacity, *Length) PWCHAR Buffer,
    _In_ ULONG Capacity,
    _Out_ PULONG Length)
{
    POBJECT_NAME_INFORMATION NameInfo;
    UNICODE_STRING Component;
    ULONG Size = 0;
    NTSTATUS Status;

    PAGED_CODE();

    *Length = 0;
    ObQueryNameString(WindowStation, NULL, 0, &Size);
    if (Size == 0)
        return STATUS_SUCCESS;
    NameInfo = ExAllocatePoolWithTag(PagedPool, Size, W32K_TAG_NAME);
    if (NameInfo == NULL)
        return STATUS_NO_MEMORY;
    Status = ObQueryNameString(WindowStation, NameInfo, Size, &Size);
    if (NT_SUCCESS(Status))
    {
        W32kLastNameComponent(&NameInfo->Name, &Component);
        *Length = min((ULONG)Component.Length, Capacity);
        RtlCopyMemory(Buffer, Component.Buffer, *Length);
    }
    ExFreePoolWithTag(NameInfo, W32K_TAG_NAME);
    return Status;
}

NTSTATUS
NTAPI
W32kSetWindowStationUser(
    _In_ HANDLE Handle,
    _In_ const LUID *Luid,
    _In_reads_bytes_opt_(SidLength) PSID Sid,
    _In_ ULONG SidLength)
{
    PW32K_WINSTA WindowStation;
    PSID Copy = NULL;
    PSID Previous;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Luid != NULL);
    ASSERT((Sid == NULL) == (SidLength == 0));
    ASSERT(SidLength <= SECURITY_MAX_SID_SIZE);
    ASSERT(Sid == NULL || RtlLengthSid(Sid) == SidLength);

    if (Sid != NULL)
    {
        Copy = ExAllocatePoolWithTag(PagedPool, SidLength, W32K_TAG_WINSTA_USER);
        if (Copy == NULL)
            return STATUS_NO_MEMORY;
        RtlCopyMemory(Copy, Sid, SidLength);
    }
    Status = ObReferenceObjectByHandle(Handle, 0, ExWindowStationObjectType, ExGetPreviousMode(),
                                       (PVOID *)&WindowStation, NULL);
    if (!NT_SUCCESS(Status))
    {
        if (Copy != NULL)
            ExFreePoolWithTag(Copy, W32K_TAG_WINSTA_USER);
        return Status;
    }

    W32kEnterUserExclusive();
    Previous = WindowStation->UserSid;
    WindowStation->UserLuid = *Luid;
    WindowStation->UserSid = Copy;
    WindowStation->UserSidLength = SidLength;
    W32kLeaveUser();

    ObDereferenceObject(WindowStation);
    if (Previous != NULL)
        ExFreePoolWithTag(Previous, W32K_TAG_WINSTA_USER);
    return STATUS_SUCCESS;
}

VOID
NTAPI
W32kQueryWindowStationLogon(
    _In_ PW32K_WINSTA WindowStation,
    _Out_ PBOOLEAN UserLoggedOn,
    _Out_ PBOOLEAN Locked)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(WindowStation != NULL);
    ASSERT(UserLoggedOn != NULL);
    ASSERT(Locked != NULL);

    *UserLoggedOn = WindowStation->UserLuid.LowPart != 0 || WindowStation->UserLuid.HighPart != 0;
    *Locked = (WindowStation->Flags & W32K_WINSTA_LOCKED) != 0;
    ASSERT(!(WindowStation->Flags & W32K_WINSTA_LOCKED) || WindowStation->LockProcessId != NULL);
}

BOOL
NTAPI
NtUserGetObjectInformation(
    _In_ HANDLE Handle,
    _In_ INT Index,
    _Out_writes_bytes_opt_(Length) PVOID UserInfo,
    _In_ DWORD Length,
    _Out_opt_ PDWORD UserNeeded)
{
    static const WCHAR DesktopType[] = L"Desktop";
    static const WCHAR WindowStationType[] = L"WindowStation";
    OBJECT_HANDLE_INFORMATION HandleInfo;
    WCHAR Name[MAX_PATH + 1];
    UCHAR Sid[SECURITY_MAX_SID_SIZE];
    PW32K_WINSTA WindowStation;
    USEROBJECTFLAGS Flags;
    const VOID *Data = NULL;
    ULONG DataLength = 0;
    ULONG NameLength;
    ULONG Value;
    BOOLEAN IsDesktop;
    PW32K_DESKTOP Desktop;
    PVOID Object;
    NTSTATUS Status;
    BOOL Result = TRUE;

    PAGED_CODE();

    Status = W32kReferenceWindowStationOrDesktop(Handle, &Object, &IsDesktop, &HandleInfo);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    Desktop = IsDesktop ? Object : NULL;

    switch (Index)
    {
        case UOI_FLAGS:
            RtlZeroMemory(&Flags, sizeof(Flags));
            Flags.fInherit = (HandleInfo.HandleAttributes & OBJ_INHERIT) != 0;
            W32kEnterUserShared();
            if (Desktop != NULL)
                Flags.dwFlags = Desktop->Flags & DF_ALLOWOTHERACCOUNTHOOK;
            else if (((PW32K_WINSTA)Object)->Flags & W32K_WINSTA_INTERACTIVE)
                Flags.dwFlags = WSF_VISIBLE;
            W32kLeaveUser();
            Data = &Flags;
            DataLength = sizeof(Flags);
            break;

        case UOI_NAME:
            if (Desktop != NULL)
            {
                W32kEnterUserShared();
                NameLength = min((ULONG)Desktop->Name.Length, MAX_PATH * sizeof(WCHAR));
                RtlCopyMemory(Name, Desktop->Name.Buffer, NameLength);
                W32kLeaveUser();
            }
            else
            {
                Status = W32kQueryWindowStationName(Object, Name, MAX_PATH * sizeof(WCHAR), &NameLength);
            }
            Name[NameLength / sizeof(WCHAR)] = UNICODE_NULL;
            Data = Name;
            DataLength = NameLength + sizeof(WCHAR);
            break;

        case UOI_TYPE:
            Data = IsDesktop ? DesktopType : WindowStationType;
            DataLength = IsDesktop ? sizeof(DesktopType) : sizeof(WindowStationType);
            break;

        case UOI_USER_SID:
            W32kEnterUserShared();
            WindowStation = (Desktop != NULL) ? Desktop->WindowStation : Object;
            if (WindowStation != NULL && WindowStation->UserSid != NULL)
            {
                ASSERT(WindowStation->UserSidLength <= sizeof(Sid));
                RtlCopyMemory(Sid, WindowStation->UserSid, WindowStation->UserSidLength);
                DataLength = WindowStation->UserSidLength;
                Data = Sid;
            }
            W32kLeaveUser();
            break;

        case UOI_HEAPSIZE:
            if (Desktop == NULL)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Value = Desktop->HeapSize / 1024;
            Data = &Value;
            DataLength = sizeof(Value);
            break;

        case UOI_IO:
            W32kEnterUserShared();
            Value = (Desktop != NULL && W32kSession.InputDesktop == Desktop);
            W32kLeaveUser();
            Data = &Value;
            DataLength = sizeof(BOOL);
            break;

        default:
            Status = STATUS_INVALID_PARAMETER;
            break;
    }
    ObDereferenceObject(Object);

    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    _SEH2_TRY
    {
        if (UserNeeded != NULL)
        {
            ProbeForWrite(UserNeeded, sizeof(*UserNeeded), sizeof(ULONG));
            *UserNeeded = DataLength;
        }
        if (Length < DataLength)
        {
            W32kSetLastError((Index == UOI_FLAGS) ? ERROR_BUFFER_OVERFLOW : ERROR_INSUFFICIENT_BUFFER);
            Result = FALSE;
        }
        else if (DataLength != 0)
        {
            ProbeForWrite(UserInfo, DataLength, sizeof(UCHAR));
            RtlCopyMemory(UserInfo, Data, DataLength);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        Result = FALSE;
    }
    _SEH2_END;
    return Result;
}

static
BOOL
W32kSetTimerProcExceptionSuppression(
    _In_ HANDLE Handle,
    _In_reads_bytes_opt_(Length) PVOID UserInfo,
    _In_ DWORD Length)
{
    PW32K_PROCESS W32Process;
    BOOL Suppress;

    PAGED_CODE();

    /* FIXME: the last errors of a refused call stand in until measured */
    if (Handle != NtCurrentProcess() || UserInfo == NULL || Length != sizeof(BOOL))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(UserInfo, sizeof(BOOL), sizeof(UCHAR));
        Suppress = *(volatile BOOL *)UserInfo;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    W32kEnterUserExclusive();
    W32Process = W32kGetCurrentProcess();
    if (W32Process == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Suppress)
        W32Process->Flags &= ~W32K_PROCESS_TIMERPROC_EXCEPTIONS;
    else
        W32Process->Flags |= W32K_PROCESS_TIMERPROC_EXCEPTIONS;
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserSetObjectInformation(
    _In_ HANDLE Handle,
    _In_ INT Index,
    _In_reads_bytes_opt_(Length) PVOID UserInfo,
    _In_ DWORD Length)
{
    OBJECT_HANDLE_ATTRIBUTE_INFORMATION Attributes;
    USEROBJECTFLAGS Flags;
    BOOLEAN IsDesktop;
    PVOID Object;
    NTSTATUS Status;

    PAGED_CODE();

    if (Index == UOI_TIMERPROC_EXCEPTION_SUPPRESSION)
        return W32kSetTimerProcExceptionSuppression(Handle, UserInfo, Length);
    if (Index != UOI_FLAGS || UserInfo == NULL || Length < sizeof(Flags))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    _SEH2_TRY
    {
        ProbeForRead(UserInfo, sizeof(Flags), sizeof(UCHAR));
        RtlCopyMemory(&Flags, UserInfo, sizeof(Flags));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    Status = W32kReferenceWindowStationOrDesktop(Handle, &Object, &IsDesktop, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    Attributes.Inherit = Flags.fInherit != FALSE;
    Attributes.ProtectFromClose = FALSE;
    Status = ObSetHandleAttributes(Handle, &Attributes, ExGetPreviousMode());
    if (NT_SUCCESS(Status) && IsDesktop)
    {
        W32kEnterUserExclusive();
        ((PW32K_DESKTOP)Object)->Flags = (((PW32K_DESKTOP)Object)->Flags & ~DF_ALLOWOTHERACCOUNTHOOK) |
                                         (Flags.dwFlags & DF_ALLOWOTHERACCOUNTHOOK);
        W32kLeaveUser();
    }
    /* TODO: WSF_VISIBLE of a window station */
    ObDereferenceObject(Object);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

/* FIXME: the argument shapes, the locker's rights and the last errors stand in until measured */
static
BOOL
W32kLockWindowStation(
    _In_ HWINSTA Handle,
    _In_ BOOLEAN Lock)
{
    PW32K_WINSTA WindowStation;
    NTSTATUS Status;
    BOOL Done = TRUE;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(Handle, WINSTA_ACCESSGLOBALATOMS | WINSTA_EXITWINDOWS, ExWindowStationObjectType,
                                       ExGetPreviousMode(), (PVOID *)&WindowStation, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    W32kEnterUserExclusive();
    if (!(WindowStation->Flags & W32K_WINSTA_INTERACTIVE))
    {
        W32kSetLastError(ERROR_INVALID_FUNCTION);
        Done = FALSE;
    }
    else if (Lock)
    {
        WindowStation->Flags |= W32K_WINSTA_LOCKED;
        WindowStation->LockProcessId = PsGetCurrentProcessId();
    }
    else if (!(WindowStation->Flags & W32K_WINSTA_LOCKED) || WindowStation->LockProcessId == PsGetCurrentProcessId())
    {
        WindowStation->Flags &= ~W32K_WINSTA_LOCKED;
        WindowStation->LockProcessId = NULL;
    }
    else
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        Done = FALSE;
    }
    W32kLeaveUser();
    ObDereferenceObject(WindowStation);
    return Done;
}

BOOL
NTAPI
NtUserLockWindowStation(
    _In_ HWINSTA Handle)
{
    return W32kLockWindowStation(Handle, TRUE);
}

BOOL
NTAPI
NtUserUnlockWindowStation(
    _In_ HWINSTA Handle)
{
    return W32kLockWindowStation(Handle, FALSE);
}

/* FIXME: the argument shape stands in until measured */
BOOL
NTAPI
NtUserTestForInteractiveUser(
    _In_ PLUID UserLuid)
{
    PW32K_WINSTA WindowStation = NULL;
    PW32K_DESKTOP Desktop;
    LUID Luid;
    BOOL Interactive = FALSE;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(UserLuid, sizeof(*UserLuid), sizeof(ULONG));
        Luid = *UserLuid;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    W32kEnterUserShared();
    Desktop = W32kSession.InputDesktop;
    if (Desktop != NULL)
        WindowStation = Desktop->WindowStation;
    if (WindowStation != NULL)
        Interactive = RtlEqualLuid(&WindowStation->UserLuid, &Luid);
    W32kLeaveUser();
    return Interactive;
}
