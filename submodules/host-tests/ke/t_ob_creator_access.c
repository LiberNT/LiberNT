/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A creator gets the access it asked for, whatever the object's descriptor allows, but the system ACL of a
 *              secured object takes the privilege for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ob/obhandles.c"
#include "ntos/se/seaccess.c"
#include "ntos/se/seprivilege.c"
#include <hostrt.h>

#define ALL_ACCESS  (STANDARD_RIGHTS_REQUIRED | SYNCHRONIZE | 0xF)
#define READ_ACCESS (STANDARD_RIGHTS_READ | 0x1)

POBJECT_TYPE ObTypeIndexTable[256];
POBJECT_TYPE ObpSymbolicLinkObjectType;
UCHAR ObHeaderCookie;

static struct
{
    DECLSPEC_ALIGN(16) OBJECT_HEADER_NAME_INFO Name;
    DECLSPEC_ALIGN(16) OBJECT_HEADER Header;
    ULONG64 Body[4];
} Object;
static OBJECT_TYPE Type;
static OBJECT_CREATE_INFORMATION Information;
static GENERAL_LOOKASIDE Lookaside;
static SECURITY_DESCRIPTOR Descriptor, Supplied, Audited;
static struct { ACL Acl; ACE_HEADER Ace; } Label, Audit;
static ETHREAD Thread;
static EPROCESS Process;
static HANDLE_TABLE Table;
static TOKEN Token, Client;
static SECURITY_IMPERSONATION_LEVEL Level;
static BOOLEAN Impersonating;
static HANDLE_TABLE_ENTRY Entry;
static ULONG Handles, Checks, Contexts, Cached, Lookups;
static NTSTATUS SecurityStatus;

VOID NTAPI SeReleaseSubjectContext(PSECURITY_SUBJECT_CONTEXT Context) { Contexts--; }

VOID NTAPI
SeCaptureSubjectContextEx(PETHREAD ForThread, PEPROCESS ForProcess, PSECURITY_SUBJECT_CONTEXT Context)
{
    memset(Context, 0, sizeof(*Context));
    Context->PrimaryToken = &Token;
    Context->ClientToken = Impersonating ? &Client : NULL;
    Context->ImpersonationLevel = Level;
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

NTSTATUS NTAPI
RtlGetAce(PACL Acl, ULONG Index, PVOID *Ace)
{
    *Ace = Acl + 1;
    return Index == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

/* The name is free, and the object has it from here on */
NTSTATUS NTAPI
ObpLookupObjectName(HANDLE Root, PUNICODE_STRING Name, ULONG Attributes, POBJECT_TYPE ObjectType, KPROCESSOR_MODE Mode,
                    PVOID ParseContext, PSECURITY_QUALITY_OF_SERVICE Qos, PVOID InsertObject, PACCESS_STATE State,
                    POBP_LOOKUP_CONTEXT Context, PVOID *Found, PBOOLEAN AccessChecked)
{
    *AccessChecked = FALSE;
    HOST_CHECK(Name == &Object.Name.Name && InsertObject == &Object.Header.Body);
    Lookups++;
    *Found = InsertObject;
    return STATUS_SUCCESS;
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
    Handles = Checks = Contexts = Cached = Lookups = 0;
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

/* The process holds the privilege or not; a client that does counts instead, unless it may only be identified */
static const struct { BOOLEAN Own, Impersonating, Clients; SECURITY_IMPERSONATION_LEVEL Level; BOOLEAN Held; } Holders[] =
{
    { FALSE, FALSE, FALSE, SecurityAnonymous, FALSE },
    { TRUE, FALSE, FALSE, SecurityAnonymous, TRUE },
    { TRUE, TRUE, FALSE, SecurityImpersonation, FALSE },
    { FALSE, TRUE, TRUE, SecurityImpersonation, TRUE },
    { FALSE, TRUE, TRUE, SecurityDelegation, TRUE },
    { TRUE, TRUE, TRUE, SecurityIdentification, FALSE },
};

/* What is secured needs the privilege, before it has its name; what is not is granted as any other access */
static void
CheckSystemSecurity(BOOLEAN Named, BOOLEAN Required, PSECURITY_DESCRIPTOR Given, ACCESS_MASK Desired, KPROCESSOR_MODE Mode,
                    BOOLEAN Force, ULONG Holder, BOOLEAN Steps)
{
    BOOLEAN Held = Holders[Holder].Held;
    BOOLEAN Wanted = (Desired & ACCESS_SYSTEM_SECURITY) != 0 || Given == &Audited;
    BOOLEAN Refused = Wanted && (Named || Required || Given != NULL) && (Mode == UserMode || Force) && !Held;
    ACCESS_MASK Granted = ((Desired & MAXIMUM_ALLOWED) != 0 ? ALL_ACCESS : Desired & ALL_ACCESS) |
                          (Wanted ? ACCESS_SYSTEM_SECURITY : 0);
    NTSTATUS Expected = Refused ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS;
    PVOID Body = &Object.Header.Body;
    AUX_ACCESS_DATA Data;
    ACCESS_STATE State;
    HANDLE Handle = NULL;
    ACCESS_MASK Access;
    NTSTATUS Status;

    Reset();
    Type.TypeInfo.SecurityRequired = Required;
    Thread.Tcb.PreviousMode = Mode;
    Token.Privileges.Present = Client.Privileges.Present = SEP_PRIVILEGE_BIT(SE_SECURITY_PRIVILEGE);
    Token.Privileges.Enabled = Holders[Holder].Own ? SEP_PRIVILEGE_BIT(SE_SECURITY_PRIVILEGE) : 0;
    Client.Privileges.Enabled = Holders[Holder].Clients ? SEP_PRIVILEGE_BIT(SE_SECURITY_PRIVILEGE) : 0;
    Impersonating = Holders[Holder].Impersonating;
    Level = Holders[Holder].Level;
    Object.Header.Flags |= Mode == KernelMode ? OB_FLAG_KERNEL_MODE : 0;
    Information.SecurityDescriptor = Given;
    Information.Attributes = Force ? OBJ_FORCE_ACCESS_CHECK : 0;
    if (Named)
    {
        Object.Header.InfoMask = OBP_NAME_INFO_MASK;
        Object.Name.QueryReferences = 1;
        RtlInitUnicodeString(&Object.Name.Name, L"Name");
    }

    if (Steps)
    {
        HOST_CHECK(NT_SUCCESS(SeCreateAccessState(&State, &Data, Desired, &Type.TypeInfo.GenericMapping)));
        Status = ObInsertObject(Body, &State, Desired, 0, NULL, NULL);
        Access = State.PreviouslyGrantedAccess;
        SeDeleteAccessState(&State);
    }
    else
    {
        Status = ObInsertObject(Body, NULL, Desired, 0, NULL, &Handle);
        Access = Handles != 0 ? Entry.GrantedAccessBits : 0;
    }

    HOST_CHECK_MSG(Status == Expected && (Refused || Access == Granted),
                   "named %d, type %d, descriptor %d, %#x, mode %d%s, holder %d, steps %d: %#x, access %#x", Named, Required,
                   Given == NULL ? 0 : Given == &Audited ? 2 : 1, (unsigned)Desired, Mode, Force ? " checked" : "", (int)Holder, Steps,
                   (unsigned)Status, (unsigned)Access);
    HOST_CHECK(Handles == (!Refused && !Steps) && (Handle != NULL) == (Handles != 0));
    HOST_CHECK_MSG(Lookups == (Named && !Refused), "a refused object is named");
    HOST_CHECK((Object.Header.PointerCount - Cached == 0) == Refused);
    HOST_CHECK(Contexts == 0 && (!Named || Object.Name.QueryReferences == 1));
    Object.Header.InfoMask = 0;
}

int
main(void)
{
    static const GENERIC_MAPPING Mapping = { READ_ACCESS, STANDARD_RIGHTS_WRITE | 0x2, STANDARD_RIGHTS_EXECUTE | 0x4, ALL_ACCESS };
    static const PSECURITY_DESCRIPTOR Descriptors[] = { NULL, &Supplied, &Audited };
    static const ACCESS_MASK Masks[] = { ALL_ACCESS, 0x1, MAXIMUM_ALLOWED, ALL_ACCESS | ACCESS_SYSTEM_SECURITY,
                                         ACCESS_SYSTEM_SECURITY, MAXIMUM_ALLOWED | ACCESS_SYSTEM_SECURITY };
    /* The entries that audit nothing, none at all being the last case, and some that do, for which no list stands too */
    static const UCHAR Quiet[] = { SYSTEM_MANDATORY_LABEL_ACE_TYPE, SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE,
                                   SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE, SYSTEM_ACCESS_FILTER_ACE_TYPE, 0 };
    static const UCHAR Heard[] = { SYSTEM_AUDIT_ACE_TYPE, SYSTEM_SCOPED_POLICY_ID_ACE_TYPE, SYSTEM_AUDIT_CALLBACK_ACE_TYPE,
                                   ACCESS_ALLOWED_ACE_TYPE, 0 };
    AUX_ACCESS_DATA Data;
    ACCESS_STATE State;
    ULONG Mode, i, j, k, Holder, Kind;

    Label.Acl.AceCount = Audit.Acl.AceCount = 1;
    Label.Ace.AceType = SYSTEM_MANDATORY_LABEL_ACE_TYPE;
    Audit.Ace.AceType = SYSTEM_AUDIT_ACE_TYPE;
    ((PISECURITY_DESCRIPTOR)&Supplied)->Control = ((PISECURITY_DESCRIPTOR)&Audited)->Control = SE_SACL_PRESENT;
    ((PISECURITY_DESCRIPTOR)&Supplied)->Sacl = &Label.Acl;
    ((PISECURITY_DESCRIPTOR)&Audited)->Sacl = &Audit.Acl;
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
    SecurityStatus = STATUS_SUCCESS;

    for (Kind = 0; Kind < RTL_NUMBER_OF(Quiet); Kind++)
    {
        const BOOLEAN Last = (Kind == RTL_NUMBER_OF(Quiet) - 1);

        Label.Ace.AceType = Quiet[Kind];
        Label.Acl.AceCount = !Last;
        Audit.Ace.AceType = Heard[Kind];
        ((PISECURITY_DESCRIPTOR)&Audited)->Sacl = Last ? NULL : &Audit.Acl;
        for (i = 0; i < RTL_NUMBER_OF(Descriptors); i++)
        {
            for (j = 0; j < RTL_NUMBER_OF(Masks); j++)
            {
                for (k = 0; k < 32; k++)
                {
                    for (Holder = 0; Holder < RTL_NUMBER_OF(Holders); Holder++)
                        CheckSystemSecurity(k & 1, (k & 2) != 0, Descriptors[i], Masks[j], (k & 4) ? UserMode : KernelMode,
                                            (k & 8) != 0, Holder, (k & 16) != 0);
                }
            }
        }
    }
    return HOST_CHECK_DONE();
}
