/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how many console cells characters of ambiguous width take
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>
#include <strsafe.h>

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef VOID (WINAPI *PCLOSE_PSEUDO_CONSOLE)(HPCON);

static const WCHAR s_szFonts[][LF_FACESIZE] = { L"MS Gothic", L"BIZ UDGothic", L"Consolas", L"Courier New" };

static const WCHAR s_Ambiguous[] =
{
    0x00A7, 0x00B0, 0x00D7, 0x00E9, 0x0391, 0x03B1, 0x0416, 0x0436, 0x2018, 0x201D, 0x2026, 0x203B, 0x2103, 0x2160,
    0x2170, 0x2190, 0x21D2, 0x2200, 0x221E, 0x2460, 0x2473, 0x25A0, 0x25B3, 0x25CF, 0x2605, 0x266A, 0xFFFD,
};
static const WCHAR s_Narrow[] = { L'A', 0x00C7, 0x2500, 0x2502, 0x250C, 0x253C, 0x2550, 0x2588, 0x2592, 0xFF71 };
static const WCHAR s_Wide[] = { 0x3042, 0x65E5, 0xFF21, 0xAC00 };

typedef struct
{
    WCHAR FaceName[LF_FACESIZE];
    WCHAR SelectedFace[LF_FACESIZE];
    WCHAR Family[LF_FACESIZE];
    COORD Cell;
    BOOL Installed;
    BOOL Selected;
    BOOL Measured[_countof(s_Ambiguous)];
    SHORT Ambiguous[_countof(s_Ambiguous)];
    INT GlyphWidth[_countof(s_Ambiguous)];
    SHORT Narrow[_countof(s_Narrow)];
    SHORT Wide[_countof(s_Wide)];
} FONT_RESULT;

typedef struct
{
    LONG Done;
    FONT_RESULT Fonts[_countof(s_szFonts)];
} RESULTS;

static SHORT
GetCells(HANDLE Output, WCHAR Char)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    COORD Position = { 4, 0 };
    DWORD Written;

    SetConsoleCursorPosition(Output, Position);
    if (!WriteConsoleW(Output, &Char, 1, &Written, NULL) || !GetConsoleScreenBufferInfo(Output, &Info))
        return -1;
    return Info.dwCursorPosition.Y == 0 ? Info.dwCursorPosition.X - Position.X : -1;
}

static int CALLBACK
FoundFont(const LOGFONTW *LogFont, const TEXTMETRICW *Metrics, DWORD Type, LPARAM Param)
{
    *(BOOL *)Param = TRUE;
    return 0;
}

static VOID
GetFamily(HDC Dc, FONT_RESULT *Result)
{
    UINT Size = GetOutlineTextMetricsW(Dc, 0, NULL);
    OUTLINETEXTMETRICW *Metrics = Size ? HeapAlloc(GetProcessHeap(), 0, Size) : NULL;

    if (Metrics && GetOutlineTextMetricsW(Dc, Size, Metrics))
        StringCchCopyW(Result->Family, _countof(Result->Family),
                       (PCWSTR)((PBYTE)Metrics + (SIZE_T)Metrics->otmpFamilyName));
    HeapFree(GetProcessHeap(), 0, Metrics);
}

static VOID
MeasureFont(HANDLE Output, PCWSTR Font, FONT_RESULT *Result)
{
    CONSOLE_FONT_INFOEX Info = { sizeof(Info) };
    LOGFONTW LogFont = { .lfCharSet = DEFAULT_CHARSET };
    HFONT FontHandle;
    HDC Dc;
    UINT i;

    GetCurrentConsoleFontEx(Output, FALSE, &Info);
    Info.dwFontSize.X = 0;
    Info.dwFontSize.Y = 16;
    Info.FontFamily = FF_MODERN | TMPF_VECTOR | TMPF_TRUETYPE;
    Info.FontWeight = FW_NORMAL;
    StringCchCopyW(Info.FaceName, _countof(Info.FaceName), Font);
    SetCurrentConsoleFontEx(Output, FALSE, &Info);

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    GetCurrentConsoleFontEx(Output, FALSE, &Info);
    StringCchCopyW(Result->FaceName, _countof(Result->FaceName), Info.FaceName);
    Result->Cell = Info.dwFontSize;

    Dc = CreateCompatibleDC(NULL);
    StringCchCopyW(LogFont.lfFaceName, _countof(LogFont.lfFaceName), Font);
    EnumFontFamiliesExW(Dc, &LogFont, FoundFont, (LPARAM)&Result->Installed, 0);
    FontHandle = CreateFontW(Info.dwFontSize.Y, 0, 0, 0, Info.FontWeight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH, Info.FaceName);
    Result->Selected = FontHandle && SelectObject(Dc, FontHandle);
    GetTextFaceW(Dc, _countof(Result->SelectedFace), Result->SelectedFace);
    GetFamily(Dc, Result);
    for (i = 0; i < _countof(s_Ambiguous); i++)
    {
        Result->Measured[i] = GetCharWidth32W(Dc, s_Ambiguous[i], s_Ambiguous[i], &Result->GlyphWidth[i]);
        Result->Ambiguous[i] = GetCells(Output, s_Ambiguous[i]);
    }
    for (i = 0; i < _countof(s_Narrow); i++)
        Result->Narrow[i] = GetCells(Output, s_Narrow[i]);
    for (i = 0; i < _countof(s_Wide); i++)
        Result->Wide[i] = GetCells(Output, s_Wide[i]);
    DeleteDC(Dc);
    DeleteObject(FontHandle);
}

static VOID
Child(PCSTR MappingName)
{
    HANDLE Mapping = OpenFileMappingA(FILE_MAP_WRITE, FALSE, MappingName);
    RESULTS *Results = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Results)) : NULL;
    HANDLE Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                OPEN_EXISTING, 0, NULL);
    UINT i;

    if (Results)
    {
        for (i = 0; i < _countof(s_szFonts); i++)
            MeasureFont(Output, s_szFonts[i], &Results->Fonts[i]);
        Results->Done = TRUE;
    }
    ExitProcess(0);
}

static BOOL
RunChild(HPCON PseudoConsole, RESULTS *Results)
{
    WCHAR Exe[MAX_PATH], Command[MAX_PATH + 96], Name[48];
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    RESULTS *View = NULL;
    SIZE_T Size = 0;
    HANDLE Mapping;
    BOOL Ret;

    StringCchPrintfW(Name, _countof(Name), L"ConsoleAmbiguousWidth%lu", GetCurrentProcessId());
    Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Results), Name);
    if (Mapping)
        View = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Results));
    ok(View != NULL, "no shared memory, error %lu\n", GetLastError());
    if (!View)
        return FALSE;
    ZeroMemory(View, sizeof(*View));

    GetModuleFileNameW(NULL, Exe, _countof(Exe));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\" ConsoleAmbiguousWidth %s", Exe, Name);
    if (PseudoConsole)
    {
        InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
        Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
        InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size);
        UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, PseudoConsole,
                                  sizeof(PseudoConsole), NULL, NULL);
        Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    }
    else
    {
        Startup.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
        Startup.StartupInfo.wShowWindow = SW_HIDE;
    }
    Ret = CreateProcessW(NULL, Command, NULL, NULL, FALSE,
                         PseudoConsole ? EXTENDED_STARTUPINFO_PRESENT : CREATE_NEW_CONSOLE, NULL, NULL,
                         &Startup.StartupInfo, &Process);
    ok(Ret, "CreateProcessW failed, error %lu\n", GetLastError());
    if (Ret)
    {
        ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "the child did not exit\n");
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        Ret = View->Done;
        ok(Ret, "the child has no result\n");
    }
    *Results = *View;
    if (PseudoConsole)
    {
        DeleteProcThreadAttributeList(Startup.lpAttributeList);
        HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    }
    UnmapViewOfFile(View);
    CloseHandle(Mapping);
    return Ret;
}

static VOID
CheckResults(const RESULTS *Results, BOOL PseudoConsole)
{
    UINT i, j, WideGlyphs = 0;

    for (i = 0; i < _countof(s_szFonts); i++)
    {
        const FONT_RESULT *Font = &Results->Fonts[i];

        winetest_push_context("%s, %s", PseudoConsole ? "pseudo console" : "window", wine_dbgstr_w(s_szFonts[i]));
        trace("installed %d, console face %s, measured face %s, family %s, cell %dx%d\n", Font->Installed,
              wine_dbgstr_w(Font->FaceName), wine_dbgstr_w(Font->SelectedFace), wine_dbgstr_w(Font->Family),
              Font->Cell.X, Font->Cell.Y);
        if (!PseudoConsole)
        {
            ok(Font->Cell.X > 0, "the console has no cell width\n");
            ok(Font->Selected, "the font was not selected\n");
            ok(!wcscmp(Font->SelectedFace, Font->FaceName), "another face was measured\n");
        }
        for (j = 0; j < _countof(s_Ambiguous); j++)
        {
            BOOL WideGlyph = Font->Measured[j] && Font->GlyphWidth[j] > Font->Cell.X;
            SHORT Expected = !PseudoConsole && WideGlyph ? 2 : 1;

            if (!PseudoConsole)
            {
                ok(Font->Measured[j] && Font->GlyphWidth[j] > 0, "U+%04X was not measured\n", s_Ambiguous[j]);
                WideGlyphs += WideGlyph;
            }
            ok(Font->Ambiguous[j] == Expected, "U+%04X takes %d cells, glyph width %d\n", s_Ambiguous[j],
               Font->Ambiguous[j], Font->GlyphWidth[j]);
        }
        for (j = 0; j < _countof(s_Narrow); j++)
            ok(Font->Narrow[j] == 1, "U+%04X takes %d cells\n", s_Narrow[j], Font->Narrow[j]);
        for (j = 0; j < _countof(s_Wide); j++)
            ok(Font->Wide[j] == 2, "U+%04X takes %d cells\n", s_Wide[j], Font->Wide[j]);
        winetest_pop_context();
    }
    if (!PseudoConsole)
    {
        trace("%u wide glyphs\n", WideGlyphs);
        if (!WideGlyphs)
            skip("no installed font has wide glyphs for these characters\n");
    }
}

static DWORD WINAPI
DrainThread(PVOID Pipe)
{
    BYTE Buffer[1024];
    DWORD Read;

    while (ReadFile(Pipe, Buffer, sizeof(Buffer), &Read, NULL) && Read)
        ;
    return 0;
}

static VOID
TestPseudoConsole(VOID)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    PCREATE_PSEUDO_CONSOLE Create = (PCREATE_PSEUDO_CONSOLE)GetProcAddress(Kernel32, "CreatePseudoConsole");
    PCLOSE_PSEUDO_CONSOLE Close = (PCLOSE_PSEUDO_CONSOLE)GetProcAddress(Kernel32, "ClosePseudoConsole");
    HANDLE InputRead, InputWrite, OutputRead, OutputWrite, Thread;
    COORD Size = { 80, 25 };
    HPCON PseudoConsole;
    RESULTS Results;
    HRESULT hr;

    CreatePipe(&InputRead, &InputWrite, NULL, 0);
    CreatePipe(&OutputRead, &OutputWrite, NULL, 0);
    hr = Create(Size, InputRead, OutputWrite, 0, &PseudoConsole);
    ok_hr(hr, S_OK);
    CloseHandle(InputRead);
    CloseHandle(OutputWrite);
    if (SUCCEEDED(hr))
    {
        Thread = CreateThread(NULL, 0, DrainThread, OutputRead, 0, NULL);
        if (RunChild(PseudoConsole, &Results))
            CheckResults(&Results, TRUE);
        Close(PseudoConsole);
        WaitForSingleObject(Thread, 30000);
        CloseHandle(Thread);
    }
    CloseHandle(InputWrite);
    CloseHandle(OutputRead);
}

START_TEST(ConsoleAmbiguousWidth)
{
    RESULTS Results;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Child(Arguments[2]);
        return;
    }
    if (RunChild(NULL, &Results))
        CheckResults(&Results, FALSE);
    TestPseudoConsole();
}
