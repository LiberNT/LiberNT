/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rename and create items of a folder without making its window wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <libernt/netfolder.h>
#include "folderchange.h"

WINE_DEFAULT_DEBUG_CHANNEL(shell);

CFolderChange::CFolderChange(HWND View) :
    m_Result(E_FAIL), m_IsNew(FALSE), m_Edit(FALSE), m_View(View), m_Owner(NULL), m_Module(NULL), m_New()
{
}

BOOL CFolderChange::Start()
{
    HANDLE Thread = NULL;

    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)ThreadProc, &m_Module))
        Thread = CreateThread(NULL, 0, ThreadProc, this, 0, NULL);
    if (!Thread)
    {
        if (m_Module)
            FreeLibrary(m_Module);
        delete this;
        return FALSE;
    }
    CloseHandle(Thread);
    return TRUE;
}

BOOL CFolderChange::Rename(HWND View, PCIDLIST_ABSOLUTE Folder, PCUITEMID_CHILD Item, PCWSTR Name)
{
    CFolderChange *Change = new CFolderChange(View);

    if (!Change)
        return FALSE;
    Change->m_Folder.Attach(ILClone(Folder));
    Change->m_Item.Attach(ILClone(Item));
    Change->m_Name = Name;
    if (!Change->m_Folder || !Change->m_Item)
    {
        delete Change;
        return FALSE;
    }
    return Change->Start();
}

BOOL CFolderChange::Create(HWND Owner, HWND View, PCWSTR Folder, const NEW_FOLDER_ITEM *New)
{
    CFolderChange *Change = new CFolderChange(View);

    if (!Change)
        return FALSE;
    Change->m_IsNew = TRUE;
    Change->m_Edit = New->Edit;
    Change->m_Owner = Owner;
    Change->m_Path = Folder;
    Change->m_Name = New->Name;
    Change->m_New = *New;
    if (New->Template)
        Change->m_Template = New->Template;
    if (New->Command)
        Change->m_Command = New->Command;
    if (New->Size && !Change->m_Data.Allocate(New->Size))
    {
        delete Change;
        return FALSE;
    }
    if (New->Size)
        CopyMemory(Change->m_Data, New->Data, New->Size);
    Change->m_New.Name = Change->m_Name;
    Change->m_New.Template = New->Template ? (PCWSTR)Change->m_Template : NULL;
    Change->m_New.Command = New->Command ? (PCWSTR)Change->m_Command : NULL;
    Change->m_New.Data = Change->m_Data;
    return Change->Start();
}

void CFolderChange::DeleteLate(HWND View)
{
    MSG Late;

    while (PeekMessageW(&Late, View, SHV_FOLDER_CHANGED, SHV_FOLDER_CHANGED, PM_REMOVE | PM_NOYIELD))
    {
        /* WM_QUIT passes every filter, after all other messages */
        if (Late.message == WM_QUIT)
        {
            PostQuitMessage((int)Late.wParam);
            break;
        }
        delete (CFolderChange *)Late.lParam;
    }
}

void CFolderChange::RenameItem()
{
    CComPtr<IShellFolder> Folder;

    m_Result = SHBindToObject(NULL, m_Folder, NULL, IID_PPV_ARG(IShellFolder, &Folder));
    if (SUCCEEDED(m_Result))
        m_Result = Folder->SetNameOf(NULL, ILFindLastID(m_Item), m_Name, SHGDN_INFOLDER, NULL);
}

static HRESULT
MakeFolderItem(PCWSTR Folder, const NEW_FOLDER_ITEM *New, PWSTR Path)
{
    if (!PathYetAnotherMakeUniqueName(Path, Folder, NULL, New->Name))
        return E_FAIL;
    if (New->Folder)
    {
        int Error = SHCreateDirectoryExW(NULL, Path, NULL);

        if (Error != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Error);
        SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW | SHCNF_FLUSH, Path, NULL);
        return S_OK;
    }

    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());
    if (New->Size)
    {
        DWORD Written;

        WriteFile(File, New->Data, New->Size, &Written, NULL);
    }
    CloseHandle(File);
    if (New->Template && !CopyFileW(New->Template, Path, FALSE))
        ERR("Copy file failed: %ls\n", New->Template);
    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSH, Path, NULL);
    return S_OK;
}

static void
TellNotCreatedPath(HWND Owner, const NEW_FOLDER_ITEM *New, PCWSTR Path)
{
    if (!Path[0])
        return;
    if (New->Folder)
    {
        ShellMessageBoxW(shell32_hInstance, Owner, MAKEINTRESOURCEW(IDS_CREATEFOLDER_DENIED), MAKEINTRESOURCEW(IDS_CREATEFOLDER_CAPTION),
                         MB_ICONEXCLAMATION | MB_OK, Path);
        return;
    }

    CStringW Caption(MAKEINTRESOURCEW(IDS_CREATEFILE_CAPTION));
    CStringW Message(MAKEINTRESOURCEW(IDS_CREATEFILE_DENIED));
    Message.FormatMessage(Message.GetString(), Path);
    MessageBoxW(Owner, Message, Caption, MB_ICONEXCLAMATION | MB_OK);
}

void CFolderChange::TellNotCreated(HWND Owner)
{
    TellNotCreatedPath(Owner, &m_New, m_NotCreated);
}

void CFolderChange::CreateItem()
{
    WCHAR Path[MAX_PATH] = L"";

    m_Result = MakeFolderItem(m_Path, &m_New, Path);
    if (FAILED(m_Result))
    {
        m_NotCreated = Path;
        if (!m_View)
            TellNotCreated(m_Owner);
        return;
    }
    if (m_New.Command)
        RunNewItemCommand(m_New.Command, Path);
    m_Result = SHILCreateFromPathW(Path, &m_Item, NULL);
}

DWORD WINAPI CFolderChange::ThreadProc(PVOID Parameter)
{
    CFolderChange *Change = (CFolderChange *)Parameter;
    HMODULE Module = Change->m_Module;
    HRESULT hrInit = OleInitialize(NULL);

    if (Change->m_IsNew)
        Change->CreateItem();
    else
        Change->RenameItem();
    if (!Change->m_View || !PostMessageW(Change->m_View, SHV_FOLDER_CHANGED, 0, (LPARAM)Change))
        delete Change;
    if (SUCCEEDED(hrInit))
        OleUninitialize();
    FreeLibraryAndExitThread(Module, 0);
}

HRESULT
RunNewItemCommand(PCWSTR Command, PCWSTR Path)
{
    CStringW Line(Command);
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Length = ExpandEnvironmentStringsW(Command, NULL, 0);

    if (!Length || !ExpandEnvironmentStringsW(Command, Line.GetBuffer(Length), Length))
    {
        TRACE("ExpandEnvironmentStrings failed\n");
        return E_FAIL;
    }
    Line.ReleaseBuffer();

    /* Expand command parameter, FIXME: there can be more modifiers */
    Line.Replace(L"%1", Path);
    if (!CreateProcessW(NULL, Line.GetBuffer(), NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ERR("Failed to create process\n");
        return E_FAIL;
    }
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return S_OK;
}

HRESULT
CreateFolderItem(HWND Owner, IUnknown *Site, PCWSTR Folder, const NEW_FOLDER_ITEM *New)
{
    CComPtr<IShellView> View;
    CComHeapPtr<ITEMIDLIST> Item;
    WCHAR Path[MAX_PATH] = L"", Class[32];
    HWND Window = NULL;
    HRESULT hr;

    if (Site)
        IUnknown_QueryService(Site, SID_SFolderView, IID_PPV_ARG(IShellView, &View));
    if (LntIsSlowPath(Folder))
    {
        if (View && (FAILED(View->GetWindow(&Window)) || !GetClassNameW(Window, Class, _countof(Class)) || wcscmp(Class, L"SHELLDLL_DefView")))
            Window = NULL;
        return CFolderChange::Create(Owner, Window, Folder, New) ? S_OK : E_OUTOFMEMORY;
    }

    hr = MakeFolderItem(Folder, New, Path);
    if (FAILED(hr))
    {
        TellNotCreatedPath(Owner, New, Path);
        return New->Folder ? hr : S_OK;
    }
    if (View)
    {
        hr = SHILCreateFromPathW(Path, &Item, NULL);
        if (SUCCEEDED(hr))
            hr = View->SelectItem(ILFindLastID(Item), SVSI_DESELECTOTHERS | SVSI_ENSUREVISIBLE | SVSI_FOCUSED | SVSI_SELECT | (New->Edit ? SVSI_EDIT : 0));
    }
    if (New->Command)
        RunNewItemCommand(New->Command, Path);
    return hr;
}
