/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test fdopen newline translation behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>

#include "stdio_fdopen_testlib.h"

static void CheckFileBytes(const char *Path, const char *Expected, size_t ExpectedLength)
{
    char Data[16] = {0};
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
    ok(Count == ExpectedLength, "result length was %u, expected %u\n",
       (unsigned int)Count, (unsigned int)ExpectedLength);
    ok(memcmp(Data, Expected, ExpectedLength) == 0, "result bytes differed\n");
}

static void CheckTranslation(const char *Label, int OpenBinary, const char *Mode,
                             const char *Expected, size_t ExpectedLength)
{
    char Path[64];
    char Tag[8];
    int Flags = _O_CREAT | _O_TRUNC | _O_RDWR | (OpenBinary ? _O_BINARY : _O_TEXT);
    int Fd;
    FILE *Stream;
    int CloseResult;

    snprintf(Tag, sizeof(Tag), "%c%s", OpenBinary ? 'b' : 't', Mode);
    if (!ReserveFdopenFixture(Path, sizeof(Path), Tag))
    {
        ok(0, "%s failed to reserve a unique fdopen fixture\n", Label);
        return;
    }

    errno = 0;
    Fd = _open(Path, Flags, 0644);
    ok(Fd >= 0, "%s _open failed with errno %d\n", Label, errno);
    if (!OpenBinary)
        ok(errno == EINVAL, "%s text _open left errno %d\n", Label, errno);
    else
        ok(errno == 0, "%s binary _open left errno %d\n", Label, errno);
    if (Fd < 0)
    {
        RemoveFdopenFixture(Path);
        return;
    }

    errno = 0;
    Stream = _fdopen(Fd, Mode);
    ok(Stream != NULL, "%s fdopen failed with errno %d\n", Label, errno);
    ok(errno == 0, "%s fdopen left errno %d\n", Label, errno);
    if (!Stream)
    {
        _close(Fd);
        RemoveFdopenFixture(Path);
        return;
    }

    errno = 0;
    ok(fwrite("a\nb", 1, 3, Stream) == 3, "%s write failed\n", Label);
    ok(errno == 0, "%s write left errno %d\n", Label, errno);
    CloseResult = fclose(Stream);
    ok(CloseResult == 0, "%s close failed\n", Label);

    if (CloseResult == 0)
        CheckFileBytes(Path, Expected, ExpectedLength);
    RemoveFdopenFixture(Path);
}

START_TEST(stdio_fdopen_translation)
{
    static const char LF[] = { 'a', '\n', 'b' };
    static const char CRLF[] = { 'a', '\r', '\n', 'b' };

    CheckTranslation("binary wt", 1, "wt", LF, sizeof(LF));
    CheckTranslation("binary wb", 1, "wb", LF, sizeof(LF));
    CheckTranslation("text wt", 0, "wt", CRLF, sizeof(CRLF));
    CheckTranslation("text wb", 0, "wb", CRLF, sizeof(CRLF));
}
