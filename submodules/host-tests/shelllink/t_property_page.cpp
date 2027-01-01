/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the shortcut page shows of a link, what it refuses, and what it writes into the file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelllinkworld.h"

#define HOST_PAGE ((HWND)0x100)
#define HOST_SHEET ((HWND)0x200)
#define HOST_ADVANCED ((HWND)0x300)
#define LINK_FILE L"C:\\links\\page.lnk"

/* A dialog without windows: a control has a text and a state, and tells the page when the text changes */
struct HOST_CONTROL
{
    int Id;
    WCHAR Text[0x800];
    BOOL Enabled;
    DWORD Limit;
    LRESULT Value;
};
static HOST_CONTROL HostControls[] =
{
    { IDC_SHORTCUT_ICON }, { IDC_SHORTCUT_TEXT }, { IDC_SHORTCUT_TYPE_EDIT }, { IDC_SHORTCUT_LOCATION_EDIT },
    { IDC_SHORTCUT_TARGET_TEXT }, { IDC_SHORTCUT_START_IN_EDIT }, { IDC_SHORTCUT_KEY_HOTKEY }, { IDC_SHORTCUT_RUN_COMBO },
    { IDC_SHORTCUT_COMMENT_EDIT }, { IDC_SHORTCUT_FIND }, { IDC_SHORTCUT_CHANGE_ICON }, { IDC_SHORTCUT_ADVANCED },
};
static DLGPROC HostProc;
static PROPSHEETPAGEW HostSheetPage;
static LONG_PTR HostPageData, HostPageResult;
static LRESULT HostRunItems[3];
static UINT HostRunCount, HostChanges, HostRefusals, HostPicks;
static INT_PTR HostAdvancedAnswer = -1;
static LPARAM HostAdvancedState;
static WCHAR HostPickedFrom[MAX_PATH];
static PCWSTR HostPicked;
static BOOL HostNotLink, HostNoSheet;

static HOST_CONTROL HostRunAs;
static INT_PTR HostAdvancedResult;

static HOST_CONTROL *HostControl(int Id)
{
    for (UINT i = 0; i < _countof(HostControls); i++)
    {
        if (HostControls[i].Id == Id)
            return &HostControls[i];
    }
    HOST_CHECK_MSG(FALSE, "no control %d", Id);
    return HostControls;
}

static void HostNotify(int Id, UINT Code) { HostProc(HOST_PAGE, WM_COMMAND, MAKEWPARAM(Id, Code), 0); }

extern "C"
{
HINSTANCE shell32_hInstance = (HINSTANCE)0x10000;
HWND WINAPI GetDlgItem(HWND Window, int Id) { return (HWND)(Window == HOST_ADVANCED ? &HostRunAs : HostControl(Id)); }
HWND WINAPI GetParent(HWND Window) { return HOST_SHEET; }
BOOL WINAPI SetWindowTextW(HWND Window, LPCWSTR Text)
{
    HOST_CONTROL *Control = (HOST_CONTROL *)Window;

    StringCchCopyW(Control->Text, _countof(Control->Text), Text);
    HostNotify(Control->Id, EN_CHANGE);
    return TRUE;
}
int WINAPI GetWindowTextW(HWND Window, LPWSTR Text, int Count)
{
    StringCchCopyW(Text, Count, ((HOST_CONTROL *)Window)->Text);
    return (int)wcslen(Text);
}
BOOL WINAPI SetDlgItemTextW(HWND Window, int Id, LPCWSTR Text) { return SetWindowTextW(GetDlgItem(Window, Id), Text); }
UINT WINAPI GetDlgItemTextW(HWND Window, int Id, LPWSTR Text, int Count) { return GetWindowTextW(GetDlgItem(Window, Id), Text, Count); }
HWND WINAPI SetFocus(HWND Window) { return NULL; }
BOOL WINAPI EnableWindow(HWND Window, BOOL Enable) { ((HOST_CONTROL *)Window)->Enabled = Enable; return TRUE; }
BOOL WINAPI IsWindowEnabled(HWND Window) { return ((HOST_CONTROL *)Window)->Enabled; }
LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    HOST_CONTROL *Control = (HOST_CONTROL *)Window;

    if (Window == HOST_SHEET)
    {
        HOST_CHECK(Message == PSM_CHANGED && (HWND)First == HOST_PAGE);
        HostChanges++;
        return 0;
    }
    switch (Message)
    {
        case EM_LIMITTEXT: Control->Limit = (DWORD)First; break;
        case HKM_SETHOTKEY: case CB_SETCURSEL: case BM_SETCHECK: Control->Value = First; break;
        case HKM_GETHOTKEY: case CB_GETCURSEL: case BM_GETCHECK: return Control->Value;
        case CB_RESETCONTENT: HostRunCount = 0; break;
        case CB_ADDSTRING: return HostRunCount++;
        case CB_SETITEMDATA: HostRunItems[First] = Second; break;
        case CB_GETITEMDATA: return HostRunItems[First];
        case STM_SETICON: Control->Value = First; break;
    }
    return 0;
}
LRESULT WINAPI SendDlgItemMessageW(HWND Window, int Id, UINT Message, WPARAM First, LPARAM Second)
{
    return SendMessageW(GetDlgItem(Window, Id), Message, First, Second);
}
BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM First, LPARAM Second) { return TRUE; }
LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, int Index) { return Index == DWLP_USER ? HostPageData : 0; }
LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, int Index, LONG_PTR Value)
{
    (Index == DWLP_USER ? HostPageData : HostPageResult) = Value;
    return 0;
}
SHORT WINAPI GetKeyState(int Key) { return 0; }
int WINAPI LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Text, int Count) { wcscpy(Text, L"run"); return 3; }
/* The box is ticked or not as the test wants it, and the dialog left with OK, or with Cancel without an answer */
INT_PTR WINAPI DialogBoxParamW(HINSTANCE Module, LPCWSTR Template, HWND Parent, DLGPROC Proc, LPARAM Parameter)
{
    HOST_CHECK(Template == MAKEINTRESOURCEW(IDD_SHORTCUT_EXTENDED_PROPERTIES));
    HostRunAs.Value = 0;
    HostAdvancedResult = -2;
    Proc(HOST_ADVANCED, WM_INITDIALOG, 0, Parameter);
    HostAdvancedState = HostRunAs.Value;
    for (UINT i = 0; i < 3 && (HostRunAs.Value != (HostAdvancedAnswer == 1) || !i); i++)
        Proc(HOST_ADVANCED, WM_COMMAND, IDC_SHORTEX_RUN_DIFFERENT, 0);
    HOST_CHECK(HostRunAs.Value == (HostAdvancedAnswer == 1));
    Proc(HOST_ADVANCED, WM_COMMAND, HostAdvancedAnswer < 0 ? IDCANCEL : IDOK, 0);
    HOST_CHECK(HostAdvancedResult == HostAdvancedAnswer);
    return HostAdvancedResult;
}
BOOL WINAPI EndDialog(HWND Window, INT_PTR Result) { HostAdvancedResult = Result; return TRUE; }
int WINAPIV ShellMessageBoxW(HINSTANCE Module, HWND Window, LPCWSTR Text, LPCWSTR Title, UINT Type, ...)
{
    return MessageBoxW(Window, Text, Title, Type);
}
HRESULT WINAPI SHAutoComplete(HWND Window, DWORD Flags) { return S_OK; }
BOOL WINAPI PathFileExistsAndAttributesW(LPCWSTR Path, DWORD *Attributes)
{
    *Attributes = GetFileAttributesW(Path);
    return *Attributes != INVALID_FILE_ATTRIBUTES;
}
LPWSTR WINAPI PathGetArgsW(LPCWSTR Path)
{
    BOOL Quoted = FALSE;

    for (; *Path && (*Path != L' ' || Quoted); Path++)
        Quoted ^= *Path == L'"';
    return (LPWSTR)(*Path ? Path + 1 : Path);
}
void WINAPI PathRemoveArgsW(LPWSTR Path)
{
    PWSTR Rest = PathGetArgsW(Path);

    if (*Rest || (Rest > Path && Rest[-1] == L' '))
        Rest[-1] = 0;
}
BOOL WINAPI StrTrimW(LPWSTR Text, LPCWSTR Any)
{
    size_t Length = wcslen(Text), Start = 0;

    while (Length && wcschr(Any, Text[Length - 1]))
        Text[--Length] = 0;
    while (Text[Start] && wcschr(Any, Text[Start]))
        Start++;
    memmove(Text, Text + Start, (Length - Start + 1) * sizeof(WCHAR));
    return TRUE;
}
void WINAPI PathRemoveBlanksW(LPWSTR Path) { StrTrimW(Path, L" "); }
BOOL WINAPI PathQuoteSpacesW(LPWSTR Path)
{
    WCHAR Text[MAX_PATH];

    if (!wcschr(Path, L' ') || wcslen(Path) + 3 > MAX_PATH)
        return FALSE;
    _snwprintf(Text, _countof(Text), L"\"%s\"", Path);
    wcscpy(Path, Text);
    return TRUE;
}
BOOL WINAPI PathIsRootW(LPCWSTR Path) { return Path[0] && !wcscmp(Path + 1, L":\\"); }
HINSTANCE WINAPI FindExecutableW(LPCWSTR File, LPCWSTR Folder, LPWSTR Result) { wcscpy(Result, File); return (HINSTANCE)33; }
DWORD_PTR WINAPI SHGetFileInfoW(LPCWSTR Path, DWORD Attributes, SHFILEINFOW *Info, UINT Size, UINT Flags)
{
    memset(Info, 0, sizeof(*Info));
    if (Flags & SHGFI_ICON)
    {
        HostIcons++;
        Info->hIcon = (HICON)0x20;
    }
    if (Flags & SHGFI_DISPLAYNAME)
        wcscpy(Info->szDisplayName, L"page");
    if (Flags & SHGFI_ICONLOCATION)
    {
        wcscpy(Info->szDisplayName, L"C:\\type.dll");
        Info->iIcon = 3;
    }
    if (Flags & SHGFI_TYPENAME)
        wcscpy(Info->szTypeName, Attributes & FILE_ATTRIBUTE_DIRECTORY ? L"File folder" :
                                 !wcscmp(PathFindExtensionW(Path), L".exe") ? L"Application" : L"Text Document");
    return TRUE;
}
int WINAPI PickIconDlg(HWND Window, LPWSTR Path, UINT Count, int *Index)
{
    HostPicks++;
    wcscpy(HostPickedFrom, Path);
    if (!HostPicked)
        return FALSE;
    StringCchCopyW(Path, Count, HostPicked);
    *Index = 5;
    return TRUE;
}
UINT WINAPI ExtractIconExW(LPCWSTR File, int Index, HICON *Large, HICON *Small, UINT Count)
{
    HostIcons++;
    *Large = (HICON)0x30;
    return 1;
}
/* The arrow over a chosen icon needs a device, and there is none */
int WINAPI GetSystemMetrics(int Index) { return 32; }
DWORD WINAPI GetSysColor(int Index) { return 0; }
HANDLE WINAPI LoadImageW(HINSTANCE Module, LPCWSTR Name, UINT Type, int Width, int Height, UINT Flags) { HostIcons++; return (HANDLE)0x40; }
HIMAGELIST WINAPI ImageList_Create(int Width, int Height, UINT Flags, int Count, int Grow) { return NULL; }
BOOL WINAPI ImageList_Destroy(HIMAGELIST List) { return TRUE; }
BOOL HLM_GetIconW(int Id, LPWSTR Path, DWORD Count, int *Index) { return FALSE; }

HRESULT HCR_GetProgIdKeyOfExtension(PCWSTR Extension, PHKEY Key, BOOL Fallback)
{
    HOST_CHECK(!wcscmp(Extension, L".lnk"));
    *Key = (HKEY)1;
    return S_OK;
}
WINADVAPI LSTATUS WINAPI RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    wcscpy((PWSTR)Data, HostNotLink ? L"{00000000-0000-0000-C000-000000000046}" : L"{00021401-0000-0000-C000-000000000046}");
    return ERROR_SUCCESS;
}
WINADVAPI LSTATUS WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }
HRESULT WINAPI SHCoCreateInstance(LPCWSTR Text, const CLSID *ClassId, IUnknown *Outer, REFIID Interface, void **Object)
{
    HOST_CHECK(IsEqualCLSID(*ClassId, CLSID_ShellLink));
    return ShellObjectCreator<CShellLink>(Interface, Object);
}
HPROPSHEETPAGE SH_CreatePropertySheetPageEx(WORD Template, DLGPROC Proc, LPARAM Parameter, LPCWSTR Title, LPFNPSPCALLBACK Callback)
{
    HOST_CHECK(Template == IDD_SHORTCUT_PROPERTIES && !Title);
    if (HostNoSheet)
        return NULL;
    HostProc = Proc;
    HostSheetPage.lParam = Parameter;
    HostSheetPage.pfnCallback = Callback;
    Callback(NULL, PSPCB_CREATE, &HostSheetPage);
    return (HPROPSHEETPAGE)&HostSheetPage;
}
}

HRESULT SHGetNameAndFlagsW(LPCITEMIDLIST List, DWORD Flags, LPWSTR Text, UINT Count, DWORD *Attributes)
{
    StringCchCopyW(Text, Count, _ILIsDesktop(List) ? L"Desktop" : L"This PC");
    return S_OK;
}

static HRESULT AddPropSheetPage(HPROPSHEETPAGE Page, LPFNSVADDPROPSHEETPAGE Add, LPARAM Parameter)
{
    if (!Page)
        return E_FAIL;
    if (Add(Page, Parameter))
        return S_OK;
    HostSheetPage.pfnCallback(NULL, PSPCB_RELEASE, &HostSheetPage);
    return E_FAIL;
}

template<class T> UINT CALLBACK PropSheetPageLifetimeCallback(HWND Window, UINT Message, PROPSHEETPAGEW *Page)
{
    if (Message == PSPCB_RELEASE)
        ((T *)Page->lParam)->Release();
    return TRUE;
}

#include "dll/win32/shell32/dialogs/linkpage.cpp"

static const PROPERTYKEY ArgumentsKey =
    { { 0x436f2667, 0x14e2, 0x4feb, { 0xb3, 0x0a, 0x14, 0x6c, 0x53, 0xb5, 0xb6, 0x74 } }, 100 };
static BOOL CALLBACK HostAddPage(HPROPSHEETPAGE Page, LPARAM Parameter) { return Parameter == 7; }

/* The sheet with the page of LINK_FILE. A page that is gone has given everything back */
struct HOST_SHEET_OF_LINK
{
    UINT Icons = HostIcons;

    HOST_SHEET_OF_LINK()
    {
        for (UINT i = 0; i < _countof(HostControls); i++)
        {
            const int Id = HostControls[i].Id;

            memset(&HostControls[i], 0, sizeof(HostControls[i]));
            HostControls[i].Id = Id;
            HostControls[i].Enabled = TRUE;
        }
        HostRunCount = HostChanges = HostMessages = HostNotifies = HostPicks = HostSelections = 0;
        HostPageData = 0;
        HostPageResult = -1;
        HOST_CHECK(SHELL32_AddShellLinkPropPage(LINK_FILE, HostAddPage, 7) == S_OK);
        HOST_CHECK(HostProc(HOST_PAGE, WM_INITDIALOG, 0, (LPARAM)&HostSheetPage) == TRUE);
        HOST_CHECK(!HostChanges);
    }
    ~HOST_SHEET_OF_LINK()
    {
        HostProc(HOST_PAGE, WM_DESTROY, 0, 0);
        HostSheetPage.pfnCallback(NULL, PSPCB_RELEASE, &HostSheetPage);
        HOST_CHECK_MSG(HostIcons == Icons, "%u icons left", HostIcons - Icons);
    }
    static LONG_PTR Apply()
    {
        PSHNOTIFY Notify = {};

        Notify.hdr.code = PSN_APPLY;
        HostPageResult = -1;
        HOST_CHECK(HostProc(HOST_PAGE, WM_NOTIFY, 0, (LPARAM)&Notify) == TRUE);
        return HostPageResult;
    }
};

static BOOL Shows(int Id, PCWSTR Text)
{
    if (!wcscmp(HostControl(Id)->Text, Text))
        return TRUE;
    printf("  control %d has '%.70s' and not '%.70s'\n", Id, (PCSTR)ATL::CStringA(HostControl(Id)->Text), (PCSTR)ATL::CStringA(Text));
    return FALSE;
}

struct LINK_TEXTS { PCWSTR Target, Arguments, Folder, Comment; };

static void MakeLink(const LINK_TEXTS &Texts)
{
    HOST_LINK Link;

    Link.Link->SetPath(Texts.Target);
    Link.Link->SetArguments(Texts.Arguments);
    Link.Link->SetWorkingDirectory(Texts.Folder);
    Link.Link->SetDescription(Texts.Comment);
    HOST_CHECK(Link.File->Save(LINK_FILE, TRUE) == S_OK);
}

static BOOL Is(PCWSTR What, PCWSTR Text, PCWSTR Expected)
{
    if (!wcscmp(Text, Expected))
        return TRUE;
    printf("  %s is '%.70s' and not '%.70s'\n", (PCSTR)ATL::CStringA(What), (PCSTR)ATL::CStringA(Text), (PCSTR)ATL::CStringA(Expected));
    return FALSE;
}

/* The file of the link has these texts now */
static BOOL Holds(const LINK_TEXTS &Texts)
{
    HOST_LINK Link;
    CComPtr<IPropertyStore> Store;
    WCHAR Text[0x800] = L"";
    PROPVARIANT Value;
    BOOL Result;

    HOST_CHECK(Link.File->Load(LINK_FILE, STGM_READ) == S_OK);
    Link.Link->GetPath(Text, _countof(Text), NULL, SLGP_RAWPATH);
    Result = Is(L"the path", Text, Texts.Target);
    Link.Link->GetWorkingDirectory(Text, _countof(Text));
    Result &= Is(L"the folder", Text, Texts.Folder);
    Link.Link->GetDescription(Text, _countof(Text));
    Result &= Is(L"the comment", Text, Texts.Comment);
    Link.Link->QueryInterface(IID_PPV_ARG(IPropertyStore, &Store));
    PropVariantInit(&Value);
    Store->GetValue(ArgumentsKey, &Value);
    Result &= Is(L"the arguments", Value.vt == VT_LPWSTR ? Value.pwszVal : L"", Texts.Arguments);
    PropVariantClear(&Value);
    return Result;
}

static void TestFields()
{
    static WCHAR Long[1501];
    static const struct { LINK_TEXTS Link; PCWSTR Target, Type, Location, Folder; } Cases[] =
    {
        { { L"C:\\data\\a.txt", L"", L"", L"" }, L"C:\\data\\a.txt", L"Text Document", L"data", L"" },
        { { L"C:\\data\\a.txt", L"-a  \"b c\"", L"C:\\data", L"a comment" }, L"C:\\data\\a.txt -a  \"b c\"", L"Text Document", L"data", L"C:\\data" },
        { { L"C:\\data\\with space.exe", L"x", L"C:\\my data", L"" }, L"\"C:\\data\\with space.exe\" x", L"Application", L"data", L"\"C:\\my data\"" },
        { { L"%SystemRoot%\\System32\\cmd.exe", L"/k", L"%Data%", L"" }, L"%SystemRoot%\\System32\\cmd.exe /k", L"Application", L"System32", L"%Data%" },
        { { L"C:\\gone\\missing.exe", L"x y", L"", L"" }, L"C:\\gone\\missing.exe x y", L"Application", L"gone", L"" },
        { { L"C:\\data", L"", L"", L"" }, L"C:\\data", L"File folder", L"", L"" },
        { { L"C:\\data\\a.txt", L"@list.rsp", L"", L"" }, L"C:\\data\\a.txt", L"Text Document", L"data", L"" },
    };
    WCHAR Text[MAX_PATH];

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        MakeLink(Cases[i].Link);
        HOST_SHEET_OF_LINK Sheet;

        HOST_CHECK_MSG(Shows(IDC_SHORTCUT_TARGET_TEXT, Cases[i].Target), "target of link %u", i);
        HOST_CHECK_MSG(Shows(IDC_SHORTCUT_TYPE_EDIT, Cases[i].Type), "type of link %u", i);
        HOST_CHECK_MSG(Cases[i].Location[0] ? Shows(IDC_SHORTCUT_LOCATION_EDIT, Cases[i].Location) : TRUE, "location of link %u", i);
        HOST_CHECK_MSG(Shows(IDC_SHORTCUT_START_IN_EDIT, Cases[i].Folder), "folder of link %u", i);
        HOST_CHECK_MSG(Shows(IDC_SHORTCUT_COMMENT_EDIT, Cases[i].Link.Comment), "comment of link %u", i);
        HOST_CHECK(Shows(IDC_SHORTCUT_TEXT, L"page") && HostControl(IDC_SHORTCUT_ICON)->Value == 0x20);
        for (UINT k = 0; k < _countof(HostControls); k++)
            HOST_CHECK(HostControls[k].Enabled);
    }

    /* A field has 259 characters */
    for (UINT i = 0; i < _countof(Long) - 1; i++)
        Long[i] = L'a' + i % 26;
    MakeLink({ L"C:\\data\\a.txt", Long, L"", L"" });
    HOST_SHEET_OF_LINK Sheet;
    StringCchPrintfW(Text, _countof(Text), L"C:\\data\\a.txt %s", Long);
    HOST_CHECK(Shows(IDC_SHORTCUT_TARGET_TEXT, Text));
    HOST_CHECK(HostControl(IDC_SHORTCUT_TARGET_TEXT)->Limit == MAX_PATH - 1);
    HOST_CHECK(HostControl(IDC_SHORTCUT_START_IN_EDIT)->Limit == MAX_PATH - 1);
    HOST_CHECK(HostControl(IDC_SHORTCUT_COMMENT_EDIT)->Limit == MAX_PATH - 1);
}

/* A link without a path: to an item of the shell, to nothing, and to a product that is not installed yet */
static void TestLinksWithoutPath()
{
    for (UINT Kind = 0; Kind < 3; Kind++)
    {
        HostStream *Stream = new HostStream;
        WCHAR Text[100] = L"";

        HostPutHeader(Stream, Kind == 0 ? SLDF_HAS_ID_LIST | SLDF_UNICODE : Kind == 1 ? SLDF_UNICODE : SLDF_HAS_DARWINID | SLDF_UNICODE);
        if (Kind == 0)
        {
            PIDLIST_ABSOLUTE List = HostAppend(NULL, HOST_VIRTUAL, L"This PC", 7);

            ILSaveToStream(Stream, List);
            ILFree(List);
        }
        if (Kind == 2)
            HostPutPathBlock(Stream, EXP_DARWIN_ID_SIG, L"descriptor");
        Stream->PutLong(0);
        HostPutFile(LINK_FILE, Stream);
        Stream->Release();

        HOST_SHEET_OF_LINK Sheet;
        HOST_CHECK(Shows(IDC_SHORTCUT_TARGET_TEXT, Kind ? L"" : L"This PC") && Shows(IDC_SHORTCUT_TYPE_EDIT, Kind ? L"" : L"This PC"));
        HOST_CHECK(Shows(IDC_SHORTCUT_LOCATION_EDIT, Kind ? L"" : L"Desktop"));
        HOST_CHECK(!HostControl(IDC_SHORTCUT_TARGET_TEXT)->Enabled);
        HOST_CHECK_MSG(!HostControl(IDC_SHORTCUT_START_IN_EDIT)->Enabled, "folder of kind %u", Kind);
        HOST_CHECK_MSG(HostControl(IDC_SHORTCUT_FIND)->Enabled && HostControl(IDC_SHORTCUT_CHANGE_ICON)->Enabled, "buttons of kind %u", Kind);
        HOST_CHECK_MSG(HostControl(IDC_SHORTCUT_ADVANCED)->Enabled == (Kind != 2), "advanced of kind %u", Kind);
        HOST_CHECK_MSG(HostControl(IDC_SHORTCUT_COMMENT_EDIT)->Enabled == (Kind != 2), "comment of kind %u", Kind);
        HOST_CHECK_MSG(HostControl(IDC_SHORTCUT_RUN_COMBO)->Enabled == (Kind != 2), "run of kind %u", Kind);
        HOST_CHECK_MSG(HostControl(IDC_SHORTCUT_KEY_HOTKEY)->Enabled == (Kind != 2), "key of kind %u", Kind);
        if (Kind == 2)
            continue;
        SetDlgItemTextW(HOST_PAGE, IDC_SHORTCUT_COMMENT_EDIT, L"other");
        HOST_CHECK(Sheet.Apply() == PSNRET_NOERROR && !HostMessages);
        HOST_LINK Link;
        HOST_CHECK(Link.File->Load(LINK_FILE, STGM_READ) == S_OK);
        Link.Link->GetDescription(Text, _countof(Text));
        HOST_CHECK_MSG(Is(L"the comment", Text, L"other"), "kind %u", Kind);
        CComHeapPtr<ITEMIDLIST_ABSOLUTE> List;
        HOST_CHECK(Link.Link->GetIDList(&List) == (Kind ? S_FALSE : S_OK));
    }
}

/* One field is changed and the page applied. Without a result the page refuses it and the file stays */
static void TestApply()
{
    static const LINK_TEXTS Plain = { L"C:\\data\\a.txt", L"x", L"", L"" };
    static const struct { LINK_TEXTS Link; int Field; PCWSTR Text; LINK_TEXTS Result; PCWSTR Shown; } Cases[] =
    {
        { Plain, IDC_SHORTCUT_COMMENT_EDIT, L"other", { L"C:\\data\\a.txt", L"x", L"", L"other" } },
        { { L"%SystemRoot%\\System32\\cmd.exe", L"/k  dir", L"%Data%", L"a" }, IDC_SHORTCUT_COMMENT_EDIT, L"",
          { L"%SystemRoot%\\System32\\cmd.exe", L"/k  dir", L"%Data%", L"" } },
        { { L"C:\\gone\\missing.exe", L"x y", L"", L"" }, IDC_SHORTCUT_COMMENT_EDIT, L"other", {} },
        { { L"C:\\data", L"", L"", L"" }, IDC_SHORTCUT_COMMENT_EDIT, L"other", { L"C:\\data", L"", L"", L"other" } },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"  \"C:\\data\\with space.exe\"   -a  \"b c\" ",
          { L"C:\\data\\with space.exe", L"-a  \"b c\"", L"", L"" }, L"\"C:\\data\\with space.exe\" -a  \"b c\"" },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"C:\\data\\with space.exe", { L"C:\\data\\with space.exe", L"", L"", L"" }, L"\"C:\\data\\with space.exe\"" },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"C:\\data\\b.txt @x", { L"C:\\data\\b.txt", L"@x", L"", L"" }, L"C:\\data\\b.txt @x" },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"%SystemRoot%\\System32\\cmd.exe a %Data%",
          { L"%SystemRoot%\\System32\\cmd.exe", L"a %Data%", L"", L"" }, L"%SystemRoot%\\System32\\cmd.exe a %Data%" },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"cmd.exe /c", { L"C:\\Windows\\System32\\cmd.exe", L"/c", L"", L"" }, L"C:\\Windows\\System32\\cmd.exe /c" },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"cmd", { L"C:\\Windows\\System32\\cmd.exe", L"", L"", L"" }, L"C:\\Windows\\System32\\cmd.exe" },
        { { L"C:\\data\\a.txt", L"", L"C:\\my data", L"" }, IDC_SHORTCUT_TARGET_TEXT, L"tool", { L"C:\\my data\\tool.exe", L"", L"C:\\my data", L"" },
          L"\"C:\\my data\\tool.exe\"" },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"C:\\none\\none.exe a", {} },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"%Data%\\none.exe a", {} },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"", {} },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"C:\\my data", { L"C:\\my data", L"", L"", L"" }, L"\"C:\\my data\"" },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"C:\\links\\other.lnk", {} },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"A:\\", { L"A:\\", L"", L"", L"" }, L"A:\\" },
        { Plain, IDC_SHORTCUT_TARGET_TEXT, L"E:\\", {} },
        { Plain, IDC_SHORTCUT_START_IN_EDIT, L"C:\\none", {} },
        { Plain, IDC_SHORTCUT_START_IN_EDIT, L"C:\\data\\b.txt", {} },
        { Plain, IDC_SHORTCUT_START_IN_EDIT, L"A:\\any", { L"C:\\data\\a.txt", L"x", L"A:\\any", L"" } },
        { Plain, IDC_SHORTCUT_START_IN_EDIT, L"\\\\server\\share", { L"C:\\data\\a.txt", L"x", L"\\\\server\\share", L"" } },
        { Plain, IDC_SHORTCUT_START_IN_EDIT, L"%Any%", { L"C:\\data\\a.txt", L"x", L"%Any%", L"" } },
        { Plain, IDC_SHORTCUT_START_IN_EDIT, L" \"C:\\my data\" ", { L"C:\\data\\a.txt", L"x", L"C:\\my data", L"" } },
        { { L"C:\\data\\a.txt", L"x", L"C:\\gone", L"" }, IDC_SHORTCUT_COMMENT_EDIT, L"other", {} },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        const LINK_TEXTS &Result = Cases[i].Result.Target ? Cases[i].Result : Cases[i].Link;
        const BOOL Refused = !Cases[i].Result.Target;

        MakeLink(Cases[i].Link);
        HOST_SHEET_OF_LINK Sheet;
        SetDlgItemTextW(HOST_PAGE, Cases[i].Field, Cases[i].Text);
        HOST_CHECK(HostChanges);
        LONG_PTR Answer = Sheet.Apply();
        HOST_CHECK_MSG(Answer == (Refused ? PSNRET_INVALID_NOCHANGEPAGE : PSNRET_NOERROR), "case %u: answer %d", i, (int)Answer);
        HOST_CHECK_MSG(HostMessages == (UINT)Refused, "case %u: %u messages", i, HostMessages);
        HOST_CHECK_MSG(Holds(Result), "case %u", i);
        HOST_CHECK_MSG(!Cases[i].Shown || Shows(IDC_SHORTCUT_TARGET_TEXT, Cases[i].Shown), "case %u", i);
        HOST_CHECK_MSG(HostNotifies == (UINT)!Refused, "case %u: %u notifications", i, HostNotifies);
    }
}

static void TestOtherFields()
{
    static const struct { int Shown; UINT Item; } Commands[] = { { SW_SHOWNORMAL, 0 }, { SW_SHOWMINNOACTIVE, 1 }, { SW_SHOWMAXIMIZED, 2 }, { SW_HIDE, 0 } };

    for (UINT i = 0; i < _countof(Commands); i++)
    {
        int Show = 0;
        WORD Key = 0;

        MakeLink({ L"C:\\data\\a.txt", L"", L"", L"" });
        {
            HOST_LINK Link;

            Link.File->Load(LINK_FILE, STGM_READWRITE);
            Link.Link->SetShowCmd(Commands[i].Shown);
            Link.Link->SetHotkey(0x641);
            Link.File->Save(LINK_FILE, TRUE);
        }
        HOST_SHEET_OF_LINK Sheet;
        HOST_CHECK(HostControl(IDC_SHORTCUT_RUN_COMBO)->Value == (LRESULT)Commands[i].Item && HostRunCount == 3);
        HOST_CHECK(HostControl(IDC_SHORTCUT_KEY_HOTKEY)->Value == 0x641);
        HostControl(IDC_SHORTCUT_RUN_COMBO)->Value = 2;
        HostNotify(IDC_SHORTCUT_RUN_COMBO, CBN_SELCHANGE);
        HostControl(IDC_SHORTCUT_KEY_HOTKEY)->Value = 0x64b;
        HostNotify(IDC_SHORTCUT_KEY_HOTKEY, EN_CHANGE);
        HOST_CHECK(HostChanges == 2 && Sheet.Apply() == PSNRET_NOERROR);
        HOST_LINK Link;
        Link.File->Load(LINK_FILE, STGM_READ);
        Link.Link->GetShowCmd(&Show);
        Link.Link->GetHotkey(&Key);
        HOST_CHECK(Show == SW_SHOWMAXIMIZED && Key == 0x64b);
    }
}

/* The page writes only what was changed, and does not lose a change it could not write */
static void TestWriting()
{
    static const BYTE Marked[] = "not touched";
    const LINK_TEXTS Texts = { L"C:\\data\\a.txt", L"", L"", L"" };
    HOST_FILE *File;

    MakeLink(Texts);
    {
        HOST_SHEET_OF_LINK Sheet;

        File = HostFind(LINK_FILE);
        memcpy(File->Data, Marked, sizeof(Marked));
        HOST_CHECK(Sheet.Apply() == PSNRET_NOERROR && !HostMessages && !HostNotifies);
        HOST_CHECK(!memcmp(HostFind(LINK_FILE)->Data, Marked, sizeof(Marked)));
    }
    MakeLink(Texts);
    {
        HOST_SHEET_OF_LINK Sheet;

        File = HostFind(LINK_FILE);
        File->Error = ERROR_ACCESS_DENIED;
        SetDlgItemTextW(HOST_PAGE, IDC_SHORTCUT_COMMENT_EDIT, L"other");
        HOST_CHECK(Sheet.Apply() == PSNRET_INVALID_NOCHANGEPAGE);
        HOST_CHECK(HostMessages == 1 && !HostNotifies);
        HostFind(LINK_FILE)->Error = 0;
        HOST_CHECK(Holds(Texts));
        HOST_CHECK(Sheet.Apply() == PSNRET_NOERROR && HostNotifies == 1);
        HOST_CHECK(Holds({ L"C:\\data\\a.txt", L"", L"", L"other" }));
    }
}

static DWORD FlagsOfFile()
{
    HOST_LINK Link;
    DWORD Flags = 0;

    Link.File->Load(LINK_FILE, STGM_READ);
    Link.Data->GetFlags(&Flags);
    return Flags;
}

static void TestButtons()
{
    MakeLink({ L"C:\\data\\a.txt", L"", L"", L"" });
    {
        HOST_SHEET_OF_LINK Sheet;

        HostNotify(IDC_SHORTCUT_FIND, BN_CLICKED);
        HOST_CHECK(HostSelections == 1 && !wcscmp(HostSelected, L"C:\\data\\a.txt"));

        /* A dialog that is left, or left as it was, changes nothing */
        HostAdvancedAnswer = -1;
        HostNotify(IDC_SHORTCUT_ADVANCED, BN_CLICKED);
        HostAdvancedAnswer = 0;
        HostNotify(IDC_SHORTCUT_ADVANCED, BN_CLICKED);
        HOST_CHECK(!HostChanges && !HostAdvancedState);
        HostAdvancedAnswer = 1;
        HostNotify(IDC_SHORTCUT_ADVANCED, BN_CLICKED);
        HOST_CHECK(HostChanges == 1 && !(FlagsOfFile() & SLDF_RUNAS_USER));
        HOST_CHECK(Sheet.Apply() == PSNRET_NOERROR && (FlagsOfFile() & SLDF_RUNAS_USER));
    }
    {
        HOST_SHEET_OF_LINK Sheet;

        HostAdvancedAnswer = 0;
        HostNotify(IDC_SHORTCUT_ADVANCED, BN_CLICKED);
        HOST_CHECK(HostAdvancedState && HostChanges == 1);
        HOST_CHECK(Sheet.Apply() == PSNRET_NOERROR && !(FlagsOfFile() & SLDF_RUNAS_USER));

        HostPicked = NULL;
        HostNotify(IDC_SHORTCUT_CHANGE_ICON, BN_CLICKED);
        HOST_CHECK(HostPicks == 1 && HostChanges == 1);
        HostPicked = L"%SystemRoot%\\icons.dll";
        HostNotify(IDC_SHORTCUT_CHANGE_ICON, BN_CLICKED);
        HOST_CHECK(HostChanges == 2);
        HOST_CHECK(HostControl(IDC_SHORTCUT_ICON)->Value == 0x30);
        HOST_CHECK(Sheet.Apply() == PSNRET_NOERROR);
        HostNotify(IDC_SHORTCUT_CHANGE_ICON, BN_CLICKED);
        HOST_CHECK(!wcscmp(HostPickedFrom, L"%SystemRoot%\\icons.dll"));
        HostPicked = NULL;

        HOST_LINK Link;
        WCHAR Path[MAX_PATH] = L"";
        int Index = 0;
        Link.File->Load(LINK_FILE, STGM_READ);
        Link.Link->GetIconLocation(Path, _countof(Path), &Index);
        HOST_CHECK(Index == 5 && !_wcsicmp(PathFindFileNameW(Path), L"icons.dll"));
    }

    /* Without an icon of its own a link has that of the program, or that of the type */
    static const struct { PCWSTR Target, Icon, From; } Icons[] =
    {
        { L"C:\\data\\with space.exe", L"", L"C:\\data\\with space.exe" },
        { L"C:\\data\\a.txt", L"", L"C:\\type.dll" },
        { L"C:\\data\\a.txt", L".txt", L"C:\\type.dll" },
        { L"C:\\data\\a.txt", L"C:\\data\\own.ico", L"C:\\data\\own.ico" },
    };
    for (UINT i = 0; i < _countof(Icons); i++)
    {
        HOST_LINK Link;

        Link.Link->SetPath(Icons[i].Target);
        if (Icons[i].Icon[0])
            Link.Link->SetIconLocation(Icons[i].Icon, 0);
        Link.File->Save(LINK_FILE, TRUE);
        HOST_SHEET_OF_LINK Sheet;
        HostNotify(IDC_SHORTCUT_CHANGE_ICON, BN_CLICKED);
        HOST_CHECK_MSG(HostPicks == 1 && Is(L"the icon", HostPickedFrom, Icons[i].From), "icon %u", i);
    }
}

/* The button opens the folder the target is in now */
static void TestMovedTarget()
{
    for (UINT Changed = 0; Changed < 2; Changed++)
    {
        HostStream *Stream = new HostStream;

        HostPutHeader(Stream, SLDF_HAS_ID_LIST | SLDF_HAS_RELPATH | SLDF_UNICODE);
        HostPutList(Stream, L"C:\\old\\a.txt");
        HostPutString(Stream, L"..\\data\\a.txt");
        Stream->PutLong(0);
        HostPutFile(LINK_FILE, Stream);
        Stream->Release();

        HOST_SHEET_OF_LINK Sheet;
        HOST_CHECK(Shows(IDC_SHORTCUT_TARGET_TEXT, L"C:\\old\\a.txt"));
        if (Changed)
            SetDlgItemTextW(HOST_PAGE, IDC_SHORTCUT_COMMENT_EDIT, L"typed");
        HostNotify(IDC_SHORTCUT_FIND, BN_CLICKED);
        HOST_CHECK(HostSelections == 1 && Is(L"the item", HostSelected, L"C:\\data\\a.txt"));
        HOST_CHECK(Shows(IDC_SHORTCUT_TARGET_TEXT, Changed ? L"C:\\old\\a.txt" : L"C:\\data\\a.txt"));
        HOST_CHECK(Shows(IDC_SHORTCUT_COMMENT_EDIT, Changed ? L"typed" : L""));
        HOST_CHECK(HostRunCount == 3 && HostChanges == Changed);
    }
}

static void TestAdding()
{
    const UINT Streams = HostStreams;

    MakeLink({ L"C:\\data\\a.txt", L"", L"", L"" });
    HOST_CHECK(SHELL32_AddShellLinkPropPage(LINK_FILE, HostAddPage, 0) == E_FAIL);
    HostNoSheet = TRUE;
    HOST_CHECK(SHELL32_AddShellLinkPropPage(LINK_FILE, HostAddPage, 7) == E_FAIL);
    HostNoSheet = FALSE;
    HostNotLink = TRUE;
    HOST_CHECK(SHELL32_AddShellLinkPropPage(LINK_FILE, HostAddPage, 7) == S_FALSE);
    HostNotLink = FALSE;
    HOST_CHECK(FAILED(SHELL32_AddShellLinkPropPage(L"C:\\links\\none.lnk", HostAddPage, 7)));
    HOST_CHECK(HostStreams == Streams);
}

int main(int Count, char **Arguments)
{
    static void (*const Parts[])() = { TestFields, TestLinksWithoutPath, TestApply, TestOtherFields, TestWriting, TestButtons, TestMovedTarget, TestAdding };

    for (UINT i = 0; i < _countof(Parts); i++)
    {
        if (Count > 1 && atoi(Arguments[1]) != (int)i)
            continue;
        HostReset();
        HostAdd(L"C:\\my data", FILE_ATTRIBUTE_DIRECTORY);
        HostAdd(L"C:\\my data\\tool.exe");
        HostAdd(L"C:\\data\\with space.exe");
        HostAdd(L"C:\\links\\other.lnk");
        Parts[i]();
    }
    return HOST_CHECK_DONE();
}
