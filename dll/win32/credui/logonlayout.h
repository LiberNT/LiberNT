/*
 * PROJECT:     LiberNT Credentials UI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where the parts of the logon window go, at any scale and in both reading directions
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define LOGON_WIDTH    456
#define LOGON_MARGIN   24
#define LOGON_CAPTION  40

typedef struct _LOGON_METRICS
{
    UINT Dpi;
    BOOL RightToLeft;
    BOOL Caption;
    BOOL Save;
    int Heading;
    int Message;
    int Status;
} LOGON_METRICS, *PLOGON_METRICS;

typedef struct _LOGON_LAYOUT
{
    SIZE Client;
    RECT Shield;
    RECT Title;
    RECT Close;
    RECT Heading;
    RECT Message;
    RECT UserBox;
    RECT User;
    RECT PasswordBox;
    RECT Password;
    RECT Reveal;
    RECT Save;
    RECT Status;
    RECT Footer;
    RECT Ok;
    RECT Cancel;
} LOGON_LAYOUT, *PLOGON_LAYOUT;

static __inline int LogonScale(const LOGON_METRICS *Metrics, int Value)
{
    return (Value * (int)Metrics->Dpi + 48) / 96;
}

static __inline int LogonTextWidth(const LOGON_METRICS *Metrics)
{
    return LogonScale(Metrics, LOGON_WIDTH) - 2 * LogonScale(Metrics, LOGON_MARGIN);
}

static __inline RECT LogonRect(const LOGON_METRICS *Metrics, int Left, int Top, int Width, int Height)
{
    int Client = LogonScale(Metrics, LOGON_WIDTH);
    RECT Rect;

    Rect.left = Metrics->RightToLeft ? Client - Left - Width : Left;
    Rect.top = Top;
    Rect.right = Rect.left + Width;
    Rect.bottom = Top + Height;
    return Rect;
}

static __inline void LogonComputeLayout(const LOGON_METRICS *Metrics, PLOGON_LAYOUT Layout)
{
    static const RECT None = { 0, 0, 0, 0 };
    int Margin = LogonScale(Metrics, LOGON_MARGIN), Text = LogonTextWidth(Metrics), Field = LogonScale(Metrics, 32);
    int Inset = LogonScale(Metrics, 12), Line = LogonScale(Metrics, 20), Gap = LogonScale(Metrics, 8);
    int Button = (Text - Gap) / 2, Top = Margin;

    Layout->Client.cx = LogonScale(Metrics, LOGON_WIDTH);
    Layout->Shield = Layout->Title = Layout->Close = Layout->Save = Layout->Status = Layout->Message = None;
    if (Metrics->Caption)
    {
        int Caption = LogonScale(Metrics, LOGON_CAPTION), Icon = LogonScale(Metrics, 16), Close = LogonScale(Metrics, 46);
        int Title = LogonScale(Metrics, 40);

        Layout->Shield = LogonRect(Metrics, LogonScale(Metrics, 16), (Caption - Icon) / 2, Icon, Icon);
        Layout->Close = LogonRect(Metrics, Layout->Client.cx - Close, 0, Close, Field);
        Layout->Title = LogonRect(Metrics, Title, 0, Layout->Client.cx - Close - Gap - Title, Caption);
        Top = Caption + Gap;
    }
    Layout->Heading = LogonRect(Metrics, Margin, Top, Text, Metrics->Heading);
    Top += Metrics->Heading;
    if (Metrics->Message != 0)
    {
        Top += Gap;
        Layout->Message = LogonRect(Metrics, Margin, Top, Text, Metrics->Message);
        Top += Metrics->Message;
    }
    Top += 2 * Gap;
    Layout->UserBox = LogonRect(Metrics, Margin, Top, Text, Field);
    Layout->User = LogonRect(Metrics, Margin + Inset, Top + (Field - Line) / 2, Text - 2 * Inset, Line);
    Top += Field + Inset;
    Layout->PasswordBox = LogonRect(Metrics, Margin, Top, Text, Field);
    Layout->Password = LogonRect(Metrics, Margin + Inset, Top + (Field - Line) / 2, Text - 2 * Inset - Field, Line);
    Layout->Reveal = LogonRect(Metrics, Margin + Text - Field, Top + Gap / 2, Field - Gap / 2, Field - Gap);
    Top += Field;
    if (Metrics->Status != 0)
    {
        Top += Gap;
        Layout->Status = LogonRect(Metrics, Margin, Top, Text, Metrics->Status);
        Top += Metrics->Status;
    }
    if (Metrics->Save)
    {
        Top += Inset;
        Layout->Save = LogonRect(Metrics, Margin, Top, Text, Margin);
        Top += Margin;
    }
    Top += Margin;
    Layout->Footer = LogonRect(Metrics, 0, Top, Layout->Client.cx, Field + 2 * Margin);
    Layout->Ok = LogonRect(Metrics, Margin, Top + Margin, Button, Field);
    Layout->Cancel = LogonRect(Metrics, Margin + Text - Button, Top + Margin, Button, Field);
    Layout->Client.cy = Layout->Footer.bottom;
}
