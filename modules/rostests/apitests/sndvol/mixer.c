/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the volume mixer against the sessions and the sound device it controls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <winuser.h>
#include <commctrl.h>
#include <initguid.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <stdio.h>

#define ID_DEVICE       300
#define ID_NAME         301
#define ID_LABEL        302
#define ID_DEVICE_NAME  303
#define ID_VOLUME       304
#define ID_MUTE         305
#define ID_NO_DEVICE    306
#define ID_OPEN_MIXER   307
#define ID_APP          401
#define ID_DEVICE_GROUP 410
#define ID_APP_GROUP    411
#define ID_APP_LIST     412

#define OWN_NAME   L"Mixer Test"
#define MARK_NAME  L"Mixer Mark"
#define NEW_NAME   L"Renamed Test"
#define OTHER_NAME L"Mixer Guest"

typedef BOOL (*CONDITION)(PVOID Context);

typedef struct _SESSION
{
    IMMDevice *Device;
    IAudioClient *Client;
    IAudioSessionControl *Control;
    ISimpleAudioVolume *Volume;
} SESSION;

typedef struct _LEVELS
{
    int Device;
    int App;
} LEVELS;

static SESSION Own;
static IAudioEndpointVolume *Endpoint;
static HANDLE Mixer;
static DWORD MixerProcess;
static HWND Window;
static BOOL English;
static ULONG EventCount;

static VOID CALLBACK
HandleEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Source, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    ++EventCount;
}

/* The hook counts every change the mixer makes to its windows. An event can also arrive while the condition is read. */
static BOOL
WaitFor(CONDITION Condition, PVOID Context)
{
    ULONG Known;
    MSG Message;

    for (;;)
    {
        Known = EventCount;
        if (Condition(Context))
            return TRUE;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (Known == EventCount &&
            MsgWaitForMultipleObjectsEx(1, &Mixer, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0)
            return FALSE;
    }
}

static BOOL CALLBACK
CheckWindow(HWND Candidate, LPARAM Parameter)
{
    WCHAR Class[32];
    DWORD Process;

    GetWindowThreadProcessId(Candidate, &Process);
    if (Process != MixerProcess || !IsWindowVisible(Candidate) || !GetClassNameW(Candidate, Class, ARRAYSIZE(Class)) ||
        wcscmp(Class, L"#32770"))
        return TRUE;
    Window = Candidate;
    return FALSE;
}

static BOOL
IsShown(PVOID Context)
{
    Window = NULL;
    EnumWindows(CheckWindow, 0);
    return Window != NULL;
}

static HWND
FindTile(PCWSTR Name)
{
    HWND Sled = GetWindow(GetDlgItem(Window, ID_APP_LIST), GW_CHILD);
    HWND Tile = Sled ? GetWindow(Sled, GW_CHILD) : NULL;
    WCHAR Text[128];

    for (; Tile; Tile = GetWindow(Tile, GW_HWNDNEXT))
    {
        if (IsWindowVisible(Tile) && GetDlgItemTextW(Tile, ID_NAME, Text, ARRAYSIZE(Text)) && !wcscmp(Text, Name))
            break;
    }
    return Tile;
}

static BOOL
HasTile(PVOID Context)
{
    return FindTile(Context) != NULL;
}

static BOOL
HasNoTile(PVOID Context)
{
    return !FindTile(Context);
}

static int
SliderLevel(HWND Parent)
{
    return 100 - (int)SendDlgItemMessageW(Parent, ID_VOLUME, TBM_GETPOS, 0, 0);
}

static BOOL
HasLevels(PVOID Context)
{
    const LEVELS *Levels = Context;
    HWND Tile = FindTile(OWN_NAME);

    return SliderLevel(Window) == Levels->Device && Tile && SliderLevel(Tile) == Levels->App;
}

static int
DeviceLevel(VOID)
{
    float Volume = -1.0f;

    IAudioEndpointVolume_GetMasterVolumeLevelScalar(Endpoint, &Volume);
    return (int)(Volume * 100.0f + 0.5f);
}

static int
OwnLevel(VOID)
{
    float Volume = -1.0f;

    ISimpleAudioVolume_GetMasterVolume(Own.Volume, &Volume);
    return (int)(Volume * 100.0f + 0.5f);
}

static BOOL
IsDeviceMuted(VOID)
{
    BOOL Muted = -1;

    IAudioEndpointVolume_GetMute(Endpoint, &Muted);
    return Muted;
}

static BOOL
IsOwnMuted(VOID)
{
    BOOL Muted = -1;

    ISimpleAudioVolume_GetMute(Own.Volume, &Muted);
    return Muted;
}

static VOID
SetLevels(int Device, int App)
{
    IAudioEndpointVolume_SetMasterVolumeLevelScalar(Endpoint, Device / 100.0f, NULL);
    IAudioEndpointVolume_SetMute(Endpoint, FALSE, NULL);
    ISimpleAudioVolume_SetMasterVolume(Own.Volume, App / 100.0f, NULL);
    ISimpleAudioVolume_SetMute(Own.Volume, FALSE, NULL);
}

static VOID
PressKey(HWND Parent, UINT Key)
{
    HWND Slider = GetDlgItem(Parent, ID_VOLUME);

    SendMessageW(Slider, WM_KEYDOWN, Key, 0);
    SendMessageW(Slider, WM_KEYUP, Key, 0);
}

static VOID
ClickMute(HWND Parent)
{
    HWND Button = GetDlgItem(Parent, ID_MUTE);

    SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(12, 12));
    SendMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(12, 12));
}

static BOOL
IsMuteTextNot(PVOID Context)
{
    WCHAR Text[256] = L"";

    GetDlgItemTextW(Window, ID_MUTE, Text, ARRAYSIZE(Text));
    return wcscmp(Text, Context) != 0;
}

/* The mixer hears about changes later and in order, so once it shows these marks it has seen everything before them. */
static BOOL
Synchronize(VOID)
{
    BOOL Muted = IsDeviceMuted(), Success = TRUE;
    WCHAR Text[256];
    ULONG Index;

    for (Index = 0; Index < 2 && Success; ++Index)
    {
        Text[0] = UNICODE_NULL;
        GetDlgItemTextW(Window, ID_MUTE, Text, ARRAYSIZE(Text));
        IAudioEndpointVolume_SetMute(Endpoint, Index ? Muted : !Muted, NULL);
        Success = WaitFor(IsMuteTextNot, Text);
        if (Success)
        {
            IAudioSessionControl_SetDisplayName(Own.Control, Index ? OWN_NAME : MARK_NAME, NULL);
            Success = WaitFor(HasTile, Index ? OWN_NAME : MARK_NAME);
        }
    }
    return Success;
}

static VOID
CheckState(PCSTR Step, int SliderDevice, int SliderApp, int Device, int App, BOOL DeviceMuted, BOOL AppMuted)
{
    LEVELS Levels = { SliderDevice, SliderApp };

    ok(WaitFor(HasLevels, &Levels) && Synchronize(), "%s: the mixer ended\n", Step);
    ok(HasLevels(&Levels), "%s: the sliders are at %d and %d\n", Step, SliderLevel(Window), SliderLevel(FindTile(OWN_NAME)));
    ok(DeviceLevel() == Device, "%s: the device is at %d\n", Step, DeviceLevel());
    ok(OwnLevel() == App, "%s: the application is at %d\n", Step, OwnLevel());
    ok(IsDeviceMuted() == DeviceMuted, "%s: the mute state of the device is %d\n", Step, IsDeviceMuted());
    ok(IsOwnMuted() == AppMuted, "%s: the mute state of the application is %d\n", Step, IsOwnMuted());
}

static BOOL
OpenSession(PCWSTR Name, SESSION *Session)
{
    IMMDeviceEnumerator *Enumerator = NULL;
    IAudioRenderClient *Render = NULL;
    WAVEFORMATEX *Format = NULL;
    UINT32 Frames;
    BYTE *Data;
    HRESULT Result;

    ZeroMemory(Session, sizeof(*Session));
    Result = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (PVOID *)&Enumerator);
    if (SUCCEEDED(Result))
        Result = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Session->Device);
    if (SUCCEEDED(Result))
        Result = IMMDevice_Activate(Session->Device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (PVOID *)&Session->Client);
    if (SUCCEEDED(Result))
        Result = IAudioClient_GetMixFormat(Session->Client, &Format);
    if (SUCCEEDED(Result))
        Result = IAudioClient_Initialize(Session->Client, AUDCLNT_SHAREMODE_SHARED, 0, 20000000, 0, Format, NULL);
    if (SUCCEEDED(Result))
        Result = IAudioClient_GetService(Session->Client, &IID_IAudioSessionControl, (PVOID *)&Session->Control);
    if (SUCCEEDED(Result))
        Result = IAudioClient_GetService(Session->Client, &IID_ISimpleAudioVolume, (PVOID *)&Session->Volume);
    if (SUCCEEDED(Result))
        Result = IAudioClient_GetService(Session->Client, &IID_IAudioRenderClient, (PVOID *)&Render);
    if (SUCCEEDED(Result))
        Result = IAudioClient_GetBufferSize(Session->Client, &Frames);
    if (SUCCEEDED(Result))
        Result = IAudioRenderClient_GetBuffer(Render, Frames, &Data);
    if (SUCCEEDED(Result))
        Result = IAudioRenderClient_ReleaseBuffer(Render, Frames, AUDCLNT_BUFFERFLAGS_SILENT);
    if (SUCCEEDED(Result))
        Result = IAudioSessionControl_SetDisplayName(Session->Control, Name, NULL);
    if (SUCCEEDED(Result))
        Result = IAudioClient_Start(Session->Client);
    if (Render)
        IAudioRenderClient_Release(Render);
    CoTaskMemFree(Format);
    if (Enumerator)
        IMMDeviceEnumerator_Release(Enumerator);
    if (FAILED(Result))
        trace("no audio session, error %lx\n", Result);
    return SUCCEEDED(Result);
}

static HWINEVENTHOOK
StartMixer(PCWSTR Arguments)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Information;
    WCHAR Command[MAX_PATH + 32];
    HWINEVENTHOOK Hook;
    BOOL Success;

    GetSystemDirectoryW(Command, MAX_PATH);
    wcscat(Command, L"\\SndVol.exe");
    wcscat(Command, Arguments);
    Success = CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Information);
    ok(Success, "starting '%ls' failed with %lu\n", Command, GetLastError());
    if (!Success)
        return NULL;
    Mixer = Information.hProcess;
    MixerProcess = Information.dwProcessId;
    Hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_VALUECHANGE, NULL, HandleEvent, MixerProcess, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    ResumeThread(Information.hThread);
    CloseHandle(Information.hThread);
    return Hook;
}

static VOID
CloseMixer(HWINEVENTHOOK Hook)
{
    DWORD Code = -1;

    PostMessageW(Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Mixer, INFINITE);
    GetExitCodeProcess(Mixer, &Code);
    ok(Code == 0, "the mixer returned %lu\n", Code);
    UnhookWinEvent(Hook);
    CloseHandle(Mixer);
}

static VOID
CheckText(HWND Parent, UINT Id, PCWSTR Expected)
{
    WCHAR Text[256] = L"";

    GetDlgItemTextW(Parent, Id, Text, ARRAYSIZE(Text));
    if (English)
        ok(!wcscmp(Text, Expected), "control %u shows '%ls'\n", Id, Text);
}

static VOID
CheckSlider(HWND Parent)
{
    HWND Slider = GetDlgItem(Parent, ID_VOLUME);
    LONG Style = GetWindowLongW(Slider, GWL_STYLE);

    ok((Style & (TBS_VERT | TBS_REVERSED | TBS_NOTICKS | WS_TABSTOP)) == (TBS_VERT | TBS_REVERSED | TBS_NOTICKS | WS_TABSTOP),
       "the slider has style %lx\n", Style);
    ok(SendMessageW(Slider, TBM_GETRANGEMIN, 0, 0) == 0 && SendMessageW(Slider, TBM_GETRANGEMAX, 0, 0) == 100,
       "the slider does not go from 0 to 100\n");
    ok(SendMessageW(Slider, TBM_GETPAGESIZE, 0, 0) == 20, "a page is %ld\n", (LONG)SendMessageW(Slider, TBM_GETPAGESIZE, 0, 0));
}

static BOOL
IsDeviceAt(PVOID Context)
{
    return SliderLevel(Window) == *(const int *)Context;
}

/* Windows 11 can keep the old level of an application when the device changes at the same moment. */
static VOID
ChangeLevels(int Device, int App)
{
    IAudioEndpointVolume_SetMasterVolumeLevelScalar(Endpoint, Device / 100.0f, NULL);
    ok(WaitFor(IsDeviceAt, &Device) && Synchronize(), "the mixer ended\n");
    ISimpleAudioVolume_SetMasterVolume(Own.Volume, App / 100.0f, NULL);
}

static VOID
CheckLayout(VOID)
{
    static const UINT Controls[] = { ID_DEVICE, ID_DEVICE_NAME, ID_VOLUME, ID_MUTE, ID_DEVICE_GROUP, ID_APP_GROUP, ID_APP_LIST };
    static const UINT TileControls[] = { ID_APP, ID_NAME, ID_VOLUME, ID_MUTE };
    HWND Tile = FindTile(OWN_NAME);
    LONG Style = GetWindowLongW(Window, GWL_STYLE);
    RECT Before, After;
    WCHAR Text[256];
    ULONG Index;

    ok((Style & (WS_THICKFRAME | WS_SYSMENU | WS_CAPTION)) == (WS_THICKFRAME | WS_SYSMENU | WS_CAPTION), "the style is %lx\n", Style);
    ok(!(Style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)), "the style is %lx\n", Style);
    GetWindowTextW(Window, Text, ARRAYSIZE(Text));
    if (English)
        ok(!wcsncmp(Text, L"Volume Mixer - ", 15) && Text[15], "the title is '%ls'\n", Text);
    for (Index = 0; Index < ARRAYSIZE(Controls); ++Index)
        ok(IsWindowVisible(GetDlgItem(Window, Controls[Index])), "control %u is not visible\n", Controls[Index]);
    ok(!IsWindowVisible(GetDlgItem(Window, ID_NO_DEVICE)), "the mixer says that there is no device\n");
    for (Index = 0; Index < ARRAYSIZE(TileControls); ++Index)
        ok(IsWindowVisible(GetDlgItem(Tile, TileControls[Index])), "control %u of the application is not visible\n",
           TileControls[Index]);
    CheckSlider(Window);
    CheckSlider(Tile);
    CheckText(Tile, ID_LABEL, L"Volume for " OWN_NAME);
    CheckText(Tile, ID_MUTE, L"Mute for " OWN_NAME);

    GetWindowRect(Window, &Before);
    SetWindowPos(Window, NULL, 0, 0, Before.right - Before.left + 100, Before.bottom - Before.top + 100, SWP_NOMOVE | SWP_NOZORDER);
    GetWindowRect(Window, &After);
    ok(After.right - After.left == Before.right - Before.left + 100, "the width went from %ld to %ld\n",
       Before.right - Before.left, After.right - After.left);
    ok(After.bottom - After.top == Before.bottom - Before.top, "the height went from %ld to %ld\n",
       Before.bottom - Before.top, After.bottom - After.top);
}

static ULONG
CountColors(HWND Control)
{
    COLORREF Colors[16], Color;
    ULONG Count = 0, Index;
    RECT Client;
    int X, Y;
    HDC Context;

    RedrawWindow(Window, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    Context = GetDCEx(Control, NULL, DCX_CACHE);
    GetClientRect(Control, &Client);
    for (Y = 0; Y < Client.bottom; ++Y)
    {
        for (X = 0; X < Client.right && Count < ARRAYSIZE(Colors); ++X)
        {
            Color = GetPixel(Context, X, Y);
            for (Index = 0; Index < Count && Colors[Index] != Color; ++Index);
            if (Index == Count)
                Colors[Count++] = Color;
        }
    }
    ReleaseDC(Control, Context);
    return Count;
}

/* Between the slider of the device and the applications there is nothing but the line that shows the level. */
static ULONG
CountLines(VOID)
{
    COLORREF Background, Color;
    BOOL InLine = FALSE;
    RECT Group, Slider;
    ULONG Count = 0;
    HDC Context;
    int Y;

    RedrawWindow(Window, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    GetWindowRect(GetDlgItem(Window, ID_DEVICE_GROUP), &Group);
    GetWindowRect(GetDlgItem(Window, ID_VOLUME), &Slider);
    MapWindowPoints(NULL, Window, (POINT *)&Group, 2);
    MapWindowPoints(NULL, Window, (POINT *)&Slider, 2);
    Context = GetDCEx(Window, NULL, DCX_CACHE);
    Background = GetPixel(Context, Group.right - 8, Slider.bottom);
    for (Y = Slider.top; Y < Slider.bottom; ++Y)
    {
        Color = GetPixel(Context, Group.right - 8, Y);
        Count += Color != Background && !InLine;
        InLine = Color != Background;
    }
    ReleaseDC(Window, Context);
    return Count;
}

static VOID
CheckPainting(VOID)
{
    static const int Levels[] = { 90, 60, 30 };
    ULONG Index;

    ok(CountColors(GetDlgItem(Window, ID_DEVICE)) > 1, "the device has no icon\n");
    ok(CountColors(GetDlgItem(FindTile(OWN_NAME), ID_APP)) > 1, "a program without an icon has no icon in the mixer\n");
    for (Index = 0; Index < ARRAYSIZE(Levels); ++Index)
    {
        ChangeLevels(Levels[Index], 100);
        CheckState("painting", Levels[Index], Levels[Index], Levels[Index], 100, FALSE, FALSE);
        ok(CountLines() == 1, "there are %lu lines at level %d\n", CountLines(), Levels[Index]);
    }
}

static VOID
CheckChanges(VOID)
{
    HWND Tile = FindTile(OWN_NAME);

    ChangeLevels(50, 50);
    CheckState("program sets both", 50, 25, 50, 50, FALSE, FALSE);
    ChangeLevels(80, 50);
    CheckState("program sets the device", 80, 40, 80, 50, FALSE, FALSE);

    PressKey(Tile, VK_HOME);
    CheckState("application to the top", 100, 100, 100, 100, FALSE, FALSE);
    PressKey(Tile, VK_END);
    CheckState("application to the bottom", 100, 0, 100, 0, FALSE, FALSE);
    PressKey(Tile, VK_PRIOR);
    CheckState("application page up", 100, 20, 100, 20, FALSE, FALSE);
    PressKey(Tile, VK_UP);
    CheckState("application up", 100, 21, 100, 21, FALSE, FALSE);
    PressKey(Tile, VK_DOWN);
    CheckState("application down", 100, 20, 100, 20, FALSE, FALSE);

    ChangeLevels(50, 50);
    CheckState("reset", 50, 25, 50, 50, FALSE, FALSE);
    PressKey(Window, VK_HOME);
    CheckState("device to the top", 100, 50, 100, 50, FALSE, FALSE);
    PressKey(Window, VK_END);
    CheckState("device to the bottom", 0, 0, 0, 50, TRUE, FALSE);
    PressKey(Window, VK_PRIOR);
    CheckState("device page up", 20, 10, 20, 50, FALSE, FALSE);

    ChangeLevels(50, 100);
    CheckState("second reset", 50, 50, 50, 100, FALSE, FALSE);
    ClickMute(Tile);
    CheckState("application muted", 50, 50, 50, 100, FALSE, TRUE);
    ClickMute(Tile);
    CheckState("application not muted", 50, 50, 50, 100, FALSE, FALSE);
    ClickMute(Tile);
    CheckState("application muted again", 50, 50, 50, 100, FALSE, TRUE);
    PressKey(Tile, VK_DOWN);
    CheckState("muted application moved", 50, 49, 50, 98, FALSE, FALSE);
    ClickMute(Window);
    CheckState("device muted", 50, 49, 50, 98, TRUE, FALSE);
    PressKey(Window, VK_DOWN);
    CheckState("muted device moved", 49, 48, 49, 98, FALSE, FALSE);
}

static VOID
CheckOtherProgram(VOID)
{
    PROCESS_INFORMATION Information;
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Command[MAX_PATH + 32], Module[MAX_PATH];
    HANDLE Quit = CreateEventW(NULL, TRUE, FALSE, L"Local\\SndVolTestQuit");
    BOOL Success;

    ok(!FindTile(OTHER_NAME), "the other program is already there\n");
    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\" mixer guest", Module);
    Success = CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Information);
    ok(Success, "starting the other program failed with %lu\n", GetLastError());
    if (Success)
    {
        ok(WaitFor(HasTile, OTHER_NAME), "the mixer ended\n");
        ok(FindTile(NEW_NAME) != NULL, "the first program is gone\n");
        SetEvent(Quit);
        ok(WaitFor(HasNoTile, OTHER_NAME), "the mixer ended\n");
        ok(FindTile(NEW_NAME) != NULL, "the first program is gone\n");
        WaitForSingleObject(Information.hProcess, INFINITE);
        CloseHandle(Information.hProcess);
        CloseHandle(Information.hThread);
    }
    CloseHandle(Quit);
}

static VOID
RunGuest(VOID)
{
    HANDLE Quit = OpenEventW(SYNCHRONIZE, FALSE, L"Local\\SndVolTestQuit");
    SESSION Guest;

    if (OpenSession(OTHER_NAME, &Guest))
        WaitForSingleObject(Quit, INFINITE);
    CloseHandle(Quit);
}

static VOID
CheckSecondMixer(VOID)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Information;
    WCHAR Command[] = L"SndVol.exe";
    DWORD Code = -1;
    BOOL Success;

    Success = CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Information);
    ok(Success, "starting a second mixer failed with %lu\n", GetLastError());
    if (!Success)
        return;
    WaitForSingleObject(Information.hProcess, INFINITE);
    GetExitCodeProcess(Information.hProcess, &Code);
    ok(Code == 0, "the second mixer returned %lu\n", Code);
    ok(WaitForSingleObject(Mixer, 0) == WAIT_TIMEOUT, "the first mixer ended\n");
    CloseHandle(Information.hProcess);
    CloseHandle(Information.hThread);
}

static VOID
CheckFlyout(VOID)
{
    static const UINT Controls[] = { ID_DEVICE, ID_VOLUME, ID_MUTE, ID_OPEN_MIXER };
    HWINEVENTHOOK Hook = StartMixer(L" -f");
    HWND Parent;
    ULONG Index;

    if (!Hook)
        return;
    ok(WaitFor(IsShown, NULL), "the flyout did not open\n");
    Parent = GetDlgItem(Window, ID_VOLUME) ? Window : FindWindowExW(Window, NULL, L"#32770", NULL);
    ok(!(GetWindowLongW(Window, GWL_STYLE) & WS_SYSMENU), "the flyout has a system menu\n");
    ok(GetWindowLongW(Window, GWL_EXSTYLE) & WS_EX_TOPMOST, "the flyout is not topmost\n");
    for (Index = 0; Index < ARRAYSIZE(Controls); ++Index)
        ok(IsWindowVisible(GetDlgItem(Parent, Controls[Index])), "control %u of the flyout is not visible\n", Controls[Index]);
    ok(SliderLevel(Parent) == DeviceLevel(), "the flyout shows %d, not %d\n", SliderLevel(Parent), DeviceLevel());
    CloseMixer(Hook);
}

static VOID
CheckMixer(VOID)
{
    HWINEVENTHOOK Hook = StartMixer(L"");

    if (!Hook)
        return;
    ok(WaitFor(IsShown, NULL), "the mixer did not open\n");
    ok(WaitFor(HasTile, OWN_NAME), "the mixer ended\n");
    CheckLayout();
    CheckPainting();
    CheckChanges();
    IAudioSessionControl_SetDisplayName(Own.Control, NEW_NAME, NULL);
    ok(WaitFor(HasTile, NEW_NAME), "the mixer ended\n");
    CheckOtherProgram();
    CheckSecondMixer();
    CloseMixer(Hook);
}

START_TEST(mixer)
{
    BOOL OldMute = FALSE;
    float OldVolume;
    char **Arguments;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (winetest_get_mainargs(&Arguments) > 2)
    {
        RunGuest();
        return;
    }
    English = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
    if (!OpenSession(OWN_NAME, &Own))
    {
        skip("This system cannot play sound\n");
        return;
    }
    IMMDevice_Activate(Own.Device, &IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL, (PVOID *)&Endpoint);
    IAudioEndpointVolume_GetMasterVolumeLevelScalar(Endpoint, &OldVolume);
    IAudioEndpointVolume_GetMute(Endpoint, &OldMute);
    SetLevels(50, 100);
    CheckFlyout();
    CheckMixer();
    IAudioEndpointVolume_SetMasterVolumeLevelScalar(Endpoint, OldVolume, NULL);
    IAudioEndpointVolume_SetMute(Endpoint, OldMute, NULL);
    ISimpleAudioVolume_SetMasterVolume(Own.Volume, 1.0f, NULL);
}
