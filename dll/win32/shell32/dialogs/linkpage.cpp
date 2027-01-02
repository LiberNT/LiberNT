/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The page of a shortcut in its property sheet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const struct
{
    UINT Text;
    int Show;
} RunCommands[] =
{
    { IDS_SHORTCUT_RUN_NORMAL, SW_SHOWNORMAL },
    { IDS_SHORTCUT_RUN_MIN, SW_SHOWMINNOACTIVE },
    { IDS_SHORTCUT_RUN_MAX, SW_SHOWMAXIMIZED },
};

/* TODO: take the messages from the resources */
static const WCHAR ProblemTitle[] = L"Problem with Shortcut";
static const WCHAR BadTargetText[] = L"The name '%1' specified in the Target box is not valid. Make sure the path and file name are correct.";
static const WCHAR BadFolderText[] = L"The folder '%1' specified in the Start In box is not valid. Make sure that the folder exists and that the path is correct.";
static const WCHAR LinkTargetText[] = L"You cannot create a shortcut to the shortcut '%1'.";
static const WCHAR NotSavedText[] = L"The changes to '%1' cannot be saved. Make sure that you can write to the file.";

static BOOL IsOnRemovableDrive(PCWSTR Path)
{
    const int Drive = PathGetDriveNumberW(Path);
    WCHAR Root[] = L"A:\\";

    if (Drive < 0)
        return FALSE;
    Root[0] = (WCHAR)(Root[0] + Drive);
    const UINT Type = GetDriveTypeW(Root);
    return Type == DRIVE_REMOVABLE || Type == DRIVE_CDROM;
}

static BOOL ExpandPath(PCWSTR Path, PWSTR Expanded)
{
    const DWORD Length = SHExpandEnvironmentStringsW(Path, Expanded, MAX_PATH);

    return Length && Length <= MAX_PATH;
}

/* A path that is there as a whole has no arguments, even with a space in it */
static void SplitCommand(PWSTR Command, PWSTR Arguments)
{
    Arguments[0] = UNICODE_NULL;
    PathRemoveBlanksW(Command);
    if (!PathFileExistsW(Command))
    {
        StringCchCopyW(Arguments, MAX_PATH, PathGetArgsW(Command));
        PathRemoveArgsW(Command);
        PathRemoveBlanksW(Arguments);
    }
    PathUnquoteSpacesW(Command);
}

static void JoinCommand(PCWSTR Path, PCWSTR Arguments, PWSTR Command)
{
    StringCchCopyW(Command, MAX_PATH, Path);
    PathQuoteSpacesW(Command);
    if (!Arguments[0])
        return;
    StringCchCatW(Command, MAX_PATH, L" ");
    StringCchCatW(Command, MAX_PATH, Arguments);
}

static INT_PTR CALLBACK AdvancedDialogProc(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HWND RunAs = GetDlgItem(Dialog, IDC_SHORTEX_RUN_DIFFERENT);

    if (Message == WM_INITDIALOG)
    {
        SendMessageW(RunAs, BM_SETCHECK, lParam ? BST_CHECKED : BST_UNCHECKED, 0);
        return TRUE;
    }
    if (Message != WM_COMMAND)
        return FALSE;

    const BOOL Checked = SendMessageW(RunAs, BM_GETCHECK, 0, 0) == BST_CHECKED;
    switch (LOWORD(wParam))
    {
        case IDC_SHORTEX_RUN_DIFFERENT:
            SendMessageW(RunAs, BM_SETCHECK, Checked ? BST_UNCHECKED : BST_CHECKED, 0);
            return TRUE;
        case IDOK:
            EndDialog(Dialog, Checked);
            return TRUE;
        case IDCANCEL:
            EndDialog(Dialog, -1);
            return TRUE;
        default:
            return FALSE;
    }
}

class CLinkPage
{
public:
    ~CLinkPage() { ShowIcon(NULL); }
    HRESULT Load(PCWSTR Path);
    void Release() { delete this; }
    static INT_PTR CALLBACK DialogProc(HWND Page, UINT Message, WPARAM wParam, LPARAM lParam);

private:
    CComPtr<IShellLinkW> m_Link;
    CComPtr<IShellLinkDataList> m_Data;
    CComPtr<IPersistFile> m_File;
    WCHAR m_LinkPath[MAX_PATH] = L"";
    WCHAR m_Comment[MAX_PATH] = L"";
    HWND m_Page = NULL;
    HICON m_Icon = NULL;
    BOOL m_Filling = FALSE;
    BOOL m_Changed = FALSE;
    BOOL m_RunAs = FALSE;

    void Open(HWND Page);
    void Fill();
    BOOL FillPath();
    void FillItem();
    void FillRunCommands();
    void ShowIcon(HICON Icon);
    void Enable(int Control, BOOL Enabled) { EnableWindow(GetDlgItem(m_Page, Control), Enabled); }
    void Changed();
    void OpenTargetFolder();
    void FindIcon(PWSTR Path, int *Index);
    void ChooseIcon();
    void ChooseRunAs();
    void OnCommand(int Control, UINT Code);
    BOOL Refuse(PCWSTR Text, PCWSTR Name, int Control);
    BOOL ReadFolder(PWSTR Folder);
    BOOL ReadTarget(PCWSTR Folder, PWSTR Path, PWSTR Arguments);
    BOOL Apply();
};

HRESULT CLinkPage::Load(PCWSTR Path)
{
    DWORD Flags = 0;
    HRESULT hr = SHCoCreateInstance(NULL, &CLSID_ShellLink, NULL, IID_PPV_ARG(IShellLinkW, &m_Link));

    if (SUCCEEDED(hr))
        hr = m_Link->QueryInterface(IID_PPV_ARG(IPersistFile, &m_File));
    if (SUCCEEDED(hr))
        hr = m_Link->QueryInterface(IID_PPV_ARG(IShellLinkDataList, &m_Data));
    if (SUCCEEDED(hr))
        hr = StringCchCopyW(m_LinkPath, _countof(m_LinkPath), Path);
    if (SUCCEEDED(hr))
        hr = m_File->Load(Path, STGM_READ);
    if (SUCCEEDED(hr) && SUCCEEDED(m_Data->GetFlags(&Flags)))
        m_RunAs = (Flags & SLDF_RUNAS_USER) != 0;
    return hr;
}

void CLinkPage::ShowIcon(HICON Icon)
{
    if (Icon)
        SendDlgItemMessageW(m_Page, IDC_SHORTCUT_ICON, STM_SETICON, (WPARAM)Icon, 0);
    if (m_Icon)
        DestroyIcon(m_Icon);
    m_Icon = Icon;
}

/* The target as it is stored: variables stay, and arguments the link does not give out are not shown */
BOOL CLinkPage::FillPath()
{
    WCHAR Stored[MAX_PATH] = L"", Path[MAX_PATH], Text[MAX_PATH], Arguments[MAX_PATH] = L"";
    WIN32_FIND_DATAW Find = {};
    SHFILEINFOW Info = {};
    DWORD Attributes;

    if (m_Link->GetPath(Stored, _countof(Stored), &Find, SLGP_RAWPATH) != S_OK || !Stored[0])
        return FALSE;
    if (!ExpandPath(Stored, Path))
        StringCchCopyW(Path, _countof(Path), Stored);
    if (!PathFileExistsAndAttributesW(Path, &Attributes))
        Attributes = Find.dwFileAttributes;
    if (SHGetFileInfoW(Path, Attributes, &Info, sizeof(Info), SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES))
        SetDlgItemTextW(m_Page, IDC_SHORTCUT_TYPE_EDIT, Info.szTypeName);

    if (FAILED(m_Link->GetArguments(Arguments, _countof(Arguments))))
        Arguments[0] = UNICODE_NULL;
    JoinCommand(Stored, Arguments, Text);
    SetDlgItemTextW(m_Page, IDC_SHORTCUT_TARGET_TEXT, Text);

    PathRemoveFileSpecW(Path);
    SetDlgItemTextW(m_Page, IDC_SHORTCUT_LOCATION_EDIT, PathFindFileNameW(Path));
    return TRUE;
}

void CLinkPage::FillItem()
{
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Item;
    WCHAR Name[MAX_PATH] = L"", Folder[MAX_PATH] = L"";

    if (m_Link->GetIDList(&Item) == S_OK && Item)
    {
        SHGetNameAndFlagsW(Item, SHGDN_FORPARSING | SHGDN_FORADDRESSBAR, Name, _countof(Name), NULL);
        ILRemoveLastID(Item);
        SHGetNameAndFlagsW(Item, SHGDN_NORMAL, Folder, _countof(Folder), NULL);
    }
    SetDlgItemTextW(m_Page, IDC_SHORTCUT_TYPE_EDIT, Name);
    SetDlgItemTextW(m_Page, IDC_SHORTCUT_TARGET_TEXT, Name);
    SetDlgItemTextW(m_Page, IDC_SHORTCUT_LOCATION_EDIT, Folder);
}

void CLinkPage::FillRunCommands()
{
    HWND Box = GetDlgItem(m_Page, IDC_SHORTCUT_RUN_COMBO);
    int Show = SW_SHOWNORMAL;

    SendMessageW(Box, CB_RESETCONTENT, 0, 0);
    m_Link->GetShowCmd(&Show);
    for (UINT i = 0; i < _countof(RunCommands); i++)
    {
        WCHAR Text[MAX_PATH];

        if (!LoadStringW(shell32_hInstance, RunCommands[i].Text, Text, _countof(Text)))
            continue;
        const LRESULT Item = SendMessageW(Box, CB_ADDSTRING, 0, (LPARAM)Text);
        if (Item < 0)
            continue;
        SendMessageW(Box, CB_SETITEMDATA, Item, RunCommands[i].Show);
        if (!i || Show == RunCommands[i].Show)
            SendMessageW(Box, CB_SETCURSEL, Item, 0);
    }
}

void CLinkPage::Fill()
{
    static const int NotOfProducts[] = { IDC_SHORTCUT_START_IN_EDIT, IDC_SHORTCUT_KEY_HOTKEY, IDC_SHORTCUT_RUN_COMBO,
                                         IDC_SHORTCUT_COMMENT_EDIT, IDC_SHORTCUT_ADVANCED };
    WCHAR Folder[MAX_PATH] = L"";
    SHFILEINFOW Info = {};
    DWORD Flags = 0;
    WORD Key = 0;

    m_Filling = TRUE;
    if (SHGetFileInfoW(m_LinkPath, 0, &Info, sizeof(Info), SHGFI_ICON | SHGFI_DISPLAYNAME))
    {
        ShowIcon(Info.hIcon);
        SetDlgItemTextW(m_Page, IDC_SHORTCUT_TEXT, Info.szDisplayName);
    }

    m_Data->GetFlags(&Flags);
    const BOOL HasPath = FillPath(), IsProduct = (Flags & SLDF_HAS_DARWINID) != 0;
    if (!HasPath)
        FillItem();
    Enable(IDC_SHORTCUT_TARGET_TEXT, HasPath && !IsProduct);
    Enable(IDC_SHORTCUT_START_IN_EDIT, HasPath);
    /* TODO: show the name of a product that is installed on first use */
    for (UINT i = 0; IsProduct && i < _countof(NotOfProducts); i++)
        Enable(NotOfProducts[i], FALSE);

    m_Link->GetWorkingDirectory(Folder, _countof(Folder));
    PathQuoteSpacesW(Folder);
    SetDlgItemTextW(m_Page, IDC_SHORTCUT_START_IN_EDIT, Folder);
    if (FAILED(m_Link->GetDescription(m_Comment, _countof(m_Comment))))
        m_Comment[0] = UNICODE_NULL;
    SetDlgItemTextW(m_Page, IDC_SHORTCUT_COMMENT_EDIT, m_Comment);
    m_Link->GetHotkey(&Key);
    SendDlgItemMessageW(m_Page, IDC_SHORTCUT_KEY_HOTKEY, HKM_SETHOTKEY, Key, 0);
    FillRunCommands();
    m_Filling = FALSE;
}

void CLinkPage::Open(HWND Page)
{
    static const int Limited[] = { IDC_SHORTCUT_TARGET_TEXT, IDC_SHORTCUT_START_IN_EDIT, IDC_SHORTCUT_COMMENT_EDIT };

    m_Page = Page;
    for (UINT i = 0; i < _countof(Limited); i++)
        SendDlgItemMessageW(Page, Limited[i], EM_LIMITTEXT, MAX_PATH - 1, 0);
    Fill();
    SHAutoComplete(GetDlgItem(Page, IDC_SHORTCUT_TARGET_TEXT), SHACF_DEFAULT);
    SHAutoComplete(GetDlgItem(Page, IDC_SHORTCUT_START_IN_EDIT), SHACF_DEFAULT);
    PostMessageW(GetDlgItem(Page, IDC_SHORTCUT_TARGET_TEXT), EM_SETSEL, 0, -1);
}

void CLinkPage::Changed()
{
    m_Changed = TRUE;
    PropSheet_Changed(GetParent(m_Page), m_Page);
}

/* A target that was moved is shown where it is now, unless that takes a change away */
void CLinkPage::OpenTargetFolder()
{
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Item;

    if (m_Link->Resolve(m_Page, SLR_NO_UI | SLR_NOUPDATE) == S_OK && !m_Changed)
        Fill();
    if (m_Link->GetIDList(&Item) == S_OK && Item)
        SHOpenFolderAndSelectItems(Item, 0, NULL, 0);
}

void CLinkPage::FindIcon(PWSTR Path, int *Index)
{
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Item;
    WCHAR Name[MAX_PATH] = L"";
    SHFILEINFOW Info = {};
    BOOL Found;

    if (FAILED(m_Link->GetIconLocation(Path, MAX_PATH, Index)))
        Path[0] = UNICODE_NULL;
    if (Path[0] && Path[0] != L'.')
        return;

    if (Path[0])
    {
        StringCchPrintfW(Name, _countof(Name), L"x:\\x%s", Path);
        Found = SHGetFileInfoW(Name, 0, &Info, sizeof(Info), SHGFI_ICONLOCATION | SHGFI_USEFILEATTRIBUTES) != 0;
    }
    else if (m_Link->GetPath(Name, _countof(Name), NULL, 0) == S_OK && Name[0])
    {
        if (!_wcsicmp(PathFindExtensionW(Name), L".exe"))
        {
            StringCchCopyW(Path, MAX_PATH, Name);
            return;
        }
        Found = SHGetFileInfoW(Name, 0, &Info, sizeof(Info), SHGFI_ICONLOCATION) != 0;
    }
    else
    {
        Found = m_Link->GetIDList(&Item) == S_OK && Item &&
                SHGetFileInfoW(reinterpret_cast<PCWSTR>(Item.m_pData), 0, &Info, sizeof(Info), SHGFI_ICONLOCATION | SHGFI_PIDL);
    }
    StringCchCopyW(Path, MAX_PATH, Found ? Info.szDisplayName : L"");
    *Index = Found ? Info.iIcon : 0;
}

void CLinkPage::ChooseIcon()
{
    WCHAR Path[MAX_PATH] = L"", File[MAX_PATH];
    HICON Icon = NULL;
    int Index = 0;

    FindIcon(Path, &Index);
    if (!PickIconDlg(m_Page, Path, _countof(Path), &Index))
        return;
    m_Link->SetIconLocation(Path, Index);
    if (ExpandPath(Path, File) && ExtractIconExW(File, Index, &Icon, NULL, 1) && Icon)
        ShowIcon(Icon);
    Changed();
}

void CLinkPage::ChooseRunAs()
{
    const INT_PTR Answer = DialogBoxParamW(shell32_hInstance, MAKEINTRESOURCEW(IDD_SHORTCUT_EXTENDED_PROPERTIES), m_Page,
                                           AdvancedDialogProc, m_RunAs);

    if (Answer < 0 || Answer == m_RunAs)
        return;
    m_RunAs = (BOOL)Answer;
    Changed();
}

void CLinkPage::OnCommand(int Control, UINT Code)
{
    switch (Control)
    {
        case IDC_SHORTCUT_FIND:
            OpenTargetFolder();
            break;
        case IDC_SHORTCUT_CHANGE_ICON:
            ChooseIcon();
            break;
        case IDC_SHORTCUT_ADVANCED:
            ChooseRunAs();
            break;
        default:
            if (!m_Filling && (Code == EN_CHANGE || Code == CBN_SELCHANGE))
                Changed();
            break;
    }
}

BOOL CLinkPage::Refuse(PCWSTR Text, PCWSTR Name, int Control)
{
    ShellMessageBoxW(shell32_hInstance, m_Page, Text, ProblemTitle, MB_OK | MB_ICONWARNING, Name);
    if (Control)
        SetFocus(GetDlgItem(m_Page, Control));
    return FALSE;
}

/* A folder that cannot be looked at without a wait or a disk is taken as it is */
BOOL CLinkPage::ReadFolder(PWSTR Folder)
{
    GetDlgItemTextW(m_Page, IDC_SHORTCUT_START_IN_EDIT, Folder, MAX_PATH);
    PathRemoveBlanksW(Folder);
    PathUnquoteSpacesW(Folder);
    if (!Folder[0] || wcschr(Folder, L'%') || PathIsUNCW(Folder) || IsOnRemovableDrive(Folder) || PathIsDirectoryW(Folder))
        return TRUE;
    return Refuse(BadFolderText, Folder, IDC_SHORTCUT_START_IN_EDIT);
}

/* A name without a folder is looked up like that of a program. A path with variables is only checked */
BOOL CLinkPage::ReadTarget(PCWSTR Folder, PWSTR Path, PWSTR Arguments)
{
    const UINT Lookup = PRF_TRYPROGRAMEXTENSIONS | PRF_DONTFINDLNK;
    LPCWSTR Folders[] = { Folder, NULL };
    WCHAR Text[MAX_PATH], File[MAX_PATH];

    GetDlgItemTextW(m_Page, IDC_SHORTCUT_TARGET_TEXT, Path, MAX_PATH);
    SplitCommand(Path, Arguments);
    if (!Path[0])
        return Refuse(BadTargetText, Path, IDC_SHORTCUT_TARGET_TEXT);
    if (!_wcsicmp(PathFindExtensionW(Path), L".lnk"))
        return Refuse(LinkTargetText, Path, IDC_SHORTCUT_TARGET_TEXT);
    if (!ExpandPath(Path, File))
        return Refuse(BadTargetText, Path, IDC_SHORTCUT_TARGET_TEXT);
    if (!PathIsRootW(File) || !IsOnRemovableDrive(File))
    {
        const BOOL HasVariables = wcscmp(Path, File) != 0;

        if (!PathResolveW(File, Folder[0] ? Folders : NULL, Lookup))
            return Refuse(BadTargetText, Path, IDC_SHORTCUT_TARGET_TEXT);
        if (!HasVariables)
            StringCchCopyW(Path, MAX_PATH, File);
    }

    JoinCommand(Path, Arguments, Text);
    m_Filling = TRUE;
    SetDlgItemTextW(m_Page, IDC_SHORTCUT_TARGET_TEXT, Text);
    m_Filling = FALSE;
    return TRUE;
}

/* The fields are checked even when nothing was changed, but only a change is written */
BOOL CLinkPage::Apply()
{
    const BOOL HasPath = IsWindowEnabled(GetDlgItem(m_Page, IDC_SHORTCUT_TARGET_TEXT));
    WCHAR Folder[MAX_PATH] = L"", Path[MAX_PATH], Arguments[MAX_PATH], Comment[MAX_PATH] = L"";
    DWORD Flags = 0;

    if (HasPath && (!ReadFolder(Folder) || !ReadTarget(Folder, Path, Arguments)))
        return FALSE;
    if (!m_Changed)
        return TRUE;

    if (HasPath)
    {
        m_Link->SetPath(Path);
        m_Link->SetArguments(Arguments);
        m_Link->SetWorkingDirectory(Folder);
    }
    GetDlgItemTextW(m_Page, IDC_SHORTCUT_COMMENT_EDIT, Comment, _countof(Comment));
    if (wcscmp(Comment, m_Comment) != 0)
    {
        m_Link->SetDescription(Comment);
        StringCchCopyW(m_Comment, _countof(m_Comment), Comment);
    }
    m_Link->SetHotkey((WORD)SendDlgItemMessageW(m_Page, IDC_SHORTCUT_KEY_HOTKEY, HKM_GETHOTKEY, 0, 0));
    const LRESULT Item = SendDlgItemMessageW(m_Page, IDC_SHORTCUT_RUN_COMBO, CB_GETCURSEL, 0, 0);
    if (Item != CB_ERR)
        m_Link->SetShowCmd((int)SendDlgItemMessageW(m_Page, IDC_SHORTCUT_RUN_COMBO, CB_GETITEMDATA, Item, 0));
    m_Data->GetFlags(&Flags);
    m_Data->SetFlags(m_RunAs ? Flags | SLDF_RUNAS_USER : Flags & ~SLDF_RUNAS_USER);

    /* TODO: offer to save with the rights of an administrator when access is denied */
    if (FAILED(m_File->Save(m_LinkPath, TRUE)))
        return Refuse(NotSavedText, PathFindFileNameW(m_LinkPath), 0);
    m_Changed = FALSE;
    return TRUE;
}

INT_PTR CALLBACK CLinkPage::DialogProc(HWND Page, UINT Message, WPARAM wParam, LPARAM lParam)
{
    CLinkPage *This = (CLinkPage *)GetWindowLongPtrW(Page, DWLP_USER);

    if (Message == WM_INITDIALOG)
    {
        This = (CLinkPage *)((const PROPSHEETPAGEW *)lParam)->lParam;
        SetWindowLongPtrW(Page, DWLP_USER, (LONG_PTR)This);
        This->Open(Page);
        return TRUE;
    }
    if (!This)
        return FALSE;
    if (Message == WM_COMMAND)
    {
        This->OnCommand(LOWORD(wParam), HIWORD(wParam));
    }
    else if (Message == WM_NOTIFY && ((const NMHDR *)lParam)->code == PSN_APPLY)
    {
        SetWindowLongPtrW(Page, DWLP_MSGRESULT, This->Apply() ? PSNRET_NOERROR : PSNRET_INVALID_NOCHANGEPAGE);
        return TRUE;
    }
    return FALSE;
}

static BOOL IsLinkFile(PCWSTR Path)
{
    WCHAR Text[40];
    DWORD Size = sizeof(Text);
    CLSID ClassId;
    HKEY Key;

    if (FAILED(HCR_GetProgIdKeyOfExtension(PathFindExtensionW(Path), &Key, FALSE)))
        return FALSE;
    const LSTATUS Error = RegGetValueW(Key, L"CLSID", NULL, RRF_RT_REG_SZ, NULL, Text, &Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS && SUCCEEDED(CLSIDFromString(Text, &ClassId)) && IsEqualCLSID(ClassId, CLSID_ShellLink);
}

HRESULT SHELL32_AddShellLinkPropPage(PCWSTR LinkPath, LPFNADDPROPSHEETPAGE AddPage, LPARAM lParam)
{
    if (!IsLinkFile(LinkPath))
        return S_FALSE;

    CLinkPage *Page = new CLinkPage;
    if (!Page)
        return E_OUTOFMEMORY;
    HRESULT hr = Page->Load(LinkPath);
    if (FAILED(hr))
    {
        Page->Release();
        return hr;
    }
    HPROPSHEETPAGE Sheet = SH_CreatePropertySheetPageEx(IDD_SHORTCUT_PROPERTIES, CLinkPage::DialogProc, (LPARAM)Page, NULL,
                                                        &PropSheetPageLifetimeCallback<CLinkPage>);
    if (!Sheet)
        Page->Release();
    return AddPropSheetPage(Sheet, AddPage, lParam);
}
