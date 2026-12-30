/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     csrss starts the session's window manager with its events and waits for a display that starts late
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/connect.c"
#include "subsystems/win/win32k/win32kbase/eng/engp.h"
#include <hostrt.h>
#include "session.h"

#define POWER_HANDLE ((HANDLE)(ULONG_PTR)0xe8)
#define MEDIA_HANDLE ((HANDLE)(ULONG_PTR)0xec)
#define BAD_HANDLE ((HANDLE)(ULONG_PTR)0x44)
#define DIRECTORY_HANDLE ((HANDLE)(ULONG_PTR)0x100)
#define VIDEO_KEY ((HANDLE)(ULONG_PTR)0x104)
#define MAX_REFERENCES 8

typedef NTSTATUS (NTAPI *SESSION_START)(HANDLE, HANDLE);

typedef struct _REFERENCE
{
    HANDLE Handle;
    ACCESS_MASK Access;
    POBJECT_TYPE Type;
    KPROCESSOR_MODE Mode;
} REFERENCE;

static W32K_SESSION HostSession;

PW32K_SESSION W32kCurrentSession(VOID)
{
    return &HostSession;
}
W32K_FULL_CALLBACKS W32kFullCallbacks;

static OBJECT_TYPE EventType;
POBJECT_TYPE *ExEventObjectType = (POBJECT_TYPE *)&EventType;
static KEVENT PowerEventObject;
static KEVENT MediaEventObject;
static UCHAR CsrProcess[0x1000];
static W32K_PROCESS CsrW32Process;
static REFERENCE References[MAX_REFERENCES];
static ULONG ReferenceCount;
static LONG Outstanding;
static LONG LockDepth;
static ULONG SessionId;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kEnterUserShared(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID) { return &CsrW32Process; }
PEPROCESS NTAPI PsGetCurrentProcess(VOID) { return (PEPROCESS)CsrProcess; }
ULONG NTAPI PsGetCurrentProcessSessionId(VOID) { return SessionId; }

#define MAX_DELAYS 1000

static NTSTATUS BridgeStatus = STATUS_UNSUCCESSFUL;
static NTSTATUS PdevStatus;
static BOOLEAN MissingMap;
static BOOLEAN MapOpen;
static W32K_SURFACE PrimarySurface;
static W32K_PDEV Display = { .PrimarySurface = &PrimarySurface };
static ULONG PdevCreates;
static ULONG DisplayAfterDelays;
static ULONG DelayCount;
static ULONG DisplayAttempts;
static ULONG MonitorStarts;

NTSTATUS WddmBridgeInit(VOID) { return BridgeStatus; }
NTSTATUS WddmHandOverStartSession(PVOID *DxgProcess)
{
    (VOID)DxgProcess;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    static const UNICODE_STRING Video = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\VIDEO");

    HOST_CHECK(Access == KEY_READ);
    HOST_CHECK(RtlEqualUnicodeString(Attributes->ObjectName, &Video, TRUE));
    HOST_CHECK(!MapOpen);
    DisplayAttempts++;
    if (MissingMap && DelayCount < DisplayAfterDelays)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    MapOpen = TRUE;
    *Key = VIDEO_KEY;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    if (Handle == VIDEO_KEY)
    {
        HOST_CHECK(MapOpen);
        MapOpen = FALSE;
    }
    else
        HOST_CHECK(Handle == DIRECTORY_HANDLE);
    return STATUS_SUCCESS;
}

static NTSTATUS W32kReadDeviceMapValue(HANDLE Key, PCWSTR Name, PKEY_VALUE_PARTIAL_INFORMATION Value, ULONG Size)
{
    HOST_CHECK(Key == VIDEO_KEY && MapOpen);

    /* Without MaxObjectNumber the device map has just the Video0 slot. */
    if (wcscmp(Name, L"MaxObjectNumber") == 0)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    HOST_CHECK(wcscmp(Name, L"\\Device\\Video0") == 0);
    if (DelayCount < DisplayAfterDelays)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Size < sizeof(*Value))
        return STATUS_BUFFER_TOO_SMALL;
    Value->Type = REG_SZ;
    Value->DataLength = sizeof(WCHAR);
    RtlZeroMemory(Value->Data, sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static NTSTATUS W32kCreatePdev(ULONG Number, PW32K_PDEV *Result)
{
    HOST_CHECK(Number == 0);
    PdevCreates++;
    *Result = NT_SUCCESS(PdevStatus) ? &Display : NULL;
    return PdevStatus;
}

VOID NTAPI RtlSetActiveConsoleId(ULONG Id)
{
    HOST_CHECK(Id == 1);
}

#include "display_devices_code.h"

NTSTATUS W32kCreateMonitors(VOID)
{
    HOST_CHECK(W32kPrimaryPdev == &Display);
    HOST_CHECK(W32kPdevs.Flink == &Display.Link && W32kPdevs.Blink == &Display.Link);
    MonitorStarts++;
    return STATUS_SUCCESS;
}

VOID W32kPublishSystemInfo(VOID) { }

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Mode == KernelMode && !Alertable);
    HOST_CHECK(Interval->QuadPart == -100LL * 10000);
    HOST_CHECK(DisplayAttempts == DelayCount + 1);
    HOST_CHECK(!MapOpen);
    HOST_CHECK_MSG(LockDepth == 0, "the user lock is held while waiting for a display");
    DelayCount++;
    if (DelayCount >= MAX_DELAYS)
    {
        HOST_CHECK_MSG(FALSE, "the wait for a display does not end");
        exit(HOST_CHECK_DONE());
    }
    return STATUS_SUCCESS;
}

typedef struct _HOST_SID
{
    UCHAR Revision;
    UCHAR SubAuthorityCount;
    SID_IDENTIFIER_AUTHORITY IdentifierAuthority;
    ULONG SubAuthority[2];
} HOST_SID;

static HOST_SID WorldSid = { SID_REVISION, 1, SECURITY_WORLD_SID_AUTHORITY, { SECURITY_WORLD_RID } };
static HOST_SID RestrictedSid = { SID_REVISION, 1, SECURITY_NT_AUTHORITY, { SECURITY_RESTRICTED_CODE_RID } };
static HOST_SID AdminsSid = { SID_REVISION, 2, SECURITY_NT_AUTHORITY,
                              { SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS } };
static SE_EXPORTS HostExports;
PSE_EXPORTS SeExports = &HostExports;

ULONG NTAPI RtlLengthSid(PSID Sid)
{
    return FIELD_OFFSET(SID, SubAuthority) + ((PISID)Sid)->SubAuthorityCount * sizeof(ULONG);
}

BOOLEAN NTAPI RtlValidSid(PSID Sid)
{
    return Sid != NULL && ((PISID)Sid)->Revision == SID_REVISION &&
           ((PISID)Sid)->SubAuthorityCount <= SID_MAX_SUB_AUTHORITIES;
}

static BOOLEAN SidEqual(PSID Left, PSID Right)
{
    return RtlLengthSid(Left) == RtlLengthSid(Right) && memcmp(Left, Right, RtlLengthSid(Left)) == 0;
}

NTSTATUS NTAPI RtlCreateAcl(PACL Acl, ULONG Length, ULONG Revision)
{
    if (Length < sizeof(ACL))
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Acl, sizeof(ACL));
    Acl->AclRevision = (UCHAR)Revision;
    Acl->AclSize = (USHORT)Length;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlAddAccessAllowedAceEx(PACL Acl, ULONG Revision, ULONG Flags, ACCESS_MASK Mask, PSID Sid)
{
    PUCHAR Next = (PUCHAR)(Acl + 1);
    PACCESS_ALLOWED_ACE Ace;
    ULONG Size = FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + RtlLengthSid(Sid);
    USHORT Index;

    (VOID)Revision;
    for (Index = 0; Index < Acl->AceCount; Index++)
        Next += ((PACE_HEADER)Next)->AceSize;
    if ((ULONG)(Next - (PUCHAR)Acl) + Size > Acl->AclSize)
        return STATUS_ALLOTTED_SPACE_EXCEEDED;

    Ace = (PACCESS_ALLOWED_ACE)Next;
    Ace->Header.AceType = ACCESS_ALLOWED_ACE_TYPE;
    Ace->Header.AceFlags = (UCHAR)Flags;
    Ace->Header.AceSize = (USHORT)Size;
    Ace->Mask = Mask;
    memcpy(&Ace->SidStart, Sid, RtlLengthSid(Sid));
    Acl->AceCount++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlCreateSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, ULONG Revision)
{
    RtlZeroMemory(Descriptor, sizeof(SECURITY_DESCRIPTOR));
    ((PISECURITY_DESCRIPTOR)Descriptor)->Revision = (UCHAR)Revision;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlSetOwnerSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, PSID Owner, BOOLEAN Defaulted)
{
    HOST_CHECK(!Defaulted);
    ((PISECURITY_DESCRIPTOR)Descriptor)->Owner = Owner;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlSetDaclSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, BOOLEAN Present, PACL Dacl, BOOLEAN Defaulted)
{
    HOST_CHECK(Present);
    HOST_CHECK(!Defaulted);
    ((PISECURITY_DESCRIPTOR)Descriptor)->Dacl = Dacl;
    ((PISECURITY_DESCRIPTOR)Descriptor)->Control |= SE_DACL_PRESENT;
    return STATUS_SUCCESS;
}

typedef struct _EXPECTED_ACE
{
    UCHAR Flags;
    ACCESS_MASK Mask;
    PSID Sid;
} EXPECTED_ACE;

static ULONG DirectoryCount;
static BOOLEAN DirectorySecured;

/* The descriptor Windows 11 gives the window stations directory:
 * O:BAD:(A;CINPIO;0xf037f;;;WD)(A;CINPIO;0xf037f;;;RC)(A;OIIO;GA;;;WD)(A;OIIO;GA;;;RC)(A;;CCLC;;;BA)(A;;DC;;;WD)(A;;DC;;;RC) */
static VOID CheckWindowStationsDescriptor(PISECURITY_DESCRIPTOR Descriptor)
{
    const EXPECTED_ACE Expected[] =
    {
        { CONTAINER_INHERIT_ACE | NO_PROPAGATE_INHERIT_ACE | INHERIT_ONLY_ACE, 0xf037f, &WorldSid },
        { CONTAINER_INHERIT_ACE | NO_PROPAGATE_INHERIT_ACE | INHERIT_ONLY_ACE, 0xf037f, &RestrictedSid },
        { OBJECT_INHERIT_ACE | INHERIT_ONLY_ACE, GENERIC_ALL, &WorldSid },
        { OBJECT_INHERIT_ACE | INHERIT_ONLY_ACE, GENERIC_ALL, &RestrictedSid },
        { 0, DIRECTORY_QUERY | DIRECTORY_CREATE_OBJECT, &AdminsSid },
        { 0, DIRECTORY_TRAVERSE, &WorldSid },
        { 0, DIRECTORY_TRAVERSE, &RestrictedSid },
    };
    PUCHAR Next;
    PACCESS_ALLOWED_ACE Ace;
    ULONG Index;

    HOST_CHECK_MSG(Descriptor != NULL, "the window stations directory is created without a descriptor");
    if (Descriptor == NULL)
        return;
    HOST_CHECK(Descriptor->Owner != NULL && SidEqual(Descriptor->Owner, &AdminsSid));
    HOST_CHECK((Descriptor->Control & SE_DACL_PRESENT) != 0);
    HOST_CHECK(Descriptor->Dacl != NULL);
    if (Descriptor->Dacl == NULL)
        return;
    HOST_CHECK_MSG(Descriptor->Dacl->AceCount == RTL_NUMBER_OF(Expected), "the DACL has %u entries",
                   (unsigned)Descriptor->Dacl->AceCount);
    if (Descriptor->Dacl->AceCount != RTL_NUMBER_OF(Expected))
        return;

    Next = (PUCHAR)(Descriptor->Dacl + 1);
    for (Index = 0; Index < RTL_NUMBER_OF(Expected); Index++)
    {
        Ace = (PACCESS_ALLOWED_ACE)Next;
        HOST_CHECK_MSG(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE, "entry %u is of type %u", (unsigned)Index,
                       (unsigned)Ace->Header.AceType);
        HOST_CHECK_MSG(Ace->Header.AceFlags == Expected[Index].Flags, "entry %u has the flags %#x", (unsigned)Index,
                       (unsigned)Ace->Header.AceFlags);
        HOST_CHECK_MSG(Ace->Mask == Expected[Index].Mask, "entry %u grants %#x", (unsigned)Index, (unsigned)Ace->Mask);
        HOST_CHECK_MSG(SidEqual(&Ace->SidStart, Expected[Index].Sid), "entry %u names another account", (unsigned)Index);
        Next += Ace->Header.AceSize;
    }
    DirectorySecured = TRUE;
}

NTSTATUS NTAPI ZwCreateDirectoryObject(PHANDLE Directory, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    static const UNICODE_STRING WindowStations = RTL_CONSTANT_STRING(L"\\Windows\\WindowStations");

    (VOID)Access;
    DirectoryCount++;
    HOST_CHECK(Attributes != NULL && Attributes->ObjectName != NULL);
    if (Attributes != NULL && Attributes->ObjectName != NULL &&
        RtlEqualUnicodeString(Attributes->ObjectName, &WindowStations, TRUE))
    {
        CheckWindowStationsDescriptor(Attributes->SecurityDescriptor);
    }
    *Directory = DIRECTORY_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                                         PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    (VOID)Information;
    if (ReferenceCount < MAX_REFERENCES)
    {
        References[ReferenceCount].Handle = Handle;
        References[ReferenceCount].Access = Access;
        References[ReferenceCount].Type = Type;
        References[ReferenceCount].Mode = Mode;
    }
    ReferenceCount++;

    if (Handle == POWER_HANDLE)
        *Object = &PowerEventObject;
    else if (Handle == MEDIA_HANDLE)
        *Object = &MediaEventObject;
    else
        return STATUS_INVALID_HANDLE;
    Outstanding++;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &PowerEventObject || Object == &MediaEventObject);
    Outstanding--;
    return 0;
}

static VOID ResetSession(VOID)
{
    HostExports.SeWorldSid = &WorldSid;
    HostExports.SeRestrictedSid = &RestrictedSid;
    HostExports.SeAliasAdminsSid = &AdminsSid;
    DirectoryCount = 0;
    DirectorySecured = FALSE;
    RtlZeroMemory(&W32kSession, sizeof(W32kSession));
    RtlZeroMemory(&CsrW32Process, sizeof(CsrW32Process));
    RtlZeroMemory(References, sizeof(References));
    ReferenceCount = 0;
    Outstanding = 0;
}

static VOID CheckEventReference(ULONG Index, HANDLE Handle)
{
    HOST_CHECK_MSG(References[Index].Handle == Handle, "reference %u is of handle %p", (unsigned)Index,
                   References[Index].Handle);
    HOST_CHECK_MSG(References[Index].Access == EVENT_ALL_ACCESS, "reference %u asks access %#x", (unsigned)Index,
                   (unsigned)References[Index].Access);
    HOST_CHECK(References[Index].Type == *ExEventObjectType);
    HOST_CHECK(References[Index].Mode == UserMode);
}

static VOID PrepareDisplay(ULONG AfterDelays)
{
    ResetSession();
    SessionId = 1;
    BridgeStatus = STATUS_SUCCESS;
    MissingMap = FALSE;
    MapOpen = FALSE;
    PdevStatus = STATUS_SUCCESS;
    PdevCreates = 0;
    W32kPrimaryPdev = NULL;
    InitializeListHead(&W32kPdevs);
    DisplayAfterDelays = AfterDelays;
    DelayCount = 0;
    DisplayAttempts = 0;
    MonitorStarts = 0;
}

static VOID CheckDisplayAfter(ULONG AfterDelays, ULONG ExpectedDelays, ULONG ExpectedMonitors)
{
    SESSION_START Start = (SESSION_START)(PVOID)NtUserInitialize;
    NTSTATUS Status;

    PrepareDisplay(AfterDelays);
    Status = Start(POWER_HANDLE, MEDIA_HANDLE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(LockDepth == 0 && !MapOpen);
    HOST_CHECK_MSG(DelayCount == ExpectedDelays, "display after %u waits, got %u waits",
                   (unsigned)AfterDelays, (unsigned)DelayCount);
    HOST_CHECK_MSG(DisplayAttempts == ExpectedDelays + 1, "display after %u waits, got %u attempts",
                   (unsigned)AfterDelays, (unsigned)DisplayAttempts);
    HOST_CHECK(PdevCreates == ExpectedMonitors);
    HOST_CHECK(MonitorStarts == ExpectedMonitors);
    HOST_CHECK(W32kPrimaryPdev == (ExpectedMonitors ? &Display : NULL));
    HOST_CHECK(IsListEmpty(&W32kPdevs) == (ExpectedMonitors == 0));
}

static VOID CheckDisplayStart(VOID)
{
    static const PCW32K_SESSION_PART Parts[] = { &W32kPdevSessionPart };
    SESSION_START Start = (SESSION_START)(PVOID)NtUserInitialize;
    NTSTATUS Status;

    HostSessionState.UserState = HOST_SESSION_AREA(Parts);
    CheckDisplayAfter(0, 0, 1);
    CheckDisplayAfter(3, 3, 1);

    /* The initial probe and 150 retries include the display published at 15 seconds. */
    CheckDisplayAfter(149, 149, 1);
    CheckDisplayAfter(150, 150, 1);
    CheckDisplayAfter(151, 150, 0);
    CheckDisplayAfter(MAX_DELAYS, 150, 0);

    /* The graphics kernel has not made the device map yet. */
    PrepareDisplay(1);
    MissingMap = TRUE;
    Status = Start(POWER_HANDLE, MEDIA_HANDLE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(DelayCount == 1 && DisplayAttempts == 2);
    HOST_CHECK(PdevCreates == 1 && MonitorStarts == 1);
    HOST_CHECK(LockDepth == 0 && !MapOpen);

    /* The session still starts when the only published display fails. */
    PrepareDisplay(0);
    PdevStatus = STATUS_NO_MEMORY;
    Status = Start(POWER_HANDLE, MEDIA_HANDLE);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(DisplayAttempts == 1 && PdevCreates == 1);
    HOST_CHECK(DelayCount == 0 && MonitorStarts == 0);
    HOST_CHECK(LockDepth == 0 && !MapOpen);

    /* NtUserInitialize ignores display errors. Check the actual status at its source. */
    PrepareDisplay(0);
    W32kSession.SessionId = SessionId;
    PdevStatus = STATUS_NO_MEMORY;
    Status = W32kStartDisplay(&CsrW32Process);
    HOST_CHECK_MSG(Status == STATUS_NO_MEMORY, "display start returned %#x", (unsigned)Status);
    HOST_CHECK_MSG(DisplayAttempts == 1 && PdevCreates == 1, "%u attempts, %u PDEV creations",
                   (unsigned)DisplayAttempts, (unsigned)PdevCreates);
    HOST_CHECK_MSG(DelayCount == 0 && MonitorStarts == 0, "%u waits, %u monitor starts",
                   (unsigned)DelayCount, (unsigned)MonitorStarts);
    HOST_CHECK(W32kPrimaryPdev == NULL && IsListEmpty(&W32kPdevs));
    HOST_CHECK(LockDepth == 0 && !MapOpen);

    free(HostSessionState.UserState);
    HostSessionState.UserState = NULL;
}

int main(void)
{
    SESSION_START Start = (SESSION_START)(PVOID)NtUserInitialize;
    NTSTATUS Status;

    /* Both handles are events of csrss, referenced with every event right from user mode */
    ResetSession();
    Status = Start(POWER_HANDLE, MEDIA_HANDLE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the session start answers %#x", (unsigned)Status);
    HOST_CHECK_MSG(ReferenceCount == 2, "%u references were taken", (unsigned)ReferenceCount);
    CheckEventReference(0, POWER_HANDLE);
    CheckEventReference(1, MEDIA_HANDLE);
    HOST_CHECK(W32kSession.CsrProcess == PsGetCurrentProcess());
    HOST_CHECK(Outstanding == 2);
    HOST_CHECK((CsrW32Process.Flags & W32K_PROCESS_CSRSS) != 0);
    HOST_CHECK(LockDepth == 0);

    /* Session 0 keeps its window stations in \Windows\WindowStations, secured as Windows 11 secures it */
    HOST_CHECK_MSG(DirectoryCount == 1, "%u directories were created", (unsigned)DirectoryCount);
    HOST_CHECK(DirectorySecured);
    HOST_CHECK(W32kSession.WindowStationsDirectory != NULL);

    /* The session is started once */
    ReferenceCount = 0;
    Status = Start(POWER_HANDLE, MEDIA_HANDLE);
    HOST_CHECK_MSG(Status == STATUS_ACCESS_DENIED, "a second start answers %#x", (unsigned)Status);
    HOST_CHECK(Outstanding == 2);
    HOST_CHECK(LockDepth == 0);

    /* A handle that is no event fails the start and leaves nothing referenced */
    ResetSession();
    Status = Start(POWER_HANDLE, BAD_HANDLE);
    HOST_CHECK_MSG(Status == STATUS_INVALID_HANDLE, "a bad media change handle answers %#x", (unsigned)Status);
    HOST_CHECK(Outstanding == 0);
    HOST_CHECK(W32kSession.CsrProcess == NULL);
    HOST_CHECK((CsrW32Process.Flags & W32K_PROCESS_CSRSS) == 0);

    ResetSession();
    Status = Start(BAD_HANDLE, MEDIA_HANDLE);
    HOST_CHECK_MSG(Status == STATUS_INVALID_HANDLE, "a bad power request handle answers %#x", (unsigned)Status);
    HOST_CHECK(Outstanding == 0);
    HOST_CHECK(W32kSession.CsrProcess == NULL);
    HOST_CHECK(LockDepth == 0);

    CheckDisplayStart();
    return HOST_CHECK_DONE();
}
