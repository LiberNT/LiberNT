/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the default context menu of the shell with its own folder, class keys, handlers and callback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shellutils.h>
#include <strsafe.h>

#define CLASSES      L"Software\\Classes\\"
#define TEST_KEY     L"LiberNTDefaultMenu"
#define HANDLER_A    L"{5A1F0021-1111-4222-8333-010203040506}"
#define HANDLER_B    L"{5A1F0022-1111-4222-8333-010203040506}"
#define HANDLER_C    L"{5A1F0023-1111-4222-8333-010203040506}"
#define FIRST_ID     100
#define LAST_ID      0x7000

/* What the handlers do */
#define MARKS_ITSELF 0x01
#define FAILS        0x02
#define ADDS_NOTHING 0x04
#define ADDS_TWO     0x08
#define NO_VERBS     0x10
#define SAME_VERBS   0x20
#define REFUSES      0x40
#define FAILS_INIT   0x80

/* What the callback does */
#define MERGES       0x0100
#define MERGES_TOP   0x0200
#define MERGES_END   0x0400
#define SAYS_OK      0x0800
#define SAYS_FALSE   0x1000
#define WANTS_PROPS  0x2000
#define NO_CALLBACK  0x4000
#define CHANGES_FLAGS 0x8000

/* How the menu is made */
#define NO_ITEMS     0x010000
#define TWO_ITEMS    0x020000
#define USED_MENU    0x040000
#define FEW_IDS      0x080000
#define NO_ATTRIBS   0x100000
#define TWICE        0x200000
#define NOT_ASKED    0x400000
#define HAS_SITE     0x800000
#define MARKS_MERGED 0x01000000
#define ADDS_POPUP   0x02000000
#define EMPTY_DATA   0x04000000

typedef struct _TEST_DFMICS
{
    DWORD cbSize;
    DWORD fMask;
    LPARAM lParam;
    UINT idCmdFirst;
    UINT idDefMax;
    LPCMINVOKECOMMANDINFO pici;
    IUnknown *punkSite;
} TEST_DFMICS;

static const CLSID s_Classes[] =
{
    { 0x5a1f0021, 0x1111, 0x4222, { 0x83, 0x33, 1, 2, 3, 4, 5, 6 } },
    { 0x5a1f0022, 0x1111, 0x4222, { 0x83, 0x33, 1, 2, 3, 4, 5, 6 } },
    { 0x5a1f0023, 0x1111, 0x4222, { 0x83, 0x33, 1, 2, 3, 4, 5, 6 } },
};
static UINT s_Style;
static BOOL s_Inside;
static IDataObject *s_Data;
static WCHAR s_Log[6000];

static void Note(PCWSTR Format, ...)
{
    size_t Used = wcslen(s_Log);
    va_list Arguments;

    va_start(Arguments, Format);
    StringCchVPrintfW(s_Log + Used, _countof(s_Log) - Used, Format, Arguments);
    va_end(Arguments);
}

static UINT AddItem(HMENU Menu, UINT Index, UINT Id, PCWSTR Text)
{
    return InsertMenuW(Menu, Index, MF_BYPOSITION | MF_STRING, Id, Text) ? 1 : 0;
}

template<class INTERFACE> class CTestObject : public INTERFACE
{
protected:
    LONG m_Refs;

public:
    CTestObject() : m_Refs(1) { }
    virtual ~CTestObject() { }
    STDMETHOD_(ULONG, AddRef)() override
    {
        return InterlockedIncrement(&m_Refs);
    }
    STDMETHOD_(ULONG, Release)() override
    {
        ULONG Refs = InterlockedDecrement(&m_Refs);
        if (!Refs)
            delete this;
        return Refs;
    }
};

class CTestHandler : public CTestObject<IShellExtInit>, public IContextMenu3, public IObjectWithSite
{
    WCHAR m_Name;

public:
    CTestHandler(WCHAR Name) : m_Name(Name) { }
    STDMETHOD_(ULONG, AddRef)() override { return CTestObject::AddRef(); }
    STDMETHOD_(ULONG, Release)() override { return CTestObject::Release(); }
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IShellExtInit)
            *ppv = static_cast<IShellExtInit *>(this);
        else if (riid == IID_IContextMenu)
            *ppv = static_cast<IContextMenu *>(this);
        else if (riid == IID_IContextMenu2 || riid == IID_IContextMenu3)
            *ppv = static_cast<IContextMenu3 *>(this);
        else if (riid == IID_IObjectWithSite)
            *ppv = static_cast<IObjectWithSite *>(this);
        else
        {
            *ppv = NULL;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE Folder, IDataObject *Data, HKEY Key) override
    {
        DWORD Number = 0, Size = sizeof(Number);

        RegGetValueW(Key, NULL, L"Number", RRF_RT_REG_DWORD, NULL, &Number, &Size);
        Note(L" init%c(%d%d%lu)", m_Name, Folder != NULL, Data != NULL, Number);
        return (s_Style & FAILS_INIT) && Number != 2 ? E_FAIL : S_OK;
    }
    STDMETHOD(SetSite)(IUnknown *Site) override
    {
        if (s_Style & HAS_SITE)
            Note(L" site%c(%d)", m_Name, Site != NULL);
        return S_OK;
    }
    STDMETHOD(GetSite)(REFIID, void **ppv) override
    {
        *ppv = NULL;
        return E_FAIL;
    }
    STDMETHOD(HandleMenuMsg)(UINT Message, WPARAM wParam, LPARAM lParam) override
    {
        return HandleMenuMsg2(Message, wParam, lParam, NULL);
    }
    STDMETHOD(HandleMenuMsg2)(UINT Message, WPARAM, LPARAM, LRESULT *Result) override
    {
        Note(L" msg%c(%x,%d)", m_Name, Message, Result != NULL);
        if (Result)
            *Result = 5;
        return S_OK;
    }
    STDMETHOD(QueryContextMenu)(HMENU Menu, UINT Index, UINT First, UINT Last, UINT Flags) override
    {
        WCHAR Text[] = { 'I', 't', 'e', 'm', m_Name, 0, 0 };
        UINT Count = 0;

        Note(L" ask%c(%u,%u,%u,%x)", m_Name, Index, First - FIRST_ID, LAST_ID - Last, Flags);
        if (s_Style & FAILS)
            return E_FAIL;
        if (s_Style & ADDS_NOTHING)
            return S_OK;
        if (s_Style & ADDS_TWO)
        {
            Text[5] = '2';
            AddItem(Menu, Index, First + 1, Text);
            Text[5] = 0;
            Count++;
        }
        if (s_Style & ADDS_POPUP)
        {
            HMENU Popup = CreatePopupMenu();
            MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_STRING | MIIM_SUBMENU };

            AddItem(Popup, 0, First + 5, L"Inside");
            Item.wID = First;
            Item.hSubMenu = Popup;
            Item.dwTypeData = Text;
            Count += InsertMenuItemW(Menu, Index, TRUE, &Item) ? 1 : 0;
        }
        else
            Count += AddItem(Menu, Index, First, Text);
        if (s_Style & MARKS_ITSELF)
            SetMenuDefaultItem(Menu, First, FALSE);
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, Count);
    }
    STDMETHOD(InvokeCommand)(CMINVOKECOMMANDINFO *Info) override
    {
        if (IS_INTRESOURCE(Info->lpVerb))
            Note(L" run%c(%u)", m_Name, LOWORD(Info->lpVerb));
        else
            Note(L" run%c(%hs)", m_Name, Info->lpVerb);
        return (s_Style & REFUSES) && !IS_INTRESOURCE(Info->lpVerb) ? E_INVALIDARG : S_OK;
    }
    STDMETHOD(GetCommandString)(UINT_PTR Id, UINT Type, UINT *, LPSTR Name, UINT Count) override
    {
        if (s_Style & NO_VERBS)
            return E_NOTIMPL;
        if (Type == GCS_VERBW && (s_Style & SAME_VERBS))
            return StringCchCopyW((PWSTR)Name, Count, m_Name == 'A' ? L"aaa" : m_Name == 'B' ? L"cut" : L"AAA");
        if (Type == GCS_VERBW)
            return StringCchPrintfW((PWSTR)Name, Count, L"verb%c%u", m_Name, (UINT)Id);
        if (Type == GCS_VERBA)
            return StringCchPrintfA(Name, Count, "verb%c%u", (char)m_Name, (UINT)Id);
        if (Type == GCS_HELPTEXTW)
            return StringCchPrintfW((PWSTR)Name, Count, L"help%c%u", m_Name, (UINT)Id);
        return E_NOTIMPL;
    }
};

class CTestFactory : public IClassFactory
{
public:
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IClassFactory ? static_cast<IClassFactory *>(this) : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return 2; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
    STDMETHOD(CreateInstance)(IUnknown *pUnkOuter, REFIID riid, void **ppv) override;
    STDMETHOD(LockServer)(BOOL) override { return S_OK; }
};

static CTestFactory s_Factories[_countof(s_Classes)];

STDMETHODIMP CTestFactory::CreateInstance(IUnknown *pUnkOuter, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (pUnkOuter)
        return CLASS_E_NOAGGREGATION;
    CTestHandler *Handler = new CTestHandler((WCHAR)('A' + (this - s_Factories)));
    if (!Handler)
        return E_OUTOFMEMORY;
    HRESULT hr = static_cast<IShellExtInit *>(Handler)->QueryInterface(riid, ppv);
    Handler->Release();
    return hr;
}

class CTestData : public CTestObject<IDataObject>
{
public:
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IDataObject ? static_cast<IDataObject *>(this) : NULL;
        if (*ppv)
            AddRef();
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHOD(GetData)(FORMATETC *, STGMEDIUM *) override { return DV_E_FORMATETC; }
    STDMETHOD(GetDataHere)(FORMATETC *, STGMEDIUM *) override { return E_NOTIMPL; }
    STDMETHOD(QueryGetData)(FORMATETC *) override { return DV_E_FORMATETC; }
    STDMETHOD(GetCanonicalFormatEtc)(FORMATETC *, FORMATETC *) override { return E_NOTIMPL; }
    STDMETHOD(SetData)(FORMATETC *Format, STGMEDIUM *Medium, BOOL Release) override
    {
        WCHAR Name[80] = L"";
        GetClipboardFormatNameW(Format->cfFormat, Name, _countof(Name));
        DWORD *Value = Medium->tymed == TYMED_HGLOBAL ? (DWORD *)GlobalLock(Medium->hGlobal) : NULL;
        Note(L" set(%ls,%lx,%d)", Name, Value ? *Value : 0, Release);
        if (Value)
            GlobalUnlock(Medium->hGlobal);
        if (Release)
            ReleaseStgMedium(Medium);
        return S_OK;
    }
    STDMETHOD(EnumFormatEtc)(DWORD, IEnumFORMATETC **Formats) override
    {
        const FORMATETC Text = { CF_TEXT, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };

        return SHCreateStdEnumFmtEtc(1, &Text, Formats);
    }
    STDMETHOD(DAdvise)(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override { return E_NOTIMPL; }
    STDMETHOD(DUnadvise)(DWORD) override { return E_NOTIMPL; }
    STDMETHOD(EnumDAdvise)(IEnumSTATDATA **) override { return E_NOTIMPL; }
};

class CTestFolder : public CTestObject<IShellFolder>
{
public:
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IShellFolder ? static_cast<IShellFolder *>(this) : NULL;
        if (*ppv)
            AddRef();
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHOD(ParseDisplayName)(HWND, IBindCtx *, LPOLESTR, ULONG *, PIDLIST_RELATIVE *, ULONG *) override { return E_NOTIMPL; }
    STDMETHOD(EnumObjects)(HWND, SHCONTF, IEnumIDList **) override { return E_NOTIMPL; }
    STDMETHOD(BindToObject)(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHOD(BindToStorage)(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHOD(CompareIDs)(LPARAM, PCUIDLIST_RELATIVE, PCUIDLIST_RELATIVE) override { return E_NOTIMPL; }
    STDMETHOD(CreateViewObject)(HWND, REFIID riid, void **ppv) override
    {
        *ppv = NULL;
        if (riid == IID_IDropTarget)
            Note(L" view");
        return E_NOTIMPL;
    }
    STDMETHOD(GetAttributesOf)(UINT, PCUITEMID_CHILD_ARRAY, SFGAOF *Attributes) override
    {
        SFGAOF All = SFGAO_CANCOPY | SFGAO_CANLINK | SFGAO_CANMOVE | SFGAO_CANDELETE | SFGAO_CANRENAME | SFGAO_HASPROPSHEET;
        *Attributes &= s_Style & NO_ATTRIBS ? 0 : All;
        return S_OK;
    }
    STDMETHOD(GetUIObjectOf)(HWND, UINT Count, PCUITEMID_CHILD_ARRAY, REFIID riid, UINT *, void **ppv) override
    {
        *ppv = NULL;
        if (riid == IID_IDropTarget)
            Note(L" drop%u", Count);
        if (riid != IID_IDataObject || (!Count && !(s_Style & EMPTY_DATA)))
            return E_NOINTERFACE;
        *ppv = s_Data = static_cast<IDataObject *>(new CTestData);
        return *ppv ? S_OK : E_OUTOFMEMORY;
    }
    STDMETHOD(GetDisplayNameOf)(PCUITEMID_CHILD, SHGDNF, STRRET *) override { return E_NOTIMPL; }
    STDMETHOD(SetNameOf)(HWND, PCUITEMID_CHILD, LPCWSTR, SHGDNF, PITEMID_CHILD *) override { return E_NOTIMPL; }
};

class CTestCallback : public CTestObject<IContextMenuCB>
{
    static void Merge(QCMINFO *Info, PCWSTR Text, UINT Skip = 0)
    {
        /* The place at the end counts items that are removed later */
        if (Skip)
            Note(L"[%u,%u]", Info->idCmdFirst - FIRST_ID, LAST_ID - Info->idCmdLast);
        else
            Note(L"[%u,%u,%u]", Info->indexMenu, Info->idCmdFirst - FIRST_ID, LAST_ID - Info->idCmdLast);
        Info->idCmdFirst += Skip;
        AddItem(Info->hmenu, Info->indexMenu, Info->idCmdFirst, Text);
        if (s_Style & MARKS_MERGED)
            SetMenuDefaultItem(Info->hmenu, Info->idCmdFirst, FALSE);
        Info->idCmdFirst++;
    }

public:
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IContextMenuCB ? static_cast<IContextMenuCB *>(this) : NULL;
        if (*ppv)
            AddRef();
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHOD(CallBack)(IShellFolder *, HWND, IDataObject *, UINT Message, WPARAM wParam, LPARAM lParam) override
    {
        static const UINT Noted[] = { 1, 2, 10, 12, 13, 14, 17, 5, 6, 7, 8, 9, 11, 15, 16 };
        for (UINT i = 0; i < _countof(Noted); i++)
        {
            if (Message == Noted[i] && (s_Inside || Message < 15 || Message > 16))
                Note(L" cb%u", Message);
        }
        switch (Message)
        {
            case DFM_MODIFYQCMFLAGS:
                if (s_Style & CHANGES_FLAGS)
                {
                    Note(L" cb18(%x,%x)", (UINT)wParam, *(UINT *)lParam);
                    *(UINT *)lParam = (UINT)wParam | CMF_VERBSONLY;
                    return S_OK;
                }
                return E_NOTIMPL;
            case DFM_VALIDATECMD:
            case DFM_WM_MEASUREITEM:
            case DFM_WM_DRAWITEM:
            case DFM_WM_INITMENUPOPUP:
                Note(L"(%x)", Message == DFM_WM_INITMENUPOPUP ? LOWORD(lParam) : (UINT)wParam);
                return S_OK;
            case DFM_MERGECONTEXTMENU:
                Note(L"(%x)", (UINT)wParam);
                if (s_Style & MERGES)
                    Merge((QCMINFO *)lParam, L"Merged");
                return s_Style & SAYS_FALSE ? S_FALSE : S_OK;
            case DFM_MERGECONTEXTMENU_TOP:
                Note(L"(%x)", (UINT)wParam);
                if (s_Style & MERGES_TOP)
                    Merge((QCMINFO *)lParam, L"Top");
                return S_OK;
            case DFM_MERGECONTEXTMENU_BOTTOM:
                Note(L"(%x)", (UINT)wParam);
                if (s_Style & MERGES_END)
                    Merge((QCMINFO *)lParam, L"Bottom", 2);
                return S_OK;
            case DFM_GETDEFSTATICID:
                if (!(s_Style & WANTS_PROPS))
                    return E_NOTIMPL;
                *(WPARAM *)lParam = (WPARAM)DFM_CMD_PROPERTIES;
                return s_Style & SAYS_FALSE ? S_FALSE : S_OK;
            case DFM_INVOKECOMMAND:
            case DFM_INVOKECOMMANDEX:
                Note(L"(%d)", (int)wParam);
                if (Message == DFM_INVOKECOMMANDEX)
                {
                    const TEST_DFMICS *Info = (const TEST_DFMICS *)lParam;
                    Note(L"[%x,%u,%u,%d,%ls]", Info->fMask, Info->idCmdFirst, Info->idDefMax, Info->punkSite != NULL, Info->lParam ? (PCWSTR)Info->lParam : L"");
                }
                else
                    Note(L"[%ls]", lParam ? (PCWSTR)lParam : L"");
                return s_Style & SAYS_OK ? S_OK : s_Style & SAYS_FALSE ? S_FALSE : E_NOTIMPL;
            case DFM_GETVERBW:
                if (s_Inside)
                    Note(L"(%u)", LOWORD(wParam));
                return StringCchPrintfW((PWSTR)lParam, HIWORD(wParam), L"cbverb%u", LOWORD(wParam));
            case DFM_GETVERBA:
                if (s_Inside)
                    Note(L"(%u)", LOWORD(wParam));
                return StringCchPrintfA((PSTR)lParam, HIWORD(wParam), "cbverb%u", LOWORD(wParam));
            case DFM_MAPCOMMANDNAME:
                Note(L"(%ls)", (PCWSTR)lParam);
                if (_wcsicmp((PCWSTR)lParam, L"cbverb0"))
                    return E_FAIL;
                *(int *)wParam = 0;
                return S_OK;
        }
        return E_NOTIMPL;
    }
};

/* Entries like 1:shell\open@Extended=text;  the first character is the number of the class key, # stands for a number */
static void MakeKeys(PCWSTR Text)
{
    WCHAR Entry[300], Key[400];

    while (*Text)
    {
        PCWSTR End = wcschr(Text, ';');
        PWSTR Name, Data;
        StringCchCopyNW(Entry, _countof(Entry), Text, End - Text);
        Text = End + 1;
        Data = wcschr(Entry, '=');
        if (Data)
            *Data++ = 0;
        Name = wcschr(Entry, '@');
        if (Name)
            *Name++ = 0;
        StringCchPrintfW(Key, _countof(Key), CLASSES TEST_KEY L"%c%ls%ls", Entry[0], Entry[2] ? L"\\" : L"", Entry + 2);
        LONG Error;
        if (Data && *Data == '#')
        {
            DWORD Number = _wtoi(Data + 1);
            Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, Name, REG_DWORD, &Number, sizeof(Number));
        }
        else
        {
            HKEY hKey;
            Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Key, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL);
            if (!Error)
                RegCloseKey(hKey);
            if (!Error && (Name || Data))
                Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, Name, REG_SZ, Data ? Data : L"", Data ? (lstrlenW(Data) + 1) * sizeof(WCHAR) : sizeof(WCHAR));
        }
        ok(Error == ERROR_SUCCESS, "%ls could not be written: %ld\n", Key, Error);
    }
}

static void DropKeys(void)
{
    WCHAR Key[100];

    for (UINT i = 1; i <= 3; i++)
    {
        StringCchPrintfW(Key, _countof(Key), CLASSES TEST_KEY L"%u", i);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, Key);
    }
}

/* A menu that is only asked for its default item is not made ready to be shown, so only what can be the default counts */
static void NoteMenu(HMENU hMenu, IContextMenu *Menu, UINT Flags)
{
    BOOL OnlyDefault = (Flags & CMF_DEFAULTONLY) != 0, Separator = FALSE;
    UINT Shown = OnlyDefault && !(Flags & CMF_VERBSONLY) && !(s_Style & (NO_ITEMS | CHANGES_FLAGS)) ? 0x1b : 0;
    UINT Default = GetMenuDefaultItem(hMenu, TRUE, GMDI_USEDISABLED);

    for (int i = 0; i < GetMenuItemCount(hMenu); i++)
    {
        WCHAR Text[100] = L"", Verb[100] = L"";
        MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE | MIIM_STATE | MIIM_STRING | MIIM_SUBMENU };
        Item.dwTypeData = Text;
        Item.cch = _countof(Text);
        GetMenuItemInfoW(hMenu, i, TRUE, &Item);
        if (Item.fType & MFT_SEPARATOR)
        {
            Separator = !OnlyDefault;
            continue;
        }
        if (Item.wID - FIRST_ID < Shown && (UINT)i != Default)
            continue;
        if (Separator)
            Note(L" -");
        Separator = FALSE;
        if (Item.wID < FIRST_ID)
        {
            Note(L" %ls%ls", Text, (UINT)i == Default ? L"*" : L"");
            continue;
        }
        size_t Used = wcslen(s_Log);
        HRESULT hr = Menu->GetCommandString(Item.wID - FIRST_ID, GCS_VERBW, NULL, (LPSTR)Verb, _countof(Verb));
        s_Log[Used] = 0;
        if (FAILED(hr))
            StringCchPrintfW(Verb, _countof(Verb), L"%lx", hr);
        Note(L" %d:%ls", Item.wID - FIRST_ID, Verb);
        if (Item.wID - FIRST_ID >= 0x1b)
            Note(L"'%ls'", Text);
        Note(L"%ls%ls%ls%ls", (UINT)i == Default ? L"*" : L"", Item.fState & MFS_DISABLED ? L"d" : L"",
             Item.fState & MFS_CHECKED ? L"c" : L"", Item.hSubMenu ? L">" : L"");
    }
}

typedef struct _MENU_CASE
{
    PCWSTR Keys;
    UINT Flags, Style;
    PCWSTR Command;
    PCWSTR Expected;
} MENU_CASE;

static void NoteCommand(IContextMenu *Menu, PCWSTR Command)
{
    CMINVOKECOMMANDINFOEX Info = { sizeof(Info) };
    CHAR Narrow[100];
    WCHAR Text[100];
    HRESULT hr;

    /* A number is an offset, ! before a verb gives it as a Unicode one, ? asks for the strings of an offset */
    if (*Command == '?')
    {
        static const UINT Types[] = { GCS_VERBW, GCS_VERBA, GCS_HELPTEXTW, GCS_HELPTEXTA, GCS_VALIDATEW, GCS_VALIDATEA };
        for (UINT i = 0; i < _countof(Types); i++)
        {
            ZeroMemory(Text, sizeof(Text));
            hr = Menu->GetCommandString(_wtoi(Command + 1), Types[i], NULL, (LPSTR)Text, 40);
            if (hr == S_OK && (Types[i] & GCS_UNICODE))
                Note(L" %x=%ls", Types[i], Text);
            else if (hr == S_OK)
                Note(L" %x=%hs", Types[i], (PCSTR)Text);
            else
                Note(L" %x=%lx", Types[i], hr);
        }
        return;
    }
    if ((*Command == 'm' || *Command == 'p') && Command[1] >= '0' && Command[1] <= '9')
    {
        MEASUREITEMSTRUCT Item = { ODT_MENU, 0, FIRST_ID + (UINT)_wtoi(Command + 1) };
        CComPtr<IContextMenu3> Menu3;
        LRESULT Result = 0;
        HMENU Popup = CreatePopupMenu();

        AddItem(Popup, 0, FIRST_ID + _wtoi(Command + 1), L"Popup");
        Menu->QueryInterface(IID_PPV_ARG(IContextMenu3, &Menu3));
        if (*Command == 'm')
            hr = Menu3->HandleMenuMsg2(WM_MEASUREITEM, 0, (LPARAM)&Item, &Result);
        else
            hr = Menu3->HandleMenuMsg2(WM_INITMENUPOPUP, (WPARAM)Popup, 7, &Result);
        Note(L" = %lx %ld", hr, (LONG)Result);
        hr = *Command == 'm' ? Menu3->HandleMenuMsg(WM_MEASUREITEM, 0, (LPARAM)&Item) : Menu3->HandleMenuMsg2(WM_MENUCHAR, 'a', (LPARAM)Popup, &Result);
        Note(L" = %lx %ld", hr, (LONG)Result);
        DestroyMenu(Popup);
        return;
    }
    Info.nShow = SW_HIDE;
    Info.lpParameters = "Words";
    Info.lpParametersW = L"Wide";
    Info.fMask = CMIC_MASK_FLAG_NO_UI;
    if (*Command >= '0' && *Command <= '9')
        Info.lpVerb = MAKEINTRESOURCEA(_wtoi(Command));
    else if (*Command == '!')
    {
        Info.fMask |= CMIC_MASK_UNICODE;
        Info.lpVerb = "wrong";
        Info.lpVerbW = Command + 1;
    }
    else
    {
        WideCharToMultiByte(CP_ACP, 0, Command, -1, Narrow, _countof(Narrow), NULL, NULL);
        Info.lpVerb = Narrow;
    }
    hr = Menu->InvokeCommand((CMINVOKECOMMANDINFO *)&Info);
    Note(L" = %lx", hr);
    if (s_Data && OleIsCurrentClipboard(s_Data) == S_OK)
        Note(L" clip");
    OleSetClipboard(NULL);
}

static void RunCase(const MENU_CASE *Case, UINT Number)
{
    static const ITEMIDLIST Empty = {};
    PCUITEMID_CHILD Items[2];
    CComHeapPtr<ITEMIDLIST> Item;
    CComPtr<IContextMenu> Menu;
    HKEY Keys[3];
    UINT KeyCount = 0;
    WCHAR Key[100];

    s_Style = Case->Style;
    s_Log[0] = 0;
    MakeKeys(Case->Keys);
    for (UINT i = 1; i <= 3; i++)
    {
        StringCchPrintfW(Key, _countof(Key), CLASSES TEST_KEY L"%u", i);
        if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, Key, 0, KEY_READ, &Keys[KeyCount]))
            KeyCount++;
    }
    SHITEMID *New = (SHITEMID *)CoTaskMemAlloc(8);
    ZeroMemory(New, 8);
    New->cb = 6;
    Item.Attach((LPITEMIDLIST)New);
    Items[0] = Items[1] = (PCUITEMID_CHILD)Item.m_pData;

    CComPtr<IShellFolder> Folder;
    CComPtr<IContextMenuCB> Callback;
    Folder.Attach(new CTestFolder);
    Callback.Attach(new CTestCallback);
    DEFCONTEXTMENU Definition = { NULL, Case->Style & NO_CALLBACK ? NULL : Callback.p, (PCIDLIST_ABSOLUTE)&Empty, Folder,
                                  Case->Style & NO_ITEMS ? 0u : Case->Style & TWO_ITEMS ? 2u : 1u, Items, NULL, KeyCount, Keys };
    HRESULT hr = SHCreateDefaultContextMenu(&Definition, IID_PPV_ARG(IContextMenu, &Menu));
    Note(L"%lx", hr);
    if (Menu)
    {
        HMENU hMenu = CreatePopupMenu();
        if (Case->Style & HAS_SITE)
            Note(L" set=%lx", IUnknown_SetSite(Menu, Folder));
        UINT Index = 0;
        if (Case->Style & USED_MENU)
        {
            AppendMenuW(hMenu, MF_STRING, 1, L"One");
            AppendMenuW(hMenu, MF_STRING, 2, L"Two");
            Index = 1;
        }
        for (UINT i = 0; i < (Case->Style & NOT_ASKED ? 0u : Case->Style & TWICE ? 2u : 1u); i++)
        {
            hr = Menu->QueryContextMenu(hMenu, Index, FIRST_ID, Case->Style & FEW_IDS ? FIRST_ID + 0x1c : LAST_ID, Case->Flags);
            Note(L" = %lx", hr);
        }
        if (Case->Command)
        {
            s_Log[0] = 0;
            s_Inside = TRUE;
            NoteCommand(Menu, Case->Command);
            s_Inside = FALSE;
        }
        else
        {
            Note(L":");
            NoteMenu(hMenu, Menu, Case->Flags);
        }
        DestroyMenu(hMenu);
        s_Style = 0;
        Menu.Release();
    }
    ok(!wcscmp(s_Log, Case->Expected), "Case %u (%ls, flags %x, style %x, %ls): <%ls> instead of <%ls>\n", Number, Case->Keys, Case->Flags,
       Case->Style, Case->Command ? Case->Command : L"", s_Log, Case->Expected);
    for (UINT i = 0; i < KeyCount; i++)
        RegCloseKey(Keys[i]);
    DropKeys();
}

#define VERB(Key, Name)      Key L":shell\\" Name L"\\command=cmd.exe /c exit;"
#define PART(Key, Name, Add) Key L":shell\\" Name Add L";"
#define HANDLER(Key, Id)     Key L":shellex\\ContextMenuHandlers\\" Id L";"

static const MENU_CASE s_Cases[] =
{
    { L"1:;", CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 80070483:" },
    { L"1:;", CMF_VERBSONLY, 0, NULL, L"0 cb1(2) cb17(2) cb14 cb10(2) = 0:" },
    { L"1:;", CMF_VERBSONLY | CMF_DEFAULTONLY, 0, NULL, L"0 cb1(3) cb17(3) cb14 cb10(3) = 80070483:" },
    { L"1:;", CMF_NODEFAULT, 0, NULL, L"0 cb1(20) cb17(20) cb10(20) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_CANRENAME, 0, NULL, L"0 cb1(10) cb17(10) cb14 cb10(10) = 1b: 24:cut 25:copy - 16:link 17:delete 18:rename - 19:properties" },
    { L"1:;", CMF_NOVERBS, 0, NULL, L"0 cb1(8) cb17(8) cb14 cb10(8) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_CANRENAME | CMF_DEFAULTONLY, 0, NULL, L"0 cb1(11) cb17(11) cb14 cb10(11) = 80070483:" },
    { L"", CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_NORMAL, NO_CALLBACK, NULL, L"0 = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_NORMAL, NO_ITEMS, NULL, L"0 cb1(0) cb17(0) cb10(0) = 0:" },
    { L"1:;", CMF_NORMAL, NO_ATTRIBS, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b:" },
    { L"1:;", CMF_CANRENAME, TWO_ITEMS, NULL, L"0 cb1(10) cb17(10) cb14 cb10(10) = 1b: 24:cut 25:copy - 16:link 17:delete 18:rename - 19:properties" },
    { L"", CMF_DEFAULTONLY, NO_CALLBACK, NULL, L"0 = 80070483:" },
    { HANDLER(L"1", HANDLER_A), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb14 cb10(0) = 1c: 27:verbA0'ItemA'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A), CMF_NORMAL, MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb10(0) = 1c: 27:verbA0'ItemA'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_B), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) cb14 cb10(0) = 1c: 27:verbB0'ItemB'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_B), CMF_NORMAL, MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) cb10(0) = 1c: 27:verbB0'ItemB'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initC(010) askC(0,27,5,0) initB(010) askB(0,28,5,0) initA(010) askA(0,29,5,0) cb14 cb10(0) = 1e: 29:verbA0'ItemA'* 28:verbB0'ItemB' 27:verbC0'ItemC' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_NORMAL, MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initC(010) askC(0,27,5,0) initB(010) askB(1,28,5,0) initA(010) askA(1,29,5,0) cb10(0) = 1e: 27:verbC0'ItemC' 29:verbA0'ItemA'* 28:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 80070483:" },
    { HANDLER(L"1", HANDLER_A), CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 80070483:" },
    { HANDLER(L"1", HANDLER_B), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb14 cb10(1) = 1c: 27:verbB0'ItemB'*" },
    { HANDLER(L"1", HANDLER_B), CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb10(1) = 1c: 27:verbB0'ItemB'*" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb14 cb10(1) = 1c: 27:verbB0'ItemB'*" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb10(1) = 1c: 27:verbB0'ItemB'*" },
    { HANDLER(L"1", HANDLER_A), CMF_VERBSONLY | CMF_DEFAULTONLY, 0, NULL, L"0 cb1(3) cb17(3) cb14 cb10(3) = 80070483:" },
    { HANDLER(L"1", HANDLER_A), CMF_VERBSONLY | CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(3) cb17(3) cb14 cb10(3) = 80070483:" },
    { HANDLER(L"1", HANDLER_B), CMF_VERBSONLY | CMF_DEFAULTONLY, 0, NULL, L"0 cb1(3) cb17(3) initB(010) askB(0,0,5,3) cb14 cb10(3) = 1: 0:verbB0*" },
    { HANDLER(L"1", HANDLER_B), CMF_VERBSONLY | CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(3) cb17(3) initB(010) askB(0,0,5,3) cb10(3) = 1: 0:verbB0*" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_VERBSONLY | CMF_DEFAULTONLY, 0, NULL, L"0 cb1(3) cb17(3) initB(010) askB(0,0,5,3) cb14 cb10(3) = 1: 0:verbB0*" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_VERBSONLY | CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(3) cb17(3) initB(010) askB(0,0,5,3) cb10(3) = 1: 0:verbB0*" },
    { HANDLER(L"1", HANDLER_A), CMF_NODEFAULT | CMF_DEFAULTONLY, 0, NULL, L"0 cb1(21) cb17(21) cb10(21) = 80070483:" },
    { HANDLER(L"1", HANDLER_A), CMF_NODEFAULT | CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(21) cb17(21) cb10(21) = 80070483:" },
    { HANDLER(L"1", HANDLER_B), CMF_NODEFAULT | CMF_DEFAULTONLY, 0, NULL, L"0 cb1(21) cb17(21) initB(010) askB(0,27,5,21) cb10(21) = 80070483: 27:verbB0'ItemB'" },
    { HANDLER(L"1", HANDLER_B), CMF_NODEFAULT | CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(21) cb17(21) initB(010) askB(0,27,5,21) cb10(21) = 1c: 27:verbB0'ItemB'*" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_NODEFAULT | CMF_DEFAULTONLY, 0, NULL, L"0 cb1(21) cb17(21) initB(010) askB(0,27,5,21) cb10(21) = 80070483: 27:verbB0'ItemB'" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_NODEFAULT | CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(21) cb17(21) initB(010) askB(0,27,5,21) cb10(21) = 1c: 27:verbB0'ItemB'*" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, FAILS, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(0,27,5,0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, ADDS_NOTHING, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(0,27,5,0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, ADDS_TWO, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(0,29,5,0) cb14 cb10(0) = 1f: 29:verbA0'ItemA'* 30:verbA1'ItemA2' 27:verbB0'ItemB' 28:verbB1'ItemB2' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, ADDS_TWO | MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(1,29,5,0) cb10(0) = 1f: 27:verbB0'ItemB' 29:verbA0'ItemA'* 30:verbA1'ItemA2' 28:verbB1'ItemB2' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NO_VERBS, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(0,28,5,0) cb14 cb10(0) = 1d: 28:80004001'ItemA'* 27:80004001'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NO_ITEMS, NULL, L"0 cb1(0) cb17(0) initB(100) askB(0,0,5,0) initA(100) askA(0,1,5,0) cb10(0) = 2: 1:verbA0 0:verbB0" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NO_ITEMS | MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initB(100) askB(0,0,5,0) initA(100) askA(1,1,5,0) cb10(0) = 2: 0:verbB0 1:verbA0*" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, TWO_ITEMS, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(0,28,5,0) cb14 cb10(0) = 1d: 28:verbA0'ItemA'* 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, USED_MENU, NULL, L"0 cb1(0) cb17(0) initB(010) askB(1,27,5,0) initA(010) askA(1,28,5,0) cb14 cb10(0) = 1d: One 28:verbA0'ItemA' 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties - Two" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, USED_MENU | MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initB(010) askB(1,27,5,0) initA(010) askA(1,28,5,0) cb10(0) = 1d: One 28:verbA0'ItemA'* 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties - Two" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NOVERBS, 0, NULL, L"0 cb1(8) cb17(8) cb14 cb10(8) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_EXPLORE, 0, NULL, L"0 cb1(4) cb17(4) initB(010) askB(0,27,5,4) initA(010) askA(0,28,5,4) cb14 cb10(4) = 1d: 28:verbA0'ItemA'* 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_OPTIMIZEFORINVOKE, 0, NULL, L"0 cb1(800) cb17(800) initB(010) askB(0,27,5,800) initA(010) askA(0,28,5,800) cb14 cb10(800) = 1d: 28:verbA0'ItemA'* 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_DONOTPICKDEFAULT, 0, NULL, L"0 cb1(2000) cb17(2000) initB(010) askB(0,27,5,2000) initA(010) askA(0,28,5,2000) cb14 cb10(2000) = 1d: 28:verbA0'ItemA' 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"2", HANDLER_A) HANDLER(L"2", HANDLER_B), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(0,28,5,0) cb14 cb10(0) = 1d: 28:verbA0'ItemA'* 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"2", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) initB(010) askB(0,28,5,0) cb14 cb10(0) = 1d: 28:verbB0'ItemB'* 27:verbA0'ItemA' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:aaa'&aaa'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"bbb") VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 27:open'&Open'* 28:aaa'&aaa' 29:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"bbb") VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb10(1) = 1e: 27:open'&Open'* 28:aaa'&aaa' 29:bbb'&bbb'" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_NODEFAULT, 0, NULL, L"0 cb1(20) cb17(20) cb10(20) = 1d: 27:open'&Open' 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_DONOTPICKDEFAULT, 0, NULL, L"0 cb1(2000) cb17(2000) cb14 cb10(2000) = 1d: 27:open'&Open' 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(0,28,5,0) cb10(0) = 1f: 29:open'&Open'* 30:aaa'&aaa' 28:verbA0'ItemA' 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb10(1) = 1e: 28:open'&Open'* 29:aaa'&aaa' 27:verbB0'ItemB'" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(1,28,5,0) cb10(0) = 1f: 27:verbB0'ItemB' 29:open'&Open' 30:aaa'&aaa' 28:verbA0'ItemA'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb10(1) = 1e: 27:verbB0'ItemB'*" },
    { L"1:shell=bbb;" VERB(L"1", L"aaa") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:bbb'&bbb'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=bbb;" VERB(L"1", L"aaa") VERB(L"1", L"bbb") VERB(L"1", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 27:bbb'&bbb'* 28:aaa'&aaa' 29:open'&Open' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=ccc,bbb,aaa;" VERB(L"1", L"aaa") VERB(L"1", L"bbb") VERB(L"1", L"open") VERB(L"1", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1f: 27:ccc'&ccc'* 28:bbb'&bbb' 29:aaa'&aaa' 30:open'&Open' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1d: 27:aaa'&aaa'* 28:open'&Open' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=ccc bbb;" VERB(L"1", L"aaa") VERB(L"1", L"bbb") VERB(L"1", L"open") VERB(L"1", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1f: 27:ccc'&ccc'* 28:bbb'&bbb' 29:aaa'&aaa' 30:open'&Open' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"2", L"aaa") VERB(L"2", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 27:aaa'&aaa'* 29:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"2", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:open'&Open' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"2:shell=bbb;" VERB(L"1", L"aaa") VERB(L"2", L"bbb") VERB(L"2", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 27:aaa'&aaa'* 28:bbb'&bbb' 29:ccc'&ccc' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Extended") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:bbb'&bbb'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@LegacyDisable") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:bbb'&bbb'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@ProgrammaticAccessOnly") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:bbb'&bbb'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@NeverDefault") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@SeparatorBefore") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@SeparatorAfter") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* - 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"=Text of it") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'Text of it'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@MUIVerb=Mui of it") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'Mui of it'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Position=Top") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@CommandFlags=#32") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@CommandFlags=#8") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:bbb'&bbb'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Extended") VERB(L"1", L"bbb"), CMF_EXTENDEDVERBS, 0, NULL, L"0 cb1(100) cb17(100) cb10(100) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Extended") VERB(L"1", L"bbb"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb10(1) = 1d: 28:bbb'&bbb'*" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@LegacyDisable") VERB(L"1", L"bbb"), CMF_DISABLEDVERBS, 0, NULL, L"0 cb1(200) cb17(200) cb10(200) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Extended"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 80070483:" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@LegacyDisable"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 80070483:" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@NeverDefault"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 1c: 27:aaa'&aaa'*" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@ProgrammaticAccessOnly"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 80070483:" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"=Text of it") PART(L"1", L"aaa", L"@MUIVerb=Mui of it"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:aaa'Mui of it'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"explore"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:explore'E&xplore'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"printto"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1c: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"openas"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:openas'&Open'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"properties"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:properties'&properties'* - 24:cut 25:copy - 16:link 17:delete" },
    { VERB(L"1", L"two words"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:two words'&two words'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"a&b"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:a&b'&a&b'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"cut"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:cut'&cut'* - 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"explore") VERB(L"1", L"open"), CMF_EXPLORE, 0, NULL, L"0 cb1(4) cb17(4) cb10(4) = 1d: 27:Explore'E&xplore'* 28:open'&Open' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"explore") VERB(L"1", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:open'&Open'* 28:explore'E&xplore' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell\\aaa;", CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:aaa'&aaa'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell\\aaa;", CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb10(1) = 1c: 27:aaa'&aaa'*" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_NORMAL, TWO_ITEMS, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:open'&Open'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_NORMAL, USED_MENU, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: One 27:open'&Open'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties - Two" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_NORMAL, NO_ATTRIBS, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:open'&Open'* 28:aaa'&aaa'" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_NOVERBS, 0, NULL, L"0 cb1(8) cb17(8) cb14 cb10(8) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_VERBSONLY, 0, NULL, L"0 cb1(2) cb17(2) cb10(2) = 2: 0:open* 1:aaa" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_OPTIMIZEFORINVOKE, 0, NULL, L"0 cb1(800) cb17(800) cb10(800) = 1d: 27:open'open'* 28:aaa'aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), 0x80, 0, NULL, L"0 cb1(80) cb17(80) cb10(80) = 1d: 27:open'&Open'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_CANRENAME, 0, NULL, L"0 cb1(10) cb17(10) cb10(10) = 1d: 27:open'&Open'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete 18:rename - 19:properties" },
    { L"1:;", CMF_NORMAL, MERGES, NULL, L"0 cb1(0)[0,27,5] cb17(0) cb14 cb10(0) = 1c: 27:cbverb0'Merged' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, NULL, L"0 cb1(0)[0,27,5] cb17(0) initB(010) askB(0,28,5,0) cb10(0) = 1e: 29:aaa'&aaa'* 28:verbB0'ItemB' - 27:cbverb0'Merged' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_DEFAULTONLY, MERGES, NULL, L"0 cb1(1)[0,27,5] cb17(1) cb14 cb10(1) = 80070483: 27:cbverb0'Merged'" },
    { L"1:;", CMF_NORMAL, MERGES_TOP, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0)[0,27,5] = 1c: 27:cbverb0'Top' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) cb10(0)[0,29,5] = 1e: 29:cbverb0'Top' 28:aaa'&aaa'* 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_DEFAULTONLY, MERGES_TOP, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1)[0,27,5] = 80070483: 27:cbverb0'Top'" },
    { L"1:;", CMF_NORMAL, MERGES_END, NULL, L"0 cb1(0) cb17(0)[27,5] cb14 cb10(0) = 1e: 24:cut 25:copy - 16:link 17:delete - 29:cbverb2'Bottom' 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_END, NULL, L"0 cb1(0) cb17(0)[27,5] initB(010) askB(0,30,5,0) cb10(0) = 20: 31:aaa'&aaa'* 30:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 29:cbverb2'Bottom' 19:properties" },
    { L"1:;", CMF_NORMAL, MERGES | MERGES_TOP | MERGES_END, NULL, L"0 cb1(0)[0,27,5] cb17(0)[27,5] cb14 cb10(0)[0,30,5] = 1f: 30:cbverb0'Top' - 24:cut 25:copy - 16:link 17:delete - 29:cbverb2'Bottom' 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | MERGES_TOP | MERGES_END, NULL, L"0 cb1(0)[0,27,5] cb17(0)[27,5] initB(010) askB(0,30,5,0) cb10(0)[0,32,5] = 21: 32:cbverb0'Top' 31:aaa'&aaa'* 30:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 29:cbverb2'Bottom' 19:properties" },
    { L"1:;", CMF_NORMAL, WANTS_PROPS, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties*" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_B), CMF_NORMAL, WANTS_PROPS, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) cb10(0) = 1d: 28:aaa'&aaa'* 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_DEFAULTONLY, WANTS_PROPS, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 1b: 19:properties*" },
    { L"1:;", CMF_NORMAL, MERGES | NO_ITEMS, NULL, L"0 cb1(0)[0,0,5] cb17(0) cb10(0) = 1: 0:cbverb0" },
    { L"1:;", CMF_DEFAULTONLY, MERGES | NO_ITEMS, NULL, L"0 cb1(1)[0,0,5] cb17(1) cb10(1) = 80070483: 0:cbverb0" },
    { L"1:;", CMF_NORMAL, MERGES | SAYS_FALSE, NULL, L"0 cb1(0)[0,27,5] cb17(0) cb14 cb10(0) = 1c: 27:cbverb0'Merged' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_FALSE, NULL, L"0 cb1(0)[0,27,5] cb17(0) initB(010) askB(0,28,5,0) cb14 cb10(0) = 1d: 28:verbB0'ItemB'* - 27:cbverb0'Merged' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_DEFAULTONLY, MERGES | SAYS_FALSE, NULL, L"0 cb1(1)[0,27,5] cb17(1) cb14 cb10(1) = 80070483: 27:cbverb0'Merged'" },
    { L"1:;", CMF_NORMAL, MERGES | USED_MENU, NULL, L"0 cb1(0)[1,27,5] cb17(0) cb14 cb10(0) = 1c: One - 27:cbverb0'Merged' - 24:cut 25:copy - 16:link 17:delete - 19:properties - Two" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | USED_MENU, NULL, L"0 cb1(0)[1,27,5] cb17(0) initB(010) askB(1,28,5,0) cb10(0) = 1e: One 29:aaa'&aaa'* 28:verbB0'ItemB' - 27:cbverb0'Merged' - 24:cut 25:copy - 16:link 17:delete - 19:properties - Two" },
    { L"1:;", CMF_DEFAULTONLY, MERGES | USED_MENU, NULL, L"0 cb1(1)[1,27,5] cb17(1) cb14 cb10(1) = 80070483: One 27:cbverb0'Merged' Two" },
    { L"1:;", CMF_NORMAL, MERGES | MERGES_TOP | MERGES_END | NO_ITEMS, NULL, L"0 cb1(0)[0,0,5] cb17(0)[0,5] cb10(0)[0,3,5] = 4: 3:cbverb0 - 2:cbverb2" },
    { L"1:;", CMF_VERBSONLY, MERGES | MERGES_TOP | MERGES_END, NULL, L"0 cb1(2)[0,0,5] cb17(2)[0,5] cb14 cb10(2)[0,3,5] = 4: 3:cbverb0 - 2:cbverb2" },
    { L"1:;", CMF_NODEFAULT, WANTS_PROPS, NULL, L"0 cb1(20) cb17(20) cb10(20) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:@Number=#1;2:@Number=#2;" HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"2", HANDLER_A) HANDLER(L"2", HANDLER_C), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initC(012) askC(0,27,5,0) initB(011) askB(0,28,5,0) initA(011) askA(0,29,5,0) cb14 cb10(0) = 1e: 29:verbA0'ItemA'* 28:verbB0'ItemB' 27:verbC0'ItemC' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:@Number=#1;2:@Number=#2;" HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"2", HANDLER_A) HANDLER(L"2", HANDLER_C), CMF_NORMAL, FAILS_INIT, NULL, L"0 cb1(0) cb17(0) initC(012) askC(0,27,5,0) initB(011) initA(011) cb14 cb10(0) = 1c: 27:verbC0'ItemC'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:@Number=#1;2:@Number=#2;" HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"2", HANDLER_A) HANDLER(L"2", HANDLER_C), CMF_NORMAL, HAS_SITE, NULL, L"0 set=0 cb1(0) cb17(0) initC(012) siteC(1) askC(0,27,5,0) initB(011) siteB(1) askB(0,28,5,0) initA(011) siteA(1) askA(0,29,5,0) cb14 cb10(0) = 1e: 29:verbA0'ItemA'* 28:verbB0'ItemB' 27:verbC0'ItemC' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:@Number=#1;2:@Number=#2;" VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_NORMAL, SAME_VERBS, NULL, L"0 cb1(0) cb17(0) initC(011) askC(0,27,5,0) initB(011) askB(0,28,5,0) initA(011) askA(0,29,5,0) cb10(0) = 1f: 30:aaa'&aaa'* 28:cut'ItemB' - 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) HANDLER(L"1", HANDLER_C), CMF_NORMAL, SAME_VERBS, NULL, L"0 cb1(0) cb17(0) initC(010) askC(0,27,5,0) initB(010) askB(0,28,5,0) initA(010) askA(0,29,5,0) cb14 cb10(0) = 1e: 29:aaa'ItemA'* 28:cut'ItemB' - 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"copy"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:copy'&copy' - 24:cut - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A), CMF_DONOTPICKDEFAULT, WANTS_PROPS, NULL, L"0 cb1(2000) cb17(2000) initA(010) askA(0,27,5,2000) cb14 cb10(2000) = 1c: 27:verbA0'ItemA' - 24:cut 25:copy - 16:link 17:delete - 19:properties*" },
    { HANDLER(L"1", HANDLER_A), CMF_NORMAL, WANTS_PROPS, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb14 cb10(0) = 1c: 27:verbA0'ItemA' - 24:cut 25:copy - 16:link 17:delete - 19:properties*" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"bbb", L"@SeparatorBefore"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* - 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"bbb", L"@SeparatorAfter"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"bbb", L"@SeparatorBefore") PART(L"1", L"aaa", L"@SeparatorAfter"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* - 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"bbb", L"@CommandFlags=#32"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"aaa", L"@CommandFlags=#64"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"bbb", L"@Position=Bottom"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* - 24:cut 25:copy - 16:link 17:delete - 28:bbb'&bbb' - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"bbb", L"@Position=Bottom"), CMF_NORMAL, MERGES_END, NULL, L"0 cb1(0) cb17(0)[27,5] cb10(0) = 20: 30:aaa'&aaa'* - 24:cut 25:copy - 16:link 17:delete - 31:bbb'&bbb' 29:cbverb2'Bottom' 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A), CMF_NORMAL, CHANGES_FLAGS, NULL, L"0 cb18(0,0) cb1(2) cb17(2) initA(010) askA(0,0,5,2) cb10(2) = 2: 1:aaa* 0:verbA0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A), CMF_DEFAULTONLY, CHANGES_FLAGS, NULL, L"0 cb18(1,0) cb1(3) cb17(3) cb10(3) = 1: 0:aaa*" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"cbverb0", L" cb13(cbverb0) cb12(0)[400,100,27,1,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"!cbverb0", L" cb13(cbverb0) cb12(0)[4400,100,27,1,Wide] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"!CBVERB0", L" cb13(CBVERB0) cb12(0)[4400,100,27,1,Wide] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"28", L" runB(0) = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"27", L" cb12(0)[400,100,27,1,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"cut", L" cb12(-2)[400,100,27,1,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"!cut", L" cb12(-2)[4400,100,27,1,Wide] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"CUT", L" cb12(-2)[400,100,27,1,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"copy", L" cb12(-3)[400,100,27,1,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"?27", L" cb15(0) 4=cbverb0 cb16(0) 0=cbverb0 cb11 5=80004001 cb5 1=80004001 cb9(0) 6= cb9(0) 2=" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"?28", L" 4=verbB0 0=verbB0 5=helpB0 1=80004001 6=80004001 2=80004001" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"?0", L" 4=80004005 0=80004005 5=80004005 1=80004005 6=1 2=1" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | SAYS_OK | HAS_SITE, L"?31", L" 4=80070057 0=80070057 5=80070057 1=80070057 6=80070057 2=80070057" },
    { L"1:;", CMF_NORMAL, 0, L"nothing", L" cb13(nothing) = 80070057" },
    { L"1:;", CMF_NORMAL, 0, L"aaa", L" cb13(aaa) = 80070057" },
    { L"1:;", CMF_NORMAL, 0, L"open", L" cb13(open) = 80070057" },
    { L"1:;", CMF_NORMAL, 0, L"9999", L" = 80070057" },
    { L"1:;", CMF_NORMAL, 0, L"30", L" = 80070057" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED | REFUSES | SAYS_OK, L"aaa", L" cb13(aaa) = 80070057" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED | REFUSES | SAYS_OK, L"open", L" cb13(open) = 80070057" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED | REFUSES | SAYS_OK, L"copy", L" cb12(-3)[400,0,0,0,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED | REFUSES | SAYS_OK, L"25", L" = 80070057" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED | REFUSES | SAYS_OK, L"27", L" = 80070057" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED | REFUSES | SAYS_OK, L"0", L" = 80070057" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED | REFUSES | SAYS_OK, L"verbA0", L" cb13(verbA0) = 80070057" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED | REFUSES | SAYS_OK, L"!aaa", L" cb13(aaa) = 80070057" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED, L"?0", L" 4=80070057 0=80070057 5=80070057 1=80070057 6=80070057 2=80070057" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, NOT_ASKED, L"?25", L" 4=80070057 0=80070057 5=80070057 1=80070057 6=80070057 2=80070057" },
    { L"1:;", CMF_NORMAL, SAYS_FALSE, L"copy", L" cb12(-3)[400,100,27,0,Words] set(Preferred DropEffect,5,1) = 0 clip" },
    { L"1:;", CMF_NORMAL, NO_CALLBACK, L"copy", L" set(Preferred DropEffect,5,1) = 0 clip" },
    { L"1:;", CMF_NORMAL, SAYS_FALSE, L"cut", L" cb12(-2)[400,100,27,0,Words] set(Preferred DropEffect,2,1) = 0 clip" },
    { L"1:;", CMF_NORMAL, NO_CALLBACK, L"cut", L" set(Preferred DropEffect,2,1) = 0 clip" },
    { L"1:;", CMF_NORMAL, SAYS_FALSE, L"25", L" cb12(-3)[400,100,27,0,Words] set(Preferred DropEffect,5,1) = 0 clip" },
    { L"1:;", CMF_NORMAL, NO_CALLBACK, L"25", L" set(Preferred DropEffect,5,1) = 0 clip" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP | MERGES_END | MERGES | SAYS_OK, L"28", L" cb12(1)[400,100,27,0,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP | MERGES_END | MERGES | SAYS_OK, L"29", L" cb12(2)[400,100,27,0,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP | MERGES_END | MERGES | SAYS_OK, L"30", L" runB(0) = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP | MERGES_END | MERGES | SAYS_OK, L"31", L" runA(0) = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP | MERGES_END | MERGES | SAYS_OK, L"33", L" cb12(0)[400,100,27,0,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP | MERGES_END | MERGES | SAYS_OK, L"27", L" cb12(0)[400,100,27,0,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP | MERGES_END | MERGES | SAYS_OK, L"?31", L" 4=verbA0 0=verbA0 5=helpA0 1=80004001 6=80004001 2=80004001" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP | MERGES_END | MERGES | SAYS_OK, L"?30", L" 4=verbB0 0=verbB0 5=helpB0 1=80004001 6=80004001 2=80004001" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES_TOP | MERGES_END | MERGES | SAYS_OK, L"?29", L" cb15(2) 4=cbverb2 cb16(2) 0=cbverb2 cb11 5=80004001 cb5 1=80004001 cb9(2) 6= cb9(2) 2=" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"m27", L" cb6(7f) = 0 0 cb6(7f) = 0 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"m28", L" msgB(2c,1) = 0 5 msgB(2c,0) = 0 5" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"m30", L" = 80004001 0 = 80004001 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"m17", L" cb6(7f) = 0 0 cb6(7f) = 0 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"m99", L" cb6(7f) = 0 0 cb6(7f) = 0 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"p27", L" cb8(7f) = 0 0 = 0 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"p28", L" msgB(117,1) = 0 5 msgB(120,1) = 0 5" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"p30", L" = 80004005 0 = 80004001 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"p17", L" cb8(7f) = 0 0 = 0 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES, L"p99", L" cb8(7f) = 0 0 = 0 0" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"2", L"open") VERB(L"2", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 28:open'&Open'* 29:bbb'&bbb' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"1", L"open") VERB(L"2", L"open") VERB(L"2", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1f: 29:open'&Open'* 30:bbb'&bbb' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"2", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:bbb'&bbb'* 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") L"2:shell=bbb;" VERB(L"2", L"bbb") VERB(L"2", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 28:bbb'&bbb'* 29:ccc'&ccc' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"bbb") VERB(L"1", L"aaa") VERB(L"2", L"open") VERB(L"3", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1f: 27:aaa'&aaa'* 28:bbb'&bbb' 29:open'&Open' 30:ccc'&ccc' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"bbb") VERB(L"1", L"open") VERB(L"2", L"aaa") VERB(L"2", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1f: 27:open'&Open'* 28:bbb'&bbb' 30:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") L"2:shell=none;" VERB(L"2", L"bbb") VERB(L"3", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 29:open'&Open'* 28:bbb'&bbb' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"2", L"open") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(0,28,5,0) cb10(0) = 1f: 30:open'&Open'* 29:aaa'&aaa' 28:verbA0'ItemA' 27:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"2", L"open"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb10(1) = 1d: 28:open'&Open'* 27:aaa'&aaa'" },
    { L"1:shell=none;" VERB(L"1", L"aaa"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 1c: 27:aaa'&aaa'*" },
    { L"1:shell=none;" VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb14 cb10(1) = 1c: 27:aaa'&aaa'*" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"2", L"open") VERB(L"2", L"explore"), CMF_EXPLORE, 0, NULL, L"0 cb1(4) cb17(4) cb10(4) = 1e: 28:Explore'E&xplore'* 29:open'&Open' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Extended") VERB(L"2", L"aaa") VERB(L"2", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 28:aaa'&aaa'* 29:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@LegacyDisable") VERB(L"2", L"aaa") VERB(L"2", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@ProgrammaticAccessOnly") VERB(L"2", L"aaa"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:aaa'&aaa'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=bbb;" VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"bbb", L"@Extended") VERB(L"1", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 28:aaa'&aaa'* 29:ccc'&ccc' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=bbb;" VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"bbb", L"@NeverDefault") VERB(L"1", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1e: 27:bbb'&bbb'* 28:aaa'&aaa' 29:ccc'&ccc' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=bbb;" VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"bbb", L"@LegacyDisable") VERB(L"1", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:ccc'&ccc' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"open") PART(L"1", L"open", L"@NeverDefault") VERB(L"1", L"aaa"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1d: 27:open'&Open'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"open") PART(L"1", L"open", L"@Extended") VERB(L"1", L"aaa"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:aaa'&aaa'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@OnlyInBrowserWindow") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:bbb'&bbb'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@OnlyInBrowserWindow") VERB(L"1", L"bbb"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb10(1) = 1d: 28:bbb'&bbb'*" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@OnlyInBrowserWindow") VERB(L"1", L"bbb"), CMF_OPTIMIZEFORINVOKE, 0, NULL, L"0 cb1(800) cb17(800) cb10(800) = 1d: 28:bbb'bbb'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_NORMAL, USED_MENU, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: One - 24:cut 25:copy - 16:link 17:delete - 19:properties - Two" },
    { L"1:;", CMF_NORMAL, USED_MENU | NO_ITEMS, NULL, L"0 cb1(0) cb17(0) cb10(0) = 0: One - Two" },
    { VERB(L"1", L"aaa"), CMF_DEFAULTONLY, NO_ITEMS, NULL, L"0 cb1(1) cb17(1) cb10(1) = 1: 0:aaa*" },
    { VERB(L"1", L"aaa"), CMF_NODEFAULT, NO_ITEMS, NULL, L"0 cb1(20) cb17(20) cb10(20) = 1: 0:aaa" },
    { HANDLER(L"1", HANDLER_A), CMF_DEFAULTONLY, NO_ITEMS, NULL, L"0 cb1(1) cb17(1) cb10(1) = 80070483:" },
    { HANDLER(L"1", HANDLER_B), CMF_DEFAULTONLY, NO_ITEMS, NULL, L"0 cb1(1) cb17(1) initB(100) askB(0,0,5,1) cb10(1) = 80070483: 0:verbB0" },
    { VERB(L"1", L"aaa") VERB(L"1", L"printto") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb") PART(L"1", L"aaa", L"@CommandFlags=#8"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:bbb'&bbb'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb") VERB(L"1", L"ccc") PART(L"1", L"bbb", L"@CommandFlags=#8"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 27:aaa'&aaa'* - 29:ccc'&ccc' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb"), CMF_EXPLORE, 0, NULL, L"0 cb1(4) cb17(4) cb10(4) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"=@shell32.dll,-8496"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:aaa'&aaa'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@MUIVerb=@shell32.dll,-8496"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:aaa'&aaa'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@DefaultAppliesTo=System.FileName:zzz") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NODEFAULT, MARKS_ITSELF, NULL, L"0 cb1(20) cb17(20) initB(010) askB(0,27,5,20) initA(010) askA(1,28,5,20) cb10(20) = 1e: 27:verbB0'ItemB' 29:aaa'&aaa' 28:verbA0'ItemA'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MARKS_ITSELF | MERGES, NULL, L"0 cb1(0)[0,27,5] cb17(0) initB(010) askB(0,28,5,0) initA(010) askA(1,29,5,0) cb10(0) = 1e: 28:verbB0'ItemB' 29:verbA0'ItemA'* - 27:cbverb0'Merged' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | MERGES_TOP | MERGES_END | USED_MENU, NULL, L"0 cb1(0)[1,27,5] cb17(0)[27,5] initB(010) askB(1,30,5,0) cb10(0)[1,32,5] = 21: One 32:cbverb0'Top' 31:aaa'&aaa'* 30:verbB0'ItemB' - 24:cut 25:copy - 16:link 17:delete - 29:cbverb2'Bottom' 19:properties - Two" },
    { VERB(L"1", L"aaa"), CMF_NORMAL, 0, L"?27", L" 4=aaa 0=aaa 5=aaa 1=aaa 6= 2=" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"=Text &of it"), CMF_NORMAL, 0, L"?27", L" 4=aaa 0=aaa 5=Text of it 1=Text of it 6= 2=" },
    { L"1:;", CMF_NORMAL, SAYS_FALSE | TWO_ITEMS, L"copy", L" cb12(-3)[400,100,27,0,Words] set(Preferred DropEffect,5,1) = 0 clip" },
    { VERB(L"1", L"aaa") VERB(L"2", L"bbb"), CMF_NODEFAULT, 0, NULL, L"0 cb1(20) cb17(20) cb10(20) = 1d: 28:bbb'&bbb' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"2", L"open") VERB(L"3", L"ccc"), CMF_NODEFAULT, 0, NULL, L"0 cb1(20) cb17(20) cb10(20) = 1e: 29:ccc'&ccc' 28:open'&Open' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@NeverDefault") VERB(L"2", L"bbb"), CMF_NODEFAULT, 0, NULL, L"0 cb1(20) cb17(20) cb10(20) = 1d: 28:bbb'&bbb' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"2", L"bbb"), CMF_DONOTPICKDEFAULT, 0, NULL, L"0 cb1(2000) cb17(2000) cb14 cb10(2000) = 1d: 28:bbb'&bbb' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"2", L"open") VERB(L"3", L"ccc"), CMF_DONOTPICKDEFAULT, 0, NULL, L"0 cb1(2000) cb17(2000) cb14 cb10(2000) = 1e: 29:ccc'&ccc' 28:open'&Open' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@NeverDefault") VERB(L"2", L"bbb"), CMF_DONOTPICKDEFAULT, 0, NULL, L"0 cb1(2000) cb17(2000) cb14 cb10(2000) = 1d: 28:bbb'&bbb' 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@NeverDefault") VERB(L"2", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:bbb'&bbb'* 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"open") PART(L"1", L"open", L"@NeverDefault") VERB(L"1", L"aaa") VERB(L"2", L"bbb") VERB(L"3", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1f: 29:bbb'&bbb'* 30:ccc'&ccc' 27:open'&Open' 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"explore") VERB(L"1", L"open") VERB(L"1", L"aaa"), CMF_EXPLORE, 0, NULL, L"0 cb1(4) cb17(4) cb10(4) = 1e: 27:Explore'E&xplore'* 28:open'&Open' 29:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"explore") VERB(L"1", L"aaa"), CMF_EXPLORE, 0, NULL, L"0 cb1(4) cb17(4) cb10(4) = 1d: 27:Explore'E&xplore'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"open") VERB(L"1", L"aaa"), CMF_EXPLORE, 0, NULL, L"0 cb1(4) cb17(4) cb10(4) = 1d: 27:open'&Open'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=aaa;" VERB(L"1", L"open") VERB(L"1", L"aaa") VERB(L"1", L"explore"), CMF_EXPLORE, 0, NULL, L"0 cb1(4) cb17(4) cb10(4) = 1e: 27:aaa'&aaa'* 28:explore'E&xplore' 29:open'&Open' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"explore") PART(L"1", L"explore", L"@ProgrammaticAccessOnly") VERB(L"1", L"open") VERB(L"1", L"aaa"), CMF_EXPLORE, 0, NULL, L"0 cb1(4) cb17(4) cb10(4) = 1e: 28:open'&Open'* 29:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"1", L"bbb"), CMF_NORMAL, NO_ITEMS, NULL, L"0 cb1(0) cb17(0) cb10(0) = 2: 0:aaa 1:bbb" },
    { L"1:shell=none;" VERB(L"1", L"aaa") VERB(L"2", L"bbb"), CMF_NORMAL, USED_MENU, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: One 28:bbb'&bbb'* 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties - Two" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Extended") VERB(L"2", L"bbb") VERB(L"3", L"ccc"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 28:bbb'&bbb'* 29:ccc'&ccc' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@SeparatorAfter") VERB(L"2", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:open'&Open'* 27:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@SeparatorAfter") VERB(L"2", L"bbb") PART(L"2", L"bbb", L"@SeparatorBefore"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:aaa'&aaa'* - 28:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A), CMF_NORMAL, USED_MENU | MERGES_TOP, NULL, L"0 cb1(0) cb17(0) initA(010) askA(1,27,5,0) cb10(0)[1,29,5] = 1e: One 29:cbverb0'Top' 28:aaa'&aaa'* 27:verbA0'ItemA' - 24:cut 25:copy - 16:link 17:delete - 19:properties - Two" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A), CMF_NORMAL, MARKS_ITSELF | MERGES_TOP, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb10(0)[0,29,5] = 1e: 29:cbverb0'Top' 27:verbA0'ItemA'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none;" VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(1,28,5,0) cb10(0) = 1e: 27:verbB0'ItemB' 29:aaa'&aaa' 28:verbA0'ItemA'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"2", L"open") HANDLER(L"1", HANDLER_B), CMF_NORMAL, MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) cb10(0) = 1e: 27:verbB0'ItemB'* 28:aaa'&aaa' 29:open'&Open' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"1", L"bbb"), CMF_VERBSONLY, MERGES, NULL, L"0 cb1(2)[0,0,5] cb17(2) cb10(2) = 3: 1:aaa* 2:bbb - 0:cbverb0" },
    { L"1:shell=;" VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:open'&Open'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=none,open;" VERB(L"1", L"aaa") VERB(L"1", L"open"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:open'&Open'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=open , aaa;" VERB(L"1", L"aaa") VERB(L"1", L"open") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 27:open'&Open'* 28:aaa'&aaa' 29:bbb'&bbb' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=BBB;" VERB(L"1", L"aaa") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:BBB'&BBB'* 28:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=bbb,bbb;" VERB(L"1", L"aaa") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 27:bbb'&bbb'* 29:aaa'&aaa' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, SAME_VERBS | MARKS_ITSELF, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(1,28,5,0) cb10(0) = 1e: 27:cut'ItemB' 29:aaa'&aaa' 28:aaa'ItemA'* - 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"properties") VERB(L"1", L"delete") VERB(L"1", L"aaa"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1e: 27:aaa'&aaa'* 28:delete'&delete' 29:properties'&properties' - 24:cut 25:copy - 16:link" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A), CMF_NORMAL, MERGES | MARKS_MERGED, NULL, L"0 cb1(0)[0,27,5] cb17(0) initA(010) askA(0,28,5,0) cb10(0) = 1e: 29:aaa'&aaa' 28:verbA0'ItemA' - 27:cbverb0'Merged'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:;", CMF_NORMAL, MERGES | MARKS_MERGED, NULL, L"0 cb1(0)[0,27,5] cb17(0) cb10(0) = 1c: 27:cbverb0'Merged'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, MERGES | MARKS_MERGED, NULL, L"0 cb1(0)[0,27,5] cb17(0) initB(010) askB(0,28,5,0) initA(010) askA(0,29,5,0) cb10(0) = 1e: 29:verbA0'ItemA' 28:verbB0'ItemB' - 27:cbverb0'Merged'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") VERB(L"2", L"open"), CMF_NORMAL, MERGES | MARKS_MERGED | USED_MENU, NULL, L"0 cb1(0)[1,27,5] cb17(0) cb10(0) = 1e: One 28:aaa'&aaa' 29:open'&Open' - 27:cbverb0'Merged'* - 24:cut 25:copy - 16:link 17:delete - 19:properties - Two" },
    { VERB(L"1", L"aaa"), CMF_DEFAULTONLY, MERGES | MARKS_MERGED, NULL, L"0 cb1(1)[0,27,5] cb17(1) cb10(1) = 1d: 27:cbverb0'Merged'*" },
    { HANDLER(L"1", HANDLER_A), CMF_NORMAL, ADDS_POPUP, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb14 cb10(0) = 1c: 27:verbA0'ItemA'*> - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_B), CMF_DEFAULTONLY, ADDS_POPUP, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb14 cb10(1) = 1c: 27:verbB0'ItemB'*>" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A), CMF_NORMAL, ADDS_POPUP, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb10(0) = 1d: 28:aaa'&aaa'* 27:verbA0'ItemA'> - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@MUIVerb=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijend"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1c: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijend"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1c: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A), CMF_NORMAL, NOT_ASKED | SAYS_OK, L"cbverb0", L" cb13(cbverb0) cb12(0)[400,0,0,0,Words] = 0" },
    { VERB(L"1", L"aaa") HANDLER(L"1", HANDLER_A), CMF_NORMAL, NOT_ASKED | SAYS_OK, L"cut", L" cb12(-2)[400,0,0,0,Words] = 0" },
    { L"1:;", CMF_NORMAL, WANTS_PROPS | SAYS_FALSE, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties*" },
    { HANDLER(L"1", HANDLER_A), CMF_NORMAL, WANTS_PROPS | SAYS_FALSE, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb14 cb10(0) = 1c: 27:verbA0'ItemA' - 24:cut 25:copy - 16:link 17:delete - 19:properties*" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Position=Bottom") VERB(L"2", L"ccc"), CMF_VERBSONLY, 0, NULL, L"0 cb1(2) cb17(2) cb10(2) = 2: 1:ccc - 0:aaa*" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Position=Bottom"), CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) cb10(1) = 1c: 27:aaa'&aaa'*" },
    { VERB(L"1", L"aaa"), CMF_NORMAL, 0, L"aaa", L" cb13(aaa) = 0" },
    { VERB(L"1", L"aaa"), CMF_NORMAL, 0, L"AAA", L" cb13(AAA) = 0" },
    { VERB(L"1", L"aaa"), CMF_NORMAL, 0, L"27", L" = 0" },
    { VERB(L"1", L"aaa"), CMF_NORMAL, 0, L"nothing", L" cb13(nothing) = 80070483" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@Extended"), CMF_NORMAL, 0, L"aaa", L" cb13(aaa) = 0" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@LegacyDisable"), CMF_NORMAL, 0, L"aaa", L" cb13(aaa) = 80070057" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@ProgrammaticAccessOnly"), CMF_NORMAL, 0, L"aaa", L" cb13(aaa) = 0" },
    { L"1:shell\\aaa;", CMF_NORMAL, 0, L"aaa", L" cb13(aaa) = 80070483" },
    { L"1:;", CMF_NORMAL, MERGES, L"cbverb0", L" cb13(cbverb0) cb12(0)[400,100,27,0,Words] cb2(0)[Words] = 80004001" },
    { L"1:;", CMF_NORMAL, MERGES, L"27", L" cb12(0)[400,100,27,0,Words] cb2(0)[Words] = 80004001" },
    { L"1:;", CMF_NORMAL, MERGES, L"!cbverb0", L" cb13(cbverb0) cb12(0)[4400,100,27,0,Wide] cb2(0)[Wide] = 80004001" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@MUIVerb=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghi"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:aaa'abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghi'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@MUIVerb=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1c: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghi"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:aaa'abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghi'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1c: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@MUIVerb=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"), CMF_OPTIMIZEFORINVOKE, 0, NULL, L"0 cb1(800) cb17(800) cb10(800) = 1c: 27:aaa'aaa'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"aaa") PART(L"1", L"aaa", L"@MUIVerb=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij") VERB(L"1", L"bbb"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 28:bbb'&bbb'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabc") VERB(L"1", L"zzz"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1d: 27:abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabc'&abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabc'* 28:zzz'&zzz' - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcd") VERB(L"1", L"zzz"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghi") VERB(L"1", L"zzz"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij") VERB(L"1", L"zzz"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { VERB(L"1", L"abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghija") VERB(L"1", L"zzz"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shell=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij,zzz;" VERB(L"1", L"abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij") VERB(L"1", L"zzz"), CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb10(0) = 1c: 27:zzz'&zzz'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shellex\\ContextMenuHandlers\\New=" HANDLER_A L";", CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb14 cb10(0) = 1c: 27:verbA0'ItemA'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shellex\\ContextMenuHandlers\\New=" HANDLER_A L";" VERB(L"1", L"aaa"), CMF_NODEFAULT, NO_ITEMS | ADDS_POPUP, NULL, L"0 cb1(20) cb17(20) initA(100) askA(0,0,5,20) cb10(20) = 2: 1:aaa 0:verbA0>" },
    { L"1:shellex\\ContextMenuHandlers\\New=" HANDLER_B L";", CMF_DEFAULTONLY, 0, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb14 cb10(1) = 1c: 27:verbB0'ItemB'*" },
    { L"1:shellex\\ContextMenuHandlers\\" TEST_KEY L"3=" HANDLER_A L";" L"3:CLSID=" HANDLER_B L";", CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb14 cb10(0) = 1c: 27:verbA0'ItemA'* - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shellex\\ContextMenuHandlers\\Other=" TEST_KEY L"3;" L"3:CLSID=" HANDLER_B L";", CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { L"1:shellex\\ContextMenuHandlers\\Other;", CMF_NORMAL, 0, NULL, L"0 cb1(0) cb17(0) cb14 cb10(0) = 1b: 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A), CMF_NORMAL, ADDS_POPUP | NO_VERBS, NULL, L"0 cb1(0) cb17(0) initA(010) askA(0,27,5,0) cb14 cb10(0) = 1c: 27:80004001'ItemA'*> - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B), CMF_NORMAL, ADDS_POPUP | NO_VERBS, NULL, L"0 cb1(0) cb17(0) initB(010) askB(0,27,5,0) initA(010) askA(0,28,5,0) cb14 cb10(0) = 1d: 28:80004001'ItemA'*> 27:80004001'ItemB'> - 24:cut 25:copy - 16:link 17:delete - 19:properties" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) VERB(L"1", L"aaa"), CMF_NODEFAULT, ADDS_POPUP | NO_VERBS | NO_ITEMS, NULL, L"0 cb1(20) cb17(20) initB(100) askB(0,0,5,20) initA(100) askA(0,1,5,20) cb10(20) = 3: 2:aaa 1:80004001> 0:80004001>" },
    { HANDLER(L"1", HANDLER_B), CMF_DEFAULTONLY, ADDS_POPUP | NO_VERBS, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb14 cb10(1) = 1c: 27:80004001'ItemB'*>" },
    { HANDLER(L"1", HANDLER_B), CMF_DEFAULTONLY, MARKS_ITSELF, L"27", L" runB(0) = 0" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) VERB(L"1", L"aaa"), CMF_DEFAULTONLY, MARKS_ITSELF, NULL, L"0 cb1(1) cb17(1) initB(010) askB(0,27,5,1) cb10(1) = 1d: 27:verbB0'ItemB'*" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) VERB(L"1", L"aaa"), CMF_DEFAULTONLY, MARKS_ITSELF, L"27", L" runB(0) = 0" },
    { HANDLER(L"1", HANDLER_A) HANDLER(L"1", HANDLER_B) VERB(L"1", L"aaa"), CMF_DEFAULTONLY, MARKS_ITSELF, L"28", L" = 0" },
    { HANDLER(L"1", HANDLER_A), CMF_NORMAL, NO_ITEMS | EMPTY_DATA, NULL, L"0 cb1(0) cb17(0) initA(100) askA(0,0,5,0) cb10(0) = 1: 0:verbA0" },
    { HANDLER(L"1", HANDLER_A) VERB(L"1", L"aaa"), CMF_NODEFAULT, NO_ITEMS | EMPTY_DATA | HAS_SITE, NULL, L"0 set=0 cb1(20) cb17(20) initA(100) siteA(1) askA(0,0,5,20) cb10(20) = 2: 1:aaa 0:verbA0" },
};

START_TEST(DefaultContextMenu)
{
    static const PCWSTR Names[] = { HANDLER_A, HANDLER_B, HANDLER_C };
    DWORD Cookies[_countof(s_Classes)] = {};
    WCHAR Module[MAX_PATH], Key[MAX_PATH];
    HRESULT hr = OleInitialize(NULL);

    ok(SUCCEEDED(hr), "OleInitialize returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    OleSetClipboard(NULL);
    GetModuleFileNameW(NULL, Module, _countof(Module));
    for (UINT i = 0; i < _countof(s_Classes); i++)
    {
        StringCchPrintfW(Key, _countof(Key), CLASSES L"CLSID\\%ls\\InprocServer32", Names[i]);
        ok_long(RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, NULL, REG_SZ, Module, (lstrlenW(Module) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
        ok_long(RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, L"ThreadingModel", REG_SZ, L"Apartment", sizeof(L"Apartment")), ERROR_SUCCESS);
        ok_hex(CoRegisterClassObject(s_Classes[i], &s_Factories[i], CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &Cookies[i]), S_OK);
    }
    /* Only the second handler may change the default item */
    ok_long(RegSetKeyValueW(HKEY_LOCAL_MACHINE, CLASSES L"CLSID\\" HANDLER_B L"\\shellex\\MayChangeDefaultMenu", NULL, REG_SZ, L"", sizeof(WCHAR)), ERROR_SUCCESS);
    DropKeys();
    for (UINT i = 0; i < _countof(s_Cases); i++)
        RunCase(&s_Cases[i], i);
    for (UINT i = 0; i < _countof(s_Classes); i++)
    {
        CoRevokeClassObject(Cookies[i]);
        StringCchPrintfW(Key, _countof(Key), CLASSES L"CLSID\\%ls", Names[i]);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, Key);
    }
    OleUninitialize();
}
