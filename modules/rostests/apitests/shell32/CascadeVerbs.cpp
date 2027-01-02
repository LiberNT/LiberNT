/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the cascading verbs of the default context menu
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "shelltest.h"
#include <shellutils.h>
#include <strsafe.h>

#define ROOT        L"Software\\Classes\\LiberNTCascade"
#define SHARED      L"Software\\Classes\\LiberNTCascadeShared"
#define MORE        L"Software\\Classes\\LiberNTCascadeMore"
#define NEST        L"Software\\Classes\\LiberNTCascadeNest"
#define SELF        L"Software\\Classes\\LiberNTCascadeSelf"
#define STORE       L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CommandStore\\shell"
#define EVENT_NAME  L"LiberNTCascadeRan_%ls"
#define FIRST_ID    100
#define LAST_ID     0x7000
#define LONG_COUNT  70
#define MOST_COMMANDS 16
#define MOST_LEVELS 4

static WCHAR s_Program[MAX_PATH];

static void SetString(HKEY Root, PCWSTR Key, PCWSTR Value, PCWSTR Data)
{
    LSTATUS Error = RegSetKeyValueW(Root, Key, Value, REG_SZ, Data, (DWORD)(wcslen(Data) + 1) * sizeof(WCHAR));
    ok(Error == ERROR_SUCCESS, "Setting %ls\\%ls failed with %ld\n", Key, Value ? Value : L"", Error);
}

static void AddCommand(HKEY Root, PCWSTR Verb, PCWSTR Signal)
{
    WCHAR Key[300], Command[MAX_PATH + 80];

    StringCchPrintfW(Key, _countof(Key), L"%ls\\command", Verb);
    StringCchPrintfW(Command, _countof(Command), L"\"%ls\" CascadeVerbs %ls \"%%1\"", s_Program, Signal);
    SetString(Root, Key, NULL, Command);
}

static void AddPart(PCWSTR Parent, PCWSTR Name, DWORD Flags)
{
    WCHAR Key[200];

    StringCchPrintfW(Key, _countof(Key), MORE L"\\shell\\%ls\\shell\\%ls", Parent, Name);
    SetString(HKEY_CURRENT_USER, Key, L"MUIVerb", Name);
    AddCommand(HKEY_CURRENT_USER, Key, Name);
    if (Flags)
        RegSetKeyValueW(HKEY_CURRENT_USER, Key, L"CommandFlags", REG_DWORD, &Flags, sizeof(Flags));
}

static void AddNested(PCWSTR Path, PCWSTR Value, PCWSTR Data)
{
    WCHAR Key[300];

    StringCchPrintfW(Key, _countof(Key), NEST L"\\shell\\%ls", Path);
    SetString(HKEY_CURRENT_USER, Key, L"MUIVerb", wcsrchr(Key, L'\\') + 1);
    if (Value)
        SetString(HKEY_CURRENT_USER, Key, Value, Data);
    else
        AddCommand(HKEY_CURRENT_USER, Key, Data);
}

static void CreateNestedFixture(void)
{
    WCHAR Path[100];

    AddNested(L"a_own", L"SubCommands", L"");
    AddNested(L"a_own\\shell\\n1", L"SubCommands", L"");
    AddNested(L"a_own\\shell\\n1\\shell\\deep", NULL, L"deep");
    AddNested(L"a_own\\shell\\n2", L"SubCommands", L"LiberNTCascade.two");
    AddNested(L"a_own\\shell\\n3", L"ExtendedSubCommandsKey", L"LiberNTCascadeShared");
    AddNested(L"a_own\\shell\\n4", NULL, L"n4");

    AddNested(L"b_count", L"SubCommands", L"");
    AddNested(L"b_count\\shell\\b", L"SubCommands", L"");
    for (UINT i = 0; i < 9; i++)
    {
        StringCchPrintfW(Path, _countof(Path), L"b_count\\shell\\a%u", i);
        AddNested(Path, NULL, L"none");
        StringCchPrintfW(Path, _countof(Path), L"b_count\\shell\\b\\shell\\i%u", i);
        AddNested(Path, NULL, L"none");
        StringCchPrintfW(Path, _countof(Path), L"b_count\\shell\\c%u", i);
        AddNested(Path, NULL, L"none");
    }

    SetString(HKEY_CURRENT_USER, SELF L"\\shell\\again", L"MUIVerb", L"Again");
    SetString(HKEY_CURRENT_USER, SELF L"\\shell\\again", L"ExtendedSubCommandsKey", L"LiberNTCascadeSelf");
}

static BOOL CreateFixture(void)
{
    HKEY Machine;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, STORE, 0, NULL, 0, KEY_WRITE, NULL, &Machine, NULL))
    {
        skip("The command store cannot be written\n");
        return FALSE;
    }
    SetString(Machine, L"LiberNTCascade.one", NULL, L"Stored one");
    AddCommand(Machine, L"LiberNTCascade.one", L"one");
    SetString(Machine, L"LiberNTCascade.two", L"MUIVerb", L"Stored two");
    AddCommand(Machine, L"LiberNTCascade.two", L"two");
    RegCloseKey(Machine);

    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\a_list", L"MUIVerb", L"From the store");
    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\a_list", L"SubCommands",
              L"LiberNTCascade.two; LiberNTCascade.missing;LiberNTCascade.one; ");
    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\a_list\\command", NULL, L"");
    RegDeleteKeyValueW(HKEY_CURRENT_USER, ROOT L"\\shell\\a_list\\command", NULL);

    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\b_nested", L"MUIVerb", L"From its own keys");
    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\b_nested", L"SubCommands", L"");
    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\b_nested\\shell\\inner", L"MUIVerb", L"Nested inner");
    AddCommand(HKEY_CURRENT_USER, ROOT L"\\shell\\b_nested\\shell\\inner", L"inner");

    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\c_extvalue", L"MUIVerb", L"From a shared key");
    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\c_extvalue", L"ExtendedSubCommandsKey", L"LiberNTCascadeShared");
    SetString(HKEY_CURRENT_USER, SHARED L"\\shell\\shared", L"MUIVerb", L"Shared verb");
    AddCommand(HKEY_CURRENT_USER, SHARED L"\\shell\\shared", L"shared");

    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\d_extkey", L"MUIVerb", L"From a subkey");
    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\d_extkey\\ExtendedSubCommandsKey\\shell\\sub", L"MUIVerb", L"Subkey verb");
    AddCommand(HKEY_CURRENT_USER, ROOT L"\\shell\\d_extkey\\ExtendedSubCommandsKey\\shell\\sub", L"sub");

    static const struct { PCWSTR Key, List; } Lists[] =
    {
        { L"f_plain", L"LiberNTCascade.one;LiberNTCascade.two" },
        { L"g_space", L"LiberNTCascade.two; LiberNTCascade.one" },
        { L"h_gap", L"LiberNTCascade.two;LiberNTCascade.missing;LiberNTCascade.one" },
        { L"i_trail", L"LiberNTCascade.two;;LiberNTCascade.one; " },
    };
    for (UINT i = 0; i < _countof(Lists); i++)
    {
        WCHAR Key[200];

        StringCchPrintfW(Key, _countof(Key), ROOT L"\\shell\\%ls", Lists[i].Key);
        SetString(HKEY_CURRENT_USER, Key, L"MUIVerb", Lists[i].Key);
        SetString(HKEY_CURRENT_USER, Key, L"SubCommands", Lists[i].List);
    }

    WCHAR Long[LONG_COUNT * 19 + 1] = L"";
    for (UINT i = 0; i < LONG_COUNT; i++)
        StringCchCatW(Long, _countof(Long), L"LiberNTCascade.one;");
    SetString(HKEY_CURRENT_USER, MORE L"\\shell\\a_long", L"MUIVerb", L"Long list");
    SetString(HKEY_CURRENT_USER, MORE L"\\shell\\a_long", L"SubCommands", Long);
    SetString(HKEY_CURRENT_USER, MORE L"\\shell\\b_parts", L"MUIVerb", L"Parts");
    SetString(HKEY_CURRENT_USER, MORE L"\\shell\\b_parts", L"SubCommands", L"");
    AddPart(L"b_parts", L"p1", 0);
    AddPart(L"b_parts", L"p2", ECF_SEPARATORBEFORE);
    AddPart(L"b_parts", L"p3", 0);
    AddPart(L"b_parts", L"p4", ECF_SEPARATORAFTER);
    AddPart(L"b_parts", L"p5", 0);
    AddPart(L"b_parts", L"p6", ECF_ISSEPARATOR);
    AddPart(L"b_parts", L"p7", 0);
    SetString(HKEY_CURRENT_USER, MORE L"\\shell\\c_many", L"MUIVerb", L"Many");
    SetString(HKEY_CURRENT_USER, MORE L"\\shell\\c_many", L"SubCommands", L"");
    for (UINT i = 10; i < 30; i++)
    {
        WCHAR Name[10];

        StringCchPrintfW(Name, _countof(Name), L"m%u", i);
        AddPart(L"c_many", Name, i == 12 ? ECF_ISSEPARATOR : i == 14 ? ECF_SEPARATORBEFORE : 0);
    }
    SetString(HKEY_CURRENT_USER, MORE L"\\shell\\d_bar", L"MUIVerb", L"Bars");
    SetString(HKEY_CURRENT_USER, MORE L"\\shell\\d_bar", L"SubCommands",
              L"|;LiberNTCascade.one;|;|;LiberNTCascade.two;|");

    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\e_missing", L"MUIVerb", L"Only missing ones");
    SetString(HKEY_CURRENT_USER, ROOT L"\\shell\\e_missing", L"SubCommands", L"LiberNTCascade.missing");
    return TRUE;
}

static void DeleteFixture(void)
{
    RegDeleteTreeW(HKEY_CURRENT_USER, ROOT);
    RegDeleteTreeW(HKEY_CURRENT_USER, SHARED);
    RegDeleteTreeW(HKEY_CURRENT_USER, MORE);
    RegDeleteTreeW(HKEY_CURRENT_USER, NEST);
    RegDeleteTreeW(HKEY_CURRENT_USER, SELF);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, STORE L"\\LiberNTCascade.one");
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, STORE L"\\LiberNTCascade.two");
}

static void Describe(HMENU Menu, IContextMenu *Context, PWSTR Text, size_t Count, UINT *Ids, UINT *IdCount,
                     UINT Level)
{
    for (int i = 0; i < GetMenuItemCount(Menu); i++)
    {
        MENUITEMINFOW Item = { sizeof(Item), MIIM_ID | MIIM_FTYPE | MIIM_STRING | MIIM_SUBMENU | MIIM_STATE };
        WCHAR Label[100] = L"", Verb[100] = L"";
        size_t Used = wcslen(Text);

        Item.dwTypeData = Label;
        Item.cch = _countof(Label);
        if (!GetMenuItemInfoW(Menu, i, TRUE, &Item))
            continue;
        if (Item.fType & MFT_SEPARATOR)
        {
            StringCchCopyW(Text + Used, Count - Used, L"-|");
            continue;
        }
        if (Item.wID >= FIRST_ID && Item.wID <= LAST_ID && !Item.hSubMenu)
        {
            Context->GetCommandString(Item.wID - FIRST_ID, GCS_VERBW, NULL, (LPSTR)Verb, _countof(Verb));
            if (*IdCount < 16)
                Ids[(*IdCount)++] = Item.wID - FIRST_ID;
        }
        if (Item.hSubMenu)
        {
            CComPtr<IContextMenu3> Popup;
            LRESULT Result;

            if (SUCCEEDED(Context->QueryInterface(IID_PPV_ARG(IContextMenu3, &Popup))))
                Popup->HandleMenuMsg2(WM_INITMENUPOPUP, (WPARAM)Item.hSubMenu, MAKELPARAM(i, 0), &Result);
        }
        StringCchPrintfW(Text + Used, Count - Used, L"%ls<%ls>%ls", Label, Verb,
                         (Item.fState & MFS_DEFAULT) ? L"*" : L"");
        if (Item.hSubMenu)
        {
            StringCchCatW(Text, Count, L"{");
            if (Level < MOST_LEVELS)
                Describe(Item.hSubMenu, Context, Text, Count, Ids, IdCount, Level + 1);
            StringCchCatW(Text, Count, L"}");
        }
        StringCchCatW(Text, Count, L"|");
    }
}

static HRESULT CreateMenu(PCWSTR File, PCWSTR Class, IContextMenu **Context)
{
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Full;
    CComPtr<IShellFolder> Folder;
    PCUITEMID_CHILD Child;
    HKEY Key;
    HRESULT hr;

    hr = SHParseDisplayName(File, NULL, &Full, 0, NULL);
    if (FAILED(hr))
        return hr;
    hr = SHBindToParent(Full, IID_PPV_ARG(IShellFolder, &Folder), &Child);
    if (FAILED(hr))
        return hr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, Class, 0, KEY_READ, &Key))
        return E_FAIL;
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Parent(ILClone(Full));
    ILRemoveLastID(Parent);
    DEFCONTEXTMENU Definition = { NULL, NULL, Parent, Folder, 1, &Child, NULL, 1, &Key };
    hr = SHCreateDefaultContextMenu(&Definition, IID_PPV_ARG(IContextMenu, Context));
    RegCloseKey(Key);
    return hr;
}

static void TestMenu(PCWSTR File, PCWSTR Class, UINT Flags, PCWSTR Expected, BOOL Invoke)
{
    CComPtr<IContextMenu> Context;
    WCHAR Text[4000] = L"";
    UINT Ids[16], IdCount = 0;
    HMENU Menu;
    HRESULT hr;

    hr = CreateMenu(File, Class, &Context);
    ok(hr == S_OK, "Creating the menu returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    Menu = CreatePopupMenu();
    hr = Context->QueryContextMenu(Menu, 0, FIRST_ID, LAST_ID, Flags);
    ok(SUCCEEDED(hr), "QueryContextMenu returned 0x%lx\n", hr);
    Describe(Menu, Context, Text, _countof(Text), Ids, &IdCount, 1);
    trace("flags 0x%x: %ls\n", Flags, Text);
    ok(wcsstr(Text, Expected) != NULL, "Flags 0x%x: '%ls' lacks '%ls'\n", Flags, Text, Expected);

    for (UINT i = 0; Invoke && i < IdCount; i++)
    {
        static const PCWSTR Names[] = { L"one", L"two", L"inner", L"shared", L"sub", L"deep", L"n4" };
        WCHAR Verb[100] = L"", EventName[100];
        PCWSTR Signal = NULL;
        CMINVOKECOMMANDINFO Info = { sizeof(Info), CMIC_MASK_FLAG_NO_UI | CMIC_MASK_NOASYNC };
        HANDLE Event;

        Context->GetCommandString(Ids[i], GCS_VERBW, NULL, (LPSTR)Verb, _countof(Verb));
        for (UINT n = 0; n < _countof(Names); n++)
        {
            size_t Length = wcslen(Verb), Wanted = wcslen(Names[n]);
            if (Length >= Wanted && !_wcsicmp(Verb + Length - Wanted, Names[n]))
                Signal = Names[n];
        }
        if (!Signal)
            continue;
        StringCchPrintfW(EventName, _countof(EventName), EVENT_NAME, Signal);
        Event = CreateEventW(NULL, TRUE, FALSE, EventName);
        Info.lpVerb = MAKEINTRESOURCEA(Ids[i]);
        Info.nShow = SW_HIDE;
        hr = Context->InvokeCommand(&Info);
        ok(hr == S_OK, "Invoking %ls returned 0x%lx\n", Verb, hr);
        if (hr == S_OK)
            ok(WaitForSingleObject(Event, 30000) == WAIT_OBJECT_0, "The command of %ls did not run\n", Verb);
        CloseHandle(Event);
    }
    DestroyMenu(Menu);
}

START_TEST(CascadeVerbs)
{
    WCHAR File[MAX_PATH], Directory[MAX_PATH], EventName[100];
    char **Arguments;
    HANDLE Handle;
    int Count = winetest_get_mainargs(&Arguments);

    if (Count > 2)
    {
        WCHAR Signal[20];

        MultiByteToWideChar(CP_ACP, 0, Arguments[2], -1, Signal, _countof(Signal));
        StringCchPrintfW(EventName, _countof(EventName), EVENT_NAME, Signal);
        Handle = OpenEventW(EVENT_MODIFY_STATE, FALSE, EventName);
        if (Handle)
        {
            SetEvent(Handle);
            CloseHandle(Handle);
        }
        return;
    }

    CoInitialize(NULL);
    GetModuleFileNameW(NULL, s_Program, _countof(s_Program));
    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"cas", 0, File);
    DeleteFixture();
    if (CreateFixture())
    {
        TestMenu(File, ROOT, CMF_NORMAL,
                 L"From the store<>*{Stored two<LiberNTCascade.two>|}|"
                 L"From its own keys<>{Nested inner<inner>|}|"
                 L"From a shared key<>{Shared verb<shared>|}|"
                 L"From a subkey<d_extkey>|"
                 L"Only missing ones<>{}|"
                 L"f_plain<>{Stored one<LiberNTCascade.one>|Stored two<LiberNTCascade.two>|}|"
                 L"g_space<>{Stored two<LiberNTCascade.two>|Stored one<LiberNTCascade.one>|}|"
                 L"h_gap<>{Stored two<LiberNTCascade.two>|}|"
                 L"i_trail<>{Stored two<LiberNTCascade.two>|Stored one<LiberNTCascade.one>|}|", TRUE);

        WCHAR Long[MOST_COMMANDS * 31 + 20] = L"Long list<>*{";
        for (UINT i = 0; i < MOST_COMMANDS; i++)
            StringCchCatW(Long, _countof(Long), L"Stored one<LiberNTCascade.one>|");
        StringCchCatW(Long, _countof(Long), L"}|");
        TestMenu(File, MORE, CMF_NORMAL, Long, FALSE);
        TestMenu(File, MORE, CMF_NORMAL, L"Parts<>{p1<p1>|-|p2<p2>|p3<p3>|p4<p4>|-|p5<p5>|-|p7<p7>|}|", FALSE);
        TestMenu(File, MORE, CMF_NORMAL,
                 L"Many<>{m10<m10>|m11<m11>|-|m13<m13>|-|m14<m14>|m15<m15>|m16<m16>|m17<m17>|m18<m18>|m19<m19>|"
                 L"m20<m20>|m21<m21>|m22<m22>|m23<m23>|m24<m24>|m25<m25>|m26<m26>|}|", FALSE);
        TestMenu(File, MORE, CMF_NORMAL,
                 L"Bars<>{Stored one<LiberNTCascade.one>|-|Stored two<LiberNTCascade.two>|}|", FALSE);

        CreateNestedFixture();
        TestMenu(File, NEST, CMF_NORMAL,
                 L"a_own<>*{n1<>{deep<deep>|}|n2<>{Stored two<LiberNTCascade.two>|}|n3<>{Shared verb<shared>|}|n4<n4>|}|", TRUE);
        TestMenu(File, NEST, CMF_NORMAL,
                 L"b_count<>{a0<a0>|a1<a1>|a2<a2>|a3<a3>|a4<a4>|a5<a5>|a6<a6>|a7<a7>|a8<a8>|"
                 L"b<>{i0<i0>|i1<i1>|i2<i2>|i3<i3>|i4<i4>|i5<i5>|}|}|", FALSE);
        TestMenu(File, SELF, CMF_NORMAL, L"Again<>*{Again<>{Again<>{", FALSE);
        DeleteFixture();
    }
    DeleteFileW(File);
    CoUninitialize();
}
