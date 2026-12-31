/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Counted OEM file names and 8.3 collision sequences
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

/* WDK ntifs.h. The user-mode RTL uses the same NLS mapping. */
extern PUSHORT NLS_OEM_LEAD_BYTE_INFO;
BOOLEAN NTAPI RtlIsValidOemCharacter(_Inout_ PWCHAR Char);

static BOOLEAN
RtlpIllegalDosChar(WCHAR Ch)
{
    if (Ch < L' ')
        return TRUE;
    switch (Ch)
    {
        case L'"': case L'*': case L'+': case L',': case L'/':
        case L':': case L';': case L'<': case L'=': case L'>': case L'?':
        case L'[': case L'\\': case L']': case L'|':
            return TRUE;
        default:
            return FALSE;
    }
}

BOOLEAN
NTAPI
RtlIsNameLegalDOS8Dot3(
    _In_ PCUNICODE_STRING Name,
    _Inout_opt_ POEM_STRING OemName,
    _Out_opt_ PBOOLEAN NameContainsSpaces)
{
    CHAR Buffer[12];
    OEM_STRING Local = {0, sizeof(Buffer), Buffer};
    USHORT i, Limit = 8;
    BOOLEAN Spaces = FALSE, TrailingSpace = FALSE, Extension = FALSE;
    NTSTATUS Status;

    if (Name->Length > RTL_NUMBER_OF(Buffer) * sizeof(WCHAR))
        return FALSE;

    /* A short buffer leaves both the length and bytes alone. An unmappable
     * character produces a complete spelling with a substitution byte. */
    Status = RtlUpcaseUnicodeStringToCountedOemString(&Local, Name, FALSE);
    if (!NT_SUCCESS(Status) && Status != STATUS_UNMAPPABLE_CHARACTER)
        return FALSE;
    ASSERT(Local.Length <= sizeof(Buffer));
    if (OemName)
    {
        if (Local.Length > OemName->MaximumLength)
            return FALSE;
        if (Local.Length)
            RtlCopyMemory(OemName->Buffer, Buffer, Local.Length);
        OemName->Length = Local.Length;
    }

    if (!NT_SUCCESS(Status))
        return FALSE;
    if (Local.Length && Buffer[0] == '.')
    {
        if (Local.Length > 2 || (Local.Length == 2 && Buffer[1] != '.'))
            return FALSE;
    }
    else
    {
        for (i = 0; i < Local.Length; ++i)
        {
            UCHAR Ch = Buffer[i];

            if (Ch == '.')
            {
                if (Extension || TrailingSpace || i + 1 == Local.Length)
                    return FALSE;
                Extension = TRUE;
                Limit = i + 4;
                continue;
            }

            if (i >= Limit || RtlpIllegalDosChar(Ch))
                return FALSE;
            TrailingSpace = Ch == ' ';
            Spaces |= TrailingSpace;

            /* A trail byte can have the value of an ASCII delimiter. */
            if (Ch >= 0x80 && NLS_MB_OEM_CODE_PAGE_TAG && NLS_OEM_LEAD_BYTE_INFO[Ch])
            {
                ++i;
                if (i >= Limit || i >= Local.Length)
                    return FALSE;
            }
        }
        if (TrailingSpace)
            return FALSE;
    }

    if (NameContainsSpaces)
        *NameContainsSpaces = Spaces;
    return TRUE;
}

/* The four collision digits use the original UTF-16 spelling, including
 * discarded characters. Constants from Tom Galvin, A Tale of Two File Names,
 * checked against Windows 11 PE. Use unsigned wrap for both reductions. */
static USHORT
RtlpDosChecksum(PCUNICODE_STRING Name)
{
    ULONG i, Value = 0;

    for (i = 0; i < Name->Length / sizeof(WCHAR); ++i)
        Value = (Value * 37 + Name->Buffer[i]) & MAXUSHORT;
    Value *= 314159269u;
    if (Value > MAXLONG)
        Value = 0u - Value;
    return (USHORT)(Value % 1000000007u);
}

static ULONG
RtlpDosWidth(WCHAR Ch)
{
    CHAR Bytes[2];
    ULONG Count;

    if (Ch < 0x80 || !NLS_MB_OEM_CODE_PAGE_TAG)
        return 1;
    if (!NT_SUCCESS(RtlUpcaseUnicodeToOemN(Bytes, sizeof(Bytes), &Count, &Ch, sizeof(Ch))))
        return 0;
    return Count;
}

/* The character that takes the place of the given one in a short name, or none. An extended character can
 * turn into a dot and then separates the extension as well. */
static WCHAR
RtlpDosMapCharacter(WCHAR Ch, BOOLEAN Extended)
{
    if (Ch >= 0x7f && (!Extended || !RtlIsValidOemCharacter(&Ch)))
        return UNICODE_NULL;
    return Ch;
}

/* Count characters for the WDK context, but charge each component in OEM
 * bytes. Leave room for "~1" in the stem. In user mode an abbreviated
 * extension ends in '~' if a further usable character was encountered,
 * while the names that file systems generate just end there. */
static UCHAR
RtlpDosComponent(PCWCH Input, ULONG Length, BOOLEAN Extended, PWCHAR Output, ULONG Capacity)
{
    ULONG i, Used = 0, Width;
    UCHAR Count = 0;

    for (i = 0; i < Length; ++i)
    {
        WCHAR Ch = Input[i];

        if (Ch <= L' ')
            continue;
        Ch = RtlpDosMapCharacter(Ch, Extended);
        if (Ch == UNICODE_NULL || Ch == L'.')
            continue;
        Ch = RtlpIllegalDosChar(Ch) ? L'_' : RtlUpcaseUnicodeChar(Ch);
        Width = RtlpDosWidth(Ch);
        if (!Width)
            continue;
        ASSERT(Width <= 2);
        if (Used + Width > Capacity)
        {
            if (Capacity == 3 && RtlpGetMode() == UserMode)
            {
                if (Used == Capacity)
                {
                    ASSERT(Count > 0);
                    --Count;
                }
                Output[Count++] = L'~';
            }
            break;
        }
        Output[Count++] = Ch;
        Used += Width;
    }
    ASSERT(Count <= Capacity);
    return Count;
}

static VOID
RtlpDosPrepare(PCUNICODE_STRING Name, BOOLEAN Extended, PGENERATE_NAME_CONTEXT Context)
{
    ULONG Length = Name->Length / sizeof(WCHAR);
    ULONG Start = 0, Dot = Length;

    if (Length && Name->Buffer[0] == L'.')
    {
        while (Start < Length && (Name->Buffer[Start] == L' ' || RtlpDosMapCharacter(Name->Buffer[Start], Extended) == L'.'))
            ++Start;
    }

    while (Dot > Start && RtlpDosMapCharacter(Name->Buffer[Dot - 1], Extended) != L'.')
        --Dot;
    if (Dot > Start && Dot < Length)
    {
        Context->ExtensionBuffer[0] = L'.';
        Context->ExtensionLength = 1 + RtlpDosComponent(Name->Buffer + Dot, Length - Dot, Extended, Context->ExtensionBuffer + 1, 3);
        Length = Dot - 1;
    }
    Context->NameLength = RtlpDosComponent(Name->Buffer, Length, Extended, Context->NameBuffer, 6);
    ASSERT(Context->NameLength <= 6);
    ASSERT(Context->ExtensionLength <= RTL_NUMBER_OF(Context->ExtensionBuffer));
}

static VOID
RtlpDosDisambiguate(PCUNICODE_STRING Name, PGENERATE_NAME_CONTEXT Context)
{
    ULONG i, Used = 0;
    USHORT Digits = RtlpDosChecksum(Name);

    Context->Checksum = Digits;
    Context->ChecksumInserted = TRUE;
    Context->LastIndexValue = 0;
    for (i = 0; i < Context->NameLength && i < 2; ++i)
    {
        Used += RtlpDosWidth(Context->NameBuffer[i]);
        if (Used > 2)
            break;
    }
    ASSERT(i <= 2);
    Context->NameLength = i + 4;
    for (; i < Context->NameLength; ++i)
    {
        Context->NameBuffer[i] = L"0123456789ABCDEF"[Digits & 15];
        Digits >>= 4;
    }
}

NTSTATUS
NTAPI
RtlGenerate8dot3Name(
    _In_ PCUNICODE_STRING Name,
    _In_ BOOLEAN AllowExtendedCharacters,
    _Inout_ PGENERATE_NAME_CONTEXT Context,
    _Inout_ PUNICODE_STRING Name8dot3)
{
    WCHAR Suffix[7];
    ULONG Value, First = RTL_NUMBER_OF(Suffix), Stem, Count;
    BOOLEAN Carry = TRUE;
    PWCHAR Output = Name8dot3->Buffer;

    /* GENERATE_NAME_CONTEXT in the Windows 11 WDK ntifs.h. */
    C_ASSERT(FIELD_OFFSET(GENERATE_NAME_CONTEXT, ChecksumInserted) == 2);
    C_ASSERT(FIELD_OFFSET(GENERATE_NAME_CONTEXT, LastIndexValue) == 32);
    C_ASSERT(sizeof(GENERATE_NAME_CONTEXT) == 36);
    C_ASSERT(RTL_NUMBER_OF(Context->NameBuffer) + RTL_NUMBER_OF(Context->ExtensionBuffer) == 12);
    if (!Context->LastIndexValue)
        RtlpDosPrepare(Name, AllowExtendedCharacters, Context);
    if (!Context->ChecksumInserted && (Context->NameLength < 3 || Context->LastIndexValue == 4))
        RtlpDosDisambiguate(Name, Context);

    Stem = Context->NameLength;
    if (!Stem || Stem > 6 || Context->ExtensionLength > 4 || Context->LastIndexValue >= 999999)
        return STATUS_FILE_SYSTEM_LIMITATION;

    Value = Context->LastIndexValue + 1;
    do
    {
        ULONG Digit = Value % 10;
        Carry &= (Digit == 9);
        Suffix[--First] = L'0' + Digit;
        Value /= 10;
    } while (Value);
    ASSERT(First > 0);
    Suffix[--First] = L'~';

    Count = Stem + RTL_NUMBER_OF(Suffix) - First;
    if (Count > 8)
        return STATUS_FILE_SYSTEM_LIMITATION;
    if ((Count + Context->ExtensionLength) * sizeof(WCHAR) > Name8dot3->MaximumLength)
        return STATUS_BUFFER_TOO_SMALL;

    RtlCopyMemory(Output, Context->NameBuffer, Stem * sizeof(WCHAR));
    RtlCopyMemory(Output + Stem, Suffix + First, (Count - Stem) * sizeof(WCHAR));
    RtlCopyMemory(Output + Count, Context->ExtensionBuffer, Context->ExtensionLength * sizeof(WCHAR));
    Name8dot3->Length = (Count + Context->ExtensionLength) * sizeof(WCHAR);
    ASSERT(Name8dot3->Length <= Name8dot3->MaximumLength);

    /* Win11 prepares the next prefix while returning the last name of the
     * current width. Exhaustion still publishes that last counted name. */
    ++Context->LastIndexValue;
    if (Carry)
        --Context->NameLength;
    if (!Context->NameLength)
        return STATUS_FILE_SYSTEM_LIMITATION;
    return STATUS_SUCCESS;
}
