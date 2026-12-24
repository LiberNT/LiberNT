/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display modes and the window of an exclusive application
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ddraw_private.h"
#include <assert.h>
#include <new>

static bool ChangeScreenMode(DWORD w, DWORD h, DWORD refresh)
{
    DEVMODEW dm = {};
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    dm.dmPelsWidth = w;
    dm.dmPelsHeight = h;
    dm.dmBitsPerPel = 32;
    if (refresh)
    {
        dm.dmFields |= DM_DISPLAYFREQUENCY;
        dm.dmDisplayFrequency = refresh;
        if (ChangeDisplaySettingsExW(NULL, &dm, NULL, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL) return true;
        dm.dmFields &= ~DM_DISPLAYFREQUENCY;
        dm.dmDisplayFrequency = 0;
    }
    return ChangeDisplaySettingsExW(NULL, &dm, NULL, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL;
}

bool DDrawFindScreenMode(DWORD w, DWORD h, DWORD *screen_w, DWORD *screen_h)
{
    DEVMODEW dm = {};
    ULONGLONG best = ~0ull;
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(NULL, i, &dm); ++i)
    {
        ULONGLONG area = (ULONGLONG)dm.dmPelsWidth * dm.dmPelsHeight;
        if (dm.dmBitsPerPel != 32 || dm.dmPelsWidth < w || dm.dmPelsHeight < h || area >= best) continue;
        best = area;
        *screen_w = dm.dmPelsWidth;
        *screen_h = dm.dmPelsHeight;
    }
    return best != ~0ull;
}

struct DDrawFocusWatch
{
    LONG refs;
    LONG detached;
    LONG lost;
    LONG losing;
    LONG losses;
    HWND hwnd;
    HWND focus;
    bool window_changes;
    bool mode_set;
    bool leaving;
    DWORD screen_w, screen_h, refresh;

    void Release(LONG count)
    {
        LONG left = InterlockedExchangeAdd(&refs, -count) - count;
        assert(left >= 0);
        if (left == 0) delete this;
    }

    void FitWindow(bool raise)
    {
        int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
        if (!window_changes || !IsWindow(hwnd)) return;
        raise = !leaving && (raise || GetForegroundWindow() == hwnd);
        SetWindowPos(hwnd, raise ? HWND_TOPMOST : NULL, 0, 0, w, h,
                     SWP_NOACTIVATE | (raise ? SWP_SHOWWINDOW : SWP_NOZORDER));
    }

    void KeepTopmost()
    {
        if (!window_changes || InterlockedCompareExchange(&lost, 0, 0) || !IsWindow(hwnd)) return;
        if (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) return;
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
};

/* A record outlives the watch when the program put its own procedure over ours, which can still call down to it */
struct DDrawWindowHook
{
    DDrawWindowHook *next;
    HWND hwnd;
    WNDPROC original;
    bool unicode;
    DDrawFocusWatch *watch;
};

static const UINT TopmostCheckMs = 1500;
static SRWLOCK g_hook_lock = SRWLOCK_INIT;
static DDrawWindowHook *g_hooks;

static DDrawWindowHook **FindHookLocked(HWND hwnd)
{
    DDrawWindowHook **link = &g_hooks;
    while (*link && (*link)->hwnd != hwnd) link = &(*link)->next;
    return link;
}

static LRESULT CALLBACK DDrawFocusProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    WNDPROC original = NULL;
    DDrawFocusWatch *watch = NULL;
    DDrawWindowHook *gone = NULL;
    bool unicode = IsWindowUnicode(hwnd) != FALSE;

    AcquireSRWLockExclusive(&g_hook_lock);
    DDrawWindowHook **link = FindHookLocked(hwnd);
    if (*link)
    {
        original = (*link)->original;
        unicode = (*link)->unicode;
        watch = (*link)->watch;
        if (watch) InterlockedIncrement(&watch->refs);
        if (msg == WM_NCDESTROY)
        {
            gone = *link;
            *link = gone->next;
        }
    }
    ReleaseSRWLockExclusive(&g_hook_lock);

    if (gone)
    {
        if (gone->watch) gone->watch->Release(1);
        delete gone;
    }
    else if (watch && msg == WM_TIMER && wp == reinterpret_cast<WPARAM>(watch))
    {
        watch->KeepTopmost();
        watch->Release(1);
        return 0;
    }
    else if (!watch || InterlockedCompareExchange(&watch->detached, 0, 0))
    {
    }
    else if (msg == WM_ACTIVATEAPP && !wp)
    {
        if (!InterlockedExchange(&watch->losing, TRUE))
        {
            if (watch->mode_set) ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
            LONG was_lost = InterlockedExchange(&watch->lost, TRUE);
            assert(!was_lost);
            (void)was_lost;
            InterlockedIncrement(&watch->losses);
            if (watch->window_changes && IsWindowVisible(watch->hwnd) && !IsIconic(watch->hwnd))
                ShowWindow(watch->hwnd, SW_MINIMIZE);
        }
    }
    else if (msg == WM_ACTIVATEAPP)
    {
        if (InterlockedExchange(&watch->lost, FALSE))
        {
            InterlockedExchange(&watch->losing, FALSE);
            if (watch->mode_set) ChangeScreenMode(watch->screen_w, watch->screen_h, watch->refresh);
            if (watch->window_changes && IsIconic(watch->hwnd)) ShowWindow(watch->hwnd, SW_RESTORE);
            watch->FitWindow(true);
        }
    }
    else if (msg == WM_DISPLAYCHANGE && !IsIconic(watch->hwnd))
    {
        watch->FitWindow(false);
    }
    if (watch) watch->Release(1);
    if (!original) return unicode ? DefWindowProcW(hwnd, msg, wp, lp) : DefWindowProcA(hwnd, msg, wp, lp);
    return unicode ? CallWindowProcW(original, hwnd, msg, wp, lp) : CallWindowProcA(original, hwnd, msg, wp, lp);
}

static LONG_PTR SwapWindowProc(HWND hwnd, bool unicode, WNDPROC proc)
{
    return unicode ? SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(proc))
                   : SetWindowLongPtrA(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(proc));
}

static WNDPROC CurrentWindowProc(HWND hwnd, bool unicode)
{
    return reinterpret_cast<WNDPROC>(unicode ? GetWindowLongPtrW(hwnd, GWLP_WNDPROC)
                                             : GetWindowLongPtrA(hwnd, GWLP_WNDPROC));
}

static void HookWindow(HWND hwnd, DDrawFocusWatch *watch)
{
    DWORD process = 0;
    if (!GetWindowThreadProcessId(hwnd, &process) || process != GetCurrentProcessId()) return;
    DDrawWindowHook *fresh = new (std::nothrow) DDrawWindowHook();
    if (!fresh) return;

    InterlockedIncrement(&watch->refs);
    AcquireSRWLockExclusive(&g_hook_lock);
    DDrawWindowHook *hook = *FindHookLocked(hwnd);
    DDrawFocusWatch *replaced = hook ? hook->watch : NULL;
    if (hook)
    {
        hook->watch = watch;
    }
    else
    {
        fresh->hwnd = hwnd;
        fresh->unicode = IsWindowUnicode(hwnd) != FALSE;
        fresh->original = CurrentWindowProc(hwnd, fresh->unicode);
        fresh->watch = watch;
        fresh->next = g_hooks;
        g_hooks = fresh;
        SwapWindowProc(hwnd, fresh->unicode, DDrawFocusProc);
        fresh = NULL;
    }
    ReleaseSRWLockExclusive(&g_hook_lock);
    if (replaced) replaced->Release(1);
    delete fresh;
    SetTimer(hwnd, reinterpret_cast<UINT_PTR>(watch), TopmostCheckMs, NULL);
}

static void UnhookWindow(HWND hwnd, DDrawFocusWatch *watch)
{
    DDrawWindowHook *gone = NULL;
    bool ours = false;

    KillTimer(hwnd, reinterpret_cast<UINT_PTR>(watch));
    AcquireSRWLockExclusive(&g_hook_lock);
    DDrawWindowHook **link = FindHookLocked(hwnd), *hook = *link;
    if (hook && hook->watch == watch)
    {
        ours = true;
        hook->watch = NULL;
        const bool alive = IsWindow(hwnd) != FALSE;
        const bool on_top = alive && CurrentWindowProc(hwnd, hook->unicode) == DDrawFocusProc;
        if (on_top) SwapWindowProc(hwnd, hook->unicode, hook->original);
        if (on_top || !alive)
        {
            gone = hook;
            *link = hook->next;
        }
    }
    ReleaseSRWLockExclusive(&g_hook_lock);
    delete gone;
    if (ours) watch->Release(1);
}

bool DDrawInstance::HasLostFocus() const
{
    return m_watch && InterlockedCompareExchange(&m_watch->lost, 0, 0);
}

void DDrawInstance::StopWatchingFocus()
{
    DDrawFocusWatch *watch = m_watch;
    if (!watch) return;
    m_watch = NULL;
    InterlockedExchange(&watch->detached, TRUE);
    UnhookWindow(watch->focus, watch);
    watch->Release(1);
}

void DDrawInstance::EnterExclusive()
{
    UpdateLost();
    StopWatchingFocus();
    DDrawFocusWatch *watch = new (std::nothrow) DDrawFocusWatch();
    if (!watch) return;
    watch->refs = 1;
    watch->hwnd = m_coop_hwnd;
    watch->focus = m_focus_hwnd ? m_focus_hwnd : m_coop_hwnd;
    m_losses_seen = 0;
    watch->window_changes = !(m_coop_flags & DDSCL_NOWINDOWCHANGES);
    watch->mode_set = m_mode_changed;
    watch->screen_w = m_screen_w;
    watch->screen_h = m_screen_h;
    watch->refresh = m_screen_refresh;
    m_watch = watch;
    HookWindow(watch->focus, watch);
}

static DDrawInstance *g_exclusive;

void DDrawInstance::LoseSurfaces()
{
    for (UINT i = 0; i < m_surface_count; ++i) m_surfaces[i]->Lose();
}

void DDrawInstance::UpdateLost()
{
    LONG losses = m_watch ? ReadAcquire(&m_watch->losses) : m_losses_seen;
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    bool resized = w != m_metrics_w || h != m_metrics_h;
    if (losses == m_losses_seen && !resized) return;
    m_losses_seen = losses;
    m_metrics_w = w;
    m_metrics_h = h;
    if (resized && !m_mode_changed) RefreshDesktopMode();
    LoseSurfaces();
}

HRESULT DDrawInstance::RestoreAllSurfacesCore()
{
    HRESULT result = DD_OK;
    for (UINT i = 0; i < m_surface_count; ++i)
    {
        HRESULT hr = m_surfaces[i]->IsImplicit() ? DD_OK : m_surfaces[i]->RestoreCore();
        if (FAILED(hr)) result = hr;
    }
    return result;
}

HRESULT DDrawInstance::RestoreDisplayModeCore()
{
    if (!m_mode_changed) return DD_OK;
    if (g_exclusive && g_exclusive != this) return DDERR_NOEXCLUSIVEMODE;
    m_mode_changed = false;
    if (m_watch) m_watch->mode_set = false;
    if (!HasLostFocus()) ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    RefreshDesktopMode();
    UpdateLost();
    LoseSurfaces();
    if (m_watch && !HasLostFocus()) m_watch->FitWindow(false);
    return DD_OK;
}

void DDrawInstance::PrimaryGone()
{
    if (m_mode_changed && IsWindow(m_coop_hwnd))
        RedrawWindow(m_coop_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

/* Surfaces of IDirectDraw and IDirectDraw2 can outlive the object, the screen mode does not */
void DDrawInstance::Retire()
{
    StopWatchingFocus();
    if (g_exclusive == this) g_exclusive = NULL;
    RestoreDisplayModeCore();
    if (m_device_hwnd) DestroyWindow(m_device_hwnd);
    m_device_hwnd = NULL;
}

HRESULT DDrawInstance::SetFocusWindow(HWND hwnd)
{
    if ((m_coop_flags & DDSCL_EXCLUSIVE) && m_coop_hwnd) return DDERR_HWNDALREADYSET;
    m_focus_hwnd = hwnd;
    return DD_OK;
}

static HWND CreateExclusiveWindow()
{
    static const WCHAR name[] = L"DirectDrawDeviceWnd";
    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(L"ddraw.dll");
    wc.lpszClassName = name;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return NULL;
    HWND hwnd = CreateWindowExW(0, name, name, WS_POPUP, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                                GetSystemMetrics(SM_CYSCREEN), NULL, NULL, wc.hInstance, NULL);
    if (hwnd) ShowWindow(hwnd, SW_SHOW);
    return hwnd;
}

HRESULT DDrawInstance::SetCooperativeLevelCore(HWND hwnd, DWORD flags, bool through_v1)
{
    const DWORD with_focus = DDSCL_MULTITHREADED | DDSCL_FPUSETUP | DDSCL_FPUPRESERVE | DDSCL_ALLOWREBOOT |
                             DDSCL_ALLOWMODEX | DDSCL_SETDEVICEWINDOW | DDSCL_NORMAL | DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN;
    const bool exclusive = (flags & DDSCL_EXCLUSIVE) != 0, was_exclusive = (m_coop_flags & DDSCL_EXCLUSIVE) != 0;

    /* Changing the window sends messages, and a program can call back from its handler */
    if (m_setting_level) return DD_OK;
    if (!(flags & (DDSCL_SETFOCUSWINDOW | DDSCL_NORMAL | DDSCL_EXCLUSIVE))) return DDERR_INVALIDPARAMS;
    if ((flags & DDSCL_CREATEDEVICEWINDOW) && !exclusive) return DDERR_INVALIDPARAMS;
    if (hwnd && !IsWindow(hwnd)) return DDERR_INVALIDPARAMS;
    if ((flags & DDSCL_SETFOCUSWINDOW) && !(flags & DDSCL_CREATEDEVICEWINDOW))
        return (flags & with_focus) ? DDERR_INVALIDPARAMS : SetFocusWindow(hwnd);

    if (exclusive)
    {
        if (!(flags & DDSCL_FULLSCREEN) || !(hwnd || (flags & DDSCL_CREATEDEVICEWINDOW))) return DDERR_INVALIDPARAMS;
        if (flags & DDSCL_CREATEDEVICEWINDOW)
        {
            if (!m_focus_hwnd && !(flags & DDSCL_SETFOCUSWINDOW)) return DDERR_NOFOCUSWINDOW;
            if (!m_device_hwnd) m_device_hwnd = CreateExclusiveWindow();
            if (!m_device_hwnd) return E_FAIL;
            if (flags & DDSCL_SETFOCUSWINDOW)
            {
                if (!hwnd) return DDERR_NOHWND;
                HRESULT hr = SetFocusWindow(hwnd);
                if (FAILED(hr)) return hr;
            }
            hwnd = m_device_hwnd;
        }
    }

    m_setting_level = true;
    UpdateLost();
    if (exclusive ? !was_exclusive || hwnd != m_coop_hwnd : was_exclusive && !through_v1 && !(flags & DDSCL_FULLSCREEN)) LoseSurfaces();
    if (was_exclusive && (!exclusive || hwnd != m_coop_hwnd)) StopWatchingFocus();
    if (!exclusive)
    {
        m_focus_hwnd = NULL;
        if (was_exclusive)
        {
            if (g_exclusive == this) g_exclusive = NULL;
            if (!(flags & DDSCL_NOWINDOWCHANGES) && IsWindow(m_coop_hwnd))
                SetWindowPos(m_coop_hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            if (!through_v1 && !m_level_by_v1 && m_mode_changed)
            {
                if (hwnd && !(flags & DDSCL_NOWINDOWCHANGES))
                {
                    m_coop_hwnd = hwnd;
                    m_coop_flags = flags;
                    EnterExclusive();
                    if (m_watch) m_watch->leaving = true;
                }
                RestoreDisplayModeCore();
                StopWatchingFocus();
            }
        }
        if (m_device_hwnd) DestroyWindow(m_device_hwnd);
        m_device_hwnd = NULL;
    }
    m_level_by_v1 = m_level_by_v1 || through_v1;
    m_coop_hwnd = hwnd;
    m_coop_flags = flags;
    if (exclusive)
    {
        g_exclusive = this;
        EnterExclusive();
        if (m_watch)
        {
            const HWND focus = m_watch->focus;
            m_watch->FitWindow(m_mode_changed);
            if (m_watch->window_changes && IsZoomed(m_coop_hwnd))
                ShowWindow(m_coop_hwnd, SW_SHOWNORMAL);
            if (GetForegroundWindow() != focus) SetForegroundWindow(focus);
        }
    }
    m_setting_level = false;
    return DD_OK;
}

HRESULT DDrawInstance::SetDisplayModeCore(DWORD w, DWORD h, DWORD bpp, DWORD refresh, DWORD)
{
    DWORD screen_w = 0, screen_h = 0;
    if (w == 0 || h == 0 || (bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32))
        return DDERR_UNSUPPORTED;
    if (g_exclusive && g_exclusive != this) return DDERR_NOEXCLUSIVEMODE;
    /* A mode the display lacks is shown on the smallest one that holds it. */
    if (!DDrawFindScreenMode(w, h, &screen_w, &screen_h)) return DDERR_UNSUPPORTED;
    UpdateLost();
    if (w != m_mode_w || h != m_mode_h || bpp != m_mode_bpp) LoseSurfaces();
    if (!ChangeScreenMode(screen_w, screen_h, refresh)) return DDERR_UNSUPPORTED;
    m_screen_w = screen_w;
    m_screen_h = screen_h;
    m_screen_refresh = refresh;
    m_mode_changed = true;
    RefreshDesktopMode();
    m_mode_w = w;
    m_mode_h = h;
    m_mode_bpp = bpp;
    if (refresh > 0) m_mode_refresh = refresh;
    m_metrics_w = GetSystemMetrics(SM_CXSCREEN);
    m_metrics_h = GetSystemMetrics(SM_CYSCREEN);
    if (m_coop_flags & DDSCL_EXCLUSIVE)
    {
        EnterExclusive();
        if (m_watch) m_watch->FitWindow(true);
    }
    return DD_OK;
}
