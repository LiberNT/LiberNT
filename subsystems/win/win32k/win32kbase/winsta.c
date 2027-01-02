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
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    PAGED_CODE();

    if (Parameters->Mode != UserMode || Parameters->Process != PsGetCurrentProcess() || W32Process == NULL)
        return STATUS_SUCCESS;
    if (Parameters->Handle == W32Process->WindowStationHandle || Parameters->Handle == W32Process->WindowStationDuplicate)
        return STATUS_ACCESS_DENIED;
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
    BOOLEAN Inserted = Parameters->Context == WindowStation;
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
            return STATUS_OBJECT_PATH_SYNTAX_BAD;
    }

    if (Parameters->ObjectType != NULL && Parameters->ObjectType != ExDesktopObjectType)
        return STATUS_OBJECT_TYPE_MISMATCH;

    W32kEnterUserShared();
    Desktop = W32kFindDesktopLocked(WindowStation, &Name);
    if (Desktop != NULL && !Inserted)
        ObReferenceObject(Desktop);
    W32kLeaveUser();

    if (Desktop == NULL)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    /* A desktop being inserted finds itself: its creator still holds the reference */
    if (Inserted)
    {
        *Parameters->Found = Desktop;
        return STATUS_SUCCESS;
    }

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
    PW32K_DESKTOP Desktop = Parameters->Object;
    BOOLEAN Gone;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Gone = Desktop->Closed && Desktop->FullState == NULL;
    if (!Gone)
        Desktop->Closed = FALSE;
    W32kLeaveUser();
    return Gone ? STATUS_OBJECT_NAME_NOT_FOUND : STATUS_SUCCESS;
}

/* A desktop handle is in use as the startup desktop of its process or as the desktop of any of its threads */
static
BOOLEAN
W32kIsDesktopHandleUsed(
    _In_ HANDLE Handle)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PLIST_ENTRY Entry;
    BOOLEAN Used;

    PAGED_CODE();

    if (W32Process == NULL || Handle == NULL)
        return FALSE;
    W32kEnterUserShared();
    Used = W32Process->StartupDesktopHandle == Handle;
    for (Entry = W32Process->Threads.Flink; !Used && Entry != &W32Process->Threads; Entry = Entry->Flink)
        Used = CONTAINING_RECORD(Entry, W32K_THREAD, ProcessLink)->DesktopHandle == Handle;
    W32kLeaveUser();
    return Used;
}

typedef struct _W32K_DESKTOP_HANDLE
{
    LIST_ENTRY Link;
    HANDLE Handle;
} W32K_DESKTOP_HANDLE, *PW32K_DESKTOP_HANDLE;

static
PW32K_DESKTOP_HANDLE
W32kFindDesktopHandleLocked(
    _In_ PW32K_PROCESS W32Process,
    _In_ HANDLE Handle)
{
    PW32K_DESKTOP_HANDLE Entry;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());

    for (Link = W32Process->DesktopHandles.Flink; Link != &W32Process->DesktopHandles; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, W32K_DESKTOP_HANDLE, Link);
        if (Entry->Handle == Handle)
            return Entry;
    }
    return NULL;
}

/* A duplicate of such a handle is not marked, and NtClose closes it. Without memory the handle stays unmarked too */
static
VOID
W32kMarkDesktopHandle(
    _In_ HANDLE Handle)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PW32K_DESKTOP_HANDLE Entry;

    PAGED_CODE();
    ASSERT(Handle != NULL);

    if (W32Process == NULL)
        return;
    Entry = ExAllocatePoolZero(PagedPool, sizeof(*Entry), W32K_TAG_NAME);
    if (Entry == NULL)
        return;
    Entry->Handle = Handle;
    W32kEnterUserExclusive();
    if (W32kFindDesktopHandleLocked(W32Process, Handle) == NULL)
    {
        InsertTailList(&W32Process->DesktopHandles, &Entry->Link);
        Entry = NULL;
    }
    W32kLeaveUser();
    if (Entry != NULL)
        ExFreePoolWithTag(Entry, W32K_TAG_NAME);
}

static
BOOLEAN
W32kUnmarkDesktopHandle(
    _In_ HANDLE Handle)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PW32K_DESKTOP_HANDLE Entry;

    PAGED_CODE();

    if (W32Process == NULL)
        return FALSE;
    W32kEnterUserExclusive();
    Entry = W32kFindDesktopHandleLocked(W32Process, Handle);
    if (Entry != NULL)
        RemoveEntryList(&Entry->Link);
    W32kLeaveUser();
    if (Entry == NULL)
        return FALSE;
    ExFreePoolWithTag(Entry, W32K_TAG_NAME);
    return TRUE;
}

VOID
W32kFreeDesktopHandles(
    _Inout_ PW32K_PROCESS W32Process)
{
    PAGED_CODE();
    ASSERT(IsListEmpty(&W32Process->Threads));

    while (!IsListEmpty(&W32Process->DesktopHandles))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&W32Process->DesktopHandles), W32K_DESKTOP_HANDLE, Link), W32K_TAG_NAME);
}

NTSTATUS
NTAPI
W32kDesktopOkToClose(
    _In_ PW32_OBJECT_OK_TO_CLOSE_CALLOUT Parameters)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    BOOLEAN Marked;

    PAGED_CODE();

    if (Parameters->Mode != UserMode || Parameters->Process != PsGetCurrentProcess() || W32Process == NULL)
        return STATUS_SUCCESS;
    W32kEnterUserShared();
    Marked = W32kFindDesktopHandleLocked(W32Process, Parameters->Handle) != NULL;
    W32kLeaveUser();
    return Marked || W32kIsDesktopHandleUsed(Parameters->Handle) ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;
}

static
BOOLEAN
W32kHasDesktopThreads(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_PROCESS W32Process;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (W32Process = W32kNextSessionProcess(NULL); W32Process != NULL; W32Process = W32kNextSessionProcess(W32Process))
    {
        for (Entry = W32Process->Threads.Flink; Entry != &W32Process->Threads; Entry = Entry->Flink)
        {
            if (CONTAINING_RECORD(Entry, W32K_THREAD, ProcessLink)->Desktop == Desktop)
                return TRUE;
        }
    }
    return FALSE;
}

/* The windows of a desktop go with its last handle, or with the last thread that is on it after that */
VOID
W32kRetireDesktop(
    _Inout_ PW32K_DESKTOP Desktop)
{
    PAGED_CODE();
    ASSERT(!W32kIsUserLockedExclusive());

    W32kEnterUserExclusive();
    if (!Desktop->Closed || Desktop->FullState == NULL || Desktop == W32kSession.InputDesktop ||
        W32kHasDesktopThreads(Desktop))
    {
        W32kLeaveUser();
        return;
    }
    ASSERT(IsListEmpty(&Desktop->WindowStationLink));
    if (W32kFullCallbacks.DesktopDelete != NULL)
        W32kFullCallbacks.DesktopDelete(Desktop);
    ASSERT(Desktop->FullState == NULL);
    W32kLeaveUser();

    W32kUnmapViewsOfDesktop(Desktop);
}

/* The input goes to another desktop; the reference of the one that had it goes to the caller */
static
PW32K_DESKTOP
W32kMoveInputToDesktop(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_DESKTOP Previous = W32kSession.InputDesktop;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Desktop->FullState != NULL);
    ASSERT(!Desktop->Closed);

    W32kSession.InputDesktop = Desktop;
    W32kKeyStateChanged();
    W32kEndCursorClip();
    if (Previous != Desktop && W32kFullCallbacks.InputDesktopSwitched != NULL)
        W32kFullCallbacks.InputDesktopSwitched(Desktop);
    return Previous;
}

static
VOID
W32kUnlinkDesktop(
    _Inout_ PW32K_DESKTOP Desktop)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!IsListEmpty(&Desktop->WindowStationLink));
    ASSERT(!IsListEmpty(&Desktop->SessionLink));

    RemoveEntryList(&Desktop->WindowStationLink);
    InitializeListHead(&Desktop->WindowStationLink);
    RemoveEntryList(&Desktop->SessionLink);
    InitializeListHead(&Desktop->SessionLink);
}

/* The input of a closed desktop goes to the newest one that is left, if there is one */
static
PW32K_DESKTOP
W32kLeaveClosedInputDesktop(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_DESKTOP Next;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Desktop->Closed);
    ASSERT(IsListEmpty(&Desktop->WindowStationLink));

    if (Desktop != W32kSession.InputDesktop || Desktop->WindowStation == NULL)
        return NULL;
    for (Entry = Desktop->WindowStation->Desktops.Flink; Entry != &Desktop->WindowStation->Desktops; Entry = Entry->Flink)
    {
        Next = CONTAINING_RECORD(Entry, W32K_DESKTOP, WindowStationLink);
        ASSERT(!Next->Closed);
        if (Next->FullState != NULL && ObReferenceObjectSafeWithTag(Next, W32K_TAG_NAME))
            return W32kMoveInputToDesktop(Next);
    }
    return NULL;
}

NTSTATUS
NTAPI
W32kDesktopClose(
    _In_ PW32_OBJECT_CLOSE_CALLOUT Parameters)
{
    PW32K_DESKTOP Desktop = Parameters->Object;
    PW32K_DESKTOP Left;

    PAGED_CODE();
    ASSERT(Desktop != NULL);

    if (Parameters->SystemHandles != 1)
        return STATUS_SUCCESS;
    W32kEnterUserExclusive();
    Desktop->Closed = TRUE;
    W32kUnlinkDesktop(Desktop);
    Left = W32kLeaveClosedInputDesktop(Desktop);
    ASSERT(Left == NULL || Left == Desktop);
    W32kLeaveUser();
    W32kRetireDesktop(Desktop);
    if (Left != NULL)
        ObDereferenceObject(Left);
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
        /* A closed desktop has left the list already */
        if (!IsListEmpty(&Desktop->WindowStationLink))
            W32kUnlinkDesktop(Desktop);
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
    W32kSetLastError(ERROR_SUCCESS);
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
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    PAGED_CODE();

    if (W32Process != NULL && WindowStation != NULL &&
        (WindowStation == W32Process->WindowStationHandle || WindowStation == W32Process->WindowStationDuplicate))
    {
        W32kSetLastError(ERROR_BUSY);
        return FALSE;
    }
    return W32kCloseUserObjectHandle(WindowStation, ExWindowStationObjectType);
}

HWINSTA
NTAPI
NtUserGetProcessWindowStation(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    HANDLE Handle;

    PAGED_CODE();

    Handle = W32Process != NULL ? W32Process->WindowStationHandle : NULL;
    if (Handle == NULL)
        W32kSetLastError(ERROR_INVALID_HANDLE);

    return (HWINSTA)Handle;
}

/* The process keeps a handle of its own to its window station, next to the one it was given */
static
NTSTATUS
W32kAdoptWindowStation(
    _Inout_ PW32K_PROCESS W32Process,
    _In_ PW32K_WINSTA WindowStation,
    _In_ HANDLE Handle,
    _In_ ACCESS_MASK Access)
{
    PW32K_WINSTA Previous;
    HANDLE Duplicate, PreviousDuplicate;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());
    ASSERT(W32Process == W32kGetCurrentProcess());
    ASSERT(Handle != NULL);

    Status = ObOpenObjectByPointer(WindowStation, 0, NULL, Access, ExWindowStationObjectType, KernelMode, &Duplicate);
    if (!NT_SUCCESS(Status))
        return Status;

    ObReferenceObject(WindowStation);
    W32kEnterUserExclusive();
    if (W32Process->WindowStation != NULL && W32Process->WindowStation != WindowStation &&
        W32kFullCallbacks.WindowStationLeaving != NULL)
        W32kFullCallbacks.WindowStationLeaving(W32Process);
    ASSERT(W32kIsUserLockedExclusive());
    Previous = W32Process->WindowStation;
    PreviousDuplicate = W32Process->WindowStationDuplicate;
    W32Process->WindowStation = WindowStation;
    W32Process->WindowStationHandle = Handle;
    W32Process->WindowStationDuplicate = Duplicate;
    W32Process->WindowStationAccess = Access;
    PsSetProcessWindowStation(PsGetCurrentProcess(), Duplicate);
    W32kLeaveUser();

    if (PreviousDuplicate != NULL)
        ObCloseHandle(PreviousDuplicate, UserMode);
    if (Previous != NULL)
        ObDereferenceObject(Previous);
    return STATUS_SUCCESS;
}

BOOL
NTAPI
NtUserSetProcessWindowStation(
    _In_ HWINSTA WindowStationHandle)
{
    OBJECT_HANDLE_INFORMATION HandleInformation;
    PW32K_PROCESS W32Process;
    PW32K_WINSTA WindowStation;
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

    Status = W32kAdoptWindowStation(W32Process, WindowStation, WindowStationHandle, HandleInformation.GrantedAccess);
    ObDereferenceObject(WindowStation);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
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
        if (Captured.Length == 0)
            _SEH2_YIELD(return STATUS_OBJECT_TYPE_MISMATCH);
        if (Captured.Length % sizeof(WCHAR) != 0 ||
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
            return STATUS_OBJECT_PATH_SYNTAX_BAD;
        }
    }

    return STATUS_SUCCESS;
}

/* Opens the desktop of a window station or creates it; the window station reference and the name buffer are used up */
static
NTSTATUS
W32kCreateStationDesktop(
    _In_ PW32K_WINSTA WindowStation,
    _In_ PUNICODE_STRING Name,
    _In_opt_ PSECURITY_DESCRIPTOR Descriptor,
    _In_ ULONG Attributes,
    _In_ ULONG Flags,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG HeapSize,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES KernelAttributes;
    PW32K_DESKTOP Desktop;
    PW32K_DESKTOP Existing;
    PSECURITY_DESCRIPTOR Assigned;
    HANDLE Root;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Name->Buffer != NULL);
    ASSERT(!W32kIsUserLocked());

    *Handle = NULL;
    W32kEnterUserShared();
    Existing = W32kFindDesktopLocked(WindowStation, Name);
    if (Existing != NULL)
        ObReferenceObject(Existing);
    W32kLeaveUser();

    if (Existing != NULL)
    {
        ExFreePoolWithTag(Name->Buffer, W32K_TAG_NAME);
        ObDereferenceObject(WindowStation);
        Status = ObOpenObjectByPointer(Existing, Attributes & OBJ_INHERIT, NULL, DesiredAccess,
                                       ExDesktopObjectType, PreviousMode, Handle);
        ObDereferenceObject(Existing);
        return Status;
    }

    Status = W32kAssignChildDescriptor(WindowStation, Descriptor, FALSE, &W32kDesktopMapping, &Assigned);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name->Buffer, W32K_TAG_NAME);
        ObDereferenceObject(WindowStation);
        return Status;
    }

    /* The object carries the name of the desktop, which its window station finds when it is inserted */
    Status = ObOpenObjectByPointer(WindowStation, 0, NULL, 0, ExWindowStationObjectType, KernelMode, &Root);
    if (!NT_SUCCESS(Status))
    {
        SeDeassignSecurity(&Assigned);
        ExFreePoolWithTag(Name->Buffer, W32K_TAG_NAME);
        ObDereferenceObject(WindowStation);
        return Status;
    }
    InitializeObjectAttributes(&KernelAttributes, Name, Attributes & OBJ_INHERIT, Root, Assigned);
    Status = ObCreateObject(KernelMode, ExDesktopObjectType, &KernelAttributes, PreviousMode, WindowStation,
                            sizeof(W32K_DESKTOP), 0, 0, (PVOID *)&Desktop);
    SeDeassignSecurity(&Assigned);
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(Root, KernelMode);
        ExFreePoolWithTag(Name->Buffer, W32K_TAG_NAME);
        ObDereferenceObject(WindowStation);
        return Status;
    }

    RtlZeroMemory(Desktop, sizeof(*Desktop));
    Desktop->SessionId = W32kSession.SessionId;
    Desktop->Flags = Flags;
    Desktop->HeapSize = (HeapSize != 0) ? HeapSize : W32K_DEFAULT_DESKTOP_HEAP;
    Desktop->Name = *Name;
    InitializeListHead(&Desktop->WindowStationLink);
    InitializeListHead(&Desktop->SessionLink);

    Status = W32kCreateDesktopHeap(Desktop);
    if (NT_SUCCESS(Status) && W32kFullCallbacks.DesktopCreate != NULL)
    {
        W32kEnterUserExclusive();
        Status = W32kFullCallbacks.DesktopCreate(Desktop);
        W32kLeaveUser();
    }
    if (!NT_SUCCESS(Status))
    {
        ObCloseHandle(Root, KernelMode);
        ObDereferenceObject(Desktop);
        ObDereferenceObject(WindowStation);
        return Status;
    }

    W32kEnterUserExclusive();
    Existing = W32kFindDesktopLocked(WindowStation, Name);
    if (Existing == NULL)
    {
        Desktop->WindowStation = WindowStation;
        InsertHeadList(&WindowStation->Desktops, &Desktop->WindowStationLink);
        InsertHeadList(&W32kSession.Desktops, &Desktop->SessionLink);
    }
    else
    {
        ObReferenceObject(Existing);
    }
    W32kLeaveUser();

    if (Existing != NULL)
    {
        ObCloseHandle(Root, KernelMode);
        ObDereferenceObject(Desktop);
        ObDereferenceObject(WindowStation);
        Status = ObOpenObjectByPointer(Existing, Attributes & OBJ_INHERIT, NULL, DesiredAccess,
                                       ExDesktopObjectType, PreviousMode, Handle);
        ObDereferenceObject(Existing);
        return Status;
    }

    Status = ObInsertObject(Desktop, NULL, DesiredAccess, 0, NULL, Handle);
    ObCloseHandle(Root, KernelMode);
    return Status;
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
    PW32K_WINSTA WindowStation;
    PSECURITY_DESCRIPTOR Captured;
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

    Status = W32kCaptureDescriptor(ObjectAttributes, PreviousMode, &Captured);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name.Buffer, W32K_TAG_NAME);
        ObDereferenceObject(WindowStation);
        W32kSetLastNtError(Status);
        return NULL;
    }
    Status = W32kCreateStationDesktop(WindowStation, &Name, Captured, Attributes, Flags, DesiredAccess, HeapSize,
                                      PreviousMode, &Handle);
    if (Captured != NULL)
        SeReleaseSecurityDescriptor(Captured, PreviousMode, TRUE);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    W32kMarkDesktopHandle(Handle);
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
                                DesiredAccess | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS, NULL, &Handle);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }

    W32kMarkDesktopHandle(Handle);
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
    BOOLEAN Closed;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Flags);

    W32kEnterUserShared();
    Desktop = W32kIsOnInteractiveStation() ? W32kSession.InputDesktop : NULL;
    Closed = Desktop != NULL && Desktop->Closed;
    if (Closed)
        Desktop = NULL;
    if (Desktop != NULL)
        ObReferenceObject(Desktop);
    W32kLeaveUser();

    if (Desktop == NULL)
    {
        W32kSetLastError(Closed ? ERROR_ACCESS_DENIED : ERROR_INVALID_FUNCTION);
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

    W32kMarkDesktopHandle(Handle);
    return (HDESK)Handle;
}

BOOL
NTAPI
NtUserCloseDesktop(
    _In_ HDESK Desktop)
{
    BOOLEAN Marked;
    BOOL Closed;

    PAGED_CODE();

    if (W32kIsDesktopHandleUsed(Desktop))
    {
        W32kSetLastError(ERROR_BUSY);
        return FALSE;
    }
    Marked = W32kUnmarkDesktopHandle(Desktop);
    Closed = W32kCloseUserObjectHandle(Desktop, ExDesktopObjectType);
    if (!Closed && Marked)
        W32kMarkDesktopHandle(Desktop);
    return Closed;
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
    BOOLEAN Denied = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kLookupSessionThread(ThreadId, &Thread);
    if (!NT_SUCCESS(Status))
        return NULL;

    W32kEnterUserShared();
    W32Thread = PsGetThreadWin32Thread(Thread);
    if (W32Thread != NULL && W32Thread->Desktop != NULL)
    {
        if (PsGetThreadProcess(Thread) == PsGetCurrentProcess())
        {
            Handle = W32Thread->DesktopHandle;
        }
        else if (W32Thread->DesktopHandle == NULL)
        {
            Denied = TRUE;
        }
        else
        {
            Desktop = W32Thread->Desktop;
            ObReferenceObject(Desktop);
        }
    }
    else if (PsGetThreadProcess(Thread) == PsGetCurrentProcess() && W32kGetCurrentProcess() != NULL)
    {
        Handle = W32kGetCurrentProcess()->StartupDesktopHandle;
    }
    else if (W32Thread != NULL && PsGetThreadProcess(Thread) != PsGetCurrentProcess())
    {
        Denied = TRUE;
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
        W32kSetLastError(Denied ? ERROR_ACCESS_DENIED : ERROR_INVALID_HANDLE);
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
W32kIsOnInteractiveStation(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (W32Process == NULL)
        return FALSE;
    if (W32Process->Flags & W32K_PROCESS_CSRSS)
        return TRUE;
    return W32Process->WindowStation != NULL && (W32Process->WindowStation->Flags & W32K_WINSTA_INTERACTIVE) != 0;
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

/* The desktops of a window station form a ring that ends at the one it started from */
PW32K_DESKTOP
NTAPI
W32kNextDesktop(
    _In_ PW32K_DESKTOP Desktop)
{
    PW32K_WINSTA WindowStation = Desktop->WindowStation;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    if (WindowStation == NULL || IsListEmpty(&Desktop->WindowStationLink))
        return Desktop;
    Entry = Desktop->WindowStationLink.Flink;
    if (Entry == &WindowStation->Desktops)
        Entry = Entry->Flink;
    return CONTAINING_RECORD(Entry, W32K_DESKTOP, WindowStationLink);
}

static
PW32K_WINSTA
W32kReferenceInteractiveStation(VOID)
{
    OBJECT_ATTRIBUTES Attributes;
    PW32K_WINSTA WindowStation;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&Attributes, (PUNICODE_STRING)&W32kInteractiveName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               W32kSession.WindowStationsDirectory, NULL);
    Status = ObOpenObjectByName(&Attributes, ExWindowStationObjectType, KernelMode, NULL, 0, NULL, &Handle);
    if (!NT_SUCCESS(Status))
        return NULL;
    Status = ObReferenceObjectByHandle(Handle, 0, ExWindowStationObjectType, KernelMode, (PVOID *)&WindowStation, NULL);
    ZwClose(Handle);
    return NT_SUCCESS(Status) ? WindowStation : NULL;
}

/* A process outside the interactive logon gets the window station of its own logon, made with a Default desktop */
static
NTSTATUS
W32kCreateLogonStation(
    _In_ PUNICODE_STRING Name)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING DesktopName;
    PW32K_WINSTA WindowStation;
    HANDLE Handle, DesktopHandle;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&Attributes, Name, OBJ_CASE_INSENSITIVE | OBJ_OPENIF, W32kSession.WindowStationsDirectory, NULL);
    Status = W32kCreateSessionWindowStation(&Attributes, KernelMode, Attributes.Attributes, Name, MAXIMUM_ALLOWED, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(Handle, 0, ExWindowStationObjectType, KernelMode, (PVOID *)&WindowStation, NULL);
    if (NT_SUCCESS(Status))
    {
        DesktopName.Length = sizeof(L"Default") - sizeof(UNICODE_NULL);
        DesktopName.MaximumLength = sizeof(L"Default");
        DesktopName.Buffer = ExAllocatePoolWithTag(PagedPool, DesktopName.MaximumLength, W32K_TAG_NAME);
        if (DesktopName.Buffer == NULL)
        {
            ObDereferenceObject(WindowStation);
            Status = STATUS_NO_MEMORY;
        }
        else
        {
            RtlCopyMemory(DesktopName.Buffer, L"Default", DesktopName.MaximumLength);
            Status = W32kCreateStationDesktop(WindowStation, &DesktopName, NULL, 0, 0, MAXIMUM_ALLOWED, 0, KernelMode,
                                              &DesktopHandle);
        }
    }
    /* The process finds both by name and keeps those handles; these stay open with it so that neither goes meanwhile */
    if (!NT_SUCCESS(Status))
        ObCloseHandle(Handle, KernelMode);
    return Status;
}

NTSTATUS
W32kConnectThreadDesktop(
    _Inout_ PW32K_THREAD W32Thread)
{
    PW32K_PROCESS W32Process = W32Thread->Process;
    WCHAR Startup[MAX_PATH];
    WCHAR LogonName[RTL_NUMBER_OF(L"Service-0xffffffff-ffffffff$")];
    UNICODE_STRING WindowStationName, DesktopName;
    PW32K_WINSTA Interactive;
    PW32K_WINSTA WindowStation = NULL;
    PW32K_DESKTOP Desktop;
    HANDLE WindowStationHandle = NULL, DesktopHandle;
    PACCESS_TOKEN Token;
    PWCHAR Separator;
    BOOLEAN Chosen = FALSE;
    LUID Logon;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32Thread->Thread == PsGetCurrentThread());
    ASSERT(!W32kIsUserLocked());

    if (W32Thread->Desktop != NULL || (W32Process->Flags & W32K_PROCESS_CSRSS) ||
        W32kSession.WindowStationsDirectory == NULL)
    {
        return STATUS_SUCCESS;
    }

    W32kEnterUserExclusive();
    if (W32Process->StartupDesktop != NULL)
    {
        ObReferenceObject(W32Process->StartupDesktop);
        W32Thread->Desktop = W32Process->StartupDesktop;
        W32Thread->DesktopHandle = W32Process->StartupDesktopHandle;
        W32kPublishClientInfo(W32Thread);
        W32kLeaveUser();
        return STATUS_SUCCESS;
    }
    WindowStation = W32Process->WindowStation;
    if (WindowStation != NULL)
        ObReferenceObject(WindowStation);
    W32kLeaveUser();
    /* A process that chose its window station itself, such as the logon process, may still have no desktop there */
    Chosen = WindowStation != NULL;

    W32kReadStartupDesktop(Startup, RTL_NUMBER_OF(Startup));
    Separator = wcsrchr(Startup, OBJ_NAME_PATH_SEPARATOR);
    if (Separator != NULL)
    {
        *Separator = UNICODE_NULL;
        RtlInitUnicodeString(&WindowStationName, Startup);
        RtlInitUnicodeString(&DesktopName, Separator + 1);
        if (!Chosen && (WindowStationName.Length == 0 || DesktopName.Length == 0))
            return STATUS_OBJECT_NAME_INVALID;
    }
    else
    {
        RtlInitUnicodeString(&WindowStationName, NULL);
        RtlInitUnicodeString(&DesktopName, Startup);
    }
    if (DesktopName.Length == 0)
        RtlInitUnicodeString(&DesktopName, L"Default");

    if (WindowStation == NULL)
    {
        /* Until the logon process has made the interactive window station there is nothing to connect to */
        Interactive = W32kReferenceInteractiveStation();
        if (Interactive == NULL)
            return STATUS_SUCCESS;
        if (WindowStationName.Length == 0)
        {
            Token = PsReferencePrimaryToken(PsGetCurrentProcess());
            Status = SeQueryAuthenticationIdToken(Token, &Logon);
            PsDereferencePrimaryToken(Token);
            if (!NT_SUCCESS(Status))
            {
                ObDereferenceObject(Interactive);
                return Status;
            }
            /* Outside session 0 the DACL of the interactive window station decides who gets in, not the logon */
            if (PsGetCurrentProcessSessionId() != 0 || RtlEqualLuid(&Logon, &Interactive->UserLuid))
            {
                WindowStationName = W32kInteractiveName;
            }
            else
            {
                Status = RtlStringCbPrintfW(LogonName, sizeof(LogonName), L"Service-0x%x-%x$", Logon.HighPart, Logon.LowPart);
                ASSERT(NT_SUCCESS(Status));
                RtlInitUnicodeString(&WindowStationName, LogonName);
                Status = W32kCreateLogonStation(&WindowStationName);
                if (!NT_SUCCESS(Status))
                {
                    ObDereferenceObject(Interactive);
                    return Status;
                }
            }
        }
        ObDereferenceObject(Interactive);

        Status = W32kOpenUserObjectByName(W32kSession.WindowStationsDirectory, &WindowStationName,
                                          ExWindowStationObjectType, (PVOID *)&WindowStation, &WindowStationHandle);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = W32kAdoptWindowStation(W32Process, WindowStation, WindowStationHandle,
                                        W32kHandleGrantedAccess(WindowStationHandle, ExWindowStationObjectType));
        if (!NT_SUCCESS(Status))
        {
            ObCloseHandle(WindowStationHandle, UserMode);
            ObDereferenceObject(WindowStation);
            return Status;
        }
    }

    Status = ObOpenObjectByPointer(WindowStation, OBJ_KERNEL_HANDLE, NULL, 0, ExWindowStationObjectType, KernelMode,
                                   &WindowStationHandle);
    ObDereferenceObject(WindowStation);
    if (!NT_SUCCESS(Status))
        return Chosen ? STATUS_SUCCESS : Status;
    Status = W32kOpenUserObjectByName(WindowStationHandle, &DesktopName, ExDesktopObjectType, (PVOID *)&Desktop,
                                      &DesktopHandle);
    ZwClose(WindowStationHandle);
    if (!NT_SUCCESS(Status))
        return Chosen ? STATUS_SUCCESS : Status;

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
    return STATUS_SUCCESS;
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
    if (Desktop->FullState == NULL)
    {
        W32kLeaveUser();
        ObDereferenceObject(Desktop);
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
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
    W32kKeyStateChanged();
    W32kPublishClientInfo(W32Thread);
    if (Previous != Desktop && W32kFullCallbacks.ThreadDesktopChanged != NULL)
        W32kFullCallbacks.ThreadDesktopChanged(W32Thread);
    W32kLeaveUser();

    if (Previous != NULL)
    {
        W32kRetireDesktop(Previous);
        ObDereferenceObject(Previous);
    }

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

    if (Desktop->FullState == NULL || Desktop->Closed)
    {
        W32kLeaveUser();
        ObDereferenceObject(Desktop);
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    Previous = W32kMoveInputToDesktop(Desktop);
    W32kLeaveUser();

    if (Previous != NULL)
    {
        W32kRetireDesktop(Previous);
        ObDereferenceObject(Previous);
    }

    return TRUE;
}

PVOID
NTAPI
W32kGlobalAtomTableCallout(VOID)
{
    PAGED_CODE();
    ASSERT(W32kSession.AtomTable != NULL);

    return (W32kGetCurrentProcess() != NULL) ? W32kSession.AtomTable : NULL;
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

/* The global atom table, which GlobalAddAtom and window property names share: one for every window station of the session */
PVOID
NTAPI
W32kWindowStationAtomTable(
    _In_ PW32K_WINSTA WindowStation)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(WindowStation != NULL);
    ASSERT(W32kSession.AtomTable != NULL);
    UNREFERENCED_PARAMETER(WindowStation);

    return W32kSession.AtomTable;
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

    _SEH2_TRY
    {
        if (Length != 0)
            ProbeForWrite(UserInfo, Length, sizeof(UCHAR));
        if (UserNeeded != NULL)
            ProbeForWrite(UserNeeded, sizeof(*UserNeeded), sizeof(UCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    Status = W32kReferenceWindowStationOrDesktop(Handle, &Object, &IsDesktop, &HandleInfo);
    if (Status == STATUS_OBJECT_TYPE_MISMATCH)
    {
        Object = NULL;
        IsDesktop = FALSE;
        Index = 0;
    }
    else if (!NT_SUCCESS(Status))
    {
        /* A handle that names nothing fails without a last error */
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
                Status = STATUS_OBJECT_TYPE_MISMATCH;
                break;
            }
            Value = Desktop->HeapSize / 1024;
            Data = &Value;
            DataLength = sizeof(Value);
            break;

        case UOI_IO:
            if (Desktop == NULL)
            {
                Status = STATUS_OBJECT_TYPE_MISMATCH;
                break;
            }
            W32kEnterUserShared();
            Value = W32kSession.InputDesktop == Desktop;
            W32kLeaveUser();
            Data = &Value;
            DataLength = sizeof(BOOL);
            break;

        default:
            if (NT_SUCCESS(Status))
                Status = STATUS_INVALID_PARAMETER;
            break;
    }
    if (Object != NULL)
        ObDereferenceObject(Object);
    ASSERT(NT_SUCCESS(Status) || DataLength == 0);

    _SEH2_TRY
    {
        if (UserNeeded != NULL)
            RtlCopyMemory(UserNeeded, &DataLength, sizeof(DataLength));
        if (Status == STATUS_OBJECT_TYPE_MISMATCH)
        {
            W32kSetLastError(ERROR_INVALID_FUNCTION);
            Result = FALSE;
        }
        else if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            Result = FALSE;
        }
        else if (Length < DataLength)
        {
            W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
            Result = FALSE;
        }
        else if (DataLength != 0)
        {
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
