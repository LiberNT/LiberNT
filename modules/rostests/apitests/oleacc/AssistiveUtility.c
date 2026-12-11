/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Assistive utility argument and access checks
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <oleacc.h>

START_TEST(AssistiveUtility)
{
    static const DWORD masks[] = {0, 1, 2, 4, 8, 15};
    HRESULT (WINAPI *notify)(HWND, HWND, POINT);
    HRESULT (WINAPI *utility)(HWND, DWORD, DWORD);
    TOKEN_ELEVATION elevation;
    DWORD size, ui_access;
    HANDLE token;
    HMODULE oleacc;
    BOOL queried;
    HWND app, target;
    POINT point = {12, 34};
    HRESULT hr;
    unsigned int i;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        skip("The process token is unavailable.\n");
        return;
    }
    queried = GetTokenInformation(token, TokenUIAccess, &ui_access, sizeof(ui_access), &size) &&
            GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    if (!queried || ui_access || elevation.TokenIsElevated)
    {
        skip("The assistive utility test requires an ordinary token.\n");
        return;
    }

    oleacc = LoadLibraryW(L"oleacc.dll");
    ok(!!oleacc, "Loading Oleacc failed with %lu.\n", GetLastError());
    if (!oleacc)
        return;
    notify = (void *)GetProcAddress(oleacc, "AccNotifyTouchInteraction");
    utility = (void *)GetProcAddress(oleacc, "AccSetRunningUtilityState");
    ok(!!notify, "Missing AccNotifyTouchInteraction.\n");
    ok(!!utility, "Missing AccSetRunningUtilityState.\n");
    if (!notify || !utility)
        goto done;

    app = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"Utility app", 0,
            0, 0, 80, 80, NULL, NULL, NULL, NULL);
    target = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"Utility target", 0,
            0, 0, 80, 80, NULL, NULL, NULL, NULL);
    ok(app && target, "Creating the utility test windows failed with %lu.\n", GetLastError());
    if (app && target)
    {
        hr = notify(app, target, point);
        ok(hr == E_ACCESSDENIED, "NotifyTouchInteraction returned %#lx.\n", hr);
        hr = notify(NULL, target, point);
        ok(hr == E_INVALIDARG, "NotifyTouchInteraction without an app returned %#lx.\n", hr);
        hr = notify(app, NULL, point);
        ok(hr == E_INVALIDARG, "NotifyTouchInteraction without a target returned %#lx.\n", hr);
        hr = notify(NULL, NULL, point);
        ok(hr == E_INVALIDARG, "NotifyTouchInteraction without windows returned %#lx.\n", hr);

        for (i = 0; i < ARRAY_SIZE(masks); i++)
        {
            hr = utility(app, masks[i], 0);
            ok(hr == (masks[i] ? E_ACCESSDENIED : E_INVALIDARG),
                    "SetRunningUtilityState mask %#lx returned %#lx.\n", masks[i], hr);
            hr = utility(NULL, masks[i], 0);
            ok(hr == E_INVALIDARG, "SetRunningUtilityState without an app, mask %#lx returned %#lx.\n",
                    masks[i], hr);
        }
    }
    if (target)
        DestroyWindow(target);
    if (app)
        DestroyWindow(app);
done:
    FreeLibrary(oleacc);
}
