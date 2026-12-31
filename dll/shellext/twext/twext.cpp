/*
 * PROJECT:     LiberNT Previous Versions Shell Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Previous Versions page in the properties of what a server keeps
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlstr.h>

#include "resource.h"
extern "C"
{
#include "versions.h"
}

static const CLSID CLSID_PreviousVersions =
    { 0x596ab062, 0xb4d2, 0x4215, { 0x9f, 0x74, 0xe9, 0x10, 0x9b, 0x0a, 0x81, 0x53 } };

#define WM_VERSIONS (WM_APP + 1)

static CStringW
Text(UINT Id)
{
    CStringW String;

    String.LoadStringW(_AtlBaseModule.GetResourceInstance(), Id);
    return String;
}

static CStringW
Message(UINT Id, PCWSTR First, PCWSTR Second = NULL)
{
    DWORD_PTR Arguments[] = { reinterpret_cast<DWORD_PTR>(First), reinterpret_cast<DWORD_PTR>(Second) };
    CStringW Format = Text(Id), String;
    PWSTR Buffer = NULL;

    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY, Format, 0,
                       0, reinterpret_cast<PWSTR>(&Buffer), 0, reinterpret_cast<va_list *>(Arguments)))
    {
        String = Buffer;
        LocalFree(Buffer);
    }
    return String;
}

static CStringW
ErrorText(DWORD Error)
{
    CStringW String;
    PWSTR Buffer = NULL;

    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error,
                       0, reinterpret_cast<PWSTR>(&Buffer), 0, NULL))
    {
        String = Buffer;
        LocalFree(Buffer);
    }
    return String;
}

/* a question to the server, on a thread of its own because the server may take its time */
struct CSearch
{
    CStringW Path;
    HWND Page;
    ULONG Number;
    DWORD Error;
    PVERSION Versions;
    ULONG Count;

    CSearch(PCWSTR File, HWND Window, ULONG Which) :
        Path(File), Page(Window), Number(Which), Error(NO_ERROR), Versions(NULL), Count(0)
    {
    }

    ~CSearch()
    {
        VersionsFree(Versions, Count);
    }
};

static DWORD WINAPI
SearchThread(LPVOID Context)
{
    CSearch *Search = static_cast<CSearch *>(Context);

    Search->Error = VersionsList(Search->Path, &Search->Versions, &Search->Count);
    if (!PostMessageW(Search->Page, WM_VERSIONS, 0, reinterpret_cast<LPARAM>(Search)))
        delete Search;
    FreeLibraryAndExitThread(_AtlBaseModule.GetModuleInstance(), 0);
}

class CVersionsPage
{
private:
    CStringW m_Path;
    CStringW m_Name;
    BOOL m_Folder;
    HWND m_Page;
    HWND m_List;
    CSearch *m_Found;
    ULONG m_Number;
    int m_Icon;

    void Say(PCWSTR String)
    {
        SetDlgItemTextW(m_Page, IDC_NOTHING, String);
        ShowWindow(GetDlgItem(m_Page, IDC_NOTHING), *String ? SW_SHOW : SW_HIDE);
    }

    void EnableButtons()
    {
        static const int Buttons[] = { IDC_COPY, IDC_RESTORE, IDC_OPEN };
        BOOL Enable = Selected() != NULL;

        for (UINT i = 0; i < _countof(Buttons); i++)
        {
            HWND Button = GetDlgItem(m_Page, Buttons[i]);

            if (!Enable && GetFocus() == Button)
                SetFocus(m_List);
            if (IsWindowEnabled(Button) != Enable)
                EnableWindow(Button, Enable);
        }
    }

    void Search()
    {
        CSearch *Search = new CSearch(m_Path, m_Page, ++m_Number);
        HANDLE Thread = NULL;
        HMODULE Module;
        DWORD Error;

        ListView_DeleteAllItems(m_List);
        delete m_Found;
        m_Found = NULL;
        EnableButtons();
        Say(Text(IDS_SEARCHING));
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<PCWSTR>(SearchThread), &Module))
        {
            Thread = CreateThread(NULL, 0, SearchThread, Search, 0, NULL);
            Error = GetLastError();
            if (Thread == NULL)
                FreeLibrary(Module);
        }
        else
        {
            Error = GetLastError();
        }
        if (Thread == NULL)
        {
            delete Search;
            Say(Message(IDS_FAILED, ErrorText(Error)));
            return;
        }
        CloseHandle(Thread);
    }

    static CStringW When(const VERSION &Version, DWORD Flags)
    {
        WCHAR Date[100] = L"";

        SHFormatDateTimeW(&Version.Time, &Flags, Date, _countof(Date));
        return Date;
    }

    void Show(CSearch *Found)
    {
        if (Found->Number != m_Number)
        {
            delete Found;
            return;
        }
        ATLASSERT(m_Found == NULL);
        m_Found = Found;
        /* a server without snapshots does not know the question */
        if (Found->Error != NO_ERROR && Found->Error != ERROR_NOT_SUPPORTED && Found->Error != ERROR_INVALID_FUNCTION)
        {
            Say(Message(IDS_FAILED, ErrorText(Found->Error)));
            return;
        }
        for (ULONG i = 0; i < Found->Count; i++)
        {
            CStringW Date = When(Found->Versions[i], FDTF_SHORTDATE | FDTF_SHORTTIME);
            LVITEMW Item = { LVIF_TEXT | LVIF_IMAGE };

            Item.iItem = i;
            Item.pszText = const_cast<PWSTR>(m_Name.GetString());
            Item.iImage = m_Icon;
            ListView_InsertItem(m_List, &Item);
            ListView_SetItemText(m_List, i, 1, const_cast<PWSTR>(Date.GetString()));
        }
        Say(Found->Count == 0 ? Text(IDS_NONE) : CStringW());
        if (Found->Count != 0)
            ListView_SetItemState(m_List, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }

    const VERSION *Selected()
    {
        int Item = ListView_GetNextItem(m_List, -1, LVNI_SELECTED);

        return Item >= 0 && m_Found != NULL && static_cast<ULONG>(Item) < m_Found->Count ? &m_Found->Versions[Item] : NULL;
    }

    /* FALSE when it did not end well, which SHFileOperation tells the user */
    BOOL Copy(PCWSTR From, PCWSTR To, FILEOP_FLAGS Flags)
    {
        CStringW Source(From), Target(To);
        SHFILEOPSTRUCTW Operation = { GetParent(m_Page), FO_COPY };

        Source += L'\0';
        Target += L'\0';
        Operation.pFrom = Source;
        Operation.pTo = Target;
        Operation.fFlags = Flags;
        return SHFileOperationW(&Operation) == 0 && !Operation.fAnyOperationsAborted;
    }

    void Open()
    {
        const VERSION *Version = Selected();

        if (Version != NULL)
            ShellExecuteW(GetParent(m_Page), NULL, Version->Path, NULL, NULL, SW_SHOWNORMAL);
    }

    void CopyTo()
    {
        const VERSION *Version = Selected();
        CStringW Title = Message(IDS_COPY_TO, m_Name);
        BROWSEINFOW Browse = { GetParent(m_Page) };
        PIDLIST_ABSOLUTE Chosen;
        WCHAR Folder[MAX_PATH];

        if (Version == NULL)
            return;
        Browse.lpszTitle = Title;
        Browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        Chosen = SHBrowseForFolderW(&Browse);
        if (Chosen == NULL)
            return;
        if (SHGetPathFromIDListW(Chosen, Folder))
            Copy(Version->Path, Folder, 0);
        CoTaskMemFree(Chosen);
    }

    void Restore()
    {
        const VERSION *Version = Selected();
        CStringW Title = Text(IDS_TITLE), More = Text(m_Folder ? IDS_ASK_FOLDER : IDS_ASK_FILE), Yes = Text(IDS_RESTORE), Ask;
        TASKDIALOG_BUTTON Button = { IDYES, Yes };
        TASKDIALOGCONFIG Config = { sizeof(Config) };
        BOOL Restored = TRUE;
        int Answer = 0;

        if (Version == NULL)
            return;
        Ask = Message(IDS_ASK, m_Name, When(*Version, FDTF_LONGDATE | FDTF_SHORTTIME));
        Config.hwndParent = GetParent(m_Page);
        Config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
        Config.dwCommonButtons = TDCBF_CANCEL_BUTTON;
        Config.pszWindowTitle = Title;
        Config.pszMainInstruction = Ask;
        Config.pszContent = More;
        Config.cButtons = 1;
        Config.pButtons = &Button;
        Config.nDefaultButton = IDYES;
        if (FAILED(TaskDialogIndirect(&Config, &Answer, NULL, NULL)) || Answer != IDYES)
            return;
        if (!m_Folder)
            Restored = Copy(Version->Path, m_Path, FOF_NOCONFIRMATION);
        else if (!PathIsDirectoryEmptyW(Version->Path))
            Restored = Copy(CStringW(Version->Path) + L"\\*", m_Path, FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR);
        if (Restored)
            MessageBoxW(GetParent(m_Page), Text(m_Folder ? IDS_RESTORED_FOLDER : IDS_RESTORED_FILE), Title,
                        MB_OK | MB_ICONINFORMATION);
        Search();
    }

    void AddColumn(int Index, UINT Name, int Width)
    {
        CStringW Heading = Text(Name);
        LVCOLUMNW Column = { LVCF_TEXT | LVCF_WIDTH };

        Column.pszText = const_cast<PWSTR>(Heading.GetString());
        Column.cx = Width;
        ListView_InsertColumn(m_List, Index, &Column);
    }

    void Init(HWND Page)
    {
        SHFILEINFOW Info = { 0 };
        HIMAGELIST Images;
        RECT Rect;

        m_Page = Page;
        m_List = GetDlgItem(Page, IDC_LIST);
        m_Name = PathFindFileNameW(m_Path);
        if (SHGetFileInfoW(m_Path, 0, &Info, sizeof(Info), SHGFI_ICON | SHGFI_LARGEICON | SHGFI_DISPLAYNAME))
        {
            m_Name = Info.szDisplayName;
            SendDlgItemMessageW(Page, IDC_ICON_OF_FILE, STM_SETICON, reinterpret_cast<WPARAM>(Info.hIcon), 0);
        }
        Images = reinterpret_cast<HIMAGELIST>(SHGetFileInfoW(m_Path, 0, &Info, sizeof(Info),
                                                             SHGFI_SYSICONINDEX | SHGFI_SMALLICON));
        m_Icon = Info.iIcon;
        ListView_SetImageList(m_List, Images, LVSIL_SMALL);
        ListView_SetExtendedListViewStyle(m_List, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        SetDlgItemTextW(Page, IDC_LIST_LABEL, Text(m_Folder ? IDS_FOLDER_VERSIONS : IDS_FILE_VERSIONS));
        GetClientRect(m_List, &Rect);
        Rect.right -= GetSystemMetrics(SM_CXVSCROLL);
        AddColumn(0, IDS_NAME, Rect.right / 2);
        AddColumn(1, IDS_DATE, Rect.right - Rect.right / 2);
        SetWindowPos(GetDlgItem(Page, IDC_NOTHING), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Search();
    }

    void Command(UINT Id)
    {
        if (Id == IDC_OPEN)
            Open();
        else if (Id == IDC_COPY)
            CopyTo();
        else if (Id == IDC_RESTORE)
            Restore();
    }

    void Notify(const NMHDR *Header)
    {
        if (Header->idFrom != IDC_LIST)
            return;
        if (Header->code == LVN_ITEMCHANGED)
            EnableButtons();
        else if (Header->code == LVN_ITEMACTIVATE)
            Open();
    }

    void End()
    {
        HICON Icon = reinterpret_cast<HICON>(SendDlgItemMessageW(m_Page, IDC_ICON_OF_FILE, STM_SETICON, 0, 0));
        MSG Late;

        if (Icon != NULL)
            DestroyIcon(Icon);
        while (PeekMessageW(&Late, m_Page, WM_VERSIONS, WM_VERSIONS, PM_REMOVE))
        {
            /* WM_QUIT passes every filter, after all other messages */
            if (Late.message == WM_QUIT)
            {
                PostQuitMessage(static_cast<int>(Late.wParam));
                break;
            }
            delete reinterpret_cast<CSearch *>(Late.lParam);
        }
    }

    static INT_PTR CALLBACK DialogProc(HWND Page, UINT Message, WPARAM wParam, LPARAM lParam)
    {
        CVersionsPage *This = reinterpret_cast<CVersionsPage *>(GetWindowLongPtrW(Page, DWLP_USER));

        if (Message == WM_INITDIALOG)
        {
            This = reinterpret_cast<CVersionsPage *>(reinterpret_cast<PROPSHEETPAGEW *>(lParam)->lParam);
            SetWindowLongPtrW(Page, DWLP_USER, reinterpret_cast<LONG_PTR>(This));
            This->Init(Page);
            return TRUE;
        }
        if (This == NULL)
            return FALSE;
        if (Message == WM_VERSIONS)
            This->Show(reinterpret_cast<CSearch *>(lParam));
        else if (Message == WM_COMMAND && HIWORD(wParam) == BN_CLICKED)
            This->Command(LOWORD(wParam));
        else if (Message == WM_NOTIFY)
            This->Notify(reinterpret_cast<const NMHDR *>(lParam));
        else if (Message == WM_DESTROY)
            This->End();
        return FALSE;
    }

    static UINT CALLBACK PageProc(HWND Window, UINT Message, LPPROPSHEETPAGEW Page)
    {
        if (Message == PSPCB_RELEASE)
            delete reinterpret_cast<CVersionsPage *>(Page->lParam);
        return 1;
    }

public:
    CVersionsPage(PCWSTR Path) :
        m_Path(Path), m_Folder(PathIsDirectoryW(Path) != FALSE), m_Page(NULL), m_List(NULL), m_Found(NULL), m_Number(0),
        m_Icon(0)
    {
    }

    ~CVersionsPage()
    {
        delete m_Found;
    }

    HPROPSHEETPAGE Create()
    {
        PROPSHEETPAGEW Page = { sizeof(Page) };

        Page.dwFlags = PSP_USECALLBACK;
        Page.hInstance = _AtlBaseModule.GetResourceInstance();
        Page.pszTemplate = MAKEINTRESOURCEW(IDD_VERSIONS);
        Page.pfnDlgProc = DialogProc;
        Page.pfnCallback = PageProc;
        Page.lParam = reinterpret_cast<LPARAM>(this);
        return CreatePropertySheetPageW(&Page);
    }
};

class CPreviousVersions :
    public CComCoClass<CPreviousVersions, &CLSID_PreviousVersions>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IShellExtInit,
    public IShellPropSheetExt
{
private:
    CStringW m_Path;

public:
    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE Folder, IDataObject *Data, HKEY ProgId) override
    {
        FORMATETC Format = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM Medium;
        HRESULT hr;
        HDROP Drop;
        UINT Length;

        m_Path.Empty();
        if (Data == NULL)
            return E_INVALIDARG;
        hr = Data->GetData(&Format, &Medium);
        if (FAILED(hr))
            return hr;
        Drop = static_cast<HDROP>(Medium.hGlobal);
        if (DragQueryFileW(Drop, 0xffffffff, NULL, 0) == 1)
        {
            Length = DragQueryFileW(Drop, 0, NULL, 0);
            DragQueryFileW(Drop, 0, m_Path.GetBuffer(Length), Length + 1);
            m_Path.ReleaseBuffer();
        }
        ReleaseStgMedium(&Medium);
        return m_Path.IsEmpty() ? E_FAIL : S_OK;
    }

    STDMETHOD(AddPages)(LPFNADDPROPSHEETPAGE Add, LPARAM Param) override
    {
        CVersionsPage *Versions;
        HPROPSHEETPAGE Page;

        /* LiberNT keeps no previous versions of what is on its own drives */
        if (!PathIsNetworkPathW(m_Path) || StrStrIW(m_Path, L"\\@GMT-") != NULL)
            return S_OK;
        Versions = new CVersionsPage(m_Path);
        Page = Versions->Create();
        if (Page == NULL)
        {
            delete Versions;
            return E_FAIL;
        }
        if (!Add(Page, Param))
        {
            DestroyPropertySheetPage(Page);
            return E_FAIL;
        }
        return S_OK;
    }

    STDMETHOD(ReplacePage)(EXPPS PageId, LPFNADDPROPSHEETPAGE Replace, LPARAM Param) override
    {
        return E_NOTIMPL;
    }

    DECLARE_REGISTRY_RESOURCEID(IDR_TWEXT)
    DECLARE_NOT_AGGREGATABLE(CPreviousVersions)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CPreviousVersions)
        COM_INTERFACE_ENTRY_IID(IID_IShellExtInit, IShellExtInit)
        COM_INTERFACE_ENTRY_IID(IID_IShellPropSheetExt, IShellPropSheetExt)
    END_COM_MAP()
};

BEGIN_OBJECT_MAP(ObjectMap)
    OBJECT_ENTRY(CLSID_PreviousVersions, CPreviousVersions)
END_OBJECT_MAP()

static CComModule g_Module;

EXTERN_C BOOL WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Instance);
        g_Module.Init(ObjectMap, Instance, NULL);
    }
    else if (Reason == DLL_PROCESS_DETACH)
    {
        g_Module.Term();
    }
    return TRUE;
}

STDAPI
DllCanUnloadNow()
{
    return g_Module.DllCanUnloadNow();
}

STDAPI
DllGetClassObject(REFCLSID Clsid, REFIID Iid, LPVOID *Out)
{
    return g_Module.DllGetClassObject(Clsid, Iid, Out);
}

STDAPI
DllRegisterServer()
{
    return g_Module.DllRegisterServer(FALSE);
}

STDAPI
DllUnregisterServer()
{
    return g_Module.DllUnregisterServer(FALSE);
}
