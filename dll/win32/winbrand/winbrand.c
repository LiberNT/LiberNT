/*
 * PROJECT:     LiberNT branding
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System branding formatter
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <windows.h>
#include <wchar.h>

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    return TRUE;
}

static BOOL format_branding(const WCHAR *format, const WCHAR *product, WCHAR *output, SIZE_T *count)
{
    const struct
    {
        const WCHAR *token;
        const WCHAR *text;
    } values[] =
    {
        { L"%WINDOWS_LONG%", product },
        { L"%WINDOWS_PRODUCT%", product },
        { L"%WINDOWS_SHORT%", L"LiberNT" },
        { L"%WINDOWS_GENERIC%", L"LiberNT" },
    };
    SIZE_T written = 0;

    while (*format)
    {
        const WCHAR *text = format;
        SIZE_T consumed = 1, length = 1;
        unsigned int i;

        if (*format == L'%')
        {
            for (i = 0; i < ARRAYSIZE(values); ++i)
            {
                SIZE_T token_length = wcslen(values[i].token);

                if (wcsncmp(format, values[i].token, token_length))
                    continue;

                consumed = token_length;
                text = values[i].text;
                length = wcslen(text);
                break;
            }
        }

        if (length >= MAXSIZE_T / sizeof(WCHAR) - written)
            return FALSE;

        if (output)
            memcpy(output + written, text, length * sizeof(WCHAR));

        written += length;
        format += consumed;
    }

    if (output)
        output[written] = 0;
    *count = written + 1;
    return TRUE;
}

WCHAR *WINAPI BrandingFormatString(const WCHAR *format)
{
    SIZE_T count;
    WCHAR *result;

    if (!format || !format_branding(format, L"LiberNT", NULL, &count))
        return NULL;

    result = GlobalAlloc(GMEM_FIXED, count * sizeof(*result));
    if (result)
        format_branding(format, L"LiberNT", result, &count);
    return result;
}
