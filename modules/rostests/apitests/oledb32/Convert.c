/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for IDataConvert and IDCInfo
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"
#include <float.h>
#include <math.h>

#define EMPTY       DBTYPE_EMPTY
#define NUL         DBTYPE_NULL
#define I1          DBTYPE_I1
#define I2          DBTYPE_I2
#define I4          DBTYPE_I4
#define I8          DBTYPE_I8
#define UI1         DBTYPE_UI1
#define UI2         DBTYPE_UI2
#define UI4         DBTYPE_UI4
#define UI8         DBTYPE_UI8
#define R4          DBTYPE_R4
#define R8          DBTYPE_R8
#define CY_         DBTYPE_CY
#define DATE_       DBTYPE_DATE
#define BSTR_       DBTYPE_BSTR
#define BOOL_       DBTYPE_BOOL
#define VAR         DBTYPE_VARIANT
#define DEC         DBTYPE_DECIMAL
#define GUID_       DBTYPE_GUID
#define BYTES       DBTYPE_BYTES
#define STR         DBTYPE_STR
#define WSTR        DBTYPE_WSTR
#define NUM         DBTYPE_NUMERIC
#define VNUM        DBTYPE_VARNUMERIC
#define DAY         DBTYPE_DBDATE
#define TIME_       DBTYPE_DBTIME
#define STAMP       DBTYPE_DBTIMESTAMP
#define FTIME       DBTYPE_FILETIME

#define OK          DBSTATUS_S_OK
#define ISNUL       DBSTATUS_S_ISNULL
#define TRUNC       DBSTATUS_S_TRUNCATED
#define BADVALUE    DBSTATUS_E_CANTCONVERTVALUE
#define SIGN        DBSTATUS_E_SIGNMISMATCH
#define OVERFLOWS   DBSTATUS_E_DATAOVERFLOW
#define ACCESSOR    DBSTATUS_E_BADACCESSOR

#define E_ERRORS    DB_E_ERRORSOCCURRED
#define E_OVERFLOWS DB_E_DATAOVERFLOW
#define E_TYPE      DB_E_UNSUPPORTEDCONVERSION
#define E_MISMATCH  DISP_E_TYPEMISMATCH

static const GUID ClsidConvert = { 0xc8b522d1, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const GUID IidPropertyBag = { 0x55272a00, 0x42cb, 0x11ce, { 0x81, 0x35, 0x00, 0xaa, 0x00, 0x4b, 0xb8, 0x51 } };

static IDataConvert *Convert;

static const struct
{
    DBTYPE From;
    const char *Source;
    DBTYPE To;
    HRESULT Status;
    DBSTATUS Column;
    const char *Expected;
} Conversions[] =
{
    { EMPTY, "", I4, S_OK, OK, "0" },
    { EMPTY, "", WSTR, S_OK, OK, "" },
    { EMPTY, "", STAMP, S_OK, OK, "1899-12-30 0:0:0.0" },
    { EMPTY, "", FTIME, E_TYPE, ACCESSOR, NULL },
    { I4, "5", EMPTY, S_OK, OK, "" },
    { I4, "5", NUL, S_OK, OK, "" },

    { UI1, "200", I1, E_ERRORS, OVERFLOWS, NULL },
    { UI4, "4294967295", I4, E_ERRORS, OVERFLOWS, NULL },
    { UI8, "18446744073709551615", I8, E_ERRORS, OVERFLOWS, NULL },
    { I4, "-1", UI4, E_ERRORS, SIGN, NULL },
    { I2, "300", UI1, E_OVERFLOWS, OVERFLOWS, NULL },
    { I2, "-5", I8, S_OK, OK, "-5" },
    { I8, "-9223372036854775808", I8, S_OK, OK, "-9223372036854775808" },
    { I8, "5000000000", I4, E_ERRORS, OVERFLOWS, NULL },
    { UI8, "18446744073709551615", WSTR, S_OK, OK, "18446744073709551615" },
    { I4, "-12345", NUM, S_OK, OK, "38 0 - 3039" },
    { I4, "-12345", VNUM, S_OK, OK, "5 0 - 3039" },
    { I4, "-12345", DEC, S_OK, OK, "0 - 3039" },
    { I4, "-12345", CY_, S_OK, OK, "-123450000" },
    { I4, "258", BYTES, S_OK, OK, "02010000" },
    { I4, "2", STAMP, S_OK, OK, "1900-1-1 0:0:0.0" },
    { I4, "2958466", DATE_, E_ERRORS, OVERFLOWS, NULL },
    { I4, "7", STR, S_OK, OK, "7" },
    { BOOL_, "-1", WSTR, S_OK, OK, "True" },
    { BOOL_, "0", BSTR_, S_OK, OK, "False" },
    { BOOL_, "-1", I4, S_OK, OK, "-1" },

    { R8, "0.5", UI8, S_OK, OK, "1" },
    { R8, "2.5", UI8, S_OK, OK, "3" },
    { R8, "-2.5", I8, S_OK, OK, "-3" },
    { R8, "2.5", I4, S_OK, OK, "2" },
    { R8, "0.1", WSTR, S_OK, OK, "0.10000000000000001" },
    { R8, "1234.5", STR, S_OK, OK, "1234.5" },
    { R8, "1e100", WSTR, S_OK, OK, "1E+100" },
    { R4, "0.1", WSTR, S_OK, OK, "0.1" },
    { R8, "1e30", I4, E_OVERFLOWS, OVERFLOWS, NULL },
    { R8, "nan", I4, E_OVERFLOWS, OVERFLOWS, NULL },
    { R8, "nan", I8, E_OVERFLOWS, OVERFLOWS, NULL },
    { R8, "nan", NUM, E_OVERFLOWS, OVERFLOWS, NULL },
    { R8, "1e10", DATE_, E_ERRORS, OVERFLOWS, NULL },
    { R8, "1.5", NUM, S_OK, OK, "38 1 + f" },
    { R8, "1.5", VNUM, S_OK, OK, "2 1 + f" },
    { R8, "123456789.123", DEC, S_OK, OK, "3 + 1cbe991a83" },
    { CY_, "123456789", WSTR, S_OK, OK, "12345.6789" },
    { CY_, "123456789", NUM, S_OK, OK, "38 4 + 75bcd15" },
    { CY_, "25000", I8, S_OK, OK, "3" },

    { WSTR, "12", I4, S_OK, OK, "12" },
    { WSTR, " 12 ", I8, S_OK, OK, "12" },
    { WSTR, "", I8, S_OK, OK, "0" },
    { WSTR, "2.5", I8, S_OK, OK, "3" },
    { WSTR, "9223372036854775807", I8, S_OK, OK, "9223372036854775807" },
    { WSTR, "9223372036854775808", I8, E_ERRORS, OVERFLOWS, NULL },
    { WSTR, "18446744073709551615", UI8, S_OK, OK, "18446744073709551615" },
    { WSTR, "-1", UI8, E_ERRORS, SIGN, NULL },
    { WSTR, "1,234", I8, E_ERRORS, BADVALUE, NULL },
    { WSTR, "1,234", I4, S_OK, OK, "1234" },
    { WSTR, "abc", I4, E_MISMATCH, BADVALUE, NULL },
    { WSTR, "abc", I8, E_ERRORS, BADVALUE, NULL },
    { WSTR, "99999", I2, E_OVERFLOWS, OVERFLOWS, NULL },
    { STR, "1.25", R8, S_OK, OK, "1.25" },
    { STR, "-123.45", NUM, S_OK, OK, "38 2 - 3039" },
    { WSTR, "123456789012345678901234567890.12345678", NUM, S_OK, OK,
      "38 8 + 949b0f6f0023313c4499050de38f34e" },
    { WSTR, "0.000000000000000000000000000000000000001", VNUM, S_OK, OK, "39 39 + 1" },
    { BSTR_, "-0.5", DEC, S_OK, OK, "1 - 5" },
    { WSTR, "True", BOOL_, S_OK, OK, "-1" },
    { WSTR, "0a1B", BYTES, S_OK, OK, "0a1b" },
    { WSTR, "0a1", BYTES, S_OK, TRUNC, "0a" },
    { WSTR, "0g", BYTES, E_ERRORS, BADVALUE, NULL },
    { WSTR, "{C8B522D1-5CF3-11CE-ADE5-00AA0044773D}", GUID_, S_OK, OK, "{C8B522D1-5CF3-11CE-ADE5-00AA0044773D}" },
    { WSTR, "C8B522D1", GUID_, CO_E_CLASSSTRING, BADVALUE, NULL },
    { WSTR, "2024-03-15 13:45:30", STAMP, S_OK, OK, "2024-3-15 13:45:30.0" },
    { WSTR, "2024-03-15 13:45:30.5", STAMP, S_OK, OK, "2024-3-15 13:45:30.500000000" },
    { WSTR, "2024-03-15 13:45:30.123456789", STAMP, S_OK, OK, "2024-3-15 13:45:30.123456789" },
    { BSTR_, "2024-03-15 13:45:30.5", DAY, S_OK, OK, "2024-3-15" },
    { WSTR, "2024-03-15", DAY, S_OK, OK, "2024-3-15" },
    { WSTR, "13:45:30", TIME_, S_OK, OK, "13:45:30" },
    { WSTR, "2024-02-30", STAMP, E_MISMATCH, BADVALUE, NULL },
    { WSTR, "garbage", STAMP, E_MISMATCH, BADVALUE, NULL },

    { DATE_, "45366.5", STAMP, S_OK, OK, "2024-3-15 12:0:0.0" },
    { DATE_, "45366.5", DAY, S_OK, OK, "2024-3-15" },
    { DATE_, "45366.5", TIME_, S_OK, OK, "12:0:0" },
    { DATE_, "2958466", STAMP, E_ERRORS, OVERFLOWS, NULL },
    { STAMP, "2024 3 15 13 45 30 500000000", WSTR, S_OK, OK, "2024-03-15 13:45:30.500000000" },
    { STAMP, "2024 3 15 13 45 30 0", WSTR, S_OK, OK, "2024-03-15 13:45:30" },
    { STAMP, "2024 3 15 12 0 0 0", DATE_, S_OK, OK, "45366.5" },
    { STAMP, "2024 3 15 13 45 30 0", DAY, S_OK, OK, "2024-3-15" },
    { STAMP, "2024 3 15 13 45 30 0", FTIME, S_OK, OK, "1da76df0b497900" },
    { STAMP, "2024 2 30 0 0 0 0", DATE_, E_ERRORS, OVERFLOWS, NULL },
    { STAMP, "2024 13 1 0 0 0 0", VAR, E_ERRORS, OVERFLOWS, NULL },
    { STAMP, "2024 3 15 25 0 0 0", DAY, E_ERRORS, OVERFLOWS, NULL },
    { DAY, "2024 3 15", STAMP, S_OK, OK, "2024-3-15 0:0:0.0" },
    { DAY, "2024 3 15", WSTR, S_OK, OK, "2024-03-15" },
    { TIME_, "13 45 30", WSTR, S_OK, OK, "13:45:30" },
    { FTIME, "1da76df0b497900", STAMP, S_OK, OK, "2024-3-15 13:45:30.0" },

    { NUM, "38 2 - 3039", WSTR, S_OK, OK, "-123.45" },
    { NUM, "38 2 - 3039", R8, S_OK, OK, "-123.45" },
    { NUM, "38 2 - 3039", I4, S_OK, OK, "-123" },
    { NUM, "38 2 - 3039", DEC, S_OK, OK, "2 - 3039" },
    { NUM, "38 2 - 3039", VNUM, S_OK, OK, "38 2 - 3039" },
    { NUM, "38 2 - 3039", UI8, E_ERRORS, SIGN, NULL },
    { NUM, "38 0 + 10000000000000000", I8, E_ERRORS, OVERFLOWS, NULL },
    { VNUM, "5 2 - 3039", WSTR, S_OK, OK, "-123.45" },
    { VNUM, "5 2 - 3039", NUM, S_OK, OK, "38 2 - 3039" },
    { DEC, "2 - 3039", WSTR, S_OK, OK, "-123.45" },
    { DEC, "1 + 19", I8, S_OK, OK, "3" },

    { BYTES, "0a1bff", WSTR, S_OK, OK, "0A1BFF" },
    { BYTES, "0102abff", I4, S_OK, OK, "-5570047" },
    { BYTES, "0102abff007f8010", I4, S_OK, OK, "-5570047" },
    { BYTES, "0102", I4, E_ERRORS, BADVALUE, NULL },
    { GUID_, "{C8B522D1-5CF3-11CE-ADE5-00AA0044773D}", WSTR, S_OK, OK, "{C8B522D1-5CF3-11CE-ADE5-00AA0044773D}" },
    { GUID_, "{C8B522D1-5CF3-11CE-ADE5-00AA0044773D}", I4, E_TYPE, ACCESSOR, NULL },

    { WSTR, "0.00005", CY_, S_OK, OK, "0" },
    { WSTR, "0.00015", CY_, S_OK, OK, "2" },
    { WSTR, "0.00025", CY_, S_OK, OK, "2" },
    { WSTR, "922337203685477.5807", CY_, S_OK, OK, "9223372036854775807" },
    { WSTR, "922337203685477.5808", CY_, E_OVERFLOWS, OVERFLOWS, NULL },
    { WSTR, "-922337203685477.5808", CY_, S_OK, OK, "-9223372036854775808" },
    { WSTR, "&H1F", CY_, S_OK, OK, "310000" },
    { WSTR, "&HFFFFFFFF", CY_, S_OK, OK, "-10000" },
    { WSTR, "&H1FFFFFFFF", CY_, S_OK, OK, "85899345910000" },
    { WSTR, "-0", DEC, S_OK, OK, "0 - 0" },
    { WSTR, "(0)", DEC, S_OK, OK, "0 - 0" },
    { DATE_, "45366.999999", WSTR, S_OK, OK, "3/16/2024" },
    { DATE_, "2958465.9999999", WSTR, S_OK, OK, "12/31/9999 11:59:59 PM" },
};

static UINT TypeSize(DBTYPE Type)
{
    switch (Type)
    {
        case I1: case UI1: return 1;
        case I2: case UI2: case BOOL_: return 2;
        case I4: case UI4: case R4: return 4;
        case I8: case UI8: case R8: case CY_: case DATE_: case FTIME: return 8;
        case BSTR_: return sizeof(BSTR);
        case VAR: return sizeof(VARIANT);
        case DEC: case GUID_: case STAMP: return 16;
        case NUM: return sizeof(DB_NUMERIC);
        case DAY: case TIME_: return 6;
        default: return 0;
    }
}

static DBLENGTH MakeSource(DBTYPE Type, const char *Text, void *Buffer)
{
    DBTIMESTAMP *Stamp = Buffer;
    DB_NUMERIC *Number = Buffer;
    DECIMAL *Decimal = Buffer;
    int Value[7] = { 0 };
    WCHAR Wide[100];
    char Sign;
    UINT i;

    MultiByteToWideChar(CP_ACP, 0, Text, -1, Wide, ARRAYSIZE(Wide));
    switch (Type)
    {
        case I1: case UI1: case I2: case UI2: case I4: case UI4: case I8: case BOOL_: case CY_:
            *(LONGLONG *)Buffer = _strtoi64(Text, NULL, 10);
            break;
        case UI8:
            *(ULONGLONG *)Buffer = _strtoui64(Text, NULL, 10);
            break;
        case FTIME:
            *(ULONGLONG *)Buffer = _strtoui64(Text, NULL, 16);
            break;
        case R4:
            *(float *)Buffer = (float)atof(Text);
            break;
        case R8: case DATE_:
            *(ULONGLONG *)Buffer = 0x7ff8000000000000ull;
            if (strcmp(Text, "nan"))
                *(double *)Buffer = atof(Text);
            break;
        case BSTR_:
            *(BSTR *)Buffer = SysAllocString(Wide);
            break;
        case STR:
            strcpy(Buffer, Text);
            return strlen(Text);
        case WSTR:
            wcscpy(Buffer, Wide);
            return wcslen(Wide) * sizeof(WCHAR);
        case BYTES:
            for (i = 0; sscanf(Text + i * 2, "%2x", &Value[0]) == 1; i++)
                ((BYTE *)Buffer)[i] = Value[0];
            return i;
        case GUID_:
            CLSIDFromString(Wide, Buffer);
            break;
        case DAY: case TIME_: case STAMP:
            sscanf(Text, "%d %d %d %d %d %d %d", &Value[0], &Value[1], &Value[2], &Value[3], &Value[4], &Value[5],
                   &Value[6]);
            for (i = 0; i < (Type == STAMP ? 6 : 3); i++)
                ((USHORT *)Buffer)[i] = Value[i];
            if (Type == STAMP)
                Stamp->fraction = Value[6];
            break;
        case NUM: case VNUM:
            memset(Number, 0, sizeof(*Number));
            sscanf(Text, "%d %d %c", &Value[0], &Value[1], &Sign);
            Number->precision = Value[0];
            Number->scale = Value[1];
            Number->sign = Sign == '+';
            Text = strrchr(Text, ' ') + 1;
            for (i = strlen(Text); i > 0; i--)
            {
                sscanf(Text + i - 1, "%1x", &Value[2]);
                Number->val[(strlen(Text) - i) / 2] |= Value[2] << ((strlen(Text) - i) % 2 * 4);
            }
            return sizeof(*Number);
        case DEC:
            memset(Decimal, 0, sizeof(*Decimal));
            sscanf(Text, "%d %c %I64x", &Value[0], &Sign, &Decimal->Lo64);
            Decimal->scale = Value[0];
            Decimal->sign = Sign == '+' ? 0 : DECIMAL_NEG;
            break;
    }
    return 0;
}

static void FormatNumber(const BYTE *Value, UINT Size, char *Text)
{
    while (Size > 1 && !Value[Size - 1])
        Size--;
    Text += sprintf(Text, "%x", Value[--Size]);
    while (Size--)
        Text += sprintf(Text, "%02x", Value[Size]);
}

static const char *Format(DBTYPE Type, const void *Data, DBLENGTH Length)
{
    static char Text[512];
    const DBTIMESTAMP *Stamp = Data;
    const DB_NUMERIC *Number = Data;
    const DECIMAL *Decimal = Data;
    WCHAR Wide[100];
    UINT i;

    Text[0] = 0;
    switch (Type)
    {
        case I1: sprintf(Text, "%d", *(const signed char *)Data); break;
        case UI1: sprintf(Text, "%u", *(const BYTE *)Data); break;
        case I2: case BOOL_: sprintf(Text, "%d", *(const SHORT *)Data); break;
        case UI2: sprintf(Text, "%u", *(const USHORT *)Data); break;
        case I4: sprintf(Text, "%ld", *(const LONG *)Data); break;
        case UI4: sprintf(Text, "%lu", *(const ULONG *)Data); break;
        case I8: case CY_: sprintf(Text, "%I64d", *(const LONGLONG *)Data); break;
        case UI8: sprintf(Text, "%I64u", *(const ULONGLONG *)Data); break;
        case FTIME: sprintf(Text, "%I64x", *(const ULONGLONG *)Data); break;
        case R4: sprintf(Text, "%.7g", *(const float *)Data); break;
        case R8: case DATE_: sprintf(Text, "%.15g", *(const double *)Data); break;
        case STR: strcpy(Text, Data); break;
        case WSTR: sprintf(Text, "%ls", (const WCHAR *)Data); break;
        case BSTR_: sprintf(Text, "%ls", *(const BSTR *)Data); break;
        case BYTES:
            for (i = 0; i < Length; i++)
                sprintf(Text + i * 2, "%02x", ((const BYTE *)Data)[i]);
            break;
        case GUID_:
            StringFromGUID2(Data, Wide, ARRAYSIZE(Wide));
            sprintf(Text, "%ls", Wide);
            break;
        case DAY: sprintf(Text, "%d-%d-%d", Stamp->year, Stamp->month, Stamp->day); break;
        case TIME_: sprintf(Text, "%d:%d:%d", Stamp->year, Stamp->month, Stamp->day); break;
        case STAMP:
            sprintf(Text, "%d-%d-%d %d:%d:%d.%lu", Stamp->year, Stamp->month, Stamp->day, Stamp->hour, Stamp->minute,
                    Stamp->second, Stamp->fraction);
            break;
        case NUM: case VNUM:
            sprintf(Text, "%d %d %c ", Number->precision, (signed char)Number->scale, Number->sign ? '+' : '-');
            FormatNumber(Number->val, Length - FIELD_OFFSET(DB_NUMERIC, val), Text + strlen(Text));
            break;
        case DEC:
            sprintf(Text, "%d %c %I64x", Decimal->scale, Decimal->sign ? '-' : '+', Decimal->Lo64);
            break;
    }
    return Text;
}

static void Test_Conversions(void)
{
    BYTE Source[256], Result[256];
    DBLENGTH SourceLength, Length;
    const char *Text;
    DBSTATUS Column;
    HRESULT Status;
    int Precision, Scale;
    UINT i, j;

    for (i = 0; i < ARRAYSIZE(Conversions); i++)
    {
        winetest_push_context("%u: %d \"%s\" to %d", i, Conversions[i].From, Conversions[i].Source, Conversions[i].To);
        SourceLength = MakeSource(Conversions[i].From, Conversions[i].Source, Source);
        memset(Result, 0xcc, sizeof(Result));
        Length = 0xdead;
        Column = 0xdead;
        Scale = 0;
        if (Conversions[i].To == NUM && Conversions[i].Expected)
            sscanf(Conversions[i].Expected, "%d %d", &Precision, &Scale);
        Status = IDataConvert_DataConvert(Convert, Conversions[i].From, Conversions[i].To, SourceLength, &Length,
                                          Source, Result, sizeof(Result), DBSTATUS_S_OK, &Column, 38, Scale,
                                          DBDATACONVERT_DEFAULT);
        ok(Status == Conversions[i].Status, "got 0x%08lx\n", Status);
        ok(Column == Conversions[i].Column, "got %lu\n", Column);
        if (Conversions[i].Expected && SUCCEEDED(Status))
        {
            if (TypeSize(Conversions[i].To))
                ok(Length == TypeSize(Conversions[i].To), "got %lu\n", (ULONG)Length);
            Text = Format(Conversions[i].To, Result, Length);
            ok(!strcmp(Text, Conversions[i].Expected), "got \"%s\"\n", Text);
            if (Conversions[i].To == STR)
                ok(Length == strlen(Text), "got %lu\n", (ULONG)Length);
            if (Conversions[i].To == WSTR)
                ok(Length == strlen(Text) * sizeof(WCHAR), "got %lu\n", (ULONG)Length);
            if (Conversions[i].To == BSTR_)
                SysFreeString(*(BSTR *)Result);
        }
        else if (Conversions[i].To != VAR && Conversions[i].To != BYTES)
        {
            for (j = TypeSize(Conversions[i].To); j < sizeof(Result) && Result[j] == 0xcc; j++);
            ok(j == sizeof(Result), "byte %u was written\n", j);
        }
        if (Conversions[i].From == BSTR_)
            SysFreeString(*(BSTR *)Source);
        winetest_pop_context();
    }
}

static const struct
{
    DBTYPE From;
    const char *Source;
    DBTYPE To;
    DBLENGTH Size;
    DBDATACONVERT Flags;
    HRESULT Status;
    DBSTATUS Column;
    DBLENGTH Length;
    const char *Data;
} Buffers[] =
{
    { WSTR, "hello", STR, 4, 0, S_OK, TRUNC, 5, "68656c00" },
    { WSTR, "hello", STR, 6, 0, S_OK, OK, 5, "68656c6c6f00" },
    { WSTR, "hello", WSTR, 6, 0, S_OK, TRUNC, 10, "680065000000" },
    { WSTR, "hello", STR, 8, DBDATACONVERT_DSTISFIXEDLENGTH, S_OK, OK, 7, "68656c6c6f202000" },
    { WSTR, "hello", STR, 4, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, BADVALUE, 5, "" },
    { I4, "123456", STR, 4, 0, S_OK, TRUNC, 6, "31323300" },
    { BYTES, "010203", BYTES, 2, 0, S_OK, TRUNC, 3, "0102" },
    { BYTES, "010203", BYTES, 5, DBDATACONVERT_DSTISFIXEDLENGTH, S_OK, OK, 5, "0102030000" },
    { BYTES, "010203", BYTES, 2, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, BADVALUE, 3, "" },
    { WSTR, "0g", BYTES, 8, 0, E_ERRORS, BADVALUE, 1, "00" },
    { WSTR, "0a1g", BYTES, 8, 0, E_ERRORS, BADVALUE, 2, "0a10" },
    { WSTR, "g0", BYTES, 8, 0, E_ERRORS, BADVALUE, 1, "" },
    { WSTR, "0a1", BYTES, 8, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, BADVALUE, 1, "" },
    { WSTR, "0a1g", BYTES, 8, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, BADVALUE, 2, "" },
    { WSTR, "0a1b", BYTES, 1, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, BADVALUE, 2, "" },
    { WSTR, "abc", I8, 8, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, BADVALUE, 8, "" },
    { WSTR, "abc", NUM, 19, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, BADVALUE, 19, "" },
    { WSTR, "abc", GUID_, 16, DBDATACONVERT_SETDATABEHAVIOR, CO_E_CLASSSTRING, BADVALUE, 16, "" },
    { UI4, "4294967295", DATE_, 8, 0, E_ERRORS, OVERFLOWS, 8, "0000e0ffffffef41" },
    { UI4, "4294967295", DATE_, 8, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, OVERFLOWS, 8, "" },
    { R8, "3000000", DATE_, 8, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, OVERFLOWS, 8, "" },
    { I8, "-1", FTIME, 8, DBDATACONVERT_SETDATABEHAVIOR, E_ERRORS, OVERFLOWS, 8, "" },
    { R8, "1e20", VNUM, 4, 0, E_ERRORS, BADVALUE, 0xdead, "" },
    { I4, "123456", VNUM, 4, 0, E_ERRORS, BADVALUE, 0xdead, "" },
};

static void Test_FailureLengths(void)
{
    static const struct { DBTYPE From; const char *Source; DBTYPE To; DBLENGTH Length; } Cases[] =
    {
        { I1, "-1", UI1, 0xdead },
        { I1, "-1", UI2, 2 },
        { I1, "-1", UI4, 4 },
        { I1, "-1", UI8, 0xdead },
        { I2, "-1", UI1, 1 },
        { I2, "-1", UI4, 0xdead },
        { I4, "-1", UI4, 0xdead },
        { I4, "-1", UI8, 0xdead },
        { I8, "-1", UI8, 8 },
        { UI2, "65535", I1, 1 },
        { UI2, "65535", I2, 0xdead },
        { R8, "-1", UI8, 0xdead },
        { R8, "-1e30", UI8, 0xdead },
        { CY_, "-10000", UI8, 0xdead },
        { DEC, "0 - 1", UI8, 8 },
    };
    BYTE Source[256], Result[16];
    DBLENGTH Length;
    DBSTATUS Column;
    HRESULT Status;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("failure %u", i);
        MakeSource(Cases[i].From, Cases[i].Source, Source);
        Length = 0xdead;
        Status = IDataConvert_DataConvert(Convert, Cases[i].From, Cases[i].To, 0, &Length, Source, Result,
                                          sizeof(Result), DBSTATUS_S_OK, &Column, 0, 0, 0);
        ok(FAILED(Status) && Length == Cases[i].Length, "got 0x%08lx, %lu\n", Status, (ULONG)Length);
        winetest_pop_context();
    }
}

static void Test_FailureData(void)
{
    static const struct
    {
        DBTYPE From;
        const char *Source;
        DBTYPE To;
        HRESULT Status;
        DBSTATUS Column;
        DBLENGTH Length;
        const char *Data;
    } Cases[] =
    {
        { NUM, "39 0 + ffffffffffffffffffffffffffffffff", I8, E_ERRORS, OVERFLOWS, 8, "" },
        { NUM, "39 0 + ffffffffffffffffffffffffffffffff", UI8, E_ERRORS, OVERFLOWS, 8, "" },
        { VNUM, "39 0 + ffffffffffffffffffffffffffffffff", I8, E_ERRORS, OVERFLOWS, 8, "" },
        { VNUM, "39 0 + ffffffffffffffffffffffffffffffff", UI8, E_ERRORS, OVERFLOWS, 8, "" },
        { NUM, "38 5 + ffffffffffffffffffffffffff", I8, E_OVERFLOWS, OVERFLOWS, 8, "" },
        { NUM, "38 5 + ffffffffffffffffffffffffff", UI8, E_OVERFLOWS, OVERFLOWS, 8, "" },
        { NUM, "39 0 + ffffffffffffffffffffffffffffffff", I4, E_ERRORS, OVERFLOWS, 0xdead, "" },
        { R8, "8e28", I8, E_OVERFLOWS, OVERFLOWS, 8, "" },
        { R8, "8e28", NUM, E_OVERFLOWS, OVERFLOWS, 0, "" },
        { R8, "8e28", VNUM, E_OVERFLOWS, OVERFLOWS, 0, "" },
        { R8, "8e28", DATE_, E_ERRORS, OVERFLOWS, 8, "81121f2fe727f045" },
        { WSTR, "abc", I8, E_ERRORS, BADVALUE, 8, "0000000000000000" },
        { WSTR, "abc", UI8, E_ERRORS, BADVALUE, 8, "0000000000000000" },
        { WSTR, "abc", NUM, E_ERRORS, BADVALUE, 19, "00000000000000000000000000000000000000" },
        { WSTR, "abc", GUID_, CO_E_CLASSSTRING, BADVALUE, 16, "00000000000000000000000000000000" },
        { BSTR_, "abc", GUID_, CO_E_CLASSSTRING, BADVALUE, 16, "00000000000000000000000000000000" },
        { WSTR, "", GUID_, CO_E_CLASSSTRING, BADVALUE, 16, "" },
        { WSTR, "abc", DATE_, DISP_E_TYPEMISMATCH, BADVALUE, 8, "" },
        { WSTR, "abc", DEC, DISP_E_TYPEMISMATCH, BADVALUE, 16, "" },
    };
    BYTE Source[256], Result[32], Expected[32];
    DBLENGTH Length, SourceLength;
    DBSTATUS Column;
    HRESULT Status;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("failure data %u", i);
        SourceLength = MakeSource(Cases[i].From, Cases[i].Source, Source);
        memset(Expected, 0xcc, sizeof(Expected));
        MakeSource(BYTES, Cases[i].Data, Expected);
        memset(Result, 0xcc, sizeof(Result));
        Length = 0xdead;
        Status = IDataConvert_DataConvert(Convert, Cases[i].From, Cases[i].To, SourceLength, &Length, Source, Result,
                                          sizeof(Result), DBSTATUS_S_OK, &Column, 38, 0, DBDATACONVERT_DEFAULT);
        ok(Status == Cases[i].Status && Column == Cases[i].Column, "got 0x%08lx, %lu\n", Status, Column);
        ok(Length == Cases[i].Length, "got %lu\n", (ULONG)Length);
        ok(!memcmp(Result, Expected, sizeof(Result)), "got %s\n", Format(BYTES, Result, sizeof(Result)));
        if (Cases[i].From == BSTR_)
            SysFreeString(*(BSTR *)Source);
        winetest_pop_context();
    }
}

static void Test_Buffers(void)
{
    BYTE Source[256], Result[256];
    DBLENGTH SourceLength, Length;
    const char *Text;
    DBSTATUS Column;
    HRESULT Status;
    void *Pointer;
    UINT i, j, Used;

    for (i = 0; i < ARRAYSIZE(Buffers); i++)
    {
        winetest_push_context("buffer %u", i);
        SourceLength = MakeSource(Buffers[i].From, Buffers[i].Source, Source);
        memset(Result, 0xcc, sizeof(Result));
        Length = 0xdead;
        Column = 0xdead;
        Status = IDataConvert_DataConvert(Convert, Buffers[i].From, Buffers[i].To, SourceLength, &Length, Source,
                                          Result, Buffers[i].Size, DBSTATUS_S_OK, &Column, 0, 0, Buffers[i].Flags);
        ok(Status == Buffers[i].Status, "got 0x%08lx\n", Status);
        ok(Column == Buffers[i].Column, "got %lu\n", Column);
        ok(Length == Buffers[i].Length, "got %lu\n", (ULONG)Length);
        Used = strlen(Buffers[i].Data) / 2;
        Text = Format(BYTES, Result, Used);
        ok(!strcmp(Text, Buffers[i].Data), "got %s\n", Text);
        for (j = Used; j < sizeof(Result) && Result[j] == 0xcc; j++);
        ok(j == sizeof(Result), "byte %u was written\n", j);
        winetest_pop_context();
    }

    Pointer = NULL;
    Length = 0xdead;
    Status = IDataConvert_DataConvert(Convert, WSTR, STR | DBTYPE_BYREF, 10, &Length, (void *)L"hello", &Pointer, 0,
                                      DBSTATUS_S_OK, &Column, 0, 0, 0);
    ok(Status == S_OK && Column == OK && Length == 5, "got 0x%08lx, %lu, %lu\n", Status, Column, (ULONG)Length);
    ok(Pointer && !strcmp(Pointer, "hello"), "got %s\n", wine_dbgstr_a(Pointer));
    CoTaskMemFree(Pointer);

    Length = 0xdead;
    Status = IDataConvert_DataConvert(Convert, WSTR, STR, 10, &Length, (void *)L"hello", NULL, 0, DBSTATUS_S_OK,
                                      &Column, 0, 0, 0);
    ok(Status == S_OK && Column == OK && Length == 5, "got 0x%08lx, %lu, %lu\n", Status, Column, (ULONG)Length);

    Length = 0xdead;
    Column = 0xdead;
    *(LONG *)Result = 77;
    Status = IDataConvert_DataConvert(Convert, WSTR, I4, 4, &Length, (void *)L"12", Result, 4, DBSTATUS_S_ISNULL,
                                      &Column, 0, 0, 0);
    ok(Status == S_OK && Column == ISNUL && Length == 0, "got 0x%08lx, %lu, %lu\n", Status, Column, (ULONG)Length);
    ok(*(LONG *)Result == 77, "got %ld\n", *(LONG *)Result);

    Length = 0xdead;
    Column = 0xdead;
    Status = IDataConvert_DataConvert(Convert, WSTR, I4, 4, &Length, (void *)L"12", Result, 4, DBSTATUS_S_DEFAULT,
                                      &Column, 0, 0, 0);
    ok(Status == S_OK && Column == DBSTATUS_S_DEFAULT && Length == 0, "got 0x%08lx, %lu, %lu\n", Status, Column,
       (ULONG)Length);
    ok(*(LONG *)Result == 77, "got %ld\n", *(LONG *)Result);

    Status = IDataConvert_DataConvert(Convert, WSTR, I4, 4, NULL, (void *)L"12", Result, 4, DBSTATUS_S_OK, NULL, 0, 0,
                                      0);
    ok(Status == S_OK && *(LONG *)Result == 12, "got 0x%08lx, %ld\n", Status, *(LONG *)Result);

    memset(Result, 0xcc, sizeof(Result));
    Status = IDataConvert_DataConvert(Convert, WSTR, GUID_, sizeof(WCHAR), &Length, (void *)L"", Result, sizeof(GUID),
                                      DBSTATUS_S_OK, &Column, 0, 0, 0);
    ok(Status == CO_E_CLASSSTRING && Column == BADVALUE, "got 0x%08lx, %lu\n", Status, Column);
    ok(Result[0] == 0xcc, "got %x\n", Result[0]);
}

static void Test_Arrays(void)
{
    static const struct { LONG Lower; DBLENGTH Size; DBSTATUS Column; } Cases[] =
    {
        { 0, 16, OK }, { 5, 16, OK }, { 0, 3, OK }, { 0, 2, TRUNC }, { 5, 1, TRUNC }, { 0, 0, TRUNC }
    };
    SAFEARRAYBOUND Bound;
    BYTE Result[32], *Data;
    DBLENGTH Length;
    DBSTATUS Column;
    HRESULT Status;
    VARIANT Source;
    UINT i, j;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("array %u", i);
        Bound.lLbound = Cases[i].Lower;
        Bound.cElements = 3;
        V_VT(&Source) = VT_ARRAY | VT_UI1;
        V_ARRAY(&Source) = SafeArrayCreate(VT_UI1, 1, &Bound);
        SafeArrayAccessData(V_ARRAY(&Source), (void **)&Data);
        memcpy(Data, "\x01\x02\x03", 3);
        SafeArrayUnaccessData(V_ARRAY(&Source));

        memset(Result, 0xcc, sizeof(Result));
        Length = 0xdead;
        Column = 0xdead;
        Status = IDataConvert_DataConvert(Convert, VAR, BYTES, 0, &Length, &Source, Result, Cases[i].Size,
                                          DBSTATUS_S_OK, &Column, 0, 0, 0);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        ok(Column == Cases[i].Column, "got %lu\n", Column);
        ok(Length == 3, "got %lu\n", (ULONG)Length);
        for (j = 0; j < sizeof(Result) && Result[j] == (j < 3 && j < Cases[i].Size ? j + 1 : 0xcc); j++);
        ok(j == sizeof(Result), "byte %u is 0x%02x\n", j, Result[j]);

        Length = 0xdead;
        Status = IDataConvert_GetConversionSize(Convert, VAR, BYTES, NULL, &Length, &Source);
        ok(Status == E_TYPE && Length == 0, "got 0x%08lx, %lu\n", Status, (ULONG)Length);
        VariantClear(&Source);
        winetest_pop_context();
    }
}

static HRESULT WINAPI Object_QueryInterface(IDispatch *iface, REFIID Iid, void **Out)
{
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IDispatch))
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    IDispatch_AddRef(iface);
    *Out = iface;
    return S_OK;
}

static LONG ObjectReferences, ObjectCalls;
static VARIANT ObjectValue;

static ULONG WINAPI Object_AddRef(IDispatch *iface)
{
    return ++ObjectReferences;
}

static ULONG WINAPI Object_Release(IDispatch *iface)
{
    return --ObjectReferences;
}

static HRESULT WINAPI Object_GetTypeInfoCount(IDispatch *iface, UINT *Count)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Object_GetTypeInfo(IDispatch *iface, UINT Index, LCID Lcid, ITypeInfo **Out)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Object_GetIDsOfNames(IDispatch *iface, REFIID Iid, LPOLESTR *Names, UINT Count, LCID Lcid,
                                           DISPID *Ids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Object_Invoke(IDispatch *iface, DISPID Id, REFIID Iid, LCID Lcid, WORD Flags,
                                    DISPPARAMS *Parameters, VARIANT *Result, EXCEPINFO *Exception, UINT *Argument)
{
    ObjectCalls++;
    ok(V_VT(Result) == VT_EMPTY, "got %d\n", V_VT(Result));
    ok(Id == DISPID_VALUE, "got %ld\n", Id);
    ok(Flags == DISPATCH_PROPERTYGET, "got %u\n", Flags);
    ok(!Parameters->cArgs, "got %u\n", Parameters->cArgs);
    return VariantCopy(Result, &ObjectValue);
}

static const IDispatchVtbl ObjectVtbl =
{
    Object_QueryInterface,
    Object_AddRef,
    Object_Release,
    Object_GetTypeInfoCount,
    Object_GetTypeInfo,
    Object_GetIDsOfNames,
    Object_Invoke
};

static void Test_Objects(void)
{
    IDispatch Object = { (IDispatchVtbl *)&ObjectVtbl }, *Pointer = &Object;
    WCHAR Text[20];
    DBLENGTH Length;
    DBSTATUS Column;
    VARIANT Source, Result;
    IUnknown *Unknown;
    HRESULT Status;

    ObjectReferences = 1;
    V_VT(&ObjectValue) = VT_I4;
    V_I4(&ObjectValue) = 42;

    Status = IDataConvert_DataConvert(Convert, DBTYPE_IDISPATCH, WSTR, 0, &Length, &Pointer, Text, sizeof(Text),
                                      DBSTATUS_S_OK, &Column, 0, 0, 0);
    ok(Status == S_OK && Column == OK && Length == 4, "got 0x%08lx, %lu, %lu\n", Status, Column, (ULONG)Length);
    ok(ObjectCalls == 1, "got %ld\n", ObjectCalls);
    if (Status == S_OK)
        ok(!wcscmp(Text, L"42"), "got %ls\n", Text);

    V_VT(&Source) = VT_DISPATCH;
    V_DISPATCH(&Source) = &Object;
    Status = IDataConvert_DataConvert(Convert, VAR, WSTR, 0, &Length, &Source, Text, sizeof(Text), DBSTATUS_S_OK,
                                      &Column, 0, 0, 0);
    ok(Status == S_OK && Column == OK && Length == 4, "got 0x%08lx, %lu, %lu\n", Status, Column, (ULONG)Length);
    ok(ObjectCalls == 2, "got %ld\n", ObjectCalls);

    V_VT(&Result) = VT_BYREF | VT_DISPATCH;
    V_DISPATCHREF(&Result) = &Pointer;
    Status = IDataConvert_DataConvert(Convert, VAR, WSTR, 0, &Length, &Result, Text, sizeof(Text), DBSTATUS_S_OK,
                                      &Column, 0, 0, 0);
    ok(Status == S_OK && Column == OK && Length == 4, "got 0x%08lx, %lu, %lu\n", Status, Column, (ULONG)Length);
    ok(ObjectReferences == 1, "got %ld\n", ObjectReferences);

    V_VT(&ObjectValue) = VT_NULL;
    Status = IDataConvert_DataConvert(Convert, VAR, WSTR, 0, &Length, &Source, Text, sizeof(Text), DBSTATUS_S_OK,
                                      &Column, 0, 0, 0);
    ok(Status == S_OK && Column == ISNUL, "got 0x%08lx, %lu\n", Status, Column);
    ok(ObjectReferences == 1, "got %ld\n", ObjectReferences);

    VariantInit(&Result);
    Status = IDataConvert_DataConvert(Convert, VAR, VAR, 0, &Length, &Source, &Result, sizeof(Result), DBSTATUS_S_OK,
                                      &Column, 0, 0, 0);
    ok(Status == S_OK && Column == OK && Length == sizeof(VARIANT), "got 0x%08lx, %lu, %lu\n", Status, Column, (ULONG)Length);
    ok(V_VT(&Result) == VT_DISPATCH && ObjectReferences == 2, "got %d, %ld\n", V_VT(&Result), ObjectReferences);
    VariantClear(&Result);

    Unknown = NULL;
    Status = IDataConvert_DataConvert(Convert, DBTYPE_IDISPATCH, DBTYPE_IUNKNOWN, 0, &Length, &Pointer, &Unknown,
                                      sizeof(Unknown), DBSTATUS_S_OK, &Column, 0, 0, 0);
    ok(Status == S_OK && Column == OK, "got 0x%08lx, %lu\n", Status, Column);
    ok(Unknown == (IUnknown *)&Object && ObjectReferences == 2, "got %p, %ld\n", Unknown, ObjectReferences);
    if (Unknown)
        IUnknown_Release(Unknown);
    ok(ObjectReferences == 1, "got %ld\n", ObjectReferences);
}

static void Test_Guards(void)
{
    static const VARTYPE Types[] = { VT_ARRAY | VT_VARIANT, VT_ARRAY | VT_I4 };
    SAFEARRAYBOUND Bound = { 2, 0 };
    SAFEARRAY *Array, *Copies[8];
    VARIANT Source, Inner;
    DBLENGTH Length;
    DBSTATUS Column;
    HRESULT Status;
    UINT i, j, k;
    BYTE Number[32];

    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        Array = SafeArrayCreate(Types[i] & ~VT_ARRAY, 1, &Bound);
        V_VT(&Source) = Types[i];
        V_ARRAY(&Source) = Array;
        for (j = 0; j < 2; j++)
        {
            winetest_push_context("array 0x%x, source %u", Types[i], j);
            memset(Copies, 0xcc, sizeof(Copies));
            Status = IDataConvert_DataConvert(Convert, j ? VAR : Types[i], Types[i], 0, &Length,
                                              j ? (void *)&Source : &Array, Copies, sizeof(Copies), DBSTATUS_S_OK,
                                              &Column, 0, 0, 0);
            ok(Status == S_OK && Column == OK, "got 0x%08lx, %lu\n", Status, Column);
            ok(Length == sizeof(SAFEARRAY *), "got %lu\n", (ULONG)Length);
            for (k = sizeof(Copies[0]); k < sizeof(Copies) && ((BYTE *)Copies)[k] == 0xcc; k++);
            ok(k == sizeof(Copies), "byte %u was written\n", k);
            if (Status == S_OK)
            {
                ok(Copies[0] != Array, "the array was not copied\n");
                SafeArrayDestroy(Copies[0]);
            }
            winetest_pop_context();
        }
        SafeArrayDestroy(Array);
    }

    memset(Number, 0xcc, sizeof(Number));
    Status = IDataConvert_DataConvert(Convert, EMPTY, NUM, 0, &Length, NULL, Number, sizeof(Number), DBSTATUS_S_OK,
                                      &Column, 38, 0, 0);
    ok(Status == E_FAIL && Column == DBSTATUS_E_UNAVAILABLE, "got 0x%08lx, %lu\n", Status, Column);
    Status = IDataConvert_DataConvert(Convert, EMPTY, NUM, 0, &Length, Number, Number, sizeof(Number), DBSTATUS_S_OK,
                                      &Column, 38, 0, 0);
    ok(Status == S_OK && Column == OK, "got 0x%08lx, %lu\n", Status, Column);
    for (i = 3; i < sizeof(DB_NUMERIC) && !Number[i]; i++);
    ok(i == sizeof(DB_NUMERIC), "byte %u is 0x%02x\n", i, Number[i]);
    ok(Number[sizeof(DB_NUMERIC)] == 0xcc, "too much was written\n");

    V_VT(&Inner) = VT_I4;
    V_I4(&Inner) = 5;
    V_VT(&Source) = VT_VARIANT;
    V_VARIANTREF(&Source) = &Inner;
    Status = IDataConvert_DataConvert(Convert, VAR, I4, 0, &Length, &Source, Number, sizeof(Number), DBSTATUS_S_OK,
                                      &Column, 0, 0, 0);
    ok(FAILED(Status), "got 0x%08lx\n", Status);
}

static void Test_Variants(void)
{
    PROPVARIANT Property;
    DBLENGTH Length;
    DBSTATUS Column;
    HRESULT Status;
    VARIANT Source;
    WCHAR Text[40];
    signed char Small;

    V_VT(&Source) = VT_BOOL;
    V_BOOL(&Source) = VARIANT_TRUE;
    Status = IDataConvert_DataConvert(Convert, VAR, WSTR, 0, &Length, &Source, Text, sizeof(Text), DBSTATUS_S_OK,
                                      &Column, 0, 0, 0);
    ok(Status == S_OK && Column == OK && !wcscmp(Text, L"True"), "got 0x%08lx, %lu, %ls\n", Status, Column, Text);

    V_VT(&Source) = VT_UI1;
    V_UI1(&Source) = 200;
    Status = IDataConvert_DataConvert(Convert, VAR, I1, 0, &Length, &Source, &Small, sizeof(Small), DBSTATUS_S_OK,
                                      &Column, 0, 0, 0);
    ok(Status == E_ERRORS && Column == OVERFLOWS, "got 0x%08lx, %lu\n", Status, Column);

    V_VT(&Source) = VT_NULL;
    Length = 0xdead;
    Status = IDataConvert_DataConvert(Convert, VAR, WSTR, 0, &Length, &Source, Text, sizeof(Text), DBSTATUS_S_OK,
                                      &Column, 0, 0, 0);
    ok(Status == S_OK && Column == ISNUL && Length == 0xdead, "got 0x%08lx, %lu, %lu\n", Status, Column, (ULONG)Length);

    memset(&Property, 0xcc, sizeof(Property));
    Status = IDataConvert_DataConvert(Convert, BYTES, DBTYPE_PROPVARIANT, 3, &Length, "\x01\x02\x03", &Property,
                                      sizeof(Property), DBSTATUS_S_OK, &Column, 0, 0, 0);
    ok(Status == S_OK && Column == OK, "got 0x%08lx, %lu\n", Status, Column);
    if (Status == S_OK)
    {
        ok(Property.vt == VT_BLOB && Property.blob.cbSize == 3, "got %d, %lu\n", Property.vt, Property.blob.cbSize);
        ok(!memcmp(Property.blob.pBlobData, "\x01\x02\x03", 3), "wrong data\n");
        PropVariantClear(&Property);
    }
}

static void SetVersion(IDCInfo *Info, UINT Version)
{
    DCINFO Data;
    HRESULT Status;

    Data.eInfoType = DCINFOTYPE_VERSION;
    V_VT(&Data.vData) = VT_UI4;
    V_UI4(&Data.vData) = Version;
    Status = IDCInfo_SetInfo(Info, 1, &Data);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
}

static void Test_VariantSizes(void)
{
    static const struct { DBTYPE To; DBLENGTH Array, Text; } Cases[] =
    {
        { BYTES, 7, 3 },
        { STR, 110, 7 },
        { WSTR, 110, 14 },
    };
    SAFEARRAYBOUND Bound = { 7, 5 };
    VARIANT Array, Text, Reference;
    DBLENGTH Length;
    HRESULT Status;
    UINT i;

    V_VT(&Array) = VT_ARRAY | VT_UI1;
    V_ARRAY(&Array) = SafeArrayCreate(VT_UI1, 1, &Bound);
    V_VT(&Text) = VT_BSTR;
    V_BSTR(&Text) = SysAllocString(L"abcdef");
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("variant to %d", Cases[i].To);
        Status = IDataConvert_GetConversionSize(Convert, VAR, Cases[i].To, NULL, &Length, &Array);
        ok(Status == S_OK && Length == Cases[i].Array, "got 0x%08lx, %lu\n", Status, (ULONG)Length);
        Status = IDataConvert_GetConversionSize(Convert, VAR, Cases[i].To, NULL, &Length, &Text);
        ok(Status == S_OK && Length == Cases[i].Text, "got 0x%08lx, %lu\n", Status, (ULONG)Length);
        V_VT(&Reference) = VT_BYREF | VT_VARIANT;
        V_VARIANTREF(&Reference) = &Text;
        Status = IDataConvert_GetConversionSize(Convert, VAR, Cases[i].To, NULL, &Length, &Reference);
        ok(Status == S_OK && Length == Cases[i].Text, "got 0x%08lx, %lu\n", Status, (ULONG)Length);
        V_VT(&Reference) = VT_BYREF | VT_BSTR;
        V_BSTRREF(&Reference) = &V_BSTR(&Text);
        Status = IDataConvert_GetConversionSize(Convert, VAR, Cases[i].To, NULL, &Length, &Reference);
        ok(Status == S_OK && Length == Cases[i].Text, "got 0x%08lx, %lu\n", Status, (ULONG)Length);
        winetest_pop_context();
    }
    VariantClear(&Array);
    VariantClear(&Text);
}

static void Test_CanConvert(void)
{
    static const struct { DBTYPE From, To; HRESULT Old, New; } Cases[] =
    {
        { I4, WSTR, S_OK, S_OK },
        { I4, NUM, S_FALSE, S_OK },
        { NUM, R8, S_FALSE, S_OK },
        { WSTR, STR, S_OK, S_OK },
        { GUID_, WSTR, S_OK, S_OK },
        { GUID_, I4, S_FALSE, S_FALSE },
        { WSTR, STAMP, S_OK, S_OK },
        { BYTES, WSTR, S_OK, S_OK },
        { I4, WSTR | DBTYPE_BYREF, S_OK, S_OK },
        { I4, 0x31, E_INVALIDARG, S_FALSE },
    };
    IDCInfo *Info = NULL, *Other = NULL;
    DCINFOTYPE Type = DCINFOTYPE_VERSION;
    DCINFO *Data;
    HRESULT Status;
    UINT i;

    Status = IDataConvert_QueryInterface(Convert, &IID_IDCInfo, (void **)&Info);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (!Info)
        return;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("%d to %d", Cases[i].From, Cases[i].To);
        SetVersion(Info, 0x110);
        Status = IDataConvert_CanConvert(Convert, Cases[i].From, Cases[i].To);
        ok(Status == Cases[i].Old, "got 0x%08lx\n", Status);
        SetVersion(Info, 0x200);
        Status = IDataConvert_CanConvert(Convert, Cases[i].From, Cases[i].To);
        ok(Status == Cases[i].New, "got 0x%08lx\n", Status);
        winetest_pop_context();
    }

    Status = CoCreateInstance(&ClsidConvert, NULL, CLSCTX_INPROC_SERVER, &IID_IDCInfo, (void **)&Other);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (!Other)
        Other = Info;
    Data = NULL;
    Status = IDCInfo_GetInfo(Other, 1, &Type, &Data);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Data)
        ok(V_VT(&Data->vData) == VT_UI4 && V_UI4(&Data->vData) == 0x200, "got %d, 0x%lx\n", V_VT(&Data->vData),
           V_UI4(&Data->vData));
    CoTaskMemFree(Data);
    if (Other != Info)
        IDCInfo_Release(Other);

    Test_VariantSizes();

    Data = (DCINFO *)1;
    Status = IDCInfo_GetInfo(Info, 0, &Type, &Data);
    ok(Status == E_INVALIDARG && !Data, "got 0x%08lx, %p\n", Status, Data);
    Status = IDCInfo_GetInfo(Info, 1, NULL, &Data);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDCInfo_SetInfo(Info, 1, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);

    SetVersion(Info, 0x110);
    IDCInfo_Release(Info);
}

static void Test_Sizes(void)
{
    static const struct { DBTYPE From; const char *Source; DBTYPE To; HRESULT Status; DBLENGTH Length; } Cases[] =
    {
        { I4, "5", R8, S_OK, 8 },
        { I4, "5", STR, S_OK, 110 },
        { I4, "5", WSTR, S_OK, 110 },
        { I4, "5", NUM, E_TYPE, 0 },
        { WSTR, "hello", STR, S_OK, 6 },
        { WSTR, "hello", WSTR, S_OK, 12 },
        { STR, "hello", WSTR, S_OK, 12 },
        { BYTES, "0a1b", BYTES, S_OK, 2 },
        { BYTES, "0a1b", WSTR, S_OK, 10 },
        { WSTR, "0a1b", BYTES, S_OK, 2 },
        { WSTR, "5", GUID_, S_OK, 16 },
        { STAMP, "2024 3 15 0 0 0 0", STAMP, S_OK, 16 },
    };
    BYTE Source[256];
    DBLENGTH SourceLength, Length;
    HRESULT Status;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("size %u", i);
        SourceLength = MakeSource(Cases[i].From, Cases[i].Source, Source);
        Length = 0xdead;
        Status = IDataConvert_GetConversionSize(Convert, Cases[i].From, Cases[i].To, &SourceLength, &Length, Source);
        ok(Status == Cases[i].Status && Length == Cases[i].Length, "got 0x%08lx, %lu\n", Status, (ULONG)Length);
        winetest_pop_context();
    }

    Length = 0xdead;
    Status = IDataConvert_GetConversionSize(Convert, VAR, WSTR, NULL, &Length, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataConvert_GetConversionSize(Convert, I4, R8, NULL, NULL, Source);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
}

START_TEST(Convert)
{
    char Decimal[8] = "", Thousand[8] = "";
    IUnknown *Object;
    HRESULT Status;

    CoInitialize(NULL);
    Status = CoCreateInstance(&ClsidConvert, NULL, CLSCTX_INPROC_SERVER, &IID_IDataConvert, (void **)&Convert);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_SDECIMAL, Decimal, ARRAYSIZE(Decimal));
        GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_STHOUSAND, Thousand, ARRAYSIZE(Thousand));
        if (!strcmp(Decimal, ".") && !strcmp(Thousand, ","))
            Test_Conversions();
        else
            skip("The user locale has other number separators\n");
        Test_FailureLengths();
        Test_FailureData();
        Test_Buffers();
        Test_Arrays();
        Test_Objects();
        Test_Variants();
        Test_Guards();
        Test_CanConvert();
        Test_Sizes();

        Status = IDataConvert_QueryInterface(Convert, &IID_IMarshal, (void **)&Object);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
            IUnknown_Release(Object);
        Object = (IUnknown *)1;
        Status = IDataConvert_QueryInterface(Convert, &IidPropertyBag, (void **)&Object);
        ok(Status == E_NOINTERFACE && !Object, "got 0x%08lx, %p\n", Status, Object);
        IDataConvert_Release(Convert);
    }
    CoUninitialize();
}
