/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Conversion between Unicode and the code pages of the NLS files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define CODE_PAGE_UTF8 65001
#define BYTE_VALUES 256

/* Word offsets in the header of an NLS code page file */
#define NLS_FILE_HEADER_WORDS 0
#define NLS_FILE_CODE_PAGE 1
#define NLS_FILE_CHARACTER_SIZE 2
#define NLS_FILE_DEFAULT_CHAR 3
#define NLS_FILE_UNICODE_DEFAULT_CHAR 4
#define NLS_FILE_TRANSLATED_DEFAULT_CHAR 5
#define NLS_FILE_TRANSLATED_UNICODE_DEFAULT_CHAR 6
#define NLS_FILE_LEAD_BYTES 7

static CPTABLEINFO RtlpAnsiTable;
static CPTABLEINFO RtlpOemTable;
static USHORT RtlpNoLeadBytes[BYTE_VALUES];
static PUSHORT RtlpUpperCaseTable;
static PUSHORT RtlpLowerCaseTable;

USHORT NlsAnsiCodePage;
USHORT NlsOemCodePage;
BOOLEAN NlsMbCodePageTag;
BOOLEAN NlsMbOemCodePageTag;
PUSHORT NlsLeadByteInfo = RtlpNoLeadBytes;
PUSHORT NlsOemLeadByteInfo = RtlpNoLeadBytes;
PUSHORT NlsUnicodeToMbOemTable;
USHORT NlsOemDefaultChar;
WCHAR NlsUnicodeDefaultChar;

/*
 * @implemented
 */
VOID
NTAPI
RtlInitCodePageTable(
    _In_ PUSHORT TableBase,
    _Out_ PCPTABLEINFO CodePageTable)
{
    PUSHORT Words;

    if (TableBase[NLS_FILE_CODE_PAGE] == CODE_PAGE_UTF8)
    {
        RtlZeroMemory(CodePageTable, sizeof(*CodePageTable));
        CodePageTable->CodePage = CODE_PAGE_UTF8;
        CodePageTable->MaximumCharacterSize = 4;
        CodePageTable->DefaultChar = '?';
        CodePageTable->UniDefaultChar = 0xfffd;
        CodePageTable->TransDefaultChar = '?';
        CodePageTable->TransUniDefaultChar = '?';
        return;
    }

    CodePageTable->CodePage = TableBase[NLS_FILE_CODE_PAGE];
    CodePageTable->MaximumCharacterSize = TableBase[NLS_FILE_CHARACTER_SIZE];
    CodePageTable->DefaultChar = TableBase[NLS_FILE_DEFAULT_CHAR];
    CodePageTable->UniDefaultChar = TableBase[NLS_FILE_UNICODE_DEFAULT_CHAR];
    CodePageTable->TransDefaultChar = TableBase[NLS_FILE_TRANSLATED_DEFAULT_CHAR];
    CodePageTable->TransUniDefaultChar = TableBase[NLS_FILE_TRANSLATED_UNICODE_DEFAULT_CHAR];
    RtlCopyMemory(CodePageTable->LeadByte, &TableBase[NLS_FILE_LEAD_BYTES], sizeof(CodePageTable->LeadByte));
    CodePageTable->DBCSCodePage = FALSE;
    CodePageTable->DBCSOffsets = NULL;

    ASSERT(TableBase[NLS_FILE_HEADER_WORDS] > NLS_FILE_LEAD_BYTES);

    /* The header is followed by the distance to the table for the other direction */
    Words = TableBase + TableBase[NLS_FILE_HEADER_WORDS];
    CodePageTable->WideCharTable = Words + 1 + Words[0];
    CodePageTable->MultiByteTable = Words + 1;

    /* After the characters of the single bytes come an optional table of glyphs and the lead bytes */
    Words = CodePageTable->MultiByteTable + BYTE_VALUES;
    Words += 1 + (Words[0] ? BYTE_VALUES : 0);
    if (Words[0] != 0)
    {
        CodePageTable->DBCSCodePage = TRUE;
        CodePageTable->DBCSOffsets = Words + 1;
    }
}

VOID
NTAPI
RtlpSetNlsTables(
    _In_ PUSHORT AnsiTableBase,
    _In_ PUSHORT OemTableBase,
    _In_ PUSHORT CaseTableBase)
{
    RtlInitCodePageTable(AnsiTableBase, &RtlpAnsiTable);
    RtlInitCodePageTable(OemTableBase, &RtlpOemTable);

    /* The second word is the distance from the upper case table to the lower case table */
    RtlpUpperCaseTable = CaseTableBase + 2;
    RtlpLowerCaseTable = CaseTableBase + 2 + CaseTableBase[1];

    NlsAnsiCodePage = RtlpAnsiTable.CodePage;
    NlsMbCodePageTag = (RtlpAnsiTable.DBCSCodePage != 0);
    NlsLeadByteInfo = NlsMbCodePageTag ? RtlpAnsiTable.DBCSOffsets : RtlpNoLeadBytes;
    NlsUnicodeDefaultChar = RtlpAnsiTable.UniDefaultChar;

    NlsOemCodePage = RtlpOemTable.CodePage;
    NlsMbOemCodePageTag = (RtlpOemTable.DBCSCodePage != 0);
    NlsOemLeadByteInfo = NlsMbOemCodePageTag ? RtlpOemTable.DBCSOffsets : RtlpNoLeadBytes;
    NlsUnicodeToMbOemTable = RtlpOemTable.WideCharTable;
    NlsOemDefaultChar = RtlpOemTable.DefaultChar;
}

/*
 * @implemented
 */
VOID
NTAPI
RtlGetDefaultCodePage(
    _Out_ PUSHORT AnsiCodePage,
    _Out_ PUSHORT OemCodePage)
{
    *AnsiCodePage = NlsAnsiCodePage;
    *OemCodePage = NlsOemCodePage;
}

/* Three levels: the high byte, the next four bits and the last four bits; the result is added */
static
WCHAR
RtlpMapCase(
    _In_ const USHORT *Table,
    _In_ WCHAR Character)
{
    USHORT Row = Table[Character >> 8];
    USHORT Cell = Table[Row + ((Character >> 4) & 0xf)];

    return Character + Table[Cell + (Character & 0xf)];
}

WCHAR
NTAPI
RtlpUpcaseUnicodeChar(
    _In_ WCHAR Source)
{
    if (Source < 0x80 || RtlpUpperCaseTable == NULL)
        return (Source >= L'a' && Source <= L'z') ? Source - (L'a' - L'A') : Source;

    return RtlpMapCase(RtlpUpperCaseTable, Source);
}

WCHAR
NTAPI
RtlpDowncaseUnicodeChar(
    _In_ WCHAR Source)
{
    if (Source < 0x80 || RtlpLowerCaseTable == NULL)
        return (Source >= L'A' && Source <= L'Z') ? Source + (L'a' - L'A') : Source;

    return RtlpMapCase(RtlpLowerCaseTable, Source);
}

/*
 * @implemented
 */
WCHAR
NTAPI
RtlUpcaseUnicodeChar(
    _In_ WCHAR Source)
{
    return RtlpUpcaseUnicodeChar(Source);
}

/*
 * @implemented
 */
WCHAR
NTAPI
RtlDowncaseUnicodeChar(
    _In_ WCHAR Source)
{
    return RtlpDowncaseUnicodeChar(Source);
}

/* Takes one character out of a code page with tables; a lead byte at the end stands for no character */
static
WCHAR
RtlpDecodeCharacter(
    _In_ const CPTABLEINFO *Table,
    _In_reads_(Available) const UCHAR *Source,
    _In_ ULONG Available,
    _Out_ PULONG Used)
{
    USHORT Offset;

    ASSERT(Available != 0);

    *Used = 1;
    Offset = Table->DBCSCodePage ? Table->DBCSOffsets[Source[0]] : 0;
    if (Offset == 0)
        return Table->MultiByteTable[Source[0]];

    if (Available == 1)
        return UNICODE_NULL;

    *Used = 2;
    return Table->DBCSOffsets[Offset + Source[1]];
}

/* A value above 0xff is a lead byte and its trail byte */
static
USHORT
RtlpEncodeCharacter(
    _In_ const CPTABLEINFO *Table,
    _In_ WCHAR Character)
{
    if (Table->DBCSCodePage)
        return ((const USHORT *)Table->WideCharTable)[Character];

    return ((const UCHAR *)Table->WideCharTable)[Character];
}

/* The upper case of the character that the code page has in place of the given one */
static
WCHAR
RtlpUpperOfEncodedCharacter(
    _In_ const CPTABLEINFO *Table,
    _In_ WCHAR Character)
{
    USHORT Code = RtlpEncodeCharacter(Table, Character);
    UCHAR Bytes[2];
    ULONG Length = 0;
    ULONG Used;

    if (Code > MAXUCHAR)
        Bytes[Length++] = (UCHAR)(Code >> 8);

    Bytes[Length++] = (UCHAR)Code;
    return RtlpUpcaseUnicodeChar(RtlpDecodeCharacter(Table, Bytes, Length, &Used));
}

static
USHORT
RtlpEncodeUpperCharacter(
    _In_ const CPTABLEINFO *Table,
    _In_ WCHAR Character)
{
    return RtlpEncodeCharacter(Table, RtlpUpperOfEncodedCharacter(Table, Character));
}

/* A conversion to UTF-8 or from it only tells whether everything had room */
static
NTSTATUS
RtlpUtf8Status(
    _In_ NTSTATUS Status)
{
    return (Status == STATUS_BUFFER_TOO_SMALL) ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

static
NTSTATUS
RtlpDecode(
    _In_ const CPTABLEINFO *Table,
    _Out_writes_bytes_to_(DestinationSize, *Written) PWCH Destination,
    _In_ ULONG DestinationSize,
    _Out_opt_ PULONG Written,
    _In_reads_(SourceSize) const UCHAR *Source,
    _In_ ULONG SourceSize)
{
    ULONG Capacity = DestinationSize / sizeof(WCHAR);
    ULONG Count = 0;
    ULONG Used;

    if (Table->CodePage == CODE_PAGE_UTF8)
        return RtlpUtf8Status(RtlUTF8ToUnicodeN(Destination, DestinationSize, Written, (PCCH)Source, SourceSize));

    while (SourceSize != 0 && Count < Capacity)
    {
        Destination[Count++] = RtlpDecodeCharacter(Table, Source, SourceSize, &Used);
        ASSERT(Used <= SourceSize);
        Source += Used;
        SourceSize -= Used;
    }

    if (Written != NULL)
        *Written = Count * sizeof(WCHAR);

    return (SourceSize != 0) ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

static
NTSTATUS
RtlpEncodeUpperUtf8(
    _Out_writes_bytes_to_(DestinationSize, *Written) PCHAR Destination,
    _In_ ULONG DestinationSize,
    _Out_opt_ PULONG Written,
    _In_reads_(Count) PCWCH Source,
    _In_ ULONG Count)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Total = 0;

    while (Count != 0)
    {
        BOOLEAN Pair = Count > 1 &&
                       Source[0] >= 0xd800 && Source[0] <= 0xdbff &&
                       Source[1] >= 0xdc00 && Source[1] <= 0xdfff;
        ULONG Units = Pair ? 2 : 1;
        WCHAR Upper = RtlpUpcaseUnicodeChar(Source[0]);
        ULONG Bytes;

        Status = RtlUnicodeToUTF8N(Destination + Total,
                                   DestinationSize - Total,
                                   &Bytes,
                                   Pair ? Source : &Upper,
                                   Units * sizeof(WCHAR));
        if (Status == STATUS_BUFFER_TOO_SMALL)
            break;

        Total += Bytes;
        ASSERT(Total <= DestinationSize);
        Source += Units;
        Count -= Units;
    }

    if (Written != NULL)
        *Written = Total;

    return RtlpUtf8Status(Status);
}

static
NTSTATUS
RtlpEncode(
    _In_ const CPTABLEINFO *Table,
    _Out_writes_bytes_to_(DestinationSize, *Written) PCHAR Destination,
    _In_ ULONG DestinationSize,
    _Out_opt_ PULONG Written,
    _In_reads_bytes_(SourceSize) PCWCH Source,
    _In_ ULONG SourceSize,
    _In_ BOOLEAN UpperCase)
{
    ULONG Count = SourceSize / sizeof(WCHAR);
    ULONG Total = 0;

    if (Table->CodePage == CODE_PAGE_UTF8)
    {
        if (UpperCase)
            return RtlpEncodeUpperUtf8(Destination, DestinationSize, Written, Source, Count);

        return RtlpUtf8Status(RtlUnicodeToUTF8N(Destination, DestinationSize, Written, Source, SourceSize));
    }

    while (Count != 0 && Total < DestinationSize)
    {
        USHORT Code = UpperCase ? RtlpEncodeUpperCharacter(Table, *Source) : RtlpEncodeCharacter(Table, *Source);

        if (Code > MAXUCHAR)
        {
            if (DestinationSize - Total < 2)
                break;

            Destination[Total++] = (CHAR)(Code >> 8);
        }

        Destination[Total++] = (CHAR)Code;
        Source++;
        Count--;
    }

    if (Written != NULL)
        *Written = Total;

    return (Count != 0) ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlCustomCPToUnicodeN(
    _In_ PCPTABLEINFO CustomCP,
    _Out_writes_bytes_to_(UnicodeSize, *ResultSize) PWCH UnicodeString,
    _In_ ULONG UnicodeSize,
    _Out_opt_ PULONG ResultSize,
    _In_reads_bytes_(CustomSize) PCH CustomString,
    _In_ ULONG CustomSize)
{
    return RtlpDecode(CustomCP, UnicodeString, UnicodeSize, ResultSize, (const UCHAR *)CustomString, CustomSize);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlUnicodeToCustomCPN(
    _In_ PCPTABLEINFO CustomCP,
    _Out_writes_bytes_to_(CustomSize, *ResultSize) PCH CustomString,
    _In_ ULONG CustomSize,
    _Out_opt_ PULONG ResultSize,
    _In_reads_bytes_(UnicodeSize) PWCH UnicodeString,
    _In_ ULONG UnicodeSize)
{
    return RtlpEncode(CustomCP, CustomString, CustomSize, ResultSize, UnicodeString, UnicodeSize, FALSE);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlUpcaseUnicodeToCustomCPN(
    _In_ PCPTABLEINFO CustomCP,
    _Out_writes_bytes_to_(CustomSize, *ResultSize) PCH CustomString,
    _In_ ULONG CustomSize,
    _Out_opt_ PULONG ResultSize,
    _In_reads_bytes_(UnicodeSize) PWCH UnicodeString,
    _In_ ULONG UnicodeSize)
{
    return RtlpEncode(CustomCP, CustomString, CustomSize, ResultSize, UnicodeString, UnicodeSize, TRUE);
}

/*
 * @implemented
 */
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
    (VOID)RtlpDecode(&RtlpAnsiTable,
                     UnicodeString,
                     MaxBytesInUnicodeString,
                     BytesInUnicodeString,
                     (const UCHAR *)MultiByteString,
                     BytesInMultiByteString);
    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlOemToUnicodeN(
    _Out_writes_bytes_to_(MaxBytesInUnicodeString, *BytesInUnicodeString) PWCH UnicodeString,
    _In_ ULONG MaxBytesInUnicodeString,
    _Out_opt_ PULONG BytesInUnicodeString,
    _In_reads_bytes_(BytesInOemString) PCCH OemString,
    _In_ ULONG BytesInOemString)
{
    return RtlpDecode(&RtlpOemTable,
                      UnicodeString,
                      MaxBytesInUnicodeString,
                      BytesInUnicodeString,
                      (const UCHAR *)OemString,
                      BytesInOemString);
}

/*
 * @implemented
 */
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
    (VOID)RtlpEncode(&RtlpAnsiTable,
                     MultiByteString,
                     MaxBytesInMultiByteString,
                     BytesInMultiByteString,
                     UnicodeString,
                     BytesInUnicodeString,
                     FALSE);
    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlUpcaseUnicodeToMultiByteN(
    _Out_writes_bytes_to_(MaxBytesInMultiByteString, *BytesInMultiByteString) PCHAR MultiByteString,
    _In_ ULONG MaxBytesInMultiByteString,
    _Out_opt_ PULONG BytesInMultiByteString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    return RtlpEncode(&RtlpAnsiTable,
                      MultiByteString,
                      MaxBytesInMultiByteString,
                      BytesInMultiByteString,
                      UnicodeString,
                      BytesInUnicodeString,
                      TRUE);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlUnicodeToOemN(
    _Out_writes_bytes_to_(MaxBytesInOemString, *BytesInOemString) PCHAR OemString,
    _In_ ULONG MaxBytesInOemString,
    _Out_opt_ PULONG BytesInOemString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    /* Only the upper case conversion gives bytes of the OEM code page, this one gives those of the ANSI code page */
    return RtlpEncode(&RtlpAnsiTable,
                      OemString,
                      MaxBytesInOemString,
                      BytesInOemString,
                      UnicodeString,
                      BytesInUnicodeString,
                      FALSE);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlUpcaseUnicodeToOemN(
    _Out_writes_bytes_to_(MaxBytesInOemString, *BytesInOemString) PCHAR OemString,
    _In_ ULONG MaxBytesInOemString,
    _Out_opt_ PULONG BytesInOemString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    return RtlpEncode(&RtlpOemTable,
                      OemString,
                      MaxBytesInOemString,
                      BytesInOemString,
                      UnicodeString,
                      BytesInUnicodeString,
                      TRUE);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlMultiByteToUnicodeSize(
    _Out_ PULONG BytesInUnicodeString,
    _In_reads_bytes_(BytesInMultiByteString) const CHAR *MultiByteString,
    _In_ ULONG BytesInMultiByteString)
{
    const UCHAR *Source = (const UCHAR *)MultiByteString;
    ULONG Count = BytesInMultiByteString;
    ULONG Index;

    if (RtlpAnsiTable.CodePage == CODE_PAGE_UTF8)
        return RtlpUtf8Status(RtlUTF8ToUnicodeN(NULL, 0, BytesInUnicodeString, MultiByteString, BytesInMultiByteString));

    if (RtlpAnsiTable.DBCSCodePage)
    {
        for (Index = 0; Index < BytesInMultiByteString; Index++)
        {
            if (RtlpAnsiTable.DBCSOffsets[Source[Index]] != 0 && Index + 1 < BytesInMultiByteString)
            {
                Index++;
                Count--;
            }
        }
    }

    *BytesInUnicodeString = Count * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlUnicodeToMultiByteSize(
    _Out_ PULONG BytesInMultiByteString,
    _In_reads_bytes_(BytesInUnicodeString) PCWCH UnicodeString,
    _In_ ULONG BytesInUnicodeString)
{
    ULONG Characters = BytesInUnicodeString / sizeof(WCHAR);
    ULONG Count = Characters;
    ULONG Index;

    if (RtlpAnsiTable.CodePage == CODE_PAGE_UTF8)
        return RtlpUtf8Status(RtlUnicodeToUTF8N(NULL, 0, BytesInMultiByteString, UnicodeString, BytesInUnicodeString));

    if (RtlpAnsiTable.DBCSCodePage)
    {
        for (Index = 0; Index < Characters; Index++)
        {
            if (RtlpEncodeCharacter(&RtlpAnsiTable, UnicodeString[Index]) > MAXUCHAR)
                Count++;
        }
    }

    *BytesInMultiByteString = Count;
    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlConsoleMultiByteToUnicodeN(
    _Out_writes_bytes_to_(MaxBytesInUnicodeString, *BytesInUnicodeString) PWCH UnicodeString,
    _In_ ULONG MaxBytesInUnicodeString,
    _Out_opt_ PULONG BytesInUnicodeString,
    _In_reads_bytes_(BytesInMultiByteString) const CHAR *MultiByteString,
    _In_ ULONG BytesInMultiByteString,
    _Out_ PULONG pdwSpecialChar)
{
    ULONG Written;
    ULONG Index;

    (VOID)RtlpDecode(&RtlpAnsiTable,
                     UnicodeString,
                     MaxBytesInUnicodeString,
                     &Written,
                     (const UCHAR *)MultiByteString,
                     BytesInMultiByteString);

    *pdwSpecialChar = FALSE;
    for (Index = 0; Index < Written / sizeof(WCHAR); Index++)
    {
        if (UnicodeString[Index] < L' ')
            *pdwSpecialChar = TRUE;
    }

    if (BytesInUnicodeString != NULL)
        *BytesInUnicodeString = Written;

    return STATUS_SUCCESS;
}

/*
 * @implemented
 */
CHAR
NTAPI
RtlUpperChar(
    _In_ CHAR Source)
{
    return (Source >= 'a' && Source <= 'z') ? Source - ('a' - 'A') : Source;
}

/*
 * @implemented
 */
BOOLEAN
NTAPI
RtlIsValidOemCharacter(
    _Inout_ PWCHAR Char)
{
    WCHAR Upper;

    if (RtlpOemTable.CodePage == CODE_PAGE_UTF8)
    {
        *Char = RtlpUpcaseUnicodeChar(*Char);
        return TRUE;
    }

    Upper = RtlpUpperOfEncodedCharacter(&RtlpOemTable, *Char);
    if (RtlpEncodeCharacter(&RtlpOemTable, Upper) == RtlpOemTable.DefaultChar)
        return FALSE;

    *Char = Upper;
    return TRUE;
}
