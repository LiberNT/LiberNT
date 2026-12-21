/*
 * PROJECT:     LiberNT Windows PowerShell launcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Machine execution policy in a PowerShell 7 settings file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <string.h>

#include <windef.h>
#include <winbase.h>

#include "pssettings.h"

#define NDEBUG
#include <debug.h>

typedef struct _PS_JSON_MEMBER
{
    const CHAR *Start;
    const CHAR *Value;
    const CHAR *End;
    BOOLEAN IsPolicy;
} PS_JSON_MEMBER;

static const CHAR PsPolicyKey[] = "\"Microsoft.PowerShell:ExecutionPolicy\"";

BOOLEAN
PsIsExecutionPolicy(
    _In_ PCWSTR Value)
{
    static const PCWSTR Policies[] =
    {
        L"Unrestricted", L"RemoteSigned", L"AllSigned", L"Restricted", L"Default", L"Bypass", L"Undefined"
    };
    ULONG Index;

    ASSERT(Value != NULL);

    for (Index = 0; Index < ARRAYSIZE(Policies); Index++)
    {
        if (!_wcsicmp(Value, Policies[Index]))
            return TRUE;
    }
    return FALSE;
}

static const CHAR *
PsSkipSpace(
    _In_ const CHAR *Cursor,
    _In_ const CHAR *End)
{
    ASSERT(Cursor <= End);

    while (Cursor < End)
    {
        if (*Cursor == ' ' || *Cursor == '\t' || *Cursor == '\r' || *Cursor == '\n')
        {
            Cursor++;
        }
        else if (End - Cursor >= 2 && Cursor[0] == '/' && Cursor[1] == '/')
        {
            while (Cursor < End && *Cursor != '\n')
                Cursor++;
        }
        else if (End - Cursor >= 2 && Cursor[0] == '/' && Cursor[1] == '*')
        {
            Cursor += 2;
            while (End - Cursor >= 2 && !(Cursor[0] == '*' && Cursor[1] == '/'))
                Cursor++;
            Cursor = End - Cursor >= 2 ? Cursor + 2 : End;
        }
        else
        {
            break;
        }
    }
    return Cursor;
}

static const CHAR *
PsSkipString(
    _In_ const CHAR *Cursor,
    _In_ const CHAR *End)
{
    ASSERT(Cursor < End);
    ASSERT(*Cursor == '"');

    for (Cursor++; Cursor < End && *Cursor != '"'; Cursor++)
    {
        if (*Cursor == '\\' && ++Cursor == End)
            return NULL;
    }
    return Cursor < End ? Cursor + 1 : NULL;
}

static const CHAR *
PsSkipValue(
    _In_ const CHAR *Cursor,
    _In_ const CHAR *End)
{
    const CHAR *Start = Cursor;
    const CHAR *Next;
    SIZE_T Depth = 0;

    while (Cursor < End)
    {
        Next = PsSkipSpace(Cursor, End);
        if (Next != Cursor)
        {
            if (!Depth)
                break;
            Cursor = Next;
            continue;
        }
        if (*Cursor == '"')
        {
            Cursor = PsSkipString(Cursor, End);
            if (!Cursor)
                return NULL;
            continue;
        }
        if (!Depth && (*Cursor == ',' || *Cursor == '}' || *Cursor == ']'))
            break;
        if (*Cursor == '{' || *Cursor == '[')
            Depth++;
        else if (*Cursor == '}' || *Cursor == ']')
            Depth--;
        Cursor++;
    }
    return !Depth && Cursor != Start ? Cursor : NULL;
}

/* Reads the next member of the outer object. FALSE with *Cursor set is its end, FALSE with *Cursor NULL is a file that is not a JSON object. */
static BOOLEAN
PsNextMember(
    _Inout_ const CHAR **Cursor,
    _In_ const CHAR *End,
    _In_ BOOLEAN First,
    _Out_ PS_JSON_MEMBER *Member)
{
    const CHAR *Position = PsSkipSpace(*Cursor, End);
    SIZE_T KeyLength;

    *Cursor = NULL;
    if (Position < End && *Position == '}')
    {
        if (PsSkipSpace(Position + 1, End) == End)
            *Cursor = End;
        return FALSE;
    }
    if (!First)
    {
        if (Position == End || *Position != ',')
            return FALSE;
        Position = PsSkipSpace(Position + 1, End);
    }
    if (Position == End || *Position != '"')
        return FALSE;

    Member->Start = Position;
    Position = PsSkipString(Position, End);
    if (!Position)
        return FALSE;
    KeyLength = Position - Member->Start;
    Member->IsPolicy = KeyLength == sizeof(PsPolicyKey) - 1 && !_strnicmp(Member->Start, PsPolicyKey, KeyLength);

    Position = PsSkipSpace(Position, End);
    if (Position == End || *Position != ':')
        return FALSE;
    Member->Value = PsSkipSpace(Position + 1, End);
    Member->End = PsSkipValue(Member->Value, End);
    if (!Member->End)
        return FALSE;
    ASSERT(Member->Value < Member->End);
    ASSERT(Member->End <= End);
    *Cursor = Member->End;
    return TRUE;
}

static const CHAR *
PsOpenObject(
    _In_ const CHAR *Settings,
    _In_ const CHAR *End)
{
    if (End - Settings >= 3 && !memcmp(Settings, "\xEF\xBB\xBF", 3))
        Settings += 3;
    Settings = PsSkipSpace(Settings, End);
    return Settings < End && *Settings == '{' ? Settings + 1 : NULL;
}

BOOLEAN
PsReadSettingsPolicy(
    _In_reads_(Length) const CHAR *Settings,
    _In_ SIZE_T Length,
    _Out_writes_z_(PolicyLength) PWSTR Policy,
    _In_ SIZE_T PolicyLength)
{
    const CHAR *End = Settings + Length;
    const CHAR *Cursor;
    PS_JSON_MEMBER Member;
    BOOLEAN First = TRUE;
    SIZE_T ValueLength;
    SIZE_T Index;

    ASSERT(Settings != NULL);
    ASSERT(Policy != NULL);
    ASSERT(PolicyLength > 0);

    Policy[0] = UNICODE_NULL;
    Cursor = PsOpenObject(Settings, End);
    if (!Cursor)
        return FALSE;
    while (PsNextMember(&Cursor, End, First, &Member))
    {
        First = FALSE;
        if (!Member.IsPolicy)
            continue;
        Policy[0] = UNICODE_NULL;
        ValueLength = Member.End - Member.Value;
        if (*Member.Value != '"' || ValueLength - 2 >= PolicyLength)
            continue;
        ASSERT(ValueLength >= 2);
        for (Index = 0; Index < ValueLength - 2; Index++)
            Policy[Index] = (UCHAR)Member.Value[Index + 1];
        Policy[Index] = UNICODE_NULL;
        if (!PsIsExecutionPolicy(Policy))
            Policy[0] = UNICODE_NULL;
    }
    if (!Cursor)
        Policy[0] = UNICODE_NULL;
    return Cursor != NULL;
}

static BOOLEAN
PsPut(
    _Out_writes_(OutputLength) PSTR Output,
    _In_ SIZE_T OutputLength,
    _Inout_ PSIZE_T Written,
    _In_reads_(Length) const CHAR *Text,
    _In_ SIZE_T Length)
{
    ASSERT(*Written <= OutputLength);
    if (Length > OutputLength - *Written)
        return FALSE;
    CopyMemory(Output + *Written, Text, Length);
    *Written += Length;
    return TRUE;
}

/* Copies the settings with the machine policy replaced, or removed when Policy is empty. */
BOOLEAN
PsWriteSettingsPolicy(
    _In_reads_(Length) const CHAR *Settings,
    _In_ SIZE_T Length,
    _In_ PCWSTR Policy,
    _Out_writes_to_(OutputLength, *Written) PSTR Output,
    _In_ SIZE_T OutputLength,
    _Out_ PSIZE_T Written)
{
    const CHAR *End = Settings + Length;
    const CHAR *Cursor;
    PS_JSON_MEMBER Member;
    BOOLEAN First = TRUE;
    BOOLEAN Separator = FALSE;
    CHAR Character;

    ASSERT(Settings != NULL);
    ASSERT(Policy != NULL);
    ASSERT(Policy[0] == UNICODE_NULL || PsIsExecutionPolicy(Policy));
    ASSERT(Output != NULL);
    ASSERT(Written != NULL);

    *Written = 0;
    Cursor = PsOpenObject(Settings, End);
    if (!Cursor || !PsPut(Output, OutputLength, Written, "{", 1))
        return FALSE;

    if (Policy[0])
    {
        if (!PsPut(Output, OutputLength, Written, PsPolicyKey, sizeof(PsPolicyKey) - 1) ||
            !PsPut(Output, OutputLength, Written, ":\"", 2))
        {
            return FALSE;
        }
        for (; *Policy; Policy++)
        {
            Character = (CHAR)*Policy;
            if (!PsPut(Output, OutputLength, Written, &Character, 1))
                return FALSE;
        }
        if (!PsPut(Output, OutputLength, Written, "\"", 1))
            return FALSE;
        Separator = TRUE;
    }

    while (PsNextMember(&Cursor, End, First, &Member))
    {
        First = FALSE;
        if (Member.IsPolicy)
            continue;
        if ((Separator && !PsPut(Output, OutputLength, Written, ",", 1)) ||
            !PsPut(Output, OutputLength, Written, Member.Start, Member.End - Member.Start))
        {
            return FALSE;
        }
        Separator = TRUE;
    }
    return Cursor && PsPut(Output, OutputLength, Written, "}", 1);
}
