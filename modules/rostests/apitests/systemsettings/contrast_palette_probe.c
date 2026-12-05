/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Read-only system color snapshot around a contrast theme change
 */
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static const WCHAR *const names[] = {
    L"Scrollbar", L"Background", L"ActiveTitle", L"InactiveTitle", L"Menu",
    L"Window", L"WindowFrame", L"MenuText", L"WindowText", L"TitleText",
    L"ActiveBorder", L"InactiveBorder", L"AppWorkSpace", L"Hilight",
    L"HilightText", L"ButtonFace", L"ButtonShadow", L"GrayText", L"ButtonText",
    L"InactiveTitleText", L"ButtonHilight", L"ButtonDkShadow", L"ButtonLight",
    L"InfoText", L"InfoWindow", L"ButtonAlternateFace", L"HotTrackingColor",
    L"GradientActiveTitle", L"GradientInactiveTitle", L"MenuHilight", L"MenuBar"
};

/* Hex code units preserve embedded and trailing NULs and malformed strings. */
static void print_value(const BYTE *data, DWORD bytes, DWORD type)
{
    DWORD j;
    if (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ)
    {
        printf(" utf16=");
        for (j = 0; j + 1 < bytes; j += 2)
            printf("%s%04X", j ? "," : "", (unsigned)data[j] | ((unsigned)data[j + 1] << 8));
        if (j < bytes)
            printf(" odd_byte=%02X", (unsigned)data[j]);
    }
    else
    {
        printf(" bytes_hex=");
        for (j = 0; j < bytes; ++j)
            printf("%02X", (unsigned)data[j]);
    }
}

int main(void)
{
    HIGHCONTRASTW contrast = {0};
    HKEY key = NULL;
    LONG open_status;
    BOOL ok;
    DWORD error, i;

    contrast.cbSize = sizeof(contrast);
    SetLastError(ERROR_SUCCESS);
    ok = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    error = GetLastError();
    printf("SPI_GETHIGHCONTRAST success=%d error=%lu flags=0x%08lX\n",
           (int)ok, (unsigned long)error, (unsigned long)contrast.dwFlags);
    open_status = RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Colors", 0,
                                KEY_QUERY_VALUE, &key);
    printf("Colors key_status=%ld\n", (long)open_status);
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
    {
        DWORD type = 0, bytes = 0;
        LONG status = open_status;
        BYTE *data = NULL;
        printf("color index=%lu name=%ls COLORREF=0x%08lX",
               (unsigned long)i, names[i], (unsigned long)GetSysColor((int)i));
        if (open_status == ERROR_SUCCESS)
        {
            status = RegQueryValueExW(key, names[i], NULL, &type, NULL, &bytes);
            if (status == ERROR_SUCCESS)
            {
                data = (BYTE *)malloc(bytes ? bytes : 1);
                if (!data)
                    status = ERROR_NOT_ENOUGH_MEMORY;
                else
                    status = RegQueryValueExW(key, names[i], NULL, &type, data, &bytes);
            }
        }
        printf(" registry_status=%ld type=%lu size=%lu", (long)status,
               (unsigned long)type, (unsigned long)bytes);
        if (status == ERROR_SUCCESS)
            print_value(data, bytes, type);
        printf("\n");
        free(data);
    }
    if (key)
        RegCloseKey(key);
    return 0;
}
