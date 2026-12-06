/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the IME properties of keyboard layouts under CUAS
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

typedef struct _LAYOUT_PROPERTIES
{
    PCWSTR pszKlid;
    DWORD adwValues[7];
} LAYOUT_PROPERTIES;

static const DWORD s_adwIndexes[7] =
{
    IGP_PROPERTY, IGP_CONVERSION, IGP_SENTENCE, IGP_UI, IGP_SETCOMPSTR, IGP_SELECT, IGP_GETIMEVERSION
};

static const LAYOUT_PROPERTIES s_Layouts[] =
{
    { L"00000409", { 0x00090000, 0x0, 0x00, 0x0, 0x0, 0x0, 0x00040000 } },
    { L"00000411", { 0x001D000A, 0xB, 0x11, 0x2, 0x7, 0x3, 0x00040000 } },
    { L"00000412", { 0x001D000A, 0x9, 0x00, 0x2, 0x5, 0x1, 0x00040000 } },
    { L"00000804", { 0x000D000A, 0x9, 0x01, 0x2, 0x7, 0x0, 0x00040000 } },
    { L"00000404", { 0x000D000A, 0x9, 0x01, 0x2, 0x7, 0x0, 0x00040000 } },
};

static BOOL IsLayoutLoaded(HKL hKL, const HKL *phKLs, INT cKLs)
{
    INT i;

    for (i = 0; i < cKLs; i++)
    {
        if (phKLs[i] == hKL)
            return TRUE;
    }
    return FALSE;
}

START_TEST(ImeProperty)
{
    HKL ahKLs[64];
    INT cKLs;
    HWND hwnd, hwndEdit;
    UINT i, j;

    if (!ImmIsIME(GetKeyboardLayout(0)))
    {
        skip("CUAS is not enabled\n");
        return;
    }

    hwnd = CreateWindowW(L"STATIC", L"ImeProperty", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 100, NULL, NULL,
                         NULL, NULL);
    hwndEdit = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE, 0, 0, 200, 30, hwnd, NULL, NULL, NULL);
    SetFocus(hwndEdit);
    cKLs = GetKeyboardLayoutList(ARRAYSIZE(ahKLs), ahKLs);

    for (i = 0; i < ARRAYSIZE(s_Layouts); i++)
    {
        HKL hKL = LoadKeyboardLayoutW(s_Layouts[i].pszKlid, KLF_NOTELLSHELL);

        winetest_push_context("%ls", s_Layouts[i].pszKlid);
        ok(hKL != NULL, "LoadKeyboardLayoutW failed with error %lu\n", GetLastError());
        if (!hKL)
        {
            winetest_pop_context();
            continue;
        }
        ok(ImmIsIME(hKL), "ImmIsIME returned FALSE\n");
        for (j = 0; j < ARRAYSIZE(s_adwIndexes); j++)
        {
            DWORD dwValue = ImmGetProperty(hKL, s_adwIndexes[j]);

            ok(dwValue == s_Layouts[i].adwValues[j], "property %lu: 0x%lx, expected 0x%lx\n", s_adwIndexes[j],
               dwValue, s_Layouts[i].adwValues[j]);
        }
        if (!IsLayoutLoaded(hKL, ahKLs, cKLs))
            UnloadKeyboardLayout(hKL);
        winetest_pop_context();
    }

    DestroyWindow(hwnd);
}
