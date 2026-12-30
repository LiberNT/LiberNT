/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of _dnorm and _fdnorm.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define D_HIGH 3
#define D_MID1 2
#define D_MID2 1
#define D_LOW  0

#define D_FRACTION_MASK 0x000fU
#define D_HIDDEN_BIT    0x0010U
#define D_SIGN_MASK     0x8000U

#define F_HIGH 1
#define F_LOW  0

#define F_FRACTION_MASK 0x007fU
#define F_HIDDEN_BIT    0x0080U
#define F_SIGN_MASK     0x8000U

short __cdecl _dnorm(unsigned short *Value)
{
    const unsigned short Sign = Value[D_HIGH] & D_SIGN_MASK;
    short Characteristic = 1;

    Value[D_HIGH] &= D_FRACTION_MASK;
    if (Value[D_HIGH] != 0 || Value[D_MID1] != 0 ||
        Value[D_MID2] != 0 || Value[D_LOW] != 0)
    {
        while (Value[D_HIGH] == 0)
        {
            Value[D_HIGH] = Value[D_MID1];
            Value[D_MID1] = Value[D_MID2];
            Value[D_MID2] = Value[D_LOW];
            Value[D_LOW] = 0;
            Characteristic -= 16;
        }

        while (Value[D_HIGH] < D_HIDDEN_BIT)
        {
            Value[D_HIGH] = (unsigned short)((Value[D_HIGH] << 1) | (Value[D_MID1] >> 15));
            Value[D_MID1] = (unsigned short)((Value[D_MID1] << 1) | (Value[D_MID2] >> 15));
            Value[D_MID2] = (unsigned short)((Value[D_MID2] << 1) | (Value[D_LOW] >> 15));
            Value[D_LOW] = (unsigned short)(Value[D_LOW] << 1);
            --Characteristic;
        }

        while (Value[D_HIGH] >= (D_HIDDEN_BIT << 1))
        {
            Value[D_LOW] = (unsigned short)((Value[D_LOW] >> 1) | (Value[D_MID2] << 15));
            Value[D_MID2] = (unsigned short)((Value[D_MID2] >> 1) | (Value[D_MID1] << 15));
            Value[D_MID1] = (unsigned short)((Value[D_MID1] >> 1) | (Value[D_HIGH] << 15));
            Value[D_HIGH] = (unsigned short)(Value[D_HIGH] >> 1);
            ++Characteristic;
        }

        Value[D_HIGH] &= D_FRACTION_MASK;
    }

    Value[D_HIGH] |= Sign;
    return Characteristic;
}

short __cdecl _fdnorm(unsigned short *Value)
{
    const unsigned short Sign = Value[F_HIGH] & F_SIGN_MASK;
    short Characteristic = 1;

    Value[F_HIGH] &= F_FRACTION_MASK;
    if (Value[F_HIGH] != 0 || Value[F_LOW] != 0)
    {
        while (Value[F_HIGH] == 0)
        {
            Value[F_HIGH] = Value[F_LOW];
            Value[F_LOW] = 0;
            Characteristic -= 16;
        }

        while (Value[F_HIGH] < F_HIDDEN_BIT)
        {
            Value[F_HIGH] = (unsigned short)((Value[F_HIGH] << 1) | (Value[F_LOW] >> 15));
            Value[F_LOW] = (unsigned short)(Value[F_LOW] << 1);
            --Characteristic;
        }

        while (Value[F_HIGH] >= (F_HIDDEN_BIT << 1))
        {
            Value[F_LOW] = (unsigned short)((Value[F_LOW] >> 1) | (Value[F_HIGH] << 15));
            Value[F_HIGH] = (unsigned short)(Value[F_HIGH] >> 1);
            ++Characteristic;
        }

        Value[F_HIGH] &= F_FRACTION_MASK;
    }

    Value[F_HIGH] |= Sign;
    return Characteristic;
}
