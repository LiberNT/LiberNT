/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The properties of a user survive missing users and little memory and save the home folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/cpl/usrmgr/userprops.c"
#include "pages.h"

typedef struct _USER_BUFFER
{
    USER_INFO_3 Info;
    WCHAR Drive[4];
    WCHAR Text[16];
} USER_BUFFER;

typedef struct _GROUP_BUFFER
{
    LOCALGROUP_USERS_INFO_0 Info;
    WCHAR Name[16];
} GROUP_BUFFER;

static BOOL UserExists = TRUE, GroupsReadable = TRUE, IsMember = TRUE, Remote, StoredRemote, Broken;
static UINT Saves, ProfileSaves, GroupsAdded;
static WCHAR SavedDrive[8], SavedHome[32], GroupName[UNLEN + 1];

NET_API_STATUS WINAPI NetUserGetInfo(LPCWSTR Server, LPCWSTR Name, DWORD Level, LPBYTE *Buffer)
{
    USER_BUFFER *User;

    (void)Server;
    HOST_CHECK(Level == 3);
    if (IS_BAD(Name))
        return ERROR_INVALID_PARAMETER;
    if (!UserExists)
        return NERR_UserNotFound;
    User = Track(NetBlocks, sizeof(*User));
    memset(User, 0, sizeof(*User));
    Copy(User->Drive, StoredRemote ? "H:" : "");
    Copy(User->Text, "old");
    User->Info.usri3_home_dir_drive = User->Drive;
    User->Info.usri3_home_dir = User->Info.usri3_profile = User->Info.usri3_script_path = User->Text;
    User->Info.usri3_full_name = User->Info.usri3_comment = User->Text;
    *Buffer = (LPBYTE)User;
    return NERR_Success;
}

NET_API_STATUS WINAPI NetUserSetInfo(LPCWSTR Server, LPCWSTR Name, DWORD Level, LPBYTE Buffer, LPDWORD Parameter)
{
    const USER_INFO_3 *Info = (const USER_INFO_3 *)Buffer;

    (void)Server;
    (void)Name;
    (void)Level;
    (void)Parameter;
    Saves++;
    if (!Info->usri3_profile || !Info->usri3_script_path || !Info->usri3_home_dir || !Info->usri3_home_dir_drive ||
        !Info->usri3_full_name || !Info->usri3_comment)
    {
        Broken = TRUE;
        return NERR_Success;
    }
    if (Same(Info->usri3_profile, "text 381"))
    {
        ProfileSaves++;
        lstrcpyW(SavedDrive, Info->usri3_home_dir_drive);
        lstrcpyW(SavedHome, Info->usri3_home_dir);
    }
    return NERR_Success;
}

NET_API_STATUS WINAPI NetUserGetLocalGroups(LPCWSTR Server, LPCWSTR Name, DWORD Level, DWORD Flags, LPBYTE *Buffer,
                                            DWORD Most, LPDWORD Count, LPDWORD Total)
{
    GROUP_BUFFER *Group;

    (void)Server;
    (void)Level;
    (void)Flags;
    (void)Most;
    if (IS_BAD(Name) || !GroupsReadable || !UserExists)
        return NERR_UserNotFound;
    Group = Track(NetBlocks, sizeof(*Group));
    Copy(Group->Name, "Users");
    Group->Info.lgrui0_name = Group->Name;
    *Buffer = (LPBYTE)Group;
    *Count = *Total = IsMember ? 1 : 0;
    return NERR_Success;
}

NET_API_STATUS WINAPI NetLocalGroupEnum(LPCWSTR Server, DWORD Level, LPBYTE *Buffer, DWORD Most, LPDWORD Count,
                                        LPDWORD Total, PDWORD_PTR Resume)
{
    (void)Server;
    (void)Level;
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
    GroupsAdded++;
    IsMember = TRUE;
    return NERR_Success;
}

NET_API_STATUS WINAPI NetLocalGroupDelMembers(LPCWSTR Server, LPCWSTR Group, DWORD Level, LPBYTE Buffer, DWORD Count)
{
    (void)Server;
    (void)Group;
    (void)Level;
    (void)Buffer;
    (void)Count;
    IsMember = FALSE;
    return NERR_Success;
}

UINT WINAPI IsDlgButtonChecked(HWND Window, INT Item)
{
    (void)Window;
    return Item == (Remote ? IDC_USER_PROFILE_REMOTE : IDC_USER_PROFILE_LOCAL) ? BST_CHECKED : BST_UNCHECKED;
}

BOOL WINAPI CheckRadioButton(HWND Window, INT First, INT Last, INT Checked)
{
    (void)Window;
    (void)First;
    (void)Last;
    HOST_CHECK(Checked == (Remote ? IDC_USER_PROFILE_REMOTE : IDC_USER_PROFILE_LOCAL));
    return TRUE;
}

LRESULT ListMessage(INT Item, UINT Message, WPARAM First, LPARAM Second)
{
    (void)First;
    if (Message == LVM_GETITEMTEXTW)
        lstrcpyW(((LPLVITEMW)Second)->pszText, Item == IDC_USERS_LIST ? AccountName : GroupName);
    if (Message == CB_GETCURSEL)
        return 7;
    return 0;
}

static void LeaveSheet(void)
{
}

static void Open(void (*Use)(void))
{
    UseSheet = Use;
    UserProperties(PAGE(7));
}

static void KeepHome(const char *Name, UINT IsRemote)
{
    Remote = StoredRemote = IsRemote;
    Open(LeaveSheet);
    HOST_CHECK_MSG(Saves == 2 && ProfileSaves == 1, "%s: saved %u and %u times", Name, Saves, ProfileSaves);
    HOST_CHECK_MSG(Same(SavedDrive, IsRemote ? "H:" : ""), "%s: wrong drive", Name);
    HOST_CHECK_MSG(Same(SavedHome, IsRemote ? "text 387" : "text 385"), "%s: wrong folder", Name);
}

static void ChooseLocal(void)
{
    Remote = FALSE;
    PressButton(2, IDC_USER_PROFILE_LOCAL);
}

static void SwitchToLocal(const char *Name, UINT Unused)
{
    (void)Unused;
    Remote = StoredRemote = TRUE;
    Open(ChooseLocal);
    HOST_CHECK_MSG(ProfileSaves == 1 && Same(SavedDrive, ""), "%s: the drive stays", Name);
}

static void MissingUser(const char *Name, UINT Unused)
{
    (void)Unused;
    UserExists = FALSE;
    Open(LeaveSheet);
    HOST_CHECK_MSG(Saves == 0, "%s: saved %u times", Name, Saves);
    HOST_CHECK_MSG(Messages != 0 && Closed != 0, "%s: %u messages, closed %u times", Name, Messages, Closed);
}

static void DeleteUser(void)
{
    UserExists = FALSE;
}

static void UserDeletedMeanwhile(const char *Name, UINT Unused)
{
    (void)Unused;
    Open(DeleteUser);
    HOST_CHECK_MSG(Saves == 0 && Messages != 0 && Refused != 0, "%s: saved %u times, %u messages, refused %u times",
                   Name, Saves, Messages, Refused);
}

static void LittleMemory(const char *Name, UINT Allocations)
{
    AllocationsLeft = Allocations;
    Remote = StoredRemote = TRUE;
    Open(LeaveSheet);
    HOST_CHECK_MSG(!Broken, "%s: saved without a text", Name);
}

static void AddUnreadable(void)
{
    GroupsReadable = FALSE;
    PressButton(1, IDC_USER_MEMBERSHIP_ADD);
}

static void GroupsBecomeUnreadable(const char *Name, UINT Unused)
{
    (void)Unused;
    Copy(GroupName, "Guests");
    Open(AddUnreadable);
    HOST_CHECK_MSG(GroupsAdded == 1, "%s: added %u times", Name, GroupsAdded);
}

static void RemoveAndAdd(void)
{
    PressButton(1, IDC_USER_MEMBERSHIP_REMOVE);
    PressButton(1, IDC_USER_MEMBERSHIP_ADD);
}

static void AddGroupAgain(const char *Name, UINT Unused)
{
    (void)Unused;
    Copy(GroupName, "Users");
    Open(RemoveAndAdd);
    HOST_CHECK_MSG(GroupsAdded == 1, "%s: added %u times", Name, GroupsAdded);
}

static void RemoveLong(void)
{
    PressButton(1, IDC_USER_MEMBERSHIP_REMOVE);
}

static void LongNames(const char *Name, UINT Unused)
{
    UINT Index;

    (void)Name;
    (void)Unused;
    for (Index = 0; Index < UNLEN; Index++)
        AccountName[Index] = GroupName[Index] = 'n';
    Open(RemoveLong);
    HOST_CHECK(!IsMember);
}

int main(void)
{
    UINT Allocations;

    Copy(AccountName, "account");
    Isolated("local home", KeepHome, FALSE);
    Isolated("remote home", KeepHome, TRUE);
    Isolated("remote home made local", SwitchToLocal, 0);
    Isolated("missing user", MissingUser, 0);
    Isolated("user deleted meanwhile", UserDeletedMeanwhile, 0);
    Isolated("groups become unreadable", GroupsBecomeUnreadable, 0);
    Isolated("group removed and added", AddGroupAgain, 0);
    Isolated("long names", LongNames, 0);
    for (Allocations = 0; Allocations < 10; Allocations++)
        Isolated("allocations", LittleMemory, Allocations);
    return HOST_CHECK_DONE();
}
