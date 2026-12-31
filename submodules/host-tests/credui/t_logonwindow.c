/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The parts of the logon window never overlap or leave it, at any scale and in both reading directions
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windef.h>
#include <winbase.h>
#include "dll/win32/credui/logonlayout.h"
#include <hostcheck.h>

static BOOL Inside(const RECT *Part, const RECT *Whole)
{
    return Part->left >= Whole->left && Part->top >= Whole->top && Part->right <= Whole->right &&
           Part->bottom <= Whole->bottom;
}

static BOOL Apart(const RECT *One, const RECT *Other)
{
    return One->right <= Other->left || Other->right <= One->left || One->bottom <= Other->top || Other->bottom <= One->top;
}

static BOOL Empty(const RECT *Part)
{
    return Part->left >= Part->right || Part->top >= Part->bottom;
}

static VOID CheckLayout(const LOGON_METRICS *Metrics)
{
    LOGON_LAYOUT Layout;
    RECT Client = { 0, 0, 0, 0 }, Field;
    ULONG One, Other;

    memset(&Layout, 0xCC, sizeof(Layout));
    LogonComputeLayout(Metrics, &Layout);
    Client.right = Layout.Client.cx;
    Client.bottom = Layout.Client.cy;
    {
        const struct { const char *Name; const RECT *Rect; BOOL Wanted; } Parts[] =
        {
            { "shield", &Layout.Shield, Metrics->Caption },
            { "title", &Layout.Title, Metrics->Caption },
            { "close", &Layout.Close, Metrics->Caption },
            { "heading", &Layout.Heading, Metrics->Heading != 0 },
            { "message", &Layout.Message, Metrics->Message != 0 },
            { "user box", &Layout.UserBox, TRUE },
            { "password box", &Layout.PasswordBox, TRUE },
            { "status", &Layout.Status, Metrics->Status != 0 },
            { "save", &Layout.Save, Metrics->Save },
            { "ok", &Layout.Ok, TRUE },
            { "cancel", &Layout.Cancel, TRUE },
        };

        for (One = 0; One < ARRAYSIZE(Parts); One++)
        {
            HOST_CHECK_MSG(Empty(Parts[One].Rect) == !Parts[One].Wanted, "%s at %u dpi", Parts[One].Name,
                           (unsigned)Metrics->Dpi);
            if (!Parts[One].Wanted)
                continue;
            HOST_CHECK_MSG(Inside(Parts[One].Rect, &Client), "%s leaves the window at %u dpi", Parts[One].Name,
                           (unsigned)Metrics->Dpi);
            for (Other = One + 1; Other < ARRAYSIZE(Parts); Other++)
                if (Parts[Other].Wanted)
                    HOST_CHECK_MSG(Apart(Parts[One].Rect, Parts[Other].Rect), "%s and %s overlap at %u dpi",
                                   Parts[One].Name, Parts[Other].Name, (unsigned)Metrics->Dpi);
        }
    }
    HOST_CHECK(Inside(&Layout.User, &Layout.UserBox) && !Empty(&Layout.User));
    HOST_CHECK(Inside(&Layout.Password, &Layout.PasswordBox) && !Empty(&Layout.Password));
    HOST_CHECK(Inside(&Layout.Reveal, &Layout.PasswordBox) && !Empty(&Layout.Reveal));
    HOST_CHECK(Apart(&Layout.Password, &Layout.Reveal));
    Field = Layout.PasswordBox;
    Field.left += LogonScale(Metrics, 2);
    Field.top += LogonScale(Metrics, 2);
    Field.right -= LogonScale(Metrics, 2);
    Field.bottom -= LogonScale(Metrics, 2);
    HOST_CHECK_MSG(Inside(&Layout.Reveal, &Field), "the eye covers the edge of the password field at %u dpi",
                   (unsigned)Metrics->Dpi);
    HOST_CHECK(Inside(&Layout.Ok, &Layout.Footer) && Inside(&Layout.Cancel, &Layout.Footer));
    HOST_CHECK(Layout.Footer.left == 0 && Layout.Footer.right == Layout.Client.cx &&
               Layout.Footer.bottom == Layout.Client.cy);
    HOST_CHECK(Layout.Heading.bottom - Layout.Heading.top == Metrics->Heading &&
               Layout.Heading.right - Layout.Heading.left == LogonTextWidth(Metrics));
}

static VOID CheckMirror(const LOGON_METRICS *Metrics)
{
    LOGON_METRICS Mirrored = *Metrics;
    LOGON_LAYOUT Left, Right;
    const RECT *One = &Left.Shield, *Other = &Right.Shield;
    ULONG Index;

    LogonComputeLayout(Metrics, &Left);
    Mirrored.RightToLeft = TRUE;
    LogonComputeLayout(&Mirrored, &Right);
    HOST_CHECK(Left.Client.cx == Right.Client.cx && Left.Client.cy == Right.Client.cy);
    for (Index = 0; Index < (sizeof(LOGON_LAYOUT) - FIELD_OFFSET(LOGON_LAYOUT, Shield)) / sizeof(RECT); Index++)
    {
        if (Empty(&One[Index]))
            continue;
        HOST_CHECK_MSG(Other[Index].left == Left.Client.cx - One[Index].right &&
                       Other[Index].right == Left.Client.cx - One[Index].left && Other[Index].top == One[Index].top &&
                       Other[Index].bottom == One[Index].bottom, "part %u is not mirrored", (unsigned)Index);
    }
}

int main(void)
{
    static const UINT Scales[] = { 96, 120, 144, 168, 192, 240, 288, 384 };
    LOGON_METRICS Metrics;
    ULONG Scale, Mask;

    for (Scale = 0; Scale < ARRAYSIZE(Scales); Scale++)
        for (Mask = 0; Mask < 64; Mask++)
        {
            Metrics.Dpi = Scales[Scale];
            Metrics.RightToLeft = (Mask & 1) != 0;
            Metrics.Caption = (Mask & 2) != 0;
            Metrics.Save = (Mask & 4) != 0;
            Metrics.Heading = LogonScale(&Metrics, Mask & 32 ? 54 : 27);
            Metrics.Message = Mask & 8 ? LogonScale(&Metrics, 38) : 0;
            Metrics.Status = Mask & 16 ? LogonScale(&Metrics, 57) : 0;
            CheckLayout(&Metrics);
            if (!Metrics.RightToLeft)
                CheckMirror(&Metrics);
        }
    return HOST_CHECK_DONE();
}
