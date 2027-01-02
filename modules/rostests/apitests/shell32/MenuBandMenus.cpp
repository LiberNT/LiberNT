/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the menus that open from a menu: context menus, those of folders and those further down
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menuworld.h"

namespace
{

/* A context menu with two commands, which writes down what it hears */
class CTwoCommands : public IContextMenu
{
public:
    HWND m_Window = NULL;

    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (!IsEqualIID(Interface, IID_IUnknown) && !IsEqualIID(Interface, IID_IContextMenu))
            return E_NOINTERFACE;
        *Object = static_cast<IContextMenu *>(this);
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }

    STDMETHODIMP QueryContextMenu(HMENU Menu, UINT Index, UINT First, UINT, UINT Flags) override
    {
        Log("commands(%d,%u,%x) ", GetMenuItemCount(Menu), Index, Flags);
        InsertMenuW(Menu, Index, MF_BYPOSITION | MF_STRING, First, L"One");
        InsertMenuW(Menu, Index + 1, MF_BYPOSITION | MF_STRING, First + 1, L"Two");
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 2);
    }
    STDMETHODIMP InvokeCommand(LPCMINVOKECOMMANDINFO Info) override
    {
        Log("command(%u,%lx,%d) ", static_cast<UINT>(reinterpret_cast<ULONG_PTR>(Info->lpVerb)), Info->fMask, Info->nShow);
        m_Window = Info->hwnd;
        return S_OK;
    }
    STDMETHODIMP GetCommandString(UINT_PTR, UINT, UINT *, LPSTR, UINT) override { return E_NOTIMPL; }
};

void SendKey(WORD Code, BOOL Down)
{
    INPUT Input = {};

    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = Code;
    Input.ki.dwFlags = Down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &Input, sizeof(Input));
}

/* A menu of the system has a loop of its own, so a timer types the keys for it, or clicks the second entry */
#define CLICK_SECOND 0xFFFF
const WORD *g_Keys;

void ClickSecond(HWND Window)
{
    const DWORD Buttons[] = { MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP };
    RECT Place = {};
    INPUT Input = {};

    ok(GetMenuItemRect(NULL, reinterpret_cast<HMENU>(SendMessageW(Window, MN_GETHMENU, 0, 0)), 1, &Place), "no place\n");
    Input.type = INPUT_MOUSE;
    Input.mi.dx = ((Place.left + Place.right) / 2 * 65536 + 32768) / GetSystemMetrics(SM_CXSCREEN);
    Input.mi.dy = ((Place.top + Place.bottom) / 2 * 65536 + 32768) / GetSystemMetrics(SM_CYSCREEN);
    for (DWORD Button : Buttons)
    {
        Input.mi.dwFlags = Button;
        SendInput(1, &Input, sizeof(Input));
    }
}

void CALLBACK TypeNextKey(HWND, UINT, UINT_PTR Timer, DWORD)
{
    const HWND Window = FindWindowW(L"#32768", NULL);

    if (!IsWindowVisible(Window))
        return;
    if (!*g_Keys)
    {
        KillTimer(NULL, Timer);
        return;
    }
    if (*g_Keys == CLICK_SECOND)
    {
        ClickSecond(Window);
        g_Keys++;
        return;
    }
    SendKey(*g_Keys, TRUE);
    SendKey(*g_Keys++, FALSE);
}

/* The menu stays open, and the entry keeps the mark */
void TestContextMenu()
{
    static const WORD Second[] = { VK_DOWN, VK_DOWN, VK_RETURN, 0 }, Click[] = { CLICK_SECOND, 0 };
    static const struct { WORD Held; PCSTR Heard; } Rows[] =
    {
        { 0, "object(1) commands(0,0,0) command(1,0,1) " },
        { VK_SHIFT, "object(1) commands(0,0,0) command(1,10000000,1) " },
        { VK_CONTROL, "object(1) commands(0,0,0) command(1,40000000,1) " },
    };
    CTwoCommands Commands;
    COpenMenu Menu;
    UINT_PTR Timer;
    CHAR Step[32];

    Menu.Owner.m_Context = &Commands;
    Menu.Open();
    Menu.Mouse(0, Menu.PlaceOf(0), 60);
    CHECK_STEP(Menu, "over the first", "0 ", "S.Select(5) ");
    for (UINT i = 0; i < _countof(Rows); i++)
    {
        g_Keys = Rows[i].Held == VK_CONTROL ? Click : Second;
        Commands.m_Window = NULL;
        if (Rows[i].Held)
            SendKey(Rows[i].Held, TRUE);
        Timer = SetTimer(NULL, 0, 60, TypeNextKey);
        Menu.Mouse(MOUSEEVENTF_RIGHTDOWN, Menu.PlaceOf(0), 60);
        Menu.Mouse(MOUSEEVENTF_RIGHTUP, Menu.PlaceOf(0), 200);
        KillTimer(NULL, Timer);
        if (Rows[i].Held)
            SendKey(Rows[i].Held, FALSE);
        Menu.Settle(20);
        StringCchPrintfA(Step, _countof(Step), "context menu %u", i);
        CHECK_STEP(Menu, Step, "0 ", Rows[i].Heard);
        ok(Commands.m_Window && IsChild(Menu.Window, Commands.m_Window), "%s: window %p\n", Step, Commands.m_Window);
    }
    Menu.Close();
}

/* A folder in the folder for temporary files */
class CTestFolder
{
public:
    CComPtr<IShellFolder> Folder;
    LPITEMIDLIST List = NULL;
    WCHAR m_Path[MAX_PATH];

    explicit CTestFolder(BOOL Fill) : m_Filled(Fill)
    {
        CComPtr<IShellFolder> Desktop;

        GetTempPathW(_countof(m_Path), m_Path);
        StringCchCatW(m_Path, _countof(m_Path), L"MenuBandMenus");
        StringCchPrintfW(m_Inner, _countof(m_Inner), L"%s\\Inner", m_Path);
        StringCchPrintfW(m_Deep, _countof(m_Deep), L"%s\\Deep", m_Inner);
        StringCchPrintfW(m_Text, _countof(m_Text), L"%s\\Text", m_Path);
        CreateDirectoryW(m_Path, NULL);
        if (Fill)
        {
            CreateDirectoryW(m_Inner, NULL);
            CloseHandle(CreateFileW(m_Deep, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
            CloseHandle(CreateFileW(m_Text, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
        }
        List = ILCreateFromPathW(m_Path);
        ok_hex(SHGetDesktopFolder(&Desktop), S_OK);
        ok_hex(Desktop->BindToObject(List, NULL, IID_PPV_ARG(IShellFolder, &Folder)), S_OK);
    }

    ~CTestFolder()
    {
        Folder.Release();
        ILFree(List);
        if (m_Filled)
        {
            DeleteFileW(m_Deep);
            DeleteFileW(m_Text);
            RemoveDirectoryW(m_Inner);
        }
        RemoveDirectoryW(m_Path);
    }

private:
    const BOOL m_Filled;
    WCHAR m_Inner[MAX_PATH], m_Deep[MAX_PATH], m_Text[MAX_PATH];
};

void CheckText(HWND Buttons, int Index, PCWSTR Expected)
{
    TBBUTTONINFOW Info = { sizeof(Info), TBIF_TEXT | TBIF_BYINDEX };
    WCHAR Text[64] = L"";

    Info.pszText = Text;
    Info.cchText = _countof(Text);
    SendMessageW(Buttons, TB_GETBUTTONINFOW, Index, reinterpret_cast<LPARAM>(&Info));
    ok(!wcscmp(Text, Expected), "entry %d is '%S', expected '%S'\n", Index, Text, Expected);
}

/* A folder without items says so. Its text can have the mark, but it is no command */
void TestEmptyFolder()
{
    CTestFolder Empty(FALSE);
    COpenMenu Menu;
    TBBUTTON Button = {};
    HWND Buttons;

    Menu.Open(FALSE, Empty.Folder, Empty.List);
    Buttons = CMenuWorld::ButtonsOf(Menu.Window);
    ok_int(static_cast<int>(SendMessageW(Buttons, TB_BUTTONCOUNT, 0, 0)), 1);
    SendMessageW(Buttons, TB_GETBUTTON, 0, reinterpret_cast<LPARAM>(&Button));
    ok_int(Button.idCommand, 0);
    ok_hex(Button.fsState & ~TBSTATE_WRAP, TBSTATE_ENABLED);
    ok_int(static_cast<SHORT>(Button.iBitmap), -1);
    Menu.Mouse(0, Menu.PlaceOf(0), 60);
    CHECK_STEP(Menu, "over the text", "0 ", "S.Select(5) ");
    Menu.Mouse(MOUSEEVENTF_LEFTDOWN, Menu.PlaceOf(0), 60);
    Menu.Mouse(MOUSEEVENTF_LEFTUP, Menu.PlaceOf(0), 60);
    CHECK_STEP(Menu, "clicked", "0 ", "");
    Menu.Mouse(MOUSEEVENTF_RIGHTDOWN, Menu.PlaceOf(0), 60);
    Menu.Mouse(MOUSEEVENTF_RIGHTUP, Menu.PlaceOf(0), 60);
    CHECK_STEP(Menu, "right button", "0 ", "");
    Menu.Key(VK_RETURN);
    CHECK_STEP(Menu, "return", "", "exit S.SubMenu(0) S.Select(0) ");
    Menu.Close();
}

/* Writes down all that a menu says about its folder. What only asks for services is not looked at here */
class CFolderOwner : public CMenuOwner
{
public:
    DWORD m_Hidden = 0, m_Added = 0;

    STDMETHODIMP CallbackSM(LPSMDATA Menu, UINT Message, WPARAM wParam, LPARAM lParam) override
    {
        SMINFO *Info = reinterpret_cast<SMINFO *>(lParam);
        WCHAR Folder[MAX_PATH] = L"", Above[MAX_PATH] = L"";

        NameItem(Menu);
        if (Menu->pidlFolder && SHGetPathFromIDListW(Menu->pidlFolder, Folder))
            PathStripPathW(Folder);
        GetTempPathW(_countof(Above), Above);
        PathRemoveBackslashW(Above);
        PathStripPathW(Above);
        if (!lstrcmpiW(Folder, Above))
            StringCchCopyW(Folder, _countof(Folder), L"Above");
        Log("%x(%d,%d,%d,%S,%S", Message, Menu->uId, Menu->uIdParent, Menu->uIdAncestor, Folder, m_LastItem);
        ok(!Menu->psf == !Menu->pidlFolder, "message %x: folder %p, location %p\n", Message, Menu->psf, Menu->pidlFolder);
        ok_hex(Menu->dwMask, Menu->pidlItem ? SMDM_SHELLFOLDER : 0);
        if (Message == SMC_GETSFOBJECT)
            Log(",%s", IsEqualIID(*reinterpret_cast<const IID *>(wParam), IID_IStream) ? "stream" :
                       IsEqualIID(*reinterpret_cast<const IID *>(wParam), IID_IShellMenu) ? "menu" :
                       IsEqualIID(*reinterpret_cast<const IID *>(wParam), IID_IShellMenuCallback) ? "owner" : "other");
        if (Message == SMC_GETSFINFO)
        {
            Log(",%lx,%lx,%lx,%d", Info->dwMask, Info->dwType, Info->dwFlags, Info->iIcon);
            Info->dwFlags = (Info->dwFlags | (wcscmp(m_LastItem, L"Text") ? 0 : m_Added)) & ~m_Hidden;
        }
        Log(") ");
        return Message == SMC_GETSFINFO || Message == SMC_SFEXEC ? S_OK : S_FALSE;
    }
};

/* Says only who runs an item */
class CRunOwner : public CMenuOwner
{
public:
    HRESULT m_Answer = S_FALSE;

    STDMETHODIMP CallbackSM(LPSMDATA, UINT Message, WPARAM, LPARAM) override { return Message == SMC_SFEXEC ? m_Answer : S_FALSE; }
};

void CheckHeard(PCSTR Step, PCSTR Expected)
{
    PSTR Service;

    while ((Service = strstr(g_Log, "S.Service(")) != NULL)
    {
        PCSTR End = strchr(Service, ' ') + 1;

        memmove(Service, End, strlen(End) + 1);
    }
    ok(!strcmp(g_Log, Expected), "%s: heard\n'%s', expected\n'%s'\n", Step, g_Log, Expected);
    g_Log[0] = 0;
}

/* The whole talk with the owner from the start to the end */
void TestFolderTalk()
{
    CTestFolder Filled(TRUE);
    CFolderOwner Owner;
    POINTL Point = { 200, 200 };

    g_Log[0] = 0;
    {
        CComPtr<IMenuPopup> Popup;
        CComPtr<IBandSite> Site;
        CMenuWorld Menu;

        Menu.Start(600, 400, 200, 100);
        ok_hex(CoCreateInstance(CLSID_MenuDeskBar, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IMenuPopup, &Popup)), S_OK);
        ok_hex(CoCreateInstance(CLSID_MenuBandSite, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IBandSite, &Site)), S_OK);
        ok_hex(Menu.Band->Initialize(&Owner, 3, ANCESTORDEFAULT, SMINIT_VERTICAL | SMINIT_TOPLEVEL), S_OK);
        CheckHeard("owner", "2(0,3,-1,,) ");
        ok_hex(Menu.Band->SetShellFolder(Filled.Folder, Filled.List, NULL, SMSET_BOTTOM), S_OK);
        CheckHeard("folder", "8(0,3,-1,Above,MenuBandMenus,stream) ");
        ok_hex(Popup->SetClient(Site), S_OK);
        ok_hex(Site->AddBand(Menu.Band), S_OK);
        ok_hex(IUnknown_SetSite(Popup, static_cast<IDeskBarClient *>(&Menu.Parent)), S_OK);
        ok_hex(Popup->GetWindow(&Menu.Window), S_OK);
        ok_hex(Popup->Popup(&Point, NULL, MPPF_BOTTOM | MPPF_SETFOCUS | MPPF_NOANIMATE), S_FALSE);
        Menu.Settle(50);
        CheckHeard("opened",
                   "S.SubMenu(1) 1(0,3,-1,MenuBandMenus,) 38(0,3,-1,MenuBandMenus,) 35(0,3,-1,Above,MenuBandMenus) 13(0,3,-1,Above,MenuBandMenus) "
                   "10000000(-1,3,-1,MenuBandMenus,Inner) 10000000(-1,3,-1,MenuBandMenus,Text) 17(-1,3,-1,MenuBandMenus,Text) "
                   "17(-1,3,-1,MenuBandMenus,Inner) 14(0,3,-1,Above,MenuBandMenus) 13(0,3,-1,Above,MenuBandMenus) "
                   "6(0,3,-1,MenuBandMenus,Inner,3,2,d,-1) 6(1,3,-1,MenuBandMenus,Text,3,2,5,-1) 14(0,3,-1,Above,MenuBandMenus) "
                   "8(0,3,-1,Above,MenuBandMenus,stream) 18(0,3,-1,Above,MenuBandMenus) S.Exec(MenuDeskBar,1,0) ");
        Menu.Key(VK_DOWN);
        CheckHeard("down", "a(0,3,-1,MenuBandMenus,Inner) S.Select(5) ");
        Menu.Key(VK_RIGHT);
        CheckHeard("right",
                   "8(0,3,-1,MenuBandMenus,Inner,menu) 8(0,3,-1,MenuBandMenus,Inner,owner) 2(0,-1,0,,) 8(0,-1,0,MenuBandMenus,Inner,stream) "
                   "1(0,-1,0,Inner,) 35(0,-1,0,MenuBandMenus,Inner) 13(0,-1,0,MenuBandMenus,Inner) 10000000(-1,-1,0,Inner,Deep) "
                   "17(-1,-1,0,Inner,Deep) 14(0,-1,0,MenuBandMenus,Inner) 13(0,-1,0,MenuBandMenus,Inner) 6(0,-1,0,Inner,Deep,3,2,5,-1) "
                   "14(0,-1,0,MenuBandMenus,Inner) 8(0,-1,0,MenuBandMenus,Inner,stream) 18(0,-1,0,MenuBandMenus,Inner) "
                   "a(0,-1,0,Inner,Deep) S.Select(5) ");
        Menu.Key(VK_RETURN);
        CheckHeard("return", 
                   "3(0,-1,0,Inner,) 3(0,3,-1,MenuBandMenus,) S.SubMenu(0) S.Select(0) 12(0,-1,0,Inner,Deep) 12(0,3,-1,MenuBandMenus,Inner) "
                   "9(0,-1,0,Inner,Deep) ");
        ok_hex(IUnknown_SetSite(Popup, NULL), S_OK);
        Site.Release();
        Popup.Release();
        Menu.End();
    }
    CheckHeard("released", "2b(0,-1,0,Inner,) 2b(0,3,-1,MenuBandMenus,) ");
}

/* The owner decides whether an item has a menu and is there at all, but not whether it can be chosen */
void TestFolderLook()
{
    static const struct { DWORD Hidden, Added; BYTE Folder, Text; } Rows[] =
    {
        { 0, 0, TBSTATE_ENABLED, TBSTATE_ENABLED },
        { SMIF_SUBMENU, SMIF_DISABLED, TBSTATE_ENABLED, TBSTATE_ENABLED },
        { SMIF_SUBMENU, SMIF_HIDDEN, TBSTATE_ENABLED, TBSTATE_ENABLED | TBSTATE_HIDDEN },
    };
    CTestFolder Filled(TRUE);

    for (UINT i = 0; i < _countof(Rows); i++)
    {
        CFolderOwner Owner;
        TBBUTTON Button = {};
        COpenMenu Menu;
        HWND Buttons;

        winetest_push_context("look %u", i);
        Owner.m_Hidden = Rows[i].Hidden;
        Owner.m_Added = Rows[i].Added;
        Menu.Open(FALSE, Filled.Folder, Filled.List, &Owner);
        Buttons = CMenuWorld::ButtonsOf(Menu.Window);
        SendMessageW(Buttons, TB_GETBUTTON, 0, reinterpret_cast<LPARAM>(&Button));
        ok_hex(Button.fsState & (TBSTATE_ENABLED | TBSTATE_HIDDEN), Rows[i].Folder);
        SendMessageW(Buttons, TB_GETBUTTON, 1, reinterpret_cast<LPARAM>(&Button));
        ok_hex(Button.fsState & (TBSTATE_ENABLED | TBSTATE_HIDDEN), Rows[i].Text);
        Menu.Key(VK_DOWN);
        Menu.Key(VK_RIGHT);
        ok(!strcmp(Menu.Menus(), Rows[i].Hidden ? "0 " : "0 0 "), "right: menus '%s'\n", Menu.State);
        Menu.Close();
        winetest_pop_context();
    }
}

/* What the objects around a menu hear while it gets its entries, and what the owner hears with that */
class CCountingOwner : public CMenuOwner
{
public:
    STDMETHODIMP CallbackSM(LPSMDATA Menu, UINT Message, WPARAM wParam, LPARAM lParam) override
    {
        if (Message == SMC_GETINFO)
            m_Asked++;
        if (Message == SMC_REFRESH || Message == 0x38)
            Log("%x ", Message);
        return CMenuOwner::CallbackSM(Menu, Message, wParam, lParam);
    }

    int m_Asked = 0;
};

#define POPUP(Command) "S.Service(Popup) S.Exec(MenuDeskBar," Command ") "

void TestTalkAround()
{
    static const struct { PCSTR Name, Show, Filled; DWORD Flags; } Rows[] =
    {
        { "menu", "init 38 " POPUP("4,1") POPUP("2,0") POPUP("3,0"), POPUP("2,0"), SMINIT_VERTICAL },
        { "bar", "init 38 " POPUP("4,1") "S.Exec(DeskBand,0,0) " POPUP("3,0"), "S.Exec(DeskBand,0,0) ", SMINIT_HORIZONTAL }
    };
    BOOL Flat = FALSE;

    SystemParametersInfoW(SPI_GETFLATMENU, 0, &Flat, 0);
    SystemParametersInfoW(SPI_SETFLATMENU, 0, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(TRUE)), 0);
    for (const auto &Row : Rows)
    {
        CComPtr<IOleCommandTarget> Target;
        CComPtr<IDockingWindow> Dock;
        CCountingOwner Owner;
        CMenuWorld World;
        CHAR Expected[200];

        winetest_push_context("%s", Row.Name);
        World.Start(600, 400, 200, 100);
        World.Entries = CMenuWorld::MakeEntries();
        ok_hex(World.Band->QueryInterface(IID_PPV_ARG(IDockingWindow, &Dock)), S_OK);
        ok_hex(World.Band->QueryInterface(IID_PPV_ARG(IOleCommandTarget, &Target)), S_OK);
        ok_hex(World.Band->Initialize(&Owner, -1, ANCESTORDEFAULT, Row.Flags | SMINIT_TOPLEVEL), S_OK);
        ok_hex(World.Band->SetMenu(World.Entries, World.OwnerWindow, SMSET_TOP), S_OK);
        g_Log[0] = 0;
        ok_hex(IUnknown_SetSite(World.Band, static_cast<IDeskBarClient *>(&World.Parent)), S_OK);
        CheckLog("site", "S.Service(Parent) S.Exec(MenuBand,10,0) " POPUP("4,0"));
        Dock->ShowDW(TRUE);
        CheckLog("show", Row.Show);
        ok_int(Owner.m_Asked, 7);
        ok_hex(Target->Exec(&CGID_MenuBand, 16, ISFBVIEWMODE_LARGEICONS, NULL, NULL), S_OK);
        ok_hex(Target->Exec(&CGID_MenuBand, 16, ISFBVIEWMODE_SMALLICONS, NULL, NULL), S_OK);
        CheckLog("picture size", "");

        /* A command does what InvalidateItem does */
        StringCchPrintfA(Expected, _countof(Expected), "%x %s", SMC_REFRESH, Row.Filled);
        ok_hex(Target->Exec(&CGID_MenuBand, 0x10000000, 0, NULL, NULL), S_OK);
        CheckLog("command", Expected);
        ok_int(Owner.m_Asked, 14);
        World.Band->InvalidateItem(NULL, SMINV_REFRESH);
        CheckLog("refresh", Expected);
        ok_int(Owner.m_Asked, 21);
        ok_hex(Target->Exec(&CGID_MenuBand, 0x10000001, 0, NULL, NULL), S_OK);
        CheckLog("nothing", "");

        Dock->ShowDW(FALSE);
        CheckLog("hide", "exit ");
        Dock->ShowDW(TRUE);
        CheckLog("show again", "init 38 " POPUP("3,0"));
        ok_int(Owner.m_Asked, 21);
        ok_hex(Dock->CloseDW(0), S_OK);
        ok_hex(IUnknown_SetSite(World.Band, NULL), S_OK);
        Target.Release();
        Dock.Release();
        World.End();
        winetest_pop_context();
    }
    SystemParametersInfoW(SPI_SETFLATMENU, 0, reinterpret_cast<PVOID>(static_cast<ULONG_PTR>(Flat)), 0);
}

/* The owner can leave an item out, with one answer only */
class CChoosyOwner : public CMenuOwner
{
public:
    HRESULT m_Answer = S_FALSE;

    STDMETHODIMP CallbackSM(LPSMDATA Menu, UINT Message, WPARAM, LPARAM) override
    {
        if (Message != 0x10000000)
            return S_FALSE;
        NameItem(Menu);
        return wcscmp(m_LastItem, L"Text") ? S_FALSE : m_Answer;
    }
};

void TestLeftOutItem()
{
    static const struct { HRESULT Answer; int Count; } Rows[] = { { S_FALSE, 2 }, { S_OK, 1 }, { 2, 2 }, { E_NOTIMPL, 2 }, { E_FAIL, 2 } };
    CTestFolder Filled(TRUE);

    for (UINT i = 0; i < _countof(Rows); i++)
    {
        CChoosyOwner Owner;
        COpenMenu Menu;
        HWND Buttons;

        winetest_push_context("answer %lx", Rows[i].Answer);
        Owner.m_Answer = Rows[i].Answer;
        Menu.Open(FALSE, Filled.Folder, Filled.List, &Owner);
        Buttons = CMenuWorld::ButtonsOf(Menu.Window);
        ok_int(static_cast<int>(SendMessageW(Buttons, TB_BUTTONCOUNT, 0, 0)), Rows[i].Count);
        CheckText(Buttons, 0, L"Inner");
        Menu.Close();
        winetest_pop_context();
    }
}

/* A setting of the user for the folder with the tools is not for the menu. Only the owner decides */
void TestToolsFolder()
{
    static const WCHAR Key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", Name[] = L"StartMenuAdminTools";
    WCHAR Programs[MAX_PATH] = L"", Tools[MAX_PATH] = L"";
    CComPtr<IShellFolder> Desktop, Folder;
    DWORD Before = 0, Size = sizeof(Before);
    int Counts[2] = {};
    LPITEMIDLIST List;
    LSTATUS Had;

    ok_hex(SHGetFolderPathW(NULL, CSIDL_PROGRAMS | CSIDL_FLAG_CREATE, NULL, 0, Programs), S_OK);
    ok_hex(SHGetFolderPathW(NULL, CSIDL_ADMINTOOLS | CSIDL_FLAG_CREATE, NULL, 0, Tools), S_OK);
    ok(StrStrIW(Tools, Programs) == Tools, "'%S' is not in '%S'\n", Tools, Programs);
    List = ILCreateFromPathW(Programs);
    ok_hex(SHGetDesktopFolder(&Desktop), S_OK);
    ok_hex(Desktop->BindToObject(List, NULL, IID_PPV_ARG(IShellFolder, &Folder)), S_OK);
    Had = SHGetValueW(HKEY_CURRENT_USER, Key, Name, NULL, &Before, &Size);
    for (DWORD Show = 0; Show < 2; Show++)
    {
        COpenMenu Menu;

        SHSetValueW(HKEY_CURRENT_USER, Key, Name, REG_DWORD, &Show, sizeof(Show));
        Menu.Open(FALSE, Folder, List);
        Counts[Show] = static_cast<int>(SendMessageW(CMenuWorld::ButtonsOf(Menu.Window), TB_BUTTONCOUNT, 0, 0));
        Menu.Close();
    }
    ok(Counts[0] > 0 && Counts[0] == Counts[1], "%d and %d entries\n", Counts[0], Counts[1]);
    if (Had == ERROR_SUCCESS)
        SHSetValueW(HKEY_CURRENT_USER, Key, Name, REG_DWORD, &Before, sizeof(Before));
    else
        SHDeleteValueW(HKEY_CURRENT_USER, Key, Name);
    ILFree(List);
}

/* An item that the owner leaves alone runs as in its folder */
void TestRunItem()
{
    static const CHAR Program[] = "@echo 1>\"%~dp0Ran.txt\"\r\n";
    CTestFolder Empty(FALSE);
    WCHAR File[MAX_PATH], Ran[MAX_PATH];
    HANDLE Handle;
    DWORD Written;

    StringCchPrintfW(File, _countof(File), L"%s\\Program.cmd", Empty.m_Path);
    StringCchPrintfW(Ran, _countof(Ran), L"%s\\Ran.txt", Empty.m_Path);
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(WriteFile(Handle, Program, sizeof(Program) - 1, &Written, NULL), "no program\n");
    CloseHandle(Handle);
    for (int Handled = 1; Handled >= 0; Handled--)
    {
        CRunOwner Owner;
        COpenMenu Menu;

        Owner.m_Answer = Handled ? S_OK : S_FALSE;
        Menu.Open(FALSE, Empty.Folder, Empty.List, &Owner);
        Menu.Key(VK_DOWN);
        Menu.Key(VK_RETURN);
        Menu.Close();
        for (int i = 0; i < (Handled ? 10 : 200) && !PathFileExistsW(Ran); i++)
            Sleep(50);
        ok_int(PathFileExistsW(Ran), !Handled);
    }
    Sleep(200);
    DeleteFileW(Ran);
    DeleteFileW(File);
}

/* Files and folders of a folder, and what runs */
void TestFolderInFolder()
{
    CTestFolder Filled(TRUE);
    COpenMenu Menu;
    HWND Below;

    Menu.Open(FALSE, Filled.Folder, Filled.List);
    CheckText(CMenuWorld::ButtonsOf(Menu.Window), 0, L"Inner");
    CheckText(CMenuWorld::ButtonsOf(Menu.Window), 1, L"Text");
    Menu.Key(VK_DOWN);
    Menu.Key(VK_RIGHT);
    ok(!strcmp(Menu.Menus(), "0 0 "), "right: menus '%s'\n", Menu.State);
    Below = CMenuWorld::FindMenu(0);
    ok(Below && Below != Menu.Window, "no menu below\n");
    ok_int(static_cast<int>(SendMessageW(CMenuWorld::ButtonsOf(Below), TB_BUTTONCOUNT, 0, 0)), 1);
    CheckText(CMenuWorld::ButtonsOf(Below), 0, L"Deep");
    Menu.Key(VK_RETURN);
    ok(!strcmp(Menu.Menus(), ""), "return: menus '%s'\n", Menu.State);
    ok(!wcscmp(Menu.Owner.m_LastItem, L"Deep"), "item '%S'\n", Menu.Owner.m_LastItem);
    Menu.Close();
}

/* From the second menu below a bar, right goes on to the next entry of the bar */
void TestDeepInBar()
{
    CMenuBar Bar;

    Bar.Open();
    Bar.Hover(2);
    Bar.Press(2);
    Bar.Release(2);
    CHECK_STEP(Bar, "pressed", "-1 ", "object(3) init ");
    Bar.Key('N');
    CHECK_STEP(Bar, "n", "0 2 ", "object(33) init ");
    Bar.Key(VK_RIGHT);
    ok(!strncmp(g_Log, "exit exit ", 10), "right: heard '%s'\n", g_Log);
    Bar.Close();
}

}

RECT PlaceIn(HWND Window, HWND Around)
{
    RECT Place = {};

    GetWindowRect(Window, &Place);
    MapWindowPoints(NULL, Around, reinterpret_cast<POINT *>(&Place), 2);
    return Place;
}

HWND ChildOf(HWND Window, PCWSTR Name)
{
    return FindWindowExW(Window, NULL, Name, NULL);
}

/* The entries of the owner and a folder share a room: the entries have as much of it as they need, from edge to edge, and the folder has the rest */
void TestPlaces()
{
    static const RECT Rooms[] = { { 20, 20, 450, 60 }, { 30, 5, 400, 12 }, { 0, 0, 100, 200 }, { 10, 40, 310, 340 } };
    CTestFolder Files(TRUE);

    for (int Case = 0; Case < 4; Case++)
    {
        const BOOL IsBar = Case & 1, FolderFirst = Case & 2;
        CComPtr<IMenuPopup> Popup;
        CComPtr<IDeskBand> Desk;
        HWND Buttons, Pager;
        CMenuWorld World;
        RECT Last = {};

        winetest_push_context("case %d", Case);
        World.Start(100, 100, 700, 400);
        World.Entries = CMenuWorld::MakeEntries();
        ok_hex(World.Band->Initialize(&World.Owner, -1, ANCESTORDEFAULT, (IsBar ? SMINIT_HORIZONTAL : SMINIT_VERTICAL) | SMINIT_TOPLEVEL), S_OK);
        ok_hex(World.Band->SetShellFolder(Files.Folder, Files.List, NULL, FolderFirst ? SMSET_TOP : SMSET_BOTTOM), S_OK);
        ok_hex(World.Band->SetMenu(World.Entries, World.OwnerWindow, FolderFirst ? SMSET_BOTTOM : SMSET_TOP), S_OK);
        ok_hex(IUnknown_SetSite(World.Band, static_cast<IDeskBarClient *>(&World.Parent)), S_OK);
        ok_hex(World.Band->QueryInterface(IID_PPV_ARG(IMenuPopup, &Popup)), S_OK);
        ok_hex(World.Band->QueryInterface(IID_PPV_ARG(IDeskBand, &Desk)), S_OK);
        ok_hex(Desk->ShowDW(TRUE), S_FALSE);
        Buttons = ChildOf(World.OwnerWindow, TOOLBARCLASSNAMEW);
        Pager = ChildOf(World.OwnerWindow, WC_PAGESCROLLERW);
        ok(Buttons && Pager, "windows %p and %p\n", Buttons, Pager);

        for (UINT i = 0; i < _countof(Rooms); i++)
        {
            RECT Room = Rooms[i], Place;
            LONG Need, Used;

            winetest_push_context("room %u", i);
            ok_hex(Popup->OnPosRectChangeDB(&Room), S_OK);
            ok(EqualRect(&Room, &Rooms[i]), "the room is %s\n", wine_dbgstr_rect(&Room));
            SendMessageW(Buttons, TB_GETITEMRECT, SendMessageW(Buttons, TB_BUTTONCOUNT, 0, 0) - 1, reinterpret_cast<LPARAM>(&Last));
            Need = Last.bottom;
            Used = min(Need, Room.bottom - Room.top);

            Place = PlaceIn(Buttons, World.OwnerWindow);
            ok(Place.left == 0 && Place.right == Room.right, "the entries are at %s\n", wine_dbgstr_rect(&Place));
            ok(Place.top == (FolderFirst ? Room.bottom - Need : 0), "the entries are at %s, need %ld\n", wine_dbgstr_rect(&Place), Need);
            ok(Place.bottom - Place.top == Used, "the entries are at %s, need %ld\n", wine_dbgstr_rect(&Place), Need);

            Place = PlaceIn(Pager, World.OwnerWindow);
            ok(Place.left == Room.left && Place.right == Room.right, "the folder is at %s\n", wine_dbgstr_rect(&Place));
            ok(Place.top == Room.top + (FolderFirst ? 0 : Used), "the folder is at %s\n", wine_dbgstr_rect(&Place));
            ok(Place.bottom == Room.bottom - (FolderFirst ? Used : 0), "the folder is at %s\n", wine_dbgstr_rect(&Place));
            winetest_pop_context();
        }

        {
            DESKBANDINFO Info = {};
            RECT Item = {};

            Info.dwMask = DBIM_MINSIZE | DBIM_ACTUAL;
            ok_hex(Desk->GetBandInfo(0, 0, &Info), S_OK);
            SendMessageW(ChildOf(Pager, TOOLBARCLASSNAMEW), TB_GETITEMRECT, 1, reinterpret_cast<LPARAM>(&Item));
            if (IsBar)
            {
                if (!FolderFirst)
                    ok_int(Info.ptActual.x, Last.right);
                ok_int(Info.ptActual.y, Last.bottom + (FolderFirst ? 1 : 0));
                ok_int(Info.ptMinSize.y, Info.ptActual.y);
            }
            else
            {
                ok_int(Info.ptMinSize.y, Last.bottom + Item.bottom + 1);
            }
        }
        ok_hex(Desk->CloseDW(0), S_OK);
        ok_hex(IUnknown_SetSite(World.Band, NULL), S_OK);
        Popup.Release();
        Desk.Release();
        World.End();
        winetest_pop_context();
    }
}

/* A menu finds its window only when the popup knows the site by then */
void TestOrderOfParts()
{
    /* The frame of a menu with nothing in it */
    static const LONG Empty = 6;

    for (UINT MenuFirst = 0; MenuFirst < 2; MenuFirst++)
    {
        CMenuWorld World;
        CComPtr<IMenuPopup> Popup;
        CComPtr<IBandSite> Site;
        POINTL Point = { 200, 200 };
        HWND Window = NULL, Inside;
        RECT Place = { 0 };

        World.Start(600, 400, 200, 100);
        World.Entries = CMenuWorld::MakeEntries();
        ok_hex(CoCreateInstance(CLSID_MenuDeskBar, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IMenuPopup, &Popup)), S_OK);
        ok_hex(CoCreateInstance(CLSID_MenuBandSite, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IBandSite, &Site)), S_OK);
        ok_hex(World.Band->Initialize(&World.Owner, -1, ANCESTORDEFAULT, SMINIT_VERTICAL | SMINIT_TOPLEVEL), S_OK);
        ok_hex(World.Band->SetMenu(World.Entries, World.OwnerWindow, SMSET_TOP), S_OK);
        if (MenuFirst)
            ok_hex(Site->AddBand(World.Band), S_OK);
        ok_hex(Popup->SetClient(Site), S_OK);
        if (!MenuFirst)
            ok_hex(Site->AddBand(World.Band), S_OK);
        ok_hex(IUnknown_SetSite(Popup, static_cast<IDeskBarClient *>(&World.Parent)), S_OK);
        ok_hex(Popup->GetWindow(&Window), S_OK);
        ok_hex(Popup->Popup(&Point, NULL, MPPF_BOTTOM | MPPF_SETFOCUS | MPPF_NOANIMATE), S_FALSE);
        World.Settle(50);
        GetWindowRect(Window, &Place);
        Inside = FindWindowExW(Window, NULL, NULL, NULL);
        ok(IsWindowVisible(Window), "order %u: no window\n", MenuFirst);
        ok((Place.right - Place.left == Empty) == (MenuFirst != 0), "order %u: %ld wide\n", MenuFirst, Place.right - Place.left);
        ok((Place.bottom - Place.top == Empty) == (MenuFirst != 0), "order %u: %ld high\n", MenuFirst, Place.bottom - Place.top);
        ok(!GetWindow(Inside, GW_CHILD) == (MenuFirst != 0), "order %u: wrong windows in the site\n", MenuFirst);
        Popup->OnSelect(MPOS_FULLCANCEL);
        World.Settle(20);
        ok_hex(IUnknown_SetSite(Popup, NULL), S_OK);
        Site.Release();
        Popup.Release();
        World.End();
    }
}

START_TEST(MenuBandMenus)
{
    CoInitialize(NULL);
    TestContextMenu();
    TestEmptyFolder();
    TestFolderInFolder();
    TestFolderTalk();
    TestFolderLook();
    TestTalkAround();
    TestOrderOfParts();
    TestLeftOutItem();
    TestToolsFolder();
    TestRunItem();
    TestDeepInBar();
    TestPlaces();
    CoUninitialize();
}
