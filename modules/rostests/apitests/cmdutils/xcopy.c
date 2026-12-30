/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the messages of the xcopy command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

typedef struct _XCOPY_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} XCOPY_TEST;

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

static VOID
CheckHelp(VOID)
{
    static const PCSTR Switches[] =
    {
        "/A", "/M", "/D", "/EXCLUDE", "/P", "/S", "/E", "/W", "/C", "/I",
        "/Q", "/F", "/L", "/H", "/R", "/T", "/U", "/K", "/N", "/Y", "/-Y",
        "/Z"
    };
    BOOL Found[ARRAYSIZE(Switches)] = { FALSE };
    PSTR Line;
    PCSTR Option;
    SIZE_T Length;
    ULONG Index;
    DWORD Result;

    Result = RunTool(L"xcopy", L"/?", NULL);
    ok(Result == 0, "/? returned %lu\n", Result);
    ok(OutputLength != 0, "/? wrote nothing\n");
    ok(!Errors[0], "/? reported '%s'\n", Visible(0, Errors));
    if (!IsEnglish())
        return;

    /* Read the option at the start of each entry, ignoring examples in the prose. */
    for (Line = strtok(Output, "\r\n"); Line; Line = strtok(NULL, "\r\n"))
    {
        Option = Line + strspn(Line, " \t");
        if (*Option != '/')
            continue;
        Length = strcspn(Option, " \t:");
        for (Index = 0; Index < ARRAYSIZE(Switches); ++Index)
        {
            if (Length == strlen(Switches[Index]) && !strncmp(Option, Switches[Index], Length))
            {
                Found[Index] = TRUE;
                break;
            }
        }
        /* Windows has additional switches which LiberNT does not implement. */
        if (is_reactos())
            ok(Index < ARRAYSIZE(Switches), "help advertises unsupported switch '%.*s'\n", (int)Length, Option);
    }
    for (Index = 0; Index < ARRAYSIZE(Switches); ++Index)
        ok(Found[Index], "help omits %s\n", Switches[Index]);
}

static BOOL
Exists(PCWSTR Name)
{
    return GetFileAttributesW(Name) != INVALID_FILE_ATTRIBUTES;
}

static VOID
CheckOverwrite(PCWSTR Folder, PCWSTR Answer, PCSTR Echo, ULONG Copied)
{
    CHAR Expected[MAX_PATH * 2], Input[16];
    DWORD Result;

    WideCharToMultiByte(CP_ACP, 0, Answer, -1, Input, sizeof(Input), NULL, NULL);
    _snprintf(Expected, sizeof(Expected), "Overwrite %ls\\d2\\x.txt (Yes/No/All)? %s\r\n%lu File(s) copied\r\n", Folder, Echo, Copied);
    Expected[sizeof(Expected) - 1] = 0;
    Result = RunTool(L"xcopy", L"src\\x.txt d2\\ /q", Input);
    ok(Result == 0, "overwrite %s returned %lu\n", Echo, Result);
    if (!IsEnglish())
        return;
    ok(!strcmp(Output, Expected), "overwrite %s wrote '%s', expected '%s'\n", Echo, Visible(0, Output), Visible(1, Expected));
    ok(!strcmp(Errors, ""), "overwrite %s reported '%s'\n", Echo, Visible(0, Errors));
}

static VOID
CheckFullNames(PCWSTR Folder)
{
    CHAR Expected[MAX_PATH * 3];
    DWORD Result;

    _snprintf(Expected, sizeof(Expected), "%ls\\src\\x.txt -> %ls\\m6\\x.txt\r\n1 File(s) copied\r\n", Folder, Folder);
    Expected[sizeof(Expected) - 1] = 0;
    Result = RunTool(L"xcopy", L"src\\x.txt m6\\ /f", NULL);
    ok(Result == 0, "/f returned %lu\n", Result);
    if (!IsEnglish())
        return;
    ok(!strcmp(Output, Expected), "/f wrote '%s', expected '%s'\n", Visible(0, Output), Visible(1, Expected));
    ok(!strcmp(Errors, ""), "/f reported '%s'\n", Visible(0, Errors));
}

START_TEST(xcopy)
{
    static const XCOPY_TEST Tests[] =
    {
        { L"src d1 /e /i /q", NULL, 0, "2 File(s) copied\r\n", "" },
        { L"src\\x.txt d2\\ /q", NULL, 0, "1 File(s) copied\r\n", "" },
        { L"src\\x.txt d3\\", NULL, 0, "src\\x.txt\r\n1 File(s) copied\r\n", "" },
        { L"src d4 /s /i", NULL, 0, "src\\x.txt\r\nsrc\\sub\\y.txt\r\n2 File(s) copied\r\n", "" },
        { L"src d5 /e /i /l", NULL, 0, "src\\x.txt\r\nsrc\\sub\\y.txt\r\n2 File(s)\r\n", "" },
        { L"src\\*.txt d6\\ /q", NULL, 0, "1 File(s) copied\r\n", "" },
        { L"src d7 /t /e /i", NULL, 0, "", "" },
        { L"src d8 /e /i /q /u", NULL, 0, "0 File(s) copied\r\n", "" },
        { L"src\\x.txt d2\\ /q /y", NULL, 0, "1 File(s) copied\r\n", "" },
        { L"src\\x.txt d9 /q", "f\r\n", 0, "Does d9 specify a file name\r\nor directory name on the target\r\n(F = file, D = directory)? f\r\n1 File(s) copied\r\n", "" },
        { L"src\\x.txt d10 /q", "d\r\n", 0, "Does d10 specify a file name\r\nor directory name on the target\r\n(F = file, D = directory)? d\r\n1 File(s) copied\r\n", "" },
        { L"src\\x.txt d11 /q /i", "f\r\n", 0, "Does d11 specify a file name\r\nor directory name on the target\r\n(F = file, D = directory)? f\r\n1 File(s) copied\r\n", "" },
        { L"src d12 /q", "d\r\n", 0, "Does d12 specify a file name\r\nor directory name on the target\r\n(F = file, D = directory)? d\r\n1 File(s) copied\r\n", "" },
        { L"missing.txt d13\\ /q", NULL, 4, "0 File(s) copied\r\n", "File not found - missing.txt\r\n" },
        { L"src\\missing.txt d14\\", NULL, 4, "0 File(s) copied\r\n", "File not found - missing.txt\r\n" },
        { L"", NULL, 4, "0 File(s) copied\r\n", "Invalid number of parameters\r\n" },
        { L"src d15 d16", NULL, 4, "", "Invalid number of parameters\r\n" },
        { L"src\\x.txt src\\x.txt", NULL, 4, "src\\x.txt\r\n0 File(s) copied\r\n", "File cannot be copied onto itself\r\n" },
        { L"src\\x.txt src\\ /q", NULL, 4, "0 File(s) copied\r\n", "File cannot be copied onto itself\r\n" },
        { L"src /a d18 /i /q", NULL, 0, "1 File(s) copied\r\n", "" },
        { L"src\\x.txt d20\\ /q /k:", NULL, 4, "", "Invalid switch - /k:\r\n" },
        { L"src\\x.txt d21\\ /q /exclude:missing.lst", NULL, 4, "0 File(s) copied\r\n", "Can't read file: missing.lst\r\n\r\n" },
        { L"src\\x.txt d22\\ /q /d:1-1-2000", NULL, 0, "1 File(s) copied\r\n", "" },
        { L"src\\x.txt d23\\ /q /d:x", NULL, 4, "", "Invalid parameter - /d:x\r\n" },
        { L"src\\x.txt d24\\ /l", NULL, 0, "src\\x.txt\r\n1 File(s)\r\n", "" },
        { L"src\\x.txt d25\\ /l /q", NULL, 0, "1 File(s)\r\n", "" },
        { L"src d26 /e /i /l /q", NULL, 0, "2 File(s)\r\n", "" },
        { L"src\\x.txt m1\\ /p", "y\r\n", 0, "src\\x.txt (Y/N)? y\r\n1 File(s) copied\r\n", "" },
        { L"src\\x.txt m2\\ /p", "n\r\n", 0, "src\\x.txt (Y/N)? n\r\n0 File(s) copied\r\n", "" },
        { L"src m3 /p /i /s", "y\r\nn\r\n", 0, "src\\x.txt (Y/N)? y\r\nsrc\\sub\\y.txt (Y/N)? \r\r\nsrc\\sub\\y.txt (Y/N)? \n\r\nsrc\\sub\\y.txt (Y/N)? n\r\n1 File(s) copied\r\n", "" },
        { L"src\\x.txt m4\\ /w", "x\r\n", 0, "Press any key when ready to begin copying file(s)x\r\nsrc\\x.txt\r\n1 File(s) copied\r\n", "" },
        { L"src\\x.txt m5\\ /w /q", "", 0, "Press any key when ready to begin copying file(s) \r\n1 File(s) copied\r\n", "" },
        { L"src\\x.txt ro\\ /q /y", NULL, 4, "", "Access denied\r\n" },
        { L"src\\x.txt ro\\ /q /y /c", NULL, 0, "0 File(s) copied\r\n", "Access denied\r\n" },
        { L"src\\*.zzz m7\\", NULL, 0, "0 File(s) copied\r\n", "File not found - *.zzz\r\n" },
        { L"nodir\\x.txt m8\\", NULL, 4, "0 File(s) copied\r\n", "File not found - x.txt\r\n" },
        { L"src\\x.txt p2\\ /q /q:", NULL, 4, "", "Invalid switch - /q:\r\n" },
        { L"src\\x.txt p4\\ /q /k1", NULL, 4, "", "Invalid switch - /k1\r\n" },
        { L"src\\x.txt p6\\ /q /jj", NULL, 4, "", "Invalid switch - /jj\r\n" },
        { L"src\\x.txt p7\\ /q /-", NULL, 4, "", "Invalid switch - /-\r\n" },
        { L"src\\x.txt p8\\ /q /", NULL, 4, "", "Invalid switch - /\r\n" },
        { L"src\\x.txt p10\\ /q /exclude:", NULL, 0, "1 File(s) copied\r\n", "" },
        { L"src\\x.txt p11\\ /q /d:", NULL, 4, "", "Invalid switch - /d:\r\n" },
        { L"src\\x.txt p12\\ /q /d:13-1-2000", NULL, 4, "", "Invalid parameter - /d:13-1-2000\r\n" },
        { L"src\\x.txt p13\\ /q /-q", NULL, 4, "", "Invalid switch - /-q\r\n" },
        { L"src\\x.txt p16\\ /q -q", NULL, 4, "", "Invalid number of parameters\r\n" },
        { L"src\\x.txt p17\\ /q /excludex:a", NULL, 4, "", "Invalid parameter - /excludex:a\r\n" },
        { L"src\\x.txt z1\\ /z", NULL, 0, "src\\x.txt\r\n1 File(s) copied\r\n", "" },
        { L"src z2 /y /e /h /c /i /k /r /z", NULL, 0, "src\\x.txt\r\nsrc\\sub\\y.txt\r\n2 File(s) copied\r\n", "" },
        { L"src\\x.txt z3\\ /zq", NULL, 0, "1 File(s) copied\r\n", "" },
        { L"src z4 /e /i /z /l", NULL, 0, "src\\x.txt\r\nsrc\\sub\\y.txt\r\n2 File(s)\r\n", "" },
        { L"src\\x.txt z5\\ /q /z:", NULL, 4, "", "Invalid switch - /z:\r\n" },
        { L"src\\x.txt z6\\ /q /z1", NULL, 4, "", "Invalid switch - /z1\r\n" },
        { L"src\\x.txt ro\\ /q /y /z", NULL, 4, "", "Access denied\r\n" },
        { L"missing.txt z7\\ /q /z", NULL, 4, "0 File(s) copied\r\n", "File not found - missing.txt\r\n" },
    };
    WCHAR Folder[MAX_PATH];
    ULONG Index;
    DWORD Result;

    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"src", NULL);
    CreateTestFile(Folder, L"src\\sub", NULL);
    CreateTestFile(Folder, L"src\\empty", NULL);
    CreateTestFile(Folder, L"src\\x.txt", "x\r\n");
    CreateTestFile(Folder, L"src\\sub\\y.txt", "y\r\n");
    CreateTestFile(Folder, L"ro", NULL);
    CreateTestFile(Folder, L"ro\\x.txt", "old\r\n");
    EnterTestFolder(Folder);
    SetFileAttributesW(L"ro\\x.txt", FILE_ATTRIBUTE_READONLY);

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        Result = RunTool(L"xcopy", Tests[Index].Arguments, Tests[Index].Input);
        ok(Result == Tests[Index].Result, "%lu: xcopy %ls returned %lu\n", Index, Tests[Index].Arguments, Result);
        if (!IsEnglish())
            continue;
        ok(!strcmp(Output, Tests[Index].Output), "%lu: xcopy %ls wrote '%s', expected '%s'\n", Index,
           Tests[Index].Arguments, Visible(0, Output), Visible(1, Tests[Index].Output));
        ok(!strcmp(Errors, Tests[Index].Errors), "%lu: xcopy %ls reported '%s', expected '%s'\n", Index,
           Tests[Index].Arguments, Visible(0, Errors), Visible(1, Tests[Index].Errors));
    }

    ok(Exists(L"d1\\empty"), "d1\\empty is missing\n");
    ok(Exists(L"d1\\sub\\y.txt"), "d1\\sub\\y.txt is missing\n");
    ok(!Exists(L"d4\\empty"), "d4\\empty was created\n");
    ok(!Exists(L"d5"), "d5 was created\n");
    ok(Exists(L"d7\\sub") && !Exists(L"d7\\x.txt"), "d7 holds the wrong tree\n");
    ok(!Exists(L"d8\\x.txt"), "d8\\x.txt was created\n");
    ok(GetFileAttributesW(L"d9") != INVALID_FILE_ATTRIBUTES && !(GetFileAttributesW(L"d9") & FILE_ATTRIBUTE_DIRECTORY), "d9 is not a file\n");
    ok(Exists(L"d10\\x.txt"), "d10\\x.txt is missing\n");
    ok(Exists(L"d12\\x.txt"), "d12\\x.txt is missing\n");
    ok(!Exists(L"d8"), "d8 was created\n");
    ok(!Exists(L"m2"), "m2 was created\n");
    ok(!Exists(L"m3\\sub"), "m3\\sub was created\n");
    ok(Exists(L"m3\\x.txt"), "m3\\x.txt is missing\n");
    ok(!Exists(L"m7") && !Exists(L"m8") && !Exists(L"d13"), "a destination of a missing source was created\n");

    ok(Exists(L"z1\\x.txt"), "z1\\x.txt is missing\n");
    ok(Exists(L"z2\\x.txt") && Exists(L"z2\\sub\\y.txt") && Exists(L"z2\\empty"), "z2 is incomplete\n");
    ok(!Exists(L"z4") && !Exists(L"z5") && !Exists(L"z6") && !Exists(L"z7"), "a destination that receives no file was created\n");

    CheckHelp();
    CheckFullNames(Folder);
    CheckOverwrite(Folder, L"n\r\n", "n", 0);
    CheckOverwrite(Folder, L"a\r\n", "a", 1);
    CheckOverwrite(Folder, L"y\r\n", "y", 1);

    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
