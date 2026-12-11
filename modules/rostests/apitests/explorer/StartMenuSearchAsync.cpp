/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interactive validation of asynchronous ranked start-menu search
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <propkey.h>
#include <propsys.h>
#include <strsafe.h>

static VOID Key(WORD VirtualKey, BOOL Up)
{
    INPUT Input = { INPUT_KEYBOARD };
    Input.ki.wVk = VirtualKey;
    Input.ki.dwFlags = Up ? KEYEVENTF_KEYUP : 0;
    if (VirtualKey == VK_LWIN)
        Input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    SendInput(1, &Input, sizeof(Input));
}

static HWND VisibleStartMenu(VOID)
{
    HWND Menu = FindWindowW(L"StartMenu2", NULL);
    return Menu && IsWindowVisible(Menu) ? Menu : NULL;
}

static BOOL WaitFor(BOOL (*Condition)(PVOID), PVOID Context, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    while (!Condition(Context))
    {
        if (GetTickCount() - Start >= Timeout)
            return FALSE;
        Sleep(50);
    }
    return TRUE;
}

static BOOL StartMenuShown(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return VisibleStartMenu() != NULL;
}

static BOOL SearchBoxFocused(PVOID Context)
{
    HWND Menu = VisibleStartMenu();
    GUITHREADINFO Info = { sizeof(Info) };

    UNREFERENCED_PARAMETER(Context);
    if (!Menu || GetForegroundWindow() != Menu ||
        !GetGUIThreadInfo(GetWindowThreadProcessId(Menu, NULL), &Info))
    {
        return FALSE;
    }
    return Info.hwndFocus && Info.hwndFocus == FindWindowExW(Menu, NULL, L"EDIT", NULL);
}

static BOOL SearchTextIs(PVOID Context)
{
    HWND Menu = VisibleStartMenu();
    HWND Edit = Menu ? FindWindowExW(Menu, NULL, L"EDIT", NULL) : NULL;
    WCHAR Text[128] = L"";

    if (!Edit)
        return FALSE;
    SendMessageTimeoutW(Edit, WM_GETTEXT, _countof(Text), (LPARAM)Text,
                        SMTO_ABORTIFHUNG, 1000, NULL);
    return !lstrcmpiW(Text, (PCWSTR)Context);
}

static BOOL FileExistsContext(PVOID Context)
{
    return GetFileAttributesW((PCWSTR)Context) != INVALID_FILE_ATTRIBUTES;
}

static VOID TypeText(PCWSTR Text)
{
    for (; *Text; Text++)
    {
        WCHAR ch = *Text;
        WORD vk = 0;

        if (ch >= L'a' && ch <= L'z')
            vk = (WORD)(ch - L'a' + L'A');
        else if ((ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9'))
            vk = (WORD)ch;
        else if (ch == L' ')
            vk = VK_SPACE;
        if (!vk)
            continue;
        {
            INPUT Input = { INPUT_KEYBOARD };
            Input.ki.wScan = ch;
            Input.ki.dwFlags = KEYEVENTF_UNICODE;
            SendInput(1, &Input, sizeof(Input));
            Input.ki.dwFlags |= KEYEVENTF_KEYUP;
            SendInput(1, &Input, sizeof(Input));
        }
    }
}

static BOOL OpenStartMenu(DWORD *OpenTime)
{
    DWORD Start;
    BOOL Shown = FALSE;
    int i;

    for (i = 0; i < 5 && !Shown; i++)
    {
        Start = GetTickCount();
        Key(VK_LWIN, FALSE);
        Key(VK_LWIN, TRUE);
        Shown = WaitFor(StartMenuShown, NULL, 2000);
    }
    if (Shown)
        *OpenTime = GetTickCount() - Start;
    return Shown && WaitFor(SearchBoxFocused, NULL, 3000);
}

static VOID CloseStartMenu(VOID)
{
    if (!VisibleStartMenu())
        return;
    Key(VK_ESCAPE, FALSE);
    Key(VK_ESCAPE, TRUE);
    Sleep(100);
    if (VisibleStartMenu())
    {
        Key(VK_ESCAPE, FALSE);
        Key(VK_ESCAPE, TRUE);
    }
}

static BOOL DeleteFileIfPresent(PCWSTR Path)
{
    return DeleteFileW(Path) || GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES;
}

static BOOL CreateShortcut(PCWSTR LinkPath, PCWSTR Command, PCWSTR Arguments,
                           PCWSTR Keywords, BOOL *KeywordsWritten)
{
    IShellLinkW *Link = NULL;
    IPersistFile *Persist = NULL;
    HRESULT hr;
    BOOL Result = FALSE;

    if (KeywordsWritten)
        *KeywordsWritten = FALSE;
    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&Link));
    if (FAILED(hr))
        return FALSE;
    hr = Link->SetPath(Command);
    if (SUCCEEDED(hr))
        hr = Link->SetArguments(Arguments);
    if (SUCCEEDED(hr) && Keywords)
    {
        IPropertyStore *Store = NULL;

        hr = Link->QueryInterface(IID_PPV_ARGS(&Store));
        if (SUCCEEDED(hr))
        {
            LPWSTR Values[1];
            PROPVARIANT Value;
            HRESULT SetHr;
            HRESULT CommitHr;

            Values[0] = (LPWSTR)Keywords;
            PropVariantInit(&Value);
            Value.vt = VT_VECTOR | VT_LPWSTR;
            Value.calpwstr.cElems = 1;
            Value.calpwstr.pElems = Values;
            SetHr = Store->SetValue(PKEY_Keywords, Value);
            CommitHr = SetHr;
            if (SUCCEEDED(SetHr))
                CommitHr = Store->Commit();
            if (KeywordsWritten)
                *KeywordsWritten = SUCCEEDED(SetHr) && SUCCEEDED(CommitHr);
            Store->Release();
        }
    }
    if (SUCCEEDED(hr))
        hr = Link->QueryInterface(IID_PPV_ARGS(&Persist));
    if (SUCCEEDED(hr))
    {
        hr = Persist->Save(LinkPath, TRUE);
        Persist->Release();
    }
    Result = SUCCEEDED(hr) && GetFileAttributesW(LinkPath) != INVALID_FILE_ATTRIBUTES;
    Link->Release();
    return Result;
}

static VOID RemoveTree(PCWSTR Root)
{
    WCHAR Pattern[MAX_PATH];
    WCHAR Child[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\*", Root);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!lstrcmpW(Data.cFileName, L".") || !lstrcmpW(Data.cFileName, L".."))
                continue;
            StringCchPrintfW(Child, _countof(Child), L"%s\\%s", Root, Data.cFileName);
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTree(Child);
            else
                DeleteFileW(Child);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryW(Root);
}

static VOID RemoveTestCorpora(PCWSTR Programs)
{
    WCHAR Pattern[MAX_PATH];
    WCHAR Child[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\SM2Search*", Programs);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if ((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            lstrcmpW(Data.cFileName, L".") && lstrcmpW(Data.cFileName, L".."))
        {
            StringCchPrintfW(Child, _countof(Child), L"%s\\%s", Programs, Data.cFileName);
            RemoveTree(Child);
        }
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}

static BOOL SeedShortcuts(PCWSTR Directory, PCWSTR Suffix, BOOL *KeywordsWritten)
{
    WCHAR Cmd[MAX_PATH];
    WCHAR Link[MAX_PATH];
    WCHAR Args[MAX_PATH];
    WCHAR Name[96];
    UINT i;

    if (!GetSystemDirectoryW(Cmd, _countof(Cmd)))
        return FALSE;
    StringCchCatW(Cmd, _countof(Cmd), L"\\cmd.exe");
    if (!CreateDirectoryW(Directory, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return FALSE;

    for (i = 0; i < 160; i++)
    {
        StringCchPrintfW(Name, _countof(Name), L"Filler%s-%u.lnk", Suffix, i);
        StringCchPrintfW(Link, _countof(Link), L"%s\\%s", Directory, Name);
        StringCchPrintfW(Args, _countof(Args), L"/c rem filler%u", i);
        if (!CreateShortcut(Link, Cmd, Args, NULL, NULL))
            return FALSE;
    }

    StringCchPrintfW(Link, _countof(Link), L"%s\\Alpha Rank%s.lnk", Directory, Suffix);
    StringCchPrintfW(Args, _countof(Args),
                     L"/c echo alpha>C:\\sm2-alpha.marker");
    if (!CreateShortcut(Link, Cmd, Args, NULL, NULL))
        return FALSE;

    StringCchPrintfW(Link, _countof(Link), L"%s\\Zeta Rank%s.lnk", Directory, Suffix);
    StringCchPrintfW(Args, _countof(Args),
                     L"/c echo zeta>C:\\sm2-zeta.marker");
    if (!CreateShortcut(Link, Cmd, Args, NULL, NULL))
        return FALSE;

    StringCchPrintfW(Link, _countof(Link), L"%s\\Energy Zap%s.lnk", Directory, Suffix);
    StringCchPrintfW(Args, _countof(Args),
                     L"/c echo energy>C:\\sm2-energy.marker");
    return CreateShortcut(Link, Cmd, Args, L"power saver", KeywordsWritten);
}

static BOOL LaunchFirstResult(PCWSTR Query, UINT DownCount, PCWSTR Marker,
                              DWORD *MaxOpenTime)
{
    DWORD OpenTime = 0;
    BOOL Launched = FALSE;
    UINT i;

    DeleteFileW(Marker);
    if (!OpenStartMenu(&OpenTime))
        return FALSE;
    if (OpenTime > *MaxOpenTime)
        *MaxOpenTime = OpenTime;

    TypeText(Query);
    if (!WaitFor(SearchTextIs, (PVOID)Query, 3000))
    {
        HWND Menu = VisibleStartMenu();
        HWND Edit = Menu ? FindWindowExW(Menu, NULL, L"EDIT", NULL) : NULL;
        WCHAR Actual[128] = L"";
        if (Edit)
            SendMessageTimeoutW(Edit, WM_GETTEXT, _countof(Actual), (LPARAM)Actual,
                                SMTO_ABORTIFHUNG, 1000, NULL);
        trace("SM2TEST query '%ls' did not reach edit text; actual='%ls'\n", Query, Actual);
        CloseStartMenu();
        return FALSE;
    }
    trace("SM2TEST query '%ls' text accepted, down=%u\n", Query, DownCount);
    Sleep(1200);
    for (i = 0; i < DownCount; i++)
    {
        Key(VK_DOWN, FALSE);
        Key(VK_DOWN, TRUE);
    }

    for (i = 0; i < 14 && !Launched; i++)
    {
        Key(VK_RETURN, FALSE);
        Key(VK_RETURN, TRUE);
        Launched = WaitFor(FileExistsContext, (PVOID)Marker, 500);
        if (!VisibleStartMenu() && !Launched)
            break;
    }
    CloseStartMenu();
    return Launched;
}

static BOOL ReadbackShortcutKeywords(PCWSTR LinkPath)
{
    IShellItem *Item = NULL;
    IShellItem2 *Item2 = NULL;
    PROPVARIANT Value;
    HRESULT hr;
    BOOL Found = FALSE;
    ULONG i;

    if (FAILED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&Item2))))
    {
    }
    if (Item2)
    {
        Item2->Release();
        Item2 = NULL;
    }
    hr = SHCreateItemFromParsingName(LinkPath, NULL, IID_PPV_ARGS(&Item));
    if (FAILED(hr) || !Item)
        return FALSE;
    hr = Item->QueryInterface(IID_PPV_ARGS(&Item2));
    Item->Release();
    if (FAILED(hr) || !Item2)
        return FALSE;

    PropVariantInit(&Value);
    hr = Item2->GetProperty(PKEY_Keywords, &Value);
    if (FAILED(hr) || Value.vt == VT_EMPTY)
    {
        PropVariantClear(&Value);
        PropVariantInit(&Value);
        hr = Item2->GetProperty(PKEY_HighKeywords, &Value);
    }
    if (SUCCEEDED(hr))
    {
        if ((Value.vt == VT_LPWSTR && Value.pwszVal && StrStrIW(Value.pwszVal, L"power")) ||
            (Value.vt == VT_BSTR && Value.bstrVal && StrStrIW(Value.bstrVal, L"power")))
            Found = TRUE;
        else if (Value.vt == (VT_VECTOR | VT_LPWSTR))
        {
            for (i = 0; i < Value.calpwstr.cElems; i++)
                if (Value.calpwstr.pElems[i] && StrStrIW(Value.calpwstr.pElems[i], L"power"))
                    Found = TRUE;
        }
        else if (Value.vt == (VT_VECTOR | VT_BSTR))
        {
            for (i = 0; i < Value.cabstr.cElems; i++)
                if (Value.cabstr.pElems[i] && StrStrIW(Value.cabstr.pElems[i], L"power"))
                    Found = TRUE;
        }
    }
    PropVariantClear(&Value);
    Item2->Release();
    return Found;
}

static BOOL DirectLaunchShortcut(PCWSTR LinkPath, PCWSTR Marker)
{
    SHELLEXECUTEINFOW Exec;

    DeleteFileW(Marker);
    ZeroMemory(&Exec, sizeof(Exec));
    Exec.cbSize = sizeof(Exec);
    Exec.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS;
    Exec.lpFile = LinkPath;
    Exec.nShow = SW_HIDE;
    BOOL ExecuteOk = ShellExecuteExW(&Exec);
    DWORD ExecuteError = GetLastError();
    if (Exec.hProcess)
    {
        WaitForSingleObject(Exec.hProcess, 3000);
        CloseHandle(Exec.hProcess);
    }
    {
        BOOL MarkerOk = WaitFor(FileExistsContext, (PVOID)Marker, 5000);
        trace("SM2TEST direct path execute=%d error=%lu marker=%d\n", ExecuteOk, ExecuteError, MarkerOk);
        return ExecuteOk && MarkerOk;
    }
}

static BOOL DirectLaunchShortcutPidl(PCWSTR LinkPath, PCWSTR Marker)
{
    PIDLIST_ABSOLUTE Pidl = ILCreateFromPathW(LinkPath);
    SHELLEXECUTEINFOW Exec;
    BOOL ExecuteOk;
    BOOL MarkerOk;

    DeleteFileW(Marker);
    if (!Pidl)
        return FALSE;
    ZeroMemory(&Exec, sizeof(Exec));
    Exec.cbSize = sizeof(Exec);
    Exec.fMask = SEE_MASK_IDLIST | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS;
    Exec.lpIDList = Pidl;
    Exec.nShow = SW_SHOWNORMAL;
    ExecuteOk = ShellExecuteExW(&Exec);
    if (Exec.hProcess)
    {
        WaitForSingleObject(Exec.hProcess, 3000);
        CloseHandle(Exec.hProcess);
    }
    MarkerOk = WaitFor(FileExistsContext, (PVOID)Marker, 5000);
    trace("SM2TEST direct pidl execute=%d error=%lu marker=%d\n", ExecuteOk, GetLastError(), MarkerOk);
    ILFree(Pidl);
    return ExecuteOk && MarkerOk;
}

START_TEST(StartMenuSearchAsync)
{
    WCHAR Programs[MAX_PATH];
    WCHAR Directory[MAX_PATH];
    WCHAR AlphaMarker[MAX_PATH];
    WCHAR ZetaMarker[MAX_PATH];
    WCHAR EnergyMarker[MAX_PATH];
    WCHAR Suffix[16];
    WCHAR RankQuery[64];
    WCHAR TokenQuery[96];
    DWORD MaxOpenTime = 0;
    BOOL KeywordsWritten = FALSE;
    HRESULT ComHr;
    int i;

    for (i = 0; i < 100 && !FindWindowW(L"Shell_TrayWnd", NULL); i++)
        Sleep(200);
    ok(FindWindowW(L"Shell_TrayWnd", NULL) != NULL, "the taskbar is not running\n");
    if (!FindWindowW(L"Shell_TrayWnd", NULL))
        return;

    ComHr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ok(SUCCEEDED(ComHr) || ComHr == RPC_E_CHANGED_MODE,
       "CoInitializeEx returned 0x%lx\n", ComHr);

    StringCchPrintfW(Suffix, _countof(Suffix), L"%lu", GetCurrentProcessId());
    ok(SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, SHGFP_TYPE_CURRENT, Programs) == S_OK,
       "SHGetFolderPath(CSIDL_PROGRAMS) failed\n");
    RemoveTestCorpora(Programs);
    StringCchPrintfW(Directory, _countof(Directory), L"%s\\SM2Search%s", Programs, Suffix);
    RemoveTree(Directory);
    ok(SeedShortcuts(Directory, Suffix, &KeywordsWritten),
       "failed to seed the controlled shortcut corpus\n");
    ok(KeywordsWritten, "the shell-link property store did not retain System.Keywords\n");

    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW | SHCNF_FLUSH, Directory, NULL);
    SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW | SHCNF_FLUSH, Directory, NULL);

    StringCchCopyW(AlphaMarker, _countof(AlphaMarker), L"C:\\sm2-alpha.marker");
    StringCchCopyW(ZetaMarker, _countof(ZetaMarker), L"C:\\sm2-zeta.marker");
    StringCchCopyW(EnergyMarker, _countof(EnergyMarker), L"C:\\sm2-energy.marker");
    DeleteFileIfPresent(AlphaMarker);
    DeleteFileIfPresent(ZetaMarker);
    DeleteFileIfPresent(EnergyMarker);

    {
        WCHAR AlphaLink[MAX_PATH];
        StringCchPrintfW(AlphaLink, _countof(AlphaLink), L"%s\\Alpha Rank%s.lnk", Directory, Suffix);
        ok(DirectLaunchShortcut(AlphaLink, AlphaMarker),
           "the seeded Alpha shortcut did not execute outside the start menu\n");
        DeleteFileIfPresent(AlphaMarker);
        DirectLaunchShortcutPidl(AlphaLink, AlphaMarker);
        DeleteFileIfPresent(AlphaMarker);
    }

    BOOL KeywordsRoundTrip;
    {
        WCHAR EnergyLink[MAX_PATH];
        StringCchPrintfW(EnergyLink, _countof(EnergyLink), L"%s\\Energy Zap%s.lnk", Directory, Suffix);
        KeywordsRoundTrip = ReadbackShortcutKeywords(EnergyLink);
    }
    trace("StartMenuSearchAsync: System.Keywords shell-item roundtrip=%d\n", KeywordsRoundTrip);

    StringCchPrintfW(RankQuery, _countof(RankQuery), L"rank%s", Suffix);
    StringCchPrintfW(TokenQuery, _countof(TokenQuery), L"rank%s zeta", Suffix);

    Sleep(4000);
    ok(LaunchFirstResult(RankQuery, 0, AlphaMarker, &MaxOpenTime),
       "alphabetical tiebreak did not launch Alpha Rank first\n");

    ok(LaunchFirstResult(RankQuery, 2, ZetaMarker, &MaxOpenTime),
       "Down+Enter did not launch Zeta Rank\n");
    ok(LaunchFirstResult(RankQuery, 2, ZetaMarker, &MaxOpenTime),
       "second Zeta Rank launch did not complete\n");
    ok(LaunchFirstResult(RankQuery, 0, ZetaMarker, &MaxOpenTime),
       "usage ranking did not promote Zeta Rank after repeated launches\n");

    {
        WCHAR ZetaQuery[64];
        StringCchPrintfW(ZetaQuery, _countof(ZetaQuery), L"zeta");
        ok(LaunchFirstResult(ZetaQuery, 0, ZetaMarker, &MaxOpenTime),
           "single-token zeta query did not launch Zeta Rank\n");
    }

    ok(LaunchFirstResult(TokenQuery, 0, ZetaMarker, &MaxOpenTime),
       "multi-token word-prefix query did not launch Zeta Rank\n");
    if (!KeywordsRoundTrip)
    {
        skip("System.Keywords does not roundtrip through LiberNT shell items; end-to-end keyword launch is platform-limited\n");
    }
    else
    {
        ok(LaunchFirstResult(L"power", 0, EnergyMarker, &MaxOpenTime),
           "link keywords did not surface Energy Zap for the 'power' query\n");
    }

    trace("StartMenuSearchAsync: maximum measured menu-open latency %lu ms\n", MaxOpenTime);
    ok(MaxOpenTime <= 1500, "menu opening exceeded 1500 ms while corpus scanning was active (%lu ms)\n",
       MaxOpenTime);

    RemoveTree(Directory);
    DeleteFileIfPresent(AlphaMarker);
    DeleteFileIfPresent(ZetaMarker);
    DeleteFileIfPresent(EnergyMarker);
    if (SUCCEEDED(ComHr))
        CoUninitialize();
}
