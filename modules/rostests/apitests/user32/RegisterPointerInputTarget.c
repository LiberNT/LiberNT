/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pointer target registration errors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>

START_TEST(RegisterPointerInputTarget)
{
    static const POINTER_INPUT_TYPE types[] = {PT_TOUCH, PT_PEN, PT_TOUCHPAD, PT_POINTER, PT_MOUSE};
    static const char *names[] = {"RegisterPointerInputTarget", "UnregisterPointerInputTarget"};
    BOOL (WINAPI *target)(HWND, POINTER_INPUT_TYPE);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    HANDLE token;
    DWORD size, access, status;
    unsigned int i, j;
    HWND hwnd;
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
    if (!hwnd)
        return;
    for (i = 0; i < ARRAY_SIZE(names); i++)
    {
        target = (void *)GetProcAddress(user32, names[i]);
        ok(!!target, "Missing %s.\n", names[i]);
        if (!target)
            continue;
        for (j = 0; j < ARRAY_SIZE(types); j++)
        {
            SetLastError(0xdeadbeef);
            ret = target(hwnd, types[j]);
            status = GetLastError();
            ok(!ret && status == ERROR_ACCESS_DENIED, "%s for type %lu returned %d, error %lu.\n",
                    names[i], types[j], ret, status);
            SetLastError(0xdeadbeef);
            ret = target(NULL, types[j]);
            status = GetLastError();
            ok(!ret && status == ERROR_INVALID_WINDOW_HANDLE, "%s for a null window returned %d, error %lu.\n",
                    names[i], ret, status);
        }
    }
    DestroyWindow(hwnd);
}
