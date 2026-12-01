/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests when a rebuilt display mode list still names the modes its indices named
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <kmt_test.h>
#include "display_core.h"

typedef struct _CACHED_MODE
{
    ULONG Tag;
    D3DKMT_DISPLAYMODE Mode;
    ULONG Trailer;
} CACHED_MODE;

static VOID InitMode(_Out_ D3DKMT_DISPLAYMODE *Mode, _In_ UINT Width, _In_ UINT Height, _In_ UINT Hz)
{
    RtlZeroMemory(Mode, sizeof(*Mode));
    Mode->Width = Width;
    Mode->Height = Height;
    Mode->Format = D3DDDIFMT_A8R8G8B8;
    Mode->RefreshRate.Numerator = Hz;
    Mode->RefreshRate.Denominator = 1;
    Mode->ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
}

static VOID InitList(_Out_ D3DKMT_DISPLAYMODE Modes[3])
{
    InitMode(&Modes[0], 1024, 768, 60);
    InitMode(&Modes[1], 800, 600, 60);
    InitMode(&Modes[2], 1280, 800, 60);
}

static VOID InitView(_Out_ DXGK_DISPLAY_MODE_LIST_VIEW *View, _In_ const D3DKMT_DISPLAYMODE *Modes, _In_ ULONG Count)
{
    View->SourceId = 0;
    View->TargetId = 1;
    View->Count = Count;
    View->FirstMode = (const UCHAR *)Modes;
    View->Stride = sizeof(*Modes);
}

static BOOLEAN Equal(_In_ const D3DKMT_DISPLAYMODE *Left, _In_ ULONG LeftCount,
                     _In_ const D3DKMT_DISPLAYMODE *Right, _In_ ULONG RightCount)
{
    DXGK_DISPLAY_MODE_LIST_VIEW LeftView, RightView;

    InitView(&LeftView, Left, LeftCount);
    InitView(&RightView, Right, RightCount);
    return DxgkDisplayCoreModeListsEqual(&LeftView, &RightView);
}

START_TEST(DxgkDisplayModeList)
{
    D3DKMT_DISPLAYMODE Old[3], New[3], Swap;
    DXGK_DISPLAY_MODE_LIST_VIEW OldView, NewView;
    CACHED_MODE Cached[3];
    ULONG Index;

    InitList(Old);
    InitList(New);
    ok_eq_bool(Equal(Old, 3, New, 3), TRUE);
    ok_eq_bool(Equal(Old, 0, New, 0), TRUE);

    New[1].RefreshRate.Numerator = 120;
    New[1].RefreshRate.Denominator = 2;
    ok_eq_bool(Equal(Old, 3, New, 3), TRUE);

    InitList(New);
    ok_eq_bool(Equal(Old, 3, New, 2), FALSE);
    ok_eq_bool(Equal(Old, 2, New, 3), FALSE);

    Swap = New[0];
    New[0] = New[1];
    New[1] = Swap;
    ok_eq_bool(Equal(Old, 3, New, 3), FALSE);

    InitList(New);
    New[2].Width = 1440;
    ok_eq_bool(Equal(Old, 3, New, 3), FALSE);

    InitList(New);
    New[0].Height = 720;
    ok_eq_bool(Equal(Old, 3, New, 3), FALSE);

    InitList(New);
    New[1].Format = D3DDDIFMT_R5G6B5;
    ok_eq_bool(Equal(Old, 3, New, 3), FALSE);

    InitList(New);
    New[1].RefreshRate.Numerator = 75;
    ok_eq_bool(Equal(Old, 3, New, 3), FALSE);

    InitList(New);
    New[2].ScanLineOrdering = D3DDDI_VSSLO_INTERLACED_UPPERFIELDFIRST;
    ok_eq_bool(Equal(Old, 3, New, 3), FALSE);

    InitList(New);
    InitView(&OldView, Old, 3);
    InitView(&NewView, New, 3);
    NewView.SourceId = 1;
    ok_eq_bool(DxgkDisplayCoreModeListsEqual(&OldView, &NewView), FALSE);
    NewView.SourceId = OldView.SourceId;
    NewView.TargetId = 2;
    ok_eq_bool(DxgkDisplayCoreModeListsEqual(&OldView, &NewView), FALSE);

    for (Index = 0; Index < 3; ++Index)
    {
        Cached[Index].Tag = 0xA5A5A5A5 + Index;
        Cached[Index].Mode = Old[Index];
        Cached[Index].Trailer = 0x5A5A5A5A - Index;
    }
    NewView.TargetId = OldView.TargetId;
    NewView.FirstMode = (const UCHAR *)&Cached[0].Mode;
    NewView.Stride = sizeof(Cached[0]);
    ok_eq_bool(DxgkDisplayCoreModeListsEqual(&OldView, &NewView), TRUE);
    Cached[2].Mode.Width = 640;
    ok_eq_bool(DxgkDisplayCoreModeListsEqual(&OldView, &NewView), FALSE);
}
