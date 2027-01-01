/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Microsoft C library functions only some user mode sources call: included before the source, each can be replaced by a test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOSTCRT_H
#define _HOSTCRT_H

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* The end of input in 16-bit characters, as the sources compare it with a WCHAR */
#undef WEOF
#define WEOF ((unsigned short)0xFFFF)

/* A LONG has 32 bits */
#undef LONG_MIN
#undef LONG_MAX
#undef ULONG_MAX
#define LONG_MIN INT_MIN
#define LONG_MAX INT_MAX
#define ULONG_MAX UINT_MAX

#define HOST_CRT __attribute__((weak))
#ifdef __cplusplus
extern "C" {
#endif

#define wcsicmp _wcsicmp
#define wcsnicmp _wcsnicmp
#define wcsupr _wcsupr
#define wcslwr _wcslwr
#define _wcsicoll _wcsicmp

HOST_CRT int _set_errno(int Value) { errno = Value; return 0; }
HOST_CRT int _wtol(const wchar_t *Text) { return (int)wcstol(Text, NULL, 10); }
HOST_CRT int _wtoi(const wchar_t *Text) { return (int)wcstol(Text, NULL, 10); }

/* A test that opens files defines it */
FILE *_wfopen(const wchar_t *Path, const wchar_t *Mode);

HOST_CRT int
_vscwprintf(const wchar_t *Format, va_list Arguments)
{
    static wchar_t Text[0x8000];

    return _vsnwprintf(Text, _countof(Text), Format, Arguments);
}

HOST_CRT char *
_strlwr(char *Text)
{
    char *Character;

    for (Character = Text; *Character; ++Character)
    {
        if (*Character >= 'A' && *Character <= 'Z')
            *Character += 'a' - 'A';
    }
    return Text;
}

static inline void
HostSplitPart(wchar_t *Part, const wchar_t *Start, const wchar_t *End)
{
    if (!Part)
        return;
    memcpy(Part, Start, (End - Start) * sizeof(*Start));
    Part[End - Start] = 0;
}

HOST_CRT void
_wsplitpath(const wchar_t *Path, wchar_t *Drive, wchar_t *Directory, wchar_t *Name, wchar_t *Extension)
{
    const wchar_t *Root = Path[0] && Path[1] == ':' ? Path + 2 : Path;
    const wchar_t *File = Root, *Dot = NULL, *End;

    for (End = Root; *End; ++End)
    {
        if (*End == '\\' || *End == '/')
        {
            File = End + 1;
            Dot = NULL;
        }
        else if (*End == '.')
        {
            Dot = End;
        }
    }
    HostSplitPart(Drive, Path, Root);
    HostSplitPart(Directory, Root, File);
    HostSplitPart(Name, File, Dot ? Dot : End);
    HostSplitPart(Extension, Dot ? Dot : End, End);
}

#ifdef __cplusplus
}
#endif

#endif
