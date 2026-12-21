/*
 * PROJECT:     LiberNT Terminal - Unit-tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the terminal VT screen against a console buffer with VT processing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <string>

#include "vt.h"
#include "settings.h"

#define COLS 20
#define ROWS 5

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef DISABLE_NEWLINE_AUTO_RETURN
#define DISABLE_NEWLINE_AUTO_RETURN 0x0008
#endif

struct VtCase
{
    const char *Input;
    const char *Rows[ROWS];
    int CursorX;
    int CursorY;
    int ColorX;
    int ColorY;
    int Foreground;
};

static const VtCase Cases[] =
{
    { "abc", { "abc" }, 3, 0, -1, 0, 0 },
    { "abc\r\ndef", { "abc", "def" }, 3, 1, -1, 0, 0 },
    { "\x1b[3;5Hx", { "", "", "    x" }, 5, 2, -1, 0, 0 },
    { "abcdef\x1b[3D\x1b[K", { "abc" }, 3, 0, -1, 0, 0 },
    { "12345\x1b[1;2H\x1b[2P", { "145" }, 1, 0, -1, 0, 0 },
    { "12345\x1b[1;2H\x1b[2@", { "1  2345" }, 1, 0, -1, 0, 0 },
    { "abcdefghijklmnopqrstuvwxy", { "abcdefghijklmnopqrst", "uvwxy" }, 5, 1, -1, 0, 0 },
    { "\x1b[31mR\x1b[mN", { "RN" }, 2, 0, 0, 0, 1 },
    { "a\r\nb\r\nc\x1b[2;1H\x1b[J", { "a" }, 0, 1, -1, 0, 0 },
    { "1\r\n2\r\n3\r\n4\r\n5\r\n6", { "2", "3", "4", "5", "6" }, 1, 4, -1, 0, 0 },
    { "abcdefghij\x1b[1;3H\x1b[4X", { "ab    ghij" }, 2, 0, -1, 0, 0 },
    { "\x1b[2;4r\x1b[4;1Ha\nb", { "", "", "a", " b" }, 2, 3, -1, 0, 0 },
};

static std::string Trim(const std::wstring &text)
{
    std::string out;

    for (wchar_t ch : text)
        out += ch < 0x80 ? (char)ch : '?';
    while (!out.empty() && out[out.size() - 1] == ' ')
        out.pop_back();
    return out;
}

static void CheckEngine(size_t index, const VtCase &test)
{
    Vt::Screen screen(COLS, ROWS, 100);

    screen.Write(test.Input, strlen(test.Input));
    for (int row = 0; row < ROWS; row++)
    {
        const Vt::Line &line = screen.LineAt(screen.HistorySize() + row);
        std::wstring text;

        for (const Vt::Cell &cell : line.Cells)
            text += cell.Ch < 0x10000 ? (wchar_t)cell.Ch : L'?';
        ok(Trim(text) == (test.Rows[row] ? test.Rows[row] : ""), "engine case %u row %d: '%s'\n", (unsigned)index, row,
           Trim(text).c_str());
    }
    ok(screen.CursorX() == test.CursorX && screen.CursorY() == test.CursorY, "engine case %u cursor %d,%d\n",
       (unsigned)index, screen.CursorX(), screen.CursorY());
    if (test.ColorX >= 0)
    {
        const Vt::Cell &cell = screen.LineAt(screen.HistorySize() + test.ColorY).Cells[test.ColorX];
        const Vt::Cell &next = screen.LineAt(screen.HistorySize() + test.ColorY).Cells[test.ColorX + 1];

        ok(cell.Attr.Foreground == Vt::IndexedColor(test.Foreground), "engine case %u color 0x%x\n", (unsigned)index,
           cell.Attr.Foreground);
        ok(next.Attr.Foreground == Vt::ColorDefault, "engine case %u next color 0x%x\n", (unsigned)index,
           next.Attr.Foreground);
    }
}

static HANDLE CreateVtBuffer(void)
{
    HANDLE buffer = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                              CONSOLE_TEXTMODE_BUFFER, NULL);
    SMALL_RECT window = { 0, 0, COLS - 1, ROWS - 1 };
    COORD size = { COLS, ROWS };

    if (buffer == INVALID_HANDLE_VALUE)
        return NULL;
    if (!SetConsoleWindowInfo(buffer, TRUE, &window) || !SetConsoleScreenBufferSize(buffer, size) ||
        !SetConsoleMode(buffer, ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT |
                                ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN))
    {
        CloseHandle(buffer);
        return NULL;
    }
    return buffer;
}

static void CheckConsole(size_t index, const VtCase &test)
{
    HANDLE buffer = CreateVtBuffer();
    CONSOLE_SCREEN_BUFFER_INFO info;
    DWORD written;

    if (!buffer)
    {
        skip("case %u: no VT console buffer (%lu)\n", (unsigned)index, GetLastError());
        return;
    }
    WriteConsoleA(buffer, test.Input, (DWORD)strlen(test.Input), &written, NULL);
    for (int row = 0; row < ROWS; row++)
    {
        wchar_t text[COLS + 1] = L"";
        COORD origin = { 0, (SHORT)row };
        DWORD read = 0;

        ReadConsoleOutputCharacterW(buffer, text, COLS, origin, &read);
        text[read] = 0;
        ok(Trim(text) == (test.Rows[row] ? test.Rows[row] : ""), "console case %u row %d: '%s'\n", (unsigned)index, row,
           Trim(text).c_str());
    }
    ok(GetConsoleScreenBufferInfo(buffer, &info), "GetConsoleScreenBufferInfo failed with %lu\n", GetLastError());
    ok(info.dwCursorPosition.X == test.CursorX && info.dwCursorPosition.Y == test.CursorY,
       "console case %u cursor %d,%d\n", (unsigned)index, info.dwCursorPosition.X, info.dwCursorPosition.Y);
    if (test.ColorX >= 0)
    {
        static const WORD Ansi[8] = { 0, FOREGROUND_RED, FOREGROUND_GREEN, FOREGROUND_RED | FOREGROUND_GREEN,
                                      FOREGROUND_BLUE, FOREGROUND_RED | FOREGROUND_BLUE,
                                      FOREGROUND_GREEN | FOREGROUND_BLUE, FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE };
        WORD attributes[2] = {};
        COORD origin = { (SHORT)test.ColorX, (SHORT)test.ColorY };
        DWORD read = 0;

        ReadConsoleOutputAttribute(buffer, attributes, 2, origin, &read);
        ok((attributes[0] & 0x0F) == Ansi[test.Foreground], "console case %u color 0x%x\n", (unsigned)index,
           attributes[0]);
        ok((attributes[1] & 0x0F) != Ansi[test.Foreground], "console case %u next color 0x%x\n", (unsigned)index,
           attributes[1]);
    }
    CloseHandle(buffer);
}

static void CheckSgrMouseReports()
{
    const char Track[] = "\x1b[?1000h";
    const char Sgr[] = "\x1b[?1006h";
    const char Disable[] = "\x1b[?1000l";
    Vt::Screen screen(240, 25, 100);

    ok(screen.SgrMouseReport(Vt::SgrMouseEvent::LeftPress, 65, 19).empty(), "Reported mouse input with tracking off\n");
    screen.Write(Track, sizeof(Track) - 1);
    ok(screen.SgrMouseReport(Vt::SgrMouseEvent::LeftPress, 65, 19).empty(), "Reported SGR input without SGR mode\n");
    screen.Write(Sgr, sizeof(Sgr) - 1);
    ok(screen.SgrMouseReport(Vt::SgrMouseEvent::LeftPress, 65, 19) == "\x1b[<0;66;20M", "Incorrect press report\n");
    ok(screen.SgrMouseReport(Vt::SgrMouseEvent::LeftRelease, 65, 19) == "\x1b[<0;66;20m", "Incorrect release report\n");
    ok(screen.SgrMouseReport(Vt::SgrMouseEvent::WheelUp, 65, 19) == "\x1b[<64;66;20M", "Incorrect wheel-up report\n");
    ok(screen.SgrMouseReport(Vt::SgrMouseEvent::WheelDown, 239, 24) == "\x1b[<65;240;25M", "Incorrect wide wheel-down report\n");
    ok(screen.SgrMouseReport(Vt::SgrMouseEvent::LeftPress, 240, 24).empty(), "Reported outside the terminal grid\n");
    screen.Write(Disable, sizeof(Disable) - 1);
    ok(screen.SgrMouseReport(Vt::SgrMouseEvent::WheelDown, 65, 19).empty(), "Reported mouse input after tracking reset\n");
    for (const char *track : { "\x1b[?1002h", "\x1b[?1003h" })
    {
        screen.Write(track, strlen(track));
        ok(screen.SgrMouseReport(Vt::SgrMouseEvent::LeftPress, 0, 0) == "\x1b[<0;1;1M",
           "Lost left press with tracking mode %s\n", track + 3);
        ok(screen.SgrMouseReport(Vt::SgrMouseEvent::LeftRelease, 0, 0) == "\x1b[<0;1;1m",
           "Lost left release with tracking mode %s\n", track + 3);
        ok(screen.SgrMouseReport(Vt::SgrMouseEvent::WheelDown, 0, 0) == "\x1b[<65;1;1M",
           "Lost wheel with tracking mode %s\n", track + 3);
    }
}

static void CheckWideCellSpans()
{
    static const char output[] = "A\xe6\xbc\xa2\xe5\x9c\x8b\x1b[4m\xe4\xb8\xad\x1b[0mZ";
    static const char overwrite[] = "\x1b[1;3HX";
    Vt::Screen screen(COLS, ROWS, 100);
    screen.Write(output, sizeof(output) - 1);
    const Vt::Line &line = screen.LineAt(0);

    ok(line.CellSpan(0) == 1, "Latin text should occupy one cell.\n");
    ok(line.Cells[1].Ch == 0x6f22 && line.CellSpan(1) == 2, "First Han glyph should occupy two cells.\n");
    ok(line.Cells[3].Ch == 0x570b && line.CellSpan(3) == 2, "Second Han glyph should occupy two cells.\n");
    ok(line.Cells[5].Ch == 0x4e2d && line.CellSpan(5) == 2, "Underlined Han glyph should occupy two cells.\n");
    ok(line.Cells[6].Attr.Flags & Vt::CellUnderline, "The trailing cell lost its underline.\n");
    ok(line.Cells[7].Ch == U'Z' && line.CellSpan(7) == 1, "Latin text after Han should occupy one cell.\n");

    screen.Write(overwrite, sizeof(overwrite) - 1);
    ok(line.CellSpan(1) == 1 && line.Cells[1].Ch == U' ', "Overwriting the tail should clear the leading cell.\n");
    ok(line.Cells[2].Ch == U'X' && line.CellSpan(2) == 1, "The replacement should occupy one cell.\n");
    ok(line.Cells[3].Ch == 0x570b && line.CellSpan(3) == 2, "The adjacent Han glyph should keep its full span.\n");
}

static const Vt::PaintRun *RunAt(const std::vector<Vt::PaintRun> &runs, int column)
{
    for (const Vt::PaintRun &run : runs)
    {
        if (column >= run.Start && column < run.End)
            return &run;
    }
    return NULL;
}

static void CheckRunsKeepWideGlyphs(const char *label, const Vt::Line &line, const std::vector<Vt::PaintRun> &runs)
{
    int next = 0;

    for (const Vt::PaintRun &run : runs)
    {
        int cells = 0;

        ok(run.Start == next, "%s: run starts at %d, expected %d.\n", label, run.Start, next);
        ok(!(line.Cells[run.Start].Attr.Flags & Vt::CellWideTail),
           "%s: run starts in the second cell of a wide glyph at %d.\n", label, run.Start);
        ok(run.Text.size() == run.Spans.size(), "%s: run at %d has %u code units and %u spans.\n", label,
           run.Start, (unsigned)run.Text.size(), (unsigned)run.Spans.size());
        for (int span : run.Spans)
            cells += span;
        ok(cells == run.End - run.Start, "%s: run at %d spans %d cells, covers %d.\n", label, run.Start, cells,
           run.End - run.Start);
        next = run.End;
    }
    ok(next == (int)line.Cells.size(), "%s: runs end at %d of %u cells.\n", label, next,
       (unsigned)line.Cells.size());
}

static void CheckGlyph(const char *label, const std::vector<Vt::PaintRun> &runs, int column, char16_t ch)
{
    const Vt::PaintRun *run = RunAt(runs, column);
    size_t index = 0;
    int cell;

    ok(run != NULL, "%s: no run covers column %d.\n", label, column);
    if (!run)
        return;
    for (cell = run->Start; index < run->Spans.size() && cell < column; index++)
        cell += run->Spans[index];
    ok(cell == column && index < run->Text.size(), "%s: column %d is not the start of a glyph.\n", label, column);
    if (cell != column || index >= run->Text.size())
        return;
    ok(run->Text[index] == ch, "%s: column %d paints 0x%04x, expected 0x%04x.\n", label, column,
       (unsigned)run->Text[index], (unsigned)ch);
    ok(run->Spans[index] == 2, "%s: glyph at column %d spans %d cells.\n", label, column, run->Spans[index]);
}

static void CheckPaintRuns()
{
    static const char output[] = "A\xe6\xbc\xa2\xe5\x9c\x8b\x1b[4m\xe4\xb8\xad\x1b[0mZ\xf0\x9f\x98\x80";
    Vt::Screen screen(COLS, ROWS, 100);
    screen.Write(output, sizeof(output) - 1);
    const Vt::Line &line = screen.LineAt(0);
    const auto none = [](int) { return false; };
    const auto noMatch = [](int, bool *) { return false; };
    std::vector<Vt::PaintRun> runs;
    const Vt::PaintRun *run;

    runs = Vt::SplitPaintRuns(line, none, noMatch);
    CheckRunsKeepWideGlyphs("plain", line, runs);
    CheckGlyph("plain", runs, 1, 0x6f22);
    CheckGlyph("plain", runs, 3, 0x570b);
    CheckGlyph("attribute change", runs, 5, 0x4e2d);
    run = RunAt(runs, 5);
    ok(run && (run->Attr.Flags & Vt::CellUnderline), "attribute change: the wide glyph lost its underline.\n");
    run = RunAt(runs, 8);
    ok(run && run->Text.size() >= 2 && run->Text[0] == 0xD83D && run->Text[1] == 0xDE00,
       "surrogate pair: U+1F600 is not painted as one pair.\n");
    ok(run && run->Spans.size() >= 2 && run->Spans[0] == 2 && run->Spans[1] == 0,
       "surrogate pair: U+1F600 does not span two cells.\n");

    runs = Vt::SplitPaintRuns(line, [](int column) { return column >= 2; }, noMatch);
    CheckRunsKeepWideGlyphs("selection", line, runs);
    CheckGlyph("selection", runs, 1, 0x6f22);
    run = RunAt(runs, 1);
    ok(run && run->Selected, "selection: the wide glyph under the selection edge is not selected.\n");

    runs = Vt::SplitPaintRuns(line, none, [](int column, bool *current) {
        *current = true;
        return column == 4;
    });
    CheckRunsKeepWideGlyphs("search", line, runs);
    CheckGlyph("search", runs, 3, 0x570b);
    run = RunAt(runs, 3);
    ok(run && run->Match && run->CurrentMatch, "search: the wide glyph under the current match is not highlighted.\n");
}

START_TEST(VtScreen)
{
    CheckSgrMouseReports();
    CheckWideCellSpans();
    CheckPaintRuns();
    if (!GetConsoleWindow() && !AllocConsole())
        trace("AllocConsole failed with %lu\n", GetLastError());
    for (size_t i = 0; i < ARRAYSIZE(Cases); i++)
    {
        CheckEngine(i, Cases[i]);
        CheckConsole(i, Cases[i]);
    }
}

START_TEST(TerminalProfiles)
{
    const std::wstring path = L"C:\\Program Files\\PowerShell\\7\\pwsh.exe";
    const std::wstring command = L"\"C:\\Program Files\\PowerShell\\7\\pwsh.exe\"";
    Profile defaults, existing;
    Settings settings;

    defaults.Name = L"Command Prompt";
    defaults.CommandLine = L"cmd.exe";
    defaults.StartingDirectory = L"%USERPROFILE%";
    defaults.ColorScheme = L"LiberNT Dark";
    existing.Name = L"Work";
    existing.CommandLine = L"work.exe";
    existing.StartingDirectory = L"D:\\Work";
    settings.DefaultProfile = existing.Name;
    settings.Profiles.push_back(existing);

    SettingsStore::MergePowerShellProfile(settings, defaults, L"");
    ok(settings.Profiles.size() == 1, "An absent executable added a profile\n");

    SettingsStore::MergePowerShellProfile(settings, defaults, L"C:\\%InstallRoot%\\PowerShell\\7\\pwsh.exe");
    ok(settings.Profiles.size() == 1, "A command path subject to environment expansion added a profile\n");

    SettingsStore::MergePowerShellProfile(settings, defaults, path);
    ok(settings.Profiles.size() == 2, "Expected two profiles, got %u\n", (unsigned)settings.Profiles.size());
    if (settings.Profiles.size() == 2)
    {
        const Profile &installed = settings.Profiles.back();
        ok(installed.Name == L"PowerShell", "Unexpected installed profile name\n");
        ok(installed.CommandLine == command, "The installed command line was not quoted\n");
        ok(installed.StartingDirectory == defaults.StartingDirectory, "Unexpected default starting directory\n");
        ok(installed.ColorScheme == defaults.ColorScheme, "Unexpected default color scheme\n");
    }
    ok(settings.DefaultProfile == existing.Name, "The selected default profile changed\n");
    ok(settings.Profiles.front().CommandLine == existing.CommandLine, "The existing command line changed\n");
    ok(settings.Profiles.front().StartingDirectory == existing.StartingDirectory, "The existing starting directory changed\n");
    SettingsStore::MergePowerShellProfile(settings, defaults, path);
    ok(settings.Profiles.size() == 2, "Merging a second time changed the profile count\n");

    Profile custom;
    custom.Name = L"pOwErShElL";
    custom.CommandLine = L"custom.exe";
    custom.Hidden = true;
    settings.Profiles.assign(1, custom);
    SettingsStore::MergePowerShellProfile(settings, defaults, path);
    ok(settings.Profiles.size() == 1, "An existing hidden PowerShell profile was duplicated\n");
    ok(settings.Profiles.front().CommandLine == custom.CommandLine, "The custom command line changed\n");
    ok(settings.Profiles.front().Hidden, "The hidden profile became visible\n");

    WCHAR tempDirectory[MAX_PATH], tempFile[MAX_PATH];
    DWORD length = GetTempPathW(_countof(tempDirectory), tempDirectory);
    if (!length || length >= _countof(tempDirectory) || !GetTempFileNameW(tempDirectory, L"lnt", 0, tempFile))
    {
        skip("Unable to create a temporary settings file\n");
        return;
    }

    settings.Profiles.assign(1, existing);
    ok(SettingsStore::SaveToPath(tempFile, settings, NULL), "Could not save the initial settings\n");
    settings = SettingsStore::LoadFromPath(tempFile, path, NULL);
    ok(settings.FindProfile(L"PowerShell") != NULL, "The installed profile is missing\n");
    settings.CopyOnSelect = true;
    ok(SettingsStore::SaveToPath(tempFile, settings, NULL), "Could not save the edited settings\n");
    settings = SettingsStore::LoadFromPath(tempFile, path, NULL);
    ok(settings.FindProfile(L"PowerShell") != NULL, "The installed profile disappeared after saving\n");
    ok(settings.CopyOnSelect, "The unrelated setting did not survive reload\n");
    settings = SettingsStore::LoadFromPath(tempFile, L"", NULL);
    ok(settings.FindProfile(L"PowerShell") == NULL, "The discovered profile persisted after uninstalling\n");
    ok(settings.FindProfile(L"Work") != NULL, "The saved Work profile is missing\n");

    settings.Profiles.push_back(custom);
    ok(SettingsStore::SaveToPath(tempFile, settings, NULL), "Could not save the custom profile\n");
    settings = SettingsStore::LoadFromPath(tempFile, L"", NULL);
    const Profile *saved = settings.FindProfile(L"PowerShell");
    ok(saved && saved->Hidden && saved->CommandLine == custom.CommandLine,
       "The custom PowerShell profile did not survive reload\n");
    DeleteFileW(tempFile);
}
