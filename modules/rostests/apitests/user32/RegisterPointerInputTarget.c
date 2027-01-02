/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pointer target registration errors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>

typedef BOOL (WINAPI *TARGET)(HWND, POINTER_INPUT_TYPE);
typedef BOOL (WINAPI *TARGET_EX)(HWND, POINTER_INPUT_TYPE, BOOL);

static void CheckTarget(const char *name, void *target, BOOL observe, HWND hwnd, DWORD type, DWORD expected)
{
    DWORD status;
    BOOL ret;

    SetLastError(0xdeadbeef);
    ret = observe ? ((TARGET_EX)target)(hwnd, type, TRUE) : ((TARGET)target)(hwnd, type);
    status = GetLastError();
    ok(!ret && status == expected, "%s for window %p and type %lu returned %d, error %lu, expected %lu.\n",
            name, hwnd, type, ret, status, expected);
}

START_TEST(RegisterPointerInputTarget)
{
    static const DWORD types[] = {PT_TOUCH, PT_PEN, PT_TOUCHPAD, PT_POINTER, PT_MOUSE, 0, 6, 0xffffffff};
    static const char *names[] = {"RegisterPointerInputTarget", "UnregisterPointerInputTarget",
            "UnregisterPointerInputTargetEx", "RegisterPointerInputTargetEx"};
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    void *target;
    HANDLE token;
    DWORD size, access;
    unsigned int i, j;
    HWND hwnd, destroyed;
    BOOL ret;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        skip("The test process token is unavailable.\n");
        return;
    }
    ret = GetTokenInformation(token, TokenUIAccess, &access, sizeof(access), &size);
    CloseHandle(token);
    if (!ret || access)
    {
        skip("The pointer target test requires a token without UIAccess.\n");
        return;
    }

    hwnd = CreateWindowExW(0, L"STATIC", L"Pointer target test", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    ok(!!hwnd, "Creating the test window failed with %lu.\n", GetLastError());
    destroyed = CreateWindowExW(0, L"STATIC", L"Pointer target test", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    ok(!!destroyed, "Creating the second window failed with %lu.\n", GetLastError());
    if (!hwnd || !destroyed)
        return;
    DestroyWindow(destroyed);
    for (i = 0; i < ARRAY_SIZE(names); i++)
    {
        DWORD denied = i < 2 ? ERROR_ACCESS_DENIED : ERROR_NOT_SUPPORTED;
        DWORD invalid = i < 2 ? ERROR_INVALID_WINDOW_HANDLE : ERROR_NOT_SUPPORTED;

        target = (void *)GetProcAddress(user32, names[i]);
        ok(!!target, "Missing %s.\n", names[i]);
        if (!target)
            continue;
        for (j = 0; j < ARRAY_SIZE(types); j++)
        {
            CheckTarget(names[i], target, i == 3, hwnd, types[j], denied);
            CheckTarget(names[i], target, i == 3, GetDesktopWindow(), types[j], denied);
            CheckTarget(names[i], target, i == 3, NULL, types[j], invalid);
            CheckTarget(names[i], target, i == 3, destroyed, types[j], invalid);
        }
    }
    DestroyWindow(hwnd);
}
