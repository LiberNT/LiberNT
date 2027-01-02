/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 string lengths, copies, concatenation and collation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

INT
WINAPI
lstrlenA(LPCSTR Text)
{
    INT Length = 0;

    if (!Text)
        return 0;
    _SEH2_TRY
    {
        Length = (INT)strlen(Text);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Length = 0;
    }
    _SEH2_END;
    return Length;
}

INT
WINAPI
lstrlenW(LPCWSTR Text)
{
    INT Length = 0;

    if (!Text)
        return 0;
    _SEH2_TRY
    {
        Length = (INT)wcslen(Text);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Length = 0;
    }
    _SEH2_END;
    return Length;
}

/* The limit includes the terminator. Stop at that limit even when the
 * source has no terminator within the portion the caller wants copied. */
static LPSTR
BasepCopyTextA(LPSTR Destination, LPCSTR Source, SIZE_T Limit, BOOL Append)
{
    LPSTR Out = Destination;

    if (!Limit)
        return Destination;
    _SEH2_TRY
    {
        if (Append)
            Out += strlen(Out);
        while (--Limit && *Source)
            *Out++ = *Source++;
        *Out = 0;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Destination = NULL;
    }
    _SEH2_END;
    return Destination;
}

static LPWSTR
BasepCopyTextW(LPWSTR Destination, LPCWSTR Source, SIZE_T Limit, BOOL Append)
{
    LPWSTR Out = Destination;

    if (!Limit)
        return Destination;
    _SEH2_TRY
    {
        if (Append)
            Out += wcslen(Out);
        while (--Limit && *Source)
            *Out++ = *Source++;
        *Out = 0;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Destination = NULL;
    }
    _SEH2_END;
    return Destination;
}

LPSTR
WINAPI
lstrcpynA(LPSTR Destination, LPCSTR Source, INT Count)
{
    return BasepCopyTextA(Destination, Source, (UINT)Count, FALSE);
}

LPWSTR
WINAPI
lstrcpynW(LPWSTR Destination, LPCWSTR Source, INT Count)
{
    return BasepCopyTextW(Destination, Source, (UINT)Count, FALSE);
}

LPSTR
WINAPI
lstrcpyA(LPSTR Destination, LPCSTR Source)
{
    return BasepCopyTextA(Destination, Source, MAXSIZE_T, FALSE);
}

LPWSTR
WINAPI
lstrcpyW(LPWSTR Destination, LPCWSTR Source)
{
    return BasepCopyTextW(Destination, Source, MAXSIZE_T, FALSE);
}

LPSTR
WINAPI
lstrcatA(LPSTR Destination, LPCSTR Source)
{
    return BasepCopyTextA(Destination, Source, MAXSIZE_T, TRUE);
}

LPWSTR
WINAPI
lstrcatW(LPWSTR Destination, LPCWSTR Source)
{
    return BasepCopyTextW(Destination, Source, MAXSIZE_T, TRUE);
}

/* Kernel32 also calls these directly. Public comparison exports retain
 * their KernelBase thunks. */
INT
WINAPI
lstrcmpA(LPCSTR Left, LPCSTR Right)
{
    return CompareStringA(GetThreadLocale(), 0, Left, -1, Right, -1) - CSTR_EQUAL;
}

INT
WINAPI
lstrcmpW(LPCWSTR Left, LPCWSTR Right)
{
    return CompareStringW(GetThreadLocale(), 0, Left, -1, Right, -1) - CSTR_EQUAL;
}

INT
WINAPI
lstrcmpiA(LPCSTR Left, LPCSTR Right)
{
    return CompareStringA(GetThreadLocale(), NORM_IGNORECASE, Left, -1, Right, -1) - CSTR_EQUAL;
}

INT
WINAPI
lstrcmpiW(LPCWSTR Left, LPCWSTR Right)
{
    return CompareStringW(GetThreadLocale(), NORM_IGNORECASE, Left, -1, Right, -1) - CSTR_EQUAL;
}
