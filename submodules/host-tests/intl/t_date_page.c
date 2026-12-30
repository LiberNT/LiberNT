/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The date page stores a format and a separator of any length the user can type, or refuses them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>

INT iswalnum(WCHAR Char);
INT _wtoi(PCWSTR Text);
PWSTR _itow(INT Value, PWSTR Text, INT Radix);

#include "dll/cpl/intl/misc.c"
#include "dll/cpl/intl/date.c"
#include <hostcheck.h>

#define DIALOG ((HWND)(ULONG_PTR)0x100)
#define CONTROL(Id) ((HWND)(ULONG_PTR)(0x1000 + (Id)))
#define SENTINEL 0x5A5A5A5A

typedef struct _FAKE_CONTROL
{
    WCHAR Text[256];
    WPARAM Limit;
} FAKE_CONTROL;

static FAKE_CONTROL Controls[1024];
static PGLOBALDATA Data;
static UINT LastError, Errors;
static ULONG TwoDigitYearMax;
static BOOL SampleFails;
static WCHAR SavedYear[16];

INT iswalnum(WCHAR Char)
{
    return (Char >= L'0' && Char <= L'9') || (Char >= L'A' && Char <= L'Z') || (Char >= L'a' && Char <= L'z');
}

INT _wtoi(PCWSTR Text)
{
    (void)Text;
    return 0;
}

static INT PrintNumber(PWSTR Target, PCSTR Format, INT Value)
{
    CHAR Digits[16];
    INT Index, Length = snprintf(Digits, sizeof(Digits), Format, Value);

    for (Index = 0; Index <= Length; Index++)
        Target[Index] = Digits[Index];
    return Length;
}

PWSTR _itow(INT Value, PWSTR Text, INT Radix)
{
    HOST_CHECK(Radix == 10);
    PrintNumber(Text, "%d", Value);
    return Text;
}

VOID PrintErrorMsgBox(UINT Message)
{
    LastError = Message;
    Errors++;
}

HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, PVOID Block) { (void)Heap; (void)Flags; free(Block); return TRUE; }

PVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    (void)Heap;
    return (Flags & HEAP_ZERO_MEMORY) ? calloc(1, Size) : malloc(Size);
}

HWND WINAPI GetDlgItem(HWND Dialog, INT Id) { (void)Dialog; return CONTROL(Id); }
HWND WINAPI GetParent(HWND Window) { return Window; }
LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index) { (void)Window; (void)Index; return (LONG_PTR)Data; }

LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, INT Index, LONG_PTR Value)
{
    (void)Window; (void)Index;
    Data = (PGLOBALDATA)Value;
    return 0;
}

LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    FAKE_CONTROL *Control;
    SIZE_T Length;

    if (Window < CONTROL(0) || Window >= CONTROL(RTL_NUMBER_OF(Controls)))
        return 0;

    Control = &Controls[(ULONG_PTR)Window - (ULONG_PTR)CONTROL(0)];
    switch (Message)
    {
        case CB_LIMITTEXT:
        case EM_LIMITTEXT:
            Control->Limit = WParam;
            return TRUE;

        case WM_SETTEXT:
            wcscpy(Control->Text, (PCWSTR)LParam);
            return TRUE;

        case WM_GETTEXT:
            Length = min(wcslen(Control->Text), WParam - 1);
            memcpy((PWSTR)LParam, Control->Text, Length * sizeof(WCHAR));
            ((PWSTR)LParam)[Length] = UNICODE_NULL;
            return (LRESULT)Length;

        case UDM_GETPOS:
            return 2049;
    }

    return 0;
}

LRESULT WINAPI SendDlgItemMessageW(HWND Dialog, INT Id, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return SendMessageW(GetDlgItem(Dialog, Id), Message, WParam, LParam);
}

INT WINAPI GetDateFormatW(LCID Locale, DWORD Flags, CONST SYSTEMTIME *Date, LPCWSTR Format, LPWSTR Text, INT Size)
{
    (void)Locale; (void)Flags; (void)Date; (void)Format; (void)Size;
    if (SampleFails)
        return 0;
    wcscpy(Text, L"sample");
    return 7;
}

BOOL WINAPI EnumDateFormatsW(DATEFMT_ENUMPROCW Callback, LCID Locale, DWORD Flags)
{
    (void)Callback; (void)Locale; (void)Flags;
    return TRUE;
}

INT WINAPI GetCalendarInfoW(LCID Locale, CALID Calendar, CALTYPE Type, LPWSTR Text, INT Size, LPDWORD Value)
{
    (void)Locale; (void)Calendar; (void)Type; (void)Text; (void)Size;
    *Value = TwoDigitYearMax;
    return 2;
}

BOOL WINAPI SetCalendarInfoW(LCID Locale, CALID Calendar, CALTYPE Type, LPCWSTR Text)
{
    (void)Locale; (void)Calendar;
    HOST_CHECK(Type == CAL_ITWODIGITYEARMAX);
    wcscpy(SavedYear, Text);
    return TRUE;
}

INT WINAPIV wsprintfW(LPWSTR Target, LPCWSTR Format, ...)
{
    va_list Arguments;
    INT Value;

    va_start(Arguments, Format);
    Value = va_arg(Arguments, INT);
    va_end(Arguments);
    return PrintNumber(Target, wcscmp(Format, L"%04d") ? "%d" : "%04d", Value);
}

static VOID Type(INT Id, PCWSTR Text)
{
    FAKE_CONTROL *Control = &Controls[Id];
    SIZE_T Length = min(wcslen(Text), Control->Limit);

    memcpy(Control->Text, Text, Length * sizeof(WCHAR));
    Control->Text[Length] = UNICODE_NULL;
}

static VOID Open(VOID)
{
    static GLOBALDATA Global;
    PROPSHEETPAGEW Page = { 0 };

    memset(Controls, 0, sizeof(Controls));
    memset(&Global, 0, sizeof(Global));
    wcscpy(Global.szShortDateFormat, L"old short");
    wcscpy(Global.szLongDateFormat, L"old long");
    wcscpy(Global.szDateSep, L"+");
    Global.nFirstDayOfWeek = SENTINEL;
    Page.lParam = (LPARAM)&Global;
    DatePageProc(DIALOG, WM_INITDIALOG, 0, (LPARAM)&Page);
    HOST_CHECK(Data == &Global);
    LastError = Errors = 0;
}

static VOID Apply(PCWSTR Short, PCWSTR Separator, PCWSTR Long)
{
    NMHDR Header = { 0 };

    Open();
    Type(IDC_SHRTDATEFMT_COMBO, Short);
    Type(IDC_SHRTDATESEP_COMBO, Separator);
    Type(IDC_LONGDATEFMT_COMBO, Long);
    Header.code = PSN_APPLY;
    DatePageProc(DIALOG, WM_NOTIFY, 0, (LPARAM)&Header);
    HOST_CHECK(Data->nFirstDayOfWeek == SENTINEL);
}

static VOID CheckStored(PCWSTR Short, PCWSTR Separator)
{
    HOST_CHECK(Errors == 0);
    HOST_CHECK(Data->bUserLocaleChanged == TRUE);
    HOST_CHECK(wcscmp(Data->szShortDateFormat, Short) == 0);
    HOST_CHECK(wcscmp(Data->szDateSep, Separator) == 0);
    HOST_CHECK(wcscmp(Data->szLongDateFormat, L"d MMMM yyyy") == 0);
}

static VOID CheckRefused(UINT Message)
{
    HOST_CHECK(Errors == 1);
    HOST_CHECK(LastError == Message);
    HOST_CHECK(Data->bUserLocaleChanged == FALSE);
    HOST_CHECK(wcscmp(Data->szShortDateFormat, L"old short") == 0);
    HOST_CHECK(wcscmp(Data->szLongDateFormat, L"old long") == 0);
    HOST_CHECK(wcscmp(Data->szDateSep, L"+") == 0);
}

static VOID Repeat(PWSTR Target, PCWSTR Part, ULONG Count)
{
    *Target = UNICODE_NULL;
    while (Count--)
        wcscat(Target, Part);
}

static VOID TestSeparators(VOID)
{
    Apply(L"dd.MM.yyyy", L"/", L"d MMMM yyyy");
    CheckStored(L"dd/MM/yyyy", L"/");
    HOST_CHECK(wcscmp(SavedYear, L"2049") == 0);

    Apply(L"dd/MM/yyyy", L"---", L"d MMMM yyyy");
    CheckStored(L"dd---MM---yyyy", L"---");

    Apply(L"d--M-y", L"/", L"d MMMM yyyy");
    CheckStored(L"d/M-y", L"/");

    Apply(L"d'. of 'MM.yyyy", L"/", L"d MMMM yyyy");
    CheckStored(L"d'. of 'MM/yyyy", L"/");

    Apply(L"'n.'dd/MM", L"-", L"d MMMM yyyy");
    CheckStored(L"'n.'dd-MM", L"-");

    Apply(L"yyyyMMdd", L"/", L"d MMMM yyyy");
    CheckStored(L"yyyyMMdd", L"/");
}

static VOID TestRefused(VOID)
{
    Apply(L"dd.MM.yyyy", L"a", L"d MMMM yyyy");
    CheckRefused(IDS_ERROR_SYMBOL_SEPARATE);
    Apply(L"dd.MM.yyyy", L"'", L"d MMMM yyyy");
    CheckRefused(IDS_ERROR_SYMBOL_SEPARATE);
    Apply(L"dd.MM.yyyy", L"", L"d MMMM yyyy");
    CheckRefused(IDS_ERROR_SYMBOL_SEPARATE);
    Apply(L"dd.MM.yyyyq", L"/", L"d MMMM yyyy");
    CheckRefused(IDS_ERROR_SYMBOL_FORMAT_SHORT);
    Apply(L"", L"/", L"d MMMM yyyy");
    CheckRefused(IDS_ERROR_SYMBOL_FORMAT_SHORT);
    Apply(L"dd.MM.yyyy", L"/", L"d 'MMMM yyyy");
    CheckRefused(IDS_ERROR_SYMBOL_FORMAT_LONG);
}

static VOID TestLongestTexts(VOID)
{
    WCHAR Format[256], Expected[256];

    Repeat(Format, L"d/", 26);
    wcscat(Format, L"y");
    Repeat(Expected, L"d--", 26);
    wcscat(Expected, L"y");
    HOST_CHECK(wcslen(Expected) == MAX_SHORTDATEFORMAT - 1);
    Apply(Format, L"--", L"d MMMM yyyy");
    CheckStored(Expected, L"--");

    Repeat(Format, L"d/", 27);
    Apply(Format, L"--", L"d MMMM yyyy");
    CheckRefused(IDS_ERROR_SYMBOL_FORMAT_SHORT);

    Repeat(Format, L"d/", 60);
    Apply(Format, L"---", L"d MMMM yyyy");
    CheckRefused(IDS_ERROR_SYMBOL_FORMAT_SHORT);
}

static VOID TestSeparatorLimit(VOID)
{
    Apply(L"dd.MM.yyyy", L"----", L"d MMMM yyyy");
    CheckStored(L"dd---MM---yyyy", L"---");
}

static VOID TestSamples(VOID)
{
    Open();
    HOST_CHECK(wcscmp(Controls[IDC_SHRTDATESAMPLE_EDIT].Text, L"sample") == 0);
    HOST_CHECK(wcscmp(Controls[IDC_SECONDYEAR_EDIT].Text, L"2049") == 0);
    HOST_CHECK(wcscmp(Controls[IDC_FIRSTYEAR_EDIT].Text, L"1950") == 0);

    SampleFails = TRUE;
    Open();
    SampleFails = FALSE;
    HOST_CHECK(Controls[IDC_SHRTDATESAMPLE_EDIT].Text[0] == UNICODE_NULL);
    HOST_CHECK(Controls[IDC_LONGDATESAMPLE_EDIT].Text[0] == UNICODE_NULL);

    TwoDigitYearMax = 1999999999;
    Open();
    HOST_CHECK(wcscmp(Controls[IDC_SECONDYEAR_EDIT].Text, L"9999") == 0);
    HOST_CHECK(wcscmp(Controls[IDC_FIRSTYEAR_EDIT].Text, L"9900") == 0);
    TwoDigitYearMax = 2049;
}

int main(int argc, char **argv)
{
    static VOID (* const Tests[])(VOID) = { TestSeparators, TestRefused, TestSamples, TestSeparatorLimit, TestLongestTexts };
    ULONG Index;

    TwoDigitYearMax = 2049;
    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        if (argc < 2 || (ULONG)atoi(argv[1]) == Index)
            Tests[Index]();
    }

    return HOST_CHECK_DONE();
}
