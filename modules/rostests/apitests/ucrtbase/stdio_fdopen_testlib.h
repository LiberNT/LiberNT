/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared fdopen temporary-file validation helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_STDIO_FDOPEN_TESTLIB_H
#define UCRTBASE_STDIO_FDOPEN_TESTLIB_H

#include <apitest.h>

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>

static inline void RemoveFdopenFixture(const char *Path)
{
    int Result = remove(Path);
    int Error = errno;

    ok(Result == 0, "failed to remove fdopen fixture %s, errno %d\n", Path, Error);
}

static inline int ReserveFdopenFixture(char *Path, size_t PathSize, const char *Tag)
{
    unsigned int Attempt;

    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        int Fd;

        snprintf(Path, PathSize, "stdio-fdopen-%s-%lu-%u.tmp",
                 Tag, (unsigned long)GetCurrentProcessId(), Attempt);
        Fd = _open(Path, _O_CREAT | _O_EXCL | _O_RDWR | _O_BINARY, 0644);
        if (Fd >= 0)
        {
            if (_close(Fd) == 0)
                return 1;
            RemoveFdopenFixture(Path);
            return 0;
        }
        if (errno != EEXIST)
            return 0;
    }
    return 0;
}

#endif
