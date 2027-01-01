/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the copy and move menu adds to a menu, when it opens its dialog, and what it gives to which folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "copymoveworld.h"

class HOST_MODULE : public CAtlExeModuleT<HOST_MODULE> {} HostModule;

/* One of the two extensions. All it took is given back at the end */
struct EXTENSION
{
    const int Objects = HostObjects, Memory = HostMemory;
    const UINT Command;
    CComPtr<IContextMenu> Menu;
    CComPtr<IShellExtInit> Init;
    CComPtr<IObjectWithSite> Site;
    CComPtr<IFolderFilter> Filter;

    EXTENSION(UINT Number) : Command(Number)
    {
        CComObject<CCopyToMenu> *Copy;
        CComObject<CMoveToMenu> *Move;

        if (Command)
        {
            HOST_CHECK(CComObject<CMoveToMenu>::CreateInstance(&Move) == S_OK);
            Menu = Move;
        }
        else
        {
            HOST_CHECK(CComObject<CCopyToMenu>::CreateInstance(&Copy) == S_OK);
            Menu = Copy;
        }
        HOST_CHECK(Menu->QueryInterface(IID_IShellExtInit, (void **)&Init) == S_OK);
        HOST_CHECK(Menu->QueryInterface(IID_IObjectWithSite, (void **)&Site) == S_OK);
        HOST_CHECK(Menu->QueryInterface(IID_IFolderFilter, (void **)&Filter) == S_OK);
        HostLog.Empty();
    }

    ~EXTENSION()
    {
        Filter.Release();
        Site.Release();
        Init.Release();
        Menu.Release();
        HOST_CHECK_MSG(HostObjects == Objects && HostMemory == Memory, "%d objects and %d blocks left", HostObjects - Objects, HostMemory - Memory);
    }

    HRESULT Give(PCWSTR Folder, UINT Count)
    {
        HOST_ITEMS *Items = new HOST_ITEMS(Folder, Count);
        const HRESULT hr = Init->Initialize(NULL, Items, NULL);

        Items->Release();
        return hr;
    }

    HRESULT Run(PCWSTR Answer, const HOST_STEP *Steps = NULL, UINT Count = 0)
    {
        CMINVOKECOMMANDINFO Info = { sizeof(Info), 0, OWNER, MAKEINTRESOURCEA(Command) };

        HostDialog.Answer = Answer;
        HostDialog.Steps = Steps;
        HostDialog.StepCount = Count;
        return Menu->InvokeCommand(&Info);
    }
};

static CStringW Numbered(PCWSTR Format, ...)
{
    va_list Arguments;
    CStringW Text;

    va_start(Arguments, Format);
    Text.FormatV(Format, Arguments);
    va_end(Arguments);
    return Text;
}

static CStringW Inserted(UINT Command, UINT Position, UINT First)
{
    return Numbered(L"insert:%u/400/%u/%u glyph:%u/%s", Position, First + Command, Command ? IDS_MOVETOMENU : IDS_COPYTOMENU,
                    First + Command, Command ? L"moveto" : L"copyto");
}

/* A menu that is only asked for its default, or for verbs, gets nothing. No other flag changes the one item */
static void TestQuery(UINT Command)
{
    static const UINT Mixed[] = { CMF_NORMAL, ~(UINT)(CMF_DEFAULTONLY | CMF_VERBSONLY), CMF_DEFAULTONLY | CMF_CANRENAME, CMF_NOVERBS | CMF_VERBSONLY, ~0U };
    EXTENSION Extension(Command);

    for (UINT i = 0; i < 32 + _countof(Mixed); i++)
    {
        const UINT Flags = i < 32 ? 1U << i : Mixed[i - 32];
        const BOOL Added = !(Flags & (CMF_DEFAULTONLY | CMF_VERBSONLY));
        const HRESULT hr = Extension.Menu->QueryContextMenu(MENU, 7, 100, 200, Flags);

        HOST_CHECK_MSG(hr == (Added ? 2 : 0), "command %u, flags %x: %x", Command, Flags, hr);
        HostCheckLog(Added ? Inserted(Command, 7, 100) : CStringW(), "flags", i);
    }
    /* The caller sees to the room for the numbers */
    HOST_CHECK(Extension.Menu->QueryContextMenu(MENU, 0, 9, 8, CMF_NORMAL) == 2);
    HostCheckLog(Inserted(Command, 0, 9), "no room", 0);
    HOST_CHECK(Extension.Menu->QueryContextMenu(NULL, 0, 9, 90, CMF_NORMAL) == 2);
    HostCheckLog(L"", "no menu", 0);
}

static void TestCommandString(UINT Command)
{
    static const UINT Types[] = { GCS_VERBA, GCS_HELPTEXTA, GCS_VALIDATEA, GCS_VERBW, GCS_HELPTEXTW, GCS_VALIDATEW };
    EXTENSION Extension(Command);

    for (UINT i = 0; i < _countof(Types) * 3; i++)
    {
        WCHAR Text[20] = L"?";

        HOST_CHECK(Extension.Menu->GetCommandString(i % 3, Types[i / 3], NULL, (LPSTR)Text, _countof(Text)) == E_NOTIMPL);
        HostCheckText(Text, L"?", "text", i);
    }
}

static void TestInitialize(UINT Command)
{
    EXTENSION Extension(Command);
    HOST_ITEMS *Items = new HOST_ITEMS(L"C:\\from", 1);
    LPITEMIDLIST Folder = HostList(L"C:\\from");
    IUnknown *Site = Items;

    HOST_CHECK(Extension.Init->Initialize(NULL, NULL, NULL) == E_INVALIDARG);
    HOST_CHECK(Extension.Init->Initialize(Folder, NULL, NULL) == E_INVALIDARG);
    HOST_CHECK(Extension.Init->Initialize(Folder, Items, NULL) == S_OK);
    HOST_CHECK(Extension.Init->Initialize(NULL, Items, NULL) == S_OK);
    HOST_CHECK(Items->References == 2);
    HOST_CHECK(Extension.Give(L"C:\\from", 0) == E_INVALIDARG);
    /* The desktop is in no folder */
    HOST_CHECK(Extension.Give(L"", 1) == E_INVALIDARG);
    HOST_CHECK(Items->References == 1);

    HOST_CHECK(Extension.Site->GetSite(IID_IUnknown, (void **)&Site) == E_FAIL && !Site);
    HOST_CHECK(Extension.Site->SetSite(Items) == S_OK && Items->References == 2);
    HOST_CHECK(Extension.Site->GetSite(IID_IDataObject, (void **)&Site) == S_OK && Site == Items);
    Site->Release();
    HOST_CHECK(Extension.Site->SetSite(NULL) == S_OK && Items->References == 1);
    Items->Release();
    ILFree(Folder);
}

/* Each extension only does its own command, and only with items */
static void TestVerbs(UINT Command)
{
    static const DWORD Wide = FIELD_OFFSET(CMINVOKECOMMANDINFOEX, ptInvoke);
    static const struct { PCSTR Verb; PCWSTR WideVerb; DWORD Size, Mask; int Command; } Cases[] =
    {
        { MAKEINTRESOURCEA(0), NULL, sizeof(CMINVOKECOMMANDINFO), 0, 0 }, { MAKEINTRESOURCEA(1), NULL, sizeof(CMINVOKECOMMANDINFO), 0, 1 },
        { MAKEINTRESOURCEA(2), NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 }, { MAKEINTRESOURCEA(0xFFFF), NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 },
        { "copyto", NULL, sizeof(CMINVOKECOMMANDINFO), 0, 0 }, { "MoveTo", NULL, sizeof(CMINVOKECOMMANDINFO), 0, 1 },
        { "open", NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 }, { "", NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 },
        { "copyto ", NULL, sizeof(CMINVOKECOMMANDINFO), 0, -1 }, { "open", L"CopyTo", Wide, CMIC_MASK_UNICODE, 0 },
        { "copyto", L"moveto", Wide, CMIC_MASK_UNICODE, 1 }, { "copyto", L"open", Wide, CMIC_MASK_UNICODE, -1 },
        { "copyto", L"open", Wide, 0, 0 }, { "moveto", L"open", Wide - 1, CMIC_MASK_UNICODE, 1 }, { "moveto", NULL, Wide, CMIC_MASK_UNICODE, 1 },
        { MAKEINTRESOURCEA(0), L"moveto", Wide, CMIC_MASK_UNICODE, 0 },
    };
    EXTENSION Extension(Command);

    memset(HostLast, 0, sizeof(HostLast));
    HostLastSize = 0;
    HostDialog.Answer = NULL;
    HostDialog.StepCount = 0;
    for (UINT i = 0; i < 2 * _countof(Cases); i++)
    {
        const auto &Case = Cases[i % _countof(Cases)];
        const BOOL Opens = i >= _countof(Cases) && Case.Command == (int)Command;
        CMINVOKECOMMANDINFOEX Info = { Case.Size, Case.Mask, OWNER, Case.Verb };
        HRESULT hr;

        Info.lpVerbW = Case.WideVerb;
        if (i == _countof(Cases))
            HOST_CHECK(Extension.Give(L"C:\\from", 1) == S_OK);
        hr = Extension.Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Info);
        HOST_CHECK_MSG(hr == (Opens ? E_FAIL : E_INVALIDARG), "command %u, case %u: %x", Command, i, hr);
        HostCheckLog(Opens ? L"off dialog on" : L"", "verb", i);
    }
}

/* The texts of the dialog, and the folder it begins with */
static void TestDialog(UINT Command)
{
    static const struct { PCWSTR Last, First; } Cases[] =
    {
        { NULL, L"" }, { L"C:\\to", L"C:\\to" }, { L"C:\\never", L"C:\\never" }, { L"C:\\gone", DOCUMENTS }, { L"", L"" },
    };

    for (UINT i = 0; i < _countof(Cases) * 2; i++)
    {
        PCWSTR Last = Cases[i / 2].Last;
        EXTENSION Extension(Command);

        HostLastSize = 0;
        if (Last)
            HostSetLast(Last);
        HOST_CHECK(Extension.Give(L"C:\\from", 1 + i % 2) == S_OK);
        HOST_CHECK(Extension.Run(NULL) == E_FAIL);
        HostCheckLog(L"off dialog on", "dialog", i);
        HOST_CHECK_MSG(HostDialog.Flags == (BIF_EDITBOX | BIF_NEWDIALOGSTYLE | BIF_UAHINT | BIF_NOTRANSLATETARGETS), "flags %x", HostDialog.Flags);
        HostCheckText(HostDialog.Title, Numbered(L"%u for 'a.txt%s'", Command ? IDS_MOVETOTITLE : IDS_COPYTOTITLE, i % 2 ? L" ..." : L""), "title", i);
        HostCheckText(HostDialog.Caption, Numbered(L"%u", Command ? IDS_MOVEITEMS : IDS_COPYITEMS), "caption", i);
        HostCheckText(HostDialog.Button, Numbered(L"%u", Command ? IDS_MOVEBUTTON : IDS_COPYBUTTON), "button", i);
        HostCheckText(HostDialog.Expanded, DRIVES, "expanded", i);
        HostCheckText(HostDialog.First, Cases[i / 2].First, "first folder", i);
        HOST_CHECK(HostDialog.Filtered);
    }
}

/* The button is only on for a folder that takes the items. Items cannot be moved to the folder they are in */
static void TestButton(UINT Command)
{
    static const HOST_STEP Steps[2][16] =
    {
        {
            { FALSE, L"C:\\to", TRUE, L"enter:9/1 leave" }, { FALSE, L"C:\\from", TRUE, L"enter:9/1 leave" },
            { FALSE, L"D:\\drive", TRUE, L"enter:9/1 leave" }, { FALSE, L"C:\\copies", TRUE, L"enter:9/1 leave" },
            { FALSE, L"C:\\never", FALSE, L"enter:9/1 over:9/1 leave" }, { FALSE, L"C:\\broken", FALSE, L"enter:9/1 leave" },
            { FALSE, L"C:\\later", FALSE, L"enter:9/1 over:9/1 leave" }, { FALSE, L"C:\\nothing", FALSE, L"" }, { FALSE, L"C:\\gone", FALSE, L"" },
            { FALSE, NULL, FALSE, L"" }, { TRUE, L"C:\\to", TRUE, L"enter:9/1 leave" }, { TRUE, L" \tC:\\to ", TRUE, L"enter:9/1 leave" },
            { TRUE, L"C:\\gone", FALSE, L"" }, { TRUE, L"to", FALSE, L"" }, { TRUE, L"C:\\from\\a.txt", FALSE, L"" }, { TRUE, L"", FALSE, L"" },
        },
        {
            { FALSE, L"C:\\to", TRUE, L"enter:5/2 leave" }, { FALSE, L"C:\\from", FALSE, L"" },
            { FALSE, L"D:\\drive", TRUE, L"enter:5/2 over:5/2 leave" }, { FALSE, L"C:\\copies", FALSE, L"enter:5/2 over:5/2 leave" },
            { FALSE, L"C:\\never", FALSE, L"enter:5/2 over:5/2 leave" }, { FALSE, L"C:\\broken", FALSE, L"enter:5/2 leave" },
            { FALSE, L"C:\\later", FALSE, L"enter:5/2 over:5/2 leave" }, { FALSE, L"C:\\nothing", FALSE, L"" }, { FALSE, L"C:\\gone", FALSE, L"" },
            { FALSE, NULL, FALSE, L"" }, { TRUE, L"C:\\to", TRUE, L"enter:5/2 leave" }, { TRUE, L" \tC:\\to ", TRUE, L"enter:5/2 leave" },
            { TRUE, L"C:\\gone", FALSE, L"" }, { TRUE, L"to", FALSE, L"" }, { TRUE, L"C:\\from", FALSE, L"" }, { TRUE, L"", FALSE, L"" },
        },
    };
    EXTENSION Extension(Command);

    HOST_CHECK(Extension.Give(L"C:\\from", 1) == S_OK);
    HOST_CHECK(Extension.Run(NULL, Steps[Command], _countof(Steps[Command])) == E_FAIL);
}

/* The folder gets the items. Only a folder that took them is remembered, and none of the network */
static void TestDrop(UINT Command)
{
    static const struct { PCWSTR Folder, Log[2], Last; HRESULT Result[2]; } Cases[] =
    {
        { L"C:\\to", { L"enter:9/1 drop:9/1/site recent:C:\\to", L"enter:5/2 drop:5/2/site recent:C:\\to" }, L"C:\\to" },
        { L"\\server\\share", { L"enter:9/1 drop:9/1/site recent:\\server\\share", L"enter:5/2 drop:5/2/site recent:\\server\\share" }, L"old" },
        { L"D:\\drive", { L"enter:9/1 drop:9/1/site recent:D:\\drive", L"enter:5/2 over:5/2 drop:5/2/site recent:D:\\drive" }, L"D:\\drive" },
        { L"C:\\never", { L"enter:9/1 over:9/1 leave", L"enter:5/2 over:5/2 leave" }, L"old", { S_FALSE, S_FALSE } },
        { L"C:\\broken", { L"enter:9/1 leave", L"enter:5/2 leave" }, L"old", { E_ACCESSDENIED, E_ACCESSDENIED } },
        { L"C:\\full", { L"enter:9/1 drop:9/1/site", L"enter:5/2 drop:5/2/site" }, L"old", { E_OUTOFMEMORY, E_OUTOFMEMORY } },
        { L"C:\\nothing", { L"", L"" }, L"old", { E_NOINTERFACE, E_NOINTERFACE } },
        { L"C:\\gone", { L"", L"" }, L"old", { HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) } },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        const CStringW Expected = CStringW(L"off dialog on") + (*Cases[i].Log[Command] ? L" " : L"") + Cases[i].Log[Command];
        EXTENSION Extension(Command);
        HOST_ITEMS *Site = new HOST_ITEMS(L"", 0);
        HRESULT hr;

        HostSetLast(L"old");
        HOST_CHECK(Extension.Give(L"C:\\from", 2) == S_OK);
        HOST_CHECK(Extension.Site->SetSite(Site) == S_OK);
        hr = Extension.Run(Cases[i].Folder);
        HOST_CHECK_MSG(hr == Cases[i].Result[Command], "command %u, case %u: %x", Command, i, hr);
        HostCheckLog(Expected, "drop", i);
        HostCheckText(HostPath((LPCITEMIDLIST)HostLast), Cases[i].Last, "last folder", i);
        HOST_CHECK(Extension.Site->SetSite(NULL) == S_OK && Site->References == 1);
        Site->Release();
    }
}

static void TestFilter(UINT Command)
{
    static const struct { PCWSTR Name; HRESULT Result[2]; } Cases[] =
    {
        { L"::{645FF040-5081-101B-9F08-00AA002F954E}", { S_FALSE, S_OK } }, { L"::{21EC2020-3AEA-1069-A2DD-08002B30309D}", { S_FALSE, S_FALSE } },
        { L"::{26EE0668-A00A-44D7-9371-BEB064C98683}", { S_FALSE, S_FALSE } }, { DRIVES }, { L"C:" }, { L"folder" }, { L"unnamed" }, { L"::{x}" },
    };
    EXTENSION Extension(Command);
    HOST_FOLDER *Folder = new HOST_FOLDER(L"C:\\from");
    DWORD Flags = 5;
    HWND Window = OWNER;

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        LPITEMIDLIST Item = HostList(Cases[i].Name);

        HOST_CHECK_MSG(Extension.Filter->ShouldShow(Folder, NULL, Item) == Cases[i].Result[Command], "command %u, case %u", Command, i);
        ILFree(Item);
    }
    HOST_CHECK(Extension.Filter->GetEnumFlags(Folder, NULL, &Window, &Flags) == E_NOTIMPL && Flags == 5 && Window == OWNER);
    Folder->Release();
}

/* The buttons of a folder window do the same without a menu */
static void TestFolderWindow(UINT Command)
{
    static const struct { SFGAOF Attributes; HRESULT Attribute, Result[2]; } Cases[] =
    {
        { SFGAO_CANCOPY | SFGAO_CANMOVE, S_OK, { S_OK, S_OK } }, { SFGAO_CANCOPY, S_OK, { S_OK, E_INVALIDARG } },
        { SFGAO_CANMOVE, S_OK, { E_INVALIDARG, S_OK } }, { 0, S_OK, { E_INVALIDARG, E_INVALIDARG } },
        { SFGAO_CANCOPY | SFGAO_CANMOVE, E_ACCESSDENIED, { E_ACCESSDENIED, E_ACCESSDENIED } },
    };
    const int Objects = HostObjects, Memory = HostMemory;
    HOST_FOLDER *Folder = new HOST_FOLDER(L"C:\\from");
    PCUITEMID_CHILD Items[2] = {};

    HostDialog.Answer = L"C:\\to";
    HostDialog.StepCount = 0;
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HRESULT hr;

        HostAttributes = Cases[i].Attributes;
        HostAttributeResult = Cases[i].Attribute;
        hr = CCopyMoveToMenu::DoCopyMoveToFolder(!Command, OWNER, Folder, Folder, 2, Items);
        HOST_CHECK_MSG(hr == Cases[i].Result[Command], "command %u, case %u: %x", Command, i, hr);
        HostCheckLog(FAILED(hr) ? L"" : Command ? L"off dialog on enter:5/2 drop:5/2/site recent:C:\\to" :
                                                  L"off dialog on enter:9/1 drop:9/1/site recent:C:\\to", "folder window", i);
    }
    HOST_CHECK(Folder->References == 1);
    Folder->Release();
    HOST_CHECK(HostObjects == Objects && HostMemory == Memory);
}

int main()
{
    static void (*const Tests[])(UINT) =
    {
        TestQuery, TestCommandString, TestInitialize, TestFilter, TestVerbs, TestDialog, TestButton, TestDrop, TestFolderWindow,
    };

    for (UINT i = 0; i < _countof(Tests) * 2; i++)
        Tests[i / 2](i % 2);
    return HOST_CHECK_DONE();
}
