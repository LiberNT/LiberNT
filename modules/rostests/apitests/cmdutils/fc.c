/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output and exit codes of the fc command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

typedef struct _FC_TEST
{
    PCWSTR Arguments;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} FC_TEST;

typedef struct _FC_FILE
{
    PCWSTR Name;
    PCSTR Text;
} FC_FILE;

static const BYTE Unicode1[] = { 0xFF, 0xFE, 'a', 0, 'l', 0, 'p', 0, 'h', 0, 'a', 0, '\r', 0, '\n', 0,
                                 'b', 0, 'e', 0, 't', 0, 'a', 0, '\r', 0, '\n', 0 };
static const BYTE Unicode2[] = { 0xFF, 0xFE, 'a', 0, 'l', 0, 'p', 0, 'h', 0, 'a', 0, '\r', 0, '\n', 0,
                                 'B', 0, 'E', 0, 'T', 0, 'A', 0, '\r', 0, '\n', 0 };
static const BYTE Unicode3[] = { 'a', 0, 'l', 0, 'p', 0, 'h', 0, 'a', 0, '\r', 0, '\n', 0,
                                 'g', 0, 'a', 0, 'm', 0, 'm', 0, 'a', 0, '\r', 0, '\n', 0 };
static const BYTE UnicodeNul1[] = { 0xFF, 0xFE, 'a', 0, 0, 0, 'b', 0, '\r', 0, '\n', 0, 'c', 0, '\r', 0, '\n', 0 };
static const BYTE UnicodeNul2[] = { 0xFF, 0xFE, 'a', 0, 0, 0, 'B', 0, '\r', 0, '\n', 0, 'c', 0, '\r', 0, '\n', 0 };
static WCHAR Folder[MAX_PATH];
static CHAR Shown[2][8192];
static CHAR Typed[512];
static CHAR Generated[16 * 1024];

static PCSTR
VisibleArguments(PCWSTR Text)
{
    DWORD Used = 0;

    for (; *Text && Used + 8 < sizeof(Typed); ++Text)
    {
        if (*Text >= 0x20 && *Text < 0x7F)
            Typed[Used++] = (CHAR)*Text;
        else
            Used += sprintf(Typed + Used, "\\x%04x", *Text);
    }
    Typed[Used] = 0;
    return Typed;
}

static PCSTR
Visible(ULONG Slot, PCSTR Text)
{
    PSTR Target = Shown[Slot];
    DWORD Used = 0;

    for (; *Text && Used + 5 < sizeof(Shown[Slot]); ++Text)
    {
        UCHAR Character = (UCHAR)*Text;

        if (Character == '\\')
            Used += sprintf(Target + Used, "\\\\");
        else if (Character == '\r')
            Used += sprintf(Target + Used, "\\r");
        else if (Character == '\n')
            Used += sprintf(Target + Used, "\\n");
        else if (Character < 0x20 || Character >= 0x7F)
            Used += sprintf(Target + Used, "\\x%02x", Character);
        else
            Target[Used++] = (CHAR)Character;
    }
    Target[Used] = 0;
    return Target;
}

static BOOL
MakeData(PCWSTR Name, const VOID *Data, DWORD Size)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Made;

    File = CreateFileW(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    Made = File != INVALID_HANDLE_VALUE && WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    if (File != INVALID_HANDLE_VALUE)
        Made = CloseHandle(File) && Made;
    ok(Made, "%ls was not written: %lu\n", Name, GetLastError());
    return Made;
}

static BOOL
MakeFiles(const FC_FILE *Files, ULONG Count)
{
    BOOL Made;
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        if (Files[Index].Text)
        {
            Made = MakeData(Files[Index].Name, Files[Index].Text, (DWORD)strlen(Files[Index].Text));
        }
        else
        {
            Made = CreateDirectoryW(Files[Index].Name, NULL);
            ok(Made, "%ls was not created: %lu\n", Files[Index].Name, GetLastError());
        }
        if (!Made)
            return FALSE;
    }
    return TRUE;
}

/* Writes First..Last lines "<Prefix><n>"; a line equal to Changed gets the prefix Other instead. */
static BOOL
MakeLines(PCWSTR Name, PCSTR Prefix, ULONG First, ULONG Last, ULONG Changed, ULONG ChangedLast, PCSTR Other)
{
    DWORD Used = 0;
    ULONG Line;

    for (Line = First; Line <= Last; ++Line)
    {
        PCSTR Text = (Line >= Changed && Line <= ChangedLast) ? Other : Prefix;
        int Length = _snprintf(Generated + Used, sizeof(Generated) - Used, "%s%lu\r\n", Text, Line);

        if (Length <= 0 || (DWORD)Length >= sizeof(Generated) - Used)
        {
            ok(0, "%ls does not fit in the buffer\n", Name);
            return FALSE;
        }
        Used += (DWORD)Length;
    }
    return MakeData(Name, Generated, Used);
}

/* Writes Count characters, the last one Last, and a line break. */
static BOOL
MakeLong(PCWSTR Name, ULONG Count, CHAR Last)
{
    if (Count + 2 > sizeof(Generated))
        return FALSE;
    memset(Generated, 'a', Count);
    Generated[Count - 1] = Last;
    Generated[Count] = '\r';
    Generated[Count + 1] = '\n';
    return MakeData(Name, Generated, Count + 2);
}

/* Turns the 127th byte of a file made by MakeLong into a CR. */
static BOOL
MarkCarriageReturn(PCWSTR Name)
{
    Generated[126] = '\r';
    return MakeData(Name, Generated, 130);
}

/* Writes 20 tabs, then Last and a line break, then a second line. */
static BOOL
MakeTabs(PCWSTR Name, CHAR Last)
{
    memset(Generated, '\t', 20);
    Generated[20] = Last;
    memcpy(Generated + 21, "\r\nk\r\n", 5);
    return MakeData(Name, Generated, 26);
}

/* Writes a UTF-16 line of 200 characters ending in Last, then a second line. */
static BOOL
MakeUnicodeLong(PCWSTR Name, WCHAR Last)
{
    PWCHAR Text = (PWCHAR)Generated;
    ULONG Index;

    Text[0] = 0xFEFF;
    for (Index = 1; Index <= 200; ++Index)
        Text[Index] = L'a';
    Text[200] = Last;
    memcpy(Text + 201, L"\r\nk\r\n", 5 * sizeof(WCHAR));
    return MakeData(Name, Text, 206 * sizeof(WCHAR));
}

static BOOL
MarkOffline(PCWSTR Name, BOOL Offline)
{
    BOOL Done = SetFileAttributesW(Name, Offline ? FILE_ATTRIBUTE_OFFLINE : FILE_ATTRIBUTE_NORMAL);

    ok(Done, "cannot change the attributes of %ls: %lu\n", Name, GetLastError());
    return Done;
}

static VOID
RunCases(const FC_TEST *Tests, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const FC_TEST *Test = &Tests[Index];
        DWORD Result;
        BOOL Ended;

        Ended = RunToolBounded(L"fc", Test->Arguments, NULL, FALSE, &Result);
        ok(Ended, "%lu: fc %s did not end\n", Index, VisibleArguments(Test->Arguments));
        ok(Result == Test->Result, "%lu: fc %s returned %lu\n", Index, VisibleArguments(Test->Arguments), Result);
        if (IsEnglish())
        {
            ok(!strcmp(Output, Test->Output), "%lu: fc %s wrote '%s'\n", Index,
               VisibleArguments(Test->Arguments), Visible(0, Output));
            ok(!strcmp(Errors, Test->Errors), "%lu: fc %s reported '%s'\n", Index,
               VisibleArguments(Test->Arguments), Visible(1, Errors));
        }
    }
}

static BOOL
MakeFixtures(VOID)
{
    static const FC_FILE Files[] =
    {
        { L"a.txt", "alpha\r\nbeta\r\ngamma\r\n" }, { L"a2.txt", "alpha\r\nbeta\r\ngamma\r\n" },
        { L"b.txt", "alpha\r\nBETA\r\ngamma\r\n" }, { L"c.txt", "alpha\r\ndelta\r\ngamma\r\n" },
        { L"ins.txt", "alpha\r\nbeta\r\nnew\r\ngamma\r\n" }, { L"del.txt", "alpha\r\ngamma\r\n" },
        { L"lf.txt", "alpha\nbeta\ngamma\n" }, { L"cr.txt", "alpha\rbeta\rgamma\r" },
        { L"nonl.txt", "alpha\r\nbeta\r\ngamma" }, { L"empty.txt", "" }, { L"empty2.txt", "" },
        { L"blank.txt", "alpha\r\nbeta\r\ngamma\r\n\r\n" },
        { L"ws.txt", "alpha\r\nbe ta\r\ngamma\r\n" }, { L"sp.txt", "alpha\r\nbe  \t ta\r\ngamma\r\n" },
        { L"lead.txt", "  alpha\r\nbeta\r\ngamma\r\n" }, { L"trail.txt", "alpha  \r\nbeta\r\ngamma\r\n" },
        { L"tab.txt", "al\tpha\r\nbeta\r\ngamma\r\n" }, { L"tabsp.txt", "al      pha\r\nbeta\r\ngamma\r\n" },
        { L"tab2.txt", "al\tPHA\r\nbeta\r\ngamma\r\n" },
        { L"wt1.txt", "a\t b\r\n" }, { L"wt2.txt", "a b\r\n" }, { L"wt3.txt", "\ta\r\n" }, { L"wt4.txt", "a\t\r\n" },
        { L"wt5.txt", "a\r\n" }, { L"wt6.txt", "a \tb\r\n" }, { L"wt8.txt", "a\t\tb\r\n" }, { L"wt9.txt", "a\tb\r\n" }, { L"creof.txt", "alpha\r\nbeta\r\ngamma\r" },
        { L"ctrlz.txt", "alpha\r\nbeta\r\n\x1a" "gamma\r\n" }, { L"ctrlz2.txt", "alpha\r\nbeta\r\n\x1a" "delta\r\n" },
        { L"m1.txt", "l1\r\nl2\r\nl3\r\nl4\r\nl5\r\nl6\r\nl7\r\nl8\r\nl9\r\nl10\r\n" },
        { L"m2.txt", "l1\r\nl2\r\nX3\r\nX4\r\nX5\r\nX6\r\nX7\r\nl8\r\nl9\r\nl10\r\n" },
        { L"m3.txt", "l1\r\nl2\r\nX3\r\nX4\r\nl5\r\nl6\r\nl7\r\nl8\r\nl9\r\nl10\r\n" },
        { L"m4.txt", "l1\r\nX2\r\nl3\r\nl4\r\nl5\r\nl6\r\nl7\r\nl8\r\nX9\r\nl10\r\n" },
        { L"m5.txt", "l1\r\nl2\r\nX3\r\nl4\r\nX5\r\nl6\r\nl7\r\nl8\r\nl9\r\nl10\r\n" },
        { L"b1.bin", "ABC" }, { L"b2.bin", "ABD" }, { L"b3.bin", "ABCD" }, { L"b4.bin", "" }, { L"b5.bin", "XBY" },
        { L"x.exe", "MZ1" }, { L"y.exe", "MZ2" }, { L"x.com", "C1" }, { L"y.com", "C2" }, { L"x.sys", "S1" },
        { L"y.sys", "S2" }, { L"x.obj", "O1" }, { L"y.obj", "O2" }, { L"x.lib", "L1" }, { L"y.lib", "L2" },
        { L"x.dll", "D1" }, { L"y.dll", "D2" }, { L"x.dat", "T1" }, { L"y.dat", "T2" },
        { L"Mixed.TXT", "alpha\r\nbeta\r\ngamma\r\n" }, { L"sp ace.txt", "alpha\r\nbeta\r\ngamma\r\n" },
        { L"off.txt", "alpha\r\nbeta\r\ngamma\r\n" }, { L"lk.txt", "alpha\r\n" },
        { L"w", NULL }, { L"w\\x.txt", "x\r\n" }, { L"w\\y.txt", "y\r\n" }, { L"w\\z.log", "z\r\n" },
        { L"w\\sub", NULL }, { L"w2", NULL }, { L"w2\\x.txt", "x\r\n" }, { L"w2\\y.txt", "Y\r\n" },
        { L"w2\\z.log", "z\r\n" }, { L"w3", NULL }, { L"w3\\x.txt", "x\r\n" },
        { L"w4", NULL }, { L"w4\\a.txt", "alpha\r\n" }, { L"w4\\o.txt", "alpha\r\nbeta\r\ngamma\r\n" },
        { L"w4\\p.txt", "alpha\r\nbeta\r\ngamma\r\n" }, { L"w5", NULL }, { L"w5\\x.txt", "x\r\n" },
        { L"w5\\y.txt", "y\r\n" }, { L"w6", NULL }, { L"w6\\x.txt", "X\r\n" },
        { L"spaces.txt", "alpha\r\n   \r\ngamma\r\n" }, { L"blank1.txt", "alpha\r\n\r\ngamma\r\n" },
        { L"lead2.txt", "\talpha\r\nbeta\r\ngamma\r\n" }, { L"tabcol.txt", "abcdefghi\tj\r\nk\r\n" },
        { L"tabcol2.txt", "abcdefghi\tJ\r\nk\r\n" }, { L"tabcol3.txt", "abcdefghi j\r\nk\r\n" },
        { L"crlf2.txt", "a\r\r\nb\r\n" }, { L"crlf3.txt", "a\r\nb\r\n" }, { L"up.txt", "ALPHA\r\nBETA\r\nGAMMA\r\n" },
    };
    static const CHAR Nul3[] = "al\0pha\r\nbeta\r\n", Nul4[] = "al\0PHA\r\nbeta\r\n";
    CHAR Long[2][300];

    memset(Long, 'a', sizeof(Long));
    Long[1][296] = 'b';
    Long[0][298] = Long[1][298] = '\r';
    Long[0][299] = Long[1][299] = '\n';
    return MakeFiles(Files, ARRAYSIZE(Files)) &&
           MakeData(L"u1.txt", Unicode1, sizeof(Unicode1)) &&
           MakeData(L"u2.txt", Unicode2, sizeof(Unicode2)) &&
           MakeData(L"u3.txt", Unicode3, sizeof(Unicode3)) &&
           MakeData(L"long1.txt", Long[0], sizeof(Long[0])) &&
           MakeData(L"long2.txt", Long[1], sizeof(Long[1])) &&
           MakeLines(L"r1.txt", "line", 1, 30, 0, 0, NULL) &&
           MakeLines(L"r2.txt", "line", 1, 30, 10, 11, "other") &&
           MakeLines(L"r3.txt", "line", 1, 30, 10, 13, "other") &&
           MakeLines(L"big1.txt", "x", 1, 150, 0, 0, NULL) &&
           MakeLines(L"big2.txt", "y", 1, 150, 0, 0, NULL) &&
           MakeLines(L"big3.txt", "x", 1, 150, 20, 119, "y") &&
           MakeLines(L"big4.txt", "x", 1, 150, 20, 120, "y") &&
           MakeData(L"nul3.txt", Nul3, sizeof(Nul3) - 1) &&
           MakeData(L"nul4.txt", Nul4, sizeof(Nul4) - 1) &&
           MakeLong(L"l127.txt", 127, 'a') && MakeLong(L"l127b.txt", 127, 'b') &&
           MakeLong(L"l128.txt", 128, 'a') && MakeLong(L"l128b.txt", 128, 'b') &&
           MakeLong(L"l254.txt", 254, 'a') && MakeLong(L"l254b.txt", 254, 'b') &&
           MakeTabs(L"tabs1.txt", 'x') && MakeTabs(L"tabs2.txt", 'y') &&
           MakeLong(L"l127cr.txt", 127, '\r') && MakeLong(L"l127crx.txt", 128, 'x') && MarkCarriageReturn(L"l127crx.txt") && MakeData(L"crnul.txt", "a\r\0b\r\n", 6) &&
           MakeData(L"crnul2.txt", "a\r\nb\r\n", 6) &&
           MakeData(L"tabs3.txt", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\tbx\r\n", 127) &&
           MakeData(L"tabs4.txt", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\tby\r\n", 127) &&
           MakeData(L"l127tab.txt", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\t\tx\r\n", 128) &&
           MakeData(L"l127tab2.txt", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\t\ty\r\n", 128) &&
           MakeLong(L"l126cr.txt", 126, '\r') && MakeLong(L"l126crb.txt", 126, 'b') &&
           MakeUnicodeLong(L"ul1.txt", 'a') && MakeUnicodeLong(L"ul2.txt", 'b') &&
           MakeData(L"un1.txt", UnicodeNul1, sizeof(UnicodeNul1)) &&
           MakeData(L"un2.txt", UnicodeNul2, sizeof(UnicodeNul2)) &&
           MarkOffline(L"off.txt", TRUE) &&
           MarkOffline(L"w4\\o.txt", TRUE);
}

static VOID
TestCommandLine(VOID)
{
    static const FC_TEST Tests[] =
    {
        { L"", (DWORD)-1, "", "FC: Insufficient number of file specifications\r\n\r\n" },
        { L"a.txt", (DWORD)-1, "", "FC: Insufficient number of file specifications\r\n\r\n" },
        { L"a.txt a2.txt b.txt", 0,
          "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/X a.txt a2.txt", 0,
          "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/ a.txt a2.txt", 0,
          "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/AB a.txt a2.txt", 0,
          "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/B /L a.txt a2.txt", (DWORD)-1, "", "FC: Incompatible Switches\r\n\r\n" },
        { L"/B /U a.txt a2.txt", 0, "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/L /U a.txt a2.txt", 0, "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/B /A a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n00000007: 62 42\r\n00000008: 65 45\r\n00000009: 74 54\r\n"
          "0000000A: 61 41\r\n",
          "" },
        { L"/B /N a.txt b.txt", (DWORD)-1, "", "FC: Incompatible Switches\r\n\r\n" },
        { L"/B /C a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n00000007: 62 42\r\n00000008: 65 45\r\n00000009: 74 54\r\n"
          "0000000A: 61 41\r\n",
          "" },
        { L"/B /W a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n00000007: 62 42\r\n00000008: 65 45\r\n00000009: 74 54\r\n"
          "0000000A: 61 41\r\n",
          "" },
        { L"/B /T a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n00000007: 62 42\r\n00000008: 65 45\r\n00000009: 74 54\r\n"
          "0000000A: 61 41\r\n",
          "" },
        { L"/B /LB5 a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n00000007: 62 42\r\n00000008: 65 45\r\n00000009: 74 54\r\n"
          "0000000A: 61 41\r\n",
          "" },
        { L"/B /5 a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n00000007: 62 42\r\n00000008: 65 45\r\n00000009: 74 54\r\n"
          "0000000A: 61 41\r\n",
          "" },
        { L"/b a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n00000007: 62 42\r\n00000008: 65 45\r\n00000009: 74 54\r\n"
          "0000000A: 61 41\r\n",
          "" },
        { L"-B a.txt b.txt", 2, "", "FC: Invalid Switch\r\n\r\nFC: cannot open -B - No such file or folder\r\n\r\n" },
        { L"-c a.txt b.txt", 2, "", "FC: Invalid Switch\r\n\r\nFC: cannot open -C - No such file or folder\r\n\r\n" },
        { L"/C /C a.txt b.txt", 0,
          "Comparing files a.txt and B.TXT\r\nFC: no differences encountered\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/c/n a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** B.TXT\r\n"
          "alpha\r\nBETA\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"a.txt /C b.txt", 0, "Comparing files a.txt and B.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"a.txt b.txt /C", 0, "Comparing files a.txt and B.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/LB a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/LB0 a.txt c.txt", 0, "Comparing files a.txt and C.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/LB1 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\nResync Failed.  Files are too different.\r\n***** a.txt\r\n"
          "beta\r\n***** C.TXT\r\ndelta\r\n*****\r\n\r\n",
          "" },
        { L"/LBx a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/LB-1 a.txt c.txt", (DWORD)-1, "Comparing files a.txt and C.TXT\r\n", "FC: Out of memory\r\n" },
        { L"/lb3 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/LB3 /LB4 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/0 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/1 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/99999 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/1x a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/2 /3 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/OFF a.txt a2.txt", 0, "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/OFFLINE a.txt a2.txt", 0,
          "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/OFFL a.txt a2.txt", 0,
          "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/OFF /OFFLINE a.txt a2.txt", 0,
          "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"\"a.txt\" \"a2.txt\"", 0,
          "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"\"sp ace.txt\" a.txt", 0,
          "Comparing files sp ace.txt and A.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"a.txt missing.txt", 2,
          "Comparing files a.txt and MISSING.TXT\r\n",
          "FC: cannot open MISSING.TXT - No such file or folder\r\n\r\n" },
        { L"missing.txt a.txt", 2, "", "FC: cannot open MISSING.TXT - No such file or folder\r\n\r\n" },
        { L"missing.txt missing2.txt", 2, "", "FC: cannot open MISSING.TXT - No such file or folder\r\n\r\n" },
        { L"/X missing.txt a.txt", 2,
          "",
          "FC: Invalid Switch\r\n\r\nFC: cannot open MISSING.TXT - No such file or folder\r\n\r\n" },
        { L"a.txt a.txt", 0, "Comparing files a.txt and A.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"w a.txt", 2, "", "FC: cannot open W - No such file or folder\r\n\r\n" },
        { L"a.txt w", 2, "Comparing files a.txt and W\r\n", "FC: cannot open W - No such file or folder\r\n\r\n" },
        { L"w\\x.txt w2", 2,
          "Comparing files W\\x.txt and W2\r\n",
          "FC: cannot open W2 - No such file or folder\r\n\r\n" },
        { L"/?x", (DWORD)-1, "", "FC: Insufficient number of file specifications\r\n\r\n" },
        { L"/3 a.txt /2 c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"a.txt c.txt /2 /3", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/2 a.txt /3 c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/2 /2 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/C /2 /3 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/X /Y a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"a.txt c.txt d.txt e.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/N /N a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\n    1:  alpha\r\n    2:  beta\r\n"
          "    3:  gamma\r\n***** C.TXT\r\n    1:  alpha\r\n    2:  delta\r\n    3:  gamma\r\n*****\r\n"
          "\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/LB3 /LB4 /2 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/2 /LB3 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/2 /X a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/X /2 /3 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/2 /3 /4 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/LB2 /LB3 /LB4 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/2 /OFF a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/+2 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/-2 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/LB+3 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/LB 3 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/L /B a.txt c.txt", (DWORD)-1, "", "FC: Incompatible Switches\r\n\r\n" },
        { L"/N /B a.txt c.txt", (DWORD)-1, "", "FC: Incompatible Switches\r\n\r\n" },
        { L"/A /B a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n00000007: 62 64\r\n00000009: 74 6C\r\n0000000A: 61 74\r\n"
          "0000000B: 0D 61\r\n0000000C: 0A 0D\r\n0000000D: 67 0A\r\n0000000E: 61 67\r\n"
          "0000000F: 6D 61\r\n00000011: 61 6D\r\n00000012: 0D 61\r\n00000013: 0A 0D\r\n"
          "FC: C.TXT longer than a.txt\r\n\r\n\r\n",
          "" },
        { L"/U /B a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n00000007: 62 64\r\n00000009: 74 6C\r\n0000000A: 61 74\r\n"
          "0000000B: 0D 61\r\n0000000C: 0A 0D\r\n0000000D: 67 0A\r\n0000000E: 61 67\r\n"
          "0000000F: 6D 61\r\n00000011: 61 6D\r\n00000012: 0D 61\r\n00000013: 0A 0D\r\n"
          "FC: C.TXT longer than a.txt\r\n\r\n\r\n",
          "" },
        { L"\"/C\" a.txt b.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/2/3 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/LB3/2 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/C/N a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/X a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/0x10 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/2147483648 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/LB2147483648 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"a.txt /2 c.txt /3", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/A /A a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/B /B a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n00000007: 62 64\r\n00000009: 74 6C\r\n0000000A: 61 74\r\n"
          "0000000B: 0D 61\r\n0000000C: 0A 0D\r\n0000000D: 67 0A\r\n0000000E: 61 67\r\n"
          "0000000F: 6D 61\r\n00000011: 61 6D\r\n00000012: 0D 61\r\n00000013: 0A 0D\r\n"
          "FC: C.TXT longer than a.txt\r\n\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/U /U u1.txt u2.txt", 1,
          "Comparing files u1.txt and U2.TXT\r\n***** u1.txt\r\nalpha\r\nbeta\r\n***** U2.TXT\r\n"
          "alpha\r\nBETA\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/OFF /OFF a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/C /X a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/X /C a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/C /C /X a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/C /C /C a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/N /N /N a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/2 /C /C a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/C /C /2 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/LB3 /X a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/X /LB3 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/LB3 /LB3 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"a.txt /X c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"a.txt c.txt /X /Y", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\nFC: Invalid Switch\r\n\r\n" },
        { L"a.txt /X /Y c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/X a.txt /Y c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"a.txt c.txt /X /2", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\nFC: Invalid Switch\r\n\r\n" },
        { L"a.txt c.txt /2 /X", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/2 a.txt c.txt /X", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/2 a.txt c.txt /3", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"a.txt /2 /3 c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"\"/C\" a.txt b.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"\"a.txt\" /C b.txt", 0, "Comparing files a.txt and B.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/?x a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/1x /2 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/LBx /2 a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"a.txt c.txt /LBx /2", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\nFC: Invalid Switch\r\n\r\n" },
        { L"/2 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"a.txt /2 c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/X /X a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"a.txt c.txt /C /C", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/C a.txt c.txt /C", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/LB3 a.txt c.txt /LB4", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/C /N /X a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\n    1:  alpha\r\n    2:  beta\r\n"
          "    3:  gamma\r\n***** C.TXT\r\n    1:  alpha\r\n    2:  delta\r\n    3:  gamma\r\n*****\r\n"
          "\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/X a.txt c.txt d.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\nFC: Invalid Switch\r\n\r\n" },
        { L"a.txt c.txt d.txt /X", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"/2 a.txt c.txt d.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "FC: Invalid Switch\r\n\r\n" },
        { L"d.txt /2 a.txt c.txt", 2,
          "",
          "FC: Invalid Switch\r\n\r\nFC: cannot open D.TXT - No such file or folder\r\n\r\n" },
        { L"\"/X\" a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"/LB 3 /2 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/LB /2 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/LB a.txt", (DWORD)-1, "", "FC: Insufficient number of file specifications\r\n\r\n" },
        { L"/LB missing.txt a.txt", 2, "", "FC: cannot open MISSING.TXT - No such file or folder\r\n\r\n" },
        { L"/LB 0 a.txt c.txt", 0, "Comparing files a.txt and C.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"a.txt c.txt /LB", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"a.txt c.txt /LB 3", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"x\"a.txt\" c.txt", 2, "", "FC: cannot open XA.TXT - No such file or folder\r\n\r\n" },
        { L"\"a.txt\"c.txt b.txt", 2, "", "FC: cannot open A.TXTC.TXT - No such file or folder\r\n\r\n" },
        { L"\"a.txt c.txt", (DWORD)-1, "", "" },
        { L"a.txt \"c.txt", (DWORD)-1, "", "" },
        { L"\"a\"\".txt\" c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"a.\"txt\" c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/B /L a.txt", (DWORD)-1, "", "FC: Incompatible Switches\r\n\r\n" },
        { L"/X /B /L a.txt c.txt", (DWORD)-1, "", "FC: Incompatible Switches\r\n\r\n" },
        { L"/B /N /X a.txt c.txt", (DWORD)-1, "", "FC: Incompatible Switches\r\n\r\n" },
        { L"/B /L missing.txt a.txt", (DWORD)-1, "", "FC: Incompatible Switches\r\n\r\n" },
        { L"a.txt ab?.txt /X", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\na.txt      AB?.TXT\r\n"
          "Could not expand second file name so as to match first\r\n\r\n" },
        { L"/X a.txt ab?.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\na.txt      AB?.TXT\r\n"
          "Could not expand second file name so as to match first\r\n\r\n" },
        { L"/B /L a.txt ab?.txt", (DWORD)-1, "", "FC: Incompatible Switches\r\n\r\n" },
        { L"/LB-1 a.txt ab?.txt", (DWORD)-1,
          "",
          "a.txt      AB?.TXT\r\nCould not expand second file name so as to match first\r\n\r\n" },
        { L"/LB-1 missing.txt a.txt", 2, "", "FC: cannot open MISSING.TXT - No such file or folder\r\n\r\n" },
        { L"/LB-1 /B a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n00000007: 62 64\r\n00000009: 74 6C\r\n0000000A: 61 74\r\n"
          "0000000B: 0D 61\r\n0000000C: 0A 0D\r\n0000000D: 67 0A\r\n0000000E: 61 67\r\n"
          "0000000F: 6D 61\r\n00000011: 61 6D\r\n00000012: 0D 61\r\n00000013: 0A 0D\r\n"
          "FC: C.TXT longer than a.txt\r\n\r\n\r\n",
          "" },
        { L"/LB2147483647 a.txt c.txt", (DWORD)-1, "Comparing files a.txt and C.TXT\r\n", "FC: Out of memory\r\n" },
        { L"/LB100000 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/ab?.txt a.txt", (DWORD)-1, "", "FC: Insufficient number of file specifications\r\n\r\n" },
        { L"/? \"a.txt", (DWORD)-1, "", "" },
        { L"\"/B\" a.txt c.txt", (DWORD)-1,
          "",
          "FC: Invalid Switch\r\n\r\nFC: Insufficient number of file specifications\r\n\r\n" },
        { L"x\"a b\"y c.txt", 2, "", "FC: cannot open XA BY - No such file or folder\r\n\r\n" },
        { L"w3\\*.txt w3\\ab?.txt", (DWORD)-1,
          "",
          "x.txt      AB?.TXT\r\nCould not expand second file name so as to match first\r\n\r\n" },
        { L"A.TXT ab?.txt", (DWORD)-1,
          "",
          "a.txt      AB?.TXT\r\nCould not expand second file name so as to match first\r\n\r\n" },
        { L"/LB a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/LB x a.txt c.txt", 2, "", "FC: Invalid Switch\r\n\r\nFC: cannot open X - No such file or folder\r\n\r\n" },
        { L"/LB 5 a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/-1 r1.txt r2.txt", 1,
          "Comparing files r1.txt and R2.TXT\r\n***** r1.txt\r\nline9\r\nline10\r\nline11\r\nline12\r\n"
          "line13\r\nline14\r\nline15\r\nline16\r\nline17\r\nline18\r\nline19\r\nline20\r\nline21\r\n"
          "line22\r\nline23\r\nline24\r\nline25\r\nline26\r\nline27\r\nline28\r\nline29\r\nline30\r\n"
          "***** R2.TXT\r\nline9\r\nother10\r\nother11\r\nline12\r\nline13\r\nline14\r\nline15\r\n"
          "line16\r\nline17\r\nline18\r\nline19\r\nline20\r\nline21\r\nline22\r\nline23\r\nline24\r\n"
          "line25\r\nline26\r\nline27\r\nline28\r\nline29\r\nline30\r\n*****\r\n\r\n",
          "" },
        { L"nul a.txt", 2, "", "FC: cannot open NUL - No such file or folder\r\n\r\n" },
        { L"/-5 r1.txt r2.txt", 1,
          "Comparing files r1.txt and R2.TXT\r\n***** r1.txt\r\nline9\r\nline10\r\nline11\r\nline12\r\n"
          "line13\r\nline14\r\nline15\r\nline16\r\nline17\r\nline18\r\nline19\r\nline20\r\nline21\r\n"
          "line22\r\nline23\r\nline24\r\nline25\r\nline26\r\nline27\r\nline28\r\nline29\r\nline30\r\n"
          "***** R2.TXT\r\nline9\r\nother10\r\nother11\r\nline12\r\nline13\r\nline14\r\nline15\r\n"
          "line16\r\nline17\r\nline18\r\nline19\r\nline20\r\nline21\r\nline22\r\nline23\r\nline24\r\n"
          "line25\r\nline26\r\nline27\r\nline28\r\nline29\r\nline30\r\n*****\r\n\r\n",
          "" },
        { L"/+3 r1.txt r2.txt", 1,
          "Comparing files r1.txt and R2.TXT\r\n***** r1.txt\r\nline9\r\nline10\r\nline11\r\nline12\r\n"
          "***** R2.TXT\r\nline9\r\nother10\r\nother11\r\nline12\r\n*****\r\n\r\n",
          "" },
        { L"a.txt nul", 2,
          "Comparing files a.txt and NUL\r\n",
          "FC: cannot open NUL - No such file or folder\r\n\r\n" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestText(VOID)
{
    static const FC_TEST Tests[] =
    {
        { L"a.txt a2.txt", 0, "Comparing files a.txt and A2.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** B.TXT\r\n"
          "alpha\r\nBETA\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/C a.txt b.txt", 0, "Comparing files a.txt and B.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/N a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\n    1:  alpha\r\n    2:  beta\r\n"
          "    3:  gamma\r\n***** C.TXT\r\n    1:  alpha\r\n    2:  delta\r\n    3:  gamma\r\n*****\r\n"
          "\r\n",
          "" },
        { L"/A a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/L a.txt c.txt", 1,
          "Comparing files a.txt and C.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** C.TXT\r\n"
          "alpha\r\ndelta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"a.txt ins.txt", 1,
          "Comparing files a.txt and INS.TXT\r\n***** a.txt\r\nbeta\r\ngamma\r\n***** INS.TXT\r\nbeta\r\n"
          "new\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"ins.txt a.txt", 1,
          "Comparing files ins.txt and A.TXT\r\n***** ins.txt\r\nbeta\r\nnew\r\ngamma\r\n***** A.TXT\r\n"
          "beta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"a.txt del.txt", 1,
          "Comparing files a.txt and DEL.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n"
          "***** DEL.TXT\r\nalpha\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/N a.txt ins.txt", 1,
          "Comparing files a.txt and INS.TXT\r\n***** a.txt\r\n    2:  beta\r\n    3:  gamma\r\n"
          "***** INS.TXT\r\n    2:  beta\r\n    3:  new\r\n    4:  gamma\r\n*****\r\n\r\n",
          "" },
        { L"a.txt lf.txt", 0, "Comparing files a.txt and LF.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"a.txt cr.txt", 1,
          "Comparing files a.txt and CR.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** CR.TXT\r\n"
          "alpha\rbeta\rgamma\r\n*****\r\n\r\n",
          "" },
        { L"a.txt nonl.txt", 0, "Comparing files a.txt and NONL.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"nonl.txt a.txt", 0, "Comparing files nonl.txt and A.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"a.txt blank.txt", 1,
          "Comparing files a.txt and BLANK.TXT\r\n***** a.txt\r\n***** BLANK.TXT\r\n\r\n*****\r\n\r\n",
          "" },
        { L"empty.txt empty2.txt", 0,
          "Comparing files empty.txt and EMPTY2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"empty.txt a.txt", 1,
          "Comparing files empty.txt and A.TXT\r\n***** empty.txt\r\n***** A.TXT\r\nalpha\r\nbeta\r\n"
          "gamma\r\n*****\r\n\r\n",
          "" },
        { L"a.txt empty.txt", 1,
          "Comparing files a.txt and EMPTY.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n"
          "***** EMPTY.TXT\r\n*****\r\n\r\n",
          "" },
        { L"ws.txt sp.txt", 1,
          "Comparing files ws.txt and SP.TXT\r\n***** ws.txt\r\nalpha\r\nbe ta\r\ngamma\r\n"
          "***** SP.TXT\r\nalpha\r\nbe       ta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/W ws.txt sp.txt", 0, "Comparing files ws.txt and SP.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/W a.txt lead.txt", 0, "Comparing files a.txt and LEAD.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/W a.txt trail.txt", 0,
          "Comparing files a.txt and TRAIL.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"tab.txt tabsp.txt", 0,
          "Comparing files tab.txt and TABSP.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/T tab.txt tabsp.txt", 1,
          "Comparing files tab.txt and TABSP.TXT\r\n***** tab.txt\r\nal\tpha\r\nbeta\r\n"
          "***** TABSP.TXT\r\nal      pha\r\nbeta\r\n*****\r\n\r\n",
          "" },
        { L"tab.txt tab2.txt", 1,
          "Comparing files tab.txt and TAB2.TXT\r\n***** tab.txt\r\nal      pha\r\nbeta\r\n"
          "***** TAB2.TXT\r\nal      PHA\r\nbeta\r\n*****\r\n\r\n",
          "" },
        { L"/T tab.txt tab2.txt", 1,
          "Comparing files tab.txt and TAB2.TXT\r\n***** tab.txt\r\nal\tpha\r\nbeta\r\n***** TAB2.TXT\r\n"
          "al\tPHA\r\nbeta\r\n*****\r\n\r\n",
          "" },
        { L"/N /T tab.txt tab2.txt", 1,
          "Comparing files tab.txt and TAB2.TXT\r\n***** tab.txt\r\n    1:  al\tpha\r\n    2:  beta\r\n"
          "***** TAB2.TXT\r\n    1:  al\tPHA\r\n    2:  beta\r\n*****\r\n\r\n",
          "" },
        { L"long1.txt long2.txt", 1,
          "Comparing files long1.txt and LONG2.TXT\r\n***** long1.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n***** LONG2.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaba\r\n*****\r\n\r\n",
          "" },
        { L"ctrlz.txt ctrlz2.txt", 1,
          "Comparing files ctrlz.txt and CTRLZ2.TXT\r\n***** ctrlz.txt\r\nbeta\r\n\032gamma\r\n"
          "***** CTRLZ2.TXT\r\nbeta\r\n\032delta\r\n*****\r\n\r\n",
          "" },
        { L"ctrlz.txt a.txt", 1,
          "Comparing files ctrlz.txt and A.TXT\r\n***** ctrlz.txt\r\nbeta\r\n\032gamma\r\n***** A.TXT\r\n"
          "beta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"m1.txt m2.txt", 1,
          "Comparing files m1.txt and M2.TXT\r\n***** m1.txt\r\nl2\r\nl3\r\nl4\r\nl5\r\nl6\r\nl7\r\n"
          "l8\r\n***** M2.TXT\r\nl2\r\nX3\r\nX4\r\nX5\r\nX6\r\nX7\r\nl8\r\n*****\r\n\r\n",
          "" },
        { L"/A m1.txt m2.txt", 1,
          "Comparing files m1.txt and M2.TXT\r\n***** m1.txt\r\nl2\r\n...\r\nl8\r\n***** M2.TXT\r\nl2\r\n"
          "...\r\nl8\r\n*****\r\n\r\n",
          "" },
        { L"/A m1.txt m3.txt", 1,
          "Comparing files m1.txt and M3.TXT\r\n***** m1.txt\r\nl2\r\n...\r\nl5\r\n***** M3.TXT\r\nl2\r\n"
          "...\r\nl5\r\n*****\r\n\r\n",
          "" },
        { L"/A /N m1.txt m2.txt", 1,
          "Comparing files m1.txt and M2.TXT\r\n***** m1.txt\r\n    2:  l2\r\n...\r\n    8:  l8\r\n"
          "***** M2.TXT\r\n    2:  l2\r\n...\r\n    8:  l8\r\n*****\r\n\r\n",
          "" },
        { L"m1.txt m4.txt", 1,
          "Comparing files m1.txt and M4.TXT\r\n***** m1.txt\r\nl1\r\nl2\r\nl3\r\n***** M4.TXT\r\nl1\r\n"
          "X2\r\nl3\r\n*****\r\n\r\n***** m1.txt\r\nl8\r\nl9\r\nl10\r\n***** M4.TXT\r\nl8\r\nX9\r\n"
          "l10\r\n*****\r\n\r\n",
          "" },
        { L"/N m1.txt m4.txt", 1,
          "Comparing files m1.txt and M4.TXT\r\n***** m1.txt\r\n    1:  l1\r\n    2:  l2\r\n"
          "    3:  l3\r\n***** M4.TXT\r\n    1:  l1\r\n    2:  X2\r\n    3:  l3\r\n*****\r\n\r\n"
          "***** m1.txt\r\n    8:  l8\r\n    9:  l9\r\n   10:  l10\r\n***** M4.TXT\r\n    8:  l8\r\n"
          "    9:  X9\r\n   10:  l10\r\n*****\r\n\r\n",
          "" },
        { L"m1.txt m5.txt", 1,
          "Comparing files m1.txt and M5.TXT\r\n***** m1.txt\r\nl2\r\nl3\r\nl4\r\nl5\r\nl6\r\n"
          "***** M5.TXT\r\nl2\r\nX3\r\nl4\r\nX5\r\nl6\r\n*****\r\n\r\n",
          "" },
        { L"/1 m1.txt m5.txt", 1,
          "Comparing files m1.txt and M5.TXT\r\n***** m1.txt\r\nl2\r\nl3\r\nl4\r\n***** M5.TXT\r\nl2\r\n"
          "X3\r\nl4\r\n*****\r\n\r\n***** m1.txt\r\nl4\r\nl5\r\nl6\r\n***** M5.TXT\r\nl4\r\nX5\r\nl6\r\n"
          "*****\r\n\r\n",
          "" },
        { L"/3 m1.txt m5.txt", 1,
          "Comparing files m1.txt and M5.TXT\r\n***** m1.txt\r\nl2\r\nl3\r\nl4\r\nl5\r\nl6\r\n"
          "***** M5.TXT\r\nl2\r\nX3\r\nl4\r\nX5\r\nl6\r\n*****\r\n\r\n",
          "" },
        { L"r1.txt r2.txt", 1,
          "Comparing files r1.txt and R2.TXT\r\n***** r1.txt\r\nline9\r\nline10\r\nline11\r\nline12\r\n"
          "***** R2.TXT\r\nline9\r\nother10\r\nother11\r\nline12\r\n*****\r\n\r\n",
          "" },
        { L"/LB2 r1.txt r2.txt", 1,
          "Comparing files r1.txt and R2.TXT\r\nResync Failed.  Files are too different.\r\n"
          "***** r1.txt\r\nline9\r\nline10\r\n***** R2.TXT\r\nline9\r\nother10\r\n*****\r\n\r\n",
          "" },
        { L"/LB3 r1.txt r2.txt", 1,
          "Comparing files r1.txt and R2.TXT\r\n***** r1.txt\r\nline10\r\nline11\r\nline12\r\n"
          "***** R2.TXT\r\nother10\r\nother11\r\nline12\r\n*****\r\n\r\n",
          "" },
        { L"/LB4 r1.txt r3.txt", 1,
          "Comparing files r1.txt and R3.TXT\r\nResync Failed.  Files are too different.\r\n"
          "***** r1.txt\r\nline9\r\nline10\r\nline11\r\nline12\r\n***** R3.TXT\r\nline9\r\nother10\r\n"
          "other11\r\nother12\r\n*****\r\n\r\n",
          "" },
        { L"/LB5 r1.txt r3.txt", 1,
          "Comparing files r1.txt and R3.TXT\r\nResync Failed.  Files are too different.\r\n"
          "***** r1.txt\r\nline9\r\nline10\r\nline11\r\nline12\r\nline13\r\n***** R3.TXT\r\nline9\r\n"
          "other10\r\nother11\r\nother12\r\nother13\r\n*****\r\n\r\n",
          "" },
        { L"/0 r1.txt r2.txt", 1,
          "Comparing files r1.txt and R2.TXT\r\n***** r1.txt\r\nline9\r\nline10\r\nline11\r\nline12\r\n"
          "line13\r\nline14\r\nline15\r\nline16\r\nline17\r\nline18\r\nline19\r\nline20\r\nline21\r\n"
          "line22\r\nline23\r\nline24\r\nline25\r\nline26\r\nline27\r\nline28\r\nline29\r\nline30\r\n"
          "***** R2.TXT\r\nline9\r\nother10\r\nother11\r\nline12\r\nline13\r\nline14\r\nline15\r\n"
          "line16\r\nline17\r\nline18\r\nline19\r\nline20\r\nline21\r\nline22\r\nline23\r\nline24\r\n"
          "line25\r\nline26\r\nline27\r\nline28\r\nline29\r\nline30\r\n*****\r\n\r\n",
          "" },
        { L"/5 r1.txt r2.txt", 1,
          "Comparing files r1.txt and R2.TXT\r\n***** r1.txt\r\nline9\r\nline10\r\nline11\r\nline12\r\n"
          "***** R2.TXT\r\nline9\r\nother10\r\nother11\r\nline12\r\n*****\r\n\r\n",
          "" },
        { L"/25 r1.txt r2.txt", 1,
          "Comparing files r1.txt and R2.TXT\r\n***** r1.txt\r\nline9\r\nline10\r\nline11\r\nline12\r\n"
          "***** R2.TXT\r\nline9\r\nother10\r\nother11\r\nline12\r\n*****\r\n\r\n",
          "" },
        { L"big1.txt big2.txt", 1,
          "Comparing files big1.txt and BIG2.TXT\r\nResync Failed.  Files are too different.\r\n"
          "***** big1.txt\r\nx1\r\nx2\r\nx3\r\nx4\r\nx5\r\nx6\r\nx7\r\nx8\r\nx9\r\nx10\r\nx11\r\nx12\r\n"
          "x13\r\nx14\r\nx15\r\nx16\r\nx17\r\nx18\r\nx19\r\nx20\r\nx21\r\nx22\r\nx23\r\nx24\r\nx25\r\n"
          "x26\r\nx27\r\nx28\r\nx29\r\nx30\r\nx31\r\nx32\r\nx33\r\nx34\r\nx35\r\nx36\r\nx37\r\nx38\r\n"
          "x39\r\nx40\r\nx41\r\nx42\r\nx43\r\nx44\r\nx45\r\nx46\r\nx47\r\nx48\r\nx49\r\nx50\r\nx51\r\n"
          "x52\r\nx53\r\nx54\r\nx55\r\nx56\r\nx57\r\nx58\r\nx59\r\nx60\r\nx61\r\nx62\r\nx63\r\nx64\r\n"
          "x65\r\nx66\r\nx67\r\nx68\r\nx69\r\nx70\r\nx71\r\nx72\r\nx73\r\nx74\r\nx75\r\nx76\r\nx77\r\n"
          "x78\r\nx79\r\nx80\r\nx81\r\nx82\r\nx83\r\nx84\r\nx85\r\nx86\r\nx87\r\nx88\r\nx89\r\nx90\r\n"
          "x91\r\nx92\r\nx93\r\nx94\r\nx95\r\nx96\r\nx97\r\nx98\r\nx99\r\nx100\r\n***** BIG2.TXT\r\n"
          "y1\r\ny2\r\ny3\r\ny4\r\ny5\r\ny6\r\ny7\r\ny8\r\ny9\r\ny10\r\ny11\r\ny12\r\ny13\r\ny14\r\n"
          "y15\r\ny16\r\ny17\r\ny18\r\ny19\r\ny20\r\ny21\r\ny22\r\ny23\r\ny24\r\ny25\r\ny26\r\ny27\r\n"
          "y28\r\ny29\r\ny30\r\ny31\r\ny32\r\ny33\r\ny34\r\ny35\r\ny36\r\ny37\r\ny38\r\ny39\r\ny40\r\n"
          "y41\r\ny42\r\ny43\r\ny44\r\ny45\r\ny46\r\ny47\r\ny48\r\ny49\r\ny50\r\ny51\r\ny52\r\ny53\r\n"
          "y54\r\ny55\r\ny56\r\ny57\r\ny58\r\ny59\r\ny60\r\ny61\r\ny62\r\ny63\r\ny64\r\ny65\r\ny66\r\n"
          "y67\r\ny68\r\ny69\r\ny70\r\ny71\r\ny72\r\ny73\r\ny74\r\ny75\r\ny76\r\ny77\r\ny78\r\ny79\r\n"
          "y80\r\ny81\r\ny82\r\ny83\r\ny84\r\ny85\r\ny86\r\ny87\r\ny88\r\ny89\r\ny90\r\ny91\r\ny92\r\n"
          "y93\r\ny94\r\ny95\r\ny96\r\ny97\r\ny98\r\ny99\r\ny100\r\n*****\r\n\r\n",
          "" },
        { L"big1.txt big3.txt", 1,
          "Comparing files big1.txt and BIG3.TXT\r\nResync Failed.  Files are too different.\r\n"
          "***** big1.txt\r\nx19\r\nx20\r\nx21\r\nx22\r\nx23\r\nx24\r\nx25\r\nx26\r\nx27\r\nx28\r\n"
          "x29\r\nx30\r\nx31\r\nx32\r\nx33\r\nx34\r\nx35\r\nx36\r\nx37\r\nx38\r\nx39\r\nx40\r\nx41\r\n"
          "x42\r\nx43\r\nx44\r\nx45\r\nx46\r\nx47\r\nx48\r\nx49\r\nx50\r\nx51\r\nx52\r\nx53\r\nx54\r\n"
          "x55\r\nx56\r\nx57\r\nx58\r\nx59\r\nx60\r\nx61\r\nx62\r\nx63\r\nx64\r\nx65\r\nx66\r\nx67\r\n"
          "x68\r\nx69\r\nx70\r\nx71\r\nx72\r\nx73\r\nx74\r\nx75\r\nx76\r\nx77\r\nx78\r\nx79\r\nx80\r\n"
          "x81\r\nx82\r\nx83\r\nx84\r\nx85\r\nx86\r\nx87\r\nx88\r\nx89\r\nx90\r\nx91\r\nx92\r\nx93\r\n"
          "x94\r\nx95\r\nx96\r\nx97\r\nx98\r\nx99\r\nx100\r\nx101\r\nx102\r\nx103\r\nx104\r\nx105\r\n"
          "x106\r\nx107\r\nx108\r\nx109\r\nx110\r\nx111\r\nx112\r\nx113\r\nx114\r\nx115\r\nx116\r\n"
          "x117\r\nx118\r\n***** BIG3.TXT\r\nx19\r\ny20\r\ny21\r\ny22\r\ny23\r\ny24\r\ny25\r\ny26\r\n"
          "y27\r\ny28\r\ny29\r\ny30\r\ny31\r\ny32\r\ny33\r\ny34\r\ny35\r\ny36\r\ny37\r\ny38\r\ny39\r\n"
          "y40\r\ny41\r\ny42\r\ny43\r\ny44\r\ny45\r\ny46\r\ny47\r\ny48\r\ny49\r\ny50\r\ny51\r\ny52\r\n"
          "y53\r\ny54\r\ny55\r\ny56\r\ny57\r\ny58\r\ny59\r\ny60\r\ny61\r\ny62\r\ny63\r\ny64\r\ny65\r\n"
          "y66\r\ny67\r\ny68\r\ny69\r\ny70\r\ny71\r\ny72\r\ny73\r\ny74\r\ny75\r\ny76\r\ny77\r\ny78\r\n"
          "y79\r\ny80\r\ny81\r\ny82\r\ny83\r\ny84\r\ny85\r\ny86\r\ny87\r\ny88\r\ny89\r\ny90\r\ny91\r\n"
          "y92\r\ny93\r\ny94\r\ny95\r\ny96\r\ny97\r\ny98\r\ny99\r\ny100\r\ny101\r\ny102\r\ny103\r\n"
          "y104\r\ny105\r\ny106\r\ny107\r\ny108\r\ny109\r\ny110\r\ny111\r\ny112\r\ny113\r\ny114\r\n"
          "y115\r\ny116\r\ny117\r\ny118\r\n*****\r\n\r\n",
          "" },
        { L"big1.txt big4.txt", 1,
          "Comparing files big1.txt and BIG4.TXT\r\nResync Failed.  Files are too different.\r\n"
          "***** big1.txt\r\nx19\r\nx20\r\nx21\r\nx22\r\nx23\r\nx24\r\nx25\r\nx26\r\nx27\r\nx28\r\n"
          "x29\r\nx30\r\nx31\r\nx32\r\nx33\r\nx34\r\nx35\r\nx36\r\nx37\r\nx38\r\nx39\r\nx40\r\nx41\r\n"
          "x42\r\nx43\r\nx44\r\nx45\r\nx46\r\nx47\r\nx48\r\nx49\r\nx50\r\nx51\r\nx52\r\nx53\r\nx54\r\n"
          "x55\r\nx56\r\nx57\r\nx58\r\nx59\r\nx60\r\nx61\r\nx62\r\nx63\r\nx64\r\nx65\r\nx66\r\nx67\r\n"
          "x68\r\nx69\r\nx70\r\nx71\r\nx72\r\nx73\r\nx74\r\nx75\r\nx76\r\nx77\r\nx78\r\nx79\r\nx80\r\n"
          "x81\r\nx82\r\nx83\r\nx84\r\nx85\r\nx86\r\nx87\r\nx88\r\nx89\r\nx90\r\nx91\r\nx92\r\nx93\r\n"
          "x94\r\nx95\r\nx96\r\nx97\r\nx98\r\nx99\r\nx100\r\nx101\r\nx102\r\nx103\r\nx104\r\nx105\r\n"
          "x106\r\nx107\r\nx108\r\nx109\r\nx110\r\nx111\r\nx112\r\nx113\r\nx114\r\nx115\r\nx116\r\n"
          "x117\r\nx118\r\n***** BIG4.TXT\r\nx19\r\ny20\r\ny21\r\ny22\r\ny23\r\ny24\r\ny25\r\ny26\r\n"
          "y27\r\ny28\r\ny29\r\ny30\r\ny31\r\ny32\r\ny33\r\ny34\r\ny35\r\ny36\r\ny37\r\ny38\r\ny39\r\n"
          "y40\r\ny41\r\ny42\r\ny43\r\ny44\r\ny45\r\ny46\r\ny47\r\ny48\r\ny49\r\ny50\r\ny51\r\ny52\r\n"
          "y53\r\ny54\r\ny55\r\ny56\r\ny57\r\ny58\r\ny59\r\ny60\r\ny61\r\ny62\r\ny63\r\ny64\r\ny65\r\n"
          "y66\r\ny67\r\ny68\r\ny69\r\ny70\r\ny71\r\ny72\r\ny73\r\ny74\r\ny75\r\ny76\r\ny77\r\ny78\r\n"
          "y79\r\ny80\r\ny81\r\ny82\r\ny83\r\ny84\r\ny85\r\ny86\r\ny87\r\ny88\r\ny89\r\ny90\r\ny91\r\n"
          "y92\r\ny93\r\ny94\r\ny95\r\ny96\r\ny97\r\ny98\r\ny99\r\ny100\r\ny101\r\ny102\r\ny103\r\n"
          "y104\r\ny105\r\ny106\r\ny107\r\ny108\r\ny109\r\ny110\r\ny111\r\ny112\r\ny113\r\ny114\r\n"
          "y115\r\ny116\r\ny117\r\ny118\r\n*****\r\n\r\n",
          "" },
        { L"/A big1.txt big3.txt", 1,
          "Comparing files big1.txt and BIG3.TXT\r\nResync Failed.  Files are too different.\r\n"
          "***** big1.txt\r\nx19\r\n...\r\nx118\r\n***** BIG3.TXT\r\nx19\r\n...\r\ny118\r\n*****\r\n\r\n",
          "" },
        { L"/L b1.bin b2.bin", 1, "Comparing files b1.bin and B2.BIN\r\n00000002: 43 44\r\n", "" },
        { L"Mixed.TXT a.txt", 0, "Comparing files Mixed.TXT and A.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"a.txt Mixed.TXT", 0, "Comparing files a.txt and MIXED.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"MIXED.txt a.txt", 0, "Comparing files Mixed.TXT and A.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"w\\x.txt W2\\X.TXT", 0,
          "Comparing files W\\x.txt and W2\\X.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"w\\y.txt w2\\y.txt", 1,
          "Comparing files W\\y.txt and W2\\Y.TXT\r\n***** W\\y.txt\r\ny\r\n***** W2\\Y.TXT\r\nY\r\n"
          "*****\r\n\r\n",
          "" },
        { L"l127.txt l127b.txt", 1,
          "Comparing files l127.txt and L127B.TXT\r\n***** l127.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "\r\n***** L127B.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab\r\n"
          "\r\n*****\r\n\r\n",
          "" },
        { L"l128.txt l128b.txt", 1,
          "Comparing files l128.txt and L128B.TXT\r\n***** l128.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "a\r\n***** L128B.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "b\r\n*****\r\n\r\n",
          "" },
        { L"l254.txt l254b.txt", 1,
          "Comparing files l254.txt and L254B.TXT\r\n***** l254.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "\r\n***** L254B.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab\r\n"
          "\r\n*****\r\n\r\n",
          "" },
        { L"/W spaces.txt blank1.txt", 0,
          "Comparing files spaces.txt and BLANK1.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/W lead2.txt a.txt", 0,
          "Comparing files lead2.txt and A.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"tabcol.txt tabcol2.txt", 1,
          "Comparing files tabcol.txt and TABCOL2.TXT\r\n***** tabcol.txt\r\nabcdefghi       j\r\nk\r\n"
          "***** TABCOL2.TXT\r\nabcdefghi       J\r\nk\r\n*****\r\n\r\n",
          "" },
        { L"/T tabcol.txt tabcol2.txt", 1,
          "Comparing files tabcol.txt and TABCOL2.TXT\r\n***** tabcol.txt\r\nabcdefghi\tj\r\nk\r\n"
          "***** TABCOL2.TXT\r\nabcdefghi\tJ\r\nk\r\n*****\r\n\r\n",
          "" },
        { L"/W tabcol.txt tabcol3.txt", 0,
          "Comparing files tabcol.txt and TABCOL3.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L".\\w\\..\\a.txt b.txt", 1,
          "Comparing files .\\W\\..\\a.txt and B.TXT\r\n***** .\\W\\..\\a.txt\r\nalpha\r\nbeta\r\n"
          "gamma\r\n***** B.TXT\r\nalpha\r\nBETA\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"a.txt ..\\missing.txt", 2,
          "Comparing files a.txt and ..\\MISSING.TXT\r\n",
          "FC: cannot open ..\\MISSING.TXT - No such file or folder\r\n\r\n" },
        { L"nul3.txt nul4.txt", 1,
          "Comparing files nul3.txt and NUL4.TXT\r\n***** nul3.txt\r\nal\r\npha\r\nbeta\r\n"
          "***** NUL4.TXT\r\nal\r\nPHA\r\nbeta\r\n*****\r\n\r\n",
          "" },
        { L"crlf2.txt crlf3.txt", 1,
          "Comparing files crlf2.txt and CRLF3.TXT\r\n***** crlf2.txt\r\na\r\r\nb\r\n***** CRLF3.TXT\r\n"
          "a\r\nb\r\n*****\r\n\r\n",
          "" },
        { L"/C a.txt up.txt", 0, "Comparing files a.txt and UP.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"tabs1.txt tabs2.txt", 1,
          "Comparing files tabs1.txt and TABS2.TXT\r\n***** tabs1.txt\r\n"
          "                                                                                          "
          "                                     \r\n"
          "                                x\r\nk\r\n***** TABS2.TXT\r\n"
          "                                                                                          "
          "                                     \r\n"
          "                                y\r\nk\r\n*****\r\n\r\n",
          "" },
        { L"/T tabs1.txt tabs2.txt", 1,
          "Comparing files tabs1.txt and TABS2.TXT\r\n***** tabs1.txt\r\n"
          "\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\tx\r\nk\r\n***** TABS2.TXT\r\n"
          "\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\ty\r\nk\r\n*****\r\n\r\n",
          "" },
        { L"l126cr.txt l126crb.txt", 1,
          "Comparing files l126cr.txt and L126CRB.TXT\r\n***** l126cr.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\r\n"
          "***** L126CRB.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab\r\n"
          "*****\r\n\r\n",
          "" },
        { L"l126cr.txt l127.txt", 1,
          "Comparing files l126cr.txt and L127.TXT\r\n***** l126cr.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\r\n"
          "***** L127.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "\r\n*****\r\n\r\n",
          "" },
        { L"/U ul1.txt ul2.txt", 1,
          "Comparing files ul1.txt and UL2.TXT\r\n***** ul1.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\nk\r\n"
          "***** UL2.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab\r\nk\r\n*****\r\n"
          "\r\n",
          "" },
        { L"/U un1.txt un2.txt", 1,
          "Comparing files un1.txt and UN2.TXT\r\n***** un1.txt\r\na\r\nb\r\nc\r\n***** UN2.TXT\r\na\r\n"
          "B\r\nc\r\n*****\r\n\r\n",
          "" },
        { L"/U x.exe y.exe", 1, "Comparing files x.exe and Y.EXE\r\n00000002: 31 32\r\n", "" },
        { L"/U /N ul1.txt ul2.txt", 1,
          "Comparing files ul1.txt and UL2.TXT\r\n***** ul1.txt\r\n"
          "    1:  aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "    2:  aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "    3:  k\r\n***** UL2.TXT\r\n"
          "    1:  aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "    2:  aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab\r\n"
          "    3:  k\r\n*****\r\n\r\n",
          "" },
        { L"/W /T tab.txt tabsp.txt", 1,
          "Comparing files tab.txt and TABSP.TXT\r\n***** tab.txt\r\nal\tpha\r\nbeta\r\n"
          "***** TABSP.TXT\r\nal      pha\r\nbeta\r\n*****\r\n\r\n",
          "" },
        { L"/C /W ws.txt sp.txt", 0,
          "Comparing files ws.txt and SP.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/W /T ws.txt sp.txt", 0,
          "Comparing files ws.txt and SP.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/W /T wt1.txt wt2.txt", 0,
          "Comparing files wt1.txt and WT2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/W /T wt3.txt wt5.txt", 0,
          "Comparing files wt3.txt and WT5.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/W /T wt4.txt wt5.txt", 0,
          "Comparing files wt4.txt and WT5.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/W wt3.txt wt5.txt", 0,
          "Comparing files wt3.txt and WT5.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"l127cr.txt l127.txt", 1,
          "Comparing files l127cr.txt and L127.TXT\r\n***** l127cr.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "\r\n***** L127.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "\r\n*****\r\n\r\n",
          "" },
        { L"crnul.txt crnul2.txt", 0,
          "Comparing files crnul.txt and CRNUL2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"creof.txt a.txt", 0, "Comparing files creof.txt and A.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"tabs3.txt tabs4.txt", 1,
          "Comparing files tabs3.txt and TABS4.TXT\r\n***** tabs3.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa     \r\n"
          "bx\r\n***** TABS4.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa     \r\n"
          "by\r\n*****\r\n\r\n",
          "" },
        { L"/T l127tab.txt l127tab2.txt", 1,
          "Comparing files l127tab.txt and L127TAB2.TXT\r\n***** l127tab.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\t\tx\r\n"
          "***** L127TAB2.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\t\ty\r\n"
          "*****\r\n\r\n",
          "" },
        { L"l127tab.txt l127tab2.txt", 1,
          "Comparing files l127tab.txt and L127TAB2.TXT\r\n***** l127tab.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa    \r\n"
          "        x\r\n***** L127TAB2.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa    \r\n"
          "        y\r\n*****\r\n\r\n",
          "" },
        { L"/W /T wt6.txt wt2.txt", 1,
          "Comparing files wt6.txt and WT2.TXT\r\n***** wt6.txt\r\na \tb\r\n***** WT2.TXT\r\na b\r\n"
          "*****\r\n\r\n",
          "" },
        { L"/W /T wt8.txt wt9.txt", 0,
          "Comparing files wt8.txt and WT9.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/W /T wt8.txt wt2.txt", 1,
          "Comparing files wt8.txt and WT2.TXT\r\n***** wt8.txt\r\na\t\tb\r\n***** WT2.TXT\r\na b\r\n"
          "*****\r\n\r\n",
          "" },
        { L"/W /T wt6.txt wt9.txt", 0,
          "Comparing files wt6.txt and WT9.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"l127crx.txt l127.txt", 1,
          "Comparing files l127crx.txt and L127.TXT\r\n***** l127crx.txt\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "x\r\n***** L127.TXT\r\n"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
          "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n"
          "\r\n*****\r\n\r\n",
          "" },
        { L".\\a.txt .\\b.txt", 1,
          "Comparing files .\\a.txt and .\\B.TXT\r\n***** .\\a.txt\r\nalpha\r\nbeta\r\ngamma\r\n"
          "***** .\\B.TXT\r\nalpha\r\nBETA\r\ngamma\r\n*****\r\n\r\n",
          "" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestBinaryAndUnicode(VOID)
{
    static const FC_TEST Tests[] =
    {
        { L"/B b1.bin b1.bin", 0, "Comparing files b1.bin and B1.BIN\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/B b1.bin b2.bin", 1, "Comparing files b1.bin and B2.BIN\r\n00000002: 43 44\r\n", "" },
        { L"/B b1.bin b5.bin", 1, "Comparing files b1.bin and B5.BIN\r\n00000000: 41 58\r\n00000002: 43 59\r\n", "" },
        { L"/B b1.bin b3.bin", 1,
          "Comparing files b1.bin and B3.BIN\r\nFC: B3.BIN longer than b1.bin\r\n\r\n\r\n",
          "" },
        { L"/B b3.bin b1.bin", 1,
          "Comparing files b3.bin and B1.BIN\r\nFC: b3.bin longer than B1.BIN\r\n\r\n\r\n",
          "" },
        { L"/B b4.bin b1.bin", 1,
          "Comparing files b4.bin and B1.BIN\r\nFC: B1.BIN longer than b4.bin\r\n\r\n\r\n",
          "" },
        { L"/B b1.bin b4.bin", 1,
          "Comparing files b1.bin and B4.BIN\r\nFC: b1.bin longer than B4.BIN\r\n\r\n\r\n",
          "" },
        { L"/B b2.bin b3.bin", 1,
          "Comparing files b2.bin and B3.BIN\r\n00000002: 44 43\r\nFC: B3.BIN longer than b2.bin\r\n\r\n"
          "\r\n",
          "" },
        { L"/B a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n00000007: 62 42\r\n00000008: 65 45\r\n00000009: 74 54\r\n"
          "0000000A: 61 41\r\n",
          "" },
        { L"/B empty.txt empty2.txt", 0,
          "Comparing files empty.txt and EMPTY2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"b1.bin b2.bin", 1, "Comparing files b1.bin and B2.BIN\r\n00000002: 43 44\r\n", "" },
        { L"x.exe y.exe", 1, "Comparing files x.exe and Y.EXE\r\n00000002: 31 32\r\n", "" },
        { L"x.com y.com", 1, "Comparing files x.com and Y.COM\r\n00000001: 31 32\r\n", "" },
        { L"x.sys y.sys", 1, "Comparing files x.sys and Y.SYS\r\n00000001: 31 32\r\n", "" },
        { L"x.obj y.obj", 1, "Comparing files x.obj and Y.OBJ\r\n00000001: 31 32\r\n", "" },
        { L"x.lib y.lib", 1, "Comparing files x.lib and Y.LIB\r\n00000001: 31 32\r\n", "" },
        { L"x.dll y.dll", 1,
          "Comparing files x.dll and Y.DLL\r\n***** x.dll\r\nD1\r\n***** Y.DLL\r\nD2\r\n*****\r\n\r\n",
          "" },
        { L"x.dat y.dat", 1,
          "Comparing files x.dat and Y.DAT\r\n***** x.dat\r\nT1\r\n***** Y.DAT\r\nT2\r\n*****\r\n\r\n",
          "" },
        { L"x.exe a.txt", 1,
          "Comparing files x.exe and A.TXT\r\n00000000: 4D 61\r\n00000001: 5A 6C\r\n00000002: 31 70\r\n"
          "FC: A.TXT longer than x.exe\r\n\r\n\r\n",
          "" },
        { L"a.txt x.exe", 1,
          "Comparing files a.txt and X.EXE\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** X.EXE\r\n"
          "MZ1\r\n*****\r\n\r\n",
          "" },
        { L"/L x.exe y.exe", 1, "Comparing files x.exe and Y.EXE\r\n00000002: 31 32\r\n", "" },
        { L"/U u1.txt u2.txt", 1,
          "Comparing files u1.txt and U2.TXT\r\n***** u1.txt\r\nalpha\r\nbeta\r\n***** U2.TXT\r\n"
          "alpha\r\nBETA\r\n*****\r\n\r\n",
          "" },
        { L"/U /C u1.txt u2.txt", 0,
          "Comparing files u1.txt and U2.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/U u1.txt u3.txt", 1,
          "Comparing files u1.txt and U3.TXT\r\n***** u1.txt\r\nalpha\r\nbeta\r\n***** U3.TXT\r\n"
          "alpha\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"/U /N u1.txt u2.txt", 1,
          "Comparing files u1.txt and U2.TXT\r\n***** u1.txt\r\n    1:  alpha\r\n    2:  beta\r\n"
          "***** U2.TXT\r\n    1:  alpha\r\n    2:  BETA\r\n*****\r\n\r\n",
          "" },
        { L"u1.txt u2.txt", 1,
          "Comparing files u1.txt and U2.TXT\r\n***** u1.txt\r\n\r\nb\r\ne\r\nt\r\na\r\n\r\n"
          "***** U2.TXT\r\n\r\nB\r\nE\r\nT\r\nA\r\n\r\n*****\r\n\r\n",
          "" },
        { L"/U a.txt b.txt", 1,
          "Comparing files a.txt and B.TXT\r\n***** a.txt\r\n??????????\r\n***** B.TXT\r\n??????????\r\n"
          "*****\r\n\r\n",
          "" },
        { L"/U a.txt u1.txt", 1,
          "Comparing files a.txt and U1.TXT\r\n***** a.txt\r\n??????????\r\n***** U1.TXT\r\nalpha\r\n"
          "beta\r\n*****\r\n\r\n",
          "" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestSets(VOID)
{
    static const FC_TEST Tests[] =
    {
        { L"w\\*.txt w2\\*.txt", 1,
          "Comparing files W\\x.txt and W2\\x.TXT\r\nFC: no differences encountered\r\n\r\n"
          "Comparing files W\\y.txt and W2\\y.TXT\r\n***** W\\y.txt\r\ny\r\n***** W2\\y.TXT\r\nY\r\n"
          "*****\r\n\r\n",
          "" },
        { L"w\\*.txt w2", 2,
          "Comparing files W\\x.txt and W2\r\nComparing files W\\y.txt and W2\r\n",
          "FC: cannot open W2 - No such file or folder\r\n\r\n"
          "FC: cannot open W2 - No such file or folder\r\n\r\n" },
        { L"w\\*.* w2\\*.*", 1,
          "Comparing files W\\x.txt and W2\\x.txt\r\nFC: no differences encountered\r\n\r\n"
          "Comparing files W\\y.txt and W2\\y.txt\r\n***** W\\y.txt\r\ny\r\n***** W2\\y.txt\r\nY\r\n"
          "*****\r\n\r\nComparing files W\\z.log and W2\\z.log\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"w\\*.txt w3\\*.txt", 2,
          "Comparing files W\\x.txt and W3\\x.TXT\r\nFC: no differences encountered\r\n\r\n"
          "Comparing files W\\y.txt and W3\\y.TXT\r\n",
          "FC: cannot open W3\\y.TXT - No such file or folder\r\n\r\n" },
        { L"w\\?.txt w2\\?.txt", 1,
          "Comparing files W\\x.txt and W2\\x.TXT\r\nFC: no differences encountered\r\n\r\n"
          "Comparing files W\\y.txt and W2\\y.TXT\r\n***** W\\y.txt\r\ny\r\n***** W2\\y.TXT\r\nY\r\n"
          "*****\r\n\r\n",
          "" },
        { L"w\\x.txt w2\\*.txt", 0,
          "Comparing files W\\x.txt and W2\\x.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"w\\x.txt w2\\*.log", 2,
          "Comparing files W\\x.txt and W2\\x.LOG\r\n",
          "FC: cannot open W2\\x.LOG - No such file or folder\r\n\r\n" },
        { L"w\\*.txt w2\\x.txt", 1,
          "Comparing files W\\x.txt and W2\\X.TXT\r\nFC: no differences encountered\r\n\r\n"
          "Comparing files W\\y.txt and W2\\X.TXT\r\n***** W\\y.txt\r\ny\r\n***** W2\\X.TXT\r\nx\r\n"
          "*****\r\n\r\n",
          "" },
        { L"w\\*.txt a.txt", 1,
          "Comparing files W\\x.txt and A.TXT\r\n***** W\\x.txt\r\nx\r\n***** A.TXT\r\nalpha\r\nbeta\r\n"
          "gamma\r\n*****\r\n\r\nComparing files W\\y.txt and A.TXT\r\n***** W\\y.txt\r\ny\r\n"
          "***** A.TXT\r\nalpha\r\nbeta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"*.zzz a.txt", 2, "", "FC: cannot open *.ZZZ - No such file or folder\r\n\r\n" },
        { L"a.txt *.zzz", 2,
          "Comparing files a.txt and a.ZZZ\r\n",
          "FC: cannot open a.ZZZ - No such file or folder\r\n\r\n" },
        { L"missing\\*.txt a.txt", 2, "", "FC: cannot open MISSING\\*.TXT - No such file or folder\r\n\r\n" },
        { L"w w2", 2, "", "FC: cannot open W - No such file or folder\r\n\r\n" },
        { L"w\\*.txt w2\\*.???x", 2,
          "Comparing files W\\x.txt and W2\\x.txtX\r\nComparing files W\\y.txt and W2\\y.txtX\r\n",
          "FC: cannot open W2\\x.txtX - No such file or folder\r\n\r\n"
          "FC: cannot open W2\\y.txtX - No such file or folder\r\n\r\n" },
        { L"w4\\*.txt a.txt", 5,
          "Comparing files W4\\a.txt and A.TXT\r\n***** W4\\a.txt\r\n***** A.TXT\r\nbeta\r\ngamma\r\n"
          "*****\r\n\r\nComparing files W4\\o.txt and A.TXT\r\nComparing files W4\\p.txt and A.TXT\r\n"
          "FC: no differences encountered\r\n\r\n",
          "Files with offline attribute were skipped.\r\nUse /OFFLINE for not skipping such files.\r\n" },
        { L"/OFF w4\\*.txt a.txt", 1,
          "Comparing files W4\\a.txt and A.TXT\r\n***** W4\\a.txt\r\n***** A.TXT\r\nbeta\r\ngamma\r\n"
          "*****\r\n\r\nComparing files W4\\o.txt and A.TXT\r\nFC: no differences encountered\r\n\r\n"
          "Comparing files W4\\p.txt and A.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"a.txt b*.txt", 1,
          "Comparing files a.txt and B.TXT\r\n***** a.txt\r\nalpha\r\nbeta\r\ngamma\r\n***** B.TXT\r\n"
          "alpha\r\nBETA\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"a.txt *b.txt", 0, "Comparing files a.txt and a.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"a.txt ?b.txt", 2,
          "Comparing files a.txt and aB.TXT\r\n",
          "FC: cannot open aB.TXT - No such file or folder\r\n\r\n" },
        { L"a.txt ab?.txt", (DWORD)-1,
          "",
          "a.txt      AB?.TXT\r\nCould not expand second file name so as to match first\r\n\r\n" },
        { L"a.txt *.*", 0, "Comparing files a.txt and a.txt\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"a.txt *", 0, "Comparing files a.txt and a.txt\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"w\\x.txt w2\\*y.*", 0,
          "Comparing files W\\x.txt and W2\\x.txt\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"w\\x.txt w2\\x*.t?t", 0,
          "Comparing files W\\x.txt and W2\\X.TxT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"w\\*.txt w2\\*.txt /C", 0,
          "Comparing files W\\x.txt and W2\\x.TXT\r\nFC: no differences encountered\r\n\r\n"
          "Comparing files W\\y.txt and W2\\y.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"w\\*.txt w5\\*.txt", 0,
          "Comparing files W\\x.txt and W5\\x.TXT\r\nFC: no differences encountered\r\n\r\n"
          "Comparing files W\\y.txt and W5\\y.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"w\\*.txt b.txt", 1,
          "Comparing files W\\x.txt and B.TXT\r\n***** W\\x.txt\r\nx\r\n***** B.TXT\r\nalpha\r\nBETA\r\n"
          "gamma\r\n*****\r\n\r\nComparing files W\\y.txt and B.TXT\r\n***** W\\y.txt\r\ny\r\n"
          "***** B.TXT\r\nalpha\r\nBETA\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"w\\sub a.txt", 2, "", "FC: cannot open W\\SUB - No such file or folder\r\n\r\n" },
        { L"w\\* a.txt", 1,
          "Comparing files W\\x.txt and A.TXT\r\n***** W\\x.txt\r\nx\r\n***** A.TXT\r\nalpha\r\nbeta\r\n"
          "gamma\r\n*****\r\n\r\nComparing files W\\y.txt and A.TXT\r\n***** W\\y.txt\r\ny\r\n"
          "***** A.TXT\r\nalpha\r\nbeta\r\ngamma\r\n*****\r\n\r\nComparing files W\\z.log and A.TXT\r\n"
          "***** W\\z.log\r\nz\r\n***** A.TXT\r\nalpha\r\nbeta\r\ngamma\r\n*****\r\n\r\n",
          "" },
        { L"*.bin b1.bin", 1,
          "Comparing files b1.bin and B1.BIN\r\nFC: no differences encountered\r\n\r\n"
          "Comparing files b2.bin and B1.BIN\r\n00000002: 44 43\r\nComparing files b3.bin and B1.BIN\r\n"
          "FC: b3.bin longer than B1.BIN\r\n\r\n\r\nComparing files b4.bin and B1.BIN\r\n"
          "FC: B1.BIN longer than b4.bin\r\n\r\n\r\nComparing files b5.bin and B1.BIN\r\n"
          "00000000: 58 41\r\n00000002: 59 43\r\n",
          "" },
        { L"w\\*.txt w6\\*.txt", 3,
          "Comparing files W\\x.txt and W6\\x.TXT\r\n***** W\\x.txt\r\nx\r\n***** W6\\x.TXT\r\nX\r\n"
          "*****\r\n\r\nComparing files W\\y.txt and W6\\y.TXT\r\n",
          "FC: cannot open W6\\y.TXT - No such file or folder\r\n\r\n" },
        { L"w6\\*.txt w\\*.txt", 1,
          "Comparing files W6\\x.txt and W\\x.TXT\r\n***** W6\\x.txt\r\nX\r\n***** W\\x.TXT\r\nx\r\n"
          "*****\r\n\r\n",
          "" },
        { L"off.txt a.txt", 4,
          "Comparing files off.txt and A.TXT\r\n",
          "Files with offline attribute were skipped.\r\nUse /OFFLINE for not skipping such files.\r\n" },
        { L"a.txt off.txt", 4,
          "Comparing files a.txt and OFF.TXT\r\n",
          "Files with offline attribute were skipped.\r\nUse /OFFLINE for not skipping such files.\r\n" },
        { L"/OFF off.txt a.txt", 0, "Comparing files off.txt and A.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
        { L"/OFFLINE a.txt off.txt", 0,
          "Comparing files a.txt and OFF.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"o*.txt a.txt", 4,
          "Comparing files off.txt and A.TXT\r\n",
          "Files with offline attribute were skipped.\r\nUse /OFFLINE for not skipping such files.\r\n" },
        { L"/OFF o*.txt a.txt", 0, "Comparing files off.txt and A.TXT\r\nFC: no differences encountered\r\n\r\n", "" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestOpenFailures(VOID)
{
    static const FC_TEST Tests[] =
    {
        { L"lk.txt a.txt", 2,
          "Comparing files lk.txt and A.TXT\r\n",
          "FC: cannot open lk.txt - No such file or folder\r\n\r\n" },
        { L"a.txt lk.txt", 2,
          "Comparing files a.txt and LK.TXT\r\n",
          "FC: cannot open LK.TXT - No such file or folder\r\n\r\n" },
        { L"/B lk.txt a.txt", 2,
          "Comparing files lk.txt and A.TXT\r\n",
          "FC: cannot open lk.txt - No such file or folder\r\n\r\n" },
    };
    HANDLE Lock;

    Lock = CreateFileW(L"lk.txt", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Lock != INVALID_HANDLE_VALUE, "cannot lock lk.txt: %lu\n", GetLastError());
    if (Lock == INVALID_HANDLE_VALUE)
        return;
    RunCases(Tests, ARRAYSIZE(Tests));
    ok(CloseHandle(Lock), "cannot unlock lk.txt: %lu\n", GetLastError());
}

static VOID
TestCodePages(VOID)
{
    static const FC_TEST Tests[] =
    {
        { L"\x00e9.txt a.txt", 1,
          "Comparing files \351.txt and A.TXT\r\n***** \351.txt\r\n***** A.TXT\r\nbeta\r\ngamma\r\n"
          "*****\r\n\r\n",
          "" },
        { L"a.txt \x00e9.txt", 1,
          "Comparing files a.txt and \311.TXT\r\n***** a.txt\r\nbeta\r\ngamma\r\n***** \311.TXT\r\n"
          "*****\r\n\r\n",
          "" },
        { L"hi82.txt hie9.txt", 1,
          "Comparing files hi82.txt and HIE9.TXT\r\n***** hi82.txt\r\ncaf\351\r\n***** HIE9.TXT\r\n"
          "cafT\r\n*****\r\n\r\n",
          "" },
        { L"/C hi82.txt hi90.txt", 0,
          "Comparing files hi82.txt and HI90.TXT\r\nFC: no differences encountered\r\n\r\n",
          "" },
        { L"/U ue.txt ut.txt", 1,
          "Comparing files ue.txt and UT.TXT\r\n***** ue.txt\r\ncaf\351\r\n***** UT.TXT\r\ncafT\r\n"
          "*****\r\n\r\n",
          "" },
        { L"/B hi82.txt hie9.txt", 1, "Comparing files hi82.txt and HIE9.TXT\r\n00000003: 82 E9\r\n", "" },
    };
    static const FC_FILE Files[] =
    {
        { L"\x00e9.txt", "alpha\r\n" }, { L"hi82.txt", "caf\x82\r\n" }, { L"hie9.txt", "caf\xe9\r\n" },
        { L"hi90.txt", "caf\x90\r\n" },
    };
    static const BYTE UnicodeE[] = { 0xFF, 0xFE, 'c', 0, 'a', 0, 'f', 0, 0xE9, 0, '\r', 0, '\n', 0 };
    static const BYTE UnicodeT[] = { 0xFF, 0xFE, 'c', 0, 'a', 0, 'f', 0, 0x98, 0x03, '\r', 0, '\n', 0 };

    if (GetACP() != 1252 || GetOEMCP() != 437)
    {
        skip("These bytes are for ANSI code page 1252 and OEM code page 437, not %u and %u\n", GetACP(), GetOEMCP());
        return;
    }
    if (!MakeFiles(Files, ARRAYSIZE(Files)) ||
        !MakeData(L"ue.txt", UnicodeE, sizeof(UnicodeE)) ||
        !MakeData(L"ut.txt", UnicodeT, sizeof(UnicodeT)))
        return;
    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestHelp(VOID)
{
    static const PCWSTR Arguments[] = { L"/?", L"/? a.txt a2.txt", L"a.txt a2.txt /?", L"/X /?", L"/? /? a.txt c.txt", L"/B /L /? a.txt c.txt" };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Arguments); ++Index)
    {
        DWORD Result = 0;
        BOOL Ended = RunToolBounded(L"fc", Arguments[Index], NULL, FALSE, &Result);

        ok(Ended, "help %lu: fc %ls did not end\n", Index, Arguments[Index]);
        ok(Result == (DWORD)-1, "help %lu: fc %ls returned %lu\n", Index, Arguments[Index], Result);
        ok(!Errors[0], "help %lu: fc %ls reported '%s'\n", Index, Arguments[Index], Visible(1, Errors));
        if (IsEnglish())
        {
            ok(strstr(Output, "FC [/A] [/C] [/L] [/LBn] [/N] [/OFF[LINE]] [/T] [/U] [/W] [/nnnn]") != NULL,
               "help %lu: fc %ls wrote '%s'\n", Index, Arguments[Index], Visible(0, Output));
            ok(strstr(Output, "FC /B [drive1:][path1]filename1 [drive2:][path2]filename2") != NULL,
               "help %lu: fc %ls wrote no binary synopsis\n", Index, Arguments[Index]);
            ok(OutputLength >= 2 && !strcmp(Output + OutputLength - 2, "\r\n"),
               "help %lu: fc %ls did not end its help with a line break\n", Index, Arguments[Index]);
        }
    }
}

static VOID
TestClosedOutput(VOID)
{
    static const CLOSED_OUTPUT_TEST Tests[] =
    {
        { L"a.txt a2.txt", 0, "" },
        { L"a.txt c.txt", 1, "" },
        { L"x.exe y.exe", 1, "" },
        { L"missing.txt a.txt", 2, "FC: cannot open MISSING.TXT - No such file or folder\r\n\r\n" },
        { L"a.txt missing.txt", 2, "FC: cannot open MISSING.TXT - No such file or folder\r\n\r\n" },
        { L"/?", (DWORD)-1, "" },
    };

    CheckClosedOutput(L"fc", Tests, ARRAYSIZE(Tests));
}

START_TEST(fc)
{
    WCHAR Current[MAX_PATH] = L"";
    DWORD Length;
    BOOL Entered;

    if (!CreateTestFolder(Folder))
        return;
    EnterTestFolder(Folder);
    Length = GetCurrentDirectoryW(ARRAYSIZE(Current), Current);
    Entered = Length && Length < ARRAYSIZE(Current) && !_wcsicmp(Current, Folder);
    ok(Entered, "The current folder is '%ls', not '%ls'\n", Current, Folder);
    if (Entered && MakeFixtures())
    {
        TestCommandLine();
        TestText();
        TestBinaryAndUnicode();
        TestSets();
        TestOpenFailures();
        TestCodePages();
        TestHelp();
        TestClosedOutput();
        MarkOffline(L"w4\\o.txt", FALSE);
        MarkOffline(L"off.txt", FALSE);
    }
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}

START_TEST(fc_text_boundaries)
{
#define HEADER "Comparing files A.TXT and B.TXT\r\n"
#define SAME HEADER "FC: no differences encountered\r\n\r\n"
#define PAIR(Options, Left, Right, Result, Output) \
    { L##Options L" A.TXT B.TXT", Left, sizeof(Left) - sizeof((Left)[0]), \
      Right, sizeof(Right) - sizeof((Right)[0]), Result, Output }
    static const struct
    {
        PCWSTR Arguments;
        const VOID *Left;
        DWORD LeftSize;
        const VOID *Right;
        DWORD RightSize;
        DWORD Result;
        PCSTR Output;
    } Tests[] =
    {
        PAIR("/U", L"\xfeff" L"a\r\n", L"a\r\n", 0, SAME),
        PAIR("/U", L"\xfeff", L"", 1,
             HEADER "***** A.TXT\r\n\r\n***** B.TXT\r\n*****\r\n\r\n"),
        PAIR("/U", L"", L"\xfeff", 1,
             HEADER "***** A.TXT\r\n***** B.TXT\r\n\r\n*****\r\n\r\n"),
        PAIR("/U", L"\xfeff", L"\r\n", 0, SAME),
        PAIR("/U /N", "\x61", "", 1,
             HEADER "***** A.TXT\r\n    1:  \r\n***** B.TXT\r\n*****\r\n\r\n"),
        PAIR("/U /N", "\xff\xfe\x61", "\n\0", 0, SAME),
        PAIR("/U /N", "\xff\xfe\x61", L"\xfeff", 0, SAME),
        PAIR("/U", L"\xfeff\xfeff" L"a", L"\xfeff" L"a", 1, NULL),
        PAIR("/U", L"\r\n\xfeff" L"a", L"\r\na", 1, NULL),
        PAIR("/L", "\xef\xbb\xbf" "a", "a", 1, NULL),
        PAIR("/U /W", L"\x00a0" L"a\x2003\r\n", L"a\r\n", 0, SAME),
        PAIR("/U /W", L"\x202f" L"a\x3000\n", L"a\n", 0, SAME),
        PAIR("/U /W", L"\x180e" L"a\x2028\n", L"a\n", 0, SAME),
        PAIR("/U /W", L"\x0085" L"a\n", L"a\n", 1, NULL),
        PAIR("/U /W", L"a\x200b" L"b\n", L"ab\n", 1, NULL),
        PAIR("/U /W /T", L"a\x2003\x2003" L"b\n", L"a\x2003" L"b\n", 0, SAME),
        PAIR("/U /W /T", L"a \x00a0 b\n", L"a b\n", 0, SAME),
        PAIR("/U /W /T", L"a \x00a0" L"b\n", L"a b\n", 1, NULL),
        PAIR("/W", "\v a\f\n", "a\n", 0, SAME),
        PAIR("/W", "a \v b\n", "a b\n", 0, SAME),
        PAIR("/W /T", "a \tb\n", "a b\n", 1,
             HEADER "***** A.TXT\r\na \tb\r\n***** B.TXT\r\na b\r\n*****\r\n\r\n"),
        PAIR("/W", " \t", "", 0, SAME),
        PAIR("/W", "\r\n\n", "", 0, SAME),
        PAIR("/W", "a\n\n", "a\n", 0, SAME),
        PAIR("/W", "\na\n", "a\n", 0, SAME),
        PAIR("/W", "a\n\nb\n", "a\nb\n", 0, SAME),
        PAIR("/W /N /T", "a\n\nb\nc\n", "a\nbb\nc\n", 1,
             HEADER "***** A.TXT\r\n    1:  a\r\n    3:  b\r\n    4:  c\r\n"
                    "***** B.TXT\r\n    1:  a\r\n    2:  bb\r\n    3:  c\r\n*****\r\n\r\n"),
        PAIR("/W /N /T", " \talpha\v \n", " \tbeta\v \n", 1,
             HEADER "***** A.TXT\r\n    1:   \talpha\v \r\n"
                    "***** B.TXT\r\n    1:   \tbeta\v \r\n*****\r\n\r\n"),
        PAIR("/U /W", L"\x3000\r\na\n\x2009", L"a\n", 0, SAME),
        PAIR("/L", "a\n\n", "a\n", 1, NULL),
        PAIR("/W /N /LB1", "\na\n", "a\n", 1,
             HEADER "Resync Failed.  Files are too different.\r\n"
                    "***** A.TXT\r\n    2:  a\r\n***** B.TXT\r\n    1:  a\r\n*****\r\n\r\n"),
        PAIR("/W /N /LB1", "\n\n\na\n", "b\n", 1,
             HEADER "Resync Failed.  Files are too different.\r\n"
                    "***** A.TXT\r\n***** B.TXT\r\n    1:  b\r\n*****\r\n\r\n"),
        PAIR("/W /N /LB1", "\na\n", "\nb\n", 0, SAME),
        PAIR("/W /N /LB2", "\na\n", "a\n", 0, SAME),
        PAIR("/W /N /LB2", "a\n\nb\n", "a\nb\n", 1,
             HEADER "***** A.TXT\r\n    3:  b\r\n***** B.TXT\r\n    2:  b\r\n*****\r\n\r\n"),
        PAIR("/W /N /LB3", "a\n\nb\n", "a\nb\n", 0, SAME),
    };
#undef PAIR
#undef SAME
#undef HEADER
    WCHAR Current[MAX_PATH] = L"";
    DWORD Length, Index;
    BOOL Entered;

    if (!CreateTestFolder(Folder))
        return;
    EnterTestFolder(Folder);
    Length = GetCurrentDirectoryW(ARRAYSIZE(Current), Current);
    Entered = Length && Length < ARRAYSIZE(Current) && !_wcsicmp(Current, Folder);
    ok(Entered, "The current folder is '%ls', not '%ls'\n", Current, Folder);
    for (Index = 0; Entered && Index < ARRAYSIZE(Tests); ++Index)
    {
        DWORD Result = 0;
        BOOL Ended;

        if (!MakeData(L"A.TXT", Tests[Index].Left, Tests[Index].LeftSize) ||
            !MakeData(L"B.TXT", Tests[Index].Right, Tests[Index].RightSize))
        {
            break;
        }
        Ended = RunToolBounded(L"fc", Tests[Index].Arguments, NULL, FALSE, &Result);
        ok(Ended, "%lu: fc %ls did not end\n", Index, Tests[Index].Arguments);
        ok(Result == Tests[Index].Result, "%lu: fc %ls returned %lu, expected %lu\n",
           Index, Tests[Index].Arguments, Result, Tests[Index].Result);
        ok(!Errors[0], "%lu: fc %ls reported '%s'\n", Index, Tests[Index].Arguments, Visible(1, Errors));
        if (IsEnglish() && Tests[Index].Output)
        {
            ok(!strcmp(Output, Tests[Index].Output), "%lu: fc %ls wrote '%s'\n",
               Index, Tests[Index].Arguments, Visible(0, Output));
        }
    }
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
