/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the exports, protocol handlers and association dialogs of url.dll
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include <apitest.h>
#include <winuser.h>
#include <mapi.h>
#include <strsafe.h>
#include <ndk/rtlfuncs.h>
#include <pseh/pseh2.h>

typedef void (WINAPI *PROTOCOL_HANDLER)(HWND, HINSTANCE, PSTR, INT);
typedef HRESULT (WINAPI *ASSOCIATION_DIALOG_A)(HWND, DWORD, PCSTR, PCSTR, PSTR, UINT);
typedef HRESULT (WINAPI *ASSOCIATION_DIALOG_W)(HWND, DWORD, PCWSTR, PCWSTR, PWSTR, UINT);

#define TEST_WINDOW ((HWND)(ULONG_PTR)0x12344)

static struct
{
    UINT Calls;
    HWND Window;
    BOOL HasOperation, HasParameters;
    CHAR File[1024], Parameters[1024], Directory[MAX_PATH];
    INT Show;
} s_Execute;

static struct
{
    UINT Calls;
    LHANDLE Session;
    ULONG_PTR Window;
    FLAGS Flags;
    ULONG Recipients, Files, Class;
    BOOL HasSubject, HasText, HasAddress;
    CHAR Name[1024];
} s_Mail;

static FARPROC (WINAPI *s_GetProcAddress)(HMODULE, PCSTR);

static HINSTANCE WINAPI HookShellExecuteA(HWND Window, PCSTR Operation, PCSTR File, PCSTR Parameters, PCSTR Directory, INT Show)
{
    s_Execute.Calls++;
    s_Execute.Window = Window;
    s_Execute.HasOperation = Operation != NULL;
    s_Execute.HasParameters = Parameters != NULL;
    StringCchCopyA(s_Execute.File, _countof(s_Execute.File), File ? File : "(null)");
    StringCchCopyA(s_Execute.Parameters, _countof(s_Execute.Parameters), Parameters ? Parameters : "(null)");
    StringCchCopyA(s_Execute.Directory, _countof(s_Execute.Directory), Directory ? Directory : "(null)");
    s_Execute.Show = Show;
    return (HINSTANCE)(ULONG_PTR)42;
}

static ULONG WINAPI HookMAPISendMail(LHANDLE Session, ULONG_PTR Window, lpMapiMessage Message, FLAGS Flags, ULONG Reserved)
{
    s_Mail.Calls++;
    s_Mail.Session = Session;
    s_Mail.Window = Window;
    s_Mail.Flags = Flags;
    s_Mail.Recipients = Message->nRecipCount;
    s_Mail.Files = Message->nFileCount;
    s_Mail.HasSubject = Message->lpszSubject != NULL;
    s_Mail.HasText = Message->lpszNoteText != NULL;
    if (Message->nRecipCount)
    {
        s_Mail.Class = Message->lpRecips->ulRecipClass;
        s_Mail.HasAddress = Message->lpRecips->lpszAddress != NULL;
        StringCchCopyA(s_Mail.Name, _countof(s_Mail.Name), Message->lpRecips->lpszName);
    }
    return SUCCESS_SUCCESS;
}

static FARPROC WINAPI HookGetProcAddress(HMODULE Module, PCSTR Name)
{
    if (HIWORD((ULONG_PTR)Name) && !strcmp(Name, "MAPISendMail"))
        return (FARPROC)HookMAPISendMail;
    return s_GetProcAddress(Module, Name);
}

static PVOID ReplaceImport(HMODULE Module, PCSTR Name, PVOID Function)
{
    PIMAGE_IMPORT_DESCRIPTOR Import;
    PIMAGE_THUNK_DATA Names, Functions;
    PIMAGE_IMPORT_BY_NAME ByName;
    PBYTE Base = (PBYTE)Module;
    PVOID Original;
    DWORD Protect;
    ULONG Size;

    Import = RtlImageDirectoryEntryToData(Base, TRUE, IMAGE_DIRECTORY_ENTRY_IMPORT, &Size);
    for (; Import && Import->Name; Import++)
    {
        Names = (PIMAGE_THUNK_DATA)(Base + Import->OriginalFirstThunk);
        Functions = (PIMAGE_THUNK_DATA)(Base + Import->FirstThunk);
        for (; Names->u1.AddressOfData; Names++, Functions++)
        {
            if (IMAGE_SNAP_BY_ORDINAL(Names->u1.Ordinal))
                continue;
            ByName = (PIMAGE_IMPORT_BY_NAME)(Base + Names->u1.AddressOfData);
            if (strcmp((PCSTR)ByName->Name, Name))
                continue;
            if (!VirtualProtect(Functions, sizeof(*Functions), PAGE_READWRITE, &Protect))
                return NULL;
            Original = (PVOID)Functions->u1.Function;
            Functions->u1.Function = (ULONG_PTR)Function;
            VirtualProtect(Functions, sizeof(*Functions), Protect, &Protect);
            return Original;
        }
    }
    return NULL;
}

static void Test_Exports(HMODULE Module)
{
    static const struct
    {
        PCSTR Name;
        WORD Ordinal;
    } Exports[] =
    {
        { "AddMIMEFileTypesPS", 102 },
        { "AutodialHookCallback", 103 },
        { "FileProtocolHandler", 104 },
        { "FileProtocolHandlerA", 105 },
        { "InetIsOffline", 106 },
        { "MIMEAssociationDialogA", 107 },
        { "MIMEAssociationDialogW", 108 },
        { "MailToProtocolHandler", 109 },
        { "MailToProtocolHandlerA", 110 },
        { "OpenURL", 111 },
        { "OpenURLA", 112 },
        { "TelnetProtocolHandler", 113 },
        { "TelnetProtocolHandlerA", 114 },
        { "TranslateURLA", 115 },
        { "TranslateURLW", 116 },
        { "URLAssociationDialogA", 117 },
        { "URLAssociationDialogW", 118 },
    };
    static const PCSTR Missing[] =
    {
        "DummyEntryPoint", "DummyEntryPointA", "NewsProtocolHandler", "NewsProtocolHandlerA"
    };
    FARPROC Function;
    UINT i;

    for (i = 0; i < _countof(Exports); i++)
    {
        Function = GetProcAddress(Module, Exports[i].Name);
        ok(Function != NULL, "%s is missing\n", Exports[i].Name);
        ok(Function == GetProcAddress(Module, MAKEINTRESOURCEA(Exports[i].Ordinal)),
           "%s does not have the ordinal %u\n", Exports[i].Name, Exports[i].Ordinal);
    }
    for (i = 0; i < _countof(Missing); i++)
        ok(!GetProcAddress(Module, Missing[i]), "%s is exported\n", Missing[i]);
}

static BOOL CallHandler(HMODULE Module, PCSTR Name, PSTR Url, INT Show)
{
    PROTOCOL_HANDLER Handler = (PROTOCOL_HANDLER)GetProcAddress(Module, Name);
    NTSTATUS Status = STATUS_SUCCESS;

    ZeroMemory(&s_Execute, sizeof(s_Execute));
    ZeroMemory(&s_Mail, sizeof(s_Mail));
    if (!Handler)
    {
        ok(FALSE, "%s is missing\n", Name);
        return FALSE;
    }

    _SEH2_TRY
    {
        Handler(TEST_WINDOW, NULL, Url, Show);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Status == STATUS_SUCCESS, "%s(%s) raised 0x%08lx\n", Name, Url ? Url : "NULL", Status);
    return Status == STATUS_SUCCESS;
}

static void Test_OpenHandler(HMODULE Module, PCSTR Name, BOOL ConvertPath)
{
    static const struct
    {
        PCSTR Url, Path;
        INT Show;
    } Tests[] =
    {
        { "x-urltest:page?a=1&b=%20c", NULL, SW_SHOWNORMAL },
        { "http://www.example.test/", NULL, SW_SHOWMAXIMIZED },
        { "www.example.test", NULL, SW_HIDE },
        { "file:///C:/folder/a%20file.txt", "C:\\folder\\a file.txt", SW_SHOWNORMAL },
        { "file://server/share/file.txt", "\\\\server\\share\\file.txt", SW_SHOWNORMAL },
        { "C:\\folder\\file.url", NULL, SW_SHOWNORMAL },
        { "", NULL, SW_SHOWNORMAL },
    };
    CHAR Url[128];
    PCSTR File;
    UINT i;

    for (i = 0; i < _countof(Tests); i++)
    {
        File = ConvertPath && Tests[i].Path ? Tests[i].Path : Tests[i].Url;
        StringCchCopyA(Url, _countof(Url), Tests[i].Url);
        if (!CallHandler(Module, Name, Url, Tests[i].Show))
            continue;
        ok(s_Execute.Calls == 1, "%s(%s): %u calls\n", Name, Tests[i].Url, s_Execute.Calls);
        ok(!strcmp(s_Execute.File, File), "%s(%s): file '%s'\n", Name, Tests[i].Url, s_Execute.File);
        ok(!s_Execute.HasParameters, "%s(%s): parameters '%s'\n", Name, Tests[i].Url, s_Execute.Parameters);
        ok(s_Execute.Window == TEST_WINDOW, "%s(%s): window %p\n", Name, Tests[i].Url, s_Execute.Window);
        ok(s_Execute.Show == Tests[i].Show, "%s(%s): show %d\n", Name, Tests[i].Url, s_Execute.Show);
    }
}

static void Test_Telnet(HMODULE Module, PCSTR Url, PCSTR Parameters)
{
    CHAR Buffer[256], Directory[MAX_PATH];

    StringCchCopyA(Buffer, _countof(Buffer), Url);
    if (!CallHandler(Module, "TelnetProtocolHandler", Buffer, SW_HIDE))
        return;
    GetSystemWindowsDirectoryA(Directory, _countof(Directory));
    ok(s_Execute.Calls == 1, "%s: %u calls\n", Url, s_Execute.Calls);
    ok(!lstrcmpiA(s_Execute.File, "telnet.exe"), "%s: file '%s'\n", Url, s_Execute.File);
    ok(!strcmp(s_Execute.Parameters, Parameters), "%s: parameters '%s', expected '%s'\n", Url, s_Execute.Parameters, Parameters);
    ok(!lstrcmpiA(s_Execute.Directory, Directory), "%s: directory '%s'\n", Url, s_Execute.Directory);
    ok(s_Execute.Window == TEST_WINDOW, "%s: window %p\n", Url, s_Execute.Window);
    ok(s_Execute.Show == SW_SHOW, "%s: show %d\n", Url, s_Execute.Show);
}

static void Test_TelnetProtocolHandler(HMODULE Module)
{
    static const PCSTR Tests[][2] =
    {
        { "telnet:host", "host" },
        { "telnet://host", "host" },
        { "telnet://host/", "host" },
        { "telnet://host///", "host" },
        { "telnet:\\\\host\\x", "host\\x" },
        { "TELNET://HOST/", "HOST" },
        { "rlogin://host", "host" },
        { "tn3270://host", "host" },
        { "telnet://host:2323/", "host 2323" },
        { "telnet:host:2323", "host 2323" },
        { "telnet:host:1:2", "host 1:2" },
        { "telnet://user:password@host:24/", "host 24" },
        { "telnet:user@host", "host" },
        { "telnet:a@b@c", "b@c" },
        { "telnet:host@", "" },
        { "telnet:", "" },
        { "telnet://", "" },
        { "", "" },
        { "host", "host" },
        { "host:23", "host 23" },
        { "http://host/", "http //host" },
        { " telnet:host", " telnet host" },
        { "telnet://host/a/b?c#d", "host/a/b?c#d" },
        { "telnet://host&calc", "host&calc" },
        { "telnet://host%20-f%22", "host%20-f%22" },
        { "telnet:\"host\"", "host" },
        { "telnet://host\" -x \"y", "host -x y" },
        { "telnet:-l user host", "-l user host" },
        { "telnet:-f file", "" },
        { "telnet:-F file", "" },
        { "telnet:-ffile host", " host" },
        { "telnet:-fC:\\folder\\file host", " host" },
        { "telnet://-f/file", "" },
        { "telnet:host -f", "host " },
        { "telnet:host -f file", "host " },
        { "telnet:host -ffile", "host " },
        { "telnet:host\t-f file", "host\t" },
        { "telnet:host \"-f\" file", "host " },
        { "telnet:-\"f file", "" },
        { "telnet:user@-f file", "" },
        { "telnet:a -f b c -f d", "a  c " },
        { "telnet:a -fb -fc d", "a   d" },
        { "telnet:host-f", "host-f" },
        { "telnet:- f", "- f" },
    };
    static const PCSTR LiberNTTests[][2] =
    {
        { "telnet:-d file", "" },
        { "telnet:-dC:\\folder\\file host", " host" },
        { "telnet:host \"-d\" file", "host " },
        { "telnet:--dumpfile=file host", " host" },
        { "telnet:user@--dumpfile=file host", " host" },
        { "telnet:host:-d file", "host " },
        { "telnet:-d:file host", " host" },
    };
    UINT i;

    for (i = 0; i < _countof(Tests); i++)
        Test_Telnet(Module, Tests[i][0], Tests[i][1]);

    if (!is_reactos())
    {
        skip("The telnet client of Windows has other options\n");
        return;
    }
    for (i = 0; i < _countof(LiberNTTests); i++)
        Test_Telnet(Module, LiberNTTests[i][0], LiberNTTests[i][1]);
}

static void Test_MailToProtocolHandler(HMODULE Module)
{
    static const PCSTR Tests[][2] =
    {
        { "mailto:user@example.test", "user@example.test" },
        { "MAILTO:user@example.test", "user@example.test" },
        { "mailto:", "" },
        { "mailto:a@example.test,b@example.test", "a@example.test,b@example.test" },
        { "mailto:user@example.test?subject=Hello%20you&body=text", "user@example.test?subject=Hello%20you&body=text" },
        { "mailto:user@example.test?attach=C:\\file", "user@example.test?attach=C:\\file" },
        { "user@example.test", NULL },
        { "x-urltest:user@example.test", NULL },
        { "http://www.example.test/", NULL },
        { "", NULL },
    };
    CHAR Url[128];
    UINT i;

    for (i = 0; i < _countof(Tests); i++)
    {
        StringCchCopyA(Url, _countof(Url), Tests[i][0]);
        if (!CallHandler(Module, "MailToProtocolHandler", Url, SW_SHOWNORMAL))
            continue;
        ok(s_Execute.Calls == 0, "%s: %u programs started\n", Tests[i][0], s_Execute.Calls);
        ok(s_Mail.Calls == (Tests[i][1] != NULL), "%s: %u calls\n", Tests[i][0], s_Mail.Calls);
        if (!Tests[i][1] || !s_Mail.Calls)
            continue;
        ok(s_Mail.Recipients == 1, "%s: %lu recipients\n", Tests[i][0], s_Mail.Recipients);
        ok(s_Mail.Class == MAPI_TO, "%s: class %lu\n", Tests[i][0], s_Mail.Class);
        ok(!strcmp(s_Mail.Name, Tests[i][1]), "%s: name '%s'\n", Tests[i][0], s_Mail.Name);
        ok(!s_Mail.HasAddress && !s_Mail.HasSubject && !s_Mail.HasText && !s_Mail.Files,
           "%s: address %d, subject %d, text %d, files %lu\n", Tests[i][0], s_Mail.HasAddress,
           s_Mail.HasSubject, s_Mail.HasText, s_Mail.Files);
        ok(s_Mail.Flags == (MAPI_LOGON_UI | MAPI_DIALOG), "%s: flags 0x%lx\n", Tests[i][0], s_Mail.Flags);
        ok(!s_Mail.Session && !s_Mail.Window, "%s: session %p, window %p\n", Tests[i][0],
           (PVOID)s_Mail.Session, (PVOID)s_Mail.Window);
    }
    CallHandler(Module, "MailToProtocolHandler", NULL, SW_SHOWNORMAL);
    ok(!s_Mail.Calls && !s_Execute.Calls, "NULL: %u mails, %u programs\n", s_Mail.Calls, s_Execute.Calls);
}

static void Test_AssociationDialogs(HMODULE Module)
{
    static const PCSTR NamesA[] = { "URLAssociationDialogA", "MIMEAssociationDialogA" };
    static const PCSTR NamesW[] = { "URLAssociationDialogW", "MIMEAssociationDialogW" };
    ASSOCIATION_DIALOG_A DialogA;
    ASSOCIATION_DIALOG_W DialogW;
    CHAR BufferA[MAX_PATH];
    WCHAR BufferW[MAX_PATH];
    HRESULT Result;
    DWORD Flags;
    UINT i;

    for (i = 0; i < _countof(NamesA); i++)
    {
        DialogA = (ASSOCIATION_DIALOG_A)GetProcAddress(Module, NamesA[i]);
        DialogW = (ASSOCIATION_DIALOG_W)GetProcAddress(Module, NamesW[i]);
        if (!DialogA || !DialogW)
        {
            ok(FALSE, "%s or %s is missing\n", NamesA[i], NamesW[i]);
            continue;
        }
        for (Flags = 0; Flags < 5; Flags++)
        {
            StringCchCopyA(BufferA, _countof(BufferA), "unchanged");
            StringCchCopyW(BufferW, _countof(BufferW), L"unchanged");
            StartSeh()
                SetLastError(ERROR_SUCCESS);
                Result = DialogA(NULL, Flags, "file.xurltest", "x-urltest:a", BufferA, _countof(BufferA));
                ok(Result == E_NOTIMPL, "%s(%lu) returned 0x%08lx\n", NamesA[i], Flags, Result);
                ok(GetLastError() == ERROR_NOT_SUPPORTED, "%s(%lu): error %lu\n", NamesA[i], Flags, GetLastError());
            EndSeh(STATUS_SUCCESS)
            StartSeh()
                SetLastError(ERROR_SUCCESS);
                Result = DialogW(NULL, Flags, L"file.xurltest", L"x-urltest:a", BufferW, _countof(BufferW));
                ok(Result == E_NOTIMPL, "%s(%lu) returned 0x%08lx\n", NamesW[i], Flags, Result);
                ok(GetLastError() == ERROR_NOT_SUPPORTED, "%s(%lu): error %lu\n", NamesW[i], Flags, GetLastError());
            EndSeh(STATUS_SUCCESS)
            ok(!strcmp(BufferA, "unchanged"), "%s(%lu) wrote '%s'\n", NamesA[i], Flags, BufferA);
            ok(!wcscmp(BufferW, L"unchanged"), "%s(%lu) wrote '%ls'\n", NamesW[i], Flags, BufferW);
        }
    }
}

static void Test_Other(HMODULE Module)
{
    HRESULT (WINAPI *AddTypes)(PVOID, PVOID) = (PVOID)GetProcAddress(Module, "AddMIMEFileTypesPS");
    BOOL (WINAPI *IsOffline)(DWORD) = (PVOID)GetProcAddress(Module, "InetIsOffline");
    BOOL (WINAPI *Autodial)(DWORD, LPCVOID) = (PVOID)GetProcAddress(Module, "AutodialHookCallback");
    HRESULT Result;

    if (!AddTypes || !IsOffline || !Autodial)
    {
        ok(FALSE, "An export is missing\n");
        return;
    }
    StartSeh()
        Result = AddTypes(NULL, NULL);
        ok(Result == REGDB_E_CLASSNOTREG, "AddMIMEFileTypesPS returned 0x%08lx\n", Result);
    EndSeh(STATUS_SUCCESS)
    StartSeh()
        ok(!IsOffline(0), "The system is offline\n");
    EndSeh(STATUS_SUCCESS)
    StartSeh()
        Autodial(0, NULL);
    EndSeh(STATUS_SUCCESS)
}

START_TEST(ProtocolHandlers)
{
    HMODULE Module;
    PVOID Execute;

    Module = LoadLibraryW(L"url.dll");
    ok(Module != NULL, "url.dll did not load, error %lu\n", GetLastError());
    if (!Module)
        return;

    Test_Exports(Module);
    Test_AssociationDialogs(Module);
    Test_Other(Module);

    Execute = ReplaceImport(Module, "ShellExecuteA", HookShellExecuteA);
    ok(Execute != NULL, "url.dll does not import ShellExecuteA\n");
    if (Execute)
    {
        Test_OpenHandler(Module, "FileProtocolHandler", TRUE);
        Test_OpenHandler(Module, "OpenURL", FALSE);
        Test_TelnetProtocolHandler(Module);

        s_GetProcAddress = ReplaceImport(Module, "GetProcAddress", HookGetProcAddress);
        ok(s_GetProcAddress != NULL, "url.dll does not import GetProcAddress\n");
        if (s_GetProcAddress)
        {
            Test_MailToProtocolHandler(Module);
            ReplaceImport(Module, "GetProcAddress", s_GetProcAddress);
        }
        ReplaceImport(Module, "ShellExecuteA", Execute);
    }
    FreeLibrary(Module);
}
