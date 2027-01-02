/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the C files of the shell need before they are built whole for the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <wctype.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wine/debug.h>
#undef TRACE
#undef WARN
#undef ERR
#undef FIXME
#undef TRACE_
#undef WARN_
#undef ERR_
#undef FIXME_
#define TRACE_(Channel) (void)
#define WARN_(Channel) (void)
#define ERR_(Channel) (void)
#define FIXME_(Channel) (void)
#define TRACE(...) ((void)0)
#define WARN(...) ((void)0)
#define ERR(...) ((void)0)
#define FIXME(...) ((void)0)

/* The C library of the host has wider characters than Windows */
int HostNumber(const WCHAR *Text);
#define _wtoi HostNumber
#define swprintf _snwprintf

static __attribute__((unused)) int HostPrint(char *Target, const char *Format, ...)
{
    const char *Wide = strstr(Format, "%S");
    va_list Arguments;
    int Length;

    va_start(Arguments, Format);
    if (Wide)
    {
        const WCHAR *Text = va_arg(Arguments, const WCHAR *);

        memcpy(Target, Format, Wide - Format);
        Length = (int)(Wide - Format);
        do
            Target[Length++] = (char)*Text;
        while (*Text++);
        Length--;
    }
    else
    {
        Length = vsprintf(Target, Format, Arguments);
    }
    va_end(Arguments);
    return Length;
}
#define sprintf HostPrint
