/*
* Shell Menu Band
*
* Copyright 2014 David Quintana
*
* This library is free software; you can redistribute it and/or
* modify it under the terms of the GNU Lesser General Public
* License as published by the Free Software Foundation; either
* version 2.1 of the License, or (at your option) any later version.
*
* This library is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
* Lesser General Public License for more details.
*
* You should have received a copy of the GNU Lesser General Public
* License along with this library; if not, write to the Free Software
* Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
* Copyright 2026 LiberNT
*/

#pragma once

#include <commoncontrols.h>

class CMenuBand;
class CMenuFocusManager;

/* wParam is the index of a button. lParam: was a menu open, does the mouse ask */
#define WM_USER_ISTRACKEDITEM (WM_APP + 41)
#define WM_USER_CHANGETRACKEDITEM (WM_APP + 42)

class CMenuToolbarBase : public CWindowImplBaseT<CToolbar<DWORD_PTR>, CControlWinTraits>
{
public:
    CMenuToolbarBase(CMenuBand *Band, BOOL Paged);
    virtual ~CMenuToolbarBase();

    HRESULT IsWindowOwner(HWND Window);
    HRESULT CreateToolbar(HWND Parent, DWORD Flags);
    HRESULT GetWindow(HWND *Window);
    HRESULT ShowDW(BOOL Show);
    HRESULT Close();
    HRESULT GetSizes(SIZE *Min, SIZE *Max, SIZE *Integral);
    HRESULT SetPosSize(int x, int y, int cx, int cy);
    HRESULT OnWinEvent(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result);
    virtual HRESULT FillToolbar(BOOL ClearFirst = FALSE) = 0;
    VOID SetPlace(BOOL Top) { m_MenuFlags = (m_MenuFlags & ~(SMSET_TOP | SMSET_BOTTOM)) | (Top ? SMSET_TOP : SMSET_BOTTOM); }
    BOOL IsOnTop() const { return (m_MenuFlags & SMSET_TOP) != 0; }

    HRESULT ChangeHotItem(CMenuToolbarBase *Bar, INT Item, DWORD Flags);
    HRESULT ChangePopupItem(CMenuToolbarBase *Bar, INT Item);
    HRESULT KeyboardItemChange(DWORD Key);
    HRESULT SelectIndex(INT Index);
    HRESULT PopupItem(INT Item, BOOL ByKey);
    HRESULT PrepareExecuteItem(INT Item);
    HRESULT ExecuteItem();
    HRESULT DisableMouseTrack(BOOL Disable);
    HRESULT KillPopupTimer();
    HRESULT BeforeCancelPopup();
    HRESULT MenuBarMouseDown(INT Index, BOOL Left);
    HRESULT MenuBarMouseUp(INT Index, BOOL Left);

protected:
    /* What an entry is, only the kind of the menu knows. Data is what the entry was added with */
    virtual VOID FreeData(DWORD_PTR Data) = 0;
    virtual HRESULT HasSubMenu(DWORD_PTR Data) = 0;
    virtual HRESULT OpenSubMenu(INT Item, INT Index, DWORD_PTR Data, BOOL ByKey) = 0;
    virtual HRESULT OpenContextMenu(INT Item, DWORD_PTR Data, POINT Point) = 0;
    virtual HRESULT Prepare(DWORD_PTR Data) = 0;
    virtual HRESULT Execute(INT Item) = 0;

    HRESULT AddEntry(INT Id, LPCWSTR Text, BOOL Parent, INT Image, DWORD_PTR Data, BOOL Last);
    HRESULT AddSeparator(BOOL Last);
    HRESULT AddPlaceholder();
    VOID ClearToolbar();
    HRESULT ShowSubMenu(INT Item, INT Index, IShellMenu *Menu, BOOL ByKey);
    HRESULT ShowSubMenu(INT Item, INT Index, HMENU Menu);
    HRESULT ShowContextMenu(IContextMenu *Menu, POINT Point);

    CMenuBand *m_Band;
    DWORD m_MenuFlags;

private:
    BOOL IsVertical() const { return (m_Flags & SMINIT_VERTICAL) != 0; }
    HRESULT AddToolbarButton(TBBUTTON *Button, BOOL Last);
    HRESULT CreatePager(HWND Parent);
    VOID UpdateImages();
    VOID UpdateSizes();
    BOOL GetEntry(INT Item, INT *Index, DWORD_PTR *Data);
    BOOL GetEnabledButton(INT Index, TBBUTTON *Button);
    BOOL GetScreenRect(INT Index, RECT *Rect);
    VOID FollowHotItem(DWORD Flags);
    HRESULT ProcessClick(INT Item);
    INT FirstIndex(DWORD Key, INT Count);
    VOID SelectByKey(INT Index, INT Item);
    HRESULT SelectFrom(INT Index, INT Step);
    LRESULT DrawEntry(NMTBCUSTOMDRAW *Draw);
    LRESULT DrawArrow(const NMCUSTOMDRAW *Draw);
    LRESULT OnCustomDraw(NMTBCUSTOMDRAW *Draw);
    HRESULT OnNotify(NMHDR *Header, LRESULT *Result);

    LRESULT OnIsTrackedItem(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnChangeTrackedItem(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnParentMessage(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnTimer(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnDestroy(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);

    /* The second map is that of the pager, which has timers of its own */
    BEGIN_MSG_MAP(CMenuToolbarBase)
        MESSAGE_HANDLER(WM_USER_ISTRACKEDITEM, OnIsTrackedItem)
        MESSAGE_HANDLER(WM_USER_CHANGETRACKEDITEM, OnChangeTrackedItem)
        MESSAGE_HANDLER(WM_COMMAND, OnParentMessage)
        MESSAGE_HANDLER(WM_NOTIFY, OnParentMessage)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
    ALT_MSG_MAP(1)
        MESSAGE_HANDLER(WM_COMMAND, OnParentMessage)
        MESSAGE_HANDLER(WM_NOTIFY, OnParentMessage)
    END_MSG_MAP()

    CContainedWindow m_Pager;
    CComPtr<IImageList> m_Images;
    HFONT m_ArrowFont;
    DWORD m_Flags;
    BOOL m_Paged;
    BOOL m_FlatMenus;
    BOOL m_Clearing;

    BOOL m_HasSizes;
    SIZE m_IdealSize;
    SIZE m_ItemSize;

    CMenuToolbarBase *m_HotBar;
    INT m_HotItem;
    CMenuToolbarBase *m_PopupBar;
    INT m_PopupItem;
    INT m_ExecuteItem;
    BOOL m_TimerRuns;
    BOOL m_IgnoreMouse;
    BOOL m_TrackingPopup;
    BOOL m_CancelingPopup;
};

/* The entries of a menu of the system. The bar destroys that menu, unless the flags say SMSET_DONTOWN */
class CMenuStaticToolbar : public CMenuToolbarBase
{
public:
    CMenuStaticToolbar(CMenuBand *Band, HWND Owner, DWORD Flags);
    virtual ~CMenuStaticToolbar();

    VOID SetMenu(HMENU Menu);
    HRESULT GetMenu(HMENU *Menu, HWND *Owner, DWORD *Flags);
    HRESULT FillToolbar(BOOL ClearFirst = FALSE) override;

protected:
    VOID FreeData(DWORD_PTR Data) override;
    HRESULT HasSubMenu(DWORD_PTR Data) override;
    HRESULT OpenSubMenu(INT Item, INT Index, DWORD_PTR Data, BOOL ByKey) override;
    HRESULT OpenContextMenu(INT Item, DWORD_PTR Data, POINT Point) override;
    HRESULT Prepare(DWORD_PTR Data) override;
    HRESULT Execute(INT Item) override;

private:
    HRESULT AddMenuEntry(INT Position, BOOL Last);
    HRESULT CreateSubMenu(INT Item, HMENU Entries, IShellMenu **Menu);

    HMENU m_Menu;
    HWND m_Owner;
};

/* The items of a folder. The bar owns the key that came with the folder */
class CMenuSFToolbar : public CMenuToolbarBase
{
public:
    CMenuSFToolbar(CMenuBand *Band);
    virtual ~CMenuSFToolbar();

    HRESULT SetShellFolder(IShellFolder *Folder, LPCITEMIDLIST Location);
    VOID SetKey(HKEY Key, DWORD Flags);
    HRESULT GetShellFolder(DWORD *Flags, LPITEMIDLIST *Location, REFIID Interface, void **Object);
    HRESULT FillToolbar(BOOL ClearFirst = FALSE) override;

protected:
    VOID FreeData(DWORD_PTR Data) override;
    HRESULT HasSubMenu(DWORD_PTR Data) override;
    HRESULT OpenSubMenu(INT Item, INT Index, DWORD_PTR Data, BOOL ByKey) override;
    HRESULT OpenContextMenu(INT Item, DWORD_PTR Data, POINT Point) override;
    HRESULT Prepare(DWORD_PTR Data) override;
    HRESULT Execute(INT Item) override;

private:
    HRESULT GetItemName(LPCITEMIDLIST Item, LPWSTR *Name);
    HRESULT CollectItems(HDPA Items);
    HRESULT AddItem(LPITEMIDLIST Item, INT Id, BOOL Last);

    CComPtr<IShellFolder> m_Folder;
    CComHeapPtr<ITEMIDLIST> m_Location;
    CComHeapPtr<ITEMIDLIST> m_ExecuteList;
    HKEY m_Key;
};
