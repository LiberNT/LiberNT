/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The kernel load options a boot entry's settings turn into
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../bootloader/winload/options.c"

#undef printf
int printf(const char *, ...);

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

static ULONG SetElement;
static BOOLEAN SetValue;

BOOLEAN BcdGetDevice(PBCD_OBJECT Object, ULONG Element, PBCD_DEVICE Device)
{
    RtlZeroMemory(Device, sizeof(*Device));
    return TRUE;
}

BOOLEAN BcdGetString(PBCD_OBJECT Object, ULONG Element, PWSTR Buffer, ULONG Chars)
{
    if (Element != BcdOSLoaderString_SystemRoot)
        return FALSE;
    RtlCopyMemory(Buffer, L"\\Windows", sizeof(L"\\Windows"));
    return TRUE;
}

BOOLEAN BcdGetInteger(PBCD_OBJECT Object, ULONG Element, PULONGLONG Value)
{
    return FALSE;
}

BOOLEAN BcdGetBoolean(PBCD_OBJECT Object, ULONG Element, PBOOLEAN Value)
{
    *Value = SetValue;
    return Element == SetElement;
}

static PCWSTR Read(ULONG Element, BOOLEAN Value)
{
    static OSL_PARAMETERS Parameters;
    static BM_ENTRY Entry;

    SetElement = Element;
    SetValue = Value;
    RtlZeroMemory(&Entry, sizeof(Entry));
    CHECK(OslGetParameters(&Entry, &Parameters));
    return Parameters.LoadOptions;
}

int main(void)
{
    CHECK(!wcscmp(Read(0, TRUE), L""));
    CHECK(!wcscmp(Read(0x16000048, TRUE), L" DISABLE_INTEGRITY_CHECKS"));
    CHECK(!wcscmp(Read(0x16000048, FALSE), L""));
    CHECK(!wcscmp(Read(0x26000022, TRUE), L" MININT"));

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
