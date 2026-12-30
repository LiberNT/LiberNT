/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify COMP setup and cleanup without modifying a directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <wchar.h>

typedef int BOOL;
typedef unsigned char BYTE;
typedef unsigned DWORD, ULONG;
typedef wchar_t WCHAR, *PWSTR;
typedef const WCHAR *PCWSTR;
typedef const char *PCSTR;

#define VOID void
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define START_TEST(name) static void name(void)
#define ok(test, ...) do { if (!(test)) Errors++; } while (0)
#define skip(...) (++Errors)
#define _wcsicmp wcscmp

enum
{
    Success, Collision, BadCurrent, FirstGroup, LastGroup = FirstGroup + 5,
    Binary, Offline, LongTemp, LongPath, Truncated
};
static int Failure, Errors, Enters, Leaves, Deletes, Groups, Runs, Invalid;

/* The path exists in both cases. Only a successful create confers ownership. */
#define GetTempPathW(size, path) (wcscpy(path, L"T/"), Failure == LongTemp ? (size) : 2u)
#define GetLongPathNameW(path, out, size) (wcscpy(out, path), Failure == LongPath ? (size) : 2u)
#define _snwprintf(...) (Failure == Truncated ? -1 : swprintf(__VA_ARGS__))
#define GetCurrentProcessId() 42ul
#define CreateDirectoryW(path, security) (Failure != Collision)
#define GetFileAttributesW(path) 0u
#define INVALID_FILE_ATTRIBUTES (~0u)
#include "folder.h"

#define EnterTestFolder(path) (++Enters)
#define LeaveTestFolder() (++Leaves)
#define DeleteTestFolder(path) (++Deletes)
#define GetCurrentDirectoryW(size, path) (wcscpy(path, Failure == BadCurrent ? L"X/" : Folder), wcslen(path))
#define GetACP() 1252
#define GetOEMCP() 437

static BOOL
Setup(BOOL Ready)
{
    if (Errors)
        Invalid++;
    ok(Ready, "fixture setup");
    return Ready;
}

#define MakeFiles(files, count) ((void)(count), Setup(Failure != FirstGroup + Groups++))
#define MakeData(name, data, size) ((void)(data), Setup(Failure != Binary))
#define MarkOffline(name, set) ((set) ? Setup(Failure != Offline) : TRUE)
#define RunCases(tests, count) do { (void)(count); if (Errors) Invalid++; Runs++; } while (0)
#define TestHelp() RunCases(NULL, 0)
#define TestClosedOutput() RunCases(NULL, 0)
#include "groups.h"

int
main(void)
{
    int Failed = 0;

    for (Failure = Success; Failure <= Truncated; ++Failure)
    {
        int Owned = Failure != Collision && Failure < LongTemp;
        int Expected = 0;

        if (Failure == Success)
            Expected = 6;
        else if (Failure >= FirstGroup && Failure <= LastGroup)
            Expected = Failure - FirstGroup + 1;
        else if (Failure == Binary || Failure == Offline)
            Expected = 2;

        Errors = Enters = Leaves = Deletes = Groups = Runs = Invalid = 0;
        comp();
        if (Errors != (Failure != Success) || Invalid || Enters != Owned || Leaves != Owned ||
            Deletes != Owned || Groups != Expected || (Failure == Success && Runs != 9))
        {
            fprintf(stderr, "case %d: errors %d, invalid %d, enter %d, leave %d, delete %d, groups %d, runs %d\n",
                    Failure, Errors, Invalid, Enters, Leaves, Deletes, Groups, Runs);
            Failed++;
        }
    }
    return Failed != 0;
}
