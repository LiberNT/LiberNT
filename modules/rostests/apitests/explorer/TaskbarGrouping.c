/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Classic taskbar button grouping and labels
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

static UINT IconRequests;

static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_GETICON)
    {
        ++IconRequests;
        return (LRESULT)LoadIcon(NULL, IDI_APPLICATION);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static BOOL CALLBACK FindTaskToolbar(HWND window, LPARAM parameter)
{
    WCHAR name[32];
    HWND *toolbar = (HWND *)parameter;

    if (GetClassNameW(window, name, ARRAYSIZE(name)) &&
        !lstrcmpW(name, L"MSTaskSwWClass"))
    {
        *toolbar = FindWindowExW(window, NULL, TOOLBARCLASSNAMEW, NULL);
        if (*toolbar)
            return FALSE;
    }
    return TRUE;
}

static INT ButtonCount(HWND toolbar)
{
    DWORD_PTR count;

    if (!SendMessageTimeoutW(toolbar, TB_BUTTONCOUNT, 0, 0, SMTO_ABORTIFHUNG, 500, &count))
        return -1;
    return count;
}

static INT LabelLength(HWND toolbar, INT command)
{
    DWORD_PTR length;

    if (!SendMessageTimeoutW(toolbar, TB_GETBUTTONTEXTW, command, 0, SMTO_ABORTIFHUNG, 500, &length))
        return -1;
    return (INT)length;
}

static INT WaitForButtonCount(HWND toolbar, INT expected, BOOL settle)
{
    ULONGLONG start = GetTickCount64();
    INT count;
    MSG message;

    do
    {
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        count = ButtonCount(toolbar);
        if (!settle && count == expected)
            break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
    } while (GetTickCount64() - start < 2000);

    return count;
}

static BOOL GetMarkerColor(HWND toolbar, DWORD timeout, COLORREF *color)
{
    DWORD_PTR result;

    if (!SendMessageTimeoutW(toolbar, TB_GETINSERTMARKCOLOR, 0, 0, SMTO_ABORTIFHUNG, timeout, &result))
        return FALSE;
    *color = (COLORREF)result;
    return TRUE;
}

static BOOL WaitForMarker(HWND toolbar, COLORREF wanted, ULONGLONG start, DWORD timeout)
{
    COLORREF color;
    ULONGLONG elapsed;
    MSG message;
    BOOL dispatched;

    for (;;)
    {
        elapsed = GetTickCount64() - start;
        if (elapsed >= timeout)
            return FALSE;
        dispatched = PeekMessageW(&message, NULL, 0, 0, PM_REMOVE);
        if (dispatched)
            DispatchMessageW(&message);
        else if (!GetMarkerColor(toolbar, (DWORD)(timeout - elapsed), &color))
            return FALSE;
        else if (color == wanted)
            return TRUE;
    }
}

/* The taskbar handles posted messages in order, so one posted now follows all the pending ones. */
static BOOL FinishTaskbarUpdates(HWND toolbar, DWORD timeout)
{
    const ULONGLONG start = GetTickCount64();
    COLORREF original;
    BOOL applied, restoring;

    if (!GetMarkerColor(toolbar, timeout, &original) ||
        !PostMessageW(toolbar, TB_SETINSERTMARKCOLOR, 0, original ^ 1))
    {
        return FALSE;
    }
    applied = WaitForMarker(toolbar, original ^ 1, start, timeout);
    restoring = PostMessageW(toolbar, TB_SETINSERTMARKCOLOR, 0, original);
    return applied && restoring && WaitForMarker(toolbar, original, start, timeout);
}

typedef struct
{
    HANDLE ready, finish;
    HWND window;
} SILENT_TOOLBAR;

static DWORD WINAPI SilentToolbarThread(PVOID parameter)
{
    SILENT_TOOLBAR *toolbar = parameter;

    toolbar->window = CreateWindowExW(0, L"Static", NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    SetEvent(toolbar->ready);
    WaitForSingleObject(toolbar->finish, INFINITE);
    if (toolbar->window)
        DestroyWindow(toolbar->window);
    return 0;
}

static struct
{
    enum { MARKER_IGNORE, MARKER_HOLD, MARKER_FLOOD, MARKER_APPLY } mode;
    COLORREF color, held;
    UINT holding;
} Marker;

static LRESULT CALLBACK MarkerProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == TB_GETINSERTMARKCOLOR)
        return Marker.color;
    if (message == TB_SETINSERTMARKCOLOR && Marker.mode == MARKER_HOLD)
    {
        Marker.held = (COLORREF)lParam;
        Marker.holding++;
    }
    if (message == TB_SETINSERTMARKCOLOR && Marker.mode == MARKER_APPLY)
        Marker.color = (COLORREF)lParam;
    if ((message == TB_SETINSERTMARKCOLOR || message == WM_APP) && Marker.mode == MARKER_FLOOD)
        PostMessageW(hwnd, WM_APP, 0, 0);
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static void DispatchPending(HWND window)
{
    MSG message;

    while (PeekMessageW(&message, window, 0, 0, PM_REMOVE))
        DispatchMessageW(&message);
}

static void TestFinishTaskbarUpdates(void)
{
    SILENT_TOOLBAR silent = { CreateEventW(NULL, TRUE, FALSE, NULL), CreateEventW(NULL, TRUE, FALSE, NULL), NULL };
    HANDLE thread = NULL;
    HWND window = CreateWindowExW(0, L"Static", NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);

    ok(window != NULL, "could not create a window: %lu\n", GetLastError());
    if (window)
    {
        SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)MarkerProc);
        Marker.mode = MARKER_IGNORE;
        ok(!FinishTaskbarUpdates(window, 100), "a toolbar that ignores the marker was accepted\n");
        DispatchPending(window);

        Marker.mode = MARKER_HOLD;
        ok(!FinishTaskbarUpdates(window, 100), "a toolbar that holds the marker back was accepted\n");
        ok(Marker.holding == 1, "the toolbar holds %u markers back\n", Marker.holding);
        Marker.mode = MARKER_APPLY;
        SendMessageW(window, TB_SETINSERTMARKCOLOR, 0, Marker.held);
        DispatchPending(window);
        ok(Marker.color == 0, "a marker applied after the timeout leaves the color %#lx\n", Marker.color);

        Marker.mode = MARKER_FLOOD;
        ok(!FinishTaskbarUpdates(window, 100), "a toolbar that never finishes its messages was accepted\n");
        Marker.mode = MARKER_APPLY;
        DispatchPending(window);

        ok(FinishTaskbarUpdates(window, 30000), "a toolbar that applies the marker was refused\n");
        DestroyWindow(window);
        ok(!FinishTaskbarUpdates(window, 30000), "a toolbar that is gone was accepted\n");
    }

    if (silent.ready && silent.finish)
        thread = CreateThread(NULL, 0, SilentToolbarThread, &silent, 0, NULL);
    ok(thread != NULL, "could not start the thread of the silent toolbar: %lu\n", GetLastError());
    if (thread)
    {
        WaitForSingleObject(silent.ready, INFINITE);
        ok(silent.window != NULL, "could not create the silent toolbar\n");
        if (silent.window)
            ok(!FinishTaskbarUpdates(silent.window, 100), "a toolbar that does not answer was accepted\n");
        SetEvent(silent.finish);
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
    }
    if (silent.ready)
        CloseHandle(silent.ready);
    if (silent.finish)
        CloseHandle(silent.finish);
}

static void SetGrouping(HWND tray, HWND toolbar, INT initial, INT titleLength, HKEY key, DWORD grouping)
{
    DWORD_PTR result;
    DWORD level;
    LSTATUS status;
    LRESULT sent;
    INT length;

    level = grouping ? 0 : 2;
    status = RegSetValueExW(key, L"TaskbarGlomLevel", 0, REG_DWORD, (const BYTE *)&level, sizeof(level));
    ok(status == ERROR_SUCCESS, "setting grouping to %lu failed: %ld\n", grouping, status);
    if (status != ERROR_SUCCESS)
        return;

    /* Allow the tray to send messages back to our window while handling the notification. */
    if (!FinishTaskbarUpdates(toolbar, 30000))
    {
        ok(FALSE, "the taskbar did not finish its updates before grouping %lu\n", grouping);
        return;
    }
    IconRequests = 0;
    sent = SendMessageTimeoutW(tray, WM_SETTINGCHANGE, 0, (LPARAM)L"TraySettings", SMTO_ABORTIFHUNG, 4000, &result);
    ok(sent, "the tray did not process the settings notification for grouping %lu\n", grouping);
    ok(!IconRequests, "grouping %lu requested the test window's icon %u times\n", grouping, IconRequests);
    ok(ButtonCount(toolbar) == initial + 1, "grouping %lu changed the single-window button count\n", grouping);
    length = LabelLength(toolbar, initial);
    ok(length == (grouping ? 0 : titleLength), "grouping %lu gave label length %d\n", grouping, length);
}

static void TestLiveGrouping(HWND tray, HWND toolbar, INT initial, INT titleLength, DWORD grouping)
{
    static const WCHAR explorer[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer";
    static const WCHAR *const subkeys[] = { NULL, L"Advanced", L"StuckRects2" };
    /* Explorer saves these preferences together when processing TraySettings. */
    struct
    {
        UINT key;
        PCWSTR name;
        DWORD type, size;
        BYTE data[256];
        BOOL present;
    } values[] =
    {
        { 0, L"EnableAutotray" }, { 1, L"PreferDateOverWeekday" }, { 1, L"ShowSeconds" },
        { 1, L"TaskbarGlomLevel" }, { 1, L"TaskbarSmallIcons" }, { 1, L"TaskbarSd" }, { 2, L"Settings" }
    };
    HKEY keys[ARRAYSIZE(subkeys)] = { NULL };
    DWORD dispositions[ARRAYSIZE(subkeys)] = { 0 };
    LSTATUS status;
    UINT i;

    status = RegOpenKeyExW(HKEY_CURRENT_USER, explorer, 0, KEY_READ | KEY_WRITE, &keys[0]);
    if (status != ERROR_SUCCESS)
    {
        skip("could not open Explorer preferences for the live toggle: %ld\n", status);
        return;
    }
    for (i = 1; i < ARRAYSIZE(keys); ++i)
    {
        status = RegCreateKeyExW(keys[0], subkeys[i], 0, NULL, 0, KEY_READ | KEY_WRITE, NULL,
                                 &keys[i], &dispositions[i]);
        if (status != ERROR_SUCCESS)
        {
            skip("could not open preference key %s: %ld\n", wine_dbgstr_w(subkeys[i]), status);
            goto cleanup;
        }
    }
    for (i = 0; i < ARRAYSIZE(values); ++i)
    {
        values[i].size = sizeof(values[i].data);
        status = RegQueryValueExW(keys[values[i].key], values[i].name, NULL, &values[i].type,
                                  values[i].data, &values[i].size);
        if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
        {
            skip("could not save preference %s: %ld\n", wine_dbgstr_w(values[i].name), status);
            goto cleanup;
        }
        values[i].present = (status == ERROR_SUCCESS);
    }

    SetGrouping(tray, toolbar, initial, titleLength, keys[1], !grouping);
    SetGrouping(tray, toolbar, initial, titleLength, keys[1], grouping);
    for (i = 0; i < ARRAYSIZE(values); ++i)
    {
        if (values[i].present)
            status = RegSetValueExW(keys[values[i].key], values[i].name, 0, values[i].type,
                                    values[i].data, values[i].size);
        else
        {
            status = RegDeleteValueW(keys[values[i].key], values[i].name);
            if (status == ERROR_FILE_NOT_FOUND)
                status = ERROR_SUCCESS;
        }
        ok(status == ERROR_SUCCESS, "could not restore preference %s: %ld\n", wine_dbgstr_w(values[i].name), status);
    }

cleanup:
    for (i = 1; i < ARRAYSIZE(keys); ++i)
    {
        if (dispositions[i] == REG_CREATED_NEW_KEY)
        {
            DWORD children, entries;
            status = RegQueryInfoKeyW(keys[i], NULL, NULL, NULL, &children, NULL, NULL, &entries, NULL, NULL, NULL, NULL);
            if (status == ERROR_SUCCESS && !children && !entries)
                status = RegDeleteKeyW(keys[0], subkeys[i]);
            ok(status == ERROR_SUCCESS, "could not clean up preference key %s: %ld\n", wine_dbgstr_w(subkeys[i]), status);
        }
        if (keys[i])
            RegCloseKey(keys[i]);
    }
    RegCloseKey(keys[0]);
}

START_TEST(TaskbarGrouping)
{
    static const WCHAR class_name[] = L"ExplorerApiTestTaskbarGrouping";
    static const WCHAR first_title[] = L"Taskbar Grouping A";
    static const WCHAR second_title[] = L"Taskbar Grouping Second";
    static const WCHAR key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL), toolbar = NULL, first, second = NULL;
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSW klass = {0};
    DWORD grouping, level = 0, size = sizeof(level);
    INT initial, count, expected;
    LSTATUS status;
    char **argv;
    BOOL toggle = winetest_get_mainargs(&argv) >= 3 && !strcmp(argv[2], "toggle");

    TestFinishTaskbarUpdates();

    if (!winetest_interactive || !tray || IsThemeActive())
    {
        skip("an interactive Classic taskbar is required\n");
        return;
    }

    EnumChildWindows(tray, FindTaskToolbar, (LPARAM)&toolbar);
    if (!toolbar)
    {
        win_skip("the taskbar uses a different control\n");
        return;
    }

    status = RegGetValueW(HKEY_CURRENT_USER, key, L"TaskbarGlomLevel", RRF_RT_REG_DWORD, NULL, &level, &size);
    if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
    {
        skip("could not read the taskbar grouping setting: %ld\n", status);
        return;
    }

    grouping = status == ERROR_FILE_NOT_FOUND || level == 0 || level > 2;
    initial = ButtonCount(toolbar);
    ok(initial >= 0, "could not read the taskbar button count\n");
    if (initial < 0)
        return;

    klass.lpfnWndProc = WindowProc;
    klass.hInstance = instance;
    klass.lpszClassName = class_name;
    if (!RegisterClassW(&klass))
    {
        ok(0, "could not register the test window class: %lu\n", GetLastError());
        return;
    }

    first = CreateWindowExW(WS_EX_APPWINDOW, class_name, first_title,
                            WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 280, 160,
                            NULL, NULL, instance, NULL);
    ok(first != NULL, "could not create the first window: %lu\n", GetLastError());
    if (first)
    {
        count = WaitForButtonCount(toolbar, initial + 1, FALSE);
        ok(count == initial + 1, "first window changed the count from %d to %d\n", initial, count);
        ok(LabelLength(toolbar, initial) == (grouping ? 0 : lstrlenW(first_title)),
           "wrong label length for the first window with grouping %lu\n", grouping);
        if (toggle && count == initial + 1)
            TestLiveGrouping(tray, toolbar, initial, lstrlenW(first_title), grouping);

        second = CreateWindowExW(WS_EX_APPWINDOW, class_name, second_title,
                                 WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 280, 160,
                                 NULL, NULL, instance, NULL);
        ok(second != NULL, "could not create the second window: %lu\n", GetLastError());
        if (second)
        {
            expected = initial + (grouping ? 1 : 2);
            count = WaitForButtonCount(toolbar, expected, grouping != 0);
            ok(count == expected, "grouping %lu with two windows: expected %d buttons, got %d\n",
               grouping, expected, count);
            ok(LabelLength(toolbar, initial) == (grouping ? 0 : lstrlenW(first_title)),
               "wrong label length for the first button with two windows and grouping %lu\n", grouping);
            if (!grouping)
                ok(LabelLength(toolbar, initial + 1) == lstrlenW(second_title), "second window label is missing\n");
        }
        DestroyWindow(first);
        if (second)
        {
            count = WaitForButtonCount(toolbar, initial + 1, grouping != 0);
            ok(count == initial + 1, "second window remaining: expected %d buttons, got %d\n", initial + 1, count);
            ok(LabelLength(toolbar, initial) == (grouping ? 0 : lstrlenW(second_title)),
               "wrong label length for the surviving window with grouping %lu\n", grouping);
            DestroyWindow(second);
        }
        count = WaitForButtonCount(toolbar, initial, FALSE);
        ok(count == initial, "all windows closed: expected %d buttons, got %d\n", initial, count);
    }
    UnregisterClassW(class_name, instance);
}
