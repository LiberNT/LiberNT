/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests with an item instead of a name, and those that menus, handlers and command objects carry out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellexecuteworld.h"

#define DOCUMENT L"C:\\data\\a b.lntx"

struct HOST_ITEM_REQUEST : HOST_REQUEST
{
    HOST_ITEM_REQUEST(PIDLIST_ABSOLUTE Item, ULONG Mask = SEE_MASK_IDLIST) : HOST_REQUEST(NULL, Mask) { lpIDList = Item; }
    ~HOST_ITEM_REQUEST() { ILFree((LPITEMIDLIST)lpIDList); }
};

static void ResetClasses()
{
    HostResetWorld();
    HostAdd(DOCUMENT);
    HostSet(L"HKCR\\.exe", L"", L"exefile");
    HostSetVerb(L"exefile", L"open", L"\"%1\" %*");
    HostSet(L"HKCR\\.lntx", L"", L"lntfile");
    HostSetVerb(L"lntfile", L"open", PROBE L" [%1] [%*]");
    HostSetVerb(L"Folder", L"open", L"C:\\Windows\\explorer.exe \"%1\"");
}

/* An item of the file system is its path, blanks included */
static void TestPaths()
{
    ResetClasses();
    HostAdd(L"C:\\programs\\cmd.exe a");

    HOST_ITEM_REQUEST Document(HostList(DOCUMENT)), Program(HostList(PROBE)), Folder(HostList(L"C:\\data")), Odd(HostList(L"C:\\programs\\cmd.exe a"));
    Document.lpParameters = L"one two";
    Document.Run();
    CHECK_LINE(L"\"" PROBE L"\" [" DOCUMENT L"] [one two]");
    Program.lpParameters = L"one";
    Program.Run();
    CHECK_LINE(L"\"" PROBE L"\" one");
    Folder.Run();
    CHECK_LINE(L"\"C:\\Windows\\explorer.exe\" \"C:\\data\"");
    /* The list wins over a name */
    Folder.lpFile = PROBE;
    Folder.Run();
    CHECK_LINE(L"\"C:\\Windows\\explorer.exe\" \"C:\\data\"");
    Odd.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    HOST_CHECK(!HostStart.Count);

    /* The command decides whether it needs the file */
    HOST_ITEM_REQUEST Gone(HostList(L"C:\\data\\none.lntx"));
    Gone.Run();
    CHECK_LINE(L"\"" PROBE L"\" [C:\\data\\none.lntx] []");
    Gone.lpVerb = L"none";
    Gone.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);

    /* The mask decides whether there is a list */
    Folder.fMask = SEE_MASK_FLAG_NO_UI;
    Folder.Run();
    CHECK_LINE(L"\"" PROBE L"\" ");
}

/* An object outside of the file system: its own verbs, then those of the folders */
static void TestObjects()
{
    ResetClasses();
    HostSetVerb(L"CLSID\\" OBJECT_TEXT, L"manage", PROBE L" manage");
    HostSet(L"HKCR\\CLSID\\" OBJECT_TEXT L"\\shell\\find\\command", L"DelegateExecute", DELEGATE_TEXT);

    HOST_ITEM_REQUEST Request(HostVirtualList(L"::" OBJECT_TEXT));
    Request.Run();
    CHECK_LINE(L"\"C:\\Windows\\explorer.exe\" \"::" OBJECT_TEXT L"\"");
    Request.lpVerb = L"manage";
    Request.Run();
    CHECK_LINE(L"\"" PROBE L"\" manage");
    Request.lpVerb = L"find";
    Request.lpParameters = L"one";
    Request.Run();
    HOST_CHECK(HostDelegates == 1 && !HostStart.Count);
    CHECK_TEXT(HostDelegateVerb, L"find");
    CHECK_TEXT(HostDelegateParameters, L"one");
    Request.lpVerb = L"none";
    Request.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);

    /* One that is no folder has a command of its own */
    HostVirtualAttributes = 0;
    HostSetVerb(L"CLSID\\" OBJECT_TEXT, L"open", PROBE L" own");
    Request.lpVerb = NULL;
    Request.Run();
    CHECK_LINE(L"\"" PROBE L"\" own");
}

/* The names of such objects have the verbs of their menu */
static void TestObjectNames()
{
    static const PCWSTR Names[] = { L"shell:downloads", L"SHELL:Downloads", L"::" OBJECT_TEXT };

    ResetClasses();
    for (UINT i = 0; i < _countof(Names); i++)
    {
        HOST_REQUEST Request(Names[i]);

        Request.Run();
        HOST_CHECK(HostInvokes == 1 && !HostStart.Count);
        CHECK_TEXT(HostInvokeVerb, L"#0");
        Request.lpVerb = L"properties";
        Request.Run();
        CHECK_TEXT(HostInvokeVerb, L"properties");
    }
    HOST_REQUEST Request(L"shell:none");
    Request.Run(ERROR_PATH_NOT_FOUND, SE_ERR_PNF);
}

static UINT MenuDepth;

static void StartFromMenu()
{
    if (MenuDepth)
    {
        SHELLEXECUTEINFOW Inner = { sizeof(Inner), SEE_MASK_FLAG_NO_UI | SEE_MASK_INVOKEIDLIST };

        MenuDepth--;
        Inner.lpFile = DOCUMENT;
        HOST_CHECK(ShellExecuteExW(&Inner));
        HOST_CHECK(!Inner.hProcess);
        return;
    }
    for (UINT i = 0; i < 2; i++)
    {
        SHELLEXECUTEINFOW Inner = { sizeof(Inner), SEE_MASK_FLAG_NO_UI };

        Inner.lpFile = PROBE;
        HOST_CHECK(ShellExecuteExW(&Inner));
        HOST_CHECK(!Inner.hProcess);
    }
}

/* The request that runs the menu gets the first process that the menu starts, however deep that is, if it wants one */
static void TestMenuProcess()
{
    static const HRESULT Results[] = { S_OK, E_ACCESSDENIED };

    ResetClasses();
    for (UINT i = 0; i < 2 * 3 * _countof(Results); i++)
    {
        const BOOL Wanted = i % 2;
        const HRESULT hr = Results[i / 6];
        HOST_REQUEST Request(DOCUMENT, SEE_MASK_INVOKEIDLIST | (Wanted ? SEE_MASK_NOCLOSEPROCESS : 0));
        const INT Handles = HostOpenHandles;

        MenuDepth = i / 2 % 3;
        HostInvokeAction = StartFromMenu;
        HostInvokeResult = hr;
        if (hr != S_OK && MenuDepth)
            continue;
        Request.lpVerb = L"open";
        Request.Run(hr == S_OK ? ERROR_SUCCESS : ERROR_ACCESS_DENIED, hr == S_OK ? 42 : SE_ERR_ACCESSDENIED);
        HOST_CHECK_MSG(!!Request.hProcess == (Wanted && hr == S_OK), "case %u: process %p", i, Request.hProcess);
        if (Request.hProcess)
            CloseHandle(Request.hProcess);
        HOST_CHECK_MSG(HostOpenHandles == Handles, "case %u: %d handles left open", i, HostOpenHandles - Handles);
        HOST_CHECK(!TlsGetValue(0));
    }
    HostInvokeAction = NULL;
    HostInvokeResult = S_OK;
}

/* The menu of the item gets the verb, and the texts of the caller as they are */
static void TestMenus()
{
    ResetClasses();

    HOST_ITEM_REQUEST Item(HostList(DOCUMENT), SEE_MASK_INVOKEIDLIST);
    HOST_REQUEST Name(DOCUMENT, SEE_MASK_INVOKEIDLIST);
    HOST_REQUEST *const Requests[] = { &Item, &Name };

    for (UINT i = 0; i < _countof(Requests); i++)
    {
        Requests[i]->lpVerb = L"properties";
        Requests[i]->lpParameters = L"one two";
        Requests[i]->lpDirectory = L"C:\\programs";
        Requests[i]->Run();
        HOST_CHECK(HostInvokes == 1 && !HostStart.Count);
        CHECK_TEXT(HostInvokeVerb, L"properties");
        CHECK_TEXT(HostInvokeParameters, L"one two");
        CHECK_TEXT(HostInvokeDirectory, L"C:\\programs");
        Requests[i]->lpVerb = NULL;
        Requests[i]->Run();
        CHECK_TEXT(HostInvokeVerb, L"#0");

        HostInvokeResult = HRESULT_FROM_WIN32(ERROR_CANCELLED);
        Requests[i]->Run(ERROR_CANCELLED, SE_ERR_ACCESSDENIED);
        HostInvokeResult = E_ACCESSDENIED;
        Requests[i]->Run(ERROR_ACCESS_DENIED, SE_ERR_ACCESSDENIED);
        HostInvokeResult = S_OK;
    }
    /* A menu that has told the user does not say why it failed */
    HOST_ITEM_REQUEST Gone(HostList(L"C:\\data\\none.lntx"), SEE_MASK_INVOKEIDLIST);
    HostInvokeResult = HRESULT_FROM_WIN32(ERROR_CANCELLED);
    Gone.Run(ERROR_CANCELLED, SE_ERR_FNF);
    HostInvokeResult = S_OK;
    Name.lpFile = L"C:\\data\\none.lntx";
    Name.Run(ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    HOST_CHECK(!HostInvokes);
    Name.lpFile = L"a b.lntx";
    Name.lpDirectory = L"C:\\data";
    Name.Run();
    HOST_CHECK(HostInvokes == 1);

    /* A verb of any length */
    const CStringW Long = Repeat(L'v', 1000);
    Name.lpVerb = Long;
    Name.Run();
    CHECK_TEXT(HostInvokeVerb, Long);
}

/* A handler of the class can have the verb. If it fails, the command of the class is next */
static void TestHandlers()
{
    static const struct { PCWSTR Verb, Invoked; } Cases[] =
    {
        { NULL, L"#0" }, { L"first", L"#0" }, { L"SECOND", L"#1" }, { L"Second text", L"#1" }, { L"open", NULL },
    };

    ResetClasses();
    HostSet(L"HKCR\\lntfile\\shellex\\ContextMenuHandlers\\No class", L"", L"");
    HostSet(L"HKCR\\lntfile\\shellex\\ContextMenuHandlers\\" HANDLER_TEXT, L"", L"");
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(DOCUMENT);

        Request.lpVerb = Cases[i].Verb;
        Request.Run();
        HOST_CHECK(HostInvokes == (Cases[i].Invoked != NULL) && HostStart.Count == !Cases[i].Invoked);
        if (Cases[i].Invoked)
            CHECK_TEXT(HostInvokeVerb, Cases[i].Invoked);

        /* A caller that names the class gets only its commands */
        Request.fMask |= SEE_MASK_CLASSNAME;
        Request.lpClass = L"lntfile";
        if (!Cases[i].Verb || !Cases[i].Invoked)
            Request.Run();
        else
            Request.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
        HOST_CHECK(!HostInvokes);
    }

    HOST_REQUEST Request(DOCUMENT);
    HostInvokeResult = E_FAIL;
    Request.Run();
    HOST_CHECK(HostInvokes == 1 && HostStart.Count == 1);
    HostInvokeResult = HRESULT_FROM_WIN32(ERROR_CANCELLED);
    Request.Run(ERROR_CANCELLED, SE_ERR_ACCESSDENIED);
    HOST_CHECK(HostInvokes == 1 && !HostStart.Count);
}

/* A command object of the verb stands before its command line */
static void TestDelegates()
{
    ResetClasses();
    HostSet(L"HKCR\\lntfile\\shell\\open\\command", L"DelegateExecute", DELEGATE_TEXT);
    HostSet(L"HKCR\\Folder\\shell\\open\\command", L"DelegateExecute", DELEGATE_TEXT);
    HostSet(L"HKCR\\lntfile\\shell\\lost\\command", L"DelegateExecute", HOOK_TEXT);
    HostSet(L"HKCR\\lntfile\\shell\\wrong\\command", L"DelegateExecute", L"no class");
    HostSetVerb(L"lntfile", L"wrong", PROBE L" wrong");

    HOST_REQUEST File(DOCUMENT), Folder(L"C:\\data"), Class(DOCUMENT, SEE_MASK_CLASSNAME);
    HOST_ITEM_REQUEST Item(HostList(L"C:\\data"));
    HOST_REQUEST *const Requests[] = { &File, &Folder, &Class, &Item };

    Class.lpClass = L"lntfile";
    for (UINT i = 0; i < _countof(Requests); i++)
    {
        Requests[i]->lpParameters = L"one";
        Requests[i]->Run();
        HOST_CHECK(HostDelegates == 1 && !HostStart.Count);
        CHECK_TEXT(HostDelegateVerb, L"open");
        CHECK_TEXT(HostDelegateParameters, L"one");
    }
    HostDelegateResult = HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION);
    File.Run(ERROR_SHARING_VIOLATION, SE_ERR_SHARE);
    File.lpVerb = L"lost";
    File.Run((DWORD)REGDB_E_CLASSNOTREG, SE_ERR_ACCESSDENIED);
    File.lpVerb = L"wrong";
    File.Run();
    CHECK_LINE(L"\"" PROBE L"\" wrong");
}

int main(int Arguments, char **Values)
{
    static const HOST_TEST Tests[] =
    {
        { "paths", TestPaths }, { "objects", TestObjects }, { "names", TestObjectNames }, { "menus", TestMenus },
        { "menuprocess", TestMenuProcess },
        { "handlers", TestHandlers }, { "delegates", TestDelegates },
    };

    return HostRunTests(Tests, Arguments, Values);
}
