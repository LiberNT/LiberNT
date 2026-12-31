/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test ShellExecuteEx on a shortcut file with and without a verb
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <strsafe.h>
#include <shellutils.h>
#include <tlhelp32.h>
#include <sddl.h>

struct PROCESS_STAMP
{
    DWORD Id;
    FILETIME Created;
};

#define TEST_CLASS L"LiberNT.ShellExecuteLink"
#define TEST_CLASS_KEY L"Software\\Classes\\" TEST_CLASS

static UINT GetImageProcesses(PCWSTR Image, PROCESS_STAMP *Stamps, UINT Max)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    FILETIME Exited, Kernel, User;
    HANDLE Process;
    UINT Count = 0;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (Count == Max || Entry.th32ProcessID == GetCurrentProcessId() || _wcsicmp(Entry.szExeFile, Image))
                continue;
            Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Entry.th32ProcessID);
            if (!Process)
                continue;
            if (GetProcessTimes(Process, &Stamps[Count].Created, &Exited, &Kernel, &User))
                Stamps[Count++].Id = Entry.th32ProcessID;
            CloseHandle(Process);
        } while (Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Count;
}

/* Process ids are reused, so a process counts as new unless its id and creation time were seen before */
static BOOL NewImageProcessStarted(PCWSTR Image, const PROCESS_STAMP *Before, UINT BeforeCount)
{
    PROCESS_STAMP After[32];
    UINT AfterCount = GetImageProcesses(Image, After, ARRAYSIZE(After)), i, j;

    for (i = 0; i < AfterCount; i++)
    {
        for (j = 0; j < BeforeCount; j++)
        {
            if (After[i].Id == Before[j].Id && !CompareFileTime(&After[i].Created, &Before[j].Created))
                break;
        }
        if (j == BeforeCount)
            return TRUE;
    }
    return FALSE;
}

static HRESULT CreateLink(PCWSTR Path, PCWSTR Target, PCWSTR Arguments)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link));
    if (FAILED(hr))
        return hr;
    Link->SetPath(Target);
    Link->SetArguments(Arguments);
    hr = Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File));
    if (FAILED(hr))
        return hr;
    return File->Save(Path, TRUE);
}

static void TestVerb(PCWSTR Folder, PCWSTR Verb, PCWSTR Name, BOOL Runs)
{
    WCHAR Module[MAX_PATH], Link[MAX_PATH], Arguments[MAX_PATH];
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    HANDLE Event;
    BOOL Success;
    HRESULT hr;
    PROCESS_STAMP Before[32];
    UINT BeforeCount = 0;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%sselink-%s.lnk", Folder, Name);
    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"ShellExecuteLink child LiberNT-selink-%lu-%s",
                     GetCurrentProcessId(), Name);
    hr = CreateLink(Link, Module, Arguments);
    ok(hr == S_OK, "%S: creating the shortcut failed with 0x%lx\n", Name, hr);
    if (FAILED(hr))
        return;
    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"LiberNT-selink-%lu-%s", GetCurrentProcessId(), Name);
    Event = CreateEventW(NULL, TRUE, FALSE, Arguments);

    Info.fMask = SEE_MASK_FLAG_DDEWAIT | SEE_MASK_FLAG_NO_UI;
    Info.lpVerb = Verb;
    Info.lpFile = Link;
    Info.nShow = SW_SHOWMINNOACTIVE;
    if (!Runs)
        BeforeCount = GetImageProcesses(PathFindFileNameW(Module), Before, ARRAYSIZE(Before));
    SetLastError(0xdeadbeef);
    Success = ShellExecuteExW(&Info);
    if (Runs)
    {
        ok(Success, "%S: ShellExecuteExW failed with %lu\n", Name, GetLastError());
        ok((UINT_PTR)Info.hInstApp > 32, "%S: hInstApp is %Iu\n", Name, (UINT_PTR)Info.hInstApp);
        ok_long(WaitForSingleObject(Event, 10000), WAIT_OBJECT_0);
    }
    else
    {
        ok(!Success, "%S: ShellExecuteExW succeeded\n", Name);
        ok_long(GetLastError(), ERROR_NO_ASSOCIATION);
        ok((UINT_PTR)Info.hInstApp == SE_ERR_NOASSOC, "%S: hInstApp is %Iu\n", Name, (UINT_PTR)Info.hInstApp);
        ok_long(WaitForSingleObject(Event, 0), WAIT_TIMEOUT);
        ok(!NewImageProcessStarted(PathFindFileNameW(Module), Before, BeforeCount), "%S: a child was started\n", Name);
    }
    CloseHandle(Event);
    DeleteFileW(Link);
}

static HRESULT LoadLink(PCWSTR Path, IShellLinkW **Link)
{
    CComPtr<IPersistFile> File;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, Link));

    if (SUCCEEDED(hr))
        hr = (*Link)->QueryInterface(IID_PPV_ARG(IPersistFile, &File));
    return SUCCEEDED(hr) ? File->Load(Path, STGM_READ) : hr;
}

static HRESULT InvokeLink(PCWSTR Path, PCSTR Verb)
{
    CMINVOKECOMMANDINFO Info = { sizeof(Info), CMIC_MASK_FLAG_NO_UI };
    CComPtr<IShellLinkW> Link;
    CComPtr<IContextMenu> Menu;
    HMENU Popup;
    HRESULT hr = LoadLink(Path, &Link);

    if (SUCCEEDED(hr))
        hr = Link->QueryInterface(IID_PPV_ARG(IContextMenu, &Menu));
    if (FAILED(hr))
        return hr;
    Popup = CreatePopupMenu();
    hr = Menu->QueryContextMenu(Popup, 0, 1, 0x7fff, CMF_NORMAL);
    if (SUCCEEDED(hr))
    {
        Info.lpVerb = Verb;
        Info.nShow = SW_SHOWMINNOACTIVE;
        hr = Menu->InvokeCommand(&Info);
    }
    DestroyMenu(Popup);
    return hr;
}

static void TestResolve(PCWSTR Path, PCSTR Name, HRESULT Expected)
{
    static const DWORD Flags[] = { SLR_NO_UI, SLR_NO_UI | SLR_NOUPDATE | SLR_NOSEARCH | SLR_NOTRACK };
    CComPtr<IShellLinkW> Link;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        Link.Release();
        hr = LoadLink(Path, &Link);
        ok(hr == S_OK, "%s: loading the shortcut failed with 0x%lx\n", Name, hr);
        if (FAILED(hr))
            return;
        hr = Link->Resolve(NULL, Flags[i]);
        ok(hr == Expected, "%s: Resolve with 0x%lx returned 0x%lx\n", Name, Flags[i], hr);
    }
}

static BOOL MenuOffers(PCWSTR Path, UINT Flags, PCWSTR Verb)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IContextMenu> Menu;
    BOOL Found = FALSE;
    WCHAR Name[64];
    HMENU Popup;
    UINT Id;
    int i;

    if (FAILED(LoadLink(Path, &Link)) || FAILED(Link->QueryInterface(IID_PPV_ARG(IContextMenu, &Menu))))
        return FALSE;
    Popup = CreatePopupMenu();
    if (SUCCEEDED(Menu->QueryContextMenu(Popup, 0, 1, 0x7fff, Flags)))
    {
        for (i = 0; i < GetMenuItemCount(Popup); i++)
        {
            Id = GetMenuItemID(Popup, i);
            Name[0] = UNICODE_NULL;
            if (Id && Id != (UINT)-1 &&
                SUCCEEDED(Menu->GetCommandString(Id - 1, GCS_VERBW, NULL, (LPSTR)Name, ARRAYSIZE(Name))) &&
                !_wcsicmp(Name, Verb))
            {
                Found = TRUE;
            }
        }
    }
    DestroyMenu(Popup);
    return Found;
}

struct MESSAGE_WATCH
{
    HANDLE Ready;
    UINT Count;
};

static MESSAGE_WATCH *s_Watch;

static void CALLBACK CloseMessage(HWINEVENTHOOK, DWORD, HWND Window, LONG Object, LONG, DWORD, DWORD)
{
    WCHAR Class[16];

    if (Object != OBJID_WINDOW || !GetClassNameW(Window, Class, ARRAYSIZE(Class)) || wcscmp(Class, L"#32770") ||
        GetAncestor(Window, GA_ROOT) != Window || GetPropW(Window, L"selink"))
    {
        return;
    }
    SetPropW(Window, L"selink", (HANDLE)1);
    s_Watch->Count++;
    PostMessageW(Window, WM_COMMAND, IDCANCEL, 0);
    PostMessageW(Window, WM_CLOSE, 0, 0);
}

static DWORD WINAPI WatchMessages(LPVOID)
{
    HWINEVENTHOOK Hook;
    MSG Msg;

    PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, CloseMessage, GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    SetEvent(s_Watch->Ready);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    if (Hook)
        UnhookWinEvent(Hook);
    return Hook != NULL;
}

static BOOL SetSecurity(PCWSTR Path, PCWSTR Sddl)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Done;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Descriptor, NULL))
        return FALSE;
    Done = SetFileSecurityW(Path, DACL_SECURITY_INFORMATION, Descriptor);
    LocalFree(Descriptor);
    return Done;
}

static void TestClosedTarget(PCWSTR Folder, PCWSTR Link)
{
    WCHAR Module[MAX_PATH], Closed[MAX_PATH], Target[MAX_PATH];
    CComPtr<IShellLinkW> Loaded;
    HRESULT hr;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    StringCchPrintfW(Closed, ARRAYSIZE(Closed), L"%sselink-closed", Folder);
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\file.exe", Closed);
    ok(CreateDirectoryW(Closed, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
    ok(CopyFileW(Module, Target, FALSE), "CopyFileW failed with %lu\n", GetLastError());
    hr = CreateLink(Link, Target, L"");
    ok_hex(hr, S_OK);
    ok(SetSecurity(Target, L"D:P(A;;WDRC;;;WD)"), "Closing the file failed with %lu\n", GetLastError());
    ok(SetSecurity(Closed, L"D:P(A;;WDRC;;;WD)"), "Closing the folder failed with %lu\n", GetLastError());
    ok(GetFileAttributesW(Target) == INVALID_FILE_ATTRIBUTES, "The file can be read\n");
    ok_long(GetLastError(), ERROR_ACCESS_DENIED);
    hr = LoadLink(Link, &Loaded);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = Loaded->Resolve(NULL, SLR_NO_UI | SLR_NOUPDATE | SLR_NOSEARCH | SLR_NOTRACK);
        ok_hex(hr, E_ACCESSDENIED);
    }
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    Info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    Info.lpFile = Link;
    Info.nShow = SW_SHOWMINNOACTIVE;
    SetLastError(0xdeadbeef);
    ok(!ShellExecuteExW(&Info), "A closed file was started\n");
    ok_long(GetLastError(), ERROR_ACCESS_DENIED);
    ok((UINT_PTR)Info.hInstApp == SE_ERR_ACCESSDENIED, "hInstApp is %Iu\n", (UINT_PTR)Info.hInstApp);
    SetSecurity(Closed, L"D:P(A;OICI;FA;;;WD)");
    SetSecurity(Target, L"D:P(A;;FA;;;WD)");
    DeleteFileW(Target);
    ok(RemoveDirectoryW(Closed), "RemoveDirectoryW failed with %lu\n", GetLastError());
}

struct LINK_DATA
{
    BYTE Bytes[4096];
    UINT Size;

    void Add(const void *Data, UINT Length)
    {
        if (Length > sizeof(Bytes) - Size)
            return;
        CopyMemory(Bytes + Size, Data, Length);
        Size += Length;
    }
    void AddLong(DWORD Value) { Add(&Value, sizeof(Value)); }
    void AddShort(WORD Value) { Add(&Value, sizeof(Value)); }
};

enum { SOURCE_LIST = 1, SOURCE_VARIABLE = 2, SOURCE_INFO = 4, SOURCE_RELATIVE = 8, WORK_FOLDER = 16 };

static const char s_Sources[] = "pelr";

static BOOL WriteLink(PCWSTR Link, PCWSTR Base, PCUIDLIST_ABSOLUTE List, UINT Has)
{
    static const WCHAR Relative[] = L".\\r\\r.exe", Variable[] = L"%SELINKDIR%\\e\\e.exe";
    static const char VariableA[] = "%SELINKDIR%\\e\\e.exe";
    static const BYTE Zero[36] = { 0 };
    LINK_DATA Data = { { 0 }, 0 };
    EXP_SZ_LINK Block = { sizeof(Block), EXP_SZ_LINK_SIG };
    WCHAR Root[] = L"C:\\", Target[MAX_PATH];
    char TargetA[MAX_PATH];
    DWORD Serial = 0, Written = 0;
    HANDLE File;
    BOOL Done;
    UINT Length;

    Data.AddLong(0x4c);
    Data.Add(&CLSID_ShellLink, sizeof(CLSID));
    Data.AddLong(SLDF_UNICODE | (Has & SOURCE_LIST ? SLDF_HAS_ID_LIST : 0) | (Has & SOURCE_VARIABLE ? SLDF_HAS_EXP_SZ : 0) |
                 (Has & SOURCE_INFO ? SLDF_HAS_LINK_INFO : 0) | (Has & SOURCE_RELATIVE ? SLDF_HAS_RELPATH : 0) |
                 (Has & WORK_FOLDER ? SLDF_HAS_WORKINGDIR : 0));
    Data.AddLong(FILE_ATTRIBUTE_ARCHIVE);
    Data.Add(Zero, 32);
    Data.AddLong(SW_SHOWMINNOACTIVE);
    Data.Add(Zero, 12);
    if (Has & SOURCE_LIST)
    {
        Length = ILGetSize(List);
        Data.AddShort((WORD)Length);
        Data.Add(List, Length);
    }
    if (Has & SOURCE_INFO)
    {
        StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\l\\l.exe", Base);
        Length = WideCharToMultiByte(CP_ACP, 0, Target, -1, TargetA, ARRAYSIZE(TargetA), NULL, NULL);
        Root[0] = Target[0];
        GetVolumeInformationW(Root, NULL, 0, &Serial, NULL, NULL, NULL, 0);
        Data.AddLong(0x1c + 0x11 + Length + 1);
        Data.AddLong(0x1c);
        Data.AddLong(1);
        Data.AddLong(0x1c);
        Data.AddLong(0x1c + 0x11);
        Data.AddLong(0);
        Data.AddLong(0x1c + 0x11 + Length);
        Data.AddLong(0x11);
        Data.AddLong(DRIVE_FIXED);
        Data.AddLong(Serial);
        Data.AddLong(0x10);
        Data.Add(Zero, 1);
        Data.Add(TargetA, Length);
        Data.Add(Zero, 1);
    }
    if (Has & SOURCE_RELATIVE)
    {
        Data.AddShort(ARRAYSIZE(Relative) - 1);
        Data.Add(Relative, sizeof(Relative) - sizeof(WCHAR));
    }
    if (Has & WORK_FOLDER)
    {
        StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\w", Base);
        Data.AddShort((WORD)wcslen(Target));
        Data.Add(Target, (UINT)(wcslen(Target) * sizeof(WCHAR)));
    }
    if (Has & SOURCE_VARIABLE)
    {
        StringCchCopyA(Block.szTarget, ARRAYSIZE(Block.szTarget), VariableA);
        StringCchCopyW(Block.szwTarget, ARRAYSIZE(Block.szwTarget), Variable);
        Data.Add(&Block, sizeof(Block));
    }
    Data.AddLong(0);

    File = CreateFileW(Link, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = WriteFile(File, Data.Bytes, Data.Size, &Written, NULL) && Written == Data.Size;
    CloseHandle(File);
    return Done;
}

static UINT GetExpectedSource(UINT Has, UINT Valid)
{
    UINT First = Has & SOURCE_VARIABLE ? SOURCE_VARIABLE : SOURCE_LIST;

    if (Valid & First)
        return First;
    if (Valid & SOURCE_INFO)
        return SOURCE_INFO;
    return Valid & SOURCE_RELATIVE;
}

static void TestSources(PCWSTR Folder)
{
    WCHAR Module[MAX_PATH], Base[MAX_PATH], Files[4][MAX_PATH], Link[MAX_PATH], Path[MAX_PATH], Long[MAX_PATH];
    PIDLIST_ABSOLUTE List;
    UINT Has, Valid, Expected, i;
    HRESULT hr;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    GetLongPathNameW(Folder, Long, ARRAYSIZE(Long));
    StringCchPrintfW(Base, ARRAYSIZE(Base), L"%sselink-sources", Long);
    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%s\\test.lnk", Base);
    ok(CreateDirectoryW(Base, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
    ok(SetEnvironmentVariableW(L"SELINKDIR", Base), "SetEnvironmentVariableW failed with %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Files); i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%c", Base, s_Sources[i]);
        ok(CreateDirectoryW(Path, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
        StringCchPrintfW(Files[i], ARRAYSIZE(Files[i]), L"%s\\%c.exe", Path, s_Sources[i]);
        ok(CopyFileW(Module, Files[i], FALSE), "CopyFileW failed with %lu\n", GetLastError());
    }
    List = ILCreateFromPathW(Files[0]);
    ok(List != NULL, "ILCreateFromPathW failed\n");

    for (Has = 1; List && Has < 16; Has++)
    {
        if (!(Has & (SOURCE_LIST | SOURCE_VARIABLE)))
            continue;
        for (Valid = 0; Valid < 16; Valid++)
        {
            if (Valid & ~Has)
                continue;
            for (i = 0; i < ARRAYSIZE(Files); i++)
            {
                if (Valid & (1 << i))
                    CopyFileW(Module, Files[i], FALSE);
                else
                    DeleteFileW(Files[i]);
            }
            ok(WriteLink(Link, Base, List, Has), "Writing the shortcut failed with %lu\n", GetLastError());
            CComPtr<IShellLinkW> Loaded;
            hr = LoadLink(Link, &Loaded);
            ok(hr == S_OK, "has %x, valid %x: loading failed with 0x%lx\n", Has, Valid, hr);
            if (FAILED(hr))
                continue;
            Expected = GetExpectedSource(Has, Valid);
            hr = Loaded->Resolve(NULL, SLR_NO_UI | SLR_NOUPDATE | SLR_NOSEARCH | SLR_NOTRACK);
            ok(hr == (Expected ? S_OK : S_FALSE), "has %x, valid %x: Resolve returned 0x%lx\n", Has, Valid, hr);
            if (!Expected)
                continue;
            Path[0] = UNICODE_NULL;
            Loaded->GetPath(Path, ARRAYSIZE(Path), NULL, 0);
            for (i = 0; i < ARRAYSIZE(Files) && Expected != (1u << i); i++)
                ;
            ok(!_wcsicmp(Path, Files[i]), "has %x, valid %x: the target is %S\n", Has, Valid, Path);

            SHELLEXECUTEINFOW Info = { sizeof(Info) };
            Info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS;
            Info.lpFile = Link;
            Info.nShow = SW_HIDE;
            if (Valid != (Expected | (Has & ~(SOURCE_LIST | SOURCE_VARIABLE) & Valid)))
                continue;
            ok(ShellExecuteExW(&Info), "has %x, valid %x: ShellExecuteExW failed with %lu\n", Has, Valid, GetLastError());
            ok(Info.hProcess != NULL, "has %x, valid %x: no process\n", Has, Valid);
            if (!Info.hProcess)
                continue;
            Path[0] = UNICODE_NULL;
            DWORD Length = ARRAYSIZE(Path);
            QueryFullProcessImageNameW(Info.hProcess, 0, Path, &Length);
            ok(!_wcsicmp(Path, Files[i]), "has %x, valid %x: %S was started\n", Has, Valid, Path);
            WaitForSingleObject(Info.hProcess, INFINITE);
            CloseHandle(Info.hProcess);
        }
    }

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\w\\r", Base);
    ok_int(SHCreateDirectoryExW(NULL, Path, NULL), ERROR_SUCCESS);
    StringCchCatW(Path, ARRAYSIZE(Path), L"\\r.exe");
    ok(CopyFileW(Module, Path, FALSE), "CopyFileW failed with %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Files); i++)
        DeleteFileW(Files[i]);
    for (Has = SOURCE_LIST; Has <= (SOURCE_LIST | SOURCE_VARIABLE); Has++)
    {
        ok(WriteLink(Link, Base, List, Has | SOURCE_RELATIVE | WORK_FOLDER), "Writing the shortcut failed with %lu\n", GetLastError());
        TestResolve(Link, "program in the working folder", S_FALSE);
    }
    DeleteFileW(Path);
    PathRemoveFileSpecW(Path);
    ok(RemoveDirectoryW(Path), "RemoveDirectoryW failed with %lu\n", GetLastError());
    PathRemoveFileSpecW(Path);
    ok(RemoveDirectoryW(Path), "RemoveDirectoryW failed with %lu\n", GetLastError());

    ILFree(List);
    DeleteFileW(Link);
    for (i = 0; i < ARRAYSIZE(Files); i++)
    {
        DeleteFileW(Files[i]);
        PathRemoveFileSpecW(Files[i]);
        ok(RemoveDirectoryW(Files[i]), "RemoveDirectoryW failed with %lu\n", GetLastError());
    }
    SetEnvironmentVariableW(L"SELINKDIR", NULL);
    ok(RemoveDirectoryW(Base), "RemoveDirectoryW failed with %lu\n", GetLastError());
}

static void TestChangedVariable(PCWSTR Folder, PCWSTR Link)
{
    WCHAR Module[MAX_PATH], Long[MAX_PATH], Folders[2][MAX_PATH], Files[2][MAX_PATH], Path[MAX_PATH];
    HRESULT hr;
    UINT i;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    GetLongPathNameW(Folder, Long, ARRAYSIZE(Long));
    for (i = 0; i < 2; i++)
    {
        StringCchPrintfW(Folders[i], ARRAYSIZE(Folders[i]), L"%sselink-app%u", Long, i);
        StringCchPrintfW(Files[i], ARRAYSIZE(Files[i]), L"%s\\app.exe", Folders[i]);
        ok(CreateDirectoryW(Folders[i], NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
        ok(CopyFileW(Module, Files[i], FALSE), "CopyFileW failed with %lu\n", GetLastError());
    }
    SetEnvironmentVariableW(L"SELINKDIR", Folders[0]);
    hr = CreateLink(Link, L"%SELINKDIR%\\app.exe", L"");
    ok_hex(hr, S_OK);
    TestResolve(Link, "variable", S_OK);

    SetEnvironmentVariableW(L"SELINKDIR", Folders[1]);
    ok(DeleteFileW(Files[0]), "DeleteFileW failed with %lu\n", GetLastError());
    TestResolve(Link, "changed variable", S_OK);
    CComPtr<IShellLinkW> Loaded;
    if (SUCCEEDED(LoadLink(Link, &Loaded)))
    {
        Loaded->Resolve(NULL, SLR_NO_UI | SLR_NOUPDATE);
        Path[0] = UNICODE_NULL;
        Loaded->GetPath(Path, ARRAYSIZE(Path), NULL, 0);
        ok(!_wcsicmp(Path, Files[1]), "The target is %S\n", Path);
    }

    SetEnvironmentVariableW(L"SELINKDIR", Folders[1]);
    hr = CreateLink(Link, L"%SELINKDIR%\\app.exe", L"");
    ok_hex(hr, S_OK);
    SetEnvironmentVariableW(L"SELINKDIR", NULL);
    Loaded.Release();
    if (SUCCEEDED(LoadLink(Link, &Loaded)))
    {
        hr = Loaded->Resolve(NULL, SLR_NO_UI | SLR_NOUPDATE);
        Path[0] = UNICODE_NULL;
        Loaded->GetPath(Path, ARRAYSIZE(Path), NULL, 0);
        ok(hr == S_OK, "undefined variable: Resolve returned 0x%lx\n", hr);
        ok(!_wcsicmp(Path, Files[1]), "undefined variable: the target is %S\n", Path);
    }

    SetEnvironmentVariableW(L"SELINKDIR", Folders[1]);
    ok(DeleteFileW(Files[1]), "DeleteFileW failed with %lu\n", GetLastError());
    TestResolve(Link, "changed variable, missing program", S_FALSE);
    SetEnvironmentVariableW(L"SELINKDIR", NULL);
    for (i = 0; i < 2; i++)
        ok(RemoveDirectoryW(Folders[i]), "RemoveDirectoryW failed with %lu\n", GetLastError());
}

static void TestMissingVerb(PCWSTR Link, PCSTR Name, PCWSTR Verb, ULONG Mask)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    BOOL Success;

    Info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | Mask;
    Info.lpVerb = Verb;
    Info.lpFile = Link;
    Info.nShow = SW_SHOWMINNOACTIVE;
    SetLastError(0xdeadbeef);
    Success = ShellExecuteExW(&Info);
    ok(!Success, "%s, %S: ShellExecuteExW succeeded\n", Name, Verb ? Verb : L"default");
    ok(GetLastError() == ERROR_CANCELLED, "%s, %S: error %lu\n", Name, Verb ? Verb : L"default", GetLastError());
    ok((UINT_PTR)Info.hInstApp == SE_ERR_ACCESSDENIED, "%s, %S: hInstApp is %Iu\n", Name, Verb ? Verb : L"default", (UINT_PTR)Info.hInstApp);
    ok(Info.hProcess == NULL, "%s, %S: a process was returned\n", Name, Verb ? Verb : L"default");
    if (Info.hProcess)
        CloseHandle(Info.hProcess);
}

static UINT ExecuteWatched(SHELLEXECUTEINFOW *Info, PCSTR Name, DWORD ExpectedError, UINT ExpectedInstance)
{
    MESSAGE_WATCH Watch = { CreateEventW(NULL, TRUE, FALSE, NULL), 0 };
    DWORD Thread, Hooked = FALSE, Error;
    HANDLE Watcher;
    BOOL Success;

    s_Watch = &Watch;
    Watcher = CreateThread(NULL, 0, WatchMessages, NULL, 0, &Thread);
    ok(Watcher != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Watcher)
    {
        CloseHandle(Watch.Ready);
        return 0;
    }
    WaitForSingleObject(Watch.Ready, INFINITE);
    Info->nShow = SW_SHOWMINNOACTIVE;
    SetLastError(0xdeadbeef);
    Success = ShellExecuteExW(Info);
    Error = GetLastError();
    PostThreadMessageW(Thread, WM_QUIT, 0, 0);
    WaitForSingleObject(Watcher, INFINITE);
    GetExitCodeThread(Watcher, &Hooked);
    CloseHandle(Watcher);
    CloseHandle(Watch.Ready);
    ok(Hooked, "%s: SetWinEventHook failed\n", Name);
    ok(!Success, "%s: ShellExecuteExW succeeded\n", Name);
    ok(Error == ExpectedError, "%s: error %lu\n", Name, Error);
    ok((UINT_PTR)Info->hInstApp == ExpectedInstance, "%s: hInstApp is %Iu\n", Name, (UINT_PTR)Info->hInstApp);
    return Watch.Count;
}

static void TestMessages(PCWSTR Link, PCSTR Name, ULONG Mask)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info), SEE_MASK_NOASYNC | Mask };
    UINT Count;

    Info.lpFile = Link;
    Count = ExecuteWatched(&Info, Name, ERROR_CANCELLED, SE_ERR_ACCESSDENIED);
    ok(Count == 1, "%s: %u messages\n", Name, Count);
}

static void TestMissingItem(PCWSTR Path, PCSTR Name, DWORD Error)
{
    PIDLIST_ABSOLUTE List = SHSimpleIDListFromPath(Path);
    UINT i, Count;

    ok(List != NULL, "%s: no item list\n", Name);
    for (i = List ? 0 : 2; i < 4; i++)
    {
        SHELLEXECUTEINFOW Info = { sizeof(Info), SEE_MASK_NOASYNC | SEE_MASK_INVOKEIDLIST };
        BOOL Quiet = i & 1;
        DWORD Expected = i < 2 ? Error : ERROR_FILE_NOT_FOUND;

        if (i < 2)
            Info.lpIDList = List;
        else
            Info.lpFile = Path;
        if (Quiet)
            Info.fMask |= SEE_MASK_FLAG_NO_UI;
        winetest_push_context(i < 2 ? "list" : "path");
        Count = ExecuteWatched(&Info, Name, Quiet ? Expected : ERROR_CANCELLED, Expected);
        ok(Count == !Quiet, "%s: %u messages\n", Name, Count);
        winetest_pop_context();
    }
    ILFree(List);
}

static void TestBrokenProgram(PCWSTR Folder, PCWSTR Link)
{
    static const char Text[] = "This is not a program";
    static const ULONG Masks[] = { 0, SEE_MASK_INVOKEIDLIST };
    WCHAR Broken[MAX_PATH];
    DWORD Written;
    HANDLE File;
    HRESULT hr;
    UINT i, j;

    StringCchPrintfW(Broken, ARRAYSIZE(Broken), L"%sselink-broken.exe", Folder);
    File = CreateFileW(Broken, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    WriteFile(File, Text, sizeof(Text), &Written, NULL);
    CloseHandle(File);
    hr = CreateLink(Link, Broken, L"");
    ok_hex(hr, S_OK);
    for (i = 0; i < ARRAYSIZE(Masks); i++)
    {
        for (j = 0; j < 2; j++)
        {
            SHELLEXECUTEINFOW Info = { sizeof(Info), SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | Masks[i] };

            Info.lpFile = j ? Link : Broken;
            Info.nShow = SW_SHOWMINNOACTIVE;
            ok(!ShellExecuteExW(&Info), "mask %lx: the broken %s was started\n", Masks[i], j ? "shortcut" : "program");
            ok((UINT_PTR)Info.hInstApp <= 32, "mask %lx, %u: hInstApp is %Iu\n", Masks[i], j, (UINT_PTR)Info.hInstApp);
        }
    }
    DeleteFileW(Broken);
}

static void TestTargets(PCWSTR Folder)
{
    WCHAR Module[MAX_PATH], Target[MAX_PATH], Link[MAX_PATH];
    HRESULT hr;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%sselink-target.lnk", Folder);

    hr = CreateLink(Link, Module, L"");
    ok_hex(hr, S_OK);
    TestResolve(Link, "program", S_OK);
    TestClosedTarget(Folder, Link);
    TestChangedVariable(Folder, Link);
    TestSources(Folder);

    GetSystemDirectoryW(Target, ARRAYSIZE(Target));
    PathAppendW(Target, L"cmd");
    hr = CreateLink(Link, Target, L"/c exit");
    ok_hex(hr, S_OK);
    TestResolve(Link, "program without extension", S_OK);

    hr = CreateLink(Link, Module, L"");
    ok_hex(hr, S_OK);
    ok(MenuOffers(Link, CMF_NORMAL, L"runas"), "The menu has no runas\n");
    ok(MenuOffers(Link, CMF_DEFAULTONLY, L"open"), "The default menu has no open\n");
    ok(MenuOffers(Link, CMF_DEFAULTONLY, L"runas"), "The default menu has no runas\n");

    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%sselink-folder", Folder);
    ok(CreateDirectoryW(Target, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
    hr = CreateLink(Link, Target, L"");
    ok_hex(hr, S_OK);
    TestResolve(Link, "folder", S_OK);
    ok(RemoveDirectoryW(Target), "RemoveDirectoryW failed with %lu\n", GetLastError());
    TestResolve(Link, "missing folder", S_FALSE);
    TestMissingVerb(Link, "missing folder", NULL, 0);

    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%sselink-gone.exe", Folder);
    ok(CopyFileW(Module, Target, FALSE), "CopyFileW failed with %lu\n", GetLastError());
    hr = CreateLink(Link, Target, L"");
    ok_hex(hr, S_OK);
    ok(DeleteFileW(Target), "DeleteFileW failed with %lu\n", GetLastError());
    TestResolve(Link, "missing program", S_FALSE);
    TestMissingVerb(Link, "missing program", NULL, 0);
    TestMissingVerb(Link, "missing program", L"open", 0);
    TestMissingVerb(Link, "missing program", L"runas", 0);
    TestMissingVerb(Link, "missing program", NULL, SEE_MASK_NOCLOSEPROCESS);
    TestMissingVerb(Link, "missing program, menu", NULL, SEE_MASK_INVOKEIDLIST);
    TestMissingVerb(Link, "missing program, menu", L"open", SEE_MASK_INVOKEIDLIST);
    TestMessages(Link, "missing program", 0);
    TestMessages(Link, "missing program, menu", SEE_MASK_INVOKEIDLIST);
    TestMessages(Link, "missing program, process", SEE_MASK_NOCLOSEPROCESS);
    TestMissingItem(Target, "missing program", ERROR_FILE_NOT_FOUND);
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%sselink-nowhere\\gone.exe", Folder);
    TestMissingItem(Target, "program in a missing folder", ERROR_PATH_NOT_FOUND);
    ok_hex(InvokeLink(Link, "open"), HRESULT_FROM_WIN32(ERROR_CANCELLED));
    ok_hex(InvokeLink(Link, "runas"), HRESULT_FROM_WIN32(ERROR_CANCELLED));
    TestBrokenProgram(Folder, Link);
    DeleteFileW(Link);
}

static void TestClass(PCWSTR Folder)
{
    static const ULONG Masks[] = { SEE_MASK_CLASSNAME, SEE_MASK_CLASSKEY };
    WCHAR Module[MAX_PATH], Link[MAX_PATH], Text[MAX_PATH * 2];
    HANDLE Events[2];
    HKEY Key = NULL;
    HRESULT hr;
    UINT i;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%sselink-class.lnk", Folder);
    StringCchPrintfW(Text, ARRAYSIZE(Text), L"ShellExecuteLink child LiberNT-selink-%lu-link", GetCurrentProcessId());
    hr = CreateLink(Link, Module, Text);
    ok_hex(hr, S_OK);
    StringCchPrintfW(Text, ARRAYSIZE(Text), L"\"%s\" ShellExecuteLink child LiberNT-selink-%lu-class \"%%1\"", Module,
                     GetCurrentProcessId());
    ok_long(SHSetValueW(HKEY_CURRENT_USER, TEST_CLASS_KEY L"\\shell\\open\\command", NULL, REG_SZ, Text,
                        (lstrlenW(Text) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
    ok_long(RegOpenKeyExW(HKEY_CURRENT_USER, TEST_CLASS_KEY, 0, KEY_READ, &Key), ERROR_SUCCESS);

    StringCchPrintfW(Text, ARRAYSIZE(Text), L"LiberNT-selink-%lu-class", GetCurrentProcessId());
    Events[0] = CreateEventW(NULL, TRUE, FALSE, Text);
    StringCchPrintfW(Text, ARRAYSIZE(Text), L"LiberNT-selink-%lu-link", GetCurrentProcessId());
    Events[1] = CreateEventW(NULL, TRUE, FALSE, Text);
    ok(Events[0] != NULL && Events[1] != NULL, "CreateEventW failed with %lu\n", GetLastError());

    for (i = 0; i < 2 * ARRAYSIZE(Masks); i++)
    {
        SHELLEXECUTEINFOW Info = { sizeof(Info) };

        ResetEvent(Events[0]);
        ResetEvent(Events[1]);
        Info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI | Masks[i / 2] | (i & 1 ? SEE_MASK_NOCLOSEPROCESS : 0);
        Info.lpFile = Link;
        Info.lpClass = TEST_CLASS;
        Info.hkeyClass = Key;
        Info.nShow = SW_SHOWMINNOACTIVE;
        ok(ShellExecuteExW(&Info), "mask 0x%lx: ShellExecuteExW failed with %lu\n", Info.fMask, GetLastError());
        ok(WaitForMultipleObjects(2, Events, FALSE, 10000) == WAIT_OBJECT_0,
           "mask 0x%lx: the command of the class did not run\n", Info.fMask);
        if (Info.hProcess)
        {
            WaitForSingleObject(Info.hProcess, 10000);
            CloseHandle(Info.hProcess);
        }
    }

    CloseHandle(Events[0]);
    CloseHandle(Events[1]);
    RegCloseKey(Key);
    SHDeleteKeyW(HKEY_CURRENT_USER, TEST_CLASS_KEY);
    DeleteFileW(Link);
}

START_TEST(ShellExecuteLink)
{
    WCHAR Folder[MAX_PATH];
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc > 3 && !strcmp(argv[2], "child"))
    {
        HANDLE Event = OpenEventA(EVENT_MODIFY_STATE, FALSE, argv[3]);

        if (Event)
        {
            SetEvent(Event);
            CloseHandle(Event);
        }
        return;
    }

    CoInitialize(NULL);
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    TestVerb(Folder, NULL, L"default", TRUE);
    TestVerb(Folder, L"open", L"open", TRUE);
    TestVerb(Folder, L"OPEN", L"upper", TRUE);
    TestVerb(Folder, L"nosuchverb", L"unknown", FALSE);
    TestTargets(Folder);
    CoUninitialize();
}

START_TEST(ShellExecuteLinkClass)
{
    WCHAR Folder[MAX_PATH];

    CoInitialize(NULL);
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    TestClass(Folder);
    CoUninitialize();
}
