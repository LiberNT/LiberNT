/*
 * PROJECT:     shell32
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        dll/win32/shell32/shv_item_new.c
 * PURPOSE:     provides default context menu implementation
 * PROGRAMMERS: Johannes Anderwald (johannes.anderwald@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <menuglyphs.h>

#define OFFERS(Interface) COM_INTERFACE_ENTRY_IID(IID_##Interface, Interface)

WINE_DEFAULT_DEBUG_CHANNEL(contextmenu);

#define VERB_CHARACTERS      260
#define VERB_TEXT_CHARACTERS 80
#define CASCADE_COMMANDS     16 /* With the nested ones, without separators */
#define DEFAULT_IDS      0x1b
#define RESERVED_IDS     5 /* The menu keeps the last numbers of its caller to itself */
#define VIEW_COMMANDS    0x7000 /* A view numbers the commands of the default part from here on */
#define COMMAND_LINKHERE (FCIDM_SHVIEW_INSERTLINK - VIEW_COMMANDS)

struct DEFAULT_COMMAND
{
    PCWSTR Verb;
    PCSTR NarrowVerb;
    UINT Id, FolderCommand;
    SFGAOF Needs;
};

static const DEFAULT_COMMAND DefaultCommands[] =
{
    { L"cut", "cut", IDM_CUT, DFM_CMD_MOVE, SFGAO_CANMOVE },
    { L"copy", "copy", IDM_COPY, DFM_CMD_COPY, SFGAO_CANCOPY },
    { L"paste", "paste", IDM_INSERT, DFM_CMD_PASTE, SFGAO_FILESYSTEM },
    { L"link", "link", IDM_CREATELINK, DFM_CMD_LINK, SFGAO_CANLINK },
    { L"delete", "delete", IDM_DELETE, DFM_CMD_DELETE, SFGAO_CANDELETE },
    { L"rename", "rename", IDM_RENAME, DFM_CMD_RENAME, SFGAO_CANRENAME },
    { L"properties", "properties", IDM_PROPERTIES, DFM_CMD_PROPERTIES, SFGAO_HASPROPSHEET },
};

/* DFMICS of the documentation, which the headers do not have */
struct FOLDER_INVOKE_INFO
{
    DWORD cbSize;
    DWORD fMask;
    LPARAM lParam;
    UINT idCmdFirst;
    UINT idDefMax;
    LPCMINVOKECOMMANDINFO pici;
    IUnknown *punkSite;
};

struct HANDLER_CLASS
{
    CLSID Class;
    HKEY Key;
};

struct MENU_HANDLER
{
    CComPtr<IContextMenu> Menu;
    UINT First, Count;
};

struct MENU_VERB
{
    CStringW Name;
    HKEY Key;
    BOOL Nested;
};

/* The menu while it is made. Next is the first free offset, and Behind counts the items behind the place for late verbs */
struct MENU_BUILD
{
    HMENU Menu;
    UINT Index, First, Last, Flags, Next;
    int Behind;
};

static const GUID ControlPanelStartupPage = { 0x5399e694, 0x6ce5, 0x4d6c, { 0x8f, 0xce, 0x1d, 0x88, 0x70, 0xfd, 0xcb, 0xa0 } };

PCSTR MapFcidmCmdToVerb(_In_ UINT_PTR CmdId)
{
    for (UINT i = 0; i < _countof(DefaultCommands); i++)
    {
        if (DefaultCommands[i].Id + VIEW_COMMANDS == CmdId)
            return DefaultCommands[i].NarrowVerb;
    }
    return NULL;
}

UINT MapVerbToDfmCmd(_In_ LPCSTR verba)
{
    for (UINT i = 0; i < _countof(DefaultCommands); i++)
    {
        if (!lstrcmpiA(DefaultCommands[i].NarrowVerb, verba))
            return DefaultCommands[i].FolderCommand;
    }
    return 0;
}

static const DEFAULT_COMMAND *FindDefaultCommand(UINT Id)
{
    for (UINT i = 0; i < _countof(DefaultCommands); i++)
    {
        if (DefaultCommands[i].Id == Id)
            return &DefaultCommands[i];
    }
    return NULL;
}

/* The words of the default value of a shell key, which blanks and commas separate */
EXTERN_C HRESULT SHELL32_EnumDefaultVerbList(LPCWSTR List, UINT Index, LPWSTR Verb, SIZE_T cchMax)
{
    for (;;)
    {
        size_t Length;

        List += wcsspn(List, L" ,");
        Length = wcscspn(List, L" ,");
        if (!Length)
            return HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS);
        if (!Index--)
            return StringCchCopyNW(Verb, cchMax, List, Length);
        List += Length;
    }
}

static HRESULT ReadClassId(HKEY Key, PCWSTR SubKey, PCWSTR Value, CLSID &Class)
{
    WCHAR Text[CHARS_IN_GUID + 3];
    DWORD Size = sizeof(Text);
    LSTATUS Error = RegGetValueW(Key, SubKey, Value, RRF_RT_REG_SZ, NULL, Text, &Size);

    return Error ? HRESULT_FROM_WIN32(Error) : CLSIDFromString(Text, &Class);
}

/* A menu that is only asked for its default item leaves out the handlers that do not say that they can change it */
static BOOL CanChangeDefault(REFCLSID Class)
{
    static const WCHAR Prefix[] = L"CLSID\\", Suffix[] = L"\\shellex\\MayChangeDefaultMenu";
    WCHAR Path[_countof(Prefix) + CHARS_IN_GUID + _countof(Suffix)], Text[CHARS_IN_GUID];

    StringFromGUID2(Class, Text, _countof(Text));
    return SUCCEEDED(StringCchPrintfW(Path, _countof(Path), L"%s%s%s", Prefix, Text, Suffix)) && RegKeyExists(HKEY_CLASSES_ROOT, Path);
}

static BOOL HasDefaultItem(HMENU Menu)
{
    return GetMenuDefaultItem(Menu, TRUE, 0) != (UINT)-1;
}

static void InsertSeparator(HMENU Menu, UINT Index)
{
    InsertMenuW(Menu, Index, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
}

static BOOL IsSeparator(HMENU Menu, int Index)
{
    MENUITEMINFOW Item = { sizeof(Item), MIIM_FTYPE };

    return GetMenuItemInfoW(Menu, Index, TRUE, &Item) && (Item.fType & MFT_SEPARATOR);
}

static BOOL HasVerb(const CSimpleArray<CStringW> &Verbs, PCWSTR Verb)
{
    for (int i = 0; i < Verbs.GetSize(); i++)
    {
        if (!Verbs[i].CompareNoCase(Verb))
            return TRUE;
    }
    return FALSE;
}

/* The menus of the drop handlers */

void DCMA_Destroy(HDCMA hDCMA)
{
    DCMENTRY *Entry;

    for (int i = 0; (Entry = DCMA_GetEntry(hDCMA, i)) != NULL; i++)
    {
        IUnknown_SetSite(Entry->pCM, NULL);
        Entry->pCM->Release();
    }
    DSA_Destroy(hDCMA);
}

/* The last class comes first, so that the first one gets the top of the menu */
UINT DCMA_InsertMenuItems(_In_ HDCMA hDCMA, _In_ HDCIA hDCIA, _In_opt_ LPCITEMIDLIST pidlFolder, _In_opt_ IDataObject *pDO,
                          _In_opt_ HKEY *pKeys, _In_opt_ UINT nKeys, _In_ QCMINFO *pQCMI, _In_opt_ UINT fCmf, _In_opt_ IUnknown *pUnkSite)
{
    UINT Next = pQCMI->idCmdFirst, Place = pQCMI->indexMenu;

    for (int i = DCIA_GetCount(hDCIA) - 1; i >= 0; i--)
    {
        const CLSID &Class = *DCIA_GetEntry(hDCIA, i);
        BOOL Added = FALSE;

        if ((fCmf & CMF_DEFAULTONLY) && !CanChangeDefault(Class))
            continue;
        for (UINT Key = 0; Key < nKeys && !Added; Key++)
        {
            CComPtr<IContextMenu> Menu;
            DCMENTRY Entry;
            HRESULT hr;

            if (FAILED(SHELL_InitializeExtension(Class, pidlFolder, pDO, pKeys[Key], IID_PPV_ARG(IContextMenu, &Menu))))
                continue;
            IUnknown_SetSite(Menu, pUnkSite);
            hr = Menu->QueryContextMenu(pQCMI->hmenu, Place, Next, pQCMI->idCmdLast, fCmf);
            if (SUCCEEDED(hr) && HRESULT_CODE(hr))
            {
                Entry.pCM = Menu;
                Entry.idCmdFirst = Next - pQCMI->idCmdFirst;
                Entry.idCmdLast = Entry.idCmdFirst + HRESULT_CODE(hr) - 1;
                Next += HRESULT_CODE(hr);
                Added = DSA_AppendItem(hDCMA, &Entry) >= 0;
            }
            if (Added)
                Menu.Detach();
            else
                IUnknown_SetSite(Menu, NULL);
        }
        if (Added && Place == pQCMI->indexMenu && GetMenuDefaultItem(pQCMI->hmenu, TRUE, 0) == 0)
            Place++;
    }
    return Next;
}

HRESULT DCMA_InvokeCommand(HDCMA List, CMINVOKECOMMANDINFO *Request)
{
    const UINT Id = LOWORD(Request->lpVerb);
    CMINVOKECOMMANDINFOEX Info = {};
    HRESULT hr = S_FALSE;
    DCMENTRY *Entry;

    for (int i = 0; (Entry = DCMA_GetEntry(List, i)) != NULL; i++)
    {
        if (!IS_INTRESOURCE(Request->lpVerb))
        {
            hr = Entry->pCM->InvokeCommand(Request);
            if (SUCCEEDED(hr))
                return hr;
        }
        else if (Id >= Entry->idCmdFirst && Id <= Entry->idCmdLast)
        {
            CopyMemory(&Info, Request, min(sizeof(Info), (size_t)Request->cbSize));
            Info.cbSize = min(sizeof(Info), (size_t)Request->cbSize);
            Info.lpVerb = MAKEINTRESOURCEA(Id - Entry->idCmdFirst);
            Info.lpVerbW = MAKEINTRESOURCEW(Id - Entry->idCmdFirst);
            return Entry->pCM->InvokeCommand((CMINVOKECOMMANDINFO *)&Info);
        }
    }
    return hr;
}

/* An item of a folder menu: its text can be a string of this module, and some of these have a glyph */
BOOL WINAPI _InsertMenuItemW(HMENU hMenu, UINT indexMenu, BOOL fByPosition, UINT wID, UINT fType, LPCWSTR dwTypeData, UINT fState)
{
    static const struct { WORD Text; PCWSTR Verb; } Glyphs[] =
    {
        { IDS_OPEN, L"open" }, { IDS_CREATELINK, L"link" }, { IDS_CUT, L"cut" }, { IDS_DELETE, L"delete" },
        { IDS_PROPERTIES, L"properties" }, { IDS_RESTORE, L"undo" }, { IDS_FORMATDRIVE, L"format" },
        { IDS_EJECT, L"eject" }, { IDS_DISCONNECT, L"disconnect" },
    };
    const BOOL FromModule = fType == MFT_STRING && IS_INTRESOURCE(dwTypeData);
    MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE };
    WCHAR Text[100];

    Item.fType = fType;
    Item.wID = wID;
    if (fType == MFT_STRING)
    {
        if (FromModule && !LoadStringW(shell32_hInstance, LOWORD(dwTypeData), Text, _countof(Text)))
            return FALSE;
        Item.fMask |= MIIM_STRING | MIIM_STATE;
        Item.fState = fState;
        Item.dwTypeData = FromModule ? Text : const_cast<PWSTR>(dwTypeData);
    }
    if (!InsertMenuItemW(hMenu, indexMenu, fByPosition, &Item))
        return FALSE;
    for (UINT i = 0; FromModule && i < _countof(Glyphs); i++)
    {
        if (Glyphs[i].Text == LOWORD(dwTypeData))
            ShellFrame::SetMenuVerbGlyph(hMenu, wID, FALSE, Glyphs[i].Verb);
    }
    return TRUE;
}

static BOOL GetDesktopItemClass(PCIDLIST_ABSOLUTE Folder, UINT Count, PCUITEMID_CHILD_ARRAY Items, CLSID &Class)
{
    const PIDLDATA *Data;

    if (!Folder || !_ILIsDesktop(Folder) || Count != 1 || !Items || !Items[0] || !_ILIsPidlSimple(Items[0]) ||
        Items[0]->mkid.cb < FIELD_OFFSET(SHITEMID, abID) + FIELD_OFFSET(PIDLDATA, u.guid.guid) + sizeof(GUID))
    {
        return FALSE;
    }
    Data = _ILGetDataPointer(Items[0]);
    if (!Data || (Data->type != PT_SHELLEXT && Data->type != PT_GUID && Data->type != PT_YAGUID))
        return FALSE;
    Class = Data->u.guid.guid;
    return TRUE;
}

static BOOL IsBuiltInDesktopIcon(REFCLSID Class)
{
    return IsEqualCLSID(Class, CLSID_MyComputer) || IsEqualCLSID(Class, CLSID_NetworkPlaces) ||
           IsEqualCLSID(Class, CLSID_UsersFilesFolder) || IsEqualCLSID(Class, CLSID_ControlPanel) ||
           IsEqualCLSID(Class, ControlPanelStartupPage) || IsEqualCLSID(Class, CLSID_RecycleBin);
}

static HRESULT GetViewOfSite(IUnknown *Site, CComPtr<IShellView> &View)
{
    CComPtr<IShellBrowser> Browser;
    HRESULT hr;

    if (!Site)
        return E_FAIL;
    hr = IUnknown_QueryService(Site, SID_SFolderView, IID_PPV_ARG(IShellView, &View));
    if (FAILED(hr))
        hr = IUnknown_QueryService(Site, SID_IShellBrowser, IID_PPV_ARG(IShellBrowser, &Browser));
    if (SUCCEEDED(hr) && !View)
        hr = Browser ? Browser->QueryActiveShellView(&View) : E_FAIL;
    return SUCCEEDED(hr) && !View ? E_FAIL : hr;
}

/* The desktop has a view as well, but nothing there shows another folder */
static BOOL IsInBrowserWindow(IUnknown *Site)
{
    FOLDERSETTINGS Settings;
    CComPtr<IShellView> View;

    if (!Site)
        return FALSE;
    Site->QueryInterface(IID_PPV_ARG(IShellView, &View));
    if (!View)
        GetViewOfSite(Site, View);
    return !View || FAILED(View->GetCurrentInfo(&Settings)) || !(Settings.fFlags & FWF_DESKTOP);
}

static BOOL ClipboardHasItems()
{
    CComPtr<IDataObject> Data;
    FORMATETC Format;

    if (FAILED(OleGetClipboard(&Data)))
        return FALSE;
    InitFormatEtc(Format, RegisterClipboardFormatW(CFSTR_SHELLIDLIST), TYMED_HGLOBAL);
    return SUCCEEDED(Data->QueryGetData(&Format));
}

static DWORD KeysOfInvoke(const CMINVOKECOMMANDINFOEX &Info)
{
    return (Info.fMask & CMIC_MASK_SHIFT_DOWN ? MK_SHIFT : 0) | (Info.fMask & CMIC_MASK_CONTROL_DOWN ? MK_CONTROL : 0);
}

/* The verbs of a shell key: the ones of its list first. The result is whether the first one can be the default */
static BOOL CollectVerbs(HKEY Shell, UINT Flags, CSimpleArray<CStringW> &Verbs)
{
    WCHAR List[MAX_PATH] = L"", Name[VERBKEY_CCHMAX];
    DWORD Size = sizeof(List);
    HRESULT hr;
    BOOL Own;

    Own = !RegGetValueW(Shell, NULL, NULL, RRF_RT_REG_SZ, NULL, List, &Size) && *List;
    if (!Own)
        StringCchCopyW(List, _countof(List), Flags & CMF_EXPLORE ? L"Explore,open" : L"open");
    for (UINT i = 0; hr = SHELL32_EnumDefaultVerbList(List, i, Name, _countof(Name)), hr != HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS); i++)
    {
        if (SUCCEEDED(hr) && RegKeyExists(Shell, Name))
            Verbs.Add(Name);
    }
    const BOOL CanBeDefault = !Own || Verbs.GetSize();
    /* A name that is too long ends the search */
    for (UINT i = 0; Size = _countof(Name), !RegEnumKeyExW(Shell, i, Name, &Size, NULL, NULL, NULL, NULL); i++)
    {
        if (!HasVerb(Verbs, Name))
            Verbs.Add(Name);
    }
    return CanBeDefault;
}

/* The name of the key or its value is a class id. CLSIDFromString would also take the name of a class, and "New" is one */
static BOOL ReadHandlerClass(HKEY Handlers, PCWSTR Name, CLSID &Class)
{
    WCHAR Text[CHARS_IN_GUID + 3];
    DWORD Size = sizeof(Text);

    return SUCCEEDED(IIDFromString(Name, &Class)) ||
           (!RegGetValueW(Handlers, Name, NULL, RRF_RT_REG_SZ, NULL, Text, &Size) && SUCCEEDED(IIDFromString(Text, &Class)));
}

static void CollectHandlers(HKEY Key, CSimpleArray<HANDLER_CLASS> &Classes)
{
    WCHAR Name[MAX_PATH];
    CRegKey Handlers;
    DWORD Size;

    if (Handlers.Open(Key, L"shellex\\ContextMenuHandlers", KEY_READ))
        return;
    /* TODO: the policy that only allows approved extensions */
    for (UINT i = 0; Size = _countof(Name), !RegEnumKeyExW(Handlers, i, Name, &Size, NULL, NULL, NULL, NULL); i++)
    {
        HANDLER_CLASS New = { {}, Key };
        BOOL Known = FALSE;

        if (!ReadHandlerClass(Handlers, Name, New.Class))
            continue;
        for (int j = 0; j < Classes.GetSize(); j++)
            Known |= IsEqualCLSID(Classes[j].Class, New.Class);
        if (!Known)
            Classes.Add(New);
    }
}

class CStandardContextMenu : public CComObjectRootEx<CComMultiThreadModelNoCS>, public IContextMenu3,
    public IShellExtInit, public IObjectWithSite, public IServiceProvider
{
    CComPtr<IUnknown> m_Site;
    CComPtr<IShellFolder> m_Folder;
    CComPtr<IContextMenuCB> m_FolderObject;
    LPFNDFMCALLBACK m_FolderFunction = NULL;
    CComPtr<IDataObject> m_Data;
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> m_FolderList;
    PITEMID_CHILD *m_Items = NULL;
    UINT m_Count = 0, m_KeyCount = 0;
    HKEY m_Keys[16];
    HWND m_Window = NULL;

    /* What the last menu holds: the offsets go default part, folder, handlers, verbs, top of the folder, end */
    CSimpleArray<MENU_HANDLER> m_Handlers;
    CSimpleArray<MENU_VERB> m_Verbs;
    CSimpleArray<HBITMAP> m_Bitmaps;
    CSimpleArray<HKEY> m_CascadeKeys;
    UINT m_First = 0, m_DefaultEnd = 0, m_FolderEnd = 0, m_VerbFirst = 0, m_TopFirst = 0, m_End = 0;

    void Forget();
    HRESULT AskFolder(UINT Message, WPARAM wParam, LPARAM lParam);
    BOOL HasFolderCallback() { return m_FolderObject || m_FolderFunction; }
    IContextMenu *AsSite() { return static_cast<IContextMenu *>(this); }

    void AddDefaultPart(MENU_BUILD &Build);
    HRESULT LetFolderAdd(const MENU_BUILD &Build, UINT Message, UINT Index, UINT &End);
    UINT AddHandlers(MENU_BUILD &Build);
    void AddVerbs(MENU_BUILD &Build, UINT Top);
    void AddVerbsOfKey(MENU_BUILD &Build, HKEY Key, UINT &Place);
    HMENU CreateCascade(MENU_BUILD &Build, HKEY Verb, UINT &Count);
    BOOL AddSubVerb(MENU_BUILD &Build, HMENU Menu, HKEY Key, PCWSTR Name, UINT &Count);
    BOOL IsHidden(HKEY Verb, PCWSTR Name, UINT Flags, EXPCMDSTATE &State);
    BOOL GetVerbText(HKEY Verb, PCWSTR Name, PWSTR Text, UINT Count);
    HRESULT GetHandledState(HKEY Verb, PCWSTR Name, EXPCMDSTATE &State);
    void SetVerbPicture(HMENU Menu, UINT Id, HKEY Verb, PCWSTR Name);
    void PickDefault(const MENU_BUILD &Build);
    void RemoveDuplicates(const MENU_BUILD &Build, int Behind);
    static void CleanSeparators(HMENU Menu, UINT Index, int Behind);

    MENU_HANDLER *FindHandler(UINT Offset);
    HRESULT RunName(CMINVOKECOMMANDINFOEX &Info, PWSTR Name);
    HRESULT RunNumber(CMINVOKECOMMANDINFOEX &Info, UINT Offset);
    HRESULT RunFolderCommand(CMINVOKECOMMANDINFOEX &Info, UINT Command);
    HRESULT RunHandler(CMINVOKECOMMANDINFOEX &Info, MENU_HANDLER &Handler, UINT Command);
    HRESULT RunDefaultCommand(CMINVOKECOMMANDINFOEX &Info, UINT Id);
    HRESULT RunVerb(CMINVOKECOMMANDINFOEX &Info, const MENU_VERB &Entry);
    HRESULT RunVerbObject(CMINVOKECOMMANDINFOEX &Info, const MENU_VERB &Entry, HKEY Verb, BOOL &Done);
    HRESULT ExecuteVerb(const CMINVOKECOMMANDINFOEX &Info, const MENU_VERB &Entry, PCUITEMID_CHILD Item);
    DWORD GetBrowseFlags(HKEY Verb);
    HRESULT BrowseTo(PCUITEMID_CHILD Item, DWORD Flags);
    HRESULT GetItemArray(CComPtr<IShellItemArray> &Array);

    HRESULT CopyItems(BOOL Cut);
    HRESULT PasteItems(const CMINVOKECOMMANDINFOEX &Info, BOOL Link);
    HRESULT LinkItems(const CMINVOKECOMMANDINFOEX &Info);
    HRESULT DeleteItems(const CMINVOKECOMMANDINFOEX &Info);
    HRESULT RenameItem();
    HRESULT CreateFolder(HWND Owner);

public:
    HRESULT Initialize(const DEFCONTEXTMENU *Definition, LPFNDFMCALLBACK Function);
    virtual ~CStandardContextMenu();

    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE pidlFolder, IDataObject *pdtobj, HKEY hkeyProgID) override;

    STDMETHOD(QueryContextMenu)(HMENU Menu, UINT Index, UINT First, UINT Last, UINT Flags) override;
    STDMETHOD(InvokeCommand)(CMINVOKECOMMANDINFO *Request) override;
    STDMETHOD(GetCommandString)(UINT_PTR Command, UINT Kind, UINT *Reserved, LPSTR Text, UINT Count) override;
    STDMETHOD(HandleMenuMsg)(UINT Message, WPARAM First, LPARAM Second) override;
    STDMETHOD(HandleMenuMsg2)(UINT Message, WPARAM First, LPARAM Second, LRESULT *Result) override;

    STDMETHOD(SetSite)(IUnknown *Site) override;
    STDMETHOD(GetSite)(REFIID Interface, void **Object) override;

    STDMETHOD(QueryService)(REFGUID Service, REFIID Interface, void **Object) override
    {
        return IUnknown_QueryService(m_Site, Service, Interface, Object);
    }

    BEGIN_COM_MAP(CStandardContextMenu)
    OFFERS(IContextMenu)
    OFFERS(IContextMenu2)
    OFFERS(IContextMenu3)
    OFFERS(IShellExtInit)
    OFFERS(IObjectWithSite)
    OFFERS(IServiceProvider)
    END_COM_MAP()
};

CStandardContextMenu::~CStandardContextMenu(void)
{
    Forget();
    for (int i = 0; i < m_Bitmaps.GetSize(); i++)
        DeleteObject(m_Bitmaps[i]);
    for (UINT i = 0; i < m_KeyCount; i++)
        RegCloseKey(m_Keys[i]);
    _ILFreeaPidl(m_Items, m_Count);
}

HRESULT CStandardContextMenu::Initialize(const DEFCONTEXTMENU *Definition, LPFNDFMCALLBACK Function)
{
    CComPtr<IPersistFolder2> Persist;

    if (!Definition || !Definition->psf || Definition->cKeys > _countof(m_Keys))
        return E_INVALIDARG;
    /* TODO: take the keys of punkAssociationInfo when the caller gives none */
    m_Items = _ILCopyaPidl(Definition->apidl, Definition->cidl);
    if (Definition->cidl && !m_Items)
        return E_OUTOFMEMORY;
    m_Count = Definition->cidl;
    m_Folder = Definition->psf;
    m_FolderObject = Definition->pcmcb;
    m_FolderFunction = Function;
    m_Window = Definition->hwnd;
    for (; m_KeyCount < Definition->cKeys; m_KeyCount++)
    {
        m_Keys[m_KeyCount] = SHRegDuplicateHKey(Definition->aKeys[m_KeyCount]);
        if (!m_Keys[m_KeyCount])
            return E_OUTOFMEMORY;
    }

    /* Without items the handlers get the folder, even if it has an object for none */
    if (m_Count)
        m_Folder->GetUIObjectOf(m_Window, m_Count, const_cast<PCUITEMID_CHILD_ARRAY>(m_Items), IID_NULL_PPV_ARG(IDataObject, &m_Data));
    if (Definition->pidlFolder)
        m_FolderList.Attach(ILClone(Definition->pidlFolder));
    else if (SUCCEEDED(m_Folder->QueryInterface(IID_PPV_ARG(IPersistFolder2, &Persist))))
        Persist->GetCurFolder(&m_FolderList);
    return S_OK;
}

STDMETHODIMP CStandardContextMenu::Initialize(PCIDLIST_ABSOLUTE pidlFolder, IDataObject *pdtobj, HKEY hkeyProgID)
{
    if (hkeyProgID)
    {
        if (m_KeyCount >= _countof(m_Keys))
            return E_INVALIDARG;
        m_Keys[m_KeyCount] = SHRegDuplicateHKey(hkeyProgID);
        if (!m_Keys[m_KeyCount])
            return E_OUTOFMEMORY;
        m_KeyCount++;
    }
    if (pidlFolder)
    {
        PIDLIST_ABSOLUTE List = ILClone(pidlFolder);

        if (!List)
            return E_OUTOFMEMORY;
        m_FolderList.Free();
        m_FolderList.Attach(List);
    }
    if (pdtobj)
        m_Data = pdtobj;
    return S_OK;
}

STDMETHODIMP CStandardContextMenu::SetSite(IUnknown *pUnkSite)
{
    m_Site = pUnkSite;
    return S_OK;
}

STDMETHODIMP CStandardContextMenu::GetSite(REFIID riid, void **ppvSite)
{
    *ppvSite = NULL;
    return m_Site ? m_Site->QueryInterface(riid, ppvSite) : E_FAIL;
}

void CStandardContextMenu::Forget()
{
    for (int i = 0; i < m_Handlers.GetSize(); i++)
        IUnknown_SetSite(m_Handlers[i].Menu, NULL);
    m_Handlers.RemoveAll();
    m_Verbs.RemoveAll();
    for (int i = 0; i < m_CascadeKeys.GetSize(); i++)
        RegCloseKey(m_CascadeKeys[i]);
    m_CascadeKeys.RemoveAll();
    m_First = m_DefaultEnd = m_FolderEnd = m_VerbFirst = m_TopFirst = m_End = 0;
}

HRESULT CStandardContextMenu::AskFolder(UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (m_FolderObject)
        return m_FolderObject->CallBack(m_Folder, m_Window, m_Data, Message, wParam, lParam);
    return m_FolderFunction ? m_FolderFunction(m_Folder, m_Window, m_Data, Message, wParam, lParam) : E_NOTIMPL;
}

/* Making the menu: each part goes in front of the part before it, so that every one can use the place that the caller gave */

STDMETHODIMP CStandardContextMenu::QueryContextMenu(HMENU hMenu, UINT indexMenu, UINT idCmdFirst, UINT idCmdLast, UINT uFlags)
{
    MENU_BUILD Build = { hMenu, indexMenu, idCmdFirst, idCmdLast - min(idCmdLast, RESERVED_IDS), uFlags };
    const int Before = GetMenuItemCount(hMenu);
    int Items, Behind;
    UINT Flags = 0;
    HRESULT hr;

    if (Before < 0)
        return E_INVALIDARG;
    Build.Index = min(indexMenu, (UINT)Before);
    Behind = Before - (int)Build.Index;
    Forget();
    m_First = idCmdFirst;
    if (AskFolder(DFM_MODIFYQCMFLAGS, uFlags, (LPARAM)&Flags) == S_OK)
        Build.Flags = Flags;

    InsertSeparator(hMenu, Build.Index);
    Build.Behind = Behind + 1;
    if (m_Count && !(Build.Flags & CMF_VERBSONLY))
        AddDefaultPart(Build);
    InsertSeparator(hMenu, Build.Index);
    m_DefaultEnd = m_FolderEnd = Build.Next;

    Items = GetMenuItemCount(hMenu);
    hr = LetFolderAdd(Build, DFM_MERGECONTEXTMENU, Build.Index, m_FolderEnd);
    if (GetMenuItemCount(hMenu) != Items)
        InsertSeparator(hMenu, Build.Index);
    /* The verbs for the bottom go in front of the late items of the folder */
    Items = GetMenuItemCount(hMenu);
    LetFolderAdd(Build, DFM_MERGECONTEXTMENU_BOTTOM, Items - Build.Behind, m_FolderEnd);
    if (GetMenuItemCount(hMenu) == Items)
        InsertSeparator(hMenu, Items - Build.Behind);
    Build.Behind += GetMenuItemCount(hMenu) - Items;
    m_VerbFirst = Build.Next = m_FolderEnd;

    if (!(Build.Flags & CMF_NOVERBS))
    {
        const UINT Top = AddHandlers(Build);

        m_VerbFirst = Build.Next;
        if (hr != S_FALSE)
            AddVerbs(Build, Top);
    }
    if (m_Count && !(Build.Flags & CMF_NODEFAULT) && !HasDefaultItem(hMenu))
        PickDefault(Build);
    m_TopFirst = m_End = Build.Next;
    LetFolderAdd(Build, DFM_MERGECONTEXTMENU_TOP, Build.Index, m_End);
    Build.Next = m_End;

    RemoveDuplicates(Build, Behind);
    CleanSeparators(hMenu, Build.Index, Behind);
    if ((Build.Flags & CMF_DEFAULTONLY) && !HasDefaultItem(hMenu))
        return HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
    return MAKE_HRESULT(SEVERITY_SUCCESS, 0, m_End);
}

void CStandardContextMenu::AddDefaultPart(MENU_BUILD &Build)
{
    SFGAOF Attributes = 0;
    HMENU Source, Items;
    CLSID Class;

    Build.Next = DEFAULT_IDS;
    for (UINT i = 0; i < _countof(DefaultCommands); i++)
        Attributes |= DefaultCommands[i].Needs;
    if (FAILED(m_Folder->GetAttributesOf(m_Count, const_cast<PCUITEMID_CHILD_ARRAY>(m_Items), &Attributes)))
        return;
    if (!(Build.Flags & CMF_CANRENAME))
        Attributes &= ~SFGAO_CANRENAME;
    if ((Attributes & SFGAO_FILESYSTEM) && !(Build.Flags & CMF_DEFAULTONLY) && !ClipboardHasItems())
        Attributes &= ~SFGAO_FILESYSTEM;
    if (GetDesktopItemClass(m_FolderList, m_Count, const_cast<PCUITEMID_CHILD_ARRAY>(m_Items), Class) &&
        (IsEqualCLSID(Class, CLSID_UsersFilesFolder) || IsEqualCLSID(Class, ControlPanelStartupPage)))
    {
        Attributes &= ~SFGAO_HASPROPSHEET;
    }

    Source = LoadMenuW(shell32_hInstance, MAKEINTRESOURCEW(MENU_SHV_FILE));
    Items = GetSubMenu(Source, 0);
    for (int i = GetMenuItemCount(Items) - 1; i >= 0; i--)
    {
        MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE | MIIM_STRING };
        const DEFAULT_COMMAND *Command;
        WCHAR Text[100];

        Item.dwTypeData = Text;
        Item.cch = _countof(Text);
        if (!GetMenuItemInfoW(Items, i, TRUE, &Item))
            continue;
        if (Item.fType & MFT_SEPARATOR)
        {
            InsertSeparator(Build.Menu, Build.Index);
            continue;
        }
        Command = FindDefaultCommand(Item.wID);
        Item.wID += Build.First;
        if (!Command || !(Attributes & Command->Needs) || Item.wID > Build.Last ||
            !InsertMenuItemW(Build.Menu, Build.Index, TRUE, &Item))
        {
            continue;
        }
        ShellFrame::SetMenuVerbGlyph(Build.Menu, Item.wID, FALSE, Command->Verb);
        /* The late items come before the properties */
        if (Command->Id == IDM_PROPERTIES)
            Build.Behind++;
    }
    DestroyMenu(Source);
}

HRESULT CStandardContextMenu::LetFolderAdd(const MENU_BUILD &Build, UINT Message, UINT Index, UINT &End)
{
    QCMINFO Info = { Build.Menu, Index, Build.First + Build.Next, Build.Last, NULL };
    HRESULT hr;

    if (Info.idCmdFirst > Build.Last)
        return E_FAIL;
    hr = AskFolder(Message, Build.Flags, (LPARAM)&Info);
    if (SUCCEEDED(hr) && Info.idCmdFirst > Build.First + End)
        End = Info.idCmdFirst - Build.First;
    return hr;
}

/* The result is the place for the verbs: below the item at the top when that is the default one */
UINT CStandardContextMenu::AddHandlers(MENU_BUILD &Build)
{
    CSimpleArray<HANDLER_CLASS> Classes;
    UINT Place = Build.Index;

    for (UINT i = 0; i < m_KeyCount; i++)
        CollectHandlers(m_Keys[i], Classes);
    for (int i = Classes.GetSize() - 1; i >= 0 && Build.First + Build.Next <= Build.Last; i--)
    {
        WCHAR Verb[VERB_CHARACTERS];
        MENU_HANDLER New;
        HRESULT hr;

        if ((Build.Flags & CMF_DEFAULTONLY) && !CanChangeDefault(Classes[i].Class))
            continue;
        hr = SHELL_InitializeExtension(Classes[i].Class, m_Data ? (PCIDLIST_ABSOLUTE)NULL : m_FolderList, m_Data,
                                       Classes[i].Key, IID_PPV_ARG(IContextMenu, &New.Menu));
        if (FAILED(hr))
        {
            WARN("%s gives no menu: 0x%x\n", wine_dbgstr_guid(&Classes[i].Class), hr);
            continue;
        }
        if (m_Site)
            IUnknown_SetSite(New.Menu, m_Site);
        hr = New.Menu->QueryContextMenu(Build.Menu, Place, Build.First + Build.Next, Build.Last, Build.Flags);
        New.First = Build.Next;
        New.Count = SUCCEEDED(hr) ? min((UINT)HRESULT_CODE(hr), Build.Last - Build.First - Build.Next + 1) : 0;
        if (FAILED(hr) || !m_Handlers.Add(New))
        {
            IUnknown_SetSite(New.Menu, NULL);
            continue;
        }
        Build.Next += New.Count;
        for (UINT Id = 0; Id < New.Count; Id++)
        {
            *Verb = UNICODE_NULL;
            if (SUCCEEDED(New.Menu->GetCommandString(Id, GCS_VERBW, NULL, (LPSTR)Verb, _countof(Verb))) && *Verb)
                ShellFrame::SetMenuVerbGlyph(Build.Menu, Build.First + New.First + Id, FALSE, Verb);
        }
        if (Place == Build.Index && GetMenuDefaultItem(Build.Menu, TRUE, 0) == 0)
            Place++;
    }
    return Place;
}

/* The verbs of a later key go in front until one of them is the default */
void CStandardContextMenu::AddVerbs(MENU_BUILD &Build, UINT Top)
{
    UINT Place = Top;

    for (UINT i = 0; i < m_KeyCount; i++)
    {
        if (!HasDefaultItem(Build.Menu))
            Place = Top;
        AddVerbsOfKey(Build, m_Keys[i], Place);
    }
}

void CStandardContextMenu::AddVerbsOfKey(MENU_BUILD &Build, HKEY Key, UINT &Place)
{
    const BOOL OnlyDefault = (Build.Flags & CMF_DEFAULTONLY) != 0;
    const BOOL OnlyCount = OnlyDefault && HasDefaultItem(Build.Menu);
    CSimpleArray<CStringW> Names;
    BOOL CanBeDefault;
    CRegKey Shell;

    if (Shell.Open(Key, L"shell", KEY_READ))
        return;
    CanBeDefault = CollectVerbs(Shell, Build.Flags, Names) && !HasDefaultItem(Build.Menu) &&
                   !(Build.Flags & (CMF_NODEFAULT | CMF_DONOTPICKDEFAULT));
    /* FIXME: without items the first verb is the default one as well, but the view does not ask for its own menu without a default */
    CanBeDefault = CanBeDefault && (m_Count || OnlyDefault);

    for (int i = 0; i < Names.GetSize() && Build.First + Build.Next <= Build.Last; i++)
    {
        MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE | MIIM_STATE | MIIM_STRING };
        MENU_VERB New = { Names[i], Key, FALSE };
        WCHAR Text[VERB_TEXT_CHARACTERS], Position[20];
        EXPCMDSTATE State = ECS_ENABLED;
        DWORD Size = sizeof(Position);
        CRegKey Verb;
        BOOL Shown, Late;
        UINT At, Count = 0;

        if (Verb.Open(Shell, Names[i], KEY_READ) ||
            (!(Build.Flags & CMF_DISABLEDVERBS) && RegValueExists(Verb, L"LegacyDisable")))
        {
            continue;
        }
        Shown = !OnlyCount && !IsHidden(Verb, Names[i], Build.Flags, State);
        if (Shown && (RegGetDword(Verb, NULL, L"CommandFlags", 0) & ECF_ISSEPARATOR))
        {
            InsertSeparator(Build.Menu, Place++);
            Shown = FALSE;
        }
        if (Shown && !(Build.Flags & CMF_OPTIMIZEFORINVOKE))
            Shown = GetVerbText(Verb, Names[i], Text, _countof(Text));
        if (!m_Verbs.Add(New))
            return;
        Item.wID = Build.First + Build.Next++;
        if (!Shown)
            continue;

        Late = !OnlyDefault && !RegGetValueW(Verb, NULL, L"Position", RRF_RT_REG_SZ, NULL, Position, &Size) &&
               !_wcsicmp(Position, L"Bottom");
        At = Late ? GetMenuItemCount(Build.Menu) - Build.Behind : Place;
        if (RegValueExists(Verb, L"SeparatorBefore"))
            InsertSeparator(Build.Menu, At++);
        Item.fState = (State & ECS_DISABLED ? MFS_DISABLED : 0) | (State & ECS_CHECKED ? MFS_CHECKED : 0);
        Item.dwTypeData = Build.Flags & CMF_OPTIMIZEFORINVOKE ? const_cast<PWSTR>((PCWSTR)Names[i]) : Text;
        Item.hSubMenu = OnlyDefault ? NULL : CreateCascade(Build, Verb, Count);
        if (Item.hSubMenu)
            Item.fMask |= MIIM_SUBMENU;
        if (InsertMenuItemW(Build.Menu, At, TRUE, &Item))
        {
            At++;
            SetVerbPicture(Build.Menu, Item.wID, Verb, Names[i]);
            if (CanBeDefault && !(State & ECS_DISABLED) && !RegValueExists(Verb, L"NeverDefault"))
                SetMenuDefaultItem(Build.Menu, Item.wID, FALSE);
            CanBeDefault = FALSE;
        }
        else if (Item.hSubMenu)
        {
            DestroyMenu(Item.hSubMenu);
        }
        if (RegValueExists(Verb, L"SeparatorAfter"))
            InsertSeparator(Build.Menu, At++);
        if (!Late)
            Place = At;
    }
}

/* The submenu of SubCommands or ExtendedSubCommandsKey, NULL for a plain verb */
HMENU CStandardContextMenu::CreateCascade(MENU_BUILD &Build, HKEY Verb, UINT &Count)
{
    WCHAR Target[MAX_PATH] = L"", Name[VERBKEY_CCHMAX];
    DWORD Size = 0, TargetSize = sizeof(Target);
    CComHeapPtr<WCHAR> List;
    HKEY Key = NULL;
    HMENU Menu;

    if (!RegGetValueW(Verb, NULL, L"SubCommands", RRF_RT_REG_SZ, NULL, NULL, &Size))
    {
        Size += sizeof(WCHAR);
        if (!List.AllocateBytes(Size) || RegGetValueW(Verb, NULL, L"SubCommands", RRF_RT_REG_SZ, NULL, List, &Size))
            return NULL;
    }
    if (List && *List)
    {
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CommandStore",
                          0, KEY_READ, &Key))
        {
            return NULL;
        }
    }
    else if (!RegGetValueW(Verb, NULL, L"ExtendedSubCommandsKey", RRF_RT_REG_SZ, NULL, Target, &TargetSize) && *Target)
    {
        if (RegOpenKeyExW(HKEY_CLASSES_ROOT, Target, 0, KEY_READ, &Key))
            return NULL;
    }
    else if (!List || !RegKeyExists(Verb, L"shell") || !(Key = SHRegDuplicateHKey(Verb)))
    {
        return NULL;
    }

    Menu = CreatePopupMenu();
    if (!Menu || !m_CascadeKeys.Add(Key))
    {
        if (Menu)
            DestroyMenu(Menu);
        RegCloseKey(Key);
        return NULL;
    }

    if (List && *List)
    {
        PWSTR Context = NULL;

        /* The first name that is not in the store ends the list */
        for (PWSTR Entry = wcstok_s(List, L";", &Context); Entry && Count < CASCADE_COMMANDS; Entry = wcstok_s(NULL, L";", &Context))
        {
            while (*Entry == L' ')
                Entry++;
            if (!wcscmp(Entry, L"|"))
                InsertSeparator(Menu, GetMenuItemCount(Menu));
            else if (*Entry && !AddSubVerb(Build, Menu, Key, Entry, Count))
                break;
        }
    }
    else
    {
        CRegKey Shell;

        if (!Shell.Open(Key, L"shell", KEY_READ))
        {
            for (UINT i = 0; Count < CASCADE_COMMANDS; i++)
            {
                LSTATUS Error;

                Size = _countof(Name);
                Error = RegEnumKeyExW(Shell, i, Name, &Size, NULL, NULL, NULL, NULL);
                if (Error && Error != ERROR_MORE_DATA)
                    break;
                if (!Error)
                    AddSubVerb(Build, Menu, Key, Name, Count);
            }
        }
    }
    CleanSeparators(Menu, 0, 0);
    return Menu;
}

/* The result is whether the key has the verb */
BOOL CStandardContextMenu::AddSubVerb(MENU_BUILD &Build, HMENU Menu, HKEY Key, PCWSTR Name, UINT &Count)
{
    MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE | MIIM_STATE | MIIM_STRING };
    MENU_VERB New = { Name, Key, TRUE };
    WCHAR Text[VERB_TEXT_CHARACTERS];
    EXPCMDSTATE State = ECS_ENABLED;
    CRegKey Verb;
    DWORD Flags;

    if (Verb.Open(Key, CStringW(L"shell\\") + Name, KEY_READ))
        return FALSE;
    if (Build.First + Build.Next > Build.Last ||
        (!(Build.Flags & CMF_DISABLEDVERBS) && RegValueExists(Verb, L"LegacyDisable")) ||
        IsHidden(Verb, Name, Build.Flags, State))
    {
        return TRUE;
    }
    Flags = RegGetDword(Verb, NULL, L"CommandFlags", 0);
    if (Flags & ECF_ISSEPARATOR)
    {
        InsertSeparator(Menu, GetMenuItemCount(Menu));
        return TRUE;
    }
    if (!GetVerbText(Verb, Name, Text, _countof(Text)) || !m_Verbs.Add(New))
        return TRUE;
    Item.wID = Build.First + Build.Next++;
    Item.fState = (State & ECS_DISABLED ? MFS_DISABLED : 0) | (State & ECS_CHECKED ? MFS_CHECKED : 0);
    Item.dwTypeData = Text;
    if ((Flags & ECF_SEPARATORBEFORE) || RegValueExists(Verb, L"SeparatorBefore"))
        InsertSeparator(Menu, GetMenuItemCount(Menu));
    Count++;
    Item.hSubMenu = CreateCascade(Build, Verb, Count);
    if (Item.hSubMenu)
        Item.fMask |= MIIM_SUBMENU;
    if (InsertMenuItemW(Menu, GetMenuItemCount(Menu), TRUE, &Item))
        SetVerbPicture(Menu, Item.wID, Verb, Name);
    else if (Item.hSubMenu)
        DestroyMenu(Item.hSubMenu);
    if ((Flags & ECF_SEPARATORAFTER) || RegValueExists(Verb, L"SeparatorAfter"))
        InsertSeparator(Menu, GetMenuItemCount(Menu));
    return TRUE;
}

BOOL CStandardContextMenu::IsHidden(HKEY Verb, PCWSTR Name, UINT Flags, EXPCMDSTATE &State)
{
    const BOOL ForInvoke = (Flags & CMF_OPTIMIZEFORINVOKE) != 0;
    DWORD Policy;
    CLSID Class;

    if (!_wcsicmp(Name, L"printto") || RegValueExists(Verb, L"ProgrammaticAccessOnly") ||
        (!(Flags & CMF_EXTENDEDVERBS) && RegValueExists(Verb, L"Extended")) ||
        (RegValueExists(Verb, L"OnlyInBrowserWindow") && !IsInBrowserWindow(m_Site)))
    {
        return TRUE;
    }
    /* FIXME: the class keys have no OnlyInBrowserWindow for this verb */
    if (!ForInvoke && !_wcsicmp(Name, L"opennewwindow") && !IsInBrowserWindow(m_Site))
        return TRUE;
    if (!ForInvoke && (!_wcsicmp(Name, L"explore") || !_wcsicmp(Name, L"find") || !_wcsicmp(Name, L"search")) &&
        GetDesktopItemClass(m_FolderList, m_Count, const_cast<PCUITEMID_CHILD_ARRAY>(m_Items), Class) && IsBuiltInDesktopIcon(Class))
    {
        return TRUE;
    }
    Policy = RegGetDword(Verb, NULL, L"SuppressionPolicy", 0);
    if (Policy && SHRestricted((RESTRICTIONS)Policy))
        return TRUE;
    /* TODO: AppliesTo */
    /* TODO: take the state of an ExplorerCommandHandler verb from IExplorerCommand::GetState */
    return SUCCEEDED(GetHandledState(Verb, Name, State)) && (State & ECS_HIDDEN);
}

HRESULT CStandardContextMenu::GetHandledState(HKEY Verb, PCWSTR Name, EXPCMDSTATE &State)
{
    CComPtr<IExplorerCommandState> Handler;
    CComPtr<IShellItemArray> Items;
    CComPtr<IPropertyBag> Bag;
    CLSID Class;
    HRESULT hr;

    hr = ReadClassId(Verb, NULL, L"CommandStateHandler", Class);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(Class, NULL, CLSCTX_ALL, IID_PPV_ARG(IExplorerCommandState, &Handler));
    if (FAILED(hr))
        return hr;

    CScopedSetObjectWithSite Site(Handler, AsSite());
    SHCreatePropertyBagOnRegKey(Verb, NULL, STGM_READ, IID_PPV_ARG(IPropertyBag, &Bag));
    IUnknown_InitializeCommand(Handler, Name, Bag);
    GetItemArray(Items);
    return Handler->GetState(Items, TRUE, &State);
}

/* FALSE stands for a verb that cannot be shown because its text is too long */
BOOL CStandardContextMenu::GetVerbText(HKEY Verb, PCWSTR Name, PWSTR Text, UINT Count)
{
    static const struct { PCWSTR Verb; UINT Text; } Known[] =
    {
        { L"open", IDS_OPEN_VERB }, { L"explore", IDS_EXPLORE_VERB }, { L"opennewwindow", IDS_OPEN_NEW_WINDOW_VERB },
        { L"edit", IDS_EDIT_VERB }, { L"print", IDS_PRINT_VERB }, { L"runas", IDS_RUNAS_VERB }, { L"openas", IDS_OPEN_VERB },
        { L"find", IDS_FIND_VERB },
    };
    static const PCWSTR Values[] = { L"MUIVerb", NULL };
    WCHAR Value[1024];

    if (SUCCEEDED(SHELL_GetExplorerCommandTitle(Verb, m_Data, m_FolderList, Text, Count)))
        return TRUE;
    for (UINT i = 0; i < _countof(Values); i++)
    {
        DWORD Size = sizeof(Value);
        const LSTATUS Error = RegGetValueW(Verb, NULL, Values[i], RRF_RT_REG_SZ, NULL, Value, &Size);

        if (Error == ERROR_MORE_DATA)
            return FALSE;
        if (Error || !*Value)
            continue;
        if (*Value != L'@')
            return SUCCEEDED(StringCchCopyW(Text, Count, Value));
        if (SUCCEEDED(SHLoadIndirectString(Value, Text, Count, NULL)) && *Text)
            return TRUE;
    }
    for (UINT i = 0; i < _countof(Known); i++)
    {
        if (!_wcsicmp(Name, Known[i].Verb) && LoadStringW(shell32_hInstance, Known[i].Text, Text, Count))
            return TRUE;
    }
    return SUCCEEDED(StringCchPrintfW(Text, Count, L"&%s", Name));
}

void CStandardContextMenu::SetVerbPicture(HMENU Menu, UINT Id, HKEY Verb, PCWSTR Name)
{
    MENUITEMINFOW Item = { sizeof(Item), MIIM_BITMAP };
    WCHAR Path[MAX_PATH + 16];
    DWORD Size = sizeof(Path);
    HICON Icon = NULL;
    int Index;

    if (ShellFrame::SetMenuVerbGlyph(Menu, Id, FALSE, Name))
        return;
    /* TODO: take the icon of an ExplorerCommandHandler verb from IExplorerCommand::GetIcon */
    if (RegGetValueW(Verb, NULL, L"Icon", RRF_RT_REG_SZ, NULL, Path, &Size) || !*Path)
        return;
    Index = PathParseIconLocationW(Path);
    ExtractIconExW(Path, Index, NULL, &Icon, 1);
    if (!Icon)
        return;
    Item.hbmpItem = CreateMenuItemBitmap(Icon);
    DestroyIcon(Icon);
    if (Item.hbmpItem && (!SetMenuItemInfoW(Menu, Id, FALSE, &Item) || !m_Bitmaps.Add(Item.hbmpItem)))
        DeleteObject(Item.hbmpItem);
}

/* The folder can name a command of the default part. Otherwise the item at the top is the one, if a handler or a class added it */
void CStandardContextMenu::PickDefault(const MENU_BUILD &Build)
{
    MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE };
    WPARAM Command = 0;

    if (SUCCEEDED(AskFolder(DFM_GETDEFSTATICID, 0, (LPARAM)&Command)) && Command && m_DefaultEnd)
    {
        for (UINT i = 0; i < _countof(DefaultCommands); i++)
        {
            if (DefaultCommands[i].FolderCommand == (UINT)Command &&
                SetMenuDefaultItem(Build.Menu, Build.First + DefaultCommands[i].Id, FALSE))
            {
                return;
            }
        }
    }
    if (!(Build.Flags & CMF_DONOTPICKDEFAULT) && GetMenuItemInfoW(Build.Menu, 0, TRUE, &Item) && !(Item.fType & MFT_SEPARATOR) &&
        Item.wID >= Build.First + m_FolderEnd && Item.wID < Build.First + Build.Next)
    {
        SetMenuDefaultItem(Build.Menu, 0, TRUE);
    }
}

/* The first item of a verb stays, and so does the default item */
void CStandardContextMenu::RemoveDuplicates(const MENU_BUILD &Build, int Behind)
{
    CSimpleArray<CStringW> Verbs;

    for (int i = (int)Build.Index; i < GetMenuItemCount(Build.Menu) - Behind; i++)
    {
        MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE };
        WCHAR Verb[VERB_CHARACTERS] = L"";

        if (!GetMenuItemInfoW(Build.Menu, i, TRUE, &Item) || (Item.fType & MFT_SEPARATOR) || Item.wID < Build.First ||
            Item.wID >= Build.First + Build.Next ||
            GetCommandString(Item.wID - Build.First, GCS_VERBW, NULL, (LPSTR)Verb, _countof(Verb)) != S_OK || !*Verb)
        {
            continue;
        }
        if (!HasVerb(Verbs, Verb))
            Verbs.Add(Verb);
        else if (GetMenuDefaultItem(Build.Menu, TRUE, 0) != (UINT)i && DeleteMenu(Build.Menu, i, MF_BYPOSITION))
            i--;
    }
}

/* None at the ends of the menu, and never two in a row. The items of the caller stay as they are */
void CStandardContextMenu::CleanSeparators(HMENU Menu, UINT Index, int Behind)
{
    int i = GetMenuItemCount(Menu) - Behind;
    BOOL Wanted = Behind && !IsSeparator(Menu, i);

    while (--i >= (int)Index)
    {
        if (!IsSeparator(Menu, i))
            Wanted = TRUE;
        else if (!Wanted)
            DeleteMenu(Menu, i, MF_BYPOSITION);
        else
            Wanted = FALSE;
    }
    if (GetMenuItemCount(Menu) - Behind > (int)Index && IsSeparator(Menu, Index) && (!Index || IsSeparator(Menu, Index - 1)))
        DeleteMenu(Menu, Index, MF_BYPOSITION);
}

/* Running a command */

STDMETHODIMP CStandardContextMenu::InvokeCommand(LPCMINVOKECOMMANDINFO lpcmi)
{
    CMINVOKECOMMANDINFOEX Info = {};
    WCHAR Name[VERB_CHARACTERS];

    if (!lpcmi || lpcmi->cbSize < sizeof(*lpcmi))
        return E_INVALIDARG;
    CopyMemory(&Info, lpcmi, min(sizeof(Info), (size_t)lpcmi->cbSize));
    Info.cbSize = min(sizeof(Info), (size_t)lpcmi->cbSize);
    if (IsUnicode(Info) && !IS_INTRESOURCE(Info.lpVerbW))
    {
        if (FAILED(StringCchCopyW(Name, _countof(Name), Info.lpVerbW)))
            return E_INVALIDARG;
    }
    else if (IS_INTRESOURCE(Info.lpVerb))
        return RunNumber(Info, LOWORD(Info.lpVerb));
    else if (!SHAnsiToUnicode(Info.lpVerb, Name, _countof(Name)))
        return E_INVALIDARG;
    return RunName(Info, Name);
}

MENU_HANDLER *CStandardContextMenu::FindHandler(UINT Offset)
{
    for (int i = 0; i < m_Handlers.GetSize(); i++)
    {
        if (Offset >= m_Handlers[i].First && Offset - m_Handlers[i].First < m_Handlers[i].Count)
            return &m_Handlers[i];
    }
    return NULL;
}

HRESULT CStandardContextMenu::RunNumber(CMINVOKECOMMANDINFOEX &Info, UINT Offset)
{
    MENU_HANDLER *Handler = FindHandler(Offset);

    if (Handler)
        return RunHandler(Info, *Handler, Offset - Handler->First);
    if (Offset < m_DefaultEnd)
        return RunDefaultCommand(Info, Offset);
    if (Offset < m_FolderEnd)
        return RunFolderCommand(Info, Offset - m_DefaultEnd);
    if (Offset >= m_VerbFirst && Offset < m_TopFirst)
        return RunVerb(Info, m_Verbs[Offset - m_VerbFirst]);
    if (Offset >= m_TopFirst && Offset < m_End)
        return RunFolderCommand(Info, Offset - m_TopFirst);
    /* FIXME: the background menu of a view passes its own numbers on */
    if (Offset == FCIDM_SHVIEW_NEWFOLDER)
        return CreateFolder(Info.hwnd);
    /* TODO: FCIDM_SHVIEW_UNDO */
    return Offset >= VIEW_COMMANDS ? RunDefaultCommand(Info, Offset - VIEW_COMMANDS) : E_INVALIDARG;
}

HRESULT CStandardContextMenu::RunName(CMINVOKECOMMANDINFOEX &Info, PWSTR Name)
{
    int Command = -1;

    for (UINT i = 0; i < _countof(DefaultCommands); i++)
    {
        if (!_wcsicmp(Name, DefaultCommands[i].Verb))
            return RunDefaultCommand(Info, DefaultCommands[i].Id);
    }
    if (*Name && SUCCEEDED(AskFolder(DFM_MAPCOMMANDNAME, (WPARAM)&Command, (LPARAM)Name)) && !HIWORD(Command))
        return RunFolderCommand(Info, Command);
    /* FIXME: a handler has to get the name itself, but some of ours take the pointer for a number */
    for (int i = 0; i < m_Handlers.GetSize(); i++)
    {
        MENU_HANDLER &Handler = m_Handlers[i];

        for (UINT Id = 0; Id < Handler.Count; Id++)
        {
            CHAR Narrow[VERB_CHARACTERS] = "";
            WCHAR Verb[VERB_CHARACTERS] = L"";

            if ((FAILED(Handler.Menu->GetCommandString(Id, GCS_VERBW, NULL, (LPSTR)Verb, _countof(Verb))) || !*Verb) &&
                SUCCEEDED(Handler.Menu->GetCommandString(Id, GCS_VERBA, NULL, Narrow, _countof(Narrow))))
            {
                SHAnsiToUnicode(Narrow, Verb, _countof(Verb));
            }
            if (*Verb && !_wcsicmp(Verb, Name))
                return RunHandler(Info, Handler, Id);
        }
    }
    for (int i = 0; i < m_Verbs.GetSize(); i++)
    {
        if (!m_Verbs[i].Nested && !m_Verbs[i].Name.CompareNoCase(Name))
            return RunVerb(Info, m_Verbs[i]);
    }
    if (!_wcsicmp(Name, CMDSTR_NEWFOLDERW))
        return CreateFolder(Info.hwnd);
    return m_Handlers.GetSize() || m_Verbs.GetSize() ? HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION) : E_INVALIDARG;
}

HRESULT CStandardContextMenu::RunHandler(CMINVOKECOMMANDINFOEX &Info, MENU_HANDLER &Handler, UINT Command)
{
    Info.lpVerb = MAKEINTRESOURCEA(Command);
    Info.lpVerbW = MAKEINTRESOURCEW(Command);
    return Handler.Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Info);
}

HRESULT CStandardContextMenu::RunFolderCommand(CMINVOKECOMMANDINFOEX &Info, UINT Command)
{
    FOLDER_INVOKE_INFO Folder = { sizeof(Folder), Info.fMask, 0, m_First, m_DefaultEnd, (LPCMINVOKECOMMANDINFO)&Info, m_Site };
    CComHeapPtr<WCHAR> Wide;
    HRESULT hr;

    if (Command != DFM_CMD_LINK)
    {
        if (IsUnicode(Info) && Info.lpParametersW)
            Folder.lParam = (LPARAM)Info.lpParametersW;
        else if (Info.lpParameters && __SHCloneStrAtoW(&Wide, Info.lpParameters))
            Folder.lParam = (LPARAM)(PWSTR)Wide;
    }
    hr = AskFolder(DFM_INVOKECOMMANDEX, Command, (LPARAM)&Folder);
    return hr == E_NOTIMPL ? AskFolder(DFM_INVOKECOMMAND, Command, Folder.lParam) : hr;
}

/* The folder hears of these commands first, and S_FALSE leaves them to the menu */
HRESULT CStandardContextMenu::RunDefaultCommand(CMINVOKECOMMANDINFOEX &Info, UINT Id)
{
    const DEFAULT_COMMAND *Command = FindDefaultCommand(Id);
    HRESULT hr;

    if (!Command && Id != COMMAND_LINKHERE)
        return E_INVALIDARG;
    if (Info.cbSize >= sizeof(Info) && (Info.fMask & CMIC_MASK_PTINVOKE) && m_Data)
        DataObject_SetOffset(m_Data, &Info.ptInvoke);
    if (HasFolderCallback())
    {
        hr = RunFolderCommand(Info, Command ? Command->FolderCommand : DFM_CMD_PASTELINK);
        /* FIXME: a failure has to end the other commands as well, but the folder of the drives fails them all */
        if (hr == S_OK || (hr != S_FALSE && (Id == IDM_DELETE || Id == IDM_PROPERTIES)))
            return hr;
    }
    switch (Id)
    {
        case IDM_CUT:
        case IDM_COPY:
            return CopyItems(Id == IDM_CUT);
        case IDM_INSERT:
        case COMMAND_LINKHERE:
            return PasteItems(Info, Id == COMMAND_LINKHERE);
        case IDM_CREATELINK:
            return LinkItems(Info);
        case IDM_DELETE:
            return DeleteItems(Info);
        case IDM_RENAME:
            return RenameItem();
        default:
            return SHELL32_ShowPropertiesDialog(m_Data);
    }
}

HRESULT CStandardContextMenu::CopyItems(BOOL Cut)
{
    CComPtr<IShellFolderView> View;
    HRESULT hr;

    if (!m_Count || !m_Data)
        return E_FAIL;
    DataObj_SetDWORD(m_Data, RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT), Cut ? DROPEFFECT_MOVE : DROPEFFECT_COPY | DROPEFFECT_LINK);
    if (m_Site && SUCCEEDED(IUnknown_QueryService(m_Site, SID_SFolderView, IID_PPV_ARG(IShellFolderView, &View))))
        View->SetPoints(m_Data);
    hr = OleSetClipboard(m_Data);
    if (SUCCEEDED(hr) && View)
        View->SetClipboard(Cut);
    return SUCCEEDED(hr) ? S_OK : hr;
}

HRESULT CStandardContextMenu::PasteItems(const CMINVOKECOMMANDINFOEX &Info, BOOL Link)
{
    CComPtr<IDataObject> Data;
    CComPtr<IDropTarget> Target;
    DWORD Effect, Keys = 0;
    HRESULT hr;

    hr = OleGetClipboard(&Data);
    if (FAILED(hr))
        return hr;
    Effect = DataObj_GetDWORD(Data, RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT), DROPEFFECT_NONE);
    if (Link || (Effect & (DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK)) == DROPEFFECT_LINK)
        Keys = MK_CONTROL | MK_SHIFT;
    else if (Effect & DROPEFFECT_COPY)
        Keys = MK_CONTROL;
    else if (Effect & DROPEFFECT_MOVE)
        Keys = MK_SHIFT;

    if (m_Count)
        hr = m_Folder->GetUIObjectOf(NULL, 1, const_cast<PCUITEMID_CHILD_ARRAY>(m_Items), IID_NULL_PPV_ARG(IDropTarget, &Target));
    else
        hr = m_Folder->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &Target));
    if (FAILED(hr))
        return hr;
    if (!Link && m_Site && Info.hwnd && !(Info.fMask & CMIC_MASK_NOASYNC))
        CFSDropTarget::SimulateClipboardPaste(Target, Data, Keys);
    else
        SHSimulateDrop(Target, Data, Keys, NULL, NULL);
    return S_OK;
}

static HRESULT SaveLink(PCIDLIST_ABSOLUTE Target, PCWSTR File)
{
    CComPtr<IPersistStream> Persist;
    CComPtr<IShellLinkW> Link;
    CComPtr<IStream> Stream;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link));
    if (SUCCEEDED(hr))
        hr = Link->SetIDList(Target);
    if (SUCCEEDED(hr))
        hr = Link->QueryInterface(IID_PPV_ARG(IPersistStream, &Persist));
    if (SUCCEEDED(hr))
        hr = SHCreateStreamOnFileW(File, STGM_WRITE | STGM_SHARE_EXCLUSIVE, &Stream);
    return SUCCEEDED(hr) ? Persist->Save(Stream, FALSE) : hr;
}

/* The link is complete before it gets its name, which is the first free one */
static HRESULT CreateDriveLinkOnDesktop(IShellFolder *Folder, PCIDLIST_ABSOLUTE Parent, PCUITEMID_CHILD Drive)
{
    WCHAR Directory[MAX_PATH], Name[MAX_PATH], Suffix[40], Temporary[MAX_PATH], Path[MAX_PATH];
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Target;
    PWSTR End = Name;
    DWORD Error;
    HRESULT hr;

    hr = SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, Directory);
    if (SUCCEEDED(hr))
        hr = DisplayNameOfW(Folder, Drive, SHGDN_NORMAL | SHGDN_INFOLDER, Name, _countof(Name));
    if (SUCCEEDED(hr))
        hr = SHILCombine(Parent, Drive, &Target);
    if (FAILED(hr))
        return hr;
    for (PCWSTR Next = Name; *Next; Next++)
    {
        if (!wcschr(INVALID_FILETITLE_CHARACTERSW, *Next))
            *End++ = *Next;
    }
    *End = UNICODE_NULL;
    if (!*Name || !PathAddBackslashW(Directory))
        return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
    if (LoadStringW(shell32_hInstance, IDS_LNK_FILE, Suffix, _countof(Suffix)) &&
        (FAILED(StringCchCatW(Name, _countof(Name), L" - ")) || FAILED(StringCchCatW(Name, _countof(Name), Suffix))))
    {
        return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
    }
    if (!GetTempFileNameW(Directory, L"lnk", 0, Temporary))
        return HRESULT_FROM_WIN32(GetLastError());

    hr = SaveLink(Target, Temporary);
    for (UINT Number = 1; SUCCEEDED(hr) && Number <= 1000; Number++)
    {
        hr = StringCchPrintfW(Path, _countof(Path), Number == 1 ? L"%s%s.lnk" : L"%s%s (%u).lnk", Directory, Name, Number);
        if (FAILED(hr))
            break;
        if (MoveFileW(Temporary, Path))
        {
            SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, Path, NULL);
            return S_OK;
        }
        Error = GetLastError();
        if ((Error != ERROR_ALREADY_EXISTS && Error != ERROR_FILE_EXISTS) || Number == 1000)
            hr = HRESULT_FROM_WIN32(Error);
    }
    DeleteFileW(Temporary);
    return hr;
}

HRESULT CStandardContextMenu::LinkItems(const CMINVOKECOMMANDINFOEX &Info)
{
    CComPtr<IDropTarget> Target;
    HRESULT hr;
    int Answer;

    if (!m_Count || !m_Data)
        return E_FAIL;
    /* Nothing can be written next to a drive */
    if (m_Count == 1 && m_FolderList && _ILIsMyComputer(m_FolderList) && _ILIsPidlSimple(m_FolderList) &&
        _ILIsPidlSimple(m_Items[0]) && _ILIsDrive(m_Items[0]))
    {
        if (!(Info.fMask & CMIC_MASK_FLAG_NO_UI))
        {
            Answer = ShellMessageBoxW(shell32_hInstance, Info.hwnd ? Info.hwnd : m_Window, MAKEINTRESOURCEW(IDS_DRIVE_SHORTCUT_PROMPT),
                                      MAKEINTRESOURCEW(IDS_DRIVE_SHORTCUT_TITLE), MB_YESNO | MB_ICONQUESTION);
            if (Answer != IDYES)
                return Answer == IDNO ? S_OK : E_FAIL;
        }
        return CreateDriveLinkOnDesktop(m_Folder, m_FolderList, m_Items[0]);
    }
    hr = m_Folder->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &Target));
    if (FAILED(hr))
        return hr;
    SHSimulateDrop(Target, m_Data, MK_CONTROL | MK_SHIFT, NULL, NULL);
    return S_OK;
}

HRESULT CStandardContextMenu::DeleteItems(const CMINVOKECOMMANDINFOEX &Info)
{
    CComPtr<IDropTarget> Target;
    HRESULT hr;

    if (!m_Count || !m_Data)
        return E_FAIL;
    hr = CRecyclerDropTarget_CreateInstance(IID_PPV_ARG(IDropTarget, &Target));
    if (FAILED(hr))
        return hr;
    SHSimulateDrop(Target, m_Data, KeysOfInvoke(Info) & MK_SHIFT, NULL, NULL);
    return S_OK;
}

HRESULT CStandardContextMenu::RenameItem()
{
    CComPtr<IShellView> View;
    HRESULT hr;

    if (!m_Count)
        return E_FAIL;
    hr = GetViewOfSite(m_Site, View);
    return SUCCEEDED(hr) ? View->SelectItem(m_Items[0], SVSI_DESELECTOTHERS | SVSI_EDIT | SVSI_ENSUREVISIBLE | SVSI_FOCUSED | SVSI_SELECT) : hr;
}

HRESULT CStandardContextMenu::CreateFolder(HWND Owner)
{
    WCHAR Parent[MAX_PATH], Name[80], Path[MAX_PATH];
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> List;
    CComPtr<IShellView> View;
    int Error;

    if (!m_FolderList || !SHGetPathFromIDListW(m_FolderList, Parent) ||
        !LoadStringW(shell32_hInstance, IDS_NEWFOLDER, Name, _countof(Name)) ||
        !PathYetAnotherMakeUniqueName(Path, Parent, NULL, Name))
    {
        return E_FAIL;
    }
    Error = SHCreateDirectory(Owner, Path);
    if (Error)
        return HRESULT_FROM_WIN32(Error);
    SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW | SHCNF_FLUSH, Path, NULL);
    if (m_Site && SUCCEEDED(IUnknown_QueryService(m_Site, SID_SFolderView, IID_PPV_ARG(IShellView, &View))) &&
        SUCCEEDED(SHILCreateFromPathW(Path, &List, NULL)))
    {
        View->SelectItem(ILFindLastID(List), SVSI_DESELECTOTHERS | SVSI_EDIT | SVSI_ENSUREVISIBLE | SVSI_FOCUSED | SVSI_SELECT);
    }
    return S_OK;
}

HRESULT CStandardContextMenu::GetItemArray(CComPtr<IShellItemArray> &Array)
{
    PCIDLIST_ABSOLUTE Folder = m_FolderList;

    if (m_Data)
        return SHCreateShellItemArrayFromDataObject(m_Data, IID_PPV_ARG(IShellItemArray, &Array));
    return Folder ? SHCreateShellItemArrayFromIDLists(1, &Folder, &Array) : E_FAIL;
}

/* A verb can open its item in the window that shows the menu. The window has other flags while it shows its tree */
DWORD CStandardContextMenu::GetBrowseFlags(HKEY Verb)
{
    CComPtr<ICommDlgBrowser> Dialog;
    CComPtr<IShellBrowser> Browser;
    HWND Tree = NULL;

    if (!m_Site || FAILED(IUnknown_QueryService(m_Site, SID_IShellBrowser, IID_PPV_ARG(IShellBrowser, &Browser))))
        return 0;
    if (FAILED(Browser->GetControlWindow(FCW_TREE, &Tree)))
        Tree = NULL;
    if (Tree && SUCCEEDED(Browser->QueryInterface(IID_PPV_ARG(ICommDlgBrowser, &Dialog))))
        return 0;
    return RegGetDword(Verb, NULL, Tree ? L"ExplorerFlags" : L"BrowserFlags", 0);
}

HRESULT CStandardContextMenu::BrowseTo(PCUITEMID_CHILD Item, DWORD Flags)
{
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> List;
    CComPtr<IShellBrowser> Browser;
    HRESULT hr;

    hr = IUnknown_QueryService(m_Site, SID_IShellBrowser, IID_PPV_ARG(IShellBrowser, &Browser));
    if (SUCCEEDED(hr))
        hr = SHILCombine(m_FolderList, Item, &List);
    return SUCCEEDED(hr) ? Browser->BrowseObject(List, Flags & ~SBSP_RELATIVE) : hr;
}

/* The objects that can stand for a command, in the order in which they are asked */
HRESULT CStandardContextMenu::RunVerbObject(CMINVOKECOMMANDINFOEX &Info, const MENU_VERB &Entry, HKEY Verb, BOOL &Done)
{
    POINTL *Point = Info.fMask & CMIC_MASK_PTINVOKE ? (POINTL *)&Info.ptInvoke : NULL;
    CComPtr<IExplorerCommand> Explorer;
    CComPtr<IExecuteCommand> Execute;
    CComPtr<IShellItemArray> Items;
    CComPtr<IDropTarget> Target;
    CComPtr<IPropertyBag> Bag;
    CLSID Class;
    HRESULT hr;

    C_ASSERT(sizeof(POINT) == sizeof(POINTL));
    Done = TRUE;
    SHCreatePropertyBagOnRegKey(Verb, NULL, STGM_READ, IID_PPV_ARG(IPropertyBag, &Bag));
    if (SUCCEEDED(ReadClassId(Verb, L"command", L"DelegateExecute", Class)) &&
        SUCCEEDED(CoCreateInstance(Class, NULL, CLSCTX_ALL, IID_PPV_ARG(IExecuteCommand, &Execute))))
    {
        if (m_Data)
            return InvokeIExecuteCommandWithDataObject(Execute, Entry.Name, Bag, m_Data, &Info, AsSite());
        hr = GetItemArray(Items);
        return SUCCEEDED(hr) ? InvokeIExecuteCommand(Execute, Entry.Name, Bag, Items, &Info, AsSite()) : hr;
    }
    if (SUCCEEDED(ReadClassId(Verb, NULL, L"ExplorerCommandHandler", Class)) &&
        SUCCEEDED(CoCreateInstance(Class, NULL, CLSCTX_ALL, IID_PPV_ARG(IExplorerCommand, &Explorer))))
    {
        CScopedSetObjectWithSite Site(Explorer, AsSite());

        IUnknown_InitializeCommand(Explorer, Entry.Name, Bag);
        hr = GetItemArray(Items);
        return SUCCEEDED(hr) ? Explorer->Invoke(Items, NULL) : hr;
    }
    if (m_Data && SUCCEEDED(ReadClassId(Verb, L"DropTarget", L"CLSID", Class)) &&
        SUCCEEDED(CoCreateInstance(Class, NULL, CLSCTX_ALL, IID_PPV_ARG(IDropTarget, &Target))))
    {
        CScopedSetObjectWithSite Site(Target, AsSite());

        IUnknown_InitializeCommand(Target, Entry.Name, Bag);
        hr = SHSimulateDrop(Target, m_Data, KeysOfInvoke(Info), Point, NULL);
        return SUCCEEDED(hr) ? S_OK : hr;
    }
    Done = FALSE;
    return S_OK;
}

HRESULT CStandardContextMenu::RunVerb(CMINVOKECOMMANDINFOEX &Info, const MENU_VERB &Entry)
{
    HRESULT hr = S_OK, Result;
    DWORD Browse;
    CRegKey Verb;
    BOOL Done;

    if (Verb.Open(Entry.Key, L"shell\\" + Entry.Name, KEY_READ))
        return HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
    Browse = m_Count ? GetBrowseFlags(Verb) : 0;
    if (Browse && m_Count == 1 && SUCCEEDED(BrowseTo(m_Items[0], Browse)))
        return S_OK;
    if (m_Data || m_FolderList)
    {
        hr = RunVerbObject(Info, Entry, Verb, Done);
        if (Done)
            return hr;
    }
    if (!m_Count)
        return m_FolderList ? ExecuteVerb(Info, Entry, NULL) : E_FAIL;
    /* One folder can use the window, and the others open their own */
    for (UINT i = 0; i < m_Count; i++)
    {
        if (Browse && SUCCEEDED(BrowseTo(m_Items[i], Browse)))
        {
            Browse = 0;
            continue;
        }
        Result = ExecuteVerb(Info, Entry, m_Items[i]);
        if (SUCCEEDED(hr))
            hr = Result;
    }
    return hr;
}

HRESULT CStandardContextMenu::ExecuteVerb(const CMINVOKECOMMANDINFOEX &Info, const MENU_VERB &Entry, PCUITEMID_CHILD Item)
{
    CComHeapPtr<ITEMIDLIST> List(ILCombine(m_FolderList, Item));
    WCHAR Path[MAX_PATH], Directory[MAX_PATH] = L"";
    SHELLEXECUTEINFOW Execute = { sizeof(Execute) };
    const BOOL Wide = IsUnicode(Info);
    CComHeapPtr<WCHAR> Parameters;

    if (!List)
        return E_OUTOFMEMORY;
    Execute.fMask = SEE_MASK_CLASSKEY | SEE_MASK_IDLIST | (CmicFlagsToSeeFlags(Info.fMask) & ~SEE_MASK_INVOKEIDLIST);
    Execute.hwnd = Info.hwnd;
    Execute.nShow = Info.nShow;
    Execute.lpVerb = Entry.Name;
    Execute.hkeyClass = Entry.Key;
    Execute.lpIDList = (LPITEMIDLIST)List;
    Execute.dwHotKey = Info.dwHotKey;
    Execute.hIcon = Info.hIcon;
    CmicPointToSeeMonitor((LPCMINVOKECOMMANDINFO)&Info, &Execute);

    if (SHGetPathFromIDListW(List, Path))
    {
        Execute.lpFile = Path;
        StringCchCopyW(Directory, _countof(Directory), Path);
        if (Item)
            PathRemoveFileSpecW(Directory);
    }
    else if (!SHGetPathFromIDListW(m_FolderList, Directory))
        *Directory = UNICODE_NULL;
    Execute.lpDirectory = Wide && !StrIsNullOrEmpty(Info.lpDirectoryW) ? Info.lpDirectoryW : Directory;
    if (Wide && !StrIsNullOrEmpty(Info.lpParametersW))
        Execute.lpParameters = Info.lpParametersW;
    else if (!StrIsNullOrEmpty(Info.lpParameters) && __SHCloneStrAtoW(&Parameters, Info.lpParameters))
        Execute.lpParameters = Parameters;
    /* The path of a link goes on to the process that the link starts */
    if (Wide && (Info.fMask & (CMIC_MASK_HASLINKNAME | CMIC_MASK_HASTITLE)))
        Execute.lpClass = Info.lpTitleW;

    /* A failure that was already shown comes as ERROR_CANCELLED */
    return ShellExecuteExW(&Execute) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

/* What a command is called */

STDMETHODIMP CStandardContextMenu::GetCommandString(UINT_PTR idCommand, UINT uFlags, UINT *lpReserved, LPSTR lpszName, UINT uMaxNameLen)
{
    const UINT Offset = LOWORD(idCommand), Type = uFlags & ~GCS_UNICODE;
    const BOOL Wide = (uFlags & GCS_UNICODE) != 0;
    const DEFAULT_COMMAND *Command = NULL;
    MENU_HANDLER *Handler;
    WCHAR Text[VERB_CHARACTERS] = L"";

    if (HIWORD(idCommand))
        return E_INVALIDARG;
    Handler = FindHandler(Offset);
    if (Handler)
        return Handler->Menu->GetCommandString(Offset - Handler->First, uFlags, lpReserved, lpszName, uMaxNameLen);

    if ((Offset >= m_DefaultEnd && Offset < m_FolderEnd) || (Offset >= m_TopFirst && Offset < m_End))
    {
        const UINT Id = Offset - (Offset < m_FolderEnd ? m_DefaultEnd : m_TopFirst);

        switch (Type)
        {
            case GCS_VERBA:
                return AskFolder(Wide ? DFM_GETVERBW : DFM_GETVERBA, MAKEWPARAM(Id, uMaxNameLen), (LPARAM)lpszName);
            case GCS_HELPTEXTA:
                return AskFolder(Wide ? DFM_GETHELPTEXTW : DFM_GETHELPTEXT, MAKEWPARAM(Id, uMaxNameLen), (LPARAM)lpszName);
            case GCS_VALIDATEA:
                return AskFolder(DFM_VALIDATECMD, Id, 0);
        }
        return E_NOTIMPL;
    }

    if (Offset >= m_VerbFirst && Offset < m_TopFirst)
    {
        const MENU_VERB &Entry = m_Verbs[Offset - m_VerbFirst];
        CRegKey Verb;

        if (Type == GCS_VALIDATEA)
            return S_OK;
        if (Type == GCS_VERBA)
            StringCchCopyW(Text, _countof(Text), Entry.Name);
        else if (Type != GCS_HELPTEXTA || Verb.Open(Entry.Key, L"shell\\" + Entry.Name, KEY_READ) ||
                 !GetVerbText(Verb, Entry.Name, Text, _countof(Text)))
        {
            return E_NOTIMPL;
        }
        else
            SHStripMneumonicW(Text);
    }
    else
    {
        if (Offset < m_DefaultEnd)
            Command = FindDefaultCommand(Offset);
        else if (Offset >= VIEW_COMMANDS)
            Command = FindDefaultCommand(Offset - VIEW_COMMANDS);
        if (!Command && Offset >= m_DefaultEnd)
            return E_INVALIDARG;
        if (Type == GCS_VALIDATEA)
            return S_FALSE;
        if (!Command)
            return E_FAIL;
        /* TODO: the help texts of the default part */
        if (Type != GCS_VERBA)
            return E_NOTIMPL;
        StringCchCopyW(Text, _countof(Text), Command->Verb);
    }
    if (Wide)
        return StringCchCopyW((PWSTR)lpszName, uMaxNameLen, Text);
    return SHUnicodeToAnsi(Text, lpszName, uMaxNameLen) ? S_OK : E_FAIL;
}

/* The messages of a menu that is shown */

HRESULT SHGetMenuIdFromMenuMsg(UINT Message, LPARAM Item, UINT *Id)
{
    switch (Message)
    {
        case WM_DRAWITEM:
            *Id = reinterpret_cast<const DRAWITEMSTRUCT *>(Item)->itemID;
            return S_OK;

        case WM_MEASUREITEM:
            *Id = reinterpret_cast<const MEASUREITEMSTRUCT *>(Item)->itemID;
            return S_OK;

        default:
            return E_FAIL;
    }
}

STDMETHODIMP CStandardContextMenu::HandleMenuMsg(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return HandleMenuMsg2(uMsg, wParam, lParam, NULL);
}

STDMETHODIMP CStandardContextMenu::HandleMenuMsg2(UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *plResult)
{
    const UINT FolderFirst = m_First + m_DefaultEnd;
    MENU_HANDLER *Handler;
    UINT Id, Offset;

    /* A popup belongs to the one who added its first item */
    if (uMsg == WM_INITMENUPOPUP || uMsg == WM_MENUCHAR)
        Id = GetMenuItemID(uMsg == WM_MENUCHAR ? (HMENU)lParam : (HMENU)wParam, 0);
    else if (FAILED(SHGetMenuIdFromMenuMsg(uMsg, lParam, &Id)))
        return E_NOTIMPL;
    Offset = Id - m_First;
    Handler = Id == (UINT)-1 ? NULL : FindHandler(Offset);
    if (Handler)
        return SHForwardContextMenuMsg(Handler->Menu, uMsg, wParam, lParam, plResult, TRUE);
    if (Offset >= m_VerbFirst && Offset < m_TopFirst)
        return uMsg == WM_INITMENUPOPUP ? E_FAIL : E_NOTIMPL;
    switch (uMsg)
    {
        case WM_MEASUREITEM:
            return AskFolder(DFM_WM_MEASUREITEM, FolderFirst, lParam);
        case WM_DRAWITEM:
            return AskFolder(DFM_WM_DRAWITEM, FolderFirst, lParam);
        case WM_INITMENUPOPUP:
            return AskFolder(DFM_WM_INITMENUPOPUP, wParam, MAKELPARAM(FolderFirst, HIWORD(lParam)));
    }
    if (plResult)
        *plResult = 0;
    return S_OK;
}

static HRESULT CreateDefaultMenu(const DEFCONTEXTMENU *Definition, LPFNDFMCALLBACK Function, REFIID Id, void **Object)
{
    return ShellObjectCreatorInit<CStandardContextMenu>(Definition, Function, Id, Object);
}

/*************************************************************************
 * SHCreateDefaultContextMenu            [SHELL32.325]
 */
HRESULT WINAPI SHCreateDefaultContextMenu(const DEFCONTEXTMENU *pdcm, REFIID riid, void **ppv)
{
    return ppv ? CreateDefaultMenu(pdcm, NULL, riid, ppv) : E_INVALIDARG;
}

/*************************************************************************
 * CDefFolderMenu_Create2            [SHELL32.701]
 */
HRESULT WINAPI CDefFolderMenu_Create2(PCIDLIST_ABSOLUTE pidlFolder, HWND hwnd, UINT cidl, PCUITEMID_CHILD_ARRAY apidl, IShellFolder *psf,
                                      LPFNDFMCALLBACK lpfn, UINT nKeys, const HKEY *ahkeyClsKeys, IContextMenu **ppcm)
{
    const DEFCONTEXTMENU Definition = { hwnd, NULL, pidlFolder, psf, cidl, apidl, NULL, nKeys, ahkeyClsKeys };

    return CreateDefaultMenu(&Definition, lpfn, IID_PPV_ARG(IContextMenu, ppcm));
}
