/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a denied acquisition holding the last handle charge does not keep a temporary name
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <kmt_test.h>

typedef enum _ROLLBACK_PATH
{
    RollbackByName,
    RollbackOpenIf,
    RollbackByPointer
} ROLLBACK_PATH;

typedef struct _ROLLBACK_CONTEXT
{
    ROLLBACK_PATH Path;
    PUNICODE_STRING Name;
    PVOID Object;
    NTSTATUS Status;
    HANDLE Handle;
} ROLLBACK_CONTEXT, *PROLLBACK_CONTEXT;

static POBJECT_TYPE RollbackType;
static KEVENT RollbackArrived, RollbackRelease;
static volatile LONG RollbackArmed;
static PEPROCESS RollbackOpenProcess;
static PVOID RollbackCloseObject;
static PEPROCESS RollbackCloseParent;
static PEPROCESS RollbackCloseProcess;
static BOOLEAN RollbackCloseToken;

static
VOID
NTAPI
RollbackClose(
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ ULONG_PTR ProcessHandleCount,
    _In_ ULONG_PTR SystemHandleCount)
{
    PACCESS_TOKEN Token;

    UNREFERENCED_PARAMETER(ProcessHandleCount);
    UNREFERENCED_PARAMETER(SystemHandleCount);

    if (Object != RollbackCloseObject || Process == RollbackCloseParent)
        return;
    RollbackCloseProcess = Process;
    Token = Process != NULL ? PsReferencePrimaryToken(Process) : NULL;
    RollbackCloseToken = Token != NULL;
    if (Token != NULL)
        PsDereferencePrimaryToken(Token);
}

static
NTSTATUS
NTAPI
RollbackOpen(
    _In_ OB_OPEN_REASON OpenReason,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_opt_ PEPROCESS Process,
    _In_ PVOID Object,
    _In_ PACCESS_MASK GrantedAccess,
    _In_ ULONG HandleCount)
{
    UNREFERENCED_PARAMETER(AccessMode);
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(GrantedAccess);
    UNREFERENCED_PARAMETER(HandleCount);

    RollbackOpenProcess = Process;
    if (OpenReason == ObCreateHandle || InterlockedCompareExchange(&RollbackArmed, 0, 1) != 1)
        return STATUS_SUCCESS;

    KeSetEvent(&RollbackArrived, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(&RollbackRelease, Executive, KernelMode, FALSE, NULL);
    return STATUS_ACCESS_DENIED;
}

static
NTSTATUS
CreateNamed(
    _In_ PUNICODE_STRING Name,
    _In_ ULONG Attributes,
    _Out_ PVOID *Object,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;

    *Handle = NULL;
    InitializeObjectAttributes(&ObjectAttributes, Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE | Attributes,
                               NULL, NULL);
    Status = ObCreateObject(KernelMode, RollbackType, &ObjectAttributes, KernelMode, NULL, sizeof(ULONG), 0, 0,
                            Object);
    if (!NT_SUCCESS(Status))
        return Status;
    return ObInsertObject(*Object, NULL, GENERIC_ALL, 0, NULL, Handle);
}

static
VOID
NTAPI
RollbackThread(
    _In_ PVOID Parameter)
{
    PROLLBACK_CONTEXT Context = Parameter;
    OBJECT_ATTRIBUTES ObjectAttributes;
    PVOID Second;

    switch (Context->Path)
    {
        case RollbackByName:
            InitializeObjectAttributes(&ObjectAttributes, Context->Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE,
                                       NULL, NULL);
            Context->Status = ObOpenObjectByName(&ObjectAttributes, RollbackType, KernelMode, NULL, GENERIC_ALL,
                                                 NULL, &Context->Handle);
            break;
        case RollbackOpenIf:
            Context->Status = CreateNamed(Context->Name, OBJ_OPENIF, &Second, &Context->Handle);
            break;
        case RollbackByPointer:
            Context->Status = ObOpenObjectByPointer(Context->Object, OBJ_KERNEL_HANDLE, NULL, GENERIC_ALL,
                                                    RollbackType, KernelMode, &Context->Handle);
            break;
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
CheckRollback(
    _In_ ROLLBACK_PATH Path,
    _In_ PCWSTR Text)
{
    UNICODE_STRING Name;
    ROLLBACK_CONTEXT Context = { Path };
    PVOID Object = NULL, Found = NULL;
    HANDLE Handle = NULL, Thread = NULL;
    PVOID ThreadObject = NULL;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Text);
    Status = CreateNamed(&Name, 0, &Object, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ObReferenceObject(Object);
    Context.Name = &Name;
    Context.Object = Object;
    KeClearEvent(&RollbackArrived);
    KeClearEvent(&RollbackRelease);
    InterlockedExchange(&RollbackArmed, 1);

    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, RollbackThread, &Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(Thread, SYNCHRONIZE, *PsThreadType, KernelMode, &ThreadObject, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ZwClose(Thread);
    }

    Timeout.QuadPart = -100000000LL;
    Status = KeWaitForSingleObject(&RollbackArrived, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = ZwClose(Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    KeSetEvent(&RollbackRelease, IO_NO_INCREMENT, FALSE);

    if (ThreadObject != NULL)
    {
        KeWaitForSingleObject(ThreadObject, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(ThreadObject);
    }
    ok_eq_hex(Context.Status, STATUS_ACCESS_DENIED);
    if (NT_SUCCESS(Context.Status) && Context.Handle != NULL)
        ZwClose(Context.Handle);

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, RollbackType, KernelMode, NULL, &Found);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "%ls kept its name after the denied acquisition rolled back: 0x%lx\n",
       Text, Status);
    if (NT_SUCCESS(Status))
        ObDereferenceObject(Found);

    InterlockedExchange(&RollbackArmed, 0);
    ObDereferenceObject(Object);
}

typedef NTSTATUS (NTAPI *PZW_CREATE_PROCESS_EX)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, HANDLE, ULONG, HANDLE,
                                                HANDLE, HANDLE, ULONG);

typedef struct _INHERIT_CONTEXT
{
    PZW_CREATE_PROCESS_EX CreateProcess;
    HANDLE Parent;
    HANDLE Section;
    HANDLE Child;
    NTSTATUS Status;
} INHERIT_CONTEXT, *PINHERIT_CONTEXT;

typedef struct _CLOSE_CONTEXT
{
    PEPROCESS Process;
    HANDLE Handle;
    NTSTATUS Status;
} CLOSE_CONTEXT, *PCLOSE_CONTEXT;

static
VOID
NTAPI
InheritThread(
    _In_ PVOID Parameter)
{
    PINHERIT_CONTEXT Context = Parameter;
    OBJECT_ATTRIBUTES ObjectAttributes;

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Context->Status = Context->CreateProcess(&Context->Child, PROCESS_ALL_ACCESS, &ObjectAttributes, Context->Parent,
                                             PROCESS_CREATE_FLAGS_INHERIT_HANDLES, Context->Section, NULL, NULL, 0);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
NTAPI
CloseThread(
    _In_ PVOID Parameter)
{
    PCLOSE_CONTEXT Context = Parameter;
    KAPC_STATE ApcState;

    KeStackAttachProcess((PRKPROCESS)Context->Process, &ApcState);
    Context->Status = ObCloseHandle(Context->Handle, KernelMode);
    KeUnstackDetachProcess(&ApcState);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
PVOID
StartThread(
    _In_ PKSTART_ROUTINE Routine,
    _In_ PVOID Context)
{
    HANDLE Thread;
    PVOID ThreadObject = NULL;
    NTSTATUS Status;

    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, Routine, Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return NULL;
    Status = ObReferenceObjectByHandle(Thread, SYNCHRONIZE, *PsThreadType, KernelMode, &ThreadObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ZwClose(Thread);
    return NT_SUCCESS(Status) ? ThreadObject : NULL;
}

static
NTSTATUS
OpenImageSection(
    _Out_ PHANDLE Section)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\smss.exe");
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE File;
    NTSTATUS Status;

    *Section = NULL;
    InitializeObjectAttributes(&ObjectAttributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&File, FILE_EXECUTE | SYNCHRONIZE, &ObjectAttributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_DELETE,
                        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
    if (!NT_SUCCESS(Status))
        return Status;
    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateSection(Section, SECTION_ALL_ACCESS, &ObjectAttributes, NULL, PAGE_EXECUTE, SEC_IMAGE, File);
    ZwClose(File);
    return Status;
}

static
VOID
CheckInheritRollback(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\BaseNamedObjects\\LntNameRollbackInherit");
    UNICODE_STRING Routine = RTL_CONSTANT_STRING(L"ZwCreateProcessEx");
    INHERIT_CONTEXT Inherit = { NULL };
    CLOSE_CONTEXT Close = { NULL };
    OBJECT_ATTRIBUTES ObjectAttributes;
    PVOID Object = NULL, Found = NULL, InheritThreadObject, CloseThreadObject;
    HANDLE Handle = NULL;
    LARGE_INTEGER Timeout;
    BOOLEAN ClosedDuringInherit;
    NTSTATUS Status;

    Inherit.CreateProcess = (PZW_CREATE_PROCESS_EX)MmGetSystemRoutineAddress(&Routine);
    if (Inherit.CreateProcess == NULL)
    {
        skip(FALSE, "ZwCreateProcessEx is not exported on this architecture\n");
        return;
    }
    Status = OpenImageSection(&Inherit.Section);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ObOpenObjectByPointer(PsGetCurrentProcess(), OBJ_KERNEL_HANDLE, NULL, PROCESS_ALL_ACCESS, *PsProcessType,
                                   KernelMode, &Inherit.Parent);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Inherit.Section);
        return;
    }

    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_INHERIT | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ObCreateObject(KernelMode, RollbackType, &ObjectAttributes, KernelMode, NULL, sizeof(ULONG), 0, 0, &Object);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ObReferenceObject(Object);
        Status = ObInsertObject(Object, NULL, GENERIC_ALL, 0, NULL, &Handle);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(!ObIsKernelHandle(Handle), "the inheritable handle went into the kernel table\n");
    }
    if (!NT_SUCCESS(Status))
    {
        if (Object != NULL)
            ObDereferenceObject(Object);
        ZwClose(Inherit.Parent);
        ZwClose(Inherit.Section);
        return;
    }

    KeClearEvent(&RollbackArrived);
    KeClearEvent(&RollbackRelease);
    RollbackOpenProcess = NULL;
    InterlockedExchange(&RollbackArmed, 1);
    InheritThreadObject = StartThread(InheritThread, &Inherit);

    Timeout.QuadPart = -100000000LL;
    Status = KeWaitForSingleObject(&RollbackArrived, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(RollbackOpenProcess != NULL && RollbackOpenProcess != PsGetCurrentProcess() &&
       RollbackOpenProcess != PsInitialSystemProcess,
       "the inherit callout named process %p, not the child\n", RollbackOpenProcess);

    Close.Process = PsGetCurrentProcess();
    Close.Handle = Handle;
    Close.Status = STATUS_PENDING;
    CloseThreadObject = StartThread(CloseThread, &Close);
    Timeout.QuadPart = -30000000LL;
    ClosedDuringInherit = CloseThreadObject != NULL &&
        KeWaitForSingleObject(CloseThreadObject, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS;
    trace("The parent's close %s while the denied inherit held the parent table\n",
          ClosedDuringInherit ? "completed" : "did not complete");
    ok(ClosedDuringInherit, "the parent's close waited for the inherit walk\n");

    KeSetEvent(&RollbackRelease, IO_NO_INCREMENT, FALSE);
    if (CloseThreadObject != NULL)
    {
        KeWaitForSingleObject(CloseThreadObject, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(CloseThreadObject);
    }
    if (InheritThreadObject != NULL)
    {
        KeWaitForSingleObject(InheritThreadObject, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(InheritThreadObject);
    }
    ok_eq_hex(Close.Status, STATUS_SUCCESS);
    ok_eq_hex(Inherit.Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Inherit.Status))
    {
        ZwTerminateProcess(Inherit.Child, STATUS_SUCCESS);
        ZwClose(Inherit.Child);
    }

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, RollbackType, KernelMode, NULL, &Found);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND,
       "the object kept its name after a denied inherit held its last handle charge: 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
        ObDereferenceObject(Found);

    InterlockedExchange(&RollbackArmed, 0);
    ObDereferenceObject(Object);
    ZwClose(Inherit.Parent);
    ZwClose(Inherit.Section);
}

static
VOID
CheckThreadlessChildCloses(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\BaseNamedObjects\\LntNameRollbackThreadless");
    UNICODE_STRING Routine = RTL_CONSTANT_STRING(L"ZwCreateProcessEx");
    PZW_CREATE_PROCESS_EX CreateProcess;
    OBJECT_ATTRIBUTES ObjectAttributes;
    PVOID Object = NULL, Found = NULL, ChildObject = NULL;
    HANDLE Handle = NULL, Parent = NULL, Section = NULL, Child = NULL;
    NTSTATUS Status;

    CreateProcess = (PZW_CREATE_PROCESS_EX)MmGetSystemRoutineAddress(&Routine);
    if (CreateProcess == NULL)
    {
        skip(FALSE, "ZwCreateProcessEx is not exported on this architecture\n");
        return;
    }
    Status = OpenImageSection(&Section);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ObOpenObjectByPointer(PsGetCurrentProcess(), OBJ_KERNEL_HANDLE, NULL, PROCESS_ALL_ACCESS, *PsProcessType,
                                   KernelMode, &Parent);
    ok_eq_hex(Status, STATUS_SUCCESS);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_INHERIT | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (NT_SUCCESS(Status))
        Status = ObCreateObject(KernelMode, RollbackType, &ObjectAttributes, KernelMode, NULL, sizeof(ULONG), 0, 0,
                                &Object);
    if (NT_SUCCESS(Status))
        Status = ObInsertObject(Object, NULL, GENERIC_ALL, 0, NULL, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
        RollbackCloseObject = Object;
        RollbackCloseParent = PsGetCurrentProcess();
        RollbackCloseProcess = NULL;
        RollbackCloseToken = FALSE;
        Status = CreateProcess(&Child, PROCESS_ALL_ACCESS, &ObjectAttributes, Parent,
                               PROCESS_CREATE_FLAGS_INHERIT_HANDLES, Section, NULL, NULL, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status) &&
            NT_SUCCESS(ObReferenceObjectByHandle(Child, 0, *PsProcessType, KernelMode, &ChildObject, NULL)))
        {
            ObDereferenceObject(ChildObject);
        }
        ok_eq_hex(ObCloseHandle(Handle, KernelMode), STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok_eq_hex(ZwTerminateProcess(Child, STATUS_SUCCESS), STATUS_SUCCESS);
            ZwClose(Child);
        }
        ok(ChildObject != NULL && RollbackCloseProcess == ChildObject,
           "the threadless child's inherited handle was closed for process %p, expected %p\n",
           RollbackCloseProcess, ChildObject);
        ok(RollbackCloseToken, "the threadless child's primary token was gone when its handle was closed\n");
        RollbackCloseObject = NULL;
        Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, RollbackType, KernelMode, NULL,
                                         &Found);
        ok(Status == STATUS_OBJECT_NAME_NOT_FOUND,
           "a child that never ran kept the handle it inherited after it was terminated and closed: 0x%lx\n", Status);
        if (NT_SUCCESS(Status))
            ObDereferenceObject(Found);
    }
    if (Parent != NULL)
        ZwClose(Parent);
    ZwClose(Section);
}

static
VOID
CheckKernelDuplicateOwner(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\BaseNamedObjects\\LntNameRollbackDuplicate");
    PVOID Object;
    HANDLE Handle, Duplicate = NULL;
    NTSTATUS Status;

    Status = CreateNamed(&Name, 0, &Object, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    RollbackOpenProcess = NULL;
    Status = ZwDuplicateObject(ZwCurrentProcess(), Handle, ZwCurrentProcess(), &Duplicate, 0, OBJ_KERNEL_HANDLE,
                               DUPLICATE_SAME_ACCESS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Duplicate == NULL || ObIsKernelHandle(Duplicate), "the duplicate is not a kernel handle\n");
    ok(RollbackOpenProcess == PsInitialSystemProcess,
       "a kernel duplicate for this process was charged to process %p, not the System process\n",
       RollbackOpenProcess);
    if (NT_SUCCESS(Status))
        ok_eq_hex(ZwClose(Duplicate), STATUS_SUCCESS);
    ok_eq_hex(ZwClose(Handle), STATUS_SUCCESS);
}

START_TEST(ObNameRollback)
{
    OBJECT_TYPE_INITIALIZER Initializer;
    UNICODE_STRING TypeName;
    NTSTATUS Status;

    KeInitializeEvent(&RollbackArrived, NotificationEvent, FALSE);
    KeInitializeEvent(&RollbackRelease, NotificationEvent, FALSE);

    RtlZeroMemory(&Initializer, sizeof(Initializer));
    Initializer.Length = sizeof(Initializer);
    Initializer.PoolType = NonPagedPool;
    Initializer.GenericMapping.GenericRead = STANDARD_RIGHTS_READ;
    Initializer.GenericMapping.GenericWrite = STANDARD_RIGHTS_WRITE;
    Initializer.GenericMapping.GenericExecute = STANDARD_RIGHTS_EXECUTE;
    Initializer.GenericMapping.GenericAll = STANDARD_RIGHTS_ALL;
    Initializer.ValidAccessMask = STANDARD_RIGHTS_ALL;
    Initializer.MaintainHandleCount = TRUE;
    Initializer.OpenProcedure = RollbackOpen;
    Initializer.CloseProcedure = RollbackClose;
    RtlInitUnicodeString(&TypeName, L"LntNameRollback");
    Status = ObCreateObjectType(&TypeName, &Initializer, NULL, &RollbackType);
    if (!NT_SUCCESS(Status))
    {
        skip(FALSE, "Cannot create the rollback object type: 0x%lx\n", Status);
        return;
    }

    {
        UNICODE_STRING Name;
        PVOID Object;
        HANDLE Handle;

        RtlInitUnicodeString(&Name, L"\\BaseNamedObjects\\LntNameRollbackOwner");
        RollbackOpenProcess = NULL;
        Status = CreateNamed(&Name, 0, &Object, &Handle);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(PsGetCurrentProcess() != PsInitialSystemProcess, "the test runs in the System process\n");
        ok(RollbackOpenProcess == PsInitialSystemProcess,
           "a kernel handle was charged to process %p, not the System process\n", RollbackOpenProcess);
        if (NT_SUCCESS(Status))
            ZwClose(Handle);
    }

    CheckRollback(RollbackByName, L"\\BaseNamedObjects\\LntNameRollbackByName");
    CheckRollback(RollbackOpenIf, L"\\BaseNamedObjects\\LntNameRollbackOpenIf");
    CheckRollback(RollbackByPointer, L"\\BaseNamedObjects\\LntNameRollbackByPointer");
    CheckKernelDuplicateOwner();
    CheckInheritRollback();
    CheckThreadlessChildCloses();
}
