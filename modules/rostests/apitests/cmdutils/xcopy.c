/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the messages of the xcopy command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define XCOPY_HELP \
    "Copies files and directory trees.\r\n" \
    "\r\n" \
    "XCOPY source [destination] [/A | /M] [/D[:date]] [/P] [/S [/E]] [/V] [/W]\r\n" \
    "                           [/C] [/I] [/-I] [/Q] [/F] [/L] [/G] [/H] [/R] [/T]\r\n" \
    "                           [/U] [/K] [/N] [/O] [/X] [/Y] [/-Y] [/Z] [/B] [/J]\r\n" \
    "                           [/EXCLUDE:file1[+file2][+file3]...] [/COMPRESS]\r\n" \
    "                           [/[-]SPARSE] [/NOCLONE]\r\n" \
    "\r\n" \
    "  source       Specifies the file(s) to copy.\r\n" \
    "  destination  Specifies the location and/or name of new files.\r\n" \
    "  /A           Copies only files with the archive attribute set,\r\n" \
    "               doesn't change the attribute.\r\n" \
    "  /M           Copies only files with the archive attribute set,\r\n" \
    "               turns off the archive attribute.\r\n" \
    "  /D:m-d-y     Copies files changed on or after the specified date.\r\n" \
    "               If no date is given, copies only those files whose\r\n" \
    "               source time is newer than the destination time.\r\n" \
    "  /EXCLUDE:file1[+file2][+file3]...\r\n" \
    "               Specifies a list of files containing strings.  Each string\r\n" \
    "               should be in a separate line in the files.  When any of the\r\n" \
    "               strings match any part of the absolute path of the file to be\r\n" \
    "               copied, that file will be excluded from being copied.  For\r\n" \
    "               example, specifying a string like \\obj\\ or .obj will exclude\r\n" \
    "               all files underneath the directory obj or all files with the\r\n" \
    "               .obj extension respectively.\r\n" \
    "  /P           Prompts you before creating each destination file.\r\n" \
    "  /S           Copies directories and subdirectories except empty ones.\r\n" \
    "  /E           Copies directories and subdirectories, including empty ones.\r\n" \
    "               Same as /S /E. May be used to modify /T.\r\n" \
    "  /V           Verifies the size of each new file.\r\n" \
    "  /W           Prompts you to press a key before copying.\r\n" \
    "  /C           Continues copying even if errors occur.\r\n" \
    "  /I           If destination does not exist and copying more than one file,\r\n" \
    "               assumes that destination must be a directory.\r\n" \
    "  /-I          If destination does not exist and copying a single specified file,\r\n" \
    "               assumes that destination must be a file.\r\n" \
    "  /Q           Does not display file names while copying.\r\n" \
    "  /F           Displays full source and destination file names while copying.\r\n" \
    "  /L           Displays files that would be copied.\r\n" \
    "  /G           Allows the copying of encrypted files to destination that does\r\n" \
    "               not support encryption.\r\n" \
    "  /H           Copies hidden and system files also.\r\n" \
    "  /R           Overwrites read-only files.\r\n" \
    "  /T           Creates directory structure, but does not copy files. Does not\r\n" \
    "               include empty directories or subdirectories. /T /E includes\r\n" \
    "               empty directories and subdirectories.\r\n" \
    "  /U           Copies only files that already exist in destination.\r\n" \
    "  /K           Copies attributes. Normal Xcopy will reset read-only attributes.\r\n" \
    "  /N           Copies using the generated short names.\r\n" \
    "  /O           Copies file ownership and ACL information.\r\n" \
    "  /X           Copies file audit settings (implies /O).\r\n" \
    "  /Y           Suppresses prompting to confirm you want to overwrite an\r\n" \
    "               existing destination file.\r\n" \
    "  /-Y          Causes prompting to confirm you want to overwrite an\r\n" \
    "               existing destination file.\r\n" \
    "  /Z           Copies networked files in restartable mode.\r\n" \
    "  /B           Copies the Symbolic Link itself versus the target of the link.\r\n" \
    "  /J           Copies using unbuffered I/O. Recommended for very large files.\r\n" \
    "  /COMPRESS    Request network compression during file transfer where\r\n" \
    "               applicable.\r\n" \
    "  /[-]SPARSE   Enable or disable retaining the sparse state of files during \r\n" \
    "               copy. /-SPARSE overrides /SPARSE if both are provided.\r\n" \
    "  /NOCLONE     Do not attempt block cloning as an optimization.\r\n" \
    "\r\n" \
    "The switch /Y may be preset in the COPYCMD environment variable.\r\n" \
    "This may be overridden with /-Y on the command line.\r\n"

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
        { L"/?", NULL, 0, XCOPY_HELP, "" },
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

    CheckFullNames(Folder);
    CheckOverwrite(Folder, L"n\r\n", "n", 0);
    CheckOverwrite(Folder, L"a\r\n", "a", 1);
    CheckOverwrite(Folder, L"y\r\n", "y", 1);

    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
