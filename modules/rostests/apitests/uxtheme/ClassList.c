/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests which entry of a class list OpenThemeData uses, with and without a window application name
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vfwmsgs.h>

typedef enum _CLASS_LIST_RESULT
{
    OPENED,
    NOT_FOUND,
    INVALID
} CLASS_LIST_RESULT;

static const struct
{
    PCWSTR List;
    CLASS_LIST_RESULT Plain;
    CLASS_LIST_RESULT WithApplication;
} Tests[] =
{
    { L"button", OPENED, OPENED },
    { L"nosuchclass", NOT_FOUND, NOT_FOUND },
    { L"nosuchclass;button", OPENED, OPENED },
    { L"button;nosuchclass", OPENED, OPENED },
    { L"dead::beef", NOT_FOUND, NOT_FOUND },
    { L"dead::beef;button", OPENED, OPENED },
    { L"dead::beef;treeview", OPENED, OPENED },
    { L"dead::beef;explorer::treeview", NOT_FOUND, NOT_FOUND },
    { L"dead::button;treeview", OPENED, OPENED },
    { L"dead::button", OPENED, NOT_FOUND },
    { L"deadbeef::treeview;dead::beef", OPENED, NOT_FOUND },
    { L"explorer::treeview", OPENED, NOT_FOUND },
    { L"explorer::beef", NOT_FOUND, NOT_FOUND },
    { L"explorer::beef;button", OPENED, OPENED },
    { L"explorer::beef;explorer::treeview", NOT_FOUND, NOT_FOUND },
    { L"beef;explorer::treeview", OPENED, NOT_FOUND },
    { L"beef;dead::beef", NOT_FOUND, NOT_FOUND },
    { L"beef;dead::beef;button", OPENED, OPENED },
    { L"beef;dead::button", OPENED, NOT_FOUND },
    { L"explorer::treeview;dead::beef", OPENED, NOT_FOUND },
    { L"dead::;button", OPENED, OPENED },
    { L"::button", OPENED, NOT_FOUND },
    { L"::beef;button", OPENED, OPENED },
    { L";button", OPENED, OPENED },
    { L"button;", OPENED, OPENED },
    { L"", INVALID, INVALID },
    { L"dead::beef;", NOT_FOUND, NOT_FOUND },
    { L"explorer::nosuch;explorer::treeview", NOT_FOUND, NOT_FOUND },
};

static
VOID
CheckList(
    _In_ HWND Window,
    _In_ PCWSTR Application,
    _In_ PCWSTR List,
    _In_ CLASS_LIST_RESULT Expected)
{
    DWORD ExpectedError = Expected == OPENED ? ERROR_SUCCESS : (Expected == INVALID ? (DWORD)E_INVALIDARG : (DWORD)E_PROP_ID_UNSUPPORTED);
    HTHEME Theme;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Theme = OpenThemeData(Window, List);
    Error = GetLastError();
    ok((Theme != NULL) == (Expected == OPENED), "Application '%ls', list '%ls': the theme handle is %p\n", Application, List, Theme);
    ok(Error == ExpectedError, "Application '%ls', list '%ls': the last error is 0x%lx, expected 0x%lx\n",
       Application, List, Error, ExpectedError);
    if (Theme != NULL)
        CloseThemeData(Theme);
}

START_TEST(ClassList)
{
    static const PCWSTR Applications[] = { L"explorer", L"dead" };
    HWND Window;
    ULONG i, j;

    if (!IsThemeActive())
    {
        skip("No theme is active\n");
        return;
    }

    Window = CreateWindowExW(0, L"static", L"ClassList", WS_OVERLAPPEDWINDOW, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "The window was not created: %lu\n", GetLastError());
    if (Window == NULL)
        return;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        CheckList(Window, L"", Tests[i].List, Tests[i].Plain);

    for (j = 0; j < RTL_NUMBER_OF(Applications); j++)
    {
        ok(SetWindowTheme(Window, Applications[j], NULL) == S_OK, "The application name '%ls' was not set\n", Applications[j]);
        for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
            CheckList(Window, Applications[j], Tests[i].List, Tests[i].WithApplication);
    }

    ok(SetWindowTheme(Window, NULL, NULL) == S_OK, "The application name was not cleared\n");
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        CheckList(Window, L"", Tests[i].List, Tests[i].Plain);

    DestroyWindow(Window);
}
