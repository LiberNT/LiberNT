/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared byte-range locking validation helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_LOCKING_TESTLIB_H
#define UCRTBASE_LOCKING_TESTLIB_H

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>

static inline int CreateLockingFile(const char *Tag, const void *Data, size_t Size,
                                    char *Path, size_t PathSize)
{
    int Attempt;

    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        int Length = snprintf(Path, PathSize, "locking-%lu-%s-%d.tmp",
                              (unsigned long)GetCurrentProcessId(), Tag, Attempt);
        int Fd;
        int WriteResult;
        int CloseResult;

        if (Length < 0 || (size_t)Length >= PathSize)
            return -1;

        errno = 0;
        Fd = _open(Path, _O_RDWR | _O_CREAT | _O_EXCL | _O_BINARY, 0600);
        if (Fd < 0)
        {
            if (errno == EEXIST)
                continue;
            return -1;
        }

        WriteResult = _write(Fd, Data, (unsigned int)Size);
        if (WriteResult == (int)Size && _lseek(Fd, 0, SEEK_SET) == 0)
            return Fd;
        CloseResult = _close(Fd);
        (void)CloseResult;
        _unlink(Path);
        return -1;
    }
    return -1;
}

#endif
