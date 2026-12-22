/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for errno and DOS errno independence
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

START_TEST(errno_independence)
{
    errno = 12;
    _doserrno = 88;
    ok(errno == 12 && _doserrno == 88,
       "initial independent state: expected 12/88, got %d/%lu\n", errno, _doserrno);

    _set_doserrno(89);
    ok(errno == 12 && _doserrno == 89,
       "_set_doserrno changed errno: expected 12/89, got %d/%lu\n", errno, _doserrno);

    errno = 13;
    ok(errno == 13 && _doserrno == 89,
       "errno write changed DOS errno: expected 13/89, got %d/%lu\n", errno, _doserrno);

    _doserrno = 99;
    _set_errno(14);
    ok(errno == 14 && _doserrno == 99,
       "_set_errno changed DOS errno: expected 14/99, got %d/%lu\n", errno, _doserrno);

    _doserrno = 100;
    ok(errno == 14 && _doserrno == 100,
       "DOS errno write changed errno: expected 14/100, got %d/%lu\n", errno, _doserrno);
}
