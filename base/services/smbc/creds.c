/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The account of a logon out of what a user typed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <string.h>

#include "creds.h"

static int
SameName(const char *First, size_t FirstLength, const char *Second)
{
    size_t Index;

    if (strlen(Second) != FirstLength)
        return 0;
    for (Index = 0; Index < FirstLength; Index++)
    {
        char a = First[Index], b = Second[Index];

        if (a >= 'a' && a <= 'z')
            a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z')
            b = (char)(b - 'a' + 'A');
        if (a != b)
            return 0;
    }
    return 1;
}

int
SmbcCredSetAccount(SMBC_CRED_RECORD *Record, const char *Name)
{
    const char *Start = Name, *Separator;
    char User[SMBC_CRED_MAX_USER + 1];
    size_t DomainLength = 0, UserLength;

    while (*Start == '\\')
        Start++;
    Separator = strchr(Start, '\\');
    if (Separator != NULL)
    {
        DomainLength = (size_t)(Separator - Start);
        Name = Separator + 1;
    }
    else if (Start - Name > 1)
        return 0;
    else
        Name = Start;
    UserLength = strlen(Name);
    if (UserLength == 0 || UserLength > SMBC_CRED_MAX_USER || DomainLength > SMBC_CRED_MAX_DOMAIN ||
        strchr(Name, '\\') != NULL)
        return 0;
    if (SameName(Start, DomainLength, ".") || SameName(Start, DomainLength, Record->Server))
        DomainLength = 0;
    memcpy(User, Name, UserLength + 1);
    memmove(Record->Domain, Start, DomainLength);
    Record->Domain[DomainLength] = 0;
    memcpy(Record->User, User, UserLength + 1);
    return 1;
}
