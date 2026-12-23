/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reach a slow folder on a thread of its own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "cabinet.h"
#include "folderopen.h"
#include <libernt/netfolder.h>

BOOL
FolderIsSlow(PCIDLIST_ABSOLUTE pidl)
{
    PWSTR path = NULL;
    BOOL slow = pidl && SUCCEEDED(SHGetNameFromIDList(pidl, SIGDN_DESKTOPABSOLUTEPARSING, &path)) && LntIsSlowPath(path);

    CoTaskMemFree(path);
    return slow;
}

CFolderOpen::CFolderOpen(HWND window, ULONG ticket) :
    CBackgroundJob(window, WM_CABINET_OPENED, ticket), m_Pidl(NULL), m_Path(NULL), m_Parse(FALSE), m_Folder(TRUE), m_Error(NO_ERROR)
{
}

CFolderOpen::~CFolderOpen()
{
    ILFree(m_Pidl);
    CoTaskMemFree(m_Path);
}

CFolderOpen *
CFolderOpen::Start(HWND window, ULONG ticket, PCIDLIST_ABSOLUTE pidl, PCWSTR text)
{
    CFolderOpen *open = new CFolderOpen(window, ticket);
    HRESULT hr;

    if (!open)
        return NULL;
    open->m_Parse = text != NULL;
    if (text)
        hr = SHStrDupW(text, &open->m_Path);
    else
        hr = SHGetNameFromIDList(pidl, SIGDN_DESKTOPABSOLUTEPARSING, &open->m_Path);
    if (SUCCEEDED(hr) && !text)
        hr = (open->m_Pidl = ILClone(pidl)) ? S_OK : E_OUTOFMEMORY;
    if (SUCCEEDED(hr) && open->CBackgroundJob::Start())
        return open;
    open->Release();
    return NULL;
}

HWND WINAPI
CFolderOpen::OwnerProc(PVOID context)
{
    CFolderOpen *open = (CFolderOpen *)context;

    if (open->IsCancelled())
        return NULL;
    return (HWND)SendMessageW(open->m_Window, WM_CABINET_OPENOWNER, open->m_Ticket, 0);
}

void
CFolderOpen::Run()
{
    HMODULE shell = GetModuleHandleW(L"shell32.dll");
    PLNT_REACH_NETWORK_FOLDER reach =
        shell ? (PLNT_REACH_NETWORK_FOLDER)GetProcAddress(shell, LNT_REACH_NETWORK_FOLDER_ENTRY) : NULL;
    SFGAOF attributes = 0;
    HRESULT hr;

    m_Error = reach ? reach(m_Path, OwnerProc, this) : ERROR_PROC_NOT_FOUND;
    if (m_Error != NO_ERROR || !m_Parse || IsCancelled())
        return;
    hr = SHParseDisplayName(m_Path, NULL, &m_Pidl, SFGAO_FOLDER, &attributes);
    if (FAILED(hr))
        m_Error = HRESULT_FACILITY(hr) == FACILITY_WIN32 ? HRESULT_CODE(hr) : ERROR_PATH_NOT_FOUND;
    m_Folder = (attributes & SFGAO_FOLDER) != 0;
}
