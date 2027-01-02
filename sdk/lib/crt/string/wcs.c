/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wide string fill, reversal, comparison, search and bounds-checked copy and append
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <errno.h>

#define WCS_TRUNCATE ((size_t)-1)

static
size_t
WcsBoundedLength(
    const wchar_t *String,
    size_t Limit)
{
    size_t Length = 0;

    while (Length < Limit && String[Length] != L'\0')
        Length++;
    return Length;
}

wchar_t *
__cdecl
_wcsnset(
    wchar_t *String,
    wchar_t Character,
    size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count && String[Index] != L'\0'; Index++)
        String[Index] = Character;
    return String;
}

wchar_t *
__cdecl
_wcsrev(
    wchar_t *String)
{
    size_t Head = 0;
    size_t Tail = WcsBoundedLength(String, WCS_TRUNCATE);
    wchar_t Character;

    while (Tail > Head + 1)
    {
        Tail--;
        Character = String[Head];
        String[Head] = String[Tail];
        String[Tail] = Character;
        Head++;
    }
    return String;
}

int
__cdecl
wcscoll(
    const wchar_t *String1,
    const wchar_t *String2)
{
    while (*String1 != L'\0' && *String1 == *String2)
    {
        String1++;
        String2++;
    }
    if (*String1 == *String2)
        return 0;
    return (*String1 < *String2) ? -1 : 1;
}

wchar_t *
__cdecl
wcspbrk(
    const wchar_t *String,
    const wchar_t *Characters)
{
    const wchar_t *Candidate;

    for (; *String != L'\0'; String++)
    {
        for (Candidate = Characters; *Candidate != L'\0'; Candidate++)
        {
            if (*Candidate == *String)
                return (wchar_t *)String;
        }
    }
    return NULL;
}

errno_t
__cdecl
wcscpy_s(
    wchar_t *Destination,
    size_t NumberOfElements,
    const wchar_t *Source)
{
    size_t Length;

    if (Destination == NULL || NumberOfElements == 0)
        return EINVAL;
    if (Source == NULL)
    {
        Destination[0] = L'\0';
        return EINVAL;
    }

    Length = WcsBoundedLength(Source, NumberOfElements);
    if (Length == NumberOfElements)
    {
        Destination[0] = L'\0';
        return ERANGE;
    }

    memcpy(Destination, Source, (Length + 1) * sizeof(wchar_t));
    return 0;
}

errno_t
__cdecl
wcsncpy_s(
    wchar_t *Destination,
    size_t NumberOfElements,
    const wchar_t *Source,
    size_t Count)
{
    size_t Length;

    if (Destination == NULL && NumberOfElements == 0 && Count == 0)
        return 0;
    if (Destination == NULL || NumberOfElements == 0)
        return EINVAL;
    if (Count == 0)
    {
        Destination[0] = L'\0';
        return 0;
    }
    if (Source == NULL)
    {
        Destination[0] = L'\0';
        return EINVAL;
    }

    Length = WcsBoundedLength(Source, (Count == WCS_TRUNCATE || Count >= NumberOfElements) ? NumberOfElements : Count);
    if (Length < NumberOfElements)
    {
        memcpy(Destination, Source, Length * sizeof(wchar_t));
        Destination[Length] = L'\0';
        return 0;
    }

    if (Count == WCS_TRUNCATE)
    {
        memcpy(Destination, Source, (NumberOfElements - 1) * sizeof(wchar_t));
        Destination[NumberOfElements - 1] = L'\0';
        return STRUNCATE;
    }

    Destination[0] = L'\0';
    return ERANGE;
}

errno_t
__cdecl
wcscat_s(
    wchar_t *Destination,
    size_t NumberOfElements,
    const wchar_t *Source)
{
    size_t Start;
    size_t Length;

    if (Destination == NULL || NumberOfElements == 0)
        return EINVAL;
    if (Source == NULL)
    {
        Destination[0] = L'\0';
        return EINVAL;
    }

    Start = WcsBoundedLength(Destination, NumberOfElements);
    if (Start == NumberOfElements)
    {
        Destination[0] = L'\0';
        return EINVAL;
    }

    Length = WcsBoundedLength(Source, NumberOfElements - Start);
    if (Length == NumberOfElements - Start)
    {
        Destination[0] = L'\0';
        return ERANGE;
    }

    memcpy(&Destination[Start], Source, (Length + 1) * sizeof(wchar_t));
    return 0;
}

errno_t
__cdecl
wcsncat_s(
    wchar_t *Destination,
    size_t NumberOfElements,
    const wchar_t *Source,
    size_t Count)
{
    size_t Start;
    size_t Room;
    size_t Length;

    if (Destination == NULL || NumberOfElements == 0)
        return EINVAL;
    if (Source == NULL && Count != 0)
    {
        Destination[0] = L'\0';
        return EINVAL;
    }
    if (Count == 0)
        return 0;

    Start = WcsBoundedLength(Destination, NumberOfElements);
    if (Start == NumberOfElements)
    {
        Destination[0] = L'\0';
        return EINVAL;
    }

    Room = NumberOfElements - Start;
    Length = WcsBoundedLength(Source, (Count == WCS_TRUNCATE || Count >= Room) ? Room : Count);
    if (Length < Room)
    {
        memcpy(&Destination[Start], Source, Length * sizeof(wchar_t));
        Destination[Start + Length] = L'\0';
        return 0;
    }

    if (Count == WCS_TRUNCATE)
    {
        memcpy(&Destination[Start], Source, (Room - 1) * sizeof(wchar_t));
        Destination[NumberOfElements - 1] = L'\0';
        return STRUNCATE;
    }

    Destination[0] = L'\0';
    return ERANGE;
}
