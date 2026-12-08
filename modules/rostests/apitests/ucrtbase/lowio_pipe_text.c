/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test text-mode lowio pipe translation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <string.h>

START_TEST(lowio_pipe_text)
{
    unsigned char Buffer[16];
    int Fds[2];
    int Count;
    DWORD Done;
    HANDLE OsHandle;

    Fds[0] = Fds[1] = -1;
    ok(_pipe(Fds, 4096, _O_TEXT | _O_NOINHERIT) == 0, "text pipe creation failed\n");
    ok(_write(Fds[1], "a\nb", 3) == 3, "text pipe write failed\n");
    OsHandle = (HANDLE)_get_osfhandle(Fds[0]);
    memset(Buffer, 0x55, sizeof(Buffer));
    Done = 0;
    ok(ReadFile(OsHandle, Buffer, 8, &Done, NULL) != 0, "raw pipe read failed\n");
    ok(Done == 4, "raw text pipe byte count %lu\n", (unsigned long)Done);
    ok(memcmp(Buffer, "a\r\nb", 4) == 0, "raw text pipe bytes mismatch\n");
    ok(Buffer[4] == 0x55, "raw text pipe guard %02x\n", Buffer[4]);
    ok(_close(Fds[0]) == 0, "text read close failed\n");
    ok(_close(Fds[1]) == 0, "text write close failed\n");

    Fds[0] = Fds[1] = -1;
    ok(_pipe(Fds, 4096, _O_TEXT | _O_NOINHERIT) == 0, "second text pipe creation failed\n");
    OsHandle = (HANDLE)_get_osfhandle(Fds[1]);
    Done = 0;
    ok(WriteFile(OsHandle, "x\r\ny", 4, &Done, NULL) != 0, "raw pipe write failed\n");
    ok(Done == 4, "raw pipe write count %lu\n", (unsigned long)Done);
    memset(Buffer, 0x55, sizeof(Buffer));
    Count = _read(Fds[0], Buffer, 8);
    ok(Count == 3, "text translated read count %d\n", Count);
    ok(memcmp(Buffer, "x\ny", 3) == 0, "text translated bytes mismatch\n");
    ok(_close(Fds[0]) == 0, "second text read close failed\n");
    ok(_close(Fds[1]) == 0, "second text write close failed\n");

    Fds[0] = Fds[1] = -1;
    ok(_pipe(Fds, 4096, _O_NOINHERIT) == 0, "default pipe creation failed\n");
    ok(_write(Fds[1], "z\n", 2) == 2, "default pipe write failed\n");
    OsHandle = (HANDLE)_get_osfhandle(Fds[0]);
    memset(Buffer, 0x55, sizeof(Buffer));
    Done = 0;
    ok(ReadFile(OsHandle, Buffer, 4, &Done, NULL) != 0, "default raw pipe read failed\n");
    ok(Done == 3, "default raw byte count %lu\n", (unsigned long)Done);
    ok(memcmp(Buffer, "z\r\n", 3) == 0, "default raw bytes mismatch\n");
    ok(_close(Fds[0]) == 0, "default read close failed\n");
    ok(_close(Fds[1]) == 0, "default write close failed\n");
}
