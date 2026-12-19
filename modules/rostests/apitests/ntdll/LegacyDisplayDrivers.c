/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the VGA and VESA display drivers are not installed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static NTSTATUS
QueryFile(PCWSTR Name)
{
    FILE_BASIC_INFORMATION Information;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING NameString;

    RtlInitUnicodeString(&NameString, Name);
    InitializeObjectAttributes(&ObjectAttributes, &NameString, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtQueryAttributesFile(&ObjectAttributes, &Information);
}

START_TEST(LegacyDisplayDrivers)
{
    ok_hex(QueryFile(L"\\SystemRoot\\System32\\drivers\\videoprt.sys"), STATUS_SUCCESS);
    ok_hex(QueryFile(L"\\SystemRoot\\System32\\drivers\\vga.sys"), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_hex(QueryFile(L"\\SystemRoot\\System32\\drivers\\vgapnp.sys"), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_hex(QueryFile(L"\\SystemRoot\\System32\\drivers\\bochsmp.sys"), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_hex(QueryFile(L"\\SystemRoot\\System32\\vgaddi.dll"), STATUS_OBJECT_NAME_NOT_FOUND);
}
