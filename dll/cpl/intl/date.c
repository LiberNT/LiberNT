/*
 *  ReactOS
 *  Copyright (C) 2004 ReactOS Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */
/*
 * PROJECT:         ReactOS International Control Panel
 * FILE:            dll/cpl/intl/date.c
 * PURPOSE:         Date property page
 * PROGRAMMERS:     Eric Kohl
 *                  Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include "intl.h"

#define CENTURY_SPAN    99
#define LAST_YEAR       9999
#define YEAR_TEXT_SIZE  12

static
BOOL
IsDatePart(
    _In_ WCHAR Char)
{
    return Char == L'd' || Char == L'M' || Char == L'y' || Char == L' ';
}

static
BOOL
IsDateFormatValid(
    _In_ PCWSTR Format)
{
    BOOL Quoted = FALSE;
    PCWSTR Char;

    for (Char = Format; *Char; Char++)
    {
        if (*Char == L'\'')
            Quoted = !Quoted;
        else if (!Quoted && iswalnum(*Char) && !IsDatePart(*Char))
            return FALSE;
    }

    return !Quoted && Char != Format;
}

static
BOOL
IsDateSeparatorValid(
    _In_ PCWSTR Separator)
{
    PCWSTR Char;

    for (Char = Separator; *Char; Char++)
    {
        if (*Char == L'\'' || iswalnum(*Char))
            return FALSE;
    }

    return Char != Separator;
}

/* The first run of characters outside quotes that are no part of the date */
static
PCWSTR
FindDateSeparator(
    _In_ PCWSTR Format,
    _Out_ PSIZE_T Length)
{
    BOOL Quoted = FALSE;
    PCWSTR Char, End;

    for (Char = Format; *Char; Char++)
    {
        if (*Char == L'\'')
            Quoted = !Quoted;
        else if (!Quoted && !IsDatePart(*Char))
            break;
    }

    for (End = Char; *End && *End != L'\'' && !IsDatePart(*End); End++)
        ;

    *Length = End - Char;
    return Char;
}

static
BOOL
ReplaceDateSeparator(
    _In_ PCWSTR Format,
    _In_ PCWSTR Separator,
    _Out_writes_(Size) PWSTR Result,
    _In_ SIZE_T Size)
{
    BOOL Quoted = FALSE;
    PCWSTR Old, Part;
    SIZE_T OldLength, PartLength, Used = 0;

    Old = FindDateSeparator(Format, &OldLength);

    while (*Format)
    {
        if (*Format == L'\'')
            Quoted = !Quoted;

        if (!Quoted && OldLength && !wcsncmp(Format, Old, OldLength))
        {
            Part = Separator;
            PartLength = wcslen(Separator);
            Format += OldLength;
        }
        else
        {
            Part = Format++;
            PartLength = 1;
        }

        if (PartLength >= Size - Used)
            return FALSE;

        CopyMemory(&Result[Used], Part, PartLength * sizeof(WCHAR));
        Used += PartLength;
    }

    Result[Used] = UNICODE_NULL;
    return TRUE;
}

static
VOID
ReadText(
    _In_ HWND hwndDlg,
    _In_ INT Id,
    _Out_writes_z_(Size) PWSTR Text,
    _In_ UINT Size)
{
    Text[0] = UNICODE_NULL;
    SendDlgItemMessageW(hwndDlg, Id, WM_GETTEXT, Size, (LPARAM)Text);
}

static
BOOL
GetDateSetting(
    _In_ HWND hwndDlg,
    _Inout_ PGLOBALDATA pGlobalData)
{
    WCHAR LongFormat[MAX_LONGDATEFORMAT];
    WCHAR TypedFormat[MAX_SHORTDATEFORMAT];
    WCHAR ShortFormat[MAX_SHORTDATEFORMAT];
    WCHAR Separator[MAX_DATESEPARATOR];

    ReadText(hwndDlg, IDC_LONGDATEFMT_COMBO, LongFormat, _countof(LongFormat));
    if (!IsDateFormatValid(LongFormat))
    {
        PrintErrorMsgBox(IDS_ERROR_SYMBOL_FORMAT_LONG);
        return FALSE;
    }

    ReadText(hwndDlg, IDC_SHRTDATESEP_COMBO, Separator, _countof(Separator));
    if (!IsDateSeparatorValid(Separator))
    {
        PrintErrorMsgBox(IDS_ERROR_SYMBOL_SEPARATE);
        return FALSE;
    }

    ReadText(hwndDlg, IDC_SHRTDATEFMT_COMBO, TypedFormat, _countof(TypedFormat));
    if (!IsDateFormatValid(TypedFormat) ||
        !ReplaceDateSeparator(TypedFormat, Separator, ShortFormat, _countof(ShortFormat)))
    {
        PrintErrorMsgBox(IDS_ERROR_SYMBOL_FORMAT_SHORT);
        return FALSE;
    }

    wcscpy(pGlobalData->szLongDateFormat, LongFormat);
    wcscpy(pGlobalData->szShortDateFormat, ShortFormat);
    wcscpy(pGlobalData->szDateSep, Separator);
    return TRUE;
}

static
VOID
SelectOrAddText(
    _In_ HWND hwndCombo,
    _In_ PCWSTR Text)
{
    if (SendMessageW(hwndCombo, CB_SELECTSTRING, -1, (LPARAM)Text) != CB_ERR)
        return;

    SendMessageW(hwndCombo, CB_ADDSTRING, 0, (LPARAM)Text);
    SendMessageW(hwndCombo, CB_SELECTSTRING, -1, (LPARAM)Text);
}

static HWND hwndFormats;

static
BOOL
CALLBACK
AddDateFormat(
    _In_ PWSTR Format)
{
    SendMessageW(hwndFormats, CB_ADDSTRING, 0, (LPARAM)Format);
    return TRUE;
}

static
VOID
InitFormatBox(
    _In_ HWND hwndCombo,
    _In_ LCID Locale,
    _In_ DWORD Formats,
    _In_ UINT Size,
    _In_ PCWSTR Current)
{
    SendMessageW(hwndCombo, CB_LIMITTEXT, Size - 1, 0);
    SendMessageW(hwndCombo, CB_RESETCONTENT, 0, 0);

    hwndFormats = hwndCombo;
    EnumDateFormatsW(AddDateFormat, Locale, Formats);

    SelectOrAddText(hwndCombo, Current);
}

static
VOID
InitSeparatorBox(
    _In_ HWND hwndCombo,
    _In_ PCWSTR Current)
{
    static const PCWSTR Separators[] = { L".", L"/", L"-" };
    UINT i;

    SendMessageW(hwndCombo, CB_LIMITTEXT, MAX_DATESEPARATOR - 1, 0);
    SendMessageW(hwndCombo, CB_RESETCONTENT, 0, 0);

    for (i = 0; i < _countof(Separators); i++)
        SendMessageW(hwndCombo, CB_ADDSTRING, 0, (LPARAM)Separators[i]);

    SelectOrAddText(hwndCombo, Current);
}

static
INT
GetLastYear(
    _In_ LCID Locale)
{
    DWORD Year = 0;

    GetCalendarInfoW(Locale, CAL_GREGORIAN, CAL_ITWODIGITYEARMAX | CAL_RETURN_NUMBER, NULL, 0, &Year);
    return (INT)min(max(Year, CENTURY_SPAN), LAST_YEAR);
}

static
VOID
ShowYear(
    _In_ HWND hwndDlg,
    _In_ INT Id,
    _In_ PCWSTR Format,
    _In_ INT Year)
{
    WCHAR Text[YEAR_TEXT_SIZE];

    wsprintfW(Text, Format, Year);
    SendDlgItemMessageW(hwndDlg, Id, WM_SETTEXT, 0, (LPARAM)Text);
}

static
INT
GetSpinYear(
    _In_ HWND hwndDlg)
{
    return LOWORD(SendDlgItemMessageW(hwndDlg, IDC_SCR_MAX_YEAR, UDM_GETPOS, 0, 0));
}

static
VOID
SaveLastYear(
    _In_ HWND hwndDlg,
    _In_ LCID Locale)
{
    WCHAR Text[YEAR_TEXT_SIZE];

    _itow(GetSpinYear(hwndDlg), Text, DECIMAL_RADIX);
    SetCalendarInfoW(Locale, CAL_GREGORIAN, CAL_ITWODIGITYEARMAX, Text);
}

static
VOID
InitYears(
    _In_ HWND hwndDlg,
    _In_ LCID Locale)
{
    INT Year = GetLastYear(Locale);

    SendDlgItemMessageW(hwndDlg, IDC_FIRSTYEAR_EDIT, EM_LIMITTEXT, MAX_YEAR_EDIT, 0);
    SendDlgItemMessageW(hwndDlg, IDC_SECONDYEAR_EDIT, EM_LIMITTEXT, MAX_YEAR_EDIT, 0);

    ShowYear(hwndDlg, IDC_SECONDYEAR_EDIT, L"%04d", Year);
    ShowYear(hwndDlg, IDC_FIRSTYEAR_EDIT, L"%04d", Year - CENTURY_SPAN);

    SendDlgItemMessageW(hwndDlg, IDC_SCR_MAX_YEAR, UDM_SETRANGE, 0, MAKELONG(LAST_YEAR, CENTURY_SPAN));
    SendDlgItemMessageW(hwndDlg, IDC_SCR_MAX_YEAR, UDM_SETPOS, 0, MAKELONG(Year, 0));
}

static
VOID
ShowSample(
    _In_ HWND hwndDlg,
    _In_ INT Id,
    _In_ LCID Locale,
    _In_ PCWSTR Format)
{
    WCHAR Text[MAX_STR_SIZE];

    if (!GetDateFormatW(Locale, 0, NULL, Format, Text, _countof(Text)))
        Text[0] = UNICODE_NULL;

    SendDlgItemMessageW(hwndDlg, Id, WM_SETTEXT, 0, (LPARAM)Text);
}

static
VOID
ShowSamples(
    _In_ HWND hwndDlg,
    _In_ PGLOBALDATA pGlobalData)
{
    ShowSample(hwndDlg, IDC_SHRTDATESAMPLE_EDIT, pGlobalData->UserLCID, pGlobalData->szShortDateFormat);
    ShowSample(hwndDlg, IDC_LONGDATESAMPLE_EDIT, pGlobalData->UserLCID, pGlobalData->szLongDateFormat);
}

static
VOID
OnInitDialog(
    _In_ HWND hwndDlg,
    _Inout_ PGLOBALDATA pGlobalData)
{
    SetWindowLongPtrW(hwndDlg, DWLP_USER, (LONG_PTR)pGlobalData);

    InitYears(hwndDlg, pGlobalData->UserLCID);
    ShowSamples(hwndDlg, pGlobalData);
    InitFormatBox(GetDlgItem(hwndDlg, IDC_SHRTDATEFMT_COMBO),
                  pGlobalData->UserLCID,
                  DATE_SHORTDATE,
                  MAX_SHORTDATEFORMAT,
                  pGlobalData->szShortDateFormat);
    InitFormatBox(GetDlgItem(hwndDlg, IDC_LONGDATEFMT_COMBO),
                  pGlobalData->UserLCID,
                  DATE_LONGDATE,
                  MAX_LONGDATEFORMAT,
                  pGlobalData->szLongDateFormat);
    InitSeparatorBox(GetDlgItem(hwndDlg, IDC_SHRTDATESEP_COMBO), pGlobalData->szDateSep);

    /* TODO: other calendar types */
    pGlobalData->bEnableYearNotification = TRUE;
}

static
VOID
OnCommand(
    _In_ HWND hwndDlg,
    _In_opt_ PGLOBALDATA pGlobalData,
    _In_ WORD Id,
    _In_ WORD Code)
{
    switch (Id)
    {
        case IDC_SECONDYEAR_EDIT:
            if (Code == EN_CHANGE && pGlobalData != NULL && pGlobalData->bEnableYearNotification)
            {
                ShowYear(hwndDlg, IDC_FIRSTYEAR_EDIT, L"%d", GetSpinYear(hwndDlg) - CENTURY_SPAN);
                PropSheet_Changed(GetParent(hwndDlg), hwndDlg);
            }
            break;

        case IDC_CALTYPE_COMBO:
        case IDC_HIJCHRON_COMBO:
        case IDC_SHRTDATEFMT_COMBO:
        case IDC_LONGDATEFMT_COMBO:
        case IDC_SHRTDATESEP_COMBO:
            if (Code == CBN_SELCHANGE || Code == CBN_EDITCHANGE)
                PropSheet_Changed(GetParent(hwndDlg), hwndDlg);
            break;
    }
}

INT_PTR
CALLBACK
DatePageProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PGLOBALDATA pGlobalData = (PGLOBALDATA)GetWindowLongPtrW(hwndDlg, DWLP_USER);

    switch (uMsg)
    {
        case WM_INITDIALOG:
            OnInitDialog(hwndDlg, (PGLOBALDATA)((LPPROPSHEETPAGEW)lParam)->lParam);
            break;

        case WM_COMMAND:
            OnCommand(hwndDlg, pGlobalData, LOWORD(wParam), HIWORD(wParam));
            break;

        case WM_NOTIFY:
            if (((LPNMHDR)lParam)->code == (UINT)PSN_APPLY && GetDateSetting(hwndDlg, pGlobalData))
            {
                pGlobalData->bUserLocaleChanged = TRUE;
                SaveLastYear(hwndDlg, pGlobalData->UserLCID);
                ShowSamples(hwndDlg, pGlobalData);
            }
            break;
    }

    return FALSE;
}
