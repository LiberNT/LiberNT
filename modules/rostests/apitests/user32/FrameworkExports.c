/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for GetIconInfoExW, IsImmersiveProcess and the numbered exports of user32 that frameworks use
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static void CheckIcon(const char *Name, HICON Icon, BOOL IsIcon, DWORD X, DWORD Y, WORD Id, LPCWSTR ModuleName, BOOL Color)
{
    BOOL (WINAPI *pGetIconInfoExW)(HICON, ICONINFOEXW *) = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetIconInfoExW");
    ICONINFOEXW Information;
    LPCWSTR Base;

    FillMemory(&Information, sizeof(Information), 0xcc);
    Information.cbSize = sizeof(Information);
    SetLastError(0xbeef);
    ok(pGetIconInfoExW(Icon, &Information), "%s: error %lu\n", Name, GetLastError());
    ok(Information.fIcon == IsIcon, "%s: icon %d\n", Name, Information.fIcon);
    ok(Information.xHotspot == X && Information.yHotspot == Y, "%s: hot spot %lu,%lu\n", Name, Information.xHotspot,
       Information.yHotspot);
    ok(Information.wResID == Id, "%s: resource %u\n", Name, Information.wResID);
    Base = wcsrchr(Information.szModName, '\\');
    Base = Base ? Base + 1 : Information.szModName;
    ok(!_wcsnicmp(Base, ModuleName, lstrlenW(ModuleName)) && (*ModuleName || !*Base), "%s: module %s\n", Name, wine_dbgstr_w(Base));
    ok(!Information.szResName[0], "%s: resource %s\n", Name, wine_dbgstr_w(Information.szResName));
    ok((Information.hbmColor != NULL) == Color && Information.hbmMask, "%s: bitmaps %p %p\n", Name, Information.hbmColor,
       Information.hbmMask);
    if (Information.hbmColor)
        DeleteObject(Information.hbmColor);
    if (Information.hbmMask)
        DeleteObject(Information.hbmMask);
}

static void TestIcons(void)
{
    BOOL (WINAPI *pGetIconInfoExW)(HICON, ICONINFOEXW *) = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetIconInfoExW");
    static const DWORD Sizes[] = { 0, 4, sizeof(ICONINFOEXW) - 1, sizeof(ICONINFOEXW) + 4 };
    HICON Application = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION), Created;
    ICONINFOEXW Information;
    BYTE Bits[32] = { 0 };
    UINT i;

    ok(pGetIconInfoExW != NULL, "GetIconInfoExW is missing\n");
    if (!pGetIconInfoExW)
        return;

    for (i = 0; i < _countof(Sizes); i++)
    {
        FillMemory(&Information, sizeof(Information), 0xcc);
        Information.cbSize = Sizes[i];
        SetLastError(0xbeef);
        ok(!pGetIconInfoExW(Application, &Information), "size %lu succeeded\n", Sizes[i]);
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "size %lu: error %lu\n", Sizes[i], GetLastError());
        ok(Information.wResID == 0xcccc && Information.szModName[0] == 0xcccc, "size %lu: written\n", Sizes[i]);
    }
    Information.cbSize = sizeof(Information);
    SetLastError(0xbeef);
    ok(!pGetIconInfoExW(NULL, &Information) && GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "error %lu\n", GetLastError());
    ok(!pGetIconInfoExW((HICON)0x1234, &Information) && GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "error %lu\n", GetLastError());

    CheckIcon("application", Application, TRUE, GetSystemMetrics(SM_CXICON) / 2, GetSystemMetrics(SM_CYICON) / 2, 32512, L"USER32", TRUE);
    Created = CreateIcon(NULL, 16, 16, 1, 1, Bits, Bits);
    CheckIcon("created", Created, TRUE, 8, 8, 0, L"", FALSE);
    DestroyIcon(Created);
}

static void CheckImmersive(const char *Name, HANDLE Process, BOOL Valid)
{
    BOOL (WINAPI *pIsImmersiveProcess)(HANDLE) = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsImmersiveProcess");

    SetLastError(0xbeef);
    ok(!pIsImmersiveProcess(Process), "%s is immersive\n", Name);
    ok(GetLastError() == (Valid ? 0xbeef : ERROR_INVALID_PARAMETER), "%s: error %lu\n", Name, GetLastError());
}

static void TestImmersiveProcess(void)
{
    static const struct
    {
        DWORD Access;
        BOOL Valid;
    } Tests[] =
    {
        { PROCESS_QUERY_LIMITED_INFORMATION, TRUE }, { PROCESS_QUERY_INFORMATION, TRUE }, { SYNCHRONIZE, FALSE },
        { PROCESS_VM_READ, FALSE }, { PROCESS_DUP_HANDLE, FALSE }
    };
    HANDLE Handle;
    UINT i;

    if (!GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsImmersiveProcess"))
    {
        ok(FALSE, "IsImmersiveProcess is missing\n");
        return;
    }
    CheckImmersive("this process", GetCurrentProcess(), TRUE);
    CheckImmersive("no process", NULL, FALSE);
    CheckImmersive("a wrong handle", (HANDLE)0x1234, FALSE);
    CheckImmersive("a thread", GetCurrentThread(), FALSE);
    Handle = CreateEventW(NULL, FALSE, FALSE, NULL);
    CheckImmersive("an event", Handle, FALSE);
    CloseHandle(Handle);
    for (i = 0; i < _countof(Tests); i++)
    {
        Handle = OpenProcess(Tests[i].Access, FALSE, GetCurrentProcessId());
        winetest_push_context("access 0x%lx", Tests[i].Access);
        CheckImmersive("a process handle", Handle, Tests[i].Valid);
        winetest_pop_context();
        CloseHandle(Handle);
    }
}

static void TestPointTransform(void)
{
    static const LONG_PTR Valid[] = { -1, -2, -3, -4, -5, 18, 34, 0x6010 };
    static const LONG_PTR Invalid[] = { 0, -6, 17 };
    BOOL (WINAPI *Transform)(POINT *, LONG_PTR, LONG_PTR, HMONITOR);
    HMONITOR Monitor;
    POINT Point = { 100, 200 };
    UINT i, j;

    Transform = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), MAKEINTRESOURCEA(2557));
    ok(Transform != NULL, "ordinal 2557 is missing\n");
    if (!Transform)
        return;
    if (GetDpiForSystem() != 96)
    {
        skip("The system runs at %u dpi\n", GetDpiForSystem());
        return;
    }

    Monitor = MonitorFromPoint(Point, MONITOR_DEFAULTTOPRIMARY);
    for (j = 0; j < 5; j++)
    {
        for (i = 0; i < _countof(Valid); i++)
        {
            Point.x = 100;
            Point.y = 200;
            SetLastError(0xbeef);
            ok(Transform(&Point, Valid[i], Valid[j], Monitor) == TRUE && GetLastError() == 0xbeef, "%Id to %Id: error %lu\n",
               (INT_PTR)Valid[i], (INT_PTR)Valid[j], GetLastError());
            ok(Point.x == 100 && Point.y == 200, "%Id to %Id: %ld,%ld\n", (INT_PTR)Valid[i], (INT_PTR)Valid[j], Point.x, Point.y);
        }
        for (i = 0; i < _countof(Invalid); i++)
        {
            SetLastError(0xbeef);
            ok(!Transform(&Point, Invalid[i], Valid[j], Monitor) && GetLastError() == ERROR_INVALID_PARAMETER,
               "%Id to %Id: error %lu\n", (INT_PTR)Invalid[i], (INT_PTR)Valid[j], GetLastError());
        }
    }
    ok_int(Transform(NULL, -1, -2, Monitor), TRUE);
    ok_int(Transform(&Point, -1, -2, NULL), TRUE);
    ok_int(Transform(&Point, -1, -2, (HMONITOR)0x1234), TRUE);
}

static void TestInputDelegation(void)
{
    HMODULE Module = GetModuleHandleW(L"user32.dll");
    BOOL (WINAPI *RegisterTouchPad)(BOOL) = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(2546));
    LRESULT (WINAPI *Delegate)(ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR);
    LRESULT (WINAPI *HandleDelegated)(ULONG_PTR, ULONG_PTR);
    static const BOOL Values[] = { TRUE, FALSE, 2, TRUE };
    UINT i;

    Delegate = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(2503));
    HandleDelegated = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(2505));
    ok(RegisterTouchPad && Delegate && HandleDelegated, "an export by number is missing: %p %p %p\n", RegisterTouchPad, Delegate,
       HandleDelegated);
    if (!RegisterTouchPad || !Delegate || !HandleDelegated)
        return;

    for (i = 0; i < _countof(Values); i++)
    {
        SetLastError(0xbeef);
        ok(RegisterTouchPad(Values[i]) == TRUE && GetLastError() == 0xbeef, "%d: error %lu\n", Values[i], GetLastError());
    }
    SetLastError(0xbeef);
    ok(Delegate(0, 0, 0, 0, 0, 0) == 0 && GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "error %lu\n", GetLastError());
    SetLastError(0xbeef);
    ok(Delegate(1, 1, 1, 1, 1, 1) == 0 && GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "error %lu\n", GetLastError());
    SetLastError(0xbeef);
    ok(HandleDelegated(0, 0) == 0 && GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    SetLastError(0xbeef);
    ok(HandleDelegated(1, 1) == 0 && GetLastError() == ERROR_ACCESS_DENIED, "error %lu\n", GetLastError());
}

START_TEST(FrameworkExports)
{
    TestIcons();
    TestImmersiveProcess();
    TestPointTransform();
    TestInputDelegation();
}
