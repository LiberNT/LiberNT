/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS User Manager Control Panel
 * FILE:            dll/cpl/usrmgr/groupprops.c
 * PURPOSE:         Group property sheet
 *
 * PROGRAMMERS:     Eric Kohl
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include "usrmgr.h"

#include <sddl.h>
#include <stdlib.h>
#include <strsafe.h>

#define MAX_SID_TEXT            187

#define IMAGE_OF_GROUP          0
#define IMAGE_OF_USER           1
#define IMAGE_OF_DISABLED_USER  2

static VOID
ShowNetError(_In_ HWND Dialog, _In_ PCWSTR Function, _In_ NET_API_STATUS Status)
{
    WCHAR Text[64];

    /* TODO: Take the message texts from the resources */
    if (SUCCEEDED(StringCchPrintfW(Text, _countof(Text), L"Error: %lu", Status)))
        MessageBoxW(Dialog, Text, Function, MB_ICONERROR | MB_OK);
}

static VOID
SetAccountIcons(_In_ HWND List)
{
    static const WORD Icons[] = { IDI_GROUP, IDI_USER, IDI_LOCKED_USER };
    HIMAGELIST Images = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 5, 5);
    HICON Icon;
    UINT Index;

    for (Index = 0; Index < _countof(Icons); Index++)
    {
        Icon = LoadImageW(hApplet, MAKEINTRESOURCEW(Icons[Index]), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
        ImageList_AddIcon(Images, Icon);
        DestroyIcon(Icon);
    }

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
AddAccount(_In_ HWND List, _In_ PWSTR Name, _In_ INT Image)
{
    LVITEMW Item = { 0 };

    Item.mask = LVIF_TEXT | LVIF_STATE | LVIF_IMAGE;
    Item.pszText = Name;
    Item.iImage = Image;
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
AddWellKnownMember(_In_ HWND List, _In_ const LOCALGROUP_MEMBERS_INFO_2 *Member)
{
    WCHAR Text[DNLEN + UNLEN + MAX_SID_TEXT + 5];
    PWSTR Sid;

    if (!ConvertSidToStringSidW(Member->lgrmi2_sid, &Sid))
    {
        AddAccount(List, Member->lgrmi2_domainandname, IMAGE_OF_GROUP);
        return;
    }

    /* FIXME: A member shown with its SID cannot be removed, the text is not its account name */
    if (SUCCEEDED(StringCchPrintfW(Text, _countof(Text), L"%s (%s)", Member->lgrmi2_domainandname, Sid)))
        AddAccount(List, Text, IMAGE_OF_GROUP);

    LocalFree(Sid);
}

static VOID
LoadMembers(_In_ HWND Dialog, _In_ PCWSTR Group)
{
    HWND List = GetDlgItem(Dialog, IDC_GROUP_GENERAL_MEMBERS);
    PLOCALGROUP_MEMBERS_INFO_2 Members = NULL;
    DWORD Count = 0, Total = 0, Index;
    NET_API_STATUS Status;
    DWORD_PTR Resume = 0;
    PWSTR Name;

    (void)ListView_DeleteAllItems(List);

    Status = NetLocalGroupGetMembers(NULL, Group, 2, (PBYTE *)&Members, MAX_PREFERRED_LENGTH, &Count, &Total, &Resume);
    if (Status != NERR_Success)
    {
        ERR("NetLocalGroupGetMembers failed. Status: %lu\n", Status);
        return;
    }

    for (Index = 0; Index < Count; Index++)
    {
        if (Members[Index].lgrmi2_sidusage == SidTypeWellKnownGroup)
        {
            AddWellKnownMember(List, &Members[Index]);
            continue;
        }

        /* FIXME: Show locked and disabled users with their icon */
        Name = wcschr(Members[Index].lgrmi2_domainandname, L'\\');
        AddAccount(List,
                   Name != NULL ? Name + 1 : Members[Index].lgrmi2_domainandname,
                   Members[Index].lgrmi2_sidusage == SidTypeUser ? IMAGE_OF_USER : IMAGE_OF_GROUP);
    }

    NetApiBufferFree(Members);
}

static BOOL
LoadPage(_In_ HWND Dialog, _In_ PCWSTR Group)
{
    HWND List = GetDlgItem(Dialog, IDC_GROUP_GENERAL_MEMBERS);
    PLOCALGROUP_INFO_1 Info = NULL;
    NET_API_STATUS Status;

    SetAccountIcons(List);
    AddColumn(List, 0, 100, 0);
    SetDlgItemTextW(Dialog, IDC_GROUP_GENERAL_NAME, Group);

    Status = NetLocalGroupGetInfo(NULL, Group, 1, (PBYTE *)&Info);
    if (Status != NERR_Success)
    {
        ShowNetError(Dialog, L"NetLocalGroupGetInfo", Status);
        return FALSE;
    }

    SetDlgItemTextW(Dialog, IDC_GROUP_GENERAL_DESCRIPTION, Info->lgrpi1_comment);
    NetApiBufferFree(Info);

    LoadMembers(Dialog, Group);
    return TRUE;
}

static BOOL
SavePage(_In_ HWND Dialog, _In_ PCWSTR Group)
{
    NET_API_STATUS Status = ERROR_NOT_ENOUGH_MEMORY;
    LOCALGROUP_INFO_1 Info = { 0 };
    DWORD Parameter = 0;

    Info.lgrpi1_comment = GetDlgItemTextAlloc(Dialog, IDC_GROUP_GENERAL_DESCRIPTION);
    if (Info.lgrpi1_comment != NULL)
    {
        Status = NetLocalGroupSetInfo(NULL, Group, 1, (PBYTE)&Info, &Parameter);
        HeapFree(GetProcessHeap(), 0, Info.lgrpi1_comment);
    }

    if (Status == NERR_Success)
        return TRUE;

    ERR("NetLocalGroupSetInfo failed. Status: %lu  Index: %lu\n", Status, Parameter);
    ShowNetError(Dialog, L"NetLocalGroupSetInfo", Status);
    return FALSE;
}

static VOID
RemoveMember(_In_ HWND Dialog, _In_ PCWSTR Group)
{
    HWND List = GetDlgItem(Dialog, IDC_GROUP_GENERAL_MEMBERS);
    WCHAR Name[UNLEN + 1], Text[2 * UNLEN + 100];
    LOCALGROUP_MEMBERS_INFO_3 Member;
    NET_API_STATUS Status;
    INT Row;

    Row = ListView_GetNextItem(List, -1, LVNI_SELECTED);
    if (Row == -1)
        return;

    GetName(List, Row, Name);

    if (FAILED(StringCchPrintfW(Text, _countof(Text),
                                L"Do you really want to remove the user \"%s\" from the group \"%s\"?",
                                Name, Group)) ||
        MessageBoxW(Dialog, Text, L"User Accounts", MB_ICONWARNING | MB_YESNO) != IDYES)
    {
        return;
    }

    Member.lgrmi3_domainandname = Name;
    Status = NetLocalGroupDelMembers(NULL, Group, 3, (PBYTE)&Member, 1);
    if (Status != NERR_Success)
    {
        ShowNetError(Dialog, L"NetLocalGroupDelMembers", Status);
        return;
    }

    (void)ListView_DeleteItem(List, Row);
    if (ListView_GetItemCount(List) == 0)
        EnableWindow(GetDlgItem(Dialog, IDC_GROUP_GENERAL_REMOVE), FALSE);
}

static VOID
ListAllUsers(_In_ HWND Dialog)
{
    HWND List = GetDlgItem(Dialog, IDC_USER_ADD_MEMBERSHIP_LIST);
    DWORD Count, Total, Index, Resume = 0;
    NET_API_STATUS Status;
    PUSER_INFO_20 Users;
    INT Row;

    SetAccountIcons(List);
    (void)ListView_SetExtendedListViewStyle(List, LVS_EX_FULLROWSELECT);
    AddColumn(List, 0, 40, IDS_NAME);
    AddColumn(List, 1, 60, IDS_DESCRIPTION);

    /* TODO: List the global groups as well */
    do
    {
        Users = NULL;
        Count = Total = 0;
        Status = NetUserEnum(NULL, 20, FILTER_NORMAL_ACCOUNT, (PBYTE *)&Users, 1024, &Count, &Total, &Resume);
        if (Status != NERR_Success && Status != ERROR_MORE_DATA)
            break;

        for (Index = 0; Index < Count; Index++)
        {
            Row = AddAccount(List, Users[Index].usri20_name,
                             (Users[Index].usri20_flags & UF_ACCOUNTDISABLE) ? IMAGE_OF_DISABLED_USER : IMAGE_OF_USER);
            /* FIXME: The description column shows the full name */
            SetCellText(List, Row, 1, Users[Index].usri20_full_name);
        }

        NetApiBufferFree(Users);
    }
    while (Status == ERROR_MORE_DATA);
}

static BOOL
AddSelectedUsers(_In_ HWND Dialog, _In_ PCWSTR Group)
{
    HWND List = GetDlgItem(Dialog, IDC_USER_ADD_MEMBERSHIP_LIST);
    LOCALGROUP_MEMBERS_INFO_3 Member;
    WCHAR Name[UNLEN + 1];
    NET_API_STATUS Status;
    BOOL Added = FALSE;
    INT Row = -1;

    Member.lgrmi3_domainandname = Name;

    while ((Row = ListView_GetNextItem(List, Row, LVNI_SELECTED)) != -1)
    {
        GetName(List, Row, Name);

        Status = NetLocalGroupAddMembers(NULL, Group, 3, (PBYTE)&Member, 1);
        if (Status == NERR_Success || Status == ERROR_MEMBER_IN_ALIAS)
            Added = TRUE;
        else
            ShowNetError(Dialog, L"NetLocalGroupAddMembers", Status);
    }

    return Added;
}

static INT_PTR CALLBACK
AddUsersDialogProc(HWND Dialog, UINT Message, WPARAM First, LPARAM Second)
{
    PCWSTR Group;

    switch (Message)
    {
        case WM_INITDIALOG:
            SetWindowLongPtrW(Dialog, DWLP_USER, Second);
            ListAllUsers(Dialog);
            return TRUE;

        case WM_COMMAND:
            Group = (PCWSTR)GetWindowLongPtrW(Dialog, DWLP_USER);
            if (LOWORD(First) == IDOK)
                EndDialog(Dialog, AddSelectedUsers(Dialog, Group) ? IDOK : IDCANCEL);
            else if (LOWORD(First) == IDCANCEL)
                EndDialog(Dialog, IDCANCEL);
            return TRUE;

        default:
            return FALSE;
    }
}

static VOID
OnCommand(_In_ HWND Dialog, _In_ PCWSTR Group, _In_ WPARAM Command)
{
    switch (LOWORD(Command))
    {
        case IDC_GROUP_GENERAL_DESCRIPTION:
            if (HIWORD(Command) == EN_CHANGE)
                PropSheet_Changed(GetParent(Dialog), Dialog);
            break;

        case IDC_GROUP_GENERAL_ADD:
            if (DialogBoxParamW(hApplet, MAKEINTRESOURCEW(IDD_USER_ADD_MEMBERSHIP), Dialog,
                                AddUsersDialogProc, (LPARAM)Group) == IDOK)
            {
                LoadMembers(Dialog, Group);
            }
            break;

        case IDC_GROUP_GENERAL_REMOVE:
            RemoveMember(Dialog, Group);
            break;

        default:
            break;
    }
}

static VOID
OnMemberNotify(_In_ HWND Dialog, _In_ PCWSTR Group, _In_ const NMHDR *Notify)
{
    if (Notify->idFrom != IDC_GROUP_GENERAL_MEMBERS)
        return;

    if (Notify->code == (UINT)NM_CLICK)
    {
        EnableWindow(GetDlgItem(Dialog, IDC_GROUP_GENERAL_REMOVE), ((const NMLISTVIEW *)Notify)->iItem != -1);
    }
    else if (Notify->code == (UINT)LVN_KEYDOWN && ((const NMLVKEYDOWN *)Notify)->wVKey == VK_DELETE)
    {
        RemoveMember(Dialog, Group);
    }
}

static INT_PTR CALLBACK
GroupPageProc(HWND Dialog, UINT Message, WPARAM First, LPARAM Second)
{
    PCWSTR Group = (PCWSTR)GetWindowLongPtrW(Dialog, DWLP_USER);

    switch (Message)
    {
        case WM_INITDIALOG:
            Group = (PCWSTR)((const PROPSHEETPAGEW *)Second)->lParam;
            SetWindowLongPtrW(Dialog, DWLP_USER, (LONG_PTR)Group);
            if (!LoadPage(Dialog, Group))
                PostMessageW(GetParent(Dialog), WM_CLOSE, 0, 0);
            break;

        case WM_COMMAND:
            OnCommand(Dialog, Group, First);
            break;

        case WM_NOTIFY:
            if (((const NMHDR *)Second)->code == (UINT)PSN_APPLY)
            {
                SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, SavePage(Dialog, Group) ? PSNRET_NOERROR : PSNRET_INVALID);
                return TRUE;
            }
            OnMemberNotify(Dialog, Group, (const NMHDR *)Second);
            break;

        default:
            break;
    }

    return FALSE;
}

BOOL
GroupProperties(HWND hwndDlg)
{
    HWND List = GetDlgItem(hwndDlg, IDC_GROUPS_LIST);
    PROPSHEETHEADERW Header;
    WCHAR Group[UNLEN + 1];
    PROPSHEETPAGEW Page;
    INT Row;

    Row = ListView_GetNextItem(List, -1, LVNI_SELECTED);
    if (Row == -1)
        return FALSE;

    GetName(List, Row, Group);

    ZeroMemory(&Page, sizeof(Page));
    Page.dwSize = sizeof(Page);
    Page.dwFlags = PSP_DEFAULT;
    Page.hInstance = hApplet;
    Page.pszTemplate = MAKEINTRESOURCEW(IDD_GROUP_GENERAL);
    Page.pfnDlgProc = GroupPageProc;
    Page.lParam = (LPARAM)Group;

    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_PROPSHEETPAGE | PSH_PROPTITLE;
    Header.hwndParent = hwndDlg;
    Header.hInstance = hApplet;
    Header.pszCaption = Group;
    Header.nPages = 1;
    Header.ppsp = &Page;

    return PropertySheetW(&Header) == IDOK;
}
