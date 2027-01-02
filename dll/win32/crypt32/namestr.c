/*
 * PROJECT:     LiberNT crypt32
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Conversion between certificate names and strings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wincrypt.h>
#include <string.h>
#include <wchar.h>
#include "wine/debug.h"
#include "crypt32_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(crypt);

#define TAG_OCTET_STRING     0x04
#define TAG_UTF8_STRING      0x0C
#define TAG_NUMERIC_STRING   0x12
#define TAG_PRINTABLE_STRING 0x13
#define TAG_T61_STRING       0x14
#define TAG_IA5_STRING       0x16
#define TAG_BMP_STRING       0x1E

typedef struct _NAME_WRITER
{
    PWSTR Buffer;
    DWORD Size;
    DWORD Length;
} NAME_WRITER, *PNAME_WRITER;

typedef struct _NAME_TEXT
{
    PWSTR Text;
    DWORD Length;
    BOOL Encoded;
    BOOL Empty;
} NAME_TEXT, *PNAME_TEXT;

static void
WriteChar(PNAME_WRITER Writer, WCHAR Char)
{
    if (Writer->Buffer && Writer->Length < Writer->Size - 1)
        Writer->Buffer[Writer->Length] = Char;
    Writer->Length++;
}

static void
WriteText(PNAME_WRITER Writer, PCWSTR Text)
{
    while (*Text)
        WriteChar(Writer, *Text++);
}

static void
WriteAnsi(PNAME_WRITER Writer, PCSTR Text)
{
    while (*Text)
        WriteChar(Writer, (BYTE)*Text++);
}

static DWORD
FinishText(PNAME_WRITER Writer)
{
    if (!Writer->Buffer)
        return Writer->Length + 1;
    if (Writer->Length > Writer->Size - 1)
        Writer->Length = Writer->Size - 1;
    Writer->Buffer[Writer->Length] = UNICODE_NULL;
    return Writer->Length + 1;
}

static BOOL
GetValueText(const CERT_RDN_ATTR *Attribute, PNAME_TEXT Value)
{
    static const WCHAR Digits[] = L"0123456789ABCDEF";
    const BYTE *Data = Attribute->Value.pbData;
    DWORD Size = Attribute->Value.cbData, Char, i;

    Value->Length = 0;
    Value->Encoded = FALSE;
    Value->Empty = !Size;
    Value->Text = CryptMemAlloc((2 * (SIZE_T)Size + 1) * sizeof(WCHAR));
    if (!Value->Text)
        return FALSE;

    switch (Attribute->dwValueType)
    {
        case CERT_RDN_NUMERIC_STRING:
        case CERT_RDN_PRINTABLE_STRING:
        case CERT_RDN_T61_STRING:
        case CERT_RDN_VIDEOTEX_STRING:
        case CERT_RDN_IA5_STRING:
        case CERT_RDN_GRAPHIC_STRING:
        case CERT_RDN_VISIBLE_STRING:
        case CERT_RDN_GENERAL_STRING:
            for (i = 0; i < Size; i++)
                Value->Text[Value->Length++] = Data[i];
            break;

        case CERT_RDN_BMP_STRING:
        case CERT_RDN_UTF8_STRING:
            Value->Length = Size / sizeof(WCHAR);
            memcpy(Value->Text, Data, Value->Length * sizeof(WCHAR));
            break;

        case CERT_RDN_UNIVERSAL_STRING:
            for (i = 0; i < Size / sizeof(DWORD); i++)
            {
                memcpy(&Char, Data + i * sizeof(DWORD), sizeof(DWORD));
                if (Char > 0x10FFFF)
                    Char = 0xFFFD;
                if (Char >= 0x10000)
                {
                    Value->Text[Value->Length++] = (WCHAR)(0xD800 + ((Char - 0x10000) >> 10));
                    Char = 0xDC00 + ((Char - 0x10000) & 0x3FF);
                }
                Value->Text[Value->Length++] = (WCHAR)Char;
            }
            break;

        default:
            for (i = 0; i < Size; i++)
            {
                Value->Text[Value->Length++] = Digits[Data[i] >> 4];
                Value->Text[Value->Length++] = Digits[Data[i] & 0xF];
            }
            Value->Encoded = TRUE;
            break;
    }

    if (!Value->Encoded)
    {
        while (Value->Length && !Value->Text[Value->Length - 1])
            Value->Length--;
    }
    return TRUE;
}

static BOOL
IsSpace(WCHAR Char)
{
    return Char == ' ' || (Char >= '\t' && Char <= '\r');
}

static void
WriteValue(PNAME_WRITER Writer, const NAME_TEXT *Value, DWORD Type)
{
    BOOL Quote;
    DWORD i;

    if (Value->Encoded)
        WriteChar(Writer, '#');

    Quote = FALSE;
    if (!Value->Encoded && !(Type & CERT_NAME_STR_NO_QUOTING_FLAG))
    {
        Quote = Value->Empty || (Value->Length && (IsSpace(Value->Text[0]) || IsSpace(Value->Text[Value->Length - 1])));
        for (i = 0; i < Value->Length && !Quote; i++)
            Quote = Value->Text[i] && wcschr(L"+,\"=<>;#\n", Value->Text[i]) != NULL;
    }

    if (Quote)
        WriteChar(Writer, '"');
    for (i = 0; i < Value->Length; i++)
    {
        if (Quote && Value->Text[i] == '"')
            WriteChar(Writer, '"');
        WriteChar(Writer, Value->Text[i]);
    }
    if (Quote)
        WriteChar(Writer, '"');
}

static void
WriteXmlValue(PNAME_WRITER Writer, const NAME_TEXT *Value)
{
    WCHAR Number[16];
    DWORD i;

    for (i = 0; i < Value->Length; i++)
    {
        WCHAR Char = Value->Text[i];

        if (Char == '&')
            WriteText(Writer, L"&amp;");
        else if (Char == '<')
            WriteText(Writer, L"&lt;");
        else if (Char == '>')
            WriteText(Writer, L"&gt;");
        else if (Char == '"')
            WriteText(Writer, L"&quot;");
        else if (Char == '\'')
            WriteText(Writer, L"&apos;");
        else if (Char < ' ' || (Char >= 0xD800 && Char <= 0xDFFF))
        {
            swprintf(Number, ARRAY_SIZE(Number), L"&#x%X;", Char);
            WriteText(Writer, Number);
        }
        else
            WriteChar(Writer, Char);
    }
}

static PCWSTR
GetAttributeName(PCSTR ObjectId)
{
    PCCRYPT_OID_INFO Info = CryptFindOIDInfo(CRYPT_OID_INFO_OID_KEY, (void *)ObjectId, CRYPT_RDN_ATTR_OID_GROUP_ID);

    return Info ? Info->pwszName : NULL;
}

static void
WriteXmlAttribute(PNAME_WRITER Writer, const CERT_RDN_ATTR *Attribute, const NAME_TEXT *Value, BOOL Additional)
{
    PCWSTR Name = strcmp(Attribute->pszObjId, szOID_X21_ADDRESS) ? GetAttributeName(Attribute->pszObjId) : NULL;

    WriteChar(Writer, '<');
    WriteText(Writer, Name ? Name : L"RDN");
    if (Additional)
        WriteText(Writer, L" rDNAttribute=\"true\"");
    if (!Name)
    {
        WriteText(Writer, L" oid=\"");
        WriteAnsi(Writer, Attribute->pszObjId);
        WriteText(Writer, Value->Encoded ? L"\" type=\"encoded\"" : L"\" type=\"string\"");
    }
    WriteChar(Writer, '>');
    WriteXmlValue(Writer, Value);
    WriteText(Writer, L"</");
    WriteText(Writer, Name ? Name : L"RDN");
    WriteChar(Writer, '>');
}

static void
WriteAttribute(PNAME_WRITER Writer, const CERT_RDN_ATTR *Attribute, const NAME_TEXT *Value, DWORD Type)
{
    if (LOWORD(Type) == CERT_X500_NAME_STR)
    {
        PCWSTR Name = GetAttributeName(Attribute->pszObjId);

        if (Name)
            WriteText(Writer, Name);
        else
        {
            WriteText(Writer, L"OID.");
            WriteAnsi(Writer, Attribute->pszObjId);
        }
        WriteChar(Writer, '=');
    }
    else if (LOWORD(Type) == CERT_OID_NAME_STR)
    {
        WriteAnsi(Writer, Attribute->pszObjId);
        WriteChar(Writer, '=');
    }
    WriteValue(Writer, Value, Type);
}

static void
WriteName(PNAME_WRITER Writer, DWORD Encoding, DWORD Indent, const CERT_NAME_BLOB *Blob, DWORD Type,
          PCWSTR NameSeparator, PCWSTR AttributeSeparator)
{
    const BOOL Xml = LOWORD(Type) == CERT_XML_NAME_STR;
    CERT_NAME_INFO *Name;
    DWORD Size = 0, i, j, k;
    NAME_TEXT Value;

    if (!CryptDecodeObjectEx(Encoding, X509_NAME, Blob->pbData, Blob->cbData, CRYPT_DECODE_ALLOC_FLAG, NULL, &Name, &Size))
        return;

    for (i = 0; i < Name->cRDN; i++)
    {
        const CERT_RDN *Rdn = &Name->rgRDN[(Type & CERT_NAME_STR_REVERSE_FLAG) ? Name->cRDN - 1 - i : i];

        if (i && !Xml)
            WriteText(Writer, NameSeparator);
        for (j = 0; j < Rdn->cRDNAttr; j++)
        {
            if (!GetValueText(&Rdn->rgRDNAttr[j], &Value))
                break;
            if (Xml)
                WriteXmlAttribute(Writer, &Rdn->rgRDNAttr[j], &Value, j != 0);
            else
            {
                if (j)
                    WriteText(Writer, AttributeSeparator);
                if (Type & CERT_NAME_STR_CRLF_FLAG)
                {
                    for (k = 0; k < Indent; k++)
                        WriteText(Writer, L"     ");
                }
                WriteAttribute(Writer, &Rdn->rgRDNAttr[j], &Value, Type);
            }
            CryptMemFree(Value.Text);
        }
    }
    LocalFree(Name);
}

DWORD
cert_name_to_str_with_indent(DWORD Encoding, DWORD Indent, const CERT_NAME_BLOB *Name, DWORD Type, LPWSTR Buffer, DWORD Size)
{
    NAME_WRITER Writer = { Size ? Buffer : NULL, Size, 0 };
    PCWSTR Separator = L", ";

    if (Type & CERT_NAME_STR_SEMICOLON_FLAG)
        Separator = L"; ";
    else if (Type & CERT_NAME_STR_COMMA_FLAG)
        Separator = L", ";
    else if (Type & CERT_NAME_STR_CRLF_FLAG)
        Separator = L"\r\n";

    WriteName(&Writer, Encoding, Indent, Name, Type, Separator, (Type & CERT_NAME_STR_NO_PLUS_FLAG) ? L" " : L" + ");
    return FinishText(&Writer);
}

BOOL WINAPI
CRYPT_FormatName(DWORD Encoding, DWORD FormatType, DWORD Flags, void *FormatStruct, LPCSTR StructType,
                 const BYTE *Encoded, DWORD EncodedSize, void *Format, DWORD *FormatSize)
{
    const BOOL MultiLine = (Flags & CRYPT_FORMAT_STR_MULTI_LINE) != 0;
    CERT_NAME_BLOB Name = { EncodedSize, (BYTE *)Encoded };
    NAME_WRITER Writer = { NULL, 0, 0 };
    DWORD Size;
    BOOL Written;

    if (!EncodedSize)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    for (;;)
    {
        WriteName(&Writer, Encoding, 0, &Name, CERT_X500_NAME_STR, MultiLine ? L"\r\n" : L", ", MultiLine ? L" \r\n" : L" + ");
        Written = Writer.Length != 0;
        if (Written && MultiLine)
            WriteText(&Writer, L"\r\n");
        Size = FinishText(&Writer) * sizeof(WCHAR);
        if (Writer.Buffer)
            return TRUE;
        if (!Format)
        {
            *FormatSize = Size;
            return TRUE;
        }
        if (*FormatSize < Size)
        {
            *FormatSize = Size;
            SetLastError(ERROR_MORE_DATA);
            return FALSE;
        }
        *FormatSize = Size;
        Writer.Buffer = Format;
        Writer.Size = Size / sizeof(WCHAR);
        Writer.Length = 0;
    }
}

typedef struct _NAME_VALUE
{
    PCWSTR Start;
    PCWSTR End;
    BOOL Quoted;
} NAME_VALUE, *PNAME_VALUE;

typedef struct _NAME_PARSER
{
    PCWSTR Position;
    PCWSTR Error;
    DWORD Type;
    PCWSTR Separators;
    CERT_NAME_INFO Name;
} NAME_PARSER, *PNAME_PARSER;

static BOOL
Fail(PNAME_PARSER Parser, PCWSTR Position, DWORD Error)
{
    Parser->Error = Position;
    SetLastError(Error);
    return FALSE;
}

static BOOL
IsSeparator(const NAME_PARSER *Parser, WCHAR Char)
{
    return Char && wcschr(Parser->Separators, Char) != NULL;
}

static void
SkipSpaces(PNAME_PARSER Parser, BOOL StopAtSeparator)
{
    while (IsSpace(*Parser->Position) && !(StopAtSeparator && IsSeparator(Parser, *Parser->Position)))
        Parser->Position++;
}

static PSTR
GetObjectId(PCWSTR Key, DWORD Length)
{
    PSTR ObjectId;
    DWORD i;

    if (Length > 4 && !_wcsnicmp(Key, L"OID.", 4))
    {
        Key += 4;
        Length -= 4;
    }
    for (i = 0; i < Length; i++)
    {
        if (!(Key[i] >= '0' && Key[i] <= '9') && !(Key[i] == '.' && !(i + 1 < Length && Key[i + 1] == '.')))
            return NULL;
    }
    if (!Length || !(ObjectId = CryptMemAlloc(Length + 1)))
        return NULL;
    for (i = 0; i < Length; i++)
        ObjectId[i] = (CHAR)Key[i];
    ObjectId[Length] = ANSI_NULL;
    return ObjectId;
}

static BOOL
ParseKey(PNAME_PARSER Parser, PSTR *ObjectId)
{
    PCWSTR Start = Parser->Position, End;
    PCCRYPT_OID_INFO Info;
    DWORD Length;
    PWSTR Name;

    End = wcschr(Start, '=');
    if (!End)
        return Fail(Parser, Start, CRYPT_E_INVALID_X500_STRING);
    Parser->Position = End + 1;
    while (End > Start && IsSpace(End[-1]))
        End--;

    Length = (DWORD)(End - Start);
    Name = CryptMemAlloc((Length + 1) * sizeof(WCHAR));
    if (!Name)
        return Fail(Parser, NULL, ERROR_OUTOFMEMORY);
    memcpy(Name, Start, Length * sizeof(WCHAR));
    Name[Length] = UNICODE_NULL;
    Info = Length ? CryptFindOIDInfo(CRYPT_OID_INFO_NAME_KEY, Name, CRYPT_RDN_ATTR_OID_GROUP_ID) : NULL;
    if (Info)
    {
        *ObjectId = CryptMemAlloc(strlen(Info->pszOID) + 1);
        if (*ObjectId)
            strcpy(*ObjectId, Info->pszOID);
    }
    else
        *ObjectId = GetObjectId(Name, Length);
    CryptMemFree(Name);
    return *ObjectId || Fail(Parser, Start, CRYPT_E_INVALID_X500_STRING);
}

static BOOL
SetValue(CERT_RDN_ATTR *Attribute, BYTE Tag, const BYTE *Data, DWORD Size)
{
    DWORD LengthSize;
    BYTE *Encoded;

    CRYPT_EncodeLen(Size, NULL, &LengthSize);
    Encoded = CryptMemAlloc(1 + (SIZE_T)LengthSize + Size);
    if (!Encoded)
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    Encoded[0] = Tag;
    CRYPT_EncodeLen(Size, Encoded + 1, &LengthSize);
    memcpy(Encoded + 1 + LengthSize, Data, Size);
    Attribute->dwValueType = CERT_RDN_ENCODED_BLOB;
    Attribute->Value.pbData = Encoded;
    Attribute->Value.cbData = 1 + LengthSize + Size;
    return TRUE;
}

static BOOL
ParseHex(PNAME_PARSER Parser, PCWSTR Start, PCWSTR End, CERT_RDN_ATTR *Attribute)
{
    DWORD Count = 0, Digit;
    PCWSTR Current;
    BYTE *Data;
    BOOL Result;

    Data = CryptMemAlloc(End - Start);
    if (!Data)
        return Fail(Parser, NULL, ERROR_OUTOFMEMORY);
    for (Current = Start + 1; Current < End; Current++)
    {
        if (IsSpace(*Current))
            continue;
        if (*Current >= '0' && *Current <= '9')
            Digit = *Current - '0';
        else if ((*Current | 0x20) >= 'a' && (*Current | 0x20) <= 'f')
            Digit = (*Current | 0x20) - 'a' + 10;
        else
            break;
        if (Count % 2)
            Data[Count / 2] |= Digit;
        else
            Data[Count / 2] = (BYTE)(Digit << 4);
        Count++;
    }
    if (Current < End || !Count)
        Result = Fail(Parser, Start, CRYPT_E_INVALID_X500_STRING);
    else
        Result = SetValue(Attribute, TAG_OCTET_STRING, Data, (Count + 1) / 2);
    CryptMemFree(Data);
    return Result;
}

static DWORD
FindInvalid(DWORD Type, const WCHAR *Text, DWORD Length)
{
    DWORD i;

    for (i = 0; i < Length; i++)
    {
        WCHAR Char = Text[i];
        BOOL Valid = TRUE;

        switch (Type)
        {
            case CERT_RDN_NUMERIC_STRING:
                Valid = (Char >= '0' && Char <= '9') || Char == ' ';
                break;
            case CERT_RDN_PRINTABLE_STRING:
                Valid = (Char >= '0' && Char <= '9') || (Char >= 'A' && Char <= 'Z') || (Char >= 'a' && Char <= 'z') ||
                        (Char && wcschr(L" '()+,-./:=?", Char) != NULL);
                break;
            case CERT_RDN_IA5_STRING:
                Valid = Char < 0x80;
                break;
            case CERT_RDN_T61_STRING:
                Valid = Char < 0x100;
                break;
        }
        if (!Valid)
            break;
    }
    return i;
}

/* Encodes each label on its own, because IdnToAscii refuses empty ones */
static BOOL
EncodeMailAddress(const WCHAR *Text, DWORD Length, CERT_RDN_ATTR *Attribute)
{
    WCHAR Label[64];
    DWORD Start, End, Size = 0, i;
    BOOL Domain = FALSE, Result;
    int Count;
    BYTE *Data;

    Data = CryptMemAlloc((SIZE_T)Length * ARRAY_SIZE(Label) + 1);
    if (!Data)
        return FALSE;
    for (Start = 0; Start <= Length; Start = End + 1)
    {
        for (End = Start; End < Length && Text[End] != '.' && (Domain || Text[End] != '@'); End++);
        if (End > Start && FindInvalid(CERT_RDN_IA5_STRING, Text + Start, End - Start) < End - Start)
        {
            Count = IdnToAscii(0, Text + Start, End - Start, Label, ARRAY_SIZE(Label));
            if (Count <= 0)
            {
                CryptMemFree(Data);
                return FALSE;
            }
            for (i = 0; i < (DWORD)Count; i++)
                Data[Size++] = (BYTE)Label[i];
        }
        else
        {
            for (i = Start; i < End; i++)
                Data[Size++] = (BYTE)Text[i];
        }
        if (End < Length)
        {
            Data[Size++] = (BYTE)Text[End];
            if (Text[End] == '@')
                Domain = TRUE;
        }
    }
    Result = SetValue(Attribute, TAG_IA5_STRING, Data, Size);
    CryptMemFree(Data);
    return Result;
}

static BOOL
EncodeText(DWORD Type, const WCHAR *Text, DWORD Length, CERT_RDN_ATTR *Attribute)
{
    DWORD Size, i;
    BYTE *Data;
    BYTE Tag;
    BOOL Result;

    Data = CryptMemAlloc(3 * (SIZE_T)Length + 1);
    if (!Data)
    {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    Size = Length;
    switch (Type)
    {
        case CERT_RDN_BMP_STRING:
            Tag = TAG_BMP_STRING;
            for (i = 0; i < Length; i++)
            {
                Data[2 * i] = HIBYTE(Text[i]);
                Data[2 * i + 1] = LOBYTE(Text[i]);
            }
            Size = 2 * Length;
            break;
        case CERT_RDN_UTF8_STRING:
            Tag = TAG_UTF8_STRING;
            Size = Length ? WideCharToMultiByte(CP_UTF8, 0, Text, Length, (PSTR)Data, 3 * Length, NULL, NULL) : 0;
            break;
        default:
            Tag = Type == CERT_RDN_NUMERIC_STRING ? TAG_NUMERIC_STRING :
                  Type == CERT_RDN_PRINTABLE_STRING ? TAG_PRINTABLE_STRING :
                  Type == CERT_RDN_IA5_STRING ? TAG_IA5_STRING : TAG_T61_STRING;
            for (i = 0; i < Length; i++)
                Data[i] = (BYTE)Text[i];
            break;
    }
    Result = SetValue(Attribute, Tag, Data, Size);
    CryptMemFree(Data);
    return Result;
}

static BOOL
EncodeValue(PNAME_PARSER Parser, const WCHAR *Text, DWORD Length, CERT_RDN_ATTR *Attribute, DWORD *Invalid)
{
    PCCRYPT_OID_INFO Info = CryptFindOIDInfo(CRYPT_OID_INFO_OID_KEY, Attribute->pszObjId, CRYPT_RDN_ATTR_OID_GROUP_ID);
    DWORD Directory[4] = { 0 }, Count = 0, Error = CRYPT_E_INVALID_X500_STRING;
    const DWORD *Types = Directory;

    if (Info && Info->ExtraInfo.cbData)
        Types = (const DWORD *)Info->ExtraInfo.pbData;
    else if (Parser->Type & CERT_NAME_STR_FORCE_UTF8_DIR_STR_FLAG)
        Directory[0] = CERT_RDN_UTF8_STRING;
    else
    {
        Directory[Count++] = CERT_RDN_PRINTABLE_STRING;
        if (Parser->Type & CERT_NAME_STR_ENABLE_T61_UNICODE_FLAG)
            Directory[Count++] = CERT_RDN_T61_STRING;
        Directory[Count] = (Parser->Type & CERT_NAME_STR_ENABLE_UTF8_UNICODE_FLAG) ? CERT_RDN_UTF8_STRING : CERT_RDN_BMP_STRING;
    }

    for (; *Types; Types++)
    {
        *Invalid = FindInvalid(*Types, Text, Length);
        if (*Invalid == Length)
            return EncodeText(*Types, Text, Length, Attribute);
        if (*Types == CERT_RDN_IA5_STRING && (Parser->Type & CERT_NAME_STR_ENABLE_PUNYCODE_FLAG) &&
            !strcmp(Attribute->pszObjId, szOID_RSA_emailAddr) && EncodeMailAddress(Text, Length, Attribute))
        {
            return TRUE;
        }
        Error = *Types == CERT_RDN_NUMERIC_STRING ? CRYPT_E_INVALID_NUMERIC_STRING :
                *Types == CERT_RDN_IA5_STRING ? CRYPT_E_INVALID_IA5_STRING : CRYPT_E_INVALID_PRINTABLE_STRING;
    }
    SetLastError(Error);
    return FALSE;
}

static BOOL
ParseValue(PNAME_PARSER Parser, CERT_RDN_ATTR *Attribute)
{
    const BOOL Quoting = !(Parser->Type & CERT_NAME_STR_NO_QUOTING_FLAG);
    PNAME_VALUE Value;
    PCWSTR Start, End;
    BOOL Quoted;

    SkipSpaces(Parser, TRUE);
    Start = Parser->Position;
    Quoted = Quoting && *Start == '"';
    if (Quoted)
    {
        for (End = Start + 1; *End && (*End != '"' || End[1] == '"'); End++)
        {
            if (*End == '"')
                End++;
        }
        if (!*End)
            return Fail(Parser, Start, CRYPT_E_INVALID_X500_STRING);
        Parser->Position = End + 1;
        SkipSpaces(Parser, TRUE);
        if (*Parser->Position && !IsSeparator(Parser, *Parser->Position))
            return Fail(Parser, Parser->Position, CRYPT_E_INVALID_X500_STRING);
        Start++;
    }
    else
    {
        for (End = Start; *End && !IsSeparator(Parser, *End); End++)
        {
            if (Quoting && *End == '"')
                return Fail(Parser, End, CRYPT_E_INVALID_X500_STRING);
        }
        Parser->Position = End;
        while (End > Start && IsSpace(End[-1]))
            End--;
        if (*Start == '#')
            return ParseHex(Parser, Start, End, Attribute);
    }

    Value = CryptMemAlloc(sizeof(*Value));
    if (!Value)
        return Fail(Parser, NULL, ERROR_OUTOFMEMORY);
    Value->Start = Start;
    Value->End = End;
    Value->Quoted = Quoted;
    Attribute->dwValueType = CERT_RDN_ANY_TYPE;
    Attribute->Value.pbData = (BYTE *)Value;
    return TRUE;
}

static BOOL
EncodeAttribute(PNAME_PARSER Parser, CERT_RDN_ATTR *Attribute)
{
    PNAME_VALUE Value = (PNAME_VALUE)Attribute->Value.pbData;
    DWORD Length = 0, Bad = 0, i;
    PCWSTR Current;
    PWSTR Text;
    BOOL Result;

    if (Attribute->dwValueType != CERT_RDN_ANY_TYPE)
        return TRUE;
    Text = CryptMemAlloc((Value->End - Value->Start + 1) * sizeof(WCHAR));
    if (!Text)
        return Fail(Parser, NULL, ERROR_OUTOFMEMORY);
    for (Current = Value->Start; Current < Value->End; Current++)
    {
        Text[Length++] = *Current;
        if (Value->Quoted && *Current == '"')
            Current++;
    }
    Result = EncodeValue(Parser, Text, Length, Attribute, &Bad);
    if (Result)
        CryptMemFree(Value);
    else if (GetLastError() != ERROR_OUTOFMEMORY)
    {
        for (Current = Value->Start, i = 0; i < Bad; i++)
            Current += (Value->Quoted && *Current == '"') ? 2 : 1;
        Parser->Error = Current;
    }
    CryptMemFree(Text);
    return Result;
}

static BOOL
EncodeName(PNAME_PARSER Parser)
{
    DWORD i, j;

    for (i = 0; i < Parser->Name.cRDN; i++)
    {
        for (j = 0; j < Parser->Name.rgRDN[i].cRDNAttr; j++)
        {
            if (!EncodeAttribute(Parser, &Parser->Name.rgRDN[i].rgRDNAttr[j]))
                return FALSE;
        }
    }
    return TRUE;
}

static PVOID
AddItem(PVOID Items, DWORD Count, SIZE_T Size)
{
    PVOID Grown = Items ? CryptMemRealloc(Items, (Count + 1) * Size) : CryptMemAlloc(Size);

    if (Grown)
        memset((BYTE *)Grown + Count * Size, 0, Size);
    else
        SetLastError(ERROR_OUTOFMEMORY);
    return Grown;
}

static BOOL
ParseName(PNAME_PARSER Parser)
{
    BOOL Join = FALSE;

    for (;;)
    {
        CERT_RDN_ATTR *Attributes;
        CERT_RDN *Rdn;

        PCWSTR Start = Parser->Position;

        SkipSpaces(Parser, FALSE);
        if (!*Parser->Position)
        {
            if (Parser->Name.cRDN)
                return TRUE;
            return Fail(Parser, Start, CRYPT_E_INVALID_X500_STRING);
        }
        if (!Join)
        {
            Rdn = AddItem(Parser->Name.rgRDN, Parser->Name.cRDN, sizeof(*Rdn));
            if (!Rdn)
                return FALSE;
            Parser->Name.rgRDN = Rdn;
            Parser->Name.cRDN++;
        }
        Rdn = &Parser->Name.rgRDN[Parser->Name.cRDN - 1];
        Attributes = AddItem(Rdn->rgRDNAttr, Rdn->cRDNAttr, sizeof(*Attributes));
        if (!Attributes)
            return FALSE;
        Rdn->rgRDNAttr = Attributes;
        Attributes += Rdn->cRDNAttr++;
        if (!ParseKey(Parser, &Attributes->pszObjId) || !ParseValue(Parser, Attributes))
            return FALSE;
        if (!*Parser->Position)
            return TRUE;
        Join = *Parser->Position++ == '+';
    }
}

BOOL WINAPI
CertStrToNameW(DWORD Encoding, LPCWSTR Text, DWORD Type, void *Reserved, BYTE *Encoded, DWORD *EncodedSize, LPCWSTR *Error)
{
    NAME_PARSER Parser = { Text, NULL, Type, NULL, { 0, NULL } };
    WCHAR Separators[8];
    BOOL Result = TRUE;
    DWORD i, j;

    TRACE("(%08lx, %s, %08lx, %p, %p, %p, %p)\n", Encoding, debugstr_w(Text), Type, Reserved, Encoded, EncodedSize, Error);

    if (Error)
        *Error = NULL;
    if (LOWORD(Type) && LOWORD(Type) != CERT_OID_NAME_STR && LOWORD(Type) != CERT_X500_NAME_STR)
    {
        SetLastError(E_INVALIDARG);
        return FALSE;
    }

    if (Type & CERT_NAME_STR_SEMICOLON_FLAG)
        wcscpy(Separators, L";");
    else if (Type & CERT_NAME_STR_COMMA_FLAG)
        wcscpy(Separators, L",");
    else if (Type & CERT_NAME_STR_CRLF_FLAG)
        wcscpy(Separators, L"\r\n");
    else
        wcscpy(Separators, L",;");
    if (!(Type & CERT_NAME_STR_NO_PLUS_FLAG))
        wcscat(Separators, L"+");
    Parser.Separators = Separators;

    if (Text && *Text)
        Result = ParseName(&Parser);
    if (Result)
    {
        Result = EncodeName(&Parser);
        if (Result && (Type & CERT_NAME_STR_REVERSE_FLAG))
        {
            for (i = 0; i < Parser.Name.cRDN / 2; i++)
            {
                CERT_RDN Rdn = Parser.Name.rgRDN[i];

                Parser.Name.rgRDN[i] = Parser.Name.rgRDN[Parser.Name.cRDN - 1 - i];
                Parser.Name.rgRDN[Parser.Name.cRDN - 1 - i] = Rdn;
            }
        }
        if (Result)
            Result = CryptEncodeObjectEx(Encoding, X509_NAME, &Parser.Name, 0, NULL, Encoded, EncodedSize);
        if (!Result && GetLastError() != ERROR_MORE_DATA)
            *EncodedSize = 0;
    }
    if (!Result && Error)
        *Error = Parser.Error;

    for (i = 0; i < Parser.Name.cRDN; i++)
    {
        for (j = 0; j < Parser.Name.rgRDN[i].cRDNAttr; j++)
        {
            CryptMemFree(Parser.Name.rgRDN[i].rgRDNAttr[j].pszObjId);
            CryptMemFree(Parser.Name.rgRDN[i].rgRDNAttr[j].Value.pbData);
        }
        CryptMemFree(Parser.Name.rgRDN[i].rgRDNAttr);
    }
    CryptMemFree(Parser.Name.rgRDN);
    return Result;
}
