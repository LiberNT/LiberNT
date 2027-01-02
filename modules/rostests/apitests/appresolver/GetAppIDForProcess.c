/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests IApplicationResolver::GetAppIDForProcess
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <strsafe.h>
#include <initguid.h>

DEFINE_GUID(CLSID_ApplicationResolver, 0x660b90c8, 0x73a9, 0x4b58, 0x8c, 0xae, 0x35, 0x5b, 0x7f, 0x55, 0x34, 0x1b);
DEFINE_GUID(IID_IApplicationResolver, 0xde25675a, 0x72de, 0x44b4, 0x93, 0x73, 0x05, 0x17, 0x04, 0x50, 0xc1, 0x40);

typedef struct IApplicationResolver IApplicationResolver;

typedef struct IApplicationResolverVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IApplicationResolver *This, REFIID riid, void **ppv);
    ULONG (STDMETHODCALLTYPE *AddRef)(IApplicationResolver *This);
    ULONG (STDMETHODCALLTYPE *Release)(IApplicationResolver *This);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForShortcut)(IApplicationResolver *This, IShellItem *psi, PWSTR *ppszAppID);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForShortcutObject)(IApplicationResolver *This, IShellLinkW *psl, IShellItem *psi, PWSTR *ppszAppID);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForWindow)(IApplicationResolver *This, HWND hwnd, PWSTR *ppszAppID, BOOL *pfPinningPrevented, BOOL *pfExplicitAppID, BOOL *pfEmbeddedShortcutValid);
    HRESULT (STDMETHODCALLTYPE *GetAppIDForProcess)(IApplicationResolver *This, DWORD dwProcessID, PWSTR *ppszAppID, BOOL *pfPinningPrevented, BOOL *pfExplicitAppID, BOOL *pfEmbeddedShortcutValid);
} IApplicationResolverVtbl;

struct IApplicationResolver
{
    const IApplicationResolverVtbl *lpVtbl;
};

static IApplicationResolver *Resolver;

#define ok_appid(Pid, Expected, ExplicitExpected) ok_appid_(__LINE__, Pid, Expected, ExplicitExpected)

static void
ok_appid_(int Line, DWORD Pid, PCWSTR Expected, BOOL ExplicitExpected)
{
    PWSTR AppId = NULL;
    BOOL Pinning = 7, Explicit = 7, Embedded = 7;
    HRESULT hr;

    hr = Resolver->lpVtbl->GetAppIDForProcess(Resolver, Pid, &AppId, &Pinning, &Explicit, &Embedded);
    ok_(__FILE__, Line)(hr == S_OK, "GetAppIDForProcess returned %08lx\n", hr);
    if (hr != S_OK)
        return;
    ok_(__FILE__, Line)(AppId && !wcscmp(AppId, Expected), "AppID is %s, expected %s\n",
                        wine_dbgstr_w(AppId), wine_dbgstr_w(Expected));
    ok_(__FILE__, Line)(Pinning == FALSE, "PinningPrevented is %d\n", Pinning);
    ok_(__FILE__, Line)(Explicit == ExplicitExpected, "ExplicitAppID is %d\n", Explicit);
    ok_(__FILE__, Line)(Embedded == FALSE, "EmbeddedShortcutValid is %d\n", Embedded);
    CoTaskMemFree(AppId);
}

static void
ok_appid_hr(DWORD Pid, HRESULT Expected)
{
    PWSTR AppId = (PWSTR)(ULONG_PTR)0xdeadbeef;
    BOOL Pinning = 7, Explicit = 7, Embedded = 7;
    HRESULT hr;

    hr = Resolver->lpVtbl->GetAppIDForProcess(Resolver, Pid, &AppId, &Pinning, &Explicit, &Embedded);
    ok(hr == Expected, "GetAppIDForProcess(%lu) returned %08lx, expected %08lx\n", Pid, hr, Expected);
    if (hr == S_OK)
        CoTaskMemFree(AppId);
}

static BOOL
StartSuspendedEx(PCWSTR Path, PCWSTR Args, SECURITY_ATTRIBUTES *ProcessAttributes, PROCESS_INFORMATION *Info)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Cmd[MAX_PATH + 64];

    StringCchPrintfW(Cmd, ARRAYSIZE(Cmd), L"\"%s\" %s", Path, Args);
    return CreateProcessW(Path, Cmd, ProcessAttributes, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                          NULL, NULL, &Startup, Info);
}

static BOOL
StartSuspended(PCWSTR Path, PCWSTR Args, PROCESS_INFORMATION *Info)
{
    return StartSuspendedEx(Path, Args, NULL, Info);
}

static void
StopChild(PROCESS_INFORMATION *Info)
{
    TerminateProcess(Info->hProcess, 0);
    WaitForSingleObject(Info->hProcess, INFINITE);
    CloseHandle(Info->hThread);
    CloseHandle(Info->hProcess);
}

static BOOL
FolderAppId(PCWSTR Root, PCWSTR Guid, PCWSTR RelativePath, PWSTR Path, PWSTR Expected)
{
    WIN32_FIND_DATAW Find;
    HANDLE Handle;
    PWSTR Name;

    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Root, RelativePath);
    Handle = FindFirstFileW(Path, &Find);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(Handle);

    StringCchPrintfW(Expected, MAX_PATH, L"%s\\%s", Guid, RelativePath);
    Name = wcsrchr(Expected, L'\\') + 1;
    StringCchCopyW(Name, MAX_PATH - (Name - Expected), Find.cFileName);
    return TRUE;
}

static void
TestFolder(PCSTR Name, PCWSTR Root, PCWSTR Guid, PCWSTR RelativePath)
{
    WCHAR Path[MAX_PATH], Expected[MAX_PATH];
    PROCESS_INFORMATION Info;

    if (!FolderAppId(Root, Guid, RelativePath, Path, Expected))
    {
        skip("%s: %s is not available\n", Name, wine_dbgstr_w(RelativePath));
        return;
    }
    if (!StartSuspended(Path, L"", &Info))
    {
        skip("%s: CreateProcess failed with %lu\n", Name, GetLastError());
        return;
    }
    ok_appid(Info.dwProcessId, Expected, FALSE);
    StopChild(&Info);
}

static void
TestPlainPath(void)
{
    WCHAR Self[MAX_PATH], Dir[MAX_PATH], Path[MAX_PATH];
    PROCESS_INFORMATION Info;

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\AppResTest", Dir, ARRAYSIZE(Dir));
    CreateDirectoryW(Dir, NULL);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\AppResTest.exe", Dir);
    ok(CopyFileW(Self, Path, FALSE), "CopyFile failed with %lu\n", GetLastError());
    if (StartSuspended(Path, L"GetAppIDForProcess idle", &Info))
    {
        ok_appid(Info.dwProcessId, Path, FALSE);
        StopChild(&Info);
    }
    else
    {
        ok(0, "CreateProcess failed with %lu\n", GetLastError());
    }
    DeleteFileW(Path);
    RemoveDirectoryW(Dir);
}

static void
TestExitedProcess(void)
{
    WCHAR Path[MAX_PATH];
    PROCESS_INFORMATION Info;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    if (!StartSuspended(Path, L"GetAppIDForProcess exit", &Info))
    {
        ok(0, "CreateProcess failed with %lu\n", GetLastError());
        return;
    }
    ResumeThread(Info.hThread);
    ok(WaitForSingleObject(Info.hProcess, INFINITE) == WAIT_OBJECT_0, "child did not exit\n");
    ok_appid_hr(Info.dwProcessId, E_ACCESSDENIED);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static void
TestSystemProcess(void)
{
    /* Windows 11 refuses a standard user before it looks at the image name */
    ok_appid_hr(4, IsUserAnAdmin() ? E_FAIL : E_ACCESSDENIED);
}

static void
TestExitCodeStillActive(void)
{
    WCHAR Path[MAX_PATH];
    PROCESS_INFORMATION Info;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    if (!StartSuspended(Path, L"GetAppIDForProcess exit259", &Info))
    {
        ok(0, "CreateProcess failed with %lu\n", GetLastError());
        return;
    }
    ResumeThread(Info.hThread);
    ok(WaitForSingleObject(Info.hProcess, INFINITE) == WAIT_OBJECT_0, "child did not exit\n");
    ok_appid_hr(Info.dwProcessId, E_ACCESSDENIED);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static PSID
GetUserSid(void)
{
    static UCHAR Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    PTOKEN_USER User = (PTOKEN_USER)Buffer;
    HANDLE Token;
    DWORD Size;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return NULL;
    if (!GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Size))
    {
        CloseHandle(Token);
        return NULL;
    }
    CloseHandle(Token);
    return User->User.Sid;
}

static void
TestExitCodeStillActiveNoSynchronize(void)
{
    UCHAR AclBuffer[256];
    PACL Acl = (PACL)AclBuffer;
    SECURITY_DESCRIPTOR Descriptor;
    SECURITY_ATTRIBUTES Attributes;
    WCHAR Path[MAX_PATH];
    PROCESS_INFORMATION Info;
    HANDLE Process;
    PSID UserSid;

    UserSid = GetUserSid();
    ok(UserSid != NULL, "GetUserSid failed with %lu\n", GetLastError());
    if (!UserSid)
        return;

    ok(InitializeAcl(Acl, sizeof(AclBuffer), ACL_REVISION), "InitializeAcl failed with %lu\n", GetLastError());
    ok(AddAccessAllowedAce(Acl, ACL_REVISION, PROCESS_QUERY_LIMITED_INFORMATION, UserSid),
       "AddAccessAllowedAce failed with %lu\n", GetLastError());
    ok(InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION),
       "InitializeSecurityDescriptor failed with %lu\n", GetLastError());
    ok(SetSecurityDescriptorDacl(&Descriptor, TRUE, Acl, FALSE),
       "SetSecurityDescriptorDacl failed with %lu\n", GetLastError());

    Attributes.nLength = sizeof(Attributes);
    Attributes.lpSecurityDescriptor = &Descriptor;
    Attributes.bInheritHandle = FALSE;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    if (!StartSuspendedEx(Path, L"GetAppIDForProcess exit259", &Attributes, &Info))
    {
        ok(0, "CreateProcess failed with %lu\n", GetLastError());
        return;
    }

    SetLastError(0xdeadbeef);
    Process = OpenProcess(SYNCHRONIZE, FALSE, Info.dwProcessId);
    ok(Process == NULL, "OpenProcess(SYNCHRONIZE) unexpectedly succeeded\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "OpenProcess(SYNCHRONIZE) error %lu\n", GetLastError());
    if (Process)
        CloseHandle(Process);

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Info.dwProcessId);
    ok(Process != NULL, "OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION) failed with %lu\n", GetLastError());
    if (Process)
        CloseHandle(Process);

    ok_appid(Info.dwProcessId, Path, FALSE);

    ResumeThread(Info.hThread);
    ok(WaitForSingleObject(Info.hProcess, INFINITE) == WAIT_OBJECT_0, "child did not exit\n");
    ok_appid_hr(Info.dwProcessId, E_ACCESSDENIED);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static void
TestLowerCasePath(PCWSTR SystemDir)
{
    WCHAR Path[MAX_PATH], Expected[MAX_PATH];
    PROCESS_INFORMATION Info;

    if (!FolderAppId(SystemDir, L"{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}", L"ping.exe", Path, Expected))
    {
        skip("ping.exe is not available\n");
        return;
    }
    CharLowerW(Path);
    if (!StartSuspended(Path, L"", &Info))
    {
        skip("CreateProcess failed with %lu\n", GetLastError());
        return;
    }
    ok_appid(Info.dwProcessId, Expected, FALSE);
    StopChild(&Info);
}

static HANDLE
CreateChildEvent(DWORD ProcessId)
{
    WCHAR Name[64];

    StringCchPrintfW(Name, ARRAYSIZE(Name), L"AppResolverTestChild%lu", ProcessId);
    return CreateEventW(NULL, TRUE, FALSE, Name);
}

static void
TestChildExplicitAppId(void)
{
    WCHAR Path[MAX_PATH];
    PROCESS_INFORMATION Info;
    HANDLE Handles[2];
    PWSTR AppId = NULL;
    BOOL Explicit = 7;
    DWORD Wait;
    HRESULT hr;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    if (!StartSuspended(Path, L"GetAppIDForProcess explicit", &Info))
    {
        ok(0, "CreateProcess failed with %lu\n", GetLastError());
        return;
    }
    ok_appid(Info.dwProcessId, Path, FALSE);
    Handles[0] = CreateChildEvent(Info.dwProcessId);
    Handles[1] = Info.hProcess;
    ok(Handles[0] != NULL, "CreateEvent failed with %lu\n", GetLastError());
    ResumeThread(Info.hThread);
    Wait = WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, INFINITE);
    ok(Wait == WAIT_OBJECT_0, "the child did not set its app ID, wait %lu\n", Wait);
    hr = Resolver->lpVtbl->GetAppIDForProcess(Resolver, Info.dwProcessId, &AppId, NULL, &Explicit, NULL);
    ok(hr == S_OK, "GetAppIDForProcess returned %08lx\n", hr);
    todo_ros ok(AppId && !wcscmp(AppId, L"LiberNT.Test.Child"), "AppID is %s\n", wine_dbgstr_w(AppId));
    todo_ros ok(Explicit == TRUE, "ExplicitAppID is %d\n", Explicit);
    CoTaskMemFree(AppId);
    StopChild(&Info);
    CloseHandle(Handles[0]);
}

START_TEST(GetAppIDForProcess)
{
    WCHAR Self[MAX_PATH], Dir[MAX_PATH];
    PWSTR AppId, Root;
    BOOL Wow64;
    HRESULT hr;
    int argc;
    char **argv;

    argc = winetest_get_mainargs(&argv);
    if (argc >= 3 && !strcmp(argv[2], "explicit"))
    {
        SetCurrentProcessExplicitAppUserModelID(L"LiberNT.Test.Child");
        SetEvent(CreateChildEvent(GetCurrentProcessId()));
        WaitForSingleObject(GetCurrentProcess(), INFINITE);
        return;
    }
    if (argc >= 3 && !strcmp(argv[2], "idle"))
    {
        WaitForSingleObject(GetCurrentProcess(), INFINITE);
        return;
    }
    if (argc >= 3 && !strcmp(argv[2], "exit"))
        return;
    if (argc >= 3 && !strcmp(argv[2], "exit259"))
        ExitProcess(259);

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned %08lx\n", hr);

    hr = CoCreateInstance(&CLSID_ApplicationResolver, NULL, CLSCTX_INPROC_SERVER, &IID_IApplicationResolver,
                          (void **)&Resolver);
    ok(hr == S_OK, "CoCreateInstance returned %08lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    ok_appid(GetCurrentProcessId(), Self, FALSE);

    AppId = NULL;
    hr = Resolver->lpVtbl->GetAppIDForProcess(Resolver, GetCurrentProcessId(), &AppId, NULL, NULL, NULL);
    ok(hr == S_OK, "GetAppIDForProcess returned %08lx\n", hr);
    ok(AppId && !wcscmp(AppId, Self), "AppID is %s\n", wine_dbgstr_w(AppId));
    CoTaskMemFree(AppId);

    ok_appid_hr(0, E_INVALIDARG);
    ok_appid_hr(0xfffffff0, E_INVALIDARG);

    if (!IsWow64Process(GetCurrentProcess(), &Wow64))
        Wow64 = FALSE;
    if (!Wow64)
    {
        GetSystemDirectoryW(Dir, ARRAYSIZE(Dir));
        TestFolder("System", Dir, L"{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}", L"ping.exe");
        TestLowerCasePath(Dir);
    }
    if (GetSystemWow64DirectoryW(Dir, ARRAYSIZE(Dir)))
        TestFolder("SystemX86", Dir, L"{D65231B0-B2F1-4857-A4CE-A8E7C6EA7D27}", L"ping.exe");
    GetWindowsDirectoryW(Dir, ARRAYSIZE(Dir));
    TestFolder("Windows", Dir, L"{F38BF404-1D43-42F2-9305-67DE0B28FC23}", L"explorer.exe");
    hr = SHGetKnownFolderPath(&FOLDERID_ProgramFilesX86, 0, NULL, &Root);
    ok(hr == S_OK, "SHGetKnownFolderPath returned %08lx\n", hr);
    if (hr == S_OK)
    {
        TestFolder("ProgramFilesX86", Root, L"{7C5A40EF-A0FB-4BFC-874A-C0F2E0B9FA8E}", L"Internet Explorer\\iexplore.exe");
        CoTaskMemFree(Root);
    }
    if (GetEnvironmentVariableW(L"ProgramW6432", Dir, ARRAYSIZE(Dir)))
    {
        if (Wow64)
            TestFolder("ProgramFilesX64", Dir, Dir, L"Internet Explorer\\iexplore.exe");
        else
            TestFolder("ProgramFilesX64", Dir, L"{6D809377-6AF0-444B-8957-A3773F02200E}", L"Internet Explorer\\iexplore.exe");
    }
    TestPlainPath();
    TestExitedProcess();
    TestExitCodeStillActive();
    TestExitCodeStillActiveNoSynchronize();
    TestSystemProcess();
    TestChildExplicitAppId();

    hr = SetCurrentProcessExplicitAppUserModelID(L"LiberNT.Test.AppId");
    ok(hr == S_OK, "SetCurrentProcessExplicitAppUserModelID returned %08lx\n", hr);
    ok_appid(GetCurrentProcessId(), L"LiberNT.Test.AppId", TRUE);

    Resolver->lpVtbl->Release(Resolver);
    CoUninitialize();
}
