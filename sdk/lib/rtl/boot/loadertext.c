/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Letter case and byte text for the boot loader, which has no NLS files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define BYTE_VALUES 256
#define UNKNOWN_BYTE '?'

/* The lower case letters from First to Last, Step apart, with the distance to their upper case letters */
typedef struct _RTLP_CASE_RANGE
{
    WCHAR First;
    WCHAR Last;
    USHORT Step;
    USHORT Distance;
} RTLP_CASE_RANGE, *PRTLP_CASE_RANGE;

static const RTLP_CASE_RANGE RtlpCaseRanges[] =
{
    { 0x0061, 0x007A, 1, 0xFFE0 }, { 0x00E0, 0x00F6, 1, 0xFFE0 }, { 0x00F8, 0x00FE, 1, 0xFFE0 },
    { 0x00FF, 0x00FF, 1, 0x0079 }, { 0x0101, 0x012F, 2, 0xFFFF }, { 0x0133, 0x0137, 2, 0xFFFF },
    { 0x013A, 0x0148, 2, 0xFFFF }, { 0x014B, 0x0177, 2, 0xFFFF }, { 0x017A, 0x017E, 2, 0xFFFF },
    { 0x0180, 0x0180, 1, 0x00C3 }, { 0x0183, 0x0185, 2, 0xFFFF }, { 0x0188, 0x0188, 1, 0xFFFF },
    { 0x018C, 0x018C, 1, 0xFFFF }, { 0x0192, 0x0192, 1, 0xFFFF }, { 0x0195, 0x0195, 1, 0x0061 },
    { 0x0199, 0x0199, 1, 0xFFFF }, { 0x019A, 0x019A, 1, 0x00A3 }, { 0x019E, 0x019E, 1, 0x0082 },
    { 0x01A1, 0x01A5, 2, 0xFFFF }, { 0x01A8, 0x01A8, 1, 0xFFFF }, { 0x01AD, 0x01AD, 1, 0xFFFF },
    { 0x01B0, 0x01B0, 1, 0xFFFF }, { 0x01B4, 0x01B6, 2, 0xFFFF }, { 0x01B9, 0x01B9, 1, 0xFFFF },
    { 0x01BD, 0x01BD, 1, 0xFFFF }, { 0x01BF, 0x01BF, 1, 0x0038 }, { 0x01C6, 0x01C6, 1, 0xFFFE },
    { 0x01C9, 0x01C9, 1, 0xFFFE }, { 0x01CC, 0x01CC, 1, 0xFFFE }, { 0x01CE, 0x01DC, 2, 0xFFFF },
    { 0x01DD, 0x01DD, 1, 0xFFB1 }, { 0x01DF, 0x01EF, 2, 0xFFFF }, { 0x01F3, 0x01F3, 1, 0xFFFE },
    { 0x01F5, 0x01F5, 1, 0xFFFF }, { 0x01F9, 0x021F, 2, 0xFFFF }, { 0x0223, 0x0233, 2, 0xFFFF },
    { 0x023C, 0x023C, 1, 0xFFFF }, { 0x0242, 0x0242, 1, 0xFFFF }, { 0x0247, 0x024F, 2, 0xFFFF },
    { 0x0250, 0x0250, 1, 0x2A1F }, { 0x0251, 0x0251, 1, 0x2A1C }, { 0x0253, 0x0253, 1, 0xFF2E },
    { 0x0254, 0x0254, 1, 0xFF32 }, { 0x0256, 0x0257, 1, 0xFF33 }, { 0x0259, 0x0259, 1, 0xFF36 },
    { 0x025B, 0x025B, 1, 0xFF35 }, { 0x0260, 0x0260, 1, 0xFF33 }, { 0x0263, 0x0263, 1, 0xFF31 },
    { 0x0268, 0x0268, 1, 0xFF2F }, { 0x0269, 0x0269, 1, 0xFF2D }, { 0x026B, 0x026B, 1, 0x29F7 },
    { 0x026F, 0x026F, 1, 0xFF2D }, { 0x0271, 0x0271, 1, 0x29FD }, { 0x0272, 0x0272, 1, 0xFF2B },
    { 0x0275, 0x0275, 1, 0xFF2A }, { 0x027D, 0x027D, 1, 0x29E7 }, { 0x0280, 0x0280, 1, 0xFF26 },
    { 0x0283, 0x0283, 1, 0xFF26 }, { 0x0288, 0x0288, 1, 0xFF26 }, { 0x0289, 0x0289, 1, 0xFFBB },
    { 0x028A, 0x028B, 1, 0xFF27 }, { 0x028C, 0x028C, 1, 0xFFB9 }, { 0x0292, 0x0292, 1, 0xFF25 },
    { 0x0371, 0x0373, 2, 0xFFFF }, { 0x0377, 0x0377, 1, 0xFFFF }, { 0x037B, 0x037D, 1, 0x0082 },
    { 0x03AC, 0x03AC, 1, 0xFFDA }, { 0x03AD, 0x03AF, 1, 0xFFDB }, { 0x03B1, 0x03C1, 1, 0xFFE0 },
    { 0x03C3, 0x03CB, 1, 0xFFE0 }, { 0x03CC, 0x03CC, 1, 0xFFC0 }, { 0x03CD, 0x03CE, 1, 0xFFC1 },
    { 0x03D7, 0x03D7, 1, 0xFFF8 }, { 0x03D9, 0x03EF, 2, 0xFFFF }, { 0x03F2, 0x03F2, 1, 0x0007 },
    { 0x03F8, 0x03F8, 1, 0xFFFF }, { 0x03FB, 0x03FB, 1, 0xFFFF }, { 0x0430, 0x044F, 1, 0xFFE0 },
    { 0x0450, 0x045F, 1, 0xFFB0 }, { 0x0461, 0x0481, 2, 0xFFFF }, { 0x048B, 0x04BF, 2, 0xFFFF },
    { 0x04C2, 0x04CE, 2, 0xFFFF }, { 0x04CF, 0x04CF, 1, 0xFFF1 }, { 0x04D1, 0x0523, 2, 0xFFFF },
    { 0x0561, 0x0586, 1, 0xFFD0 }, { 0x1D79, 0x1D79, 1, 0x8A04 }, { 0x1D7D, 0x1D7D, 1, 0x0EE6 },
    { 0x1E01, 0x1E95, 2, 0xFFFF }, { 0x1EA1, 0x1EFF, 2, 0xFFFF }, { 0x1F00, 0x1F07, 1, 0x0008 },
    { 0x1F10, 0x1F15, 1, 0x0008 }, { 0x1F20, 0x1F27, 1, 0x0008 }, { 0x1F30, 0x1F37, 1, 0x0008 },
    { 0x1F40, 0x1F45, 1, 0x0008 }, { 0x1F51, 0x1F57, 2, 0x0008 }, { 0x1F60, 0x1F67, 1, 0x0008 },
    { 0x1F70, 0x1F71, 1, 0x004A }, { 0x1F72, 0x1F75, 1, 0x0056 }, { 0x1F76, 0x1F77, 1, 0x0064 },
    { 0x1F78, 0x1F79, 1, 0x0080 }, { 0x1F7A, 0x1F7B, 1, 0x0070 }, { 0x1F7C, 0x1F7D, 1, 0x007E },
    { 0x1F80, 0x1F87, 1, 0x0008 }, { 0x1F90, 0x1F97, 1, 0x0008 }, { 0x1FA0, 0x1FA7, 1, 0x0008 },
    { 0x1FB0, 0x1FB1, 1, 0x0008 }, { 0x1FB3, 0x1FB3, 1, 0x0009 }, { 0x1FC3, 0x1FC3, 1, 0x0009 },
    { 0x1FD0, 0x1FD1, 1, 0x0008 }, { 0x1FE0, 0x1FE1, 1, 0x0008 }, { 0x1FE5, 0x1FE5, 1, 0x0007 },
    { 0x1FF3, 0x1FF3, 1, 0x0009 }, { 0x214E, 0x214E, 1, 0xFFE4 }, { 0x2170, 0x217F, 1, 0xFFF0 },
    { 0x2184, 0x2184, 1, 0xFFFF }, { 0x24D0, 0x24E9, 1, 0xFFE6 }, { 0x2C30, 0x2C5E, 1, 0xFFD0 },
    { 0x2C61, 0x2C61, 1, 0xFFFF }, { 0x2C65, 0x2C65, 1, 0xD5D5 }, { 0x2C66, 0x2C66, 1, 0xD5D8 },
    { 0x2C68, 0x2C6C, 2, 0xFFFF }, { 0x2C73, 0x2C73, 1, 0xFFFF }, { 0x2C76, 0x2C76, 1, 0xFFFF },
    { 0x2C81, 0x2CE3, 2, 0xFFFF }, { 0x2D00, 0x2D25, 1, 0xE3A0 }, { 0xA641, 0xA65F, 2, 0xFFFF },
    { 0xA663, 0xA66D, 2, 0xFFFF }, { 0xA681, 0xA697, 2, 0xFFFF }, { 0xA723, 0xA72F, 2, 0xFFFF },
    { 0xA733, 0xA76F, 2, 0xFFFF }, { 0xA77A, 0xA77C, 2, 0xFFFF }, { 0xA77F, 0xA787, 2, 0xFFFF },
    { 0xA78C, 0xA78C, 1, 0xFFFF }, { 0xFF41, 0xFF5A, 1, 0xFFE0 },
};

static USHORT RtlpNoLeadBytes[BYTE_VALUES];

BOOLEAN NlsMbCodePageTag = FALSE;
BOOLEAN NlsMbOemCodePageTag = FALSE;
PUSHORT NlsLeadByteInfo = RtlpNoLeadBytes;
PUSHORT NlsOemLeadByteInfo = RtlpNoLeadBytes;
PUSHORT NlsUnicodeToMbOemTable = NULL;
USHORT NlsOemDefaultChar = UNKNOWN_BYTE;
WCHAR NlsUnicodeDefaultChar = UNKNOWN_BYTE;

WCHAR
NTAPI
RtlpUpcaseUnicodeChar(
    _In_ WCHAR Source)
{
    ULONG Low = 0, High = RTL_NUMBER_OF(RtlpCaseRanges), Middle;
    const RTLP_CASE_RANGE *Range;

    while (Low < High)
    {
        Middle = (Low + High) / 2;
        Range = &RtlpCaseRanges[Middle];
        if (Source < Range->First)
            High = Middle;
        else if (Source > Range->Last)
            Low = Middle + 1;
        else
            return (Source - Range->First) % Range->Step == 0 ? (WCHAR)(Source + Range->Distance) : Source;
    }

    return Source;
}

/* Every upper case letter belongs to one lower case letter, so the same ranges give the way back. */
WCHAR
NTAPI
RtlpDowncaseUnicodeChar(
    _In_ WCHAR Source)
{
    const RTLP_CASE_RANGE *Range;
    WCHAR Lower;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(RtlpCaseRanges); Index++)
    {
        Range = &RtlpCaseRanges[Index];
        Lower = (WCHAR)(Source - Range->Distance);
        if (Lower >= Range->First && Lower <= Range->Last && (Lower - Range->First) % Range->Step == 0)
            return Lower;
    }

    return Source;
}

WCHAR
NTAPI
RtlUpcaseUnicodeChar(
    _In_ WCHAR Source)
{
    return RtlpUpcaseUnicodeChar(Source);
}

WCHAR
NTAPI
RtlDowncaseUnicodeChar(
    _In_ WCHAR Source)
{
    return RtlpDowncaseUnicodeChar(Source);
}

CHAR
NTAPI
RtlUpperChar(
    _In_ CHAR Source)
{
    return (Source >= 'a' && Source <= 'z') ? Source - ('a' - 'A') : Source;
}

/* Without a code page, a byte stands for the character with the same number. */
static
NTSTATUS
RtlpBytesToText(
    _Out_writes_bytes_to_(TextSize, *ResultSize) PWCH Text,
    _In_ ULONG TextSize,
    _Out_opt_ PULONG ResultSize,
    _In_reads_bytes_(Size) const CHAR *Bytes,
    _In_ ULONG Size)
{
    ULONG Count = min(TextSize / sizeof(WCHAR), Size);
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
        Text[Index] = (UCHAR)Bytes[Index];

    if (ResultSize != NULL)
        *ResultSize = Count * sizeof(WCHAR);

    return Count < Size ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

static
NTSTATUS
RtlpTextToBytes(
    _Out_writes_bytes_to_(Size, *ResultSize) PCHAR Bytes,
    _In_ ULONG Size,
    _Out_opt_ PULONG ResultSize,
    _In_reads_bytes_(TextSize) PCWCH Text,
    _In_ ULONG TextSize,
    _In_ BOOLEAN Upcase)
{
    ULONG Characters = TextSize / sizeof(WCHAR);
    ULONG Count = min(Size, Characters);
    ULONG Index;
    WCHAR Char;

    for (Index = 0; Index < Count; Index++)
    {
        Char = Upcase ? RtlpUpcaseUnicodeChar(Text[Index]) : Text[Index];
        Bytes[Index] = Char < BYTE_VALUES ? (CHAR)Char : UNKNOWN_BYTE;
    }

    if (ResultSize != NULL)
        *ResultSize = Count;

    return Count < Characters ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlMultiByteToUnicodeN(
    _Out_writes_bytes_to_(MaxBytesInUnicodeString, *BytesInUnicodeString) PWCH UnicodeString,
    _In_ ULONG MaxBytesInUnicodeString,
    _Out_opt_ PULONG BytesInUnicodeString,
    _In_reads_bytes_(BytesInMultiByteString) const CHAR *MultiByteString,
    _In_ ULONG BytesInMultiByteString)
{
    /* Success even when the text was cut off */
    (VOID)RtlpBytesToText(UnicodeString, MaxBytesInUnicodeString, BytesInUnicodeString, MultiByteString,
                          BytesInMultiByteString);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlOemToUnicodeN(
    _Out_writes_bytes_to_(MaxBytesInUnicodeString, *BytesInUnicodeString) PWCH UnicodeString,
    _In_ ULONG MaxBytesInUnicodeString,
    _Out_opt_ PULONG BytesInUnicodeString,
    _In_reads_bytes_(BytesInOemString) PCCH OemString,
    _In_ ULONG BytesInOemString)
{
    return RtlpBytesToText(UnicodeString, MaxBytesInUnicodeString, BytesInUnicodeString, OemString, BytesInOemString);
}

NTSTATUS
NTAPI
RtlUnicodeToMultiByteN(
    _Out_writes_bytes_to_(MaxBytesInMultiByteString, *BytesInMultiByteString) PCHAR MultiByteString,
    _In_ ULONG MaxBytesInMultiByteString,
    _Out_opt_ PULONG BytesInMultiByteString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    /* Success even when the text was cut off */
    (VOID)RtlpTextToBytes(MultiByteString, MaxBytesInMultiByteString, BytesInMultiByteString, UnicodeString,
                          BytesInUnicodeString, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlUpcaseUnicodeToMultiByteN(
    _Out_writes_bytes_to_(MaxBytesInMultiByteString, *BytesInMultiByteString) PCHAR MultiByteString,
    _In_ ULONG MaxBytesInMultiByteString,
    _Out_opt_ PULONG BytesInMultiByteString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    return RtlpTextToBytes(MultiByteString, MaxBytesInMultiByteString, BytesInMultiByteString, UnicodeString,
                           BytesInUnicodeString, TRUE);
}

NTSTATUS
NTAPI
RtlUnicodeToOemN(
    _Out_writes_bytes_to_(MaxBytesInOemString, *BytesInOemString) PCHAR OemString,
    _In_ ULONG MaxBytesInOemString,
    _Out_opt_ PULONG BytesInOemString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    return RtlpTextToBytes(OemString, MaxBytesInOemString, BytesInOemString, UnicodeString, BytesInUnicodeString,
                           FALSE);
}

NTSTATUS
NTAPI
RtlUpcaseUnicodeToOemN(
    _Out_writes_bytes_to_(MaxBytesInOemString, *BytesInOemString) PCHAR OemString,
    _In_ ULONG MaxBytesInOemString,
    _Out_opt_ PULONG BytesInOemString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    return RtlpTextToBytes(OemString, MaxBytesInOemString, BytesInOemString, UnicodeString, BytesInUnicodeString,
                           TRUE);
}

NTSTATUS
NTAPI
RtlMultiByteToUnicodeSize(
    _Out_ PULONG BytesInUnicodeString,
    _In_reads_bytes_(BytesInMultiByteString) const CHAR *MultiByteString,
    _In_ ULONG BytesInMultiByteString)
{
    UNREFERENCED_PARAMETER(MultiByteString);

    *BytesInUnicodeString = BytesInMultiByteString * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlUnicodeToMultiByteSize(
    _Out_ PULONG BytesInMultiByteString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    UNREFERENCED_PARAMETER(UnicodeString);

    *BytesInMultiByteString = BytesInUnicodeString / sizeof(WCHAR);
    return STATUS_SUCCESS;
}
