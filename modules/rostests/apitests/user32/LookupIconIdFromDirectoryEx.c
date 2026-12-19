
#include "precomp.h"

#include <ndk/umtypes.h>

START_TEST(LookupIconIdFromDirectoryEx)
{
    HRSRC hResource;
    HGLOBAL hMem;
    HMODULE hMod;
    int wResId;
    DEVMODEW dm;
    DWORD dwOrigBpp;
    UINT i;
    BYTE* lpResource;

    /* This tests assumes that default icon size is 32x32 */

    struct
    {
        DWORD bpp;
        int wResId;
        int cxDesired;
        int cyDesired;
        UINT flags;
    }
    TestData[] =
    {
        {8,  1,  0,  0,  0},
        {8,  1,  48, 48, 0},
        {8,  2,  32, 32, 0},
        {8,  3,  24, 24, 0},
        {8,  4,  16, 16, 0},
        {8,  1,  0,  0,  LR_MONOCHROME},
        {8,  1,  48, 48, LR_MONOCHROME},
        {8,  2,  32, 32, LR_MONOCHROME},
        {8,  3,  24, 24, LR_MONOCHROME},
        {8,  4,  16, 16, LR_MONOCHROME},
        {8,  2,  0,  0,  LR_DEFAULTSIZE},
        {8,  1,  48, 48, LR_DEFAULTSIZE},
        /* Non exact sizes */
        {8,  1,  41, 41, 0},
        {8,  1,  40, 40, 0},
        /* Non square sizes */
        {8,  1,  16, 48, 0},
        {8,  1,  48, 16, 0},
        {16, 5,  0,  0,  0},
        {16, 5,  48, 48, 0},
        {16, 6,  32, 32, 0},
        {16, 7,  24, 24, 0},
        {16, 1,  0,  0,  LR_MONOCHROME},
        {16, 1,  48, 48, LR_MONOCHROME},
        {16, 2,  32, 32, LR_MONOCHROME},
        {16, 3,  24, 24, LR_MONOCHROME},
        {16, 4,  16, 16, LR_MONOCHROME},
        {16, 6,  0,  0,  LR_DEFAULTSIZE},
        {16, 5,  48, 48, LR_DEFAULTSIZE},
        {24, 5,  0,  0,  0},
        {24, 5,  48, 48, 0},
        {24, 6,  32, 32, 0},
        {24, 7,  24, 24, 0},
        {24, 8,  16, 16, 0},
        {16, 8,  16, 16, 0},
        {24, 1,  0,  0,  LR_MONOCHROME},
        {24, 1,  48, 48, LR_MONOCHROME},
        {24, 2,  32, 32, LR_MONOCHROME},
        {24, 3,  24, 24, LR_MONOCHROME},
        {24, 4,  16, 16, LR_MONOCHROME},
        {24, 6,  0,  0,  LR_DEFAULTSIZE},
        {24, 5,  48, 48, LR_DEFAULTSIZE},
        {32, 9,  0,  0,  0},
        {32, 9,  48, 48, 0},
        {32, 10, 32, 32, 0},
        {32, 11, 24, 24, 0},
        {32, 12, 16, 16, 0},
        {32, 1,  0,  0,  LR_MONOCHROME},
        {32, 1,  48, 48, LR_MONOCHROME},
        {32, 2,  32, 32, LR_MONOCHROME},
        {32, 3,  24, 24, LR_MONOCHROME},
        {32, 4,  16, 16, LR_MONOCHROME},
        {32, 10, 0,  0,  LR_DEFAULTSIZE},
        {32, 9,  48, 48, LR_DEFAULTSIZE},
    };

    hMod = GetModuleHandle(NULL);
    ok(hMod != NULL, "\n");
    /* Find our cursor directory resource */
    hResource = FindResourceA(hMod,
                            MAKEINTRESOURCE(IDI_TEST),
                            RT_GROUP_ICON);
    ok(hResource != NULL, "\n");

    hMem = LoadResource(hMod, hResource);
    ok(hMem != NULL, "\n");

    lpResource = LockResource(hMem);
    ok(lpResource != NULL, "\n");

    dm.dmSize = sizeof(dm);
    dm.dmDriverExtra = 0;

    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &dm), "\n");

    dwOrigBpp = dm.dmBitsPerPel;

    for (i = 0; i < sizeof(TestData)/sizeof(TestData[0]); i++)
    {
        dm.dmBitsPerPel = TestData[i].bpp;
        if (ChangeDisplaySettingsExW(NULL, &dm, NULL, 0, NULL) != DISP_CHANGE_SUCCESSFUL)
        {
            skip("Unable to change bpp to %lu.\n", dm.dmBitsPerPel);
            continue;
        }
        wResId = LookupIconIdFromDirectoryEx(lpResource, TRUE, TestData[i].cxDesired, TestData[i].cyDesired, TestData[i].flags);
        ok(wResId == TestData[i].wResId, "Got %d, expected %d for %dx%dx%lu, flags %x.\n",
            wResId,
            TestData[i].wResId,
            TestData[i].cxDesired,
            TestData[i].cyDesired,
            TestData[i].bpp,
            TestData[i].flags);
    }

    /* Restore */
    dm.dmBitsPerPel = dwOrigBpp;
    ok(ChangeDisplaySettingsExW(NULL, &dm, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL, "\n");

    FreeResource(hMem);

    /* Test invalid directory */
    StartSeh()
        SetLastError(0xdeadbeef);
        wResId = LookupIconIdFromDirectoryEx((PBYTE)(LONG_PTR)0xdeadbeef, TRUE, 0, 0, LR_DEFAULTSIZE);
        ok_eq_int(wResId, 0);
        ok_eq_ulong(GetLastError(), 0xdeadbeef);
    EndSeh(STATUS_SUCCESS);
}

START_TEST(LookupIconSize)
{
    /* RT_GROUP_ICON with two 32-bpp images. The first word of each entry
     * contains its width and height in bytes, the last its resource ID. */
    WORD group[] =
    {
        0, 1, 2,
        MAKEWORD(32, 32), 0, 1, 32, 4264, 0, 1,
        MAKEWORD(48, 48), 0, 1, 32, 9640, 0, 2
    };
    static const struct { INT size, id; } cases[] =
    {
        {32, 1}, {37, 1}, {38, 2}, {39, 2}, {40, 2}, {48, 2}
    };
    WORD entry[7];
    UINT order, i;

    for (order = 0; order < 2; ++order)
    {
        if (order)
        {
            CopyMemory(entry, group + 3, sizeof(entry));
            CopyMemory(group + 3, group + 10, sizeof(entry));
            CopyMemory(group + 10, entry, sizeof(entry));
        }
        for (i = 0; i < _countof(cases); ++i)
        {
            INT size = cases[i].size;
            INT id = LookupIconIdFromDirectoryEx((PBYTE)group, TRUE, size, size, LR_COPYFROMRESOURCE);

            ok(id == cases[i].id, "Order %u, %d pixels: got %d, expected %d\n", order, size, id, cases[i].id);
        }
    }
}

START_TEST(LookupIconDepth)
{
    /* A group with small indexed images and a larger true-color image. */
    WORD icons[] =
    {
        0, 1, 3,
        MAKEWORD(16, 16), 0, 1,  8, 1384, 0, 1,
        MAKEWORD(32, 32), 0, 1,  8, 2216, 0, 2,
        MAKEWORD(48, 48), 0, 1, 32, 9640, 0, 3
    };
    WORD cursors[] =
    {
        0, 2, 2,
        16, 32, 1,  8, 1388, 0, 1,
        48, 96, 1, 32, 9644, 0, 2
    };
    WORD palette[] =
    {
        0, 1, 2,
        MAKEWORD(16, 16), 0, 1, 4, 296, 0, 1,
        MAKEWORD(16, 16), 0, 1, 0, 296, 0, 2
    };
    static const struct { INT width, height; UINT flags; INT id; } cases[] =
    {
        {16, 16, 0, 1},
        {18, 18, 0, 1},
        {19, 19, 0, 3},
        {20, 20, LR_COPYFROMRESOURCE, 3},
        {32, 32, 0, 3},
        {48, 48, 0, 3},
        {20, 20, LR_MONOCHROME, 1},
        {32, 32, LR_MONOCHROME, 2},
        {46, 46, LR_MONOCHROME, 3}
    };
    UINT i;

    for (i = 0; i < _countof(cases); ++i)
    {
        INT id = LookupIconIdFromDirectoryEx((PBYTE)icons, TRUE, cases[i].width, cases[i].height, cases[i].flags);
        ok(id == cases[i].id, "Case %u: got %d, expected %d\n", i, id, cases[i].id);
    }

    /* A tied score favors greater depth. Equal depths keep directory order. */
    icons[17] = MAKEWORD(40, 40);
    ok_int(LookupIconIdFromDirectoryEx((PBYTE)icons, TRUE, 16, 16, 0), 3);
    ok_int(LookupIconIdFromDirectoryEx((PBYTE)palette, TRUE, 16, 16, 0), 2);
    palette[11] = 16;
    ok_int(LookupIconIdFromDirectoryEx((PBYTE)palette, TRUE, 16, 16, 0), 1);
    palette[11] = 2;
    ok_int(LookupIconIdFromDirectoryEx((PBYTE)palette, TRUE, 16, 16, LR_MONOCHROME), 2);

    /* A cursor group uses width and depth even for a non-square request. */
    ok_int(LookupIconIdFromDirectoryEx((PBYTE)cursors, FALSE, 16, 16, 0), 2);
    ok_int(LookupIconIdFromDirectoryEx((PBYTE)cursors, FALSE, 42, 48, LR_MONOCHROME), 1);
    ok_int(LookupIconIdFromDirectoryEx((PBYTE)cursors, FALSE, 43, 16, LR_MONOCHROME), 2);
    cursors[10] = 16;
    cursors[13] = 8;
    ok_int(LookupIconIdFromDirectoryEx((PBYTE)cursors, FALSE, 16, 48, 0), 1);
}
