/*
 * PROJECT:     LiberNT Terminal unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the environment inherited by new terminal tabs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "terminal.h"
#include <userenv.h>
#include <apitest.h>

static std::wstring UserPath()
{
    HANDLE token;
    LPVOID block;
    std::wstring path;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &token))
        return path;
    if (CreateEnvironmentBlock(&block, token, FALSE))
    {
        for (PCWSTR p = (PCWSTR)block; *p; p += wcslen(p) + 1)
        {
            if (!_wcsnicmp(p, L"Path=", 5))
            {
                path = p + 5;
                break;
            }
        }
        DestroyEnvironmentBlock(block);
    }
    CloseHandle(token);
    return path;
}

static std::wstring Variable(PCWSTR name)
{
    DWORD length = GetEnvironmentVariableW(name, NULL, 0);
    std::vector<WCHAR> buffer(length);
    if (!length || GetEnvironmentVariableW(name, buffer.data(), length) != length - 1)
        return L"";
    return buffer.data();
}

class TestWindow : public TerminalWindow
{
public:
    TestWindow()
    {
        m_hwnd = CreateWindowW(L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    }

    ~TestWindow()
    {
        if (m_hwnd)
            DestroyWindow(m_hwnd);
    }

    using TerminalWindow::HandleMessage;
};

static void CheckTab(TestWindow &window, const Profile &profile, PCWSTR section, PCWSTR expected)
{
    Session session(1, profile, 80, 25);
    std::wstring error;
    MSG msg;

    ok(SetEnvironmentVariableW(L"LntTerminalExpectedPath", expected), "Cannot set expected PATH\n");
    window.HandleMessage(WM_SETTINGCHANGE, 0, (LPARAM)section);
    ok(Variable(L"Path") == expected, "Unexpected PATH after %ls\n", section);
    bool started = session.Start(window.Window(), L"", L"", &error);
    ok(started, "Cannot start tab: %ls\n", error.c_str());
    if (!started)
        return;

    BOOL received = GetMessageW(&msg, window.Window(), WM_SESSION_EXITED, WM_SESSION_EXITED);
    ok(received > 0 && msg.wParam == session.Id(), "Missing tab exit message\n");
    if (received > 0)
        ok(msg.lParam == 0, "Tab after %ls returned %ld\n", section, (LONG)msg.lParam);
}

START_TEST(Environment)
{
    char **args;
    if (winetest_get_mainargs(&args) >= 3 && !strcmp(args[2], "child"))
        ExitProcess(Variable(L"Path") == Variable(L"LntTerminalExpectedPath") ? 0 : 1);

    const WCHAR stale[] = L"C:\\LntTerminalStale";
    std::wstring path = UserPath();
    WCHAR exe[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL, exe, ARRAYSIZE(exe));
    ok(!path.empty() && path != stale, "No distinct user PATH\n");
    ok(length && length < ARRAYSIZE(exe), "Cannot locate test executable\n");
    if (path.empty() || path == stale || !length || length >= ARRAYSIZE(exe))
        return;

    LPWCH saved = GetEnvironmentStringsW();
    ok(saved != NULL, "Cannot save environment\n");
    if (!saved)
        return;

    TestWindow window;
    ok(window.Window() != NULL, "Cannot create message window: %lu\n", GetLastError());
    if (window.Window())
    {
        Profile profile;
        profile.CommandLine = std::wstring(L"\"") + exe + L"\" Environment child";
        ok(SetEnvironmentVariableW(L"Path", stale), "Cannot set stale PATH\n");
        window.HandleMessage(WM_SETTINGCHANGE, 0, 0);
        ok(UserPath() == path, "The fresh user block took the stale PATH\n");
        CheckTab(window, profile, L"intl", stale);
        CheckTab(window, profile, L"Environment", path.c_str());
        CheckTab(window, profile, L"environment", path.c_str());
    }
    ok(SetEnvironmentStringsW(saved), "Cannot restore environment\n");
    FreeEnvironmentStringsW(saved);
}
