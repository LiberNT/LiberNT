/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rename and create items of a folder without making its window wait
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct NEW_FOLDER_ITEM
{
    BOOL Folder;
    BOOL Edit;
    PCWSTR Name;
    PCWSTR Template;
    const BYTE *Data;
    ULONG Size;
    PCWSTR Command;
};

/* The lParam of SHV_FOLDER_CHANGED, which the view deletes: Item is the renamed item, or the new one. */
class CFolderChange
{
public:
    static BOOL Rename(HWND View, PCIDLIST_ABSOLUTE Folder, PCUITEMID_CHILD Item, PCWSTR Name);
    static BOOL Create(HWND Owner, HWND View, PCWSTR Folder, const NEW_FOLDER_ITEM *New);
    static void DeleteLate(HWND View);
    void TellNotCreated(HWND Owner);

    HRESULT m_Result;
    BOOL m_IsNew;
    BOOL m_Edit;
    CComHeapPtr<ITEMIDLIST> m_Item;

private:
    CFolderChange(HWND View);
    BOOL Start();
    void RenameItem();
    void CreateItem();
    static DWORD WINAPI ThreadProc(PVOID Parameter);

    HWND m_View;
    HWND m_Owner;
    HMODULE m_Module;
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> m_Folder;
    CStringW m_Path;
    CStringW m_Name;
    CStringW m_Template;
    CStringW m_Command;
    CStringW m_NotCreated;
    CComHeapPtr<BYTE> m_Data;
    NEW_FOLDER_ITEM m_New;
};

/* Creates the item and has the view of the site select it. Where the folder's server may not answer, the window goes on and the item follows. */
HRESULT CreateFolderItem(HWND Owner, IUnknown *Site, PCWSTR Folder, const NEW_FOLDER_ITEM *New);

HRESULT RunNewItemCommand(PCWSTR Command, PCWSTR Path);
