/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for lowio descriptor duplication, modes, and pipes
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "lowio_testlib.h"

static void CheckPipeData(const unsigned char *Buffer, const unsigned char *Expected, unsigned int Count)
{
    unsigned int i;

    for (i = 0; i < Count; ++i)
        ok(Buffer[i] == Expected[i], "pipe byte %u was %02x, expected %02x\n",
           i, Buffer[i], Expected[i]);
}

START_TEST(lowio_descriptors)
{
    static const unsigned char Data[3] = "abc";
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(LowioInvalidHandler);
    unsigned char Buffer[8];
    char Path[64];
    int Fd, Dup, Spare, Result;
    int PipeWrite;
    int PipeFds[2], TextPipeFds[2];

    Fd = CreateLowioFile("desc", Data, sizeof(Data), Path, sizeof(Path));
    ok(Fd >= 0, "failed to open test file, fd=%d errno=%d\n", Fd, errno);
    if (Fd < 0)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    ResetLowioState();
    Dup = _dup(Fd);
    ok(Dup >= 0, "dup returned %d\n", Dup);
    ok(errno == 7, "dup errno=%d\n", errno);
    ok((unsigned long)_doserrno == 7, "dup doserrno=%lu\n", (unsigned long)_doserrno);
    ok(LowioHandlerCalls == 0, "dup invoked the invalid parameter handler\n");

    if (Dup >= 0)
    {
        ResetLowioState();
        CheckLowioCall("write-original", _write(Fd, "X", 1), 1, 7, 7, 0);
        ResetLowioState();
        CheckLowioCall("tell-original", _tell(Fd), 1, 7, 7, 0);
        ResetLowioState();
        CheckLowioCall("tell-dup", _tell(Dup), 1, 7, 7, 0);
    }

    Spare = _open(Path, _O_RDWR | _O_BINARY);
    ok(Spare >= 0, "failed to open spare descriptor, fd=%d errno=%d\n", Spare, errno);
    if (Spare >= 0)
    {
        ResetLowioState();
        CheckLowioCall("dup2-open-target", _dup2(Fd, Spare), 0, 7, 7, 0);
        ResetLowioState();
        CheckLowioCall("tell-target", _tell(Spare), 1, 7, 7, 0);
        ResetLowioState();
        CheckLowioCall("write-target", _write(Spare, "Y", 1), 1, 7, 7, 0);
        ResetLowioState();
        CheckLowioCall("tell-original-after-target", _tell(Fd), 2, 7, 7, 0);
    }

    ResetLowioState();
    CheckLowioCall("dup2-same", _dup2(Fd, Fd), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("dup-negative", _dup(-1), -1, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("dup2-bad-source", _dup2(-1, Fd), -1, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("dup2-bad-target", _dup2(Fd, -1), -1, EBADF, 0, 1);

    ResetLowioState();
    CheckLowioCall("isatty-file", _isatty(Fd), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("isatty-negative", _isatty(-1), 0, EBADF, 7, 1);

    ResetLowioState();
    CheckLowioCall("setmode-binary", _setmode(Fd, _O_BINARY), _O_BINARY, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("setmode-text", _setmode(Fd, _O_TEXT), _O_BINARY, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("setmode-binary-again", _setmode(Fd, _O_BINARY), _O_TEXT, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("setmode-invalid", _setmode(Fd, 12345), -1, EINVAL, 7, 1);
    ResetLowioState();
    CheckLowioCall("setmode-badfd", _setmode(-1, _O_BINARY), -1, EBADF, 7, 1);

    PipeFds[0] = PipeFds[1] = -1;
    ResetLowioState();
    Result = _pipe(PipeFds, 4096, _O_BINARY);
    ok(Result == 0, "binary pipe returned %d\n", Result);
    ok(PipeFds[0] >= 0, "binary pipe input fd was %d\n", PipeFds[0]);
    ok(PipeFds[1] >= 0, "binary pipe output fd was %d\n", PipeFds[1]);
    ok(PipeFds[0] != PipeFds[1], "binary pipe used one descriptor twice\n");
    ok(errno == 7, "binary pipe errno=%d\n", errno);
    ok((unsigned long)_doserrno == 7, "binary pipe doserrno=%lu\n", (unsigned long)_doserrno);
    ok(LowioHandlerCalls == 0, "binary pipe invoked the invalid parameter handler\n");
    if (Result == 0)
    {
        ResetLowioState();
        PipeWrite = _write(PipeFds[1], "abc", 3);
        CheckLowioCall("pipe-write", PipeWrite, 3, 7, 7, 0);
        if (PipeWrite == 3)
        {
            int PipeClose;

            ResetLowioState();
            PipeClose = _close(PipeFds[1]);
            CheckLowioCall("pipe-close-out-before-read", PipeClose, 0, 7, 7, 0);
            if (PipeClose == 0)
            {
                PipeFds[1] = -1;
                memset(Buffer, 0xcc, sizeof(Buffer));
                ResetLowioState();
                CheckLowioCall("pipe-read-two", _read(PipeFds[0], Buffer, 2), 2, 7, 7, 0);
                CheckPipeData(Buffer, (const unsigned char *)"ab", 2);
                memset(Buffer, 0xcc, sizeof(Buffer));
                ResetLowioState();
                CheckLowioCall("pipe-read-rest", _read(PipeFds[0], Buffer, 2), 1, 7, 7, 0);
                CheckPipeData(Buffer, (const unsigned char *)"c", 1);
            }
        }
        ResetLowioState();
        CheckLowioCall("pipe-close-in", _close(PipeFds[0]), 0, 7, 7, 0);
        if (PipeFds[1] >= 0)
        {
            ResetLowioState();
            CheckLowioCall("pipe-close-out", _close(PipeFds[1]), 0, 7, 7, 0);
        }
    }

    TextPipeFds[0] = TextPipeFds[1] = -1;
    ResetLowioState();
    Result = _pipe(TextPipeFds, 4096, _O_TEXT);
    ok(Result == 0, "text pipe returned %d\n", Result);
    ok(errno == 7, "text pipe errno=%d\n", errno);
    ok(LowioHandlerCalls == 0, "text pipe invoked the invalid parameter handler\n");
    if (Result == 0)
    {
        ResetLowioState();
        PipeWrite = _write(TextPipeFds[1], "a\nb", 3);
        CheckLowioCall("textpipe-write", PipeWrite, 3, 7, 7, 0);
        if (PipeWrite == 3)
        {
            int TextPipeClose;

            ResetLowioState();
            TextPipeClose = _close(TextPipeFds[1]);
            CheckLowioCall("textpipe-close-out-before-read", TextPipeClose, 0, 7, 7, 0);
            if (TextPipeClose == 0)
            {
                TextPipeFds[1] = -1;
                memset(Buffer, 0xcc, sizeof(Buffer));
                ResetLowioState();
                CheckLowioCall("textpipe-read", _read(TextPipeFds[0], Buffer, 8), 3, 7, 7, 0);
                CheckPipeData(Buffer, (const unsigned char *)"a\nb", 3);
            }
        }
        _close(TextPipeFds[0]);
        if (TextPipeFds[1] >= 0)
            _close(TextPipeFds[1]);
    }

    ResetLowioState();
    CheckLowioCall("pipe-null", _pipe(NULL, 4096, _O_BINARY), -1, EINVAL, 0, 1);

    PipeFds[0] = PipeFds[1] = -1;
    ResetLowioState();
    Result = _pipe(PipeFds, 0, _O_BINARY);
    ok(Result == 0, "zero-size pipe returned %d\n", Result);
    ok(PipeFds[0] >= 0, "zero-size pipe input fd was %d\n", PipeFds[0]);
    ok(PipeFds[1] >= 0, "zero-size pipe output fd was %d\n", PipeFds[1]);
    ok(errno == 7, "zero-size pipe errno=%d\n", errno);
    ok(LowioHandlerCalls == 0, "zero-size pipe invoked the invalid parameter handler\n");
    if (PipeFds[0] >= 0)
        _close(PipeFds[0]);
    if (PipeFds[1] >= 0)
        _close(PipeFds[1]);

    PipeFds[0] = PipeFds[1] = -1;
    ResetLowioState();
    CheckLowioCall("pipe-invalid-mode", _pipe(PipeFds, 4096, 12345), -1, EINVAL, 0, 1);
    ok(PipeFds[0] == -1, "invalid-mode pipe wrote input fd %d\n", PipeFds[0]);
    ok(PipeFds[1] == -1, "invalid-mode pipe wrote output fd %d\n", PipeFds[1]);

    if (Spare >= 0)
        _close(Spare);
    if (Dup >= 0)
        _close(Dup);
    _close(Fd);
    _unlink(Path);
    _set_invalid_parameter_handler(OldHandler);
}
