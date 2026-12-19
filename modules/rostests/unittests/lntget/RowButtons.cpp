/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the rows, buttons and scroll bars of the lntget catalog window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gui.cpp"

using namespace lntget;

static const int PackageCount = 40;

static CatalogResult *MakeCatalog()
{
    CatalogResult *result = new CatalogResult;

    result->ok = true;
    result->catalog.counts.assign(CategoryCount(), 0);
    result->catalog.counts[0] = PackageCount;
    for (int index = 0; index < PackageCount; ++index)
    {
        GuiPackage package;
        package.utf8Name = "Package " + std::to_string(10 + index);
        package.utf8Id = "Test.Package" + std::to_string(10 + index);
        package.utf8Version = "1.0";
        package.searchKey = AsciiLower(package.utf8Name);
        package.name = WideFromUtf8(package.utf8Name);
        package.id = WideFromUtf8(package.utf8Id);
        package.version = L"1.0";
        package.categories = 1;
        result->catalog.packages.push_back(package);
    }
    return result;
}

#include <apitest.h>

static RECT InList(const CatalogWindow &state, HWND window)
{
    RECT rect = {};

    GetWindowRect(window, &rect);
    MapWindowPoints(nullptr, state.list, reinterpret_cast<POINT *>(&rect), 2);
    return rect;
}

static void CheckRow(CatalogWindow &state, int row)
{
    RECT client = {}, item = {}, painted = {};
    void *bits = nullptr;

    ListView_SetItemState(state.list, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ok(state.selected == row, "row %d: selected %d\n", row, state.selected);
    ok(ListView_GetItemRect(state.list, row, &item, LVIR_BOUNDS) != FALSE, "row %d: no rectangle\n", row);
    ok((GetWindowLongW(state.install, GWL_STYLE) & (WS_VISIBLE | WS_DISABLED)) == WS_VISIBLE, "row %d: no Install button\n", row);

    GetClientRect(state.list, &client);
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = client.right;
    info.bmiHeader.biHeight = -client.bottom;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    ok(dc && bitmap, "row %d: no bitmap\n", row);
    if (!dc || !bitmap)
    {
        DeleteObject(bitmap);
        DeleteDC(dc);
        return;
    }
    HGDIOBJ previous = SelectObject(dc, bitmap);
    SendMessageW(state.list, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);

    const RECT install = InList(state, state.install), download = InList(state, state.download);
    const int line = (install.top + install.bottom) / 2;
    ok(line >= 0 && line < client.bottom && install.right < client.right, "row %d: the Install button is outside the list\n", row);
    painted.left = painted.right = -1;
    for (int x = 0; line >= 0 && line < client.bottom && x < client.right; ++x)
    {
        if (GetPixel(dc, x, line) != state.theme.accent)
            continue;
        if (painted.left < 0)
            painted.left = x;
        painted.right = x + 1;
    }
    ok(painted.left == install.left && painted.right == install.right, "row %d: Install is painted from %ld to %ld, the button is from %ld to %ld\n",
       row, painted.left, painted.right, install.left, install.right);
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);

    const POINT outside[] = {{install.right, line}, {install.left - 1, line}, {download.right, line}, {download.left - 1, line}};
    for (const POINT &point : outside)
    {
        NMITEMACTIVATE click = {};
        click.hdr.hwndFrom = state.list;
        click.hdr.idFrom = IdList;
        click.hdr.code = static_cast<UINT>(NM_CLICK);
        click.iItem = row;
        click.ptAction = point;
        SendMessageW(state.window, WM_NOTIFY, IdList, reinterpret_cast<LPARAM>(&click));
        ok(state.queue.empty(), "row %d: a click at %ld beside the buttons started an operation\n", row, point.x);
    }
}

static bool OpenCatalog(CatalogWindow &state)
{
    const struct
    {
        const wchar_t *name;
        WNDPROC procedure;
    } classes[] = {
        {L"LntGetInfoPane", InfoPaneProc}, {L"LntGetScrollStrip", StripProc}, {L"LntGetDock", DockProc},
        {L"LntGetQueuePage", QueuePageProc}, {L"LntGetHome", HomeProc}, {L"LntGetCatalog", CatalogProc},
    };
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};

    InitCommonControlsEx(&controls);
    state.theme.Create();
    for (const auto &entry : classes)
    {
        WNDCLASSW description = {};
        description.lpfnWndProc = entry.procedure;
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = entry.name;
        ok(RegisterClassW(&description) != 0, "registering %ls failed with %lu\n", entry.name, GetLastError());
    }
    HWND window = CreateWindowExW(0, L"LntGetCatalog", L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 0, 0, state.theme.Px(900),
                                  state.theme.Px(600), nullptr, nullptr, GetModuleHandleW(nullptr), &state);
    ok(window != nullptr, "creating the catalog window failed with %lu\n", GetLastError());
    if (!window)
        return false;

    SendMessageW(window, MessageCatalogReady, 0, reinterpret_cast<LPARAM>(MakeCatalog()));
    ok(state.filtered.size() == static_cast<std::size_t>(PackageCount), "%u rows\n", static_cast<unsigned>(state.filtered.size()));
    return true;
}

static void CloseCatalog(CatalogWindow &state)
{
    MSG message;

    DestroyWindow(state.window);
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        continue;
}

START_TEST(RowButtons)
{
    CatalogWindow state;

    if (!OpenCatalog(state))
        return;
    CheckRow(state, 0);
    CheckRow(state, 2);
    CloseCatalog(state);
}

static void CheckCorner(CatalogWindow &state)
{
    const RECT install = InList(state, state.install);
    std::vector<COLORREF> colors;
    RECT client = {};

    GetClientRect(state.list, &client);
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, client.right, client.bottom);
    ok(dc && bitmap, "no bitmap\n");
    HGDIOBJ previous = SelectObject(dc, bitmap);
    SendMessageW(state.list, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
    for (int y = install.top; y < install.top + 6; ++y)
    {
        for (int x = install.left; x < install.left + 6; ++x)
        {
            const COLORREF color = GetPixel(dc, x, y);
            ok(color != CLR_INVALID, "no pixel at %d, %d\n", x, y);
            if (std::find(colors.begin(), colors.end(), color) == colors.end())
                colors.push_back(color);
        }
    }
    ok(colors.size() > 3, "the corner of the Install button has %u colors, so its edge is not smooth\n",
       static_cast<unsigned>(colors.size()));
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
}

static void CheckNativeBarHidden(HWND window, const char *name)
{
    RECT region = {}, client = {};
    const int type = GetWindowRgnBox(window, &region);

    GetClientRect(window, &client);
    ok(type == SIMPLEREGION, "%s: the window region is %d\n", name, type);
    ok(type != SIMPLEREGION || region.right <= client.right, "%s: the system scroll bar shows, region to %ld, client to %ld\n",
       name, region.right, client.right);
}

static HWND FindBarOf(CatalogWindow &state, HWND target)
{
    RECT rect = {}, bar = {};
    HWND found = nullptr;

    GetWindowRect(target, &rect);
    for (HWND child = nullptr; (child = FindWindowExW(state.window, child, L"LntGetScrollStrip", nullptr)) != nullptr;)
    {
        GetWindowRect(child, &bar);
        if ((GetWindowLongW(child, GWL_STYLE) & WS_VISIBLE) && bar.top == rect.top && bar.left > rect.left)
            found = child;
    }
    return found;
}

START_TEST(CatalogLook)
{
    CatalogWindow state;
    SCROLLINFO scroll = {sizeof(scroll), SIF_ALL};
    RECT client = {};

    if (!OpenCatalog(state))
        return;
    ListView_SetItemState(state.list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    CheckCorner(state);
    CheckNativeBarHidden(state.list, "packages");
    CheckNativeBarHidden(state.cats, "categories");

    HWND bar = FindBarOf(state, state.list);
    ok(bar != nullptr, "the package list has no scroll bar\n");
    if (bar)
    {
        GetClientRect(bar, &client);
        SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(client.right / 2, client.bottom - 2));
        SendMessageW(bar, WM_LBUTTONUP, 0, MAKELPARAM(client.right / 2, client.bottom - 2));
        ok(GetScrollInfo(state.list, SB_VERT, &scroll), "GetScrollInfo failed with %lu\n", GetLastError());
        ok(scroll.nPos == std::max(1, static_cast<int>(scroll.nPage) - 1), "a click below the thumb scrolls to %d, the page is %u\n",
           scroll.nPos, scroll.nPage);
        SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(client.right / 2, 2));
        SendMessageW(bar, WM_LBUTTONUP, 0, MAKELPARAM(client.right / 2, 2));
        ok(GetScrollInfo(state.list, SB_VERT, &scroll), "GetScrollInfo failed with %lu\n", GetLastError());
        ok(scroll.nPos == 0, "a click above the thumb scrolls to %d\n", scroll.nPos);

        SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(client.right / 2, 6));
        SendMessageW(bar, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(client.right / 2, client.bottom + 100));
        SendMessageW(bar, WM_LBUTTONUP, 0, MAKELPARAM(client.right / 2, client.bottom + 100));
        ok(GetScrollInfo(state.list, SB_VERT, &scroll), "GetScrollInfo failed with %lu\n", GetLastError());
        ok(scroll.nPos == scroll.nMax - scroll.nMin + 1 - static_cast<int>(scroll.nPage),
           "dragging to the end scrolls to %d of %d, the page is %u\n", scroll.nPos, scroll.nMax, scroll.nPage);
    }
    CloseCatalog(state);
}
