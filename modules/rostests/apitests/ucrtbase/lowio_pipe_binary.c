/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test binary lowio pipe transfer and end-of-file behavior
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <string.h>

START_TEST(lowio_pipe_binary)
{
    static const unsigned char Input[5] = { 'a', 0, '\r', '\n', 'b' };
    unsigned char Buffer[8];
    int Fds[2];
    int Count;
    int Result;

    Fds[0] = Fds[1] = -1;
    errno = 7;
    Result = _pipe(Fds, 4096, _O_BINARY | _O_NOINHERIT);
    ok(Result == 0, "pipe creation failed\n");
    ok(errno == 7, "pipe creation errno %d\n", errno);
    if (Result != 0)
        return;
    Result = _write(Fds[1], Input, sizeof(Input));
    ok(Result == (int)sizeof(Input), "pipe write failed\n");
    if (Result != (int)sizeof(Input))
    {
        _close(Fds[1]);
        _close(Fds[0]);
        return;
    }

    /* Close and check the writer before the dependent reads: with the write
     * end closed a regressed write reports through the assertions below
     * instead of blocking the reads. */
    errno = 7;
    Result = _close(Fds[1]);
    ok(Result == 0, "write close failed\n");
    ok(errno == 7, "write close errno %d\n", errno);
    if (Result != 0)
    {
        /* With the write end still open the reads below would block. */
        _close(Fds[0]);
        return;
    }

    memset(Buffer, 0x55, sizeof(Buffer));
    Count = _read(Fds[0], Buffer, 2);
    ok(Count == 2, "first read count %d\n", Count);
    ok(Buffer[0] == 'a', "first read byte zero %02x\n", Buffer[0]);
    ok(Buffer[1] == 0, "first read byte one %02x\n", Buffer[1]);
    ok(Buffer[2] == 0x55, "first read guard %02x\n", Buffer[2]);

    memset(Buffer, 0x55, sizeof(Buffer));
    Count = _read(Fds[0], Buffer, 3);
    ok(Count == 3, "second read count %d\n", Count);
    ok(memcmp(Buffer, Input + 2, 3) == 0, "second read bytes mismatch\n");
    ok(Buffer[3] == 0x55, "second read guard %02x\n", Buffer[3]);

    Count = _read(Fds[0], Buffer, sizeof(Buffer));
    ok(Count == 0, "eof read count %d\n", Count);
    ok(errno == 7, "eof read errno %d\n", errno);
    Count = _read(Fds[0], Buffer, sizeof(Buffer));
    ok(Count == 0, "repeated eof read count %d\n", Count);
    ok(errno == 7, "repeated eof read errno %d\n", errno);
    ok(_close(Fds[0]) == 0, "read close failed\n");
}
