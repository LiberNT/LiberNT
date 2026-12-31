/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paths that lead to a previous version of a file: one part of them is the moment it is from
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>
#include "snapshot.h"

#define SMBC_TOKEN_LENGTH 24

/* 100 ns since 1601, or 0 for a moment that does not exist */
static ULONGLONG
SmbcTokenTime(const ULONG *Fields)
{
    static const ULONG Before[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365 };
    ULONG Year = Fields[0], Month = Fields[1], Day = Fields[2], Past = Year - 1601, Days;
    BOOL Leap = Year % 4 == 0 && (Year % 100 != 0 || Year % 400 == 0);

    if (Year < 1601 || Month < 1 || Month > 12 || Day < 1 ||
        Day > Before[Month] - Before[Month - 1] + (Leap && Month == 2) || Fields[3] > 23 || Fields[4] > 59 ||
        Fields[5] > 59)
        return 0;
    Days = Past * 365 + Past / 4 - Past / 100 + Past / 400 + Before[Month - 1] + (Leap && Month > 2) + Day - 1;
    return (((Days * 24ULL + Fields[3]) * 60 + Fields[4]) * 60 + Fields[5]) * 10000000;
}

/* "@GMT-2026.12.01-10.00.00" at the start of Name (MS-SMB2 2.2.13.2.7 has the time, MS-SMB 2.2.1.1.1 the text) */
static BOOL
SmbcTokenRead(PCSTR Name, PULONGLONG Time)
{
    static const char Shape[] = "@GMT-0000.00.00-00.00.00";
    ULONG Fields[6] = { 0 }, Field = 0, i;

    C_ASSERT(sizeof(Shape) == SMBC_TOKEN_LENGTH + 1);
    for (i = 0; i < SMBC_TOKEN_LENGTH; i++)
    {
        char Char = Name[i];

        if (Char >= 'a' && Char <= 'z')
            Char -= 'a' - 'A';
        if (Shape[i] != '0' ? Char != Shape[i] : Char < '0' || Char > '9')
            return FALSE;
        if (Shape[i] == '0')
            Fields[Field] = Fields[Field] * 10 + (Char - '0');
        else if (i > 5)
            Field++;
    }
    *Time = SmbcTokenTime(Fields);
    return TRUE;
}

/* *Plain is the path without the moment, for the caller to free, or NULL when the path has none */
BOOL
SmbcSnapshotSplit(PCSTR Path, PSTR *Plain, PULONGLONG Time)
{
    PCSTR Part = Path, Rest;
    size_t Head, Tail;

    *Plain = NULL;
    *Time = 0;
    while (!SmbcTokenRead(Part, Time))
    {
        Part = strchr(Part, '\\');
        if (Part == NULL)
            return TRUE;
        Part++;
    }
    Rest = Part + SMBC_TOKEN_LENGTH;
    if (*Rest == '\\')
        Rest++;
    Head = Part - Path;
    Tail = strlen(Rest) + 1;
    *Plain = malloc(Head + Tail);
    if (*Plain == NULL)
        return FALSE;
    memcpy(*Plain, Path, Head);
    memcpy(*Plain + Head, Rest, Tail);
    return TRUE;
}
