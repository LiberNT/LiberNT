/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adjusting a token writes to the caller without the token lock, as a fault there may wait for a file system that wants it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/setokenadj.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <unistd.h>

POBJECT_TYPE SeTokenObjectType;
static SID User = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_LOCAL_SYSTEM_RID}};
static SID Group = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};
static SID_AND_ATTRIBUTES Holders[2];
static LUID_AND_ATTRIBUTES Privileges[2];
static TOKEN Token;
static PUCHAR Caller;
static SIZE_T PageSize;
static ULONG Locked, Identities;
static BOOLEAN AnswerLost;

static VOID Protect(SIZE_T Page, int Protection)
{
    HOST_CHECK(mprotect(Caller + Page * PageSize, PageSize, Protection) == 0);
}

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }

ULONG NTAPI RtlLengthSid(PSID Sid)
{
    return (ULONG)FIELD_OFFSET(SID, SubAuthority[((PISID)Sid)->SubAuthorityCount]);
}

BOOLEAN NTAPI RtlEqualSid(PSID Sid1, PSID Sid2)
{
    return RtlLengthSid(Sid1) == RtlLengthSid(Sid2) && memcmp(Sid1, Sid2, RtlLengthSid(Sid1)) == 0;
}

VOID SepAcquireTokenLockExclusive(PTOKEN Subject)
{
    HOST_CHECK(Locked == 0);
    Locked++;
    Protect(0, PROT_NONE);
    Protect(1, PROT_NONE);
}

VOID SepReleaseTokenLock(PTOKEN Subject)
{
    HOST_CHECK(Locked == 1);
    Locked--;
    Protect(0, AnswerLost ? PROT_READ : PROT_READ | PROT_WRITE);
    Protect(1, PROT_READ | PROT_WRITE);
}

VOID SepNoteTokenPrivilegeFlags(PTOKEN Subject) { HOST_CHECK(Locked == 1); }
VOID SepDropTokenPrivilege(PTOKEN Subject, ULONG Index) { HOST_CHECK_MSG(FALSE, "nothing is removed here"); }
VOID NTAPI ExAllocateLocallyUniqueId(PLUID Luid) { Luid->LowPart = ++Identities; }

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType, KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = &Token;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Locked == 0);
    return 1;
}

NTSTATUS NTAPI SeCaptureSidAndAttributesArray(PSID_AND_ATTRIBUTES Source, ULONG Count, KPROCESSOR_MODE PreviousMode, PVOID Buffer, ULONG Length, POOL_TYPE PoolType, BOOLEAN Force, PSID_AND_ATTRIBUTES *Captured, PULONG CapturedLength)
{
    *Captured = Source;
    return STATUS_SUCCESS;
}

VOID NTAPI SeReleaseSidAndAttributesArray(PSID_AND_ATTRIBUTES Captured, KPROCESSOR_MODE AccessMode, BOOLEAN Force) { }

static VOID Reset(BOOLEAN Lost)
{
    AnswerLost = Lost;
    Protect(0, PROT_READ | PROT_WRITE);
    memset(Caller, 0xcc, 2 * PageSize);
    Privileges[0] = (LUID_AND_ATTRIBUTES){{SE_CHANGE_NOTIFY_PRIVILEGE, 0}, SE_PRIVILEGE_ENABLED_BY_DEFAULT | SE_PRIVILEGE_ENABLED};
    Privileges[1] = (LUID_AND_ATTRIBUTES){{SE_SHUTDOWN_PRIVILEGE, 0}, 0};
    Holders[0] = (SID_AND_ATTRIBUTES){&User, 0};
    Holders[1] = (SID_AND_ATTRIBUTES){&Group, SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED};
    Token.Privileges = Privileges;
    Token.PrivilegeCount = RTL_NUMBER_OF(Privileges);
    Token.UserAndGroups = Holders;
    Token.UserAndGroupCount = RTL_NUMBER_OF(Holders);
    Token.ModifiedId.LowPart = 0;
}

static VOID CheckPrivileges(BOOLEAN DisableAll, BOOLEAN Lost)
{
    PTOKEN_PRIVILEGES Previous = (PTOKEN_PRIVILEGES)Caller;
    PULONG Length = (PULONG)(Caller + PageSize);
    TOKEN_PRIVILEGES Wanted = {1, {{{SE_CHANGE_NOTIFY_PRIVILEGE, 0}, 0}}};
    ULONG64 Outstanding;
    NTSTATUS Status;

    Reset(Lost);
    Outstanding = HostPoolAllocations - HostPoolFrees;
    Status = NtAdjustPrivilegesToken(NULL, DisableAll, DisableAll ? NULL : &Wanted, (ULONG)PageSize, Previous, Length);
    HOST_CHECK_MSG(Status == (Lost ? STATUS_ACCESS_VIOLATION : STATUS_SUCCESS), "privileges, disable all %u, answer lost %u: status 0x%x", DisableAll, Lost, Status);
    HOST_CHECK(*Length == FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) + sizeof(LUID_AND_ATTRIBUTES));
    HOST_CHECK(Privileges[0].Attributes == SE_PRIVILEGE_ENABLED_BY_DEFAULT);
    HOST_CHECK(Privileges[1].Attributes == 0);
    HOST_CHECK(Token.ModifiedId.LowPart == Identities && Identities != 0);
    HOST_CHECK(Locked == 0);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    if (Lost) return;
    HOST_CHECK(Previous->PrivilegeCount == 1);
    HOST_CHECK(Previous->Privileges[0].Luid.LowPart == SE_CHANGE_NOTIFY_PRIVILEGE);
    HOST_CHECK(Previous->Privileges[0].Attributes == (SE_PRIVILEGE_ENABLED_BY_DEFAULT | SE_PRIVILEGE_ENABLED));
    HOST_CHECK(*Length < PageSize && Caller[*Length] == 0xcc);
}

static VOID CheckGroups(BOOLEAN Lost)
{
    PTOKEN_GROUPS Previous = (PTOKEN_GROUPS)Caller;
    PULONG Length = (PULONG)(Caller + PageSize);
    TOKEN_GROUPS Wanted = {1, {{&Group, 0}}};
    ULONG64 Outstanding;
    NTSTATUS Status;

    Reset(Lost);
    Outstanding = HostPoolAllocations - HostPoolFrees;
    Status = NtAdjustGroupsToken(NULL, FALSE, &Wanted, (ULONG)PageSize, Previous, Length);
    HOST_CHECK_MSG(Status == (Lost ? STATUS_ACCESS_VIOLATION : STATUS_SUCCESS), "groups, answer lost %u: status 0x%x", Lost, Status);
    HOST_CHECK(*Length == sizeof(TOKEN_GROUPS) + RtlLengthSid(&Group));
    HOST_CHECK(Holders[1].Attributes == SE_GROUP_ENABLED_BY_DEFAULT);
    HOST_CHECK(Token.ModifiedId.LowPart == Identities && Identities != 0);
    HOST_CHECK(Locked == 0);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    if (Lost) return;
    HOST_CHECK(Previous->GroupCount == 1);
    HOST_CHECK((PUCHAR)Previous->Groups[0].Sid == Caller + sizeof(TOKEN_GROUPS));
    HOST_CHECK(Previous->Groups[0].Attributes == (SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED));
    HOST_CHECK(memcmp(Caller + sizeof(TOKEN_GROUPS), &Group, RtlLengthSid(&Group)) == 0);
    HOST_CHECK(*Length < PageSize && Caller[*Length] == 0xcc);
}

static VOID CheckTooSmall(VOID)
{
    PULONG Length = (PULONG)(Caller + PageSize);
    TOKEN_GROUPS Wanted = {1, {{&Group, 0}}};
    NTSTATUS Status;

    Reset(FALSE);
    Status = NtAdjustPrivilegesToken(NULL, TRUE, NULL, sizeof(ULONG), (PTOKEN_PRIVILEGES)Caller, Length);
    HOST_CHECK(Status == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(*Length == FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) + sizeof(LUID_AND_ATTRIBUTES));
    Status = NtAdjustGroupsToken(NULL, FALSE, &Wanted, sizeof(TOKEN_GROUPS), (PTOKEN_GROUPS)Caller, Length);
    HOST_CHECK(Status == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(*Length == sizeof(TOKEN_GROUPS) + RtlLengthSid(&Group));
    HOST_CHECK(Privileges[0].Attributes == (SE_PRIVILEGE_ENABLED_BY_DEFAULT | SE_PRIVILEGE_ENABLED));
    HOST_CHECK(Holders[1].Attributes == (SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED));
    HOST_CHECK(Token.ModifiedId.LowPart == 0);
    HOST_CHECK(Caller[0] == 0xcc);
}

int main(void)
{
    PageSize = (SIZE_T)sysconf(_SC_PAGESIZE);
    Caller = mmap(NULL, 2 * PageSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Caller != MAP_FAILED);

    CheckPrivileges(FALSE, FALSE);
    CheckPrivileges(TRUE, FALSE);
    CheckPrivileges(FALSE, TRUE);
    CheckGroups(FALSE);
    CheckGroups(TRUE);
    CheckTooSmall();
    return HOST_CHECK_DONE();
}
