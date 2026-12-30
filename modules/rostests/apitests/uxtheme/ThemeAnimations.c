/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the animation data of a theme
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

static HRESULT (WINAPI *pGetThemeAnimationProperty)(HTHEME, int, int, int, void *, DWORD, DWORD *);
static HRESULT (WINAPI *pGetThemeAnimationTransform)(HTHEME, int, int, DWORD, void *, DWORD, DWORD *);
static HRESULT (WINAPI *pGetThemeTimingFunction)(HTHEME, int, void *, DWORD, DWORD *);

static ULONG AddToChecksum(ULONG Checksum, const void *Data, SIZE_T Size)
{
    const BYTE *Bytes = Data;
    int Bit;

    while (Size--)
    {
        Checksum ^= *Bytes++;
        for (Bit = 0; Bit < 8; Bit++)
            Checksum = (Checksum >> 1) ^ (0xEDB88320 & (0 - (Checksum & 1)));
    }
    return Checksum;
}

static void TestSizes(HTHEME Animations, HTHEME Timing, HTHEME Button)
{
    const HRESULT TooSmall = HRESULT_FROM_WIN32(ERROR_MORE_DATA), Missing = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    BYTE Buffer[256];
    DWORD Size;
    UINT i;

#define CHECK(Call, Expected, ExpectedSize) \
    Size = 77; \
    ok_hex(Call, Expected); \
    ok(Size == (ExpectedSize), #Call " gave the size %lu\n", Size);

    CHECK(pGetThemeAnimationProperty(Animations, 1, 1, 0, NULL, 0, &Size), TooSmall, 4);
    CHECK(pGetThemeAnimationProperty(Animations, 1, 1, 0, Buffer, 3, &Size), TooSmall, 4);
    CHECK(pGetThemeAnimationProperty(Animations, 1, 1, 0, Buffer, 4, &Size), S_OK, 4);
    CHECK(pGetThemeAnimationProperty(Animations, 1, 1, 0, NULL, sizeof(Buffer), &Size), E_INVALIDARG, 77);
    CHECK(pGetThemeAnimationProperty(Animations, 1, 1, -1, Buffer, sizeof(Buffer), &Size), E_INVALIDARG, 0);
    CHECK(pGetThemeAnimationProperty(Animations, 1, 1, 6, Buffer, sizeof(Buffer), &Size), E_INVALIDARG, 0);
    CHECK(pGetThemeAnimationProperty(Animations, 999, 1, 0, Buffer, sizeof(Buffer), &Size), Missing, 4);
    CHECK(pGetThemeAnimationProperty(Animations, -1, 1, 0, Buffer, sizeof(Buffer), &Size), Missing, 4);
    CHECK(pGetThemeAnimationProperty(Animations, 1, 0, 0, Buffer, sizeof(Buffer), &Size), Missing, 4);
    CHECK(pGetThemeAnimationProperty(Button, 1, 1, 0, Buffer, sizeof(Buffer), &Size), Missing, 4);
    CHECK(pGetThemeAnimationProperty((HTHEME)0x1234, 1, 1, 0, Buffer, sizeof(Buffer), &Size), E_HANDLE, 77);
    CHECK(pGetThemeAnimationProperty(NULL, 1, 1, 0, Buffer, sizeof(Buffer), &Size), E_INVALIDARG, 77);
    ok_hex(pGetThemeAnimationProperty(Animations, 1, 1, 0, Buffer, sizeof(Buffer), NULL), E_INVALIDARG);

    CHECK(pGetThemeAnimationTransform(Animations, 1, 1, 0, NULL, 0, &Size), TooSmall, 44);
    for (i = 0; i < 44; i++)
    {
        CHECK(pGetThemeAnimationTransform(Animations, 1, 1, 0, Buffer, i, &Size), TooSmall, 44);
    }
    CHECK(pGetThemeAnimationTransform(Animations, 1, 1, 0, Buffer, 44, &Size), S_OK, 44);
    CHECK(pGetThemeAnimationTransform(Animations, 1, 1, 1, Buffer, sizeof(Buffer), &Size), E_INVALIDARG, 77);
    CHECK(pGetThemeAnimationTransform(Animations, 999, 1, 0, Buffer, sizeof(Buffer), &Size), Missing, 77);

    CHECK(pGetThemeTimingFunction(Timing, 1, NULL, 0, &Size), TooSmall, 20);
    for (i = 0; i < 20; i++)
    {
        CHECK(pGetThemeTimingFunction(Timing, 1, Buffer, i, &Size), TooSmall, 20);
    }
    CHECK(pGetThemeTimingFunction(Timing, 1, Buffer, 20, &Size), S_OK, 20);
    CHECK(pGetThemeTimingFunction(Timing, 999, Buffer, sizeof(Buffer), &Size), Missing, 77);
    CHECK(pGetThemeTimingFunction(Animations, 1, Buffer, sizeof(Buffer), &Size), Missing, 77);
}

static void TestValues(HTHEME Animations, HTHEME Timing)
{
    ULONG Checksum = ~0u, Targets = 0, Transforms = 0, Functions = 0, Wrong = 0;
    int Storyboard, Target, Property;
    BYTE Buffer[256];
    DWORD Size, Index;

    for (Storyboard = 0; Storyboard <= 300; Storyboard++)
    {
        for (Target = 0; Target <= 70; Target++)
        {
            DWORD Values[6] = { 0 };

            for (Property = 0; Property < 6; Property++)
            {
                const HRESULT Result = pGetThemeAnimationProperty(Animations, Storyboard, Target, Property, &Values[Property],
                                                                  sizeof(DWORD), &Size);

                if (Result != S_OK)
                {
                    Wrong += Property != 0;
                    break;
                }
            }
            if (!Property)
                continue;
            Targets++;
            Checksum = AddToChecksum(Checksum, &Storyboard, sizeof(Storyboard));
            Checksum = AddToChecksum(Checksum, &Target, sizeof(Target));
            Checksum = AddToChecksum(Checksum, Values, sizeof(Values));
            for (Index = 0; Index < Values[1]; Index++)
            {
                ZeroMemory(Buffer, sizeof(Buffer));
                if (pGetThemeAnimationTransform(Animations, Storyboard, Target, Index, Buffer, sizeof(Buffer), &Size) != S_OK)
                {
                    Wrong++;
                    continue;
                }
                Transforms++;
                Checksum = AddToChecksum(Checksum, &Size, sizeof(Size));
                Checksum = AddToChecksum(Checksum, Buffer, Size);
            }
        }
        if (pGetThemeTimingFunction(Timing, Storyboard, Buffer, sizeof(Buffer), &Size) == S_OK)
        {
            Functions++;
            Checksum = AddToChecksum(Checksum, &Storyboard, sizeof(Storyboard));
            Checksum = AddToChecksum(Checksum, Buffer, Size);
        }
    }
    ok(!Wrong, "%lu values cannot be read\n", Wrong);
    ok(Targets == 268 && Transforms == 363 && Functions == 42, "%lu targets, %lu transforms, %lu timing functions\n", Targets,
       Transforms, Functions);
    ok(Checksum == 0x994cdd65, "the animation data has the checksum 0x%08lx\n", Checksum);
}

START_TEST(ThemeAnimations)
{
    HMODULE Module = LoadLibraryW(L"uxtheme.dll");
    HTHEME Animations, Timing, Button;

    pGetThemeAnimationProperty = (void *)GetProcAddress(Module, "GetThemeAnimationProperty");
    pGetThemeAnimationTransform = (void *)GetProcAddress(Module, "GetThemeAnimationTransform");
    pGetThemeTimingFunction = (void *)GetProcAddress(Module, "GetThemeTimingFunction");
    ok(pGetThemeAnimationProperty && pGetThemeAnimationTransform && pGetThemeTimingFunction, "an export is missing\n");
    if (!pGetThemeAnimationProperty || !pGetThemeAnimationTransform || !pGetThemeTimingFunction)
        return;
    if (!IsThemeActive())
    {
        skip("No theme is active\n");
        return;
    }

    Animations = OpenThemeData(NULL, L"Animations");
    Timing = OpenThemeData(NULL, L"TimingFunction");
    Button = OpenThemeData(NULL, L"Button");
    ok(Animations && Timing && Button, "themes %p %p %p\n", Animations, Timing, Button);
    if (Animations && Timing && Button)
    {
        TestSizes(Animations, Timing, Button);
        TestValues(Animations, Timing);
    }
    CloseThemeData(Animations);
    CloseThemeData(Timing);
    CloseThemeData(Button);
}
