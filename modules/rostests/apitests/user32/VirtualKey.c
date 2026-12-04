/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for virtual keys
 * COPYRIGHT:   Copyright 2022 Stanislav Motylkov <x86corez@gmail.com>
 */

#include "precomp.h"

UINT MapTypes[] = {
    MAPVK_VK_TO_VSC,
    MAPVK_VSC_TO_VK,
    MAPVK_VK_TO_CHAR,
    MAPVK_VSC_TO_VK_EX,
#if (NTDDI_VERSION >= NTDDI_VISTA)
    MAPVK_VK_TO_VSC_EX,
#endif
};

struct
{
    UINT VirtKey;
    UINT ScanToVirt;
    UINT ScanCode;
} TestCodes[] = {
    {VK_TAB, 0, 15},
    {VK_RETURN, 0, 28},
    {VK_CONTROL, 0, 29},
    {VK_LCONTROL, VK_CONTROL, 29},
    {VK_RCONTROL, VK_CONTROL, 29},
    {VK_MENU, 0, 56},
    {VK_SPACE, 0, 57},
};

static void testMapVirtualKey()
{
    INT i;
    UINT vCode, vExpect = 0;
    HKL hkl = GetKeyboardLayout(0);

    /* Make sure MapVirtualKeyW returns 0 in all cases when uCode == 0 */
    for (i = 0; i < _countof(MapTypes); i++)
    {
        vCode = MapVirtualKeyW(0, MapTypes[i]);
        ok(vCode == vExpect, "[%d] Returned %u, expected %u\n", i, vCode, vExpect);
    }

    /* Test matching between virtual keys and scan codes */
    for (i = 0; i < _countof(TestCodes); i++)
    {
        vCode = MapVirtualKeyW(TestCodes[i].VirtKey, MAPVK_VK_TO_VSC);
        vExpect = TestCodes[i].ScanCode;
        ok(vCode == vExpect, "[%d] ScanCode = %u, expected %u\n", i, vCode, vExpect);

        vCode = MapVirtualKeyW(TestCodes[i].ScanCode, MAPVK_VSC_TO_VK);
        vExpect = (TestCodes[i].ScanToVirt == 0 ? TestCodes[i].VirtKey : TestCodes[i].ScanToVirt);
        ok(vCode == vExpect, "[%d] VirtKey = %u, expected %u\n", i, vCode, vExpect);
    }

    /* Windows returns uppercase virtual-key identity for A-Z in MAPVK_VK_TO_CHAR. */
    for (i = 'A'; i <= 'Z'; ++i)
    {
        vCode = MapVirtualKeyW(i, MAPVK_VK_TO_CHAR);
        ok(vCode == (UINT)i, "MapVirtualKeyW(%c, MAPVK_VK_TO_CHAR) returned %#x\n", i, vCode);

        vCode = MapVirtualKeyExW(i, MAPVK_VK_TO_CHAR, hkl);
        ok(vCode == (UINT)i, "MapVirtualKeyExW(%c, MAPVK_VK_TO_CHAR) returned %#x\n", i, vCode);
    }
}

static void testVkKeyScan(void)
{
    ok(GetKeyboardLayout(0) != NULL, "The thread has no keyboard layout\n");
    ok(VkKeyScanW(L'\r') == VK_RETURN, "VkKeyScanW('\\r') returned %#x\n", VkKeyScanW(L'\r'));
    ok(VkKeyScanW(L' ') == VK_SPACE, "VkKeyScanW(' ') returned %#x\n", VkKeyScanW(L' '));
    ok(VkKeyScanW(L'a') == 'A', "VkKeyScanW('a') returned %#x\n", VkKeyScanW(L'a'));
}

static void testKeypadMap(void)
{
    static const struct
    {
        UINT numeric;
        UINT navigation;
        UINT scan;
    } keys[] = {
        {VK_NUMPAD0, VK_INSERT, 0x52},
        {VK_NUMPAD1, VK_END, 0x4f},
        {VK_NUMPAD2, VK_DOWN, 0x50},
        {VK_NUMPAD3, VK_NEXT, 0x51},
        {VK_NUMPAD4, VK_LEFT, 0x4b},
        {VK_NUMPAD5, VK_CLEAR, 0x4c},
        {VK_NUMPAD6, VK_RIGHT, 0x4d},
        {VK_NUMPAD7, VK_HOME, 0x47},
        {VK_NUMPAD8, VK_UP, 0x48},
        {VK_NUMPAD9, VK_PRIOR, 0x49},
        {VK_DECIMAL, VK_DELETE, 0x53},
        {VK_MULTIPLY, VK_MULTIPLY, 0x37},
        {VK_ADD, VK_ADD, 0x4e},
        {VK_SUBTRACT, VK_SUBTRACT, 0x4a},
    };
    static const struct
    {
        LPCWSTR name;
        ULONG_PTR expected;
        UINT divideBase;
    } layouts[] = {
        {L"00000409", 0x04090409, VK_OEM_2},
        {L"00000407", 0x04070407, VK_OEM_MINUS},
    };
    static const UINT reverseTypes[] = {MAPVK_VK_TO_VSC, MAPVK_VK_TO_VSC_EX};
    static const UINT forwardTypes[] = {MAPVK_VSC_TO_VK, MAPVK_VSC_TO_VK_EX};
    HKL hkl, *existing;
    INT count, i, j, k;
    BOOL loaded;
    DWORD error;
    UINT result;

    for (i = 0; i < _countof(layouts); ++i)
    {
        count = GetKeyboardLayoutList(0, NULL);
        if (count <= 0)
        {
            skip("GetKeyboardLayoutList failed for %ls\n", layouts[i].name);
            continue;
        }
        existing = HeapAlloc(GetProcessHeap(), 0, count * sizeof(*existing));
        if (!existing)
        {
            skip("Cannot allocate layout list for %ls\n", layouts[i].name);
            continue;
        }
        count = GetKeyboardLayoutList(count, existing);
        if (count <= 0)
        {
            HeapFree(GetProcessHeap(), 0, existing);
            skip("GetKeyboardLayoutList failed for %ls\n", layouts[i].name);
            continue;
        }
        hkl = LoadKeyboardLayoutW(layouts[i].name, KLF_NOTELLSHELL);
        if (!hkl)
        {
            error = GetLastError();
            HeapFree(GetProcessHeap(), 0, existing);
            skip("Cannot exercise %ls: load failed, error %lu\n", layouts[i].name, error);
            continue;
        }
        loaded = FALSE;
        for (j = 0; j < count; ++j)
            if (existing[j] == hkl)
                loaded = TRUE;
        HeapFree(GetProcessHeap(), 0, existing);

        ok((ULONG_PTR)hkl == layouts[i].expected, "%ls returned layout %p\n", layouts[i].name, hkl);
        if ((ULONG_PTR)hkl != layouts[i].expected)
        {
            skip("Cannot exercise %ls: unexpected layout %p\n", layouts[i].name, hkl);
            goto cleanup;
        }

        for (j = 0; j < _countof(keys); ++j)
        {
            for (k = 0; k < _countof(reverseTypes); ++k)
            {
                result = MapVirtualKeyExW(keys[j].numeric, reverseTypes[k], hkl);
                ok(result == keys[j].scan, "%ls vk %#x type %u returned %#x, expected %#x\n",
                   layouts[i].name, keys[j].numeric, reverseTypes[k], result, keys[j].scan);
                result = MapVirtualKeyExW(keys[j].navigation, reverseTypes[k], hkl);
                ok(result == keys[j].scan, "%ls navigation vk %#x type %u returned %#x, expected %#x\n",
                   layouts[i].name, keys[j].navigation, reverseTypes[k], result, keys[j].scan);
            }
            for (k = 0; k < _countof(forwardTypes); ++k)
            {
                result = MapVirtualKeyExW(keys[j].scan, forwardTypes[k], hkl);
                ok(result == keys[j].navigation, "%ls scan %#x type %u returned %#x, expected %#x\n",
                   layouts[i].name, keys[j].scan, forwardTypes[k], result, keys[j].navigation);
            }
        }

        result = MapVirtualKeyExW(VK_DIVIDE, MAPVK_VK_TO_VSC, hkl);
        ok(result == 0x35, "%ls VK_DIVIDE type 0 returned %#x\n", layouts[i].name, result);
        result = MapVirtualKeyExW(VK_DIVIDE, MAPVK_VK_TO_VSC_EX, hkl);
        ok(result == 0xe035, "%ls VK_DIVIDE type 4 returned %#x\n", layouts[i].name, result);
        for (k = 0; k < _countof(forwardTypes); ++k)
        {
            result = MapVirtualKeyExW(0x35, forwardTypes[k], hkl);
            ok(result == layouts[i].divideBase, "%ls scan 0x35 type %u returned %#x, expected %#x\n",
               layouts[i].name, forwardTypes[k], result, layouts[i].divideBase);
            result = MapVirtualKeyExW(0xe035, forwardTypes[k], hkl);
            ok(result == VK_DIVIDE, "%ls scan 0xe035 type %u returned %#x\n",
               layouts[i].name, forwardTypes[k], result);
        }
cleanup:
        if (!loaded)
        {
            BOOL unloaded = UnloadKeyboardLayout(hkl);
            ok(unloaded, "%ls could not unload layout %p, error %lu\n",
               layouts[i].name, hkl, GetLastError());
        }
    }
}

START_TEST(VirtualKey)
{
    testMapVirtualKey();
    testVkKeyScan();
    testKeypadMap();
}
