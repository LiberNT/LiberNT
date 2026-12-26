/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output and exit codes of the more command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"
#include <winreg.h>

typedef struct _MORE_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} MORE_TEST;

typedef struct _MORE_BYTES_TEST
{
    PCWSTR Arguments;
    const BYTE *Input;
    DWORD Size;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} MORE_BYTES_TEST;

typedef struct _MORE_KEYS_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    PCWSTR Keys;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} MORE_KEYS_TEST;

typedef struct _MORE_FILE
{
    PCWSTR Name;
    PCSTR Text;
} MORE_FILE;

static const BYTE Utf16[] = { 0xFF, 0xFE, 'a', 0, 'l', 0, 'p', 0, 'h', 0, 'a', 0, '\r', 0, '\n', 0,
                              'b', 0, 'e', 0, 't', 0, 'a', 0, '\r', 0, '\n', 0 };
static const BYTE Utf16NoBom[] = { 'a', 0, 'l', 0, 'p', 0, 'h', 0, 'a', 0, '\r', 0, '\n', 0 };
static const BYTE Nul[] = { 'a', 0, 'b', '\r', '\n', 'c', '\r', '\n' };
static const BYTE High[] = { 'a', 0x82, 0xE9, 0xB0, '\r', '\n' };
static const BYTE Utf16High[] = { 0xFF, 0xFE, 0xE9, 0, 0x91, 0x25, 0xB0, 0, '\r', 0, '\n', 0 };
static WCHAR Folder[MAX_PATH];
static CHAR Shown[2][16384];
static CHAR Typed[512];
static CHAR Generated[4096];
static CHAR FolderText[MAX_PATH * 2];
static CHAR Masked[2][64 * 1024];

static DWORD
Mask(PCSTR Text, DWORD Length, PSTR Target, DWORD Size)
{
    size_t Skip = strlen(FolderText);
    DWORD Used = 0, Index = 0;

    while (Index < Length && Used + 1 < Size)
    {
        if (Skip && Index + Skip <= Length && !_strnicmp(Text + Index, FolderText, Skip))
        {
            Target[Used++] = '@';
            Index += (DWORD)Skip;
        }
        else
        {
            Target[Used++] = Text[Index++];
        }
    }
    Target[Used] = 0;
    return Used;
}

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
Visible(ULONG Slot, PCSTR Text, DWORD Length)
{
    PSTR Target = Shown[Slot];
    DWORD Used = 0, Index;

    for (Index = 0; Index < Length && Used + 5 < sizeof(Shown[Slot]); ++Index)
    {
        UCHAR Character = (UCHAR)Text[Index];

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
MakeFiles(const MORE_FILE *Files, ULONG Count)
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

static VOID
CheckRun(ULONG Index, PCWSTR Arguments, BOOL Ended, DWORD Result, const MORE_TEST *Test)
{
    ok(Ended, "%lu: more %s did not end\n", Index, VisibleArguments(Arguments));
    ok(Result == Test->Result, "%lu: more %s returned %lu\n", Index, VisibleArguments(Arguments), Result);
    if (IsEnglish())
    {
        DWORD Written = Mask(Output, OutputLength, Masked[0], sizeof(Masked[0]));
        DWORD Reported = Mask(Errors, (DWORD)strlen(Errors), Masked[1], sizeof(Masked[1]));

        ok(Written == strlen(Test->Output) && !memcmp(Masked[0], Test->Output, Written),
           "%lu: more %s wrote '%s'\n", Index, VisibleArguments(Arguments), Visible(0, Masked[0], Written));
        ok(!strcmp(Masked[1], Test->Errors), "%lu: more %s reported '%s'\n", Index, VisibleArguments(Arguments),
           Visible(1, Masked[1], Reported));
    }
}

static VOID
RunCases(const MORE_TEST *Tests, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        DWORD Result;
        BOOL Ended = RunToolBounded(L"more.com", Tests[Index].Arguments, Tests[Index].Input, FALSE, &Result);

        CheckRun(Index, Tests[Index].Arguments, Ended, Result, &Tests[Index]);
    }
}

static VOID
RunByteCases(const MORE_BYTES_TEST *Tests, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        MORE_TEST Test = { Tests[Index].Arguments, NULL, Tests[Index].Result, Tests[Index].Output, Tests[Index].Errors };
        DWORD Result;
        BOOL Ended = RunToolBoundedBytes(L"more.com", Tests[Index].Arguments, Tests[Index].Input, Tests[Index].Size, &Result);

        CheckRun(Index, Tests[Index].Arguments, Ended, Result, &Test);
    }
}

static BOOL
MakeFixtures(VOID)
{
    static const MORE_FILE Files[] =
    {
        { L"a.txt", "alpha\r\nbeta\r\ngamma\r\n" }, { L"b.txt", "one\r\ntwo\r\n" }, { L"empty.txt", "" },
        { L"nonl.txt", "alpha\r\nbeta" }, { L"lf.txt", "alpha\nbeta\n" }, { L"cr.txt", "alpha\rbeta\r" },
        { L"ctrlz.txt", "alpha\r\n\x1a" "beta\r\n" }, { L"sp ace.txt", "space\r\n" },
        { L"blanks.txt", "alpha\r\n\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n\r\n" }, { L"tabs.txt", "a\tb\r\n\tc\r\nabcdefg\th\r\n" },
        { L"ff.txt", "a\fb\r\n\fc\r\n" }, { L"x.log", "x log\r\n" }, { L"y.log", "y log\r\n" }, { L"w", NULL },
        { L"w\\in.txt", "inside\r\n" }, { L"u8.txt", "\xef\xbb\xbf" "alpha\r\n" }, { L"crcr.txt", "a\r\r\nb\r" },
        { L"crmid.txt", "a\rb" }, { L"trail.txt", "a  \r\nb\t\r\n \r\nc\r\n" }, { L"lead.txt", "\r\n\r\n\r\nx\r\n\r\n" }, { L"spaces.txt", "a\r\n \r\n\r\n\t\r\nb\r\n" },
    };
    ULONG Index;

    if (!MakeFiles(Files, ARRAYSIZE(Files)) || !MakeData(L"nul.txt", Nul, sizeof(Nul)) ||
        !MakeData(L"u16.txt", Utf16, sizeof(Utf16)) || !MakeData(L"u16nb.txt", Utf16NoBom, sizeof(Utf16NoBom)) ||
        !MakeData(L"high.txt", High, sizeof(High)) || !MakeData(L"u16hi.txt", Utf16High, sizeof(Utf16High)))
    {
        return FALSE;
    }
    for (Index = 0; Index < 300; ++Index)
        Generated[Index] = (CHAR)('a' + Index % 26);
    memcpy(Generated + 300, "\r\nend\r\n", 7);
    if (!MakeData(L"long.txt", Generated, 307))
        return FALSE;
    for (Index = 0; Index < 60; ++Index)
        sprintf(Generated + Index * 8, "line%02lu\r\n", Index + 1);
    return MakeData(L"many.txt", Generated, 60 * 8);
}

static VOID
TestFiles(VOID)
{
    static const MORE_TEST Tests[] =
    {
        { L"a.txt", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"/E a.txt", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"missing.txt", NULL, 1, "", "Cannot access file @\\missing.txt\r\n" },
        { L"/E missing.txt", NULL, 1, "", "Cannot access file @\\missing.txt\r\n" },
        { L"missing.txt a.txt", NULL, 1, "", "Cannot access file @\\missing.txt\r\n" },
        { L"*.zzz", NULL, 1, "", "Cannot access file *.zzz\r\n" },
        { L"w", NULL, 1, "", "Cannot access file @\\w\r\n" },
        { L"w\\in.txt", NULL, 0, "inside\r\n", "" },
        { L"empty.txt", NULL, 0, "", "" },
        { L"nonl.txt", NULL, 0, "alpha\r\nbeta\r\n", "" },
        { L"lf.txt", NULL, 0, "alpha\r\nbeta\r\n", "" },
        { L"cr.txt", NULL, 0, "alpha\rbeta\r\n", "" },
        { L"ctrlz.txt", NULL, 0, "alpha\r\n\032beta\r\n", "" },
        { L"nul.txt", NULL, 0, "a\r\nb\r\nc\r\n", "" },
        { L"\"sp ace.txt\"", NULL, 0, "space\r\n", "" },
        { L"sp ace.txt", NULL, 1, "", "Cannot access file @\\sp\r\n" },
        { L"A.TXT", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L".\\a.txt", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"long.txt", NULL, 0,
          "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijkl"
          "mnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwx"
          "yzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghij"
          "klmnopqrstuvwxyzabcdefghijklmn\r\n"
          "end\r\n",
          "" },
        { L"many.txt", NULL, 0,
          "line01\r\nline02\r\nline03\r\nline04\r\nline05\r\nline06\r\nline07\r\nline08\r\nline09\r\n"
          "line10\r\nline11\r\nline12\r\nline13\r\nline14\r\nline15\r\nline16\r\nline17\r\nline18\r\n"
          "line19\r\nline20\r\nline21\r\nline22\r\nline23\r\nline24\r\nline25\r\nline26\r\nline27\r\n"
          "line28\r\nline29\r\nline30\r\nline31\r\nline32\r\nline33\r\nline34\r\nline35\r\nline36\r\n"
          "line37\r\nline38\r\nline39\r\nline40\r\nline41\r\nline42\r\nline43\r\nline44\r\nline45\r\n"
          "line46\r\nline47\r\nline48\r\nline49\r\nline50\r\nline51\r\nline52\r\nline53\r\nline54\r\n"
          "line55\r\nline56\r\nline57\r\nline58\r\nline59\r\nline60\r\n",
          "" },
        { L"a.txt", "from input\r\n", 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"u16.txt", NULL, 0, "alpha\r\nbeta\r\n", "" },
        { L"u16nb.txt", NULL, 0, "alpha\r\n", "" },
        { L"u8.txt", NULL, 0, "\357\273\277alpha\r\n", "" },
        { L"high.txt", NULL, 0, "a\202\351\260\r\n", "" },
        { L"u16hi.txt", NULL, 0, "\202\260\370\r\n", "" },
        { L"crcr.txt", NULL, 0, "a\r\r\nb\r\n", "" },
        { L"crmid.txt", NULL, 0, "a\rb\r\n", "" },
        { L"nul", NULL, 1, "", "Cannot access file \\\\.\\nul\r\n" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestSwitches(VOID)
{
    static const MORE_TEST Tests[] =
    {
        { L"+2 a.txt", NULL, 0, "gamma\r\n", "" },
        { L"/E +2 a.txt", NULL, 0, "gamma\r\n", "" },
        { L"+0 a.txt", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"+9 a.txt", NULL, 0, "", "" },
        { L"+x a.txt", NULL, 1, "", "Cannot access file @\\+x\r\n" },
        { L"+ a.txt", NULL, 1, "", "Cannot access file @\\+\r\n" },
        { L"a.txt +2", NULL, 0, "gamma\r\n", "" },
        { L"+2", "alpha\r\nbeta\r\ngamma\r\n", 0, "gamma\r\n", "" },
        { L"/S blanks.txt", NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { L"/E /S blanks.txt", NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { L"tabs.txt", NULL, 0, "a       b\r\n        c\r\nabcdefg h\r\n", "" },
        { L"/T4 tabs.txt", NULL, 0, "a   b\r\n    c\r\nabcdefg h\r\n", "" },
        { L"/E /T4 tabs.txt", NULL, 0, "a   b\r\n    c\r\nabcdefg h\r\n", "" },
        { L"/E /T0 tabs.txt", NULL, 0, "ab\r\nc\r\nabcdefgh\r\n", "" },
        { L"/E /T tabs.txt", NULL, 0, "Invalid parameter - /T\r\n", "" },
        { L"/E /T99 tabs.txt", NULL, 0,
          "a                                                                                         "
          "         b\r\n"
          "                                                                                          "
          "         c\r\n"
          "abcdefg                                                                                   "
          "         h\r\n",
          "" },
        { L"/E /Tx tabs.txt", NULL, 0, "Invalid parameter - /Tx\r\n", "" },
        { L"ff.txt", NULL, 0, "a\014b\r\n\014c\r\n", "" },
        { L"/C a.txt", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"/E /C a.txt", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"/X a.txt", NULL, 0, "Invalid parameter - /X\r\n", "" },
        { L"/E /X a.txt", NULL, 0, "Invalid parameter - /X\r\n", "" },
        { L"-E a.txt", NULL, 1, "", "Cannot access file @\\-E\r\n" },
        { L"/e /s blanks.txt", NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { L"/E /E a.txt", NULL, 0, "Invalid parameter - /E\r\n", "" },
        { L"/ES blanks.txt", NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { L"/E/S blanks.txt", NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { L"/", NULL, 0, "Invalid parameter - /\r\n", "" },
        { L"-?", NULL, 1, "", "Cannot access file -?\r\n" },
        { L"+-1 a.txt", NULL, 0, "", "" },
        { L"+2x a.txt", NULL, 1, "", "Cannot access file @\\+2x\r\n" },
        { L"+02 a.txt", NULL, 0, "gamma\r\n", "" },
        { L"+1 +2 a.txt", NULL, 1, "", "Cannot access file @\\+2\r\n" },
        { L"+4294967297 a.txt", NULL, 1, "", "Cannot access file @\\+4294967297\r\n" },
        { L"/T tabs.txt", NULL, 0, "Invalid parameter - /T\r\n", "" },
        { L"/T1 tabs.txt", NULL, 0, "a b\r\n c\r\nabcdefg h\r\n", "" },
        { L"/T100 tabs.txt", NULL, 0,
          "a                                                                                         "
          "          b\r\n"
          "                                                                                          "
          "          c\r\n"
          "abcdefg                                                                                   "
          "          h\r\n",
          "" },
        { L"/T08 tabs.txt", NULL, 0, "a       b\r\n        c\r\nabcdefg h\r\n", "" },
        { L"/T4x tabs.txt", NULL, 0, "Invalid parameter - /T4x\r\n", "" },
        { L"/T4 /T2 tabs.txt", NULL, 0, "Invalid parameter - /T2\r\n", "" },
        { L"/S lead.txt", NULL, 0, "\r\nx\r\n\r\n", "" },
        { L"/S spaces.txt", NULL, 0, "a\r\n\r\nb\r\n", "" },
        { L"/E /S /T2 +1 spaces.txt", NULL, 0, "\r\nb\r\n", "" },
        { L"/ECS a.txt", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"/EX a.txt", NULL, 0, "Invalid parameter - /EX\r\n", "" },
        { L"/X /Y a.txt", NULL, 0, "Invalid parameter - /X\r\n", "" },
        { L"/X missing.txt", NULL, 0, "Invalid parameter - /X\r\n", "" },
        { L"missing.txt /X", NULL, 0, "Invalid parameter - /X\r\n", "" },
        { L"/E-S blanks.txt", NULL, 0, "Invalid parameter - /E-S\r\n", "" },
        { L"\"/S\" blanks.txt", NULL, 0, "Invalid parameter - \"/S\"\r\n", "" },
        { L"+2147483648 a.txt", NULL, 1, "", "Cannot access file @\\+2147483648\r\n" },
        { L"+(DWORD)-1 a.txt", NULL, 1, "", "Cannot access file @\\+(DWORD)-1\r\n" },
        { L"/T+2 tabs.txt", NULL, 0, "a b\r\n  c\r\nabcdefg h\r\n", "" },
        { L"/ET4 tabs.txt", NULL, 0, "Invalid parameter - /ET4\r\n", "" },
        { L"/T4E tabs.txt", NULL, 0, "Invalid parameter - /T4E\r\n", "" },
        { L"/ST4 tabs.txt", NULL, 0, "Invalid parameter - /ST4\r\n", "" },
        { L"/X /?", NULL, 0, "Invalid parameter - /X\r\n", "" },
        { L"\"a.txt\"", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"a\".\"txt", NULL, 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"x/y", NULL, 0, "Invalid parameter - /y\r\n", "" },
        { L"blanks.txt/S", NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { L"trail.txt", NULL, 0, "a  \r\nb       \r\n \r\nc\r\n", "" },
        { L"/S trail.txt", NULL, 0, "a  \r\nb       \r\n\r\nc\r\n", "" },
        { L"/? /X", NULL, 0, "Invalid parameter - /X\r\n", "" },
        { L"\"x/y\"", NULL, 1, "", "Cannot access file @\\x\\y\r\n" },
        { L"\"+2\" a.txt", NULL, 1, "", "Cannot access file @\\+2\r\n" },
        { L"/EE a.txt", NULL, 0, "Invalid parameter - /E\r\n", "" },
        { L"/ES /S blanks.txt", NULL, 0, "Invalid parameter - /S\r\n", "" },
        { L"/C /C a.txt", NULL, 0, "Invalid parameter - /C\r\n", "" },
        { L"/S /E /S blanks.txt", NULL, 0, "Invalid parameter - /S\r\n", "" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestInput(VOID)
{
    static const MORE_TEST Tests[] =
    {
        { L"", "alpha\r\nbeta\r\n", 0, "alpha\r\nbeta\r\n", "" },
        { L"", "", 0, "", "" },
        { L"", "alpha\nbeta", 0, "alpha\r\nbeta\r\n", "" },
        { L"/E", "alpha\r\nbeta\r\n", 0, "alpha\r\nbeta\r\n", "" },
        { L"/S", "a\r\n\r\n\r\nb\r\n", 0, "a\r\n\r\nb\r\n", "" },
        { L"/E /S", "a\r\n\r\n\r\nb\r\n", 0, "a\r\n\r\nb\r\n", "" },
        { L"/E /T2", "\tx\r\n", 0, "  x\r\n", "" },
        { L"/E +1", "alpha\r\nbeta\r\n", 0, "beta\r\n", "" },
    };
    static const MORE_BYTES_TEST ByteTests[] =
    {
        { L"", Utf16, sizeof(Utf16), 0, "alpha\r\nbeta\r\n", "" },
        { L"", Utf16NoBom, sizeof(Utf16NoBom), 0, "alpha\r\n", "" },
        { L"", Nul, sizeof(Nul), 0, "a\r\nb\r\nc\r\n", "" },
        { L"", High, sizeof(High), 0, "a\202\351\260\r\n", "" },
        { L"", Utf16High, sizeof(Utf16High), 0, "\202\260\370\r\n", "" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
    RunByteCases(ByteTests, ARRAYSIZE(ByteTests));
}

static VOID
TestEnvironment(VOID)
{
    static const PCWSTR Values[] = { L"/E /S", L"/S", L"/X", L"+2", L"/E /T2", L"/S", L"+1", L"/T4" };
    static const MORE_TEST Tests[] =
    {
        { L"blanks.txt", NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { L"blanks.txt", NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { L"a.txt", NULL, 0, "Invalid parameter - /X\r\n", "" },
        { L"a.txt", NULL, 0, "gamma\r\n", "" },
        { L"tabs.txt", NULL, 0, "a b\r\n  c\r\nabcdefg h\r\n", "" },
        { L"/S blanks.txt", NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { L"+2 a.txt", NULL, 0, "gamma\r\n", "" },
        { L"/T2 tabs.txt", NULL, 0, "a b\r\n  c\r\nabcdefg h\r\n", "" },
    };
    ULONG Index;

    C_ASSERT(ARRAYSIZE(Values) == ARRAYSIZE(Tests));
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        DWORD Result;
        BOOL Ended;

        ok(SetEnvironmentVariableW(L"MORE", Values[Index]), "cannot set MORE: %lu\n", GetLastError());
        Ended = RunToolBounded(L"more.com", Tests[Index].Arguments, NULL, FALSE, &Result);
        ok(SetEnvironmentVariableW(L"MORE", NULL), "cannot clear MORE: %lu\n", GetLastError());
        CheckRun(Index, Tests[Index].Arguments, Ended, Result, &Tests[Index]);
    }
}

static VOID
TestPrompts(VOID)
{
    static const MORE_KEYS_TEST Tests[] =
    {
        { L"a.txt b.txt", NULL, L" ", 0, "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- one\r\ntwo\r\n", "" },
        { L"a.txt b.txt", NULL, L"\r", 0, "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- one\r\ntwo\r\n", "" },
        { L"a.txt b.txt", NULL, L"q", 0, "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- ", "" },
        { L"a.txt b.txt", NULL, L"f", 0, "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- one\r\ntwo\r\n", "" },
        { L"a.txt b.txt", NULL, L"x ", 0,
          "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- -- More (100%) -- one\r\ntwo\r\n",
          "" },
        { L"/E a.txt b.txt", NULL, L" ", 0, "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- one\r\ntwo\r\n", "" },
        { L"/E a.txt b.txt", NULL, L"q", 0, "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- ", "" },
        { L"/E a.txt b.txt", NULL, L"f", 0, "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- one\r\ntwo\r\n", "" },
        { L"/E a.txt b.txt", NULL, L"= ", 0,
          "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- -- More (100%)[Line: 3] -- one\r\ntwo\r\n",
          "" },
        { L"/E a.txt b.txt", NULL, L"? ", 0,
          "alpha\r\nbeta\r\ngamma\r\n"
          "-- More (100%) -- -- More (100%)[Options: psfq=<space><ret>] -- one\r\ntwo\r\n",
          "" },
        { L"/E a.txt b.txt", NULL, L"s1\r", 0,
          "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- -- More (100%) -- Lines: 1one\r\ntwo\r\n",
          "" },
        { L"/E a.txt b.txt", NULL, L"h ", 0,
          "alpha\r\nbeta\r\ngamma\r\n"
          "-- More (100%) -- -- More (100%)[Options: psfq=<space><ret>] -- one\r\ntwo\r\n",
          "" },
        { L"/E a.txt b.txt", NULL, L"p1\r ", 0,
          "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- -- More (100%) -- Lines: 1one\r\ntwo\r\n",
          "" },
        { L"a.txt missing.txt", NULL, L" ", 1,
          "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- ",
          "Cannot access file @\\missing.txt\r\n" },
        { L"a.txt empty.txt b.txt", NULL, L"  ", 0, "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- one\r\ntwo\r\n", "" },
        { L"empty.txt a.txt", NULL, L"  ", 0, "alpha\r\nbeta\r\ngamma\r\n", "" },
        { L"+9 a.txt b.txt", NULL, L" ", 0, "one\r\ntwo\r\n", "" },
        { L"*.log", NULL, L" ", 0, "x log\r\n-- More (100%) -- y log\r\n", "" },
        { L"/E *.log", NULL, L" ", 0, "x log\r\n-- More (100%) -- y log\r\n", "" },
        { L"+2 a.txt b.txt", NULL, L" ", 0, "gamma\r\n-- More (100%) -- one\r\ntwo\r\n", "" },
        { L"/E +2 a.txt b.txt", NULL, L" ", 0, "gamma\r\n-- More (100%) -- one\r\ntwo\r\n", "" },
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        MORE_TEST Test = { Tests[Index].Arguments, NULL, Tests[Index].Result, Tests[Index].Output, Tests[Index].Errors };
        DWORD Result;
        BOOL Ended = RunToolBoundedKeys(L"more.com", Tests[Index].Arguments, Tests[Index].Input, Tests[Index].Keys, &Result);

        CheckRun(Index, Tests[Index].Arguments, Ended, Result, &Test);
    }
}

typedef struct _MORE_SETTING
{
    DWORD Type;
    DWORD Size;
    BYTE Data[4];
} MORE_SETTING;

#define SETTING_NONE { REG_NONE, 0, { 0 } }
#define SETTING_OFF { REG_DWORD, 4, { 0 } }
#define SETTING_ON { REG_DWORD, 4, { 1 } }

static BOOL
ApplySetting(HKEY Key, const MORE_SETTING *Setting)
{
    LONG Status;

    if (Setting->Type == REG_NONE)
    {
        Status = RegDeleteValueW(Key, L"EnableExtensions");
        if (Status == ERROR_FILE_NOT_FOUND)
            Status = ERROR_SUCCESS;
    }
    else
    {
        Status = RegSetValueExW(Key, L"EnableExtensions", 0, Setting->Type, Setting->Data, Setting->Size);
    }
    ok(Status == ERROR_SUCCESS, "Cannot change EnableExtensions: %ld\n", Status);
    return Status == ERROR_SUCCESS;
}

typedef struct _MORE_SAVED
{
    BOOL HadValue;
    DWORD Type;
    DWORD Size;
    PBYTE Data;
} MORE_SAVED;

/* Only a missing value counts as absent: a value that cannot be read whole leaves the setting untouched. */
static BOOL
SaveSetting(HKEY Key, MORE_SAVED *Saved)
{
    LONG Status;

    Saved->HadValue = FALSE;
    Saved->Data = NULL;
    Saved->Size = 0;
    Status = RegQueryValueExW(Key, L"EnableExtensions", NULL, &Saved->Type, NULL, &Saved->Size);
    if (Status == ERROR_FILE_NOT_FOUND)
        return TRUE;
    if (Status == ERROR_SUCCESS)
    {
        Saved->Data = HeapAlloc(GetProcessHeap(), 0, Saved->Size ? Saved->Size : 1);
        Status = Saved->Data ? RegQueryValueExW(Key, L"EnableExtensions", NULL, &Saved->Type, Saved->Data, &Saved->Size)
                             : ERROR_NOT_ENOUGH_MEMORY;
    }
    if (Status != ERROR_SUCCESS)
    {
        if (Saved->Data)
            HeapFree(GetProcessHeap(), 0, Saved->Data);
        Saved->Data = NULL;
        skip("Cannot save EnableExtensions: %ld\n", Status);
        return FALSE;
    }
    Saved->HadValue = TRUE;
    return TRUE;
}

static VOID
RestoreSetting(HKEY Key, MORE_SAVED *Saved)
{
    LONG Status;

    if (Saved->HadValue)
        Status = RegSetValueExW(Key, L"EnableExtensions", 0, Saved->Type, Saved->Data, Saved->Size);
    else
        Status = RegDeleteValueW(Key, L"EnableExtensions");
    ok(Status == ERROR_SUCCESS || (!Saved->HadValue && Status == ERROR_FILE_NOT_FOUND),
       "Cannot restore EnableExtensions: %ld\n", Status);
    if (Saved->Data)
        HeapFree(GetProcessHeap(), 0, Saved->Data);
    Saved->Data = NULL;
}

static VOID
TestRestoreSetting(VOID)
{
    static const MORE_SETTING On = SETTING_ON;
    static const DWORD Sizes[] = { 80, 0 };
    BYTE Value[80], Actual[80];
    WCHAR Path[64];
    DWORD Disposition, Size, Type;
    MORE_SAVED Saved;
    BOOL Success;
    HKEY Key;
    LONG Status;
    ULONG Index;

    _snwprintf(Path, ARRAYSIZE(Path), L"Software\\LiberNTMoreTest_%lu", GetCurrentProcessId());
    Status = RegCreateKeyExW(HKEY_CURRENT_USER, Path, 0, NULL, REG_OPTION_VOLATILE, KEY_QUERY_VALUE | KEY_SET_VALUE,
                             NULL, &Key, &Disposition);
    ok(Status == ERROR_SUCCESS, "Cannot create the test key: %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    ok(Disposition == REG_CREATED_NEW_KEY, "The test key already exists\n");
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Key);
        return;
    }

    Success = SaveSetting(Key, &Saved);
    ok(Success, "Cannot save an absent value\n");
    if (Success)
    {
        ApplySetting(Key, &On);
        RestoreSetting(Key, &Saved);
        Status = RegQueryValueExW(Key, L"EnableExtensions", NULL, NULL, NULL, NULL);
        ok(Status == ERROR_FILE_NOT_FOUND, "Expected no value after restore, status %ld\n", Status);
    }
    for (Index = 0; Index < sizeof(Value); ++Index)
        Value[Index] = (BYTE)Index;
    for (Index = 0; Index < ARRAYSIZE(Sizes); ++Index)
    {
        Status = RegSetValueExW(Key, L"EnableExtensions", 0, REG_BINARY, Value, Sizes[Index]);
        ok(Status == ERROR_SUCCESS, "Cannot set %lu bytes: %ld\n", Sizes[Index], Status);
        if (Status != ERROR_SUCCESS)
            break;
        Success = SaveSetting(Key, &Saved);
        ok(Success, "Cannot save %lu bytes\n", Sizes[Index]);
        if (!Success)
            break;
        ApplySetting(Key, &On);
        RestoreSetting(Key, &Saved);
        Size = sizeof(Actual);
        Status = RegQueryValueExW(Key, L"EnableExtensions", NULL, &Type, Actual, &Size);
        ok(Status == ERROR_SUCCESS && Type == REG_BINARY && Size == Sizes[Index] && !memcmp(Actual, Value, Size),
           "Did not restore %lu bytes of REG_BINARY, status %ld\n", Sizes[Index], Status);
    }
    RegCloseKey(Key);
    Status = RegDeleteKeyW(HKEY_CURRENT_USER, Path);
    ok(Status == ERROR_SUCCESS, "Cannot delete the test key: %ld\n", Status);
}

static VOID
TestRegistry(VOID)
{
    static const struct
    {
        MORE_SETTING Machine;
        MORE_SETTING User;
        PCWSTR Arguments;
        PCSTR Input;
        PCWSTR Keys;
    } Values[] =
    {
        { SETTING_NONE, SETTING_NONE, L"/S blanks.txt", NULL, NULL },
        { SETTING_OFF, SETTING_NONE, L"/S blanks.txt", NULL, NULL },
        { SETTING_ON, SETTING_NONE, L"/S blanks.txt", NULL, NULL },
        { SETTING_OFF, SETTING_ON, L"/S blanks.txt", NULL, NULL },
        { SETTING_ON, SETTING_OFF, L"/S blanks.txt", NULL, NULL },
        { SETTING_OFF, { REG_SZ, 4, { '1', 0, 0, 0 } }, L"/S blanks.txt", NULL, NULL },
        { SETTING_NONE, { REG_DWORD, 4, { 2 } }, L"/S blanks.txt", NULL, NULL },
        { SETTING_NONE, { REG_BINARY, 1, { 0 } }, L"/S blanks.txt", NULL, NULL },
        { SETTING_NONE, { REG_SZ, 4, { '0', 0, 0, 0 } }, L"/S blanks.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"/S blanks.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"/T4 tabs.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"+2 a.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"/C a.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"a.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"/S", "a\r\n\r\n\r\nb\r\n", NULL },
        { SETTING_NONE, SETTING_OFF, L"/T4", "\tx\r\n", NULL },
        { SETTING_NONE, SETTING_OFF, L"+1", "a\r\nb\r\n", NULL },
        { SETTING_NONE, SETTING_OFF, L"/E", "a\r\n", NULL },
        { SETTING_NONE, SETTING_OFF, L"/E /S blanks.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"/E /S /T4 +1 blanks.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"/X a.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"/S /X", "a\r\n", NULL },
        { SETTING_NONE, SETTING_OFF, L"x/y", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"missing.txt", NULL, NULL },
        { SETTING_NONE, SETTING_OFF, L"a.txt b.txt", NULL, L"f " },
        { SETTING_NONE, SETTING_OFF, L"/E a.txt b.txt", NULL, L"= " },
    };
    static const MORE_TEST Tests[] =
    {
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { NULL, NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 0, "a\r\n", "" },
        { NULL, NULL, 0, "alpha\r\n\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { NULL, NULL, 0, "\r\nbeta\r\n\r\ngamma\r\n\r\n", "" },
        { NULL, NULL, 0, "Invalid parameter - /X\r\n", "" },
        { NULL, NULL, 0, "Invalid parameter - /X\r\n", "" },
        { NULL, NULL, 0, "Invalid parameter - /y\r\n", "" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 1, "", "Too many arguments in command line.\r\n" },
        { NULL, NULL, 0, "alpha\r\nbeta\r\ngamma\r\n-- More (100%) -- -- More (100%)[Line: 3] -- one\r\ntwo\r\n", "" },
    };
    static const struct
    {
        PCWSTR Arguments;
        DWORD Result;
        BOOL Help;
    } HelpTests[] =
    {
        { L"/?", 0, TRUE },
        { L"a.txt /?", 0, TRUE },
        { L"/E a.txt /?", 0, TRUE },
        { L"/S /?", 0, TRUE },
    };
    static const MORE_SETTING None = SETTING_NONE, Off = SETTING_OFF;
    MORE_SAVED Saved[2];
    HKEY Keys[2];
    ULONG Index;
    LONG Status;

    C_ASSERT(ARRAYSIZE(Values) == ARRAYSIZE(Tests));
    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Command Processor", 0, NULL, 0,
                             KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Keys[0], NULL);
    if (Status != ERROR_SUCCESS)
    {
        skip("Cannot open the machine Command Processor key: %ld\n", Status);
        return;
    }
    Status = RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Command Processor", 0, NULL, 0,
                             KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Keys[1], NULL);
    ok(Status == ERROR_SUCCESS, "Cannot open the user Command Processor key: %ld\n", Status);
    if (Status != ERROR_SUCCESS)
    {
        RegCloseKey(Keys[0]);
        return;
    }
    if (!SaveSetting(Keys[0], &Saved[0]))
    {
        RegCloseKey(Keys[0]);
        RegCloseKey(Keys[1]);
        return;
    }
    if (!SaveSetting(Keys[1], &Saved[1]))
    {
        if (Saved[0].Data)
            HeapFree(GetProcessHeap(), 0, Saved[0].Data);
        RegCloseKey(Keys[0]);
        RegCloseKey(Keys[1]);
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        DWORD Result;
        BOOL Ended;

        if (!ApplySetting(Keys[0], &Values[Index].Machine) || !ApplySetting(Keys[1], &Values[Index].User))
            continue;
        if (Values[Index].Keys)
            Ended = RunToolBoundedKeys(L"more.com", Values[Index].Arguments, Values[Index].Input, Values[Index].Keys, &Result);
        else
            Ended = RunToolBounded(L"more.com", Values[Index].Arguments, Values[Index].Input, FALSE, &Result);
        CheckRun(Index, Values[Index].Arguments, Ended, Result, &Tests[Index]);
    }
    if (ApplySetting(Keys[0], &None) && ApplySetting(Keys[1], &Off))
    {
        for (Index = 0; Index < ARRAYSIZE(HelpTests); ++Index)
        {
            DWORD Result;
            BOOL Ended = RunToolBounded(L"more.com", HelpTests[Index].Arguments, "a\r\n", FALSE, &Result);
            BOOL Help = strstr(Output, "MORE [/E [/C] [/P] [/S] [/Tn] [+n]] < [drive:][path]filename\r\n") != NULL;

            ok(Ended, "help %lu: more %ls did not end\n", Index, HelpTests[Index].Arguments);
            ok(Result == HelpTests[Index].Result && Help == HelpTests[Index].Help,
               "help %lu: more %ls returned %lu, help %d, reported '%s'\n", Index, HelpTests[Index].Arguments, Result, Help,
               Errors);
        }
    }
    for (Index = 0; Index < 2; ++Index)
    {
        RestoreSetting(Keys[Index], &Saved[Index]);
        RegCloseKey(Keys[Index]);
    }
}

static VOID
TestUtf8Boundary(VOID)
{
    static const CHAR Suffix[] = "\xf0\x9f\x98\x80\r\n";
    static WCHAR Text[1 + 16383 + 2];
    ULONG Index, Prefix, Length;

    if (!SetConsoleCP(CP_UTF8) || !SetConsoleOutputCP(CP_UTF8))
    {
        skip("Cannot select UTF-8 in the console: %lu\n", GetLastError());
        return;
    }
    for (Index = 0; Index < 3; ++Index)
    {
        DWORD Result;
        BOOL Ended;

        Prefix = Index == 0 ? 16382 : 16383;
        Text[0] = 0xfeff;
        for (Length = 1; Length <= Prefix; ++Length)
            Text[Length] = L'a';
        if (Index == 2)
        {
            Text[Length - 2] = L'\r';
            Text[Length - 1] = L'\n';
        }
        Text[Length++] = 0xd83d;
        Text[Length++] = 0xde00;
        if (!MakeData(L"pair.txt", Text, Length * sizeof(WCHAR)))
            return;
        Ended = RunToolBoundedKeys(L"more.com", L"pair.txt", NULL, L"", &Result);
        ok(Ended, "UTF-8 case %lu did not end\n", Index);
        ok(Result == 0, "UTF-8 case %lu returned %lu\n", Index, Result);
        ok(!Errors[0], "UTF-8 case %lu reported '%s'\n", Index, Errors);
        ok(OutputLength == Prefix + sizeof(Suffix) - 1 &&
           strspn(Output, "a") == (Index == 2 ? Prefix - 2 : Prefix) &&
           (Index != 2 || !memcmp(Output + Prefix - 2, "\r\n", 2)) &&
           !memcmp(Output + Prefix, Suffix, sizeof(Suffix) - 1),
           "UTF-8 case %lu wrote %lu bytes at offset %lu\n", Index, OutputLength, Prefix);
    }
}

static VOID
TestCodePages(VOID)
{
    static const struct
    {
        UINT Input;
        UINT Output;
        PCWSTR Arguments;
    } Values[] =
    {
        { 1252, 1252, L"u16hi.txt" },
        { 1252, 1252, L"high.txt" },
        { 437, 1252, L"high.txt" },
        { 1252, 437, L"high.txt" },
        { 437, 1252, L"u16hi.txt" },
    };
    static const MORE_TEST Tests[] =
    {
        { NULL, NULL, 0, "\351\246\260\r\n", "" },
        { NULL, NULL, 0, "a\202\351\260\r\n", "" },
        { NULL, NULL, 0, "a\202\351\260\r\n", "" },
        { NULL, NULL, 0, "a\202\351\260\r\n", "" },
        { NULL, NULL, 0, "\202\260\370\r\n", "" },
    };
    UINT Input = GetConsoleCP(), Shown = GetConsoleOutputCP();
    ULONG Index;

    C_ASSERT(ARRAYSIZE(Values) == ARRAYSIZE(Tests));
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        DWORD Result;
        BOOL Ended;

        if (!SetConsoleCP(Values[Index].Input) || !SetConsoleOutputCP(Values[Index].Output))
        {
            skip("Cannot select code pages %u and %u in the console: %lu\n", Values[Index].Input, Values[Index].Output,
                 GetLastError());
            continue;
        }
        Ended = RunToolBoundedKeys(L"more.com", Values[Index].Arguments, NULL, L"", &Result);
        CheckRun(Index, Values[Index].Arguments, Ended, Result, &Tests[Index]);
    }
    TestUtf8Boundary();
    ok(SetConsoleCP(Input) && SetConsoleOutputCP(Shown), "Cannot restore the console code pages: %lu\n", GetLastError());
}

#define SCREEN_WIDTH 40
#define SCREEN_HEIGHT 10

static DWORD
ReadScreen(HANDLE Screen, PSTR Text, DWORD Size)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    CHAR Row[SCREEN_WIDTH + 1];
    DWORD Used = 0, Read, Last = 0;
    SHORT Y;

    if (!GetConsoleScreenBufferInfo(Screen, &Info))
        return 0;
    for (Y = 0; Y < Info.dwSize.Y && Used + SCREEN_WIDTH + 16 < Size; ++Y)
    {
        COORD Origin = { 0, Y };
        DWORD Length;

        if (!ReadConsoleOutputCharacterA(Screen, Row, SCREEN_WIDTH, Origin, &Read))
            break;
        Length = Read;
        while (Length && Row[Length - 1] == ' ')
            --Length;
        memcpy(Text + Used, Row, Length);
        Used += Length;
        Text[Used++] = '\n';
        if (Length)
            Last = Used;
    }
    Used = Last;
    Used += sprintf(Text + Used, "@%d,%d", Info.dwCursorPosition.X, Info.dwCursorPosition.Y);
    return Used;
}

static BOOL
ResizeScreen(HANDLE Screen)
{
    CONSOLE_SCREEN_BUFFER_INFO Before, After;
    SMALL_RECT Window = { 0, 0, 0, SCREEN_HEIGHT - 1 };
    BOOL Done;

    if (!GetConsoleScreenBufferInfo(Screen, &Before))
    {
        skip("Cannot read the screen buffer: %lu\n", GetLastError());
        return FALSE;
    }
    Window.Right = Before.dwSize.X - 1;
    Done = Before.dwSize.X >= SCREEN_WIDTH && Before.dwSize.Y > 2 * SCREEN_HEIGHT &&
           SetConsoleWindowInfo(Screen, TRUE, &Window) && GetConsoleScreenBufferInfo(Screen, &After) &&
           After.srWindow.Top == 0 && After.srWindow.Bottom == SCREEN_HEIGHT - 1;
    if (!Done)
    {
        skip("Cannot give the screen buffer a %d-row window: %lu, %dx%d window %d,%d-%d,%d\n", SCREEN_HEIGHT,
             GetLastError(), Before.dwSize.X, Before.dwSize.Y, Before.srWindow.Left, Before.srWindow.Top,
             Before.srWindow.Right, Before.srWindow.Bottom);
    }
    return Done;
}

static VOID
TestConsole(VOID)
{
    static const MORE_KEYS_TEST Tests[] =
    {
        { L"many.txt", NULL, L"q", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n@0,9",
          "" },
        { L"many.txt", NULL, L" q", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\nline10\nline11\nlin"
          "e12\nline13\nline14\nline15\nline16\nline17\nline18\n@0,18",
          "" },
        { L"many.txt", NULL, L"\rq", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\nline10\n@0,10",
          "" },
        { L"many.txt", NULL, L"x q", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\nline10\nline11\nlin"
          "e12\nline13\nline14\nline15\nline16\nline17\nline18\n@0,18",
          "" },
        { L"/E many.txt", NULL, L"p3\rq", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\nline10\nline11\nlin"
          "e12\n@0,12",
          "" },
        { L"/E many.txt", NULL, L"s5\rq", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\nline15\nline16\nlin"
          "e17\nline18\nline19\nline20\nline21\nline22\nline23\n@0,18",
          "" },
        { L"/E many.txt", NULL, L"=q", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n@0,9",
          "" },
        { L"/E many.txt", NULL, L"?q", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n@0,9",
          "" },
        { L"/E many.txt", NULL, L"fq", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n@0,9",
          "" },
        { L"/C many.txt", NULL, L" q", 0,
          "line10\nline11\nline12\nline13\nline14\nline15\nline16\nline17\nline18\n@0,9",
          "" },
        { L"a.txt b.txt", NULL, L" ", 0, "alpha\nbeta\ngamma\none\ntwo\n@0,5", "" },
        { L"/P ff.txt", NULL, L"  ", 0, "a\n@0,18", "" },
        { L"", "1\r\n2\r\n3\r\n4\r\n5\r\n6\r\n7\r\n8\r\n9\r\n10\r\n11\r\n12\r\n", L" ", 0,
          "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n@0,12",
          "" },
        { L"+50 many.txt", NULL, L"q", 0,
          "line51\nline52\nline53\nline54\nline55\nline56\nline57\nline58\nline59\n@0,9",
          "" },
        { L"/E many.txt", NULL, L"s100\r", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n@0,9",
          "" },
        { L"/E many.txt", NULL, L"p\rq", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n@0,9",
          "" },
        { L"/E many.txt", NULL, L"p0\rq", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n@0,9",
          "" },
        { L"/E many.txt", NULL, L"hq", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\n@0,9",
          "" },
        { L"/S blanks.txt", NULL, L"", 0, "alpha\n\nbeta\n\ngamma\n@0,6", "" },
        { L"/E many.txt", NULL, L"p2\rp2\r q", 0,
          "line01\nline02\nline03\nline04\nline05\nline06\nline07\nline08\nline09\nline10\nline11\nlin"
          "e12\nline13\nline14\nline15\nline16\nline17\nline18\nline19\nline20\nline21\nline22\n@0,22",
          "" },
        { L"tabs.txt", NULL, L"", 0, "a       b\n        c\nabcdefg h\n@0,3", "" },
    };
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        MORE_TEST Test = { Tests[Index].Arguments, NULL, Tests[Index].Result, Tests[Index].Output, Tests[Index].Errors };
        HANDLE Screen, Active;
        DWORD Result = MAXDWORD;
        BOOL Ended = FALSE, Ready;

        Screen = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Security,
                                           CONSOLE_TEXTMODE_BUFFER, NULL);
        ok(Screen != INVALID_HANDLE_VALUE, "Cannot create a screen buffer: %lu\n", GetLastError());
        if (Screen == INVALID_HANDLE_VALUE)
            return;
        Active = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                             OPEN_EXISTING, 0, NULL);
        ok(Active != INVALID_HANDLE_VALUE, "Cannot open the active screen buffer: %lu\n", GetLastError());
        if (Active == INVALID_HANDLE_VALUE || !SetConsoleActiveScreenBuffer(Screen))
        {
            skip("Cannot activate the screen buffer: %lu\n", GetLastError());
            if (Active != INVALID_HANDLE_VALUE)
                CloseHandle(Active);
            CloseHandle(Screen);
            return;
        }
        Ready = ResizeScreen(Screen);
        if (Ready)
        {
            Ended = RunToolBoundedScreen(L"more.com", Tests[Index].Arguments, Tests[Index].Input, Tests[Index].Keys,
                                         Screen, &Result);
            OutputLength = ReadScreen(Screen, Output, sizeof(Output));
            Output[OutputLength] = 0;
        }
        ok(SetConsoleActiveScreenBuffer(Active), "Cannot restore the active screen buffer: %lu\n", GetLastError());
        CloseHandle(Active);
        CloseHandle(Screen);
        if (!Ready)
            return;
        CheckRun(Index, Tests[Index].Arguments, Ended, Result, &Test);
        if (!Ended)
        {
            skip("more did not end on the screen buffer: the %lu rows left are not run\n",
                 (ULONG)(ARRAYSIZE(Tests) - Index - 1));
            return;
        }
    }
}

static VOID
TestHelp(VOID)
{
    static const PCWSTR Arguments[] = { L"/?", L"/E /?", L"a.txt /?", L"/? a.txt", L"missing.txt /?", L"/H a.txt", L"/h",
                                        L"/EH a.txt", L"/E? a.txt", L"/?E a.txt" };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Arguments); ++Index)
    {
        DWORD Result;
        BOOL Ended = RunToolBounded(L"more.com", Arguments[Index], NULL, FALSE, &Result);

        ok(Ended, "%lu: more %ls did not end\n", Index, Arguments[Index]);
        ok(Result == 0, "%lu: more %ls returned %lu\n", Index, Arguments[Index], Result);
        ok(!Errors[0], "%lu: more %ls reported '%s'\n", Index, Arguments[Index], Errors);
        if (IsEnglish())
        {
            ok(strstr(Output, "MORE [/E [/C] [/P] [/S] [/Tn] [+n]] < [drive:][path]filename\r\n") != NULL,
               "%lu: more %ls wrote no synopsis\n", Index, Arguments[Index]);
            ok(OutputLength >= 2 && !memcmp(Output + OutputLength - 2, "\r\n", 2), "%lu: more %ls did not end its help\n",
               Index, Arguments[Index]);
        }
    }
}

static BOOL
EnableExtensions(HKEY *Key, MORE_SAVED *Saved)
{
    static const MORE_SETTING On = SETTING_ON;
    LONG Status;

    Status = RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Command Processor", 0, NULL, 0,
                             KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, Key, NULL);
    ok(Status == ERROR_SUCCESS, "Cannot open the user Command Processor key: %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return FALSE;
    if (!SaveSetting(*Key, Saved))
    {
        RegCloseKey(*Key);
        return FALSE;
    }
    if (!ApplySetting(*Key, &On))
    {
        RestoreSetting(*Key, Saved);
        RegCloseKey(*Key);
        return FALSE;
    }
    return TRUE;
}

START_TEST(more)
{
    MORE_SAVED Restore;
    HKEY User;
    WCHAR Current[MAX_PATH] = L"";
    DWORD Length;
    BOOL Entered;

    TestRestoreSetting();
    if (!CreateTestFolder(Folder))
        return;
    EnterTestFolder(Folder);
    Length = GetCurrentDirectoryW(ARRAYSIZE(Current), Current);
    Entered = Length && Length < ARRAYSIZE(Current) && !_wcsicmp(Current, Folder);
    ok(Entered, "The current folder is '%ls', not '%ls'\n", Current, Folder);
    if (Entered)
        WideCharToMultiByte(CP_ACP, 0, Current, -1, FolderText, sizeof(FolderText), NULL, NULL);
    if (Entered && MakeFixtures() && EnableExtensions(&User, &Restore))
    {
        TestFiles();
        TestSwitches();
        TestInput();
        TestEnvironment();
        TestPrompts();
        TestRegistry();
        TestCodePages();
        TestConsole();
        TestHelp();
        RestoreSetting(User, &Restore);
        RegCloseKey(User);
    }
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}

START_TEST(more_bom_only)
{
    static const BYTE BomOnly[] = { 0xFF, 0xFE };
    static const BYTE BomNul[] = { 0xFF, 0xFE, 0, 0 };
    static const BYTE BomLf[] = { 0xFF, 0xFE, '\n', 0 };
    static const BYTE BomOdd[] = { 0xFF, 0xFE, 'a' };
    static const MORE_TEST Files[] =
    {
        { L"bom.txt", NULL, 0, "\r\n", "" },
        { L"/E +0 bom.txt", NULL, 0, "\r\n", "" },
        { L"/E +1 bom.txt", NULL, 0, "", "" },
        { L"/E /S bom.txt", NULL, 0, "\r\n", "" },
        { L"empty.txt", NULL, 0, "", "" },
        { L"nul.txt", NULL, 0, "\r\n", "" },
        { L"lf.txt", NULL, 0, "\r\n", "" },
        { L"odd.txt", NULL, 0, "\r\n", "" },
        { L"wide.txt", NULL, 0, "alpha\r\nbeta\r\n", "" },
        { L"/E +1 wide.txt", NULL, 0, "beta\r\n", "" },
    };
    static const MORE_BYTES_TEST Streams[] =
    {
        { L"", BomOnly, sizeof(BomOnly), 0, "\r\n", "" },
        { L"/E +0", BomOnly, sizeof(BomOnly), 0, "\r\n", "" },
        { L"/E +1", BomOnly, sizeof(BomOnly), 0, "", "" },
        { L"/E /S", BomOnly, sizeof(BomOnly), 0, "\r\n", "" },
        { L"", BomOnly, 0, 0, "", "" },
        { L"", BomNul, sizeof(BomNul), 0, "\r\n", "" },
        { L"", BomLf, sizeof(BomLf), 0, "\r\n", "" },
        { L"", BomOdd, sizeof(BomOdd), 0, "\r\n", "" },
        { L"", Utf16, sizeof(Utf16), 0, "alpha\r\nbeta\r\n", "" },
        { L"/E +1", Utf16, sizeof(Utf16), 0, "beta\r\n", "" },
    };
    WCHAR Current[MAX_PATH];
    DWORD Length;
    BOOL Entered;

    if (!CreateTestFolder(Folder))
        return;
    EnterTestFolder(Folder);
    Length = GetCurrentDirectoryW(ARRAYSIZE(Current), Current);
    Entered = Length && Length < ARRAYSIZE(Current) && !_wcsicmp(Current, Folder);
    ok(Entered, "Cannot enter the test folder '%ls'\n", Folder);
    if (Entered && MakeData(L"bom.txt", BomOnly, sizeof(BomOnly)) &&
        MakeData(L"empty.txt", "", 0) && MakeData(L"nul.txt", BomNul, sizeof(BomNul)) &&
        MakeData(L"lf.txt", BomLf, sizeof(BomLf)) && MakeData(L"odd.txt", BomOdd, sizeof(BomOdd)) &&
        MakeData(L"wide.txt", Utf16, sizeof(Utf16)))
    {
        RunCases(Files, ARRAYSIZE(Files));
        RunByteCases(Streams, ARRAYSIZE(Streams));
    }
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}

START_TEST(more_pipe_input)
{
#define ROW(Data, Pipe, File) { L"/E /T1", Data, sizeof(Data) - 1, 0, Pipe, 0, File }
    static const REDIRECT_TEST Tests[] =
    {
        ROW("", "\r\n", ""),
        ROW("abc", "abc\r\n", "abc\r\n"),
        ROW("\r", "\r\n", "\r\n"),
        ROW("\n", "\r\n\r\n", "\r\n"),
        ROW("\r\n", "\r\n\r\n", "\r\n"),
        ROW("\0", "\r\n\r\n", "\r\n"),
        ROW("a\r\n\r\n", "a\r\n\r\n\r\n", "a\r\n\r\n"),
        ROW("abc\0d", "abc\r\nd\r\n", "abc\r\nd\r\n"),
        ROW("a\0b\0", "a\r\nb\r\n\r\n", "ab\r\n"),
        ROW("a\0l\0p\0h\0a\0", "a\r\nl\r\np\r\nh\r\na\r\n\r\n", "alpha\r\n"),
        ROW("\xff\xfe", "\r\n\r\n", "\r\n"),
        ROW("\xff\xfe" "a\0b\0", "ab\r\n\r\n", "ab\r\n"),
        ROW("\xff\xfe" "a\0\n\0", "a\r\n\r\n\r\n", "a\r\n"),
        ROW("\xff\xfe" "a\0\n\0b\0", "a\r\nb\r\n\r\n", "a\r\nb\r\n"),
        { L"/E /S", "a\r\n\r\n", 5, 0, "a\r\n\r\n", 0, "a\r\n\r\n" },
    };
    static const REDIRECT_TEST Latin[] =
    {
        ROW("a\1b\1\n\0\0\0", "a\1b\1\r\n\r\n\r\n\r\n\r\n", "sT\r\n\r\n"),
        ROW("a\1b\1", "sT\r\n", "sT\r\n"),
        ROW("a\1b\1\n\0", "sT\r\n\r\n", "sT\r\n"),
        ROW("a\1b\1\0\0", "sT\r\n\r\n", "sT\r\n"),
    };
#undef ROW

    CheckRedirectedInput(L"more.com", Tests, ARRAYSIZE(Tests));
    if (GetOEMCP() == 437)
        CheckRedirectedInput(L"more.com", Latin, ARRAYSIZE(Latin));
    else
        skip("The best-fit spelling of U+0161 and U+0162 depends on the code page.\n");
}
