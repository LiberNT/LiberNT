/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for what another process may do to a password field
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

enum
{
    Plain,
    Password,
    Subclassed,
    Versioned,
    LaterPassword,
    Superclass,
    OwnClass,
    OwnEdit,
    WindowCount
};

typedef struct _SHARED_WINDOWS
{
    HWND Windows[WindowCount];
    DWORD ThreadId;
} SHARED_WINDOWS;

static const struct
{
    const char *Name;
    BOOL Guarded;
} Fields[WindowCount] =
{
    { "plain", FALSE },
    { "password", TRUE },
    { "subclassed", TRUE },
    { "versioned", TRUE },
    { "later password", TRUE },
    { "superclass", FALSE },
    { "own class", FALSE },
    { "own Edit class", TRUE },
};

static WNDPROC EditProc;

static LRESULT CALLBACK
SubclassProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return CallWindowProcW(EditProc, Window, Message, WParam, LParam);
}

static HWND
CreateField(LPCWSTR Class, HINSTANCE Instance, DWORD Style)
{
    HWND Window = CreateWindowExW(0, Class, NULL, WS_POPUP | Style, 0, 0, 50, 20, NULL, NULL, Instance, NULL);

    ok(Window != NULL, "No window, error %lu\n", GetLastError());
    SetWindowTextW(Window, L"secret");
    return Window;
}

static HWND
CreateVersionedField(void)
{
    static const char Manifest[] =
        "<assembly xmlns='urn:schemas-microsoft-com:asm.v1' manifestVersion='1.0'><dependency><dependentAssembly>"
        "<assemblyIdentity type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' "
        "processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'/>"
        "</dependentAssembly></dependency></assembly>";
    WCHAR Folder[MAX_PATH], Path[MAX_PATH];
    ACTCTXW Context = { sizeof(Context) };
    ULONG_PTR Cookie;
    HANDLE File, Handle;
    DWORD Written;
    HWND Window = NULL;

    GetTempPathW(MAX_PATH, Folder);
    GetTempFileNameW(Folder, L"pwt", 0, Path);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    WriteFile(File, Manifest, sizeof(Manifest) - 1, &Written, NULL);
    CloseHandle(File);
    Context.lpSource = Path;
    Handle = CreateActCtxW(&Context);
    ok(Handle != INVALID_HANDLE_VALUE, "No activation context, error %lu\n", GetLastError());
    if (Handle != INVALID_HANDLE_VALUE && ActivateActCtx(Handle, &Cookie))
    {
        Window = CreateField(L"Edit", NULL, ES_PASSWORD);
        DeactivateActCtx(0, Cookie);
    }
    DeleteFileW(Path);
    return Window;
}

static void
CreateFields(SHARED_WINDOWS *Shared)
{
    HINSTANCE Instance = GetModuleHandleW(NULL);
    WNDCLASSW Class;

    Shared->Windows[Versioned] = CreateVersionedField();
    Shared->Windows[Plain] = CreateField(L"Edit", NULL, 0);
    Shared->Windows[Password] = CreateField(L"Edit", NULL, ES_PASSWORD);
    Shared->Windows[LaterPassword] = CreateField(L"Edit", NULL, 0);
    SendMessageW(Shared->Windows[LaterPassword], EM_SETPASSWORDCHAR, '*', 0);
    GetClassInfoW(NULL, L"Edit", &Class);
    EditProc = Class.lpfnWndProc;
    Shared->Windows[Subclassed] = CreateField(L"Edit", NULL, ES_PASSWORD);
    SetWindowLongPtrW(Shared->Windows[Subclassed], GWLP_WNDPROC, (LONG_PTR)SubclassProc);

    Class.style &= ~CS_GLOBALCLASS;
    Class.lpfnWndProc = SubclassProc;
    Class.hInstance = Instance;
    Class.lpszClassName = L"PasswordTextSuper";
    RegisterClassW(&Class);
    Shared->Windows[Superclass] = CreateField(Class.lpszClassName, Instance, ES_PASSWORD);
    Class.lpszClassName = L"Edit";
    RegisterClassW(&Class);
    Shared->Windows[OwnEdit] = CreateField(Class.lpszClassName, Instance, ES_PASSWORD);
    Class.lpfnWndProc = DefWindowProcW;
    Class.lpszClassName = L"PasswordTextOwn";
    RegisterClassW(&Class);
    Shared->Windows[OwnClass] = CreateField(Class.lpszClassName, Instance, ES_PASSWORD);
    Shared->ThreadId = GetCurrentThreadId();
}

static void
HoldFields(SHARED_WINDOWS *Shared, HANDLE Ready)
{
    MSG Message;

    CreateFields(Shared);
    SetEvent(Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
}

static DWORD WINAPI
HoldFieldsThread(LPVOID Parameter)
{
    HANDLE *Ready = Parameter;
    static SHARED_WINDOWS Shared;

    *(SHARED_WINDOWS **)&Ready[1] = &Shared;
    HoldFields(&Shared, Ready[0]);
    return 0;
}

#define ok_denied(Denied, Result, Name, What) do { \
    LRESULT _Result = (Result); \
    DWORD _Error = GetLastError(); \
    if (Denied) \
        ok(_Result == 0 && _Error == ERROR_ACCESS_DENIED, "%s: %s: %Id, error %lu\n", Name, What, \
           (INT_PTR)_Result, _Error); \
    else \
        ok(_Error == 0xdead, "%s: %s: %Id, error %lu\n", Name, What, (INT_PTR)_Result, _Error); \
} while (0)

static void
ReadField(HWND Window, const char *Name, BOOL Denied, LPCWSTR WindowText)
{
    WCHAR Text[32];
    char TextA[32];
    DWORD_PTR Result;

    memset(Text, 0, sizeof(Text));
    SetLastError(0xdead);
    ok_denied(Denied, SendMessageW(Window, WM_GETTEXT, ARRAYSIZE(Text), (LPARAM)Text), Name, "WM_GETTEXT");
    ok(!lstrcmpW(Text, Denied ? L"" : L"secret"), "%s: text '%ls'\n", Name, Text);
    memset(TextA, 0, sizeof(TextA));
    SetLastError(0xdead);
    ok_denied(Denied, SendMessageA(Window, WM_GETTEXT, ARRAYSIZE(TextA), (LPARAM)TextA), Name, "ANSI WM_GETTEXT");
    ok(!strcmp(TextA, Denied ? "" : "secret"), "%s: ANSI text '%s'\n", Name, TextA);
    memset(Text, 0, sizeof(Text));
    Result = 77;
    SetLastError(0xdead);
    ok_denied(Denied, SendMessageTimeoutW(Window, WM_GETTEXT, ARRAYSIZE(Text), (LPARAM)Text, 0, 60000, &Result), Name,
              "WM_GETTEXT with a timeout");
    ok(!lstrcmpW(Text, Denied ? L"" : L"secret"), "%s: text '%ls' with a timeout\n", Name, Text);
    ok(Result == (Denied ? 0 : 6), "%s: result %Iu\n", Name, (size_t)Result);
    memset(Text, 0, sizeof(Text));
    Text[0] = ARRAYSIZE(Text) - 1;
    SetLastError(0xdead);
    ok_denied(Denied, SendMessageW(Window, EM_GETLINE, 0, (LPARAM)Text), Name, "EM_GETLINE");

    SetLastError(0xdead);
    ok_denied(FALSE, SendMessageW(Window, WM_GETTEXTLENGTH, 0, 0), Name, "WM_GETTEXTLENGTH");
    SetLastError(0xdead);
    ok_denied(FALSE, SendMessageW(Window, EM_GETPASSWORDCHAR, 0, 0), Name, "EM_GETPASSWORDCHAR");
    SetLastError(0xdead);
    memset(Text, 0, sizeof(Text));
    ok(GetWindowTextW(Window, Text, ARRAYSIZE(Text)) == lstrlenW(WindowText) && !lstrcmpW(Text, WindowText),
       "%s: window text '%ls'\n", Name, Text);
}

static void
ChangeField(HWND Window, const char *Name, BOOL Denied)
{
    LONG Style = GetWindowLongW(Window, GWL_STYLE), ExStyle = GetWindowLongW(Window, GWL_EXSTYLE);
    LRESULT Before = SendMessageW(Window, EM_GETPASSWORDCHAR, 0, 0);
    DWORD_PTR Result = 77;

    ok(Style & ES_PASSWORD, "%s: style 0x%lx\n", Name, Style);
    SetLastError(0xdead);
    ok_denied(FALSE, SetWindowLongW(Window, GWL_STYLE, Style | WS_DISABLED), Name, "another style");
    ok(GetWindowLongW(Window, GWL_STYLE) == (Style | WS_DISABLED), "%s: style 0x%lx\n", Name,
       GetWindowLongW(Window, GWL_STYLE));
    SetLastError(0xdead);
    ok_denied(Denied, SetWindowLongW(Window, GWL_STYLE, Style & ~ES_PASSWORD), Name, "a style without the password");
    ok(GetWindowLongW(Window, GWL_STYLE) == (Denied ? (Style | WS_DISABLED) : (Style & ~ES_PASSWORD)),
       "%s: style 0x%lx\n", Name, GetWindowLongW(Window, GWL_STYLE));
    SetLastError(0xdead);
    ok_denied(FALSE, SetWindowLongW(Window, GWL_STYLE, Style), Name, "the first style");
    SetLastError(0xdead);
    ok_denied(FALSE, SetWindowLongW(Window, GWL_EXSTYLE, ExStyle | WS_EX_TOOLWINDOW), Name, "another extended style");
    SetLastError(0xdead);
    ok_denied(FALSE, SetWindowLongW(Window, GWLP_USERDATA, 5), Name, "user data");

    SetLastError(0xdead);
    ok_denied(Denied, PostMessageW(Window, EM_SETPASSWORDCHAR, 'p', 0), Name, "posted EM_SETPASSWORDCHAR");
    SetLastError(0xdead);
    ok_denied(Denied, SendNotifyMessageW(Window, EM_SETPASSWORDCHAR, 'n', 0), Name, "notified EM_SETPASSWORDCHAR");
    SetLastError(0xdead);
    ok_denied(Denied, SendMessageCallbackW(Window, EM_SETPASSWORDCHAR, 'c', 0, NULL, 0), Name,
              "EM_SETPASSWORDCHAR with a callback");
    SetLastError(0xdead);
    ok_denied(Denied, SendMessageTimeoutW(Window, EM_SETPASSWORDCHAR, 't', 0, 0, 60000, &Result), Name,
              "EM_SETPASSWORDCHAR with a timeout");
    SetLastError(0xdead);
    ok_denied(Denied, SendMessageW(Window, EM_SETPASSWORDCHAR, 's', 0), Name, "EM_SETPASSWORDCHAR");
    if (Denied)
        ok(SendMessageW(Window, EM_GETPASSWORDCHAR, 0, 0) == Before, "%s: another password character\n", Name);

    SetLastError(0xdead);
    ok_denied(FALSE, SendMessageW(Window, WM_SETTEXT, 0, (LPARAM)L"new"), Name, "WM_SETTEXT");
    SetLastError(0xdead);
    ok_denied(FALSE, SendMessageW(Window, EM_REPLACESEL, 0, (LPARAM)L"x"), Name, "EM_REPLACESEL");
}

static void
TestFields(const SHARED_WINDOWS *Shared, BOOL OtherProcess)
{
    HWND Window;
    UINT Index;

    for (Index = 0; Index < WindowCount; Index++)
    {
        Window = Shared->Windows[Index];
        ok(IsWindow(Window), "%s: no window\n", Fields[Index].Name);
        ReadField(Window, Fields[Index].Name, OtherProcess && Fields[Index].Guarded,
                  OtherProcess && Index != OwnClass ? L"" : L"secret");
        if (Index != Plain)
            ChangeField(Window, Fields[Index].Name, OtherProcess && Fields[Index].Guarded);
    }
    Window = Shared->Windows[Plain];
    SetLastError(0xdead);
    ok_denied(FALSE, SendMessageW(Window, EM_SETPASSWORDCHAR, '*', 0), "plain", "EM_SETPASSWORDCHAR");
    ok(SendMessageW(Window, EM_GETPASSWORDCHAR, 0, 0) == '*', "The field shows its text\n");
    ReadField(Window, "password by message", OtherProcess, OtherProcess ? L"" : L"secret");
}

START_TEST(PasswordText)
{
    char **Arguments;
    WCHAR Self[MAX_PATH], Command[MAX_PATH + 40];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    SHARED_WINDOWS *Shared;
    HANDLE Map, Ready, Local[2] = { NULL, NULL }, Thread;
    DWORD Exit = 1;

    Map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Shared), L"PasswordTextWindows");
    Shared = MapViewOfFile(Map, FILE_MAP_WRITE, 0, 0, 0);
    Ready = CreateEventW(NULL, FALSE, FALSE, L"PasswordTextReady");
    ok(Shared != NULL && Ready != NULL, "No shared state, error %lu\n", GetLastError());
    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        HoldFields(Shared, Ready);
        return;
    }

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    wsprintfW(Command, L"\"%s\" PasswordText child", Self);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "No process, error %lu\n", GetLastError());
        return;
    }
    Local[0] = Ready;
    Local[1] = Process.hProcess;
    if (WaitForMultipleObjects(2, Local, FALSE, INFINITE) == WAIT_OBJECT_0)
    {
        TestFields(Shared, TRUE);
        PostThreadMessageW(Shared->ThreadId, WM_QUIT, 0, 0);
    }
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Exit);
    ok(Exit == 0, "The process with the windows ended with %lu\n", Exit);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    Local[1] = NULL;
    Thread = CreateThread(NULL, 0, HoldFieldsThread, Local, 0, NULL);
    WaitForSingleObject(Ready, INFINITE);
    TestFields((const SHARED_WINDOWS *)Local[1], FALSE);
    PostThreadMessageW(((const SHARED_WINDOWS *)Local[1])->ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    UnmapViewOfFile(Shared);
    CloseHandle(Map);
    CloseHandle(Ready);
}
