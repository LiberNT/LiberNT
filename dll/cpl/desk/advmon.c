/*
 * PROJECT:     LiberNT Display Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Property sheet with the advanced settings of a display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "desk.h"

#define MAX_ADVANCED_PAGES  32
#define MAX_ADVANCED_TITLE  416

static BOOL CALLBACK
AddPage(HPROPSHEETPAGE Page, LPARAM Parameter)
{
    PROPSHEETHEADERW *Header = (PROPSHEETHEADERW *)Parameter;

    if (Header->nPages >= MAX_ADVANCED_PAGES)
        return FALSE;

    Header->phpage[Header->nPages++] = Page;
    return TRUE;
}

static VOID
AddGeneralPage(_Inout_ PROPSHEETHEADERW *Header, _In_ PDISPLAY_DEVICE_ENTRY DisplayDevice)
{
    HPROPSHEETPAGE Page;
    PROPSHEETPAGEW Template;

    ZeroMemory(&Template, sizeof(Template));
    Template.dwSize = sizeof(Template);
    Template.dwFlags = PSP_DEFAULT;
    Template.hInstance = hApplet;
    Template.pszTemplate = MAKEINTRESOURCEW(IDD_ADVANCED_GENERAL);
    Template.pfnDlgProc = AdvGeneralPageProc;
    Template.lParam = (LPARAM)DisplayDevice;

    Page = CreatePropertySheetPageW(&Template);
    if (Page != NULL && !AddPage(Page, (LPARAM)Header))
        DestroyPropertySheetPage(Page);
}

static HPSXA
AddShellPages(_Inout_ PROPSHEETHEADERW *Header, _In_ PCWSTR Key, _In_ IDataObject *Settings)
{
    HPSXA Extensions;

    Extensions = SHCreatePropSheetExtArrayEx(HKEY_LOCAL_MACHINE, Key, MAX_ADVANCED_PAGES - Header->nPages, Settings);
    if (Extensions != NULL)
        SHAddFromPropSheetExtArray(Extensions, AddPage, (LPARAM)Header);

    return Extensions;
}

static VOID
BuildTitle(_In_ IDataObject *Settings, _Out_writes_(Length) PWSTR Title, _In_ SIZE_T Length)
{
    PWSTR Monitor, Display;
    WCHAR Format[32];

    Title[0] = UNICODE_NULL;
    if (!LoadStringW(hApplet, IDS_ADVANCEDTITLEFMT, Format, _countof(Format)))
        return;

    Monitor = QueryDeskCplString(Settings, RegisterClipboardFormatW(DESK_EXT_MONITORNAME));
    Display = QueryDeskCplString(Settings, RegisterClipboardFormatW(DESK_EXT_DISPLAYNAME));

    StringCchPrintfW(Title, Length, Format, Monitor != NULL ? Monitor : L"", Display != NULL ? Display : L"");

    if (Monitor != NULL)
        LocalFree(Monitor);
    if (Display != NULL)
        LocalFree(Display);
}

BOOL
DisplayAdvancedSettings(HWND hWndParent, PDISPLAY_DEVICE_ENTRY DisplayDevice)
{
    HPROPSHEETPAGE Pages[MAX_ADVANCED_PAGES];
    WCHAR Title[MAX_ADVANCED_TITLE];
    HPSXA DeviceExtensions, DisplayExtensions;
    PROPSHEETHEADERW Header;
    IDataObject *Settings;
    BOOL Opened;

    Settings = CreateDevSettings(DisplayDevice);
    if (Settings == NULL)
        return FALSE;

    BuildTitle(Settings, Title, _countof(Title));

    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_PROPTITLE;
    Header.hwndParent = hWndParent;
    Header.hInstance = hApplet;
    Header.pszCaption = Title;
    Header.phpage = Pages;

    AddGeneralPage(&Header, DisplayDevice);
    DeviceExtensions = AddShellPages(&Header, REGSTR_PATH_CONTROLSFOLDER L"\\Device", Settings);
    DisplayExtensions = AddShellPages(&Header, REGSTR_PATH_CONTROLSFOLDER L"\\Display", Settings);

    Opened = (PropertySheetW(&Header) != -1);

    if (DisplayExtensions != NULL)
        SHDestroyPropSheetExtArray(DisplayExtensions);
    if (DeviceExtensions != NULL)
        SHDestroyPropSheetExtArray(DeviceExtensions);

    IDataObject_Release(Settings);
    return Opened;
}
