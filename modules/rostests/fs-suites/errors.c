/*
 * PROJECT:     LiberNT filesystem tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Report FSX Win32 errors on MinGW
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */
#include <errno.h>
#include <stdio.h>

int __cdecl __acrt_errno_from_os_error(unsigned long code)
{
    fprintf(stderr, "FSX Win32 error %lu\n", code);
    return EIO;
}

void __cdecl __acrt_errno_map_os_error(unsigned long code)
{
    errno = __acrt_errno_from_os_error(code);
}
