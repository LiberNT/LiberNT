/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An open menu for the tests that use its keys and its mouse
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include "menuparts.h"
#include <commctrl.h>

#ifndef SMC_EXEC
#define SMC_EXEC 4
#endif

namespace
{

/* What the owner of a menu hears. Only the messages that are documented, and the one that runs an entry */
class CMenuOwner : public IShellMenuCallback
{
public:
    INT m_Image = -1;
    IContextMenu *m_Context = NULL;
    WCHAR m_LastItem[MAX_PATH] = L"";

    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (!IsEqualIID(Interface, IID_IUnknown) && !IsEqualIID(Interface, IID_IShellMenuCallback))
            return E_NOINTERFACE;
        *Object = static_cast<IShellMenuCallback *>(this);
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }

    STDMETHODIMP CallbackSM(LPSMDATA Menu, UINT Message, WPARAM wParam, LPARAM lParam) override
    {
        switch (Message)
        {
            case SMC_INITMENU:
                Log("init ");
                break;
            case SMC_EXITMENU:
                Log("exit ");
                break;
            case SMC_EXEC:
                Log("run(%u) ", Menu->uId);
                break;
            case SMC_GETOBJECT:
                Log("object(%u) ", Menu->uId);
                if (m_Context && IsEqualIID(*reinterpret_cast<const IID *>(wParam), IID_IContextMenu))
                    return m_Context->QueryInterface(IID_IContextMenu, reinterpret_cast<void **>(lParam));
                break;
            case SMC_SFEXEC:
                Log("item ");
                NameItem(Menu);
                return S_OK;
            case SMC_GETINFO:
                Describe(Menu, reinterpret_cast<SMINFO *>(lParam));
                return S_OK;
        }
        return S_FALSE;
    }

protected:
    void NameItem(LPSMDATA Menu)
    {
        STRRET Name;

        m_LastItem[0] = 0;
        if (Menu->psf && Menu->pidlItem && Menu->psf->GetDisplayNameOf(Menu->pidlItem, SHGDN_NORMAL, &Name) == S_OK)
            StrRetToBufW(&Name, Menu->pidlItem, m_LastItem, _countof(m_LastItem));
    }

    void Describe(LPSMDATA Menu, SMINFO *Info)
    {
        MENUITEMINFOW Entry = { sizeof(Entry) };

        Entry.fMask = MIIM_SUBMENU | MIIM_FTYPE | MIIM_STATE;
        GetMenuItemInfoW(Menu->hmenu, Menu->uId, FALSE, &Entry);
        if (Info->dwMask & SMIM_ICON)
            Info->iIcon = m_Image;
        if (Info->dwMask & SMIM_TYPE)
            Info->dwType = Entry.fType & MFT_SEPARATOR ? SMIT_SEPARATOR : SMIT_STRING;
        if (Info->dwMask & SMIM_FLAGS)
            Info->dwFlags |= (Entry.hSubMenu ? SMIF_SUBMENU : 0) | (Entry.fState & MFS_GRAYED ? SMIF_DISABLED : 0);
    }
};

/* A band, the window it belongs to and the parent S that hears what was chosen */
struct CMenuWorld
{
    CComPtr<IShellMenu> Band;
    CComPtr<IMenuBand> Loop;
    CMenuPart Parent;
    CMenuOwner Owner;
    HWND OwnerWindow = NULL, Window = NULL, Around = NULL;
    HMENU Entries = NULL;
    UINT Delay = 400;
    CHAR State[256];

    CMenuWorld() : Parent('S') {}

    static void AddMenu(HMENU Menu, HMENU Sub, UINT Id, PCWSTR Text)
    {
        MENUITEMINFOW Entry = { sizeof(Entry) };

        Entry.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_STRING;
        Entry.wID = Id;
        Entry.hSubMenu = Sub;
        Entry.dwTypeData = const_cast<PWSTR>(Text);
        InsertMenuItemW(Menu, GetMenuItemCount(Menu), TRUE, &Entry);
    }

    static HMENU MakeEntries()
    {
        HMENU Menu = CreatePopupMenu(), Sub = CreatePopupMenu(), Deep = CreatePopupMenu();

        AppendMenuW(Deep, MF_STRING, 221, L"&Ping");
        AppendMenuW(Deep, MF_STRING, 222, L"P&ong");
        AppendMenuW(Sub, MF_STRING, 21, L"&One");
        AddMenu(Sub, Deep, 22, L"&Two");
        AppendMenuW(Sub, MF_STRING, 23, L"T&hree");
        AppendMenuW(Menu, MF_STRING, 1, L"&Alpha");
        AddMenu(Menu, Sub, 2, L"&Beta");
        AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(Menu, MF_STRING, 3, L"&Gamma");
        AppendMenuW(Menu, MF_STRING, 4, L"&Golf");
        AppendMenuW(Menu, MF_STRING | MF_GRAYED, 5, L"&Delta");
        AppendMenuW(Menu, MF_STRING, 6, L"Epsilon");
        return Menu;
    }

    void Start(LONG x, LONG y, LONG Width, LONG Height)
    {
        WNDCLASSW Class = {};

        SystemParametersInfoW(SPI_GETMENUSHOWDELAY, 0, &Delay, 0);
        SetCursorPos(900, 50);
        Class.lpfnWndProc = DefWindowProcW;
        Class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        Class.lpszClassName = L"MenuOwner";
        RegisterClassW(&Class);
        OwnerWindow = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, y, Width, Height, NULL, NULL, NULL, NULL);
        SetForegroundWindow(OwnerWindow);
        Parent.m_Window = OwnerWindow;
        Parent.m_Refused[0] = &IID_IInputObject;
        ok_hex(CoCreateInstance(CLSID_MenuBand, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellMenu, &Band)), S_OK);
        ok_hex(Band->QueryInterface(IID_PPV_ARG(IMenuBand, &Loop)), S_OK);
    }

    void End()
    {
        ok_ptr(GetCapture(), NULL);
        Loop.Release();
        Band.Release();
        DestroyWindow(OwnerWindow);
        DestroyMenu(Entries);
    }

    /* A program with an open menu asks the band first */
    void Settle(DWORD Time)
    {
        const DWORD End = GetTickCount() + Time;
        MSG Message;

        do
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            {
                LRESULT Answer = 0;

                if (Loop->IsMenuMessage(&Message) == S_OK || Loop->TranslateMenuMessage(&Message, &Answer) == S_OK)
                    continue;
                TranslateMessage(&Message);
                DispatchMessageW(&Message);
            }
            MsgWaitForMultipleObjects(0, NULL, FALSE, 5, QS_ALLINPUT);
        } while ((LONG)(End - GetTickCount()) > 0);
    }

    static BOOL CALLBACK FindButtons(HWND Child, LPARAM Found)
    {
        WCHAR Name[32];

        GetClassNameW(Child, Name, _countof(Name));
        if (wcscmp(Name, TOOLBARCLASSNAMEW))
            return TRUE;
        *reinterpret_cast<HWND *>(Found) = Child;
        return FALSE;
    }

    static HWND ButtonsOf(HWND Menu)
    {
        HWND Buttons = NULL;

        EnumChildWindows(Menu, FindButtons, reinterpret_cast<LPARAM>(&Buttons));
        return Buttons;
    }

    /* The marked entry of every open menu, the innermost first */
    static BOOL CALLBACK Collect(HWND Menu, LPARAM This)
    {
        CMenuWorld *World = reinterpret_cast<CMenuWorld *>(This);
        WCHAR Name[32];
        HWND Buttons = NULL;
        SIZE_T Used = strlen(World->State);

        GetClassNameW(Menu, Name, _countof(Name));
        if (!IsWindowVisible(Menu) || wcscmp(Name, L"BaseBar"))
            return TRUE;
        EnumChildWindows(Menu, FindButtons, reinterpret_cast<LPARAM>(&Buttons));
        StringCchPrintfA(World->State + Used, _countof(World->State) - Used, "%d ", static_cast<int>(SendMessageW(Buttons, TB_GETHOTITEM, 0, 0)));
        return TRUE;
    }

    struct SEARCH
    {
        HWND Found;
        int Index;
    };

    static BOOL CALLBACK CountMenus(HWND Menu, LPARAM This)
    {
        SEARCH *Search = reinterpret_cast<SEARCH *>(This);
        WCHAR Name[32];

        GetClassNameW(Menu, Name, _countof(Name));
        if (IsWindowVisible(Menu) && !wcscmp(Name, L"BaseBar") && !Search->Index--)
            Search->Found = Menu;
        return !Search->Found;
    }

    static HWND FindMenu(int Index)
    {
        SEARCH Search = { NULL, Index };

        EnumThreadWindows(GetCurrentThreadId(), CountMenus, reinterpret_cast<LPARAM>(&Search));
        return Search.Found;
    }

    PCSTR Menus()
    {
        State[0] = 0;
        EnumThreadWindows(GetCurrentThreadId(), Collect, reinterpret_cast<LPARAM>(this));
        return State;
    }

    POINT PlaceOf(int Index)
    {
        HWND Buttons = NULL;
        RECT Entry = {};
        POINT Place;

        EnumChildWindows(Around, FindButtons, reinterpret_cast<LPARAM>(&Buttons));
        SendMessageW(Buttons, TB_GETITEMRECT, Index, reinterpret_cast<LPARAM>(&Entry));
        MapWindowPoints(Buttons, NULL, reinterpret_cast<POINT *>(&Entry), 2);
        Place.x = Entry.left + 10;
        Place.y = (Entry.top + Entry.bottom) / 2;
        return Place;
    }

    void Key(WORD Code)
    {
        INPUT Input[2] = {};

        for (UINT i = 0; i < _countof(Input); i++)
        {
            Input[i].type = INPUT_KEYBOARD;
            Input[i].ki.wVk = Code;
            Input[i].ki.dwFlags = i ? KEYEVENTF_KEYUP : 0;
        }
        SendInput(_countof(Input), Input, sizeof(*Input));
        Settle(60);
    }

    void Mouse(DWORD Flags, POINT Place, DWORD Time)
    {
        INPUT Input = {};

        Input.type = INPUT_MOUSE;
        Input.mi.dwFlags = Flags | MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
        Input.mi.dx = (Place.x * 65536 + 32768) / GetSystemMetrics(SM_CXSCREEN);
        Input.mi.dy = (Place.y * 65536 + 32768) / GetSystemMetrics(SM_CYSCREEN);
        SendInput(1, &Input, sizeof(Input));
        Settle(Time);
    }
};

/* A menu that popped up */
struct COpenMenu : CMenuWorld
{
    CComPtr<IMenuPopup> Popup;
    CComPtr<IBandSite> Site;

    void Open(BOOL BigPictures = FALSE, IShellFolder *Folder = NULL, LPCITEMIDLIST Location = NULL, IShellMenuCallback *Own = NULL)
    {
        POINTL Point = { 200, 200 };
        CComPtr<IBanneredBar> Banner;

        Start(600, 400, 200, 100);
        Entries = MakeEntries();
        ok_hex(CoCreateInstance(CLSID_MenuDeskBar, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IMenuPopup, &Popup)), S_OK);
        ok_hex(CoCreateInstance(CLSID_MenuBandSite, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IBandSite, &Site)), S_OK);
        ok_hex(Band->Initialize(Own ? Own : &Owner, -1, ANCESTORDEFAULT, SMINIT_VERTICAL | SMINIT_TOPLEVEL), S_OK);
        if (Folder)
            ok_hex(Band->SetShellFolder(Folder, Location, NULL, SMSET_BOTTOM), S_OK);
        else
            ok_hex(Band->SetMenu(Entries, OwnerWindow, SMSET_TOP), S_OK);
        ok_hex(Popup->SetClient(Site), S_OK);
        ok_hex(Site->AddBand(Band), S_OK);
        if (BigPictures)
        {
            ok_hex(Popup->QueryInterface(IID_PPV_ARG(IBanneredBar, &Banner)), S_OK);
            ok_hex(Banner->SetIconSize(BMICON_LARGE), S_OK);
            Banner.Release();
        }
        ok_hex(IUnknown_SetSite(Popup, static_cast<IDeskBarClient *>(&Parent)), S_OK);
        ok_hex(Popup->GetWindow(&Window), S_OK);
        Around = Window;
        ok_hex(Popup->Popup(&Point, NULL, MPPF_BOTTOM | MPPF_SETFOCUS | MPPF_NOANIMATE), S_FALSE);
        Settle(50);
        g_Log[0] = 0;
    }

    void Close()
    {
        Popup->OnSelect(MPOS_FULLCANCEL);
        Settle(20);
        ok_hex(IUnknown_SetSite(Popup, NULL), S_OK);
        Site.Release();
        Popup.Release();
        End();
    }
};

/* A menu bar in a window that gives it its messages. The parent of a bar does not have to know about menus */
struct CMenuBar : CMenuWorld
{
    static CMenuBar *Current;
    CComPtr<IDockingWindow> Dock;
    CComPtr<IObjectWithSite> Sited;
    CComPtr<IInputObject> Input;
    CComPtr<IWinEventHandler> Events;
    WNDPROC Before = NULL;

    static LRESULT CALLBACK Forward(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
    {
        const HWND From = Message == WM_NOTIFY ? reinterpret_cast<NMHDR *>(lParam)->hwndFrom : Message == WM_COMMAND ? reinterpret_cast<HWND>(lParam) : NULL;
        LRESULT Answer = 0;

        if (!From || Current->Events->IsWindowOwner(From) != S_OK)
            return CallWindowProcW(Current->Before, Window, Message, wParam, lParam);
        Current->Events->OnWinEvent(From, Message, wParam, lParam, &Answer);
        return Answer;
    }

    static HMENU MakeBarEntries()
    {
        HMENU Menu = CreatePopupMenu(), First = CreatePopupMenu(), Second = CreatePopupMenu(), Deep = CreatePopupMenu();

        AppendMenuW(First, MF_STRING, 21, L"&One");
        AppendMenuW(First, MF_STRING, 22, L"&Two");
        AppendMenuW(First, MF_STRING, 23, L"T&hree");
        AppendMenuW(Second, MF_STRING, 31, L"&Ping");
        AppendMenuW(Second, MF_STRING, 32, L"P&ong");
        AppendMenuW(Deep, MF_STRING, 331, L"&Leaf");
        AddMenu(Second, Deep, 33, L"&Nest");
        AppendMenuW(Menu, MF_STRING, 1, L"&Alpha");
        AddMenu(Menu, First, 2, L"&Beta");
        AddMenu(Menu, Second, 3, L"&Gamma");
        AppendMenuW(Menu, MF_STRING, 4, L"&Delta");
        return Menu;
    }

    void Open(HMENU Own = NULL, IShellMenuCallback *Listener = NULL)
    {
        Current = this;
        Start(200, 60, 600, 120);
        Parent.m_Refused[1] = &IID_IMenuPopup;
        Parent.m_Refused[2] = &IID_IServiceProvider;
        Parent.m_Refused[3] = &IID_IOleCommandTarget;
        Entries = Own ? Own : MakeBarEntries();
        ok_hex(Band->QueryInterface(IID_PPV_ARG(IDockingWindow, &Dock)), S_OK);
        ok_hex(Band->QueryInterface(IID_PPV_ARG(IObjectWithSite, &Sited)), S_OK);
        ok_hex(Band->QueryInterface(IID_PPV_ARG(IInputObject, &Input)), S_OK);
        ok_hex(Band->QueryInterface(IID_PPV_ARG(IWinEventHandler, &Events)), S_OK);
        ok_hex(Band->Initialize(Listener ? Listener : &Owner, -1, ANCESTORDEFAULT, SMINIT_HORIZONTAL | SMINIT_TOPLEVEL), S_OK);
        ok_hex(Band->SetMenu(Entries, OwnerWindow, SMSET_TOP), S_OK);
        ok_hex(Sited->SetSite(static_cast<IDeskBarClient *>(&Parent)), S_OK);
        Dock->ShowDW(TRUE);
        ok_hex(Dock->GetWindow(&Window), S_OK);
        Around = OwnerWindow;
        SetWindowPos(Window, NULL, 0, 0, 500, 22, SWP_NOZORDER | SWP_SHOWWINDOW);
        Before = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(OwnerWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(Forward)));
        Settle(50);
        g_Log[0] = 0;
    }

    void Close()
    {
        ok_hex(Input->UIActivateIO(FALSE, NULL), S_FALSE);
        Settle(20);
        SetWindowLongPtrW(OwnerWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(Before));
        ok_hex(Dock->CloseDW(0), S_OK);
        ok_hex(Sited->SetSite(NULL), S_OK);
        Events.Release();
        Input.Release();
        Sited.Release();
        Dock.Release();
        End();
    }

    void Press(int Index, DWORD Time = 60) { Mouse(MOUSEEVENTF_LEFTDOWN, PlaceOf(Index), Time); }
    void Release(int Index) { Mouse(MOUSEEVENTF_LEFTUP, PlaceOf(Index), 60); }
    void Hover(int Index) { Mouse(0, PlaceOf(Index), 60); }
};

CMenuBar *CMenuBar::Current;

/* One step: what was done, the marked entry of every open menu and what was heard */
#define CHECK_STEP(Open, Step, Marked, Heard) \
    do { \
        ok((Open).Menus() && !strcmp((Open).State, Marked), "%s: menus '%s', expected '%s'\n", Step, (Open).State, Marked); \
        ok(!strcmp(g_Log, Heard), "%s: heard '%s', expected '%s'\n", Step, g_Log, Heard); \
        g_Log[0] = 0; \
    } while (0)

}
