/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     SeAccessCheckWithHint and SeAccessCheckEx behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef BOOLEAN (NTAPI *PSE_CHECK_HINT)(PSECURITY_DESCRIPTOR, ULONG, PSECURITY_SUBJECT_CONTEXT, BOOLEAN, ACCESS_MASK,
                                        ACCESS_MASK, PPRIVILEGE_SET *, PGENERIC_MAPPING, KPROCESSOR_MODE,
                                        PACCESS_MASK, PNTSTATUS);
typedef BOOLEAN (NTAPI *PSE_CHECK_EX)(PSECURITY_SUBJECT_CONTEXT, BOOLEAN, PSE_ACCESS_REQUEST, PSE_ACCESS_REPLY,
                                      PVOID, KPROCESSOR_MODE);

static GENERIC_MAPPING Mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
static const GUID GuidA = { 0xa1a1a1a1, 0x1, 0x2, { 3, 3, 3, 3, 3, 3, 3, 3 } };
static const GUID GuidB = { 0xb2b2b2b2, 0x1, 0x2, { 3, 3, 3, 3, 3, 3, 3, 3 } };

typedef struct _TEST_SD
{
    SECURITY_DESCRIPTOR Sd;
    UCHAR Acl[256];
} TEST_SD, *PTEST_SD;

static PSE_CHECK_HINT pHint;
static PSID CallerSid;
static PTOKEN_USER CallerUser;
static PSE_CHECK_EX pEx;

static VOID BuildSd(PTEST_SD Test, BOOLEAN ObjectAces, PSID Owner)
{
    PACL Acl = (PACL)Test->Acl;

    RtlCreateSecurityDescriptor(&Test->Sd, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Test->Sd, Owner, FALSE);
    RtlSetGroupSecurityDescriptor(&Test->Sd, SeExports->SeLocalSystemSid, FALSE);
    RtlCreateAcl(Acl, sizeof(Test->Acl), ACL_REVISION4);
    RtlAddAccessAllowedAce(Acl, ACL_REVISION, FILE_GENERIC_READ, SeExports->SeWorldSid);
    if (ObjectAces)
    {
        PACCESS_ALLOWED_OBJECT_ACE Ace;
        ULONG SidLength = RtlLengthSid(SeExports->SeWorldSid);

        Acl->AclRevision = ACL_REVISION4;
        Ace = (PACCESS_ALLOWED_OBJECT_ACE)((PUCHAR)Acl + sizeof(ACL) + ((PACE_HEADER)(Acl + 1))->AceSize);
        Ace->Header.AceType = ACCESS_ALLOWED_OBJECT_ACE_TYPE;
        Ace->Header.AceFlags = 0;
        Ace->Header.AceSize = (USHORT)(FIELD_OFFSET(ACCESS_ALLOWED_OBJECT_ACE, InheritedObjectType) + SidLength);
        Ace->Mask = FILE_WRITE_DATA;
        Ace->Flags = ACE_OBJECT_TYPE_PRESENT;
        Ace->ObjectType = GuidB;
        RtlCopySid(SidLength, &Ace->InheritedObjectType, SeExports->SeWorldSid);
        Acl->AceCount++;
    }
    RtlSetDaclSecurityDescriptor(&Test->Sd, TRUE, Acl, FALSE);
}

static VOID Hint(PTEST_SD Sd, PSECURITY_SUBJECT_CONTEXT Subject, ULONG Flags, ACCESS_MASK Desired,
                 KPROCESSOR_MODE Mode, BOOLEAN ExpectResult, ACCESS_MASK ExpectGranted, NTSTATUS ExpectStatus,
                 const char *What)
{
    ACCESS_MASK Granted = 0x5a5a5a5a, RefGranted = 0x5a5a5a5a;
    NTSTATUS Status = 0x5a5a5a5a, RefStatus = 0x5a5a5a5a;
    PPRIVILEGE_SET Privileges = (PVOID)1, RefPrivileges = (PVOID)1;
    BOOLEAN Result, Ref;

    Ref = SeAccessCheck(&Sd->Sd, Subject, FALSE, Desired, 0, &RefPrivileges, &Mapping, Mode, &RefGranted, &RefStatus);
    Result = pHint(&Sd->Sd, Flags, Subject, FALSE, Desired, 0, &Privileges, &Mapping, Mode, &Granted, &Status);
    ok(Ref == ExpectResult && RefGranted == ExpectGranted && RefStatus == ExpectStatus,
       "SeAccessCheck %s: %u %lx %lx, expected %u %lx %lx\n", What, Ref, RefGranted, RefStatus, ExpectResult,
       ExpectGranted, ExpectStatus);
    ok(Result == Ref && Granted == RefGranted && Status == RefStatus,
       "hint %lx %s: %u %lx %lx, expected %u %lx %lx\n", Flags, What, Result, Granted, Status, Ref, RefGranted,
       RefStatus);
    ok(Privileges == NULL && RefPrivileges == NULL, "hint %lx %s: privileges %p %p\n", Flags, What, Privileges,
       RefPrivileges);
    if (Privileges && Privileges != (PVOID)1)
        SeFreePrivileges(Privileges);
    if (RefPrivileges && RefPrivileges != (PVOID)1)
        SeFreePrivileges(RefPrivileges);
}

static VOID HintSweep(ULONG Flags)
{
    SECURITY_SUBJECT_CONTEXT Subject;
    TEST_SD Sd;

    BuildSd(&Sd, FALSE, CallerSid);
    SeCaptureSubjectContext(&Subject);
    Hint(&Sd, &Subject, Flags, FILE_READ_DATA, UserMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "read");
    Hint(&Sd, &Subject, Flags, FILE_WRITE_DATA, UserMode, FALSE, 0, STATUS_ACCESS_DENIED, "write");
    Hint(&Sd, &Subject, Flags, MAXIMUM_ALLOWED, UserMode, TRUE, FILE_GENERIC_READ | WRITE_DAC, STATUS_SUCCESS, "max");
    Hint(&Sd, &Subject, Flags, WRITE_DAC | READ_CONTROL, UserMode, TRUE, WRITE_DAC | READ_CONTROL, STATUS_SUCCESS,
         "owner");
    Hint(&Sd, &Subject, Flags, ACCESS_SYSTEM_SECURITY, UserMode, FALSE, 0, STATUS_PRIVILEGE_NOT_HELD, "sacl");
    Hint(&Sd, &Subject, Flags, GENERIC_READ, UserMode, FALSE, 0, STATUS_ACCESS_DENIED, "generic");
    Hint(&Sd, &Subject, Flags, 0, UserMode, FALSE, 0, STATUS_ACCESS_DENIED, "nothing");
    Hint(&Sd, &Subject, Flags, FILE_WRITE_DATA, KernelMode, TRUE, FILE_WRITE_DATA, STATUS_SUCCESS, "kernel");
    SeReleaseSubjectContext(&Subject);
}

#define UNTOUCHED 0x5a5a5a5a

static ACCESS_MASK Moved;

static VOID Ex(PSECURITY_SUBJECT_CONTEXT Subject, PSE_ACCESS_REQUEST Request, PSE_ACCESS_REPLY Reply,
               KPROCESSOR_MODE Mode, BOOLEAN ExpectResult, ACCESS_MASK ExpectGranted, NTSTATUS ExpectStatus,
               const char *What)
{
    ACCESS_MASK Desired = Request->DesiredAccess, Previous = Request->PreviouslyGrantedAccess;
    BOOLEAN Result;
    ULONG i;

    for (i = 0; i < 4; i++)
    {
        Reply->GrantedAccess[i] = UNTOUCHED;
        Reply->AccessStatus[i] = UNTOUCHED;
    }
    Result = pEx(Subject, FALSE, Request, Reply, NULL, Mode);
    if (!(Desired & MAXIMUM_ALLOWED))
        Desired &= ~Moved;
    ok(Request->DesiredAccess == Desired && Request->PreviouslyGrantedAccess == (Previous | Moved),
       "ex %s: request %lx %lx, expected %lx %lx\n", What, Request->DesiredAccess, Request->PreviouslyGrantedAccess,
       Desired, Previous | Moved);
    ok(Result == ExpectResult && Reply->GrantedAccess[0] == ExpectGranted && Reply->AccessStatus[0] == ExpectStatus,
       "ex %s: %u %lx %lx, expected %u %lx %lx\n", What, Result, Reply->GrantedAccess[0], Reply->AccessStatus[0],
       ExpectResult, ExpectGranted, ExpectStatus);
    for (i = 1; i < 4; i++)
        ok(Reply->GrantedAccess[i] == UNTOUCHED && Reply->AccessStatus[i] == UNTOUCHED,
           "ex %s: entry %lu written %lx %lx\n", What, i, Reply->GrantedAccess[i], Reply->AccessStatus[i]);
}

static VOID ExSweep(PSID Owner, BOOLEAN OwnerRightsAce)
{
    SECURITY_SUBJECT_CONTEXT Subject;
    TEST_SD Sd;
    SE_SECURITY_DESCRIPTOR SeSd;
    SE_ACCESS_REQUEST Request;
    SE_ACCESS_REPLY Reply;
    ACCESS_MASK Granted[4];
    NTSTATUS Status[4];
    OBJECT_TYPE_LIST Types[3];
    BOOLEAN System = (Owner == CallerSid);
    ACCESS_MASK Owned = System ? (READ_CONTROL | WRITE_DAC) : 0;

    BuildSd(&Sd, TRUE, Owner);
    if (OwnerRightsAce)
    {
        UCHAR OwnerRights[SECURITY_SID_SIZE(1)];
        static SID_IDENTIFIER_AUTHORITY Creator = { SECURITY_CREATOR_SID_AUTHORITY };

        RtlInitializeSid((PSID)OwnerRights, &Creator, 1);
        *RtlSubAuthoritySid((PSID)OwnerRights, 0) = SECURITY_CREATOR_OWNER_RIGHTS_RID;
        RtlAddAccessAllowedAce((PACL)Sd.Acl, ACL_REVISION4, FILE_READ_EA, (PSID)OwnerRights);
    }
    SeCaptureSubjectContext(&Subject);
    SeSd.Size = sizeof(SeSd);
    SeSd.Flags = 0;
    SeSd.SecurityDescriptor = &Sd.Sd;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Size = sizeof(Request);
    Request.SeSecurityDescriptor = &SeSd;
    Request.GenericMapping = &Mapping;
    RtlZeroMemory(&Reply, sizeof(Reply));
    Reply.Size = sizeof(Reply);
    Reply.ResultListCount = 1;
    Reply.GrantedAccess = Granted;
    Reply.AccessStatus = Status;

    Types[0].Level = ACCESS_OBJECT_GUID;
    Types[0].Sbz = 0;
    Types[0].ObjectType = (GUID *)&GuidA;
    Types[1].Level = ACCESS_PROPERTY_SET_GUID;
    Types[1].Sbz = 0;
    Types[1].ObjectType = (GUID *)&GuidB;
    Types[2].Level = ACCESS_PROPERTY_SET_GUID;
    Types[2].Sbz = 0;
    Types[2].ObjectType = (GUID *)&GuidA;

    if (OwnerRightsAce)
    {
        BOOLEAN Result;

        Request.DesiredAccess = FILE_WRITE_DATA;
        Result = pEx(&Subject, FALSE, &Request, &Reply, NULL, KernelMode);
        ok(Result && Granted[0] == FILE_WRITE_DATA && Status[0] == STATUS_SUCCESS,
           "owner rights kernel write: %u %lx %lx\n", Result, Granted[0], Status[0]);
        Request.ObjectTypeListCount = 3;
        Request.ObjectTypeList = Types;
        Reply.ResultListCount = 3;
        Request.DesiredAccess = FILE_READ_DATA;
        Result = pEx(&Subject, FALSE, &Request, &Reply, NULL, UserMode);
        ok(Result && Granted[0] == FILE_READ_DATA && Status[0] == STATUS_SUCCESS,
           "owner rights list read: %u %lx %lx\n", Result, Granted[0], Status[0]);
        Request.ObjectTypeListCount = 0;
        Request.ObjectTypeList = NULL;
        Reply.ResultListCount = 1;
        Request.DesiredAccess = WRITE_DAC | FILE_READ_DATA;
        Result = pEx(&Subject, FALSE, &Request, &Reply, NULL, UserMode);
        ok(!Result && Granted[0] == 0 && Status[0] == STATUS_ACCESS_DENIED &&
           Request.DesiredAccess == (WRITE_DAC | FILE_READ_DATA) && Request.PreviouslyGrantedAccess == 0,
           "owner rights write dac: %u %lx %lx request %lx %lx\n", Result, Granted[0], Status[0],
           Request.DesiredAccess, Request.PreviouslyGrantedAccess);
        Request.DesiredAccess = MAXIMUM_ALLOWED;
        Request.PreviouslyGrantedAccess = 0;
        Result = pEx(&Subject, FALSE, &Request, &Reply, NULL, UserMode);
        ok(Result && Granted[0] == FILE_GENERIC_READ && Status[0] == STATUS_SUCCESS &&
           Request.DesiredAccess == MAXIMUM_ALLOWED && Request.PreviouslyGrantedAccess == 0,
           "owner rights max: %u %lx %lx request %lx %lx\n", Result, Granted[0], Status[0],
           Request.DesiredAccess, Request.PreviouslyGrantedAccess);
        SeReleaseSubjectContext(&Subject);
        return;
    }

    Request.DesiredAccess = FILE_READ_DATA;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "read");
    Ex(&Subject, &Request, &Reply, KernelMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "kernel read");
    Request.DesiredAccess = FILE_WRITE_DATA;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, 0, STATUS_ACCESS_DENIED, "write");
    Ex(&Subject, &Request, &Reply, KernelMode, TRUE, FILE_WRITE_DATA, STATUS_SUCCESS, "kernel write");
    Request.DesiredAccess = WRITE_DAC | FILE_READ_DATA;
    Moved = System ? WRITE_DAC : 0;
    Ex(&Subject, &Request, &Reply, UserMode, System, System ? WRITE_DAC | FILE_READ_DATA : 0,
       System ? STATUS_SUCCESS : STATUS_ACCESS_DENIED, "owner right");
    Moved = 0;
    Request.PreviouslyGrantedAccess = 0;
    Request.DesiredAccess = MAXIMUM_ALLOWED;
    Moved = Owned;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_GENERIC_READ | Owned, STATUS_SUCCESS, "max");
    Moved = 0;
    Request.PreviouslyGrantedAccess = 0;
    Ex(&Subject, &Request, &Reply, KernelMode, TRUE, FILE_ALL_ACCESS, STATUS_SUCCESS, "kernel max");
    Request.DesiredAccess = GENERIC_READ;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, 0, STATUS_ACCESS_DENIED, "generic");
    Request.DesiredAccess = FILE_READ_DATA;
    Request.PreviouslyGrantedAccess = FILE_WRITE_DATA;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_READ_DATA | FILE_WRITE_DATA, STATUS_SUCCESS, "previous");
    Request.DesiredAccess = 0;
    Request.PreviouslyGrantedAccess = 0;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, 0, STATUS_ACCESS_DENIED, "nothing");
    Ex(&Subject, &Request, &Reply, KernelMode, TRUE, 0, STATUS_SUCCESS, "kernel nothing");
    Request.PreviouslyGrantedAccess = FILE_READ_DATA;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "nothing, previous read");
    Request.PreviouslyGrantedAccess = 0;

    Request.DesiredAccess = FILE_READ_DATA;
    SeSd.Flags = 1;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "descriptor flags");
    SeSd.Flags = 0;
    Reply.ResultListCount = 0;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "no result count");
    Reply.ResultListCount = 2;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, 0, STATUS_INVALID_PARAMETER, "two results, no types");
    Reply.ResultListCount = 1;
    Request.Size = 0;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, UNTOUCHED, STATUS_INVALID_PARAMETER, "request size 0");
    Request.Size = sizeof(Request);
    SeSd.Size = 0;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, UNTOUCHED, STATUS_INVALID_PARAMETER, "descriptor size 0");
    SeSd.Size = sizeof(SeSd);
    Reply.Size = 0;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, UNTOUCHED, UNTOUCHED, "reply size 0");
    Reply.Size = sizeof(Reply);

    Request.ObjectTypeListCount = 3;
    Request.ObjectTypeList = Types;
    Request.DesiredAccess = FILE_WRITE_DATA;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, 0, STATUS_ACCESS_DENIED, "types, write");
    Request.DesiredAccess = FILE_READ_DATA;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "types, read");
    Request.ObjectTypeListCount = 1;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "one type, read");
    Request.ObjectTypeListCount = 3;
    Reply.ResultListCount = 3;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "list, read");
    Ex(&Subject, &Request, &Reply, KernelMode, TRUE, FILE_READ_DATA, STATUS_SUCCESS, "list, kernel read");
    Request.DesiredAccess = FILE_WRITE_DATA;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, 0, STATUS_ACCESS_DENIED, "list, write");
    Request.DesiredAccess = MAXIMUM_ALLOWED;
    Moved = Owned;
    Ex(&Subject, &Request, &Reply, UserMode, TRUE, FILE_GENERIC_READ | Owned, STATUS_SUCCESS, "list, max");
    Moved = 0;
    Request.PreviouslyGrantedAccess = 0;
    Request.DesiredAccess = FILE_READ_DATA;
    Reply.ResultListCount = 2;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, 0, STATUS_INVALID_PARAMETER, "list of 3, 2 results");
    Reply.ResultListCount = 4;
    Ex(&Subject, &Request, &Reply, UserMode, FALSE, 0, STATUS_INVALID_PARAMETER, "list of 3, 4 results");
    SeReleaseSubjectContext(&Subject);
}

static VOID TestAccessState(VOID)
{
    ACCESS_STATE State;
    UCHAR Aux[0x100];
    SECURITY_SUBJECT_CONTEXT Subject;
    TEST_SD Sd;
    ACCESS_MASK Granted;
    NTSTATUS Status;
    BOOLEAN Result;

    ok_eq_hex(SeCreateAccessState(&State, (PAUX_ACCESS_DATA)Aux, GENERIC_READ | FILE_WRITE_DATA, &Mapping),
              STATUS_SUCCESS);
    ok_eq_hex(State.OriginalDesiredAccess, FILE_GENERIC_READ | FILE_WRITE_DATA);
    ok_eq_hex(State.RemainingDesiredAccess, FILE_GENERIC_READ | FILE_WRITE_DATA);
    SeDeleteAccessState(&State);

    BuildSd(&Sd, FALSE, SeExports->SeAliasGuestsSid);
    SeCaptureSubjectContext(&Subject);
    Granted = 0x5a5a5a5a;
    Result = SeAccessCheck(&Sd.Sd, &Subject, FALSE, MAXIMUM_ALLOWED | GENERIC_READ, 0, NULL, &Mapping, UserMode,
                           &Granted, &Status);
    ok(!Result && Granted == 0 && Status == STATUS_ACCESS_DENIED, "max generic read: %u %lx %lx\n", Result, Granted,
       Status);
    Result = SeAccessCheck(&Sd.Sd, &Subject, FALSE, MAXIMUM_ALLOWED | GENERIC_WRITE, 0, NULL, &Mapping, UserMode,
                           &Granted, &Status);
    ok(!Result && Granted == 0 && Status == STATUS_ACCESS_DENIED, "max generic write: %u %lx %lx\n", Result, Granted,
       Status);
    Result = SeAccessCheck(&Sd.Sd, &Subject, FALSE, MAXIMUM_ALLOWED | FILE_WRITE_DATA, 0, NULL, &Mapping, UserMode,
                           &Granted, &Status);
    ok(!Result && Granted == 0 && Status == STATUS_ACCESS_DENIED, "max write: %u %lx %lx\n", Result, Granted, Status);
    Result = SeAccessCheck(&Sd.Sd, &Subject, FALSE, MAXIMUM_ALLOWED | FILE_READ_DATA, 0, NULL, &Mapping, UserMode,
                           &Granted, &Status);
    ok(Result && Granted == FILE_GENERIC_READ && Status == STATUS_SUCCESS, "max read: %u %lx %lx\n", Result, Granted,
       Status);
    Result = SeAccessCheck(&Sd.Sd, &Subject, FALSE, MAXIMUM_ALLOWED | FILE_WRITE_DATA, FILE_WRITE_DATA, NULL, &Mapping,
                           UserMode, &Granted, &Status);
    ok(!Result && Granted == 0 && Status == STATUS_ACCESS_DENIED, "max write, write granted before: %u %lx %lx\n",
       Result, Granted, Status);
    Result = SeAccessCheck(&Sd.Sd, &Subject, FALSE, GENERIC_ALL, 0, NULL, &Mapping, KernelMode, &Granted, &Status);
    ok(Result && Granted == GENERIC_ALL && Status == STATUS_SUCCESS, "kernel generic all: %u %lx %lx\n", Result,
       Granted, Status);
    SeReleaseSubjectContext(&Subject);
}

static BOOLEAN Lookup(VOID)
{
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, L"SeAccessCheckWithHint");
    pHint = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"SeAccessCheckEx");
    pEx = MmGetSystemRoutineAddress(&Name);
    ok(pHint != NULL && pEx != NULL, "routines missing\n");
    return pHint != NULL && pEx != NULL;
}

START_TEST(SeAccessCheckVariants)
{
    static const ULONG Flags[] = { 0, 1, 2, 4, 8, 0x10, 0x80000000 };
    ULONG i;

    if (!Lookup())
        return;
    {
        PACCESS_TOKEN Token = PsReferencePrimaryToken(PsGetCurrentProcess());
        NTSTATUS Status = SeQueryInformationToken(Token, TokenUser, (PVOID *)&CallerUser);

        PsDereferencePrimaryToken(Token);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            return;
        CallerSid = CallerUser->User.Sid;
        ok(!RtlEqualSid(CallerSid, SeExports->SeAliasGuestsSid), "caller is Guests\n");
    }
    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
        HintSweep(Flags[i]);
    ExSweep(CallerSid, FALSE);
    ExSweep(SeExports->SeAliasGuestsSid, FALSE);
    ExSweep(CallerSid, TRUE);
    TestAccessState();
    ExFreePool(CallerUser);
}
