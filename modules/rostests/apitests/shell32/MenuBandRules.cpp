/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what a menu band does with its menu, its folder and its owner
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shlwapi.h>
#include <shlguid_undoc.h>
#include <shellutils.h>

#define TEST_KEY L"Software\\LiberNT MenuBandRules"
#define PLACE (SMSET_TOP | SMSET_BOTTOM)

namespace
{

/* Counts what the menu tells its owner. The answer is for the messages about the whole menu */
class CTestOwner : public IShellMenuCallback
{
public:
    HRESULT Answer = S_FALSE;
    void *Data = NULL;
    UINT Calls[0x50] = {};
    UINT Strange = 0;
    CComPtr<IShellMenu> Child;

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
        if (Message < _countof(Calls))
            Calls[Message]++;
        if (Message == SMC_CREATE)
        {
            ok(!Menu->pvUserData, "A new menu already has the data %p\n", Menu->pvUserData);
            *reinterpret_cast<void **>(lParam) = Data;
            return S_OK;
        }
        if (Menu->pvUserData != Data)
            Strange++;
        if (Message == SMC_GETINFO)
        {
            SMINFO *Info = reinterpret_cast<SMINFO *>(lParam);

            if (Info->dwMask & SMIM_ICON)
                Info->iIcon = -1;
            return S_OK;
        }
        return Message == SMC_INITMENU || Message == SMC_EXITMENU || Message == SMC_REFRESH ? Answer : S_FALSE;
    }
};

class CTestSite : public IOleWindow
{
public:
    HWND Window = NULL;
    HRESULT Answer = S_OK;

    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (!IsEqualIID(Interface, IID_IUnknown) && !IsEqualIID(Interface, IID_IOleWindow))
            return E_NOINTERFACE;
        *Object = static_cast<IOleWindow *>(this);
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetWindow(HWND *Result) override
    {
        *Result = SUCCEEDED(Answer) ? Window : NULL;
        return Answer;
    }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
};

}

static HRESULT CreateBand(IShellMenu **Menu, DWORD Flags = SMINIT_VERTICAL, IShellMenuCallback *Owner = NULL)
{
    HRESULT hr = CoCreateInstance(CLSID_MenuBand, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellMenu, Menu));

    if (SUCCEEDED(hr))
        hr = (*Menu)->Initialize(Owner, 11, 22, Flags);
    ok(hr == S_OK, "Creating the menu gave %#lx\n", hr);
    return hr;
}

static HMENU CreateEntries(UINT First, UINT Count)
{
    HMENU Menu = CreatePopupMenu();

    for (UINT i = 0; i < Count; i++)
        AppendMenuW(Menu, MF_STRING, First + i, L"Entry");
    return Menu;
}

static HRESULT OpenWindows(IShellFolder **Folder)
{
    CComHeapPtr<ITEMIDLIST> Location;
    CComPtr<IShellFolder> Desktop;
    HRESULT hr = SHGetSpecialFolderLocation(NULL, CSIDL_WINDOWS, &Location);

    if (SUCCEEDED(hr))
        hr = SHGetDesktopFolder(&Desktop);
    if (SUCCEEDED(hr))
        hr = Desktop->BindToObject(Location, NULL, IID_PPV_ARG(IShellFolder, Folder));
    ok(hr == S_OK, "The Windows folder gave %#lx\n", hr);
    return hr;
}

/* The menu destroys the entries that it gets, unless the first call says that they are not its own */
static void TestOwnEntries()
{
    static const struct { DWORD First, Second; BOOL FirstLives, SecondLives; } Cases[] =
    {
        { SMSET_TOP, SMSET_TOP, FALSE, FALSE },
        { SMSET_TOP | SMSET_DONTOWN, SMSET_TOP | SMSET_DONTOWN, TRUE, TRUE },
        { SMSET_TOP | SMSET_DONTOWN, SMSET_TOP, TRUE, TRUE },
        { SMSET_TOP, SMSET_TOP | SMSET_DONTOWN, FALSE, FALSE },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HMENU First = CreateEntries(100, 2), Second = CreateEntries(200, 2), Current = NULL;
        CComPtr<IShellMenu> Menu;
        DWORD Flags = 0;
        HWND Owner = NULL;
        HRESULT hr = CreateBand(&Menu);

        if (FAILED(hr))
            return;
        hr = Menu->SetMenu(NULL, NULL, 0);
        ok(hr == E_FAIL, "%u: SetMenu without entries gave %#lx\n", i, hr);
        hr = Menu->SetMenu(First, GetDesktopWindow(), Cases[i].First);
        ok(hr == S_OK, "%u: the first SetMenu gave %#lx\n", i, hr);
        ok(IsMenu(First), "%u: the menu destroyed what it shows\n", i);
        hr = Menu->SetMenu(Second, NULL, Cases[i].Second);
        ok(hr == S_OK, "%u: the second SetMenu gave %#lx\n", i, hr);
        ok(IsMenu(First) == Cases[i].FirstLives, "%u: the first entries: %d\n", i, IsMenu(First));
        ok(IsMenu(Second), "%u: the menu destroyed what it shows\n", i);
        hr = Menu->GetMenu(&Current, &Owner, &Flags);
        ok(hr == S_OK && Current == Second, "%u: GetMenu gave %#lx and %p\n", i, hr, Current);
        ok(Flags == Cases[i].First, "%u: the flags are %#lx\n", i, Flags);
        ok(Owner == GetDesktopWindow(), "%u: the owner is %p\n", i, Owner);
        Menu.Release();
        ok(IsMenu(Second) == Cases[i].SecondLives, "%u: the second entries: %d\n", i, IsMenu(Second));
        if (Cases[i].FirstLives)
            DestroyMenu(First);
        if (Cases[i].SecondLives)
            DestroyMenu(Second);
    }
}

static HWND FindBar(HWND Parent, BOOL Folder)
{
    HWND Window = NULL;

    if (Folder)
        return FindWindowExW(Parent, NULL, WC_PAGESCROLLERW, NULL);
    Window = FindWindowExW(Parent, NULL, TOOLBARCLASSNAMEW, NULL);
    return Window;
}

/* Entries and a folder: who comes last with a place gets it, and the other one takes what is left */
static void TestPlaces(IShellFolder *Folder)
{
    static const struct { BOOL FolderFirst; DWORD First, Second; BOOL FirstOnTop; } Cases[] =
    {
        { TRUE, SMSET_TOP, SMSET_BOTTOM, TRUE }, { TRUE, SMSET_TOP, SMSET_TOP, FALSE }, { TRUE, SMSET_BOTTOM, SMSET_TOP, FALSE },
        { TRUE, SMSET_BOTTOM, SMSET_BOTTOM, TRUE }, { TRUE, 0, 0, FALSE }, { TRUE, 0, SMSET_BOTTOM, TRUE },
        { FALSE, SMSET_TOP, SMSET_BOTTOM, TRUE }, { FALSE, SMSET_TOP, SMSET_TOP, FALSE }, { FALSE, SMSET_BOTTOM, SMSET_TOP, FALSE },
        { FALSE, SMSET_BOTTOM, SMSET_BOTTOM, TRUE }, { FALSE, 0, 0, FALSE }, { FALSE, 0, SMSET_BOTTOM, TRUE },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        const DWORD FolderFlags = Cases[i].FolderFirst ? Cases[i].First : Cases[i].Second;
        const DWORD MenuFlags = Cases[i].FolderFirst ? Cases[i].Second : Cases[i].First;
        const BOOL FolderOnTop = Cases[i].FirstOnTop == Cases[i].FolderFirst;
        RECT Room = { 0, 0, 300, 400 }, Entries = {}, Items = {};
        CTestSite Site;
        CComPtr<IObjectWithSite> WithSite;
        CComPtr<IDockingWindow> Docking;
        CComPtr<IMenuPopup> Popup;
        CComPtr<IShellMenu> Menu;
        DWORD Flags = 0;
        HRESULT hr = CreateBand(&Menu);

        if (FAILED(hr))
            return;
        Site.Window = CreateWindowExW(0, L"EDIT", NULL, WS_POPUP, 0, 0, 300, 400, NULL, NULL, GetModuleHandleW(NULL), NULL);
        if (Cases[i].FolderFirst)
            Menu->SetShellFolder(Folder, NULL, NULL, FolderFlags);
        Menu->SetMenu(CreateEntries(100, 3), NULL, MenuFlags);
        if (!Cases[i].FolderFirst)
            Menu->SetShellFolder(Folder, NULL, NULL, FolderFlags);

        Menu->GetMenu(NULL, NULL, &Flags);
        ok((Flags & PLACE) == (FolderOnTop ? SMSET_BOTTOM : SMSET_TOP), "%u: the flags of the entries are %#lx\n", i, Flags);
        Menu->GetShellFolder(&Flags, NULL, IID_NULL, NULL);
        ok((Flags & PLACE) == (FolderOnTop ? SMSET_TOP : SMSET_BOTTOM), "%u: the flags of the folder are %#lx\n", i, Flags);
        /* A later folder does not move */
        Menu->SetShellFolder(Folder, NULL, NULL, FolderOnTop ? SMSET_BOTTOM : SMSET_TOP);

        Menu->QueryInterface(IID_PPV_ARG(IObjectWithSite, &WithSite));
        Menu->QueryInterface(IID_PPV_ARG(IDockingWindow, &Docking));
        Menu->QueryInterface(IID_PPV_ARG(IMenuPopup, &Popup));
        hr = WithSite->SetSite(&Site);
        ok(hr == S_OK, "%u: SetSite gave %#lx\n", i, hr);
        Docking->ShowDW(TRUE);
        hr = Popup->OnPosRectChangeDB(&Room);
        ok(hr == S_OK, "%u: OnPosRectChangeDB gave %#lx\n", i, hr);
        GetWindowRect(FindBar(Site.Window, FALSE), &Entries);
        GetWindowRect(FindBar(Site.Window, TRUE), &Items);
        ok(Entries.bottom > Entries.top && Items.bottom > Items.top, "%u: %ld to %ld and %ld to %ld\n", i, Entries.top, Entries.bottom,
           Items.top, Items.bottom);
        ok(FolderOnTop ? Items.bottom <= Entries.top : Entries.bottom <= Items.top, "%u: the entries go from %ld to %ld, the folder from %ld to %ld\n",
           i, Entries.top, Entries.bottom, Items.top, Items.bottom);
        Docking->CloseDW(0);
        WithSite->SetSite(NULL);
        DestroyWindow(Site.Window);
    }
}

/* The first call may come without a folder. It counts: the key and the flags are taken */
static void TestNoFolder(IShellFolder *Folder)
{
    CComPtr<IShellFolder> Current;
    CComPtr<IShellMenu> Menu;
    HKEY First = NULL, Second = NULL;
    DWORD Flags = 0, Size = 0;
    HRESULT hr = CreateBand(&Menu);

    if (FAILED(hr))
        return;
    RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_READ | KEY_WRITE, NULL, &First, NULL);
    RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_READ | KEY_WRITE, NULL, &Second, NULL);
    hr = Menu->SetShellFolder(NULL, NULL, First, SMSET_BOTTOM);
    ok(hr == S_OK, "SetShellFolder without a folder gave %#lx\n", hr);
    hr = Menu->GetShellFolder(&Flags, NULL, IID_NULL, NULL);
    ok(hr == S_OK && Flags == SMSET_BOTTOM, "GetShellFolder gave %#lx, flags %#lx\n", hr, Flags);
    hr = Menu->GetShellFolder(&Flags, NULL, IID_PPV_ARG(IShellFolder, &Current));
    ok(hr == E_FAIL && !Current, "GetShellFolder without a folder gave %#lx\n", hr);
    hr = Menu->SetShellFolder(NULL, NULL, Second, SMSET_TOP);
    ok(hr == E_INVALIDARG, "The second SetShellFolder without a folder gave %#lx\n", hr);
    hr = Menu->SetShellFolder(Folder, NULL, Second, SMSET_TOP);
    ok(hr == S_OK, "SetShellFolder gave %#lx\n", hr);
    hr = Menu->GetShellFolder(&Flags, NULL, IID_PPV_ARG(IShellFolder, &Current));
    ok(hr == S_OK && Current && Flags == SMSET_BOTTOM, "GetShellFolder gave %#lx, flags %#lx\n", hr, Flags);
    Current.Release();
    Menu.Release();
    ok(RegQueryInfoKeyW(First, NULL, NULL, NULL, &Size, NULL, NULL, NULL, NULL, NULL, NULL, NULL) != ERROR_SUCCESS, "The first key is open\n");
    ok(RegCloseKey(Second) == ERROR_SUCCESS, "The second key is closed\n");
    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
}

/* What stays from one Initialize to the next */
static void TestInitialize()
{
    IShellMenuCallback *Callback = NULL;
    CTestOwner Owner;
    CComPtr<IShellMenu> Menu;
    DWORD Flags = 1;
    UINT Id = 1, Ancestor = 1;
    HRESULT hr = CoCreateInstance(CLSID_MenuBand, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellMenu, &Menu));

    if (FAILED(hr))
        return;
    hr = Menu->GetMenuInfo(NULL, NULL, NULL, NULL);
    ok(hr == S_OK, "GetMenuInfo for nothing gave %#lx\n", hr);
    hr = Menu->GetMenuInfo(&Callback, &Id, &Ancestor, &Flags);
    ok(hr == S_OK && !Callback && !Id && Ancestor == ANCESTORDEFAULT && !Flags, "A new menu: %#lx, %u, %u, %#lx\n", hr, Id, Ancestor, Flags);
    hr = Menu->Initialize(&Owner, 5, 6, SMINIT_TOPLEVEL);
    ok(hr == S_OK && Owner.Calls[SMC_CREATE] == 1, "Initialize gave %#lx, %u calls\n", hr, Owner.Calls[SMC_CREATE]);
    Menu->GetMenuInfo(&Callback, &Id, &Ancestor, &Flags);
    ok(Callback == &Owner && Id == 5 && Ancestor == 6, "The menu has %p, %u, %u\n", Callback, Id, Ancestor);
    ok(Flags == (SMINIT_TOPLEVEL | SMINIT_VERTICAL), "The flags are %#lx\n", Flags);
    hr = Menu->Initialize(NULL, 7, ANCESTORDEFAULT, SMINIT_HORIZONTAL);
    ok(hr == S_OK && Owner.Calls[SMC_CREATE] == 1, "Initialize gave %#lx, %u calls\n", hr, Owner.Calls[SMC_CREATE]);
    Menu->GetMenuInfo(&Callback, &Id, &Ancestor, &Flags);
    ok(Callback == &Owner && Id == 7 && Ancestor == 6, "The menu has %p, %u, %u\n", Callback, Id, Ancestor);
    ok(Flags == SMINIT_HORIZONTAL, "The flags are %#lx\n", Flags);
    hr = Menu->Initialize(&Owner, 8, 9, SMINIT_VERTICAL);
    ok(hr == S_OK && Owner.Calls[SMC_CREATE] == 1, "The same owner again gave %#lx, %u calls\n", hr, Owner.Calls[SMC_CREATE]);
}

/* The owner gets its data back with each call, hears when the menu goes, and cannot stop it with a failure */
static void TestTellOwner()
{
    static const HRESULT Answers[] = { S_FALSE, S_OK, E_NOTIMPL };

    for (UINT i = 0; i < _countof(Answers); i++)
    {
        CTestOwner Owner;
        CTestSite Site;
        CComPtr<IObjectWithSite> WithSite;
        CComPtr<IDockingWindow> Docking;
        CComPtr<IShellMenu> Menu;
        HWND Bar;
        LONG Count;
        HRESULT hr;

        Owner.Data = &Site;
        Owner.Answer = Answers[i];
        if (FAILED(CreateBand(&Menu, SMINIT_VERTICAL, &Owner)))
            return;
        Site.Window = CreateWindowExW(0, L"EDIT", NULL, WS_POPUP, 0, 0, 300, 400, NULL, NULL, GetModuleHandleW(NULL), NULL);
        Menu->SetMenu(CreateEntries(100, 3), NULL, SMSET_TOP);
        Menu->QueryInterface(IID_PPV_ARG(IObjectWithSite, &WithSite));
        Menu->QueryInterface(IID_PPV_ARG(IDockingWindow, &Docking));
        WithSite->SetSite(&Site);
        ok(!Owner.Calls[SMC_INITMENU], "%lx: %u calls before the menu opens\n", Answers[i], Owner.Calls[SMC_INITMENU]);
        hr = Docking->ShowDW(TRUE);
        todo_ros_if(FAILED(Answers[i]))
            ok(hr == Answers[i], "%lx: ShowDW gave %#lx\n", Answers[i], hr);
        ok(Owner.Calls[SMC_INITMENU] == 1, "%lx: %u calls when the menu opens\n", Answers[i], Owner.Calls[SMC_INITMENU]);
        ok(!Owner.Calls[SMC_EXITMENU], "%lx: %u calls for the end when the menu opens\n", Answers[i], Owner.Calls[SMC_EXITMENU]);
        Bar = FindBar(Site.Window, FALSE);
        Count = (LONG)SendMessageW(Bar, TB_BUTTONCOUNT, 0, 0);
        ok(Count == 3, "%lx: %ld entries\n", Answers[i], Count);
        ok((GetWindowLongW(Bar, GWL_STYLE) & WS_VISIBLE) != 0, "%lx: the entries are hidden\n", Answers[i]);
        ok(Owner.Calls[SMC_GETINFO] == 3, "%lx: %u questions about entries\n", Answers[i], Owner.Calls[SMC_GETINFO]);

        hr = Menu->InvalidateItem(NULL, SMINV_REFRESH);
        ok(hr == S_FALSE && Owner.Calls[SMC_REFRESH] == 1, "%lx: InvalidateItem gave %#lx, %u calls\n", Answers[i], hr, Owner.Calls[SMC_REFRESH]);
        ok(Owner.Calls[SMC_GETINFO] == 6, "%lx: %u questions about entries\n", Answers[i], Owner.Calls[SMC_GETINFO]);
        Count = (LONG)SendMessageW(Bar, TB_BUTTONCOUNT, 0, 0);
        ok(Count == 3, "%lx: %ld entries\n", Answers[i], Count);

        Docking->ShowDW(TRUE);
        ok(Owner.Calls[SMC_INITMENU] == 1, "%lx: %u calls when the menu is open\n", Answers[i], Owner.Calls[SMC_INITMENU]);
        hr = Docking->ShowDW(FALSE);
        todo_ros_if(FAILED(Answers[i]))
            ok(hr == Answers[i], "%lx: hiding gave %#lx\n", Answers[i], hr);
        ok(Owner.Calls[SMC_EXITMENU] == 1, "%lx: %u calls for the end\n", Answers[i], Owner.Calls[SMC_EXITMENU]);
        Docking->CloseDW(0);
        ok(Owner.Calls[SMC_EXITMENU] == 1, "%lx: %u calls for the end after the close\n", Answers[i], Owner.Calls[SMC_EXITMENU]);
        WithSite->SetSite(NULL);
        ok(!Owner.Strange, "%lx: %u calls without the data of the owner\n", Answers[i], Owner.Strange);
        DestroyWindow(Site.Window);
    }
}

/* What a menu without entries and folder says to each question */
static void TestAnswers()
{
    static const GUID Nobody = { 0x3d4e2c11, 0x9b1f, 0x4c55, { 0x8a, 0x10, 0x55, 0x22, 0x11, 0x88, 0x99, 0x77 } };
    CTestSite Site;
    CComPtr<IShellMenu> Menu;
    CComPtr<IObjectWithSite> WithSite;
    CComPtr<IDeskBand> Band;
    CComPtr<IInputObject> Input;
    CComPtr<IPersistStream> Stream;
    CComPtr<IOleCommandTarget> Target;
    CComPtr<IServiceProvider> Provider;
    CComPtr<IMenuPopup> Popup;
    CComPtr<IMenuBand> Messages;
    CComPtr<IUnknown> Object;
    DESKBANDINFO Info = { DBIM_TITLE | DBIM_MODEFLAGS };
    RECT Room = { 0, 0, 10, 10 };
    ULARGE_INTEGER Size;
    SMDATA Data = { SMDM_HMENU };
    MSG Message = {};
    HWND Window = GetDesktopWindow();
    CLSID Class;
    HRESULT hr;

    if (FAILED(CreateBand(&Menu)))
        return;
    Menu->QueryInterface(IID_PPV_ARG(IObjectWithSite, &WithSite));
    Menu->QueryInterface(IID_PPV_ARG(IDeskBand, &Band));
    Menu->QueryInterface(IID_PPV_ARG(IInputObject, &Input));
    Menu->QueryInterface(IID_PPV_ARG(IPersistStream, &Stream));
    Menu->QueryInterface(IID_PPV_ARG(IOleCommandTarget, &Target));
    Menu->QueryInterface(IID_PPV_ARG(IServiceProvider, &Provider));
    Menu->QueryInterface(IID_PPV_ARG(IMenuPopup, &Popup));
    Menu->QueryInterface(IID_PPV_ARG(IMenuBand, &Messages));
    if (!WithSite || !Band || !Input || !Stream || !Target || !Provider || !Popup || !Messages)
    {
        ok(FALSE, "An interface is missing\n");
        return;
    }

#define ANSWER(Call, Expected) do { hr = Call; ok(hr == (Expected), #Call " gave %#lx\n", hr); } while (0)
    ANSWER(Band->GetWindow(&Window), E_FAIL);
    ok(!Window, "The window is %p\n", Window);
    ANSWER(Band->ContextSensitiveHelp(TRUE), E_NOTIMPL);
    ANSWER(Band->ResizeBorderDW(&Room, NULL, FALSE), S_OK);
    ANSWER(Band->GetBandInfo(0, 0, &Info), S_OK);
    ok(!(Info.dwMask & DBIM_TITLE), "The menu has a title\n");
    ANSWER(Input->HasFocusIO(), S_FALSE);
    ANSWER(Input->TranslateAcceleratorIO(&Message), S_FALSE);
    ANSWER(Input->UIActivateIO(FALSE, NULL), S_FALSE);
    ANSWER(Stream->GetClassID(&Class), E_NOTIMPL);
    ANSWER(Stream->IsDirty(), S_FALSE);
    ANSWER(Stream->Load(NULL), E_NOTIMPL);
    ANSWER(Stream->Save(NULL, FALSE), E_NOTIMPL);
    ANSWER(Stream->GetSizeMax(&Size), E_NOTIMPL);
    ANSWER(Target->QueryStatus(&CLSID_MenuBand, 0, NULL, NULL), OLECMDERR_E_UNKNOWNGROUP);
    ANSWER(Target->Exec(NULL, 5, 0, NULL, NULL), OLECMDERR_E_UNKNOWNGROUP);
    ANSWER(Target->Exec(&Nobody, 5, 0, NULL, NULL), OLECMDERR_E_UNKNOWNGROUP);
    ANSWER(Target->Exec(&CLSID_MenuBand, 5, 0, NULL, NULL), S_OK);
    ANSWER(Target->Exec(&CLSID_MenuBand, 16, 2, NULL, NULL), S_OK);
    ANSWER(Target->Exec(&CLSID_MenuBand, 19, 0, NULL, NULL), S_FALSE);
    ANSWER(Provider->QueryService(SID_SMenuPopup, IID_IUnknown, reinterpret_cast<void **>(&Object)), S_OK);
    Object.Release();
    ANSWER(Provider->QueryService(SID_SMenuBandChild, IID_IUnknown, reinterpret_cast<void **>(&Object)), S_OK);
    Object.Release();
    ANSWER(Provider->QueryService(SID_SMenuBandParent, IID_IUnknown, reinterpret_cast<void **>(&Object)), S_OK);
    Object.Release();
    ANSWER(Provider->QueryService(SID_SMenuBandBottom, IID_IUnknown, reinterpret_cast<void **>(&Object)), S_OK);
    Object.Release();
    ANSWER(Provider->QueryService(SID_SMenuBandBottomSelected, IID_IUnknown, reinterpret_cast<void **>(&Object)), E_FAIL);
    ANSWER(Provider->QueryService(Nobody, IID_IUnknown, reinterpret_cast<void **>(&Object)), E_NOTIMPL);
    ANSWER(Popup->Popup(NULL, NULL, 0), E_NOTIMPL);
    ANSWER(Popup->SetClient(NULL), E_NOTIMPL);
    ANSWER(Popup->GetClient(&Object), E_NOTIMPL);
    ANSWER(Popup->OnPosRectChangeDB(&Room), S_OK);
    ANSWER(Popup->SetSubMenu(Popup, FALSE), S_OK);
    ANSWER(Popup->OnSelect(MPOS_CHILDTRACKING), S_OK);
    ANSWER(Popup->OnSelect(MPOS_SELECTLEFT), S_OK);
    ANSWER(Popup->OnSelect(MPOS_SELECTRIGHT), S_OK);
    ANSWER(Popup->OnSelect(MPOS_CANCELLEVEL), S_OK);
    ANSWER(Popup->OnSelect(MPOS_EXECUTE), S_OK);
    ANSWER(Popup->OnSelect(MPOS_FULLCANCEL), S_OK);
    ANSWER(Messages->IsMenuMessage(&Message), E_FAIL);
    ANSWER(Menu->GetState(&Data), E_FAIL);
    ANSWER(Menu->SetMenuToolbar(NULL, 0), E_INVALIDARG);
    ANSWER(Menu->SetMenuToolbar(&Site, 0), E_INVALIDARG);
    ANSWER(Menu->InvalidateItem(NULL, SMINV_REFRESH), S_FALSE);
    ANSWER(Menu->InvalidateItem(&Data, SMINV_REFRESH), S_FALSE);
    ANSWER(WithSite->GetSite(IID_IUnknown, reinterpret_cast<void **>(&Object)), E_FAIL);
    ok(!Object, "The site is %p\n", Object.p);
    ANSWER(WithSite->SetSite(NULL), S_OK);
    /* A site without a window is one all the same */
    Site.Answer = E_FAIL;
    ANSWER(WithSite->SetSite(&Site), S_OK);
    ANSWER(WithSite->GetSite(IID_IUnknown, reinterpret_cast<void **>(&Object)), S_OK);
    Object.Release();
    ANSWER(Input->UIActivateIO(TRUE, NULL), S_FALSE);
    ANSWER(Input->UIActivateIO(FALSE, NULL), S_FALSE);
    ANSWER(WithSite->SetSite(NULL), S_OK);
#undef ANSWER
}

START_TEST(MenuBandRules)
{
    CComPtr<IShellFolder> Folder;
    HRESULT hr = OleInitialize(NULL);

    ok(SUCCEEDED(hr), "OleInitialize gave %#lx\n", hr);
    TestInitialize();
    TestAnswers();
    TestOwnEntries();
    TestTellOwner();
    if (SUCCEEDED(OpenWindows(&Folder)))
    {
        TestNoFolder(Folder);
        TestPlaces(Folder);
    }
    Folder.Release();
    OleUninitialize();
}
