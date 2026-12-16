/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared lowio descriptor-duplication validation helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_LOWIO_DUP_TESTLIB_H
#define UCRTBASE_LOWIO_DUP_TESTLIB_H

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>

static inline int OpenLowioDupDataFile(const char *Path, const char *Data)
{
    int Fd = _open(Path, _O_RDWR | _O_CREAT | _O_TRUNC | _O_BINARY, 0600);
    int Length = (int)strlen(Data);

    if (Fd < 0)
        return -1;
    if (_write(Fd, Data, Length) == Length && _lseek(Fd, 0, SEEK_SET) == 0)
        return Fd;
    _close(Fd);
    return -1;
}

static inline int CreateLowioDupDataFile(const char *Tag, const char *Data,
                                         char *Path, size_t PathSize)
{
    int Attempt;

    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        int Length = snprintf(Path, PathSize, "lowiodup-%lu-%s-%d.tmp",
                              (unsigned long)GetCurrentProcessId(), Tag, Attempt);
        int Fd;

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
        if (_write(Fd, Data, (int)strlen(Data)) == (int)strlen(Data) &&
            _lseek(Fd, 0, SEEK_SET) == 0)
        {
            return Fd;
        }
        _close(Fd);
        _unlink(Path);
        return -1;
    }
    return -1;
}

#endif
