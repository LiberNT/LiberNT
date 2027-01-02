/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choose the table a window shadow is drawn from
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#define DWM_SHADOW_TABLES 16

/* All a table is made of: a shadow that only moves keeps its table. Every byte is compared, so there is no padding. */
typedef struct _DWM_SHADOW_KEY
{
    LONG Left;
    LONG Top;
    LONG Columns;
    LONG Rows;
    LONG Width;
    LONG Height;
    FLOAT Sigma[2];
    LONG Offset[2];
    ULONG Opacity[2];
    ULONG WindowAlpha;
    ULONG Reserved;
} DWM_SHADOW_KEY;

#define DWM_SHADOW_TABLE_LENGTH 16384

/* The part of a shadow its table covers, relative to the window: all of it, so that the table stays valid where the
 * screen cuts the shadow off, unless that is more than a texture can hold. */
FORCEINLINE
VOID
DwmShadowTableRange(
    const RECT *Bounds,
    const RECT *Extent,
    LONGLONG X,
    LONGLONG Y,
    RECT *Range)
{
    *Range = *Extent;
    if (Range->right - Range->left > DWM_SHADOW_TABLE_LENGTH || Range->bottom - Range->top > DWM_SHADOW_TABLE_LENGTH)
    {
        Range->left = (LONG)(Bounds->left - X);
        Range->top = (LONG)(Bounds->top - Y);
        Range->right = (LONG)(Bounds->right - X);
        Range->bottom = (LONG)(Bounds->bottom - Y);
    }
}

C_ASSERT(sizeof(DWM_SHADOW_KEY) == 14 * sizeof(ULONG));

typedef struct _DWM_SHADOW_USE
{
    DWM_SHADOW_KEY Key;
    ULONG LastFrame;
    BOOL Valid;
} DWM_SHADOW_USE;

/*
 * The table that holds this shadow already, or else the one unused for the
 * longest time. Writing to a table that an earlier draw of the same frame reads
 * makes the device finish that draw first, so it is only taken when every table
 * serves this frame.
 */
FORCEINLINE
ULONG
DwmChooseShadowTable(
    const DWM_SHADOW_USE *Tables,
    ULONG Count,
    const DWM_SHADOW_KEY *Key,
    ULONG Frame,
    BOOL *Current)
{
    ULONG Index, Oldest = 0;

    for (Index = 0; Index < Count; ++Index)
    {
        if (Tables[Index].Valid && RtlEqualMemory(&Tables[Index].Key, Key, sizeof(*Key)))
        {
            *Current = TRUE;
            return Index;
        }
        if (!Tables[Oldest].Valid)
            continue;
        if (!Tables[Index].Valid || Frame - Tables[Index].LastFrame > Frame - Tables[Oldest].LastFrame)
            Oldest = Index;
    }
    *Current = FALSE;
    return Oldest;
}
