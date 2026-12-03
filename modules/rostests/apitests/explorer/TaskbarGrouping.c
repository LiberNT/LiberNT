#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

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

START_TEST(TaskbarGrouping)
{
    static const WCHAR class_name[] = L"ExplorerApiTestTaskbarGrouping";
    static const WCHAR key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL), toolbar = NULL, first, second = NULL;
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSW klass = {0};
    DWORD grouping = 0, size = sizeof(grouping);
    INT initial, count, expected;
    LSTATUS status;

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

    status = RegGetValueW(HKEY_CURRENT_USER, key, L"TaskbarGlomming", RRF_RT_REG_DWORD, NULL, &grouping, &size);
    if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
    {
        skip("could not read the taskbar grouping setting: %ld\n", status);
        return;
    }

    if (status == ERROR_FILE_NOT_FOUND)
        grouping = 0;
    initial = ButtonCount(toolbar);
    ok(initial >= 0, "could not read the taskbar button count\n");
    if (initial < 0)
        return;

    klass.lpfnWndProc = DefWindowProcW;
    klass.hInstance = instance;
    klass.lpszClassName = class_name;
    if (!RegisterClassW(&klass))
    {
        ok(0, "could not register the test window class: %lu\n", GetLastError());
        return;
    }

    first = CreateWindowExW(WS_EX_APPWINDOW, class_name, L"Taskbar Grouping A",
                            WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 280, 160,
                            NULL, NULL, instance, NULL);
    ok(first != NULL, "could not create the first window: %lu\n", GetLastError());
    if (first)
    {
        count = WaitForButtonCount(toolbar, initial + 1, FALSE);
        ok(count == initial + 1, "first window changed the count from %d to %d\n", initial, count);

        second = CreateWindowExW(WS_EX_APPWINDOW, class_name, L"Taskbar Grouping B",
                                 WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 280, 160,
                                 NULL, NULL, instance, NULL);
        ok(second != NULL, "could not create the second window: %lu\n", GetLastError());
        if (second)
        {
            expected = initial + (grouping ? 1 : 2);
            count = WaitForButtonCount(toolbar, expected, grouping != 0);
            ok(count == expected, "grouping %lu with two windows: expected %d buttons, got %d\n",
               grouping, expected, count);
        }
        DestroyWindow(first);
        if (second)
        {
            count = WaitForButtonCount(toolbar, initial + 1, grouping != 0);
            ok(count == initial + 1, "second window remaining: expected %d buttons, got %d\n", initial + 1, count);
            DestroyWindow(second);
        }
        count = WaitForButtonCount(toolbar, initial, FALSE);
        ok(count == initial, "all windows closed: expected %d buttons, got %d\n", initial, count);
    }
    UnregisterClassW(class_name, instance);
}
