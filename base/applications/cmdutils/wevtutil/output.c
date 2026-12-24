/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Write text and error messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wevtutil.h"

static BOOL UnicodeOutput;
static BOOL Started;

VOID
SetUnicodeOutput(VOID)
{
    UnicodeOutput = TRUE;
}

static VOID
WriteBytes(HANDLE File, const VOID *Data, SIZE_T Size)
{
    const BYTE *Bytes = Data;
    DWORD Written;

    while (Size != 0)
    {
        if (!WriteFile(File, Bytes, (DWORD)min(Size, 0x10000), &Written, NULL) || Written == 0)
            return;
        Bytes += Written;
        Size -= Written;
    }
}

static VOID
WriteStream(DWORD Stream, PCWSTR Text, SIZE_T Length, BOOL Wide)
{
    const HANDLE File = GetStdHandle(Stream);
    const UINT CodePage = GetConsoleOutputCP() != 0 ? GetConsoleOutputCP() : GetOEMCP();
    CHAR Bytes[4 * 1024];
    DWORD Mode, Part;
    int Size;

    while (Length != 0)
    {
        Part = (DWORD)min(Length, 1024);
        if (Part < Length && IS_HIGH_SURROGATE(Text[Part - 1]))
            Part--;
        if (GetConsoleMode(File, &Mode))
            WriteConsoleW(File, Text, Part, &Mode, NULL);
        else if (Wide)
            WriteBytes(File, Text, Part * sizeof(WCHAR));
        else
        {
            Size = WideCharToMultiByte(CodePage, 0, Text, Part, Bytes, sizeof(Bytes), NULL, NULL);
            WriteBytes(File, Bytes, Size);
        }
        Text += Part;
        Length -= Part;
    }
}

VOID
Write(PCWSTR Text, SIZE_T Length)
{
    static const WCHAR Mark = 0xFEFF;
    DWORD Mode;

    if (UnicodeOutput && !Started && !GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &Mode))
        WriteBytes(GetStdHandle(STD_OUTPUT_HANDLE), &Mark, sizeof(Mark));
    Started = TRUE;
    WriteStream(STD_OUTPUT_HANDLE, Text, Length, UnicodeOutput);
}

VOID
Print(PCWSTR Format, ...)
{
    va_list List;
    PWSTR Text;
    int Length;

    va_start(List, Format);
    Length = _vscwprintf(Format, List);
    va_end(List);
    if (Length < 0)
        return;
    Text = HeapAlloc(GetProcessHeap(), 0, (Length + 1) * sizeof(WCHAR));
    if (Text == NULL)
        return;
    va_start(List, Format);
    _vsnwprintf(Text, Length + 1, Format, List);
    va_end(List);
    Write(Text, Length);
    HeapFree(GetProcessHeap(), 0, Text);
}

VOID
PrintXml(PCWSTR Text)
{
    PCWSTR Name;
    SIZE_T Length;

    while (*Text != UNICODE_NULL)
    {
        Length = wcscspn(Text, L"<>&\"");
        Write(Text, Length);
        Text += Length;
        if (*Text == UNICODE_NULL)
            break;
        if (*Text == L'<')
            Name = L"&lt;";
        else if (*Text == L'>')
            Name = L"&gt;";
        else if (*Text == L'&')
            Name = L"&amp;";
        else
            Name = L"&quot;";
        Write(Name, wcslen(Name));
        Text++;
    }
}

static PWSTR
FormatText(UINT Id, va_list *List)
{
    WCHAR Format[512];
    PWSTR Text = NULL;

    if (!LoadStringW(GetModuleHandleW(NULL), Id, Format, ARRAYSIZE(Format)))
        return NULL;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_STRING, Format, 0, 0, (PWSTR)&Text, 0, List);
    return Text;
}

PWSTR
LoadText(UINT Id, ...)
{
    va_list List;
    PWSTR Text;

    va_start(List, Id);
    Text = FormatText(Id, &List);
    va_end(List);
    return Text;
}

VOID
PrintResource(UINT Id)
{
    PCWSTR Text;
    const int Length = LoadStringW(GetModuleHandleW(NULL), Id, (PWSTR)&Text, 0);

    if (Length > 0)
        Write(Text, Length);
}

VOID
PrintMessage(UINT Id, ...)
{
    va_list List;
    PWSTR Text;

    va_start(List, Id);
    Text = FormatText(Id, &List);
    va_end(List);
    if (Text == NULL)
        return;
    Write(Text, wcslen(Text));
    Write(L"\n", 1);
    LocalFree(Text);
}

VOID
ReportText(PCWSTR Text)
{
    WriteStream(STD_ERROR_HANDLE, Text, wcslen(Text), FALSE);
}

VOID
ReportResource(UINT Id, ...)
{
    va_list List;
    PWSTR Text;

    va_start(List, Id);
    Text = FormatText(Id, &List);
    va_end(List);
    if (Text == NULL)
        return;
    ReportText(Text);
    LocalFree(Text);
}

VOID
ReportSystem(DWORD Error)
{
    const DWORD Flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    PWSTR Text = NULL;
    WCHAR Number[24];

    if (FormatMessageW(Flags, NULL, Error, 0, (PWSTR)&Text, 0, NULL))
    {
        ReportText(Text);
        LocalFree(Text);
        return;
    }
    _snwprintf(Number, ARRAYSIZE(Number), L"0x%lx\r\n", Error);
    ReportText(Number);
}

DWORD
Report(DWORD Error, UINT Id, PCWSTR Name)
{
    ReportResource(Id, Name);
    ReportSystem(Error);
    return Error;
}

DWORD
ReportQuery(DWORD Error)
{
    WCHAR Text[1024];
    DWORD Used;

    if (EvtGetExtendedStatus(ARRAYSIZE(Text), Text, &Used) == ERROR_SUCCESS && Used > 1)
    {
        ReportText(Text);
        ReportText(L"\r\n\n");
    }
    return Report(Error, IDS_OPEN_QUERY, NULL);
}
