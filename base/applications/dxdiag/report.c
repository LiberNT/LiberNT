/*
 * PROJECT:     LiberNT DirectX Diagnostic Tool
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Save the information of the pages to a text or XML file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winver.h>

typedef struct
{
    UINT ControlId;
    PCWSTR Name;
    PCWSTR Tag;
} REPORT_FIELD;

typedef struct
{
    HANDLE File;
    BOOL Xml;
    BOOL Failed;
} REPORT, *PREPORT;

static const REPORT_FIELD SystemFields[] =
{
    { IDC_STATIC_COMPUTER, L"Machine name", L"MachineName" },
    { IDC_STATIC_OS, L"Operating System", L"OperatingSystem" },
    { IDC_STATIC_LANG, L"Language", L"Language" },
    { IDC_STATIC_MANU, L"System Manufacturer", L"SystemManufacturer" },
    { IDC_STATIC_MODEL, L"System Model", L"SystemModel" },
    { IDC_STATIC_BIOS, L"BIOS", L"BIOS" },
    { IDC_STATIC_PROC, L"Processor", L"Processor" },
    { IDC_STATIC_MEM, L"Memory", L"Memory" },
    { IDC_STATIC_SWAP, L"Page File", L"PageFile" },
};

static const REPORT_FIELD DisplayFields[] =
{
    { IDC_STATIC_ADAPTER_ID, L"Card name", L"CardName" },
    { IDC_STATIC_ADAPTER_VENDOR, L"Manufacturer", L"Manufacturer" },
    { IDC_STATIC_ADAPTER_CHIP, L"Chip type", L"ChipType" },
    { IDC_STATIC_ADAPTER_DAC, L"DAC type", L"DACType" },
    { IDC_STATIC_ADAPTER_MEM, L"Display Memory", L"DisplayMemory" },
    { IDC_STATIC_ADAPTER_MODE, L"Current Mode", L"CurrentMode" },
    { IDC_STATIC_ADAPTER_MONITOR, L"Monitor Name", L"MonitorName" },
    { IDC_STATIC_ADAPTER_DRIVER, L"Driver Name", L"DriverName" },
    { IDC_STATIC_ADAPTER_VERSION, L"Driver File Version", L"DriverFileVersion" },
    { IDC_STATIC_ADAPTER_FEATURE_LEVELS, L"Feature Levels", L"FeatureLevels" },
    { IDC_STATIC_ADAPTER_DRIVER_MODEL, L"Driver Model", L"DriverModel" },
};

static const REPORT_FIELD SoundFields[] =
{
    { IDC_STATIC_DSOUND_NAME, L"Description", L"Description" },
    { IDC_STATIC_DSOUND_DEVICEID, L"Hardware ID", L"HardwareID" },
    { IDC_STATIC_DSOUND_DRIVER, L"Driver Name", L"DriverName" },
    { IDC_STATIC_DSOUND_VERSION, L"Driver Version", L"DriverVersion" },
    { IDC_STATIC_ADAPTER_PROVIDER, L"Driver Provider", L"DriverProvider" },
};

BOOL ParseReportCommandLine(PCWSTR CommandLine, PREPORT_OPTIONS Options)
{
    static const PCWSTR Ignored[] = { L"whql:on", L"whql:off", L"dontskip", L"64bit" };
    PCWSTR Name, End;
    SIZE_T Length;
    UINT i;

    ZeroMemory(Options, sizeof(*Options));
    for (;;)
    {
        while (*CommandLine == L' ')
            CommandLine++;
        if (*CommandLine != L'/' && *CommandLine != L'-')
            return FALSE;
        CommandLine++;
        for (i = 0; i < ARRAYSIZE(Ignored); i++)
        {
            Length = wcslen(Ignored[i]);
            if (!_wcsnicmp(CommandLine, Ignored[i], Length) && (CommandLine[Length] == L' ' || !CommandLine[Length]))
                break;
        }
        if (i == ARRAYSIZE(Ignored))
            break;
        CommandLine += Length;
    }

    if (towlower(*CommandLine) != L't' && towlower(*CommandLine) != L'x')
        return FALSE;
    Options->Xml = (towlower(*CommandLine++) == L'x');
    if (*CommandLine != L' ')
        return FALSE;
    while (*CommandLine == L' ')
        CommandLine++;
    End = CommandLine + wcslen(CommandLine);
    while (End > CommandLine && End[-1] == L' ')
        End--;
    if (End - CommandLine >= 2 && *CommandLine == L'"' && End[-1] == L'"')
    {
        CommandLine++;
        End--;
    }
    if (End == CommandLine ||
        FAILED(StringCchCopyNW(Options->Path, ARRAYSIZE(Options->Path), CommandLine, End - CommandLine)))
        return FALSE;
    Name = wcsrchr(Options->Path, L'\\');
    if (wcschr(Name ? Name : Options->Path, L'.'))
        return TRUE;
    return SUCCEEDED(StringCchCatW(Options->Path, ARRAYSIZE(Options->Path), Options->Xml ? L".xml" : L".txt"));
}

static VOID WriteText(PREPORT Report, PCWSTR Text)
{
    UINT CodePage = Report->Xml ? CP_UTF8 : CP_ACP;
    INT Length = WideCharToMultiByte(CodePage, 0, Text, -1, NULL, 0, NULL, NULL);
    PSTR Buffer = Length > 0 ? HeapAlloc(GetProcessHeap(), 0, Length) : NULL;
    DWORD Written;

    if (!Buffer || !WideCharToMultiByte(CodePage, 0, Text, -1, Buffer, Length, NULL, NULL) ||
        !WriteFile(Report->File, Buffer, Length - 1, &Written, NULL) || Written != (DWORD)Length - 1)
        Report->Failed = TRUE;
    if (Buffer)
        HeapFree(GetProcessHeap(), 0, Buffer);
}

static VOID WriteEscaped(PREPORT Report, PCWSTR Text)
{
    WCHAR Character[2] = { 0 };

    for (; *Text; Text++)
    {
        Character[0] = *Text;
        if (*Text == L'&')
            WriteText(Report, L"&amp;");
        else if (*Text == L'<')
            WriteText(Report, L"&lt;");
        else if (*Text == L'>')
            WriteText(Report, L"&gt;");
        else if (IS_HIGH_SURROGATE(Text[0]) && IS_LOW_SURROGATE(Text[1]))
        {
            WCHAR Pair[3] = { Text[0], Text[1], UNICODE_NULL };

            WriteText(Report, Pair);
            Text++;
        }
        else if (*Text >= L' ')
            WriteText(Report, Character);
    }
}

static VOID WriteTag(PREPORT Report, PCWSTR Tag, BOOL Close)
{
    if (!Report->Xml)
        return;
    WriteText(Report, Close ? L"</" : L"<");
    WriteText(Report, Tag);
    WriteText(Report, L">");
}

static VOID WriteCaption(PREPORT Report, PCWSTR Caption, PCWSTR Tag)
{
    WCHAR Line[32];
    SIZE_T i;

    WriteTag(Report, Tag, FALSE);
    if (Report->Xml)
        return;
    for (i = 0; i < wcslen(Caption) && i < ARRAYSIZE(Line) - 1; i++)
        Line[i] = L'-';
    Line[i] = UNICODE_NULL;
    WriteText(Report, Line);
    WriteText(Report, L"\r\n");
    WriteText(Report, Caption);
    WriteText(Report, L"\r\n");
    WriteText(Report, Line);
    WriteText(Report, L"\r\n");
}

static VOID WriteField(PREPORT Report, INT Width, PCWSTR Name, PCWSTR Tag, PCWSTR Value)
{
    WCHAR Label[32];

    if (Report->Xml)
    {
        WriteTag(Report, Tag, FALSE);
        WriteEscaped(Report, Value);
        WriteTag(Report, Tag, TRUE);
        return;
    }
    StringCchPrintfW(Label, ARRAYSIZE(Label), L"%*s: ", Width, Name);
    WriteText(Report, Label);
    WriteText(Report, Value);
    WriteText(Report, L"\r\n");
}

static VOID WriteFields(PREPORT Report, HWND Page, INT Width, const REPORT_FIELD *Fields, UINT Count)
{
    WCHAR Value[1024];
    UINT i;

    for (i = 0; i < Count; i++)
    {
        GetDlgItemTextW(Page, Fields[i].ControlId, Value, ARRAYSIZE(Value));
        WriteField(Report, Width, Fields[i].Name, Fields[i].Tag, Value);
    }
}

static VOID FormatOwnVersion(PWSTR Version, SIZE_T Count)
{
    HRSRC Resource = FindResourceW(NULL, MAKEINTRESOURCEW(VS_VERSION_INFO), RT_VERSION);
    HGLOBAL Block = Resource ? LoadResource(NULL, Resource) : NULL;
    DWORD Size = Resource ? SizeofResource(NULL, Resource) : 0;
    PVOID Copy = Block ? HeapAlloc(GetProcessHeap(), 0, Size) : NULL;
    VS_FIXEDFILEINFO *Info;
    UINT Length;

    *Version = UNICODE_NULL;
    if (!Copy)
        return;
    CopyMemory(Copy, LockResource(Block), Size);
    if (VerQueryValueW(Copy, L"\\", (PVOID *)&Info, &Length))
        StringCchPrintfW(Version, Count, L"%u.%02u.%u.%u", HIWORD(Info->dwFileVersionMS), LOWORD(Info->dwFileVersionMS),
                         HIWORD(Info->dwFileVersionLS), LOWORD(Info->dwFileVersionLS));
    HeapFree(GetProcessHeap(), 0, Copy);
}

static VOID WriteSystem(PREPORT Report, HWND Page)
{
    WCHAR Text[MAX_PATH], Version[64];
    SYSTEMTIME Time;

    WriteCaption(Report, L"System Information", L"SystemInformation");
    GetLocalTime(&Time);
    StringCchPrintfW(Text, ARRAYSIZE(Text), L"%u/%u/%u, %02u:%02u:%02u", Time.wMonth, Time.wDay, Time.wYear,
                     Time.wHour, Time.wMinute, Time.wSecond);
    WriteField(Report, 25, L"Time of this report", L"Time", Text);
    WriteFields(Report, Page, 25, SystemFields, ARRAYSIZE(SystemFields));
    if (!GetWindowsDirectoryW(Text, ARRAYSIZE(Text)))
        Text[0] = UNICODE_NULL;
    WriteField(Report, 25, L"Windows Dir", L"WindowsDir", Text);
    WriteField(Report, 25, L"DirectX Version", L"DirectXVersion", L"DirectX 12");
    FormatOwnVersion(Version, ARRAYSIZE(Version));
    if (!Report->Xml)
        StringCchCatW(Version, ARRAYSIZE(Version), sizeof(PVOID) == 8 ? L" 64bit Unicode" : L" 32bit Unicode");
    WriteField(Report, 25, L"DxDiag Version", L"DxDiagVersion", Version);
    if (Report->Xml)
    {
        WriteField(Report, 0, NULL, L"DxDiagUnicode", L"1");
        WriteField(Report, 0, NULL, L"DxDiag64Bit", sizeof(PVOID) == 8 ? L"1" : L"0");
    }
    WriteTag(Report, L"SystemInformation", TRUE);
}

BOOL SaveReport(PDXDIAG_CONTEXT pContext, const REPORT_OPTIONS *Options)
{
    REPORT Report = { INVALID_HANDLE_VALUE, Options->Xml, FALSE };
    ULONG i;

    Report.File = CreateFileW(Options->Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (Report.File == INVALID_HANDLE_VALUE)
        return FALSE;

    if (Report.Xml)
        WriteText(&Report, L"<?xml version=\"1.0\"?>\r\n<DxDiag>");
    WriteSystem(&Report, pContext->hDialogs[0]);

    if (!Report.Xml)
        WriteText(&Report, L"\r\n");
    WriteCaption(&Report, L"Display Devices", L"DisplayDevices");
    for (i = 0; i < pContext->NumDisplayAdapter; i++)
    {
        WriteTag(&Report, L"DisplayDevice", FALSE);
        WriteFields(&Report, pContext->DisplayAdapters[i]->hDisplayWnd, 20, DisplayFields, ARRAYSIZE(DisplayFields));
        WriteTag(&Report, L"DisplayDevice", TRUE);
        if (!Report.Xml)
            WriteText(&Report, L"\r\n");
    }
    WriteTag(&Report, L"DisplayDevices", TRUE);

    WriteCaption(&Report, L"Sound Devices", L"SoundDevices");
    for (i = 0; i < pContext->NumSoundAdapter; i++)
    {
        WriteTag(&Report, L"SoundDevice", FALSE);
        WriteFields(&Report, pContext->hSoundWnd[i], 23, SoundFields, ARRAYSIZE(SoundFields));
        WriteTag(&Report, L"SoundDevice", TRUE);
        if (!Report.Xml)
            WriteText(&Report, L"\r\n");
    }
    WriteTag(&Report, L"SoundDevices", TRUE);
    if (Report.Xml)
        WriteText(&Report, L"</DxDiag>");

    if (!CloseHandle(Report.File))
        Report.Failed = TRUE;
    return !Report.Failed;
}
