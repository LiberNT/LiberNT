/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output, prompts and exit codes of the comp command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

typedef struct _COMP_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} COMP_TEST;

static WCHAR Folder[MAX_PATH];
static CHAR Shown[2][8192];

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

static VOID
RunCases(const COMP_TEST *Tests, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const COMP_TEST *Test = &Tests[Index];
        DWORD Result;
        BOOL Ended;

        Ended = RunToolBounded(L"comp", Test->Arguments, Test->Input, FALSE, &Result);
        ok(Ended, "%lu: comp %ls did not end\n", Index, Test->Arguments);
        ok(Result == Test->Result, "%lu: comp %ls returned %lu\n", Index, Test->Arguments, Result);
        if (IsEnglish())
        {
            ok(!strcmp(Output, Test->Output), "%lu: comp %ls wrote '%s'\n", Index, Test->Arguments,
               Visible(0, Output));
            ok(!strcmp(Errors, Test->Errors), "%lu: comp %ls reported '%s'\n", Index, Test->Arguments,
               Visible(1, Errors));
        }
    }
}

static VOID
TestCompare(VOID)
{
    static const COMP_TEST Tests[] =
    {
        { L"same1.txt same2.txt /M", NULL, 0, "Comparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"same1.txt same2.txt", "n\r\n", 0,
          "Comparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\nn\r\n",
          "Compare more files (Y/N) ? " },
        { L"same1.txt same2.txt", "", 2,
          "Comparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\nUnexpected end of file\r\n\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: " },
        { L"same1.txt one.txt /M", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\n",
          "" },
        { L"same1.txt one.txt /M /D", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 97\r\n"
          "file2 = 65\r\n",
          "" },
        { L"same1.txt one.txt /M /A", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = a\r\nfile2 = A\r\n",
          "" },
        { L"same1.txt one.txt /M /L", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\nfile1 = 61\r\nfile2 = 41\r\n",
          "" },
        { L"same1.txt one.txt /M /C", NULL, 0, "Comparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"same1.txt long.txt /M", NULL, 1,
          "Comparing same1.txt and long.txt...\r\nFiles are different sizes.\r\n\r\n",
          "" },
        { L"many1.txt many2.txt /M", NULL, 1,
          "Comparing many1.txt and many2.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 30\r\n"
          "file2 = 61\r\nCompare error at OFFSET 1\r\nfile1 = 31\r\nfile2 = 62\r\n"
          "Compare error at OFFSET 2\r\nfile1 = 32\r\nfile2 = 63\r\nCompare error at OFFSET 3\r\n"
          "file1 = 33\r\nfile2 = 64\r\nCompare error at OFFSET 4\r\nfile1 = 34\r\nfile2 = 65\r\n"
          "Compare error at OFFSET 5\r\nfile1 = 35\r\nfile2 = 66\r\nCompare error at OFFSET 6\r\n"
          "file1 = 36\r\nfile2 = 67\r\nCompare error at OFFSET 7\r\nfile1 = 37\r\nfile2 = 68\r\n"
          "Compare error at OFFSET 8\r\nfile1 = 38\r\nfile2 = 69\r\nCompare error at OFFSET 9\r\n"
          "file1 = 39\r\nfile2 = 6A\r\n10 mismatches - ending compare\r\n\r\n",
          "" },
        { L"lines1.txt lines2.txt /M /L", NULL, 1,
          "Comparing lines1.txt and lines2.txt...\r\nCompare error at LINE 2\r\nfile1 = 6C\r\n"
          "file2 = 58\r\n",
          "" },
        { L"lines1.txt lines2.txt /M /N=1", NULL, 0,
          "Comparing lines1.txt and lines2.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"lines1.txt lines3.txt /M /N=3", NULL, 2,
          "Comparing lines1.txt and lines3.txt...\r\n\r\nFile2 only has 2 lines\r\n\r\n",
          "" },
        { L"lines1.txt lines2.txt /M /N=x", NULL, 2, "Invalid switch - /N=x\r\n\r\n", "" },
        { L"lines1.txt lines2.txt /M /N", NULL, 1,
          "Format for /n switch is /n=XXXX\r\nComparing lines1.txt and lines2.txt...\r\n"
          "Compare error at OFFSET 4\r\nfile1 = 6C\r\nfile2 = 58\r\n",
          "" },
        { L"same1.txt same2.txt /M /Q", NULL, 2, "Invalid switch - /Q\r\n\r\n", "" },
        { L"missing.txt same2.txt /M", NULL, 2, "Can't find/open file: missing.txt\r\n\r\n", "" },
        { L"same1.txt missing.txt /M", NULL, 2,
          "Comparing same1.txt and missing.txt...\r\nCan't find/open file: missing.txt\r\n\r\n",
          "" },
        { L"w1\\*.txt w2 /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"w1\\*.txt w2\\*.txt /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"same1.txt w2 /M", NULL, 2,
          "Comparing same1.txt and w2\\same1.txt...\r\nCan't find/open file: w2\\same1.txt\r\n\r\n",
          "" },
        { L"", "same1.txt\r\nsame2.txt\r\n\r\nn\r\n", 0,
          "same1.txt\r\nsame2.txt\r\n\r\nComparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\n"
          "n\r\n",
          "Name of first file to compare: Name of second file to compare: Option: "
          "Compare more files (Y/N) ? " },
        { L"same1.txt", "same2.txt\r\n\r\nn\r\n", 0,
          "same2.txt\r\n\r\nComparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\nn\r\n",
          "Name of second file to compare: Option: Compare more files (Y/N) ? " },
        { L"same1.txt one.txt", "y\r\nsame1.txt\r\nsame2.txt\r\n\r\nn\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\ny\r\nsame1.txt\r\nsame2.txt\r\n\r\nComparing same1.txt and same2.txt...\r\n"
          "Files compare OK\r\n\r\nn\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: Name of second file to compare: "
          "Option: Compare more files (Y/N) ? " },
        { L"same1.txt same2.txt extra.txt /M", NULL, 2, "Bad command line syntax\r\n\r\n", "" },
        { L"/d same1.txt one.txt /m", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 97\r\n"
          "file2 = 65\r\n",
          "" },
        { L"same1.txt one.txt /M /A /D", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = a\r\nfile2 = A\r\n",
          "" },
        { L"/N=1 lines1.txt lines2.txt /M", NULL, 0,
          "Comparing lines1.txt and lines2.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"many1.txt many2.txt /M /L", NULL, 1,
          "Comparing many1.txt and many2.txt...\r\nCompare error at LINE 1\r\nfile1 = 30\r\n"
          "file2 = 61\r\nCompare error at LINE 1\r\nfile1 = 31\r\nfile2 = 62\r\n"
          "Compare error at LINE 1\r\nfile1 = 32\r\nfile2 = 63\r\nCompare error at LINE 1\r\n"
          "file1 = 33\r\nfile2 = 64\r\nCompare error at LINE 1\r\nfile1 = 34\r\nfile2 = 65\r\n"
          "Compare error at LINE 1\r\nfile1 = 35\r\nfile2 = 66\r\nCompare error at LINE 1\r\n"
          "file1 = 36\r\nfile2 = 67\r\nCompare error at LINE 1\r\nfile1 = 37\r\nfile2 = 68\r\n"
          "Compare error at LINE 1\r\nfile1 = 38\r\nfile2 = 69\r\nCompare error at LINE 1\r\n"
          "file1 = 39\r\nfile2 = 6A\r\n10 mismatches - ending compare\r\n\r\n",
          "" },
        { L"same1.txt one.txt /M /OFF", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\n",
          "" },
        { L"same1.txt one.txt /M /OFFLINE", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\n",
          "" },
        { L"empty.txt empty2.txt /M", NULL, 0,
          "Comparing empty.txt and empty2.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"lines1.txt lines2.txt /M /L /A", NULL, 1,
          "Comparing lines1.txt and lines2.txt...\r\nCompare error at LINE 2\r\nfile1 = l\r\n"
          "file2 = X\r\n",
          "" },
        { L"lines1.txt lines2.txt /M /N=0", NULL, 1,
          "Comparing lines1.txt and lines2.txt...\r\nCompare error at OFFSET 4\r\nfile1 = 6C\r\n"
          "file2 = 58\r\n",
          "" },
        { L"lines1.txt lines2.txt /M /n=2", NULL, 1,
          "Comparing lines1.txt and lines2.txt...\r\nCompare error at LINE 2\r\nfile1 = 6C\r\n"
          "file2 = 58\r\n",
          "" },
        { L"lines3.txt lines1.txt /M /N=3", NULL, 2,
          "Comparing lines3.txt and lines1.txt...\r\n\r\nFile1 only has 2 lines\r\n\r\n",
          "" },
        { L"same1.txt", "\r\n\r\nn\r\n", 2,
          "\r\n\r\nCan't find/open file: \r\n\r\nn\r\n",
          "Name of second file to compare: Option: Compare more files (Y/N) ? " },
    };

    CreateTestFile(Folder, L"same1.txt", "alpha\r\nbeta\r\n");
    CreateTestFile(Folder, L"same2.txt", "alpha\r\nbeta\r\n");
    CreateTestFile(Folder, L"one.txt", "alpha\r\nbetA\r\n");
    CreateTestFile(Folder, L"long.txt", "short");
    CreateTestFile(Folder, L"many1.txt", "0123456789AB");
    CreateTestFile(Folder, L"many2.txt", "abcdefghijkl");
    CreateTestFile(Folder, L"lines1.txt", "l1\r\nl2\r\nl3\r\n");
    CreateTestFile(Folder, L"lines2.txt", "l1\r\nX2\r\nl3\r\n");
    CreateTestFile(Folder, L"lines3.txt", "l1\r\nl2\r\n");
    CreateTestFile(Folder, L"empty.txt", "");
    CreateTestFile(Folder, L"empty2.txt", "");
    CreateTestFile(Folder, L"w1", NULL);
    CreateTestFile(Folder, L"w1\\x.txt", "x\r\n");
    CreateTestFile(Folder, L"w1\\y.txt", "y\r\n");
    CreateTestFile(Folder, L"w2", NULL);
    CreateTestFile(Folder, L"w2\\x.txt", "x\r\n");
    CreateTestFile(Folder, L"w2\\y.txt", "Y\r\n");
    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestSetsAndAnswers(VOID)
{
    static const COMP_TEST Tests[] =
    {
        { L"-d same1.txt one.txt /M", NULL, 2, "Bad command line syntax\r\n\r\n", "" },
        { L"w1\\*.txt w2\\*.dat /M", NULL, 2,
          "Comparing w1\\x.txt and w2\\x.dat...\r\nCan't find/open file: w2\\x.dat\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.dat...\r\nCan't find/open file: w2\\y.dat\r\n\r\n",
          "" },
        { L"w1\\x.txt w2\\*.dat /M", NULL, 2,
          "Comparing w1\\x.txt and w2\\x.dat...\r\nCan't find/open file: w2\\x.dat\r\n\r\n",
          "" },
        { L"w1\\*.txt w2\\?.txt /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"nomatch*.txt same1.txt /M", NULL, 2, "Can't find/open file: nomatch*.txt\r\n\r\n", "" },
        { L"off.txt same2.txt /M", NULL, 2,
          "Files with offline attribute were skipped.\r\nUse /OFFLINE for not skipping such files.\r\n",
          "" },
        { L"off.txt same2.txt /M /OFF", NULL, 0, "Comparing off.txt and same2.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"w1\\*.txt off\\*.txt /M", NULL, 2,
          "Comparing w1\\x.txt and off\\x.txt...\r\nComparing w1\\y.txt and off\\y.txt...\r\n"
          "Files compare OK\r\n\r\nFiles with offline attribute were skipped.\r\n"
          "Use /OFFLINE for not skipping such files.\r\n",
          "" },
        { L"", "same1.txt\r\none.txt\r\n/A\r\nn\r\n", 2,
          "same1.txt\r\none.txt\r\n/A\r\nn\r\nBad command line syntax\r\n\r\n",
          "Name of first file to compare: Name of second file to compare: Option: Option: " },
        { L"missing.txt same1.txt", "y\r\nsame1.txt\r\none.txt\r\n\r\nn\r\n", 2,
          "Can't find/open file: missing.txt\r\n\r\ny\r\nsame1.txt\r\none.txt\r\n\r\n"
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\nn\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: Name of second file to compare: "
          "Option: Compare more files (Y/N) ? " },
        { L"same1.txt one.txt", "y\r\nmissing.txt\r\nsame1.txt\r\n\r\nn\r\n", 2,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\ny\r\nmissing.txt\r\nsame1.txt\r\n\r\nCan't find/open file: missing.txt\r\n\r\n"
          "n\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: Name of second file to compare: "
          "Option: Compare more files (Y/N) ? " },
        { L"same1.txt one.txt", "x\r\nn\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\nx\r\nn\r\n",
          "Compare more files (Y/N) ? Compare more files (Y/N) ? " },
        { L"same1.txt one.txt", "N\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\nN\r\n",
          "Compare more files (Y/N) ? " },
        { L"same1.txt one.txt", "no\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\nno\r\n",
          "Compare more files (Y/N) ? " },
        { L"tab1.txt tab2.txt /M /A", NULL, 1,
          "Comparing tab1.txt and tab2.txt...\r\nCompare error at OFFSET 1\r\nfile1 = \t\r\n"
          "file2 = \n\r\n",
          "" },
        { L"same1.txt one.txt /M /N=1", NULL, 0, "Comparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"same1.txt one.txt /M /N=-1", NULL, 2, "Bad numeric argument:\r\n/N=-1\r\n\r\n", "" },
        { L"same1.txt same1.txt /M", NULL, 0, "Comparing same1.txt and same1.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"same1.txt .\\ /M", NULL, 0, "Comparing same1.txt and .\\same1.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"w1 w2 /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"w1\\ w2 /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"w1\\x.txt w2\\ /M", NULL, 0, "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"lines1.txt lines2.txt /M /L /N=3", NULL, 1,
          "Comparing lines1.txt and lines2.txt...\r\nCompare error at LINE 2\r\nfile1 = 6C\r\n"
          "file2 = 58\r\n",
          "" },
        { L"many1.txt many2.txt /M /A /L", NULL, 1,
          "Comparing many1.txt and many2.txt...\r\nCompare error at LINE 1\r\nfile1 = 0\r\nfile2 = a\r\n"
          "Compare error at LINE 1\r\nfile1 = 1\r\nfile2 = b\r\nCompare error at LINE 1\r\nfile1 = 2\r\n"
          "file2 = c\r\nCompare error at LINE 1\r\nfile1 = 3\r\nfile2 = d\r\nCompare error at LINE 1\r\n"
          "file1 = 4\r\nfile2 = e\r\nCompare error at LINE 1\r\nfile1 = 5\r\nfile2 = f\r\n"
          "Compare error at LINE 1\r\nfile1 = 6\r\nfile2 = g\r\nCompare error at LINE 1\r\nfile1 = 7\r\n"
          "file2 = h\r\nCompare error at LINE 1\r\nfile1 = 8\r\nfile2 = i\r\nCompare error at LINE 1\r\n"
          "file1 = 9\r\nfile2 = j\r\n10 mismatches - ending compare\r\n\r\n",
          "" },
        { L"big1.bin big2.bin /M", NULL, 1,
          "Comparing big1.bin and big2.bin...\r\nCompare error at OFFSET 12A\r\nfile1 = 2A\r\n"
          "file2 = FF\r\n",
          "" },
        { L"same1.txt one.txt /M /C /A", NULL, 0,
          "Comparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"same1.txt", NULL, 2, "Unexpected end of file\r\n\r\n", "Name of second file to compare: " },
        { L"same1.txt one.txt", "\r\n", 2,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\n\r\nUnexpected end of file\r\n\r\n",
          "Compare more files (Y/N) ? Compare more files (Y/N) ? Name of first file to compare: " },
        { L"/M", "same1.txt\r\nsame2.txt\r\n\r\n", 0,
          "same1.txt\r\nsame2.txt\r\nComparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\n",
          "Name of first file to compare: Name of second file to compare: " },
        { L"same1.txt one.txt /N=2 /M", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\nfile1 = 61\r\nfile2 = 41\r\n",
          "" },
        { L"lf1.txt lf2.txt /M /N=2", NULL, 1,
          "Comparing lf1.txt and lf2.txt...\r\nCompare error at LINE 1\r\nfile1 = 6C\r\nfile2 = 58\r\n",
          "" },
        { L"lf1.txt lf2.txt /M /L", NULL, 1,
          "Comparing lf1.txt and lf2.txt...\r\nCompare error at LINE 1\r\nfile1 = 6C\r\nfile2 = 58\r\n",
          "" },
    };
    BYTE Big[300];
    HANDLE File;
    DWORD Written;
    ULONG Index;

    CreateTestFile(Folder, L"off.txt", "alpha\r\nbeta\r\n");
    SetFileAttributesW(L"off.txt", FILE_ATTRIBUTE_OFFLINE);
    CreateTestFile(Folder, L"off", NULL);
    CreateTestFile(Folder, L"off\\x.txt", "x\r\n");
    CreateTestFile(Folder, L"off\\y.txt", "y\r\n");
    SetFileAttributesW(L"off\\x.txt", FILE_ATTRIBUTE_OFFLINE);
    CreateTestFile(Folder, L"tab1.txt", "a\tb\r\n");
    CreateTestFile(Folder, L"tab2.txt", "a\nb\r\n");
    CreateTestFile(Folder, L"lf1.txt", "l1\nl2\nl3\n");
    CreateTestFile(Folder, L"lf2.txt", "l1\nl2\nX3\n");
    for (Index = 0; Index < ARRAYSIZE(Big); ++Index)
        Big[Index] = (BYTE)Index;
    File = CreateFileW(L"big1.bin", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(File, Big, sizeof(Big), &Written, NULL);
    CloseHandle(File);
    Big[0x12A] = 0xFF;
    File = CreateFileW(L"big2.bin", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(File, Big, sizeof(Big), &Written, NULL);
    CloseHandle(File);
    RunCases(Tests, ARRAYSIZE(Tests));
    SetFileAttributesW(L"off.txt", FILE_ATTRIBUTE_NORMAL);
    SetFileAttributesW(L"off\\x.txt", FILE_ATTRIBUTE_NORMAL);
}

static VOID
TestCountsAndLineEnds(VOID)
{
    static const COMP_TEST Tests[] =
    {
        { L"off.txt same2.txt", "n\r\n", 2,
          "Files with offline attribute were skipped.\r\nUse /OFFLINE for not skipping such files.\r\n"
          "n\r\n",
          "Compare more files (Y/N) ? " },
        { L"same1.txt /A", "same2.txt\r\n\r\nn\r\n", 0,
          "same2.txt\r\nComparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\n\r\nn\r\n",
          "Name of second file to compare: Compare more files (Y/N) ? Compare more files (Y/N) ? " },
        { L"same1.txt one.txt /A", "y\r\nsame1.txt\r\none.txt\r\n\r\nn\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = a\r\nfile2 = A\r\n"
          "y\r\nsame1.txt\r\none.txt\r\n\r\nComparing same1.txt and one.txt...\r\n"
          "Compare error at OFFSET A\r\nfile1 = a\r\nfile2 = A\r\nn\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: Name of second file to compare: "
          "Option: Compare more files (Y/N) ? " },
        { L"same1.txt one.txt /M /N=1x", NULL, 2, "Invalid switch - /N=1x\r\n\r\n", "" },
        { L"same1.txt one.txt /M /N=", NULL, 2, "Invalid switch - /N=\r\n\r\n", "" },
        { L"same1.txt one.txt /M /N=+1", NULL, 2, "Bad numeric argument:\r\n/N=+1\r\n\r\n", "" },
        { L"same1.txt one.txt /M /N=02", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\nfile1 = 61\r\nfile2 = 41\r\n",
          "" },
        { L"same1.txt one.txt /M /N=4294967296", NULL, 2, "Invalid switch - /N=4294967296\r\n\r\n", "" },
        { L"lo1.bin lo2.bin /M", NULL, 1,
          "Comparing lo1.bin and lo2.bin...\r\nCompare error at OFFSET 0\r\nfile1 = 5\r\nfile2 = F\r\n",
          "" },
        { L"lo1.bin lo2.bin /M /D", NULL, 1,
          "Comparing lo1.bin and lo2.bin...\r\nCompare error at OFFSET 0\r\nfile1 = 5\r\nfile2 = 15\r\n",
          "" },
        { L"cr1.txt cr2.txt /M /L", NULL, 1,
          "Comparing cr1.txt and cr2.txt...\r\nCompare error at LINE 3\r\nfile1 = 58\r\nfile2 = 6C\r\n",
          "" },
        { L"mix1.txt mix2.txt /M /L", NULL, 1,
          "Comparing mix1.txt and mix2.txt...\r\nCompare error at LINE 2\r\nfile1 = 58\r\nfile2 = 6C\r\n",
          "" },
        { L"same1.txt one.txt /M /D /A", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = a\r\nfile2 = A\r\n",
          "" },
        { L"", "same1.txt\r\none.txt\r\n/Q\r\n\r\nn\r\n", 2,
          "same1.txt\r\none.txt\r\n/Q\r\nInvalid switch - /Q\r\n\r\n",
          "Name of first file to compare: Name of second file to compare: Option: " },
        { L"same1.txt one.txt", "Y\r\nsame1.txt\r\none.txt\r\n/D\r\n\r\nn\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\nY\r\nsame1.txt\r\none.txt\r\n/D\r\n\r\nComparing same1.txt and one.txt...\r\n"
          "Compare error at OFFSET A\r\nfile1 = 97\r\nfile2 = 65\r\nn\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: Name of second file to compare: "
          "Option: Option: Compare more files (Y/N) ? " },
        { L"many1.txt many2.txt", "n\r\n", 1,
          "Comparing many1.txt and many2.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 30\r\n"
          "file2 = 61\r\nCompare error at OFFSET 1\r\nfile1 = 31\r\nfile2 = 62\r\n"
          "Compare error at OFFSET 2\r\nfile1 = 32\r\nfile2 = 63\r\nCompare error at OFFSET 3\r\n"
          "file1 = 33\r\nfile2 = 64\r\nCompare error at OFFSET 4\r\nfile1 = 34\r\nfile2 = 65\r\n"
          "Compare error at OFFSET 5\r\nfile1 = 35\r\nfile2 = 66\r\nCompare error at OFFSET 6\r\n"
          "file1 = 36\r\nfile2 = 67\r\nCompare error at OFFSET 7\r\nfile1 = 37\r\nfile2 = 68\r\n"
          "Compare error at OFFSET 8\r\nfile1 = 38\r\nfile2 = 69\r\nCompare error at OFFSET 9\r\n"
          "file1 = 39\r\nfile2 = 6A\r\n10 mismatches - ending compare\r\n\r\nn\r\n",
          "Compare more files (Y/N) ? " },
        { L"\"same1.txt\" \"same2.txt\" /M", NULL, 0,
          "Comparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"same1.txt nosuchdir\\ /M", NULL, 2,
          "Comparing same1.txt and nosuchdir\\...\r\nCan't find/open file: nosuchdir\\\r\n\r\n",
          "" },
        { L"/M same1.txt same2.txt", NULL, 0, "Comparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"empty w2 /M", NULL, 2, "Can't find/open file: empty\\*.*\r\n\r\n", "" },
        { L"w1\\*.txt same1.txt /M", NULL, 1,
          "Comparing w1\\x.txt and same1.txt...\r\nFiles are different sizes.\r\n\r\n"
          "Comparing w1\\y.txt and same1.txt...\r\nFiles are different sizes.\r\n\r\n",
          "" },
        { L"same1.txt one.txt /M /N=1 /N=2", NULL, 2, "Invalid switch - /N=2\r\n\r\n", "" },
        { L"lines1.txt lines3.txt /M", NULL, 1,
          "Comparing lines1.txt and lines3.txt...\r\nFiles are different sizes.\r\n\r\n",
          "" },
        { L"lines1.txt lines3.txt /M /N=2", NULL, 0,
          "Comparing lines1.txt and lines3.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"same1.txt one.txt /M /a /l /c", NULL, 0,
          "Comparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"same1.txt", "one.txt\r\n/L\r\n\r\nn\r\n", 1,
          "one.txt\r\n/L\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\n"
          "file1 = 61\r\nfile2 = 41\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n/M\r\n\r\n", 1,
          "one.txt\r\n/M\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = 61\r\nfile2 = 41\r\n",
          "Name of second file to compare: Option: Option: " },
        { L"same1.txt", "one.txt\r\n/A /D\r\n\r\nn\r\n", 1,
          "one.txt\r\n/A /D\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = a\r\nfile2 = A\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
    };
    BYTE Low[1];
    HANDLE File;
    DWORD Written;

    CreateTestFile(Folder, L"empty", NULL);
    CreateTestFile(Folder, L"cr1.txt", "l1\rl2\rX3\r");
    CreateTestFile(Folder, L"cr2.txt", "l1\rl2\rl3\r");
    CreateTestFile(Folder, L"mix1.txt", "l1\r\nl2\nX3\r\n");
    CreateTestFile(Folder, L"mix2.txt", "l1\r\nl2\nl3\r\n");
    Low[0] = 0x05;
    File = CreateFileW(L"lo1.bin", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(File, Low, sizeof(Low), &Written, NULL);
    CloseHandle(File);
    Low[0] = 0x0F;
    File = CreateFileW(L"lo2.bin", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(File, Low, sizeof(Low), &Written, NULL);
    CloseHandle(File);
    SetFileAttributesW(L"off.txt", FILE_ATTRIBUTE_OFFLINE);
    RunCases(Tests, ARRAYSIZE(Tests));
    SetFileAttributesW(L"off.txt", FILE_ATTRIBUTE_NORMAL);
}

static VOID
TestRepeatedSwitches(VOID)
{
    static const COMP_TEST Tests[] =
    {
        { L"same1.txt one.txt /M /N=2147483647", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\nfile1 = 61\r\nfile2 = 41\r\n",
          "" },
        { L"same1.txt one.txt /M /N=2147483648", NULL, 2, "Invalid switch - /N=2147483648\r\n\r\n", "" },
        { L"same1.txt one.txt /M /N=4294967295", NULL, 2, "Invalid switch - /N=4294967295\r\n\r\n", "" },
        { L"same1.txt one.txt /M /A /A", NULL, 2, "Invalid switch - /A\r\n\r\n", "" },
        { L"same1.txt one.txt /M /M", NULL, 2, "Invalid switch - /M\r\n\r\n", "" },
        { L"same1.txt one.txt /M /D /D", NULL, 2, "Invalid switch - /D\r\n\r\n", "" },
        { L"same1.txt one.txt /M /OFF /OFFLINE", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\n",
          "" },
        { L"same1.txt one.txt /M /L /L", NULL, 2, "Invalid switch - /L\r\n\r\n", "" },
        { L"same1.txt one.txt /M /C /C", NULL, 2, "Invalid switch - /C\r\n\r\n", "" },
        { L"same1.txt one.txt /N=1", "y\r\nsame1.txt\r\none.txt\r\n/N=2\r\n\r\nn\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\ny\r\nsame1.txt\r\none.txt\r\n"
          "/N=2\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\nfile1 = 61\r\n"
          "file2 = 41\r\nn\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: Name of second file to compare: "
          "Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt one.txt", "y\r\nsame1.txt\r\none.txt\r\n/N=2\r\n/N=3\r\n\r\nn\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\ny\r\nsame1.txt\r\none.txt\r\n/N=2\r\n/N=3\r\n\r\n"
          "Comparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\nfile1 = 61\r\nfile2 = 41\r\n"
          "n\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: Name of second file to compare: "
          "Option: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt one.txt /M /off", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\n",
          "" },
        { L"same1.txt one.txt /M /OFFL", NULL, 2, "Invalid switch - /OFFL\r\n\r\n", "" },
        { L"nosuch\\ same1.txt /M", NULL, 2, "Can't find/open file: nosuch\\\r\n\r\n", "" },
        { L"same1.txt one.txt /OFF", "n\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\nn\r\n",
          "Compare more files (Y/N) ? " },
        { L"many1.txt many2.txt /M /N=1", NULL, 1,
          "Comparing many1.txt and many2.txt...\r\nCompare error at LINE 1\r\nfile1 = 30\r\n"
          "file2 = 61\r\nCompare error at LINE 1\r\nfile1 = 31\r\nfile2 = 62\r\n"
          "Compare error at LINE 1\r\nfile1 = 32\r\nfile2 = 63\r\nCompare error at LINE 1\r\n"
          "file1 = 33\r\nfile2 = 64\r\nCompare error at LINE 1\r\nfile1 = 34\r\nfile2 = 65\r\n"
          "Compare error at LINE 1\r\nfile1 = 35\r\nfile2 = 66\r\nCompare error at LINE 1\r\n"
          "file1 = 36\r\nfile2 = 67\r\nCompare error at LINE 1\r\nfile1 = 37\r\nfile2 = 68\r\n"
          "Compare error at LINE 1\r\nfile1 = 38\r\nfile2 = 69\r\nCompare error at LINE 1\r\n"
          "file1 = 39\r\nfile2 = 6A\r\n10 mismatches - ending compare\r\n\r\n",
          "" },
        { L"same1.txt one.txt /M /", NULL, 2, "Invalid switch - /\r\n\r\n", "" },
        { L"same1.txt one.txt /M /n=1", NULL, 0, "Comparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"same1.txt one.txt /M /N:1", NULL, 2, "Invalid switch - /N:1\r\n\r\n", "" },
        { L"same1.txt one.txt /M /N=1 /L", NULL, 0,
          "Comparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
WriteBytes(PCWSTR Name, BYTE Value)
{
    HANDLE File;
    DWORD Written;

    File = CreateFileW(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(File, &Value, sizeof(Value), &Written, NULL);
    CloseHandle(File);
}

static VOID
TestLineTotalsAndNames(VOID)
{
    static const COMP_TEST Tests[] =
    {
        { L"same1.txt long.txt /M /L", NULL, 1,
          "Comparing same1.txt and long.txt...\r\nFiles are different sizes.\r\n\r\n",
          "" },
        { L"lines1.txt lines2.txt /M /N=5", NULL, 1,
          "Comparing lines1.txt and lines2.txt...\r\nCompare error at LINE 2\r\nfile1 = 6C\r\n"
          "file2 = 58\r\n",
          "" },
        { L"same1.txt same2.txt /M /N=5", NULL, 0,
          "Comparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"nl1.txt nl2.txt /M /N=5", NULL, 0, "Comparing nl1.txt and nl2.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"lf1.txt lf1.txt /M /N=5", NULL, 0, "Comparing lf1.txt and lf1.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"lines1.txt lines3.txt /M /N=5", NULL, 2,
          "Comparing lines1.txt and lines3.txt...\r\n\r\nFile2 only has 2 lines\r\n\r\n",
          "" },
        { L"", "same1.txt\r\none.txt\r\n/A /A\r\n\r\nn\r\n", 1,
          "same1.txt\r\none.txt\r\n/A /A\r\n\r\nComparing same1.txt and one.txt...\r\n"
          "Compare error at OFFSET A\r\nfile1 = a\r\nfile2 = A\r\nn\r\n",
          "Name of first file to compare: Name of second file to compare: Option: Option: "
          "Compare more files (Y/N) ? " },
        { L"", "same1.txt\r\none.txt\r\n/N=2 /N=3\r\n\r\nn\r\n", 2,
          "same1.txt\r\none.txt\r\n/N=2 /N=3\r\nBad numeric argument:\r\n2 /N=3\r\n\r\n",
          "Name of first file to compare: Name of second file to compare: Option: " },
        { L"same1.txt one.txt /A", "y\r\nsame1.txt\r\none.txt\r\n/A\r\n\r\nn\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = a\r\nfile2 = A\r\n"
          "y\r\nsame1.txt\r\none.txt\r\n/A\r\n\r\nComparing same1.txt and one.txt...\r\n"
          "Compare error at OFFSET A\r\nfile1 = a\r\nfile2 = A\r\nn\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: Name of second file to compare: "
          "Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt one.txt /M /N=-", NULL, 2, "Bad numeric argument:\r\n/N=-\r\n\r\n", "" },
        { L"same1.txt one.txt /M /N=-x", NULL, 2, "Invalid switch - /N=-x\r\n\r\n", "" },
        { L"same1.txt one.txt /M /N=1-", NULL, 0,
          "Comparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"w1\\*.txt w2\\a*b.txt /M", NULL, 2,
          "Comparing w1\\x.txt and w2\\a.txt...\r\nCan't find/open file: w2\\a.txt\r\n\r\n"
          "Comparing w1\\y.txt and w2\\a.txt...\r\nCan't find/open file: w2\\a.txt\r\n\r\n",
          "" },
        { L"w1\\*.txt w2\\* /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"w1\\*.txt w2\\x* /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\x.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 78\r\n",
          "" },
        { L"w1\\*.txt w2\\*x.txt /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"w1\\*.txt w2\\??.txt /M", NULL, 2,
          "w1\\x.txt      w2\\??.txt\r\nCould not expand second file name so as to match first\r\n\r\n",
          "" },
        { L"w1\\*.txt w2\\*.* /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"same?.txt same2.txt /M", NULL, 0,
          "Comparing same1.txt and same2.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing same2.txt and same2.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"\"sp ace.txt\" same1.txt /M", NULL, 0,
          "Comparing sp ace.txt and same1.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
        { L"w1\\* w2 /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"same1.txt one.txt", "n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\n",
          "Compare more files (Y/N) ? " },
        { L"hi1.bin hi2.bin /M /A", NULL, 1,
          "Comparing hi1.bin and hi2.bin...\r\nCompare error at OFFSET 0\r\nfile1 = T\r\nfile2 = A\r\n",
          "" },
        { L"z1.bin z2.bin /M /A", NULL, 1,
          "Comparing z1.bin and z2.bin...\r\nCompare error at OFFSET 0\r\nfile1 = \r\nfile2 = A\r\n",
          "" },
        { L"same1.txt one.txt", "yes\r\nsame1.txt\r\nsame2.txt\r\n\r\nn\r\n", 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\nfile1 = 61\r\n"
          "file2 = 41\r\nyes\r\nsame1.txt\r\nsame2.txt\r\n\r\nComparing same1.txt and same2.txt...\r\n"
          "Files compare OK\r\n\r\nn\r\n",
          "Compare more files (Y/N) ? Name of first file to compare: Name of second file to compare: "
          "Option: Compare more files (Y/N) ? " },
        { L"same1.txt \"\" /M", NULL, 2, "Can't find/open file: \r\n\r\n", "" },
        { L"w1\\*.txt w2\\*.*.* /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\y.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 59\r\n",
          "" },
        { L"w1\\*.zz w2 /M", NULL, 2, "Can't find/open file: w1\\*.zz\r\n\r\n", "" },
        { L"w1\\x.txt w2\\*x /M", NULL, 0, "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"w1\\*.txt w2\\x.txt /M", NULL, 1,
          "Comparing w1\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n"
          "Comparing w1\\y.txt and w2\\x.txt...\r\nCompare error at OFFSET 0\r\nfile1 = 79\r\n"
          "file2 = 78\r\n",
          "" },
        { L"same1.txt one.txt /M /N=5 /L", NULL, 1,
          "Comparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\nfile1 = 61\r\nfile2 = 41\r\n",
          "" },
        { L"empty.txt same1.txt /M /N=2", NULL, 2,
          "Comparing empty.txt and same1.txt...\r\n\r\nFile1 only has 0 lines\r\n\r\n",
          "" },
        { L"one.txt same1.txt /M /C", NULL, 0, "Comparing one.txt and same1.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"tab1.txt tab2.txt /M /C /L", NULL, 1,
          "Comparing tab1.txt and tab2.txt...\r\nCompare error at LINE 1\r\nfile1 = 9\r\nfile2 = A\r\n",
          "" },
    };

    CreateTestFile(Folder, L"sp ace.txt", "alpha\r\nbeta\r\n");
    CreateTestFile(Folder, L"nl1.txt", "a\r\nb");
    CreateTestFile(Folder, L"nl2.txt", "a\r\nb");
    WriteBytes(L"hi1.bin", 0xE9);
    WriteBytes(L"hi2.bin", 0x41);
    WriteBytes(L"z1.bin", 0x00);
    WriteBytes(L"z2.bin", 0x41);
    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestPromptOptions(VOID)
{
    static const COMP_TEST Tests[] =
    {
        { L"same1.txt", "one.txt\r\n/D /L\r\n\r\nn\r\n", 1,
          "one.txt\r\n/D /L\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = 97\r\nfile2 = 65\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n/L /D\r\n\r\nn\r\n", 1,
          "one.txt\r\n/L /D\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\n"
          "file1 = 61\r\nfile2 = 41\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n/A /Q\r\n\r\nn\r\n", 1,
          "one.txt\r\n/A /Q\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = a\r\nfile2 = A\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n/Ax\r\n\r\nn\r\n", 1,
          "one.txt\r\n/Ax\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = a\r\nfile2 = A\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n/N=2x\r\n\r\nn\r\n", 2,
          "one.txt\r\n/N=2x\r\nBad numeric argument:\r\n2x\r\n\r\n",
          "Name of second file to compare: Option: " },
        { L"same1.txt", "one.txt\r\n/n=2\r\n\r\nn\r\n", 1,
          "one.txt\r\n/n=2\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\n"
          "file1 = 61\r\nfile2 = 41\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n /D\r\n\r\nn\r\n", 2,
          "one.txt\r\n /D\r\nBad command line syntax\r\n\r\n",
          "Name of second file to compare: Option: " },
        { L"same1.txt", "one.txt\r\n/D/L\r\n\r\nn\r\n", 1,
          "one.txt\r\n/D/L\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at LINE 2\r\n"
          "file1 = 97\r\nfile2 = 65\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\nx /D\r\n\r\nn\r\n", 2,
          "one.txt\r\nx /D\r\nBad command line syntax\r\n\r\n",
          "Name of second file to compare: Option: " },
        { L"same1.txt", "one.txt\r\n/OFFLINEX\r\n\r\nn\r\n", 2,
          "one.txt\r\n/OFFLINEX\r\nInvalid switch - OFFLINEX\r\n\r\n",
          "Name of second file to compare: Option: " },
        { L"same1.txt", "one.txt\r\n/Mx\r\n\r\n", 1,
          "one.txt\r\n/Mx\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = 61\r\nfile2 = 41\r\n",
          "Name of second file to compare: Option: Option: " },
        { L"same1.txt", "one.txt\r\n/N=-1\r\n\r\nn\r\n", 2,
          "one.txt\r\n/N=-1\r\nInvalid switch - -1\r\n\r\n",
          "Name of second file to compare: Option: " },
        { L"same1.txt", "one.txt\r\n/N=\r\n\r\nn\r\n", 2,
          "one.txt\r\n/N=\r\nBad numeric argument:\r\n\r\n\r\n",
          "Name of second file to compare: Option: " },
        { L"same1.txt", "one.txt\r\n/N\r\n\r\nn\r\n", 1,
          "one.txt\r\n/N\r\nFormat for /n switch is /n=XXXX\r\n\r\nComparing same1.txt and one.txt...\r\n"
          "Compare error at OFFSET A\r\nfile1 = 61\r\nfile2 = 41\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n/D x\r\n\r\nn\r\n", 1,
          "one.txt\r\n/D x\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = 97\r\nfile2 = 65\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n/N=2 \r\n\r\nn\r\n", 2,
          "one.txt\r\n/N=2 \r\nBad numeric argument:\r\n2 \r\n\r\n",
          "Name of second file to compare: Option: " },
        { L"same1.txt", "one.txt\r\n/?\r\n\r\nn\r\n", 2,
          "one.txt\r\n/?\r\nInvalid switch - /?\r\n\r\n",
          "Name of second file to compare: Option: " },
        { L"same1.txt", "one.txt\r\n/d\r\n\r\nn\r\n", 1,
          "one.txt\r\n/d\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = 97\r\nfile2 = 65\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n/D\r\n/D\r\n\r\nn\r\n", 1,
          "one.txt\r\n/D\r\n/D\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = 97\r\nfile2 = 65\r\nn\r\n",
          "Name of second file to compare: Option: Option: Option: Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\r\n/C\r\n\r\nn\r\n", 0,
          "one.txt\r\n/C\r\n\r\nComparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\nn\r\n",
          "Name of second file to compare: Option: Option: Compare more files (Y/N) ? " },
        { L"nb1.txt lines1.txt /M /N=5", NULL, 2,
          "Comparing nb1.txt and lines1.txt...\r\n\r\nFile1 only has 1 lines\r\n\r\n",
          "" },
        { L"lines2.txt lines3.txt /M /N=5", NULL, 2,
          "Comparing lines2.txt and lines3.txt...\r\nCompare error at LINE 2\r\nfile1 = 58\r\n"
          "file2 = 6C\r\n\r\nFile2 only has 2 lines\r\n\r\n",
          "" },
        { L"w3\\* w2 /M", NULL, 0, "Comparing w3\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"w3 w2 /M", NULL, 0, "Comparing w3\\x.txt and w2\\x.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"\x00e9.txt same1.txt /M", NULL, 0, "Comparing \351.txt and same1.txt...\r\nFiles compare OK\r\n\r\n", "" },
        { L"", "\xe9.txt\r\nsame1.txt\r\n\r\nn\r\n", 2,
          "T.txt\r\nsame1.txt\r\n\r\nCan't find/open file: T.txt\r\n\r\nn\r\n",
          "Name of first file to compare: Name of second file to compare: Option: "
          "Compare more files (Y/N) ? " },
        { L"", "\x82.txt\r\nsame1.txt\r\n\r\nn\r\n", 0,
          "\351.txt\r\nsame1.txt\r\n\r\nComparing \351.txt and same1.txt...\r\nFiles compare OK\r\n\r\n"
          "n\r\n",
          "Name of first file to compare: Name of second file to compare: Option: "
          "Compare more files (Y/N) ? " },
        { L"same1.txt", "one.txt\n\nn\n", 1,
          "one.txt\r\n\r\nComparing same1.txt and one.txt...\r\nCompare error at OFFSET A\r\n"
          "file1 = 61\r\nfile2 = 41\r\nn\r\n",
          "Name of second file to compare: Option: Compare more files (Y/N) ? " },
        { L"same1.txt one.txt /M /N=1 /C", NULL, 0,
          "Comparing same1.txt and one.txt...\r\nFiles compare OK\r\n\r\n",
          "" },
    };

    CreateTestFile(Folder, L"nb1.txt", "l1\r\nl2");
    CreateTestFile(Folder, L"w3", NULL);
    CreateTestFile(Folder, L"w3\\sub", NULL);
    CreateTestFile(Folder, L"w3\\x.txt", "x\r\n");
    CreateTestFile(Folder, L"\x00e9.txt", "alpha\r\nbeta\r\n");
    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestHelp(VOID)
{
    static const PCWSTR Arguments[] = { L"/?", L"same1.txt /?", L"same1.txt one.txt /M /?" };
    static const PCSTR Lines[] =
    {
        "\r\n\r\nCOMP [data1] [data2] [/D] [/A] [/L] [/N=number] [/C] [/OFF[LINE]] [/M]\r\n\r\n",
        "\r\n  data1      ", "\r\n  data2      ", "\r\n  /D         ", "\r\n  /A         ",
        "\r\n  /L         ", "\r\n  /N=number  ", "\r\n  /C         ", "\r\n  /OFF[LINE] ",
        "\r\n  /M         ",
    };
    DWORD Result;
    ULONG Index, Line;

    for (Index = 0; Index < ARRAYSIZE(Arguments); ++Index)
    {
        Result = RunTool(L"comp", Arguments[Index], NULL);
        ok(Result == 2, "comp %ls returned %lu\n", Arguments[Index], Result);
        ok(!Errors[0], "comp %ls reported '%s'\n", Arguments[Index], Visible(1, Errors));
        if (!IsEnglish())
            continue;
        for (Line = 0; Line < ARRAYSIZE(Lines); ++Line)
            ok(strstr(Output, Lines[Line]) != NULL, "comp %ls lacks '%s'\n", Arguments[Index],
               Visible(0, Lines[Line]));
        ok(OutputLength >= 2 && !strcmp(Output + OutputLength - 2, "\r\n"), "comp %ls does not end its last line\n",
           Arguments[Index]);
    }
}

START_TEST(comp)
{
    if (!CreateTestFolder(Folder))
        return;
    EnterTestFolder(Folder);
    TestCompare();
    TestSetsAndAnswers();
    TestCountsAndLineEnds();
    TestRepeatedSwitches();
    TestLineTotalsAndNames();
    TestPromptOptions();
    TestHelp();
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
