/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How CopyFile shares its files, and what it does with files that others have open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SHARES (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

static const struct { DWORD Access; PCSTR Name; } Opens[] =
{
    { 0, "nothing" }, { GENERIC_READ, "reading" }, { GENERIC_WRITE, "writing" }, { DELETE, "deleting" }
};

static WCHAR Source[MAX_PATH], Destination[MAX_PATH], Link[MAX_PATH];
static BOOL Looked;

static BOOL Fill(PCWSTR Path, PCSTR Text)
{
    DWORD Length = (DWORD)strlen(Text), Written = 0;
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    BOOL Filled;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Filled = WriteFile(File, Text, Length, &Written, NULL) && Written == Length;
    CloseHandle(File);
    return Filled;
}

static BOOL Holds(PCWSTR Path, PCSTR Text)
{
    CHAR Buffer[32];
    DWORD Read = 0;
    HANDLE File = CreateFileW(Path, GENERIC_READ, SHARES, NULL, OPEN_EXISTING, 0, NULL);
    BOOL Same;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Same = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL) && Read == strlen(Text) && !memcmp(Buffer, Text, Read);
    CloseHandle(File);
    return Same;
}

/* bit n: an open that shares n is let in */
static DWORD LetIn(PCWSTR Path, DWORD Access)
{
    DWORD Share, Result = 0;
    HANDLE File;

    for (Share = 0; Share <= SHARES; Share++)
    {
        File = CreateFileW(Path, Access, Share, NULL, OPEN_EXISTING, 0, NULL);
        if (File == INVALID_HANDLE_VALUE)
        {
            ok(GetLastError() == ERROR_SHARING_VIOLATION, "%S, access %lx, share %lu: error %lu\n", Path, Access, Share, GetLastError());
            continue;
        }
        Result |= 1 << Share;
        CloseHandle(File);
    }
    return Result;
}

static DWORD CALLBACK LookAtFiles(LARGE_INTEGER Size, LARGE_INTEGER Done, LARGE_INTEGER StreamSize, LARGE_INTEGER StreamDone,
                                  DWORD Stream, DWORD Reason, HANDLE From, HANDLE To, PVOID Data)
{
    /* others may read or delete the source, if they let it be read, and nobody gets at the destination */
    static const DWORD Of[] = { 0xff, 0xaa, 0, 0xaa }, Into[] = { 0xff, 0, 0, 0 };
    DWORD i, Result;

    if (Looked)
        return PROGRESS_CONTINUE;
    Looked = TRUE;
    for (i = 0; i < _countof(Opens); i++)
    {
        Result = LetIn(Source, Opens[i].Access);
        ok(Result == Of[i], "source, %s: %lx instead of %lx\n", Opens[i].Name, Result, Of[i]);
        Result = LetIn(Destination, Opens[i].Access);
        ok(Result == Into[i], "destination, %s: %lx instead of %lx\n", Opens[i].Name, Result, Into[i]);
    }
    return PROGRESS_CONTINUE;
}

static void TestInTheCopy(BOOL Exists)
{
    BOOL Copied;

    ok(Fill(Source, "source") && (Exists ? Fill(Destination, "old") : DeleteFileW(Destination)), "error %lu\n", GetLastError());
    Looked = FALSE;
    Copied = CopyFileExW(Source, Destination, LookAtFiles, NULL, NULL, 0);
    ok(Copied && Looked, "copied %d, looked %d, error %lu\n", Copied, Looked, GetLastError());
    ok(Holds(Destination, "source"), "the destination is not the source\n");
}

/* bit n of Expected: the copy works while somebody has the file open and shares n */
static void TestOpen(PCWSTR Held, PCWSTR From, PCWSTR To, DWORD Open, DWORD Expected)
{
    DWORD Share, Error;
    HANDLE File;
    BOOL Copied, Wanted;

    for (Share = 0; Share <= SHARES; Share++)
    {
        /* Windows 11 copies the file onto itself when it is held for writing and shared for reading and writing, which empties it */
        winetest_push_context("%s held for %s, share %lu", Held == Destination ? "destination" : To == Destination ? "source" :
                              To == Link ? "same file, to its link" : From == Link ? "same file, from its link" : "same file",
                              Opens[Open].Name, Share);
        Wanted = (Expected >> Share) & 1;
        if (!Fill(Source, "source") || !Fill(Destination, "old"))
        {
            ok(FALSE, "the files are not ready, error %lu\n", GetLastError());
            winetest_pop_context();
            continue;
        }
        File = CreateFileW(Held, Opens[Open].Access, Share, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "not held, error %lu\n", GetLastError());
        if (File != INVALID_HANDLE_VALUE)
        {
            SetLastError(NO_ERROR);
            Copied = CopyFileW(From, To, FALSE);
            Error = GetLastError();
            CloseHandle(File);
            ok(Copied == Wanted && Error == (Wanted ? NO_ERROR : ERROR_SHARING_VIOLATION), "copied %d, error %lu\n", Copied, Error);
            ok(Holds(Source, "source"), "the source has changed\n");
            ok(Holds(Destination, Wanted ? "source" : "old"), "the destination is wrong\n");
        }
        winetest_pop_context();
    }
}

static void TestItself(PCWSTR From, PCWSTR To)
{
    BOOL Copied;
    DWORD Error;

    SetLastError(NO_ERROR);
    Copied = CopyFileW(From, To, FALSE);
    Error = GetLastError();
    ok(!Copied && Error == ERROR_SHARING_VIOLATION, "%S to %S: copied %d, error %lu\n", From, To, Copied, Error);
    ok(Holds(Source, "source"), "the file has changed\n");
}

static DWORD CALLBACK Cancel(LARGE_INTEGER Size, LARGE_INTEGER Done, LARGE_INTEGER StreamSize, LARGE_INTEGER StreamDone,
                             DWORD Stream, DWORD Reason, HANDLE From, HANDLE To, PVOID Data)
{
    return PROGRESS_CANCEL;
}

/* Windows 11 begins these copies and loses the data */
static void TestStreamsOfTheFile(void)
{
    WCHAR Stream[MAX_PATH + 8], LinkStream[MAX_PATH + 8];
    const struct { PCSTR Way; PCWSTR From, To; } Copies[] =
    {
        { "stream over its file", Stream, Source }, { "stream over a link of its file", Stream, Link },
        { "stream of a link over the file", LinkStream, Source }, { "file over its stream", Source, Stream },
    };
    DWORD Copy, Canceled, Error;
    BOOL Copied;

    swprintf(Stream, _countof(Stream), L"%ls:s", Source);
    swprintf(LinkStream, _countof(LinkStream), L"%ls:s", Link);
    for (Copy = 0; Copy < _countof(Copies); Copy++)
    {
        for (Canceled = 0; Canceled <= 1; Canceled++)
        {
            winetest_push_context("%s, canceled %lu", Copies[Copy].Way, Canceled);
            DeleteFileW(Link);
            DeleteFileW(Source);
            if (!Fill(Source, "source") || !Fill(Stream, "stream") || !CreateHardLinkW(Link, Source, NULL))
            {
                skip("no streams or no hard links here, error %lu\n", GetLastError());
                winetest_pop_context();
                return;
            }
            SetLastError(NO_ERROR);
            Copied = CopyFileExW(Copies[Copy].From, Copies[Copy].To, Canceled ? Cancel : NULL, NULL, NULL, 0);
            Error = GetLastError();
            ok(!Copied && Error == ERROR_SHARING_VIOLATION, "copied %d, error %lu\n", Copied, Error);
            ok(Holds(Source, "source"), "the file has changed\n");
            ok(Holds(Stream, "stream"), "the stream has changed\n");
            ok(Holds(Link, "source"), "the link has changed\n");
            winetest_pop_context();
        }
    }
}

START_TEST(CopyFileSharing)
{
    WCHAR Folder[MAX_PATH - 20];
    DWORD Length = GetTempPathW(_countof(Folder), Folder), Open;
    BOOL Linked;

    ok(Length && Length < _countof(Folder), "no temporary folder, error %lu\n", GetLastError());
    if (!Length || Length >= _countof(Folder))
        return;
    swprintf(Source, _countof(Source), L"%lscfs%lu.a", Folder, GetCurrentProcessId());
    swprintf(Destination, _countof(Destination), L"%lscfs%lu.b", Folder, GetCurrentProcessId());
    swprintf(Link, _countof(Link), L"%lscfs%lu.c", Folder, GetCurrentProcessId());

    if (Fill(Source, "source") && Fill(Destination, "old"))
    {
        TestInTheCopy(TRUE);
        TestInTheCopy(FALSE);
        Linked = CreateHardLinkW(Link, Source, NULL);
        if (!Linked)
            skip("no hard links here, error %lu\n", GetLastError());
        for (Open = 0; Open < _countof(Opens); Open++)
        {
            static const DWORD To[] = { 0xff, 0xcc, 0xcc, 0 }, From[] = { 0xff, 0xaa, 0xaa, 0xaa };

            TestOpen(Destination, Source, Destination, Open, To[Open]);
            TestOpen(Source, Source, Destination, Open, From[Open]);
            TestOpen(Source, Source, Source, Open, 0);
            if (Linked)
            {
                TestOpen(Source, Source, Link, Open, 0);
                TestOpen(Source, Link, Source, Open, 0);
            }
        }
        ok(Fill(Source, "source"), "error %lu\n", GetLastError());
        TestItself(Source, Source);
        if (Linked)
        {
            TestItself(Source, Link);
            TestItself(Link, Source);
        }
    }
    else
    {
        ok(FALSE, "the files cannot be written, error %lu\n", GetLastError());
    }
    TestStreamsOfTheFile();
    DeleteFileW(Link);
    DeleteFileW(Source);
    DeleteFileW(Destination);
}
