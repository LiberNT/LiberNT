/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reach a slow folder on a thread of its own, and the page shown meanwhile
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include "backgroundjob.h"
#include "folderwait.h"

/* wParam: the ticket, lParam: the CFolderOpen, which the window releases */
#define WM_CABINET_OPENED (WM_APP + 7)
/* wParam: the ticket; returns the owner of a logon window, or NULL where nobody waits for the folder any more */
#define WM_CABINET_OPENOWNER (WM_APP + 8)

class CFolderOpen : public CBackgroundJob
{
public:
    static CFolderOpen *Start(HWND window, ULONG ticket, PCIDLIST_ABSOLUTE pidl, PCWSTR text);
    DWORD Error() const { return m_Error; }
    PCIDLIST_ABSOLUTE Location() const { return m_Pidl; }
    BOOL IsFolder() const { return m_Folder; }

private:
    CFolderOpen(HWND window, ULONG ticket);
    ~CFolderOpen() override;
    static HWND WINAPI OwnerProc(PVOID context);
    void Run() override;

    PIDLIST_ABSOLUTE m_Pidl;
    PWSTR m_Path;
    BOOL m_Parse;
    BOOL m_Folder;
    DWORD m_Error;
};

BOOL FolderIsSlow(PCIDLIST_ABSOLUTE pidl);
