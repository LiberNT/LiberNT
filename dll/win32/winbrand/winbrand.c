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

static WCHAR *get_product_name(void)
{
    const WCHAR *key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    DWORD size = 0;
    WCHAR *name;

    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"ProductName", RRF_RT_REG_SZ, NULL, NULL, &size) ||
        size < sizeof(*name))
        return NULL;

    name = GlobalAlloc(GMEM_FIXED, size);
    if (name && (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"ProductName", RRF_RT_REG_SZ, NULL, name, &size) || !name[0]))
    {
        GlobalFree(name);
        return NULL;
    }
    return name;
}

/* TODO: BrandingFormatStringForEdition, the BrandingLoad* functions and the EULA exports are not implemented */
WCHAR *WINAPI BrandingFormatString(const WCHAR *format)
{
    DWORD error = GetLastError();
    WCHAR *name, *result = NULL;
    const WCHAR *product;
    SIZE_T count;

    if (!format)
        return NULL;

    name = get_product_name();
    product = name ? name : L"LiberNT";
    if (format_branding(format, product, NULL, &count))
    {
        result = GlobalAlloc(GMEM_FIXED, count * sizeof(*result));
        if (result)
            format_branding(format, product, result, &count);
    }

    if (name)
        GlobalFree(name);
    if (result)
        SetLastError(error);

    return result;
}
