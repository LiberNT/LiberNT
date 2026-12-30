/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the data Shell_NotifyIcon sends to the taskbar window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>

#define PAYLOAD_SIZE 1484
#define NID_SIZE 956
#define NID_OFFSET 8
#define PATH_OFFSET (NID_OFFSET + NID_SIZE)

static BYTE g_Payload[2048];
static ULONG_PTR g_Kind;
static DWORD g_Size;
static WPARAM g_Sender;
static LONG g_Count;

static LRESULT CALLBACK TrayProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_COPYDATA)
    {
        const COPYDATASTRUCT *pData = (const COPYDATASTRUCT *)lParam;
        g_Kind = pData->dwData;
        g_Size = pData->cbData;
        g_Sender = wParam;
        g_Count++;
        ZeroMemory(g_Payload, sizeof(g_Payload));
        CopyMemory(g_Payload, pData->lpData, min(pData->cbData, sizeof(g_Payload)));
        return TRUE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static DWORD PayloadDword(DWORD Offset)
{
    return *(DWORD *)(g_Payload + Offset);
}

static const WCHAR *PayloadString(DWORD Offset)
{
    return (const WCHAR *)(g_Payload + Offset);
}

static BOOL Send(DWORD Message, NOTIFYICONDATAW *pnid)
{
    g_Count = 0;
    g_Size = 0;
    return Shell_NotifyIconW(Message, pnid);
}

static void CheckHeader(BOOL Result, DWORD Message, HWND hwndOwner, const char *What)
{
    ok(Result, "%s: Shell_NotifyIconW failed\n", What);
    ok(g_Count == 1, "%s: %ld WM_COPYDATA messages\n", What, g_Count);
    ok(g_Kind == 1, "%s: dwData %lu\n", What, (ULONG)g_Kind);
    ok(g_Size == PAYLOAD_SIZE, "%s: cbData %lu\n", What, g_Size);
    ok(g_Sender == (WPARAM)hwndOwner, "%s: wParam %Ix\n", What, g_Sender);
    ok(PayloadDword(0) == 0x34753423, "%s: signature 0x%08lx\n", What, PayloadDword(0));
    ok(PayloadDword(4) == Message, "%s: message %lu\n", What, PayloadDword(4));
    ok(PayloadDword(NID_OFFSET) == NID_SIZE, "%s: cbSize %lu\n", What, PayloadDword(NID_OFFSET));
}

static DWORD WINAPI TrayThread(void *Parameter)
{
    WCHAR exePath[MAX_PATH];
    WNDCLASSW wc = { 0 };
    NOTIFYICONDATAW nid;
    HWND hwndTray = NULL, hwndOwner = NULL;
    HDESK hDesk, hOriginal = GetThreadDesktop(GetCurrentThreadId());
    BOOL ret;

    hDesk = CreateDesktopW(L"ShellNotifyIconData", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(hDesk != NULL, "CreateDesktop error %lu\n", GetLastError());
    if (!hDesk)
        return 0;
    if (!SetThreadDesktop(hDesk))
    {
        ok(0, "SetThreadDesktop error %lu\n", GetLastError());
        CloseDesktop(hDesk);
        return 0;
    }

    wc.lpfnWndProc = TrayProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"Shell_TrayWnd";
    ok(RegisterClassW(&wc) != 0, "RegisterClass error %lu\n", GetLastError());
    hwndTray = CreateWindowExW(0, L"Shell_TrayWnd", NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL, wc.hInstance, NULL);
    hwndOwner = CreateWindowExW(0, L"STATIC", L"owner", WS_POPUP, 0, 0, 1, 1, NULL, NULL, wc.hInstance, NULL);
    ok(hwndTray && hwndOwner, "CreateWindow error %lu\n", GetLastError());
    if (!hwndTray || !hwndOwner)
        goto cleanup;
    if (FindWindowW(L"Shell_TrayWnd", NULL) != hwndTray)
    {
        ok(0, "the test taskbar window is not found\n");
        goto cleanup;
    }
    if (!GetModuleFileNameW(NULL, exePath, _countof(exePath)))
    {
        ok(0, "GetModuleFileName error %lu\n", GetLastError());
        goto cleanup;
    }

    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwndOwner;
    nid.uID = 0x1234;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_GUID;
    nid.uCallbackMessage = WM_APP + 5;
    nid.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_WARNING);
    lstrcpyW(nid.szTip, L"tip");
    nid.guidItem.Data1 = 0xA1B2C3D4;
    ret = Send(NIM_ADD, &nid);
    CheckHeader(ret, NIM_ADD, hwndOwner, "NIM_ADD");
    ok(PayloadDword(NID_OFFSET + 4) == HandleToUlong(hwndOwner), "NIM_ADD: hWnd 0x%08lx\n", PayloadDword(NID_OFFSET + 4));
    ok(PayloadDword(NID_OFFSET + 8) == 0x1234, "NIM_ADD: uID 0x%lx\n", PayloadDword(NID_OFFSET + 8));
    ok(PayloadDword(NID_OFFSET + 12) == nid.uFlags, "NIM_ADD: uFlags 0x%lx\n", PayloadDword(NID_OFFSET + 12));
    ok(PayloadDword(NID_OFFSET + 16) == WM_APP + 5, "NIM_ADD: uCallbackMessage 0x%lx\n", PayloadDword(NID_OFFSET + 16));
    ok(PayloadDword(NID_OFFSET + 20) == HandleToUlong(nid.hIcon), "NIM_ADD: hIcon 0x%08lx\n", PayloadDword(NID_OFFSET + 20));
    ok(!lstrcmpW(PayloadString(NID_OFFSET + 24), L"tip"), "NIM_ADD: szTip '%ls'\n", PayloadString(NID_OFFSET + 24));
    ok(PayloadDword(NID_OFFSET + 936) == 0xA1B2C3D4, "NIM_ADD: guidItem 0x%08lx\n", PayloadDword(NID_OFFSET + 936));
    ok(!lstrcmpiW(PayloadString(PATH_OFFSET), exePath), "NIM_ADD: path '%ls', expected '%ls'\n", PayloadString(PATH_OFFSET), exePath);

    nid.uFlags = NIF_TIP;
    lstrcpyW(nid.szTip, L"two");
    ret = Send(NIM_MODIFY, &nid);
    CheckHeader(ret, NIM_MODIFY, hwndOwner, "NIM_MODIFY");
    ok(!lstrcmpW(PayloadString(NID_OFFSET + 24), L"two"), "NIM_MODIFY: szTip '%ls'\n", PayloadString(NID_OFFSET + 24));
    ok(PayloadString(PATH_OFFSET)[0] == 0, "NIM_MODIFY: path '%ls'\n", PayloadString(PATH_OFFSET));

    nid.uVersion = NOTIFYICON_VERSION_4;
    ret = Send(NIM_SETVERSION, &nid);
    CheckHeader(ret, NIM_SETVERSION, hwndOwner, "NIM_SETVERSION");
    ok(PayloadDword(NID_OFFSET + 800) == NOTIFYICON_VERSION_4, "NIM_SETVERSION: uVersion %lu\n", PayloadDword(NID_OFFSET + 800));

    ret = Send(NIM_DELETE, &nid);
    CheckHeader(ret, NIM_DELETE, hwndOwner, "NIM_DELETE");
    ok(PayloadDword(NID_OFFSET + 8) == 0x1234, "NIM_DELETE: uID 0x%lx\n", PayloadDword(NID_OFFSET + 8));

    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = NOTIFYICONDATAW_V1_SIZE;
    nid.hWnd = hwndOwner;
    nid.uID = 7;
    nid.uFlags = NIF_TIP;
    lstrcpyW(nid.szTip, L"v1");
    ret = Send(NIM_ADD, &nid);
    CheckHeader(ret, NIM_ADD, hwndOwner, "V1 NIM_ADD");
    ok(PayloadDword(NID_OFFSET + 4) == HandleToUlong(hwndOwner), "V1 NIM_ADD: hWnd 0x%08lx\n", PayloadDword(NID_OFFSET + 4));
    ok(PayloadDword(NID_OFFSET + 8) == 7, "V1 NIM_ADD: uID %lu\n", PayloadDword(NID_OFFSET + 8));
    ok(!lstrcmpW(PayloadString(NID_OFFSET + 24), L"v1"), "V1 NIM_ADD: szTip '%ls'\n", PayloadString(NID_OFFSET + 24));
    Send(NIM_DELETE, &nid);

cleanup:
    if (hwndOwner)
        DestroyWindow(hwndOwner);
    if (hwndTray)
        DestroyWindow(hwndTray);
    UnregisterClassW(L"Shell_TrayWnd", wc.hInstance);
    ok(SetThreadDesktop(hOriginal), "restoring the thread desktop failed with %lu\n", GetLastError());
    ok(CloseDesktop(hDesk), "CloseDesktop error %lu\n", GetLastError());
    return 0;
}

START_TEST(ShellNotifyIconData)
{
    HANDLE hThread = CreateThread(NULL, 0, TrayThread, NULL, 0, NULL);

    ok(hThread != NULL, "CreateThread error %lu\n", GetLastError());
    if (!hThread)
        return;
    WaitForSingleObject(hThread, INFINITE);
    CloseHandle(hThread);
}
