/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mouse acceleration of negative deltas stays defined behavior (built with -fsanitize=undefined)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#define VOID void
#define FASTCALL
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define ASSERT(x) do { if (!(x)) { printf("ASSERT %s failed\n", #x); exit(1); } } while (0)
typedef int32_t LONG, INT;
typedef int64_t LONGLONG;
typedef uint32_t ULONG, UINT;
typedef uint8_t BOOLEAN;

static struct
{
    UINT uiSystemDpi;
    struct { UINT FirstThreshold, SecondThreshold, Acceleration; } caiMouse;
    LONGLONG SmoothMouseXCurve[5];
    LONGLONG SmoothMouseYCurve[5];
    INT iMouseSpeed;
} gspv;

static BOOLEAN UserIsEnteredExclusive(void) { return 1; }

#include "mouse_accel_code.h"

int main(void)
{
    /* sysparams.c defaults */
    static const LONGLONG DefaultX[5] = { 0, 0x6E15, 0x14000, 0x3DC29, 0x280000 };
    static const LONGLONG DefaultY[5] = { 0, 0x111FD, 0x42400, 0x12FC00, 0x1BBC000 };
    static const UINT Dpis[] = { 96, 120, 144, 192 };
    static const INT Speeds[] = { 1, 10, 20 };
    unsigned Moves = 0;

    for (int Index = 0; Index < 5; Index++)
    {
        gspv.SmoothMouseXCurve[Index] = DefaultX[Index];
        gspv.SmoothMouseYCurve[Index] = DefaultY[Index];
    }
    gspv.caiMouse.Acceleration = 1;

    for (unsigned Dpi = 0; Dpi < sizeof(Dpis) / sizeof(Dpis[0]); Dpi++)
    {
        for (unsigned Speed = 0; Speed < sizeof(Speeds) / sizeof(Speeds[0]); Speed++)
        {
            gspv.uiSystemDpi = Dpis[Dpi];
            gspv.iMouseSpeed = Speeds[Speed];
            for (LONG Dx = -128; Dx <= 127; Dx++)
            {
                for (LONG Dy = -128; Dy <= 127; Dy += 5)
                {
                    LONG X = Dx, Y = Dy;

                    IntApplyMouseAcceleration(&X, &Y);
                    Moves++;
                }
            }
        }
    }

    printf("%u moves accelerated\n", Moves);
    return 0;
}
