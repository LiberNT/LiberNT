/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Desktop and window station object types the window manager fills
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <internal/psw32.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

POBJECT_TYPE ExWindowStationObjectType = NULL;
POBJECT_TYPE ExDesktopObjectType = NULL;
POBJECT_TYPE ExCompositionObjectType = NULL;
POBJECT_TYPE ExRawInputManagerObjectType = NULL;
POBJECT_TYPE ExCoreMessagingObjectType = NULL;
POBJECT_TYPE ExActivationObjectType = NULL;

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

/* A method of an object the window manager made goes to the session the object belongs to */
static
NTSTATUS
ExpWin32ObjectCallout(
    _In_ W32_CALLOUT_OPERATION Operation,
    _In_ PVOID Object,
    _Inout_ PVOID Parameters)
{
    PW32_CALLOUT_HEADER Header = Parameters;
    ULONG SessionId;

    ASSERT(Object != NULL);

    /* The window manager puts the session of its objects first in their body */
    SessionId = *(PULONG)Object;
    Header->Flags = W32_CALLOUT_FOR_SESSION;
    Header->SessionId = &SessionId;
    return PsInvokeWin32Callout(Operation, Parameters);
}

static
NTSTATUS
ExpWin32OpenMethod(
    _In_ W32_CALLOUT_OPERATION Operation,
    _In_ OB_OPEN_REASON OpenReason,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount)
{
    W32_OBJECT_OPEN_CALLOUT Parameters;

    ASSERT(GrantedAccess != NULL);

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Reason = OpenReason;
    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.Access = *GrantedAccess;
    Parameters.Handles = HandleCount;

    return ExpWin32ObjectCallout(Operation, Object, &Parameters);
}

static
BOOLEAN
ExpWin32OkToCloseMethod(
    _In_ W32_CALLOUT_OPERATION Operation,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    W32_OBJECT_OK_TO_CLOSE_CALLOUT Parameters;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.Handle = Handle;
    Parameters.Mode = PreviousMode;

    return NT_SUCCESS(ExpWin32ObjectCallout(Operation, Object, &Parameters));
}

static
VOID
ExpWin32CloseMethod(
    _In_ W32_CALLOUT_OPERATION Operation,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    W32_OBJECT_CLOSE_CALLOUT Parameters;

    ASSERT(ProcessHandleCount <= MAXULONG);
    ASSERT(SystemHandleCount <= MAXULONG);

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Process = Process;
    Parameters.Object = Object;
    Parameters.ProcessHandles = (ULONG)ProcessHandleCount;
    Parameters.SystemHandles = (ULONG)SystemHandleCount;

    (VOID)ExpWin32ObjectCallout(Operation, Object, &Parameters);
}

static
VOID
ExpWin32DeleteMethod(
    _In_ W32_CALLOUT_OPERATION Operation,
    _In_ PVOID Object)
{
    W32_OBJECT_DELETE_CALLOUT Parameters;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Object = Object;

    (VOID)ExpWin32ObjectCallout(Operation, Object, &Parameters);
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
    UNREFERENCED_PARAMETER(AccessMode);
    return ExpWin32OpenMethod(W32CalloutWindowStationOpen, OpenReason, Process, Object, GrantedAccess, HandleCount);
}

BOOLEAN
NTAPI
ExpWindowStationOkToClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    return ExpWin32OkToCloseMethod(W32CalloutWindowStationOkToClose, Process, Object, Handle, PreviousMode);
}

VOID
NTAPI
ExpWindowStationClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    ExpWin32CloseMethod(W32CalloutWindowStationClose, Process, Object, ProcessHandleCount, SystemHandleCount);
}

VOID
NTAPI
ExpWinStaObjectDelete(
    _In_ PVOID Object)
{
    ExpWin32DeleteMethod(W32CalloutWindowStationDelete, Object);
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
    W32_OBJECT_PARSE_CALLOUT Parameters;

    *Object = NULL;

    if (!PsWin32CalloutsEstablished())
    {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.ParseObject = ParseObject;
    Parameters.ObjectType = ObjectType;
    Parameters.AccessState = AccessState;
    Parameters.AccessMode = AccessMode;
    Parameters.Attributes = Attributes;
    Parameters.CompleteName = CompleteName;
    Parameters.RemainingName = RemainingName;
    Parameters.Context = Context;
    Parameters.Qos = SecurityQos;
    Parameters.Found = Object;

    return ExpWin32ObjectCallout(W32CalloutWindowStationParse, ParseObject, &Parameters);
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
    UNREFERENCED_PARAMETER(AccessMode);
    return ExpWin32OpenMethod(W32CalloutDesktopOpen, OpenReason, Process, Object, GrantedAccess, HandleCount);
}

BOOLEAN
NTAPI
ExpDesktopOkToClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    return ExpWin32OkToCloseMethod(W32CalloutDesktopOkToClose, Process, Object, Handle, PreviousMode);
}

VOID
NTAPI
ExpDesktopClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    ExpWin32CloseMethod(W32CalloutDesktopClose, Process, Object, ProcessHandleCount, SystemHandleCount);
}

VOID
NTAPI
ExpDesktopDelete(
    _In_ PVOID Object)
{
    ExpWin32DeleteMethod(W32CalloutDesktopDelete, Object);
}

static
NTSTATUS
NTAPI
ExpRawInputManagerOpen(
    _In_ OB_OPEN_REASON OpenReason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _Inout_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount)
{
    UNREFERENCED_PARAMETER(AccessMode);
    return ExpWin32OpenMethod(W32CalloutRawInputManagerOpen, OpenReason, Process, Object, GrantedAccess, HandleCount);
}

static
BOOLEAN
NTAPI
ExpRawInputManagerOkToClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ HANDLE Handle,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    return ExpWin32OkToCloseMethod(W32CalloutRawInputManagerOkToClose, Process, Object, Handle, PreviousMode);
}

static
VOID
NTAPI
ExpRawInputManagerClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    ExpWin32CloseMethod(W32CalloutRawInputManagerClose, Process, Object, ProcessHandleCount, SystemHandleCount);
}

/* TODO: composition, core messaging and activation objects are not handed to the window manager, nor a deleted raw input manager */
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
    Initializer.OpenProcedure = ExpRawInputManagerOpen;
    Initializer.OkayToCloseProcedure = ExpRawInputManagerOkToClose;
    Initializer.CloseProcedure = ExpRawInputManagerClose;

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
    Initializer.OpenProcedure = ExpWin32ObjectOpen;
    Initializer.OkayToCloseProcedure = ExpWin32ObjectOkToClose;
    Initializer.CloseProcedure = ExpWin32ObjectClose;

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
