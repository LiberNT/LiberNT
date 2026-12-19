/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Audio Volume page of the Plasma system tray pop-up
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include "plasmapopup.h"

static const PROPERTYKEY PA_PKEY_Device_DeviceDesc =
    { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
static const PROPERTYKEY PA_PKEY_Device_FriendlyName =
    { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };

enum PAHIT
{
    PAH_NONE,
    PAH_TAB,
    PAH_RADIO,
    PAH_CONTEXT,
    PAH_MUTE,
    PAH_SLIDER,
    PAH_SCROLLBAR
};

enum
{
    PAC_MENU = 1,
    PA_MENU_MUTEOUT = 1,
    PA_MENU_MUTEIN,
    PA_MENU_DEFAULT,
    PA_WHEEL_STEP = 5
};

struct PAENTRY
{
    BOOL bStream;
    BOOL bCapture;
    BOOL bDefault;
    BOOL bMute;
    BOOL bPaused;
    INT Percent;
    INT Y;
    HICON hIcon;
    IAudioEndpointVolume *pEndpoint;
    ISimpleAudioVolume *pSession;
    WCHAR szId[256];
    WCHAR szName[128];
    WCHAR szFull[192];
};

static VOID
PaDeviceString(IMMDevice *pDevice, const PROPERTYKEY &Key, PWSTR Text, INT Length)
{
    IPropertyStore *pProps = NULL;
    PROPVARIANT Value;

    PropVariantInit(&Value);
    if (SUCCEEDED(pDevice->OpenPropertyStore(STGM_READ, &pProps)) && SUCCEEDED(pProps->GetValue(Key, &Value)) &&
        Value.vt == VT_LPWSTR && Value.pwszVal)
    {
        StringCchCopyW(Text, Length, Value.pwszVal);
    }
    PropVariantClear(&Value);
    if (pProps)
        pProps->Release();
}

class CPlasmaAudio : public CPlasmaApplet
{
public:
    CAtlArray<PAENTRY> m_Entries;
    INT m_Tab;
    RECT m_rcHeader;
    RECT m_rcView;
    RECT m_rcList;
    RECT m_rcBar;
    INT m_ContentH;
    INT m_Scroll;
    INT m_BarW;
    INT m_RowH;
    INT m_PercentW;
    LNT_FRAME_MARGINS m_SliderInset;
    LNT_FRAME_MARGINS m_Tab_;
    PAHIT m_HotKind;
    INT m_HotIndex;
    PAHIT m_PressKind;
    INT m_PressIndex;
    INT m_DragOffset;
    BOOL m_bHeaderUpper;
    BOOL m_bHeaderLower;
    BOOL m_bSeparator;
    INT m_UpperHeaderY;
    INT m_LowerHeaderY;
    INT m_SeparatorY;

    CPlasmaAudio() :
        m_Tab(0), m_ContentH(0), m_Scroll(0), m_BarW(0), m_RowH(0), m_PercentW(0), m_HotKind(PAH_NONE), m_HotIndex(-1),
        m_PressKind(PAH_NONE), m_PressIndex(-1), m_DragOffset(0), m_bHeaderUpper(FALSE), m_bHeaderLower(FALSE),
        m_bSeparator(FALSE), m_UpperHeaderY(0), m_LowerHeaderY(0), m_SeparatorY(0)
    {
        SetRectEmpty(&m_rcHeader);
        SetRectEmpty(&m_rcView);
        SetRectEmpty(&m_rcList);
        SetRectEmpty(&m_rcBar);
        ZeroMemory(&m_SliderInset, sizeof(m_SliderInset));
        ZeroMemory(&m_Tab_, sizeof(m_Tab_));
    }

    ~CPlasmaAudio()
    {
        FreeEntries();
    }

    UINT TitleId() override
    {
        return IDS_KO_AUDIO;
    }

    PCWSTR ConfigureCommand() override
    {
        return L"ms-settings:sound";
    }

    UINT ConfigureTooltip() override
    {
        return IDS_PA_CONFIGURE;
    }

    UINT Actions(PLASMA_APPLET_ACTION *Actions, UINT Max) override
    {
        if (!Max)
            return 0;
        Actions[0].Command = PAC_MENU;
        Actions[0].Icon = L"navigation";
        Actions[0].Tooltip = IDS_PA_MOREACTIONS;
        Actions[0].bChecked = FALSE;
        return 1;
    }

    VOID FreeEntries()
    {
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            if (m_Entries[i].pEndpoint)
                m_Entries[i].pEndpoint->Release();
            if (m_Entries[i].pSession)
                m_Entries[i].pSession->Release();
            if (m_Entries[i].hIcon)
                DestroyIcon(m_Entries[i].hIcon);
        }
        m_Entries.SetCount(0);
    }

    VOID SessionName(IAudioSessionControl2 *pControl, PAENTRY *Entry)
    {
        LPWSTR pszName = NULL;
        DWORD Pid = 0;
        WCHAR szPath[MAX_PATH];

        if (SUCCEEDED(pControl->GetDisplayName(&pszName)) && pszName && pszName[0])
        {
            if (pszName[0] != L'@' ||
                FAILED(SHLoadIndirectString(pszName, Entry->szName, _countof(Entry->szName), NULL)))
            {
                StringCchCopyW(Entry->szName, _countof(Entry->szName), pszName);
            }
        }
        if (pszName)
            CoTaskMemFree(pszName);
        if (pControl->IsSystemSoundsSession() == S_OK)
        {
            if (!Entry->szName[0])
                LoadStringW(hExplorerInstance, IDS_PA_SYSTEMSOUNDS, Entry->szName, _countof(Entry->szName));
            return;
        }
        if (FAILED(pControl->GetProcessId(&Pid)) || !Pid)
            return;
        {
            HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
            DWORD cch = _countof(szPath);

            if (!hProcess)
                return;
            if (QueryFullProcessImageNameW(hProcess, 0, szPath, &cch))
            {
                UINT Id = 0;

                PrivateExtractIconsW(szPath, 0, Sc(32), Sc(32), &Entry->hIcon, &Id, 1, 0);
                if (!Entry->szName[0])
                {
                    StringCchCopyW(Entry->szName, _countof(Entry->szName), PathFindFileNameW(szPath));
                    PathRemoveExtensionW(Entry->szName);
                }
            }
            CloseHandle(hProcess);
        }
    }

    VOID AddSessions(IMMDevice *pDevice, BOOL bCapture)
    {
        IAudioSessionManager2 *pManager = NULL;
        IAudioSessionEnumerator *pSessions = NULL;
        INT Count = 0;

        if (FAILED(pDevice->Activate(IID_IAudioSessionManager2, CLSCTX_INPROC_SERVER, NULL, (void **)&pManager)))
            return;
        if (SUCCEEDED(pManager->GetSessionEnumerator(&pSessions)) && SUCCEEDED(pSessions->GetCount(&Count)))
        {
            for (INT i = 0; i < Count && m_Entries.GetCount() < 64; i++)
            {
                IAudioSessionControl *pControl = NULL;
                IAudioSessionControl2 *pControl2 = NULL;
                AudioSessionState State = AudioSessionStateInactive;
                PAENTRY Entry;
                float Level = 1.0f;
                BOOL bMute = FALSE;

                ZeroMemory(&Entry, sizeof(Entry));
                if (FAILED(pSessions->GetSession(i, &pControl)))
                    continue;
                if (SUCCEEDED(pControl->QueryInterface(IID_PPV_ARG(IAudioSessionControl2, &pControl2))) &&
                    SUCCEEDED(pControl2->GetState(&State)) && State != AudioSessionStateExpired &&
                    SUCCEEDED(pControl->QueryInterface(IID_PPV_ARG(ISimpleAudioVolume, &Entry.pSession))))
                {
                    Entry.bStream = TRUE;
                    Entry.bCapture = bCapture;
                    Entry.bPaused = State != AudioSessionStateActive;
                    SessionName(pControl2, &Entry);
                    Entry.pSession->GetMasterVolume(&Level);
                    Entry.pSession->GetMute(&bMute);
                    Entry.Percent = (INT)(Level * 100.0f + 0.5f);
                    Entry.bMute = bMute;
                    m_Entries.Add(Entry);
                }
                if (pControl2)
                    pControl2->Release();
                pControl->Release();
            }
        }
        if (pSessions)
            pSessions->Release();
        pManager->Release();
    }

    VOID AddDevices(IMMDeviceEnumerator *pEnum, EDataFlow Flow, BOOL bStreams)
    {
        IMMDeviceCollection *pCollection = NULL;
        IMMDevice *pDefault = NULL;
        LPWSTR pszDefault = NULL;
        UINT Count = 0;

        if (SUCCEEDED(pEnum->GetDefaultAudioEndpoint(Flow, eMultimedia, &pDefault)))
        {
            pDefault->GetId(&pszDefault);
            pDefault->Release();
        }
        if (SUCCEEDED(pEnum->EnumAudioEndpoints(Flow, DEVICE_STATE_ACTIVE, &pCollection)) &&
            SUCCEEDED(pCollection->GetCount(&Count)))
        {
            for (UINT i = 0; i < Count && m_Entries.GetCount() < 64; i++)
            {
                IMMDevice *pDevice = NULL;
                LPWSTR pszId = NULL;
                PAENTRY Entry;
                float Level = 0.0f;
                BOOL bMute = FALSE;

                if (FAILED(pCollection->Item(i, &pDevice)))
                    continue;
                if (bStreams)
                {
                    AddSessions(pDevice, Flow == eCapture);
                    pDevice->Release();
                    continue;
                }
                ZeroMemory(&Entry, sizeof(Entry));
                if (SUCCEEDED(pDevice->GetId(&pszId)) && pszId)
                {
                    StringCchCopyW(Entry.szId, _countof(Entry.szId), pszId);
                    Entry.bDefault = pszDefault && !wcscmp(pszDefault, pszId);
                    CoTaskMemFree(pszId);
                }
                Entry.bCapture = Flow == eCapture;
                PaDeviceString(pDevice, PA_PKEY_Device_FriendlyName, Entry.szFull, _countof(Entry.szFull));
                PaDeviceString(pDevice, PA_PKEY_Device_DeviceDesc, Entry.szName, _countof(Entry.szName));
                if (!Entry.szName[0])
                    StringCchCopyW(Entry.szName, _countof(Entry.szName), Entry.szFull);
                if (!Entry.szFull[0])
                    StringCchCopyW(Entry.szFull, _countof(Entry.szFull), Entry.szName);
                if (SUCCEEDED(pDevice->Activate(IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL,
                                                (void **)&Entry.pEndpoint)))
                {
                    Entry.pEndpoint->GetMasterVolumeLevelScalar(&Level);
                    Entry.pEndpoint->GetMute(&bMute);
                }
                Entry.Percent = (INT)(Level * 100.0f + 0.5f);
                Entry.bMute = bMute;
                m_Entries.Add(Entry);
                pDevice->Release();
            }
        }
        if (pCollection)
            pCollection->Release();
        if (pszDefault)
            CoTaskMemFree(pszDefault);
    }

    VOID Load()
    {
        IMMDeviceEnumerator *pEnum = NULL;

        FreeEntries();
        if (FAILED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARG(IMMDeviceEnumerator, &pEnum))))
        {
            return;
        }
        AddDevices(pEnum, eRender, m_Tab == 1);
        AddDevices(pEnum, eCapture, m_Tab == 1);
        pEnum->Release();
    }

    VOID Open() override
    {
        m_Scroll = 0;
        m_HotKind = m_PressKind = PAH_NONE;
        m_HotIndex = m_PressIndex = -1;
        Load();
    }

    VOID Close() override
    {
        FreeEntries();
    }

    VOID Refresh() override
    {
        if (m_PressKind == PAH_SLIDER || TrayAudio_RequestPending())
            return;
        Load();
    }

    INT HeaderHeight(HDC hdc) override
    {
        m_P->FrameMargins(L"widgets/tabbar", L"north-active-tab", &m_Tab_);
        return m_F->NormalH + m_Tab_.Top + m_Tab_.Bottom;
    }

    UINT Count(BOOL bCapture)
    {
        UINT n = 0;

        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
            n += m_Entries[i].bCapture == bCapture;
        return n;
    }

    VOID MeasureScrollBar()
    {
        SIZE Hint = { 0, 0 };
        LNT_FRAME_MARGINS Slider, Track, TrackInset;

        m_BarW = 0;
        ZeroMemory(&m_SliderInset, sizeof(m_SliderInset));
        if (!m_P->FrameMargins(L"widgets/scrollbar", L"slider", &Slider))
            return;
        m_P->FrameMargins(L"widgets/scrollbar", L"background-vertical", &Track);
        if (m_P->m_Engine->ElementSize(m_P->m_Style, L"widgets/scrollbar", L"hint-scrollbar-size", m_P->m_Dpi, &Hint) != S_OK)
            Hint.cx = 0;
        ZeroMemory(&TrackInset, sizeof(TrackInset));
        m_P->m_Engine->FrameInsets(m_P->m_Style, L"widgets/scrollbar", L"slider", m_P->m_Dpi, &m_SliderInset);
        m_P->m_Engine->FrameInsets(m_P->m_Style, L"widgets/scrollbar", L"background-vertical", m_P->m_Dpi, &TrackInset);
        m_BarW = max(max(Hint.cx, Track.Left + Track.Right) + TrackInset.Left + TrackInset.Right,
                     max(Hint.cx, Slider.Left + Slider.Right) + m_SliderInset.Left + m_SliderInset.Right);
    }

    VOID MeasureList()
    {
        UINT Upper = Count(FALSE), Lower = Count(TRUE);
        BOOL bHeaders = Upper > 1 || Lower > 1;
        INT Y = 0;

        m_bHeaderUpper = Upper && bHeaders;
        m_bHeaderLower = Lower && bHeaders;
        m_bSeparator = Upper == 1 && Lower == 1;
        if (m_bHeaderUpper)
        {
            m_UpperHeaderY = Y + Sc(6);
            Y += Sc(6) + m_F->NormalH;
        }
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            if (!m_Entries[i].bCapture)
            {
                m_Entries[i].Y = Y;
                Y += m_RowH;
            }
        }
        if (m_bSeparator)
        {
            m_SeparatorY = Y + Sc(4);
            Y += Sc(4) + Sc(1);
        }
        if (m_bHeaderLower)
        {
            m_LowerHeaderY = Y + Sc(4);
            Y += Sc(4) + m_F->NormalH;
        }
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            if (m_Entries[i].bCapture)
            {
                m_Entries[i].Y = Y;
                Y += m_RowH;
            }
        }
        m_ContentH = Y;
    }

    VOID Layout(HDC hdc, const RECT &rcHeader, const RECT &rcView, const RECT &rcFooter) override
    {
        m_rcHeader = rcHeader;
        m_rcView = rcView;
        m_rcList = rcView;
        m_RowH = Sc(6) + Sc(26) + Sc(4) + Sc(26) + Sc(6);
        m_PercentW = CPlasmaPainter::TextWidth(hdc, m_F->Normal, L"100%");
        MeasureScrollBar();
        MeasureList();
        SetRectEmpty(&m_rcBar);
        if (m_BarW && m_ContentH > rcView.bottom - rcView.top)
        {
            m_rcList.right -= m_BarW;
            SetRect(&m_rcBar, rcView.right - m_BarW, rcView.top, rcView.right, rcView.bottom);
        }
        SetScroll(m_Scroll);
    }

    RECT TabRect(INT i)
    {
        RECT rc = m_rcHeader;
        INT Width = m_rcHeader.right - m_rcHeader.left + Sc(1);

        rc.left = m_rcHeader.left + MulDiv(Width, i, 2);
        rc.right = m_rcHeader.left + MulDiv(Width, i + 1, 2);
        return rc;
    }

    INT MaxScroll()
    {
        return max(0, m_ContentH - (INT)(m_rcView.bottom - m_rcView.top));
    }

    VOID SetScroll(INT Scroll)
    {
        Scroll = max(0, min(Scroll, MaxScroll()));
        if (Scroll != m_Scroll)
        {
            m_Scroll = Scroll;
            m_Host->AppletChanged(FALSE);
        }
    }

    BOOL HasRadio(SIZE_T i)
    {
        return !m_Entries[i].bStream && Count(m_Entries[i].bCapture) > 1;
    }

    RECT RowRect(SIZE_T i)
    {
        RECT rc = { m_rcList.left, m_rcList.top + m_Entries[i].Y - m_Scroll, m_rcList.right,
                    m_rcList.top + m_Entries[i].Y - m_Scroll + m_RowH };

        return rc;
    }

    INT ColumnLeft(SIZE_T i)
    {
        RECT rc = RowRect(i);

        return rc.left + Sc(6) + (m_Entries[i].bStream ? Sc(32) + Sc(4) : 0);
    }

    RECT ContextRect(SIZE_T i)
    {
        RECT rc = RowRect(i);

        SetRect(&rc, rc.right - Sc(6) - Sc(26), rc.top + Sc(6), rc.right - Sc(6), rc.top + Sc(6) + Sc(26));
        return rc;
    }

    RECT RadioRect(SIZE_T i)
    {
        RECT rc = RowRect(i);
        INT X = ColumnLeft(i);

        SetRect(&rc, X, rc.top + Sc(6), ContextRect(i).left - Sc(4), rc.top + Sc(6) + Sc(26));
        return rc;
    }

    RECT MuteRect(SIZE_T i)
    {
        RECT rc = RowRect(i);
        INT X = ColumnLeft(i) + (HasRadio(i) ? Sc(16) + Sc(9) : 0), Y = rc.top + Sc(6) + Sc(26) + Sc(4);

        SetRect(&rc, X, Y, X + Sc(26), Y + Sc(26));
        return rc;
    }

    RECT PercentRect(SIZE_T i)
    {
        RECT rc = MuteRect(i), rcRow = RowRect(i);

        SetRect(&rc, rcRow.right - Sc(6) - m_PercentW, rc.top, rcRow.right - Sc(6), rc.bottom);
        return rc;
    }

    RECT SliderRect(SIZE_T i)
    {
        RECT rcMute = MuteRect(i), rcPercent = PercentRect(i), rc;
        INT Mid = (rcMute.top + rcMute.bottom) / 2;

        SetRect(&rc, rcMute.right + Sc(4), Mid - Sc(10), rcPercent.left - Sc(4), Mid - Sc(10) + Sc(20));
        return rc;
    }

    RECT BarSlider()
    {
        RECT rc = { m_rcBar.left + m_SliderInset.Left, m_rcBar.top + m_SliderInset.Top, m_rcBar.right - m_SliderInset.Right,
                    m_rcBar.bottom - m_SliderInset.Bottom };
        INT ViewH = m_rcView.bottom - m_rcView.top, Area = rc.bottom - rc.top, Range = MaxScroll();
        INT Length = min(Area, max(MulDiv(Area, ViewH, max(1, m_ContentH)), (INT)(m_rcBar.right - m_rcBar.left)));

        rc.top += Range > 0 ? MulDiv(Area - Length, m_Scroll, Range) : 0;
        rc.bottom = rc.top + Length;
        return rc;
    }

    PCWSTR MuteIcon(const PAENTRY &Entry)
    {
        if (Entry.bCapture)
            return Entry.bMute || Entry.Percent <= 0 ? L"mic_off" : L"mic";
        if (Entry.bMute || Entry.Percent <= 0)
            return L"speaker_mute";
        if (Entry.Percent <= 25)
            return L"speaker_0";
        if (Entry.Percent <= 75)
            return L"speaker_1";
        return L"speaker_2";
    }

    BOOL Hot(PAHIT Kind, SIZE_T i)
    {
        return m_HotKind == Kind && m_HotIndex == (INT)i;
    }

    BOOL Pressed(PAHIT Kind, SIZE_T i)
    {
        return m_PressKind == Kind && m_PressIndex == (INT)i && (Kind == PAH_SLIDER || Hot(Kind, i));
    }

    VOID PaintRow(HDC hdc, SIZE_T i)
    {
        const PAENTRY &Entry = m_Entries[i];
        RECT rcRow = RowRect(i), rc, rcMute = MuteRect(i), rcPercent = PercentRect(i), rcContext = ContextRect(i);
        COLORREF Ink = m_P->Color(LntColorSetWindow, LntForegroundNormal);
        BOOL bContext = !Entry.bStream && Count(Entry.bCapture) > 1;
        WCHAR szText[32];
        INT Right = bContext ? rcContext.left - Sc(4) : rcRow.right - Sc(6);

        if (Entry.bStream)
        {
            SetRect(&rc, rcRow.left + Sc(6), rcRow.top + (m_RowH - Sc(32)) / 2, rcRow.left + Sc(6) + Sc(32),
                    rcRow.top + (m_RowH - Sc(32)) / 2 + Sc(32));
            if (Entry.hIcon)
                CPlasmaPainter::DrawHIcon(hdc, Entry.hIcon, rc);
            else
                m_P->DrawIcon(hdc, Entry.bCapture ? L"mic" : L"speaker_2", rc, Ink);
            if (Entry.bPaused)
            {
                RECT rcEmblem = { rc.right - Sc(16), rc.bottom - Sc(16), rc.right, rc.bottom };

                m_P->DrawIcon(hdc, L"pause", rcEmblem, Ink);
            }
        }
        if (HasRadio(i))
        {
            rc = RadioRect(i);
            m_P->DrawRadio(hdc, rc.left + Sc(5), (rc.top + rc.bottom) / 2, Entry.bDefault, Hot(PAH_RADIO, i),
                           Pressed(PAH_RADIO, i));
            SetRect(&rc, rc.left + Sc(30), rc.top, Right, rc.bottom);
            CPlasmaPainter::DrawText2(hdc, Entry.szFull, rc, Ink, m_F->Normal,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        else
        {
            SetRect(&rc, ColumnLeft(i), rcRow.top + Sc(6), Right, rcRow.top + Sc(6) + Sc(26));
            CPlasmaPainter::DrawText2(hdc, Entry.szName, rc, Ink, m_F->Normal,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        if (bContext)
            m_P->DrawToolIcon(hdc, rcContext, L"more_horizontal", Hot(PAH_CONTEXT, i), Pressed(PAH_CONTEXT, i), FALSE, Sc(16));
        m_P->DrawToolIcon(hdc, rcMute, MuteIcon(Entry), Hot(PAH_MUTE, i), Pressed(PAH_MUTE, i), Entry.bMute, Sc(16));
        {
            RECT rcSlider = SliderRect(i);
            HBITMAP hbm = NULL;
            HDC hdcSlider = Entry.bMute ? m_P->BeginLayer(hdc, rcSlider, &hbm) : NULL;

            m_P->DrawSlider(hdcSlider ? hdcSlider : hdc, rcSlider, Entry.Percent, 100, Hot(PAH_SLIDER, i),
                            Pressed(PAH_SLIDER, i), 0);
            if (hdcSlider)
                CPlasmaPainter::EndLayer(hdc, hdcSlider, hbm, rcSlider, 128);
        }
        StringCchPrintfW(szText, _countof(szText), L"%d%%", Entry.Percent);
        CPlasmaPainter::DrawText2(hdc, szText, rcPercent, Ink, m_F->Normal, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    VOID Paint(HDC hdc) override
    {
        static const UINT Tabs[2] = { IDS_PA_DEVICES, IDS_PA_APPLICATIONS };
        COLORREF Ink = m_P->Color(LntColorSetHeader, LntForegroundNormal);
        WCHAR szText[96];
        HRGN hClip;

        m_P->DrawFrame(hdc, TabRect(m_Tab), L"widgets/tabbar", L"north-active-tab", LntColorSetWindow);
        for (INT i = 0; i < 2; i++)
        {
            RECT rc = TabRect(i);

            rc.left += m_Tab_.Left;
            rc.right -= m_Tab_.Right;
            LoadStringW(hExplorerInstance, Tabs[i], szText, _countof(szText));
            CPlasmaPainter::DrawText2(hdc, szText, rc, Ink, m_F->Normal,
                                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        hClip = CreateRectRgnIndirect(&m_rcView);
        ExtSelectClipRgn(hdc, hClip, RGN_AND);
        if (!m_Entries.GetCount())
        {
            LoadStringW(hExplorerInstance, m_Tab ? IDS_PA_NOAPPS : IDS_PA_NODEVICES, szText, _countof(szText));
            m_P->DrawPlaceholder(hdc, m_rcList, m_rcList.right - m_rcList.left - 4 * Sc(18),
                                 m_Tab ? NULL : L"speaker_mute", szText, NULL, NULL, NULL, FALSE, m_F->Heading1Demi,
                                 m_F->Heading1H, m_F->Normal, m_F->NormalH, NULL);
        }
        if (m_bHeaderUpper)
        {
            LoadStringW(hExplorerInstance, m_Tab ? IDS_PA_OUTPUTSTREAMS : IDS_PA_OUTPUTDEVICES, szText, _countof(szText));
            m_P->DrawSectionHeader(hdc, m_rcList.left + Sc(8), m_rcList.top + m_UpperHeaderY - m_Scroll, m_rcList.right,
                                   szText, m_F->Bold, m_F->NormalH);
        }
        if (m_bSeparator)
        {
            m_P->DrawLine(hdc, m_rcList.left + Sc(8), m_rcList.right - Sc(8),
                          m_rcList.top + m_SeparatorY - m_Scroll);
        }
        if (m_bHeaderLower)
        {
            LoadStringW(hExplorerInstance, m_Tab ? IDS_PA_INPUTSTREAMS : IDS_PA_INPUTDEVICES, szText, _countof(szText));
            m_P->DrawSectionHeader(hdc, m_rcList.left + Sc(8), m_rcList.top + m_LowerHeaderY - m_Scroll, m_rcList.right,
                                   szText, m_F->Bold, m_F->NormalH);
        }
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            RECT rc = RowRect(i);

            if (rc.bottom >= m_rcView.top && rc.top <= m_rcView.bottom)
                PaintRow(hdc, i);
        }
        if (!IsRectEmpty(&m_rcBar))
        {
            BOOL bHot = m_HotKind == PAH_SCROLLBAR || m_PressKind == PAH_SCROLLBAR;

            m_P->DrawFrame(hdc, BarSlider(), L"widgets/scrollbar",
                           bHot && m_P->HasPrefix(L"widgets/scrollbar", L"mouseover-slider") ? L"mouseover-slider" : L"slider",
                           LntColorSetWindow);
        }
        SelectClipRgn(hdc, NULL);
        DeleteObject(hClip);
    }

    VOID HitTest(POINT pt, PAHIT *Kind, INT *Index)
    {
        *Kind = PAH_NONE;
        *Index = -1;
        for (INT i = 0; i < 2; i++)
        {
            RECT rc = TabRect(i);

            if (PtInRect(&rc, pt))
            {
                *Kind = PAH_TAB;
                *Index = i;
                return;
            }
        }
        if (PtInRect(&m_rcBar, pt))
        {
            *Kind = PAH_SCROLLBAR;
            return;
        }
        if (!PtInRect(&m_rcList, pt))
            return;
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            RECT rcContext = ContextRect(i), rcMute = MuteRect(i), rcSlider = SliderRect(i), rcRadio = RadioRect(i);

            *Index = (INT)i;
            if (!m_Entries[i].bStream && Count(m_Entries[i].bCapture) > 1 && PtInRect(&rcContext, pt))
                *Kind = PAH_CONTEXT;
            else if (HasRadio(i) && PtInRect(&rcRadio, pt))
                *Kind = PAH_RADIO;
            else if (PtInRect(&rcMute, pt))
                *Kind = PAH_MUTE;
            else if (pt.x >= rcSlider.left && pt.x < rcSlider.right && pt.y >= rcMute.top && pt.y < rcMute.bottom)
                *Kind = PAH_SLIDER;
            else
                continue;
            return;
        }
        *Index = -1;
    }

    VOID ApplyVolume(SIZE_T i, INT Percent)
    {
        PAENTRY &Entry = m_Entries[i];
        BOOL bUnmute = Entry.bMute && Percent > 0;

        Percent = max(0, min(100, Percent));
        if (Percent == Entry.Percent && !bUnmute)
            return;
        Entry.Percent = Percent;
        if (Entry.bStream && Entry.pSession)
        {
            Entry.pSession->SetMasterVolume((float)Percent / 100.0f, NULL);
            if (bUnmute)
                Entry.pSession->SetMute(FALSE, NULL);
        }
        else if (!Entry.bStream)
            TrayAudio_RequestVolume(Entry.szId, Percent, bUnmute ? FALSE : -1);
        if (bUnmute)
            Entry.bMute = FALSE;
        m_Host->AppletChanged(FALSE);
    }

    VOID ToggleMute(SIZE_T i)
    {
        PAENTRY &Entry = m_Entries[i];

        Entry.bMute = !Entry.bMute;
        if (Entry.bStream && Entry.pSession)
            Entry.pSession->SetMute(Entry.bMute, NULL);
        else if (!Entry.bStream)
            TrayAudio_RequestVolume(Entry.szId, -1, Entry.bMute);
        m_Host->AppletChanged(FALSE);
    }

    VOID MakeDefault(SIZE_T i)
    {
        TrayAudio_SetDefaultDevice(m_Entries[i].szId, m_Entries[i].bCapture);
        Load();
        m_Host->AppletChanged(TRUE);
    }

    VOID MouseMove(POINT pt, BOOL bPressed) override
    {
        PAHIT Kind;
        INT Index;

        if (bPressed && m_PressKind == PAH_SLIDER && m_PressIndex >= 0)
        {
            ApplyVolume(m_PressIndex, m_P->SliderValue(SliderRect(m_PressIndex), pt.x, 100));
            return;
        }
        if (bPressed && m_PressKind == PAH_SCROLLBAR)
        {
            RECT rc = BarSlider();
            INT Area = (m_rcBar.bottom - m_SliderInset.Bottom) - (m_rcBar.top + m_SliderInset.Top) - (rc.bottom - rc.top);

            if (Area > 0)
                SetScroll(MulDiv(pt.y - m_DragOffset - (m_rcBar.top + m_SliderInset.Top), MaxScroll(), Area));
            return;
        }
        HitTest(pt, &Kind, &Index);
        if (Kind != m_HotKind || Index != m_HotIndex)
        {
            m_HotKind = Kind;
            m_HotIndex = Index;
            m_Host->AppletChanged(FALSE);
        }
    }

    VOID MouseLeave() override
    {
        m_HotKind = PAH_NONE;
        m_HotIndex = -1;
        if (m_PressKind == PAH_SLIDER)
        {
            m_PressKind = PAH_NONE;
            m_PressIndex = -1;
        }
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonDown(POINT pt) override
    {
        HitTest(pt, &m_PressKind, &m_PressIndex);
        m_HotKind = m_PressKind;
        m_HotIndex = m_PressIndex;
        if (m_PressKind == PAH_SLIDER)
            ApplyVolume(m_PressIndex, m_P->SliderValue(SliderRect(m_PressIndex), pt.x, 100));
        else if (m_PressKind == PAH_SCROLLBAR)
        {
            RECT rc = BarSlider();

            if (!PtInRect(&rc, pt))
            {
                SetScroll(m_Scroll + (pt.y < rc.top ? -1 : 1) * (INT)(m_rcView.bottom - m_rcView.top));
                rc = BarSlider();
            }
            m_DragOffset = pt.y - rc.top;
        }
        m_Host->AppletChanged(FALSE);
    }

    VOID ContextMenu(SIZE_T i)
    {
        HWND hwnd = m_Host->AppletWindow();
        RECT rc = ContextRect(i);
        POINT pt = { rc.left, rc.bottom };
        HMENU hMenu = CreatePopupMenu();
        WCHAR szText[96];

        if (!hMenu)
            return;
        LoadStringW(hExplorerInstance, m_Entries[i].bCapture ? IDS_PA_RECORDVIA : IDS_PA_PLAYVIA, szText, _countof(szText));
        AppendMenuW(hMenu, MF_STRING | (m_Entries[i].bDefault ? MF_CHECKED : 0), PA_MENU_DEFAULT, szText);
        ClientToScreen(hwnd, &pt);
        MapWindowPoints(hwnd, NULL, (POINT *)&rc, 2);
        if (LntTrackButtonMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, hwnd, NULL,
                               &rc) == PA_MENU_DEFAULT)
        {
            MakeDefault(i);
        }
        DestroyMenu(hMenu);
    }

    VOID LButtonUp(POINT pt) override
    {
        PAHIT Kind, Pressed = m_PressKind;
        INT Index, PressedIndex = m_PressIndex;

        HitTest(pt, &Kind, &Index);
        m_PressKind = PAH_NONE;
        m_PressIndex = -1;
        m_Host->AppletChanged(FALSE);
        if (Pressed == PAH_SLIDER || Pressed == PAH_SCROLLBAR || Kind != Pressed || Index != PressedIndex)
            return;
        switch (Kind)
        {
            case PAH_TAB:
                if (Index != m_Tab)
                {
                    m_Tab = Index;
                    m_Scroll = 0;
                    /* TODO: slide and fade the content between the tabs like the Plasma Audio Volume applet */
                    Load();
                    m_Host->AppletChanged(TRUE);
                }
                break;
            case PAH_RADIO:
                if (!m_Entries[Index].bDefault)
                    MakeDefault(Index);
                break;
            case PAH_MUTE:
                ToggleMute(Index);
                break;
            case PAH_CONTEXT:
                ContextMenu(Index);
                break;
            default:
                break;
        }
    }

    VOID Wheel(POINT pt, INT Delta) override
    {
        PAHIT Kind;
        INT Index;
        UINT Lines = 3;

        HitTest(pt, &Kind, &Index);
        if (Kind == PAH_SLIDER && Index >= 0)
        {
            ApplyVolume(Index, m_Entries[Index].Percent + (Delta > 0 ? PA_WHEEL_STEP : -PA_WHEEL_STEP));
            return;
        }
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &Lines, 0);
        SetScroll(m_Scroll - Delta * Sc(20) * (INT)Lines / WHEEL_DELTA);
    }

    BOOL AllMuted(BOOL bCapture)
    {
        IMMDeviceEnumerator *pEnum = NULL;
        IMMDeviceCollection *pCollection = NULL;
        UINT Count = 0, Muted = 0;

        if (FAILED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARG(IMMDeviceEnumerator, &pEnum))))
        {
            return FALSE;
        }
        if (SUCCEEDED(pEnum->EnumAudioEndpoints(bCapture ? eCapture : eRender, DEVICE_STATE_ACTIVE, &pCollection)) &&
            SUCCEEDED(pCollection->GetCount(&Count)))
        {
            for (UINT i = 0; i < Count; i++)
            {
                IMMDevice *pDevice = NULL;
                IAudioEndpointVolume *pVolume = NULL;
                BOOL bMute = FALSE;

                if (SUCCEEDED(pCollection->Item(i, &pDevice)) &&
                    SUCCEEDED(pDevice->Activate(IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL, (void **)&pVolume)) &&
                    SUCCEEDED(pVolume->GetMute(&bMute)) && bMute)
                {
                    Muted++;
                }
                if (pVolume)
                    pVolume->Release();
                if (pDevice)
                    pDevice->Release();
            }
        }
        if (pCollection)
            pCollection->Release();
        pEnum->Release();
        return Count && Muted == Count;
    }

    VOID MuteAll(BOOL bCapture, BOOL bMute)
    {
        IMMDeviceEnumerator *pEnum = NULL;
        IMMDeviceCollection *pCollection = NULL;
        UINT Count = 0;

        if (FAILED(CoCreateInstance(CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARG(IMMDeviceEnumerator, &pEnum))))
        {
            return;
        }
        if (SUCCEEDED(pEnum->EnumAudioEndpoints(bCapture ? eCapture : eRender, DEVICE_STATE_ACTIVE, &pCollection)) &&
            SUCCEEDED(pCollection->GetCount(&Count)))
        {
            for (UINT i = 0; i < Count; i++)
            {
                IMMDevice *pDevice = NULL;
                IAudioEndpointVolume *pVolume = NULL;

                if (SUCCEEDED(pCollection->Item(i, &pDevice)) &&
                    SUCCEEDED(pDevice->Activate(IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL, (void **)&pVolume)))
                {
                    pVolume->SetMute(bMute, NULL);
                }
                if (pVolume)
                    pVolume->Release();
                if (pDevice)
                    pDevice->Release();
            }
        }
        if (pCollection)
            pCollection->Release();
        pEnum->Release();
    }

    VOID OnAction(INT Command, const RECT &rcButton) override
    {
        HWND hwnd = m_Host->AppletWindow();
        POINT pt = { rcButton.left, rcButton.bottom };
        HMENU hMenu;
        WCHAR szText[96];
        BOOL bOut = AllMuted(FALSE), bIn = AllMuted(TRUE);
        UINT Choice;

        if (Command != PAC_MENU || !(hMenu = CreatePopupMenu()))
            return;
        LoadStringW(hExplorerInstance, IDS_PA_MUTEPLAYBACK, szText, _countof(szText));
        AppendMenuW(hMenu, MF_STRING | (bOut ? MF_CHECKED : 0), PA_MENU_MUTEOUT, szText);
        LoadStringW(hExplorerInstance, IDS_PA_MUTEINPUT, szText, _countof(szText));
        AppendMenuW(hMenu, MF_STRING | (bIn ? MF_CHECKED : 0), PA_MENU_MUTEIN, szText);
        /* TODO: "Show virtual devices": the endpoint list has no virtual devices to reveal */
        ClientToScreen(hwnd, &pt);
        MapWindowPoints(hwnd, NULL, (POINT *)&rcButton, 2);
        Choice = (UINT)LntTrackButtonMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y,
                                          hwnd, NULL, &rcButton);
        DestroyMenu(hMenu);
        if (Choice == PA_MENU_MUTEOUT)
            MuteAll(FALSE, !bOut);
        else if (Choice == PA_MENU_MUTEIN)
            MuteAll(TRUE, !bIn);
        if (Choice)
            Load();
    }
};

/* The flat panel: the volume of the default output device, then the output devices to choose from */
class CFlatAudio : public CPlasmaAudio
{
public:
    UINT FlatTitleId() override
    {
        return IDS_FP_VOLUME;
    }

    UINT FlatLinkId() override
    {
        return IDS_FP_SOUNDSETTINGS;
    }

    UINT Actions(PLASMA_APPLET_ACTION *Actions, UINT Max) override
    {
        return 0;
    }

    INT HeaderHeight(HDC hdc) override
    {
        return 0;
    }

    INT ContentHeight() override
    {
        return m_ContentH;
    }

    INT Default()
    {
        INT First = -1;

        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            if (m_Entries[i].bCapture)
                continue;
            if (m_Entries[i].bDefault)
                return (INT)i;
            if (First < 0)
                First = (INT)i;
        }
        return First;
    }

    VOID FlatStatus(PWSTR Text, INT Length) override
    {
        INT i = Default();

        Text[0] = 0;
        if (i >= 0)
            StringCchPrintfW(Text, Length, L"%d%%", m_Entries[i].Percent);
    }

    RECT FlatRect(INT Y, INT Height)
    {
        RECT rc = { m_rcView.left + Sc(12), m_rcView.top + Y - m_Scroll, m_rcView.right - Sc(12),
                    m_rcView.top + Y - m_Scroll + Height };

        return rc;
    }

    VOID Layout(HDC hdc, const RECT &rcHeader, const RECT &rcView, const RECT &rcFooter) override
    {
        INT Y = Sc(40);

        m_rcView = m_rcList = rcView;
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            if (m_Entries[i].bCapture)
                continue;
            m_Entries[i].Y = Y;
            Y += Sc(44);
        }
        m_ContentH = Count(FALSE) ? Y : 0;
        SetScroll(m_Scroll);
    }

    VOID Paint(HDC hdc) override
    {
        INT Current = Default();
        WCHAR szText[96], szName[256];
        HRGN hClip;

        if (Current < 0)
        {
            LoadStringW(hExplorerInstance, IDS_PA_NODEVICES, szText, _countof(szText));
            m_P->DrawPlaceholder(hdc, m_rcView, m_rcView.right - m_rcView.left - 4 * Sc(12), NULL, szText, NULL, NULL, NULL,
                                 FALSE, m_F->Heading1Demi, m_F->Heading1H, m_F->Normal, m_F->NormalH, NULL);
            return;
        }
        hClip = CreateRectRgnIndirect(&m_rcView);
        ExtSelectClipRgn(hdc, hClip, RGN_AND);
        m_P->FlatSlider(hdc, FlatRect(0, Sc(32)), m_Entries[Current].Percent, m_Entries[Current].bMute,
                        m_Entries[Current].bMute || !m_Entries[Current].Percent ? L"speaker_mute_20_regular" :
                                                                                  L"speaker_2_20_regular");
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            PWSTR Detail;

            if (m_Entries[i].bCapture)
                continue;
            /* A full name is the name of the device with that of its adapter in brackets */
            StringCchCopyW(szName, _countof(szName), m_Entries[i].szFull);
            Detail = StrStrW(szName, L" (");
            if (Detail)
            {
                *Detail = 0;
                Detail += 2;
                if (Detail[0])
                    Detail[lstrlenW(Detail) - 1] = 0;
            }
            m_P->FlatRow(hdc, FlatRect(m_Entries[i].Y, Sc(44)), Hot(PAH_RADIO, i), (INT)i == Current, L"panel-speaker",
                         szName, Detail, m_F->Normal, m_F->Small);
        }
        SelectClipRgn(hdc, NULL);
        DeleteObject(hClip);
    }

    VOID FlatHit(POINT pt, PAHIT *Kind, INT *Index)
    {
        RECT rc = FlatRect(0, Sc(32));

        *Kind = PAH_NONE;
        *Index = -1;
        if (!PtInRect(&m_rcView, pt) || Default() < 0)
            return;
        if (PtInRect(&rc, pt))
        {
            *Kind = pt.x < rc.left + Sc(32) ? PAH_MUTE : PAH_SLIDER;
            *Index = Default();
            return;
        }
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            rc = FlatRect(m_Entries[i].Y, Sc(44));
            if (!m_Entries[i].bCapture && PtInRect(&rc, pt))
            {
                *Kind = PAH_RADIO;
                *Index = (INT)i;
                return;
            }
        }
    }

    VOID MouseMove(POINT pt, BOOL bPressed) override
    {
        PAHIT Kind;
        INT Index;

        if (bPressed && m_PressKind == PAH_SLIDER && m_PressIndex >= 0)
        {
            ApplyVolume(m_PressIndex, CPlasmaPainter::FlatSliderValue(FlatRect(0, Sc(32)), pt.x));
            return;
        }
        FlatHit(pt, &Kind, &Index);
        if (Kind != m_HotKind || Index != m_HotIndex)
        {
            m_HotKind = Kind;
            m_HotIndex = Index;
            m_Host->AppletChanged(FALSE);
        }
    }

    VOID LButtonDown(POINT pt) override
    {
        FlatHit(pt, &m_PressKind, &m_PressIndex);
        m_HotKind = m_PressKind;
        m_HotIndex = m_PressIndex;
        if (m_PressKind == PAH_SLIDER)
            ApplyVolume(m_PressIndex, CPlasmaPainter::FlatSliderValue(FlatRect(0, Sc(32)), pt.x));
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonUp(POINT pt) override
    {
        PAHIT Kind, Pressed = m_PressKind;
        INT Index, PressedIndex = m_PressIndex;

        FlatHit(pt, &Kind, &Index);
        m_PressKind = PAH_NONE;
        m_PressIndex = -1;
        if (Kind == Pressed && Index == PressedIndex && Kind == PAH_MUTE)
            ToggleMute(Index);
        else if (Kind == Pressed && Index == PressedIndex && Kind == PAH_RADIO && !m_Entries[Index].bDefault)
            MakeDefault(Index);
        m_Host->AppletChanged(FALSE);
    }

    VOID Wheel(POINT pt, INT Delta) override
    {
        PAHIT Kind;
        INT Index;

        FlatHit(pt, &Kind, &Index);
        if (Kind == PAH_SLIDER || Kind == PAH_MUTE)
            ApplyVolume(Index, m_Entries[Index].Percent + (Delta > 0 ? PA_WHEEL_STEP : -PA_WHEEL_STEP));
        else
            SetScroll(m_Scroll - Delta * Sc(44) / WHEEL_DELTA);
    }
};

CPlasmaApplet *PlasmaAudio_Create(VOID)
{
    if (ShellThemeIsFlat())
        return new CFlatAudio();
    /* TODO: the "Raise maximum volume" footer: endpoint volumes stop at 100 % */
    /* TODO: the microphone test page behind the "Test…" button of input devices */
    return new CPlasmaAudio();
}
