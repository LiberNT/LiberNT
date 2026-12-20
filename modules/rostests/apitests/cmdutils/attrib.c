/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output, errors and effects of the attrib command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define ATTR_NONE MAXDWORD

typedef struct _ATTRIB_TEST
{
    PCWSTR Arguments;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
    PCWSTR Name;
    DWORD Attributes;
} ATTRIB_TEST;

static CHAR Folder8[MAX_PATH];
static CHAR Expected[2][8192];
static CHAR Shown[2][8192];

static PCSTR
Visible(ULONG Slot, PCSTR Text)
{
    PSTR Target = Shown[Slot];
    DWORD Used = 0;

    for (; *Text && Used + 5 < sizeof(Shown[Slot]); ++Text)
    {
        UCHAR Character = (UCHAR)*Text;

        if (Character == '\r')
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

static PCSTR
Expand(ULONG Slot, PCSTR Text)
{
    PSTR Target = Expected[Slot];
    SIZE_T Used = 0, Length = strlen(Folder8);

    for (; *Text && Used + Length + 1 < sizeof(Expected[Slot]); ++Text)
    {
        if (Text[0] == '{' && Text[1] == 'D' && Text[2] == '}')
        {
            memcpy(Target + Used, Folder8, Length);
            Used += Length;
            Text += 2;
            continue;
        }
        Target[Used++] = *Text;
    }
    Target[Used] = 0;
    return Target;
}

static VOID
SetAttributes(PCWSTR Name, DWORD Attributes)
{
    ok(SetFileAttributesW(Name, Attributes), "SetFileAttributes(%ls, 0x%lx) failed: %lu\n",
       Name, Attributes, GetLastError());
}

static VOID
RunCases(const ATTRIB_TEST *Tests, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const ATTRIB_TEST *Test = &Tests[Index];
        DWORD Result, Attributes;

        Result = RunTool(L"attrib", Test->Arguments, NULL);
        ok(Result == Test->Result, "%lu: attrib %ls returned %lu\n", Index, Test->Arguments, Result);
        if (IsEnglish())
        {
            Expand(0, Test->Output);
            Expand(1, Test->Errors);
            ok(!strcmp(Output, Expected[0]), "%lu: attrib %ls wrote '%s'\n",
               Index, Test->Arguments, Visible(0, Output));
            ok(!strcmp(Errors, Expected[1]), "%lu: attrib %ls reported '%s'\n",
               Index, Test->Arguments, Visible(1, Errors));
        }
        if (Test->Name)
        {
            Attributes = GetFileAttributesW(Test->Name);
            ok(Attributes == Test->Attributes, "%lu: attrib %ls left %ls at 0x%lx, expected 0x%lx\n",
               Index, Test->Arguments, Test->Name, Attributes, Test->Attributes);
        }
    }
}

static VOID
TestListing(VOID)
{
    static const ATTRIB_TEST Tests[] =
    {
        { L"a.txt", 0, "A                    {D}\\a.txt\r\n", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+r a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_READONLY },
        { L"a.txt", 0, "A    R               {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-r -a a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_NORMAL },
        { L"a.txt", 0, "                     {D}\\a.txt\r\n", "", NULL, 0 },
        { L"+h +s a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"a.txt", 0, "   SH                {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-h a.txt", 0, "Not resetting system file - {D}\\a.txt\r\n", "", L"a.txt", FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"-s a.txt", 0, "Not resetting hidden file - {D}\\a.txt\r\n", "", L"a.txt", FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"-h -s +a a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+i a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED },
        { L"a.txt", 0, "A       I            {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-i +o a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_OFFLINE },
        { L"a.txt", 0, "A      O             {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-o a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"missing.txt", 0, "File not found - missing.txt\r\n", "", NULL, 0 },
        { L"+q a.txt", 0, "Invalid switch - +q\r\n", "", NULL, 0 },
        { L"*.txt", 0, "A                    {D}\\a.txt\r\n", "", NULL, 0 },
        { L"/s *.txt", 0, "A                    {D}\\sub\\c.txt\r\nA                    {D}\\a.txt\r\n", "", NULL, 0 },
        { L"sub", 0, "                     {D}\\sub\r\n", "", NULL, 0 },
        { L"+h sub", 0, "", "", L"sub", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN },
        { L"/d sub*", 0, "    H                {D}\\sub\r\n", "", NULL, 0 },
        { L"-h /d sub", 0, "", "", L"sub", FILE_ATTRIBUTE_DIRECTORY },
        { L"", 0, "A                    {D}\\a.txt\r\nA                    {D}\\b.log\r\n", "", NULL, 0 },
        { L"a.txt b.log", 0, "Parameter format not correct -\r\n", "", NULL, 0 },
        { L"nosuch\\x.txt", 0, "Path not found - {D}\\nosuch\r\n", "", NULL, 0 },
        { L"*.zzz", 0, "File not found - *.zzz\r\n", "", NULL, 0 },
        { L"/s missing.txt", 0, "File not found - missing.txt\r\n", "", NULL, 0 },
        { L"/z a.txt", 0, "Invalid switch - /z\r\n", "", NULL, 0 },
        { L"+", 0, "Invalid switch - +\r\n", "", NULL, 0 },
        { L"+rh a.txt", 0, "Invalid switch - +rh\r\n", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+r", 0, "", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_READONLY },
        { L"-r", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"/d", 0, "A                    {D}\\a.txt\r\nA                    {D}\\b.log\r\n                     {D}\\sub\r\n                     {D}\\zz\r\n", "", NULL, 0 },
        { L"+x a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_NO_SCRUB_DATA },
        { L"a.txt", 0, "A          X         {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-x a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+p a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_PINNED },
        { L"a.txt", 0, "A            P       {D}\\a.txt\r\n", "", NULL, 0 },
        { L"-p +u a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_UNPINNED },
        { L"a.txt", 0, "A             U      {D}\\a.txt\r\n", "", NULL, 0 },
        { L"+p +u a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_PINNED | FILE_ATTRIBUTE_UNPINNED },
        { L"-u a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_PINNED },
        { L"-p a.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"+r a.txt sub", 0, "Parameter format not correct -\r\n", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"/s /d", 0, "A                    {D}\\sub\\deep\\d.log\r\nA                    {D}\\sub\\c.txt\r\n                     {D}\\sub\\deep\r\nA                    {D}\\sub\\x.log\r\nA                    {D}\\zz\\e.log\r\nA                    {D}\\a.txt\r\nA                    {D}\\b.log\r\n                     {D}\\sub\r\n                     {D}\\zz\r\n", "", NULL, 0 },
        { L"/s *.log", 0, "A                    {D}\\sub\\deep\\d.log\r\nA                    {D}\\sub\\x.log\r\nA                    {D}\\zz\\e.log\r\nA                    {D}\\b.log\r\n", "", NULL, 0 },
        { L"/s x*", 0, "A                    {D}\\sub\\x.log\r\n", "", NULL, 0 },
        { L"/S /D zz", 0, "                     {D}\\zz\r\n", "", NULL, 0 },
        { L"+h b.log", 0, "", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN },
        { L"+r b.log", 0, "Not resetting hidden file - {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN },
        { L"+s b.log", 0, "Not resetting hidden file - {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN },
        { L"*.log", 0, "A   H                {D}\\b.log\r\n", "", NULL, 0 },
        { L"+s +h b.log", 0, "", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"+r b.log", 0, "Not resetting hidden file - {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"-a b.log", 0, "Not resetting hidden file - {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"/s *.log", 0, "A                    {D}\\sub\\deep\\d.log\r\nA                    {D}\\sub\\x.log\r\nA                    {D}\\zz\\e.log\r\nA  SH                {D}\\b.log\r\n", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM },
        { L"-h -s -a b.log", 0, "", "", L"b.log", FILE_ATTRIBUTE_NORMAL },
        { L"+A b.log", 0, "", "", L"b.log", FILE_ATTRIBUTE_ARCHIVE },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestLink(VOID)
{
    static const ATTRIB_TEST Tests[] =
    {
        { L"lnk.txt", 0, "A                    {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"/l lnk.txt", 0, "A                    {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"+h /l lnk.txt", 0, "", "", L"lnk.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_REPARSE_POINT },
        { L"a.txt", 0, "A                    {D}\\a.txt\r\n", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
        { L"/l lnk.txt", 0, "A   H                {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"lnk.txt", 0, "A                    {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"-h /l lnk.txt", 0, "", "", L"lnk.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_REPARSE_POINT },
        { L"+r lnk.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_READONLY },
        { L"lnk.txt", 0, "A    R               {D}\\lnk.txt\r\n", "", L"lnk.txt", FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_REPARSE_POINT },
        { L"/l lnk.txt", 0, "A                    {D}\\lnk.txt\r\n", "", NULL, 0 },
        { L"-r lnk.txt", 0, "", "", L"a.txt", FILE_ATTRIBUTE_ARCHIVE },
    };

    if (!CreateSymbolicLinkW(L"lnk.txt", L"a.txt", 0))
    {
        skip("Cannot create a symbolic link: %lu\n", GetLastError());
        return;
    }
    RunCases(Tests, ARRAYSIZE(Tests));
    ok(DeleteFileW(L"lnk.txt"), "Cannot delete lnk.txt: %lu\n", GetLastError());
}

static VOID
TestHelp(VOID)
{
    static const PCSTR Lines[] =
    {
        "\r\nATTRIB [+R | -R] [+A | -A] [+S | -S] [+H | -H] [+O | -O] [+I | -I] [+X | -X] [+P | -P] [+U | -U]\r\n",
        "\r\n       [drive:][path][filename] [/S [/D]] [/L]\r\n",
        "\r\n  +   ", "\r\n  -   ", "\r\n  R   ", "\r\n  A   ", "\r\n  S   ", "\r\n  H   ", "\r\n  O   ",
        "\r\n  I   ", "\r\n  X   ", "\r\n  V   ", "\r\n  P   ", "\r\n  U   ", "\r\n  B   ",
        "\r\n  [drive:][path][filename]\r\n", "\r\n  /S  ", "\r\n  /D  ", "\r\n  /L  ",
    };
    DWORD Result;
    ULONG Index;

    Result = RunTool(L"attrib", L"/?", NULL);
    ok(Result == 0, "attrib /? returned %lu\n", Result);
    ok(!Errors[0], "attrib /? reported '%s'\n", Visible(1, Errors));
    if (!IsEnglish())
        return;
    for (Index = 0; Index < ARRAYSIZE(Lines); ++Index)
        ok(strstr(Output, Lines[Index]) != NULL, "attrib /? lacks '%s'\n", Visible(0, Lines[Index]));
    ok(OutputLength >= 2 && !strcmp(Output + OutputLength - 2, "\r\n"), "attrib /? does not end its last line\n");
}

START_TEST(attrib)
{
    WCHAR Folder[MAX_PATH];

    if (!CreateTestFolder(Folder))
        return;
    WideCharToMultiByte(CP_ACP, 0, Folder, -1, Folder8, sizeof(Folder8), NULL, NULL);
    EnterTestFolder(Folder);
    CreateTestFile(Folder, L"a.txt", "a\r\n");
    CreateTestFile(Folder, L"b.log", "b\r\n");
    CreateTestFile(Folder, L"sub", NULL);
    CreateTestFile(Folder, L"sub\\c.txt", "c\r\n");
    CreateTestFile(Folder, L"sub\\deep", NULL);
    CreateTestFile(Folder, L"sub\\deep\\d.log", "d\r\n");
    CreateTestFile(Folder, L"sub\\x.log", "x\r\n");
    CreateTestFile(Folder, L"zz", NULL);
    CreateTestFile(Folder, L"zz\\e.log", "e\r\n");
    SetAttributes(L"a.txt", FILE_ATTRIBUTE_ARCHIVE);
    SetAttributes(L"b.log", FILE_ATTRIBUTE_ARCHIVE);
    SetAttributes(L"sub\\c.txt", FILE_ATTRIBUTE_ARCHIVE);
    SetAttributes(L"sub", FILE_ATTRIBUTE_DIRECTORY);

    TestListing();
    TestLink();
    TestHelp();

    SetAttributes(L"a.txt", FILE_ATTRIBUTE_NORMAL);
    SetAttributes(L"sub", FILE_ATTRIBUTE_NORMAL);
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
