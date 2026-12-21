/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACPI namespace identifiers consumed by NTOS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include <hostcheck.h>
#include <stdarg.h>
#include <wchar.h>

unsigned int HostChecks, HostCheckFailures;

typedef uint32_t ULONG;
typedef unsigned long long ULONGLONG;
typedef wchar_t *PWSTR;
typedef size_t SIZE_T;
typedef uint8_t BOOLEAN, UCHAR;
#define RtlUlongByteSwap __builtin_bswap32
#define NT_SUCCESS(s) ((s) >= 0)
#define TRUE 1
#define FALSE 0

static int
RtlStringCchPrintfW(PWSTR Text, SIZE_T Capacity, const wchar_t *Format, ...)
{
    int Length;
    va_list Args;
    va_start(Args, Format);
    if (!wcscmp(Format, L"%I64X"))
        Format = L"%llX";
    Length = vswprintf(Text, Capacity, Format, Args);
    va_end(Args);
    return Length;
}

#include "id.h"

int main(void)
{
    wchar_t Id[32] = {0};
    AML_VALUE Value = {AmlInteger, 0, {0x080ad041}};
    AML_VALUE Package = {AmlPackage, 1, {.Items = &Value}};

    HOST_CHECK(LbpId(&Value, Id, 32, TRUE) && !wcscmp(Id, L"PNP0A08"));
    HOST_CHECK(LbpId(&Package, Id, 32, TRUE) && !wcscmp(Id, L"PNP0A08"));
    HOST_CHECK(!LbpId(&Value, Id, 7, TRUE));
    Value.Number = 0x1122334455667788ULL;
    HOST_CHECK(LbpId(&Value, Id, 32, FALSE) && !wcscmp(Id, L"1122334455667788"));
    Value.Kind = AmlString;
    Value.Bytes = (uint8_t *)"ACPI0007";
    Value.Size = 9;
    HOST_CHECK(LbpId(&Value, Id, 9, TRUE) && !wcscmp(Id, L"ACPI0007"));
    HOST_CHECK(!LbpId(&Value, Id, 8, TRUE));
    Value.Bytes = (uint8_t *)"BAD/NAME";
    HOST_CHECK(!LbpId(&Value, Id, 32, TRUE));
    Value.Size = 0;
    HOST_CHECK(!LbpId(&Value, Id, 32, TRUE));
    Package.Size = 0;
    HOST_CHECK(!LbpId(&Package, Id, 32, TRUE));
    return HOST_CHECK_DONE();
}
