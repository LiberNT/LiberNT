/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the Russian resources of DWM Settings
 * COPYRIGHT:   Copyright 2026 Armen Mkrtchyan <mkrtchyanarmen200@gmail.com>
 */

#include "appsmoke.h"
#include <dwmsettings/resource.h>

#define RUSSIAN MAKELANGID(LANG_RUSSIAN, SUBLANG_DEFAULT)
#define ENGLISH MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)

typedef struct
{
    UINT Id;
    const WCHAR *Label;
} DIALOG_LABEL;

static const DIALOG_LABEL Labels[] =
{
    { IDC_EFFECTS_GROUP, L"\u042d\u0444\u0444\u0435\u043a\u0442\u044b \u043e\u043a\u043e\u043d \u043d\u0430 GPU" },
    { IDC_ANIMATIONS, L"\u0410\u043d\u0438\u043c\u0430\u0446\u0438\u044f &\u043e\u043a\u043e\u043d" },
    { IDC_SHADOWS, L"&\u0422\u0435\u043d\u0438 \u043e\u043a\u043e\u043d" },
    { IDC_ACRYLIC, L"\u0412\u043a\u043b\u044e\u0447\u0438\u0442\u044c &\u0441\u0442\u0435\u043a\u043b\u044f\u043d\u043d\u044b\u0439 \u0432\u0438\u0434" },
    { IDC_BLUR, L"\u0420\u0430\u0437\u043c\u044b\u0442\u0438\u0435 &\u0437\u0430\u0433\u043e\u043b\u043e\u0432\u043a\u043e\u0432 \u043e\u043a\u043e\u043d" },
    { IDC_CONTENT_BLUR, L"\u0420\u0430\u0437\u043c\u044b\u0442\u0438\u0435 \u0441\u043e&\u0434\u0435\u0440\u0436\u0438\u043c\u043e\u0433\u043e \u043e\u043a\u043e\u043d" },
    { IDC_SCHEME_GROUP, L"\u0426\u0432\u0435\u0442\u043e\u0432\u0430\u044f \u0441\u0445\u0435\u043c\u0430" },
    { IDC_SCHEME_LIGHT, L"\u0421&\u0432\u0435\u0442\u043b\u0430\u044f" },
    { IDC_SCHEME_DARK, L"\u0422&\u0435\u043c\u043d\u0430\u044f" },
    { IDC_THEME_NOTE, L"\u0421\u043d\u0430\u0447\u0430\u043b\u0430 \u0432\u044b\u0431\u0435\u0440\u0438\u0442\u0435 "
                      L"\u0432\u0438\u0437\u0443\u0430\u043b\u044c\u043d\u044b\u0439 \u0441\u0442\u0438\u043b\u044c "
                      L"Windows 8, \u0447\u0442\u043e\u0431\u044b \u0438\u0441\u043f\u043e\u043b\u044c\u0437\u043e\u0432\u0430\u0442\u044c "
                      L"\u0441\u0442\u0435\u043a\u043b\u044f\u043d\u043d\u044b\u0439 \u0432\u0438\u0434 \u0438 "
                      L"\u0446\u0432\u0435\u0442\u043e\u0432\u0443\u044e \u0441\u0445\u0435\u043c\u0443." },
    { IDCANCEL, L"\u0417\u0430\u043a\u0440\u044b\u0442\u044c" },
};

static const UINT Strings[] =
{
    IDS_ACTIVE, IDS_APPLIED, IDS_INACTIVE, IDS_UNAVAILABLE, IDS_RELOAD_FAILED,
    IDS_READ_FAILED, IDS_WRITE_FAILED, IDS_MISMATCH, IDS_DISCONNECTED, IDS_GPU_UNAVAILABLE
};

static BOOL CALLBACK
MatchRussian(HMODULE Module, LPCWSTR Type, LPCWSTR Name, WORD Language, LONG_PTR Found)
{
    if (Language != RUSSIAN)
        return TRUE;
    *(BOOL *)Found = TRUE;
    return FALSE;
}

static BOOL
HasRussian(HMODULE Module, LPCWSTR Type, LPCWSTR Name)
{
    BOOL Found = FALSE;

    EnumResourceLanguagesW(Module, Type, Name, MatchRussian, (LONG_PTR)&Found);
    return Found;
}

static INT_PTR CALLBACK
DialogProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return FALSE;
}

/* Reads one entry of a string table block in the given language */
static int
LoadStringLang(HMODULE Module, UINT Id, WORD Language, WCHAR *Buffer, int Count)
{
    HRSRC Resource;
    HGLOBAL Data;
    const WCHAR *Entry;
    UINT Index;
    int Length;

    Buffer[0] = 0;
    Resource = FindResourceExW(Module, (LPCWSTR)RT_STRING, MAKEINTRESOURCEW((Id >> 4) + 1), Language);
    Data = Resource ? LoadResource(Module, Resource) : NULL;
    Entry = Data ? LockResource(Data) : NULL;
    if (!Entry)
        return 0;

    for (Index = 0; Index < (Id & 15); Index++)
        Entry += *Entry + 1;

    Length = min((int)*Entry, Count - 1);
    memcpy(Buffer, Entry + 1, Length * sizeof(WCHAR));
    Buffer[Length] = 0;
    return Length;
}

static void
CheckNoteLayout(HWND Dialog)
{
    HWND Control = GetDlgItem(Dialog, IDC_THEME_NOTE);
    WCHAR Text[256];
    RECT Client, Needed;
    HFONT Font, OldFont = NULL;
    HDC Dc;

    ok(Control != NULL, "The visual-style instruction is missing\n");
    if (!Control)
        return;

    GetWindowTextW(Control, Text, ARRAYSIZE(Text));
    GetClientRect(Control, &Client);
    Needed = Client;

    Dc = GetDC(Control);
    Font = (HFONT)SendMessageW(Control, WM_GETFONT, 0, 0);
    if (Font)
        OldFont = SelectObject(Dc, Font);
    DrawTextW(Dc, Text, -1, &Needed, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    if (OldFont)
        SelectObject(Dc, OldFont);
    ReleaseDC(Control, Dc);

    ok(Needed.bottom - Needed.top <= Client.bottom - Client.top,
       "The visual-style instruction needs %ld pixels in a %ld-pixel control\n",
       Needed.bottom - Needed.top, Client.bottom - Client.top);
}

static void
CheckRussianDialog(HMODULE Module)
{
    HRSRC Resource;
    HGLOBAL Data;
    HWND Dialog;
    WCHAR Text[256];
    UINT Index;

    ok(HasRussian(Module, (LPCWSTR)RT_DIALOG, MAKEINTRESOURCEW(IDD_SETTINGS)),
       "The Russian dialog is missing\n");

    Resource = FindResourceExW(Module, (LPCWSTR)RT_DIALOG, MAKEINTRESOURCEW(IDD_SETTINGS), RUSSIAN);
    if (!Resource)
        return;

    Data = LoadResource(Module, Resource);
    Dialog = Data ? CreateDialogIndirectParamW(GetModuleHandleW(NULL), LockResource(Data), NULL, DialogProc, 0) : NULL;
    ok(Dialog != NULL, "Could not create the Russian dialog: %lu\n", GetLastError());
    if (!Dialog)
        return;

    GetWindowTextW(Dialog, Text, ARRAYSIZE(Text));
    ok(!lstrcmpW(Text, L"\u041f\u0430\u0440\u0430\u043c\u0435\u0442\u0440\u044b DWM"),
       "The Russian dialog has an incorrect caption: %ls\n", Text);

    for (Index = 0; Index < ARRAYSIZE(Labels); Index++)
    {
        Text[0] = 0;
        GetDlgItemTextW(Dialog, Labels[Index].Id, Text, ARRAYSIZE(Text));
        ok(!lstrcmpW(Text, Labels[Index].Label), "Control %u has an incorrect label: %ls\n",
           Labels[Index].Id, Text);
    }

    CheckNoteLayout(Dialog);
    DestroyWindow(Dialog);
}

static void
CheckRussianStrings(HMODULE Module)
{
    WCHAR Russian[256], English[256];
    UINT Index;

    ok(HasRussian(Module, (LPCWSTR)RT_STRING, MAKEINTRESOURCEW((IDS_ACTIVE >> 4) + 1)),
       "The Russian string table is missing\n");
    if (!FindResourceExW(Module, (LPCWSTR)RT_STRING, MAKEINTRESOURCEW((IDS_ACTIVE >> 4) + 1), RUSSIAN))
        return;

    for (Index = 0; Index < ARRAYSIZE(Strings); Index++)
    {
        LoadStringLang(Module, Strings[Index], ENGLISH, English, ARRAYSIZE(English));
        ok(LoadStringLang(Module, Strings[Index], RUSSIAN, Russian, ARRAYSIZE(Russian)) > 0,
           "String %u is missing\n", Strings[Index]);
        ok(lstrcmpW(Russian, English) != 0, "String %u is not translated: %ls\n", Strings[Index], Russian);
    }
}

START_TEST(DwmSettingsRussian)
{
    WCHAR Path[MAX_PATH];
    HMODULE Module;

    if (!SearchPathW(NULL, L"dwmsettings.exe", NULL, ARRAYSIZE(Path), Path, NULL))
    {
        skip("dwmsettings.exe is not installed\n");
        return;
    }

    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "Could not load %ls: %lu\n", Path, GetLastError());
    if (!Module)
        return;

    CheckRussianDialog(Module);
    CheckRussianStrings(Module);
    FreeLibrary(Module);
}
