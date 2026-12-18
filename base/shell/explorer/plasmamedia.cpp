/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Media Player page of the Plasma system tray pop-up
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include "plasmapopup.h"
#include <libernt/mediasession.h>

enum
{
    PM_SHUFFLE,
    PM_PREVIOUS,
    PM_PLAY,
    PM_NEXT,
    PM_REPEAT,
    PM_BUTTONS
};

enum
{
    PM_SHUFFLE_OFF = 1,
    PM_SHUFFLE_ON = 2,
    PM_REPEAT_NONE = 1,
    PM_REPEAT_TRACK = 2,
    PM_REPEAT_LIST = 3
};

enum
{
    PM_TIMER_REFRESH = 0x4D50,
    PM_TIMER_PROGRESS = 0x4D51,
    PM_REFRESH_MS = 300,
    PM_PROGRESS_MS = 1000
};

static VOID
PmFormatDuration(ULONG Ms, ULONG LengthMs, PWSTR Text, SIZE_T Count)
{
    ULONG Seconds = (Ms + 500) / 1000;

    if ((LengthMs + 500) / 1000 >= 3600)
        StringCchPrintfW(Text, Count, L"%lu:%02lu:%02lu", Seconds / 3600, Seconds / 60 % 60, Seconds % 60);
    else
        StringCchPrintfW(Text, Count, L"%lu:%02lu", Seconds / 60, Seconds % 60);
}

class CPlasmaMedia : public CPlasmaApplet
{
public:
    TFYMEDIA m_Media;
    RECT m_rcArt;
    RECT m_rcDetails;
    RECT m_rcButtons[PM_BUTTONS];
    RECT m_rcElapsed;
    RECT m_rcBar;
    RECT m_rcRemaining;
    HFONT m_hArtist;
    INT m_ArtistH;
    INT m_Hot;
    INT m_Press;

    CPlasmaMedia() : m_hArtist(NULL), m_ArtistH(0), m_Hot(-1), m_Press(-1)
    {
        ZeroMemory(&m_Media, sizeof(m_Media));
        SetRectEmpty(&m_rcArt);
        SetRectEmpty(&m_rcDetails);
        ZeroMemory(m_rcButtons, sizeof(m_rcButtons));
        SetRectEmpty(&m_rcElapsed);
        SetRectEmpty(&m_rcBar);
        SetRectEmpty(&m_rcRemaining);
    }

    ~CPlasmaMedia()
    {
        TfyMediaFree(&m_Media);
        if (m_hArtist)
            DeleteObject(m_hArtist);
    }

    UINT TitleId() override
    {
        return IDS_KO_MEDIA;
    }

    PCWSTR ConfigureCommand() override
    {
        return NULL;
    }

    UINT ConfigureTooltip() override
    {
        return 0;
    }

    BOOL HasTitle() const
    {
        return m_Media.hwndSession && !m_Media.bNoTitle;
    }

    BOOL Enabled(INT Button) const
    {
        if (!m_Media.hwndSession)
            return FALSE;
        if (Button == PM_SHUFFLE)
            return m_Media.Shuffle == PM_SHUFFLE_OFF || m_Media.Shuffle == PM_SHUFFLE_ON;
        if (Button == PM_REPEAT)
            return m_Media.Repeat >= PM_REPEAT_NONE && m_Media.Repeat <= PM_REPEAT_LIST;
        if (Button == PM_PREVIOUS)
            return (m_Media.Controls & MEDIA_SESSION_CONTROL_PREVIOUS) != 0;
        if (Button == PM_NEXT)
            return (m_Media.Controls & MEDIA_SESSION_CONTROL_NEXT) != 0;
        return (m_Media.Controls & (m_Media.bPlaying ? MEDIA_SESSION_CONTROL_PAUSE : MEDIA_SESSION_CONTROL_PLAY)) != 0;
    }

    BOOL Checked(INT Button) const
    {
        if (Button == PM_SHUFFLE)
            return m_Media.Shuffle == PM_SHUFFLE_ON;
        if (Button == PM_REPEAT)
            return m_Media.Repeat == PM_REPEAT_TRACK || m_Media.Repeat == PM_REPEAT_LIST;
        return FALSE;
    }

    BOOL HasTimeline() const
    {
        return HasTitle() && m_Media.LengthMs > 0;
    }

    ULONG Position() const
    {
        ULONG Position = m_Media.PositionMs;

        if (m_Media.Status == 4)
            Position += GetTickCount() - m_Media.PositionTick;
        return min(Position, m_Media.LengthMs);
    }

    VOID Load()
    {
        TfyMediaQuery(&m_Media);
        if (m_Host)
        {
            if (HasTimeline() && m_Media.Status == 4)
                ::SetTimer(m_Host->AppletWindow(), PM_TIMER_PROGRESS, PM_PROGRESS_MS, NULL);
            else
                ::KillTimer(m_Host->AppletWindow(), PM_TIMER_PROGRESS);
        }
    }

    VOID Open() override
    {
        LOGFONTW Font;

        m_Hot = m_Press = -1;
        if (!m_hArtist && m_P->MessageFont(&Font))
        {
            Font.lfHeight = MulDiv(Font.lfHeight, 120, 100);
            m_hArtist = CreateFontIndirectW(&Font);
            m_ArtistH = m_hArtist ? m_P->LineHeight(m_hArtist) : 0;
        }
        Load();
    }

    VOID Close() override
    {
        ::KillTimer(m_Host->AppletWindow(), PM_TIMER_REFRESH);
        ::KillTimer(m_Host->AppletWindow(), PM_TIMER_PROGRESS);
    }

    VOID Refresh() override
    {
        if (m_Press < 0)
            Load();
    }

    INT FooterHeight(HDC hdc) override
    {
        return Sc(4) + Sc(26) + Sc(5) + Sc(40) + Sc(4);
    }

    VOID Layout(HDC hdc, const RECT &rcHeader, const RECT &rcView, const RECT &rcFooter) override
    {
        INT RowLeft = rcView.left + Sc(18), RowRight = rcView.right - Sc(18), Center = (RowLeft + RowRight) / 2;
        INT X = rcHeader.left + (rcHeader.right - rcHeader.left - Sc(244)) / 2, Y = rcFooter.top + Sc(4) + Sc(26) + Sc(5);
        static const INT Gaps[PM_BUTTONS] = { 0, 18, 4, 4, 18 };

        if (HasTitle())
        {
            SetRect(&m_rcArt, RowLeft, rcView.top, Center - Sc(9), rcView.bottom);
            SetRect(&m_rcDetails, Center + Sc(9), rcView.top, RowRight, rcView.bottom);
        }
        else
        {
            SetRect(&m_rcArt, RowLeft, rcView.top, RowRight - Sc(9), rcView.bottom);
            SetRectEmpty(&m_rcDetails);
        }
        for (INT i = 0; i < PM_BUTTONS; i++)
        {
            X += i ? Sc(Gaps[i]) : 0;
            SetRect(&m_rcButtons[i], X, Y, X + Sc(40), Y + Sc(40));
            X += Sc(40);
        }
        SetRectEmpty(&m_rcElapsed);
        SetRectEmpty(&m_rcBar);
        SetRectEmpty(&m_rcRemaining);
        if (HasTimeline())
        {
            INT Content = rcHeader.right - rcHeader.left, Spacer = Sc(35), Row, Left, Top = rcFooter.top + Sc(4);
            WCHAR szText[32] = L"-";
            INT Label;

            PmFormatDuration(m_Media.LengthMs, m_Media.LengthMs, szText + 1, _countof(szText) - 1);
            Label = m_P->TextWidth(hdc, m_F->Small, szText);
            Row = min(Sc(18) * 45, (Content * 7 + 5) / 10) + 2 * Spacer;
            Left = rcHeader.left + (Content - Row) / 2 + Spacer + Sc(4);
            SetRect(&m_rcElapsed, Left, Top, Left + Label, Top + Sc(26));
            Left = m_rcElapsed.right + Sc(4);
            SetRect(&m_rcBar, Left, Top, Left + Row - 2 * Spacer - 2 * Label - 4 * Sc(4), Top + Sc(26));
            Left = m_rcBar.right + Sc(4);
            SetRect(&m_rcRemaining, Left, Top, Left + Label, Top + Sc(26));
        }
    }

    VOID PaintDetails(HDC hdc, COLORREF Ink)
    {
        INT Width = m_rcDetails.right - m_rcDetails.left, TitleH, ArtistH = 0, Gaps = 2, Top;
        RECT rc;

        TitleH = m_P->WrappedHeight(hdc, m_F->Heading1, m_Media.szTitle, Width, 3, m_F->Heading1H);
        if (m_Media.szArtist[0] && m_hArtist)
        {
            ArtistH = m_ArtistH;
            Gaps++;
        }
        Top = m_rcDetails.top + (m_rcDetails.bottom - m_rcDetails.top - TitleH - ArtistH - Sc(5) * Gaps) / 2 + Sc(5);
        SetRect(&rc, m_rcDetails.left, Top, m_rcDetails.right, Top + TitleH);
        m_P->DrawText2(hdc, m_Media.szTitle, rc, Ink, m_F->Heading1, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS);
        if (ArtistH)
        {
            SetRect(&rc, m_rcDetails.left, rc.bottom + Sc(5), m_rcDetails.right, rc.bottom + Sc(5) + ArtistH);
            m_P->DrawText2(hdc, m_Media.szArtist, rc, Ink, m_hArtist, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    VOID Paint(HDC hdc) override
    {
        static const PCWSTR Icons[PM_BUTTONS] = { L"arrow_shuffle", L"previous", NULL, L"next", L"arrow_repeat_all" };
        COLORREF Ink = m_P->Color(LntColorSetWindow, LntForegroundNormal);
        COLORREF Back = m_P->Color(LntColorSetWindow, LntBackgroundNormal);
        WCHAR szText[96];

        if (HasTitle())
        {
            INT Size = min(m_rcArt.right - m_rcArt.left, m_rcArt.bottom - m_rcArt.top);
            RECT rcIcon = { m_rcArt.left, (m_rcArt.top + m_rcArt.bottom - Size) / 2, m_rcArt.left + Size,
                            (m_rcArt.top + m_rcArt.bottom - Size) / 2 + Size };

            /* TODO: album art and its blurred background once media sessions carry a thumbnail */
            m_P->DrawIcon(hdc, L"album", rcIcon, Ink);
            PaintDetails(hdc, Ink);
        }
        else
        {
            BOOL bActive = m_Media.Status == 4 || m_Media.Status == 5;

            LoadStringW(hExplorerInstance, bActive ? IDS_PM_NOTITLE : IDS_PM_NOMEDIA, szText, _countof(szText));
            m_P->DrawPlaceholder(hdc, m_rcArt, m_rcArt.right - m_rcArt.left, L"album", szText, NULL, NULL, NULL, FALSE,
                                 m_F->Heading1Demi, m_F->Heading1H, m_F->Normal, m_F->NormalH, NULL);
        }
        if (HasTimeline())
        {
            ULONG Elapsed = Position();
            COLORREF Faded = m_P->Mix(Ink, Back, 230);

            PmFormatDuration(Elapsed, m_Media.LengthMs, szText, _countof(szText));
            m_P->DrawText2(hdc, szText, m_rcElapsed, Faded, m_F->Small, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
            /* TODO: a seek slider once the shell raises PlaybackPositionChangeRequested */
            m_P->DrawProgress(hdc, m_rcBar, (INT)(Elapsed / 100), (INT)(m_Media.LengthMs / 100));
            szText[0] = L'-';
            PmFormatDuration(m_Media.LengthMs - Elapsed, m_Media.LengthMs, szText + 1, _countof(szText) - 1);
            m_P->DrawText2(hdc, szText, m_rcRemaining, Faded, m_F->Small, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        for (INT i = 0; i < PM_BUTTONS; i++)
        {
            PCWSTR Icon = i == PM_PLAY ? (m_Media.bPlaying ? L"pause" : L"play") : Icons[i];

            if (i == PM_REPEAT && m_Media.Repeat == PM_REPEAT_TRACK)
                Icon = L"arrow_repeat_1";
            if (Enabled(i))
            {
                m_P->DrawToolIcon(hdc, m_rcButtons[i], Icon, m_Hot == i, m_Press == i && m_Hot == i, Checked(i), Sc(32));
            }
            else
            {
                RECT rcIcon = { (m_rcButtons[i].left + m_rcButtons[i].right - Sc(32)) / 2,
                                (m_rcButtons[i].top + m_rcButtons[i].bottom - Sc(32)) / 2,
                                (m_rcButtons[i].left + m_rcButtons[i].right + Sc(32)) / 2,
                                (m_rcButtons[i].top + m_rcButtons[i].bottom + Sc(32)) / 2 };

                m_P->DrawIcon(hdc, Icon, rcIcon, m_P->Mix(Ink, Back, 128));
            }
        }
    }

    INT HitTest(POINT pt) const
    {
        for (INT i = 0; i < PM_BUTTONS; i++)
        {
            if (Enabled(i) && PtInRect(&m_rcButtons[i], pt))
                return i;
        }
        return -1;
    }

    VOID Send(UINT Command)
    {
        HWND hwnd = m_Host->AppletWindow();

        if (!m_Media.hwndSession || !::IsWindow(m_Media.hwndSession))
            return;
        ::PostMessageW(m_Media.hwndSession, WM_APPCOMMAND, (WPARAM)hwnd, MAKELPARAM(0, FAPPCOMMAND_MOUSE | Command));
        ::SetTimer(hwnd, PM_TIMER_REFRESH, PM_REFRESH_MS, NULL);
    }

    VOID Request(MEDIA_SESSION_REQUEST Kind, LPARAM Value)
    {
        HWND hwnd = m_Host->AppletWindow();
        UINT Message = RegisterWindowMessageW(MEDIA_SESSION_REQUEST_MESSAGE);

        if (!Message || !m_Media.hwndSession || !::IsWindow(m_Media.hwndSession))
            return;
        ::PostMessageW(m_Media.hwndSession, Message, Kind, Value);
        ::SetTimer(hwnd, PM_TIMER_REFRESH, PM_REFRESH_MS, NULL);
    }

    VOID Trigger(INT Button)
    {
        switch (Button)
        {
            case PM_SHUFFLE:
                Request(MEDIA_SESSION_REQUEST_SHUFFLE, m_Media.Shuffle != PM_SHUFFLE_ON);
                break;
            case PM_REPEAT:
                if (m_Media.Repeat == PM_REPEAT_LIST)
                    Request(MEDIA_SESSION_REQUEST_REPEAT, PM_REPEAT_TRACK - 1);
                else if (m_Media.Repeat == PM_REPEAT_TRACK)
                    Request(MEDIA_SESSION_REQUEST_REPEAT, PM_REPEAT_NONE - 1);
                else
                    Request(MEDIA_SESSION_REQUEST_REPEAT, PM_REPEAT_LIST - 1);
                break;
            case PM_PREVIOUS:
                Send(APPCOMMAND_MEDIA_PREVIOUSTRACK);
                break;
            case PM_PLAY:
                Send(APPCOMMAND_MEDIA_PLAY_PAUSE);
                break;
            case PM_NEXT:
                Send(APPCOMMAND_MEDIA_NEXTTRACK);
                break;
        }
    }

    VOID MouseMove(POINT pt, BOOL bPressed) override
    {
        INT Hot = HitTest(pt);

        if (Hot != m_Hot)
        {
            m_Hot = Hot;
            m_Host->AppletChanged(FALSE);
        }
    }

    VOID MouseLeave() override
    {
        m_Hot = -1;
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonDown(POINT pt) override
    {
        m_Press = m_Hot = HitTest(pt);
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonUp(POINT pt) override
    {
        INT Pressed = m_Press;

        m_Press = -1;
        if (Pressed >= 0 && HitTest(pt) == Pressed)
            Trigger(Pressed);
        m_Host->AppletChanged(FALSE);
    }

    BOOL KeyDown(WPARAM Key) override
    {
        /* FIXME: Plasma acts on these keys when they are released */
        switch (Key)
        {
            case VK_SPACE:
            case 'K':
                if (Enabled(PM_PLAY))
                    Send(APPCOMMAND_MEDIA_PLAY_PAUSE);
                return TRUE;
            case 'P':
                if (Enabled(PM_PREVIOUS))
                    Send(APPCOMMAND_MEDIA_PREVIOUSTRACK);
                return TRUE;
            case 'N':
                if (Enabled(PM_NEXT))
                    Send(APPCOMMAND_MEDIA_NEXTTRACK);
                return TRUE;
            case 'S':
                if (m_Media.Controls & MEDIA_SESSION_CONTROL_STOP)
                    Send(APPCOMMAND_MEDIA_STOP);
                return TRUE;
        }
        return FALSE;
    }

    VOID Timer(UINT_PTR Id) override
    {
        if (Id == PM_TIMER_PROGRESS)
        {
            m_Host->AppletChanged(FALSE);
            return;
        }
        if (Id != PM_TIMER_REFRESH)
            return;
        ::KillTimer(m_Host->AppletWindow(), PM_TIMER_REFRESH);
        Load();
        m_Host->AppletChanged(TRUE);
    }
};

BOOL PlasmaMedia_Present(VOID)
{
    return TrayMedia_FindSession(NULL) != NULL;
}

CPlasmaApplet *PlasmaMedia_Create(VOID)
{
    return new CPlasmaMedia();
}
