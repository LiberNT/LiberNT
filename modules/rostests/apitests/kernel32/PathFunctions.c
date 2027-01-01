/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results and errors of the path, directory and search functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define EXPECT(Call, Result, Error) \
    do { DWORD Got, Last; SetLastError(0xdeadbeef); Got = (Call); Last = GetLastError(); \
         ok(Got == (DWORD)(Result), "%s: result %lu, expected %lu\n", #Call, Got, (DWORD)(Result)); \
         ok(Last == (Error), "%s: error %lu, expected %lu\n", #Call, Last, (DWORD)(Error)); } while (0)

#define EXPECT_PATH(Call, Buffer, Expected) \
    do { DWORD Got, Last; SetLastError(0xdeadbeef); Buffer[0] = 0; Got = (Call); Last = GetLastError(); \
         ok(Got == strlen(Expected) && Last == 0xdeadbeef, "%s: result %lu, error %lu\n", #Call, Got, Last); \
         ok(!lstrcmpiA(Buffer, Expected), "%s: '%s', expected '%s'\n", #Call, Buffer, Expected); } while (0)

static CHAR Base[MAX_PATH], Path[800], Expected[800], LongName[700];

static void
Create(PCSTR Name)
{
    HANDLE File = CreateFileA(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    ok(File != INVALID_HANDLE_VALUE, "%s: error %lu\n", Name, GetLastError());
    CloseHandle(File);
}

static void
TestCurrentDirectory(void)
{
    DWORD Length = (DWORD)strlen(Base);

    EXPECT(GetCurrentDirectoryA(0, NULL), Length + 1, 0xdeadbeef);
    EXPECT(GetCurrentDirectoryA(Length, Path), Length + 1, 0xdeadbeef);
    EXPECT_PATH(GetCurrentDirectoryA(Length + 1, Path), Path, Base);
    EXPECT_PATH(GetCurrentDirectoryA(0x80000000, Path), Path, Base);
    EXPECT(SetCurrentDirectoryA("missing"), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(SetCurrentDirectoryA("b.txt"), FALSE, ERROR_DIRECTORY);
    EXPECT(SetCurrentDirectoryA("nul"), FALSE, ERROR_DIRECTORY);
    EXPECT(SetCurrentDirectoryA(""), FALSE, ERROR_INVALID_NAME);
    EXPECT(SetCurrentDirectoryA(NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetCurrentDirectoryW(NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetCurrentDirectoryA(LongName), FALSE, ERROR_FILENAME_EXCED_RANGE);
    EXPECT_PATH(GetCurrentDirectoryA(sizeof(Path), Path), Path, Base);
    EXPECT(SetCurrentDirectoryA("sub\\"), TRUE, 0xdeadbeef);
    sprintf(Expected, "%s\\sub", Base);
    EXPECT_PATH(GetCurrentDirectoryA(sizeof(Path), Path), Path, Expected);
    EXPECT(SetCurrentDirectoryA(".."), TRUE, 0xdeadbeef);
}

static void
TestFullPath(void)
{
    static const struct
    {
        PCSTR Name, Full, Part;
        BOOL Absolute;
    } Tests[] =
    {
        { "b.txt", "\\b.txt", "b.txt" },
        { "x\\..\\y", "\\y", "y" },
        { "sub\\", "\\sub\\", NULL },
        { "a/b/c ", "\\a\\b\\c", "c" },
        { "...", "\\", NULL },
        { "a...", "\\a", "a" },
        { "sub\\nul.txt", "\\sub\\nul.txt", "nul.txt" },
        { "nul", "\\\\.\\nul", NULL, TRUE },
        { "con:", "\\\\.\\con", NULL, TRUE },
        { "\\\\srv\\sh\\f", "\\\\srv\\sh\\f", "f", TRUE },
        { "\\\\?\\X:\\..\\q", "\\\\?\\q", "q", TRUE },
    };
    WCHAR PathW[800], *PartW = (PWSTR)1;
    PSTR Part;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        winetest_push_context("%s", Tests[i].Name);
        Part = (PSTR)1;
        sprintf(Expected, "%s%s", Tests[i].Absolute ? "" : Base, Tests[i].Full);
        EXPECT_PATH(GetFullPathNameA(Tests[i].Name, sizeof(Path), Path, &Part), Path, Expected);
        ok(Tests[i].Part ? Part && Part != (PSTR)1 && !strcmp(Part, Tests[i].Part) : !Part, "part %p\n", Part);
        winetest_pop_context();
    }

    Part = (PSTR)1;
    EXPECT(GetFullPathNameA("", sizeof(Path), Path, &Part), 0, ERROR_INVALID_NAME);
    EXPECT(GetFullPathNameA("  ", sizeof(Path), Path, &Part), 0, ERROR_INVALID_NAME);
    EXPECT(GetFullPathNameA(NULL, sizeof(Path), Path, &Part), 0, ERROR_INVALID_NAME);
    EXPECT(GetFullPathNameA(LongName, sizeof(Path), Path, &Part), 0, ERROR_FILENAME_EXCED_RANGE);
    ok(Part == (PSTR)1, "part %p\n", Part);
    /* The full path has less than MAX_PATH characters */
    memset(Expected, 'n', sizeof(Expected));
    memcpy(Expected, "X:\\", 3);
    Expected[MAX_PATH - 1] = ANSI_NULL;
    EXPECT_PATH(GetFullPathNameA(Expected, sizeof(Path), Path, &Part), Path, Expected);
    ok(Part == Path + 3, "part %p\n", Part);
    Expected[MAX_PATH - 1] = 'n';
    Expected[MAX_PATH] = ANSI_NULL;
    Part = (PSTR)1;
    EXPECT(GetFullPathNameA(Expected, sizeof(Path), Path, &Part), 0, ERROR_FILENAME_EXCED_RANGE);
    EXPECT(GetFullPathNameA(Expected, 0, NULL, NULL), 0, ERROR_FILENAME_EXCED_RANGE);
    ok(Part == (PSTR)1, "part %p\n", Part);
    /* and so does the name itself */
    memset(Expected, '\\', sizeof(Expected));
    memcpy(Expected, "X:", 2);
    Expected[MAX_PATH - 2] = 'n';
    Expected[MAX_PATH - 1] = ANSI_NULL;
    EXPECT_PATH(GetFullPathNameA(Expected, sizeof(Path), Path, NULL), Path, "X:\\n");
    Expected[MAX_PATH - 2] = '\\';
    Expected[MAX_PATH - 1] = 'n';
    Expected[MAX_PATH] = ANSI_NULL;
    EXPECT(GetFullPathNameA(Expected, sizeof(Path), Path, NULL), 0, ERROR_FILENAME_EXCED_RANGE);
    EXPECT(GetFullPathNameW(L"", RTL_NUMBER_OF(PathW), PathW, &PartW), 0, ERROR_INVALID_NAME);
    EXPECT(GetFullPathNameW(NULL, RTL_NUMBER_OF(PathW), PathW, &PartW), 0, ERROR_INVALID_NAME);
    ok(PartW == NULL, "part %p\n", PartW);
    EXPECT(GetFullPathNameA("b.txt", 5, Path, NULL), strlen(Base) + 7, 0xdeadbeef);
    EXPECT(GetFullPathNameA("b.txt", 0, NULL, NULL), strlen(Base) + 7, 0xdeadbeef);
    EXPECT(GetFullPathNameW(L"b.txt", 5, PathW, NULL), strlen(Base) + 7, 0xdeadbeef);
}

static void
TestLongAndShort(void)
{
    static const PCSTR Same[] = { "sub\\", "sub\\\\", "sub/", "..", ".", "b.txt", "nul", "sub\\nul" };
    static const struct
    {
        PCSTR Name;
        DWORD Error;
    } Bad[] =
    {
        { "missing", ERROR_FILE_NOT_FOUND }, { "missing\\x", ERROR_PATH_NOT_FOUND }, { "", ERROR_PATH_NOT_FOUND },
        { " ", ERROR_PATH_NOT_FOUND }, { "*", ERROR_INVALID_NAME }, { "b.t?t", ERROR_INVALID_NAME },
        { LongName, ERROR_PATH_NOT_FOUND }, { NULL, ERROR_INVALID_PARAMETER },
    };
    WCHAR PathW[MAX_PATH];
    CHAR Short[MAX_PATH];
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Same); i++)
    {
        winetest_push_context("%s", Same[i]);
        EXPECT_PATH(GetLongPathNameA(Same[i], Path, sizeof(Path)), Path, Same[i]);
        EXPECT_PATH(GetShortPathNameA(Same[i], Path, sizeof(Path)), Path, Same[i]);
        winetest_pop_context();
    }
    for (i = 0; i < RTL_NUMBER_OF(Bad); i++)
    {
        winetest_push_context("%.20s", Bad[i].Name);
        EXPECT(GetLongPathNameA(Bad[i].Name, Path, sizeof(Path)), 0, Bad[i].Error);
        EXPECT(GetShortPathNameA(Bad[i].Name, Path, sizeof(Path)), 0, Bad[i].Error);
        winetest_pop_context();
    }
    EXPECT(GetLongPathNameW(NULL, PathW, MAX_PATH), 0, ERROR_INVALID_PARAMETER);
    EXPECT(GetShortPathNameW(NULL, PathW, MAX_PATH), 0, ERROR_INVALID_PARAMETER);
    EXPECT(GetLongPathNameA("Long File Name.text", NULL, 0), 20, 0xdeadbeef);
    EXPECT(GetLongPathNameA("Long File Name.text", Path, 19), 20, 0xdeadbeef);
    EXPECT_PATH(GetLongPathNameA("long file name.TEXT", Path, 20), Path, "Long File Name.text");
    ok(!strcmp(Path, "long file name.TEXT"), "a name that is long already changed to %s\n", Path);

    SetLastError(0xdeadbeef);
    i = GetShortPathNameA("Long File Name.text", Short, sizeof(Short));
    ok(i == strlen(Short) && GetLastError() == 0xdeadbeef, "result %lu, error %lu\n", i, GetLastError());
    if (lstrcmpiA(Short, "Long File Name.text"))
    {
        ok(i <= 12, "%s is not a short name\n", Short);
        EXPECT_PATH(GetShortPathNameA(Short, Path, sizeof(Path)), Path, Short);
        EXPECT_PATH(GetLongPathNameA(Short, Path, sizeof(Path)), Path, "Long File Name.text");
    }
    else
    {
        skip("this file system has no short names\n");
    }
}

static void
TestSearch(void)
{
    WCHAR PathW[MAX_PATH];
    CHAR List[MAX_PATH * 2 + 10];
    PSTR Part = (PSTR)1;

    sprintf(Expected, "%s\\b.txt", Base);
    sprintf(List, "%s\\missing;%s", Base, Base);
    EXPECT_PATH(SearchPathA(NULL, "b.txt", ".exe", sizeof(Path), Path, &Part), Path, Expected);
    ok(Part != (PSTR)1 && !strcmp(Part, "b.txt"), "part %p\n", Part);
    EXPECT_PATH(SearchPathA(NULL, ".\\b.txt", NULL, sizeof(Path), Path, NULL), Path, Expected);
    EXPECT_PATH(SearchPathA(NULL, "b", ".txt", sizeof(Path), Path, NULL), Path, Expected);
    EXPECT_PATH(SearchPathA(List, "b.txt", NULL, sizeof(Path), Path, NULL), Path, Expected);
    EXPECT(SearchPathA(List, "b.txt", NULL, 0, NULL, NULL), strlen(Expected) + 1, 0xdeadbeef);
    EXPECT(SearchPathA(List, "b.txt", NULL, 5, Path, NULL), strlen(Expected) + 1, 0xdeadbeef);
    Part = (PSTR)1;
    EXPECT(SearchPathA(List, "b", "txt", sizeof(Path), Path, &Part), 0, ERROR_FILE_NOT_FOUND);
    EXPECT(SearchPathA("", "b.txt", NULL, sizeof(Path), Path, &Part), 0, ERROR_FILE_NOT_FOUND);
    EXPECT(SearchPathA(List, "sub", ".exe", sizeof(Path), Path, &Part), 0, ERROR_FILE_NOT_FOUND);
    EXPECT(SearchPathA(NULL, "nul", NULL, sizeof(Path), Path, &Part), 0, ERROR_FILE_NOT_FOUND);
    EXPECT(SearchPathA(NULL, LongName, NULL, sizeof(Path), Path, &Part), 0, ERROR_FILE_NOT_FOUND);
    EXPECT(SearchPathA(NULL, "", NULL, sizeof(Path), Path, &Part), 0, ERROR_INVALID_PARAMETER);
    EXPECT(SearchPathA(NULL, NULL, NULL, sizeof(Path), Path, &Part), 0, ERROR_INVALID_PARAMETER);
    EXPECT(SearchPathW(NULL, NULL, NULL, MAX_PATH, PathW, NULL), 0, ERROR_INVALID_PARAMETER);
    EXPECT(SearchPathW(NULL, L"", NULL, MAX_PATH, PathW, NULL), 0, ERROR_INVALID_PARAMETER);
    ok(Part == (PSTR)1, "part %p\n", Part);

    EXPECT(NeedCurrentDirectoryForExePathA("cmd.exe"), TRUE, 0xdeadbeef);
    SetEnvironmentVariableA("NoDefaultCurrentDirectoryInExePath", "1");
    EXPECT(NeedCurrentDirectoryForExePathA("cmd.exe"), FALSE, 0xdeadbeef);
    EXPECT(NeedCurrentDirectoryForExePathA("a\\cmd.exe"), TRUE, 0xdeadbeef);
    SetEnvironmentVariableA("NoDefaultCurrentDirectoryInExePath", NULL);

    EXPECT(SetSearchPathMode(0), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetSearchPathMode(3), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetSearchPathMode(BASE_SEARCH_PATH_PERMANENT), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetSearchPathMode(BASE_SEARCH_PATH_DISABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT), FALSE,
           ERROR_INVALID_PARAMETER);
    EXPECT(SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE), TRUE, 0xdeadbeef);
    EXPECT(SetSearchPathMode(BASE_SEARCH_PATH_DISABLE_SAFE_SEARCHMODE), TRUE, 0xdeadbeef);
    EXPECT(SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT), TRUE, 0xdeadbeef);
    EXPECT(SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE), FALSE, ERROR_ACCESS_DENIED);
}

static void
TestDllDirectory(void)
{
    WCHAR PathW[MAX_PATH];

    EXPECT(GetDllDirectoryA(sizeof(Path), Path), 0, ERROR_SUCCESS);
    EXPECT(SetDllDirectoryA("X:\\foo"), TRUE, 0xdeadbeef);
    EXPECT(GetDllDirectoryA(0, NULL), 7, 0xdeadbeef);
    strcpy(Path, "x");
    EXPECT(GetDllDirectoryA(6, Path), 7, 0xdeadbeef);
    ok(Path[0] == 0, "the buffer holds %s\n", Path);
    EXPECT(GetDllDirectoryW(3, PathW), 7, ERROR_SUCCESS);
    EXPECT(GetDllDirectoryW(MAX_PATH, PathW), 6, ERROR_SUCCESS);
    EXPECT(SetDllDirectoryA("a;b"), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetDllDirectoryA(""), TRUE, 0xdeadbeef);
    EXPECT(GetDllDirectoryA(sizeof(Path), Path), 0, ERROR_SUCCESS);
    EXPECT(GetDllDirectoryW(MAX_PATH, PathW), 0, ERROR_SUCCESS);
    EXPECT(SetDllDirectoryW(NULL), TRUE, 0xdeadbeef);
    EXPECT(GetDllDirectoryW(1, PathW), 0, ERROR_SUCCESS);
}

static void
TestSystemAndTemp(void)
{
    CHAR Windows[MAX_PATH], Profile[MAX_PATH];
    WCHAR PathW[8];
    DWORD Length, i;

    Length = GetWindowsDirectoryA(Windows, sizeof(Windows));
    EXPECT(GetWindowsDirectoryA(NULL, 0), Length + 1, 0xdeadbeef);
    EXPECT(GetWindowsDirectoryA(Path, Length), Length + 1, 0xdeadbeef);
    EXPECT_PATH(GetWindowsDirectoryA(Path, Length + 1), Path, Windows);
    EXPECT_PATH(GetSystemWindowsDirectoryA(Path, sizeof(Path)), Path, Windows);
    sprintf(Expected, "%s\\system32", Windows);
    EXPECT(GetSystemDirectoryA(Path, Length + 9), Length + 10, 0xdeadbeef);
    EXPECT_PATH(GetSystemDirectoryA(Path, Length + 10), Path, Expected);

    SetEnvironmentVariableA("TMP", NULL);
    SetEnvironmentVariableA("TEMP", "X:\\missing");
    EXPECT_PATH(GetTempPathA(sizeof(Path), Path), Path, "X:\\missing\\");
    EXPECT(GetTempPathA(11, Path), 12, 0xdeadbeef);
    memset(PathW, 0xcc, sizeof(PathW));
    EXPECT(GetTempPathW(RTL_NUMBER_OF(PathW), PathW), 12, 0xdeadbeef);
    for (i = 0; i < RTL_NUMBER_OF(PathW); i++)
        ok(PathW[i] == 0, "character %lu is %x\n", i, PathW[i]);
    SetEnvironmentVariableA("TMP", "rel");
    sprintf(Expected, "%s\\rel\\", Base);
    EXPECT_PATH(GetTempPathA(sizeof(Path), Path), Path, Expected);
    SetEnvironmentVariableA("TMP", NULL);
    SetEnvironmentVariableA("TEMP", NULL);
    if (GetEnvironmentVariableA("USERPROFILE", Profile, sizeof(Profile)))
    {
        sprintf(Expected, "%s\\", Profile);
        EXPECT_PATH(GetTempPathA(sizeof(Path), Path), Path, Expected);
    }
    SetEnvironmentVariableA("USERPROFILE", NULL);
    sprintf(Expected, "%s\\", Windows);
    EXPECT_PATH(GetTempPathA(sizeof(Path), Path), Path, Expected);
}

static void
TestIsolatedSearch(void)
{
    static const CHAR Manifest[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<assemblyIdentity version=\"1.2.3.4\" name=\"PathFunctions\" type=\"win32\" />"
        "<file name=\"isolated\" /></assembly>";
    ACTCTXA Context = {sizeof(Context)};
    ULONG_PTR Cookie;
    HANDLE File, Handle;
    DWORD Written;

    File = CreateFileA("pf.manifest", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(WriteFile(File, Manifest, sizeof(Manifest) - 1, &Written, NULL), "error %lu\n", GetLastError());
    CloseHandle(File);

    Context.lpSource = "pf.manifest";
    Handle = CreateActCtxA(&Context);
    ok(Handle != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
    {
        ok(ActivateActCtx(Handle, &Cookie), "error %lu\n", GetLastError());
        sprintf(Expected, "%s\\isolated", Base);
        EXPECT_PATH(SearchPathA(NULL, "isolated", NULL, sizeof(Path), Path, NULL), Path, Expected);
        EXPECT_PATH(SearchPathA(NULL, "isolated", "", sizeof(Path), Path, NULL), Path, Expected);
        EXPECT(SearchPathA(NULL, "isolated", ".dll", sizeof(Path), Path, NULL), 0, ERROR_FILE_NOT_FOUND);
        EXPECT(SearchPathA(NULL, "isolated.", NULL, sizeof(Path), Path, NULL), 0, ERROR_FILE_NOT_FOUND);
        DeactivateActCtx(0, Cookie);
        ReleaseActCtx(Handle);
    }
    DeleteFileA("pf.manifest");
}

START_TEST(PathFunctions)
{
    CHAR Previous[MAX_PATH];

    memset(LongName, 'a', sizeof(LongName) - 1);
    GetCurrentDirectoryA(sizeof(Previous), Previous);
    GetTempPathA(sizeof(Base) - 40, Base);
    sprintf(Base + strlen(Base), "pf%lu", GetCurrentProcessId());
    ok(CreateDirectoryA(Base, NULL) && SetCurrentDirectoryA(Base), "%s: error %lu\n", Base, GetLastError());
    ok(CreateDirectoryA("sub", NULL), "error %lu\n", GetLastError());
    Create("b.txt");
    Create("Long File Name.text");

    TestCurrentDirectory();
    TestFullPath();
    TestLongAndShort();
    TestSearch();
    TestIsolatedSearch();
    TestDllDirectory();
    TestSystemAndTemp();

    DeleteFileA("b.txt");
    DeleteFileA("Long File Name.text");
    RemoveDirectoryA("sub");
    SetCurrentDirectoryA(Previous);
    ok(RemoveDirectoryA(Base), "error %lu\n", GetLastError());
}
