/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the volume flyout shows no applications and chooses the output from its name
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>

#define TWM_SHOWVOLUMEFLYOUT (WM_USER + 270)
#define OUTPUT_KEY           L"Software\\Wine\\Drivers\\wdmaud.drv"
#define OUTPUT_VALUE         L"DefaultOutput"
#define HANG_GUARD           15000
#define FLYOUT_HEIGHT        114

static int g_Dpi = 96;

static LPARAM
FlyoutPoint(LONG X, LONG Y)
{
    return MAKELPARAM(MulDiv(X, g_Dpi, 96), MulDiv(Y, g_Dpi, 96));
}

static LONG
FlyoutHeight(HWND Flyout)
{
    RECT Rect = { 0 };

    ok(GetWindowRect(Flyout, &Rect), "The volume flyout is gone\n");
    return Rect.bottom - Rect.top;
}

static VOID
ClickMute(HWND Flyout)
{
    LPARAM Point = FlyoutPoint(25, 50);

    SendMessageW(Flyout, WM_LBUTTONDOWN, MK_LBUTTON, Point);
    SendMessageW(Flyout, WM_LBUTTONUP, 0, Point);
}

static BOOL
CopyDeviceId(IMMDevice *Device, PWSTR Buffer, DWORD Count)
{
    PWSTR Id = NULL;
    BOOL Copied = FALSE;

    if (SUCCEEDED(IMMDevice_GetId(Device, &Id)) && (DWORD)lstrlenW(Id) < Count)
    {
        lstrcpynW(Buffer, Id, Count);
        Copied = TRUE;
    }
    CoTaskMemFree(Id);
    IMMDevice_Release(Device);
    return Copied;
}

static BOOL
GetDefaultId(IMMDeviceEnumerator *Enumerator, PWSTR Buffer, DWORD Count)
{
    IMMDevice *Device;

    return SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eMultimedia, &Device)) &&
           CopyDeviceId(Device, Buffer, Count);
}

static IAudioClient *
OpenAppSession(IMMDeviceEnumerator *Enumerator)
{
    IMMDevice *Device = NULL;
    IAudioClient *Client = NULL;
    WAVEFORMATEX *Format = NULL;
    HRESULT hr;

    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eMultimedia, &Device);
    if (SUCCEEDED(hr))
        hr = IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&Client);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetMixFormat(Client, &Format);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, Format, NULL);
    CoTaskMemFree(Format);
    if (Device)
        IMMDevice_Release(Device);
    if (FAILED(hr) && Client)
    {
        IAudioClient_Release(Client);
        Client = NULL;
    }
    return Client;
}

static UINT
CountAppSessions(IMMDeviceEnumerator *Enumerator)
{
    IAudioSessionEnumerator *Sessions = NULL;
    IAudioSessionManager2 *Manager = NULL;
    IMMDevice *Device = NULL;
    int Count = 0;

    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eMultimedia, &Device)) &&
        SUCCEEDED(IMMDevice_Activate(Device, &IID_IAudioSessionManager2, CLSCTX_INPROC_SERVER, NULL, (void **)&Manager)) &&
        SUCCEEDED(IAudioSessionManager2_GetSessionEnumerator(Manager, &Sessions)))
    {
        IAudioSessionEnumerator_GetCount(Sessions, &Count);
    }
    if (Sessions)
        IAudioSessionEnumerator_Release(Sessions);
    if (Manager)
        IAudioSessionManager2_Release(Manager);
    if (Device)
        IMMDevice_Release(Device);
    return Count;
}

static VOID
TestChooseOutput(HWND Flyout, IMMDeviceEnumerator *Enumerator, IMMDeviceCollection *Outputs, UINT Count, LONG Height)
{
    WCHAR Default[256], Chosen[256] = L"", Id[256], Saved[256];
    DWORD Size = sizeof(Saved);
    IMMDevice *Device;
    UINT Target = 0;
    HANDLE Changed;
    LONG Error;
    HKEY Key;

    if (!GetDefaultId(Enumerator, Default, _countof(Default)))
    {
        ok(FALSE, "The default output has no identifier\n");
        return;
    }
    for (UINT i = 0; i < Count && !Chosen[0]; i++)
    {
        if (SUCCEEDED(IMMDeviceCollection_Item(Outputs, i, &Device)) && CopyDeviceId(Device, Id, _countof(Id)) &&
            wcscmp(Id, Default) != 0)
        {
            lstrcpynW(Chosen, Id, _countof(Chosen));
            Target = i;
        }
    }
    ok(Chosen[0] != UNICODE_NULL, "None of the %u outputs differs from the default\n", Count);
    if (!Chosen[0])
        return;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, OUTPUT_KEY, 0, NULL, 0, KEY_READ | KEY_SET_VALUE, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "The output setting cannot be opened: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegGetValueW(Key, NULL, OUTPUT_VALUE, RRF_RT_REG_SZ, NULL, Saved, &Size);
    if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND)
    {
        skip("The output setting cannot be saved: %ld\n", Error);
        RegCloseKey(Key);
        return;
    }

    Changed = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(RegNotifyChangeKeyValue(Key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, Changed, TRUE) == ERROR_SUCCESS,
       "The output setting cannot be watched\n");
    PostMessageW(Flyout, WM_LBUTTONDOWN, MK_LBUTTON, FlyoutPoint(100, 17));
    for (UINT i = 0; i <= Target; i++)
        PostMessageW(Flyout, WM_KEYDOWN, VK_DOWN, 0);
    PostMessageW(Flyout, WM_KEYDOWN, VK_RETURN, 0);
    ok(WaitForSingleObject(Changed, HANG_GUARD) == WAIT_OBJECT_0, "Choosing an output from the name changed nothing\n");
    SendMessageW(Flyout, WM_NULL, 0, 0);
    ok(GetDefaultId(Enumerator, Id, _countof(Id)) && !wcscmp(Id, Chosen),
       "The default output is %ls after output %u, %ls, was chosen\n", Id, Target, Chosen);
    ok(FlyoutHeight(Flyout) == Height, "The flyout is %ld pixels high after the choice instead of %ld\n",
       FlyoutHeight(Flyout), Height);

    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Key, OUTPUT_VALUE, 0, REG_SZ, (const BYTE *)Saved,
                               (lstrlenW(Saved) + 1) * sizeof(WCHAR));
    else
        Error = RegDeleteValueW(Key, OUTPUT_VALUE);
    ok(Error == ERROR_SUCCESS || Error == ERROR_FILE_NOT_FOUND, "The output setting was not restored: %ld\n", Error);
    CloseHandle(Changed);
    RegCloseKey(Key);
}

START_TEST(VolumeFlyout)
{
    IMMDeviceEnumerator *Enumerator = NULL;
    IMMDeviceCollection *Outputs = NULL;
    IAudioClient *Session = NULL;
    HWND Tray, Flyout;
    UINT Count = 0, Sessions;
    LONG Height, Shown;
    HDC Screen;

    SetProcessDPIAware();
    Screen = GetDC(NULL);
    g_Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (!Tray || FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                                         &IID_IMMDeviceEnumerator, (void **)&Enumerator)) ||
        FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eRender, DEVICE_STATE_ACTIVE, &Outputs)) ||
        FAILED(IMMDeviceCollection_GetCount(Outputs, &Count)) || !Count ||
        (Session = OpenAppSession(Enumerator)) == NULL)
    {
        skip("The volume flyout needs the taskbar and an audio output\n");
        goto Cleanup;
    }

    SendMessageW(Tray, TWM_SHOWVOLUMEFLYOUT, 0, 0);
    Flyout = FindWindowW(L"TrayVolumeFlyout", NULL);
    if (!Flyout)
    {
        skip("The taskbar shows no volume flyout\n");
        goto Cleanup;
    }

    Height = MulDiv(FLYOUT_HEIGHT, g_Dpi, 96);
    Sessions = CountAppSessions(Enumerator);
    ok(Sessions != 0, "The output does not list the session of this test\n");
    ClickMute(Flyout);
    ClickMute(Flyout);
    Shown = FlyoutHeight(Flyout);
    ok(Shown == Height, "With %u application sessions the flyout is %ld pixels high instead of %ld\n", Sessions, Shown, Height);

    if (Count > 1)
        TestChooseOutput(Flyout, Enumerator, Outputs, Count, Height);
    else
        skip("Only one audio output, its name has nothing to choose\n");
    SendMessageW(Flyout, WM_KEYDOWN, VK_ESCAPE, 0);

Cleanup:
    if (Session)
        IAudioClient_Release(Session);
    if (Outputs)
        IMMDeviceCollection_Release(Outputs);
    if (Enumerator)
        IMMDeviceEnumerator_Release(Enumerator);
    CoUninitialize();
}
