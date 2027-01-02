/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A menu of the shell: what it shows, and what the user does with it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include "menulook.h"
#include "menupane.h"

/*
 * A menu band shows a menu of the system, a folder or both, as a menu or as a menu bar. What the mouse and the keys do is the same in all
 * of it: one entry has the mark, and the menu below one entry can be open.
 */
class CShellMenuBand :
    public CComCoClass<CShellMenuBand, &CLSID_MenuBand>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IShellMenu2,
    public IMenuBand,
    public IMenuPopup,
    public IWinEventHandler,
    public IServiceProvider,
    public IDeskBand,
    public IInputObject,
    public IObjectWithSite,
    public IOleCommandTarget,
    public IPersistStream
{
public:
    CShellMenuBand();
    VOID FinalRelease();

    DECLARE_REGISTRY_RESOURCEID(IDR_SHELL_MENU_BAND)
    DECLARE_NOT_AGGREGATABLE(CShellMenuBand)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CShellMenuBand)
        COM_INTERFACE_ENTRY_IID(IID_IShellMenu2, IShellMenu2)
        COM_INTERFACE_ENTRY_IID(IID_IShellMenu, IShellMenu2)
        COM_INTERFACE_ENTRY_IID(IID_IMenuBand, IMenuBand)
        COM_INTERFACE_ENTRY_IID(IID_IMenuPopup, IMenuPopup)
        COM_INTERFACE_ENTRY_IID(IID_IDeskBar, IMenuPopup)
        COM_INTERFACE_ENTRY_IID(IID_IWinEventHandler, IWinEventHandler)
        COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
        COM_INTERFACE_ENTRY_IID(IID_IDeskBand, IDeskBand)
        COM_INTERFACE_ENTRY_IID(IID_IDockingWindow, IDeskBand)
        COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IDeskBand)
        COM_INTERFACE_ENTRY_IID(IID_IInputObject, IInputObject)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
        COM_INTERFACE_ENTRY_IID(IID_IOleCommandTarget, IOleCommandTarget)
        COM_INTERFACE_ENTRY_IID(IID_IPersistStream, IPersistStream)
        COM_INTERFACE_ENTRY_IID(IID_IPersist, IPersistStream)
    END_COM_MAP()

    /* IShellMenu */
    STDMETHODIMP Initialize(IShellMenuCallback *Owner, UINT Id, UINT Ancestor, DWORD Flags) override;
    STDMETHODIMP GetMenuInfo(IShellMenuCallback **Owner, UINT *Id, UINT *Ancestor, DWORD *Flags) override;
    STDMETHODIMP SetMenu(HMENU Menu, HWND Window, DWORD Flags) override;
    STDMETHODIMP GetMenu(HMENU *Menu, HWND *Window, DWORD *Flags) override;
    STDMETHODIMP SetShellFolder(IShellFolder *Folder, LPCITEMIDLIST Location, HKEY Key, DWORD Flags) override;
    STDMETHODIMP GetShellFolder(DWORD *Flags, LPITEMIDLIST *Location, REFIID Interface, void **Folder) override;
    STDMETHODIMP InvalidateItem(LPSMDATA About, DWORD Flags) override;
    /* TODO: describe the entry with the mark */
    STDMETHODIMP GetState(LPSMDATA) override { return E_FAIL; }
    /* TODO: show a button bar of the owner as a part of the menu */
    STDMETHODIMP SetMenuToolbar(IUnknown *, DWORD) override { return E_INVALIDARG; }

    /* TODO: IShellMenu2 declares its methods without their arguments, so none of them can do its work */
    STDMETHODIMP GetSubMenu() override { return E_NOTIMPL; }
    STDMETHODIMP SetToolbar() override { return S_OK; }
    STDMETHODIMP SetMinWidth() override { return m_System ? S_OK : E_FAIL; }
    STDMETHODIMP SetNoBorder() override { return S_OK; }
    STDMETHODIMP SetTheme() override { return S_OK; }

    /* IMenuBand */
    STDMETHODIMP IsMenuMessage(MSG *Message) override;
    STDMETHODIMP TranslateMenuMessage(MSG *Message, LRESULT *Result) override;

    /* IDeskBar and IMenuPopup */
    STDMETHODIMP SetClient(IUnknown *) override { return E_NOTIMPL; }
    STDMETHODIMP GetClient(IUnknown **) override { return E_NOTIMPL; }
    STDMETHODIMP OnPosRectChangeDB(RECT *Room) override;
    STDMETHODIMP Popup(POINTL *, RECTL *, MP_POPUPFLAGS) override { return E_NOTIMPL; }
    STDMETHODIMP OnSelect(DWORD Type) override;
    STDMETHODIMP SetSubMenu(IMenuPopup *, BOOL) override { return S_OK; }

    /* IWinEventHandler */
    STDMETHODIMP OnWinEvent(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result) override;
    STDMETHODIMP IsWindowOwner(HWND Window) override { return PaneOfWindow(Window) ? S_OK : S_FALSE; }

    /* IServiceProvider */
    STDMETHODIMP QueryService(REFGUID Service, REFIID Interface, void **Object) override;

    /* IOleWindow, IDockingWindow and IDeskBand */
    STDMETHODIMP GetWindow(HWND *Window) override;
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP ShowDW(BOOL Show) override;
    STDMETHODIMP CloseDW(DWORD Reserved) override;
    STDMETHODIMP ResizeBorderDW(LPCRECT, IUnknown *, BOOL) override { return S_OK; }
    STDMETHODIMP GetBandInfo(DWORD Id, DWORD Mode, DESKBANDINFO *Info) override;

    /* IInputObject */
    STDMETHODIMP UIActivateIO(BOOL Activate, MSG *Message) override;
    STDMETHODIMP HasFocusIO() override;
    STDMETHODIMP TranslateAcceleratorIO(MSG *) override { return S_FALSE; }

    /* IObjectWithSite */
    STDMETHODIMP SetSite(IUnknown *Site) override;
    STDMETHODIMP GetSite(REFIID Interface, void **Site) override;

    /* IOleCommandTarget */
    STDMETHODIMP QueryStatus(const GUID *, ULONG, OLECMD *, OLECMDTEXT *) override { return OLECMDERR_E_UNKNOWNGROUP; }
    STDMETHODIMP Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out) override;

    /* IPersist and IPersistStream */
    STDMETHODIMP GetClassID(CLSID *) override { return E_NOTIMPL; }
    STDMETHODIMP IsDirty() override { return S_FALSE; }
    STDMETHODIMP Load(IStream *) override { return E_NOTIMPL; }
    STDMETHODIMP Save(IStream *, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP GetSizeMax(ULARGE_INTEGER *) override { return E_NOTIMPL; }

    BOOL IsVertical() const { return (m_Traits & SMINIT_VERTICAL) != 0; }
    BOOL HasOpenMenu() const { return m_Open.p != NULL; }
    VOID RunItem(IShellFolder *Folder, LPCITEMIDLIST Item);

    /* For the entries and their sources. S_FALSE is also the answer when there is no owner */
    HRESULT AskOwnerAbout(const CMenuEntry *Entry, UINT Message, WPARAM wParam = 0, LPARAM lParam = 0);
    HRESULT AskOwnerAboutFolder(UINT Message, WPARAM wParam = 0, LPARAM lParam = 0);
    HRESULT MakeMenuBelow(const CMenuEntry *Entry, IShellMenuCallback *Owner, UINT Number, IShellMenu **Menu);

    /* For the panes. An entry is NULL when the mouse is at none */
    const CMenuLook &Look() const { return m_Look; }
    BOOL IsLit(const CMenuEntry *Entry) const { return Entry == (m_Mark.p ? m_Mark.p : m_Open.p); }
    BOOL IsOpen(const CMenuEntry *Entry) const { return Entry == m_Open.p; }
    VOID OnMouseAt(CMenuPane *Pane, CMenuEntry *Entry);
    VOID OnPress(CMenuEntry *Entry, BOOL Left);
    VOID OnClick(CMenuEntry *Entry);
    VOID OnContextClick(CMenuEntry *Entry, HWND Window, POINT Place);
    VOID OnTimer();
    VOID OnOpenEntry(INT Index);
    BOOL TellContextMenu(UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result);

    /* The keys, for the panes and the tracker. FALSE says that the menu has no use for one */
    BOOL TakeKey(UINT Key);
    BOOL TakeLetter(WCHAR Typed);
    VOID Cancel(BOOL All);

    /* For the tracker */
    HWND SiteWindow() const { return m_Window; }
    HWND OwnerWindow();
    VOID SetOpener(CShellMenuBand *Opener) { m_Opener = Opener; }
    VOID LeaveBar();
    VOID LoseMark() { SetMark(NULL); }
    VOID CloseOpenMenu();

    /* The menu below an entry says that it is gone */
    VOID ForgetOpenMenu();
    VOID PostOpen(CMenuEntry *Entry);
    VOID ExpectClosingPress() { m_PressCloses = TRUE; }

private:
    HRESULT AskOwner(UINT Message, WPARAM wParam = 0, LPARAM lParam = 0);
    HRESULT CallOwner(SMDATA &About, UINT Message, WPARAM wParam, LPARAM lParam);
    BOOL FindFrameWindow(REFGUID Service);

    HRESULT AddPane(CMenuSource *Source, DWORD Flags);
    CMenuPane *PaneOfSource(const CMenuSource *Source) const;
    CMenuPane *PaneOfWindow(HWND Window) const;
    CMenuPane *PaneOfEntry(const CMenuEntry *Entry) const;
    VOID OpenPane(const CMenuSource *Source);
    VOID LetGoOf(const CMenuPane *Pane, const CMenuEntry *Entry);
    VOID TakeLook();
    VOID TellService(REFGUID Service, const GUID &Group, DWORD Command, DWORD Option);
    VOID TellSize();
    VOID AskForColour();
    VOID FillOnce();
    VOID FillAgain();
    VOID StartOver();
    HRESULT RenewEntry(UINT Number);
    SIZE FullSize() const;

    /* All entries from the first to the last, whichever pane they are in */
    INT CountEntries() const;
    CMenuEntry *EntryOf(INT Index) const;
    INT IndexOf(const CMenuEntry *Entry) const;
    CMenuEntry *FindChoice(INT Index, INT Step, INT Count) const;

    BOOL SetMark(CMenuEntry *Entry);
    VOID MarkByKey(CMenuEntry *Entry);
    VOID MarkByIndex(INT Index);
    BOOL MoveMark(INT Step);
    VOID ReturnMark();
    BOOL StopTimer();
    BOOL RunMark();
    BOOL GoLeft();
    BOOL GoRight();
    VOID EnterBar();

    BOOL OpenEntry(CMenuEntry *Entry, BOOL ByKey);
    VOID OpenMark();
    VOID OpenLater(CMenuEntry *Entry);
    VOID ShowMenu(IShellMenu *Menu, const RECT &Place, BOOL ByKey);
    VOID ShowSystemMenu(HMENU Menu, const RECT &Place, BOOL ByKey);

    DWORD m_Traits;

    /* Who hears of everything, and what is the same in all that it hears. A value of its own is in there as well */
    CComPtr<IShellMenuCallback> m_Owner;
    SMDATA m_Self;

    /* At most one pane for each of the two sources, from the top to the bottom. The panes own the sources */
    CSimpleArray<CMenuPane *> m_Panes;
    CSystemSource *m_System;
    CFolderSource *m_Folder;
    CMenuLook m_Look;
    BOOL m_BigPictures;
    BOOL m_Filled;
    BOOL m_IsVisible;

    /* The window with the panes, and the one that owns what opens from the menu */
    CComPtr<IUnknown> m_Host;
    HWND m_Window;
    HWND m_FrameWindow;

    /* The menus around this one: the popup that holds it, that of the menu below it, and the band that opened it */
    CComPtr<IMenuPopup> m_Around;
    CComPtr<IMenuPopup> m_Below;
    CComPtr<CShellMenuBand> m_Opener;

    /* What the user is at. A menu bar that has opened one menu also opens the next one without a click */
    CComPtr<CMenuEntry> m_Mark;
    CComPtr<CMenuEntry> m_Open;
    CComPtr<CMenuEntry> m_Pressed;
    CComPtr<IContextMenu> m_ContextMenu;
    HWND m_TimerWindow;
    BOOL m_OpensNext;
    BOOL m_PressCloses;
};
