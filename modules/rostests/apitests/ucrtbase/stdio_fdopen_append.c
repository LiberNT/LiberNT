/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test fdopen append-mode behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "stdio_fdopen_testlib.h"

static int SeedFile(const char *Path)
{
    FILE *File = fopen(Path, "wb");
    size_t Written = 0;
    int CloseResult = -1;

    ok(File != NULL, "failed to seed %s\n", Path);
    if (!File)
        return 0;
    Written = fwrite("abc", 1, 3, File);
    ok(Written == 3, "failed to write seed data\n");
    CloseResult = fclose(File);
    ok(CloseResult == 0, "failed to close seed file\n");
    return Written == 3 && CloseResult == 0;
}

static void CheckFileBytes(const char *Path, const char *Expected)
{
    char Data[8] = {0};
    FILE *File = fopen(Path, "rb");
    size_t Count = 0;
    int CloseResult;

    ok(File != NULL, "failed to open result file\n");
    if (File)
    {
        Count = fread(Data, 1, sizeof(Data), File);
        CloseResult = fclose(File);
        ok(CloseResult == 0, "failed to close result file\n");
    }
    ok(Count == strlen(Expected), "result length was %u, expected %u\n",
       (unsigned int)Count, (unsigned int)strlen(Expected));
    ok(memcmp(Data, Expected, strlen(Expected)) == 0, "result bytes differed\n");
}

static void CheckAppendWithoutFlag(const char *Label, int Wide)
{
    char Path[64];
    int Fd;
    FILE *Stream;
    long Pos;
    char Data[8] = {0};
    int CloseResult;

    if (!ReserveFdopenFixture(Path, sizeof(Path), Wide ? "append-wide" : "append-narrow"))
    {
        ok(0, "%s failed to reserve a unique fdopen fixture\n", Label);
        return;
    }
    if (!SeedFile(Path))
    {
        RemoveFdopenFixture(Path);
        return;
    }

    errno = 0;
    Fd = _open(Path, _O_RDWR | _O_BINARY);
    ok(Fd >= 0, "%s _open failed with errno %d\n", Label, errno);
    ok(errno == 0, "%s _open left errno %d\n", Label, errno);
    if (Fd < 0)
    {
        RemoveFdopenFixture(Path);
        return;
    }

    errno = 0;
    Stream = Wide ? _wfdopen(Fd, L"a+b") : _fdopen(Fd, "a+b");
    ok(Stream != NULL, "%s fdopen failed with errno %d\n", Label, errno);
    ok(errno == 0, "%s fdopen left errno %d\n", Label, errno);
    if (!Stream)
    {
        _close(Fd);
        RemoveFdopenFixture(Path);
        return;
    }

    errno = 0;
    Pos = ftell(Stream);
    ok(Pos == 0, "%s initial position was %ld\n", Label, Pos);
    ok(errno == 0, "%s initial ftell left errno %d\n", Label, errno);

    errno = 0;
    ok(fwrite("d", 1, 1, Stream) == 1, "%s write failed\n", Label);
    ok(errno == 0, "%s write left errno %d\n", Label, errno);

    errno = 0;
    Pos = ftell(Stream);
    ok(Pos == 1, "%s post-write position was %ld\n", Label, Pos);
    ok(errno == 0, "%s post-write ftell left errno %d\n", Label, errno);

    ok(fseek(Stream, 0, SEEK_SET) == 0, "%s rewind failed\n", Label);
    ok(fread(Data, 1, 4, Stream) == 3, "%s read count differed\n", Label);
    ok(memcmp(Data, "dbc", 3) == 0, "%s stream bytes differed\n", Label);
    CloseResult = fclose(Stream);
    ok(CloseResult == 0, "%s close failed\n", Label);

    if (CloseResult == 0)
        CheckFileBytes(Path, "dbc");
    RemoveFdopenFixture(Path);
}

START_TEST(stdio_fdopen_append)
{
    CheckAppendWithoutFlag("narrow", 0);
    CheckAppendWithoutFlag("wide", 1);
}
