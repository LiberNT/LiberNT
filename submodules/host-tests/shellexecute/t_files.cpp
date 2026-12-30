/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests with the name of a program, document, folder or address, and the process that comes out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellexecuteworld.h"

#define DOCUMENT L"C:\\data\\a.lntx"
#define OTHER L"C:\\programs\\other.exe"
#define APP_PATH(Name) L"HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" Name
#define USER_APP_PATH(Name) L"HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" Name

/* The classes that every system has, and a type of the test */
static void ResetClasses()
{
    HostResetWorld();
    HostAdd(DOCUMENT);
    HostSet(L"HKCR\\.exe", L"", L"exefile");
    HostSetVerb(L"exefile", L"open", L"\"%1\" %*");
    HostSetVerb(L"exefile", L"runas", L"\"%1\" %*");
    HostSet(L"HKCR\\.scr", L"", L"scrfile");
    HostSetVerb(L"scrfile", L"open", L"\"%1\" /S");
    HostSet(L"HKCR\\.lntx", L"", L"lntfile");
    HostSetVerb(L"lntfile", L"open", PROBE L" [%1] [%2]");
    HostSetVerb(L"Folder", L"open", L"C:\\Windows\\explorer.exe \"%1\"");
    HostSetVerb(L"Folder", L"explore", L"C:\\Windows\\explorer.exe /e,\"%1\"");
}

/* A program is found next to the caller, in the search path or by its registration, and gets its parameters as they are */
static void TestPrograms()
{
    static const struct { PCWSTR File, Parameters, Directory, Line; } Cases[] =
    {
        { PROBE, NULL, NULL, L"\"" PROBE L"\" " },
        { PROBE, L"a  \"b c\" %Data%", NULL, L"\"" PROBE L"\" a  \"b c\" %Data%" },
        { L"\"" PROBE L"\"", L"a", NULL, L"\"" PROBE L"\" a" },
        { L"C:/programs/probe.exe", L"a", NULL, L"\"" PROBE L"\" a" },
        { L"C:\\programs\\probe", L"a", NULL, L"\"" PROBE L"\" a" },
        { L"probe.exe", L"a", L"C:\\programs", L"\"" PROBE L"\" a" },
        { L"probe", L"a", L"C:\\programs", L"\"" PROBE L"\" a" },
        { L".\\probe.exe", L"a", L"C:\\programs", L"\"" PROBE L"\" a" },
        { L"..\\programs\\probe.exe", L"a", L"C:\\data", L"\"" PROBE L"\" a" },
        { L"cmd.exe", L"a", NULL, L"\"C:\\Windows\\System32\\cmd.exe\" a" },
        { L"cmd", L"a", NULL, L"\"C:\\Windows\\System32\\cmd.exe\" a" },
        { L"lntapp.exe", L"a", NULL, L"\"" PROBE L"\" a" },
        { L"lntapp", L"a", NULL, L"\"" PROBE L"\" a" },
        { L"\"lntapp\"", L"a", NULL, L"\"" PROBE L"\" a" },
        { L"C:\\programs\\saver.scr", NULL, NULL, L"\"C:\\programs\\saver.scr\" /S" },
    };

    ResetClasses();
    HostAdd(L"C:\\programs\\saver.scr");
    HostSet(APP_PATH(L"lntapp.exe"), L"", PROBE);
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(Cases[i].File);

        Request.lpParameters = Cases[i].Parameters;
        Request.lpDirectory = Cases[i].Directory;
        Request.Run();
        CHECK_LINE(Cases[i].Line);
        if (HostStart.HasProgram)
            HOST_CHECK(PathFileExistsW(HostStart.Program));
    }
}

static void TestMissing()
{
    static const struct { PCWSTR File; DWORD Error; UINT Instance; } Cases[] =
    {
        { L"C:\\programs\\none.exe", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"none.exe", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"none", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"sub\\lntapp.exe", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"lntgone.exe", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { PROBE L" a", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"\"" PROBE L"\" a", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"\"" PROBE, ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"C:\\data\\none.lntx", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"C:\\programs\\none\\a.exe", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"C:\\data\\*.lntx", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"file:///C:/data/none.lntx", ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
    };
    static const int Lengths[] = { 250, 255, 256, 259, 260, 261, 1000, 5000 };

    ResetClasses();
    HostSet(APP_PATH(L"lntapp.exe"), L"", PROBE);
    HostSet(APP_PATH(L"lntgone.exe"), L"", L"C:\\programs\\gone.exe");
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(Cases[i].File);

        Request.Run(Cases[i].Error, Cases[i].Instance);
        HOST_CHECK(!HostStart.Count);
    }

    /* Names of any length, with and without an extension or a folder */
    for (UINT i = 0; i < _countof(Lengths); i++)
    {
        const CStringW Name = Repeat(L'n', Lengths[i]);
        const CStringW Names[] = { Name, Name + L".exe", Name + L".lntx", L"C:\\data\\" + Name, L"C:\\data\\" + Name + L".exe",
                                   L"\"" + Name + L"\"", Name + L"\\" + Name, L"file:///C:/" + Name };

        for (UINT k = 0; k < _countof(Names); k++)
        {
            HOST_REQUEST Request(Names[k]);

            Request.Run(ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
        }
    }
}

/* The errors of the start, and what instance each of them is */
static void TestErrors()
{
    static const struct { DWORD Error; UINT Instance; } Cases[] =
    {
        { ERROR_FILE_NOT_FOUND, 2 }, { ERROR_PATH_NOT_FOUND, 3 }, { ERROR_ACCESS_DENIED, 5 }, { ERROR_NOT_ENOUGH_MEMORY, 8 },
        { ERROR_OUTOFMEMORY, 8 }, { ERROR_BAD_EXE_FORMAT, 5 }, { ERROR_EXE_MACHINE_TYPE_MISMATCH, 5 }, { ERROR_SHARING_VIOLATION, 26 },
        { ERROR_BAD_PATHNAME, 3 }, { ERROR_BAD_NETPATH, 3 }, { ERROR_OLD_WIN_VERSION, 10 }, { ERROR_APP_WRONG_OS, 12 },
        { ERROR_SINGLE_INSTANCE_APP, 16 }, { ERROR_RMODE_APP, 15 }, { ERROR_INVALID_DLL, 20 }, { ERROR_DDE_FAIL, 29 },
        { ERROR_DLL_NOT_FOUND, 32 }, { ERROR_CANCELLED, 5 }, { ERROR_ELEVATION_REQUIRED, 5 },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(PROBE, SEE_MASK_NOCLOSEPROCESS);

        ResetClasses();
        HostResetStart();
        HostStartError = Cases[i].Error;
        HostLastError = 0;
        HOST_CHECK(!ShellExecuteExW(&Request));
        HOST_CHECK_MSG(GetLastError() == Cases[i].Error && (UINT)(UINT_PTR)Request.hInstApp == Cases[i].Instance,
                       "error %u became %u and instance %u", Cases[i].Error, GetLastError(), (UINT)(UINT_PTR)Request.hInstApp);
        HOST_CHECK(!Request.hProcess && !HostMessages);
        HostStartError = 0;
    }
}

static void TestDocuments()
{
    static const struct { PCWSTR File, Verb, Line; DWORD Error; UINT Instance; } Cases[] =
    {
        { DOCUMENT, NULL, L"\"" PROBE L"\" [" DOCUMENT L"] [one]" },
        { L"a.lntx", NULL, L"\"" PROBE L"\" [" DOCUMENT L"] [one]" },
        { L"A.LNTX", L"open", L"\"" PROBE L"\" [C:\\data\\A.LNTX] [one]" },
        { L"file:///C:/data/a.lntx", NULL, L"\"" PROBE L"\" [" DOCUMENT L"] [one]" },
        { DOCUMENT, L"print", NULL, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC },
        { PROBE, L"print", NULL, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC },
        { L"C:\\data\\a.txt", NULL, NULL, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC },
        { L"C:\\data\\a.txt", L"open", NULL, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC },
    };

    ResetClasses();
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(Cases[i].File);

        Request.lpVerb = Cases[i].Verb;
        Request.lpParameters = L"one two";
        Request.lpDirectory = L"C:\\data";
        Request.Run(Cases[i].Error, Cases[i].Error ? Cases[i].Instance : 42);
        HOST_CHECK(HostStart.Count == !Cases[i].Error);
        if (!Cases[i].Error)
            CHECK_TEXT(HostStart.CommandLine, Cases[i].Line);
    }

    /* The program that the user chose comes before the class of the extension */
    HostSet(L"HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.lntx\\UserChoice", L"ProgId", L"lntchosen");
    HostSetVerb(L"lntchosen", L"open", PROBE L" chosen");
    HOST_REQUEST Request(DOCUMENT);
    Request.Run();
    CHECK_LINE(L"\"" PROBE L"\" chosen");
}

/* A folder opens with the command of the folders. A name that is empty stands for the working directory, no name for the documents */
static void TestFolders()
{
    static const struct { PCWSTR File, Verb, Directory, Line; } Cases[] =
    {
        { L"C:\\data", NULL, NULL, L"\"C:\\data\"" },
        { L"C:\\data\\", NULL, NULL, L"\"C:\\data\\\"" },
        { L"C:\\data", L"explore", NULL, L"/e,\"C:\\data\"" },
        { L"C:", NULL, NULL, L"\"C:\\\"" },
        { L"C:\\", L"open", NULL, L"\"C:\\\"" },
        { L"data", NULL, L"C:\\", L"\"C:\\data\"" },
        { L"", NULL, L"C:\\programs", L"\"C:\\programs\"" },
        { L".", NULL, L"C:\\programs", L"\"C:\\programs\"" },
        { NULL, NULL, L"C:\\programs", L"\"C:\\programs\"" },
        { NULL, NULL, NULL, L"\"C:\\data\"" },
        { L"C:\\programs\\folder.exe", NULL, NULL, L"\"C:\\programs\\folder.exe\"" },
    };

    ResetClasses();
    HostAdd(L"C:\\programs\\folder.exe", FILE_ATTRIBUTE_DIRECTORY);
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(Cases[i].File);

        Request.lpVerb = Cases[i].Verb;
        Request.lpDirectory = Cases[i].Directory;
        Request.Run();
        CHECK_LINE(L"\"C:\\Windows\\explorer.exe\" " + CStringW(Cases[i].Line));
    }

    HOST_REQUEST Missing(L"C:\\data");
    Missing.lpVerb = L"print";
    Missing.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);

    /* Without any registration the desktop program opens folders */
    HostEntryCount = 0;
    Missing.lpVerb = NULL;
    Missing.Run();
    CHECK_LINE(L"\"C:\\Windows\\explorer.exe\" \"C:\\data\"");
}

/* A working directory that is not there gives way to its drive, or to the one of the system */
static void TestDirectories()
{
    static const struct { PCWSTR Directory; ULONG Mask; PCWSTR Used; } Cases[] =
    {
        { NULL, 0, L"C:\\current" },
        { L"C:\\data", 0, L"C:\\data" },
        { L"C:\\data\\none", 0, L"C:\\" },
        { L"Q:\\none", 0, L"C:\\Windows" },
        { L"none", 0, L"C:\\current" },
        { L"..\\data", 0, L"C:\\data" },
        { L"%Data%", 0, L"C:\\current" },
        { L"%Data%", SEE_MASK_DOENVSUBST, L"C:\\data" },
        { PROBE, 0, L"C:\\" },
    };

    ResetClasses();
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(PROBE, Cases[i].Mask);

        Request.lpDirectory = Cases[i].Directory;
        Request.Run();
        CHECK_TEXT(HostStart.Directory, Cases[i].Used);
    }

    /* The name of the file changes with the same flag, the parameters never do */
    HOST_REQUEST Request(L"%Data%\\a.lntx", SEE_MASK_DOENVSUBST);
    Request.lpParameters = L"%Data%";
    Request.Run();
    CHECK_LINE(L"\"" PROBE L"\" [" DOCUMENT L"] [%Data%]");
    Request.fMask = SEE_MASK_FLAG_NO_UI;
    Request.Run(ERROR_FILE_NOT_FOUND, SE_ERR_FNF);

    /* A directory of any length is dropped, not cut */
    const CStringW Long = L"C:\\" + Repeat(L'd', 3000);
    HOST_REQUEST Program(PROBE);
    Program.lpDirectory = Long;
    Program.Run();
    CHECK_TEXT(HostStart.Directory, L"C:\\");
}

/* What a process is told besides its command line */
static void TestStartInformation()
{
    ResetClasses();

    HOST_REQUEST Request(PROBE);
    Request.nShow = SW_SHOWMINNOACTIVE;
    Request.Run();
    HOST_CHECK(HostStart.Show == SW_SHOWMINNOACTIVE && (HostStart.StartFlags & STARTF_USESHOWWINDOW));
    HOST_CHECK(HostStart.Flags == (CREATE_NEW_CONSOLE | CREATE_UNICODE_ENVIRONMENT));
    HOST_CHECK(!HostOpenHandles && !Request.hProcess && !HostWaits);

    Request.fMask |= SEE_MASK_NO_CONSOLE | SEE_MASK_FLAG_SEPVDM | SEE_MASK_HOTKEY | SEE_MASK_WAITFORINPUTIDLE | SEE_MASK_NOCLOSEPROCESS;
    Request.dwHotKey = 0x241;
    Request.Run();
    HOST_CHECK(HostStart.Flags == (CREATE_SEPARATE_WOW_VDM | CREATE_UNICODE_ENVIRONMENT));
    HOST_CHECK((HostStart.StartFlags & STARTF_USEHOTKEY) && HostStart.Input == UlongToHandle(0x241) && HostWaits == 1);
    HOST_CHECK(Request.hProcess == (HANDLE)0x100 && HostOpenHandles == 1);
    HostOpenHandles = 0;

    /* The monitor of the caller, one that it names, and an icon, which comes first */
    Request.fMask = SEE_MASK_FLAG_NO_UI;
    Request.hwnd = (HWND)0x77;
    Request.Run();
    HOST_CHECK(HostStart.Output == (HANDLE)0x500 && (HostStart.StartFlags & STARTF_SHELLPRIVATE));
    Request.fMask |= SEE_MASK_HMONITOR;
    Request.hMonitor = (HANDLE)0x600;
    Request.Run();
    HOST_CHECK(HostStart.Output == (HANDLE)0x600);
    Request.fMask |= SEE_MASK_ICON;
    Request.hIcon = (HANDLE)0x700;
    Request.Run();
    HOST_CHECK(HostStart.Output == (HANDLE)0x700);

    /* The user can have all programs start with a large window */
    HOST_REQUEST Large(PROBE);
    HostMaximize = TRUE;
    Large.Run();
    HOST_CHECK(HostStart.Show == SW_SHOWMAXIMIZED);
    Large.nShow = SW_HIDE;
    Large.Run();
    HOST_CHECK(HostStart.Show == SW_HIDE);
}

/* The folders that a program registers come first in its search path, however it was found */
static void TestSearchPath()
{
    ResetClasses();
    HostSet(APP_PATH(L"probe.exe"), L"Path", L"C:\\first;C:\\second");

    HOST_REQUEST Request(PROBE);
    Request.Run();
    CHECK_TEXT(HostStart.SearchPath, L"C:\\first;C:\\second;C:\\old");
    Request.lpFile = DOCUMENT;
    Request.Run();
    CHECK_TEXT(HostStart.SearchPath, L"C:\\first;C:\\second;C:\\old");
    HostNoSearchPath = TRUE;
    Request.Run();
    CHECK_TEXT(HostStart.SearchPath, L"C:\\first;C:\\second");
}

/* An address starts a program only if its scheme says so */
static void TestAddresses()
{
    static const struct { PCWSTR File, Line; } Cases[] =
    {
        { L"lnthttp://example.org/a b.exe?c=%20", L"\"" PROBE L"\" <lnthttp://example.org/a b.exe?c=%20>" },
        { L"lntchoice:page", L"\"" PROBE L"\" chosen" },
        { L"lntplain:page", NULL },
        { L"lntnone:page", NULL },
        { L"www.example.org", L"\"" PROBE L"\" <http://www.example.org>" },
    };

    ResetClasses();
    HostSet(L"HKCR\\lnthttp", L"URL Protocol", L"");
    HostSetVerb(L"lnthttp", L"open", PROBE L" <%1>");
    HostSet(L"HKCR\\http", L"URL Protocol", L"");
    HostSetVerb(L"http", L"open", PROBE L" <%1>");
    HostSetVerb(L"lntplain", L"open", PROBE L" <%1>");
    HostSet(L"HKCR\\lntchoice", L"URL Protocol", L"");
    HostSetVerb(L"lntchoice", L"open", PROBE L" <%1>");
    HostSet(L"HKCU\\Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\lntchoice\\UserChoice", L"ProgId", L"lntchosen");
    HostSetVerb(L"lntchosen", L"open", PROBE L" chosen");
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(Cases[i].File);

        Request.Run(Cases[i].Line ? ERROR_SUCCESS : ERROR_NO_ASSOCIATION, Cases[i].Line ? 42 : SE_ERR_NOASSOC);
        if (Cases[i].Line)
            CHECK_LINE(Cases[i].Line);
    }

    /* A long one gets there whole */
    const CStringW Long = L"www." + Repeat(L'w', 2000);
    HOST_REQUEST Request(Long);
    Request.Run();
    CHECK_LINE(L"\"" PROBE L"\" <http://" + Long + L">");
}

/* Another account: asked for once, or again while the user cannot log on */
static void TestAccounts()
{
    ResetClasses();

    HOST_REQUEST Request(PROBE);
    Request.lpVerb = L"runas";
    HostElevated = TRUE;
    Request.Run();
    HOST_CHECK(!HostDialogs);
    CHECK_LINE(L"\"" PROBE L"\" ");

    HostElevated = FALSE;
    HostDialogAnswer = IDOK;
    Request.Run();
    HOST_CHECK(HostDialogs == 1 && HostStart.Count == 1 && HostStart.User.IsEmpty());

    HostDialogOther = TRUE;
    HostDialogName = L"DOMAIN\\somebody";
    Request.Run();
    HOST_CHECK(HostStart.Count == 1 && HostStart.LogonFlags == LOGON_WITH_PROFILE);
    CHECK_TEXT(HostStart.User, L"somebody");
    CHECK_TEXT(HostStart.Domain, L"DOMAIN");
    HostDialogName = L"somebody";
    Request.Run();
    CHECK_TEXT(HostStart.User, L"somebody");
    CHECK_TEXT(HostStart.Domain, L"");

    HostDialogAnswer = IDCANCEL;
    Request.Run(ERROR_CANCELLED, SE_ERR_ACCESSDENIED);
    HOST_CHECK(!HostStart.Count);
}

/* A failure is shown once, unless the caller does not want that. Then only the instance has the reason */
static void TestReports()
{
    ResetClasses();

    HOST_REQUEST Request(L"C:\\data\\none.lntx");
    Request.Run(ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    HOST_CHECK(!HostMessages);
    Request.fMask = 0;
    Request.Run(ERROR_CANCELLED, SE_ERR_FNF);
    HOST_CHECK(HostMessages == 1);

    /* A file without a program: the user may choose one */
    Request.lpFile = L"C:\\data\\a.txt";
    Request.Run(ERROR_CANCELLED, SE_ERR_NOASSOC);
    HOST_CHECK(HostChoices == 1 && HostMessages == 1);
    CHECK_TEXT(HostChosenFile, L"C:\\data\\a.txt");
    CHECK_TEXT(HostMessage, L"No program.");
    HostChoiceResult = S_OK;
    Request.Run();
    HOST_CHECK(HostChoices == 1 && !HostMessages);
    Request.lpVerb = L"print";
    Request.Run(ERROR_CANCELLED, SE_ERR_NOASSOC);
    HOST_CHECK(!HostChoices && HostMessages == 1);

    HOST_REQUEST Cancelled(PROBE);
    Cancelled.fMask = 0;
    Cancelled.lpVerb = L"runas";
    Cancelled.Run(ERROR_CANCELLED, SE_ERR_ACCESSDENIED);
    HOST_CHECK(!HostMessages);
}

/* A hook can take a request over, with any result */
static void TestHooks()
{
    static const struct { UINT Instance; DWORD Error; UINT Result; } Cases[] =
    {
        { 42, 0, 42 }, { 33, 0, 33 }, { 100, 0, 100 }, { 0, 0, 42 }, { SE_ERR_FNF, ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { SE_ERR_NOASSOC, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC }, { SE_ERR_SHARE, ERROR_SHARING_VIOLATION, SE_ERR_SHARE },
        { SE_ERR_ACCESSDENIED, ERROR_ACCESS_DENIED, SE_ERR_ACCESSDENIED }, { SE_ERR_DDEBUSY, ERROR_DDE_FAIL, SE_ERR_DDETIMEOUT + 1 },
    };

    ResetClasses();
    HostSet(L"HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ShellExecuteHooks", L"{none}", L"");
    HostSet(L"HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ShellExecuteHooks", HOOK_TEXT, L"");
    HOST_REQUEST Request(PROBE);

    Request.Run();
    HOST_CHECK(!HostHooks && HostStart.Count == 1);
    HostHooksAllowed = TRUE;
    Request.Run();
    HOST_CHECK(HostHooks == 1 && HostStart.Count == 1);
    HostHookResult = S_OK;
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HostHookInstance = (HINSTANCE)(UINT_PTR)Cases[i].Instance;
        Request.Run(Cases[i].Error, Cases[i].Result);
        HOST_CHECK(HostHooks == 1 && !HostStart.Count);
    }
    Request.fMask |= SEE_MASK_NO_HOOKS;
    Request.Run();
    HOST_CHECK(!HostHooks && HostStart.Count == 1);
}

/* What a user registered comes first, value by value, but no elevated program trusts it */
static void TestUserPrograms()
{
    static const struct { PCWSTR Name, User, Machine, Started, Elevated; } Cases[] =
    {
        { L"lntone", OTHER, NULL, OTHER, NULL },
        { L"lntone", NULL, PROBE, PROBE, PROBE },
        { L"lntone", OTHER, PROBE, OTHER, PROBE },
        { L"LNTONE.EXE", OTHER, PROBE, OTHER, PROBE },
        { L"lntone", L"\"" OTHER L"\"", PROBE, OTHER, PROBE },
        { L"lntone", L"C:\\programs\\gone.exe", PROBE, NULL, PROBE },
        { L"lntone", PROBE, L"C:\\programs\\gone.exe", PROBE, NULL },
        { L"C:\\data\\lntone.exe", OTHER, PROBE, NULL, NULL },
    };

    for (UINT i = 0; i < 2 * _countof(Cases); i++)
    {
        const BOOL Elevated = i % 2;
        PCWSTR Started = Elevated ? Cases[i / 2].Elevated : Cases[i / 2].Started;
        HOST_REQUEST Request(Cases[i / 2].Name);

        ResetClasses();
        HostAdd(OTHER);
        HostElevated = Elevated;
        if (Cases[i / 2].User)
            HostSet(USER_APP_PATH(L"lntone.exe"), L"", Cases[i / 2].User);
        if (Cases[i / 2].Machine)
            HostSet(APP_PATH(L"lntone.exe"), L"", Cases[i / 2].Machine);
        Request.Run(Started ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND, Started ? 42 : SE_ERR_FNF);
        if (Started)
            CHECK_LINE(L"\"" + CStringW(Started) + L"\" ");
    }

    /* A key of the user without the value does not hide that of the machine */
    ResetClasses();
    HostSet(USER_APP_PATH(L"lntone.exe"), L"Path", L"C:\\user");
    HostSet(APP_PATH(L"lntone.exe"), L"", PROBE);
    HOST_REQUEST Request(L"lntone");
    Request.Run();
    CHECK_LINE(L"\"" PROBE L"\" ");
}

/* A name without extension means a program, whatever else is registered */
static void TestRegisteredNames()
{
    static const struct { PCWSTR Name; BOOL Found; } Cases[] =
    {
        { L"lntplain", FALSE }, { L"lntplain.exe", FALSE }, { L"lntother.dat", TRUE }, { L"lntother", FALSE }, { L"lntother.dat.exe", FALSE },
    };

    for (UINT i = 0; i < 2 * _countof(Cases); i++)
    {
        const BOOL Found = Cases[i / 2].Found;
        HOST_REQUEST Request(Cases[i / 2].Name);

        ResetClasses();
        HostSet(i % 2 ? USER_APP_PATH(L"lntplain") : APP_PATH(L"lntplain"), L"", PROBE);
        HostSet(i % 2 ? USER_APP_PATH(L"lntother.dat") : APP_PATH(L"lntother.dat"), L"", PROBE);
        Request.Run(Found ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND, Found ? 42 : SE_ERR_FNF);
    }
}

static void TestUserSearchPath()
{
    /* A program without folders gets the environment as it is */
    static const struct { PCWSTR User, Machine, Path, Elevated; } Cases[] =
    {
        { L"C:\\user", NULL, L"C:\\user;C:\\old", L"" },
        { NULL, L"C:\\all", L"C:\\all;C:\\old", L"C:\\all;C:\\old" },
        { L"C:\\user", L"C:\\all", L"C:\\user;C:\\old", L"C:\\all;C:\\old" },
    };

    for (UINT i = 0; i < 2 * _countof(Cases); i++)
    {
        const BOOL Elevated = i % 2;
        HOST_REQUEST Request(PROBE);

        ResetClasses();
        HostElevated = Elevated;
        HostSet(USER_APP_PATH(L"probe.exe"), L"", OTHER);
        if (Cases[i / 2].User)
            HostSet(USER_APP_PATH(L"probe.exe"), L"Path", Cases[i / 2].User);
        if (Cases[i / 2].Machine)
            HostSet(APP_PATH(L"probe.exe"), L"Path", Cases[i / 2].Machine);
        Request.Run();
        CHECK_TEXT(HostStart.SearchPath, Elevated ? Cases[i / 2].Elevated : Cases[i / 2].Path);
    }
}

int main(int Arguments, char **Values)
{
    static const HOST_TEST Tests[] =
    {
        { "programs", TestPrograms }, { "missing", TestMissing }, { "errors", TestErrors }, { "documents", TestDocuments },
        { "folders", TestFolders }, { "directories", TestDirectories }, { "start", TestStartInformation }, { "path", TestSearchPath },
        { "addresses", TestAddresses }, { "accounts", TestAccounts }, { "reports", TestReports }, { "hooks", TestHooks },
        { "user_programs", TestUserPrograms }, { "registered_names", TestRegisteredNames }, { "user_path", TestUserSearchPath },
    };

    return HostRunTests(Tests, Arguments, Values);
}
