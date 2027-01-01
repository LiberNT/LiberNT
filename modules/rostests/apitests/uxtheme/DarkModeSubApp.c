/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the dark classes a DarkMode_ sub-application name selects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>

#define HEADER_WIDTH 200
#define HEADER_HEIGHT 24

static HANDLE ActivateCommonControls6(ULONG_PTR *Cookie)
{
    static const char Manifest[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
        "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
        "</dependentAssembly></dependency></assembly>";
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH];
    HANDLE File, ActCtx;
    DWORD Written;

    GetTempPathW(ARRAYSIZE(Path), Path);
    lstrcatW(Path, L"DarkModeSubApp.manifest");
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;
    WriteFile(File, Manifest, sizeof(Manifest) - 1, &Written, NULL);
    CloseHandle(File);

    Context.lpSource = Path;
    ActCtx = CreateActCtxW(&Context);
    DeleteFileW(Path);
    ok(ActCtx != INVALID_HANDLE_VALUE, "CreateActCtx failed with %lu\n", GetLastError());
    if (ActCtx != INVALID_HANDLE_VALUE && !ActivateActCtx(ActCtx, Cookie))
    {
        ok(FALSE, "ActivateActCtx failed with %lu\n", GetLastError());
        ReleaseActCtx(ActCtx);
        return INVALID_HANDLE_VALUE;
    }
    return ActCtx;
}

static LONG HeaderLuma(HWND Parent, LPCWSTR SubApp)
{
    BITMAPINFO Info = { 0 };
    HDITEMW Item = { 0 };
    HBITMAP Bitmap;
    DWORD *Bits;
    HDC Screen, Memory;
    HWND Header;
    HRESULT Hr;
    LONGLONG Sum = 0;
    LONG Count = 0, Luma = -1;
    int X, Y;

    Header = CreateWindowExW(0, WC_HEADERW, NULL, WS_CHILD | WS_VISIBLE | HDS_HORZ,
                             0, 0, HEADER_WIDTH, HEADER_HEIGHT, Parent, NULL, NULL, NULL);
    ok(Header != NULL, "%ls: header not created, error %lu\n", SubApp, GetLastError());
    if (!Header)
        return -1;

    Item.mask = HDI_WIDTH | HDI_FORMAT;
    Item.cxy = HEADER_WIDTH / 2;
    Item.fmt = HDF_LEFT;
    ok(SendMessageW(Header, HDM_INSERTITEMW, 0, (LPARAM)&Item) == 0, "%ls: item not inserted\n", SubApp);
    Hr = SetWindowTheme(Header, SubApp, NULL);
    ok(Hr == S_OK, "%ls: SetWindowTheme hr 0x%08lx\n", SubApp, Hr);
    ok(GetWindowTheme(Header) != NULL, "%ls: the header has no theme\n", SubApp);

    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = HEADER_WIDTH;
    Info.bmiHeader.biHeight = -HEADER_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (Bitmap)
    {
        SelectObject(Memory, Bitmap);
        memset(Bits, 0x80, HEADER_WIDTH * HEADER_HEIGHT * sizeof(DWORD));
        SendMessageW(Header, WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT | PRF_ERASEBKGND);
        GdiFlush();
        for (Y = 4; Y < HEADER_HEIGHT - 4; Y++)
        {
            for (X = 4; X < HEADER_WIDTH - 4; X++)
            {
                DWORD Pixel = Bits[Y * HEADER_WIDTH + X];

                Sum += (((Pixel >> 16) & 0xFF) * 299 + ((Pixel >> 8) & 0xFF) * 587 + (Pixel & 0xFF) * 114) / 1000;
                Count++;
            }
        }
        Luma = (LONG)(Sum / Count);
        DeleteObject(Bitmap);
    }
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    DestroyWindow(Header);
    return Luma;
}

static LONG ButtonLuma(HWND Window, LPCWSTR ClassList)
{
    BITMAPINFO Info = { 0 };
    RECT Rect = { 0, 0, HEADER_WIDTH, HEADER_HEIGHT };
    HBITMAP Bitmap;
    HTHEME Theme;
    DWORD *Bits;
    HDC Screen, Memory;
    HRESULT Hr;
    LONGLONG Sum = 0;
    LONG Count = 0, Luma = -1;
    int X, Y;

    Theme = OpenThemeData(Window, ClassList);
    ok(Theme != NULL, "%ls: OpenThemeData failed, error %lu\n", ClassList, GetLastError());
    if (!Theme)
        return -1;

    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = HEADER_WIDTH;
    Info.bmiHeader.biHeight = -HEADER_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (Bitmap)
    {
        SelectObject(Memory, Bitmap);
        memset(Bits, 0x80, HEADER_WIDTH * HEADER_HEIGHT * sizeof(DWORD));
        Hr = DrawThemeBackground(Theme, Memory, BP_PUSHBUTTON, PBS_NORMAL, &Rect, NULL);
        ok(Hr == S_OK, "%ls: DrawThemeBackground hr 0x%08lx\n", ClassList, Hr);
        GdiFlush();
        for (Y = 4; Y < HEADER_HEIGHT - 4; Y++)
        {
            for (X = 4; X < HEADER_WIDTH - 4; X++)
            {
                DWORD Pixel = Bits[Y * HEADER_WIDTH + X];

                Sum += (((Pixel >> 16) & 0xFF) * 299 + ((Pixel >> 8) & 0xFF) * 587 + (Pixel & 0xFF) * 114) / 1000;
                Count++;
            }
        }
        Luma = (LONG)(Sum / Count);
        DeleteObject(Bitmap);
    }
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    CloseThemeData(Theme);
    return Luma;
}

static const struct
{
    LPCWSTR ClassList;
    BOOL Dark;
} QualifiedButtons[] =
{
    { L"Button", FALSE },
    { L"Explorer::Button", FALSE },
    { L"DarkMode_Explorer::Button", TRUE },
    { L"DarkMode_Explorer::Button;Header", TRUE },
};

static void TestQualifiedButtons(HWND Window)
{
    UINT i;

    for (i = 0; i < ARRAYSIZE(QualifiedButtons); i++)
    {
        LONG Luma = ButtonLuma(Window, QualifiedButtons[i].ClassList);

        trace("%ls luma %ld\n", QualifiedButtons[i].ClassList, Luma);
        if (QualifiedButtons[i].Dark)
            ok(Luma >= 0 && Luma < 96, "%ls is not dark: luma %ld\n", QualifiedButtons[i].ClassList, Luma);
        else
            ok(Luma > 160, "%ls is not light: luma %ld\n", QualifiedButtons[i].ClassList, Luma);
    }
}

START_TEST(DarkModeSubApp)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_LISTVIEW_CLASSES };
    ULONG_PTR Cookie;
    HANDLE ActCtx;
    HWND Parent, Child;
    LONG Light, Dark, Explorer, Button, ButtonHeader, UnknownButton;

    if (!IsThemeActive())
    {
        skip("Theme not active\n");
        return;
    }

    ActCtx = ActivateCommonControls6(&Cookie);
    if (ActCtx == INVALID_HANDLE_VALUE)
        return;
    InitCommonControlsEx(&Controls);

    Parent = CreateWindowExW(0, L"STATIC", L"DarkModeSubApp", WS_OVERLAPPEDWINDOW, 0, 0, 300, 120,
                             NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Parent)
    {
        Light = HeaderLuma(Parent, L"ItemsView");
        Dark = HeaderLuma(Parent, L"DarkMode_ItemsView");
        Explorer = HeaderLuma(Parent, L"DarkMode_Explorer");
        trace("header luma: ItemsView %ld, DarkMode_ItemsView %ld, DarkMode_Explorer %ld\n", Light, Dark, Explorer);
        ok(Light > 160, "the ItemsView header is not light: luma %ld\n", Light);
        ok(Dark >= 0 && Dark < 96, "the DarkMode_ItemsView header is not dark: luma %ld\n", Dark);
        ok(Explorer > 160, "the DarkMode_Explorer header is not light: luma %ld\n", Explorer);

        Child = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD | WS_VISIBLE, 0, 0, HEADER_WIDTH, HEADER_HEIGHT,
                                Parent, NULL, NULL, NULL);
        ok(Child != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
        if (Child)
        {
            ok(SetWindowTheme(Child, L"DarkMode_ItemsView", NULL) == S_OK, "SetWindowTheme failed\n");
            Button = ButtonLuma(Child, L"Button");
            ButtonHeader = ButtonLuma(Child, L"Button;Header");
            UnknownButton = ButtonLuma(Child, L"NoSuchClass;Button");
            trace("DarkMode_ItemsView button luma: Button %ld, Button;Header %ld, NoSuchClass;Button %ld\n",
                  Button, ButtonHeader, UnknownButton);
            ok(Button > 160, "the DarkMode_ItemsView button is not light: luma %ld\n", Button);
            ok(ButtonHeader == Button, "Button;Header drew luma %ld, Button drew %ld\n", ButtonHeader, Button);
            ok(UnknownButton == Button, "NoSuchClass;Button drew luma %ld, Button drew %ld\n", UnknownButton, Button);
            DestroyWindow(Child);
        }
        TestQualifiedButtons(NULL);
        TestQualifiedButtons(Parent);
        DestroyWindow(Parent);
    }

    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
