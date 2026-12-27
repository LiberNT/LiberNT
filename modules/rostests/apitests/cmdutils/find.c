/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output and exit codes of the find command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

typedef struct _FIND_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} FIND_TEST;

typedef struct _FIND_FILE
{
    PCWSTR Name;
    PCSTR Text;
} FIND_FILE;

static const BYTE Utf16[] = { 0xFF, 0xFE, 'a', 0, 'l', 0, 'p', 0, 'h', 0, 'a', 0, '\r', 0, '\n', 0,
                              'b', 0, 'e', 0, 't', 0, 'a', 0, '\r', 0, '\n', 0 };
static const BYTE Utf16NoBom[] = { 'a', 0, 'l', 0, 'p', 0, 'h', 0, 'a', 0, '\r', 0, '\n', 0 };
static const BYTE Utf16Be[] = { 0xFE, 0xFF, 0, 'a', 0, 'l', 0, 'p', 0, 'h', 0, 'a', 0, '\r', 0, '\n' };
static const BYTE Nul2[] = { 'a', 0, 0, 'b', '\r', '\n', 'c', 0 };
static const BYTE Utf16Signature[] = { 0xFF, 0xFE, 'A', 'B', 'C', 'D' };
static const BYTE Utf16Ascii[] = { 'a', 0, 'b', 0 };
static WCHAR Folder[MAX_PATH];
static CHAR Shown[2][8192];
static CHAR Typed[512];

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
MakeFiles(const FIND_FILE *Files, ULONG Count)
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

static BOOL
MarkOffline(PCWSTR Name, BOOL Offline)
{
    BOOL Done = SetFileAttributesW(Name, Offline ? FILE_ATTRIBUTE_OFFLINE : FILE_ATTRIBUTE_NORMAL);

    ok(Done, "cannot change the attributes of %ls: %lu\n", Name, GetLastError());
    return Done;
}

static VOID
RunCases(const FIND_TEST *Tests, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const FIND_TEST *Test = &Tests[Index];
        DWORD Result;
        BOOL Ended;

        Ended = RunToolBounded(L"find", Test->Arguments, Test->Input, FALSE, &Result);
        ok(Ended, "%lu: find %s did not end\n", Index, VisibleArguments(Test->Arguments));
        ok(Result == Test->Result, "%lu: find %s returned %lu\n", Index, VisibleArguments(Test->Arguments), Result);
        if (IsEnglish())
        {
            ok(!strcmp(Output, Test->Output), "%lu: find %s wrote '%s'\n", Index,
               VisibleArguments(Test->Arguments), Visible(0, Output));
            ok(!strcmp(Errors, Test->Errors), "%lu: find %s reported '%s'\n", Index,
               VisibleArguments(Test->Arguments), Visible(1, Errors));
        }
    }
}

static BOOL
MakeFixtures(VOID)
{
    static const FIND_FILE Files[] =
    {
        { L"a.txt", "alpha\r\nbeta\r\nAlpha gamma\r\n" }, { L"b.txt", "beta\r\ndelta\r\n" }, { L"empty.txt", "" },
        { L"nonl.txt", "beta\r\nalpha" }, { L"lf.txt", "alpha\nbeta\nalpha2\n" }, { L"cr.txt", "alpha\rbeta\ralpha\r" },
        { L"crcr.txt", "x\r\r\nalpha\r\n" }, { L"ctrlz.txt", "alpha\r\n\x1a" "alpha after\r\n" },
        { L"u8bom.txt", "\xef\xbb\xbf" "alpha\r\n" }, { L"quote.txt", "say \"hi\"\r\nsay hi\r\n" },
        { L"sp ace.txt", "alpha\r\n" }, { L"tab.txt", "a\tb\r\nab\r\n" }, { L"off.txt", "alpha\r\n" },
        { L"w", NULL }, { L"w\\x.txt", "alpha\r\n" }, { L"w\\y.txt", "beta\r\n" }, { L"w\\z.log", "alpha\r\n" },
        { L"w\\sub", NULL }, { L"w\\sub\\s.txt", "alpha\r\n" }, { L"blank.txt", "\r\n\r\nalpha\r\n\r\n" },
        { L"up.txt", "ALPHA\r\nAlPhA\r\nbeta\r\n" },
        { L"q2.txt", "say \"hi\"\"\r\n\"say \"hi\"\"\r\nhi\"\"\r\n\"\"\r\n\"\r\nsay \r\nhi\r\nx\r\na\"b\r\n" },
        { L"e1.txt", "\r\n" }, { L"e2.txt", "a\r\n\r\n" }, { L"e3.txt", "a\r\n\r\n\r\n" }, { L"e4.txt", "a\n\n" },
        { L"e5.txt", "a\r\n " }, { L"e6.txt", "a\r\n\r" }, { L"e7.txt", "\r\n\r\nb" },
        { L"q3.txt", "say \r\nhi\r\nsay hi\r\nsay \"hi\"\r\nx\r\nab\r\ncd\r\nabcd\r\nab\"cd\r\n\"\r\n\"ab\"\r\n" },
    };
    static const BYTE Nul[] = { 'a', 'l', 0, 'p', 'h', 'a', '\r', '\n', 'a', 'l', 'p', 'h', 'a', '\r', '\n' };
    static const BYTE Nul3[] = { 'a', '\r', 0, 'b', '\r', '\r', '\n', 0 };
    static const BYTE Utf16Lf[] = { 0xFF, 0xFE, 'a', 0, '\n', 0, 0, 0, 'b', 0, '\r', 0, '\n', 0, '\r', 0, '\n', 0 };
    static BYTE Long[5000 + 7];
    memset(Long, 'x', sizeof(Long));
    memcpy(Long + 4094, "alpha", 5);
    Long[sizeof(Long) - 2] = '\r';
    Long[sizeof(Long) - 1] = '\n';
    if (!MakeFiles(Files, ARRAYSIZE(Files)) ||
        !MakeData(L"nul.bin", Nul, sizeof(Nul)) ||
        !MakeData(L"u16.txt", Utf16, sizeof(Utf16)) ||
        !MakeData(L"long.txt", Long, sizeof(Long)) ||
        !MakeData(L"nul2.bin", Nul2, sizeof(Nul2)) ||
        !MakeData(L"nul3.bin", Nul3, sizeof(Nul3)) ||
        !MakeData(L"u16n.txt", Utf16NoBom, sizeof(Utf16NoBom)) ||
        !MakeData(L"u16be.txt", Utf16Be, sizeof(Utf16Be)) ||
        !MakeData(L"u16lf.txt", Utf16Lf, sizeof(Utf16Lf)) ||
        !MakeData(L"u16sig.txt", Utf16Signature, sizeof(Utf16Signature)) ||
        !MakeData(L"u16asc.txt", Utf16Ascii, sizeof(Utf16Ascii)))
        return FALSE;
    return MarkOffline(L"off.txt", TRUE);
}

static VOID
TestFiles(VOID)
{
    static const FIND_TEST Tests[] =
    {
        { L"\"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" a.txt b.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n\r\n---------- B.TXT\r\n", "" },
        { L"\"zzz\" a.txt b.txt", NULL, 1, "\r\n---------- A.TXT\r\n\r\n---------- B.TXT\r\n", "" },
        { L"/C \"alpha\" a.txt b.txt", NULL, 0, "\r\n---------- A.TXT: 1\r\n\r\n---------- B.TXT: 0\r\n", "" },
        { L"/C \"zzz\" a.txt", NULL, 1, "\r\n---------- A.TXT: 0\r\n", "" },
        { L"/N \"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT\r\n[1]alpha\r\n", "" },
        { L"/V \"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT\r\nbeta\r\nAlpha gamma\r\n", "" },
        { L"/I \"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\nAlpha gamma\r\n", "" },
        { L"/V /N \"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT\r\n[2]beta\r\n[3]Alpha gamma\r\n", "" },
        { L"/V /C /N /I \"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT: 1\r\n", "" },
        { L"/c /n \"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT: 1\r\n", "" },
        { L"/i /v \"ALPHA\" up.txt", NULL, 0, "\r\n---------- UP.TXT\r\nbeta\r\n", "" },
        { L"\"alpha gamma\" a.txt", NULL, 1, "\r\n---------- A.TXT\r\n", "" },
        { L"\"alpha\" w\\*.txt", NULL, 0, "\r\n---------- W\\X.TXT\r\nalpha\r\n\r\n---------- W\\Y.TXT\r\n", "" },
        { L"\"alpha\" w\\*", NULL, 0,
          "\r\n---------- W\\X.TXT\r\nalpha\r\n\r\n---------- W\\Y.TXT\r\n\r\n---------- W\\Z.LOG\r\n"
          "alpha\r\n",
          "Access denied - W\\SUB\r\n" },
        { L"\"alpha\" w\\*.zz", NULL, 2, "", "File not found - w\\*.zz\r\n" },
        { L"\"alpha\" w", NULL, 1, "", "Access denied - W\r\n" },
        { L"\"alpha\" w\\sub", NULL, 1, "", "Access denied - W\\SUB\r\n" },
        { L"\"alpha\" missing.txt", NULL, 1, "", "File not found - MISSING.TXT\r\n" },
        { L"\"alpha\" missing.txt a.txt", NULL, 0,
          "\r\n---------- A.TXT\r\nalpha\r\n",
          "File not found - MISSING.TXT\r\n" },
        { L"\"alpha\" a.txt missing.txt", NULL, 0,
          "\r\n---------- A.TXT\r\nalpha\r\n",
          "File not found - MISSING.TXT\r\n" },
        { L"\"alpha\" nodir\\a.txt", NULL, 1, "", "File not found - NODIR\\A.TXT\r\n" },
        { L"\"alpha\" W\\X.txt", NULL, 0, "\r\n---------- W\\X.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" .\\a.txt", NULL, 0, "\r\n---------- .\\A.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" A.TXT a.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n\r\n---------- A.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" \"sp ace.txt\"", NULL, 0, "\r\n---------- SP ACE.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" off.txt", NULL, 1,
          "",
          "Files with offline attribute were skipped.\r\nUse /OFFLINE for not skipping such files.\r\n" },
        { L"\"alpha\" off.txt a.txt", NULL, 0,
          "\r\n---------- A.TXT\r\nalpha\r\n",
          "Files with offline attribute were skipped.\r\nUse /OFFLINE for not skipping such files.\r\n" },
        { L"/OFF \"alpha\" off.txt", NULL, 0, "\r\n---------- OFF.TXT\r\nalpha\r\n", "" },
        { L"/offline \"alpha\" off.txt", NULL, 0, "\r\n---------- OFF.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" o*.txt", NULL, 1,
          "",
          "Files with offline attribute were skipped.\r\nUse /OFFLINE for not skipping such files.\r\n" },
        { L"\"alpha\" empty.txt", NULL, 1, "\r\n---------- EMPTY.TXT\r\n", "" },
        { L"/C \"alpha\" empty.txt", NULL, 1, "\r\n---------- EMPTY.TXT: 0\r\n", "" },
        { L"/V \"alpha\" empty.txt", NULL, 1, "\r\n---------- EMPTY.TXT\r\n", "" },
        { L"\"alpha\" a.txt w\\*.zz", NULL, 2, "", "File not found - w\\*.zz\r\n" },
        { L"\"alpha\" w\\*.zz a.txt", NULL, 2, "", "File not found - w\\*.zz\r\n" },
        { L"\"alpha\" missing*.txt", NULL, 2, "", "File not found - missing*.txt\r\n" },
        { L"\"alpha\" nodir\\*.txt", NULL, 1, "", "" },
        { L"\"alpha\" w\\", NULL, 1, "", "Access denied - W\\\r\n" },
        { L"\"alpha\" \"a.txt\"", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" \"w\\*.txt\"", NULL, 0, "\r\n---------- W\\X.TXT\r\nalpha\r\n\r\n---------- W\\Y.TXT\r\n", "" },
        { L"\"alpha\" nul", NULL, 1, "", "File not found - NUL\r\n" },
        { L"\"alpha\" a.txt/c", NULL, 1, "", "File not found - A.TXT/C\r\n" },
        { L"\"alpha\"\ta.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" a.txt,b.txt", NULL, 1, "", "File not found - A.TXT,B.TXT\r\n" },
        { L"\"alpha\" a.txt;b.txt", NULL, 1, "", "File not found - A.TXT;B.TXT\r\n" },
        { L"\"alpha\" a.txt b.txt a.txt", NULL, 0,
          "\r\n---------- A.TXT\r\nalpha\r\n\r\n---------- B.TXT\r\n\r\n---------- A.TXT\r\nalpha\r\n",
          "" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestSwitches(VOID)
{
    static const FIND_TEST Tests[] =
    {
        { L"", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/C", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/C /V", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"alpha a.txt", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"a.txt \"alpha\"", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n", "" },
        { L"/X \"alpha\" a.txt", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/VC \"alpha\" a.txt", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/OFFL \"alpha\" a.txt", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/OFFLINEX \"alpha\" a.txt", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/ \"alpha\" a.txt", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"-v \"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n", "File not found - -V\r\n" },
        { L"\"alpha\" /C a.txt", NULL, 0, "\r\n---------- A.TXT: 1\r\n", "" },
        { L"\"alpha\" a.txt /C", NULL, 0, "\r\n---------- A.TXT: 1\r\n", "" },
        { L"\"alpha\" a.txt /X", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/C /C \"alpha\" a.txt", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/c\"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT: 1\r\n", "" },
        { L"\"alpha\"a.txt", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"\"alpha\" \"beta\" a.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n", "File not found - BETA\r\n" },
        { L"\"alpha", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"\"alpha a.txt", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"\"say \"\"hi\"\"\" quote.txt", NULL, 0, "\r\n---------- QUOTE.TXT\r\nsay \"hi\"\r\n", "" },
        { L"\"say \"hi\"\" quote.txt", NULL, 1, "\r\n---------- QUOTE.TXT\r\n", "File not found - SAY HI\r\n" },
        { L"\"\" a.txt", NULL, 1, "\r\n---------- A.TXT\r\n", "" },
        { L"/V \"\" a.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\nbeta\r\nAlpha gamma\r\n", "" },
        { L"/C /V \"\" a.txt", NULL, 0, "\r\n---------- A.TXT: 3\r\n", "" },
        { L"/X /?", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/? /X", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/?x", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/c/n \"alpha\" a.txt", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/N \"say \"hi\"\" q2.txt", NULL, 1, "\r\n---------- Q2.TXT\r\n", "File not found - SAY HI\r\n" },
        { L"/N \"\"\"\" q2.txt", NULL, 0,
          "\r\n---------- Q2.TXT\r\n[1]say \"hi\"\"\r\n[2]\"say \"hi\"\"\r\n[3]hi\"\"\r\n[4]\"\"\r\n"
          "[5]\"\r\n[9]a\"b\r\n",
          "" },
        { L"/N \"a\"\"b\" q2.txt", NULL, 0, "\r\n---------- Q2.TXT\r\n[9]a\"b\r\n", "" },
        { L"/N \"hi\"\"\" q2.txt", NULL, 0,
          "\r\n---------- Q2.TXT\r\n[1]say \"hi\"\"\r\n[2]\"say \"hi\"\"\r\n[3]hi\"\"\r\n",
          "" },
        { L"/N \"\"hi\"\" q2.txt", NULL, 1, "\r\n---------- Q2.TXT\r\n", "File not found - HI\r\n" },
        { L"/N \"hi\" q2.txt", NULL, 0,
          "\r\n---------- Q2.TXT\r\n[1]say \"hi\"\"\r\n[2]\"say \"hi\"\"\r\n[3]hi\"\"\r\n[7]hi\r\n",
          "" },
        { L"/N \"say \\\"hi\\\"\" q2.txt", NULL, 1, "\r\n---------- Q2.TXT\r\n", "File not found - SAY \\HI\\\r\n" },
        { L"/N \"say \" q2.txt", NULL, 0,
          "\r\n---------- Q2.TXT\r\n[1]say \"hi\"\"\r\n[2]\"say \"hi\"\"\r\n[6]say \r\n",
          "" },
        { L"/N \"a\"\" q2.txt", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/N q2.txt \"hi\" \"x\"", NULL, 0,
          "\r\n---------- Q2.TXT\r\n[1]say \"hi\"\"\r\n[2]\"say \"hi\"\"\r\n[3]hi\"\"\r\n[7]hi\r\n",
          "File not found - X\r\n" },
        { L"/N \"say \"hi\"\" q3.txt", NULL, 1, "\r\n---------- Q3.TXT\r\n", "File not found - SAY HI\r\n" },
        { L"/N \"ab\"cd q3.txt", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/N \"ab\"cd\"\" q3.txt", NULL, 1, "\r\n---------- Q3.TXT\r\n", "File not found - ABCD\r\n" },
        { L"/N \"ab\"\"cd\" q3.txt", NULL, 0, "\r\n---------- Q3.TXT\r\n[9]ab\"cd\r\n", "" },
        { L"/N ab\"\" q3.txt", NULL, 1, "\r\n---------- Q3.TXT\r\n", "File not found - AB\r\n" },
        { L"/N \"\"ab q3.txt", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/N \"ab\" \"\" q3.txt", NULL, 0,
          "\r\n---------- Q3.TXT\r\n[6]ab\r\n[8]abcd\r\n[9]ab\"cd\r\n[11]\"ab\"\r\n",
          "File not found - \r\n" },
        { L"/N \"a\"b\"c\" q3.txt", NULL, 0,
          "\r\n---------- Q3.TXT\r\n[7]cd\r\n[8]abcd\r\n[9]ab\"cd\r\n",
          "File not found - AB\r\n" },
        { L"/N x\"ab\" q3.txt", NULL, 0,
          "\r\n---------- Q3.TXT\r\n[6]ab\r\n[8]abcd\r\n[9]ab\"cd\r\n[11]\"ab\"\r\n",
          "File not found - X\r\n" },
        { L"/N \"ab\" \"cd\" q3.txt", NULL, 0,
          "\r\n---------- Q3.TXT\r\n[6]ab\r\n[8]abcd\r\n[9]ab\"cd\r\n[11]\"ab\"\r\n",
          "File not found - CD\r\n" },
        { L"/N \"ab\"\" q3.txt", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/N \"\"\"ab\"\"\" q3.txt", NULL, 0, "\r\n---------- Q3.TXT\r\n[11]\"ab\"\r\n", "" },
        { L"/N \"say \"hi q3.txt", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/N \"ab\"\"\" q3.txt", NULL, 0, "\r\n---------- Q3.TXT\r\n[9]ab\"cd\r\n[11]\"ab\"\r\n", "" },
        { L"/N \"ab\"x\"cd\" q3.txt", NULL, 0,
          "\r\n---------- Q3.TXT\r\n[7]cd\r\n[8]abcd\r\n[9]ab\"cd\r\n",
          "File not found - ABX\r\n" },
        { L"/N \"\"\"\"\"\" q3.txt", NULL, 1, "\r\n---------- Q3.TXT\r\n", "" },
        { L"/N x\"\" q3.txt", NULL, 1, "\r\n---------- Q3.TXT\r\n", "File not found - X\r\n" },
        { L"/N q3.txt \"ab\"cd", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/N q3.txt x\"ab\"", NULL, 0,
          "\r\n---------- Q3.TXT\r\n[6]ab\r\n[8]abcd\r\n[9]ab\"cd\r\n[11]\"ab\"\r\n",
          "File not found - X\r\n" },
        { L"\"alpha\"/C a.txt", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/OFF /OFFLINE \"alpha\" a.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n", "" },
        { L"/v /V \"alpha\" a.txt", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/? /?", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"/? \"alpha", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/X alpha", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"alpha /X", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"\"alpha /X", NULL, 2, "", "FIND: Parameter format not correct\r\n" },
        { L"/? w\\*.zz", NULL, 2, "", "File not found - w\\*.zz\r\n" },
        { L"\"alpha\" w\\*.zz /X", NULL, 2, "", "FIND: Invalid switch\r\n" },
        { L"alpha w\\*.zz", NULL, 2, "", "File not found - w\\*.zz\r\n" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestInput(VOID)
{
    static const FIND_TEST Tests[] =
    {
        { L"\"alpha\"", "alpha\r\nbeta\r\n", 0, "alpha\r\n", "" },
        { L"\"zzz\"", "alpha\r\nbeta\r\n", 1, "", "" },
        { L"/C \"alpha\"", "alpha\r\nbeta\r\nalpha\r\n", 0, "2\r\n", "" },
        { L"/N \"alpha\"", "beta\r\nalpha\r\n", 0, "[2]alpha\r\n", "" },
        { L"/C /V \"\"", "a\r\nb\r\nc", 0, "3\r\n", "" },
        { L"/V \"beta\"", "alpha\nbeta\ngamma", 0, "alpha\r\ngamma\r\n", "" },
        { L"\"alpha\"", "", 1, "", "" },
        { L"/C \"alpha\"", "", 1, "0\r\n", "" },
        { L"\"alpha\"", "alpha\x1a" "alpha\r\n", 0, "alpha\032alpha\r\n", "" },
        { L"/N \"a\"", "a\r\r\na\rb\r\n", 0, "[1]a\r\r\n[2]a\rb\r\n", "" },
        { L"/N /V \"zzz\"", "a\r\n\r\n", 0, "[1]a\r\n", "" },
        { L"/N /V \"zzz\"", "\r\n", 1, "", "" },
        { L"/N /V \"zzz\"", "a\n\nb", 0, "[1]a\r\n[2]\r\n[3]b\r\n", "" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestFormats(VOID)
{
    static const FIND_TEST Tests[] =
    {
        { L"\"alpha\" nonl.txt", NULL, 0, "\r\n---------- NONL.TXT\r\nalpha\r\n", "" },
        { L"/N \"a\" lf.txt", NULL, 0, "\r\n---------- LF.TXT\r\n[1]alpha\r\n[2]beta\r\n[3]alpha2\r\n", "" },
        { L"/N \"a\" cr.txt", NULL, 0, "\r\n---------- CR.TXT\r\n[1]alpha\rbeta\ralpha\r\n", "" },
        { L"/N \"a\" crcr.txt", NULL, 0, "\r\n---------- CRCR.TXT\r\n[2]alpha\r\n", "" },
        { L"/N \"alpha\" ctrlz.txt", NULL, 0, "\r\n---------- CTRLZ.TXT\r\n[1]alpha\r\n[2]\032alpha after\r\n", "" },
        { L"/N \"alpha\" u8bom.txt", NULL, 0, "\r\n---------- U8BOM.TXT\r\n[1]\357\273\277alpha\r\n", "" },
        { L"/N \"alpha\" u16.txt", NULL, 0, "\r\n---------- U16.TXT\r\n[1]alpha\r\n", "" },
        { L"/N /V \"zzz\" u16.txt", NULL, 0, "\r\n---------- U16.TXT\r\n[1]alpha\r\n[2]beta\r\n", "" },
        { L"/N \"alpha\" nul.bin", NULL, 0, "\r\n---------- NUL.BIN\r\n[3]alpha\r\n", "" },
        { L"/N \"pha\" nul.bin", NULL, 0, "\r\n---------- NUL.BIN\r\n[2]pha\r\n[3]alpha\r\n", "" },
        { L"/C \"alpha\" long.txt", NULL, 0, "\r\n---------- LONG.TXT: 1\r\n", "" },
        { L"/C \"xxalphaxx\" long.txt", NULL, 0, "\r\n---------- LONG.TXT: 1\r\n", "" },
        { L"/N \"a\tb\" tab.txt", NULL, 0, "\r\n---------- TAB.TXT\r\n[1]a\tb\r\n", "" },
        { L"/N /V \"zzz\" blank.txt", NULL, 0, "\r\n---------- BLANK.TXT\r\n[1]\r\n[2]\r\n[3]alpha\r\n", "" },
        { L"/C /V \"zzz\" blank.txt", NULL, 0, "\r\n---------- BLANK.TXT: 3\r\n", "" },
        { L"/N /V \"zzz\" e1.txt", NULL, 1, "\r\n---------- E1.TXT\r\n", "" },
        { L"/N /V \"zzz\" e2.txt", NULL, 0, "\r\n---------- E2.TXT\r\n[1]a\r\n", "" },
        { L"/N /V \"zzz\" e3.txt", NULL, 0, "\r\n---------- E3.TXT\r\n[1]a\r\n[2]\r\n", "" },
        { L"/N /V \"zzz\" e4.txt", NULL, 0, "\r\n---------- E4.TXT\r\n[1]a\r\n", "" },
        { L"/N /V \"zzz\" e5.txt", NULL, 0, "\r\n---------- E5.TXT\r\n[1]a\r\n[2] \r\n", "" },
        { L"/N /V \"zzz\" e6.txt", NULL, 0, "\r\n---------- E6.TXT\r\n[1]a\r\n", "" },
        { L"/N /V \"zzz\" e7.txt", NULL, 0, "\r\n---------- E7.TXT\r\n[1]\r\n[2]\r\n[3]b\r\n", "" },
        { L"/N /V \"zzz\" nul.bin", NULL, 0, "\r\n---------- NUL.BIN\r\n[1]al\r\n[2]pha\r\n[3]alpha\r\n", "" },
        { L"/N /V \"zzz\" nul2.bin", NULL, 0, "\r\n---------- NUL2.BIN\r\n[1]a\r\n[2]\r\n[3]b\r\n[4]c\r\n", "" },
        { L"/N /V \"zzz\" nul3.bin", NULL, 0, "\r\n---------- NUL3.BIN\r\n[1]a\r\n[2]b\r\r\n", "" },
        { L"/N /V \"zzz\" u16n.txt", NULL, 0, "\r\n---------- U16N.TXT\r\n[1]alpha\r\n", "" },
        { L"/N /V \"zzz\" u16be.txt", NULL, 0,
          "\r\n---------- U16BE.TXT\r\n[1]\376\377\r\n[2]a\r\n[3]l\r\n[4]p\r\n[5]h\r\n[6]a\r\n[7]\r\n",
          "" },
        { L"/N /V \"zzz\" u16lf.txt", NULL, 0, "\r\n---------- U16LF.TXT\r\n[1]a\r\n[2]\r\n[3]b\r\n", "" },
        { L"/N /V \"zzz\" u8bom.txt", NULL, 0, "\r\n---------- U8BOM.TXT\r\n[1]\357\273\277alpha\r\n", "" },
        { L"/N /V \"zzz\" u16sig.txt", NULL, 0, "\r\n---------- U16SIG.TXT\r\n[1]??\r\n", "" },
        { L"/N /V \"zzz\" u16asc.txt", NULL, 0, "\r\n---------- U16ASC.TXT\r\n[1]ab\r\n", "" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestOpenFailures(VOID)
{
    static const FIND_TEST Tests[] =
    {
        { L"\"alpha\" lk1.txt", NULL, 1, "", "File not found - LK1.TXT\r\n" },
        { L"\"alpha\" lk1.txt a.txt", NULL, 0, "\r\n---------- A.TXT\r\nalpha\r\n", "File not found - LK1.TXT\r\n" },
        { L"\"alpha\" lk*.txt", NULL, 0, "\r\n---------- LK2.TXT\r\nalpha\r\n", "File not found - LK1.TXT\r\n" },
    };
    static const FIND_FILE Files[] = { { L"lk1.txt", "alpha\r\n" }, { L"lk2.txt", "alpha\r\n" } };
    HANDLE Lock;

    if (!MakeFiles(Files, ARRAYSIZE(Files)))
        return;
    Lock = CreateFileW(L"lk1.txt", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Lock != INVALID_HANDLE_VALUE, "cannot lock lk1.txt: %lu\n", GetLastError());
    if (Lock == INVALID_HANDLE_VALUE)
        return;
    RunCases(Tests, ARRAYSIZE(Tests));
    ok(CloseHandle(Lock), "cannot unlock lk1.txt: %lu\n", GetLastError());
}

static VOID
TestUnicodeInput(VOID)
{
    static const struct
    {
        const BYTE *Input;
        DWORD Size;
        DWORD Result;
        PCSTR Output;
    } Tests[] =
    {
        { Utf16, sizeof(Utf16), 0, "[1]alpha\r\n[2]beta\r\n" },
        { Utf16NoBom, sizeof(Utf16NoBom), 0, "[1]alpha\r\n" },
        { Utf16Be, sizeof(Utf16Be), 0, "[1]\376\377\r\n[2]a\r\n[3]l\r\n[4]p\r\n[5]h\r\n[6]a\r\n[7]\r\n" },
        { Nul2, sizeof(Nul2), 0, "[1]a\r\n[2]\r\n[3]b\r\n[4]c\r\n" },
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        DWORD Result;

        ok(RunToolBoundedBytes(L"find", L"/N /V \"zzz\"", Tests[Index].Input, Tests[Index].Size, &Result),
           "%lu: find did not end\n", Index);
        ok(Result == Tests[Index].Result, "%lu: find returned %lu\n", Index, Result);
        ok(!Errors[0], "%lu: find reported '%s'\n", Index, Visible(1, Errors));
        if (IsEnglish())
            ok(!strcmp(Output, Tests[Index].Output), "%lu: find wrote '%s'\n", Index, Visible(0, Output));
    }
}

static VOID
TestCodePages(VOID)
{
    static const FIND_TEST Tests[] =
    {
        { L"\"caf\x00e9\" hi.txt", NULL, 1, "\r\n---------- HI.TXT\r\n", "" },
        { L"\"caf\x0398\" hi.txt", NULL, 0, "\r\n---------- HI.TXT\r\ncaf\351\r\n", "" },
        { L"/I \"CAF\x00c9\" hi.txt", NULL, 1, "\r\n---------- HI.TXT\r\n", "" },
        { L"\"caf\x00e9\"", "caf\xe9\r\n", 1, "", "" },
        { L"\"caf\x0398\"", "caf\xe9\r\n", 0, "caf\351\r\n", "" },
        { L"\"alpha\" \x00e9.txt", NULL, 0, "\r\n---------- \311.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" \x0398.txt", NULL, 0, "\r\n---------- T.TXT\r\nalpha\r\n", "" },
        { L"\"alpha\" mis\x00e9.txt", NULL, 1, "", "File not found - MIS\311.TXT\r\n" },
        { L"\"caf\x00e9\" hi82.txt", NULL, 0, "\r\n---------- HI82.TXT\r\ncaf\202\r\n", "" },
        { L"/I \"CAF\x00c9\" hi82.txt", NULL, 0, "\r\n---------- HI82.TXT\r\ncaf\202\r\n", "" },
        { L"/I \"caf\x00e9\" hi90.txt", NULL, 0, "\r\n---------- HI90.TXT\r\nCAF\220\r\n", "" },
        { L"\"caf\x00e9\" u16e.txt", NULL, 0, "\r\n---------- U16E.TXT\r\ncaf\202\r\n", "" },
        { L"\"caf\x0398\" u16t.txt", NULL, 0, "\r\n---------- U16T.TXT\r\ncaf\351\r\n", "" },
        { L"/V \"zzz\" u8bom.txt", NULL, 0, "\r\n---------- U8BOM.TXT\r\n\357\273\277alpha\r\n", "" },
        { L"\"\x20ac\" euro.txt", NULL, 1, "\r\n---------- EURO.TXT\r\n", "" },
        { L"\"\x0398\" hi.txt", NULL, 0, "\r\n---------- HI.TXT\r\ncaf\351\r\n", "" },
        { L"\"caf\x00e9\"", "caf\x82\r\n", 0, "caf\202\r\n", "" },
    };
    static const FIND_FILE Files[] =
    {
        { L"hi.txt", "caf\xe9\r\n" }, { L"\x00e9.txt", "alpha\r\n" }, { L"\x0398.txt", "alpha\r\n" },
        { L"hi82.txt", "caf\x82\r\n" }, { L"hi90.txt", "CAF\x90\r\n" }, { L"euro.txt", "1 \x80 E ? \xee\r\n" },
    };
    static const BYTE Utf16E[] = { 0xFF, 0xFE, 'c', 0, 'a', 0, 'f', 0, 0xE9, 0, '\r', 0, '\n', 0 };
    static const BYTE Utf16T[] = { 0xFF, 0xFE, 'c', 0, 'a', 0, 'f', 0, 0x98, 0x03, '\r', 0, '\n', 0 };

    if (GetACP() != 1252 || GetOEMCP() != 437)
    {
        skip("These bytes are for ANSI code page 1252 and OEM code page 437, not %u and %u\n", GetACP(), GetOEMCP());
        return;
    }
    if (!MakeFiles(Files, ARRAYSIZE(Files)) ||
        !MakeData(L"u16e.txt", Utf16E, sizeof(Utf16E)) ||
        !MakeData(L"u16t.txt", Utf16T, sizeof(Utf16T)))
        return;
    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestHelp(VOID)
{
    static const PCWSTR Arguments[] =
    {
        L"/?", L"\"alpha\" /?", L"/C /?", L"\"alpha\" missing.txt /?", L"/? alpha", L"/? \"a\" \"b\"",
    };
    static const PCSTR Lines[] =
    {
        "\r\n\r\nFIND [/V] [/C] [/N] [/I] [/OFF[LINE]] \"string\" [[drive:][path]filename[ ...]]\r\n\r\n",
        "\r\n  /V         ", "\r\n  /C         ", "\r\n  /N         ", "\r\n  /I         ",
        "\r\n  /OFF[LINE] ", "\r\n  \"string\"   ", "\r\n  [drive:][path]filename\r\n",
    };
    DWORD Result;
    ULONG Index, Line;

    for (Index = 0; Index < ARRAYSIZE(Arguments); ++Index)
    {
        ok(RunToolBounded(L"find", Arguments[Index], NULL, FALSE, &Result), "find %ls did not end\n", Arguments[Index]);
        ok(Result == 0, "find %ls returned %lu\n", Arguments[Index], Result);
        ok(!Errors[0], "find %ls reported '%s'\n", Arguments[Index], Visible(1, Errors));
        if (!IsEnglish())
            continue;
        for (Line = 0; Line < ARRAYSIZE(Lines); ++Line)
            ok(strstr(Output, Lines[Line]) != NULL, "find %ls lacks '%s'\n", Arguments[Index],
               Visible(0, Lines[Line]));
        ok(OutputLength >= 2 && !strcmp(Output + OutputLength - 2, "\r\n"), "find %ls does not end its last line\n",
           Arguments[Index]);
    }
}

static VOID
TestClosedOutput(VOID)
{
    static const CLOSED_OUTPUT_TEST Tests[] =
    {
        { L"\"alpha\" a.txt", 0, "" },
        { L"/C \"alpha\" a.txt", 0, "" },
        { L"\"alpha\" missing.txt", 1, "File not found - MISSING.TXT\r\n" },
        { L"/?", 0, "" },
    };

    CheckClosedOutput(L"find", Tests, ARRAYSIZE(Tests));
}

START_TEST(find)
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
        TestFiles();
        TestSwitches();
        TestInput();
        TestFormats();
        TestOpenFailures();
        TestUnicodeInput();
        TestCodePages();
        TestHelp();
        TestClosedOutput();
        MarkOffline(L"off.txt", FALSE);
    }
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}

START_TEST(find_text_detection)
{
#define HEADER "\r\n---------- A.TXT"
#define ROW(Data, Args, Result, FileOutput, StreamOutput) \
    { Data, sizeof(Data) - 1, L##Args L" A.TXT", L##Args, Result, HEADER FileOutput, StreamOutput }
    static const struct
    {
        PCSTR Data;
        DWORD Size;
        PCWSTR FileArguments;
        PCWSTR StreamArguments;
        DWORD Result;
        PCSTR FileOutput;
        PCSTR StreamOutput;
    } Tests[] =
    {
        ROW("a\r", "/N \"a\"", 1, "\r\n", ""),
        ROW("a\n", "/N \"a\"", 1, "\r\n", ""),
        ROW("ab\r", "/N \"a\"", 0, "\r\n[1]ab\r\n", "[1]ab\r\n"),
        ROW("a\r\n\0", "/N \"a\"", 1, "\r\n", ""),
        ROW("a\r\n\0\0", "/N \"a\"", 0, "\r\n[1]a\r\n", "[1]a\r\n"),
        ROW("a\r\n\0\0", "/V /C \"?\"", 0, ": 2\r\n", "2\r\n"),
        ROW("a\r\0b\r\r\n\0", "/V /N \"?\"", 0, "\r\n[1]a\r\n[2]b\r\r\n", "[1]a\r\n[2]b\r\r\n"),
        ROW("a\0\r\0\n\0b\0\r\0\n\0\0", "/V /C \"?\"", 0, ": 8\r\n", "8\r\n"),
        ROW("a\0\r\0\n\0b\0\r\0\n\0", "/N \"b\"", 0, "\r\n[2]b\r\n", "[2]b\r\n"),
        ROW("\xff\xfe" "a\0x", "/N \"a\"", 0, "\r\n[1]a\r\n", "[1]a\r\n"),
        ROW("\xff\xfe" "a\0\0\0b\0x", "/N \"b\"", 0, "\r\n[2]b\r\n", "[2]b\r\n"),
    };
#undef ROW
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

        if (!MakeData(L"A.TXT", Tests[Index].Data, Tests[Index].Size))
            break;
        ok(RunToolBounded(L"find", Tests[Index].FileArguments, NULL, FALSE, &Result),
           "%lu: find file search did not end\n", Index);
        ok(Result == Tests[Index].Result, "%lu: find file search returned %lu, expected %lu\n",
           Index, Result, Tests[Index].Result);
        ok(!Errors[0], "%lu: find file search reported '%s'\n", Index, Visible(1, Errors));
        if (IsEnglish())
            ok(!strcmp(Output, Tests[Index].FileOutput), "%lu: find file search wrote '%s'\n", Index, Visible(0, Output));

        Result = 0;
        ok(RunToolBoundedBytes(L"find", Tests[Index].StreamArguments, Tests[Index].Data, Tests[Index].Size, &Result),
           "%lu: find stream search did not end\n", Index);
        ok(Result == Tests[Index].Result, "%lu: find stream search returned %lu, expected %lu\n",
           Index, Result, Tests[Index].Result);
        ok(!Errors[0], "%lu: find stream search reported '%s'\n", Index, Visible(1, Errors));
        ok(!strcmp(Output, Tests[Index].StreamOutput), "%lu: find stream search wrote '%s'\n", Index, Visible(0, Output));
    }
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}

START_TEST(find_pipe_input)
{
#define COUNT(Data, Pipe, File) \
    { L"/C /V \"\"", Data, sizeof(Data) - 1, !(Pipe), #Pipe "\r\n", !(File), #File "\r\n" }
#define SEARCH(Data, PipeResult, PipeOutput, FileResult, FileOutput) \
    { L"/N \"alpha\"", Data, sizeof(Data) - 1, PipeResult, PipeOutput, FileResult, FileOutput }
    static const REDIRECT_TEST Tests[] =
    {
        COUNT("", 0, 0),
        COUNT("\r", 0, 0),
        COUNT("\n", 1, 0),
        COUNT("\r\n", 1, 0),
        COUNT("\0", 1, 0),
        COUNT("\r\0", 1, 0),
        COUNT("\n\n", 2, 1),
        COUNT("a\r\n\r\n", 2, 1),
        COUNT("b\r\n\r", 1, 1),
        COUNT("a\r\n\0\0", 3, 2),
        COUNT("a\0b\0", 2, 1),
        COUNT("a\1b\1\n\0\0\0", 4, 1),
        COUNT("a\1b\1\n\0", 1, 1),
        COUNT("a\1b\1\0\0", 1, 1),
        COUNT("\xff\xfe", 1, 0),
        COUNT("\xff\xfe\r\0\n\0", 2, 0),
        COUNT("\xff\xfe" "a\0\n\0\n\0", 3, 1),
        SEARCH("alpha", 0, "[1]alpha\r\n", 0, "[1]alpha\r\n"),
        SEARCH("a\0l\0p\0h\0a\0", 1, "", 0, "[1]alpha\r\n"),
        SEARCH("a\0l\0p\0h\0a\0\r\0\n\0", 1, "", 0, "[1]alpha\r\n"),
        SEARCH("\xff\xfe" "a\0l\0p\0h\0a\0", 0, "[1]alpha\r\n", 0, "[1]alpha\r\n"),
        { L"/N /V \"?\"", "a\r\n\r\n", 5, 0, "[1]a\r\n[2]\r\n", 0, "[1]a\r\n" },
    };
#undef SEARCH
#undef COUNT

    CheckRedirectedInput(L"find", Tests, ARRAYSIZE(Tests));
}
