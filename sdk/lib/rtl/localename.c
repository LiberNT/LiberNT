/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Locale names and locale identifiers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTL_LOCALE_NEUTRAL 0x1
#define RTL_LOCALE_ALIAS 0x2

#define RTL_LOCALE_NAME_LENGTH 26

typedef struct _RTL_LOCALE_NAME
{
    LCID Locale;
    UCHAR Flags;
    CHAR Name[RTL_LOCALE_NAME_LENGTH + 1];
} RTL_LOCALE_NAME, *PRTL_LOCALE_NAME;

#include "localenames.h"

#define LCID_DARI_NEUTRAL 0x8c
#define LCID_PERSIAN_NEUTRAL 0x29

static
WCHAR
RtlpFoldLocaleCharacter(
    _In_ WCHAR Character)
{
    if (Character == L'_')
        return L'-';

    return (Character >= L'A' && Character <= L'Z') ? Character + (L'a' - L'A') : Character;
}

static
const RTL_LOCALE_NAME *
RtlpFindLocaleByName(
    _In_reads_(Length) PCWCH Name,
    _In_ ULONG Length)
{
    ULONG Low = 0;
    ULONG High = RTL_NUMBER_OF(RtlpLocaleNames);

    while (Low < High)
    {
        ULONG Middle = (Low + High) / 2;
        const RTL_LOCALE_NAME *Entry = &RtlpLocaleNames[Middle];
        LONG Difference = 0;
        ULONG i;

        for (i = 0; i < Length && Entry->Name[i] != ANSI_NULL; i++)
        {
            Difference = RtlpFoldLocaleCharacter(Name[i]) - RtlpFoldLocaleCharacter(Entry->Name[i]);
            if (Difference != 0)
                break;
        }

        ASSERT(i <= RTL_LOCALE_NAME_LENGTH);

        if (Difference == 0)
        {
            if (i < Length)
                Difference = 1;
            else if (Entry->Name[i] != ANSI_NULL)
                Difference = -1;
            else
                return Entry;
        }

        if (Difference < 0)
            High = Middle;
        else
            Low = Middle + 1;
    }

    return NULL;
}

static
const RTL_LOCALE_NAME *
RtlpFindLocaleById(
    _In_ LCID Locale)
{
    ULONG i;

    /* The neutral locale for Dari has the name of the one for Persian */
    if (Locale == LCID_DARI_NEUTRAL)
        Locale = LCID_PERSIAN_NEUTRAL;

    /* Many locales have this identifier, it stands for none of them */
    if (Locale == LOCALE_CUSTOM_UNSPECIFIED)
        return NULL;

    for (i = 0; i < RTL_NUMBER_OF(RtlpLocaleNames); i++)
    {
        if (RtlpLocaleNames[i].Locale == Locale && !(RtlpLocaleNames[i].Flags & RTL_LOCALE_ALIAS))
            return &RtlpLocaleNames[i];
    }

    return NULL;
}

/* The name of a neutral locale is only good for a caller that asks for it */
static
BOOLEAN
RtlpIsLocaleAllowed(
    _In_ const RTL_LOCALE_NAME *Entry,
    _In_ ULONG Flags)
{
    return !(Entry->Flags & RTL_LOCALE_NEUTRAL) || (Flags & RTL_LOCALE_ALLOW_NEUTRAL_NAMES);
}

static
NTSTATUS
RtlpResolveLocale(
    _In_ LCID Locale,
    _In_ ULONG Flags,
    _Out_ const RTL_LOCALE_NAME **Entry)
{
    NTSTATUS Status;

    if (Locale == LOCALE_CUSTOM_UI_DEFAULT)
        return STATUS_UNSUCCESSFUL;

    if (Locale == LOCALE_USER_DEFAULT || Locale == LOCALE_CUSTOM_DEFAULT || Locale == LOCALE_SYSTEM_DEFAULT)
    {
        Status = ZwQueryDefaultLocale(Locale != LOCALE_SYSTEM_DEFAULT, &Locale);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    *Entry = RtlpFindLocaleById(Locale);
    if (*Entry == NULL || !RtlpIsLocaleAllowed(*Entry, Flags))
        return STATUS_INVALID_PARAMETER_1;

    return STATUS_SUCCESS;
}

static
VOID
RtlpCopyLocaleName(
    _In_ const RTL_LOCALE_NAME *Entry,
    _In_ USHORT Length,
    _Inout_ PUNICODE_STRING String)
{
    ULONG i;

    ASSERT(Length <= String->MaximumLength);

    for (i = 0; i < Length / sizeof(WCHAR); i++)
        String->Buffer[i] = (UCHAR)Entry->Name[i];

    if (String->MaximumLength - Length >= sizeof(UNICODE_NULL))
        String->Buffer[i] = UNICODE_NULL;

    String->Length = Length;
}

/*
 * @implemented
 */
BOOLEAN
NTAPI
RtlIsValidLocaleName(
    _In_ LPCWSTR LocaleName,
    _In_ ULONG Flags)
{
    const RTL_LOCALE_NAME *Entry;

    if (LocaleName == NULL || (Flags & ~RTL_LOCALE_ALLOW_NEUTRAL_NAMES))
        return FALSE;

    Entry = RtlpFindLocaleByName(LocaleName, (ULONG)wcsnlen(LocaleName, RTL_LOCALE_NAME_LENGTH + 1));
    return Entry != NULL && RtlpIsLocaleAllowed(Entry, Flags);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlLocaleNameToLcid(
    _In_ PCWSTR LocaleName,
    _Out_ PLCID Lcid,
    _In_ ULONG Flags)
{
    const RTL_LOCALE_NAME *Entry;

    if (LocaleName == NULL)
        return STATUS_INVALID_PARAMETER_1;

    if (Lcid == NULL)
        return STATUS_INVALID_PARAMETER_2;

    /* Unlike in the other routines, the lowest bit is let through */
    if (Flags & ~(RTL_LOCALE_ALLOW_NEUTRAL_NAMES | 0x1))
        return STATUS_INVALID_PARAMETER_3;

    Entry = RtlpFindLocaleByName(LocaleName, (ULONG)wcsnlen(LocaleName, RTL_LOCALE_NAME_LENGTH + 1));
    if (Entry == NULL || !RtlpIsLocaleAllowed(Entry, Flags))
        return STATUS_INVALID_PARAMETER_1;

    *Lcid = Entry->Locale;
    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlLcidToLocaleName(
    _In_ LCID Lcid,
    _Inout_ PUNICODE_STRING LocaleName,
    _In_ ULONG Flags,
    _In_ BOOLEAN AllocateDestinationString)
{
    const RTL_LOCALE_NAME *Entry;
    NTSTATUS Status;
    USHORT Length;

    if (Flags & ~RTL_LOCALE_ALLOW_NEUTRAL_NAMES)
        return STATUS_INVALID_PARAMETER_3;

    if (LocaleName == NULL || (LocaleName->Buffer == NULL && !AllocateDestinationString))
        return STATUS_INVALID_PARAMETER_2;

    Status = RtlpResolveLocale(Lcid, Flags, &Entry);
    if (!NT_SUCCESS(Status))
        return Status;

    Length = (USHORT)(strlen(Entry->Name) * sizeof(WCHAR));

    if (AllocateDestinationString)
    {
        PWSTR Buffer = RtlpAllocateStringMemory(Length + sizeof(UNICODE_NULL), TAG_USTR);

        if (Buffer == NULL)
            return STATUS_NO_MEMORY;

        LocaleName->Buffer = Buffer;
        LocaleName->MaximumLength = Length + sizeof(UNICODE_NULL);
    }
    else if (LocaleName->MaximumLength <= Length)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlpCopyLocaleName(Entry, Length, LocaleName);
    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
BOOLEAN
NTAPI
RtlCultureNameToLCID(
    _In_ PCUNICODE_STRING String,
    _Out_ PLCID Lcid)
{
    const RTL_LOCALE_NAME *Entry;
    ULONG Length;

    if (String == NULL || String->Buffer == NULL || Lcid == NULL)
        return FALSE;

    Length = (ULONG)wcsnlen(String->Buffer, String->Length / sizeof(WCHAR));
    if (Length == 0)
        return FALSE;

    Entry = RtlpFindLocaleByName(String->Buffer, Length);
    if (Entry == NULL)
        return FALSE;

    *Lcid = Entry->Locale;
    return TRUE;
}

/*
 * @implemented
 */
BOOLEAN
NTAPI
RtlLCIDToCultureName(
    _In_ LCID Lcid,
    _Inout_ PUNICODE_STRING String)
{
    return NT_SUCCESS(RtlLcidToLocaleName(Lcid, String, RTL_LOCALE_ALLOW_NEUTRAL_NAMES, FALSE));
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlConvertLCIDToString(
    _In_ LCID LcidValue,
    _In_ ULONG Base,
    _In_ ULONG Padding,
    _Out_writes_(Size) PWSTR pResultBuf,
    _In_ ULONG Size)
{
    WCHAR Digits[33];
    NTSTATUS Status;
    ULONG Length;
    ULONG Zeros;
    ULONG i;

    Status = RtlIntegerToUnicode(LcidValue, Base, RTL_NUMBER_OF(Digits), Digits);
    if (!NT_SUCCESS(Status))
        return Status;

    Length = (ULONG)wcslen(Digits);
    if (Length >= Size)
        return STATUS_BUFFER_OVERFLOW;

    /* A number that no longer fits behind the padding is cut off */
    Zeros = (Padding > Length) ? Padding - Length : 0;
    for (i = 0; i < Zeros && i < Size; i++)
        pResultBuf[i] = L'0';

    if (i == Size)
        return STATUS_UNSUCCESSFUL;

    Length = min(Length, Size - i - 1);
    RtlCopyMemory(&pResultBuf[i], Digits, Length * sizeof(WCHAR));
    pResultBuf[i + Length] = UNICODE_NULL;

    return (Digits[Length] == UNICODE_NULL) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}
