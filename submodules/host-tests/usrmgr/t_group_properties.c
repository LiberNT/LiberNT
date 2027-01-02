/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The properties of a group survive missing groups and little memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/cpl/usrmgr/groupprops.c"
#include "pages.h"

typedef struct _DESCRIPTION_BUFFER
{
    LOCALGROUP_INFO_1 Info;
    WCHAR Text[16];
} DESCRIPTION_BUFFER;

typedef struct _MEMBER_BUFFER
{
    union
    {
        LOCALGROUP_MEMBERS_INFO_1 Info1;
        LOCALGROUP_MEMBERS_INFO_2 Info2;
    };
    WCHAR Name[32];
    SID Sid;
} MEMBER_BUFFER;

static BOOL GroupExists = TRUE, MembersReadable = TRUE, Broken;
static SID_NAME_USE MemberKind = SidTypeUser;
static UINT Saves, MembersAdded, MembersRemoved;
static WCHAR MemberName[UNLEN + 1];

NET_API_STATUS WINAPI NetLocalGroupGetInfo(LPCWSTR Server, LPCWSTR Name, DWORD Level, LPBYTE *Buffer)
{
    DESCRIPTION_BUFFER *Group;

    (void)Server;
    HOST_CHECK(Level == 1);
    if (IS_BAD(Name))
        return ERROR_INVALID_PARAMETER;
    if (!GroupExists)
        return NERR_GroupNotFound;
    Group = Track(NetBlocks, sizeof(*Group));
    Copy(Group->Text, "old");
    Group->Info.lgrpi1_name = Group->Info.lgrpi1_comment = Group->Text;
    *Buffer = (LPBYTE)Group;
    return NERR_Success;
}

NET_API_STATUS WINAPI NetLocalGroupSetInfo(LPCWSTR Server, LPCWSTR Name, DWORD Level, LPBYTE Buffer, LPDWORD Parameter)
{
    const LOCALGROUP_INFO_1 *Info = (const LOCALGROUP_INFO_1 *)Buffer;

    (void)Server;
    (void)Level;
    (void)Parameter;
    if (IS_BAD(Name))
        return ERROR_INVALID_PARAMETER;
    if (!GroupExists)
        return NERR_GroupNotFound;
    Saves++;
    Broken = Broken || !Same(Info->lgrpi1_comment, "text 342");
    return NERR_Success;
}

NET_API_STATUS WINAPI NetLocalGroupGetMembers(LPCWSTR Server, LPCWSTR Name, DWORD Level, LPBYTE *Buffer, DWORD Most,
                                              LPDWORD Count, LPDWORD Total, PDWORD_PTR Resume)
{
    MEMBER_BUFFER *Member;

    (void)Server;
    (void)Most;
    (void)Resume;
    if (IS_BAD(Name) || !GroupExists || !MembersReadable)
        return ERROR_ACCESS_DENIED;
    Member = Track(NetBlocks, sizeof(*Member));
    Copy(Member->Name, MemberKind == SidTypeUser && Level == 2 ? "MACHINE\\someone" :
                       MemberKind == SidTypeUser ? "someone" : "Everyone");
    memset(&Member->Sid, 0, sizeof(Member->Sid));
    Member->Sid.Revision = 1;
    Member->Sid.SubAuthorityCount = 1;
    Member->Sid.IdentifierAuthority.Value[5] = 1;
    Member->Info2.lgrmi2_sid = &Member->Sid;
    Member->Info2.lgrmi2_sidusage = MemberKind;
    Member->Info2.lgrmi2_domainandname = Member->Name;
    *Buffer = (LPBYTE)Member;
    *Count = *Total = 1;
    return NERR_Success;
}

NET_API_STATUS WINAPI NetUserEnum(LPCWSTR Server, DWORD Level, DWORD Filter, LPBYTE *Buffer, DWORD Most, LPDWORD Count,
                                  LPDWORD Total, PDWORD Resume)
{
    (void)Server;
    (void)Level;
    (void)Filter;
    (void)Buffer;
    (void)Most;
    (void)Count;
    (void)Total;
    (void)Resume;
    return ERROR_ACCESS_DENIED;
}

NET_API_STATUS WINAPI NetLocalGroupAddMembers(LPCWSTR Server, LPCWSTR Group, DWORD Level, LPBYTE Buffer, DWORD Count)
{
    (void)Server;
    (void)Group;
    (void)Level;
    (void)Buffer;
    (void)Count;
    MembersAdded++;
    return NERR_Success;
}

NET_API_STATUS WINAPI NetLocalGroupDelMembers(LPCWSTR Server, LPCWSTR Group, DWORD Level, LPBYTE Buffer, DWORD Count)
{
    (void)Server;
    (void)Group;
    (void)Level;
    (void)Buffer;
    (void)Count;
    MembersRemoved++;
    return NERR_Success;
}

PSID_IDENTIFIER_AUTHORITY WINAPI GetSidIdentifierAuthority(PSID Sid)
{
    return &((SID *)Sid)->IdentifierAuthority;
}

PUCHAR WINAPI GetSidSubAuthorityCount(PSID Sid)
{
    return &((SID *)Sid)->SubAuthorityCount;
}

PDWORD WINAPI GetSidSubAuthority(PSID Sid, DWORD Index)
{
    return &((SID *)Sid)->SubAuthority[Index];
}

BOOL WINAPI ConvertSidToStringSidW(PSID Sid, LPWSTR *Text)
{
    HOST_CHECK(((SID *)Sid)->IdentifierAuthority.Value[5] == 1);
    *Text = Track(HeapBlocks, 16 * sizeof(WCHAR));
    Copy(*Text, "S-1-1-0");
    return TRUE;
}

LRESULT ListMessage(INT Item, UINT Message, WPARAM First, LPARAM Second)
{
    (void)First;
    if (Message == LVM_GETITEMTEXTW)
        lstrcpyW(((LPLVITEMW)Second)->pszText, Item == IDC_GROUPS_LIST ? AccountName : MemberName);
    return 0;
}

static void LeaveSheet(void)
{
}

static void Open(void (*Use)(void))
{
    UseSheet = Use;
    GroupProperties(PAGE(7));
}

static void ShowMember(const char *Name, UINT Kind)
{
    MemberKind = Kind;
    Open(LeaveSheet);
    HOST_CHECK_MSG(Saves == 1 && !Broken, "%s: saved %u times", Name, Saves);
    HOST_CHECK_MSG(Inserted == 1 && Same(LastItem, Kind == SidTypeUser ? "someone" : "Everyone (S-1-1-0)"),
                   "%s: wrong member", Name);
    HOST_CHECK_MSG(LastImage == (Kind == SidTypeUser ? 1u : 0u), "%s: icon %u", Name, LastImage);
}

static void AddMember(void)
{
    PressButton(0, IDC_GROUP_GENERAL_ADD);
}

static void MemberAdded(const char *Name, UINT Kind)
{
    MemberKind = Kind;
    Open(AddMember);
    HOST_CHECK_MSG(MembersAdded == 1 && Inserted == 2, "%s: added %u, shown %u", Name, MembersAdded, Inserted);
    HOST_CHECK_MSG(LastImage == (Kind == SidTypeUser ? 1u : 0u), "%s: icon %u", Name, LastImage);
}

static void MissingGroup(const char *Name, UINT Unused)
{
    (void)Unused;
    GroupExists = FALSE;
    Open(LeaveSheet);
    HOST_CHECK_MSG(Saves == 0, "%s: saved %u times", Name, Saves);
    HOST_CHECK_MSG(Messages != 0 && Closed != 0, "%s: %u messages, closed %u times", Name, Messages, Closed);
}

static void UnreadableMembers(const char *Name, UINT Unused)
{
    (void)Unused;
    MembersReadable = FALSE;
    Open(LeaveSheet);
    HOST_CHECK_MSG(Inserted == 0 && Saves == 1, "%s: %u members, saved %u times", Name, Inserted, Saves);
}

static void LittleMemory(const char *Name, UINT Allocations)
{
    AllocationsLeft = Allocations;
    Open(LeaveSheet);
    HOST_CHECK_MSG(!Broken, "%s: saved without a text", Name);
}

static void PressRemove(void)
{
    PressButton(0, IDC_GROUP_GENERAL_REMOVE);
}

static void LongNames(const char *Name, UINT Unused)
{
    UINT Index;

    (void)Unused;
    for (Index = 0; Index < UNLEN; Index++)
        AccountName[Index] = MemberName[Index] = 'n';
    Open(PressRemove);
    HOST_CHECK_MSG(MembersRemoved == 1, "%s: removed %u", Name, MembersRemoved);
}

int main(void)
{
    UINT Allocations;

    Copy(AccountName, "group");
    Copy(MemberName, "someone");
    Isolated("user shown", ShowMember, SidTypeUser);
    Isolated("well-known group shown", ShowMember, SidTypeWellKnownGroup);
    Isolated("user added", MemberAdded, SidTypeUser);
    Isolated("well-known group added", MemberAdded, SidTypeWellKnownGroup);
    Isolated("missing group", MissingGroup, 0);
    Isolated("unreadable members", UnreadableMembers, 0);
    Isolated("long names", LongNames, 0);
    for (Allocations = 0; Allocations < 3; Allocations++)
        Isolated("allocations", LittleMemory, Allocations);
    return HOST_CHECK_DONE();
}
