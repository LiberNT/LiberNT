/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WHERE directory search and extension ordering tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define NO_MATCHES "INFO: Could not find files for the given pattern(s).\r\n"
#define GROW_BASE_FILES 64
#define GROW_SUFFIX_FILES 16
#define GROW_FILES (GROW_BASE_FILES + GROW_SUFFIX_FILES)

typedef struct _MATCH_EXPECTATION
{
    PCWSTR Name;
    ULONG Copies;
} MATCH_EXPECTATION;

typedef struct _DIRECTORY_EXPECTATION
{
    PCWSTR Subdirectory;
    const MATCH_EXPECTATION *Files;
    ULONG Count;
} DIRECTORY_EXPECTATION;

static const MATCH_EXPECTATION Exact[] =
{
    { L"where-order-a", 1 }, { L"where-order-a.dat", 1 }, { L"where-order-a.txt", 1 },
};

static const MATCH_EXPECTATION Wildcard[] =
{
    { L"where-order-a", 1 }, { L"where-order-a.dat", 1 }, { L"where-order-a.txt", 1 },
    { L"where-order-b", 1 }, { L"where-order-b.dat", 1 }, { L"where-order-Z.txt", 1 },
};

static const MATCH_EXPECTATION AllFiles[] =
{
    { L"where-order-a", 1 }, { L"where-order-a.dat", 1 }, { L"where-order-a.txt", 1 },
    { L"where-order-b", 1 }, { L"where-order-b.dat", 1 }, { L"where-order-Z.txt", 1 },
    { L"where-order-_a.txt", 1 }, { L"where-order-plainTXT", 1 }, { L"where-order-plain.txt", 1 },
};

static const MATCH_EXPECTATION ExactRepeated[] =
{
    { L"where-order-a", 1 }, { L"where-order-a.dat", 1 }, { L"where-order-a.txt", 2 },
};

static const MATCH_EXPECTATION WildcardRepeated[] =
{
    { L"where-order-a", 1 }, { L"where-order-a.dat", 1 }, { L"where-order-a.txt", 2 },
    { L"where-order-b", 1 }, { L"where-order-b.dat", 1 }, { L"where-order-Z.txt", 2 },
};

static const MATCH_EXPECTATION DataOnly[] =
{
    { L"where-order-a", 1 }, { L"where-order-a.dat", 1 },
};

static const MATCH_EXPECTATION TextOnly[] =
{
    { L"where-order-a", 1 }, { L"where-order-a.txt", 1 },
};

static const MATCH_EXPECTATION DotSuffix[] =
{
    { L"where-order-plain.txt", 1 },
};

static const MATCH_EXPECTATION Second[] =
{
    { L"where-order-b", 1 }, { L"where-order-b.dat", 1 },
};

static const MATCH_EXPECTATION Alpha[] =
{
    { L"where-order-a.txt", 1 }, { L"where-order-b.dat", 1 },
};

static const MATCH_EXPECTATION Beta[] =
{
    { L"where-order-c.txt", 1 }, { L"where-order-d.dat", 1 },
};

static BOOL
AppendExpected(PCWSTR Folder, const DIRECTORY_EXPECTATION *Directory, PSTR Text, SIZE_T Capacity)
{
    WCHAR Path[MAX_PATH], Search[MAX_PATH], Full[MAX_PATH];
    CHAR Encoded[4 * MAX_PATH];
    WIN32_FIND_DATAW Data;
    BOOL Seen[GROW_FILES] = { FALSE };
    HANDLE Find;
    ULONG Index, Copy;
    SIZE_T Used = strlen(Text);
    int Length;
    BOOL Success = TRUE;

    if (Directory->Count > ARRAYSIZE(Seen))
        return FALSE;
    Length = _snwprintf(Path, ARRAYSIZE(Path), L"%ls%ls%ls", Folder,
                       *Directory->Subdirectory ? L"\\" : L"", Directory->Subdirectory);
    if (Length < 0 || (SIZE_T)Length >= ARRAYSIZE(Path))
        return FALSE;
    if (Length >= 2 && Path[1] == L':' && Path[0] >= L'a' && Path[0] <= L'z')
        Path[0] -= L'a' - L'A';
    Length = _snwprintf(Search, ARRAYSIZE(Search), L"%ls\\*", Path);
    if (Length < 0 || (SIZE_T)Length >= ARRAYSIZE(Search))
        return FALSE;

    Find = FindFirstFileW(Search, &Data);
    ok(Find != INVALID_HANDLE_VALUE, "could not enumerate '%ls'\n", Path);
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        for (Index = 0; Index < Directory->Count; Index++)
        {
            if (!_wcsicmp(Data.cFileName, Directory->Files[Index].Name))
                break;
        }
        if (Index == Directory->Count)
            continue;

        Seen[Index] = TRUE;
        Length = _snwprintf(Full, ARRAYSIZE(Full), L"%ls\\%ls", Path, Data.cFileName);
        if (Length < 0 || (SIZE_T)Length >= ARRAYSIZE(Full) ||
            !WideCharToMultiByte(CP_ACP, 0, Full, -1, Encoded, ARRAYSIZE(Encoded), NULL, NULL))
        {
            Success = FALSE;
            break;
        }
        for (Copy = 0; Copy < Directory->Files[Index].Copies; Copy++)
        {
            Length = _snprintf(Text + Used, Capacity - Used, "\"%s\"\r\n", Encoded);
            if (Length < 0 || (SIZE_T)Length >= Capacity - Used)
            {
                Success = FALSE;
                break;
            }
            Used += Length;
        }
    } while (Success && FindNextFileW(Find, &Data));
    FindClose(Find);

    for (Index = 0; Index < Directory->Count; Index++)
        Success &= Seen[Index];

    ok(Success, "could not assemble expected results from '%ls'\n", Path);
    return Success;
}

/* Drive-letter spelling differs between filesystems and implementations. Keep
 * every other path byte, line position and duplicate result significant. */
static BOOL
EqualPath(PCSTR Actual, PCSTR Expected, SIZE_T Length)
{
    if (Length >= 3 && Expected[0] >= 'A' && Expected[0] <= 'Z' &&
        Expected[1] == ':' && Expected[2] == '\\' &&
        Actual[0] == Expected[0] + ('a' - 'A'))
        return !memcmp(Actual + 1, Expected + 1, Length - 1);
    return !memcmp(Actual, Expected, Length);
}

static BOOL
EqualQuotedPaths(PCSTR Actual, PCSTR Expected)
{
    PCSTR ActualEnd, ExpectedEnd;
    SIZE_T Length;

    while (*Expected)
    {
        ActualEnd = strstr(Actual, "\r\n");
        ExpectedEnd = strstr(Expected, "\r\n");
        if (!ActualEnd || !ExpectedEnd || ActualEnd - Actual != ExpectedEnd - Expected)
            return FALSE;
        Length = ExpectedEnd - Expected;
        if (Length < 2 || *Actual != '"' || *Expected != '"' ||
            !EqualPath(Actual + 1, Expected + 1, Length - 1))
            return FALSE;
        Actual = ActualEnd + 2;
        Expected = ExpectedEnd + 2;
    }
    return !*Actual;
}

static VOID
CheckDirectories(PCWSTR Folder, PCWSTR Arguments, const DIRECTORY_EXPECTATION *Directories, ULONG Count)
{
    CHAR Expected[(GROW_FILES + GROW_SUFFIX_FILES) * (4 * MAX_PATH + 4) + 1] = "";
    ULONG Index;
    DWORD Result;

    for (Index = 0; Index < Count; Index++)
    {
        if (!AppendExpected(Folder, &Directories[Index], Expected, sizeof(Expected)))
            return;
    }
    Result = RunTool(L"where", Arguments, NULL);
    ok(Result == 0, "where %ls returned %lu\n", Arguments, Result);
    if (!IsEnglish())
        return;
    ok(EqualQuotedPaths(Output, Expected), "where %ls wrote '%s', expected '%s'\n", Arguments, Output, Expected);
    ok(!*Errors, "where %ls reported '%s'\n", Arguments, Errors);
}

static VOID
CheckRoot(PCWSTR Folder, PCWSTR Arguments, const MATCH_EXPECTATION *Files, ULONG Count)
{
    DIRECTORY_EXPECTATION Directory = { L"", Files, Count };
    CheckDirectories(Folder, Arguments, &Directory, 1);
}

static VOID
CheckSimple(PCWSTR Arguments, DWORD Result, PCSTR ErrorsText)
{
    TOOL_TEST Test = { Arguments, Result, "", ErrorsText };
    CheckTool(L"where", &Test, 1);
}

static VOID
CheckDetails(PCWSTR Folder)
{
    const DIRECTORY_EXPECTATION Directory = { L"", Exact, ARRAYSIZE(Exact) };
    CHAR Expected[4 * MAX_PATH * ARRAYSIZE(Exact) + 32] = "";
    PCSTR ExpectedLine = Expected, ActualLine = Output;
    PCSTR ExpectedEnd, ActualEnd;
    SIZE_T Length;
    DWORD Result;

    if (!AppendExpected(Folder, &Directory, Expected, sizeof(Expected)))
        return;

    Result = RunTool(L"where", L"/t where-order-a", NULL);
    ok(Result == 0, "where /t returned %lu\n", Result);
    if (!IsEnglish())
        return;
    ok(!*Errors, "where /t reported '%s'\n", Errors);
    while (*ExpectedLine)
    {
        ExpectedEnd = strstr(ExpectedLine, "\r\n");
        ActualEnd = strstr(ActualLine, "\r\n");
        ok(ExpectedEnd && ActualEnd, "where /t is missing a result line\n");
        if (!ExpectedEnd || !ActualEnd)
            return;
        Length = ExpectedEnd - ExpectedLine - 2;
        ok((SIZE_T)(ActualEnd - ActualLine) >= Length &&
           EqualPath(ActualEnd - Length, ExpectedLine + 1, Length),
           "where /t wrote '%.*s', expected path suffix '%.*s'\n",
           (int)(ActualEnd - ActualLine), ActualLine, (int)Length, ExpectedLine + 1);
        ExpectedLine = ExpectedEnd + 2;
        ActualLine = ActualEnd + 2;
    }
    ok(!*ActualLine, "where /t returned additional results\n");
}

static BOOL
SetVariable(PCWSTR Name, PCWSTR Value)
{
    BOOL Success = SetEnvironmentVariableW(Name, Value);
    if (!Success && !Value && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        Success = TRUE;
    ok(Success, "could not set '%ls': %lu\n", Name, GetLastError());
    return Success;
}

static BOOL
SaveVariable(PCWSTR Name, PWSTR *Value)
{
    DWORD Length;

    *Value = NULL;
    SetLastError(ERROR_SUCCESS);
    Length = GetEnvironmentVariableW(Name, NULL, 0);
    if (!Length)
        return GetLastError() == ERROR_ENVVAR_NOT_FOUND;
    *Value = malloc(Length * sizeof(WCHAR));
    if (!*Value)
        return FALSE;
    return GetEnvironmentVariableW(Name, *Value, Length) == Length - 1;
}

static VOID
TestOrder(PCWSTR Folder)
{
    static const DIRECTORY_EXPECTATION PathOrder[] =
    {
        { L"", Wildcard, ARRAYSIZE(Wildcard) },
        { L"beta", Beta, ARRAYSIZE(Beta) },
        { L"alpha", Alpha, ARRAYSIZE(Alpha) },
    };
    static const DIRECTORY_EXPECTATION PatternOrder[] =
    {
        { L"", Second, ARRAYSIZE(Second) },
        { L"", Exact, ARRAYSIZE(Exact) },
    };
    DIRECTORY_EXPECTATION Recursive[] =
    {
        { L"", Wildcard, ARRAYSIZE(Wildcard) },
        { L"alpha", Alpha, ARRAYSIZE(Alpha) },
        { L"beta", Beta, ARRAYSIZE(Beta) },
    };
    WIN32_FIND_DATAW Data;
    WCHAR Search[MAX_PATH];
    HANDLE Find;
    int Length;

    if (!SetVariable(L"PATH", L".") || !SetVariable(L"PATHEXT", L".TXT;.DAT"))
        return;
    CheckRoot(Folder, L"/f where-order-?", Wildcard, ARRAYSIZE(Wildcard));
    CheckRoot(Folder, L"/f where-order-?.*", Wildcard, ARRAYSIZE(Wildcard));
    CheckRoot(Folder, L"/f where-order-a", Exact, ARRAYSIZE(Exact));
    CheckDetails(Folder);
    if (SetVariable(L"PATHEXT", L".DAT;.TXT"))
        CheckRoot(Folder, L"/f where-order-?", Wildcard, ARRAYSIZE(Wildcard));

    if (SetVariable(L"PATHEXT", L".TXT;.TXT;.DAT"))
    {
        CheckRoot(Folder, L"/f where-order-a", ExactRepeated, ARRAYSIZE(ExactRepeated));
        CheckRoot(Folder, L"/f where-order-?", WildcardRepeated, ARRAYSIZE(WildcardRepeated));
        CheckRoot(Folder, L"/f where-order-*", AllFiles, ARRAYSIZE(AllFiles));
    }
    if (SetVariable(L"PATHEXT", L".TXT;.txt;.DAT"))
    {
        CheckRoot(Folder, L"/f where-order-a", ExactRepeated, ARRAYSIZE(ExactRepeated));
        CheckRoot(Folder, L"/f where-order-?", WildcardRepeated, ARRAYSIZE(WildcardRepeated));
    }

    if (!SetVariable(L"PATHEXT", L".TXT;.DAT"))
        return;
    CheckDirectories(Folder, L"/f where-order-b where-order-a", PatternOrder, ARRAYSIZE(PatternOrder));
    CheckDirectories(Folder, L"/f beta;alpha;beta:where-order-?", PathOrder + 1, ARRAYSIZE(PathOrder) - 1);
    if (SetVariable(L"PATH", L"beta;alpha;beta"))
    {
        CheckDirectories(Folder, L"/f where-order-?", PathOrder, ARRAYSIZE(PathOrder));
        CheckSimple(L"/q where-order-?", 0, "");
    }

    Length = _snwprintf(Search, ARRAYSIZE(Search), L"%ls\\*", Folder);
    ok(Length >= 0 && (SIZE_T)Length < ARRAYSIZE(Search), "could not form recursion fixture path\n");
    if (Length < 0 || (SIZE_T)Length >= ARRAYSIZE(Search))
        return;
    Find = FindFirstFileW(Search, &Data);
    ok(Find != INVALID_HANDLE_VALUE, "could not enumerate recursion fixture\n");
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!_wcsicmp(Data.cFileName, L"alpha"))
            break;
        if (!_wcsicmp(Data.cFileName, L"beta"))
        {
            DIRECTORY_EXPECTATION Swap = Recursive[1];
            Recursive[1] = Recursive[2];
            Recursive[2] = Swap;
            break;
        }
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    CheckDirectories(Folder, L"/f /r . where-order-?", Recursive, ARRAYSIZE(Recursive));
}

static VOID
TestSuffixes(PCWSTR Folder)
{
    if (!SetVariable(L"PATH", L".") || !SetVariable(L"PATHEXT", L"TXT"))
        return;
    CheckSimple(L"/f where-order-plain", 1, NO_MATCHES);
    CheckSimple(L"/q where-order-plain", 1, "");
    if (SetVariable(L"PATHEXT", L".TXT"))
        CheckRoot(Folder, L"/f where-order-plain", DotSuffix, ARRAYSIZE(DotSuffix));
    if (SetVariable(L"PATHEXT", L"TXT;.DAT"))
        CheckRoot(Folder, L"/f where-order-a", DataOnly, ARRAYSIZE(DataOnly));
    if (SetVariable(L"PATHEXT", L".TXT; .DAT"))
        CheckRoot(Folder, L"/f where-order-a", TextOnly, ARRAYSIZE(TextOnly));
    if (SetVariable(L"PATHEXT", L".T?T;.DAT"))
        CheckRoot(Folder, L"/f where-order-a", Exact, ARRAYSIZE(Exact));
    if (SetVariable(L"PATHEXT", L".;.TXT"))
        CheckRoot(Folder, L"/f where-order-a", TextOnly, ARRAYSIZE(TextOnly));
}

static VOID
TestGrowth(PCWSTR Folder)
{
    WCHAR Names[GROW_FILES][32];
    MATCH_EXPECTATION Files[GROW_FILES];
    ULONG Index, Number;

    if (!SetVariable(L"PATH", L".") || !SetVariable(L"PATHEXT", L".TXT;.txt"))
        return;
    for (Index = ARRAYSIZE(Files); Index-- > 0; )
    {
        Number = Index < GROW_BASE_FILES ? Index : Index - GROW_SUFFIX_FILES;
        _snwprintf(Names[Index], ARRAYSIZE(Names[Index]), L"where-grow-%02lu%ls", Number,
                   Index < GROW_BASE_FILES ? L"" : L".txt");
        Files[Index].Name = Names[Index];
        Files[Index].Copies = Index < GROW_BASE_FILES ? 1 : 2;
        CreateTestFile(Folder, Names[Index], "growth fixture");
    }
    CheckRoot(Folder, L"/f where-grow-??", Files, ARRAYSIZE(Files));
    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
        Files[Index].Copies = 1;
    CheckRoot(Folder, L"/f where-grow-*", Files, ARRAYSIZE(Files));
}

START_TEST(where_match_order)
{
    static const PCWSTR Variables[] = { L"PATH", L"PATHEXT" };
    PWSTR Saved[ARRAYSIZE(Variables)] = { NULL };
    WCHAR Folder[MAX_PATH];
    ULONG Index;
    BOOL Success;

    for (Index = 0; Index < ARRAYSIZE(Variables); Index++)
    {
        Success = SaveVariable(Variables[Index], &Saved[Index]);
        ok(Success, "could not save '%ls'\n", Variables[Index]);
        if (!Success)
            goto FreeSaved;
    }
    if (!CreateTestFolder(Folder))
        goto FreeSaved;

    CreateTestFile(Folder, L"beta", NULL);
    CreateTestFile(Folder, L"alpha", NULL);
    CreateTestFile(Folder, L"where-order-Z.txt", "z");
    CreateTestFile(Folder, L"where-order-b.dat", "b data");
    CreateTestFile(Folder, L"where-order-b", "b");
    CreateTestFile(Folder, L"where-order-a.txt", "a txt");
    CreateTestFile(Folder, L"where-order-a.dat", "a data");
    CreateTestFile(Folder, L"where-order-a", "a");
    CreateTestFile(Folder, L"where-order-_a.txt", "underscore");
    CreateTestFile(Folder, L"where-order-plainTXT", "literal");
    CreateTestFile(Folder, L"where-order-plain.txt", "text");
    CreateTestFile(Folder, L"beta\\where-order-d.dat", "d");
    CreateTestFile(Folder, L"beta\\where-order-c.txt", "c");
    CreateTestFile(Folder, L"alpha\\where-order-b.dat", "b");
    CreateTestFile(Folder, L"alpha\\where-order-a.txt", "a");

    EnterTestFolder(Folder);
    TestOrder(Folder);
    TestSuffixes(Folder);
    TestGrowth(Folder);
    LeaveTestFolder();
    for (Index = 0; Index < ARRAYSIZE(Variables); Index++)
        SetVariable(Variables[Index], Saved[Index]);
    DeleteTestFolder(Folder);
FreeSaved:
    for (Index = 0; Index < ARRAYSIZE(Variables); Index++)
        free(Saved[Index]);
}
