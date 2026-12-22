/*
 * PROJECT:     LiberNT Access Control List Editor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The security page: who has which permissions for an object
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "precomp.h"
#include "accounts.h"
#include "acledit.h"
#include "checklist.h"
#include <windowsx.h>

#define SCOPE_FLAGS (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)

#define WM_ACCOUNT_FOUND (WM_APP + 1)

enum { ImageUser, ImageGroup, ImageUnknown };

typedef struct _ACCOUNT {
    LIST_ENTRY Entry;
    PWSTR SidText;          /* the list is in the order of these */
    PWSTR Shown;
    PWSTR ShortName;        /* NULL until it is known */
    INT Image;
    BYTE Sid[ANYSIZE_ARRAY];
} ACCOUNT, *PACCOUNT;

typedef struct _SECURITY_PAGE {
    HWND Window;            /* NULL until the page is shown */
    HWND Principals;
    HWND Checks;
    LPSECURITYINFO Info;
    LPSECURITYINFO3 Info3;
    SI_OBJECT_INFO Object;
    BOOL ReadOnly;
    BOOL CanPick;           /* there is a dialog to choose an account with */
    BOOL Settled;           /* what is selected is the user's choice */
    BOOL Changed;
    BOOL Reordered;
    BOOL Protected;
    PACL Acl;               /* NULL allows everything to everybody */
    PACL Saved;
    ACLEDIT_RIGHTS Rights;
    PACLEDIT_RIGHT Lines;
    BOOL HasSpecial;        /* one more line, after those of Rights */
    ACLEDIT_RIGHT Default;
    LIST_ENTRY Accounts;
    PACCOUNT_LOOKUP Lookup;
    HIMAGELIST Images;
} SECURITY_PAGE, *PSECURITY_PAGE;

HINSTANCE hDllInstance;

static const UINT EditorControls[] =
{
    IDC_LABEL_PRINCIPALS, IDC_PRINCIPALS, IDC_ADD_PRINCIPAL, IDC_REMOVE_PRINCIPAL, IDC_LABEL_PERMISSIONS_FOR,
    IDC_LABEL_PERMISSIONS_FOR_LONG, IDC_LABEL_ALLOW, IDC_LABEL_DENY, IDC_ACE_CHECKLIST, IDC_LABEL_EDIT,
    IDC_EDIT_PERMISSIONS, IDC_NOBODY,
};

static PACL
CopyAcl(PACL Acl)
{
    PACL Copy;

    if (Acl == NULL)
        return NULL;
    Copy = LocalAlloc(LMEM_FIXED, Acl->AclSize);
    if (Copy != NULL)
        memcpy(Copy, Acl, Acl->AclSize);
    return Copy;
}

static INT
PageMessage(PSECURITY_PAGE Page, UINT Type, UINT Id, PCWSTR One, PCWSTR Two)
{
    WCHAR Title[80] = L"";
    INT Answer = IDCANCEL;
    PWSTR Text;

    LoadStringW(hDllInstance, IDS_MESSAGE_TITLE, Title, ARRAYSIZE(Title));
    if (LoadAndFormatString(hDllInstance, Id, &Text, One, Two))
    {
        Answer = MessageBoxW(GetParent(Page->Window), Text, Title, Type);
        LocalFree(Text);
    }
    return Answer;
}

static VOID
PageOutOfMemory(PSECURITY_PAGE Page)
{
    PWSTR Text = NULL;

    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                   ERROR_NOT_ENOUGH_MEMORY, 0, (PWSTR)&Text, 0, NULL);
    PageMessage(Page, MB_OK | MB_ICONERROR, IDS_USERFORMAT, Text != NULL ? Text : L"", NULL);
    LocalFree(Text);
}

/* ACCOUNTS *******************************************************************/

static VOID
AccountFree(PACCOUNT Account)
{
    LocalFree(Account->SidText);
    LocalFree(Account->Shown);
    LocalFree(Account->ShortName);
    HeapFree(GetProcessHeap(), 0, Account);
}

static PACCOUNT
AccountBySid(PSECURITY_PAGE Page, PSID Sid)
{
    PLIST_ENTRY Entry;
    PACCOUNT Account;

    for (Entry = Page->Accounts.Flink; Entry != &Page->Accounts; Entry = Entry->Flink)
    {
        Account = CONTAINING_RECORD(Entry, ACCOUNT, Entry);
        if (EqualSid(Account->Sid, Sid))
            return Account;
    }
    return NULL;
}

static INT
AccountItem(PSECURITY_PAGE Page, PACCOUNT Account)
{
    LVFINDINFOW Find = { LVFI_PARAM };

    Find.lParam = (LPARAM)Account;
    return ListView_FindItem(Page->Principals, -1, &Find);
}

static PACCOUNT
SelectedAccount(PSECURITY_PAGE Page)
{
    LVITEMW Item = { LVIF_PARAM };

    Item.iItem = ListView_GetNextItem(Page->Principals, -1, LVNI_SELECTED);
    if (Item.iItem < 0 || !ListView_GetItem(Page->Principals, &Item))
        return NULL;
    return (PACCOUNT)Item.lParam;
}

static VOID
SelectItem(PSECURITY_PAGE Page, INT Item)
{
    ListView_SetItemState(Page->Principals, Item, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(Page->Principals, Item, FALSE);
}

static PACCOUNT
AccountAdd(PSECURITY_PAGE Page, PSID Sid)
{
    DWORD Length = GetLengthSid(Sid);
    LVITEMW Item = { LVIF_TEXT | LVIF_PARAM | LVIF_IMAGE };
    PACCOUNT Account, Other;

    Account = AccountBySid(Page, Sid);
    if (Account != NULL)
        return Account;
    Account = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, FIELD_OFFSET(ACCOUNT, Sid) + Length);
    if (Account == NULL)
        return NULL;
    CopySid(Length, Account->Sid, Sid);
    Account->Image = ImageUnknown;
    if (!ConvertSidToStringSidW(Sid, &Account->SidText))
    {
        AccountFree(Account);
        return NULL;
    }

    for (Item.iItem = 0; Item.iItem < ListView_GetItemCount(Page->Principals); Item.iItem++)
    {
        LVITEMW At = { LVIF_PARAM, Item.iItem };

        ListView_GetItem(Page->Principals, &At);
        Other = (PACCOUNT)At.lParam;
        if (wcscmp(Account->SidText, Other->SidText) < 0)
            break;
    }
    Item.pszText = Account->SidText;
    Item.lParam = (LPARAM)Account;
    Item.iImage = Account->Image;
    if (ListView_InsertItem(Page->Principals, &Item) < 0)
    {
        AccountFree(Account);
        return NULL;
    }
    InsertTailList(&Page->Accounts, &Account->Entry);
    AccountLookupAsk(Page->Lookup, Sid);
    return Account;
}

static VOID
AccountRemove(PSECURITY_PAGE Page, PACCOUNT Account)
{
    INT Item = AccountItem(Page, Account);

    RemoveEntryList(&Account->Entry);
    if (Item >= 0)
        ListView_DeleteItem(Page->Principals, Item);
    AccountFree(Account);
}

static VOID
AccountSetName(PSECURITY_PAGE Page, PACCOUNT Account, PACCOUNT_NAME Name)
{
    static const SID_IDENTIFIER_AUTHORITY Nt = { SECURITY_NT_AUTHORITY };
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1] = L"";
    DWORD Length = ARRAYSIZE(Computer);
    PCWSTR Domain = Name->Domain;
    LVITEMW Item = { LVIF_TEXT | LVIF_IMAGE };
    PWSTR Shown = NULL;

    if (Name->Error == ERROR_NONE_MAPPED)
    {
        LoadAndFormatString(hDllInstance, IDS_ACCOUNT_UNKNOWN, &Shown, Account->SidText);
    }
    else if (Name->Error == ERROR_SUCCESS)
    {
        /* the groups that every computer has go by the name of this one */
        if (*GetSidSubAuthorityCount(Account->Sid) == 2 &&
            *GetSidSubAuthority(Account->Sid, 0) == SECURITY_BUILTIN_DOMAIN_RID &&
            memcmp(GetSidIdentifierAuthority(Account->Sid), &Nt, sizeof(Nt)) == 0 &&
            Page->Object.pszServerName == NULL && GetComputerNameW(Computer, &Length))
            Domain = Computer;
        if (Name->Use == SidTypeWellKnownGroup || Domain[0] == UNICODE_NULL)
            LoadAndFormatString(hDllInstance, IDS_USERFORMAT, &Shown, Name->Name);
        else
            LoadAndFormatString(hDllInstance, IDS_USERDOMAINFORMAT, &Shown, Name->Name, Domain, Name->Name);
        LoadAndFormatString(hDllInstance, IDS_USERFORMAT, &Account->ShortName, Name->Name);
        Account->Image = Name->Use == SidTypeUser || Name->Use == SidTypeComputer ? ImageUser : ImageGroup;
    }
    if (Shown == NULL)
        return;
    LocalFree(Account->Shown);
    Account->Shown = Shown;
    Item.iItem = AccountItem(Page, Account);
    Item.pszText = Shown;
    Item.iImage = Account->Image;
    ListView_SetItem(Page->Principals, &Item);
}

static int CALLBACK
CompareNames(LPARAM One, LPARAM Other, LPARAM Context)
{
    PACCOUNT First = (PACCOUNT)One, Second = (PACCOUNT)Other;

    return lstrcmpiW(First->Shown != NULL ? First->Shown : First->SidText,
                     Second->Shown != NULL ? Second->Shown : Second->SidText);
}

static VOID
AccountsFound(PSECURITY_PAGE Page)
{
    PACCOUNT_NAME Name;
    PACCOUNT Account;

    while ((Name = AccountLookupTake(Page->Lookup)) != NULL)
    {
        Account = AccountBySid(Page, Name->Sid);
        if (Account != NULL)
            AccountSetName(Page, Account, Name);
        AccountNameFree(Name);
    }
    if (Page->Object.dwFlags & SI_VIEW_ONLY)
    {
        ListView_SortItems(Page->Principals, CompareNames, 0);
        if (!Page->Settled)
            SelectItem(Page, 0);
    }
}

/* PERMISSIONS ****************************************************************/

static BOOL
AccessApplies(PSECURITY_PAGE Page, const SI_ACCESS *Access)
{
    if (Access->dwFlags & SI_ACCESS_GENERAL)
        return TRUE;
    return (Access->dwFlags & SI_ACCESS_CONTAINER) && (Page->Object.dwFlags & SI_CONTAINER);
}

/* the scope of a line means nothing for an object that holds no others */
static BYTE
AccessScope(PSECURITY_PAGE Page, const SI_ACCESS *Access)
{
    return (Page->Object.dwFlags & SI_CONTAINER) ? (BYTE)(Access->dwFlags & SCOPE_FLAGS) : 0;
}

static ACCESS_MASK
MapRight(PSECURITY_PAGE Page, ACCESS_MASK Mask)
{
    static const GUID Null = { 0 };
    UCHAR Flags = 0;

    if (FAILED(Page->Info->lpVtbl->MapGeneric(Page->Info, &Null, &Flags, &Mask)))
        return 0;
    return Mask & ~(GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL);
}

static BOOL
LoadRights(PSECURITY_PAGE Page)
{
    WCHAR Name[200], Allow[80], Deny[80];
    CHECKLIST_LINE Line = { Name, Allow, Deny };
    ULONG Count = 0, Default = 0, i;
    PSI_ACCESS Access = NULL;

    if (FAILED(Page->Info->lpVtbl->GetAccessRights(Page->Info, NULL, 0, &Access, &Count, &Default)) ||
        Access == NULL || Count == 0 || Default >= Count)
        return FALSE;
    Page->Lines = HeapAlloc(GetProcessHeap(), 0, Count * sizeof(*Page->Lines));
    if (Page->Lines == NULL)
        return FALSE;
    Page->Rights.Lines = Page->Lines;
    Page->Rights.Mapping.GenericRead = MapRight(Page, GENERIC_READ);
    Page->Rights.Mapping.GenericWrite = MapRight(Page, GENERIC_WRITE);
    Page->Rights.Mapping.GenericExecute = MapRight(Page, GENERIC_EXECUTE);
    Page->Rights.Mapping.GenericAll = MapRight(Page, GENERIC_ALL);
    Page->Default.Mask = Access[Default].mask;
    MapGenericMask(&Page->Default.Mask, &Page->Rights.Mapping);
    Page->Default.Inherit = AccessScope(Page, &Access[Default]);

    GetDlgItemTextW(Page->Window, IDC_LABEL_ALLOW, Allow, ARRAYSIZE(Allow));
    GetDlgItemTextW(Page->Window, IDC_LABEL_DENY, Deny, ARRAYSIZE(Deny));
    SendMessageW(Page->Checks, CLM_RESET, (Page->Object.dwFlags & SI_VIEW_ONLY) != 0, 0);
    for (i = 0; i < Count && Page->Rights.Count < ACLEDIT_MAX_LINES; i++)
    {
        if (!AccessApplies(Page, &Access[i]))
            continue;
        if (!IS_INTRESOURCE(Access[i].pszName))
            StringCchCopyW(Name, ARRAYSIZE(Name), Access[i].pszName);
        else if (!LoadStringW(Page->Object.hInstance, LOWORD((ULONG_PTR)Access[i].pszName), Name, ARRAYSIZE(Name)))
            LoadStringW(hDllInstance, IDS_UNKNOWN, Name, ARRAYSIZE(Name));
        if (SendMessageW(Page->Checks, CLM_ADDLINE, 0, (LPARAM)&Line) < 0)
            return FALSE;
        Page->Lines[Page->Rights.Count].Mask = Access[i].mask;
        MapGenericMask(&Page->Lines[Page->Rights.Count].Mask, &Page->Rights.Mapping);
        Page->Lines[Page->Rights.Count++].Inherit = AccessScope(Page, &Access[i]);
    }
    if (Page->Object.dwFlags & SI_ADVANCED)
    {
        LoadStringW(hDllInstance, IDS_SPECIAL_PERMISSIONS, Name, ARRAYSIZE(Name));
        Page->HasSpecial = SendMessageW(Page->Checks, CLM_ADDLINE, 0, (LPARAM)&Line) >= 0;
    }
    return TRUE;
}

static VOID
SetLine(PSECURITY_PAGE Page, ULONG Line, ULONG State, BOOL Greyed)
{
    DWORD Allow = 0, Deny = 0;

    if (State & (ACLEDIT_ALLOW | ACLEDIT_ALLOW_INHERITED))
        Allow |= CHECKLIST_CHECKED;
    if (State & (ACLEDIT_DENY | ACLEDIT_DENY_INHERITED))
        Deny |= CHECKLIST_CHECKED;
    if (Greyed || (State & ACLEDIT_ALLOW_INHERITED))
        Allow |= CHECKLIST_GREYED;
    if (Greyed || (State & ACLEDIT_DENY_INHERITED))
        Deny |= CHECKLIST_GREYED;
    SendMessageW(Page->Checks, CLM_SETSTATE, CHECKLIST_ID(Line, CHECKLIST_ALLOW), Allow);
    SendMessageW(Page->Checks, CLM_SETSTATE, CHECKLIST_ID(Line, CHECKLIST_DENY), Deny);
}

/* a name that is too long for the line has a label with two lines */
static VOID
ShowAccountLabel(PSECURITY_PAGE Page, PACCOUNT Account)
{
    HWND Short = GetDlgItem(Page->Window, IDC_LABEL_PERMISSIONS_FOR);
    HWND Long = GetDlgItem(Page->Window, IDC_LABEL_PERMISSIONS_FOR_LONG);
    WCHAR Plain[80] = L"";
    PWSTR Text = NULL;
    BOOL Wide = FALSE;
    HGDIOBJ Font;
    RECT Rect;
    SIZE Size;
    HDC Dc;

    if (Account != NULL && Account->ShortName != NULL)
        LoadAndFormatString(hDllInstance, IDS_PERMISSIONS_FOR, &Text, Account->ShortName);
    if (Text != NULL)
    {
        GetClientRect(Short, &Rect);
        Dc = GetDC(Short);
        Font = SelectObject(Dc, GetWindowFont(Short));
        Wide = GetTextExtentPoint32W(Dc, Text, lstrlenW(Text), &Size) && Size.cx > Rect.right;
        SelectObject(Dc, Font);
        ReleaseDC(Short, Dc);
    }
    LoadStringW(hDllInstance, IDS_PERMISSIONS, Plain, ARRAYSIZE(Plain));
    SetWindowTextW(Short, Text != NULL && !Wide ? Text : Plain);
    SetWindowTextW(Long, Wide ? Text : L"");
    ShowWindow(Short, Wide ? SW_HIDE : SW_SHOW);
    ShowWindow(Long, Wide ? SW_SHOW : SW_HIDE);
    LocalFree(Text);
}

static VOID
ShowPermissions(PSECURITY_PAGE Page)
{
    PACCOUNT Account = SelectedAccount(Page);
    ULONG States[ACLEDIT_MAX_LINES] = { 0 }, Special = 0, i;

    if (Account != NULL && AclEditQuery(Page->Acl, Account->Sid, &Page->Rights, States, &Special) != ERROR_SUCCESS)
    {
        PageOutOfMemory(Page);
        Account = NULL;
    }
    for (i = 0; i < Page->Rights.Count; i++)
        SetLine(Page, i, States[i], Page->ReadOnly || Account == NULL);
    if (Page->HasSpecial)
        SetLine(Page, Page->Rights.Count, Special, TRUE);

    ShowAccountLabel(Page, Account);
    if (!Page->ReadOnly && Account == NULL && GetFocus() == GetDlgItem(Page->Window, IDC_REMOVE_PRINCIPAL))
        SetFocus(GetDlgItem(Page->Window, IDC_ADD_PRINCIPAL));
    EnableWindow(GetDlgItem(Page->Window, IDC_REMOVE_PRINCIPAL), !Page->ReadOnly && Account != NULL);
}

static VOID
OffsetControl(PSECURITY_PAGE Page, UINT Id, INT Down, INT Taller)
{
    HWND Control = GetDlgItem(Page->Window, Id);
    RECT Rect;

    GetWindowRect(Control, &Rect);
    MapWindowPoints(NULL, Page->Window, (PPOINT)&Rect, 2);
    SetWindowPos(Control, NULL, Rect.left, Rect.top + Down, Rect.right - Rect.left, Rect.bottom - Rect.top + Taller,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

/* a list that says nothing about anybody has a sentence in its place */
static VOID
ShowPrincipals(PSECURITY_PAGE Page)
{
    BOOL Empty = Page->Acl == NULL || Page->Acl->AceCount == 0;
    PWSTR Text;

    if (Empty && LoadAndFormatString(hDllInstance, Page->Acl == NULL ? IDS_NO_DACL : IDS_EMPTY_DACL, &Text))
    {
        SetDlgItemTextW(Page->Window, IDC_NOBODY, Text);
        LocalFree(Text);
    }
    ShowWindow(GetDlgItem(Page->Window, IDC_NOBODY), Empty ? SW_SHOW : SW_HIDE);
    ShowWindow(Page->Principals, Empty ? SW_HIDE : SW_SHOW);
}

static VOID
FillPrincipals(PSECURITY_PAGE Page)
{
    PACCOUNT Account = Page->Settled ? SelectedAccount(Page) : NULL;
    BYTE Selected[SECURITY_MAX_SID_SIZE];
    PACE_HEADER Ace;
    PSID Sid;
    DWORD i;

    Page->Settled = Account != NULL && CopySid(sizeof(Selected), Selected, Account->Sid);
    while (!IsListEmpty(&Page->Accounts))
        AccountRemove(Page, CONTAINING_RECORD(Page->Accounts.Flink, ACCOUNT, Entry));
    for (i = 0; Page->Acl != NULL && GetAce(Page->Acl, i, (PVOID *)&Ace); i++)
    {
        Sid = AclEditSid(Ace);
        if (Sid != NULL)
            AccountAdd(Page, Sid);
    }
    ShowPrincipals(Page);
    Account = Page->Settled ? AccountBySid(Page, Selected) : NULL;
    Page->Settled = Account != NULL;
    SelectItem(Page, Account != NULL ? AccountItem(Page, Account) : 0);
    ShowPermissions(Page);
}

static VOID
ShowUnavailable(PSECURITY_PAGE Page, UINT Reason)
{
    WCHAR Text[400] = L"";
    RECT Rect;
    UINT i;

    if (Reason == IDS_VIEW_DENIED)
    {
        /* the name of the object stays, and the sentence goes below it */
        SetRect(&Rect, 0, 0, 0, 23);
        MapDialogRect(Page->Window, &Rect);
        OffsetControl(Page, IDC_UNAVAILABLE, Rect.bottom, 0);
        OffsetControl(Page, IDC_WARNING, Rect.bottom, 0);
    }
    else
    {
        ShowWindow(GetDlgItem(Page->Window, IDC_LABEL_OBJECT), SW_HIDE);
        ShowWindow(GetDlgItem(Page->Window, IDC_OBJECT), SW_HIDE);
    }

    for (i = 0; i < ARRAYSIZE(EditorControls); i++)
    {
        EnableWindow(GetDlgItem(Page->Window, EditorControls[i]), FALSE);
        ShowWindow(GetDlgItem(Page->Window, EditorControls[i]), SW_HIDE);
    }
    LoadStringW(hDllInstance, Reason, Text, ARRAYSIZE(Text));
    SetDlgItemTextW(Page->Window, IDC_UNAVAILABLE, Text);
    ShowWindow(GetDlgItem(Page->Window, IDC_UNAVAILABLE), SW_SHOW);
    SendDlgItemMessageW(Page->Window, IDC_WARNING, STM_SETICON,
                        (WPARAM)LoadImageW(NULL, (PCWSTR)IDI_WARNING, IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                           GetSystemMetrics(SM_CYSMICON), LR_SHARED), 0);
    ShowWindow(GetDlgItem(Page->Window, IDC_WARNING), SW_SHOW);
}

static VOID
PageSetAcl(PSECURITY_PAGE Page, PACL Acl)
{
    LocalFree(Page->Acl);
    Page->Acl = Acl;
}

static VOID
PageChanged(PSECURITY_PAGE Page)
{
    Page->Changed = TRUE;
    PropSheet_Changed(GetParent(Page->Window), Page->Window);
}

static INT_PTR CALLBACK
ReorderProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PWSTR Text;

    switch (Message)
    {
        case WM_INITDIALOG:
            if (LoadAndFormatString(hDllInstance, IDS_WRONG_ORDER, &Text, (PCWSTR)lParam))
            {
                SetDlgItemTextW(Window, IDC_WRONG_ORDER, Text);
                LocalFree(Text);
            }
            SendDlgItemMessageW(Window, IDC_WARNING, STM_SETICON, (WPARAM)LoadIconW(NULL, (PCWSTR)IDI_WARNING), 0);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
                EndDialog(Window, LOWORD(wParam));
            return TRUE;
    }
    return FALSE;
}

/* what cannot be shown right is not to be changed either */
static VOID
CheckOrder(PSECURITY_PAGE Page)
{
    PACL Acl;

    if (AclEditIsOrdered(Page->Acl))
        return;
    if (Page->ReadOnly)
    {
        PageMessage(Page, MB_OK | MB_ICONWARNING, IDS_WRONG_ORDER, Page->Object.pszObjectName, NULL);
        return;
    }
    if (DialogBoxParamW(hDllInstance, MAKEINTRESOURCEW(IDD_REORDER), GetParent(Page->Window), ReorderProc,
                        (LPARAM)Page->Object.pszObjectName) == IDOK)
    {
        if (AclEditReorder(Page->Acl, &Acl) == ERROR_SUCCESS)
        {
            PageSetAcl(Page, Acl);
            Page->Reordered = TRUE;
            PageChanged(Page);
            return;
        }
        PageOutOfMemory(Page);
    }
    Page->ReadOnly = TRUE;
}

/* 0, or the reason why there is nothing to show */
static UINT
LoadSecurity(PSECURITY_PAGE Page)
{
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    BOOL Present = FALSE, Defaulted;
    PACL Acl = NULL;
    DWORD Revision;
    HRESULT hr;

    hr = Page->Info->lpVtbl->GetSecurity(Page->Info, DACL_SECURITY_INFORMATION, &Descriptor, FALSE);
    if (hr == E_ACCESSDENIED && !Page->ReadOnly)
    {
        PageMessage(Page, MB_OK | MB_ICONWARNING, IDS_READ_DENIED, Page->Object.pszObjectName, NULL);
        Acl = LocalAlloc(LMEM_FIXED, sizeof(*Acl));
        if (Acl == NULL || !InitializeAcl(Acl, sizeof(*Acl), ACL_REVISION))
        {
            LocalFree(Acl);
            return IDS_UNAVAILABLE;
        }
        PageSetAcl(Page, Acl);
        LocalFree(Page->Saved);
        Page->Saved = CopyAcl(Acl);
        return Page->Saved != NULL ? 0 : IDS_UNAVAILABLE;
    }
    if (hr == E_ACCESSDENIED && (Page->Object.dwFlags & SI_VIEW_ONLY))
        return IDS_VIEW_DENIED;
    if (FAILED(hr))
        return IDS_UNAVAILABLE;
    if (Descriptor != NULL)
    {
        if (!GetSecurityDescriptorControl(Descriptor, &Control, &Revision) ||
            !GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted))
        {
            LocalFree(Descriptor);
            return IDS_UNAVAILABLE;
        }
    }
    Page->Protected = (Control & SE_DACL_PROTECTED) != 0;
    if (Present && Acl != NULL)
    {
        PageSetAcl(Page, CopyAcl(Acl));
        LocalFree(Page->Saved);
        Page->Saved = CopyAcl(Acl);
        if (Page->Acl == NULL || Page->Saved == NULL)
        {
            LocalFree(Descriptor);
            return IDS_UNAVAILABLE;
        }
        CheckOrder(Page);
    }
    else
    {
        PageSetAcl(Page, NULL);
        LocalFree(Page->Saved);
        Page->Saved = NULL;
    }
    LocalFree(Descriptor);
    return 0;
}

/* CHANGES ********************************************************************/

static VOID
ToggleBox(PSECURITY_PAGE Page, const NMCHECKLIST *Notify)
{
    PACCOUNT Account = SelectedAccount(Page);
    PACL Acl;

    if (Account == NULL || Page->ReadOnly || Notify->Line >= Page->Rights.Count)
        return;
    Page->Settled = TRUE;
    if (AclEditSet(Page->Acl, Account->Sid, &Page->Rights, Notify->Line, Notify->Deny, Notify->Checked, &Acl) ==
        ERROR_SUCCESS)
    {
        PageSetAcl(Page, Acl);
        PageChanged(Page);
    }
    else
    {
        PageOutOfMemory(Page);
    }
    ShowPermissions(Page);
}

static BOOL
HasEntry(PACL Acl, PSID Sid)
{
    PACE_HEADER Ace;
    PSID Other;
    DWORD i;

    for (i = 0; Acl != NULL && GetAce(Acl, i, (PVOID *)&Ace); i++)
    {
        Other = AclEditSid(Ace);
        if (Other != NULL && EqualSid(Other, Sid))
            return TRUE;
    }
    return FALSE;
}

static VOID
RemoveSelected(PSECURITY_PAGE Page)
{
    PACCOUNT Account = SelectedAccount(Page);
    PCWSTR Name;
    DWORD Error;
    INT Item;
    PACL Acl;

    if (Account == NULL || Page->ReadOnly)
        return;
    Error = AclEditRemove(Page->Acl, Account->Sid, &Acl);
    if (Error == ERROR_NOT_SUPPORTED && HasEntry(Page->Acl, Account->Sid))
    {
        Name = Account->Shown != NULL ? Account->Shown : Account->SidText;
        PageMessage(Page, MB_OK | MB_ICONWARNING, IDS_CANNOT_REMOVE, Name, NULL);
        return;
    }
    if (Error == ERROR_SUCCESS)
    {
        PageSetAcl(Page, Acl);
        PageChanged(Page);
    }
    else if (Error != ERROR_NOT_SUPPORTED)
    {
        PageOutOfMemory(Page);
        return;
    }
    if (!HasEntry(Page->Acl, Account->Sid))
    {
        Item = AccountItem(Page, Account);
        AccountRemove(Page, Account);
        ShowPrincipals(Page);
        SelectItem(Page, min(Item, ListView_GetItemCount(Page->Principals) - 1));
    }
    ShowPermissions(Page);
}

static BOOL
AddPrincipal(IDsObjectPicker *Picker, HWND Parent, PSID Sid, PVOID Context)
{
    PSECURITY_PAGE Page = Context;
    PACCOUNT Account;
    PACL Acl;

    if (!HasEntry(Page->Acl, Sid))
    {
        if (AclEditAdd(Page->Acl, Sid, Page->Default.Mask, Page->Default.Inherit, &Acl) != ERROR_SUCCESS)
        {
            PageOutOfMemory(Page);
            return FALSE;
        }
        PageSetAcl(Page, Acl);
        PageChanged(Page);
    }
    Account = AccountAdd(Page, Sid);
    ShowPrincipals(Page);
    if (Account != NULL)
        SelectItem(Page, AccountItem(Page, Account));
    ShowPermissions(Page);
    return TRUE;
}

static VOID
AddPrincipals(PSECURITY_PAGE Page)
{
    PCWSTR Server = (Page->Object.dwFlags & SI_SERVER_IS_DC) ? Page->Object.pszServerName : NULL;
    IDsObjectPicker *Picker;

    if (Page->ReadOnly || FAILED(InitializeObjectPicker(Server, &Page->Object, &Picker)))
        return;
    InvokeObjectPickerDialog(Picker, Page->Window, AddPrincipal, Page);
    FreeObjectPicker(Picker);
}

static BOOL
ChangesConfirmed(PSECURITY_PAGE Page)
{
    UINT Question = 0;

    if (Page->Acl != NULL && Page->Acl->AceCount == 0)
        Question = IDS_DENY_ALL;
    else if (AclEditDeniesMore(Page->Reordered ? NULL : Page->Saved, Page->Acl))
        Question = IDS_DENY_ENTRY;
    return Question == 0 ||
           PageMessage(Page, MB_YESNO | MB_ICONWARNING, Question, Page->Object.pszObjectName, NULL) == IDYES;
}

static HRESULT
SaveSecurity(PSECURITY_PAGE Page)
{
    SECURITY_DESCRIPTOR_CONTROL Control = SE_DACL_AUTO_INHERIT_REQ | (Page->Protected ? SE_DACL_PROTECTED : 0);
    SECURITY_DESCRIPTOR Descriptor;

    if (!InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorDacl(&Descriptor, TRUE, Page->Acl, FALSE) ||
        !SetSecurityDescriptorControl(&Descriptor, Control, Control))
        return HRESULT_FROM_WIN32(GetLastError());
    return Page->Info->lpVtbl->SetSecurity(Page->Info, DACL_SECURITY_INFORMATION, &Descriptor);
}

static VOID
Reload(PSECURITY_PAGE Page);

static BOOL
ApplyChanges(PSECURITY_PAGE Page, BOOL Closing)
{
    PWSTR Reason = NULL;
    HRESULT hr;
    INT Answer;

    if (!Page->Changed)
        return TRUE;
    if (!ChangesConfirmed(Page))
        return FALSE;
    hr = SaveSecurity(Page);
    if (hr == S_OK)
    {
        Page->Changed = FALSE;
        Page->Reordered = FALSE;
        if (!Closing)
            Reload(Page);
        return TRUE;
    }
    if (SUCCEEDED(hr))
        return FALSE;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                   hr, 0, (PWSTR)&Reason, 0, NULL);
    Answer = PageMessage(Page, MB_RETRYCANCEL | MB_ICONERROR, IDS_SAVE_FAILED, Page->Object.pszObjectName,
                         Reason != NULL ? Reason : L"");
    LocalFree(Reason);
    /* the user who wants to retry gets the page back */
    return Answer != IDRETRY;
}

/* THE PAGE *******************************************************************/

static UINT
CheckOptions(PSECURITY_PAGE Page, PWSTR *Name)
{
    DWORD Flags = Page->Object.dwFlags;

    *Name = NULL;
    if ((Flags & SI_VIEW_ONLY) && Page->Info3 == NULL)
        return IDS_NO_INFORMATION3;
    if (Page->Info3 != NULL &&
        (FAILED(Page->Info3->lpVtbl->GetFullResourceName(Page->Info3, Name)) || *Name == NULL || **Name == UNICODE_NULL))
        return IDS_NO_FULL_NAME;
    if ((Flags & (SI_VIEW_ONLY | SI_READONLY)) == (SI_VIEW_ONLY | SI_READONLY) ||
        (Flags & (SI_VIEW_ONLY | SI_PERMS_ELEVATION_REQUIRED)) == SI_PERMS_ELEVATION_REQUIRED)
        return IDS_BAD_OPTIONS;
    return 0;
}

/* without the name of the object, everything moves up and the list of permissions gets the room */
static VOID
LayOut(PSECURITY_PAGE Page, BOOL HasName)
{
    static const UINT Below[] =
    {
        IDC_ADD_PRINCIPAL, IDC_REMOVE_PRINCIPAL, IDC_LABEL_EDIT, IDC_EDIT_PERMISSIONS, IDC_LABEL_PERMISSIONS_FOR,
        IDC_LABEL_PERMISSIONS_FOR_LONG, IDC_LABEL_ALLOW, IDC_LABEL_DENY,
    };
    BOOL View = (Page->Object.dwFlags & SI_VIEW_ONLY) != 0;
    RECT Rect = { 0, 21, 0, 24 }, Other = { 0, 20, 0, 4 };
    HWND Label, Edit;
    UINT i;

    MapDialogRect(Page->Window, &Rect);
    MapDialogRect(Page->Window, &Other);
    ShowWindow(GetDlgItem(Page->Window, IDC_LABEL_OBJECT), HasName ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(Page->Window, IDC_OBJECT), HasName ? SW_SHOW : SW_HIDE);
    if (!HasName)
    {
        OffsetControl(Page, IDC_LABEL_PRINCIPALS, -Rect.top, 0);
        OffsetControl(Page, IDC_PRINCIPALS, -Other.top, -Other.bottom);
        OffsetControl(Page, IDC_NOBODY, -Other.top, -Other.bottom);
        for (i = 0; i < ARRAYSIZE(Below); i++)
            OffsetControl(Page, Below[i], -Rect.bottom, 0);
        OffsetControl(Page, IDC_ACE_CHECKLIST, -Rect.bottom, Rect.bottom);
    }
    Label = GetDlgItem(Page->Window, IDC_LABEL_EDIT);
    Edit = GetDlgItem(Page->Window, IDC_EDIT_PERMISSIONS);
    ShowWindow(Label, View ? SW_SHOW : SW_HIDE);
    ShowWindow(Edit, View ? SW_SHOW : SW_HIDE);
    EnableWindow(Edit, View);
    if (Page->Object.dwFlags & SI_PERMS_ELEVATION_REQUIRED)
        Button_SetElevationRequiredState(Edit, TRUE);
    ShowWindow(GetDlgItem(Page->Window, IDC_ADD_PRINCIPAL), View ? SW_HIDE : SW_SHOW);
    ShowWindow(GetDlgItem(Page->Window, IDC_REMOVE_PRINCIPAL), View ? SW_HIDE : SW_SHOW);
    /* TODO: the advanced security settings */
    ShowWindow(GetDlgItem(Page->Window, IDC_LABEL_ADVANCED), SW_HIDE);
    ShowWindow(GetDlgItem(Page->Window, IDC_ADVANCED), SW_HIDE);
}

static VOID
SetColumns(PSECURITY_PAGE Page)
{
    static const UINT Labels[] = { IDC_LABEL_ALLOW, IDC_LABEL_DENY };
    INT Middle[ARRAYSIZE(Labels)];
    RECT Rect;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Labels); i++)
    {
        GetClientRect(GetDlgItem(Page->Window, Labels[i]), &Rect);
        MapWindowPoints(GetDlgItem(Page->Window, Labels[i]), Page->Checks, (PPOINT)&Rect, 2);
        Middle[i] = (Rect.left + Rect.right) / 2;
    }
    SendMessageW(Page->Checks, CLM_SETCOLUMNS, Middle[0], Middle[1]);
}

static VOID
SetUpPrincipals(PSECURITY_PAGE Page)
{
    LVCOLUMNW Column = { LVCF_FMT | LVCF_WIDTH, LVCFMT_LEFT };
    HBITMAP Bitmap;
    RECT Rect;

    ListView_SetExtendedListViewStyleEx(Page->Principals, LVS_EX_FULLROWSELECT, LVS_EX_FULLROWSELECT);
    Page->Images = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 0, 3);
    Bitmap = LoadBitmapW(hDllInstance, MAKEINTRESOURCEW(IDB_USRGRPIMAGES));
    if (Page->Images != NULL && Bitmap != NULL)
    {
        ImageList_AddMasked(Page->Images, Bitmap, RGB(255, 0, 255));
        ListView_SetImageList(Page->Principals, Page->Images, LVSIL_SMALL);
    }
    if (Bitmap != NULL)
        DeleteObject(Bitmap);
    GetClientRect(Page->Principals, &Rect);
    Column.cx = Rect.right - GetSystemMetrics(SM_CXVSCROLL);
    ListView_InsertColumn(Page->Principals, 0, &Column);
}

static BOOL
PickerWorks(PSECURITY_PAGE Page)
{
    PCWSTR Server = (Page->Object.dwFlags & SI_SERVER_IS_DC) ? Page->Object.pszServerName : NULL;
    IDsObjectPicker *Picker;

    if (FAILED(InitializeObjectPicker(Server, &Page->Object, &Picker)))
        return FALSE;
    FreeObjectPicker(Picker);
    return TRUE;
}

static VOID
Reload(PSECURITY_PAGE Page)
{
    UINT Reason = LoadSecurity(Page);

    if (Reason != 0)
    {
        ShowUnavailable(Page, Reason);
        return;
    }
    EnableWindow(GetDlgItem(Page->Window, IDC_ADD_PRINCIPAL), !Page->ReadOnly && Page->CanPick);
    FillPrincipals(Page);
}

static VOID
InitPage(PSECURITY_PAGE Page, HWND Window)
{
    WCHAR Shown[1024];
    PCWSTR Server;
    UINT Reason;
    PWSTR Name;

    Page->Window = Window;
    Page->Principals = GetDlgItem(Window, IDC_PRINCIPALS);
    Page->Checks = GetDlgItem(Window, IDC_ACE_CHECKLIST);
    Page->Info->lpVtbl->PropertySheetPageCallback(Page->Info, Window, PSPCB_SI_INITDIALOG, SI_PAGE_PERM);

    Page->ReadOnly = (Page->Object.dwFlags & (SI_VIEW_ONLY | SI_READONLY)) != 0;
    Page->CanPick = !Page->ReadOnly && PickerWorks(Page);
    Reason = CheckOptions(Page, &Name);
    LayOut(Page, Name != NULL);
    if (Name != NULL)
    {
        /* the mark keeps the parts of a path in their order next to text that is written from right to left */
        StringCchPrintfW(Shown, ARRAYSIZE(Shown), L"\x202A%s", Name);
        SetDlgItemTextW(Window, IDC_OBJECT, Shown);
    }
    SetUpPrincipals(Page);
    SetColumns(Page);

    Server = (Page->Object.dwFlags & SI_SERVER_IS_DC) ? Page->Object.pszServerName : NULL;
    Page->Lookup = AccountLookupCreate(Window, WM_ACCOUNT_FOUND, Server);
    if (Reason == 0 && (Page->Lookup == NULL || !LoadRights(Page)))
        Reason = IDS_UNAVAILABLE;
    if (Reason == 0)
        Reload(Page);
    else
        ShowUnavailable(Page, Reason);
}

static INT_PTR
OpenEditor(HWND Owner, LPSECURITYINFO Info, BOOL FromView);

static VOID
EditPermissions(PSECURITY_PAGE Page)
{
    PWSTR Text = NULL;
    HRESULT hr = S_OK;

    if (Page->Object.dwFlags & SI_PERMS_ELEVATION_REQUIRED)
        hr = Page->Info3->lpVtbl->OpenElevatedEditor(Page->Info3, Page->Window, SI_PAGE_PERM);
    else if (OpenEditor(Page->Window, Page->Info, TRUE) < 0)
        hr = HRESULT_FROM_WIN32(GetLastError());
    if (FAILED(hr))
    {
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                       hr, 0, (PWSTR)&Text, 0, NULL);
        PageMessage(Page, MB_OK | MB_ICONERROR, IDS_NO_EDITOR, Text != NULL ? Text : L"", NULL);
        LocalFree(Text);
    }
    Reload(Page);
}

static INT_PTR
PageNotify(PSECURITY_PAGE Page, const NMHDR *Header)
{
    const NMLISTVIEW *Item = (const NMLISTVIEW *)Header;
    LRESULT Result = PSNRET_NOERROR;

    switch (Header->code)
    {
        case LVN_ITEMCHANGED:
            if (Header->idFrom == IDC_PRINCIPALS && (Item->uChanged & LVIF_STATE) &&
                ((Item->uOldState ^ Item->uNewState) & LVIS_SELECTED))
                ShowPermissions(Page);
            return FALSE;

        case NM_CLICK:
        case LVN_KEYDOWN:
            if (Header->idFrom == IDC_PRINCIPALS)
                Page->Settled = TRUE;
            return FALSE;

        case CLN_CHANGED:
            if (Header->idFrom == IDC_ACE_CHECKLIST)
                ToggleBox(Page, (const NMCHECKLIST *)Header);
            return FALSE;

        case PSN_APPLY:
            if (!ApplyChanges(Page, ((const PSHNOTIFY *)Header)->lParam != 0))
                Result = PSNRET_INVALID_NOCHANGEPAGE;
            SetWindowLongPtrW(Page->Window, DWLP_MSGRESULT, Result);
            return TRUE;
    }
    return FALSE;
}

static VOID
PageFree(PSECURITY_PAGE Page)
{
    if (Page->Info3 != NULL)
        Page->Info3->lpVtbl->Release(Page->Info3);
    Page->Info->lpVtbl->Release(Page->Info);
    LocalFree(Page->Acl);
    LocalFree(Page->Saved);
    HeapFree(GetProcessHeap(), 0, Page->Lines);
    HeapFree(GetProcessHeap(), 0, Page);
}

static INT_PTR CALLBACK
SecurityPageProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PSECURITY_PAGE Page = (PSECURITY_PAGE)GetWindowLongPtrW(Window, DWLP_USER);

    if (Message == WM_INITDIALOG)
    {
        Page = (PSECURITY_PAGE)((LPPROPSHEETPAGEW)lParam)->lParam;
        SetWindowLongPtrW(Window, DWLP_USER, (LONG_PTR)Page);
        InitPage(Page, Window);
        return TRUE;
    }
    if (Page == NULL)
        return FALSE;

    switch (Message)
    {
        case WM_NOTIFY:
            return PageNotify(Page, (const NMHDR *)lParam);

        case WM_ACCOUNT_FOUND:
            AccountsFound(Page);
            ShowPermissions(Page);
            return TRUE;

        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
                case IDC_ADD_PRINCIPAL:
                    AddPrincipals(Page);
                    return TRUE;

                case IDC_REMOVE_PRINCIPAL:
                    RemoveSelected(Page);
                    return TRUE;

                case IDC_EDIT_PERMISSIONS:
                    EditPermissions(Page);
                    return TRUE;
            }
            return FALSE;

        case WM_DESTROY:
            while (!IsListEmpty(&Page->Accounts))
                AccountRemove(Page, CONTAINING_RECORD(Page->Accounts.Flink, ACCOUNT, Entry));
            if (Page->Lookup != NULL)
                AccountLookupClose(Page->Lookup);
            Page->Lookup = NULL;
            if (Page->Images != NULL)
                ImageList_Destroy(Page->Images);
            Page->Images = NULL;
            SetWindowLongPtrW(Window, DWLP_USER, 0);
            return FALSE;
    }
    return FALSE;
}

static UINT CALLBACK
SecurityPageCallback(HWND Window, UINT Message, LPPROPSHEETPAGEW Sheet)
{
    PSECURITY_PAGE Page = (PSECURITY_PAGE)Sheet->lParam;
    HRESULT hr;

    hr = Page->Info->lpVtbl->PropertySheetPageCallback(Page->Info, Window, Message, SI_PAGE_PERM);
    if (Message == PSPCB_RELEASE)
        PageFree(Page);
    return Message != PSPCB_CREATE || SUCCEEDED(hr) || hr == E_NOTIMPL;
}

static HPROPSHEETPAGE
CreatePage(LPSECURITYINFO Info, BOOL FromView)
{
    PROPSHEETPAGEW Sheet = { sizeof(Sheet) };
    PSECURITY_PAGE Page;
    HPROPSHEETPAGE Handle;
    HRESULT hr;

    if (Info == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Page = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Page));
    if (Page == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    hr = Info->lpVtbl->GetObjectInformation(Info, &Page->Object);
    if (FAILED(hr))
    {
        HeapFree(GetProcessHeap(), 0, Page);
        SetLastError(hr);
        return NULL;
    }
    if (FromView)
        Page->Object.dwFlags &= ~SI_VIEW_ONLY;
    InitializeListHead(&Page->Accounts);
    Page->Info = Info;
    Info->lpVtbl->AddRef(Info);
    if (FAILED(Info->lpVtbl->QueryInterface(Info, &IID_ISecurityInformation3, (PVOID *)&Page->Info3)))
        Page->Info3 = NULL;

    Sheet.dwFlags = PSP_USECALLBACK;
    Sheet.hInstance = hDllInstance;
    Sheet.pszTemplate = MAKEINTRESOURCEW(IDD_SECPAGE);
    Sheet.pfnDlgProc = SecurityPageProc;
    Sheet.pfnCallback = SecurityPageCallback;
    Sheet.lParam = (LPARAM)Page;
    if ((Page->Object.dwFlags & SI_PAGE_TITLE) && Page->Object.pszPageTitle != NULL)
    {
        Sheet.dwFlags |= PSP_USETITLE;
        Sheet.pszTitle = Page->Object.pszPageTitle;
    }
    Handle = CreatePropertySheetPageW(&Sheet);
    if (Handle == NULL)
        PageFree(Page);
    return Handle;
}

HPROPSHEETPAGE WINAPI
CreateSecurityPage(LPSECURITYINFO psi)
{
    return CreatePage(psi, FALSE);
}

static INT_PTR
OpenEditor(HWND Owner, LPSECURITYINFO Info, BOOL FromView)
{
    PROPSHEETHEADERW Header = { sizeof(Header) };
    SI_OBJECT_INFO Object = { 0 };
    HPROPSHEETPAGE Page;
    PWSTR Caption = NULL;
    INT_PTR Result;
    HRESULT hr;

    if (Info == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return -1;
    }
    hr = Info->lpVtbl->GetObjectInformation(Info, &Object);
    if (FAILED(hr))
    {
        SetLastError(hr);
        return -1;
    }
    Page = CreatePage(Info, FromView);
    if (Page == NULL)
        return -1;
    LoadAndFormatString(hDllInstance, IDS_PSP_TITLE, &Caption, Object.pszObjectName);
    Header.dwFlags = PSH_NOCONTEXTHELP;
    Header.hwndParent = Owner;
    Header.hInstance = hDllInstance;
    Header.pszCaption = Caption != NULL ? Caption : Object.pszObjectName;
    Header.nPages = 1;
    Header.phpage = &Page;
    Result = PropertySheetW(&Header);
    LocalFree(Caption);
    return Result;
}

BOOL WINAPI
EditSecurity(HWND hwndOwner, LPSECURITYINFO psi)
{
    return (BOOL)(OpenEditor(hwndOwner, psi, FALSE) + 1);
}

BOOL WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, PVOID Reserved)
{
    switch (Reason)
    {
        case DLL_PROCESS_ATTACH:
            hDllInstance = Instance;
            DisableThreadLibraryCalls(Instance);
            return CheckListRegister(Instance);

        case DLL_PROCESS_DETACH:
            if (Reserved == NULL)
                CheckListUnregister(Instance);
            break;
    }
    return TRUE;
}
