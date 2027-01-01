/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Retained server-side DirectComposition visual tree engine
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/dwmframe.h>
#include <libernt/ntdcomp.h>

#include "visualtree.h"
#include "windowshape.h"
#include "dcompdetach.h"

extern "C" DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine);

namespace
{

const FLOAT kPi = 3.14159265358979323846f;
const ULONG kMaxVisualDepth = 64;
const ULONG kMaxCaptureRounds = 4; /* more windows than this in a ring can keep an older picture */

struct Matrix4x4
{
    FLOAT M[16];
};

Matrix4x4 MatIdentity()
{
    Matrix4x4 R = {};
    R.M[0] = R.M[5] = R.M[10] = R.M[15] = 1.0f;
    return R;
}

Matrix4x4 MatTranslate(FLOAT X, FLOAT Y, FLOAT Z)
{
    Matrix4x4 R = MatIdentity();
    R.M[12] = X;
    R.M[13] = Y;
    R.M[14] = Z;
    return R;
}

Matrix4x4 MatFrom2D(const FLOAT A[6])
{
    Matrix4x4 R = MatIdentity();
    R.M[0] = A[0]; R.M[1] = A[1];
    R.M[4] = A[2]; R.M[5] = A[3];
    R.M[12] = A[4]; R.M[13] = A[5];
    return R;
}

Matrix4x4 MatMul(const Matrix4x4 &A, const Matrix4x4 &B)
{
    Matrix4x4 R = {};
    for (int Row = 0; Row < 4; ++Row)
    {
        for (int Col = 0; Col < 4; ++Col)
        {
            FLOAT Sum = 0.0f;
            for (int K = 0; K < 4; ++K)
                Sum += A.M[Row * 4 + K] * B.M[K * 4 + Col];
            R.M[Row * 4 + Col] = Sum;
        }
    }
    return R;
}

BOOL MatInvertClipHomography(const Matrix4x4 &M, FLOAT Out[16])
{
    FLOAT h00 = M.M[0], h01 = M.M[1], h02 = M.M[3];
    FLOAT h10 = M.M[4], h11 = M.M[5], h12 = M.M[7];
    FLOAT h20 = M.M[12], h21 = M.M[13], h22 = M.M[15];
    FLOAT g00 = h11 * h22 - h12 * h21;
    FLOAT g10 = h12 * h20 - h10 * h22;
    FLOAT g20 = h10 * h21 - h11 * h20;
    FLOAT Det = h00 * g00 + h01 * g10 + h02 * g20;
    if (fabsf(Det) < 1e-8f)
        return FALSE;
    FLOAT InvDet = 1.0f / Det;
    Matrix4x4 Inv = MatIdentity();
    Inv.M[0] = g00 * InvDet;
    Inv.M[1] = (h02 * h21 - h01 * h22) * InvDet;
    Inv.M[2] = (h01 * h12 - h02 * h11) * InvDet;
    Inv.M[4] = g10 * InvDet;
    Inv.M[5] = (h00 * h22 - h02 * h20) * InvDet;
    Inv.M[6] = (h02 * h10 - h00 * h12) * InvDet;
    Inv.M[12] = g20 * InvDet;
    Inv.M[13] = (h01 * h20 - h00 * h21) * InvDet;
    Inv.M[14] = (h00 * h11 - h01 * h10) * InvDet;
    memcpy(Out, Inv.M, sizeof(Inv.M));
    return TRUE;
}

BOOL TransformPoint2D(const Matrix4x4 &M, FLOAT X, FLOAT Y, FLOAT *OutX, FLOAT *OutY)
{
    FLOAT W = X * M.M[3] + Y * M.M[7] + M.M[15];
    if (W <= 1e-4f)
        return FALSE;
    *OutX = (X * M.M[0] + Y * M.M[4] + M.M[12]) / W;
    *OutY = (X * M.M[1] + Y * M.M[5] + M.M[13]) / W;
    return TRUE;
}

RECT TransformBounds(const Matrix4x4 &M, FLOAT L, FLOAT T, FLOAT R, FLOAT B)
{
    FLOAT Xs[4], Ys[4];
    if (!TransformPoint2D(M, L, T, &Xs[0], &Ys[0]) ||
        !TransformPoint2D(M, R, T, &Xs[1], &Ys[1]) ||
        !TransformPoint2D(M, L, B, &Xs[2], &Ys[2]) ||
        !TransformPoint2D(M, R, B, &Xs[3], &Ys[3]))
    {
        RECT Wide = {-32768, -32768, 32767, 32767};
        return Wide;
    }
    FLOAT MinX = Xs[0], MaxX = Xs[0], MinY = Ys[0], MaxY = Ys[0];
    for (int i = 1; i < 4; ++i)
    {
        if (Xs[i] < MinX) MinX = Xs[i];
        if (Xs[i] > MaxX) MaxX = Xs[i];
        if (Ys[i] < MinY) MinY = Ys[i];
        if (Ys[i] > MaxY) MaxY = Ys[i];
    }
    RECT Rect;
    Rect.left = (LONG)floorf(MinX);
    Rect.top = (LONG)floorf(MinY);
    Rect.right = (LONG)ceilf(MaxX);
    Rect.bottom = (LONG)ceilf(MaxY);
    return Rect;
}

struct DCompResource
{
    UINT InternalId;
    UINT Type;

    /* Visual fields */
    FLOAT OffsetX, OffsetY, OffsetZ;
    FLOAT SizeX, SizeY;
    FLOAT Opacity;
    BOOL Visible;
    ULONG OpacityMode;
    ULONG CompositeMode;
    ULONG InterpolationMode;
    UINT *Children;
    ULONG ChildCount;
    ULONG ChildCapacity;
    UINT ContentRef;
    UINT ClipRef;
    UINT TransformRef;
    UINT EffectRef;
    BOOL HasInlineClip;
    FLOAT InlineClip[4];
    UINT InlineTransformCount;
    FLOAT InlineTransform[16];

    /* Target fields */
    ULONGLONG TargetWindow;
    ULONG TargetTopmost;
    ULONG TargetBindingId;
    UINT TargetRootRef;
    BOOL TargetDetached;

    /* Surface fields */
    ULONGLONG SurfaceToken;

    /* Shared visual and shared target fields */
    ULONGLONG SharedToken;

    /* The input sink of a visual */
    ULONGLONG InputSink;

    /* RectangleClip fields */
    FLOAT ClipRect[4];
    FLOAT ClipRadii[8];

    /* Transform2D / 3D fields */
    FLOAT Matrix[16];
    UINT Tr2DKind;
    FLOAT Tr2DParams[4];
    UINT TrGroupCount;
    UINT TrGroupMembers[16];

    /* EffectGroup fields */
    FLOAT EffectOpacity;
    FLOAT EffectBlurRadius;
    FLOAT EffectTint[4];
    ULONG EffectMode;
    FLOAT EffectSaturation;
    UINT EffectTransform3DRef;

    /* Animation fields */
    UINT AnimTargetId;
    UINT AnimTargetProp;
    ULONGLONG AnimBeginNs;
    ULONGLONG AnimEndNs;
    UINT AnimFlags;
    UINT AnimSegCount;
    DCOMP_ANIM_SEGMENT AnimSegments[DCOMP_ANIM_MAX_SEGMENTS];
    ULONGLONG AnimStartQpc;
    BOOL AnimActive;
    BOOL AnimEnded;
};

struct DCompChannel
{
    UINT ChannelId;
    DCompResource *Resources;
    ULONG Count;
    ULONG Capacity;
};

struct DCompSurfaceEntry
{
    DWM_VISUAL_SURFACE_DESC Desc;
    BOOL HasData;
    BOOL HasRetained;
    BOOL Destroyed;
    ULONGLONG PendingReleaseUpdateId;

    /* The window that is the source, and its state when it was last captured */
    ULONGLONG Window;
    BOOL Stale;
    BOOL Captured;
    BOOL HasTargets;
    ULONG WindowSurfaceId;
    ULONG WindowGeneration;
    ULONGLONG WindowBaseId;
    ULONGLONG WindowClientId;
    ULONGLONG WindowLayersId;
    LONG WindowBounds[6];
    BOOL Dropped; /* it lost its picture in this frame */
    ULONG Rounds; /* captures in this frame */
    BOOL Shown;   /* scratch of MarkShownWindows */
    BOOL Walked;  /* scratch of CountStaleBehind */
};

struct VisualTreeState
{
    DCompChannel *Channels;
    ULONG ChannelCount;
    ULONG ChannelCapacity;

    DCompSurfaceEntry *Surfaces;
    ULONG SurfaceCount;
    ULONG SurfaceCapacity;

    BYTE *PullBuffer;
    ULONG PullBufferSize;

    /* The input regions the kernel has, and those of the frame in progress */
    DWM_DCOMP_INPUT_REGION *InputRegions;
    ULONG InputRegionCount;
    DWM_DCOMP_INPUT_REGION *NextRegions;
    ULONG NextRegionCount;
    ULONG NextRegionCapacity;
    ULONGLONG QpcFreq;
};

VisualTreeState g_Tree;

FLOAT BitsToFloat(UINT Bits)
{
    FLOAT V;
    memcpy(&V, &Bits, sizeof(V));
    return V;
}

DCompChannel *FindChannel(UINT ChannelId)
{
    for (ULONG i = 0; i < g_Tree.ChannelCount; ++i)
        if (g_Tree.Channels[i].ChannelId == ChannelId)
            return &g_Tree.Channels[i];
    return NULL;
}

DCompChannel *EnsureChannel(UINT ChannelId)
{
    DCompChannel *Ch = FindChannel(ChannelId);
    if (Ch != NULL)
        return Ch;
    if (g_Tree.ChannelCount == g_Tree.ChannelCapacity)
    {
        ULONG NewCap = g_Tree.ChannelCapacity ? g_Tree.ChannelCapacity * 2 : 16;
        DCompChannel *NewArr = (DCompChannel *)realloc(g_Tree.Channels, NewCap * sizeof(DCompChannel));
        if (NewArr == NULL)
            return NULL;
        g_Tree.Channels = NewArr;
        g_Tree.ChannelCapacity = NewCap;
    }
    Ch = &g_Tree.Channels[g_Tree.ChannelCount++];
    ZeroMemory(Ch, sizeof(*Ch));
    Ch->ChannelId = ChannelId;
    return Ch;
}

void FreeResource(DCompResource *Res)
{
    free(Res->Children);
    Res->Children = NULL;
    Res->ChildCount = Res->ChildCapacity = 0;
}

void RemoveChannel(UINT ChannelId)
{
    for (ULONG i = 0; i < g_Tree.ChannelCount; ++i)
    {
        if (g_Tree.Channels[i].ChannelId == ChannelId)
        {
            DCompChannel *Ch = &g_Tree.Channels[i];
            for (ULONG j = 0; j < Ch->Count; ++j)
                FreeResource(&Ch->Resources[j]);
            free(Ch->Resources);
            if (i + 1 < g_Tree.ChannelCount)
                g_Tree.Channels[i] = g_Tree.Channels[g_Tree.ChannelCount - 1];
            --g_Tree.ChannelCount;
            return;
        }
    }
}

DCompResource *FindResource(DCompChannel *Ch, UINT InternalId)
{
    if (Ch == NULL || InternalId == 0)
        return NULL;
    for (ULONG i = 0; i < Ch->Count; ++i)
        if (Ch->Resources[i].InternalId == InternalId)
            return &Ch->Resources[i];
    return NULL;
}

DCompResource *CreateResource(DCompChannel *Ch, UINT InternalId, UINT Type)
{
    DCompResource *Res = FindResource(Ch, InternalId);
    if (Res != NULL)
        return Res;
    if (Ch->Count == Ch->Capacity)
    {
        ULONG NewCap = Ch->Capacity ? Ch->Capacity * 2 : 32;
        DCompResource *NewArr = (DCompResource *)realloc(Ch->Resources, NewCap * sizeof(DCompResource));
        if (NewArr == NULL)
            return NULL;
        Ch->Resources = NewArr;
        Ch->Capacity = NewCap;
    }
    Res = &Ch->Resources[Ch->Count++];
    ZeroMemory(Res, sizeof(*Res));
    Res->InternalId = InternalId;
    Res->Type = Type;
    Res->Opacity = 1.0f;
    Res->Visible = TRUE;
    Res->InterpolationMode = 1;
    Res->ClipRect[0] = -16777216.0f;
    Res->ClipRect[1] = -16777216.0f;
    Res->ClipRect[2] = 16777216.0f;
    Res->ClipRect[3] = 16777216.0f;
    Res->Matrix[0] = Res->Matrix[5] = Res->Matrix[10] = Res->Matrix[15] = 1.0f;
    Res->EffectOpacity = 1.0f;
    Res->EffectSaturation = 1.0f;
    return Res;
}

void RebuildTransform2D(DCompResource *Res)
{
    FLOAT A[6] = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
    FLOAT P0 = Res->Tr2DParams[0];
    FLOAT P1 = Res->Tr2DParams[1];
    FLOAT P2 = Res->Tr2DParams[2];
    FLOAT P3 = Res->Tr2DParams[3];

    switch (Res->Tr2DKind)
    {
        case DCOMP_TR2D_KIND_TRANSLATE:
            A[4] = P0;
            A[5] = P1;
            break;
        case DCOMP_TR2D_KIND_SCALE:
            A[0] = P0;
            A[3] = P1;
            A[4] = P2 * (1.0f - P0);
            A[5] = P3 * (1.0f - P1);
            break;
        case DCOMP_TR2D_KIND_ROTATE:
        {
            FLOAT Rad = P0 * (kPi / 180.0f);
            FLOAT C = cosf(Rad), S = sinf(Rad);
            A[0] = C;  A[1] = S;
            A[2] = -S; A[3] = C;
            A[4] = P1 - C * P1 + S * P2;
            A[5] = P2 - S * P1 - C * P2;
            break;
        }
        case DCOMP_TR2D_KIND_SKEW:
        {
            FLOAT Tx = tanf(P0 * (kPi / 180.0f));
            FLOAT Ty = tanf(P1 * (kPi / 180.0f));
            A[1] = Ty;
            A[2] = Tx;
            A[4] = -Tx * P3;
            A[5] = -Ty * P2;
            break;
        }
        default:
            return;
    }
    Matrix4x4 M = MatFrom2D(A);
    memcpy(Res->Matrix, M.M, sizeof(Res->Matrix));
}

Matrix4x4 EvaluateTransformMatrix(DCompChannel *Ch, const DCompResource *Res, ULONG Depth)
{
    if (Res == NULL || Depth >= 8)
        return MatIdentity();
    if (Res->Type == DCOMP_RESOURCE_TRANSFORM_2D && Res->TrGroupCount > 0)
    {
        Matrix4x4 Acc = MatIdentity();
        for (UINT i = 0; i < Res->TrGroupCount && i < 16; ++i)
        {
            const DCompResource *Member = FindResource(Ch, Res->TrGroupMembers[i]);
            if (Member != NULL && Member->Type == DCOMP_RESOURCE_TRANSFORM_2D)
                Acc = MatMul(Acc, EvaluateTransformMatrix(Ch, Member, Depth + 1));
        }
        return Acc;
    }
    Matrix4x4 R;
    memcpy(R.M, Res->Matrix, sizeof(R.M));
    return R;
}

void ReleaseResource(DCompChannel *Ch, UINT InternalId)
{
    if (Ch == NULL)
        return;
    for (ULONG i = 0; i < Ch->Count; ++i)
    {
        if (Ch->Resources[i].InternalId == InternalId)
        {
            FreeResource(&Ch->Resources[i]);
            if (i + 1 < Ch->Count)
                Ch->Resources[i] = Ch->Resources[Ch->Count - 1];
            --Ch->Count;
            return;
        }
    }
}

void InsertChild(DCompResource *Parent, UINT ChildId, UINT PrevId, BOOL InsertAfter)
{
    if (Parent == NULL || ChildId == 0)
        return;
    if (Parent->ChildCount == Parent->ChildCapacity)
    {
        ULONG NewCap = Parent->ChildCapacity ? Parent->ChildCapacity * 2 : 8;
        UINT *NewArr = (UINT *)realloc(Parent->Children, NewCap * sizeof(UINT));
        if (NewArr == NULL)
            return;
        Parent->Children = NewArr;
        Parent->ChildCapacity = NewCap;
    }
    ULONG Pos = Parent->ChildCount;
    if (PrevId != 0)
    {
        for (ULONG i = 0; i < Parent->ChildCount; ++i)
        {
            if (Parent->Children[i] == PrevId)
            {
                Pos = InsertAfter ? i + 1 : i;
                break;
            }
        }
    }
    else if (!InsertAfter)
    {
        Pos = 0;
    }
    if (Pos < Parent->ChildCount)
        memmove(&Parent->Children[Pos + 1], &Parent->Children[Pos], (Parent->ChildCount - Pos) * sizeof(UINT));
    Parent->Children[Pos] = ChildId;
    ++Parent->ChildCount;
}

DCompSurfaceEntry *FindSurface(ULONGLONG Token)
{
    for (ULONG i = 0; i < g_Tree.SurfaceCount; ++i)
        if (g_Tree.Surfaces[i].Desc.SurfaceToken == Token)
            return &g_Tree.Surfaces[i];
    return NULL;
}

DCompSurfaceEntry *EnsureSurface(ULONGLONG Token)
{
    DCompSurfaceEntry *S = FindSurface(Token);
    if (S != NULL)
        return S;
    if (g_Tree.SurfaceCount == g_Tree.SurfaceCapacity)
    {
        ULONG NewCap = g_Tree.SurfaceCapacity ? g_Tree.SurfaceCapacity * 2 : 32;
        DCompSurfaceEntry *NewArr = (DCompSurfaceEntry *)realloc(g_Tree.Surfaces, NewCap * sizeof(DCompSurfaceEntry));
        if (NewArr == NULL)
            return NULL;
        g_Tree.Surfaces = NewArr;
        g_Tree.SurfaceCapacity = NewCap;
    }
    S = &g_Tree.Surfaces[g_Tree.SurfaceCount++];
    ZeroMemory(S, sizeof(*S));
    S->Desc.SurfaceToken = Token;
    return S;
}

void ApplySurfaceUpdate(const DWM_DCOMP_SURFACE_UPDATE_RECORD *Rec)
{
    DCompSurfaceEntry *S = EnsureSurface(Rec->SurfaceToken);
    if (S == NULL)
        return;

    if (Rec->Flags & DWM_DCOMP_SURFACE_DESTROYED)
    {
        S->Destroyed = TRUE;
        S->PendingReleaseUpdateId = Rec->UpdateId ? Rec->UpdateId : (S->HasData ? S->Desc.UpdateId : 0);
        S->HasData = FALSE;
        S->HasRetained = FALSE;
        return;
    }

    if (Rec->Flags & DWM_DCOMP_SURFACE_WINDOW)
    {
        S->Window = Rec->Window;
        S->Desc.UpdateId = Rec->UpdateId;
        return;
    }

    if (Rec->Flags & DWM_DCOMP_SURFACE_CLEAR)
    {
        if ((S->HasData || S->HasRetained) && !S->Destroyed &&
            DwmD3dVisualRetainSurface(S->Desc.SurfaceToken, S->Desc.SurfaceToken))
        {
            S->HasRetained = TRUE;
        }
        else
        {
            S->HasRetained = FALSE;
        }
        if (S->HasData && S->Desc.UpdateId > S->PendingReleaseUpdateId)
            S->PendingReleaseUpdateId = S->Desc.UpdateId;
        if (Rec->UpdateId > S->PendingReleaseUpdateId)
            S->PendingReleaseUpdateId = Rec->UpdateId;
        S->HasData = FALSE;
        S->Desc.GlobalShare = 0;
        return;
    }

    if (S->HasData && S->Desc.UpdateId != 0 && S->Desc.UpdateId < Rec->UpdateId)
    {
        if (S->Desc.UpdateId > S->PendingReleaseUpdateId)
            S->PendingReleaseUpdateId = S->Desc.UpdateId;
    }
    S->Desc.SurfaceToken = Rec->SurfaceToken;
    S->Desc.AdapterLuid = Rec->AdapterLuid;
    S->Desc.GlobalShare = Rec->GlobalShare;
    S->Desc.Generation = Rec->Generation;
    S->Desc.UpdateId = Rec->UpdateId;
    S->Desc.Width = Rec->Width;
    S->Desc.Height = Rec->Height;
    S->Desc.Format = Rec->Format;
    S->Desc.Flags = Rec->Flags;
    S->Desc.SourceWidth = Rec->SourceWidth;
    S->Desc.SourceHeight = Rec->SourceHeight;
    S->HasData = Rec->GlobalShare != 0 && Rec->Width != 0 && Rec->Height != 0;
    if (S->HasData)
        S->HasRetained = FALSE;
}

void ApplyTargetDetached(const DWM_DCOMP_TARGET_DETACHED_RECORD *Rec)
{
    for (ULONG c = 0; c < g_Tree.ChannelCount; ++c)
    {
        DCompChannel *Ch = &g_Tree.Channels[c];
        for (ULONG r = 0; r < Ch->Count; ++r)
        {
            DCompResource *Res = &Ch->Resources[r];
            if (Res->Type == DCOMP_RESOURCE_HWND_TARGET &&
                DwmDCompDetachMatches(Rec->BindingId, Rec->Window, Rec->Topmost,
                                      Res->TargetBindingId, Res->TargetWindow, Res->TargetTopmost))
            {
                Res->TargetDetached = TRUE;
                Res->TargetWindow = 0;
            }
        }
    }
}

void ApplyCommands(DCompChannel *Ch, const BYTE *Data, ULONG Bytes, ULONGLONG NowQpc)
{
    ULONG Offset = 0;

    while (Offset + 3 * sizeof(UINT) <= Bytes)
    {
        const UINT *Cmd = (const UINT *)(Data + Offset);
        UINT Length = Cmd[0];
        UINT Opcode = Cmd[1];
        UINT ResId = Cmd[2];
        const UINT *Payload = Cmd + 3;
        UINT PayloadCount;

        if (Length < 3 * sizeof(UINT) || (Length & 3u) != 0 || Length > Bytes - Offset)
            break;
        PayloadCount = (Length / sizeof(UINT)) - 3;

        switch (Opcode)
        {
            case DCompMilCreateResource:
                if (PayloadCount >= 1)
                    CreateResource(Ch, ResId, Payload[0]);
                break;

            case DCompMilReleaseResource:
                ReleaseResource(Ch, ResId);
                break;

            case DCompMilVisualRemoveAllChildren:
            {
                DCompResource *Res = FindResource(Ch, ResId);
                if (Res != NULL)
                    Res->ChildCount = 0;
                break;
            }

            case DCompMilVisualInsertChild:
                if (PayloadCount >= 3)
                    InsertChild(FindResource(Ch, ResId), Payload[0], Payload[1], Payload[2] != 0);
                break;

            case DCompMilVisualOffset:
                if (PayloadCount >= 3)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                    {
                        Res->OffsetX = BitsToFloat(Payload[0]);
                        Res->OffsetY = BitsToFloat(Payload[1]);
                        Res->OffsetZ = BitsToFloat(Payload[2]);
                    }
                }
                break;

            case DCompMilVisualSize:
                if (PayloadCount >= 2)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                    {
                        Res->SizeX = BitsToFloat(Payload[0]);
                        Res->SizeY = BitsToFloat(Payload[1]);
                    }
                }
                break;

            case DCompMilVisualOpacity:
                if (PayloadCount >= 1)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                    {
                        Res->Opacity = BitsToFloat(Payload[0]);
                    }
                }
                break;

            case DCompMilVisualVisible:
                if (PayloadCount >= 1)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                        Res->Visible = Payload[0] != 0;
                }
                break;

            case DCompMilVisualRenderOptions:
                if (PayloadCount >= 9)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                    {
                        if (Payload[0] & (1u << 1))
                            Res->InterpolationMode = Payload[1];
                        if (Payload[0] & (1u << 3))
                            Res->CompositeMode = Payload[5] == 5 ? 0 : Payload[5] / 2;
                    }
                }
                break;

            case DCompMilVisualOptions:
                if (PayloadCount >= 1)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                        Res->OpacityMode = (Payload[0] >> 8) & 0xFFu;
                }
                break;

            case DCompMilSetReference:
                if (PayloadCount >= 2)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                    {
                        switch (Payload[0])
                        {
                            case DCOMP_REF_VISUAL_CONTENT:
                                if (Payload[1] != 0 && Payload[1] != Res->ContentRef && Res->ContentRef != 0)
                                {
                                    const DCompResource *OldSurfRes = FindResource(Ch, Res->ContentRef);
                                    const DCompResource *NewSurfRes = FindResource(Ch, Payload[1]);
                                    if (OldSurfRes != NULL && OldSurfRes->Type == DCOMP_RESOURCE_SURFACE &&
                                        OldSurfRes->SurfaceToken != 0 &&
                                        NewSurfRes != NULL && NewSurfRes->Type == DCOMP_RESOURCE_SURFACE &&
                                        NewSurfRes->SurfaceToken != 0 &&
                                        NewSurfRes->SurfaceToken != OldSurfRes->SurfaceToken)
                                    {
                                        const DCompSurfaceEntry *OldSurf = FindSurface(OldSurfRes->SurfaceToken);
                                        if (OldSurf != NULL && (OldSurf->HasData || OldSurf->HasRetained) && !OldSurf->Destroyed)
                                        {
                                            DWM_VISUAL_SURFACE_DESC OldDesc = OldSurf->Desc;
                                            DCompSurfaceEntry *NewSurf = EnsureSurface(NewSurfRes->SurfaceToken);
                                            if (NewSurf != NULL && !NewSurf->HasData && !NewSurf->HasRetained && !NewSurf->Destroyed &&
                                                DwmD3dVisualRetainSurface(OldDesc.SurfaceToken, NewSurf->Desc.SurfaceToken))
                                            {
                                                NewSurf->Desc.AdapterLuid = OldDesc.AdapterLuid;
                                                NewSurf->Desc.GlobalShare = 0;
                                                NewSurf->Desc.Generation = 0;
                                                NewSurf->Desc.UpdateId = 0;
                                                NewSurf->Desc.Width = OldDesc.Width;
                                                NewSurf->Desc.Height = OldDesc.Height;
                                                NewSurf->Desc.SourceWidth = OldDesc.SourceWidth;
                                                NewSurf->Desc.SourceHeight = OldDesc.SourceHeight;
                                                NewSurf->Desc.Format = OldDesc.Format;
                                                NewSurf->Desc.Flags = OldDesc.Flags;
                                                NewSurf->HasRetained = TRUE;
                                            }
                                        }
                                    }
                                }
                                Res->ContentRef = Payload[1];
                                break;
                            case DCOMP_REF_VISUAL_CLIP: Res->ClipRef = Payload[1]; break;
                            case DCOMP_REF_VISUAL_TRANSFORM: Res->TransformRef = Payload[1]; break;
                            case DCOMP_REF_VISUAL_EFFECT: Res->EffectRef = Payload[1]; break;
                            case DCOMP_REF_TARGET_ROOT: Res->TargetRootRef = Payload[1]; break;
                            case DCOMP_REF_EFFECT_TRANSFORM3D: Res->EffectTransform3DRef = Payload[1]; break;
                            default: break;
                        }
                    }
                }
                break;

            case DCompMilSetTargetWindow:
                if (PayloadCount >= 4)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                    {
                        Res->TargetWindow = (ULONGLONG)Payload[0] | ((ULONGLONG)Payload[1] << 32);
                        Res->TargetTopmost = Payload[2] != 0 ? 1u : 0u;
                        Res->TargetBindingId = Payload[3];
                        Res->TargetDetached = FALSE;
                    }
                }
                break;

            case DCompMilSetSurfaceToken:
                if (PayloadCount >= 2)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                        Res->SurfaceToken = (ULONGLONG)Payload[0] | ((ULONGLONG)Payload[1] << 32);
                }
                break;

            case DCompMilSetSharedToken:
                if (PayloadCount >= 2)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                        Res->SharedToken = (ULONGLONG)Payload[0] | ((ULONGLONG)Payload[1] << 32);
                }
                break;

            case DCompMilSetInputSink:
                if (PayloadCount >= 2)
                {
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL)
                        Res->InputSink = (ULONGLONG)Payload[0] | ((ULONGLONG)Payload[1] << 32);
                }
                break;

            case DCompMilSetFloatArray:
                if (PayloadCount >= 2)
                {
                    UINT Prop = Payload[0];
                    UINT Count = Payload[1];
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL && Count <= 16 && PayloadCount >= 2 + Count)
                    {
                        FLOAT Vals[16];
                        for (UINT k = 0; k < Count; ++k)
                            Vals[k] = BitsToFloat(Payload[2 + k]);
                        switch (Prop)
                        {
                            case DCOMP_FARR_CLIP_RECT:
                                if (Count == 4)
                                    memcpy(Res->ClipRect, Vals, 4 * sizeof(FLOAT));
                                break;
                            case DCOMP_FARR_CLIP_RADII:
                                if (Count == 8)
                                    memcpy(Res->ClipRadii, Vals, 8 * sizeof(FLOAT));
                                break;
                            case DCOMP_FARR_TRANSFORM_2D:
                                if (Count == 6)
                                {
                                    Res->Tr2DKind = DCOMP_TR2D_KIND_NONE;
                                    Res->TrGroupCount = 0;
                                    memcpy(Res->Matrix, MatFrom2D(Vals).M, 16 * sizeof(FLOAT));
                                }
                                break;
                            case DCOMP_FARR_TRANSFORM_2D_PARAMS:
                                if (Count == 5)
                                {
                                    Res->Tr2DKind = (UINT)Vals[0];
                                    memcpy(Res->Tr2DParams, &Vals[1], 4 * sizeof(FLOAT));
                                    Res->TrGroupCount = 0;
                                    RebuildTransform2D(Res);
                                }
                                break;
                            case DCOMP_FARR_TRANSFORM_GROUP:
                                Res->Tr2DKind = DCOMP_TR2D_KIND_NONE;
                                Res->TrGroupCount = Count;
                                for (UINT k = 0; k < Count; ++k)
                                    Res->TrGroupMembers[k] = Payload[2 + k];
                                break;
                            case DCOMP_FARR_TRANSFORM_3D:
                                if (Count == 16)
                                    memcpy(Res->Matrix, Vals, 16 * sizeof(FLOAT));
                                break;
                            case DCOMP_FARR_EFFECT_PARAMS:
                                if (Count == 8)
                                {
                                    Res->EffectOpacity = Vals[0];
                                    Res->EffectBlurRadius = Vals[1];
                                    Res->EffectTint[0] = Vals[2];
                                    Res->EffectTint[1] = Vals[3];
                                    Res->EffectTint[2] = Vals[4];
                                    Res->EffectTint[3] = Vals[5];
                                    Res->EffectMode = (ULONG)Vals[6];
                                    Res->EffectSaturation = Vals[7];
                                }
                                break;
                            case DCOMP_FARR_VISUAL_CLIP_RECT:
                                if (Count == 4)
                                {
                                    memcpy(Res->InlineClip, Vals, 4 * sizeof(FLOAT));
                                    Res->HasInlineClip = TRUE;
                                }
                                else
                                {
                                    Res->HasInlineClip = FALSE;
                                }
                                break;
                            case DCOMP_FARR_VISUAL_TRANSFORM:
                                Res->InlineTransformCount = Count;
                                if (Count == 6)
                                    memcpy(Res->InlineTransform, MatFrom2D(Vals).M, 16 * sizeof(FLOAT));
                                else if (Count == 16)
                                    memcpy(Res->InlineTransform, Vals, 16 * sizeof(FLOAT));
                                break;
                            default:
                                break;
                        }
                    }
                }
                break;

            case DCompMilSetAnimation:
                if (PayloadCount >= 8)
                {
                    UINT SegCount = Payload[7];
                    UINT SegUints = SegCount * (sizeof(DCOMP_ANIM_SEGMENT) / sizeof(UINT));
                    DCompResource *Res = FindResource(Ch, ResId);
                    if (Res != NULL && SegCount <= DCOMP_ANIM_MAX_SEGMENTS && PayloadCount >= 8 + SegUints)
                    {
                        Res->AnimTargetId = Payload[0];
                        Res->AnimTargetProp = Payload[1];
                        Res->AnimBeginNs = (ULONGLONG)Payload[2] | ((ULONGLONG)Payload[3] << 32);
                        Res->AnimEndNs = (ULONGLONG)Payload[4] | ((ULONGLONG)Payload[5] << 32);
                        Res->AnimFlags = Payload[6];
                        Res->AnimSegCount = SegCount;
                        if (SegCount != 0)
                            memcpy(Res->AnimSegments, &Payload[8], SegCount * sizeof(DCOMP_ANIM_SEGMENT));
                        Res->AnimStartQpc = NowQpc;
                        Res->AnimActive = Res->AnimTargetId != 0 && SegCount != 0;
                        Res->AnimEnded = FALSE;
                    }
                }
                break;

            default:
                break;
        }

        Offset += Length;
    }
}

FLOAT EvaluateAnimation(const DCompResource *Anim, FLOAT ElapsedSec)
{
    FLOAT T = ElapsedSec;
    const DCOMP_ANIM_SEGMENT *Seg = &Anim->AnimSegments[0];

    for (UINT i = 0; i < Anim->AnimSegCount; ++i)
    {
        const DCOMP_ANIM_SEGMENT *Cur = &Anim->AnimSegments[i];
        if (Cur->Type == DCOMP_ANIM_SEG_REPEAT && T >= Cur->BeginOffset)
        {
            if (i + 1 < Anim->AnimSegCount && T >= Anim->AnimSegments[i + 1].BeginOffset)
                break;
            FLOAT Dur = Cur->Param0;
            if (Dur > 1e-5f)
            {
                FLOAT Base = Cur->BeginOffset - Dur;
                if (Base < 0.0f) Base = 0.0f;
                T = Base + fmodf(T - Base, Dur);
            }
            break;
        }
    }

    for (UINT i = 0; i < Anim->AnimSegCount; ++i)
    {
        if (Anim->AnimSegments[i].Type != DCOMP_ANIM_SEG_REPEAT &&
            T >= Anim->AnimSegments[i].BeginOffset)
        {
            Seg = &Anim->AnimSegments[i];
        }
    }

    FLOAT LocalT = T - Seg->BeginOffset;
    if (LocalT < 0.0f)
        LocalT = 0.0f;
    if (Seg->Type == DCOMP_ANIM_SEG_SINUSOIDAL)
    {
        FLOAT Bias = Seg->Param0;
        FLOAT Amp = Seg->Param1;
        FLOAT Freq = Seg->Param2;
        FLOAT PhaseRad = Seg->Param3 * (kPi / 180.0f);
        return Bias + Amp * sinf(2.0f * kPi * Freq * LocalT + PhaseRad);
    }
    return Seg->Param0 + LocalT * (Seg->Param1 + LocalT * (Seg->Param2 + LocalT * Seg->Param3));
}

BOOL StepAnimations(ULONGLONG NowQpc)
{
    BOOL AnyRunning = FALSE;

    if (g_Tree.QpcFreq == 0)
    {
        LARGE_INTEGER F;
        if (QueryPerformanceFrequency(&F) && F.QuadPart > 0)
            g_Tree.QpcFreq = (ULONGLONG)F.QuadPart;
    }
    if (g_Tree.QpcFreq == 0)
        return FALSE;

    for (ULONG c = 0; c < g_Tree.ChannelCount; ++c)
    {
        DCompChannel *Ch = &g_Tree.Channels[c];
        for (ULONG r = 0; r < Ch->Count; ++r)
        {
            DCompResource *Anim = &Ch->Resources[r];
            DCompResource *Target;
            FLOAT ElapsedSec;
            FLOAT SampleSec = 0.0f;
            FLOAT Val;

            if (Anim->Type != DCOMP_RESOURCE_ANIMATION || !Anim->AnimActive)
                continue;
            Target = FindResource(Ch, Anim->AnimTargetId);
            if (Target == NULL)
            {
                Anim->AnimActive = FALSE;
                continue;
            }
            if (!Anim->AnimEnded)
            {
                ElapsedSec = (FLOAT)((double)(NowQpc - Anim->AnimStartQpc) / (double)g_Tree.QpcFreq);
                FLOAT BeginSec = (FLOAT)((double)Anim->AnimBeginNs / 1e9);
                /* The step that reaches the end value still has to be composed. */
                AnyRunning = TRUE;
                if (ElapsedSec < BeginSec)
                    continue;
                SampleSec = ElapsedSec - BeginSec;
                Anim->AnimEnded = Anim->AnimEndNs != 0 && SampleSec >= (FLOAT)((double)Anim->AnimEndNs / 1e9);
            }
            if (Anim->AnimEnded)
                SampleSec = Anim->AnimSegments[Anim->AnimSegCount - 1].BeginOffset;

            Val = EvaluateAnimation(Anim, SampleSec);
            switch (Anim->AnimTargetProp)
            {
                case DCOMP_ANIM_PROP_OFFSET_X: Target->OffsetX = Val; break;
                case DCOMP_ANIM_PROP_OFFSET_Y: Target->OffsetY = Val; break;
                case DCOMP_ANIM_PROP_OFFSET_Z: Target->OffsetZ = Val; break;
                case DCOMP_ANIM_PROP_OPACITY:
                    if (Val < 0.0f) Val = 0.0f;
                    if (Val > 1.0f) Val = 1.0f;
                    Target->Opacity = Val;
                    break;
                case DCOMP_ANIM_PROP_CLIP_LEFT: Target->ClipRect[0] = Val; break;
                case DCOMP_ANIM_PROP_CLIP_TOP: Target->ClipRect[1] = Val; break;
                case DCOMP_ANIM_PROP_CLIP_RIGHT: Target->ClipRect[2] = Val; break;
                case DCOMP_ANIM_PROP_CLIP_BOTTOM: Target->ClipRect[3] = Val; break;
                case DCOMP_ANIM_PROP_EFFECT_OPACITY:
                    if (Val < 0.0f) Val = 0.0f;
                    if (Val > 1.0f) Val = 1.0f;
                    Target->EffectOpacity = Val;
                    break;
                default:
                    if (Anim->AnimTargetProp >= DCOMP_ANIM_PROP_CLIP_RADIUS_BASE &&
                        Anim->AnimTargetProp < DCOMP_ANIM_PROP_CLIP_RADIUS_BASE + 8)
                    {
                        Target->ClipRadii[Anim->AnimTargetProp - DCOMP_ANIM_PROP_CLIP_RADIUS_BASE] =
                            Val > 0.0f ? Val : 0.0f;
                    }
                    else if (Anim->AnimTargetProp >= DCOMP_ANIM_PROP_MATRIX_BASE &&
                             Anim->AnimTargetProp < DCOMP_ANIM_PROP_MATRIX_BASE + 16)
                    {
                        Target->Matrix[Anim->AnimTargetProp - DCOMP_ANIM_PROP_MATRIX_BASE] = Val;
                    }
                    else if (Anim->AnimTargetProp >= DCOMP_ANIM_PROP_TR2D_PARAM_BASE &&
                             Anim->AnimTargetProp < DCOMP_ANIM_PROP_TR2D_PARAM_BASE + 4)
                    {
                        Target->Tr2DParams[Anim->AnimTargetProp - DCOMP_ANIM_PROP_TR2D_PARAM_BASE] = Val;
                        RebuildTransform2D(Target);
                    }
                    else if (Anim->AnimTargetProp >= DCOMP_ANIM_PROP_MAT2D_BASE &&
                             Anim->AnimTargetProp < DCOMP_ANIM_PROP_MAT2D_BASE + 6)
                    {
                        static const UINT kMat2DSlots[6] = {0, 1, 4, 5, 12, 13};
                        Target->Tr2DKind = DCOMP_TR2D_KIND_NONE;
                        Target->TrGroupCount = 0;
                        Target->Matrix[kMat2DSlots[Anim->AnimTargetProp - DCOMP_ANIM_PROP_MAT2D_BASE]] = Val;
                    }
                    break;
            }
        }
    }
    return AnyRunning;
}

void BuildVisualClip(const DCompChannel *Ch, const DCompResource *Visual, DWM_VISUAL_CLIP *OutClip)
{
    ZeroMemory(OutClip, sizeof(*OutClip));
    if (Visual->ClipRef != 0)
    {
        const DCompResource *ClipRes = FindResource(const_cast<DCompChannel *>(Ch), Visual->ClipRef);
        if (ClipRes != NULL && ClipRes->Type == DCOMP_RESOURCE_RECTANGLE_CLIP)
        {
            OutClip->Enabled = TRUE;
            OutClip->Left = ClipRes->ClipRect[0];
            OutClip->Top = ClipRes->ClipRect[1];
            OutClip->Right = ClipRes->ClipRect[2];
            OutClip->Bottom = ClipRes->ClipRect[3];
            OutClip->RadiiX[0] = ClipRes->ClipRadii[0];
            OutClip->RadiiY[0] = ClipRes->ClipRadii[1];
            OutClip->RadiiX[1] = ClipRes->ClipRadii[2];
            OutClip->RadiiY[1] = ClipRes->ClipRadii[3];
            OutClip->RadiiX[2] = ClipRes->ClipRadii[4];
            OutClip->RadiiY[2] = ClipRes->ClipRadii[5];
            OutClip->RadiiX[3] = ClipRes->ClipRadii[6];
            OutClip->RadiiY[3] = ClipRes->ClipRadii[7];
            return;
        }
    }
    if (Visual->HasInlineClip)
    {
        OutClip->Enabled = TRUE;
        OutClip->Left = Visual->InlineClip[0];
        OutClip->Top = Visual->InlineClip[1];
        OutClip->Right = Visual->InlineClip[2];
        OutClip->Bottom = Visual->InlineClip[3];
    }
}

BOOL HasRoundedRadii(const DWM_VISUAL_CLIP *Clip)
{
    if (!Clip->Enabled)
        return FALSE;
    for (int i = 0; i < 4; ++i)
        if (Clip->RadiiX[i] > 0.0f || Clip->RadiiY[i] > 0.0f)
            return TRUE;
    return FALSE;
}

BOOL IsShaderClipNeeded(const Matrix4x4 &World, const DWM_VISUAL_CLIP *Clip)
{
    if (HasRoundedRadii(Clip))
        return TRUE;
    if (fabsf(World.M[1]) > 1e-6f || fabsf(World.M[4]) > 1e-6f ||
        fabsf(World.M[3]) > 1e-6f || fabsf(World.M[7]) > 1e-6f ||
        fabsf(World.M[15] - 1.0f) > 1e-6f)
    {
        return TRUE;
    }
    return FALSE;
}

Matrix4x4 VisualToWorld(DCompChannel *Ch, const DCompResource *Visual, const DCompResource *Effect,
                        const Matrix4x4 &ParentWorld)
{
    Matrix4x4 OffsetMat = MatMul(MatTranslate(Visual->OffsetX, Visual->OffsetY, Visual->OffsetZ), ParentWorld);
    Matrix4x4 LocalTransform = MatIdentity();
    if (Visual->TransformRef != 0)
    {
        const DCompResource *Tr = FindResource(Ch, Visual->TransformRef);
        if (Tr != NULL && (Tr->Type == DCOMP_RESOURCE_TRANSFORM_2D || Tr->Type == DCOMP_RESOURCE_TRANSFORM_3D))
            LocalTransform = EvaluateTransformMatrix(Ch, Tr, 0);
    }
    else if (Visual->InlineTransformCount == 6 || Visual->InlineTransformCount == 16)
    {
        memcpy(LocalTransform.M, Visual->InlineTransform, sizeof(LocalTransform.M));
    }
    if (Effect != NULL)
    {
        if (Effect->Type == DCOMP_RESOURCE_EFFECT_GROUP && Effect->EffectTransform3DRef != 0)
        {
            const DCompResource *Tr3 = FindResource(Ch, Effect->EffectTransform3DRef);
            if (Tr3 != NULL && (Tr3->Type == DCOMP_RESOURCE_TRANSFORM_3D || Tr3->Type == DCOMP_RESOURCE_TRANSFORM_2D))
                LocalTransform = MatMul(LocalTransform, EvaluateTransformMatrix(Ch, Tr3, 0));
        }
        else if (Effect->Type == DCOMP_RESOURCE_TRANSFORM_3D || Effect->Type == DCOMP_RESOURCE_TRANSFORM_2D)
        {
            LocalTransform = MatMul(LocalTransform, EvaluateTransformMatrix(Ch, Effect, 0));
        }
    }
    return MatMul(LocalTransform, OffsetMat);
}

BOOL RenderNode(DCompChannel *Ch, const DCompResource *Visual,
                const Matrix4x4 &ParentWorld, const RECT &ParentScissor,
                const DWM_VISUAL_CLIP_STACK *ActiveClips,
                FLOAT InheritedOpacity, ULONG Depth);

BOOL RenderSharedTargets(ULONGLONG SharedToken,
                         const Matrix4x4 &World, const RECT &Scissor,
                         const DWM_VISUAL_CLIP_STACK *Clips,
                         FLOAT Opacity, ULONG Depth)
{
    for (ULONG c = 0; c < g_Tree.ChannelCount; ++c)
    {
        DCompChannel *Ch = &g_Tree.Channels[c];
        for (ULONG r = 0; r < Ch->Count; ++r)
        {
            const DCompResource *Target = &Ch->Resources[r];
            if (Target->Type != DCOMP_RESOURCE_SHARED_TARGET || Target->SharedToken != SharedToken ||
                Target->TargetRootRef == 0)
            {
                continue;
            }
            if (!RenderNode(Ch, FindResource(Ch, Target->TargetRootRef), World, Scissor, Clips, Opacity, Depth))
                return FALSE;
        }
    }
    return TRUE;
}

BOOL RenderNode(DCompChannel *Ch, const DCompResource *Visual,
                const Matrix4x4 &ParentWorld, const RECT &ParentScissor,
                const DWM_VISUAL_CLIP_STACK *ActiveClips,
                FLOAT InheritedOpacity, ULONG Depth)
{
    if (Visual == NULL || Visual->Type != DCOMP_RESOURCE_VISUAL || !Visual->Visible || Depth >= kMaxVisualDepth)
        return TRUE;

    const DCompResource *Effect = Visual->EffectRef ? FindResource(Ch, Visual->EffectRef) : NULL;
    FLOAT LocalOpacity = Visual->Opacity;
    if (Effect != NULL && Effect->Type == DCOMP_RESOURCE_EFFECT_GROUP)
        LocalOpacity *= Effect->EffectOpacity;
    if (LocalOpacity <= 0.0f)
        return TRUE;
    if (LocalOpacity > 1.0f)
        LocalOpacity = 1.0f;

    Matrix4x4 World = VisualToWorld(Ch, Visual, Effect, ParentWorld);

    DWM_VISUAL_CLIP LocalClip;
    BuildVisualClip(Ch, Visual, &LocalClip);

    RECT Scissor = ParentScissor;
    DWM_VISUAL_CLIP_STACK OuterClips = {};
    if (ActiveClips != NULL)
        OuterClips = *ActiveClips;

    BOOL HasLocalPlane = FALSE;
    DWM_VISUAL_CLIP_PLANE LocalPlane = {};
    if (LocalClip.Enabled)
    {
        if (LocalClip.Right <= LocalClip.Left || LocalClip.Bottom <= LocalClip.Top)
            return TRUE;
        RECT ClipBounds = TransformBounds(World, LocalClip.Left, LocalClip.Top, LocalClip.Right, LocalClip.Bottom);
        if (!IntersectRect(&Scissor, &Scissor, &ClipBounds))
            return TRUE;
        if (IsShaderClipNeeded(World, &LocalClip))
        {
            if (!MatInvertClipHomography(World, LocalPlane.InvMatrix))
                return TRUE;
            LocalPlane.Left = LocalClip.Left;
            LocalPlane.Top = LocalClip.Top;
            LocalPlane.Right = LocalClip.Right;
            LocalPlane.Bottom = LocalClip.Bottom;
            memcpy(LocalPlane.RadiiX, LocalClip.RadiiX, sizeof(LocalPlane.RadiiX));
            memcpy(LocalPlane.RadiiY, LocalClip.RadiiY, sizeof(LocalPlane.RadiiY));
            HasLocalPlane = TRUE;
        }
    }

    BOOL WantsBlurEffect = Effect != NULL && Effect->Type == DCOMP_RESOURCE_EFFECT_GROUP &&
                           Effect->EffectMode == DCOMP_EFFECT_MODE_BLUR && Effect->EffectBlurRadius > 0.0f;
    BOOL ClipOverflow = HasLocalPlane && OuterClips.Count >= DWM_VISUAL_MAX_SHADER_CLIPS;
    BOOL WantsLayer = (WantsBlurEffect || ClipOverflow ||
                       (LocalOpacity < 0.999f && Visual->OpacityMode == 0 &&
                        (Visual->ChildCount != 0 || Visual->SharedToken != 0)));
    FLOAT DrawOpacity = WantsLayer ? 1.0f : (InheritedOpacity * LocalOpacity);
    FLOAT LayerOpacity = InheritedOpacity * LocalOpacity;
    BOOL LayerOpened = FALSE;

    if (WantsLayer && Scissor.right > Scissor.left && Scissor.bottom > Scissor.top)
    {
        LayerOpened = DwmD3dVisualBeginLayer(&Scissor);
        if (!LayerOpened)
            DrawOpacity = LayerOpacity;
    }

    DWM_VISUAL_CLIP_STACK InnerClips = {};
    if (LayerOpened)
    {
        if (HasLocalPlane)
        {
            InnerClips.Count = 1;
            InnerClips.Planes[0] = LocalPlane;
        }
    }
    else
    {
        InnerClips = OuterClips;
        if (HasLocalPlane)
        {
            if (InnerClips.Count < DWM_VISUAL_MAX_SHADER_CLIPS)
                InnerClips.Planes[InnerClips.Count++] = LocalPlane;
            else
                InnerClips.Planes[DWM_VISUAL_MAX_SHADER_CLIPS - 1] = LocalPlane;
        }
    }

    if (Effect != NULL && Effect->Type == DCOMP_RESOURCE_EFFECT_GROUP &&
        Effect->EffectMode == DCOMP_EFFECT_MODE_BACKDROP)
    {
        FLOAT W = Visual->SizeX;
        FLOAT H = Visual->SizeY;
        if ((W <= 0.0f || H <= 0.0f) && LocalClip.Enabled)
        {
            W = LocalClip.Right - LocalClip.Left;
            H = LocalClip.Bottom - LocalClip.Top;
        }
        if (W > 0.0f && H > 0.0f)
        {
            DwmD3dVisualDrawBackdrop(World.M, W, H,
                                     &InnerClips,
                                     &Scissor,
                                     Effect->EffectBlurRadius,
                                     Effect->EffectTint,
                                     Effect->EffectSaturation,
                                     DrawOpacity);
        }
    }

    if (Visual->ContentRef != 0)
    {
        const DCompResource *SurfRes = FindResource(Ch, Visual->ContentRef);
        if (SurfRes != NULL && SurfRes->Type == DCOMP_RESOURCE_SURFACE && SurfRes->SurfaceToken != 0)
        {
            const DCompSurfaceEntry *Surf = FindSurface(SurfRes->SurfaceToken);
            if (Surf != NULL && (Surf->HasData || Surf->HasRetained) && !Surf->Destroyed)
            {
                BOOL Premul = (Surf->Desc.Flags & DWM_DCOMP_SURFACE_PREMULTIPLIED) != 0;
                BOOL Nearest = Visual->InterpolationMode == 0;
                if (!DwmD3dVisualDrawSurface(&Surf->Desc, World.M,
                                             &InnerClips,
                                             &Scissor, DrawOpacity, Nearest, Premul,
                                             Visual->CompositeMode))
                {
                    if (LayerOpened)
                        DwmD3dVisualEndLayer(&Scissor, &OuterClips,
                                             &Scissor, LayerOpacity, WantsBlurEffect ? Effect->EffectBlurRadius : 0.0f);
                    return FALSE;
                }
            }
        }
    }

    if (Visual->SharedToken != 0 &&
        !RenderSharedTargets(Visual->SharedToken, World, Scissor, &InnerClips, DrawOpacity, Depth + 1))
    {
        if (LayerOpened)
            DwmD3dVisualEndLayer(&Scissor, &OuterClips,
                                 &Scissor, LayerOpacity, WantsBlurEffect ? Effect->EffectBlurRadius : 0.0f);
        return FALSE;
    }

    for (ULONG i = 0; i < Visual->ChildCount; ++i)
    {
        const DCompResource *Child = FindResource(Ch, Visual->Children[i]);
        if (!RenderNode(Ch, Child, World, Scissor, &InnerClips, DrawOpacity, Depth + 1))
        {
            if (LayerOpened)
                DwmD3dVisualEndLayer(&Scissor, &OuterClips,
                                     &Scissor, LayerOpacity, WantsBlurEffect ? Effect->EffectBlurRadius : 0.0f);
            return FALSE;
        }
    }

    if (LayerOpened)
    {
        if (!DwmD3dVisualEndLayer(&Scissor, &OuterClips,
                                  &Scissor, LayerOpacity, WantsBlurEffect ? Effect->EffectBlurRadius : 0.0f))
            return FALSE;
    }

    return TRUE;
}

struct InputPolygon
{
    BOOL Everywhere;
    ULONG Count;
    FLOAT X[DWM_DCOMP_INPUT_MAX_POINTS];
    FLOAT Y[DWM_DCOMP_INPUT_MAX_POINTS];
};

/* The sink that the visuals below a visual inherit, and the place of the visual that has it */
struct InputOwner
{
    ULONGLONG Sink;
    Matrix4x4 World;
};

/* Makes a polygon that is clockwise on the screen from a rectangle. Returns FALSE if nothing of it can be seen. */
BOOL PolygonFromRect(const Matrix4x4 &World, FLOAT Left, FLOAT Top, FLOAT Right, FLOAT Bottom, InputPolygon *Out)
{
    FLOAT Area = 0.0f;

    Out->Everywhere = FALSE;
    Out->Count = 4;
    if (!TransformPoint2D(World, Left, Top, &Out->X[0], &Out->Y[0]) ||
        !TransformPoint2D(World, Right, Top, &Out->X[1], &Out->Y[1]) ||
        !TransformPoint2D(World, Right, Bottom, &Out->X[2], &Out->Y[2]) ||
        !TransformPoint2D(World, Left, Bottom, &Out->X[3], &Out->Y[3]))
    {
        return FALSE;
    }
    for (ULONG i = 0; i < 4; ++i)
        Area += Out->X[i] * Out->Y[(i + 1) % 4] - Out->X[(i + 1) % 4] * Out->Y[i];
    if (fabsf(Area) < 1e-3f)
        return FALSE;
    if (Area < 0.0f)
    {
        FLOAT X = Out->X[1], Y = Out->Y[1];
        Out->X[1] = Out->X[3];
        Out->Y[1] = Out->Y[3];
        Out->X[3] = X;
        Out->Y[3] = Y;
    }
    return TRUE;
}

/* Cuts a convex polygon with another one. Returns FALSE if nothing is left. */
BOOL IntersectPolygon(InputPolygon *Polygon, const InputPolygon *Clip)
{
    if (Clip->Everywhere)
        return Polygon->Everywhere || Polygon->Count >= 3;
    if (Polygon->Everywhere)
    {
        *Polygon = *Clip;
        return Polygon->Count >= 3;
    }
    for (ULONG e = 0; e < Clip->Count && Polygon->Count >= 3; ++e)
    {
        FLOAT Ax = Clip->X[e], Ay = Clip->Y[e];
        FLOAT Dx = Clip->X[(e + 1) % Clip->Count] - Ax, Dy = Clip->Y[(e + 1) % Clip->Count] - Ay;
        InputPolygon Out = {};

        for (ULONG i = 0; i < Polygon->Count; ++i)
        {
            ULONG n = (i + 1) % Polygon->Count;
            FLOAT Here = Dx * (Polygon->Y[i] - Ay) - Dy * (Polygon->X[i] - Ax);
            FLOAT Next = Dx * (Polygon->Y[n] - Ay) - Dy * (Polygon->X[n] - Ax);

            if (Here >= 0.0f && Out.Count < DWM_DCOMP_INPUT_MAX_POINTS)
            {
                Out.X[Out.Count] = Polygon->X[i];
                Out.Y[Out.Count++] = Polygon->Y[i];
            }
            if (((Here > 0.0f && Next < 0.0f) || (Here < 0.0f && Next > 0.0f)) && Out.Count < DWM_DCOMP_INPUT_MAX_POINTS)
            {
                FLOAT Part = Here / (Here - Next);
                Out.X[Out.Count] = Polygon->X[i] + (Polygon->X[n] - Polygon->X[i]) * Part;
                Out.Y[Out.Count++] = Polygon->Y[i] + (Polygon->Y[n] - Polygon->Y[i]) * Part;
            }
        }
        *Polygon = Out;
    }
    return Polygon->Count >= 3;
}

LONG InputCoordinate(FLOAT Value)
{
    const FLOAT Limit = 4194304.0f;

    if (!(Value > -Limit))
        Value = -Limit;
    if (Value > Limit)
        Value = Limit;
    return (LONG)floorf(Value * DWM_DCOMP_INPUT_SCALE + 0.5f);
}

void AddInputRegion(const DCompResource *Target, const InputOwner &Owner, const InputPolygon &Polygon)
{
    DWM_DCOMP_INPUT_REGION *Region;

    if (g_Tree.NextRegionCount == DWM_DCOMP_INPUT_MAX_REGIONS)
        return;
    if (g_Tree.NextRegionCount == g_Tree.NextRegionCapacity)
    {
        ULONG Capacity = g_Tree.NextRegionCapacity ? g_Tree.NextRegionCapacity * 2 : 32;
        DWM_DCOMP_INPUT_REGION *Grown = (DWM_DCOMP_INPUT_REGION *)realloc(g_Tree.NextRegions, Capacity * sizeof(*Grown));
        if (Grown == NULL)
            return;
        g_Tree.NextRegions = Grown;
        g_Tree.NextRegionCapacity = Capacity;
    }
    Region = &g_Tree.NextRegions[g_Tree.NextRegionCount++];
    ZeroMemory(Region, sizeof(*Region));
    Region->Window = Target->TargetWindow;
    Region->Sink = Owner.Sink;
    Region->Topmost = Target->TargetTopmost;
    Region->PointCount = Polygon.Count;
    for (ULONG i = 0; i < Polygon.Count; ++i)
    {
        Region->Points[i].x = InputCoordinate(Polygon.X[i]);
        Region->Points[i].y = InputCoordinate(Polygon.Y[i]);
    }
    if (Owner.Sink != 0)
        memcpy(Region->Transform, Owner.World.M, sizeof(Region->Transform));
}

/* Lists the content below a visual, topmost first */
/* TODO: the round corners of a clip */
void CollectInput(const DCompResource *Target, DCompChannel *Ch, const DCompResource *Visual,
                  const Matrix4x4 &ParentWorld, const InputPolygon &ParentClip, const InputOwner &ParentOwner,
                  ULONG Depth)
{
    if (Visual == NULL || Visual->Type != DCOMP_RESOURCE_VISUAL || !Visual->Visible || Depth >= kMaxVisualDepth)
        return;

    const DCompResource *Effect = Visual->EffectRef ? FindResource(Ch, Visual->EffectRef) : NULL;
    Matrix4x4 World = VisualToWorld(Ch, Visual, Effect, ParentWorld);
    InputPolygon Clip = ParentClip;
    InputOwner Owner = ParentOwner;
    DWM_VISUAL_CLIP LocalClip;

    BuildVisualClip(Ch, Visual, &LocalClip);
    if (LocalClip.Enabled)
    {
        InputPolygon Local;
        if (LocalClip.Right <= LocalClip.Left || LocalClip.Bottom <= LocalClip.Top ||
            !PolygonFromRect(World, LocalClip.Left, LocalClip.Top, LocalClip.Right, LocalClip.Bottom, &Local) ||
            !IntersectPolygon(&Clip, &Local))
        {
            return;
        }
    }
    if (Visual->InputSink != 0)
    {
        Owner.Sink = Visual->InputSink;
        Owner.World = World;
    }

    for (ULONG i = Visual->ChildCount; i-- > 0;)
        CollectInput(Target, Ch, FindResource(Ch, Visual->Children[i]), World, Clip, Owner, Depth + 1);

    if (Visual->SharedToken != 0)
    {
        for (ULONG c = g_Tree.ChannelCount; c-- > 0;)
        {
            DCompChannel *Shared = &g_Tree.Channels[c];
            for (ULONG r = Shared->Count; r-- > 0;)
            {
                const DCompResource *Res = &Shared->Resources[r];
                if (Res->Type == DCOMP_RESOURCE_SHARED_TARGET && Res->SharedToken == Visual->SharedToken &&
                    Res->TargetRootRef != 0)
                {
                    CollectInput(Target, Shared, FindResource(Shared, Res->TargetRootRef), World, Clip, Owner, Depth + 1);
                }
            }
        }
    }

    const DCompResource *Content = Visual->ContentRef ? FindResource(Ch, Visual->ContentRef) : NULL;
    const DCompSurfaceEntry *Surface =
        (Content != NULL && Content->Type == DCOMP_RESOURCE_SURFACE && Content->SurfaceToken != 0)
            ? FindSurface(Content->SurfaceToken) : NULL;
    if (Surface != NULL && (Surface->HasData || Surface->HasRetained) && !Surface->Destroyed)
    {
        InputPolygon Polygon;
        if (PolygonFromRect(World, 0.0f, 0.0f, (FLOAT)Surface->Desc.SourceWidth, (FLOAT)Surface->Desc.SourceHeight, &Polygon) &&
            IntersectPolygon(&Polygon, &Clip))
        {
            AddInputRegion(Target, Owner, Polygon);
        }
    }
}

/* Tells the kernel where the visuals that take input are */
void PublishInputRegions()
{
    DWM_DCOMP_EXCHANGE Req = {};
    BOOL Used = FALSE;

    for (ULONG c = 0; c < g_Tree.ChannelCount && !Used; ++c)
    {
        for (ULONG r = 0; r < g_Tree.Channels[c].Count && !Used; ++r)
            Used = g_Tree.Channels[c].Resources[r].InputSink != 0;
    }

    g_Tree.NextRegionCount = 0;
    for (ULONG c = Used ? g_Tree.ChannelCount : 0; c-- > 0;)
    {
        DCompChannel *Ch = &g_Tree.Channels[c];
        for (ULONG r = Ch->Count; r-- > 0;)
        {
            const DCompResource *Target = &Ch->Resources[r];
            InputPolygon Clip = {};
            InputOwner Owner = {};

            if (Target->Type != DCOMP_RESOURCE_HWND_TARGET || Target->TargetDetached || Target->TargetRootRef == 0)
                continue;
            Clip.Everywhere = TRUE;
            CollectInput(Target, Ch, FindResource(Ch, Target->TargetRootRef), MatIdentity(), Clip, Owner, 0);
        }
    }

    if (g_Tree.NextRegionCount == g_Tree.InputRegionCount &&
        (g_Tree.NextRegionCount == 0 ||
         memcmp(g_Tree.NextRegions, g_Tree.InputRegions, g_Tree.NextRegionCount * sizeof(*g_Tree.NextRegions)) == 0))
    {
        return;
    }

    Req.StructSize = sizeof(Req);
    Req.Op = DWM_DCOMP_OP_SET_INPUT_REGIONS;
    Req.Buffer = (ULONGLONG)(ULONG_PTR)g_Tree.NextRegions;
    Req.BufferBytes = g_Tree.NextRegionCount * sizeof(*g_Tree.NextRegions);
    if ((NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Req, DWM_ROUTINE_DCOMP) < 0)
        return;

    free(g_Tree.InputRegions);
    g_Tree.InputRegions = g_Tree.NextRegions;
    g_Tree.InputRegionCount = g_Tree.NextRegionCount;
    g_Tree.NextRegions = NULL;
    g_Tree.NextRegionCount = g_Tree.NextRegionCapacity = 0;
}

} /* namespace */

extern "C" BOOL
DwmVisualTreePull(ULONGLONG *OutBatchSeq, BOOL *OutTreeChanged, BOOL *OutAnimating)
{
    LARGE_INTEGER Now;
    ULONGLONG LastSeq = 0;
    BOOL Changed = FALSE;

    if (OutBatchSeq) *OutBatchSeq = 0;
    if (OutTreeChanged) *OutTreeChanged = FALSE;
    if (OutAnimating) *OutAnimating = FALSE;

    QueryPerformanceCounter(&Now);

    if (g_Tree.PullBuffer == NULL)
    {
        g_Tree.PullBufferSize = 64 * 1024;
        g_Tree.PullBuffer = (BYTE *)malloc(g_Tree.PullBufferSize);
        if (g_Tree.PullBuffer == NULL)
            return FALSE;
    }

    for (;;)
    {
        DWM_DCOMP_EXCHANGE Req = {};
        NTSTATUS Status;

        Req.StructSize = sizeof(Req);
        Req.Op = DWM_DCOMP_OP_PULL_BATCHES;
        Req.Buffer = (ULONGLONG)(ULONG_PTR)g_Tree.PullBuffer;
        Req.BufferBytes = g_Tree.PullBufferSize;
        Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Req, DWM_ROUTINE_DCOMP);
        if (Status == STATUS_BUFFER_TOO_SMALL && Req.BytesWritten > g_Tree.PullBufferSize &&
            Req.BytesWritten <= 512u * 1024u)
        {
            BYTE *NewBuf = (BYTE *)realloc(g_Tree.PullBuffer, Req.BytesWritten);
            if (NewBuf == NULL)
                return FALSE;
            g_Tree.PullBuffer = NewBuf;
            g_Tree.PullBufferSize = Req.BytesWritten;
            continue;
        }
        if (Status < 0)
            break;
        if (Req.BatchSeq > LastSeq)
            LastSeq = Req.BatchSeq;

        ULONG Offset = 0;
        while (Offset + sizeof(DWM_DCOMP_RECORD_HEADER) <= Req.BytesWritten)
        {
            const DWM_DCOMP_RECORD_HEADER *Hdr = (const DWM_DCOMP_RECORD_HEADER *)(g_Tree.PullBuffer + Offset);
            const BYTE *Payload = g_Tree.PullBuffer + Offset + sizeof(*Hdr);

            if (Hdr->ByteCount > Req.BytesWritten - Offset - sizeof(*Hdr))
                break;

            switch (Hdr->Type)
            {
                case DWM_DCOMP_RECORD_BATCH_OPEN:
                    EnsureChannel(Hdr->ChannelId);
                    break;
                case DWM_DCOMP_RECORD_BATCH_CLOSE:
                    RemoveChannel(Hdr->ChannelId);
                    Changed = TRUE;
                    break;
                case DWM_DCOMP_RECORD_BATCH_COMMANDS:
                {
                    DCompChannel *Ch = EnsureChannel(Hdr->ChannelId);
                    if (Ch != NULL)
                    {
                        ApplyCommands(Ch, Payload, Hdr->ByteCount, (ULONGLONG)Now.QuadPart);
                        Changed = TRUE;
                    }
                    break;
                }
                case DWM_DCOMP_RECORD_SURFACE_UPDATE:
                    if (Hdr->ByteCount >= sizeof(DWM_DCOMP_SURFACE_UPDATE_RECORD))
                    {
                        ApplySurfaceUpdate((const DWM_DCOMP_SURFACE_UPDATE_RECORD *)Payload);
                        Changed = TRUE;
                    }
                    break;
                case DWM_DCOMP_RECORD_TARGET_DETACHED:
                    if (Hdr->ByteCount >= sizeof(DWM_DCOMP_TARGET_DETACHED_RECORD))
                    {
                        ApplyTargetDetached((const DWM_DCOMP_TARGET_DETACHED_RECORD *)Payload);
                        Changed = TRUE;
                    }
                    break;
                default:
                    break;
            }
            Offset += sizeof(*Hdr) + Hdr->ByteCount;
        }

        if (!Req.HasMore)
            break;
    }

    BOOL Animating = StepAnimations((ULONGLONG)Now.QuadPart);
    if (Changed || Animating)
        PublishInputRegions();
    if (OutBatchSeq) *OutBatchSeq = LastSeq;
    if (OutTreeChanged) *OutTreeChanged = Changed;
    if (OutAnimating) *OutAnimating = Animating;
    return TRUE;
}

static BOOL TargetMatchesTopWindow(ULONGLONG TargetWindow, ULONGLONG TopWindowHandle, BOOL *IsChildOut);

/* Identifies how the frames of a window and of the child windows that follow it are shown */
static ULONGLONG
WindowLayersId(const DWM_WIN *Window)
{
    ULONGLONG Id = 14695981039346656037ull;
    BOOL More = (Window->LayerFlags & DWM_WINDOW_HAS_CHILD_LAYERS) != 0;

    for (;; ++Window)
    {
        const LONG Values[] = {(LONG)Window->SurfaceId, (LONG)Window->DxGeneration,
                               (LONG)Window->DxUpdateId, (LONG)(Window->DxUpdateId >> 32),
                               Window->DxClientX, Window->DxClientY,
                               (LONG)Window->DxDrawWidth, (LONG)Window->DxDrawHeight,
                               (LONG)Window->DxSourceX, (LONG)Window->DxSourceY,
                               (LONG)Window->DxSourceWidth, (LONG)Window->DxSourceHeight,
                               Window->DxClip.left, Window->DxClip.top, Window->DxClip.right, Window->DxClip.bottom};
        RECT Shown;

        for (ULONG i = 0; i < ARRAYSIZE(Values); ++i)
            Id = (Id ^ (ULONG)Values[i]) * 1099511628211ull;
        for (ULONG i = 0; (Window->LayerFlags & DWM_WINDOW_DX_CLIPPED) &&
                          DwmFrameShownRect(Window, i, Window->x, Window->y, &Shown); ++i)
        {
            Id = (Id ^ (ULONG)Shown.left) * 1099511628211ull;
            Id = (Id ^ (ULONG)Shown.top) * 1099511628211ull;
            Id = (Id ^ (ULONG)Shown.right) * 1099511628211ull;
            Id = (Id ^ (ULONG)Shown.bottom) * 1099511628211ull;
        }
        if (!More)
            return Id;
        More = !(Window[1].LayerFlags & DWM_WINDOW_LAST_CHILD_LAYER);
    }
}

/* Marks the other windows that a visual of a window shows */
static VOID
MarkShownByVisual(DCompChannel *Ch, const DCompResource *Visual, ULONGLONG Window, ULONG Depth)
{
    if (Visual == NULL || Visual->Type != DCOMP_RESOURCE_VISUAL || !Visual->Visible || Depth >= kMaxVisualDepth)
        return;

    const DCompResource *Content = Visual->ContentRef ? FindResource(Ch, Visual->ContentRef) : NULL;
    if (Content != NULL && Content->Type == DCOMP_RESOURCE_SURFACE && Content->SurfaceToken != 0)
    {
        DCompSurfaceEntry *S = FindSurface(Content->SurfaceToken);
        if (S != NULL && S->Window != 0 && S->Window != Window && !S->Destroyed)
            S->Shown = TRUE;
    }
    for (ULONG c = 0; Visual->SharedToken != 0 && c < g_Tree.ChannelCount; ++c)
    {
        DCompChannel *Other = &g_Tree.Channels[c];
        for (ULONG r = 0; r < Other->Count; ++r)
        {
            const DCompResource *Target = &Other->Resources[r];
            if (Target->Type == DCOMP_RESOURCE_SHARED_TARGET && Target->SharedToken == Visual->SharedToken &&
                Target->TargetRootRef != 0)
            {
                MarkShownByVisual(Other, FindResource(Other, Target->TargetRootRef), Window, Depth + 1);
            }
        }
    }
    for (ULONG i = 0; i < Visual->ChildCount; ++i)
        MarkShownByVisual(Ch, FindResource(Ch, Visual->Children[i]), Window, Depth + 1);
}

static VOID
MarkShownWindows(ULONGLONG Window)
{
    for (ULONG c = 0; c < g_Tree.ChannelCount; ++c)
    {
        DCompChannel *Ch = &g_Tree.Channels[c];
        for (ULONG r = 0; r < Ch->Count; ++r)
        {
            const DCompResource *Target = &Ch->Resources[r];
            if (Target->Type == DCOMP_RESOURCE_HWND_TARGET && !Target->TargetDetached && Target->TargetRootRef != 0 &&
                TargetMatchesTopWindow(Target->TargetWindow, Window, NULL))
            {
                MarkShownByVisual(Ch, FindResource(Ch, Target->TargetRootRef), Window, 0);
            }
        }
    }
}

/* Whether a window shows another one that waits for its capture or lost its picture */
static BOOL
ShowsChangedWindow(ULONGLONG Window)
{
    for (ULONG i = 0; i < g_Tree.SurfaceCount; ++i)
        g_Tree.Surfaces[i].Shown = FALSE;
    MarkShownWindows(Window);
    for (ULONG i = 0; i < g_Tree.SurfaceCount; ++i)
        if (g_Tree.Surfaces[i].Shown && (g_Tree.Surfaces[i].Stale || g_Tree.Surfaces[i].Dropped))
            return TRUE;
    return FALSE;
}

/* Counts the other stale windows whose pictures are in that of a window, directly or through windows it shows */
static ULONG
CountStaleBehind(ULONGLONG Window)
{
    ULONG Total = 0;
    BOOL Again;

    for (ULONG i = 0; i < g_Tree.SurfaceCount; ++i)
        g_Tree.Surfaces[i].Shown = g_Tree.Surfaces[i].Walked = FALSE;
    MarkShownWindows(Window);
    do
    {
        Again = FALSE;
        for (ULONG i = 0; i < g_Tree.SurfaceCount; ++i)
        {
            DCompSurfaceEntry *S = &g_Tree.Surfaces[i];
            if (!S->Shown || !S->Stale || S->Walked || S->Window == Window)
                continue;
            /* Several surfaces can name one window */
            for (ULONG k = 0; k < g_Tree.SurfaceCount; ++k)
                g_Tree.Surfaces[k].Walked |= g_Tree.Surfaces[k].Window == S->Window;
            Again = TRUE;
            ++Total;
            MarkShownWindows(S->Window);
        }
    } while (Again);
    return Total;
}

extern "C" BOOL
DwmVisualTreeUpdateSources(const DWM_WIN *Windows, ULONG Count, BOOL TreeChanged)
{
    BOOL Changed = FALSE, Again;

    for (ULONG i = 0; i < g_Tree.SurfaceCount; ++i)
    {
        DCompSurfaceEntry *S = &g_Tree.Surfaces[i];
        const DWM_WIN *Window = NULL;

        S->Dropped = FALSE;
        S->Rounds = 0;
        if (S->Window == 0 || S->Destroyed)
            continue;
        for (ULONG w = 0; w < Count && Window == NULL; ++w)
            if (Windows[w].WindowHandle == S->Window)
                Window = &Windows[w];
        if (Window == NULL)
        {
            /* FIXME: a hidden window with both a bitmap and visuals loses its bitmap too */
            S->Stale = FALSE;
            if (S->HasRetained && (!S->Captured || S->HasTargets || !IsWindow((HWND)(ULONG_PTR)S->Window)))
            {
                S->HasRetained = FALSE;
                S->Captured = FALSE;
                S->Dropped = TRUE;
                Changed = TRUE;
            }
            continue;
        }

        LONG Bounds[6] = {Window->cx, Window->cy, Window->ClientX, Window->ClientY,
                          Window->ClientWidth, Window->ClientHeight};
        BOOL HasTargets = Window->DCompTargetFlags != 0;
        if (S->Stale || !S->Captured || S->HasTargets != HasTargets || (HasTargets && TreeChanged) ||
            S->WindowSurfaceId != Window->SurfaceId || S->WindowGeneration != Window->Generation ||
            S->WindowBaseId != Window->BaseUpdateId || S->WindowClientId != Window->DxUpdateId ||
            S->WindowLayersId != WindowLayersId(Window) ||
            memcmp(S->WindowBounds, Bounds, sizeof(Bounds)) != 0 ||
            (S->HasRetained && !DwmD3dVisualHasCapture(S->Desc.SurfaceToken)))
        {
            S->Stale = TRUE;
            Changed = TRUE;
        }
    }

    /* A window whose visuals show a changed window changes with it */
    do
    {
        Again = FALSE;
        for (ULONG i = 0; Changed && i < g_Tree.SurfaceCount; ++i)
        {
            DCompSurfaceEntry *S = &g_Tree.Surfaces[i];
            if (S->Window != 0 && !S->Destroyed && !S->Stale && S->Captured && S->HasTargets &&
                ShowsChangedWindow(S->Window))
            {
                S->Stale = Again = TRUE;
            }
        }
    } while (Again);
    return Changed;
}

static BOOL
WantsSource(const DWM_WIN *Window, ULONG *Rounds)
{
    /* The last child has the handle of its top-level window, which comes first */
    if (Window->LayerFlags & DWM_WINDOW_LAST_CHILD_LAYER)
        return FALSE;
    for (ULONG i = 0; i < g_Tree.SurfaceCount; ++i)
    {
        const DCompSurfaceEntry *S = &g_Tree.Surfaces[i];
        if (S->Window != 0 && S->Window == Window->WindowHandle && S->Stale && !S->Destroyed)
        {
            *Rounds = S->Rounds;
            return TRUE;
        }
    }
    return FALSE;
}

/* The next window to capture. A window has more stale windows behind it than those it shows, so it comes after them.
 * Windows that show each other have equally many and take turns. */
extern "C" BOOL
DwmVisualTreeNextSource(const DWM_WIN *Windows, ULONG Count, ULONG *Index)
{
    ULONG Fewest = 0, FewestRounds = 0, Rounds;
    BOOL Found = FALSE;

    for (ULONG i = 0; i < Count; ++i)
    {
        if (!WantsSource(&Windows[i], &Rounds))
            continue;
        ULONG Behind = CountStaleBehind(Windows[i].WindowHandle);
        if (!Found || Behind < Fewest || (Behind == Fewest && Rounds < FewestRounds))
        {
            *Index = i;
            Fewest = Behind;
            FewestRounds = Rounds;
            Found = TRUE;
        }
    }
    return Found;
}

extern "C" BOOL
DwmVisualTreeCaptureSource(const DWM_WIN *Window, const BYTE *Pixels)
{
    LONG Bounds[6] = {Window->cx, Window->cy, Window->ClientX, Window->ClientY,
                      Window->ClientWidth, Window->ClientHeight};
    BOOL Resized = FALSE;
    /* Windows that show each other need more captures to have the new picture of the others */
    ULONG Behind = min(CountStaleBehind(Window->WindowHandle), kMaxCaptureRounds);

    for (ULONG i = 0; i < g_Tree.SurfaceCount; ++i)
    {
        DCompSurfaceEntry *S = &g_Tree.Surfaces[i];
        if (S->Window == 0 || S->Window != Window->WindowHandle || !S->Stale || S->Destroyed)
            continue;

        BOOL Visible = Window->ClientWidth > 0 && Window->ClientHeight > 0;
        S->HasRetained = FALSE;
        SIZE Size = {};
        if (Visible && !DwmD3dVisualCaptureWindow(S->Desc.SurfaceToken, Window, Pixels, &Size))
            return FALSE;
        Resized = Resized || S->Desc.SourceWidth != (ULONG)Size.cx || S->Desc.SourceHeight != (ULONG)Size.cy;
        S->Desc.Width = S->Desc.SourceWidth = (ULONG)Size.cx;
        S->Desc.Height = S->Desc.SourceHeight = (ULONG)Size.cy;
        S->Desc.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
        S->Desc.Flags = DWM_DCOMP_SURFACE_PREMULTIPLIED;
        S->HasRetained = Visible;
        S->HasTargets = Window->DCompTargetFlags != 0;
        S->WindowSurfaceId = Window->SurfaceId;
        S->WindowGeneration = Window->Generation;
        S->WindowBaseId = Window->BaseUpdateId;
        S->WindowClientId = Window->DxUpdateId;
        S->WindowLayersId = WindowLayersId(Window);
        memcpy(S->WindowBounds, Bounds, sizeof(Bounds));
        S->Captured = TRUE;
        S->Stale = S->Rounds++ < Behind;
    }
    if (Resized)
        PublishInputRegions();
    return TRUE;
}

extern "C" void
DwmVisualTreeAcknowledge(ULONGLONG BatchSeq)
{
    if (BatchSeq != 0)
    {
        DWM_DCOMP_EXCHANGE Req = {};
        Req.StructSize = sizeof(Req);
        Req.Op = DWM_DCOMP_OP_COMPLETE_BATCHES;
        Req.BatchSeq = BatchSeq;
        NtUserCallOneParam((DWORD_PTR)&Req, DWM_ROUTINE_DCOMP);
    }

    ULONG i = 0;
    while (i < g_Tree.SurfaceCount)
    {
        DCompSurfaceEntry *S = &g_Tree.Surfaces[i];
        if (S->PendingReleaseUpdateId != 0)
        {
            DWM_DCOMP_EXCHANGE Req = {};
            Req.StructSize = sizeof(Req);
            Req.Op = DWM_DCOMP_OP_SURFACE_RELEASE;
            Req.SurfaceToken = S->Desc.SurfaceToken;
            Req.UpdateId = S->PendingReleaseUpdateId;
            NtUserCallOneParam((DWORD_PTR)&Req, DWM_ROUTINE_DCOMP);
            S->PendingReleaseUpdateId = 0;
        }
        if (S->Destroyed)
        {
            DwmD3dVisualDropSurface(S->Desc.SurfaceToken);
            if (i + 1 < g_Tree.SurfaceCount)
                g_Tree.Surfaces[i] = g_Tree.Surfaces[g_Tree.SurfaceCount - 1];
            --g_Tree.SurfaceCount;
            continue;
        }
        ++i;
    }
}

extern "C" void
DwmVisualTreeShutdown(void)
{
    for (ULONG i = 0; i < g_Tree.SurfaceCount; ++i)
        DwmD3dVisualDropSurface(g_Tree.Surfaces[i].Desc.SurfaceToken);
    for (ULONG c = 0; c < g_Tree.ChannelCount; ++c)
    {
        DCompChannel *Ch = &g_Tree.Channels[c];
        for (ULONG r = 0; r < Ch->Count; ++r)
            FreeResource(&Ch->Resources[r]);
        free(Ch->Resources);
    }
    free(g_Tree.Channels);
    free(g_Tree.Surfaces);
    free(g_Tree.PullBuffer);
    free(g_Tree.InputRegions);
    free(g_Tree.NextRegions);
    ZeroMemory(&g_Tree, sizeof(g_Tree));
}

static BOOL
TargetMatchesTopWindow(
    ULONGLONG TargetWindow,
    ULONGLONG TopWindowHandle,
    BOOL *IsChildOut)
{
    HWND Child;
    HWND Top;

    if (TargetWindow == 0 || TopWindowHandle == 0)
        return FALSE;
    if (TargetWindow == TopWindowHandle)
    {
        if (IsChildOut != NULL)
            *IsChildOut = FALSE;
        return TRUE;
    }

    Child = (HWND)(ULONG_PTR)TargetWindow;
    Top = (HWND)(ULONG_PTR)TopWindowHandle;
    if (!IsWindow(Child) || GetAncestor(Child, GA_ROOT) != Top)
        return FALSE;

    if (IsChildOut != NULL)
        *IsChildOut = TRUE;
    return TRUE;
}

extern "C" BOOL
DwmVisualTreeHasTarget(ULONGLONG WindowHandle, BOOL Topmost)
{
    ULONG Want = Topmost ? 1u : 0u;
    if (WindowHandle == 0)
        return FALSE;
    for (ULONG c = 0; c < g_Tree.ChannelCount; ++c)
    {
        const DCompChannel *Ch = &g_Tree.Channels[c];
        for (ULONG r = 0; r < Ch->Count; ++r)
        {
            const DCompResource *Res = &Ch->Resources[r];
            BOOL IsChild = FALSE;
            if (Res->Type == DCOMP_RESOURCE_HWND_TARGET && !Res->TargetDetached &&
                Res->TargetTopmost == Want && Res->TargetRootRef != 0 &&
                TargetMatchesTopWindow(Res->TargetWindow, WindowHandle, &IsChild))
            {
                if (IsChild && !IsWindowVisible((HWND)(ULONG_PTR)Res->TargetWindow))
                    continue;
                return TRUE;
            }
        }
    }
    return FALSE;
}

extern "C" BOOL
DwmVisualTreeHasWindow(ULONGLONG WindowHandle)
{
    return DwmVisualTreeHasTarget(WindowHandle, FALSE) ||
           DwmVisualTreeHasTarget(WindowHandle, TRUE);
}

struct WindowTarget
{
    DCompChannel *Channel;
    const DCompResource *Target;
    HWND Child;
    ULONG Rank;
};

struct WindowTargetList
{
    WindowTarget *Items;
    ULONG Count;
    ULONG Visited;
};

static BOOL CALLBACK
RankTargetWindow(HWND Window, LPARAM Param)
{
    WindowTargetList *List = (WindowTargetList *)Param;

    ++List->Visited;
    for (ULONG i = 0; i < List->Count; ++i)
    {
        if (List->Items[i].Child == Window)
            List->Items[i].Rank = List->Visited;
    }
    return TRUE;
}

/* Windows are ranked from the top down, a parent before its children */
static BOOL
IsTargetBelow(const WindowTarget *Item, const WindowTarget *Other)
{
    if (Item->Child == Other->Child || Item->Child == NULL || Other->Child == NULL)
        return Item->Child == NULL && Other->Child != NULL;
    if (Item->Rank < Other->Rank)
        return IsChild(Item->Child, Other->Child);
    return !IsChild(Other->Child, Item->Child);
}

static ULONG
CollectWindowTargets(ULONGLONG WindowHandle, ULONG Topmost, WindowTarget *Items, ULONG Capacity)
{
    ULONG Count = 0;

    for (ULONG c = 0; c < g_Tree.ChannelCount; ++c)
    {
        DCompChannel *Ch = &g_Tree.Channels[c];
        for (ULONG r = 0; r < Ch->Count; ++r)
        {
            const DCompResource *Target = &Ch->Resources[r];
            BOOL IsChildWindow = FALSE;

            if (Target->Type != DCOMP_RESOURCE_HWND_TARGET || Target->TargetDetached ||
                Target->TargetTopmost != Topmost || Target->TargetRootRef == 0 ||
                !TargetMatchesTopWindow(Target->TargetWindow, WindowHandle, &IsChildWindow))
            {
                continue;
            }
            if (Count < Capacity)
            {
                Items[Count].Channel = Ch;
                Items[Count].Target = Target;
                Items[Count].Child = IsChildWindow ? (HWND)(ULONG_PTR)Target->TargetWindow : NULL;
                Items[Count].Rank = ~0u;
            }
            ++Count;
        }
    }
    return Count;
}

/* Orders the targets of a window and its children from the bottom to the top */
static void
SortWindowTargets(HWND Top, WindowTarget *Items, ULONG Count)
{
    WindowTargetList List = {Items, Count, 0};

    if (Count < 2)
        return;
    EnumChildWindows(Top, RankTargetWindow, (LPARAM)&List);
    for (ULONG i = 1; i < Count; ++i)
    {
        const WindowTarget Item = Items[i];
        ULONG Place = i;

        for (; Place > 0 && IsTargetBelow(&Item, &Items[Place - 1]); --Place)
            Items[Place] = Items[Place - 1];
        Items[Place] = Item;
    }
}

extern "C" BOOL
DwmVisualTreeRenderWindow(ULONGLONG WindowHandle, BOOL Topmost,
                          LONG ClientScreenX, LONG ClientScreenY,
                          const RECT *ClientScreenClip, FLOAT WindowAlpha)
{
    HWND Top = (HWND)(ULONG_PTR)WindowHandle;
    WindowTarget Few[16], *Items = Few;
    ULONG Count;
    BOOL Ok = TRUE;

    if (WindowHandle == 0 || ClientScreenClip == NULL || WindowAlpha <= 0.0f)
        return TRUE;

    Count = CollectWindowTargets(WindowHandle, Topmost ? 1u : 0u, Few, ARRAYSIZE(Few));
    if (Count > ARRAYSIZE(Few))
    {
        const ULONG Capacity = Count;

        Items = (WindowTarget *)malloc(Capacity * sizeof(*Items));
        if (Items == NULL)
            return FALSE;
        Count = min(CollectWindowTargets(WindowHandle, Topmost ? 1u : 0u, Items, Capacity), Capacity);
    }
    SortWindowTargets(Top, Items, Count);

    for (ULONG i = 0; i < Count && Ok; ++i)
    {
        const HWND Child = Items[i].Child;
        LONG OriginX = ClientScreenX;
        LONG OriginY = ClientScreenY;
        RECT EffectiveClip = *ClientScreenClip;
        const DCompResource *Root;
        Matrix4x4 RootWorld;

        if (Child != NULL)
        {
            RECT ChildRect;
            RECT ChildScreenClip;

            if (!IsWindowVisible(Child) || !GetClientRect(Child, &ChildRect))
                continue;
            MapWindowPoints(Child, Top, (LPPOINT)&ChildRect, 2);
            OriginX = ClientScreenX + ChildRect.left;
            OriginY = ClientScreenY + ChildRect.top;
            ChildScreenClip.left = OriginX;
            ChildScreenClip.top = OriginY;
            ChildScreenClip.right = ClientScreenX + ChildRect.right;
            ChildScreenClip.bottom = ClientScreenY + ChildRect.bottom;
            if (!IntersectRect(&EffectiveClip, ClientScreenClip, &ChildScreenClip))
                continue;
        }

        Root = FindResource(Items[i].Channel, Items[i].Target->TargetRootRef);
        RootWorld = MatTranslate((FLOAT)OriginX, (FLOAT)OriginY, 0.0f);
        Ok = RenderNode(Items[i].Channel, Root, RootWorld, EffectiveClip, NULL, WindowAlpha, 0);
    }
    if (Items != Few)
        free(Items);
    return Ok;
}
