/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The menu of a link, how it starts its target, and what it shows in a view
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelllinkworld.h"

static WCHAR Text[MAX_PATH];

struct COMMANDS : HOST_LINK
{
    CComPtr<IContextMenu> Menu;

    COMMANDS(PCWSTR Path)
    {
        Link->QueryInterface(IID_PPV_ARG(IContextMenu, &Menu));
        if (Path)
            HOST_CHECK(Link->SetPath(Path) == S_OK);
        HOST_CHECK(File->Save(L"C:\\links\\menu.lnk", TRUE) == S_OK);
    }

    HRESULT Query(UINT First, UINT Last, UINT Flags)
    {
        HostMenuItems = 0;
        memset(HostMenu, 0, sizeof(HostMenu));
        return Menu->QueryContextMenu((HMENU)1, 0, First, Last, Flags);
    }

    HRESULT Invoke(PCSTR Verb, DWORD Mask = 0, INT Show = SW_SHOWNORMAL, PCSTR Parameters = NULL, PCSTR Directory = NULL)
    {
        CMINVOKECOMMANDINFO Info = { sizeof(Info), Mask, (HWND)3, Verb, Parameters, Directory, Show };

        HostExecutes = HostSelections = HostMessages = 0;
        return Menu->InvokeCommand(&Info);
    }
};

static void TestMenu()
{
    COMMANDS Program(L"C:\\Windows\\System32\\cmd.exe"), Document(L"C:\\data\\a.txt");

    HOST_CHECK(Program.Menu->QueryContextMenu(NULL, 0, 1, 10, 0) == E_INVALIDARG);
    HOST_CHECK(Program.Query(5, 4, CMF_NORMAL) == E_INVALIDARG);
    HOST_CHECK(Program.Query(5, 10, CMF_NOVERBS) == S_OK && !HostMenuItems);

    HOST_CHECK(Program.Query(5, 10, CMF_NORMAL) == 3 && HostMenuItems == 3);
    HOST_CHECK(HostMenu[0].Id == 5 && (HostMenu[0].State & MFS_DEFAULT) && !wcscmp(HostMenu[0].Text, L"Open"));
    HOST_CHECK(HostMenu[1].Id == 6 && HostMenu[1].Position == 1 && !wcscmp(HostMenu[1].Text, L"Open file location"));
    HOST_CHECK(HostMenu[2].Id == 7 && HostMenu[2].Position == 2 && !wcscmp(HostMenu[2].Text, L"Run as administrator"));
    HOST_CHECK(Program.Query(5, 10, CMF_DEFAULTONLY) == 3 && HostMenuItems == 2 && HostMenu[1].Id == 7);
    HOST_CHECK(Program.Query(5, 6, CMF_NORMAL) == 2 && HostMenuItems == 2);
    HOST_CHECK(Program.Query(5, 5, CMF_NORMAL) == 1 && HostMenuItems == 1);

    HOST_CHECK(Document.Query(0, 100, CMF_NORMAL) == 2 && HostMenuItems == 2);
    HOST_CHECK(Document.Query(0, 100, CMF_DEFAULTONLY) == 1 && HostMenuItems == 1);
}

static void TestNames()
{
    COMMANDS Link(L"C:\\data\\a.txt");
    CHAR Name[32];

    HOST_CHECK(Link.Menu->GetCommandString(2, GCS_VALIDATEW, NULL, NULL, 0) == S_OK);
    HOST_CHECK(Link.Menu->GetCommandString(3, GCS_VALIDATEW, NULL, NULL, 0) == S_FALSE);
    HOST_CHECK(Link.Menu->GetCommandString(3, GCS_VERBA, NULL, Name, 32) == E_INVALIDARG);
    HOST_CHECK(Link.Menu->GetCommandString(0, GCS_VERBA, NULL, NULL, 0) == E_INVALIDARG);
    HOST_CHECK(Link.Menu->GetCommandString(1, GCS_VERBA, NULL, Name, 32) == S_OK && !strcmp(Name, "opencontaining"));
    HOST_CHECK(Link.Menu->GetCommandString(2, GCS_VERBW, NULL, (LPSTR)Text, 32) == S_OK && !wcscmp(Text, L"runas"));
    HOST_CHECK(Link.Menu->GetCommandString(0, GCS_HELPTEXTW, NULL, (LPSTR)Text, 32) == S_OK && !wcscmp(Text, L"Open"));
    HOST_CHECK(Link.Menu->GetCommandString(0, 0x70, NULL, Name, 32) == E_NOTIMPL);
    HOST_CHECK(FAILED(Link.Menu->GetCommandString(1, GCS_VERBA, NULL, Name, 4)));
}

static void TestInvoke()
{
    COMMANDS Link(L"C:\\Windows\\System32\\cmd.exe");
    CMINVOKECOMMANDINFOEX Info = {};

    HOST_CHECK(Link.Menu->InvokeCommand(NULL) == E_INVALIDARG);
    HOST_CHECK(Link.Invoke("nothing") == E_INVALIDARG && Link.Invoke("") == E_INVALIDARG);
    HOST_CHECK(Link.Invoke(MAKEINTRESOURCEA(3)) == E_INVALIDARG && !HostExecutes);

    Link.Link->SetArguments(L"/k");
    Link.Link->SetWorkingDirectory(L"%Data%");
    Link.Link->SetShowCmd(SW_SHOWMAXIMIZED);
    Link.Link->SetHotkey(0x0141);
    HOST_CHECK(Link.Invoke(MAKEINTRESOURCEA(0), 0, SW_SHOWNORMAL, "more", "C:\\links") == S_OK && HostExecutes == 1);
    HOST_CHECK(!wcscmp(HostFile, L"C:\\Windows\\System32\\cmd.exe") && !wcscmp(HostVerb, L"(none)"));
    HOST_CHECK(!wcscmp(HostArguments, L"/k more"));
    ExpandEnvironmentStringsW(HostDirectory, Text, _countof(Text));
    HOST_CHECK(!wcscmp(Text, L"C:\\data"));
    HOST_CHECK(!wcscmp(HostLink, L"C:\\links\\menu.lnk") && (HostExecute.fMask & SEE_MASK_HASLINKNAME));
    HOST_CHECK(HostExecute.nShow == SW_SHOWMAXIMIZED && HostExecute.hwnd == (HWND)3);
    HOST_CHECK(HostExecute.dwHotKey == 0x0141 && (HostExecute.fMask & SEE_MASK_HOTKEY));

    /* The invoker decides about the state, and about the folder when that of the link is not there */
    Link.Link->SetWorkingDirectory(L"C:\\nowhere");
    HOST_CHECK(Link.Invoke("RunAs", CMIC_MASK_FLAG_NO_UI, SW_HIDE, NULL, "C:\\links") == S_OK);
    HOST_CHECK(!wcscmp(HostVerb, L"runas") && !wcscmp(HostDirectory, L"C:\\links") && !wcscmp(HostArguments, L"/k"));
    HOST_CHECK(HostExecute.nShow == SW_HIDE && (HostExecute.fMask & SEE_MASK_FLAG_NO_UI));

    Info.cbSize = sizeof(Info);
    Info.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE | CMIC_MASK_ASYNCOK;
    Info.lpVerbW = L"open";
    Info.lpVerb = "nothing";
    Info.lpParametersW = L"\x6587";
    Info.lpDirectoryW = L"C:\\data";
    Info.nShow = SW_SHOWNORMAL;
    Info.ptInvoke.x = 9;
    HOST_CHECK(Link.Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Info) == S_OK);
    HOST_CHECK(!wcscmp(HostArguments, L"/k \x6587") && !wcscmp(HostDirectory, L"C:\\data"));
    HOST_CHECK((HostExecute.fMask & SEE_MASK_HMONITOR) && HostExecute.hMonitor == (HANDLE)0x109);
    HOST_CHECK(HostExecute.fMask & SEE_MASK_ASYNCOK);

    HostExecuteResult = FALSE;
    HOST_CHECK(Link.Invoke("open") == HRESULT_FROM_WIN32(ERROR_CANCELLED));
    Info.fMask |= CMIC_MASK_FLAG_NO_UI;
    HOST_CHECK(Link.Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Info) == HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION));
    HostExecuteResult = TRUE;

    HOST_CHECK(Link.Invoke("opencontaining") == S_OK && !HostExecutes && HostSelections == 1);
    HOST_CHECK(!wcscmp(HostSelected, L"C:\\Windows\\System32\\cmd.exe"));
}

/* Variables count in the arguments of the link and in those of the invoker, and also in the seam between them */
static void TestInvokeVariables()
{
    static const struct { PCWSTR Link; PCSTR Invoker; PCWSTR Used; } Cases[] =
    {
        { L"/k %Data%", NULL, L"/k C:\\data" },
        { L"%Data%", "%SystemRoot%", L"C:\\data C:\\Windows" },
        { NULL, "%Data%", L" C:\\data" },
        { L"%None% 50%", "100%", L"%None% 50% 100%" },
        { L"%Da", "ta%", L"%Da ta%" },
    };
    COMMANDS Link(L"C:\\Windows\\System32\\cmd.exe");

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        Link.Link->SetArguments(Cases[i].Link ? Cases[i].Link : L"");
        HOST_CHECK(Link.Invoke("open", 0, SW_SHOWNORMAL, Cases[i].Invoker) == S_OK);
        HOST_CHECK_MSG(!wcscmp(HostArguments, Cases[i].Used), "case %u: %s", i, (PCSTR)CStringA(HostArguments));
    }
}

static void TestInvokeMissing()
{
    COMMANDS Link(L"C:\\data\\a.txt");

    HostRemove(L"C:\\data\\a.txt");
    HOST_CHECK(Link.Invoke("open") == HRESULT_FROM_WIN32(ERROR_CANCELLED) && !HostExecutes && HostMessages == 1);
    HOST_CHECK(Link.Invoke("open", CMIC_MASK_FLAG_NO_UI) == HRESULT_FROM_WIN32(ERROR_CANCELLED) && !HostMessages);
    HOST_CHECK(Link.Invoke("opencontaining") == S_OK && HostSelections == 1 && !HostMessages);
    HostAdd(L"C:\\data\\a.txt", FILE_ATTRIBUTE_ARCHIVE, ERROR_ACCESS_DENIED);
    HOST_CHECK(Link.Invoke("open") == E_ACCESSDENIED && !HostExecutes);
    HOST_CHECK(Link.Invoke("opencontaining") == S_OK && HostSelections == 1);
    HostAdd(L"C:\\data\\a.txt");
}

/* A working directory or an argument may be longer than any path. It is the last test, the heap may be broken after it */
static void TestLongInvoke()
{
    static WCHAR Long[30001];
    COMMANDS Link(L"C:\\data\\a.txt");

    for (UINT i = 0; i < _countof(Long) - 1; i++)
        Long[i] = L'x';
    Link.Link->SetWorkingDirectory(Long);
    Link.Link->SetArguments(Long);
    HOST_CHECK(Link.Invoke("open", 0, SW_SHOWNORMAL, "end", "C:\\data") == S_OK && HostExecutes == 1);
    HOST_CHECK(wcslen(HostArguments) == 30004 && !wcscmp(HostDirectory, L"C:\\data"));
}

static void TestIcon()
{
    CComPtr<IExtractIconW> Icon;
    CComPtr<IExtractIconA> IconA;
    COMMANDS Link(L"C:\\data\\a.txt");
    HICON Large, Small;
    CHAR Ansi[MAX_PATH];
    UINT Flags;
    INT Index;

    Link.Link->QueryInterface(IID_PPV_ARG(IExtractIconW, &Icon));
    Link.Link->QueryInterface(IID_PPV_ARG(IExtractIconA, &IconA));
    HOST_CHECK(Icon->GetIconLocation(GIL_FORSHORTCUT, Text, MAX_PATH, &Index, &Flags) == E_INVALIDARG && !Text[0]);
    HOST_CHECK(Icon->GetIconLocation(GIL_DEFAULTICON, Text, MAX_PATH, &Index, &Flags) == S_FALSE && !Text[0]);
    HOST_CHECK(Icon->GetIconLocation(0, Text, MAX_PATH, &Index, &Flags) == S_OK);
    HOST_CHECK(!wcscmp(Text, L"C:\\target.ico") && Index == 7 && Flags == GIL_PERCLASS);
    HOST_CHECK(Icon->Extract(Text, Index, &Large, &Small, MAKELONG(32, 16)) == S_OK && HostIconCalls == 1);

    /* The choice holds for as long as the target does */
    HOST_CHECK(Link.Link->SetIconLocation(L"C:\\own.ico", 2) == S_OK);
    HOST_CHECK(Icon->GetIconLocation(0, Text, MAX_PATH, &Index, &Flags) == S_OK && !wcscmp(Text, L"C:\\target.ico"));
    HOST_CHECK(Link.File->Save((LPCOLESTR)NULL, TRUE) == S_OK);
    HOST_CHECK(Link.File->Load(L"C:\\links\\menu.lnk", STGM_READ) == S_OK);
    HOST_CHECK(Icon->GetIconLocation(0, Text, MAX_PATH, &Index, &Flags) == S_OK);
    HOST_CHECK(!wcscmp(Text, L"C:\\own.ico") && Index == 2 && Flags == GIL_PERINSTANCE);
    HOST_CHECK(IconA->GetIconLocation(0, Ansi, MAX_PATH, &Index, &Flags) == S_OK && !strcmp(Ansi, "C:\\own.ico"));
    HOST_CHECK(FAILED(Icon->GetIconLocation(0, Text, 4, &Index, &Flags)));

    HOST_CHECK(Icon->Extract(L"C:\\own.ico", 2, &Large, &Small, MAKELONG(32, 16)) == S_OK);
    HOST_CHECK(Large == (HICON)32 && Small == (HICON)16 && HostIcons == 2);
    HostNoSmallIcon = TRUE;
    HOST_CHECK(Icon->Extract(L"C:\\own.ico", 2, &Large, &Small, MAKELONG(32, 16)) == S_FALSE);
    HOST_CHECK(!Large && !Small && HostIcons == 2);
    HOST_CHECK(IconA->Extract("C:\\own.ico", 2, &Large, NULL, MAKELONG(32, 16)) == S_OK && Large && HostIcons == 3);
    HostNoSmallIcon = FALSE;
}

/* The block with variables gives the path if there is such a file */
static void TestIconVariables()
{
    HOST_LINK Link;
    EXP_SZ_LINK *Block = NULL;
    DWORD Flags;
    INT Index;

    HostAdd(L"C:\\data\\icon.ico");
    HOST_CHECK(Link.Link->GetIconLocation(Text, MAX_PATH, &Index) == S_OK && !Text[0] && !Index);
    HOST_CHECK(Link.Link->SetIconLocation(L"C:\\data\\icon.ico", 1) == S_OK);
    HOST_CHECK(Link.Data->GetFlags(&Flags) == S_OK && (Flags & SLDF_HAS_EXP_ICON_SZ));
    HOST_CHECK(Link.Data->CopyDataBlock(EXP_SZ_ICON_SIG, (void **)&Block) == S_OK);
    HOST_CHECK(Block && !wcscmp(Block->szwTarget, L"%Data%\\icon.ico") && !strcmp(Block->szTarget, "%Data%\\icon.ico"));
    LocalFree(Block);
    HOST_CHECK(Link.Link->GetIconLocation(Text, MAX_PATH, &Index) == S_OK && !wcscmp(Text, L"C:\\data\\icon.ico") && Index == 1);
    HOST_CHECK(Link.Link->SetIconLocation(NULL, 0) == S_OK);
    HOST_CHECK(Link.Link->GetIconLocation(Text, MAX_PATH, &Index) == S_OK && !Text[0] && !Index);

    for (UINT Missing = 0; Missing < 2; Missing++)
    {
        HostStream *Stream = new HostStream;
        HOST_LINK Loaded;

        HostPutHeader(Stream, SLDF_UNICODE | SLDF_HAS_ICONLOCATION | SLDF_HAS_EXP_ICON_SZ);
        HostPutString(Stream, L"D:\\stored.ico");
        HostPutPathBlock(Stream, EXP_SZ_ICON_SIG, Missing ? L"%Data%\\none.ico" : L"%Data%\\icon.ico");
        Stream->PutLong(0);
        Stream->Position = 0;
        HOST_CHECK(Loaded.Stream->Load(Stream) == S_OK);
        Stream->Release();
        HOST_CHECK(Loaded.Link->GetIconLocation(Text, MAX_PATH, &Index) == S_OK);
        HOST_CHECK(!wcscmp(Text, Missing ? L"D:\\stored.ico" : L"C:\\data\\icon.ico"));
    }
}

static void TestTip()
{
    COMMANDS Link(L"C:\\data\\a.txt");
    CComPtr<IQueryInfo> Info;
    CComPtr<ICustomizeInfoTip> Prefix;
    HOST_LINK Empty;
    PWSTR Tip = NULL;

    Link.Link->QueryInterface(IID_PPV_ARG(IQueryInfo, &Info));
    Link.Link->QueryInterface(IID_PPV_ARG(ICustomizeInfoTip, &Prefix));
    HOST_CHECK(Info->GetInfoTip(0, &Tip) == S_OK && Tip && !wcscmp(Tip, L"a.txt in C:\\data"));
    CoTaskMemFree(Tip);
    HOST_CHECK(Prefix->SetPrefixText(L"First") == S_OK && Link.Link->SetDescription(L"about it") == S_OK);
    HOST_CHECK(Info->GetInfoTip(0, &Tip) == S_OK && Tip && !wcscmp(Tip, L"First\r\nabout it"));
    CoTaskMemFree(Tip);
    Info.Release();
    Empty.Link->QueryInterface(IID_PPV_ARG(IQueryInfo, &Info));
    HOST_CHECK(Info->GetInfoTip(0, &Tip) == S_FALSE && !Tip);
}

static void TestDropAndImage()
{
    COMMANDS Link(L"C:\\data\\a.txt");
    CComPtr<IDropTarget> Drop;
    CComPtr<IExtractImage> Image;
    DWORD Effect = DROPEFFECT_NONE;
    POINTL Point = {};
    HBITMAP Bitmap;

    Link.Link->QueryInterface(IID_PPV_ARG(IDropTarget, &Drop));
    HOST_CHECK(Drop->DragEnter(NULL, 0, Point, &Effect) == S_OK && Effect == DROPEFFECT_NONE);
    Effect = DROPEFFECT_COPY | DROPEFFECT_MOVE;
    HOST_CHECK(Drop->DragEnter(NULL, 0, Point, &Effect) == S_OK && Effect == DROPEFFECT_COPY);
    HOST_CHECK(Drop->DragOver(0, Point, &Effect) == S_OK && Effect == DROPEFFECT_MOVE);
    HOST_CHECK(Drop->Drop(NULL, 0, Point, &Effect) == S_OK && Effect == DROPEFFECT_LINK && HostDrops == 1);
    HOST_CHECK(Drop->DragLeave() == S_OK);
    HostNoObject = TRUE;
    Effect = DROPEFFECT_COPY;
    HOST_CHECK(Drop->DragEnter(NULL, 0, Point, &Effect) == S_OK && Effect == DROPEFFECT_NONE);
    HostNoObject = FALSE;

    Link.Link->QueryInterface(IID_PPV_ARG(IExtractImage, &Image));
    HOST_CHECK(Image->Extract(&Bitmap) == E_FAIL);
    HOST_CHECK(Image->GetLocation(Text, MAX_PATH, NULL, NULL, 0, NULL) == S_OK && !wcscmp(Text, L"image"));
    HOST_CHECK(Image->Extract(&Bitmap) == S_OK && Bitmap == (HBITMAP)5);
}

static void TestSite()
{
    COMMANDS Link(L"C:\\data\\a.txt");
    CComPtr<IObjectWithSite> Site;
    CComPtr<IServiceProvider> Provider;
    CComPtr<IShellLinkW> Service;
    IUnknown *Found = (IUnknown *)1;

    Link.Link->QueryInterface(IID_PPV_ARG(IObjectWithSite, &Site));
    Link.Link->QueryInterface(IID_PPV_ARG(IServiceProvider, &Provider));
    HOST_CHECK(Site->GetSite(IID_IUnknown, (void **)&Found) == E_FAIL && !Found);
    HOST_CHECK(Provider->QueryService(SID_LinkSite, IID_PPV_ARG(IShellLinkW, &Service)) == S_OK && Service);
    HOST_CHECK(Provider->QueryService(IID_IUnknown, IID_IUnknown, (void **)&Found) == E_NOTIMPL && !Found);
}

int main()
{
    HostReset();
    TestMenu();
    TestNames();
    TestInvoke();
    TestInvokeVariables();
    TestInvokeMissing();
    TestIcon();
    TestIconVariables();
    TestTip();
    TestDropAndImage();
    TestSite();
    TestLongInvoke();
    HOST_CHECK(!HostStreams && !HostObjects);
    return HOST_CHECK_DONE();
}
