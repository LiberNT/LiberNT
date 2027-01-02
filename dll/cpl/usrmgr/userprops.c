/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS User Manager Control Panel
 * FILE:            dll/cpl/usrmgr/userprops.c
 * PURPOSE:         User property sheet
 *
 * PROGRAMMERS:     Eric Kohl
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include "usrmgr.h"

#include <stdlib.h>
#include <strsafe.h>

#define EDITABLE_FLAGS (UF_PASSWD_CANT_CHANGE | UF_DONT_EXPIRE_PASSWD | UF_ACCOUNTDISABLE | UF_LOCKOUT)

typedef struct _USER_PROPERTIES
{
    WCHAR Name[UNLEN + 1];
    DWORD Flags;
    DWORD PasswordExpired;
    PLOCALGROUP_USERS_INFO_0 Groups;
    DWORD GroupCount;
} USER_PROPERTIES, *PUSER_PROPERTIES;

static VOID
ShowNetError(_In_ HWND Dialog, _In_ PCWSTR Function, _In_ NET_API_STATUS Status)
{
    WCHAR Text[64];

    /* TODO: Take the message texts from the resources */
    if (SUCCEEDED(StringCchPrintfW(Text, _countof(Text), L"Error: %lu", Status)))
        MessageBoxW(Dialog, Text, Function, MB_ICONERROR | MB_OK);
}

static PUSER_INFO_3
ReadUser(_In_ HWND Dialog, _In_ PCWSTR Name)
{
    PUSER_INFO_3 Info = NULL;
    NET_API_STATUS Status;

    Status = NetUserGetInfo(NULL, Name, 3, (PBYTE *)&Info);
    if (Status == NERR_Success)
        return Info;

    ShowNetError(Dialog, L"NetUserGetInfo", Status);
    return NULL;
}

static BOOL
SaveUser(_In_ HWND Dialog, _In_ PCWSTR Name, _In_ PUSER_INFO_3 Info)
{
    NET_API_STATUS Status;
    DWORD Parameter = 0;

    Status = NetUserSetInfo(NULL, Name, 3, (PBYTE)Info, &Parameter);
    if (Status == NERR_Success)
        return TRUE;

    ERR("NetUserSetInfo failed. Status: %lu  Index: %lu\n", Status, Parameter);
    ShowNetError(Dialog, L"NetUserSetInfo", Status);
    return FALSE;
}

static VOID
ShowOptions(_In_ HWND Dialog, _In_ const USER_PROPERTIES *User)
{
    EnableWindow(GetDlgItem(Dialog, IDC_USER_GENERAL_CANNOT_CHANGE), !User->PasswordExpired);
    EnableWindow(GetDlgItem(Dialog, IDC_USER_GENERAL_NEVER_EXPIRES), !User->PasswordExpired);
    EnableWindow(GetDlgItem(Dialog, IDC_USER_GENERAL_FORCE_CHANGE),
                 !(User->Flags & (UF_PASSWD_CANT_CHANGE | UF_DONT_EXPIRE_PASSWD)));
    EnableWindow(GetDlgItem(Dialog, IDC_USER_GENERAL_LOCKED), (User->Flags & UF_LOCKOUT) != 0);
}

static VOID
CheckOption(_In_ HWND Dialog, _In_ INT Item, _In_ BOOL Checked)
{
    CheckDlgButton(Dialog, Item, Checked ? BST_CHECKED : BST_UNCHECKED);
}

static BOOL
LoadGeneralPage(_In_ HWND Dialog, _Inout_ PUSER_PROPERTIES User)
{
    PUSER_INFO_3 Info;

    SetDlgItemTextW(Dialog, IDC_USER_GENERAL_NAME, User->Name);

    Info = ReadUser(Dialog, User->Name);
    if (Info == NULL)
        return FALSE;

    SetDlgItemTextW(Dialog, IDC_USER_GENERAL_FULL_NAME, Info->usri3_full_name);
    SetDlgItemTextW(Dialog, IDC_USER_GENERAL_DESCRIPTION, Info->usri3_comment);
    User->Flags = Info->usri3_flags;
    User->PasswordExpired = Info->usri3_password_expired;
    NetApiBufferFree(Info);

    ShowOptions(Dialog, User);
    CheckOption(Dialog, IDC_USER_GENERAL_FORCE_CHANGE, User->PasswordExpired != 0);
    CheckOption(Dialog, IDC_USER_GENERAL_CANNOT_CHANGE, (User->Flags & UF_PASSWD_CANT_CHANGE) != 0);
    CheckOption(Dialog, IDC_USER_GENERAL_NEVER_EXPIRES, (User->Flags & UF_DONT_EXPIRE_PASSWD) != 0);
    CheckOption(Dialog, IDC_USER_GENERAL_DISABLED, (User->Flags & UF_ACCOUNTDISABLE) != 0);
    CheckOption(Dialog, IDC_USER_GENERAL_LOCKED, (User->Flags & UF_LOCKOUT) != 0);
    return TRUE;
}

static BOOL
SaveGeneralPage(_In_ HWND Dialog, _In_ const USER_PROPERTIES *User)
{
    PWSTR FullName, Description;
    PUSER_INFO_3 Info;
    BOOL Saved = FALSE;

    Info = ReadUser(Dialog, User->Name);
    if (Info == NULL)
        return FALSE;

    FullName = GetDlgItemTextAlloc(Dialog, IDC_USER_GENERAL_FULL_NAME);
    Description = GetDlgItemTextAlloc(Dialog, IDC_USER_GENERAL_DESCRIPTION);

    if (FullName != NULL && Description != NULL)
    {
        Info->usri3_flags = (User->Flags & EDITABLE_FLAGS) | (Info->usri3_flags & ~EDITABLE_FLAGS);
        Info->usri3_password_expired = User->PasswordExpired;
        Info->usri3_full_name = FullName;
        Info->usri3_comment = Description;
        Saved = SaveUser(Dialog, User->Name, Info);
    }
    else
    {
        ShowNetError(Dialog, L"NetUserSetInfo", ERROR_NOT_ENOUGH_MEMORY);
    }

    HeapFree(GetProcessHeap(), 0, FullName);
    HeapFree(GetProcessHeap(), 0, Description);
    NetApiBufferFree(Info);
    return Saved;
}

static VOID
OnGeneralCommand(_In_ HWND Dialog, _Inout_ PUSER_PROPERTIES User, _In_ WPARAM Command)
{
    switch (LOWORD(Command))
    {
        case IDC_USER_GENERAL_FULL_NAME:
        case IDC_USER_GENERAL_DESCRIPTION:
            if (HIWORD(Command) != EN_CHANGE)
                return;
            break;

        case IDC_USER_GENERAL_FORCE_CHANGE:
            User->PasswordExpired = !User->PasswordExpired;
            break;

        case IDC_USER_GENERAL_CANNOT_CHANGE:
            User->Flags ^= UF_PASSWD_CANT_CHANGE;
            break;

        case IDC_USER_GENERAL_NEVER_EXPIRES:
            User->Flags ^= UF_DONT_EXPIRE_PASSWD;
            break;

        case IDC_USER_GENERAL_DISABLED:
            User->Flags ^= UF_ACCOUNTDISABLE;
            break;

        case IDC_USER_GENERAL_LOCKED:
            User->Flags ^= UF_LOCKOUT;
            break;

        default:
            return;
    }

    if (LOWORD(Command) != IDC_USER_GENERAL_LOCKED)
        ShowOptions(Dialog, User);
    PropSheet_Changed(GetParent(Dialog), Dialog);
}

static VOID
EnableHomeFolder(_In_ HWND Dialog, _In_ BOOL Local)
{
    EnableWindow(GetDlgItem(Dialog, IDC_USER_PROFILE_LOCAL_PATH), Local);
    EnableWindow(GetDlgItem(Dialog, IDC_USER_PROFILE_DRIVE), !Local);
    EnableWindow(GetDlgItem(Dialog, IDC_USER_PROFILE_REMOTE_PATH), !Local);
}

static BOOL
LoadProfilePage(_In_ HWND Dialog, _In_ const USER_PROPERTIES *User)
{
    WCHAR Drive[] = L"A:";
    LRESULT Selected = 25;
    PUSER_INFO_3 Info;
    BOOL Local;

    Info = ReadUser(Dialog, User->Name);
    if (Info == NULL)
        return FALSE;

    SetDlgItemTextW(Dialog, IDC_USER_PROFILE_PATH, Info->usri3_profile);
    SetDlgItemTextW(Dialog, IDC_USER_PROFILE_SCRIPT, Info->usri3_script_path);

    for (Drive[0] = L'A'; Drive[0] <= L'Z'; Drive[0]++)
        SendDlgItemMessageW(Dialog, IDC_USER_PROFILE_DRIVE, CB_INSERTSTRING, (WPARAM)-1, (LPARAM)Drive);

    Local = Info->usri3_home_dir_drive == NULL || Info->usri3_home_dir_drive[0] == UNICODE_NULL;
    if (!Local)
    {
        Selected = SendDlgItemMessageW(Dialog, IDC_USER_PROFILE_DRIVE, CB_FINDSTRINGEXACT, (WPARAM)-1,
                                       (LPARAM)Info->usri3_home_dir_drive);
    }
    SendDlgItemMessageW(Dialog, IDC_USER_PROFILE_DRIVE, CB_SETCURSEL, Selected, 0);

    CheckRadioButton(Dialog, IDC_USER_PROFILE_LOCAL, IDC_USER_PROFILE_REMOTE,
                     Local ? IDC_USER_PROFILE_LOCAL : IDC_USER_PROFILE_REMOTE);
    SetDlgItemTextW(Dialog, Local ? IDC_USER_PROFILE_LOCAL_PATH : IDC_USER_PROFILE_REMOTE_PATH, Info->usri3_home_dir);
    EnableHomeFolder(Dialog, Local);

    NetApiBufferFree(Info);
    return TRUE;
}

static BOOL
SaveProfilePage(_In_ HWND Dialog, _In_ const USER_PROPERTIES *User)
{
    PWSTR Profile, Script, Home, Drive = NULL;
    LRESULT Selected = CB_ERR;
    WCHAR NoDrive[] = L"";
    PUSER_INFO_3 Info;
    BOOL Local, Saved = FALSE;

    Info = ReadUser(Dialog, User->Name);
    if (Info == NULL)
        return FALSE;

    Local = IsDlgButtonChecked(Dialog, IDC_USER_PROFILE_LOCAL) == BST_CHECKED;
    if (!Local)
        Selected = SendDlgItemMessageW(Dialog, IDC_USER_PROFILE_DRIVE, CB_GETCURSEL, 0, 0);
    if (Selected != CB_ERR)
        Drive = GetComboBoxLBTextAlloc(Dialog, IDC_USER_PROFILE_DRIVE, (INT)Selected);

    Profile = GetDlgItemTextAlloc(Dialog, IDC_USER_PROFILE_PATH);
    Script = GetDlgItemTextAlloc(Dialog, IDC_USER_PROFILE_SCRIPT);
    Home = GetDlgItemTextAlloc(Dialog, Local ? IDC_USER_PROFILE_LOCAL_PATH : IDC_USER_PROFILE_REMOTE_PATH);

    if (Profile != NULL && Script != NULL && Home != NULL && (Drive != NULL || Selected == CB_ERR))
    {
        Info->usri3_profile = Profile;
        Info->usri3_script_path = Script;
        Info->usri3_home_dir = Home;
        Info->usri3_home_dir_drive = Drive != NULL ? Drive : NoDrive;
        Saved = SaveUser(Dialog, User->Name, Info);
    }
    else
    {
        ShowNetError(Dialog, L"NetUserSetInfo", ERROR_NOT_ENOUGH_MEMORY);
    }

    HeapFree(GetProcessHeap(), 0, Profile);
    HeapFree(GetProcessHeap(), 0, Script);
    HeapFree(GetProcessHeap(), 0, Home);
    HeapFree(GetProcessHeap(), 0, Drive);
    NetApiBufferFree(Info);
    return Saved;
}

static VOID
OnProfileCommand(_In_ HWND Dialog, _In_ WPARAM Command)
{
    switch (LOWORD(Command))
    {
        case IDC_USER_PROFILE_PATH:
        case IDC_USER_PROFILE_SCRIPT:
            if (HIWORD(Command) == EN_CHANGE)
                PropSheet_Changed(GetParent(Dialog), Dialog);
            break;

        case IDC_USER_PROFILE_LOCAL:
        case IDC_USER_PROFILE_REMOTE:
            EnableHomeFolder(Dialog, LOWORD(Command) == IDC_USER_PROFILE_LOCAL);
            break;

        default:
            break;
    }
}

static VOID
SetGroupIcon(_In_ HWND List)
{
    HIMAGELIST Images = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 5, 5);
    HICON Icon = LoadImageW(hApplet, MAKEINTRESOURCEW(IDI_GROUP), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);

    ImageList_AddIcon(Images, Icon);
    DestroyIcon(Icon);
    (void)ListView_SetImageList(List, Images, LVSIL_SMALL);
}

static VOID
AddColumn(_In_ HWND List, _In_ INT Index, _In_ INT Percent, _In_ UINT Title)
{
    LVCOLUMNW Column = { 0 };
    WCHAR Text[32] = L"";
    RECT Area;

    GetClientRect(List, &Area);
    Column.mask = LVCF_FMT | LVCF_WIDTH | LVCF_SUBITEM;
    Column.fmt = LVCFMT_LEFT;
    Column.cx = (Area.right - Area.left) * Percent / 100;
    Column.iSubItem = Index;
    if (Title != 0)
    {
        LoadStringW(hApplet, Title, Text, _countof(Text));
        Column.mask |= LVCF_TEXT;
        Column.pszText = Text;
    }

    SendMessageW(List, LVM_INSERTCOLUMNW, Index, (LPARAM)&Column);
}

static INT
AddGroup(_In_ HWND List, _In_ PWSTR Name)
{
    LVITEMW Item = { 0 };

    Item.mask = LVIF_TEXT | LVIF_STATE | LVIF_IMAGE;
    Item.pszText = Name;
    return (INT)SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
}

static VOID
SetCellText(_In_ HWND List, _In_ INT Row, _In_ INT Column, _In_ PWSTR Text)
{
    LVITEMW Item = { 0 };

    Item.iSubItem = Column;
    Item.pszText = Text;
    SendMessageW(List, LVM_SETITEMTEXTW, Row, (LPARAM)&Item);
}

static VOID
GetName(_In_ HWND List, _In_ INT Row, _Out_writes_(UNLEN + 1) PWSTR Name)
{
    LVITEMW Item = { 0 };

    Name[0] = UNICODE_NULL;
    Item.pszText = Name;
    Item.cchTextMax = UNLEN + 1;
    SendMessageW(List, LVM_GETITEMTEXTW, Row, (LPARAM)&Item);
}

static VOID
FreeGroups(_Inout_ PUSER_PROPERTIES User)
{
    if (User->Groups != NULL)
        NetApiBufferFree(User->Groups);

    User->Groups = NULL;
    User->GroupCount = 0;
}

static VOID
LoadGroups(_In_ HWND Dialog, _Inout_ PUSER_PROPERTIES User)
{
    HWND List = GetDlgItem(Dialog, IDC_USER_MEMBERSHIP_LIST);
    PLOCALGROUP_USERS_INFO_0 Groups = NULL;
    DWORD Count = 0, Total = 0, Index;
    NET_API_STATUS Status;

    FreeGroups(User);
    (void)ListView_DeleteAllItems(List);

    Status = NetUserGetLocalGroups(NULL, User->Name, 0, 0, (PBYTE *)&Groups, MAX_PREFERRED_LENGTH, &Count, &Total);
    if (Status != NERR_Success)
    {
        ERR("NetUserGetLocalGroups failed. Status: %lu\n", Status);
        return;
    }

    User->Groups = Groups;
    User->GroupCount = Count;
    for (Index = 0; Index < Count; Index++)
        AddGroup(List, Groups[Index].lgrui0_name);
}

static BOOL
IsInGroup(_In_ const USER_PROPERTIES *User, _In_ PCWSTR Name)
{
    DWORD Index;

    for (Index = 0; Index < User->GroupCount; Index++)
    {
        if (wcscmp(User->Groups[Index].lgrui0_name, Name) == 0)
            return TRUE;
    }

    return FALSE;
}

static VOID
LeaveGroup(_In_ HWND Dialog, _Inout_ PUSER_PROPERTIES User)
{
    HWND List = GetDlgItem(Dialog, IDC_USER_MEMBERSHIP_LIST);
    WCHAR Group[UNLEN + 1], Text[2 * UNLEN + 100];
    LOCALGROUP_MEMBERS_INFO_3 Member;
    NET_API_STATUS Status;
    INT Row;

    Row = ListView_GetNextItem(List, -1, LVNI_SELECTED);
    if (Row == -1)
        return;

    GetName(List, Row, Group);

    if (FAILED(StringCchPrintfW(Text, _countof(Text),
                                L"Do you really want to remove the user \"%s\" from the group \"%s\"?",
                                User->Name, Group)) ||
        MessageBoxW(Dialog, Text, L"User Accounts", MB_ICONWARNING | MB_YESNO) != IDYES)
    {
        return;
    }

    Member.lgrmi3_domainandname = User->Name;
    Status = NetLocalGroupDelMembers(NULL, Group, 3, (PBYTE)&Member, 1);
    if (Status != NERR_Success)
    {
        ShowNetError(Dialog, L"NetLocalGroupDelMembers", Status);
        return;
    }

    LoadGroups(Dialog, User);
    EnableWindow(GetDlgItem(Dialog, IDC_USER_MEMBERSHIP_REMOVE), FALSE);
}

static VOID
ListAllGroups(_In_ HWND Dialog)
{
    HWND List = GetDlgItem(Dialog, IDC_USER_ADD_MEMBERSHIP_LIST);
    DWORD Count, Total, Index;
    PLOCALGROUP_INFO_1 Groups;
    NET_API_STATUS Status;
    DWORD_PTR Resume = 0;
    INT Row;

    SetGroupIcon(List);
    (void)ListView_SetExtendedListViewStyle(List, LVS_EX_FULLROWSELECT);
    AddColumn(List, 0, 40, IDS_NAME);
    AddColumn(List, 1, 60, IDS_DESCRIPTION);

    do
    {
        Groups = NULL;
        Count = Total = 0;
        Status = NetLocalGroupEnum(NULL, 1, (PBYTE *)&Groups, 1024, &Count, &Total, &Resume);
        if (Status != NERR_Success && Status != ERROR_MORE_DATA)
            break;

        for (Index = 0; Index < Count; Index++)
        {
            Row = AddGroup(List, Groups[Index].lgrpi1_name);
            SetCellText(List, Row, 1, Groups[Index].lgrpi1_comment);
        }

        NetApiBufferFree(Groups);
    }
    while (Status == ERROR_MORE_DATA);
}

static BOOL
JoinSelectedGroups(_In_ HWND Dialog, _In_ PUSER_PROPERTIES User)
{
    HWND List = GetDlgItem(Dialog, IDC_USER_ADD_MEMBERSHIP_LIST);
    LOCALGROUP_MEMBERS_INFO_3 Member;
    WCHAR Group[UNLEN + 1];
    NET_API_STATUS Status;
    BOOL Joined = FALSE;
    INT Row = -1;

    Member.lgrmi3_domainandname = User->Name;

    while ((Row = ListView_GetNextItem(List, Row, LVNI_SELECTED)) != -1)
    {
        GetName(List, Row, Group);
        if (IsInGroup(User, Group))
            continue;

        Status = NetLocalGroupAddMembers(NULL, Group, 3, (PBYTE)&Member, 1);
        if (Status == NERR_Success)
            Joined = TRUE;
        else
            ShowNetError(Dialog, L"NetLocalGroupAddMembers", Status);
    }

    return Joined;
}

static INT_PTR CALLBACK
JoinGroupsDialogProc(HWND Dialog, UINT Message, WPARAM First, LPARAM Second)
{
    PUSER_PROPERTIES User;

    switch (Message)
    {
        case WM_INITDIALOG:
            SetWindowLongPtrW(Dialog, DWLP_USER, Second);
            ListAllGroups(Dialog);
            return TRUE;

        case WM_COMMAND:
            User = (PUSER_PROPERTIES)GetWindowLongPtrW(Dialog, DWLP_USER);
            if (LOWORD(First) == IDOK)
                EndDialog(Dialog, JoinSelectedGroups(Dialog, User) ? IDOK : IDCANCEL);
            else if (LOWORD(First) == IDCANCEL)
                EndDialog(Dialog, IDCANCEL);
            return TRUE;

        default:
            return FALSE;
    }
}

static VOID
JoinGroups(_In_ HWND Dialog, _Inout_ PUSER_PROPERTIES User)
{
    if (DialogBoxParamW(hApplet, MAKEINTRESOURCEW(IDD_USER_ADD_MEMBERSHIP), Dialog,
                        JoinGroupsDialogProc, (LPARAM)User) == IDOK)
    {
        LoadGroups(Dialog, User);
    }
}

static VOID
OnMembershipNotify(_In_ HWND Dialog, _Inout_ PUSER_PROPERTIES User, _In_ const NMHDR *Notify)
{
    if (Notify->idFrom != IDC_USER_MEMBERSHIP_LIST)
        return;

    if (Notify->code == (UINT)NM_CLICK)
    {
        EnableWindow(GetDlgItem(Dialog, IDC_USER_MEMBERSHIP_REMOVE), ((const NMLISTVIEW *)Notify)->iItem != -1);
    }
    else if (Notify->code == (UINT)LVN_KEYDOWN && ((const NMLVKEYDOWN *)Notify)->wVKey == VK_DELETE)
    {
        LeaveGroup(Dialog, User);
    }
}

static PUSER_PROPERTIES
AttachUser(_In_ HWND Dialog, _In_ LPARAM Page)
{
    PUSER_PROPERTIES User = (PUSER_PROPERTIES)((const PROPSHEETPAGEW *)Page)->lParam;

    SetWindowLongPtrW(Dialog, DWLP_USER, (LONG_PTR)User);
    return User;
}

static BOOL
IsApply(_In_ LPARAM Notify)
{
    return ((const NMHDR *)Notify)->code == (UINT)PSN_APPLY;
}

static INT_PTR
FinishApply(_In_ HWND Dialog, _In_ BOOL Saved)
{
    SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, Saved ? PSNRET_NOERROR : PSNRET_INVALID);
    return TRUE;
}

static INT_PTR CALLBACK
GeneralPageProc(HWND Dialog, UINT Message, WPARAM First, LPARAM Second)
{
    PUSER_PROPERTIES User = (PUSER_PROPERTIES)GetWindowLongPtrW(Dialog, DWLP_USER);

    switch (Message)
    {
        case WM_INITDIALOG:
            if (!LoadGeneralPage(Dialog, AttachUser(Dialog, Second)))
                PostMessageW(GetParent(Dialog), WM_CLOSE, 0, 0);
            break;

        case WM_COMMAND:
            if (User != NULL)
                OnGeneralCommand(Dialog, User, First);
            break;

        case WM_NOTIFY:
            if (IsApply(Second))
                return FinishApply(Dialog, SaveGeneralPage(Dialog, User));
            break;

        default:
            break;
    }

    return FALSE;
}

static INT_PTR CALLBACK
MembershipPageProc(HWND Dialog, UINT Message, WPARAM First, LPARAM Second)
{
    PUSER_PROPERTIES User = (PUSER_PROPERTIES)GetWindowLongPtrW(Dialog, DWLP_USER);
    HWND List;

    switch (Message)
    {
        case WM_INITDIALOG:
            List = GetDlgItem(Dialog, IDC_USER_MEMBERSHIP_LIST);
            SetGroupIcon(List);
            AddColumn(List, 0, 100, 0);
            LoadGroups(Dialog, AttachUser(Dialog, Second));
            break;

        case WM_COMMAND:
            if (LOWORD(First) == IDC_USER_MEMBERSHIP_ADD)
                JoinGroups(Dialog, User);
            else if (LOWORD(First) == IDC_USER_MEMBERSHIP_REMOVE)
                LeaveGroup(Dialog, User);
            break;

        case WM_NOTIFY:
            if (IsApply(Second))
                return FinishApply(Dialog, TRUE);
            OnMembershipNotify(Dialog, User, (const NMHDR *)Second);
            break;

        case WM_DESTROY:
            if (User != NULL)
                FreeGroups(User);
            break;

        default:
            break;
    }

    return FALSE;
}

static INT_PTR CALLBACK
ProfilePageProc(HWND Dialog, UINT Message, WPARAM First, LPARAM Second)
{
    PUSER_PROPERTIES User = (PUSER_PROPERTIES)GetWindowLongPtrW(Dialog, DWLP_USER);

    switch (Message)
    {
        case WM_INITDIALOG:
            if (!LoadProfilePage(Dialog, AttachUser(Dialog, Second)))
                PostMessageW(GetParent(Dialog), WM_CLOSE, 0, 0);
            break;

        case WM_COMMAND:
            OnProfileCommand(Dialog, First);
            break;

        case WM_NOTIFY:
            if (IsApply(Second))
                return FinishApply(Dialog, SaveProfilePage(Dialog, User));
            break;

        default:
            break;
    }

    return FALSE;
}

BOOL
UserProperties(HWND hwndDlg)
{
    static const struct
    {
        WORD Template;
        DLGPROC Procedure;
    } Contents[] =
    {
        { IDD_USER_GENERAL, GeneralPageProc },
        { IDD_USER_MEMBERSHIP, MembershipPageProc },
        { IDD_USER_PROFILE, ProfilePageProc },
    };
    HWND List = GetDlgItem(hwndDlg, IDC_USERS_LIST);
    PROPSHEETPAGEW Pages[_countof(Contents)];
    USER_PROPERTIES User = { 0 };
    PROPSHEETHEADERW Header;
    UINT Index;
    INT Row;

    Row = ListView_GetNextItem(List, -1, LVNI_SELECTED);
    if (Row == -1)
        return FALSE;

    GetName(List, Row, User.Name);

    ZeroMemory(Pages, sizeof(Pages));
    for (Index = 0; Index < _countof(Pages); Index++)
    {
        Pages[Index].dwSize = sizeof(Pages[Index]);
        Pages[Index].dwFlags = PSP_DEFAULT;
        Pages[Index].hInstance = hApplet;
        Pages[Index].pszTemplate = MAKEINTRESOURCEW(Contents[Index].Template);
        Pages[Index].pfnDlgProc = Contents[Index].Procedure;
        Pages[Index].lParam = (LPARAM)&User;
    }

    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_PROPSHEETPAGE | PSH_PROPTITLE;
    Header.hwndParent = hwndDlg;
    Header.hInstance = hApplet;
    Header.pszCaption = User.Name;
    Header.nPages = _countof(Pages);
    Header.ppsp = Pages;

    return PropertySheetW(&Header) == IDOK;
}
