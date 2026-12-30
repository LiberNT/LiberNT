/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for creating a task dialog with links
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>

typedef HRESULT (WINAPI *FN_TaskDialogIndirect)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);

static LONG s_AccessViolations;

static LONG WINAPI
CountAccessViolations(PEXCEPTION_POINTERS ExceptionInfo)
{
    if (ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION)
        InterlockedIncrement(&s_AccessViolations);
    return EXCEPTION_CONTINUE_SEARCH;
}

static HRESULT CALLBACK
LinkCallback(HWND hwnd, UINT uNotification, WPARAM wParam, LPARAM lParam, LONG_PTR lpRefData)
{
    if (uNotification == TDN_CREATED)
    {
        ++*(int *)lpRefData;
        PostMessageW(hwnd, TDM_CLICK_BUTTON, IDOK, 0);
    }
    return S_OK;
}

static void
TestLinks(FN_TaskDialogIndirect pTaskDialogIndirect, PCSTR Name, TASKDIALOG_FLAGS Flags,
          PCWSTR pszContent, PCWSTR pszExpanded, PCWSTR pszFooter)
{
    TASKDIALOGCONFIG Config;
    int Button = 0, Created = 0;
    PVOID Handler;
    HRESULT hr;

    ZeroMemory(&Config, sizeof(Config));
    Config.cbSize = sizeof(Config);
    Config.dwFlags = Flags;
    Config.dwCommonButtons = TDCBF_OK_BUTTON;
    Config.pszContent = pszContent;
    Config.pszExpandedInformation = pszExpanded;
    Config.pszFooter = pszFooter;
    Config.pfCallback = LinkCallback;
    Config.lpCallbackData = (LONG_PTR)&Created;

    s_AccessViolations = 0;
    Handler = AddVectoredExceptionHandler(TRUE, CountAccessViolations);
    ok(Handler != NULL, "%s: AddVectoredExceptionHandler failed\n", Name);
    hr = pTaskDialogIndirect(&Config, &Button, NULL, NULL);
    RemoveVectoredExceptionHandler(Handler);
    ok(s_AccessViolations == 0, "%s: %ld access violations\n", Name, s_AccessViolations);
    ok(hr == S_OK, "%s: TaskDialogIndirect returned 0x%08lx\n", Name, hr);
    ok(Created == 1, "%s: the dialog was created %d times\n", Name, Created);
    ok(Button == IDOK, "%s: Button = %d\n", Name, Button);
}

START_TEST(TaskDialogLink)
{
    static const WCHAR Link[] = L"Text with <a href=\"target\">a link</a>";
    FN_TaskDialogIndirect pTaskDialogIndirect;
    HMODULE hComctl32 = LoadLibraryW(L"comctl32.dll");

    pTaskDialogIndirect = (FN_TaskDialogIndirect)GetProcAddress(hComctl32, "TaskDialogIndirect");
    if (!pTaskDialogIndirect)
    {
        skip("TaskDialogIndirect is not available\n");
        return;
    }

    TestLinks(pTaskDialogIndirect, "links disabled", 0, Link, Link, Link);
    TestLinks(pTaskDialogIndirect, "content", TDF_ENABLE_HYPERLINKS, Link, NULL, NULL);
    TestLinks(pTaskDialogIndirect, "expanded information", TDF_ENABLE_HYPERLINKS | TDF_EXPANDED_BY_DEFAULT, NULL, Link, NULL);
    TestLinks(pTaskDialogIndirect, "footer", TDF_ENABLE_HYPERLINKS, NULL, NULL, Link);
}
