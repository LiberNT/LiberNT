/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify tree.com releases every allocation on each exit path
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The production tree.c is compiled into this test binary with its heap
 * entry points interposed through the tracker in treealloc.c.  Each case
 * drives the real wmain and then requires a balanced ledger: nothing still
 * allocated, no invalid or double frees, and every allocation released.
 * On the unfixed source the success walk leaves the command-line copy and
 * the two 64 KiB work buffers allocated, so the balance checks pin the fix.
 */

#include "treealloc.h"

#include <apitest.h>
#include <strsafe.h>

int tree_wmain(int argc, WCHAR *argv[]);

static WCHAR CommandLine[4 * MAX_PATH + 64];

LPWSTR WINAPI TreeTestGetCommandLineW(void)
{
    return CommandLine;
}

static HANDLE RealOutput;
static HANDLE NullOutput;

static void SilenceOutput(void)
{
    RealOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    NullOutput = CreateFileW(L"NUL",
                             GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE,
                             NULL,
                             OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL,
                             NULL);
    if (NullOutput != INVALID_HANDLE_VALUE)
        SetStdHandle(STD_OUTPUT_HANDLE, NullOutput);
}

static void RestoreOutput(void)
{
    if (NullOutput != INVALID_HANDLE_VALUE)
    {
        SetStdHandle(STD_OUTPUT_HANDLE, RealOutput);
        CloseHandle(NullOutput);
        NullOutput = INVALID_HANDLE_VALUE;
    }
}

static HANDLE CaptureOutput;

/* Case 1 additionally proves the recursive walk ran by capturing the output
   and checking it for one nested entry; the other cases only need silence. */
static void CaptureOutputBegin(const WCHAR *CapturePath)
{
    RealOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    CaptureOutput = CreateFileW(CapturePath,
                                GENERIC_WRITE,
                                FILE_SHARE_READ,
                                NULL,
                                CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL,
                                NULL);
    if (CaptureOutput != INVALID_HANDLE_VALUE)
        SetStdHandle(STD_OUTPUT_HANDLE, CaptureOutput);
}

static void CaptureOutputEnd(void)
{
    if (CaptureOutput != INVALID_HANDLE_VALUE)
    {
        SetStdHandle(STD_OUTPUT_HANDLE, RealOutput);
        CloseHandle(CaptureOutput);
        CaptureOutput = INVALID_HANDLE_VALUE;
    }
}

/* Scan the capture for the nested entry name in either character width:
   the walk can only print it when it really descended into alpha\\beta. */
static BOOL CaptureContainsNested(const WCHAR *CapturePath)
{
    HANDLE File;
    static BYTE Buffer[256 * 1024];
    DWORD Bytes = 0;
    static const char Narrow[] = "two.txt";
    static const WCHAR Wide[] = L"two.txt";
    DWORD i;
    BOOL Found = FALSE;

    File = CreateFileW(CapturePath,
                       GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL,
                       OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    ReadFile(File, Buffer, sizeof(Buffer), &Bytes, NULL);
    CloseHandle(File);

    for (i = 0; i + sizeof(Narrow) - 1 <= Bytes && !Found; i++)
        if (memcmp(Buffer + i, Narrow, sizeof(Narrow) - 1) == 0)
            Found = TRUE;
    for (i = 0; i + sizeof(Wide) - sizeof(WCHAR) <= Bytes && !Found; i++)
        if (memcmp(Buffer + i, Wide, sizeof(Wide) - sizeof(WCHAR)) == 0)
            Found = TRUE;
    return Found;
}

static void BuildCommandLine(const WCHAR *Arguments)
{
    lstrcpynW(CommandLine, L"tree.com ", ARRAYSIZE(CommandLine));
    lstrcatW(CommandLine, Arguments);
}

static void CheckBalanced(const char *Case)
{
    ok_eq_uint(TreeTrackInvalidFrees(), 0);
    ok_eq_uint(TreeTrackDoubleFrees(), 0);
    ok_eq_uint(TreeTrackOverflows(), 0);
    ok_eq_uint(TreeTrackActiveCount(), 0);
    ok(TreeTrackFreeCount() == TreeTrackCount(),
       "%s: %u allocations but only %u freed\n",
       Case, TreeTrackCount(), TreeTrackFreeCount());
}

static BOOL CreateFixtureFile(const WCHAR *Path)
{
    HANDLE File;

    File = CreateFileW(Path,
                       GENERIC_WRITE,
                       0,
                       NULL,
                       CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

static void RemoveFixture(const WCHAR *Fixture)
{
    WCHAR Path[2 * MAX_PATH];

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\alpha\\one.txt", Fixture);
    DeleteFileW(Path);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\alpha\\beta\\two.txt", Fixture);
    DeleteFileW(Path);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\three.txt", Fixture);
    DeleteFileW(Path);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\alpha\\beta", Fixture);
    RemoveDirectoryW(Path);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\alpha", Fixture);
    RemoveDirectoryW(Path);
    RemoveDirectoryW(Fixture);
}

START_TEST(ownership)
{
    WCHAR TempRoot[MAX_PATH];
    WCHAR Fixture[MAX_PATH];
    WCHAR Path[2 * MAX_PATH];
    WCHAR CapturePath[2 * MAX_PATH];
    DWORD Length;
    DWORD Attempt;
    BOOL Created;
    int Result;
    UINT WalkAllocations;

    Length = GetTempPathW(ARRAYSIZE(TempRoot), TempRoot);
    ok(Length != 0 && Length < ARRAYSIZE(TempRoot), "GetTempPathW failed with %lu\n", GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(TempRoot))
        return;

    /* A fresh fixture directory this run owns, retried until creation proves
       no leftover directory is being reused: two nested directories and
       three files so the recursive walk exercises the list growth paths. */
    Created = FALSE;
    for (Attempt = 0; Attempt < 16 && !Created; Attempt++)
    {
        StringCchPrintfW(Fixture,
                         ARRAYSIZE(Fixture),
                         L"%slnttreeown%lu-%lu",
                         TempRoot,
                         GetCurrentProcessId(),
                         Attempt);
        Created = CreateDirectoryW(Fixture, NULL);
    }
    ok(Created, "failed to create a fresh fixture directory, last error %lu\n", GetLastError());
    if (!Created)
        return;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\alpha", Fixture);
    ok_bool_true(CreateDirectoryW(Path, NULL), "CreateDirectoryW alpha");
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\alpha\\beta", Fixture);
    ok_bool_true(CreateDirectoryW(Path, NULL), "CreateDirectoryW beta");
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\alpha\\one.txt", Fixture);
    ok(CreateFixtureFile(Path), "fixture file one.txt");
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\alpha\\beta\\two.txt", Fixture);
    ok(CreateFixtureFile(Path), "fixture file two.txt");
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\three.txt", Fixture);
    ok(CreateFixtureFile(Path), "fixture file three.txt");

    /* Case 1: successful recursive walk with files and ASCII glyphs.  The
       unfixed source leaves the command-line copy and both work buffers
       allocated here, so the balance checks pin the ownership fix. */
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\"%s\" /a /f", Fixture);
    BuildCommandLine(Path);
    StringCchPrintfW(CapturePath, ARRAYSIZE(CapturePath), L"%s\\capture.out", Fixture);
    TreeTrackReset();
    CaptureOutputBegin(CapturePath);
    Result = tree_wmain(1, NULL);
    CaptureOutputEnd();
    WalkAllocations = TreeTrackCount();
    ok_eq_int(Result, 0);
    ok(WalkAllocations >= 3, "walk exercised only %u allocations\n", WalkAllocations);
    /* the invalid-path exit satisfies the same exit code and allocation
       count as the walk; only the output distinguishes them, so require
       one nested entry only the recursive descent can print */
    ok(CaptureContainsNested(CapturePath),
       "walk output does not contain the nested entry two.txt; "
       "the recursive walk cannot be told from the invalid-path exit\n");
    CheckBalanced("walk");

    /* Case 2: path that does not exist takes the invalid-path exit. */
    BuildCommandLine(L"\"Z:\\lnttreeown-not-present\" /a /f");
    TreeTrackReset();
    SilenceOutput();
    Result = tree_wmain(1, NULL);
    RestoreOutput();
    ok_eq_int(Result, 0);
    CheckBalanced("invalid-path");

    /* Case 3: the usage output exit. */
    BuildCommandLine(L"/?");
    TreeTrackReset();
    SilenceOutput();
    Result = tree_wmain(1, NULL);
    RestoreOutput();
    ok_eq_int(Result, 0);
    CheckBalanced("usage");

    /* Case 4: too many parameters takes the early exit after parsing. */
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\"%s\" \"%s\\alpha\" /a", Fixture, Fixture);
    BuildCommandLine(Path);
    TreeTrackReset();
    SilenceOutput();
    Result = tree_wmain(1, NULL);
    RestoreOutput();
    ok_eq_int(Result, 0);
    CheckBalanced("too-many-parameters");

    /* Case 5: the Path allocation fails.  The command-line copy and the
       successful Prefix allocation must both still be released: the partial
       construction unwinds completely. */
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\"%s\" /a /f", Fixture);
    BuildCommandLine(Path);
    TreeTrackReset();
    TreeTrackFailAllocation(2);
    SilenceOutput();
    Result = tree_wmain(1, NULL);
    RestoreOutput();
    ok_eq_int(Result, 1);
    ok(TreeTrackCount() == 2, "path-failure walk saw %u allocations, want 2\n", TreeTrackCount());
    CheckBalanced("path-allocation-failure");

    /* Case 6: the Prefix allocation fails.  The successful Path allocation
       must be released by the same cleanup, not leak through the early
       exit. */
    BuildCommandLine(Path);
    TreeTrackReset();
    TreeTrackFailAllocation(3);
    SilenceOutput();
    Result = tree_wmain(1, NULL);
    RestoreOutput();
    ok_eq_int(Result, 1);
    ok(TreeTrackCount() == 2, "prefix-failure walk saw %u allocations, want 2\n", TreeTrackCount());
    CheckBalanced("prefix-allocation-failure");

    RemoveFixture(Fixture);
}
