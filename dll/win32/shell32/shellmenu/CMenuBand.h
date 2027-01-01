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

class CMenuToolbarBase;
class CMenuStaticToolbar;
class CMenuSFToolbar;
class CMenuFocusManager;

/* Notifications to the owner that the headers do not name */
#define SMC_PRIVATE_13 0x13
#define SMC_PRIVATE_14 0x14
#define SMC_PRIVATE_18 0x18
#define SMC_PRIVATE_31 0x31
#define SMC_PRIVATE_35 0x35
#define SMC_PRIVATE_38 0x38

class CMenuBand :
    public CComCoClass<CMenuBand, &CLSID_MenuBand>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IDeskBand,
    public IObjectWithSite,
    public IInputObject,
    public IPersistStream,
    public IOleCommandTarget,
    public IServiceProvider,
    public IMenuPopup,
    public IMenuBand,
    public IShellMenu2,
    public IWinEventHandler
{
public:
    CMenuBand();
    virtual ~CMenuBand();

    DECLARE_REGISTRY_RESOURCEID(IDR_MENUBAND)
    DECLARE_NOT_AGGREGATABLE(CMenuBand)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CMenuBand)
        COM_INTERFACE_ENTRY_IID(IID_IDeskBand, IDeskBand)
        COM_INTERFACE_ENTRY_IID(IID_IDockingWindow, IDeskBand)
        COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IDeskBand)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
        COM_INTERFACE_ENTRY_IID(IID_IInputObject, IInputObject)
        COM_INTERFACE_ENTRY_IID(IID_IPersistStream, IPersistStream)
        COM_INTERFACE_ENTRY_IID(IID_IPersist, IPersistStream)
        COM_INTERFACE_ENTRY_IID(IID_IOleCommandTarget, IOleCommandTarget)
        COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
        COM_INTERFACE_ENTRY_IID(IID_IMenuPopup, IMenuPopup)
        COM_INTERFACE_ENTRY_IID(IID_IDeskBar, IMenuPopup)
        COM_INTERFACE_ENTRY_IID(IID_IMenuBand, IMenuBand)
        COM_INTERFACE_ENTRY_IID(IID_IShellMenu, IShellMenu2)
        COM_INTERFACE_ENTRY_IID(IID_IShellMenu2, IShellMenu2)
        COM_INTERFACE_ENTRY_IID(IID_IWinEventHandler, IWinEventHandler)
    END_COM_MAP()

    // IOleWindow, IDockingWindow, IDeskBand
    STDMETHOD(GetWindow)(HWND *Window) override;
    STDMETHOD(ContextSensitiveHelp)(BOOL Enter) override;
    STDMETHOD(ShowDW)(BOOL Show) override;
    STDMETHOD(CloseDW)(DWORD Reserved) override;
    STDMETHOD(ResizeBorderDW)(LPCRECT Border, IUnknown *Site, BOOL Reserved) override;
    STDMETHOD(GetBandInfo)(DWORD Id, DWORD Mode, DESKBANDINFO *Info) override;

    // IObjectWithSite
    STDMETHOD(SetSite)(IUnknown *Site) override;
    STDMETHOD(GetSite)(REFIID Interface, void **Site) override;

    // IInputObject
    STDMETHOD(UIActivateIO)(BOOL Activate, MSG *Message) override;
    STDMETHOD(HasFocusIO)() override;
    STDMETHOD(TranslateAcceleratorIO)(MSG *Message) override;

    // IPersist, IPersistStream
    STDMETHOD(GetClassID)(CLSID *Class) override;
    STDMETHOD(IsDirty)() override;
    STDMETHOD(Load)(IStream *Stream) override;
    STDMETHOD(Save)(IStream *Stream, BOOL ClearDirty) override;
    STDMETHOD(GetSizeMax)(ULARGE_INTEGER *Size) override;

    // IOleCommandTarget
    STDMETHOD(QueryStatus)(const GUID *Group, ULONG Count, OLECMD Commands[], OLECMDTEXT *Text) override;
    STDMETHOD(Exec)(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out) override;

    // IServiceProvider
    STDMETHOD(QueryService)(REFGUID Service, REFIID Interface, void **Object) override;

    // IDeskBar, IMenuPopup
    STDMETHOD(SetClient)(IUnknown *Client) override;
    STDMETHOD(GetClient)(IUnknown **Client) override;
    STDMETHOD(OnPosRectChangeDB)(RECT *Room) override;
    STDMETHOD(Popup)(POINTL *Point, RECTL *Exclude, MP_POPUPFLAGS Flags) override;
    STDMETHOD(OnSelect)(DWORD Type) override;
    STDMETHOD(SetSubMenu)(IMenuPopup *Menu, BOOL Set) override;

    // IMenuBand
    STDMETHOD(IsMenuMessage)(MSG *Message) override;
    STDMETHOD(TranslateMenuMessage)(MSG *Message, LRESULT *Result) override;

    // IShellMenu
    STDMETHOD(Initialize)(IShellMenuCallback *Owner, UINT Id, UINT Ancestor, DWORD Flags) override;
    STDMETHOD(GetMenuInfo)(IShellMenuCallback **Owner, UINT *Id, UINT *Ancestor, DWORD *Flags) override;
    STDMETHOD(SetShellFolder)(IShellFolder *Folder, LPCITEMIDLIST Location, HKEY Key, DWORD Flags) override;
    STDMETHOD(GetShellFolder)(DWORD *Flags, LPITEMIDLIST *Location, REFIID Interface, void **Object) override;
    STDMETHOD(SetMenu)(HMENU Menu, HWND Window, DWORD Flags) override;
    STDMETHOD(GetMenu)(HMENU *Menu, HWND *Window, DWORD *Flags) override;
    STDMETHOD(InvalidateItem)(LPSMDATA Data, DWORD Flags) override;
    STDMETHOD(GetState)(LPSMDATA Data) override;
    STDMETHOD(SetMenuToolbar)(IUnknown *Toolbar, DWORD Flags) override;

    // IShellMenu2
    STDMETHOD(GetSubMenu)() override;
    STDMETHOD(SetToolbar)() override;
    STDMETHOD(SetMinWidth)() override;
    STDMETHOD(SetNoBorder)() override;
    STDMETHOD(SetTheme)() override;

    // IWinEventHandler
    STDMETHOD(OnWinEvent)(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result) override;
    STDMETHOD(IsWindowOwner)(HWND Window) override;

    // For the button bars
    HRESULT _CallCBWithItemId(UINT Id, UINT Message, WPARAM wParam, LPARAM lParam);
    HRESULT _CallCBWithItemPidl(LPITEMIDLIST Item, UINT Message, WPARAM wParam, LPARAM lParam);
    HRESULT _TrackSubMenu(HMENU Menu, INT x, INT y, RECT &Exclude);
    HRESULT _TrackContextMenu(IContextMenu *Menu, INT x, INT y);
    HRESULT _OnPopupSubMenu(IShellMenu *Menu, POINTL *Point, RECTL *Exclude, BOOL ByKey);
    HRESULT _CancelCurrentPopup();
    HRESULT _ChangeHotItem(CMenuToolbarBase *Bar, INT Item, DWORD Flags);
    HRESULT _ChangePopupItem(CMenuToolbarBase *Bar, INT Item);
    HRESULT AdjustForTheme(BOOL Flat);
    BOOL UseBigIcons() const { return m_BigIcons; }

    // For the focus manager as well
    HRESULT _GetTopLevelWindow(HWND *Window);
    HRESULT _MenuItemSelect(DWORD Type);
    HRESULT _BeforeCancelPopup();
    HRESULT _DisableMouseTrack(BOOL Disable);
    HRESULT _SetChildBand(CMenuBand *Child);
    HRESULT _SetParentBand(CMenuBand *Parent);
    HRESULT _IsPopup();
    HRESULT _IsTracking();
    HRESULT _HasSubMenu();
    HRESULT _KillPopupTimers();
    HRESULT _MenuBarMouseDown(HWND Window, INT Index, BOOL Left);
    HRESULT _MenuBarMouseUp(HWND Window, INT Index, BOOL Left);

    // For the band whose menu this one opened
    VOID _ForgetSubMenu();

private:
    BOOL IsVertical() const { return (m_Flags & SMINIT_VERTICAL) != 0; }
    HRESULT CallOwner(UINT Message, WPARAM wParam, LPARAM lParam, DWORD Mask = 0, UINT Id = 0, LPITEMIDLIST Item = NULL);
    HWND GetOwnerWindow();
    BOOL FindTopLevel(REFGUID Service);
    VOID AskForOrder();
    VOID OpenBar(CMenuToolbarBase *Bar);
    VOID FillBars();
    VOID FillAgain();
    VOID FillItems();
    CMenuToolbarBase *GetBar(BOOL Top);
    CMenuToolbarBase *GetWindowBar(HWND Window);
    HRESULT SelectByKey(DWORD Key);
    VOID SelectByIndex(INT Index);
    HRESULT ExecuteHotItem();
    HRESULT SelectLeft();
    HRESULT SelectRight();

    CMenuFocusManager *m_FocusManager;
    CMenuStaticToolbar *m_Entries;
    CMenuSFToolbar *m_Items;

    CComPtr<IShellMenuCallback> m_Owner;
    void *m_OwnerData;
    UINT m_Id;
    UINT m_Ancestor;
    DWORD m_Flags;

    CComPtr<IUnknown> m_Site;
    HWND m_Window;
    HWND m_TopLevel;
    BOOL m_BigIcons;
    BOOL m_Shown;
    BOOL m_Filled;

    /* The windows around the menu that this one opened and around this one, and the menu that opened this one */
    CComPtr<IMenuPopup> m_Child;
    CComPtr<IMenuPopup> m_Parent;
    CComPtr<CMenuBand> m_ParentBand;

    CMenuToolbarBase *m_HotBar;
    INT m_HotItem;
    CMenuToolbarBase *m_PopupBar;
    INT m_PopupItem;
    HMENU m_TrackedMenu;
    HWND m_TrackedOwner;
    BOOL m_InContextMenu;
};
