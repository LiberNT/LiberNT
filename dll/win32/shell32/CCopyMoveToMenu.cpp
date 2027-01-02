/*
 * PROJECT:     ReactOS shell32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CopyTo and MoveTo implementation
 * COPYRIGHT:   Copyright 2020-2023 Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <menuglyphs.h>

EXTERN_C HRESULT WINAPI IUnknown_EnableModeless(IUnknown *Object, BOOL Enable);

#define LAST_FOLDER_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CopyMoveTo"
#define LAST_FOLDER_VALUE L"LastFolder"

static const struct
{
    PCSTR Verb;
    PCWSTR WideVerb;
    UINT MenuText, Caption, Title, Button;
    DWORD Effect, Keys;
}
Commands[] =
{
    { "copyto", L"copyto", IDS_COPYTOMENU, IDS_COPYITEMS, IDS_COPYTOTITLE, IDS_COPYBUTTON, DROPEFFECT_COPY, MK_LBUTTON | MK_CONTROL },
    { "moveto", L"moveto", IDS_MOVETOMENU, IDS_MOVEITEMS, IDS_MOVETOTITLE, IDS_MOVEBUTTON, DROPEFFECT_MOVE, MK_LBUTTON | MK_SHIFT },
};

static const GUID ControlPanelCategories = { 0x26EE0668, 0xA00A, 0x44D7, { 0x93, 0x71, 0xBE, 0xB0, 0x64, 0xC9, 0x86, 0x83 } };

/* A number stands for itself. The wide verb counts if the caller has one */
static int GetCommand(LPCMINVOKECOMMANDINFO Info)
{
    LPCMINVOKECOMMANDINFOEX Extended = (LPCMINVOKECOMMANDINFOEX)Info;
    BOOL Wide = Info->cbSize >= FIELD_OFFSET(CMINVOKECOMMANDINFOEX, ptInvoke) && (Info->fMask & CMIC_MASK_UNICODE) && Extended->lpVerbW;

    if (IS_INTRESOURCE(Info->lpVerb))
        return LOWORD(Info->lpVerb);
    for (UINT i = 0; i < _countof(Commands); i++)
    {
        if (Wide ? !_wcsicmp(Extended->lpVerbW, Commands[i].WideVerb) : !_stricmp(Info->lpVerb, Commands[i].Verb))
            return i;
    }
    return -1;
}

/* The folder of the last time, unless it is gone. The dialog has a folder of its own to begin with */
static LPITEMIDLIST GetLastFolder(void)
{
    SFGAOF Attributes = SFGAO_VALIDATE;
    LPITEMIDLIST Folder = NULL;
    CComPtr<IShellFolder> Parent;
    CComPtr<IStream> Stream;
    PCUITEMID_CHILD Child;

    Stream.Attach(SHOpenRegStream2W(HKEY_CURRENT_USER, LAST_FOLDER_KEY, LAST_FOLDER_VALUE, STGM_READ));
    if (!Stream || FAILED(ILLoadFromStreamEx(Stream, &Folder)) || !Folder)
        return NULL;
    if (SUCCEEDED(SHBindToParent(Folder, IID_PPV_ARG(IShellFolder, &Parent), &Child)) &&
        SUCCEEDED(Parent->GetAttributesOf(1, &Child, &Attributes)))
    {
        return Folder;
    }
    ILFree(Folder);
    return SHCloneSpecialIDList(NULL, CSIDL_PERSONAL, FALSE);
}

static void SetLastFolder(LPCITEMIDLIST Folder)
{
    CComPtr<IStream> Stream;
    WCHAR Path[MAX_PATH];

    if (FAILED(SHGetNameAndFlagsW(Folder, SHGDN_FORPARSING, Path, _countof(Path), NULL)) || PathIsNetworkPathW(Path))
        return;
    Stream.Attach(SHOpenRegStream2W(HKEY_CURRENT_USER, LAST_FOLDER_KEY, LAST_FOLDER_VALUE, STGM_WRITE));
    if (Stream)
        ILSaveToStream(Stream, Folder);
}

STDMETHODIMP CCopyMoveToMenu::QueryContextMenu(HMENU Menu, UINT Position, UINT First, UINT Last, UINT Flags)
{
    CStringW Text;

    /* The command is never the default of an item, and no verb of it */
    if (Flags & (CMF_DEFAULTONLY | CMF_VERBSONLY))
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 0);
    Text.LoadString(Commands[m_Command].MenuText);
    if (InsertMenuW(Menu, Position, MF_BYPOSITION | MF_STRING, First + m_Command, Text))
        ShellFrame::SetMenuVerbGlyph(Menu, First + m_Command, FALSE, Commands[m_Command].WideVerb);
    return MAKE_HRESULT(SEVERITY_SUCCESS, 0, _countof(Commands));
}

STDMETHODIMP CCopyMoveToMenu::InvokeCommand(LPCMINVOKECOMMANDINFO Info)
{
    CComHeapPtr<ITEMIDLIST> Folder;
    BROWSEINFOW Browse = {};
    CStringW Title;
    HRESULT hr;

    if (GetCommand(Info) != (int)m_Command || !m_Items)
        return E_INVALIDARG;

    Title = GetTitle();
    Browse.hwndOwner = Info->hwnd;
    Browse.lpszTitle = Title;
    Browse.ulFlags = BIF_EDITBOX | BIF_NEWDIALOGSTYLE | BIF_UAHINT | BIF_NOTRANSLATETARGETS;
    Browse.lpfn = BrowseCallback;
    Browse.lParam = reinterpret_cast<LPARAM>(this);
    IUnknown_EnableModeless(m_Site, FALSE);
    Folder.Attach(SHBrowseForFolderW(&Browse));
    IUnknown_EnableModeless(m_Site, TRUE);
    if (!Folder)
        return E_FAIL;

    /* TODO: Tell the user when the folder does not take the items */
    hr = OfferItems(Folder, Info->hwnd, TRUE);
    if (hr == S_OK)
    {
        SHAddToRecentDocs(SHARD_PIDL, Folder);
        SetLastFolder(Folder);
    }
    return hr;
}

STDMETHODIMP CCopyMoveToMenu::GetCommandString(UINT_PTR Command, UINT Type, UINT *Reserved, LPSTR Text, UINT Count)
{
    return E_NOTIMPL;
}

STDMETHODIMP CCopyMoveToMenu::Initialize(PCIDLIST_ABSOLUTE Folder, IDataObject *Items, HKEY Class)
{
    if (!Items)
        return E_INVALIDARG;
    m_Items = Items;
    if (Folder)
    {
        m_Source.Attach(ILClone(Folder));
        return m_Source ? S_OK : E_OUTOFMEMORY;
    }
    m_Source.Attach(SHELL_DataObject_ILCloneFullItem(Items, 0));
    return m_Source && ILRemoveLastID(m_Source) ? S_OK : E_INVALIDARG;
}

STDMETHODIMP CCopyMoveToMenu::SetSite(IUnknown *Site)
{
    m_Site = Site;
    return S_OK;
}

STDMETHODIMP CCopyMoveToMenu::GetSite(REFIID Id, void **Object)
{
    *Object = NULL;
    return m_Site ? m_Site->QueryInterface(Id, Object) : E_FAIL;
}

/* The dialog shows no control panel, and the recycle bin only to those who move something there */
STDMETHODIMP CCopyMoveToMenu::ShouldShow(IShellFolder *Folder, PCIDLIST_ABSOLUTE FolderId, PCUITEMID_CHILD Item)
{
    WCHAR Name[MAX_PATH];
    STRRET Text;
    CLSID Id;

    if (!Folder || !Item || FAILED(Folder->GetDisplayNameOf(Item, SHGDN_INFOLDER | SHGDN_FORPARSING, &Text)) ||
        FAILED(StrRetToBufW(&Text, Item, Name, _countof(Name))) || wcsncmp(Name, L"::{", 3) || FAILED(CLSIDFromString(Name + 2, &Id)))
    {
        return S_OK;
    }
    return Id == CLSID_ControlPanel || Id == ControlPanelCategories || (Id == CLSID_RecycleBin && Commands[m_Command].Effect == DROPEFFECT_COPY) ?
           S_FALSE : S_OK;
}

STDMETHODIMP CCopyMoveToMenu::GetEnumFlags(IShellFolder *Folder, PCIDLIST_ABSOLUTE FolderId, HWND *Window, DWORD *Flags)
{
    return E_NOTIMPL;
}

CStringW CCopyMoveToMenu::GetTitle()
{
    CComHeapPtr<ITEMIDLIST> Item(SHELL_DataObject_ILCloneFullItem(m_Items, 0));
    WCHAR Name[MAX_PATH] = L"";
    CStringW Title;

    if (Item)
        SHGetNameAndFlagsW(Item, SHGDN_INFOLDER, Name, _countof(Name), NULL);
    Title.Format(Commands[m_Command].Title, (PCWSTR)(DataObject_GetHIDACount(m_Items) > 1 ? CStringW(Name) + L" ..." : CStringW(Name)));
    return Title;
}

/*
 * Lets the folder say whether it takes the items, and gives them to it if the caller wants that.
 * A folder that expects a copy on another drive refuses a move at first and takes it when the items are over it.
 */
HRESULT CCopyMoveToMenu::OfferItems(PCIDLIST_ABSOLUTE Folder, HWND Window, BOOL Drop)
{
    const DWORD Wanted = Commands[m_Command].Effect, Keys = Commands[m_Command].Keys;
    CComPtr<IShellFolder> Object;
    CComPtr<IDropTarget> Target;
    DWORD Effect = Wanted;
    POINTL Point = {};
    HRESULT hr = SHBindToObject(NULL, Folder, NULL, IID_PPV_ARG(IShellFolder, &Object));

    if (SUCCEEDED(hr))
        hr = Object->CreateViewObject(Window, IID_PPV_ARG(IDropTarget, &Target));
    if (FAILED(hr))
        return hr;

    IUnknown_SetSite(Target, m_Site);
    hr = Target->DragEnter(m_Items, Keys, Point, &Effect);
    if (SUCCEEDED(hr) && !(Effect & Wanted))
    {
        Effect = Wanted;
        hr = Target->DragOver(Keys, Point, &Effect);
    }
    if (SUCCEEDED(hr))
        hr = Effect & Wanted ? S_OK : S_FALSE;
    if (hr == S_OK && Drop)
    {
        Effect = Wanted;
        hr = Target->Drop(m_Items, Keys, Point, &Effect);
    }
    else
    {
        Target->DragLeave();
    }
    IUnknown_SetSite(Target, NULL);
    return hr;
}

BOOL CCopyMoveToMenu::IsTarget(PCIDLIST_ABSOLUTE Folder, HWND Window)
{
    if (!Folder || (Commands[m_Command].Effect == DROPEFFECT_MOVE && ILIsEqual(Folder, m_Source)))
        return FALSE;
    return OfferItems(Folder, Window, FALSE) == S_OK;
}

void CCopyMoveToMenu::PrepareDialog(HWND Dialog)
{
    CComHeapPtr<ITEMIDLIST> Drives(SHCloneSpecialIDList(Dialog, CSIDL_DRIVES, FALSE)), Last(GetLastFolder());
    CStringW Caption(MAKEINTRESOURCEW(Commands[m_Command].Caption)), Button(MAKEINTRESOURCEW(Commands[m_Command].Button));

    SetWindowTextW(Dialog, Caption);
    SendMessageW(Dialog, BFFM_SETOKTEXT, 0, (LPARAM)(PCWSTR)Button);
    SetWindowSubclass(Dialog, DialogProc, 0, reinterpret_cast<DWORD_PTR>(this));
    if (Drives)
        SendMessageW(Dialog, BFFM_SETEXPANDED, FALSE, (LPARAM)(LPITEMIDLIST)Drives);
    if (Last)
        SendMessageW(Dialog, BFFM_SETSELECTIONW, FALSE, (LPARAM)(LPITEMIDLIST)Last);
}

/* Text that is no folder would leave the items to the folder in the tree */
/* TODO: Let BIF_VALIDATE do this when the dialog has it */
void CCopyMoveToMenu::CheckTypedFolder(HWND Dialog)
{
    CComHeapPtr<ITEMIDLIST> Folder;
    WCHAR Path[MAX_PATH];

    GetDlgItemTextW(Dialog, IDC_BROWSE_FOR_FOLDER_FOLDER_TEXT, Path, _countof(Path));
    StrTrimW(Path, L" \t");
    if (!PathIsRelativeW(Path) && PathIsDirectoryW(Path))
        Folder.Attach(ILCreateFromPathW(Path));
    SendMessageW(Dialog, BFFM_ENABLEOK, 0, IsTarget(Folder, Dialog));
}

LRESULT CALLBACK CCopyMoveToMenu::DialogProc(HWND Dialog, UINT Message, WPARAM Wide, LPARAM Long, UINT_PTR Id, DWORD_PTR Context)
{
    if (Message == WM_COMMAND && Wide == MAKEWPARAM(IDC_BROWSE_FOR_FOLDER_FOLDER_TEXT, EN_CHANGE))
        reinterpret_cast<CCopyMoveToMenu *>(Context)->CheckTypedFolder(Dialog);
    else if (Message == WM_NCDESTROY)
        RemoveWindowSubclass(Dialog, DialogProc, Id);
    return DefSubclassProc(Dialog, Message, Wide, Long);
}

int CALLBACK CCopyMoveToMenu::BrowseCallback(HWND Dialog, UINT Message, LPARAM Value, LPARAM Context)
{
    CCopyMoveToMenu *Menu = reinterpret_cast<CCopyMoveToMenu *>(Context);
    CComPtr<IFolderFilterSite> Site;

    switch (Message)
    {
        case BFFM_INITIALIZED:
            Menu->PrepareDialog(Dialog);
            break;

        case BFFM_SELCHANGED:
            /* The dialog sets the button itself after this call */
            PostMessageW(Dialog, BFFM_ENABLEOK, 0, Menu->IsTarget(reinterpret_cast<LPCITEMIDLIST>(Value), Dialog));
            break;

        case BFFM_IUNKNOWN:
            if (Value && SUCCEEDED(reinterpret_cast<IUnknown *>(Value)->QueryInterface(IID_PPV_ARG(IFolderFilterSite, &Site))))
                Site->SetFilter(static_cast<IFolderFilter *>(Menu));
            break;
    }
    return 0;
}

HRESULT CCopyMoveToMenu::DoCopyMoveToFolder(BOOL Copy, HWND Window, IUnknown *Site, IShellFolder *Folder, UINT Count, PCUITEMID_CHILD_ARRAY Items)
{
    const UINT Command = Copy ? 0 : 1;
    CMINVOKECOMMANDINFO Info = { sizeof(Info), 0, Window, MAKEINTRESOURCEA(Command), NULL, NULL, SW_SHOW };
    SFGAOF Attributes = SFGAO_CANCOPY | SFGAO_CANMOVE;
    CComPtr<IDataObject> Object;
    CComPtr<IContextMenu> Menu;
    HRESULT hr = Folder->GetAttributesOf(Count, Items, &Attributes);

    if (FAILED(hr))
        return hr;
    if (!(Attributes & (Copy ? SFGAO_CANCOPY : SFGAO_CANMOVE)))
        return E_INVALIDARG;
    hr = Folder->GetUIObjectOf(Window, Count, Items, IID_IDataObject, NULL, reinterpret_cast<void **>(&Object));
    if (SUCCEEDED(hr))
        hr = SHELL_InitializeExtension(Copy ? CLSID_CopyToMenu : CLSID_MoveToMenu, NULL, Object, NULL, IID_PPV_ARG(IContextMenu, &Menu));
    if (FAILED(hr))
        return hr;
    IUnknown_SetSite(Menu, Site);
    return Menu->InvokeCommand(&Info);
}
