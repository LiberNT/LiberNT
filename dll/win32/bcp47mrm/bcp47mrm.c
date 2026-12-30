/*
 * PROJECT:     LiberNT Resource Language Tags
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Language tag syntax
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>

#define LONGEST_SUBTAG     8

typedef struct _SUBTAG
{
    LPCWSTR Text;
    DWORD Length;
    BOOL Letters;
    BOOL Digits;
} SUBTAG;

/* RFC 5646 registrations that do not follow the general syntax */
static const WCHAR Irregular[][12] =
{
    L"en-gb-oed", L"i-ami", L"i-bnn", L"i-default", L"i-enochian", L"i-hak", L"i-klingon", L"i-lux", L"i-mingo",
    L"i-navajo", L"i-pwn", L"i-tao", L"i-tay", L"i-tsu", L"sgn-be-fr", L"sgn-be-nl", L"sgn-ch-de",
    L"zh-min-nan"
};

static BOOL IsLetter(WCHAR Character)
{
    return (Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z');
}

static BOOL IsDigit(WCHAR Character)
{
    return Character >= '0' && Character <= '9';
}

static BOOL IsIrregular(LPCWSTR Tag)
{
    DWORD i, j;

    for (i = 0; i < ARRAYSIZE(Irregular); i++)
    {
        for (j = 0; Irregular[i][j]; j++)
        {
            if ((IsLetter(Tag[j]) ? Tag[j] | 0x20 : Tag[j]) != Irregular[i][j])
                break;
        }
        if (!Irregular[i][j] && !Tag[j])
            return TRUE;
    }
    return FALSE;
}

/* Returns FALSE at the end of the tag, a malformed subtag has no length */
static BOOL NextSubtag(LPCWSTR *Cursor, SUBTAG *Subtag)
{
    LPCWSTR Text = *Cursor;
    DWORD Length = 0;

    if (!Text)
        return FALSE;

    Subtag->Text = Text;
    Subtag->Letters = Subtag->Digits = TRUE;
    while (Text[Length] && Text[Length] != '-')
    {
        if (IsLetter(Text[Length]))
        {
            Subtag->Digits = FALSE;
        }
        else if (IsDigit(Text[Length]))
        {
            Subtag->Letters = FALSE;
        }
        else
        {
            Subtag->Length = 0;
            *Cursor = NULL;
            return TRUE;
        }
        Length++;
    }
    *Cursor = Text[Length] ? Text + Length + 1 : NULL;
    Subtag->Length = Length <= LONGEST_SUBTAG ? Length : 0;
    return TRUE;
}

static BOOL IsVariant(const SUBTAG *Subtag)
{
    return Subtag->Length >= 5 || (Subtag->Length == 4 && IsDigit(Subtag->Text[0]));
}

static BOOL IsPrivateUse(LPCWSTR Cursor)
{
    SUBTAG Subtag;
    DWORD Count = 0;

    while (NextSubtag(&Cursor, &Subtag))
    {
        if (!Subtag.Length)
            return FALSE;
        Count++;
    }
    return Count != 0;
}

static BOOL AreExtensions(LPCWSTR Cursor, SUBTAG Subtag)
{
    DWORD Count, Extensions = 0;

    for (;;)
    {
        if (Subtag.Length != 1)
            return FALSE;
        if ((Subtag.Text[0] | 0x20) == 'x')
            return IsPrivateUse(Cursor);

        Count = 0;
        for (;;)
        {
            if (!NextSubtag(&Cursor, &Subtag))
                return Count != 0 || Extensions != 0;
            if (Subtag.Length < 2)
                break;
            Count++;
        }
        if (!Count)
            return FALSE;
        Extensions++;
    }
}

BOOL WINAPI IsWellFormedTag(LPCWSTR Tag)
{
    LPCWSTR Cursor = Tag;
    SUBTAG Subtag;
    DWORD Length = 0;

    if (!Tag)
        return FALSE;
    while (Length < LOCALE_NAME_MAX_LENGTH && Tag[Length])
        Length++;
    if (Length == LOCALE_NAME_MAX_LENGTH)
        return FALSE;
    if (IsIrregular(Tag))
        return TRUE;
    if (!NextSubtag(&Cursor, &Subtag) || !Subtag.Letters)
        return FALSE;
    if (Subtag.Length == 1 && (Subtag.Text[0] | 0x20) == 'x')
        return IsPrivateUse(Cursor);
    if (Subtag.Length != 2 && Subtag.Length != 3)
        return FALSE;

    if (!NextSubtag(&Cursor, &Subtag))
        return TRUE;
    if (Subtag.Length == 3 && Subtag.Letters && !NextSubtag(&Cursor, &Subtag))
        return TRUE;
    if (Subtag.Length == 4 && Subtag.Letters && !NextSubtag(&Cursor, &Subtag))
        return TRUE;
    if (((Subtag.Length == 2 && Subtag.Letters) || (Subtag.Length == 3 && Subtag.Digits)) &&
        !NextSubtag(&Cursor, &Subtag))
    {
        return TRUE;
    }
    while (IsVariant(&Subtag))
    {
        if (!NextSubtag(&Cursor, &Subtag))
            return TRUE;
    }
    return AreExtensions(Cursor, Subtag);
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
