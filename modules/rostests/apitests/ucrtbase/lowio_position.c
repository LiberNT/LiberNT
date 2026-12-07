/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for lowio file position, length, and EOF queries
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "lowio_testlib.h"

START_TEST(lowio_position)
{
    static const unsigned char Data[10] = "0123456789";
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(LowioInvalidHandler);
    int Fd = CreateLowioFile("lowiopos-pos.tmp", Data, sizeof(Data));

    ok(Fd >= 0, "failed to open test file, fd=%d errno=%d\n", Fd, errno);
    if (Fd < 0)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    ResetLowioState();
    CheckLowioCall("lseek-current-zero", _lseek(Fd, 0, SEEK_CUR), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("tell-start", _tell(Fd), 0, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("telli64-start", _telli64(Fd), 0, 7, 7, 0);

    ResetLowioState();
    CheckLowioCall("lseek-set-three", _lseek(Fd, 3, SEEK_SET), 3, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("tell-three", _tell(Fd), 3, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("lseek-current-two", _lseek(Fd, 2, SEEK_CUR), 5, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("lseek-end-minus-two", _lseek(Fd, -2, SEEK_END), 8, 7, 7, 0);

    ResetLowioState();
    CheckLowioCall("filelength", _filelength(Fd), 10, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("tell-after-filelength", _tell(Fd), 8, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("filelengthi64", _filelengthi64(Fd), 10, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("eof-before-end", _eof(Fd), 0, 7, 7, 0);
    _lseek(Fd, 0, SEEK_END);
    ResetLowioState();
    CheckLowioCall("eof-at-end", _eof(Fd), 1, 7, 7, 0);

    _lseek(Fd, 4, SEEK_SET);
    ResetLowioState();
    CheckLowioCall("lseek-before-start", _lseek(Fd, -5, SEEK_CUR), -1, EINVAL, 131, 0);
    ResetLowioState();
    CheckLowioCall("tell-after-negative-seek", _tell(Fd), 4, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("lseek-invalid-origin", _lseek(Fd, 0, 999), -1, EINVAL, 87, 0);

    ResetLowioState();
    CheckLowioCall("lseeki64-large", _lseeki64(Fd, 0x100000000ll, SEEK_SET), 0x100000000ll, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("telli64-large", _telli64(Fd), 0x100000000ll, 7, 7, 0);
    ResetLowioState();
    CheckLowioCall("lseek32-at-large", _lseek(Fd, 0, SEEK_CUR), -1, EINVAL, 7, 0);
    ResetLowioState();
    CheckLowioCall("telli64-after-lseek32", _telli64(Fd), 0x100000000ll, 7, 7, 0);

    _lseeki64(Fd, 0, SEEK_SET);
    ResetLowioState();
    CheckLowioCall("close-valid", _close(Fd), 0, 7, 7, 0);

    ResetLowioState();
    CheckLowioCall("lseek-closed", _lseek(Fd, 0, SEEK_CUR), -1, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("filelength-closed", _filelength(Fd), -1, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("eof-closed", _eof(Fd), -1, EBADF, 0, 1);
    ResetLowioState();
    CheckLowioCall("lseek-negative-fd", _lseek(-1, 0, SEEK_CUR), -1, EBADF, 0, 1);

    _unlink("lowiopos-pos.tmp");
    _set_invalid_parameter_handler(OldHandler);
}
