/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Assistive utility argument and access checks
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <oleacc.h>
#include <stdio.h>

static void CheckMediumIntegrity(void)
{
    static const DWORD masks[] = {0, 1, 2, 4, 8, 15};
    HRESULT (WINAPI *notify)(HWND, HWND, POINT);
    HRESULT (WINAPI *utility)(HWND, DWORD, DWORD);
    HMODULE oleacc;
    HWND app, target;
    POINT point = {12, 34};
    HRESULT hr;
    unsigned int i;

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

START_TEST(AssistiveUtility)
{
    SID sid = {SID_REVISION, 1, SECURITY_MANDATORY_LABEL_AUTHORITY, {SECURITY_MANDATORY_MEDIUM_RID}};
    TOKEN_MANDATORY_LABEL label = {{&sid, SE_GROUP_INTEGRITY}};
    STARTUPINFOA startup = {sizeof(startup)};
    PROCESS_INFORMATION process;
    char command[MAX_PATH], **argv;
    DWORD size, ui_access;
    HANDLE token, medium;
    BOOL ret;

    if (winetest_get_mainargs(&argv) > 2)
    {
        CheckMediumIntegrity();
        return;
    }

    ret = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT,
            &token);
    ok(ret, "Opening the process token failed with %lu.\n", GetLastError());
    if (!ret)
        return;
    ret = GetTokenInformation(token, TokenUIAccess, &ui_access, sizeof(ui_access), &size);
    ok(ret, "Querying the UIAccess flag failed with %lu.\n", GetLastError());
    if (!ret || ui_access)
    {
        skip("The process has UIAccess.\n");
        CloseHandle(token);
        return;
    }
    ret = DuplicateTokenEx(token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &medium);
    ok(ret, "Duplicating the token failed with %lu.\n", GetLastError());
    CloseHandle(token);
    if (!ret)
        return;
    ret = SetTokenInformation(medium, TokenIntegrityLevel, &label, sizeof(label) + GetLengthSid(&sid));
    ok(ret, "Lowering the integrity level failed with %lu.\n", GetLastError());

    sprintf(command, "\"%s\" AssistiveUtility medium", argv[0]);
    ret = CreateProcessAsUserA(medium, NULL, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process);
    ok(ret, "Starting the child process failed with %lu.\n", GetLastError());
    if (ret)
    {
        winetest_wait_child_process(process.hProcess);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    CloseHandle(medium);
}
