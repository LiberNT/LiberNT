/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for lowio reads, writes, resizing, and committing files
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "lowio_testlib.h"

START_TEST(lowio_transfer)
{
    static const unsigned char Data[10] = "0123456789";
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(LowioInvalidHandler);
    unsigned char Buffer[16];
    int Fd = CreateLowioFile("lowiopos-io.tmp", Data, sizeof(Data));

    ok(Fd >= 0, "failed to open test file, fd=%d errno=%d\n", Fd, errno);
    if (Fd < 0)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    memset(Buffer, 0xcc, sizeof(Buffer));
    ResetLowioState();
    CheckLowioCall("read-four", _read(Fd, Buffer, 4), 4, 7, 7, 0);
    ok(Buffer[0] == '0', "read-four byte0=%02x\n", Buffer[0]);
    ok(Buffer[1] == '1', "read-four byte1=%02x\n", Buffer[1]);
    ok(Buffer[2] == '2', "read-four byte2=%02x\n", Buffer[2]);
    ok(Buffer[3] == '3', "read-four byte3=%02x\n", Buffer[3]);
    ok(Buffer[4] == 0xcc, "read-four byte4=%02x\n", Buffer[4]);
    ok(Buffer[5] == 0xcc, "read-four byte5=%02x\n", Buffer[5]);
    ResetLowioState();
    CheckLowioCall("tell-after-read", _tell(Fd), 4, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("read-zero-null", _read(Fd, NULL, 0), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("read-null", _read(Fd, NULL, 1), -1, EINVAL, 0, 1);
    ResetLowioState();
    CheckLowioCall("read-oversize", _read(Fd, Buffer, 0x80000000u), -1, EINVAL, 0, 1);

    _lseek(Fd, 0, SEEK_END);
    memset(Buffer, 0xcc, sizeof(Buffer));
    ResetLowioState();
    CheckLowioCall("read-at-end", _read(Fd, Buffer, 4), 0, 7, 7, 0);
    ok(Buffer[0] == 0xcc, "read-at-end byte0=%02x\n", Buffer[0]);
    ok(Buffer[1] == 0xcc, "read-at-end byte1=%02x\n", Buffer[1]);
    ResetLowioState();
    CheckLowioCall("eof-after-end-read", _eof(Fd), 1, 7, 7, 0);

    ResetLowioState();
    CheckLowioCall("write-two", _write(Fd, "ab", 2), 2, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("filelength-after-write", _filelength(Fd), 12, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("write-zero-null", _write(Fd, NULL, 0), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("write-null", _write(Fd, NULL, 1), -1, EINVAL, 0, 1);
    ResetLowioState();
    CheckLowioCall("commit-write-file", _commit(Fd), 0, 7, 7, 0);

    ResetLowioState();
    CheckLowioCall("chsize-truncate", _chsize(Fd, 5), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("filelength-after-truncate", _filelength(Fd), 5, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("tell-after-truncate", _tell(Fd), 12, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("chsize-extend", _chsize(Fd, 8), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("filelength-after-extend", _filelength(Fd), 8, 7, 7, 0);

    _lseek(Fd, 5, SEEK_SET);
    memset(Buffer, 0xcc, sizeof(Buffer));
    ResetLowioState();
    CheckLowioCall("read-extended-zeroes", _read(Fd, Buffer, 3), 3, 7, 7, 0);
    ok(Buffer[0] == 0, "read-extended byte0=%02x\n", Buffer[0]);
    ok(Buffer[1] == 0, "read-extended byte1=%02x\n", Buffer[1]);
    ok(Buffer[2] == 0, "read-extended byte2=%02x\n", Buffer[2]);
    ok(Buffer[3] == 0xcc, "read-extended byte3=%02x\n", Buffer[3]);
    ResetLowioState();
    CheckLowioCall("chsize-negative", _chsize(Fd, -1), -1, EINVAL, 0, 1);

    ResetLowioState();
    CheckLowioCall("chsize-s-truncate", _chsize_s(Fd, 6), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("filelength-after-secure-truncate", _filelength(Fd), 6, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("tell-after-secure-truncate", _tell(Fd), 8, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("chsize-s-extend", _chsize_s(Fd, 9), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("filelength-after-secure-extend", _filelength(Fd), 9, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("chsize-s-negative", _chsize_s(Fd, -1), EINVAL, EINVAL, 0, 1);

    ResetLowioState();
    CheckLowioCall("close-valid", _close(Fd), 0, 7, 7, 0);
    memset(Buffer, 0xcc, sizeof(Buffer));
    ResetLowioState();
    CheckLowioCall("read-closed", _read(Fd, Buffer, 1), -1, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("write-closed", _write(Fd, "x", 1), -1, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("chsize-closed", _chsize(Fd, 1), -1, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("chsize-s-closed", _chsize_s(Fd, 1), EBADF, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("commit-closed", _commit(Fd), -1, EBADF, 7, 1);
    ResetLowioState();
    CheckLowioCall("close-negative", _close(-1), -1, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("read-high-fd", _read(0x40000000, Buffer, 1), -1, EBADF, 0, 1);

    Fd = _wopen(L"lowiopos-io.tmp", _O_RDONLY | _O_BINARY);
    ok(Fd >= 0, "failed to reopen test file read-only, fd=%d errno=%d\n", Fd, errno);
    if (Fd >= 0)
    {
        ResetLowioState();
        CheckLowioCall("filelength-read-only", _filelength(Fd), 9, 7, 7, 0);
        ResetLowioState();
        CheckLowioCall("commit-read-only", _commit(Fd), -1, EBADF, 5, 0);
        ResetLowioState();
        CheckLowioCall("chsize-read-only", _chsize(Fd, 4), -1, EACCES, 5, 0);
        ResetLowioState();
        CheckLowioCall("chsize-s-read-only", _chsize_s(Fd, 4), EACCES, EACCES, 5, 0);
        ResetLowioState();
        CheckLowioCall("close-read-only", _close(Fd), 0, 7, 7, 0);
    }

    _unlink("lowiopos-io.tmp");
    _set_invalid_parameter_handler(OldHandler);
}
