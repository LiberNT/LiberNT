/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify Setup logs a successful first-page keyboard preview
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>
#include "../../../../base/setup/libernt/libernt.h"
#include "../../../../base/setup/libernt/resource.h"

static CHAR LastLog[512];
static ULONG LogCount, LoadCount;
static BOOL LoadSucceeds;
static WCHAR LoadedId[KL_NAMELENGTH];

static ULONG __cdecl
CaptureDebugPrint(ULONG ComponentId, ULONG Level, PCSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    StringCchVPrintfA(LastLog, ARRAYSIZE(LastLog), Format, Arguments);
    va_end(Arguments);
    ++LogCount;
    return 0;
}

static HKL WINAPI
LoadPreviewLayout(PCWSTR Id, UINT Flags)
{
    ++LoadCount;
    StringCchCopyW(LoadedId, ARRAYSIZE(LoadedId), Id);
    ok(Flags == (KLF_ACTIVATE | KLF_SETFORPROCESS | KLF_REORDER), "Unexpected layout flags %#x\n", Flags);
    if (LoadSucceeds)
        return (HKL)(ULONG_PTR)0x04090409;
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

static FARPROC WINAPI
SkipOptionalProc(HMODULE Module, PCSTR Name)
{
    return NULL;
}

#define DbgPrintEx CaptureDebugPrint
#define GetProcAddress SkipOptionalProc
#define LoadKeyboardLayoutW LoadPreviewLayout
#include "../../../../base/setup/libernt/langpage.c"
#undef LoadKeyboardLayoutW
#undef GetProcAddress
#undef DbgPrintEx

VOID LoadLanguageChoices(PSETUPDATA Data)
{
    ok(FALSE, "Unexpected language-catalog initialization\n");
}

VOID ApplyLanguageChoice(PSETUPDATA Data, PCWSTR LocaleId, PCWSTR LayoutId, PCWSTR SecondLayoutId)
{
    ok(FALSE, "Preview committed the install language\n");
}

VOID SetSetupLanguage(PCWSTR LocaleId)
{
    ok(FALSE, "Preview reloaded the setup language\n");
}

VOID SetupFrameReload(HWND Page)
{
    ok(FALSE, "Preview reloaded the setup frame\n");
}

static HWND
CreateChoiceBox(HWND Parent, UINT Id)
{
    return CreateWindowExW(0, L"ComboBox", NULL, WS_CHILD | CBS_DROPDOWNLIST,
                           0, 0, 160, 80, Parent, (HMENU)(UINT_PTR)Id,
                           GetModuleHandleW(NULL), NULL);
}

START_TEST(KeyboardPreviewLog)
{
    SETUP_CHOICE Locales[] = { { L"00000409", L"English (United States)" } };
    SETUP_CHOICE Layouts[] =
    {
        { L"00000409", L"US" },
        { L"00010409", L"US Dvorak" },
    };
    SETUPDATA Data = { 0 };
    HWND Page, Languages, Keyboards;

    Page = CreateWindowExW(0, L"Static", NULL, WS_POPUP, 0, 0, 200, 100, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    ok(Page != NULL, "Could not create the test page: %lu\n", GetLastError());
    if (!Page)
        return;

    Languages = CreateChoiceBox(Page, IDC_LANGUAGELIST);
    Keyboards = CreateChoiceBox(Page, IDC_LAYOUTLIST);
    ok(Languages && Keyboards, "Could not create the setup selectors: %lu\n", GetLastError());
    if (Languages && Keyboards)
    {
        Data.Locales = Locales;
        Data.LocaleCount = ARRAYSIZE(Locales);
        Data.Layouts = Layouts;
        Data.LayoutCount = ARRAYSIZE(Layouts);
        SetWindowLongPtrW(Page, GWLP_USERDATA, (LONG_PTR)&Data);
        FillChoiceList(Languages, Locales, ARRAYSIZE(Locales), Locales[0].Id);
        FillChoiceList(Keyboards, Layouts, ARRAYSIZE(Layouts), Layouts[1].Id);

        LoadSucceeds = TRUE;
        LanguagePageProc(Page, WM_COMMAND, MAKEWPARAM(IDC_LAYOUTLIST, CBN_SELCHANGE), (LPARAM)Keyboards);
        ok(LoadCount == 1 && !wcscmp(LoadedId, Layouts[1].Id), "Dvorak preview did not load\n");
        ok(LogCount == 1 && strstr(LastLog, "Setup preview language 00000409, keyboard 00010409\n"),
           "Expected the Dvorak preview log, got %lu lines, last: %s\n", LogCount, LastLog);

        LogCount = 0;
        LastLog[0] = '\0';
        LanguagePageProc(Page, WM_COMMAND, MAKEWPARAM(IDC_LANGUAGELIST, CBN_SELCHANGE), (LPARAM)Languages);
        ok(LoadCount == 2 && !wcscmp(LoadedId, Layouts[0].Id), "Language preview did not load US layout\n");
        ok(LogCount == 1 && strstr(LastLog, "Setup preview language 00000409, keyboard 00000409\n"),
           "Expected the automatic layout preview log, got %lu lines, last: %s\n", LogCount, LastLog);

        LoadSucceeds = FALSE;
        LogCount = 0;
        LastLog[0] = '\0';
        LanguagePageProc(Page, WM_COMMAND, MAKEWPARAM(IDC_LAYOUTLIST, CBN_SELCHANGE), (LPARAM)Keyboards);
        ok(LoadCount == 3, "Expected one failed layout activation, got %lu total calls\n", LoadCount);
        ok(LogCount == 1 && strstr(LastLog, "LoadKeyboardLayoutW(00000409) failed") &&
           !strstr(LastLog, "Setup preview language"), "Expected only a load error, got: %s\n", LastLog);

        SendMessageW(Keyboards, CB_SETCURSEL, (WPARAM)-1, 0);
        LogCount = 0;
        LanguagePageProc(Page, WM_COMMAND, MAKEWPARAM(IDC_LAYOUTLIST, CBN_SELCHANGE), (LPARAM)Keyboards);
        ok(LoadCount == 3 && LogCount == 0, "No layout was selected, got %lu calls and %lu lines\n", LoadCount, LogCount);
    }

    DestroyWindow(Page);
}
