/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A creator that inserts an object first and makes its handle later gets the access it asked for, whatever the
 *              object's descriptor allows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ob/obhandles.c"
#include "ntos/se/seaccess.c"
#include <hostrt.h>

#define ALL_ACCESS  (STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0xF)
#define READ_ACCESS (STANDARD_RIGHTS_READ | 0x1)

POBJECT_TYPE ObTypeIndexTable[256];
UCHAR ObHeaderCookie;

static struct { DECLSPEC_ALIGN(16) OBJECT_HEADER Header; ULONG64 Body[4]; } Object;
static OBJECT_TYPE Type;
static OBJECT_CREATE_INFORMATION Information;
static GENERAL_LOOKASIDE Lookaside;
static SECURITY_DESCRIPTOR Descriptor;
static ETHREAD Thread;
static EPROCESS Process;
static HANDLE_TABLE Table;
static TOKEN Token;
static HANDLE_TABLE_ENTRY Entry;
static ULONG Handles, Checks, Contexts, Cached;
static NTSTATUS SecurityStatus;

VOID NTAPI SeReleaseSubjectContext(PSECURITY_SUBJECT_CONTEXT Context) { Contexts--; }

VOID NTAPI
SeCaptureSubjectContextEx(PETHREAD ForThread, PEPROCESS ForProcess, PSECURITY_SUBJECT_CONTEXT Context)
{
    memset(Context, 0, sizeof(*Context));
    Context->PrimaryToken = &Token;
    Contexts++;
}

VOID NTAPI
RtlMapGenericMask(PACCESS_MASK Mask, PGENERIC_MAPPING Mapping)
{
    ACCESS_MASK Mapped = *Mask & 0x0FFFFFFF;

    if (*Mask & GENERIC_READ)
        Mapped |= Mapping->GenericRead;
    if (*Mask & GENERIC_WRITE)
        Mapped |= Mapping->GenericWrite;
    if (*Mask & GENERIC_EXECUTE)
        Mapped |= Mapping->GenericExecute;
    if (*Mask & GENERIC_ALL)
        Mapped |= Mapping->GenericAll;
    *Mask = Mapped;
}

NTSTATUS NTAPI
ObAssignSecurity(PACCESS_STATE State, PSECURITY_DESCRIPTOR Parent, PVOID Body, POBJECT_TYPE ObjectType)
{
    Object.Header.SecurityDescriptor = &Descriptor;
    return SecurityStatus;
}

/* The descriptor allows its creator nothing */
BOOLEAN NTAPI
ObCheckObjectAccess(PVOID Body, PACCESS_STATE State, BOOLEAN Locked, KPROCESSOR_MODE Mode, PNTSTATUS Status)
{
    Checks++;
    *Status = STATUS_ACCESS_DENIED;
    return FALSE;
}

NTSTATUS NTAPI
SeReleaseSecurityDescriptor(PSECURITY_DESCRIPTOR Captured, KPROCESSOR_MODE Mode, BOOLEAN Always)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
SeDefaultObjectMethod(PVOID Body, SECURITY_OPERATION_CODE Operation, PSECURITY_INFORMATION SecurityInformation,
                      PSECURITY_DESCRIPTOR New, PULONG Length, PSECURITY_DESCRIPTOR *Old, POOL_TYPE Pool,
                      PGENERIC_MAPPING Mapping, KPROCESSOR_MODE Mode)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ObpBeginHandleCallbacks(POBP_HANDLE_CALLBACK_STATE State, POBJECT_TYPE ObjectType, OB_OPERATION Operation)
{
    return STATUS_SUCCESS;
}

VOID NTAPI
ObpCallPreHandleCallbacks(POBP_HANDLE_CALLBACK_STATE State, PVOID Body, BOOLEAN Kernel, PACCESS_MASK Access, PEPROCESS Source,
                          PEPROCESS Target)
{
}

VOID NTAPI ObpEndHandleCallbacks(POBP_HANDLE_CALLBACK_STATE State, NTSTATUS Status, ACCESS_MASK Granted) { }

HANDLE NTAPI
ExCreateLockedHandle(PHANDLE_TABLE HandleTable, PHANDLE_TABLE_ENTRY New, PHANDLE_TABLE_ENTRY *Locked)
{
    Handles++;
    Entry = *New;
    *Locked = &Entry;
    return (HANDLE)(ULONG_PTR)4;
}

VOID NTAPI ExUnlockHandleTableEntry(PHANDLE_TABLE HandleTable, PHANDLE_TABLE_ENTRY Unlocked) { }
PULONG NTAPI ExGetHandleCachedReferenceCount(PHANDLE_TABLE HandleTable, HANDLE Handle, PHANDLE_TABLE_ENTRY Of) { return &Cached; }

LONG_PTR FASTCALL ObfReferenceObject(PVOID Body) { return ++Object.Header.PointerCount; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Body) { return --Object.Header.PointerCount; }

static void
Reset(void)
{
    PKPRCB Prcb = KeGetCurrentPrcb();

    memset(&Object, 0, sizeof(Object));
    memset(&Information, 0, sizeof(Information));
    memset(&Lookaside, 0, sizeof(Lookaside));
    Lookaside.Depth = 4;
    Prcb->PPLookasideList[LookasideCreateInfoList].P = Prcb->PPLookasideList[LookasideCreateInfoList].L = &Lookaside;
    Object.Header.PointerCount = 1;
    Object.Header.Flags = OB_FLAG_CREATE_INFO;
    Object.Header.ObjectCreateInfo = &Information;
    ObpEncodeObjectTypeIndex(&Object.Header, &Type);
    Handles = Checks = Contexts = Cached = 0;
    SecurityStatus = STATUS_SUCCESS;
}

/* The two steps give the access that one step gives */
static void
CheckAccess(ACCESS_MASK Desired, ACCESS_MASK Granted, KPROCESSOR_MODE Mode)
{
    NTSTATUS Expected = Granted != 0 || Mode == KernelMode ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
    PVOID Body = &Object.Header.Body;
    AUX_ACCESS_DATA Data;
    ACCESS_STATE State;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    Reset();
    Object.Header.Flags |= Mode == KernelMode ? OB_FLAG_KERNEL_MODE : 0;
    Status = ObInsertObject(Body, NULL, Desired, 0, NULL, &Handle);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Handles == 1 && Entry.GrantedAccessBits == Granted,
                   "mode %d, %#x at once: %#x, access %#x", Mode, (unsigned)Desired, (unsigned)Status,
                   (unsigned)Entry.GrantedAccessBits);

    Reset();
    Object.Header.Flags |= Mode == KernelMode ? OB_FLAG_KERNEL_MODE : 0;
    HOST_CHECK(NT_SUCCESS(SeCreateAccessState(&State, &Data, Desired, &Type.TypeInfo.GenericMapping)));
    Status = ObInsertObject(Body, &State, Desired, 0, NULL, NULL);
    HOST_CHECK(Status == STATUS_SUCCESS && Handles == 0 && Object.Header.PointerCount == 1);
    HOST_CHECK(Object.Header.ObjectCreateInfo == NULL);
    HOST_CHECK_MSG(State.RemainingDesiredAccess == 0 && State.PreviouslyGrantedAccess == Granted,
                   "mode %d, %#x: %#x is granted and %#x is left to be checked", Mode, (unsigned)Desired,
                   (unsigned)State.PreviouslyGrantedAccess, (unsigned)State.RemainingDesiredAccess);
    Status = ObOpenObjectByPointer(Body, 0, &State, 0, &Type, Mode, &Handle);
    HOST_CHECK_MSG(Status == Expected && Checks == 0 && Handles == NT_SUCCESS(Expected), "mode %d, %#x in two steps: %#x",
                   Mode, (unsigned)Desired, (unsigned)Status);
    HOST_CHECK(!NT_SUCCESS(Status) || Entry.GrantedAccessBits == Granted);
    HOST_CHECK(Object.Header.PointerCount - Cached == 1 + NT_SUCCESS(Expected));
    SeDeleteAccessState(&State);
    HOST_CHECK(Contexts == 0);
}

int
main(void)
{
    static const GENERIC_MAPPING Mapping = { READ_ACCESS, STANDARD_RIGHTS_WRITE | 0x2, STANDARD_RIGHTS_EXECUTE | 0x4, ALL_ACCESS };
    AUX_ACCESS_DATA Data;
    ACCESS_STATE State;
    ULONG Mode;

    Type.Index = 2;
    ObTypeIndexTable[2] = &Type;
    Type.TypeInfo.GenericMapping = Mapping;
    Type.TypeInfo.ValidAccessMask = ALL_ACCESS;
    Type.TypeInfo.SecurityRequired = TRUE;
    Type.TypeInfo.SecurityProcedure = SeDefaultObjectMethod;
    Process.ObjectTable = &Table;
    Thread.Tcb.ApcState.Process = &Process.Pcb;
    __writegsqword(FIELD_OFFSET(KIPCR, Prcb.CurrentThread), (ULONG64)&Thread);

    for (Mode = KernelMode; Mode <= UserMode; Mode++)
    {
        CheckAccess(ALL_ACCESS, ALL_ACCESS, (KPROCESSOR_MODE)Mode);
        CheckAccess(0x1, 0x1, (KPROCESSOR_MODE)Mode);
        CheckAccess(GENERIC_ALL, ALL_ACCESS, (KPROCESSOR_MODE)Mode);
        CheckAccess(GENERIC_READ, READ_ACCESS, (KPROCESSOR_MODE)Mode);
        CheckAccess(MAXIMUM_ALLOWED, ALL_ACCESS, (KPROCESSOR_MODE)Mode);
        CheckAccess(0x1 | 0x4000, 0x1, (KPROCESSOR_MODE)Mode);
        CheckAccess(0, 0, (KPROCESSOR_MODE)Mode);
    }

    Reset();
    SecurityStatus = STATUS_NO_MEMORY;
    SeCreateAccessState(&State, &Data, ALL_ACCESS, &Type.TypeInfo.GenericMapping);
    HOST_CHECK(ObInsertObject(&Object.Header.Body, &State, ALL_ACCESS, 0, NULL, NULL) == STATUS_NO_MEMORY);
    HOST_CHECK(Object.Header.PointerCount == 0 && State.PreviouslyGrantedAccess == 0 && Contexts == 1);
    return HOST_CHECK_DONE();
}
