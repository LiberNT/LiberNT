/*
 * PROJECT:     LiberNT Robocopy
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Output to the console and the log file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "robocopy.h"

static HANDLE LogFile = INVALID_HANDLE_VALUE;
static BOOL LogUnicode;
static BOOL OutputMarked;
static SRWLOCK OutputLock = SRWLOCK_INIT;

VOID
RcLock(VOID)
{
    AcquireSRWLockExclusive(&OutputLock);
}

VOID
RcUnlock(VOID)
{
    ReleaseSRWLockExclusive(&OutputLock);
}

PVOID
RcAlloc(_In_ SIZE_T Size)
{
    PVOID Memory = calloc(1, Size);

    if (!Memory)
        ExitProcess(RC_FATAL);
    return Memory;
}

PWSTR
RcFormatV(_In_ PCWSTR Format, _In_ va_list Arguments)
{
    SIZE_T Size = 256;
    va_list Copy;
    PWSTR Text;
    int Length;

    for (;;)
    {
        Text = RcAlloc(Size * sizeof(WCHAR));
        va_copy(Copy, Arguments);
        Length = _vsnwprintf(Text, Size, Format, Copy);
        va_end(Copy);
        if (Length >= 0 && (SIZE_T)Length < Size)
            return Text;
        free(Text);
        Size *= 4;
    }
}

PWSTR
RcFormat(_In_ PCWSTR Format, ...)
{
    va_list Arguments;
    PWSTR Text;

    va_start(Arguments, Format);
    Text = RcFormatV(Format, Arguments);
    va_end(Arguments);
    return Text;
}

VOID
RcListAdd(_Inout_ PRC_LIST List, _In_ PCWSTR Item)
{
    PWSTR *Items = realloc(List->Items, (List->Count + 1) * sizeof(*Items));

    if (!Items)
        ExitProcess(RC_FATAL);
    List->Items = Items;
    Items[List->Count++] = RcFormat(L"%s", Item);
}

PWSTR
RcExpandLines(_In_ PCWSTR Text, _Out_ PULONG Length)
{
    SIZE_T Index, Used = 0, Count = wcslen(Text);
    PWSTR Expanded = RcAlloc((2 * Count + 1) * sizeof(WCHAR));

    for (Index = 0; Index < Count; ++Index)
    {
        if (Text[Index] == L'\n')
            Expanded[Used++] = L'\r';
        Expanded[Used++] = Text[Index];
    }
    *Length = (ULONG)Used;
    return Expanded;
}

static VOID
RcWriteEncoded(_In_ HANDLE Handle, _In_ PCWSTR Text, _In_ BOOL Unicode)
{
    ULONG Length;
    DWORD Written;
    PWSTR Expanded = RcExpandLines(Text, &Length);
    UINT CodePage = GetOEMCP();
    CHAR *Bytes;
    int Size;

    if (Unicode)
    {
        WriteFile(Handle, Expanded, Length * sizeof(WCHAR), &Written, NULL);
    }
    else if (Length)
    {
        Size = WideCharToMultiByte(CodePage, 0, Expanded, (int)Length, NULL, 0, NULL, NULL);
        Bytes = RcAlloc(Size + 1);
        WideCharToMultiByte(CodePage, 0, Expanded, (int)Length, Bytes, Size, NULL, NULL);
        WriteFile(Handle, Bytes, Size, &Written, NULL);
        free(Bytes);
    }
    free(Expanded);
}

BOOL
RcOpenLog(_In_ PCWSTR Path, _In_ BOOL Append, _In_ BOOL Unicode)
{
    static const WCHAR Mark = 0xFEFF;
    WCHAR Found = 0;
    DWORD Size = 0;
    HANDLE Handle = CreateFileW(Path, Append ? FILE_APPEND_DATA | FILE_GENERIC_READ : GENERIC_WRITE, FILE_SHARE_READ,
                                NULL, Append ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    if (Append && Unicode && !ReadFile(Handle, &Found, sizeof(Found), &Size, NULL))
        Size = 0;
    if (Size)
        Unicode = Found == Mark;
    else if (Unicode)
        WriteFile(Handle, &Mark, sizeof(Mark), &Size, NULL);
    RcPrintResource(IDS_LOG_FILE, Path);
    if (LogFile != INVALID_HANDLE_VALUE)
        CloseHandle(LogFile);
    LogFile = Handle;
    LogUnicode = Unicode;
    return TRUE;
}

VOID
RcWrite(_In_ PCWSTR Text)
{
    HANDLE Output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD Mode;

    if (LogFile != INVALID_HANDLE_VALUE)
    {
        RcWriteEncoded(LogFile, Text, LogUnicode);
        if (!Options.On[OptTee])
            return;
    }
    if (!Options.On[OptUnicode] || GetConsoleMode(Output, &Mode))
    {
        CmdWrite(STD_OUTPUT_HANDLE, Text);
        return;
    }
    if (!OutputMarked)
        RcWriteEncoded(Output, L"\xFEFF", TRUE);
    OutputMarked = TRUE;
    RcWriteEncoded(Output, Text, TRUE);
}

static VOID
RcPrintV(_In_ PCWSTR Format, _In_ va_list Arguments)
{
    PWSTR Text = RcFormatV(Format, Arguments);

    RcWrite(Text);
    free(Text);
}

VOID
RcPrint(_In_ PCWSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    RcPrintV(Format, Arguments);
    va_end(Arguments);
}

VOID
RcPrintResource(_In_ UINT Id, ...)
{
    PCWSTR Format = CmdLoadString(Id);
    va_list Arguments;

    va_start(Arguments, Id);
    RcPrintV(Format, Arguments);
    va_end(Arguments);
    free((PVOID)Format);
}

VOID
RcPrintError(_In_ DWORD Error, _In_ UINT Verb, _In_ PCWSTR Path)
{
    PCWSTR VerbText = CmdLoadString(Verb);
    PWSTR Message = NULL;
    SYSTEMTIME Now;

    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                   Error, 0, (PWSTR)&Message, 0, NULL);
    if (Message)
        Message[wcscspn(Message, L"\r\n")] = UNICODE_NULL;
    GetLocalTime(&Now);
    RcPrintResource(IDS_ERROR, Now.wYear, Now.wMonth, Now.wDay, Now.wHour, Now.wMinute, Now.wSecond, Error, Error,
                    VerbText, Path, Message ? Message : L"");
    LocalFree(Message);
    free((PVOID)VerbText);
}

VOID
RcPrintDirectory(_In_ UINT Label, _In_ LONG Count, _In_ PCWSTR Path)
{
    PCWSTR Text = Options.On[OptNc] ? NULL : CmdLoadString(Label);
    WCHAR Number[16] = L"";

    if (!Options.On[OptNs] || Options.On[OptBytes])
        _snwprintf(Number, ARRAYSIZE(Number), L"%8ld", Count);
    RcPrint(L"\t%s%s\t%s\n", Text ? Text : L"", Number, Path);
    free((PVOID)Text);
}

static VOID
RcFormatFileSize(_In_ ULONGLONG Size, _Out_writes_(Count) PWSTR Text, _In_ ULONG Count)
{
    ULONGLONG Unit = RC_MEGABYTE;
    WCHAR Letter = L'm';

    if (Options.On[OptBytes] || Size < RC_MEGABYTE)
    {
        _snwprintf(Text, Count, L"%8I64u", Size);
        return;
    }
    if (Size >= 1024ULL * RC_MEGABYTE)
    {
        Unit *= 1024;
        Letter = L'g';
    }
    _snwprintf(Text, Count, L"%4I64u.%I64u %c", Size / Unit, Size % Unit * 10 / Unit, Letter);
}

VOID
RcPrintFile(_In_ UINT Label, _In_ const RC_INFO *Info, _In_ PCWSTR Name)
{
    PCWSTR Text = Options.On[OptNc] ? NULL : CmdLoadString(Label);
    WCHAR Size[32] = L"", Time[32] = L"";
    SYSTEMTIME Written;

    if (!Options.On[OptNs] || Options.On[OptBytes])
        RcFormatFileSize(Info->Size, Size, ARRAYSIZE(Size));
    if (Options.On[OptTs] && FileTimeToSystemTime((const FILETIME *)&Info->Times.Written, &Written))
    {
        _snwprintf(Time, ARRAYSIZE(Time), L" %04u/%02u/%02u %02u:%02u:%02u", Written.wYear, Written.wMonth,
                   Written.wDay, Written.wHour, Written.wMinute, Written.wSecond);
    }
    RcPrint(L"\t%s\t\t%s%s\t%s", Text ? Text : L"  ", Size, Time, Name);
    free((PVOID)Text);
}

VOID
RcPrintTime(_In_ UINT Id)
{
    WCHAR Date[128] = L"", Time[64] = L"";
    PWSTR Text;

    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_LONGDATE, NULL, NULL, Date, ARRAYSIZE(Date));
    GetTimeFormatW(LOCALE_USER_DEFAULT, 0, NULL, NULL, Time, ARRAYSIZE(Time));
    Text = RcFormat(L"%s %s", Date, Time);
    RcPrintResource(Id, Text);
    free(Text);
}

static VOID
RcFormatTotal(_In_ ULONGLONG Size, _In_ BOOL Bytes, _Out_writes_(Count) PWSTR Text, _In_ ULONG Count)
{
    static const struct { WCHAR Letter; ULONG Scale; int Digits; } Units[] =
    {
        { L'k', 10, 1 }, { L'm', 100, 2 }, { L'g', 1000, 3 }, { L't', 1000, 3 }
    };
    ULONGLONG Unit = 1024;
    ULONG Index = 0;

    if (!Bytes || Options.On[OptBytes] || Size < 1024)
    {
        _snwprintf(Text, Count, L"%I64u", Size);
        return;
    }
    while (Index + 1 < ARRAYSIZE(Units) && Size / Unit >= 1024)
    {
        Unit *= 1024;
        ++Index;
    }
    _snwprintf(Text, Count, L"%I64u.%0*I64u %c", Size / Unit, Units[Index].Digits,
               (Size % Unit) * Units[Index].Scale / Unit, Units[Index].Letter);
}

static VOID
RcFormatTicks(_In_ ULONGLONG Ticks, _Out_writes_(Count) PWSTR Text, _In_ ULONG Count)
{
    ULONGLONG Seconds = Ticks / 10000000;

    _snwprintf(Text, Count, L"%I64u:%02u:%02u", Seconds / 3600, (ULONG)(Seconds / 60 % 60), (ULONG)(Seconds % 60));
}

static VOID
RcFormatGroups(_In_ ULONGLONG Value, _In_ int Thousandths, _Out_writes_(Count) PWSTR Text, _In_ ULONG Count)
{
    WCHAR Digits[32], Grouped[48];
    ULONG Length, Index, Used = 0;

    _snwprintf(Digits, ARRAYSIZE(Digits), L"%I64u", Value);
    Length = (ULONG)wcslen(Digits);
    for (Index = 0; Index < Length; ++Index)
    {
        if (Index && (Length - Index) % 3 == 0)
            Grouped[Used++] = L',';
        Grouped[Used++] = Digits[Index];
    }
    Grouped[Used] = UNICODE_NULL;
    if (Thousandths < 0)
        _snwprintf(Text, Count, L"%s", Grouped);
    else
        _snwprintf(Text, Count, L"%s.%03d", Grouped, Thousandths);
}

VOID
RcPrintSummary(_In_ ULONGLONG Elapsed)
{
    static const UINT Titles[CountMaximum] =
    {
        IDS_TOTAL, IDS_COPIED, IDS_SKIPPED, IDS_MISMATCH, IDS_FAILED, IDS_EXTRAS
    };
    static const UINT Rows[] = { IDS_SUMMARY_DIRS, IDS_SUMMARY_FILES, IDS_SUMMARY_BYTES };
    const ULONGLONG *Values[] = { Stats.Dirs, Stats.Files, Stats.Bytes };
    WCHAR Text[ARRAYSIZE(Rows)][CountMaximum][32], Times[4][32], Rate[2][64];
    ULONGLONG Speed, Minute;
    int Width[CountMaximum];
    ULONG Row, Column;
    PCWSTR Title;

    for (Column = 0; Column < CountMaximum; ++Column)
    {
        Width[Column] = 10;
        for (Row = 0; Row < ARRAYSIZE(Rows); ++Row)
        {
            RcFormatTotal(Values[Row][Column], Values[Row] == Stats.Bytes, Text[Row][Column], ARRAYSIZE(Text[0][0]));
            Width[Column] = max(Width[Column], (int)wcslen(Text[Row][Column]) + 1);
        }
    }
    RcPrintResource(IDS_RULE);
    RcPrint(L"%10s", L"");
    for (Column = 0; Column < CountMaximum; ++Column)
    {
        Title = CmdLoadString(Titles[Column]);
        RcPrint(L"%*s", Width[Column], Title);
        free((PVOID)Title);
    }
    RcWrite(L"\n");
    for (Row = 0; Row < ARRAYSIZE(Rows); ++Row)
    {
        RcPrintResource(Rows[Row]);
        for (Column = 0; Column < CountMaximum; ++Column)
            RcPrint(L"%*s", Width[Column], Text[Row][Column]);
        RcWrite(L"\n");
    }
    RcFormatTicks(Elapsed, Times[0], ARRAYSIZE(Times[0]));
    RcFormatTicks(Stats.Ticks[CountCopied], Times[1], ARRAYSIZE(Times[1]));
    RcFormatTicks(Stats.Ticks[CountFailed], Times[2], ARRAYSIZE(Times[2]));
    RcFormatTicks(Stats.Ticks[CountExtras], Times[3], ARRAYSIZE(Times[3]));
    RcPrintResource(IDS_SUMMARY_TIMES, Times[0], Times[1], L"", Times[2], Times[3]);
    if (Stats.Bytes[CountCopied] && Stats.Ticks[CountCopied] && !Options.On[OptList])
    {
        Speed = (ULONGLONG)((double)Stats.Bytes[CountCopied] * 10000000.0 / (double)Stats.Ticks[CountCopied]);
        Minute = (ULONGLONG)((double)Speed * 60000.0 / RC_MEGABYTE);
        RcFormatGroups(Speed, -1, Rate[0], ARRAYSIZE(Rate[0]));
        RcFormatGroups(Minute / 1000, (int)(Minute % 1000), Rate[1], ARRAYSIZE(Rate[1]));
        RcPrintResource(IDS_SPEED, Rate[0], Rate[1]);
    }
    RcPrintTime(IDS_ENDED);
}
