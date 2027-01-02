/*
 * PROJECT:     LiberNT OLE DB core services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data conversion library (IDataConvert and IDCInfo)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <float.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <math.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "ole2.h"
#include "msdadc.h"
#include "oledberr.h"

#include "oledb_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oledb);

#define VERSION_1_10    0x110
#define VERSION_1_50    0x150
#define VERSION_2_00    0x200

#define DEFAULT_TEXT_SIZE   110
#define MAX_DIGITS          255
#define MAX_MANTISSA        107
#define MAX_PARSED_DIGITS   64
#define LAST_AUTOMATION_DAY 2958465.0
#define NUMERIC_HEADER      FIELD_OFFSET(DB_NUMERIC, val)

enum type_index
{
    T_EMPTY, T_NULL, T_I1, T_I2, T_I4, T_I8, T_UI1, T_UI2, T_UI4, T_UI8, T_R4, T_R8, T_CY, T_DATE, T_BSTR, T_ERROR,
    T_BOOL, T_VARIANT, T_DECIMAL, T_NUMERIC, T_GUID, T_BYTES, T_STR, T_WSTR, T_DBDATE, T_DBTIME, T_DBTIMESTAMP,
    T_FILETIME, T_VARNUMERIC, T_IDISPATCH, T_IUNKNOWN, T_PROPVARIANT, T_COUNT
};

#define M(type) (1u << T_##type)

#define NOTHING     (M(EMPTY) | M(NULL))
#define SMALL_INTS  (M(I1) | M(I2) | M(I4) | M(UI1) | M(UI2) | M(UI4))
#define BIG_INTS    (M(I8) | M(UI8))
#define REALS       (M(R4) | M(R8))
#define STRINGS        (M(BSTR) | M(STR) | M(WSTR))
#define DB_DATES    (M(DBDATE) | M(DBTIME) | M(DBTIMESTAMP))
#define OBJECTS     (M(IDISPATCH) | M(IUNKNOWN))
#define VARIANTS    (M(VARIANT) | M(PROPVARIANT))
#define ANYTHING    0xffffffffu
#define AUTOMATION  (SMALL_INTS | REALS | M(BSTR) | M(CY) | M(DATE) | M(ERROR) | M(BOOL) | M(VARIANT) | M(DECIMAL) | OBJECTS)

static const struct
{
    DBTYPE type;
    BYTE size;
    UINT version_1_10;
    UINT version_1_50;
    UINT version_2_00;
}
type_info[T_COUNT] =
{
    { DBTYPE_EMPTY, 0,
      NOTHING | SMALL_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(GUID),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(GUID) | M(DBTIMESTAMP) | M(FILETIME) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_NULL, 0,
      M(NULL) | M(VARIANT),
      M(NULL) | M(VARIANT),
      M(NULL) | M(VARIANT) | M(FILETIME) | M(PROPVARIANT) },
    { DBTYPE_I1, sizeof(CHAR),
      NOTHING | STRINGS | M(I1) | M(UI1) | M(DATE) | M(BOOL),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(VARNUMERIC) },
    { DBTYPE_I2, sizeof(SHORT),
      NOTHING | REALS | STRINGS | M(I2) | M(I4) | M(UI2) | M(UI4) | M(CY) | M(DATE) | M(BOOL) | M(VARIANT),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_I4, sizeof(LONG),
      NOTHING | REALS | STRINGS | M(I2) | M(I4) | M(UI4) | M(CY) | M(DATE) | M(BOOL) | M(VARIANT),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(BYTES) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_I8, sizeof(LONGLONG),
      0,
      NOTHING | BIG_INTS | STRINGS,
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC) |
        M(BYTES) | M(FILETIME) | M(PROPVARIANT) },
    { DBTYPE_UI1, sizeof(BYTE),
      NOTHING | STRINGS | M(I1) | M(UI1) | M(DATE) | M(BOOL),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_UI2, sizeof(USHORT),
      NOTHING | REALS | STRINGS | M(I2) | M(I4) | M(UI2) | M(UI4) | M(DATE) | M(BOOL),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_UI4, sizeof(ULONG),
      NOTHING | REALS | STRINGS | M(I4) | M(UI4) | M(DATE) | M(BOOL) | M(BYTES),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(BYTES),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(BYTES) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_UI8, sizeof(ULONGLONG),
      0,
      NOTHING | BIG_INTS | STRINGS,
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC) |
        M(BYTES) | M(FILETIME) | M(PROPVARIANT) },
    { DBTYPE_R4, sizeof(FLOAT),
      NOTHING | REALS | STRINGS | M(I2) | M(I4) | M(CY) | M(DATE) | M(BOOL) | M(VARIANT),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_R8, sizeof(DOUBLE),
      NOTHING | REALS | STRINGS | M(I2) | M(I4) | M(CY) | M(DATE) | M(BOOL) | M(VARIANT),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_CY, sizeof(CY),
      NOTHING | REALS | STRINGS | M(I2) | M(I4) | M(CY) | M(DATE) | M(BOOL) | M(VARIANT),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC) |
        M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_DATE, sizeof(DATE),
      NOTHING | REALS | STRINGS | M(I2) | M(I4) | M(CY) | M(DATE) | M(BOOL) | M(VARIANT),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(DATE) | M(BOOL) | M(VARIANT),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(DATE) | M(BOOL) | M(VARIANT) | M(FILETIME) |
        M(PROPVARIANT) },
    { DBTYPE_BSTR, sizeof(BSTR),
      NOTHING | SMALL_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(NUMERIC) | M(GUID) |
        M(BYTES),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(GUID) | M(BYTES),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(GUID) | M(BYTES) | M(FILETIME) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_ERROR, sizeof(SCODE),
      M(BSTR) | M(ERROR) | M(VARIANT) | M(WSTR),
      M(BSTR) | M(ERROR) | M(VARIANT) | M(WSTR),
      M(BSTR) | M(ERROR) | M(VARIANT) | M(WSTR) },
    { DBTYPE_BOOL, sizeof(VARIANT_BOOL),
      NOTHING | REALS | STRINGS | M(I2) | M(I4) | M(UI2) | M(UI4) | M(CY) | M(DATE) | M(BOOL) | M(VARIANT),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_VARIANT, sizeof(VARIANT),
      NOTHING | SMALL_INTS | REALS | STRINGS | OBJECTS | M(CY) | M(DATE) | M(ERROR) | M(BOOL) | M(VARIANT) | M(DECIMAL),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | OBJECTS | M(CY) | M(DATE) | M(ERROR) | M(BOOL) |
        M(VARIANT) | M(DECIMAL) | M(NUMERIC) | M(GUID) | M(BYTES),
      ANYTHING },
    { DBTYPE_DECIMAL, sizeof(DECIMAL),
      NOTHING | M(DECIMAL),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(VARNUMERIC) },
    { DBTYPE_NUMERIC, sizeof(DB_NUMERIC),
      NOTHING | STRINGS | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC) |
        M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_GUID, sizeof(GUID),
      NOTHING | STRINGS | M(GUID),
      NOTHING | STRINGS | M(GUID),
      NOTHING | STRINGS | M(VARIANT) | M(GUID) | M(BYTES) | M(PROPVARIANT) },
    { DBTYPE_BYTES, 0,
      NOTHING | STRINGS | M(UI4) | M(BYTES),
      NOTHING | STRINGS | M(UI4) | M(VARIANT) | M(BYTES),
      NOTHING | BIG_INTS | STRINGS | M(I4) | M(UI4) | M(VARIANT) | M(GUID) | M(BYTES) | M(PROPVARIANT) },
    { DBTYPE_STR, 0,
      NOTHING | SMALL_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(NUMERIC) | M(GUID) |
        M(BYTES),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(GUID) | M(BYTES),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(GUID) | M(BYTES) | M(FILETIME) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_WSTR, 0,
      NOTHING | SMALL_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(NUMERIC) | M(GUID) |
        M(BYTES),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(GUID) | M(BYTES),
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | DB_DATES | M(CY) | M(DATE) | M(BOOL) | M(VARIANT) | M(DECIMAL) |
        M(NUMERIC) | M(GUID) | M(BYTES) | M(FILETIME) | M(VARNUMERIC) | M(PROPVARIANT) },
    { DBTYPE_DBDATE, sizeof(DBDATE),
      NOTHING | STRINGS | M(DBDATE),
      NOTHING | STRINGS | DB_DATES | M(DATE) | M(VARIANT),
      NOTHING | STRINGS | DB_DATES | M(DATE) | M(VARIANT) | M(FILETIME) },
    { DBTYPE_DBTIME, sizeof(DBTIME),
      NOTHING | STRINGS | M(DBTIME),
      NOTHING | STRINGS | DB_DATES | M(DATE) | M(VARIANT),
      NOTHING | STRINGS | DB_DATES | M(DATE) | M(VARIANT) | M(FILETIME) },
    { DBTYPE_DBTIMESTAMP, sizeof(DBTIMESTAMP),
      NOTHING | STRINGS | M(DBTIMESTAMP),
      NOTHING | STRINGS | DB_DATES | M(DATE) | M(VARIANT),
      NOTHING | STRINGS | DB_DATES | M(DATE) | M(VARIANT) | M(FILETIME) },
    { DBTYPE_FILETIME, sizeof(FILETIME),
      0,
      0,
      NOTHING | BIG_INTS | STRINGS | DB_DATES | M(DATE) | M(VARIANT) | M(FILETIME) | M(PROPVARIANT) },
    { DBTYPE_VARNUMERIC, 0,
      0,
      0,
      NOTHING | SMALL_INTS | BIG_INTS | REALS | STRINGS | M(CY) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(NUMERIC) |
        M(VARNUMERIC) },
    { DBTYPE_IDISPATCH, sizeof(IDispatch *),
      NOTHING | OBJECTS | M(VARIANT),
      NOTHING | SMALL_INTS | REALS | OBJECTS | M(CY) | M(DATE) | M(BSTR) | M(BOOL) | M(VARIANT) | M(DECIMAL) | M(STR),
      ANYTHING },
    { DBTYPE_IUNKNOWN, sizeof(IUnknown *),
      NOTHING | OBJECTS | M(VARIANT),
      NOTHING | OBJECTS | M(VARIANT),
      NOTHING | OBJECTS | M(VARIANT) },
    { DBTYPE_PROPVARIANT, sizeof(PROPVARIANT),
      0,
      0,
      ANYTHING },
};

struct request
{
    enum type_index type;
    BOOL byref;
    void *dst;
    DBLENGTH max_len;
    DBLENGTH *len;
    DBLENGTH previous_len;
    DBSTATUS *status;
    BYTE precision;
    signed char scale;
    DBDATACONVERT flags;
    BOOL from_variant;
};

struct number
{
    UINT32 val[4];
    INT scale;
    BOOL negative;
};

struct digits
{
    BYTE digit[MAX_DIGITS];
    UINT count;
    INT scale;
    BOOL negative;
};

static enum type_index find_type(DBTYPE type)
{
    enum type_index i;

    for (i = 0; i < T_COUNT; i++)
        if (type_info[i].type == type) return i;
    return T_COUNT;
}

static HRESULT finish(struct request *req, HRESULT hr, DBSTATUS status)
{
    if (req->status) *req->status = status;
    return hr;
}

static HRESULT unsupported(struct request *req)
{
    return finish(req, DB_E_UNSUPPORTEDCONVERSION,
                  req->from_variant ? DBSTATUS_E_CANTCONVERTVALUE : DBSTATUS_E_BADACCESSOR);
}

static HRESULT cant_convert(struct request *req)
{
    return finish(req, DB_E_ERRORSOCCURRED, DBSTATUS_E_CANTCONVERTVALUE);
}

static HRESULT overflow(struct request *req)
{
    return finish(req, DB_E_ERRORSOCCURRED, DBSTATUS_E_DATAOVERFLOW);
}

static HRESULT data_overflow(struct request *req)
{
    return finish(req, DB_E_DATAOVERFLOW, DBSTATUS_E_DATAOVERFLOW);
}

static HRESULT sign_mismatch(struct request *req)
{
    return finish(req, DB_E_ERRORSOCCURRED, DBSTATUS_E_SIGNMISMATCH);
}

static HRESULT automation_error(struct request *req, HRESULT hr)
{
    if (hr == DISP_E_OVERFLOW) return data_overflow(req);
    return finish(req, hr, DBSTATUS_E_CANTCONVERTVALUE);
}

static void set_length(struct request *req, DBLENGTH len)
{
    if (req->len) *req->len = len;
}

static HRESULT without_length(struct request *req, HRESULT hr)
{
    if (FAILED(hr)) set_length(req, req->previous_len);
    return hr;
}

static HRESULT zero_length(struct request *req, HRESULT hr)
{
    if (FAILED(hr)) set_length(req, 0);
    return hr;
}

static HRESULT clear_on_failure(struct request *req, HRESULT hr)
{
    if (FAILED(hr) && req->dst && !(req->flags & DBDATACONVERT_SETDATABEHAVIOR))
        memset(req->dst, 0, type_info[req->type].size);
    return hr;
}

static HRESULT date_overflow(struct request *req)
{
    HRESULT hr = overflow(req);

    return (1u << req->type) & (VARIANTS | M(DATE)) ? without_length(req, hr) : hr;
}

static BOOL is_unsigned(enum type_index type)
{
    return type == T_UI1 || type == T_UI2 || type == T_UI4 || type == T_UI8;
}

static HRESULT write_fixed(struct request *req, const void *data)
{
    if (req->dst) memcpy(req->dst, data, type_info[req->type].size);
    return finish(req, S_OK, DBSTATUS_S_OK);
}

static void write_out_of_range(struct request *req, const void *data)
{
    if (!(req->flags & DBDATACONVERT_SETDATABEHAVIOR)) write_fixed(req, data);
}

static BOOL multiply_add(UINT32 *val, UINT count, UINT32 factor, UINT32 add)
{
    UINT64 carry = add;
    UINT i;

    for (i = 0; i < count; i++)
    {
        carry += (UINT64)val[i] * factor;
        val[i] = (UINT32)carry;
        carry >>= 32;
    }
    return !carry;
}

static UINT32 divide(UINT32 *val, UINT count, UINT32 divisor)
{
    UINT64 rest = 0;

    while (count--)
    {
        rest = (rest << 32) | val[count];
        val[count] = (UINT32)(rest / divisor);
        rest %= divisor;
    }
    return (UINT32)rest;
}

static BOOL is_zero(const struct number *num)
{
    return !(num->val[0] | num->val[1] | num->val[2] | num->val[3]);
}

static UINT count_digits(const struct number *num)
{
    struct number tmp = *num;
    UINT count = 0;

    while (!is_zero(&tmp))
    {
        divide(tmp.val, 4, 10);
        count++;
    }
    return count;
}

static BOOL set_scale(struct number *num, INT scale)
{
    if (is_zero(num)) num->scale = scale;
    while (num->scale < scale)
    {
        if (!multiply_add(num->val, 4, 10, 0)) return FALSE;
        num->scale++;
    }
    while (num->scale > scale)
    {
        divide(num->val, 4, 10);
        num->scale--;
        if (is_zero(num)) num->scale = scale;
    }
    return TRUE;
}

static void number_from_integer(ULONGLONG value, BOOL negative, struct number *num)
{
    memset(num, 0, sizeof(*num));
    num->val[0] = (UINT32)value;
    num->val[1] = (UINT32)(value >> 32);
    num->negative = negative;
}

static void number_from_decimal(const DECIMAL *dec, struct number *num)
{
    number_from_integer(dec->Lo64, dec->sign != 0, num);
    num->val[2] = dec->Hi32;
    num->scale = dec->scale;
}

static BOOL number_to_decimal(struct number num, DECIMAL *dec)
{
    if (num.scale < 0 && !set_scale(&num, 0)) return FALSE;
    if (num.scale > 28) set_scale(&num, 28);
    while (num.val[3])
    {
        if (num.scale < 9) return FALSE;
        set_scale(&num, num.scale - 9);
    }
    dec->wReserved = VT_DECIMAL;
    dec->scale = num.scale;
    dec->sign = num.negative ? DECIMAL_NEG : 0;
    dec->Hi32 = num.val[2];
    dec->Lo64 = num.val[0] | (ULONGLONG)num.val[1] << 32;
    return TRUE;
}

static BOOL number_from_varnumeric(const DB_NUMERIC *src, DBLENGTH len, struct number *num)
{
    DBLENGTH i, size = len > NUMERIC_HEADER ? len - NUMERIC_HEADER : 0;

    memset(num, 0, sizeof(*num));
    for (i = 0; i < size; i++)
    {
        if (i < sizeof(num->val)) num->val[i / 4] |= (UINT32)src->val[i] << (i % 4 * 8);
        else if (src->val[i]) return FALSE;
    }
    num->scale = (signed char)src->scale;
    num->negative = src->sign != 1;
    return TRUE;
}

static WCHAR *number_to_text(const struct number *number, WCHAR *buffer, UINT size)
{
    struct number num = *number;
    WCHAR *pos = buffer + size;
    INT i;

    *--pos = 0;
    for (i = num.scale; i < 0; i++) *--pos = '0';
    for (i = 0; !is_zero(&num) || i < num.scale; i++)
    {
        *--pos = '0' + divide(num.val, 4, 10);
        if (i + 1 == num.scale) *--pos = '.';
    }
    if (!*pos) *--pos = '0';
    if (num.negative) *--pos = '-';
    return pos;
}

static HRESULT parse_digits(const WCHAR *str, BOOL exponent, struct digits *digits)
{
    BOOL any = FALSE, point = FALSE, negative = FALSE;
    INT value = 0;

#define IS_BLANK(c) (exponent ? (c) == ' ' : iswspace(c))
#define IS_DIGIT(c) ((c) >= '0' && (c) <= '9')

    memset(digits, 0, sizeof(*digits));
    if (!str) return E_INVALIDARG;
    while (IS_BLANK(*str)) str++;
    if (*str == '-' || *str == '+') digits->negative = *str++ == '-';
    if (!*str) return E_INVALIDARG;

    for (;; str++)
    {
        if (*str == '.' && !point)
        {
            if (!exponent && !IS_DIGIT(str[1])) return DB_E_ERRORSOCCURRED;
            point = TRUE;
            continue;
        }
        if (!IS_DIGIT(*str)) break;
        any = TRUE;
        if (point) digits->scale++;
        if (!digits->count && *str == '0') continue;
        if (digits->count == MAX_DIGITS) return DB_E_DATAOVERFLOW;
        digits->digit[digits->count++] = *str - '0';
    }
    if (!any) return DB_E_ERRORSOCCURRED;

    if (exponent && (*str == 'e' || *str == 'E'))
    {
        do str++; while (*str == ' ');
        if (*str == '-' || *str == '+') negative = *str++ == '-';
        if (!IS_DIGIT(*str)) return DB_E_ERRORSOCCURRED;
        for (; IS_DIGIT(*str); str++)
            if (value < 10000) value = value * 10 + *str - '0';
    }
    while (IS_BLANK(*str)) str++;
    if (*str) return DB_E_ERRORSOCCURRED;
    if (value > MAX_DIGITS) return DB_E_DATAOVERFLOW;

    digits->scale += negative ? value : -value;
    while (digits->count && !digits->digit[digits->count - 1])
    {
        digits->count--;
        digits->scale--;
    }
    if (!digits->count) digits->scale = 0;
    if (digits->scale > 255 || digits->scale < -128) return DB_E_DATAOVERFLOW;
    return S_OK;

#undef IS_BLANK
#undef IS_DIGIT
}

static BOOL digits_to_number(const struct digits *digits, struct number *num)
{
    UINT i;

    memset(num, 0, sizeof(*num));
    for (i = 0; i < digits->count; i++)
        if (!multiply_add(num->val, 4, 10, digits->digit[i])) return FALSE;
    num->scale = digits->scale;
    num->negative = digits->negative;
    return num->scale >= 0 || set_scale(num, 0);
}

static HRESULT write_integer(struct request *req, ULONGLONG value, BOOL negative, HRESULT overflow_hr)
{
    UINT bits = type_info[req->type].size * 8;
    ULONGLONG limit;

    if (is_unsigned(req->type))
    {
        if (negative && value) return sign_mismatch(req);
        limit = ~0ull >> (64 - bits);
    }
    else
        limit = (1ull << (bits - 1)) - (negative ? 0 : 1);

    if (value > limit) return finish(req, overflow_hr, DBSTATUS_E_DATAOVERFLOW);
    if (negative) value = 0 - value;
    return write_fixed(req, &value);
}

static HRESULT number_to_int64(struct request *req, struct number num, HRESULT overflow_hr)
{
    UINT32 rest = 0;

    if (num.scale < 0 && !set_scale(&num, 0)) return finish(req, overflow_hr, DBSTATUS_E_DATAOVERFLOW);
    if (num.scale > 0)
    {
        set_scale(&num, 1);
        rest = divide(num.val, 4, 10);
        if (rest >= 5) multiply_add(num.val, 4, 1, 1);
    }
    if (num.val[2] || num.val[3])
        return is_unsigned(req->type) && num.negative ? sign_mismatch(req) : finish(req, overflow_hr, DBSTATUS_E_DATAOVERFLOW);
    if (is_unsigned(req->type) && num.negative && rest) return sign_mismatch(req);
    return write_integer(req, num.val[0] | (ULONGLONG)num.val[1] << 32, num.negative, overflow_hr);
}

static HRESULT text_to_int64(struct request *req, const WCHAR *str)
{
    struct digits digits;
    ULONGLONG value = 0;
    HRESULT hr;
    INT i, count;

    hr = parse_digits(str, FALSE, &digits);
    if (hr == E_INVALIDARG)
        return digits.negative && req->type == T_UI8 ? cant_convert(req) : write_integer(req, 0, FALSE, S_OK);
    if (hr == DB_E_DATAOVERFLOW) return overflow(req);
    if (FAILED(hr)) return cant_convert(req);
    if (req->type == T_UI8 && digits.negative) return sign_mismatch(req);

    count = (INT)digits.count - digits.scale;
    for (i = 0; i < count; i++)
    {
        UINT digit = i < digits.count ? digits.digit[i] : 0;

        if (value > (~0ull - digit) / 10) return overflow(req);
        value = value * 10 + digit;
    }
    if (count >= 0 && count < digits.count && digits.digit[count] >= 5 && !++value) return overflow(req);
    return write_integer(req, value, digits.negative, DB_E_ERRORSOCCURRED);
}

static HRESULT write_numeric(struct request *req, struct number num)
{
    DB_NUMERIC numeric;

    if (!set_scale(&num, req->scale) || count_digits(&num) > req->precision) return data_overflow(req);
    numeric.precision = req->precision;
    numeric.scale = req->scale;
    numeric.sign = !num.negative || is_zero(&num);
    memcpy(numeric.val, num.val, sizeof(numeric.val));
    return write_fixed(req, &numeric);
}

static HRESULT write_varnumeric_bytes(struct request *req, const void *data, DBLENGTH len)
{
    if (req->byref)
    {
        void *buffer = NULL;

        if (req->dst && !(buffer = CoTaskMemAlloc(len))) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        if (req->dst) *(void **)req->dst = memcpy(buffer, data, len);
    }
    else
    {
        if (req->dst && len > req->max_len) return cant_convert(req);
        if (req->dst) memcpy(req->dst, data, len);
    }
    set_length(req, len);
    return finish(req, S_OK, DBSTATUS_S_OK);
}

static HRESULT write_varnumeric(struct request *req, UINT precision, INT scale, BOOL negative, const void *mantissa,
                                UINT size)
{
    BYTE buffer[NUMERIC_HEADER + MAX_MANTISSA + 1];

    memcpy(buffer + NUMERIC_HEADER, mantissa, size);
    while (size > 1 && !buffer[NUMERIC_HEADER + size - 1]) size--;
    buffer[0] = precision;
    buffer[1] = scale;
    buffer[2] = !negative;
    return write_varnumeric_bytes(req, buffer, NUMERIC_HEADER + size);
}

static HRESULT write_number(struct request *req, struct number num)
{
    if (req->type == T_NUMERIC) return write_numeric(req, num);
    if (is_zero(&num))
    {
        num.scale = 1;
        num.negative = FALSE;
    }
    return write_varnumeric(req, max(count_digits(&num), 1), num.scale, num.negative, num.val, sizeof(num.val));
}

static HRESULT text_to_number(struct request *req, const WCHAR *str)
{
    UINT32 mantissa[(MAX_MANTISSA + 1) / 4] = { 0 };
    struct digits digits;
    struct number num;
    HRESULT hr;
    UINT i;

    hr = parse_digits(str, TRUE, &digits);
    if (hr == DB_E_DATAOVERFLOW) return data_overflow(req);
    if (FAILED(hr)) return finish(req, hr, DBSTATUS_E_CANTCONVERTVALUE);

    if (req->type == T_NUMERIC)
    {
        if (!digits_to_number(&digits, &num)) return cant_convert(req);
        if (num.scale > 127) return data_overflow(req);
        return write_numeric(req, num);
    }

    for (i = 0; i < digits.count; i++) multiply_add(mantissa, ARRAY_SIZE(mantissa), 10, digits.digit[i]);
    return write_varnumeric(req, max(max((INT)digits.count, digits.scale), 1), digits.scale, digits.negative, mantissa,
                            sizeof(mantissa));
}

static HRESULT write_decimal(struct request *req, const DECIMAL *src, BOOL reserved)
{
    DECIMAL dec = *src, *dst = req->dst;

    if (req->flags & DBDATACONVERT_DECIMALSCALE)
    {
        struct number num;

        number_from_decimal(src, &num);
        if (req->scale < 0 || req->scale > 28 || !set_scale(&num, req->scale) || num.val[3]) return data_overflow(req);
        number_to_decimal(num, &dec);
        dec.wReserved = src->wReserved;
    }
    if (dst)
    {
        if (!reserved) dec.wReserved = dst->wReserved;
        *dst = dec;
    }
    return finish(req, S_OK, DBSTATUS_S_OK);
}

static HRESULT write_text(struct request *req, const void *text, DBLENGTH count)
{
    UINT size = req->type == T_STR ? sizeof(char) : sizeof(WCHAR);
    DBLENGTH capacity = req->max_len / size, copy = count, i;
    DBSTATUS status = DBSTATUS_S_OK;
    void *dst = req->dst;

    if (count >= ~(DBLENGTH)0 / size) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
    set_length(req, count * size);
    if (!dst) return finish(req, S_OK, DBSTATUS_S_OK);

    if (req->byref)
    {
        if (!(dst = CoTaskMemAlloc((count + 1) * size))) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        *(void **)req->dst = dst;
    }
    else
    {
        if (!capacity) return overflow(req);
        if (count >= capacity)
        {
            if (req->flags & DBDATACONVERT_SETDATABEHAVIOR) return cant_convert(req);
            copy = capacity - 1;
            status = DBSTATUS_S_TRUNCATED;
        }
    }

    memcpy(dst, text, copy * size);
    if (!req->byref && status == DBSTATUS_S_OK && (req->flags & DBDATACONVERT_DSTISFIXEDLENGTH))
    {
        for (i = copy; i < capacity - 1; i++)
        {
            if (req->type == T_STR) ((char *)dst)[i] = ' ';
            else ((WCHAR *)dst)[i] = ' ';
        }
        copy = capacity - 1;
        set_length(req, copy * size);
    }
    if (req->type == T_STR) ((char *)dst)[copy] = 0;
    else ((WCHAR *)dst)[copy] = 0;
    return finish(req, S_OK, status);
}

static HRESULT write_string(struct request *req, const WCHAR *str, UINT count)
{
    HRESULT hr;
    char *text;
    INT len;

    if ((1u << req->type) & VARIANTS)
    {
        VARIANT var;

        VariantInit(&var);
        V_VT(&var) = VT_BSTR;
        if (!(V_BSTR(&var) = SysAllocStringLen(str, count))) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        if (!req->dst) SysFreeString(V_BSTR(&var));
        return write_fixed(req, &var);
    }
    if (req->type == T_BSTR)
    {
        BSTR bstr = SysAllocStringLen(str, count);

        if (!bstr) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        if (!req->dst) SysFreeString(bstr);
        return write_fixed(req, &bstr);
    }
    if (req->type == T_WSTR) return write_text(req, str, count);

    len = WideCharToMultiByte(CP_ACP, 0, str, count, NULL, 0, NULL, NULL);
    if (!(text = malloc(len + 1))) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
    WideCharToMultiByte(CP_ACP, 0, str, count, text, len, NULL, NULL);
    hr = write_text(req, text, len);
    free(text);
    return hr;
}

static HRESULT write_bytes(struct request *req, const void *data, DBLENGTH len, BOOL truncate)
{
    DBSTATUS status = DBSTATUS_S_OK;
    DBLENGTH copy = len;

    set_length(req, len);
    if (!req->dst) return finish(req, S_OK, DBSTATUS_S_OK);

    if (req->byref)
    {
        void *buffer = CoTaskMemAlloc(max(len, 1));

        if (!buffer) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        *(void **)req->dst = memcpy(buffer, data, len);
        return finish(req, S_OK, DBSTATUS_S_OK);
    }

    if (len > req->max_len)
    {
        if (!truncate) return overflow(req);
        if (req->flags & DBDATACONVERT_SETDATABEHAVIOR) return cant_convert(req);
        copy = req->max_len;
        status = DBSTATUS_S_TRUNCATED;
    }
    memcpy(req->dst, data, copy);
    if (req->flags & DBDATACONVERT_DSTISFIXEDLENGTH && copy < req->max_len)
    {
        memset((BYTE *)req->dst + copy, 0, req->max_len - copy);
        set_length(req, req->max_len);
    }
    return finish(req, S_OK, status);
}

static INT hex_digit(WCHAR c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static HRESULT text_to_bytes(struct request *req, const WCHAR *str, UINT count)
{
    BOOL partial;
    UINT used = count / 2, i;
    BYTE *bytes;
    HRESULT hr;

    set_length(req, count / 2);
    if (!req->dst) return finish(req, S_OK, DBSTATUS_S_OK);

    if (!req->byref && used > req->max_len) used = req->max_len;
    partial = !req->byref && !(req->flags & DBDATACONVERT_SETDATABEHAVIOR);
    for (i = 0; i < used; i++)
    {
        INT high = hex_digit(str[2 * i]), low = hex_digit(str[2 * i + 1]);

        if (high >= 0 && partial) ((BYTE *)req->dst)[i] = high << 4 | max(low, 0);
        if (high < 0 || low < 0) return cant_convert(req);
    }
    if (count % 2 && (req->flags & DBDATACONVERT_SETDATABEHAVIOR)) return cant_convert(req);

    if (!(bytes = calloc(1, count / 2 + 1))) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
    for (i = 0; i < used; i++) bytes[i] = hex_digit(str[2 * i]) << 4 | hex_digit(str[2 * i + 1]);
    if (count % 2) req->flags &= ~DBDATACONVERT_DSTISFIXEDLENGTH;
    hr = write_bytes(req, bytes, count / 2, TRUE);
    free(bytes);
    if (SUCCEEDED(hr) && count % 2) return finish(req, hr, DBSTATUS_S_TRUNCATED);
    return hr;
}

static HRESULT bytes_to_text(struct request *req, const BYTE *bytes, DBLENGTH len)
{
    static const WCHAR hex[] = L"0123456789ABCDEF";
    WCHAR *str;
    HRESULT hr;
    DBLENGTH i;

    if (len > INT_MAX / 4) return overflow(req);
    if (!(str = malloc((len * 2 + 1) * sizeof(WCHAR)))) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
    for (i = 0; i < len; i++)
    {
        str[2 * i] = hex[bytes[i] >> 4];
        str[2 * i + 1] = hex[bytes[i] & 15];
    }
    hr = write_string(req, str, len * 2);
    free(str);
    return hr;
}

static HRESULT real_to_text(struct request *req, double value, INT precision)
{
    INT exponent, count, decimals, len;
    char buffer[40], *mantissa_end;
    WCHAR str[64];

    if (!isfinite(value)) return req->type == T_BSTR ? without_length(req, overflow(req)) : overflow(req);

    snprintf(buffer, sizeof(buffer), "%.*e", precision - 1, value);
    buffer[buffer[0] == '-' ? 2 : 1] = '.';
    mantissa_end = strchr(buffer, 'e');
    exponent = atoi(mantissa_end + 1);
    while (mantissa_end[-1] == '0') mantissa_end--;
    if (mantissa_end[-1] == '.') mantissa_end--;
    *mantissa_end = 0;

    count = mantissa_end - buffer - (buffer[0] == '-');
    if (count > 1) count--;
    decimals = max(count - 1 - exponent, 0);

    if (exponent >= precision - 1 || decimals > precision + 1)
        len = swprintf(str, ARRAY_SIZE(str), L"%hsE%c%d", buffer, exponent < 0 ? '-' : '+', abs(exponent));
    else
    {
        len = swprintf(str, ARRAY_SIZE(str), L"%.*f", decimals, value);
        if (decimals) str[len - decimals - 1] = '.';
    }
    return write_string(req, str, len);
}

static BOOL is_valid_date(const DBTIMESTAMP *ts)
{
    static const BYTE days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    BOOL leap = !(ts->year % 4) && (ts->year % 100 || !(ts->year % 400));

    return ts->year >= 0 && ts->year <= 9999 && ts->month >= 1 && ts->month <= 12 && ts->day >= 1
        && ts->day <= days[ts->month - 1] + (leap && ts->month == 2);
}

static BOOL is_valid_time(const DBTIMESTAMP *ts)
{
    return ts->hour < 24 && ts->minute < 60 && ts->second < 60 && ts->fraction < 1000000000;
}

static void timestamp_to_systemtime(const DBTIMESTAMP *ts, SYSTEMTIME *st)
{
    memset(st, 0, sizeof(*st));
    st->wYear = ts->year;
    st->wMonth = ts->month;
    st->wDay = ts->day;
    st->wHour = ts->hour;
    st->wMinute = ts->minute;
    st->wSecond = ts->second;
}

static void systemtime_to_timestamp(const SYSTEMTIME *st, DBTIMESTAMP *ts)
{
    ts->year = st->wYear;
    ts->month = st->wMonth;
    ts->day = st->wDay;
    ts->hour = st->wHour;
    ts->minute = st->wMinute;
    ts->second = st->wSecond;
    ts->fraction = st->wMilliseconds * 1000000;
}

static BOOL timestamp_to_date(const DBTIMESTAMP *ts, DATE *date)
{
    double fraction = ts->fraction / 1000000 / 86400000.0;
    SYSTEMTIME st;

    if (ts->year < 100 || !is_valid_date(ts) || !is_valid_time(ts)) return FALSE;
    timestamp_to_systemtime(ts, &st);
    if (!SystemTimeToVariantTime(&st, date)) return FALSE;
    *date += *date < 0 ? -fraction : fraction;
    return TRUE;
}

static BOOL is_date_in_range(DATE date)
{
    return date > -657435.0 && date < 2958466.0;
}

static BOOL date_to_timestamp(DATE date, DBTIMESTAMP *ts)
{
    SYSTEMTIME st;

    if (!is_date_in_range(date) || !VariantTimeToSystemTime(date, &st) || st.wYear > 9999) return FALSE;
    st.wMilliseconds = 0;
    systemtime_to_timestamp(&st, ts);
    return TRUE;
}

static BOOL filetime_to_timestamp(const FILETIME *ft, DBTIMESTAMP *ts)
{
    SYSTEMTIME st;

    if (!FileTimeToSystemTime(ft, &st)) return FALSE;
    systemtime_to_timestamp(&st, ts);
    return TRUE;
}

static HRESULT write_timestamp(struct request *req, const DBTIMESTAMP *ts)
{
    WCHAR str[64];
    INT len;

    switch (req->type)
    {
    case T_DBDATE:
    {
        DBDATE date = { ts->year, ts->month, ts->day };
        return write_fixed(req, &date);
    }
    case T_DBTIME:
    {
        DBTIME time = { ts->hour, ts->minute, ts->second };
        return write_fixed(req, &time);
    }
    case T_DBTIMESTAMP:
        return write_fixed(req, ts);
    case T_DATE:
    {
        DATE date;

        if (!timestamp_to_date(ts, &date)) return date_overflow(req);
        return write_fixed(req, &date);
    }
    case T_VARIANT:
    case T_PROPVARIANT:
    {
        VARIANT var;

        VariantInit(&var);
        V_VT(&var) = VT_DATE;
        if (!timestamp_to_date(ts, &V_DATE(&var))) return date_overflow(req);
        return write_fixed(req, &var);
    }
    case T_FILETIME:
    {
        ULARGE_INTEGER time;
        SYSTEMTIME st;
        FILETIME ft;

        timestamp_to_systemtime(ts, &st);
        if (ts->year < 1601 || !is_valid_date(ts) || !is_valid_time(ts) || !SystemTimeToFileTime(&st, &ft))
            return overflow(req);
        time.u.LowPart = ft.dwLowDateTime;
        time.u.HighPart = ft.dwHighDateTime;
        time.QuadPart += ts->fraction / 1000000 * 10000;
        ft.dwLowDateTime = time.u.LowPart;
        ft.dwHighDateTime = time.u.HighPart;
        return write_fixed(req, &ft);
    }
    default:
        len = swprintf(str, ARRAY_SIZE(str), L"%04d-%02u-%02u %02u:%02u:%02u", ts->year, ts->month, ts->day,
                       ts->hour, ts->minute, ts->second);
        if (ts->fraction) len += swprintf(str + len, ARRAY_SIZE(str) - len, L".%09lu", ts->fraction);
        return write_string(req, str, len);
    }
}

static HRESULT date_to_any(struct request *req, DATE date)
{
    DBTIMESTAMP ts;

    if (!date_to_timestamp(date, &ts)) return overflow(req);
    return write_timestamp(req, &ts);
}

static HRESULT filetime_to_any(struct request *req, const FILETIME *ft)
{
    LONGLONG value = ft->dwLowDateTime | (LONGLONG)ft->dwHighDateTime << 32;
    DBTIMESTAMP ts;
    WCHAR str[64];
    INT len;

    if (req->type == T_FILETIME) return write_fixed(req, ft);
    if (req->type == T_I8) return write_fixed(req, &value);
    if (req->type == T_UI8) return value < 0 ? sign_mismatch(req) : write_fixed(req, &value);

    if (!filetime_to_timestamp(ft, &ts))
        return req->type == T_BSTR ? without_length(req, overflow(req)) : date_overflow(req);
    if ((1u << req->type) & STRINGS)
    {
        len = swprintf(str, ARRAY_SIZE(str), L"%05d-%02u-%02u %02u:%02u:%02u", ts.year, ts.month, ts.day, ts.hour,
                       ts.minute, ts.second);
        if (ts.fraction) len += swprintf(str + len, ARRAY_SIZE(str) - len, L".%03lu", ts.fraction / 1000000);
        return write_string(req, str, len);
    }
    if (req->type != T_DBTIME && ts.year > 9999) return date_overflow(req);
    if (req->type != T_DBTIMESTAMP) ts.fraction = 0;
    return write_timestamp(req, &ts);
}

static BOOL parse_field(const WCHAR **str, UINT max_count, UINT *value)
{
    UINT count = 0;

    for (*value = 0; **str >= '0' && **str <= '9'; (*str)++, count++)
    {
        if (count == max_count) return FALSE;
        *value = *value * 10 + **str - '0';
    }
    return count != 0;
}

static BOOL parse_time(const WCHAR *str, DBTIMESTAMP *ts, INT *fraction_digits)
{
    UINT hour, minute, second = 0, fraction = 0;
    INT count = -1;

    if (!parse_field(&str, 2, &hour) || *str++ != ':' || !parse_field(&str, 2, &minute)) return FALSE;
    if (*str == ':')
    {
        str++;
        if (!parse_field(&str, 2, &second)) return FALSE;
        if (*str == '.')
        {
            for (count = 0, str++; *str >= '0' && *str <= '9'; str++, count++)
                if (count < 9) fraction = fraction * 10 + *str - '0';
        }
    }
    while (*str == ' ') str++;
    if (*str) return FALSE;

    *fraction_digits = count;
    for (count = max(count, 0); count < 9; count++) fraction *= 10;
    ts->hour = hour;
    ts->minute = minute;
    ts->second = second;
    ts->fraction = fraction;
    return is_valid_time(ts);
}

static BOOL parse_timestamp(const WCHAR *str, enum type_index type, DBTIMESTAMP *ts, INT *fraction_digits)
{
    UINT year, month, day;
    const WCHAR *start;

    memset(ts, 0, sizeof(*ts));
    *fraction_digits = -1;
    while (*str == ' ') str++;
    start = str;
    if (!parse_field(&str, 4, &year) || str - start != 4 || *str++ != '-' || !parse_field(&str, 2, &month)
        || *str++ != '-' || !parse_field(&str, 2, &day))
        return FALSE;
    if (year < 100 && type != T_DBDATE) return FALSE;
    ts->year = year;
    ts->month = month;
    ts->day = day;
    if (!is_valid_date(ts)) return FALSE;
    if (!*str) return TRUE;
    if (*str != ' ') return FALSE;
    if (type == T_DBDATE) return TRUE;
    while (*str == ' ') str++;
    return !*str || parse_time(str, ts, fraction_digits);
}

static HRESULT text_to_date(struct request *req, const WCHAR *str)
{
    INT fraction_digits;
    DBTIMESTAMP ts;
    HRESULT hr;
    DATE date;

    if (!str) str = L"";
    if (!parse_timestamp(str, req->type, &ts, &fraction_digits))
    {
        hr = VarDateFromStr(str, LOCALE_USER_DEFAULT, 0, &date);
        if (FAILED(hr)) return automation_error(req, hr);
        if (req->type == T_DATE) return write_fixed(req, &date);
        if (!date_to_timestamp(date, &ts)) return cant_convert(req);
    }

    if ((req->type == T_DBTIME && fraction_digits >= 0) || (req->type == T_FILETIME && fraction_digits > 7)
        || (req->type == T_DBTIMESTAMP && fraction_digits > 9))
        return automation_error(req, DISP_E_TYPEMISMATCH);
    if (req->type == T_FILETIME && ts.year < 1601) return cant_convert(req);
    return write_timestamp(req, &ts);
}

static HRESULT write_automation(struct request *req, VARIANT *var)
{
    static const VARTYPE variant_types[] =
    {
        VT_EMPTY, VT_NULL, VT_I1, VT_I2, VT_I4, VT_I8, VT_UI1, VT_UI2, VT_UI4, VT_UI8, VT_R4, VT_R8, VT_CY, VT_DATE,
        VT_BSTR, VT_ERROR, VT_BOOL, VT_VARIANT, VT_DECIMAL
    };
    VARIANT result;
    HRESULT hr;

    VariantInit(&result);
    hr = VariantChangeTypeEx(&result, var, LOCALE_USER_DEFAULT, 0, variant_types[req->type]);
    if (FAILED(hr)) return automation_error(req, hr);
    if (req->type == T_DECIMAL)
    {
        struct number num;

        number_from_decimal(&V_DECIMAL(&result), &num);
        number_to_decimal(num, &V_DECIMAL(&result));
        return write_decimal(req, &V_DECIMAL(&result), V_VT(var) == VT_BSTR);
    }
    return write_fixed(req, &V_I8(&result));
}

static HRESULT number_to_any(struct request *req, const struct number *num, BOOL reserved)
{
    WCHAR buffer[192], *str;
    VARIANT var;

    switch (req->type)
    {
    case T_NUMERIC:
        return clear_on_failure(req, write_numeric(req, *num));
    case T_VARNUMERIC:
        return write_number(req, *num);
    case T_I8:
    case T_UI8:
        return number_to_int64(req, *num, num->scale && !number_to_decimal(*num, &V_DECIMAL(&var))
                               ? DB_E_DATAOVERFLOW : DB_E_ERRORSOCCURRED);
    case T_BSTR:
    case T_STR:
    case T_WSTR:
        str = number_to_text(num, buffer, ARRAY_SIZE(buffer));
        return write_string(req, str, wcslen(str));
    case T_R4:
    case T_R8:
    {
        struct number integer = *num;
        double value;

        integer.scale = 0;
        str = number_to_text(&integer, buffer, ARRAY_SIZE(buffer) - 8);
        swprintf(str + wcslen(str), 8, L"e%d", -num->scale);
        value = wcstod(str, NULL);
        if (req->type == T_R8) return write_fixed(req, &value);
        if (fabs(value) > FLT_MAX) return data_overflow(req);
        V_R4(&var) = value;
        return write_fixed(req, &V_R4(&var));
    }
    default:
        break;
    }

    VariantInit(&var);
    if (!number_to_decimal(*num, &V_DECIMAL(&var))) return without_length(req, overflow(req));
    V_VT(&var) = VT_DECIMAL;
    if ((1u << req->type) & VARIANTS) return write_fixed(req, &var);
    if (req->type == T_DECIMAL) return write_decimal(req, &V_DECIMAL(&var), reserved);
    if (is_unsigned(req->type) && num->negative && !is_zero(num)) return without_length(req, sign_mismatch(req));
    return zero_length(req, write_automation(req, &var));
}

static BOOL text_to_currency(BSTR str, const NUMPARSE *parsed, const BYTE *digits, CY *cy)
{
    INT i, kept = parsed->cDig + parsed->nPwr10 + 4, end = min(kept, parsed->cDig);
    BOOL negative = (parsed->dwOutFlags & NUMPRS_NEG) != 0;
    UINT32 value[3] = { 0 };
    ULONGLONG total;
    LONGLONG wide;
    LONG integer;

    if (parsed->nBaseShift)
    {
        if (SUCCEEDED(VarI4FromStr(str, LOCALE_USER_DEFAULT, 0, &integer))) wide = integer;
        else if (FAILED(VarI8FromStr(str, LOCALE_USER_DEFAULT, 0, &wide))) return FALSE;
        if (wide > MAXLONGLONG / 10000 || wide < -(MAXLONGLONG / 10000)) return FALSE;
        cy->int64 = wide * 10000;
        return TRUE;
    }

    if (kept > 19) return FALSE;
    for (i = 0; i < kept; i++) multiply_add(value, ARRAY_SIZE(value), 10, i < end ? digits[i] : 0);
    if (kept >= 0 && kept < parsed->cDig && digits[kept] >= 5)
    {
        for (i = kept + 1; i < parsed->cDig && !digits[i]; i++);
        if (digits[kept] > 5 || i < parsed->cDig || (value[0] & 1)) multiply_add(value, ARRAY_SIZE(value), 1, 1);
    }
    total = value[0] | (ULONGLONG)value[1] << 32;
    if (value[2] || total > (ULONGLONG)MAXLONGLONG + negative) return FALSE;
    cy->int64 = negative ? 0 - total : total;
    return TRUE;
}

static BOOL text_to_real(const NUMPARSE *parsed, const BYTE *digits, double *value)
{
    WCHAR buffer[MAX_PARSED_DIGITS + 16], *pos = buffer;
    INT i;

    if (parsed->nBaseShift) return FALSE;
    if (parsed->dwOutFlags & NUMPRS_NEG) *pos++ = '-';
    for (i = 0; i < parsed->cDig; i++) *pos++ = '0' + digits[i];
    swprintf(pos, buffer + ARRAY_SIZE(buffer) - pos, L"e%d", parsed->nPwr10);
    *value = wcstod(buffer, NULL);
    return *value != 0.0 && !isinf(*value);
}

static HRESULT text_to_any(struct request *req, BSTR str)
{
    NUMPARSE parsed = { MAX_PARSED_DIGITS, NUMPRS_STD };
    BYTE digits[MAX_PARSED_DIGITS];
    UINT count = SysStringLen(str);
    double value;
    VARIANT var;
    HRESULT hr;

    if ((1u << req->type) & (STRINGS | VARIANTS)) return write_string(req, str, count);
    if (req->type == T_BYTES) return text_to_bytes(req, str, count);
    if (!req->dst) return finish(req, S_OK, DBSTATUS_S_OK);
    if ((1u << req->type) & (DB_DATES | M(DATE) | M(FILETIME))) return text_to_date(req, str);

    switch (req->type)
    {
    case T_I8:
    case T_UI8:
        return clear_on_failure(req, text_to_int64(req, str));
    case T_NUMERIC:
        return clear_on_failure(req, text_to_number(req, str));
    case T_VARNUMERIC:
        return text_to_number(req, str);
    case T_GUID:
    {
        GUID guid;

        if (!count || !*str) return finish(req, CO_E_CLASSSTRING, DBSTATUS_E_CANTCONVERTVALUE);
        if (FAILED(CLSIDFromString(str, &guid)) || *str != '{')
            return clear_on_failure(req, finish(req, CO_E_CLASSSTRING, DBSTATUS_E_CANTCONVERTVALUE));
        return write_fixed(req, &guid);
    }
    case T_ERROR:
        return unsupported(req);
    default:
        break;
    }

    if (SUCCEEDED(VarParseNumFromStr(str, LOCALE_USER_DEFAULT, 0, &parsed, digits)))
    {
        if (req->type == T_CY && text_to_currency(str, &parsed, digits, &V_CY(&var))) return write_fixed(req, &V_CY(&var));
        if (req->type == T_R8 && text_to_real(&parsed, digits, &value)) return write_fixed(req, &value);
    }

    V_VT(&var) = VT_BSTR;
    V_BSTR(&var) = str;
    hr = write_automation(req, &var);
    if (hr == S_OK && req->type == T_DECIMAL && (parsed.dwOutFlags & NUMPRS_NEG)) ((DECIMAL *)req->dst)->sign = DECIMAL_NEG;
    if (hr == DB_E_DATAOVERFLOW && is_unsigned(req->type))
    {
        while (iswspace(*str)) str++;
        if (*str == '-') return sign_mismatch(req);
    }
    return hr;
}

static HRESULT date_number_to_any(struct request *req, VARIANT *var)
{
    DBTIMESTAMP ts;
    VARIANT date;
    HRESULT hr;

    VariantInit(&date);
    V_DATE(&date) = 0;
    hr = VariantChangeTypeEx(&date, var, LOCALE_USER_DEFAULT, 0, VT_DATE);
    if (FAILED(hr) && req->type != T_DATE) return zero_length(req, automation_error(req, hr));
    if (FAILED(hr))
    {
        if (V_VT(var) == VT_R8) write_out_of_range(req, &V_R8(var));
        return hr == DISP_E_OVERFLOW ? overflow(req) : automation_error(req, hr);
    }
    if (req->type == T_DATE)
    {
        if (is_date_in_range(V_DATE(&date))) return write_fixed(req, &V_DATE(&date));
        write_out_of_range(req, &V_DATE(&date));
        return overflow(req);
    }
    if (!date_to_timestamp(V_DATE(&date), &ts)) return zero_length(req, data_overflow(req));
    return write_timestamp(req, &ts);
}

static HRESULT integer_to_any(struct request *req, enum type_index src_type, const void *src)
{
    UINT size = type_info[src_type].size;
    ULONGLONG value = 0;
    BOOL negative = FALSE;
    struct number num;
    VARIANT var;
    HRESULT hr;

    memcpy(&value, src, size);
    if (!is_unsigned(src_type) && value >> (size * 8 - 1))
    {
        if (size < 8) value |= ~0ull << (size * 8);
        value = 0 - value;
        negative = TRUE;
    }

    if (src_type == T_BOOL && (1u << req->type) & (SMALL_INTS | BIG_INTS))
    {
        if (negative) value = 0 - value;
        return write_fixed(req, &value);
    }
    if ((1u << req->type) & (SMALL_INTS | BIG_INTS))
    {
        UINT dst_size = type_info[req->type].size;

        hr = write_integer(req, value, negative, size < 8 && size > dst_size ? DB_E_DATAOVERFLOW : DB_E_ERRORSOCCURRED);
        if (size < 8 && (size == dst_size || req->type == T_UI8 || (src_type == T_I2 && req->type == T_UI4)))
            return without_length(req, hr);
        return hr;
    }
    if (req->type == T_BYTES) return write_bytes(req, src, size, FALSE);
    if (req->type == T_FILETIME)
    {
        if (!negative && !(value >> 63)) return write_fixed(req, src);
        write_out_of_range(req, src);
        return overflow(req);
    }
    if (src_type == T_BOOL && (req->type == T_BOOL)) return write_fixed(req, src);
    if (src_type == T_BOOL && (1u << req->type) & STRINGS)
        return value ? write_string(req, L"True", 4) : write_string(req, L"False", 5);

    number_from_integer(value, negative, &num);
    if (req->type == T_NUMERIC || req->type == T_VARNUMERIC) return write_number(req, num);

    VariantInit(&var);
    if ((1u << req->type) & VARIANTS && size < 8)
    {
        memcpy(&V_I8(&var), src, size);
        V_VT(&var) = type_info[src_type].type;
        return write_fixed(req, &var);
    }
    number_to_decimal(num, &V_DECIMAL(&var));
    V_VT(&var) = VT_DECIMAL;
    if ((1u << req->type) & VARIANTS) return write_fixed(req, &var);
    if ((1u << req->type) & STRINGS)
    {
        WCHAR buffer[64], *str = number_to_text(&num, buffer, ARRAY_SIZE(buffer));
        return write_string(req, str, wcslen(str));
    }
    if ((1u << req->type) & (DB_DATES | M(DATE))) return date_number_to_any(req, &var);
    return write_automation(req, &var);
}

static BOOL number_from_real(double value, INT precision, struct number *num)
{
    char buffer[40], *pos;
    INT exponent;

    memset(num, 0, sizeof(*num));
    if (!isfinite(value)) return FALSE;

    snprintf(buffer, sizeof(buffer), "%.*e", precision - 1, value);
    exponent = atoi(strchr(buffer, 'e') + 1);
    if (exponent < -28) return TRUE;
    if (exponent + 28 < precision - 1)
    {
        precision = exponent + 29;
        snprintf(buffer, sizeof(buffer), "%.*e", precision - 1, value);
        exponent = atoi(strchr(buffer, 'e') + 1);
    }

    for (pos = buffer; *pos != 'e'; pos++)
        if (*pos >= '0' && *pos <= '9') multiply_add(num->val, 4, 10, *pos - '0');
    num->scale = precision - 1 - exponent;
    num->negative = value < 0.0;
    while (num->scale > 0)
    {
        struct number tmp = *num;

        if (divide(tmp.val, 4, 10)) break;
        tmp.scale--;
        *num = tmp;
    }
    return num->scale >= 0 || (exponent < 29 && set_scale(num, 0) && !num->val[3]);
}

static double round_date(double date)
{
    double day = date < 0.0 ? ceil(date) : floor(date), seconds = floor(fabs(date - day) * 86400.0 + 0.5);

    if (seconds >= 86400.0)
    {
        if (day < LAST_AUTOMATION_DAY) return day + 1.0;
        seconds = 86399.0;
    }
    return date < 0.0 ? day - seconds / 86400.0 : day + seconds / 86400.0;
}

static HRESULT real_to_any(struct request *req, enum type_index src_type, VARIANT *var)
{
    struct number num;
    double value;
    DECIMAL dec;
    HRESULT hr;

    switch (src_type)
    {
    case T_R4: value = V_R4(var); break;
    case T_CY: value = V_CY(var).int64; break;
    case T_DECIMAL: value = V_DECIMAL(var).sign ? -1.0 : 1.0; break;
    default: value = V_R8(var); break;
    }

    if ((1u << req->type) & VARIANTS) return write_fixed(req, var);
    if (src_type == T_DECIMAL && V_DECIMAL(var).scale > 28
        && !((1u << req->type) & (BIG_INTS | M(NUMERIC) | M(VARNUMERIC))))
    {
        hr = finish(req, E_INVALIDARG, DBSTATUS_E_CANTCONVERTVALUE);
        if ((1u << req->type) & DB_DATES) return zero_length(req, hr);
        return req->type == T_BSTR ? without_length(req, hr) : hr;
    }
    if ((1u << req->type) & STRINGS)
    {
        BSTR str;

        if (src_type == T_R4 || src_type == T_R8) return real_to_text(req, value, src_type == T_R4 ? 8 : 17);
        if (src_type == T_CY) hr = VarBstrFromCy(V_CY(var), LOCALE_USER_DEFAULT, 0, &str);
        else if (src_type == T_DATE) hr = VarBstrFromDate(round_date(V_DATE(var)), LOCALE_USER_DEFAULT, 0, &str);
        else hr = VarBstrFromDec(&V_DECIMAL(var), LOCALE_USER_DEFAULT, 0, &str);
        if (FAILED(hr))
        {
            hr = finish(req, hr, DBSTATUS_E_CANTCONVERTVALUE);
            return req->type == T_BSTR ? without_length(req, hr) : hr;
        }
        hr = write_string(req, str, SysStringLen(str));
        SysFreeString(str);
        return hr;
    }
    if (src_type == T_DATE)
    {
        if (req->type == T_DATE) return write_fixed(req, &V_DATE(var));
        if ((1u << req->type) & (DB_DATES | M(FILETIME))) return date_to_any(req, V_DATE(var));
    }
    if ((1u << req->type) & (DB_DATES | M(DATE))) return date_number_to_any(req, var);
    if (req->type == T_BOOL && src_type != T_DECIMAL)
    {
        VARIANT_BOOL result = value != 0.0 ? VARIANT_TRUE : VARIANT_FALSE;
        return write_fixed(req, &result);
    }

    if (isnan(value))
    {
        if (req->type == src_type || req->type == T_R8 || req->type == T_DATE)
            return write_fixed(req, req->type == T_R4 ? (void *)&V_R4(var) : &value);
        hr = data_overflow(req);
        return req->type == T_NUMERIC || req->type == T_VARNUMERIC ? zero_length(req, hr) : hr;
    }

    if ((1u << req->type) & (BIG_INTS | M(NUMERIC) | M(VARNUMERIC) | M(DECIMAL)))
    {
        if (src_type == T_DECIMAL) number_from_decimal(&V_DECIMAL(var), &num);
        else if (src_type == T_CY)
        {
            LONGLONG cy = V_CY(var).int64;

            number_from_integer(cy < 0 ? 0 - (ULONGLONG)cy : cy, cy < 0, &num);
            num.scale = 4;
        }
        else if (!number_from_real(value, src_type == T_R4 ? 7 : 15, &num))
        {
            if (value < 0.0 && req->type == T_UI8) return without_length(req, sign_mismatch(req));
            hr = data_overflow(req);
            return req->type == T_NUMERIC || req->type == T_VARNUMERIC ? zero_length(req, hr) : hr;
        }

        if ((1u << req->type) & BIG_INTS)
        {
            hr = number_to_int64(req, num, number_to_decimal(num, &dec) ? DB_E_ERRORSOCCURRED : DB_E_DATAOVERFLOW);
            return value < 0.0 && req->type == T_UI8 && src_type != T_DECIMAL ? without_length(req, hr) : hr;
        }
        if (req->type != T_DECIMAL)
        {
            hr = write_number(req, num);
            return hr == DB_E_DATAOVERFLOW && (src_type == T_R4 || src_type == T_R8) ? zero_length(req, hr) : hr;
        }
        number_to_decimal(num, &dec);
        return write_decimal(req, &dec, FALSE);
    }
    if (is_unsigned(req->type) && value < 0.0)
    {
        if (src_type != T_DECIMAL) return sign_mismatch(req);
        number_from_decimal(&V_DECIMAL(var), &num);
        if (!is_zero(&num)) return sign_mismatch(req);
    }
    return write_automation(req, var);
}

static HRESULT bytes_to_any(struct request *req, const BYTE *bytes, DBLENGTH len)
{
    if ((1u << req->type) & STRINGS) return bytes_to_text(req, bytes, len);
    if (req->type == T_BYTES) return write_bytes(req, bytes, len, TRUE);
    if (req->type == T_VARIANT)
    {
        VARIANT var;

        VariantInit(&var);
        V_VT(&var) = VT_ARRAY | VT_UI1;
        if (len > MAXLONG || !(V_ARRAY(&var) = SafeArrayCreateVector(VT_UI1, 0, len)))
            return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        memcpy(V_ARRAY(&var)->pvData, bytes, len);
        if (!req->dst) SafeArrayDestroy(V_ARRAY(&var));
        return write_fixed(req, &var);
    }
    if (req->type == T_PROPVARIANT)
    {
        PROPVARIANT prop;

        PropVariantInit(&prop);
        prop.vt = VT_BLOB;
        prop.blob.cbSize = len;
        if (len > MAXLONG || !(prop.blob.pBlobData = CoTaskMemAlloc(max(len, 1))))
            return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        memcpy(prop.blob.pBlobData, bytes, len);
        if (!req->dst) CoTaskMemFree(prop.blob.pBlobData);
        return write_fixed(req, &prop);
    }
    if (len < type_info[req->type].size) return cant_convert(req);
    return write_fixed(req, bytes);
}

static HRESULT object_to_object(struct request *req, IUnknown *unknown)
{
    void *result = NULL;
    HRESULT hr = S_OK;

    if (unknown)
        hr = IUnknown_QueryInterface(unknown, req->type == T_IDISPATCH ? &IID_IDispatch : &IID_IUnknown, &result);
    if (!req->dst && result) IUnknown_Release((IUnknown *)result);
    write_fixed(req, &result);
    return FAILED(hr) ? finish(req, hr, DBSTATUS_E_CANTCONVERTVALUE) : hr;
}

static HRESULT array_to_any(struct request *req, VARTYPE vt, SAFEARRAY *array, BOOL to_variant)
{
    VARIANT var;
    HRESULT hr;

    VariantInit(&var);
    hr = SafeArrayCopy(array, &V_ARRAY(&var));
    if (FAILED(hr)) return finish(req, hr, DBSTATUS_E_CANTCREATE);
    V_VT(&var) = vt;
    if (!req->dst) SafeArrayDestroy(V_ARRAY(&var));
    if (to_variant)
    {
        set_length(req, sizeof(VARIANT));
        return write_fixed(req, &var);
    }
    if (req->dst) *(SAFEARRAY **)req->dst = V_ARRAY(&var);
    set_length(req, sizeof(SAFEARRAY *));
    return finish(req, S_OK, DBSTATUS_S_OK);
}

static HRESULT convert_value(struct request *req, enum type_index src_type, const void *src, DBLENGTH src_len);

static HRESULT convert_variant(struct request *req, const VARIANT *src, BOOL blob, BOOL default_value)
{
    enum type_index src_type;
    VARIANT var;
    HRESULT hr;

    req->from_variant = TRUE;
    if (V_VT(src) == VT_NULL && req->type != T_VARIANT && req->type != T_PROPVARIANT)
        return finish(req, S_OK, DBSTATUS_S_ISNULL);

    if (blob && V_VT(src) == VT_BLOB)
    {
        const PROPVARIANT *prop = (const PROPVARIANT *)src;

        src_type = T_BYTES;
        if (!((type_info[src_type].version_2_00 >> req->type) & 1)) return unsupported(req);
        if (type_info[req->type].size) set_length(req, type_info[req->type].size);
        return convert_value(req, src_type, prop->blob.pBlobData, prop->blob.cbSize);
    }

    if ((1u << req->type) & VARIANTS)
    {
        VariantInit(&var);
        if (req->dst && FAILED(hr = VariantCopy(&var, src))) return finish(req, hr, DBSTATUS_E_CANTCONVERTVALUE);
        set_length(req, sizeof(VARIANT));
        write_fixed(req, &var);
        return finish(req, S_OK, V_VT(src) == VT_NULL ? DBSTATUS_S_ISNULL : DBSTATUS_S_OK);
    }

    VariantInit(&var);
    if (V_VT(src) & VT_BYREF)
    {
        VARTYPE vt = V_VT(src) & ~VT_BYREF;

        if (!V_BYREF(src)) return finish(req, E_FAIL, DBSTATUS_E_UNAVAILABLE);
        if (vt == VT_VARIANT)
        {
            if (V_VT(V_VARIANTREF(src)) & VT_BYREF) return unsupported(req);
            return convert_variant(req, V_VARIANTREF(src), blob, default_value);
        }
        if (vt == VT_DECIMAL) V_DECIMAL(&var) = *V_DECIMALREF(src);
        else if (vt & VT_ARRAY) V_ARRAY(&var) = *V_ARRAYREF(src);
        else
        {
            src_type = find_type(vt);
            if (src_type == T_COUNT) return unsupported(req);
            memcpy(&V_I8(&var), V_BYREF(src), min(type_info[src_type].size, sizeof(V_I8(&var))));
        }
        V_VT(&var) = vt;
        src = &var;
    }

    if (V_VT(src) & VT_ARRAY)
    {
        SAFEARRAY *array = V_ARRAY(src);
        LONG lower, upper;
        void *data;

        if (req->type != T_BYTES && req->type != T_GUID) return unsupported(req);
        if (V_VT(src) != (VT_ARRAY | VT_UI1))
        {
            set_length(req, 0);
            return automation_error(req, DISP_E_TYPEMISMATCH);
        }
        if (!array || SafeArrayGetDim(array) != 1) return automation_error(req, DISP_E_TYPEMISMATCH);
        if (FAILED(hr = SafeArrayGetLBound(array, 1, &lower)) || FAILED(hr = SafeArrayGetUBound(array, 1, &upper))
            || FAILED(hr = SafeArrayAccessData(array, &data)))
            return automation_error(req, hr);
        if (type_info[req->type].size) set_length(req, type_info[req->type].size);
        hr = convert_value(req, T_BYTES, data, (DBLENGTH)(upper - lower) + 1);
        SafeArrayUnaccessData(array);
        return FAILED(hr) && req->type == T_GUID ? automation_error(req, CO_E_CLASSSTRING) : hr;
    }

    if (V_VT(src) == VT_DISPATCH && !((1u << req->type) & (OBJECTS | NOTHING)))
    {
        DISPPARAMS params = { 0 };
        VARIANT result;

        if (!V_DISPATCH(src) || default_value)
        {
            set_length(req, 0);
            return automation_error(req, DISP_E_TYPEMISMATCH);
        }
        VariantInit(&result);
        hr = IDispatch_Invoke(V_DISPATCH(src), DISPID_VALUE, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET,
                              &params, &result, NULL, NULL);
        if (FAILED(hr)) return finish(req, hr, DBSTATUS_E_CANTCONVERTVALUE);
        hr = convert_variant(req, &result, FALSE, TRUE);
        VariantClear(&result);
        return hr;
    }

    src_type = V_VT(src) == VT_INT ? T_I4 : V_VT(src) == VT_UINT ? T_UI4 : find_type(V_VT(src));
    if (src_type == T_IDISPATCH || src_type == T_IUNKNOWN)
    {
        if ((1u << req->type) & OBJECTS) set_length(req, sizeof(void *));
        return convert_value(req, src_type, &V_UNKNOWN(src), 0);
    }
    if (src_type == T_COUNT || src_type == T_VARIANT || src_type > T_DECIMAL) return unsupported(req);

    if (req->type == T_BYTES && src_type != T_I4 && src_type != T_UI4 && src_type != T_BSTR)
    {
        set_length(req, 0);
        return automation_error(req, DISP_E_TYPEMISMATCH);
    }
    if (req->type == T_GUID && src_type != T_EMPTY && src_type != T_BSTR)
    {
        set_length(req, src_type == T_ERROR ? 0 : sizeof(GUID));
        if (src_type == T_ERROR) return finish(req, DISP_E_TYPEMISMATCH, DBSTATUS_E_CANTCONVERTVALUE);
        return clear_on_failure(req, finish(req, CO_E_CLASSSTRING, DBSTATUS_E_CANTCONVERTVALUE));
    }
    if (!((type_info[src_type].version_2_00 >> req->type) & 1)
        || (req->type == T_VARNUMERIC && (src_type == T_I8 || src_type == T_UI8 || src_type == T_EMPTY))
        || (req->type == T_FILETIME && src_type == T_EMPTY))
        return unsupported(req);

    if (type_info[req->type].size) set_length(req, type_info[req->type].size);
    return convert_value(req, src_type, src_type == T_DECIMAL ? (const void *)&V_DECIMAL(src) : &V_I8(src), 0);
}

static HRESULT convert_value(struct request *req, enum type_index src_type, const void *src, DBLENGTH src_len)
{
    VARIANT var;
    HRESULT hr;
    BSTR str;

    if ((1u << req->type) & NOTHING && src_type != T_VARIANT && src_type != T_PROPVARIANT)
    {
        set_length(req, 0);
        return finish(req, S_OK, DBSTATUS_S_OK);
    }

    VariantInit(&var);
    switch (src_type)
    {
    case T_EMPTY:
    {
        static const DBTIMESTAMP zero_date = { 1899, 12, 30 };
        DECLSPEC_ALIGN(8) BYTE zero[max(sizeof(VARIANT), sizeof(DB_NUMERIC))] = { 0 };

        if ((1u << req->type) & STRINGS) return write_string(req, L"", 0);
        if (req->type == T_DBTIMESTAMP) return write_fixed(req, &zero_date);
        if (req->type == T_NUMERIC) zero[0] = 1;
        if (req->type == T_DECIMAL) return write_decimal(req, (const DECIMAL *)zero, FALSE);
        return write_fixed(req, zero);
    }
    case T_NULL:
        V_VT(&var) = VT_NULL;
        return write_fixed(req, &var);
    case T_I1:
    case T_I2:
    case T_I4:
    case T_I8:
    case T_UI1:
    case T_UI2:
    case T_UI4:
    case T_UI8:
    case T_BOOL:
        return integer_to_any(req, src_type, src);
    case T_ERROR:
    {
        WCHAR buffer[16];

        if (req->type == T_ERROR) return write_fixed(req, src);
        V_VT(&var) = VT_ERROR;
        V_ERROR(&var) = *(const SCODE *)src;
        if ((1u << req->type) & VARIANTS) return write_fixed(req, &var);
        return write_string(req, buffer, swprintf(buffer, ARRAY_SIZE(buffer), L"%ld", V_ERROR(&var)));
    }
    case T_R4:
    case T_R8:
    case T_CY:
    case T_DATE:
        memcpy(&V_I8(&var), src, type_info[src_type].size);
        V_VT(&var) = type_info[src_type].type;
        return real_to_any(req, src_type, &var);
    case T_DECIMAL:
        V_DECIMAL(&var) = *(const DECIMAL *)src;
        if (req->type == T_DECIMAL) return write_decimal(req, &V_DECIMAL(&var), TRUE);
        V_VT(&var) = VT_DECIMAL;
        return real_to_any(req, src_type, &var);
    case T_NUMERIC:
    case T_VARNUMERIC:
    {
        struct number num;

        if (src_type == T_NUMERIC) src_len = sizeof(DB_NUMERIC);
        if (src_len <= NUMERIC_HEADER) return cant_convert(req);
        if (req->type == T_VARNUMERIC)
        {
            DBLENGTH len = req->byref || !req->dst ? src_len : min(src_len, req->max_len), i;

            for (i = len; i < src_len; i++)
                if (((const BYTE *)src)[i]) return cant_convert(req);
            if (len <= NUMERIC_HEADER) return cant_convert(req);
            return write_varnumeric_bytes(req, src, len);
        }
        if (!number_from_varnumeric(src, src_len, &num)) return overflow(req);
        return number_to_any(req, &num, TRUE);
    }
    case T_BSTR:
        return text_to_any(req, *(BSTR *)src);
    case T_WSTR:
        if (src_len / sizeof(WCHAR) > INT_MAX || !(str = SysAllocStringLen(src, src_len / sizeof(WCHAR))))
            return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        hr = text_to_any(req, str);
        SysFreeString(str);
        return hr;
    case T_STR:
    {
        INT count;

        if (req->type == T_STR) return write_text(req, src, src_len);
        if (src_len > INT_MAX) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        count = MultiByteToWideChar(CP_ACP, 0, src, src_len, NULL, 0);
        if (!(str = SysAllocStringLen(NULL, count))) return finish(req, E_OUTOFMEMORY, DBSTATUS_E_CANTCREATE);
        MultiByteToWideChar(CP_ACP, 0, src, src_len, str, count);
        hr = req->type == T_WSTR ? write_string(req, str, wcslen(str)) : text_to_any(req, str);
        SysFreeString(str);
        return hr;
    }
    case T_GUID:
    {
        WCHAR buffer[39];

        if (req->type == T_GUID) return write_fixed(req, src);
        if (req->type == T_BYTES) return write_bytes(req, src, sizeof(GUID), FALSE);
        StringFromGUID2(src, buffer, ARRAY_SIZE(buffer));
        return write_string(req, buffer, ARRAY_SIZE(buffer) - 1);
    }
    case T_BYTES:
        return bytes_to_any(req, src, src_len);
    case T_DBDATE:
    {
        const DBDATE *date = src;
        DBTIMESTAMP ts = { date->year, date->month, date->day };

        if (req->type == T_DBDATE) return write_fixed(req, src);
        if ((1u << req->type) & STRINGS)
        {
            WCHAR buffer[32];
            return write_string(req, buffer, swprintf(buffer, ARRAY_SIZE(buffer), L"%04d-%02u-%02u", date->year,
                                                      date->month, date->day));
        }
        if (!is_valid_date(&ts)) return date_overflow(req);
        return write_timestamp(req, &ts);
    }
    case T_DBTIME:
    {
        const DBTIME *time = src;
        DBTIMESTAMP ts;
        SYSTEMTIME st;

        if (req->type == T_DBTIME) return write_fixed(req, src);
        if ((1u << req->type) & STRINGS)
        {
            WCHAR buffer[32];
            return write_string(req, buffer, swprintf(buffer, ARRAY_SIZE(buffer), L"%02u:%02u:%02u", time->hour,
                                                      time->minute, time->second));
        }
        GetLocalTime(&st);
        systemtime_to_timestamp(&st, &ts);
        ts.hour = time->hour;
        ts.minute = time->minute;
        ts.second = time->second;
        ts.fraction = 0;
        if (!is_valid_time(&ts)) return req->type == T_FILETIME ? overflow(req) : without_length(req, overflow(req));
        return write_timestamp(req, &ts);
    }
    case T_DBTIMESTAMP:
        if (!((1u << req->type) & (STRINGS | M(DBTIMESTAMP))) && (!is_valid_date(src) || !is_valid_time(src)))
            return date_overflow(req);
        return write_timestamp(req, src);
    case T_FILETIME:
        return filetime_to_any(req, src);
    case T_IDISPATCH:
    case T_IUNKNOWN:
        if (req->type == T_IDISPATCH || req->type == T_IUNKNOWN) return object_to_object(req, *(IUnknown **)src);
        V_VT(&var) = type_info[src_type].type;
        V_UNKNOWN(&var) = *(IUnknown **)src;
        if (src_type == T_IUNKNOWN && !((1u << req->type) & VARIANTS))
        {
            if (req->type != T_BYTES && req->type != T_GUID) return unsupported(req);
            set_length(req, 0);
            return automation_error(req, DISP_E_TYPEMISMATCH);
        }
        return convert_variant(req, &var, FALSE, FALSE);
    case T_VARIANT:
    case T_PROPVARIANT:
        return convert_variant(req, src, src_type == T_PROPVARIANT, FALSE);
    default:
        return unsupported(req);
    }
}

typedef struct
{
    IDataConvert IDataConvert_iface;
    IDCInfo IDCInfo_iface;
    IUnknown *marshaler;
    LONG ref;
    UINT version;
} convert;

static inline convert *impl_from_IDataConvert(IDataConvert *iface)
{
    return CONTAINING_RECORD(iface, convert, IDataConvert_iface);
}

static inline convert *impl_from_IDCInfo(IDCInfo *iface)
{
    return CONTAINING_RECORD(iface, convert, IDCInfo_iface);
}

static HRESULT WINAPI convert_QueryInterface(IDataConvert *iface, REFIID riid, void **obj)
{
    convert *This = impl_from_IDataConvert(iface);

    TRACE("(%p)->(%s, %p)\n", This, debugstr_guid(riid), obj);

    if (!obj) return E_INVALIDARG;
    *obj = NULL;

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDataConvert)) *obj = iface;
    else if (IsEqualIID(riid, &IID_IDCInfo)) *obj = &This->IDCInfo_iface;
    else if (IsEqualIID(riid, &IID_IMarshal)) return IUnknown_QueryInterface(This->marshaler, riid, obj);
    else return E_NOINTERFACE;

    IDataConvert_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI convert_AddRef(IDataConvert *iface)
{
    convert *This = impl_from_IDataConvert(iface);

    return InterlockedIncrement(&This->ref);
}

static ULONG WINAPI convert_Release(IDataConvert *iface)
{
    convert *This = impl_from_IDataConvert(iface);
    LONG ref = InterlockedDecrement(&This->ref);

    if (!ref)
    {
        IUnknown_Release(This->marshaler);
        free(This);
    }
    return ref;
}

static HRESULT WINAPI convert_DataConvert(IDataConvert *iface, DBTYPE src_type, DBTYPE dst_type, DBLENGTH src_len,
                                          DBLENGTH *dst_len, void *src, void *dst, DBLENGTH dst_max_len,
                                          DBSTATUS src_status, DBSTATUS *dst_status, BYTE precision, BYTE scale,
                                          DBDATACONVERT flags)
{
    struct request req = { 0 };
    enum type_index type;
    UINT supported;

    TRACE("(%p)->(%d, %d, %Id, %p, %p, %p, %Id, %ld, %p, %d, %d, %lx)\n", iface, src_type, dst_type, src_len, dst_len,
          src, dst, dst_max_len, src_status, dst_status, precision, scale, flags);

    type = find_type(src_type & ~(DBTYPE_BYREF | DBTYPE_ARRAY));
    req.type = find_type(dst_type & ~(DBTYPE_BYREF | DBTYPE_ARRAY));
    req.byref = (dst_type & DBTYPE_BYREF) != 0;
    req.dst = dst;
    req.max_len = dst_max_len;
    req.len = dst_len;
    req.previous_len = dst_len ? *dst_len : 0;
    req.status = dst_status;
    req.precision = precision;
    req.scale = scale;
    req.flags = flags;

    if (src_status == DBSTATUS_S_ISNULL || src_status == DBSTATUS_S_DEFAULT)
    {
        set_length(&req, 0);
        if (src_status == DBSTATUS_S_ISNULL && dst && dst_type == DBTYPE_VARIANT)
        {
            VariantInit(dst);
            V_VT((VARIANT *)dst) = VT_NULL;
        }
        return finish(&req, S_OK, src_status);
    }

    if (!src) return finish(&req, E_FAIL, DBSTATUS_E_UNAVAILABLE);
    if (type != T_EMPTY && type != T_NULL)
    {
        if (src_type & DBTYPE_BYREF) src = *(void **)src;
        if (!src) return finish(&req, E_FAIL, DBSTATUS_E_UNAVAILABLE);
    }
    if (type == T_COUNT || req.type == T_COUNT) return unsupported(&req);

    if ((src_type | dst_type) & DBTYPE_ARRAY)
    {
        VARIANT *var = src;

        if ((src_type | dst_type) & DBTYPE_BYREF) return unsupported(&req);
        if (src_type & DBTYPE_ARRAY && (dst_type == DBTYPE_VARIANT || dst_type == src_type))
        {
            if ((1u << type) & AUTOMATION) return array_to_any(&req, src_type, *(SAFEARRAY **)src, dst_type == DBTYPE_VARIANT);
        }
        else if (src_type == DBTYPE_VARIANT)
        {
            req.from_variant = TRUE;
            if (V_VT(var) == dst_type) return array_to_any(&req, dst_type, V_ARRAY(var), FALSE);
        }
        return unsupported(&req);
    }

    supported = type_info[type].version_2_00;
    if (type == T_EMPTY) supported &= ~(M(FILETIME) | M(VARNUMERIC));
    if (type == T_NULL) supported &= ~M(FILETIME);
    if (!((supported >> req.type) & 1)) return unsupported(&req);
    if (req.byref && !((1u << req.type) & (M(STR) | M(WSTR) | M(BYTES) | M(VARNUMERIC)))) return unsupported(&req);

    if ((flags & DBDATACONVERT_LENGTHFROMNTS) && type == T_STR) src_len = strlen(src);
    if ((flags & DBDATACONVERT_LENGTHFROMNTS) && type == T_WSTR) src_len = wcslen(src) * sizeof(WCHAR);

    if (type != T_VARIANT && type != T_PROPVARIANT && type != T_IDISPATCH
        && type_info[req.type].size)
        set_length(&req, type_info[req.type].size);
    if (type == T_IDISPATCH && (1u << req.type) & OBJECTS) set_length(&req, sizeof(void *));
    return convert_value(&req, type, src, src_len);
}

static UINT library_version = VERSION_1_10;

static BOOL is_known_type(DBTYPE type, UINT version)
{
    type &= ~(DBTYPE_BYREF | DBTYPE_ARRAY | DBTYPE_VECTOR | DBTYPE_RESERVED);
    if (version >= VERSION_2_00) return TRUE;
    return type <= DBTYPE_DECIMAL || (type >= DBTYPE_I1 && type <= DBTYPE_UI8)
        || (type >= DBTYPE_FILETIME && type <= DBTYPE_VARNUMERIC);
}

static BOOL is_supported(DBTYPE src_type, DBTYPE dst_type, UINT version)
{
    enum type_index src, dst;
    UINT supported;

    if ((src_type | dst_type) & (DBTYPE_VECTOR | DBTYPE_RESERVED)) return FALSE;
    if ((src_type & DBTYPE_ARRAY && src_type & DBTYPE_BYREF) || (dst_type & DBTYPE_ARRAY && dst_type & DBTYPE_BYREF))
        return FALSE;

    src = find_type(src_type & ~(DBTYPE_BYREF | DBTYPE_ARRAY));
    dst = find_type(dst_type & ~(DBTYPE_BYREF | DBTYPE_ARRAY));
    if (src == T_COUNT || dst == T_COUNT) return FALSE;

    if (src_type & DBTYPE_ARRAY)
        return (1u << src) & AUTOMATION && (dst_type == DBTYPE_VARIANT || dst_type == src_type);
    if (dst_type & DBTYPE_ARRAY) return (1u << dst) & AUTOMATION && (src == T_VARIANT || src == T_IDISPATCH);
    if (dst_type & DBTYPE_BYREF && !((1u << dst) & (M(STR) | M(WSTR) | M(BYTES) | M(VARNUMERIC)))) return FALSE;

    if (version >= VERSION_2_00) supported = type_info[src].version_2_00;
    else if (version >= VERSION_1_50) supported = type_info[src].version_1_50;
    else supported = type_info[src].version_1_10;
    return (supported >> dst) & 1;
}

static UINT get_version(const convert *This)
{
    return This->version ? This->version : library_version;
}

static HRESULT WINAPI convert_CanConvert(IDataConvert *iface, DBTYPE src_type, DBTYPE dst_type)
{
    convert *This = impl_from_IDataConvert(iface);

    TRACE("(%p)->(%d, %d)\n", This, src_type, dst_type);

    if (!is_known_type(src_type, get_version(This)) || !is_known_type(dst_type, get_version(This))) return E_INVALIDARG;
    return is_supported(src_type, dst_type, get_version(This)) ? S_OK : S_FALSE;
}

static HRESULT WINAPI convert_GetConversionSize(IDataConvert *iface, DBTYPE src_type, DBTYPE dst_type,
                                                DBLENGTH *src_len, DBLENGTH *dst_len, void *src)
{
    convert *This = impl_from_IDataConvert(iface);
    enum type_index type, dst;
    const WCHAR *str = NULL;
    DBLENGTH count, terminator = 1;

    TRACE("(%p)->(%d, %d, %p, %p, %p)\n", This, src_type, dst_type, src_len, dst_len, src);

    if (!dst_len) return E_INVALIDARG;
    if (!is_supported(src_type, dst_type, get_version(This)))
    {
        *dst_len = 0;
        return DB_E_UNSUPPORTEDCONVERSION;
    }
    if (dst_type & (DBTYPE_BYREF | DBTYPE_ARRAY))
    {
        *dst_len = sizeof(void *);
        return S_OK;
    }

    dst = find_type(dst_type);
    if (dst == T_VARNUMERIC)
    {
        *dst_len = sizeof(DB_NUMERIC);
        return S_OK;
    }
    if (dst != T_STR && dst != T_WSTR && dst != T_BYTES)
    {
        *dst_len = type_info[dst].size;
        return S_OK;
    }

    type = find_type(src_type & ~DBTYPE_BYREF);
    if (src && (src_type & DBTYPE_BYREF)) src = *(void **)src;

    switch (type)
    {
    case T_VARIANT:
        if (src && V_VT((VARIANT *)src) == (VT_VARIANT | VT_BYREF)) src = V_VARIANTREF((VARIANT *)src);
        if (!src || (V_VT((VARIANT *)src) == VT_DISPATCH && !V_DISPATCH((VARIANT *)src))) return E_INVALIDARG;
        if (dst == T_BYTES && V_VT((VARIANT *)src) == (VT_ARRAY | VT_UI1) && V_ARRAY((VARIANT *)src))
        {
            *dst_len = V_ARRAY((VARIANT *)src)->rgsabound[0].cElements;
            return S_OK;
        }
        if (V_VT((VARIANT *)src) == (VT_BSTR | VT_BYREF)) str = V_BSTRREF((VARIANT *)src) ? *V_BSTRREF((VARIANT *)src) : NULL;
        else if (V_VT((VARIANT *)src) == VT_BSTR) str = V_BSTR((VARIANT *)src);
        else
        {
            *dst_len = DEFAULT_TEXT_SIZE;
            return S_OK;
        }
        if (!str) return E_INVALIDARG;
        count = SysStringLen((BSTR)str);
        break;
    case T_BSTR:
        if (!src || !(str = *(BSTR *)src)) return E_INVALIDARG;
        if (src_len)
        {
            count = SysStringLen((BSTR)str);
            *src_len = count * sizeof(WCHAR);
        }
        else
        {
            count = wcslen(str);
            terminator = 2;
        }
        break;
    case T_WSTR:
        if (src_len) count = *src_len / sizeof(WCHAR);
        else
        {
            if (!src) return E_INVALIDARG;
            count = wcslen(src);
            terminator = 2;
        }
        str = src;
        break;
    case T_STR:
        if (!src_len && !src) return E_INVALIDARG;
        count = src_len ? *src_len : strlen(src);
        break;
    case T_BYTES:
        count = src_len ? *src_len : 0;
        *dst_len = dst == T_BYTES ? count : dst == T_STR ? count * 2 + 1 : (count * 2 + 1) * sizeof(WCHAR);
        return S_OK;
    default:
        *dst_len = DEFAULT_TEXT_SIZE;
        return S_OK;
    }

    if (dst == T_BYTES) *dst_len = count / 2;
    else if (dst == T_WSTR) *dst_len = (count + 1) * sizeof(WCHAR);
    else if (!str) *dst_len = count + (type == T_WSTR && !src ? count : 0) + 1;
    else *dst_len = WideCharToMultiByte(CP_ACP, 0, str, count, NULL, 0, NULL, NULL) + terminator;
    return S_OK;
}

static const IDataConvertVtbl convert_vtbl =
{
    convert_QueryInterface,
    convert_AddRef,
    convert_Release,
    convert_DataConvert,
    convert_CanConvert,
    convert_GetConversionSize
};

static HRESULT WINAPI dcinfo_QueryInterface(IDCInfo *iface, REFIID riid, void **obj)
{
    return IDataConvert_QueryInterface(&impl_from_IDCInfo(iface)->IDataConvert_iface, riid, obj);
}

static ULONG WINAPI dcinfo_AddRef(IDCInfo *iface)
{
    return IDataConvert_AddRef(&impl_from_IDCInfo(iface)->IDataConvert_iface);
}

static ULONG WINAPI dcinfo_Release(IDCInfo *iface)
{
    return IDataConvert_Release(&impl_from_IDCInfo(iface)->IDataConvert_iface);
}

static HRESULT WINAPI dcinfo_GetInfo(IDCInfo *iface, ULONG num, DCINFOTYPE types[], DCINFO **info_ptr)
{
    convert *This = impl_from_IDCInfo(iface);
    DCINFO *infos;
    ULONG i;

    TRACE("(%p)->(%lu, %p, %p)\n", This, num, types, info_ptr);

    if (info_ptr) *info_ptr = NULL;
    if (!num || !types) return E_INVALIDARG;
    if (!info_ptr) return S_OK;

    if (num > ULONG_MAX / sizeof(*infos) || !(infos = CoTaskMemAlloc(num * sizeof(*infos)))) return E_OUTOFMEMORY;
    for (i = 0; i < num; i++)
    {
        infos[i].eInfoType = types[i];
        VariantInit(&infos[i].vData);
        if (types[i] != DCINFOTYPE_VERSION) continue;
        V_VT(&infos[i].vData) = VT_UI4;
        V_UI4(&infos[i].vData) = library_version;
    }
    *info_ptr = infos;
    return S_OK;
}

static HRESULT WINAPI dcinfo_SetInfo(IDCInfo *iface, ULONG num, DCINFO info[])
{
    convert *This = impl_from_IDCInfo(iface);
    HRESULT hr = S_OK;
    ULONG i;

    TRACE("(%p)->(%lu, %p)\n", This, num, info);

    if (num && !info) return E_INVALIDARG;
    for (i = 0; i < num; i++)
    {
        if (info[i].eInfoType != DCINFOTYPE_VERSION) continue;
        if (V_VT(&info[i].vData) == VT_UI4) library_version = V_UI4(&info[i].vData);
        else hr = DB_S_ERRORSOCCURRED;
    }
    return hr;
}

static const IDCInfoVtbl dcinfo_vtbl =
{
    dcinfo_QueryInterface,
    dcinfo_AddRef,
    dcinfo_Release,
    dcinfo_GetInfo,
    dcinfo_SetInfo
};

static HRESULT create_convert(IUnknown *outer, UINT version, void **obj)
{
    convert *This;
    HRESULT hr;

    TRACE("(%p, %p)\n", outer, obj);

    *obj = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;

    if (!(This = malloc(sizeof(*This)))) return E_OUTOFMEMORY;
    This->IDataConvert_iface.lpVtbl = &convert_vtbl;
    This->IDCInfo_iface.lpVtbl = &dcinfo_vtbl;
    This->ref = 1;
    This->version = version;

    hr = CoCreateFreeThreadedMarshaler((IUnknown *)&This->IDataConvert_iface, &This->marshaler);
    if (FAILED(hr))
    {
        free(This);
        return hr;
    }
    *obj = &This->IDataConvert_iface;
    return S_OK;
}

HRESULT create_oledb_convert(IUnknown *outer, void **obj)
{
    return create_convert(outer, 0, obj);
}

HRESULT create_rowset_convert(void **obj)
{
    return create_convert(NULL, VERSION_2_00, obj);
}
