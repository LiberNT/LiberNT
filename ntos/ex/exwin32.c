/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Desktop and window station object types the window manager fills
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

POBJECT_TYPE ExWindowStationObjectType = NULL;
POBJECT_TYPE ExDesktopObjectType = NULL;
POBJECT_TYPE ExCompositionObjectType = NULL;
POBJECT_TYPE ExRawInputManagerObjectType = NULL;
POBJECT_TYPE ExCoreMessagingObjectType = NULL;
POBJECT_TYPE ExActivationObjectType = NULL;

/*
 * The kernel owns these two object types, but everything they mean lives in the
 * window manager. These hold what it gave us to call; until it has given us
 * anything, the methods do nothing and say yes.
 */
PKWIN32_SESSION_CALLOUT ExpDesktopObjectOpen = NULL;
PKWIN32_SESSION_CALLOUT ExpDesktopObjectOkToClose = NULL;
PKWIN32_SESSION_CALLOUT ExpDesktopObjectClose = NULL;
PKWIN32_SESSION_CALLOUT ExpDesktopObjectDelete = NULL;

PKWIN32_SESSION_CALLOUT ExpWindowStationObjectOpen = NULL;
PKWIN32_SESSION_CALLOUT ExpWindowStationObjectOkToClose = NULL;
PKWIN32_SESSION_CALLOUT ExpWindowStationObjectClose = NULL;
PKWIN32_SESSION_CALLOUT ExpWindowStationObjectDelete = NULL;
PKWIN32_SESSION_CALLOUT ExpWindowStationObjectParse = NULL;

#define EXP_WINSTA_ENUMDESKTOPS 0x0001
#define EXP_WINSTA_READATTRIBUTES 0x0002
#define EXP_WINSTA_ACCESSCLIPBOARD 0x0004
#define EXP_WINSTA_CREATEDESKTOP 0x0008
#define EXP_WINSTA_WRITEATTRIBUTES 0x0010
#define EXP_WINSTA_ACCESSGLOBALATOMS 0x0020
#define EXP_WINSTA_EXITWINDOWS 0x0040
#define EXP_WINSTA_ENUMERATE 0x0100
#define EXP_WINSTA_READSCREEN 0x0200
#define EXP_WINSTA_ALL_ACCESS 0x037F

#define EXP_DESKTOP_READOBJECTS 0x0001
#define EXP_DESKTOP_CREATEWINDOW 0x0002
#define EXP_DESKTOP_CREATEMENU 0x0004
#define EXP_DESKTOP_HOOKCONTROL 0x0008
#define EXP_DESKTOP_JOURNALRECORD 0x0010
#define EXP_DESKTOP_JOURNALPLAYBACK 0x0020
#define EXP_DESKTOP_ENUMERATE 0x0040
#define EXP_DESKTOP_WRITEOBJECTS 0x0080
#define EXP_DESKTOP_SWITCHDESKTOP 0x0100
#define EXP_DESKTOP_ALL_ACCESS 0x01FF

C_ASSERT((EXP_WINSTA_ENUMDESKTOPS | EXP_WINSTA_READATTRIBUTES | EXP_WINSTA_ACCESSCLIPBOARD | EXP_WINSTA_CREATEDESKTOP |
          EXP_WINSTA_WRITEATTRIBUTES | EXP_WINSTA_ACCESSGLOBALATOMS | EXP_WINSTA_EXITWINDOWS | EXP_WINSTA_ENUMERATE |
          EXP_WINSTA_READSCREEN) == EXP_WINSTA_ALL_ACCESS);
C_ASSERT((EXP_DESKTOP_READOBJECTS | EXP_DESKTOP_CREATEWINDOW | EXP_DESKTOP_CREATEMENU | EXP_DESKTOP_HOOKCONTROL |
          EXP_DESKTOP_JOURNALRECORD | EXP_DESKTOP_JOURNALPLAYBACK | EXP_DESKTOP_ENUMERATE | EXP_DESKTOP_WRITEOBJECTS |
          EXP_DESKTOP_SWITCHDESKTOP) == EXP_DESKTOP_ALL_ACCESS);

GENERIC_MAPPING ExpWindowStationMapping =
{
    STANDARD_RIGHTS_READ | EXP_WINSTA_ENUMDESKTOPS | EXP_WINSTA_ENUMERATE | EXP_WINSTA_READATTRIBUTES |
        EXP_WINSTA_READSCREEN,
    STANDARD_RIGHTS_WRITE | EXP_WINSTA_ACCESSCLIPBOARD | EXP_WINSTA_CREATEDESKTOP | EXP_WINSTA_WRITEATTRIBUTES,
    STANDARD_RIGHTS_EXECUTE | EXP_WINSTA_ACCESSGLOBALATOMS | EXP_WINSTA_EXITWINDOWS,
    STANDARD_RIGHTS_REQUIRED | EXP_WINSTA_ALL_ACCESS
};

static GENERIC_MAPPING ExpCompositionMapping =
{
    STANDARD_RIGHTS_READ | 0x1,
    STANDARD_RIGHTS_WRITE | 0x2,
    STANDARD_RIGHTS_EXECUTE,
    STANDARD_RIGHTS_REQUIRED | 0x3
};

static GENERIC_MAPPING ExpStandardMapping =
{
    STANDARD_RIGHTS_READ,
    STANDARD_RIGHTS_WRITE,
    STANDARD_RIGHTS_EXECUTE,
    STANDARD_RIGHTS_REQUIRED
};

GENERIC_MAPPING ExpDesktopMapping =
{
    STANDARD_RIGHTS_READ | EXP_DESKTOP_ENUMERATE | EXP_DESKTOP_READOBJECTS,
    STANDARD_RIGHTS_WRITE | EXP_DESKTOP_CREATEMENU | EXP_DESKTOP_CREATEWINDOW | EXP_DESKTOP_HOOKCONTROL |
        EXP_DESKTOP_JOURNALPLAYBACK | EXP_DESKTOP_JOURNALRECORD | EXP_DESKTOP_WRITEOBJECTS,
    STANDARD_RIGHTS_EXECUTE | EXP_DESKTOP_SWITCHDESKTOP,
    STANDARD_RIGHTS_REQUIRED | EXP_DESKTOP_ALL_ACCESS
};

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Every method goes out to the window manager through here, in the session the
 * object belongs to, because the window manager keeps its state per session.
 */
NTSTATUS
NTAPI
ExpWin32SessionCallout(
    _In_ PVOID Object,
    _In_opt_ PKWIN32_SESSION_CALLOUT Callout,
    _In_ PVOID Parameters)
{
    KAPC_STATE ApcState;
    PVOID Session;
    ULONG SessionId;
    NTSTATUS Status;

    if (Callout == NULL)
    {
        return STATUS_SUCCESS;
    }

    /* The window manager puts the session of a window station or desktop first in its body */
    SessionId = *(PULONG)Object;
    if (MmGetSessionIdEx(PsGetCurrentProcess()) == SessionId)
    {
        return Callout(Parameters);
    }

    Session = MmGetSessionById(SessionId);
    if (Session == NULL)
    {
        return STATUS_SUCCESS;
    }
    Status = MmAttachSession(Session, &ApcState);
    if (NT_SUCCESS(Status))
    {
        Status = Callout(Parameters);
        MmDetachSession(Session, &ApcState);
    }
    else
    {
        Status = STATUS_SUCCESS;
    }
    MmQuitNextSession(Session);
    return Status;
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
ExpWindowStationOpen(
    _In_ OB_OPEN_REASON OpenReason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _Inout_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount)
{
    WIN32_OPENMETHOD_PARAMETERS Parameters;

    Parameters.OpenReason = OpenReason;
    Parameters.AccessMode = AccessMode;
    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.GrantedAccess = GrantedAccess;
    Parameters.HandleCount = HandleCount;

    return ExpWin32SessionCallout(Object, ExpWindowStationObjectOpen, &Parameters);
}

BOOLEAN
NTAPI
ExpWindowStationOkToClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    WIN32_OKAYTOCLOSEMETHOD_PARAMETERS Parameters;

    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.Handle = Handle;
    Parameters.PreviousMode = PreviousMode;

    return NT_SUCCESS(ExpWin32SessionCallout(
                          Object, ExpWindowStationObjectOkToClose,
                          &Parameters));
}

VOID
NTAPI
ExpWindowStationClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    WIN32_CLOSEMETHOD_PARAMETERS Parameters;

    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.ProcessHandleCount = ProcessHandleCount;
    Parameters.SystemHandleCount = SystemHandleCount;

    ExpWin32SessionCallout(Object, ExpWindowStationObjectClose, &Parameters);
}

VOID
NTAPI
ExpWinStaObjectDelete(
    _In_ PVOID Object)
{
    WIN32_DELETEMETHOD_PARAMETERS Parameters;

    Parameters.Object = Object;

    ExpWin32SessionCallout(Object, ExpWindowStationObjectDelete, &Parameters);
}

NTSTATUS
NTAPI
ExpWinStaObjectParse(
    _In_ PVOID ParseObject,
    _In_ PVOID ObjectType,
    _Inout_ PACCESS_STATE AccessState,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ ULONG Attributes,
    _Inout_ PUNICODE_STRING CompleteName,
    _Inout_ PUNICODE_STRING RemainingName,
    _Inout_opt_ PVOID Context,
    _In_opt_ PSECURITY_QUALITY_OF_SERVICE SecurityQos,
    _Out_ PVOID *Object)
{
    WIN32_PARSEMETHOD_PARAMETERS Parameters;

    Parameters.ParseObject = ParseObject;
    Parameters.ObjectType = ObjectType;
    Parameters.AccessState = AccessState;
    Parameters.AccessMode = AccessMode;
    Parameters.Attributes = Attributes;
    Parameters.CompleteName = CompleteName;
    Parameters.RemainingName = RemainingName;
    Parameters.Context = Context;
    Parameters.SecurityQos = SecurityQos;
    Parameters.Object = Object;

    *Object = NULL;

    if (ExpWindowStationObjectParse == NULL)
    {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    return ExpWin32SessionCallout(ParseObject, ExpWindowStationObjectParse, &Parameters);
}

NTSTATUS
NTAPI
ExpDesktopOpen(
    _In_ OB_OPEN_REASON OpenReason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _Inout_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount)
{
    WIN32_OPENMETHOD_PARAMETERS Parameters;

    Parameters.OpenReason = OpenReason;
    Parameters.AccessMode = AccessMode;
    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.GrantedAccess = GrantedAccess;
    Parameters.HandleCount = HandleCount;

    return ExpWin32SessionCallout(Object, ExpDesktopObjectOpen, &Parameters);
}

BOOLEAN
NTAPI
ExpDesktopOkToClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    WIN32_OKAYTOCLOSEMETHOD_PARAMETERS Parameters;

    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.Handle = Handle;
    Parameters.PreviousMode = PreviousMode;

    return NT_SUCCESS(ExpWin32SessionCallout(Object, ExpDesktopObjectOkToClose,
                                             &Parameters));
}

VOID
NTAPI
ExpDesktopClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    WIN32_CLOSEMETHOD_PARAMETERS Parameters;

    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.ProcessHandleCount = ProcessHandleCount;
    Parameters.SystemHandleCount = SystemHandleCount;

    ExpWin32SessionCallout(Object, ExpDesktopObjectClose, &Parameters);
}

VOID
NTAPI
ExpDesktopDelete(
    _In_ PVOID Object)
{
    WIN32_DELETEMETHOD_PARAMETERS Parameters;

    Parameters.Object = Object;

    ExpWin32SessionCallout(Object, ExpDesktopObjectDelete, &Parameters);
}

/* TODO: composition, raw input, core messaging and activation objects are not handed to the window manager */
static
NTSTATUS
NTAPI
ExpWin32ObjectOpen(
    _In_ OB_OPEN_REASON OpenReason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _Inout_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount)
{
    UNREFERENCED_PARAMETER(OpenReason);
    UNREFERENCED_PARAMETER(AccessMode);
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(GrantedAccess);
    UNREFERENCED_PARAMETER(HandleCount);
    return STATUS_SUCCESS;
}

static
BOOLEAN
NTAPI
ExpWin32ObjectOkToClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(PreviousMode);
    return TRUE;
}

static
VOID
NTAPI
ExpWin32ObjectClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(ProcessHandleCount);
    UNREFERENCED_PARAMETER(SystemHandleCount);
}

static
VOID
NTAPI
ExpWin32ObjectDelete(
    _In_ PVOID Object)
{
    UNREFERENCED_PARAMETER(Object);
}

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpWin32kInit(VOID)
{
    OBJECT_TYPE_INITIALIZER Initializer;
    UNICODE_STRING Name;

    RtlZeroMemory(&Initializer, sizeof(Initializer));

    Initializer.Length = sizeof(Initializer);
    Initializer.InvalidAttributes = OBJ_OPENLINK | OBJ_EXCLUSIVE | OBJ_PERMANENT;
    Initializer.ValidAccessMask = ExpWindowStationMapping.GenericAll;
    Initializer.GenericMapping = ExpWindowStationMapping;
    Initializer.PoolType = NonPagedPoolNx;
    Initializer.MaintainHandleCount = TRUE;
    Initializer.SecurityRequired = TRUE;
    Initializer.OpenProcedure = ExpWindowStationOpen;
    Initializer.OkayToCloseProcedure = ExpWindowStationOkToClose;
    Initializer.CloseProcedure = ExpWindowStationClose;
    Initializer.DeleteProcedure = ExpWinStaObjectDelete;
    Initializer.ParseProcedure = ExpWinStaObjectParse;

    RtlInitUnicodeString(&Name, L"WindowStation");

    if (!NT_SUCCESS(ObCreateObjectType(&Name,
                                       &Initializer,
                                       NULL,
                                       &ExWindowStationObjectType)))
    {
        return FALSE;
    }

    RtlZeroMemory(&Initializer, sizeof(Initializer));

    Initializer.Length = sizeof(Initializer);
    Initializer.InvalidAttributes = OBJ_OPENLINK | OBJ_EXCLUSIVE | OBJ_PERMANENT;
    Initializer.ValidAccessMask = ExpDesktopMapping.GenericAll;
    Initializer.GenericMapping = ExpDesktopMapping;
    Initializer.PoolType = NonPagedPoolNx;
    Initializer.MaintainHandleCount = TRUE;
    Initializer.SecurityRequired = TRUE;
    Initializer.SupportsObjectCallbacks = TRUE;
    Initializer.OpenProcedure = ExpDesktopOpen;
    Initializer.OkayToCloseProcedure = ExpDesktopOkToClose;
    Initializer.CloseProcedure = ExpDesktopClose;
    Initializer.DeleteProcedure = ExpDesktopDelete;

    RtlInitUnicodeString(&Name, L"Desktop");

    if (!NT_SUCCESS(ObCreateObjectType(&Name,
                                       &Initializer,
                                       NULL,
                                       &ExDesktopObjectType)))
    {
        return FALSE;
    }

    RtlZeroMemory(&Initializer, sizeof(Initializer));

    Initializer.Length = sizeof(Initializer);
    Initializer.InvalidAttributes = OBJ_OPENLINK | OBJ_EXCLUSIVE | OBJ_PERMANENT;
    Initializer.ValidAccessMask = ExpCompositionMapping.GenericAll;
    Initializer.GenericMapping = ExpCompositionMapping;
    Initializer.PoolType = NonPagedPoolNx;
    /* TODO: the object manager does not refuse a name for a type that only takes unnamed objects */
    Initializer.UnnamedObjectsOnly = TRUE;
    Initializer.SecurityRequired = TRUE;
    Initializer.MaintainHandleCount = TRUE;
    Initializer.ObjectTypeCode = 1024;
    Initializer.OpenProcedure = ExpWin32ObjectOpen;
    Initializer.OkayToCloseProcedure = ExpWin32ObjectOkToClose;
    Initializer.CloseProcedure = ExpWin32ObjectClose;
    Initializer.DeleteProcedure = ExpWin32ObjectDelete;

    RtlInitUnicodeString(&Name, L"Composition");

    if (!NT_SUCCESS(ObCreateObjectType(&Name,
                                       &Initializer,
                                       NULL,
                                       &ExCompositionObjectType)))
    {
        return FALSE;
    }

    Initializer.ObjectTypeCode = 0;

    RtlInitUnicodeString(&Name, L"RawInputManager");

    if (!NT_SUCCESS(ObCreateObjectType(&Name,
                                       &Initializer,
                                       NULL,
                                       &ExRawInputManagerObjectType)))
    {
        return FALSE;
    }

    Initializer.ValidAccessMask = ExpStandardMapping.GenericAll;
    Initializer.GenericMapping = ExpStandardMapping;

    RtlInitUnicodeString(&Name, L"CoreMessaging");

    if (!NT_SUCCESS(ObCreateObjectType(&Name,
                                       &Initializer,
                                       NULL,
                                       &ExCoreMessagingObjectType)))
    {
        return FALSE;
    }

    Initializer.ValidAccessMask = ExpCompositionMapping.GenericAll;
    Initializer.GenericMapping = ExpCompositionMapping;
    Initializer.PoolType = PagedPool;
    Initializer.UseDefaultObject = TRUE;

    RtlInitUnicodeString(&Name, L"ActivationObject");

    if (!NT_SUCCESS(ObCreateObjectType(&Name,
                                       &Initializer,
                                       NULL,
                                       &ExActivationObjectType)))
    {
        return FALSE;
    }

    /* FIXME: the window manager fills in the access its types grant; the kernel fills it in for it */
    ExActivationObjectType->TypeInfo.ValidAccessMask = ExpCompositionMapping.GenericAll;

    return TRUE;
}

/* EOF */
