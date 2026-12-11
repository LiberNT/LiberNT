/*
 * PROJECT:     LiberNT shell32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desktop wallpaper, position and slideshow object
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include "precomp.h"

#define DESKTOP_KEY L"Control Panel\\Desktop"
#define PERSONALIZATION_KEY L"Software\\LiberNT\\Personalization"
#define SLIDESHOW_KEY L"Control Panel\\Personalization\\Desktop Slideshow"
#define SLIDESHOW_TICK_DEFAULT (30 * 60 * 1000)

struct WALLPAPER_POSITION_STYLE
{
    DESKTOP_WALLPAPER_POSITION Position;
    LPCWSTR Style;
    LPCWSTR Tile;
};

static const WALLPAPER_POSITION_STYLE PositionStyles[] =
{
    { DWPOS_CENTER, L"0", L"0" },
    { DWPOS_TILE, L"0", L"1" },
    { DWPOS_STRETCH, L"2", L"0" },
    { DWPOS_FIT, L"6", L"0" },
    { DWPOS_FILL, L"10", L"0" },
    { DWPOS_SPAN, L"22", L"0" },
};

static HRESULT
CopyString(LPCWSTR text, LPWSTR *copy)
{
    SIZE_T size = (wcslen(text) + 1) * sizeof(WCHAR);

    *copy = (LPWSTR)CoTaskMemAlloc(size);
    if (!*copy)
        return E_OUTOFMEMORY;
    CopyMemory(*copy, text, size);
    return S_OK;
}

static CStringW
ReadText(LPCWSTR key, LPCWSTR name)
{
    WCHAR value[MAX_PATH] = L"";
    DWORD size = sizeof(value);

    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, NULL, value, &size) != ERROR_SUCCESS)
        value[0] = UNICODE_NULL;
    return value;
}

static DWORD
ReadNumber(LPCWSTR key, LPCWSTR name, DWORD fallback)
{
    DWORD value = fallback, size = sizeof(value);

    if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, NULL, &value, &size) != ERROR_SUCCESS)
        value = fallback;
    return value;
}

static HRESULT
WriteNumber(LPCWSTR key, LPCWSTR name, DWORD value)
{
    return HRESULT_FROM_WIN32(RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_DWORD, &value, sizeof(value)));
}

static BOOL
IsImageFile(LPCWSTR path)
{
    static const LPCWSTR Extensions[] = { L".jpg", L".jpeg", L".png", L".bmp", L".dib", L".gif", L".tif", L".tiff" };
    LPCWSTR extension = PathFindExtensionW(path);

    for (UINT i = 0; i < _countof(Extensions); i++)
    {
        if (!_wcsicmp(extension, Extensions[i]))
            return TRUE;
    }
    return FALSE;
}

static void
CollectImages(LPCWSTR folder, CAtlArray<CStringW> &images)
{
    WIN32_FIND_DATAW data;
    CStringW pattern(folder);
    HANDLE find;

    pattern += L"\\*";
    find = FindFirstFileW(pattern, &data);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        CStringW path(folder);

        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        path += L"\\";
        path += data.cFileName;
        if (IsImageFile(path))
            images.Add(path);
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

static void
SortImages(CAtlArray<CStringW> &images)
{
    for (SIZE_T i = 1; i < images.GetCount(); i++)
    {
        for (SIZE_T j = i; j > 0 && _wcsicmp(images[j - 1], images[j]) > 0; j--)
        {
            CStringW swap = images[j - 1];

            images[j - 1] = images[j];
            images[j] = swap;
        }
    }
}

static BOOL
ReadSlideshow(CAtlArray<CStringW> &sources)
{
    HKEY key;
    DWORD type, size = 0;
    LPWSTR list, entry;

    sources.SetCount(0);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, PERSONALIZATION_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return FALSE;
    if (RegQueryValueExW(key, L"Slideshow", NULL, &type, NULL, &size) != ERROR_SUCCESS || type != REG_MULTI_SZ ||
        size < 2 * sizeof(WCHAR))
    {
        RegCloseKey(key);
        return FALSE;
    }
    list = (LPWSTR)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size + 2 * sizeof(WCHAR));
    if (list && RegQueryValueExW(key, L"Slideshow", NULL, &type, (LPBYTE)list, &size) == ERROR_SUCCESS)
    {
        for (entry = list; *entry; entry += wcslen(entry) + 1)
            sources.Add(entry);
    }
    HeapFree(GetProcessHeap(), 0, list);
    RegCloseKey(key);
    return sources.GetCount() != 0;
}

static void
SlideshowImages(const CAtlArray<CStringW> &sources, CAtlArray<CStringW> &images)
{
    images.SetCount(0);
    for (SIZE_T i = 0; i < sources.GetCount(); i++)
    {
        DWORD attributes = GetFileAttributesW(sources[i]);

        if (attributes == INVALID_FILE_ATTRIBUTES)
            continue;
        if (attributes & FILE_ATTRIBUTE_DIRECTORY)
            CollectImages(sources[i], images);
        else if (IsImageFile(sources[i]))
            images.Add(sources[i]);
    }
    SortImages(images);
}

static void
ClearSlideshow()
{
    RegDeleteKeyValueW(HKEY_CURRENT_USER, PERSONALIZATION_KEY, L"Slideshow");
}

HRESULT
CDesktopWallpaper::FindMonitor(LPCWSTR monitorID, RECT *rc)
{
    UINT count = 0;

    if (rc)
        SetRectEmpty(rc);
    if (FAILED(GetMonitorDevicePathCount(&count)))
        return E_FAIL;
    for (UINT i = 0; i < count; i++)
    {
        LPWSTR id = NULL;
        BOOL same;

        if (FAILED(GetMonitorDevicePathAt(i, &id)))
            continue;
        same = !_wcsicmp(id, monitorID);
        CoTaskMemFree(id);
        if (!same)
            continue;
        if (rc)
        {
            DISPLAY_DEVICEW adapter = { sizeof(adapter) };
            DEVMODEW mode;
            UINT seen = 0;

            ZeroMemory(&mode, sizeof(mode));
            mode.dmSize = sizeof(mode);
            for (DWORD a = 0; EnumDisplayDevicesW(NULL, a, &adapter, 0); a++)
            {
                if (!(adapter.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
                    continue;
                if (seen++ == i && EnumDisplaySettingsW(adapter.DeviceName, ENUM_CURRENT_SETTINGS, &mode))
                    SetRect(rc, mode.dmPosition.x, mode.dmPosition.y, mode.dmPosition.x + (LONG)mode.dmPelsWidth,
                            mode.dmPosition.y + (LONG)mode.dmPelsHeight);
            }
        }
        return S_OK;
    }
    return HRESULT_FROM_WIN32(ERROR_INVALID_PARAMETER);
}

HRESULT
CDesktopWallpaper::ApplyWallpaper(LPCWSTR path, BOOL persist)
{
    if (!SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)path,
                               (persist ? SPIF_UPDATEINIFILE : 0) | SPIF_SENDCHANGE))
        return HRESULT_FROM_WIN32(GetLastError());
    return S_OK;
}

STDMETHODIMP
CDesktopWallpaper::SetWallpaper(LPCWSTR monitorID, LPCWSTR wallpaper)
{
    HRESULT hr;

    if (!wallpaper)
        return E_POINTER;
    if (monitorID && FAILED(hr = FindMonitor(monitorID, NULL)))
        return hr;
    ClearSlideshow();
    WriteNumber(PERSONALIZATION_KEY, L"SlideshowEnabled", 1);
    return ApplyWallpaper(wallpaper, TRUE);
}

STDMETHODIMP
CDesktopWallpaper::GetWallpaper(LPCWSTR monitorID, LPWSTR *wallpaper)
{
    WCHAR path[MAX_PATH] = L"";
    CAtlArray<CStringW> sources;
    HRESULT hr;

    if (!wallpaper)
        return E_POINTER;
    *wallpaper = NULL;
    if (monitorID && FAILED(hr = FindMonitor(monitorID, NULL)))
        return hr;
    if (!monitorID && ReadSlideshow(sources))
    {
        hr = CopyString(L"", wallpaper);
        return SUCCEEDED(hr) ? S_FALSE : hr;
    }
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(path), path, 0);
    return CopyString(path, wallpaper);
}

STDMETHODIMP
CDesktopWallpaper::GetMonitorDevicePathAt(UINT monitorIndex, LPWSTR *monitorID)
{
    DISPLAY_DEVICEW adapter = { sizeof(adapter) };
    UINT seen = 0;

    if (!monitorID)
        return E_POINTER;
    *monitorID = NULL;
    for (DWORD a = 0; EnumDisplayDevicesW(NULL, a, &adapter, 0); a++)
    {
        DISPLAY_DEVICEW monitor = { sizeof(monitor) };

        if (!(adapter.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        if (seen++ != monitorIndex)
            continue;
        if (EnumDisplayDevicesW(adapter.DeviceName, 0, &monitor, EDD_GET_DEVICE_INTERFACE_NAME) && monitor.DeviceID[0])
            return CopyString(monitor.DeviceID, monitorID);
        return CopyString(adapter.DeviceName, monitorID);
    }
    return HRESULT_FROM_WIN32(ERROR_INVALID_INDEX);
}

STDMETHODIMP
CDesktopWallpaper::GetMonitorDevicePathCount(UINT *count)
{
    DISPLAY_DEVICEW adapter = { sizeof(adapter) };

    if (!count)
        return E_POINTER;
    *count = 0;
    for (DWORD a = 0; EnumDisplayDevicesW(NULL, a, &adapter, 0); a++)
    {
        if (adapter.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
            (*count)++;
    }
    return S_OK;
}

STDMETHODIMP
CDesktopWallpaper::GetMonitorRECT(LPCWSTR monitorID, RECT *displayRect)
{
    if (!monitorID || !displayRect)
        return E_POINTER;
    return FindMonitor(monitorID, displayRect);
}

STDMETHODIMP
CDesktopWallpaper::SetBackgroundColor(COLORREF color)
{
    INT element = COLOR_BACKGROUND;
    WCHAR value[32];

    if (!SetSysColors(1, &element, &color))
        return HRESULT_FROM_WIN32(GetLastError());
    StringCchPrintfW(value, _countof(value), L"%u %u %u", GetRValue(color), GetGValue(color), GetBValue(color));
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Control Panel\\Colors", L"Background", REG_SZ, value,
                    (DWORD)((wcslen(value) + 1) * sizeof(WCHAR)));
    return S_OK;
}

STDMETHODIMP
CDesktopWallpaper::GetBackgroundColor(COLORREF *color)
{
    if (!color)
        return E_POINTER;
    *color = GetSysColor(COLOR_BACKGROUND);
    return S_OK;
}

STDMETHODIMP
CDesktopWallpaper::SetPosition(DESKTOP_WALLPAPER_POSITION position)
{
    WCHAR path[MAX_PATH] = L"";

    for (UINT i = 0; i < _countof(PositionStyles); i++)
    {
        if (PositionStyles[i].Position != position)
            continue;
        RegSetKeyValueW(HKEY_CURRENT_USER, DESKTOP_KEY, L"WallpaperStyle", REG_SZ, PositionStyles[i].Style,
                        (DWORD)((wcslen(PositionStyles[i].Style) + 1) * sizeof(WCHAR)));
        RegSetKeyValueW(HKEY_CURRENT_USER, DESKTOP_KEY, L"TileWallpaper", REG_SZ, PositionStyles[i].Tile,
                        (DWORD)((wcslen(PositionStyles[i].Tile) + 1) * sizeof(WCHAR)));
        SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(path), path, 0);
        return ApplyWallpaper(path, FALSE);
    }
    return E_INVALIDARG;
}

STDMETHODIMP
CDesktopWallpaper::GetPosition(DESKTOP_WALLPAPER_POSITION *position)
{
    CStringW style = ReadText(DESKTOP_KEY, L"WallpaperStyle"), tile = ReadText(DESKTOP_KEY, L"TileWallpaper");

    if (!position)
        return E_POINTER;
    if (style.IsEmpty())
        style = L"0";
    if (tile.IsEmpty())
        tile = L"0";
    *position = DWPOS_CENTER;
    for (UINT i = 0; i < _countof(PositionStyles); i++)
    {
        if (style == PositionStyles[i].Style && tile == PositionStyles[i].Tile)
            *position = PositionStyles[i].Position;
    }
    return S_OK;
}

STDMETHODIMP
CDesktopWallpaper::SetSlideshow(IShellItemArray *items)
{
    CAtlArray<CStringW> sources, images;
    CStringW list, folder;
    DWORD count = 0;
    HRESULT hr;

    if (!items)
        return E_POINTER;
    hr = items->GetCount(&count);
    if (FAILED(hr))
        return hr;
    if (!count)
        return E_INVALIDARG;
    for (DWORD i = 0; i < count; i++)
    {
        CComPtr<IShellItem> item;
        LPWSTR path = NULL;
        WCHAR parent[MAX_PATH];

        hr = items->GetItemAt(i, &item);
        if (SUCCEEDED(hr))
            hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
        if (FAILED(hr))
            return hr;
        StringCchCopyW(parent, _countof(parent), path);
        PathRemoveFileSpecW(parent);
        if (count > 1 && i && _wcsicmp(parent, folder))
        {
            CoTaskMemFree(path);
            return E_INVALIDARG;
        }
        folder = parent;
        sources.Add(path);
        CoTaskMemFree(path);
    }
    if (count == 1 && !(GetFileAttributesW(sources[0]) & FILE_ATTRIBUTE_DIRECTORY))
        return E_INVALIDARG;
    SlideshowImages(sources, images);
    if (!images.GetCount())
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    for (SIZE_T i = 0; i < sources.GetCount(); i++)
    {
        list += sources[i];
        list += L'|';
    }
    list += L'|';
    list.Replace(L'|', UNICODE_NULL);
    hr = HRESULT_FROM_WIN32(RegSetKeyValueW(HKEY_CURRENT_USER, PERSONALIZATION_KEY, L"Slideshow", REG_MULTI_SZ,
                                            (LPCWSTR)list, (DWORD)(list.GetLength() * sizeof(WCHAR))));
    if (FAILED(hr))
        return hr;
    WriteNumber(PERSONALIZATION_KEY, L"SlideshowEnabled", 1);
    return ApplyWallpaper(images[0], TRUE);
}

STDMETHODIMP
CDesktopWallpaper::GetSlideshow(IShellItemArray **items)
{
    CAtlArray<CStringW> sources;
    CAtlArray<PIDLIST_ABSOLUTE> pidls;
    HRESULT hr = S_OK;

    if (!items)
        return E_POINTER;
    *items = NULL;
    ReadSlideshow(sources);
    for (SIZE_T i = 0; i < sources.GetCount() && SUCCEEDED(hr); i++)
    {
        PIDLIST_ABSOLUTE pidl = NULL;

        hr = SHParseDisplayName(sources[i], NULL, &pidl, 0, NULL);
        if (SUCCEEDED(hr))
            pidls.Add(pidl);
    }
    if (SUCCEEDED(hr))
        hr = SHCreateShellItemArrayFromIDLists((UINT)pidls.GetCount(), (PCIDLIST_ABSOLUTE_ARRAY)pidls.GetData(), items);
    for (SIZE_T i = 0; i < pidls.GetCount(); i++)
        ILFree(pidls[i]);
    return hr;
}

STDMETHODIMP
CDesktopWallpaper::SetSlideshowOptions(DESKTOP_SLIDESHOW_OPTIONS options, UINT slideshowTick)
{
    HRESULT hr;

    if (options & ~DSO_SHUFFLEIMAGES)
        return E_INVALIDARG;
    hr = WriteNumber(SLIDESHOW_KEY, L"Shuffle", (options & DSO_SHUFFLEIMAGES) ? 1 : 0);
    if (SUCCEEDED(hr))
        hr = WriteNumber(SLIDESHOW_KEY, L"Interval", slideshowTick);
    if (SUCCEEDED(hr))
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETDESKWALLPAPER, 0, SMTO_ABORTIFHUNG, 1000, NULL);
    return hr;
}

STDMETHODIMP
CDesktopWallpaper::GetSlideshowOptions(DESKTOP_SLIDESHOW_OPTIONS *options, UINT *slideshowTick)
{
    if (!options || !slideshowTick)
        return E_POINTER;
    *options = ReadNumber(SLIDESHOW_KEY, L"Shuffle", 0) ? DSO_SHUFFLEIMAGES : (DESKTOP_SLIDESHOW_OPTIONS)0;
    *slideshowTick = ReadNumber(SLIDESHOW_KEY, L"Interval", SLIDESHOW_TICK_DEFAULT);
    return S_OK;
}

STDMETHODIMP
CDesktopWallpaper::AdvanceSlideshow(LPCWSTR monitorID, DESKTOP_SLIDESHOW_DIRECTION direction)
{
    CAtlArray<CStringW> sources, images;
    WCHAR path[MAX_PATH] = L"";
    SIZE_T count, next;
    HRESULT hr;

    if (direction != DSD_FORWARD && direction != DSD_BACKWARD)
        return E_INVALIDARG;
    if (monitorID && FAILED(hr = FindMonitor(monitorID, NULL)))
        return hr;
    if (!ReadSlideshow(sources))
        return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
    SlideshowImages(sources, images);
    count = images.GetCount();
    if (!count)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(path), path, 0);
    for (next = 0; next < count && _wcsicmp(images[next], path); next++)
        ;
    if (next == count)
        next = direction == DSD_FORWARD ? 0 : count - 1;
    else if (ReadNumber(SLIDESHOW_KEY, L"Shuffle", 0) && count > 1)
        next = (next + 1 + (SIZE_T)GetTickCount() % (count - 1)) % count;
    else
        next = direction == DSD_FORWARD ? (next + 1) % count : (next + count - 1) % count;
    return ApplyWallpaper(images[next], TRUE);
}

STDMETHODIMP
CDesktopWallpaper::GetStatus(DESKTOP_SLIDESHOW_STATE *state)
{
    CAtlArray<CStringW> sources;

    if (!state)
        return E_POINTER;
    *state = (DESKTOP_SLIDESHOW_STATE)0;
    if (ReadNumber(PERSONALIZATION_KEY, L"SlideshowEnabled", 1))
        *state |= DSS_ENABLED;
    if (ReadSlideshow(sources))
        *state |= DSS_SLIDESHOW;
    if (GetSystemMetrics(SM_REMOTESESSION))
        *state |= DSS_DISABLED_BY_REMOTE_SESSION;
    return S_OK;
}

STDMETHODIMP
CDesktopWallpaper::Enable(BOOL enable)
{
    WCHAR path[MAX_PATH] = L"";
    DWORD size = sizeof(path);
    HRESULT hr = WriteNumber(PERSONALIZATION_KEY, L"SlideshowEnabled", enable ? 1 : 0);

    if (FAILED(hr))
        return hr;
    if (!enable)
        return ApplyWallpaper(L"", FALSE);
    RegGetValueW(HKEY_CURRENT_USER, DESKTOP_KEY, L"Wallpaper", RRF_RT_REG_SZ, NULL, path, &size);
    return ApplyWallpaper(path, FALSE);
}
