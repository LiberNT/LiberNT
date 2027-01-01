/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests that hooks, context menus and command objects carry out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"

/* The commands of a menu, whose first one must not be zero */
#define FIRST_COMMAND 1
#define LAST_COMMAND 0x7fff

/* A hook that does not care about a request answers S_FALSE */
static HRESULT CallHook(PCWSTR ClassId, SHELLEXECUTEINFOW *Info)
{
    CComPtr<IUnknown> Object;
    CComPtr<IShellExecuteHookW> Hook;

    /* TODO: a hook that has only IShellExecuteHookA is not called */
    if (FAILED(SHExtCoCreateInstance(ClassId, NULL, NULL, IID_PPV_ARG(IUnknown, &Object))) ||
        FAILED(Object->QueryInterface(IID_PPV_ARG(IShellExecuteHookW, &Hook))))
    {
        return S_FALSE;
    }
    return Hook->Execute(Info);
}

/* The hooks see the request as the caller made it. They are off unless a policy allows them */
BOOL RunHooks(SHELLEXECUTEINFOW *Info, DWORD &Error)
{
    WCHAR ClassId[42];
    HRESULT hr = S_FALSE;
    CRegKey Hooks;
    DWORD Size;

    if ((Info->fMask & SEE_MASK_NO_HOOKS) || !SH32_InternalRestricted(REST_SH32_ENABLESHELLEXECUTEHOOKS) ||
        Hooks.Open(HKEY_LOCAL_MACHINE, REGSTR_PATH_EXPLORER L"\\ShellExecuteHooks", KEY_READ) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    for (DWORD i = 0; hr == S_FALSE; i++)
    {
        Size = _countof(ClassId);
        if (RegEnumValueW(Hooks, i, ClassId, &Size, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            return FALSE;
        hr = CallHook(ClassId, Info);
    }
    Error = ErrorOfInstance(Info->hInstApp);
    return TRUE;
}

static BOOL IsVerb(IContextMenu *Menu, UINT Command, PCWSTR Text, PCWSTR Verb)
{
    WCHAR Name[MAX_PATH] = L"";

    if (SUCCEEDED(Menu->GetCommandString(Command, GCS_VERBW, NULL, (LPSTR)Name, _countof(Name))) && *Name && !lstrcmpiW(Name, Verb))
        return TRUE;
    return !lstrcmpiW(Text, Verb);
}

/* The command of a handler for the verb, or the default one */
static BOOL FindCommand(IContextMenu *Menu, HMENU Commands, PCWSTR Verb, UINT &Command)
{
    const INT Count = GetMenuItemCount(Commands);

    for (INT i = 0; i < Count; i++)
    {
        WCHAR Text[MAX_PATH] = L"";
        MENUITEMINFOW Item = { sizeof(Item) };

        Item.fMask = MIIM_STRING | MIIM_STATE | MIIM_ID;
        Item.dwTypeData = Text;
        Item.cch = _countof(Text);
        if (!GetMenuItemInfoW(Commands, i, TRUE, &Item) || Item.wID < FIRST_COMMAND || Item.wID > LAST_COMMAND)
            continue;
        Command = Item.wID - FIRST_COMMAND;
        if (*Verb ? IsVerb(Menu, Command, Text, Verb) : (Item.fState & MFS_DEFAULT) != 0)
            return TRUE;
    }
    return FALSE;
}

/* S_FALSE means that the handler has no such verb */
HRESULT CExecution::RunHandler(REFCLSID ClassId, HKEY Class, IDataObject *Object)
{
    CMINVOKECOMMANDINFOEX Info = { sizeof(Info) };
    CComPtr<IShellExtInit> Handler;
    CComPtr<IObjectWithSite> Site;
    CComPtr<IContextMenu> Menu;
    HMENU Commands;
    UINT Command = 0;
    BOOL Found;

    if (FAILED(CoCreateInstance(ClassId, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellExtInit, &Handler))) ||
        FAILED(Handler->Initialize(NULL, Object, Class)) ||
        FAILED(Handler->QueryInterface(IID_PPV_ARG(IObjectWithSite, &Site))) ||
        FAILED(Handler->QueryInterface(IID_PPV_ARG(IContextMenu, &Menu))))
    {
        return S_FALSE;
    }
    Site->SetSite(NULL);

    Commands = CreatePopupMenu();
    if (!Commands)
        return E_OUTOFMEMORY;
    Found = SUCCEEDED(Menu->QueryContextMenu(Commands, 0, FIRST_COMMAND, LAST_COMMAND, CMF_DEFAULTONLY)) &&
            FindCommand(Menu, Commands, m_Verb, Command);
    DestroyMenu(Commands);
    if (!Found)
        return S_FALSE;

    Info.fMask = (m_Info->fMask & (SEE_CMIC_COMMON_BASICFLAGS | SEE_MASK_HOTKEY)) | CMIC_MASK_UNICODE;
    Info.hwnd = m_Info->hwnd;
    Info.lpVerb = MAKEINTRESOURCEA(Command);
    Info.lpVerbW = MAKEINTRESOURCEW(Command);
    Info.lpParametersW = m_Parameters;
    if (!m_CallerDirectory.IsEmpty())
        Info.lpDirectoryW = m_CallerDirectory;
    Info.nShow = m_Info->nShow;
    Info.dwHotKey = m_Info->dwHotKey;
    SeeMonitorToCmicPoint(m_Info, &Info);
    SetLastError(ERROR_SUCCESS);
    return Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Info);
}

/*
 * The handlers of a class can have the verb. This is how a link starts its target, and nothing else can do that.
 * The failure of any other handler leaves the request to the next one and to the commands of the class.
 */
BOOL CExecution::RunHandlers(HKEY Class, PCWSTR File, DWORD &Error)
{
    CComHeapPtr<ITEMIDLIST> Own;
    CComPtr<IDataObject> Object;
    PCIDLIST_ABSOLUTE Item = m_Items;
    WCHAR Name[MAX_PATH];
    CRegKey Handlers;
    HRESULT hr;
    CLSID ClassId;

    if (Handlers.Open(Class, L"shellex\\ContextMenuHandlers", KEY_READ) != ERROR_SUCCESS)
        return FALSE;
    for (DWORD i = 0; RegEnumKeyW(Handlers, i, Name, _countof(Name)) == ERROR_SUCCESS; i++)
    {
        if (FAILED(CLSIDFromString(Name, &ClassId)))
            continue;
        if (!Item)
        {
            Own.Attach(ILCreateFromPathW(File));
            Item = Own;
        }
        if (!Object && (!Item || FAILED(SHELL_GetUIObjectOfAbsoluteItem(NULL, Item, IID_PPV_ARG(IDataObject, &Object)))))
            return FALSE;
        hr = RunHandler(ClassId, Class, Object);
        if (hr == S_FALSE)
            continue;
        if (SUCCEEDED(hr) || hr == HRESULT_FROM_WIN32(ERROR_CANCELLED) || IsEqualCLSID(ClassId, CLSID_ShellLink))
        {
            Error = ErrorOfResult(hr);
            return TRUE;
        }
    }
    return FALSE;
}

/* A command object gets the item, the name of the verb and what else its key holds */
DWORD CExecution::RunDelegate(CLASS_VERB &Verb, PCWSTR File)
{
    CMINVOKECOMMANDINFOEX Info = { sizeof(Info) };
    CComPtr<IExecuteCommand> Command;
    CComPtr<IShellItemArray> Items;
    CComPtr<IPropertyBag> Values;
    CComHeapPtr<ITEMIDLIST> Own;
    PCIDLIST_ABSOLUTE Item = m_Items;
    HRESULT hr;

    hr = CoCreateInstance(Verb.Delegate, NULL, CLSCTX_ALL, IID_PPV_ARG(IExecuteCommand, &Command));
    if (SUCCEEDED(hr) && !Item)
    {
        hr = SHParseDisplayName(File, NULL, &Own, 0, NULL);
        Item = Own;
    }
    if (SUCCEEDED(hr))
        hr = SHCreateShellItemArrayFromIDLists(1, &Item, &Items);
    if (FAILED(hr))
        return ErrorOfResult(hr);
    SHCreatePropertyBagOnRegKey(Verb.Key, NULL, STGM_READ, IID_PPV_ARG(IPropertyBag, &Values));

    Info.fMask = SeeFlagsToCmicFlags(m_Info->fMask) | CMIC_MASK_UNICODE;
    Info.hwnd = m_Info->hwnd;
    Info.lpParametersW = m_Parameters;
    Info.lpDirectoryW = m_Directory;
    Info.nShow = m_Info->nShow;
    SeeMonitorToCmicPoint(m_Info, &Info);
    SetLastError(ERROR_SUCCESS);
    return ErrorOfResult(InvokeIExecuteCommand(Command, Verb.Name, Values, Items, &Info, NULL));
}

/* Why an item could not be started whose menu only says that the user knows */
static DWORD ErrorOfItem(PCIDLIST_ABSOLUTE Item)
{
    WCHAR Path[MAX_PATH];
    DWORD Error;

    if (!SHGetPathFromIDListW(Item, Path) || GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
        return ERROR_SUCCESS;
    Error = GetLastError();
    return Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND ? Error : ERROR_SUCCESS;
}

/* The verb of an item out of its context menu, for which the caller needs no class and no file */
DWORD CExecution::RunMenuVerb(PCIDLIST_ABSOLUTE Item)
{
    const CStringA Verb(m_Verb), Parameters(m_Parameters), Directory(m_CallerDirectory);
    const PCWSTR DirectoryW = m_CallerDirectory.IsEmpty() ? NULL : (PCWSTR)m_CallerDirectory;
    CMINVOKECOMMANDINFOEX Info = { sizeof(Info) };
    CComPtr<IShellFolder> Folder;
    CComPtr<IContextMenu> Menu;
    PCUITEMID_CHILD Child;
    HMENU Commands;
    HRESULT hr;
    UINT Default;

    hr = SHBindToParent(Item, IID_PPV_ARG(IShellFolder, &Folder), &Child);
    if (SUCCEEDED(hr))
        hr = Folder->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IContextMenu, &Menu));
    if (FAILED(hr))
        return ErrorOfResult(hr);
    Commands = CreatePopupMenu();
    if (!Commands)
        return ERROR_OUTOFMEMORY;

    Info.fMask = SeeFlagsToCmicFlags(m_Info->fMask) | CMIC_MASK_UNICODE;
    Info.hwnd = m_Info->hwnd;
    Info.lpVerb = Verb;
    Info.lpVerbW = m_Verb;
    Info.lpParameters = Parameters;
    Info.lpParametersW = m_Parameters;
    if (DirectoryW)
    {
        Info.lpDirectory = Directory;
        Info.lpDirectoryW = DirectoryW;
    }
    Info.nShow = m_Info->nShow;
    Info.dwHotKey = m_Info->dwHotKey;
    Info.hIcon = m_Info->hIcon;
    if (Info.fMask & (CMIC_MASK_HASLINKNAME | CMIC_MASK_HASTITLE))
        Info.lpTitleW = m_Info->lpClass;
    SeeMonitorToCmicPoint(m_Info, &Info);

    /* Verbs that a menu only shows with the shift key cannot be used from here */
    hr = Menu->QueryContextMenu(Commands, 0, FIRST_COMMAND, LAST_COMMAND, IsDefaultVerb() ? CMF_DEFAULTONLY : CMF_NORMAL);
    if (SUCCEEDED(hr))
    {
        if (IsDefaultVerb())
        {
            Default = GetMenuDefaultItem(Commands, FALSE, 0);
            Default = Default == ~0U ? 0 : Default - FIRST_COMMAND;
            Info.lpVerb = MAKEINTRESOURCEA(Default);
            Info.lpVerbW = MAKEINTRESOURCEW(Default);
        }
        const CProcessReceiver Receiver(Has(SEE_MASK_NOCLOSEPROCESS) ? &m_Info->hProcess : NULL);

        SetLastError(ERROR_SUCCESS);
        hr = Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Info);
        if (FAILED(hr) && m_Info->hProcess)
        {
            CloseHandle(m_Info->hProcess);
            m_Info->hProcess = NULL;
        }
        if (hr == E_INVALIDARG)
            hr = HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
        if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
            m_Reason = ErrorOfItem(Item);
    }
    DestroyMenu(Commands);
    return ErrorOfResult(hr);
}

DWORD CExecution::RunMenuVerb()
{
    CComHeapPtr<ITEMIDLIST> Item;
    CStringW Path;
    DWORD Attributes, Error;

    if (m_Info->lpIDList)
        return RunMenuVerb((PCIDLIST_ABSOLUTE)m_Info->lpIDList);
    if (SUCCEEDED(SHParseDisplayName(m_Name, NULL, &Item, 0, NULL)))
        return RunMenuVerb(Item);
    Error = LocateFile(m_Name, m_Directory, Path, Attributes);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = ErrorOfResult(SHParseDisplayName(Path, NULL, &Item, 0, NULL));
    return Error == ERROR_SUCCESS ? RunMenuVerb(Item) : Error;
}
