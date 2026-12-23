/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     File Explorer tab, address and search bands
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <shellframe.h>

#define CABINET_MAX_CRUMBS 32

typedef ShellFrame::BandPalette CabinetPalette;

void CabinetGetPalette(CabinetPalette *palette);
BOOL CabinetComposedFrame(VOID);
HIMAGELIST CabinetGlyphImages(const LPCWSTR *names, UINT count, int size, COLORREF color);
void CabinetFillRound(HDC dc, const RECT &rc, int radius, COLORREF color);
void CabinetPaintField(HDC dc, const RECT &rc, BOOL focus, COLORREF *fill);
COLORREF CabinetFieldFill(BOOL focus);
LRESULT CabinetToolbarCustomDraw(NMTBCUSTOMDRAW *draw, COLORREF base);

class ICabinetBandHost : public ShellFrame::TabBandHost
{
public:
    virtual void OnAddressNavigate(PCIDLIST_ABSOLUTE pidl) = 0;
    virtual void OnAddressText(LPCWSTR text) = 0;
    virtual void OnAddressCancel() = 0;
};

struct CabinetTabItem
{
    LPCWSTR Title;
    int IconIndex;
};

class CCabinetBand : public IOleWindow
{
public:
    CCabinetBand();
    virtual ~CCabinetBand();

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetWindow(HWND *window) override;
    STDMETHODIMP ContextSensitiveHelp(BOOL enter) override;

    HWND Window() const { return m_hwnd; }

protected:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    virtual LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) = 0;
    BOOL CreateBand(HWND parent, LPCWSTR className);
    int Scale(int value) const;

    LONG m_Refs;
    HWND m_hwnd;
    ICabinetBandHost *m_Host;
};

class CCabinetTabBand : public CCabinetBand
{
public:
    BOOL Create(HWND parent, ICabinetBandHost *host, HFONT font);
    void SetTabs(const CabinetTabItem *tabs, int count, int active);
    void SetShadeBottom(int bottom) { m_Band.SetShadeBottom(bottom); }
    void SetFont(HFONT font) { m_Band.SetFont(font); }
    HWND Window() const { return m_Band.Window(); }
    STDMETHODIMP GetWindow(HWND *window) override;

protected:
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) override;

private:
    ShellFrame::TabBand m_Band;
};

class CCrumbMenuJob;

class CCabinetAddressBand : public CCabinetBand
{
public:
    CCabinetAddressBand();
    ~CCabinetAddressBand();

    BOOL Create(HWND parent, ICabinetBandHost *host, HFONT font);
    void SetLocation(PCIDLIST_ABSOLUTE pidl, PCWSTR text);
    void BeginEdit();
    void EndEdit();
    BOOL IsEditing() const { return m_Editing; }
    void RefreshGlyphs();
    void SetFont(HFONT font);
    HWND EditWindow() const { return m_Edit; }

protected:
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) override;

private:
    static LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data);
    void FreeCrumbs();
    void Layout();
    void AnimateChevron(UINT id, BOOL open);
    void NoteMenuDismiss(UINT id);
    void AskChildren(int index);
    void CancelChildren();
    void ShowChildren(CCrumbMenuJob *job);
    void ShowOverflow();
    RECT ButtonScreenRect(UINT id);

    HWND m_Toolbar;
    HWND m_Edit;
    HIMAGELIST m_Images;
    HFONT m_Font;
    PIDLIST_ABSOLUTE m_Crumbs[CABINET_MAX_CRUMBS];
    int m_CrumbCount;
    WCHAR m_Text[MAX_PATH]; // of a folder that is not open yet, where there are no crumbs
    int m_FirstVisible;
    BOOL m_Editing;
    HBRUSH m_BoxBrush;
    UINT m_DismissId;
    DWORD m_DismissTick;
    CCrumbMenuJob *m_ChildrenJob;
    ULONG m_ChildrenTicket;
};

class CCabinetSearchBox : public CCabinetBand
{
public:
    CCabinetSearchBox();
    ~CCabinetSearchBox();

    BOOL Create(HWND parent, HFONT font);
    HWND EditWindow() const { return m_Edit; }
    void RefreshGlyphs();
    void SetFont(HFONT font);

protected:
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) override;

private:
    HWND m_Edit;
    HICON m_Glyph;
    HBRUSH m_BoxBrush;
};
