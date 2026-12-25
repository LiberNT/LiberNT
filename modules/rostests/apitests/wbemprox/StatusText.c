/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the texts of the WMI status codes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static const struct
{
    HRESULT Status;
    HRESULT Result;
    const WCHAR *Text;
    const WCHAR *Facility;
} Texts[] =
{
    { S_OK, S_OK, L"The operation completed successfully.", L"<Null>" },
    { 0x00040001, S_OK, L"Already exists", L"WMI" },
    { 0x0004000a, WBEM_E_FAILED, NULL, L"Interface" },
    { 0x80041001, S_OK, L"Generic failure", L"WMI" },
    { 0x80041002, S_OK, L"Not found", L"WMI" },
    { 0x80041010, S_OK, L"Invalid class", L"WMI" },
    { 0x8004104a, WBEM_E_FAILED, NULL, L"Interface" },
    { 0x80041058, S_OK, L"Unparsable query.", L"WMI" },
    { 0x80042002, S_OK, L"'WITHIN' clause must be used in this query due to lack of event providers", L"WMI" },
    { 0x80042004, WBEM_E_FAILED, NULL, L"Interface" },
    { 0x80070005, S_OK, L"Access is denied.", L"Win32" }
};

START_TEST(StatusText)
{
    IWbemStatusCodeText *Codes = NULL;
    WCHAR Expected[128];
    BSTR Text;
    ULONG i;

    ok_hex(WmiInitialize(), S_OK);
    ok_hex(CoCreateInstance(&CLSID_WbemStatusCodeText, NULL, CLSCTX_INPROC_SERVER, &IID_IWbemStatusCodeText,
                            (void **)&Codes), S_OK);
    if (!Codes)
        return;
    for (i = 0; i < _countof(Texts); i++)
    {
        winetest_push_context("%08lx", Texts[i].Status);
        _snwprintf(Expected, _countof(Expected), L"%ls\r\n", Texts[i].Text ? Texts[i].Text : L"");
        Text = NULL;
        ok_hex(IWbemStatusCodeText_GetErrorCodeText(Codes, Texts[i].Status, 0, 0, &Text), Texts[i].Result);
        ok(Texts[i].Text ? Text && !wcscmp(Text, Expected) : !Text, "Text '%ls'\n", Text ? Text : L"(null)");
        SysFreeString(Text);
        _snwprintf(Expected, _countof(Expected), L"%ls ", Texts[i].Text ? Texts[i].Text : L"");
        Text = NULL;
        ok_hex(IWbemStatusCodeText_GetErrorCodeText(Codes, Texts[i].Status, 0, WBEMSTATUS_FORMAT_NO_NEWLINE, &Text),
               Texts[i].Result);
        ok(Texts[i].Text ? Text && !wcscmp(Text, Expected) : !Text, "One line '%ls'\n", Text ? Text : L"(null)");
        SysFreeString(Text);
        Text = NULL;
        ok_hex(IWbemStatusCodeText_GetFacilityCodeText(Codes, Texts[i].Status, 0, 0, &Text), S_OK);
        ok(Text && !wcscmp(Text, Texts[i].Facility), "Facility '%ls'\n", Text ? Text : L"(null)");
        SysFreeString(Text);
        winetest_pop_context();
    }
    Text = NULL;
    ok_hex(IWbemStatusCodeText_GetErrorCodeText(Codes, WBEM_E_NOT_FOUND, 0x409, 0, &Text), WBEM_E_INVALID_PARAMETER);
    ok(!Text, "A text for a locale\n");
    ok_hex(IWbemStatusCodeText_GetErrorCodeText(Codes, WBEM_E_NOT_FOUND, 0, 2, &Text), WBEM_E_INVALID_PARAMETER);
    ok(!Text, "A text for an unknown flag\n");
    IWbemStatusCodeText_Release(Codes);
}
