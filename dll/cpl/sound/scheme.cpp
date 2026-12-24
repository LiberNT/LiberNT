/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Page with the sounds of programs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sound.h"

#define SCHEMES_KEY L"AppEvents\\Schemes"
#define NAMES_KEY L"AppEvents\\Schemes\\Names"
#define APPS_KEY L"AppEvents\\Schemes\\Apps"
#define LABELS_KEY L"AppEvents\\EventLabels"
#define NO_SOUNDS L".None"
#define CURRENT L".Current"
#define STARTUP_KEY L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\LogonUI\\BootAnimation"
#define STARTUP_VALUE L"DisableStartupSound"
#define STARTUP_CHOICE_KEY L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\EditionOverrides"
#define STARTUP_CHOICE_VALUE L"UserSetting_DisableStartupSound"

typedef struct _SCHEME
{
    std::wstring Key;
    std::wstring Name;
} SCHEME;

typedef struct _EVENT
{
    /* Application and event, as a path below the key of the applications */
    std::wstring Key;
    std::wstring Sound;
} EVENT;

typedef struct _SCHEMES
{
    std::vector<SCHEME> Schemes;
    std::vector<EVENT> Events;
    std::vector<std::wstring> Files;
    std::wstring Selected;
    BOOL Modified;
} SCHEMES;

static
std::wstring
ReadString(
    _In_ const std::wstring &Key,
    _In_opt_ LPCWSTR Name)
{
    WCHAR Text[MAX_PATH];
    DWORD Size = sizeof(Text);

    /* The paths keep their variables */
    if (RegGetValueW(HKEY_CURRENT_USER, Key.c_str(), Name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, Text, &Size) != ERROR_SUCCESS)
        return std::wstring();
    return Text;
}

static
BOOL
WriteString(
    _In_ const std::wstring &Key,
    _In_ DWORD Type,
    _In_ const std::wstring &Text)
{
    return RegSetKeyValueW(HKEY_CURRENT_USER, Key.c_str(), NULL, Type, Text.c_str(), static_cast<DWORD>((Text.length() + 1) * sizeof(WCHAR))) == ERROR_SUCCESS;
}

static
std::vector<std::wstring>
Subkeys(
    _In_ const std::wstring &Path)
{
    std::vector<std::wstring> Names;
    WCHAR Name[256];
    DWORD i, Length = ARRAYSIZE(Name);
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, Path.c_str(), 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return Names;
    for (i = 0; RegEnumKeyExW(Key, i, Name, &Length, NULL, NULL, NULL, NULL) == ERROR_SUCCESS; i++, Length = ARRAYSIZE(Name))
        Names.push_back(Name);
    RegCloseKey(Key);
    return Names;
}

/* A name in the language of the user, or the one in the registry, or the name of the key */
static
std::wstring
DisplayName(
    _In_ const std::wstring &Key,
    _In_ const std::wstring &Fallback)
{
    const std::wstring Source = ReadString(Key, L"DispFileName"), Plain = ReadString(Key, NULL);
    WCHAR Text[256];

    if (!Source.empty() && SUCCEEDED(SHLoadIndirectString(Source.c_str(), Text, ARRAYSIZE(Text), NULL)))
        return Text;
    if (!Plain.empty() && Plain[0] == L'@' && SUCCEEDED(SHLoadIndirectString(Plain.c_str(), Text, ARRAYSIZE(Text), NULL)))
        return Text;
    return Plain.empty() ? Fallback : Plain;
}

static
std::wstring
Expand(
    _In_ const std::wstring &Path)
{
    WCHAR Text[MAX_PATH];
    const DWORD Length = ExpandEnvironmentStringsW(Path.c_str(), Text, ARRAYSIZE(Text));

    return Length != 0 && Length <= ARRAYSIZE(Text) ? std::wstring(Text) : Path;
}

static
std::wstring
SoundName(
    _In_ const std::wstring &Path)
{
    const LPCWSTR Name = PathFindFileNameW(Path.c_str());

    return std::wstring(Name, static_cast<size_t>(PathFindExtensionW(Name) - Name));
}

static
int
SelectedEvent(
    _In_ HWND Dialog,
    _In_ const SCHEMES *Page)
{
    const HWND Tree = GetDlgItem(Dialog, IDC_EVENTS);
    TVITEMW Item;

    ZeroMemory(&Item, sizeof(Item));
    Item.mask = TVIF_PARAM;
    Item.hItem = TreeView_GetSelection(Tree);
    if (Item.hItem == NULL || !TreeView_GetItem(Tree, &Item) || Item.lParam < 0 || static_cast<size_t>(Item.lParam) >= Page->Events.size())
        return -1;
    return static_cast<int>(Item.lParam);
}

/* Shows the sound of the selected event; one that is not in the folder of Windows is added to the list */
static
void
ShowSound(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page)
{
    const HWND List = GetDlgItem(Dialog, IDC_SOUNDS);
    const int Event = SelectedEvent(Dialog, Page);
    const std::wstring Sound = Event >= 0 ? Expand(Page->Events[Event].Sound) : std::wstring();
    size_t i;

    for (i = 0; !Sound.empty() && i < Page->Files.size() && lstrcmpiW(Page->Files[i].c_str(), Sound.c_str()) != 0; i++)
        ;
    if (!Sound.empty() && i == Page->Files.size())
    {
        Page->Files.push_back(Sound);
        ComboBox_AddString(List, SoundName(Sound).c_str());
    }
    ComboBox_SetCurSel(List, Event < 0 ? -1 : Sound.empty() ? 0 : static_cast<int>(i) + 1);
    EnableWindow(List, Event >= 0);
    EnableWindow(GetDlgItem(Dialog, IDC_BROWSE), Event >= 0);
    EnableWindow(GetDlgItem(Dialog, IDC_TEST), !Sound.empty());
}

static
void
FillSchemes(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page)
{
    const HWND List = GetDlgItem(Dialog, IDC_SCHEMES);
    int Selected = -1;
    size_t i;

    Page->Schemes.clear();
    Page->Schemes.push_back({ NO_SOUNDS, LoadText(IDS_NO_SCHEME) });
    for (const std::wstring &Key : Subkeys(NAMES_KEY))
    {
        if (lstrcmpiW(Key.c_str(), NO_SOUNDS) != 0)
            Page->Schemes.push_back({ Key, DisplayName(std::wstring(NAMES_KEY L"\\") + Key, Key) });
    }
    ComboBox_ResetContent(List);
    for (i = 0; i < Page->Schemes.size(); i++)
    {
        const BOOL Own = lstrcmpiW(Page->Schemes[i].Key.c_str(), Page->Selected.c_str()) == 0;

        if (Own)
            Selected = static_cast<int>(i);
        ComboBox_AddString(List, (Own && Page->Modified ? Page->Schemes[i].Name + LoadText(IDS_MODIFIED) : Page->Schemes[i].Name).c_str());
    }
    ComboBox_SetCurSel(List, Selected);
    EnableWindow(GetDlgItem(Dialog, IDC_DELETE_SCHEME), Selected >= 0 && Page->Schemes[Selected].Key[0] != L'.');
}

static
void
AddFiles(
    _Inout_ SCHEMES *Page,
    _In_ const std::wstring &Folder)
{
    WIN32_FIND_DATAW Found;
    const HANDLE Find = FindFirstFileW((Folder + L"\\*.wav").c_str(), &Found);

    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!(Found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            Page->Files.push_back(Folder + L"\\" + Found.cFileName);
    } while (FindNextFileW(Find, &Found));
    FindClose(Find);
}

static
void
FillEvents(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page)
{
    const HWND Tree = GetDlgItem(Dialog, IDC_EVENTS), List = GetDlgItem(Dialog, IDC_SOUNDS);
    const int IconSize = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(Dialog));
    const HIMAGELIST Images = ImageList_Create(IconSize, IconSize, ILC_COLOR32, 3, 0);
    LPCWSTR Glyphs[] = { L"window_16_regular", L"speaker_0_16_regular", L"speaker_2_16_regular" };
    TVINSERTSTRUCTW Insert;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Glyphs) && Images != NULL; i++)
    {
        const HICON Icon = ShellFrame::CreateGlyphIcon(Glyphs[i], IconSize, GetSysColor(i == 1 ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));

        ImageList_AddIcon(Images, Icon);
        DestroyIcon(Icon);
    }
    TreeView_SetImageList(Tree, Images, TVSIL_NORMAL);

    ZeroMemory(&Insert, sizeof(Insert));
    Insert.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_STATE;
    Insert.hInsertAfter = TVI_SORT;
    for (const std::wstring &App : Subkeys(APPS_KEY))
    {
        std::wstring Text = DisplayName(std::wstring(APPS_KEY L"\\") + App, App);
        HTREEITEM Parent;

        Insert.hParent = TVI_ROOT;
        Insert.item.pszText = &Text[0];
        Insert.item.lParam = -1;
        Insert.item.iImage = 0;
        Insert.item.iSelectedImage = 0;
        Insert.item.state = TVIS_EXPANDED;
        Insert.item.stateMask = TVIS_EXPANDED;
        Parent = TreeView_InsertItem(Tree, &Insert);
        for (const std::wstring &Event : Subkeys(std::wstring(APPS_KEY L"\\") + App))
        {
            DWORD Hidden = 0, Size = sizeof(Hidden);

            if (RegGetValueW(HKEY_CURRENT_USER, (std::wstring(LABELS_KEY L"\\") + Event).c_str(), L"ExcludeFromCPL", RRF_RT_REG_DWORD, NULL, &Hidden, &Size) == ERROR_SUCCESS && Hidden != 0)
                continue;
            Page->Events.push_back({ App + L"\\" + Event, ReadString(std::wstring(APPS_KEY L"\\") + App + L"\\" + Event + L"\\" CURRENT, NULL) });
            Text = DisplayName(std::wstring(LABELS_KEY L"\\") + Event, Event);
            Insert.hParent = Parent;
            Insert.item.pszText = &Text[0];
            Insert.item.lParam = static_cast<LPARAM>(Page->Events.size() - 1);
            Insert.item.iImage = Page->Events.back().Sound.empty() ? 1 : 2;
            Insert.item.iSelectedImage = Insert.item.iImage;
            TreeView_InsertItem(Tree, &Insert);
        }
        TreeView_Expand(Tree, Parent, TVE_EXPAND);
    }
    AddFiles(Page, Expand(L"%SystemRoot%\\Media"));
    ComboBox_AddString(List, LoadText(IDS_NO_SOUND).c_str());
    for (const std::wstring &File : Page->Files)
        ComboBox_AddString(List, SoundName(File).c_str());
}

static
void
UpdateIcons(
    _In_ HWND Tree,
    _In_ const SCHEMES *Page)
{
    HTREEITEM App, Event;
    TVITEMW Item;

    ZeroMemory(&Item, sizeof(Item));
    for (App = TreeView_GetRoot(Tree); App != NULL; App = TreeView_GetNextSibling(Tree, App))
    {
        for (Event = TreeView_GetChild(Tree, App); Event != NULL; Event = TreeView_GetNextSibling(Tree, Event))
        {
            Item.hItem = Event;
            Item.mask = TVIF_PARAM;
            if (!TreeView_GetItem(Tree, &Item) || Item.lParam < 0 || static_cast<size_t>(Item.lParam) >= Page->Events.size())
                continue;
            Item.mask = TVIF_IMAGE | TVIF_SELECTEDIMAGE;
            Item.iImage = Page->Events[Item.lParam].Sound.empty() ? 1 : 2;
            Item.iSelectedImage = Item.iImage;
            TreeView_SetItem(Tree, &Item);
        }
    }
}

static
void
Changed(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page,
    _In_ BOOL Modified)
{
    Page->Modified = Modified;
    FillSchemes(Dialog, Page);
    UpdateIcons(GetDlgItem(Dialog, IDC_EVENTS), Page);
    ShowSound(Dialog, Page);
    PropSheet_Changed(GetParent(Dialog), Dialog);
}

static
void
SetSound(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page,
    _In_ const std::wstring &Sound)
{
    const int Event = SelectedEvent(Dialog, Page);

    if (Event < 0 || Page->Events[Event].Sound == Sound)
        return;
    Page->Events[Event].Sound = Sound;
    Changed(Dialog, Page, TRUE);
}

static
void
Browse(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page)
{
    const std::wstring Title = LoadText(IDS_BROWSE_TITLE), Folder = Expand(L"%SystemRoot%\\Media");
    std::wstring Filter = LoadText(IDS_WAVE_FILTER);
    WCHAR Path[MAX_PATH] = L"";
    OPENFILENAMEW Open;

    for (WCHAR &Character : Filter)
        Character = Character == L'|' ? L'\0' : Character;
    ZeroMemory(&Open, sizeof(Open));
    Open.lStructSize = sizeof(Open);
    Open.hwndOwner = GetParent(Dialog);
    Open.lpstrFilter = Filter.c_str();
    Open.lpstrFile = Path;
    Open.nMaxFile = ARRAYSIZE(Path);
    Open.lpstrInitialDir = Folder.c_str();
    Open.lpstrTitle = Title.c_str();
    Open.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER;
    if (GetOpenFileNameW(&Open))
        SetSound(Dialog, Page, Path);
}

static
INT_PTR
CALLBACK
NameDialog(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    std::wstring *Name = reinterpret_cast<std::wstring *>(GetWindowLongPtrW(Dialog, DWLP_USER));
    WCHAR Text[128];

    if (Message == WM_INITDIALOG)
    {
        SetWindowLongPtrW(Dialog, DWLP_USER, Data);
        Edit_LimitText(GetDlgItem(Dialog, IDC_SCHEME_NAME), ARRAYSIZE(Text) - 1);
        SetDlgItemTextW(Dialog, IDC_SCHEME_NAME, reinterpret_cast<const std::wstring *>(Data)->c_str());
        return TRUE;
    }
    if (Message != WM_COMMAND)
        return FALSE;
    switch (LOWORD(Parameter))
    {
        case IDC_SCHEME_NAME:
            EnableWindow(GetDlgItem(Dialog, IDOK), GetWindowTextLengthW(GetDlgItem(Dialog, IDC_SCHEME_NAME)) != 0);
            return TRUE;

        case IDOK:
            GetDlgItemTextW(Dialog, IDC_SCHEME_NAME, Text, ARRAYSIZE(Text));
            *Name = Text;
            __fallthrough;

        case IDCANCEL:
            EndDialog(Dialog, LOWORD(Parameter));
            return TRUE;
    }
    return FALSE;
}

/* The key of a scheme is its name without the characters that mean something in a path; a point would make it one of the system's */
static
std::wstring
KeyOfName(
    _In_ const std::wstring &Name)
{
    std::wstring Key;

    for (const WCHAR Character : Name)
    {
        if (IsCharAlphaNumericW(Character))
            Key += Character;
    }
    return Key.empty() ? L"Scheme" : Key;
}

static
void
SaveScheme(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page)
{
    std::wstring Name, Key;

    if (DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_SAVE_SCHEME), GetParent(Dialog), NameDialog, reinterpret_cast<LPARAM>(&Name)) != IDOK || Name.empty())
        return;
    Key = KeyOfName(Name);
    if (!ReadString(std::wstring(NAMES_KEY L"\\") + Key, NULL).empty() &&
        MessageBoxW(Dialog, LoadText(IDS_REPLACE_SCHEME).c_str(), LoadText(IDS_NAME).c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES)
    {
        return;
    }
    for (const EVENT &Event : Page->Events)
        WriteString(std::wstring(APPS_KEY L"\\") + Event.Key + L"\\" + Key, REG_EXPAND_SZ, Event.Sound);
    WriteString(std::wstring(NAMES_KEY L"\\") + Key, REG_SZ, Name);
    Page->Selected = Key;
    Changed(Dialog, Page, FALSE);
}

static
void
DeleteScheme(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page)
{
    const int Index = ComboBox_GetCurSel(GetDlgItem(Dialog, IDC_SCHEMES));
    std::wstring Key;

    if (Index < 0 || Page->Schemes[Index].Key[0] == L'.' ||
        MessageBoxW(Dialog, LoadText(IDS_DELETE_SCHEME).c_str(), LoadText(IDS_NAME).c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES)
    {
        return;
    }
    Key = Page->Schemes[Index].Key;
    for (const EVENT &Event : Page->Events)
        RegDeleteTreeW(HKEY_CURRENT_USER, (std::wstring(APPS_KEY L"\\") + Event.Key + L"\\" + Key).c_str());
    RegDeleteTreeW(HKEY_CURRENT_USER, (std::wstring(NAMES_KEY L"\\") + Key).c_str());
    Page->Selected.clear();
    Changed(Dialog, Page, FALSE);
}

static
void
LoadScheme(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page)
{
    const int Index = ComboBox_GetCurSel(GetDlgItem(Dialog, IDC_SCHEMES));

    if (Index < 0)
        return;
    Page->Selected = Page->Schemes[Index].Key;
    for (EVENT &Event : Page->Events)
        Event.Sound = Page->Selected == NO_SOUNDS ? std::wstring() : ReadString(std::wstring(APPS_KEY L"\\") + Event.Key + L"\\" + Page->Selected, NULL);
    Changed(Dialog, Page, FALSE);
}

static
BOOL
IsStartupSoundOn(void)
{
    DWORD Off = 0, Size = sizeof(Off);

    return RegGetValueW(HKEY_LOCAL_MACHINE, STARTUP_CHOICE_KEY, STARTUP_CHOICE_VALUE, RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, &Off, &Size) != ERROR_SUCCESS || Off == 0;
}

static
HRESULT
SetStartupSound(
    _In_ BOOL On)
{
    static const struct
    {
        LPCWSTR Key;
        LPCWSTR Value;
    } Places[] = { { STARTUP_CHOICE_KEY, STARTUP_CHOICE_VALUE }, { STARTUP_KEY, STARTUP_VALUE } };
    const DWORD Off = !On;

    if (On == IsStartupSoundOn())
        return S_OK;
    for (const auto &Place : Places)
    {
        HKEY Key;
        LONG Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Place.Key, 0, NULL, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, NULL, &Key, NULL);

        if (Error != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Error);
        Error = RegSetValueExW(Key, Place.Value, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&Off), sizeof(Off));
        RegCloseKey(Key);
        if (Error != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Error);
    }
    return S_OK;
}

static
void
Command(
    _In_ HWND Dialog,
    _Inout_ SCHEMES *Page,
    _In_ UINT Id,
    _In_ UINT Code)
{
    const int Event = SelectedEvent(Dialog, Page), Sound = ComboBox_GetCurSel(GetDlgItem(Dialog, IDC_SOUNDS));

    switch (Id)
    {
        case IDC_SCHEMES:
            if (Code == CBN_SELCHANGE)
                LoadScheme(Dialog, Page);
            break;

        case IDC_SAVE_SCHEME:
            SaveScheme(Dialog, Page);
            break;

        case IDC_DELETE_SCHEME:
            DeleteScheme(Dialog, Page);
            break;

        case IDC_SOUNDS:
            if (Code == CBN_SELCHANGE && Sound >= 0 && static_cast<size_t>(Sound) <= Page->Files.size())
                SetSound(Dialog, Page, Sound == 0 ? std::wstring() : Page->Files[Sound - 1]);
            break;

        case IDC_TEST:
            if (Event >= 0 && !PlaySoundW(Expand(Page->Events[Event].Sound).c_str(), NULL, SND_FILENAME | SND_ASYNC | SND_NODEFAULT))
                MessageBoxW(Dialog, LoadText(IDS_CANNOT_PLAY).c_str(), LoadText(IDS_NAME).c_str(), MB_OK | MB_ICONERROR);
            break;

        case IDC_BROWSE:
            Browse(Dialog, Page);
            break;

        case IDC_STARTUP_SOUND:
            PropSheet_Changed(GetParent(Dialog), Dialog);
            break;
    }
}

INT_PTR
CALLBACK
SchemePage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    SCHEMES *Page = reinterpret_cast<SCHEMES *>(GetWindowLongPtrW(Dialog, DWLP_USER));
    const NMHDR *Notification = reinterpret_cast<const NMHDR *>(Data);

    if (Message == WM_INITDIALOG)
    {
        Page = new SCHEMES();
        Page->Modified = FALSE;
        Page->Selected = ReadString(SCHEMES_KEY, NULL);
        SetWindowLongPtrW(Dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(Page));
        FillEvents(Dialog, Page);
        for (const EVENT &Event : Page->Events)
        {
            const std::wstring Own = Page->Selected == NO_SOUNDS ? std::wstring() : ReadString(std::wstring(APPS_KEY L"\\") + Event.Key + L"\\" + Page->Selected, NULL);

            Page->Modified |= lstrcmpiW(Expand(Own).c_str(), Expand(Event.Sound).c_str()) != 0;
        }
        FillSchemes(Dialog, Page);
        ShowSound(Dialog, Page);
        CheckDlgButton(Dialog, IDC_STARTUP_SOUND, IsStartupSoundOn() ? BST_CHECKED : BST_UNCHECKED);
        return TRUE;
    }
    if (Page == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_COMMAND:
            Command(Dialog, Page, LOWORD(Parameter), HIWORD(Parameter));
            return TRUE;

        case WM_NOTIFY:
            if (Notification->idFrom == IDC_EVENTS && Notification->code == TVN_SELCHANGEDW)
                ShowSound(Dialog, Page);
            if (Notification->idFrom == IDC_EVENTS && Notification->code == NM_DBLCLK && SelectedEvent(Dialog, Page) >= 0 && IsWindowEnabled(GetDlgItem(Dialog, IDC_TEST)))
                Command(Dialog, Page, IDC_TEST, BN_CLICKED);
            if (Notification->code != PSN_APPLY)
                return FALSE;
            for (const EVENT &Event : Page->Events)
                WriteString(std::wstring(APPS_KEY L"\\") + Event.Key + L"\\" CURRENT, REG_EXPAND_SZ, Event.Sound);
            WriteString(SCHEMES_KEY, REG_SZ, Page->Selected);
            ReportFailure(Dialog, SetStartupSound(IsDlgButtonChecked(Dialog, IDC_STARTUP_SOUND) == BST_CHECKED));
            SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, PSNRET_NOERROR);
            return TRUE;

        case WM_DESTROY:
            PlaySoundW(NULL, NULL, 0);
            ImageList_Destroy(TreeView_SetImageList(GetDlgItem(Dialog, IDC_EVENTS), NULL, TVSIL_NORMAL));
            SetWindowLongPtrW(Dialog, DWLP_USER, 0);
            delete Page;
            return TRUE;
    }
    return FALSE;
}
