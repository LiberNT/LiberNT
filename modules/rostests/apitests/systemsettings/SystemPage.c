/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The System page follows the Earzu structure with real, machine-backed controls
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>
#include <winioctl.h>
#include <ntddvdeo.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>

BOOL SystemPageActiveScheme(GUID *Scheme);
BOOL SystemPageOtherScheme(const GUID *Active, GUID *Other, PWSTR Name, DWORD Count);
VOID SystemPageSetScheme(const GUID *Scheme);

#define MAX_ROWS 64

typedef struct _PAGE_ROWS
{
    UINT Count;
    WCHAR Group[MAX_ROWS][64];
    WCHAR Kind[MAX_ROWS][16];
    WCHAR Title[MAX_ROWS][128];
    WCHAR Value[MAX_ROWS][128];
} PAGE_ROWS;

static BOOL
ReadDebugText(HANDLE Process, const OUTPUT_DEBUG_STRING_INFO *Info, PWSTR Text, DWORD Count)
{
    SIZE_T Read = 0;
    DWORD Length = min(Info->nDebugStringLength, Count - 1);

    Text[0] = 0;
    if (!Info->fUnicode)
    {
        CHAR Ansi[512];

        Length = min(Length, (DWORD)sizeof(Ansi) - 1);
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Ansi, Length, &Read))
            return FALSE;
        Ansi[Read] = 0;
        return MultiByteToWideChar(CP_ACP, 0, Ansi, -1, Text, Count) > 0;
    }
    if (!ReadProcessMemory(Process, Info->lpDebugStringData, Text, Length * sizeof(WCHAR), &Read))
        return FALSE;
    Text[Read / sizeof(WCHAR)] = 0;
    return TRUE;
}

static VOID
Field(PWSTR *Cursor, PWSTR Out, UINT Count)
{
    PWSTR End = wcsstr(*Cursor, L" | ");
    UINT Length = End ? (UINT)(End - *Cursor) : lstrlenW(*Cursor);

    while (Length && ((*Cursor)[Length - 1] == L'\r' || (*Cursor)[Length - 1] == L'\n'))
        Length--;
    lstrcpynW(Out, *Cursor, min(Length + 1, Count));
    *Cursor = End ? End + 3 : *Cursor + lstrlenW(*Cursor);
}

static DWORD
RunSelfTest(PCWSTR Arguments, PAGE_ROWS *Rows)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2], Text[512];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    DWORD Code = MAXDWORD;
    BOOL Exited = FALSE;

    if (Rows)
        ZeroMemory(Rows, sizeof(*Rows));
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest %s", Path, Arguments);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
        return GetLastError();
    while (!Exited && WaitForDebugEvent(&Event, INFINITE))
    {
        DWORD Status = DBG_CONTINUE;

        if (Event.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT && Rows && Rows->Count < MAX_ROWS &&
            ReadDebugText(Info.hProcess, &Event.u.DebugString, Text, _countof(Text)) &&
            !wcsncmp(Text, L"SETROWS: ", 9) && wcsncmp(Text, L"SETROWS: DONE", 13))
        {
            PWSTR Cursor = Text + 9;

            Field(&Cursor, Rows->Group[Rows->Count], _countof(Rows->Group[0]));
            Field(&Cursor, Rows->Kind[Rows->Count], _countof(Rows->Kind[0]));
            Field(&Cursor, Rows->Title[Rows->Count], _countof(Rows->Title[0]));
            Field(&Cursor, Rows->Value[Rows->Count], _countof(Rows->Value[0]));
            Rows->Count++;
        }
        else if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                 Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
            Status = DBG_EXCEPTION_NOT_HANDLED;
        else if (Event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && Event.u.CreateProcessInfo.hFile)
            CloseHandle(Event.u.CreateProcessInfo.hFile);
        else if (Event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && Event.u.LoadDll.hFile)
            CloseHandle(Event.u.LoadDll.hFile);
        else if (Event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT && Event.dwProcessId == Info.dwProcessId)
        {
            Exited = TRUE;
            Code = Event.u.ExitProcess.dwExitCode;
        }
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
    }
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static INT
FindRow(const PAGE_ROWS *Rows, PCWSTR Group, PCWSTR Kind, PCWSTR Title)
{
    for (UINT i = 0; i < Rows->Count; i++)
    {
        if (!lstrcmpW(Rows->Group[i], Group) && !lstrcmpW(Rows->Kind[i], Kind) && !lstrcmpW(Rows->Title[i], Title))
            return (INT)i;
    }
    return -1;
}

static BOOL
QueryBrightness(INT *Percent)
{
    HANDLE Lcd = CreateFileW(L"\\\\.\\LCD", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                             OPEN_EXISTING, 0, NULL);
    DISPLAY_BRIGHTNESS Display;
    DWORD Bytes = 0;
    BOOL Result;

    if (Lcd == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = DeviceIoControl(Lcd, IOCTL_VIDEO_QUERY_DISPLAY_BRIGHTNESS, NULL, 0, &Display, sizeof(Display), &Bytes,
                             NULL) &&
             Bytes >= sizeof(Display);
    CloseHandle(Lcd);
    if (Result && Percent)
        *Percent = (Display.ucDisplayPolicy & DISPLAYPOLICY_DC) ? Display.ucDCBrightness : Display.ucACBrightness;
    return Result;
}

static IAudioEndpointVolume *
OutputVolume(VOID)
{
    IMMDeviceEnumerator *Enumerator = NULL;
    IMMDevice *Device = NULL;
    IAudioEndpointVolume *Volume = NULL;

    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                                (void **)&Enumerator)))
        return NULL;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eMultimedia, &Device)))
    {
        IMMDevice_Activate(Device, &IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL, (void **)&Volume);
        IMMDevice_Release(Device);
    }
    IMMDeviceEnumerator_Release(Enumerator);
    return Volume;
}

static BOOL
HasOutputDevice(VOID)
{
    IMMDeviceEnumerator *Enumerator = NULL;
    IMMDeviceCollection *Devices = NULL;
    UINT Count = 0;

    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                                (void **)&Enumerator)))
        return FALSE;
    if (SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eRender, DEVICE_STATE_ACTIVE, &Devices)))
    {
        IMMDeviceCollection_GetCount(Devices, &Count);
        IMMDeviceCollection_Release(Devices);
    }
    IMMDeviceEnumerator_Release(Enumerator);
    return Count > 0;
}

static BOOL
HasBattery(VOID)
{
    SYSTEM_POWER_STATUS Status;

    return GetSystemPowerStatus(&Status) && Status.BatteryFlag != 128 && Status.BatteryFlag != 255;
}

static VOID
CheckStructure(const PAGE_ROWS *Rows)
{
    const BOOL Brightness = QueryBrightness(NULL), Audio = HasOutputDevice(), Battery = HasBattery();
    INT Order[8], Count = 0, Navigate = -1, Index;

    ok(Rows->Count > 0 && !lstrcmpW(Rows->Kind[0], L"Hero"), "The System page does not start with its device card\n");
    Index = FindRow(Rows, L"Display", L"Slider", L"Brightness");
    ok(Brightness ? Index >= 0 : Index < 0, "The Brightness row is %s although the display %s brightness control\n",
       Index >= 0 ? "shown" : "hidden", Brightness ? "has" : "has no");
    if (Index >= 0)
        Order[Count++] = Index;
    Index = FindRow(Rows, L"Display", L"Choice", L"Scale");
    ok(Index >= 0, "The Display section has no Scale row\n");
    if (Index >= 0)
        Order[Count++] = Index;
    Index = FindRow(Rows, L"Display", L"Choice", L"Display resolution");
    ok(Index >= 0, "The Display section has no Display resolution row\n");
    if (Index >= 0)
        Order[Count++] = Index;
    Index = FindRow(Rows, L"Sound", L"Choice", L"Choose where to play sound");
    ok(Audio ? Index >= 0 : Index < 0, "The output device row is %s although the machine %s an output device\n",
       Index >= 0 ? "shown" : "hidden", Audio ? "has" : "has no");
    if (Index >= 0)
        Order[Count++] = Index;
    Index = FindRow(Rows, L"Sound", L"Slider", L"Volume");
    ok(Audio ? Index >= 0 : Index < 0, "The Volume row is %s although the machine %s an output device\n",
       Index >= 0 ? "shown" : "hidden", Audio ? "has" : "has no");
    if (Index >= 0)
        Order[Count++] = Index;
    Index = FindRow(Rows, L"Power & battery", L"Info", L"Battery level");
    ok(Battery ? Index >= 0 : Index < 0, "The battery row is %s although the machine %s a battery\n",
       Index >= 0 ? "shown" : "hidden", Battery ? "has" : "has no");
    if (Index >= 0)
        Order[Count++] = Index;
    Index = FindRow(Rows, L"Power & battery", L"Choice", L"Power mode");
    ok(Index >= 0, "The Power & battery section has no Power mode row\n");
    if (Index >= 0)
        Order[Count++] = Index;
    Index = -1;
    for (UINT i = 0; i < Rows->Count; i++)
    {
        if (!lstrcmpW(Rows->Group[i], L"Storage") && !lstrcmpW(Rows->Kind[i], L"Link"))
        {
            Index = (INT)i;
            break;
        }
    }
    ok(Index >= 0, "The Storage section has no drive row\n");
    if (Index >= 0)
        Order[Count++] = Index;
    for (UINT i = 0; i < Rows->Count; i++)
    {
        if (!lstrcmpW(Rows->Kind[i], L"Navigate"))
        {
            Navigate = (INT)i;
            break;
        }
    }
    for (INT i = 1; i < Count; i++)
        ok(Order[i] > Order[i - 1], "System row %d (%ls) comes before row %d (%ls) instead of after it\n", Order[i],
           Rows->Title[Order[i]], Order[i - 1], Rows->Title[Order[i - 1]]);
    ok(Count > 0 && Navigate > Order[Count - 1],
       "The links to the other System pages (first at %d) come before the Earzu sections\n", Navigate);
}

static VOID
CheckVolume(VOID)
{
    IAudioEndpointVolume *Volume = OutputVolume();
    float Saved = 0.0f, Level = 0.0f;
    DWORD Code;

    if (!Volume)
        return;
    IAudioEndpointVolume_GetMasterVolumeLevelScalar(Volume, &Saved);
    Code = RunSelfTest(Saved > 0.5f ? L"settings-slide system Volume 23" : L"settings-slide system Volume 77", NULL);
    ok(Code == 0, "The System page Volume slider could not be moved: %lu\n", Code);
    IAudioEndpointVolume_GetMasterVolumeLevelScalar(Volume, &Level);
    ok((INT)(Level * 100.0f + 0.5f) == (Saved > 0.5f ? 23 : 77),
       "The System page Volume slider left the endpoint volume at %d%%\n", (INT)(Level * 100.0f + 0.5f));
    IAudioEndpointVolume_SetMasterVolumeLevelScalar(Volume, Saved, NULL);
    IAudioEndpointVolume_Release(Volume);
}

static VOID
CheckPowerMode(VOID)
{
    GUID Saved, Other, Active;
    WCHAR Name[256] = L"", Arguments[400];
    DWORD Code;

    if (!SystemPageActiveScheme(&Saved))
    {
        skip("No power scheme is active\n");
        return;
    }
    if (!SystemPageOtherScheme(&Saved, &Other, Name, _countof(Name)))
    {
        skip("Only one power scheme exists\n");
        return;
    }
    wsprintfW(Arguments, L"settings-choose system \"Power mode\" \"%s\"", Name);
    Code = RunSelfTest(Arguments, NULL);
    ok(Code == 0, "The System page Power mode row could not choose %ls: %lu\n", Name, Code);
    ok(SystemPageActiveScheme(&Active) && IsEqualGUID(&Active, &Other),
       "Choosing %ls on the System page did not make it the active power scheme\n", Name);
    SystemPageSetScheme(&Saved);
}

static VOID
CheckScale(const PAGE_ROWS *Rows)
{
    static const WCHAR FontKey[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontDPI";
    static const WCHAR ProfileKey[] = L"SYSTEM\\CurrentControlSet\\Hardware Profiles\\Current\\Software\\Fonts";
    static const WCHAR MetricsKey[] = L"Control Panel\\Desktop\\WindowMetrics";
    DWORD Font = 96, Profile = 96, Applied = 0, Value = 0, Size, Code;
    BOOL HadFont, HadProfile, HadApplied;
    INT Index = FindRow(Rows, L"Display", L"Choice", L"Scale");

    if (Index < 0 || wcsstr(Rows->Value[Index], L"(disabled)"))
    {
        skip("The Scale row is missing or disabled\n");
        return;
    }
    Size = sizeof(Font);
    HadFont = RegGetValueW(HKEY_LOCAL_MACHINE, FontKey, L"LogPixels", RRF_RT_REG_DWORD, NULL, &Font, &Size) ==
              ERROR_SUCCESS;
    Size = sizeof(Profile);
    HadProfile = RegGetValueW(HKEY_LOCAL_MACHINE, ProfileKey, L"LogPixels", RRF_RT_REG_DWORD, NULL, &Profile, &Size) ==
                 ERROR_SUCCESS;
    Size = sizeof(Applied);
    HadApplied = RegGetValueW(HKEY_CURRENT_USER, MetricsKey, L"AppliedDPI", RRF_RT_REG_DWORD, NULL, &Applied, &Size) ==
                 ERROR_SUCCESS;
    Code = RunSelfTest(L"settings-choose system Scale \"125%\"", NULL);
    ok(Code == 0, "The System page Scale row could not choose 125%%: %lu\n", Code);
    Size = sizeof(Value);
    ok(RegGetValueW(HKEY_LOCAL_MACHINE, FontKey, L"LogPixels", RRF_RT_REG_DWORD, NULL, &Value, &Size) == ERROR_SUCCESS &&
           Value == 120,
       "Choosing 125%% on the System page wrote LogPixels %lu instead of 120\n", Value);
    if (HadFont)
        RegSetKeyValueW(HKEY_LOCAL_MACHINE, FontKey, L"LogPixels", REG_DWORD, &Font, sizeof(Font));
    else
        RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, FontKey, L"LogPixels");
    if (HadProfile)
        RegSetKeyValueW(HKEY_LOCAL_MACHINE, ProfileKey, L"LogPixels", REG_DWORD, &Profile, sizeof(Profile));
    else
        RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, ProfileKey, L"LogPixels");
    if (HadApplied)
        RegSetKeyValueW(HKEY_CURRENT_USER, MetricsKey, L"AppliedDPI", REG_DWORD, &Applied, sizeof(Applied));
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, MetricsKey, L"AppliedDPI");
}

START_TEST(SystemPage)
{
    PAGE_ROWS *Rows = HeapAlloc(GetProcessHeap(), 0, sizeof(PAGE_ROWS));
    DWORD Code;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (!Rows)
        return;
    Code = RunSelfTest(L"settings-rows system", Rows);
    ok(Code == 0, "The System page rows could not be listed: %lu\n", Code);
    for (UINT i = 0; i < Rows->Count; i++)
        trace("row %u: %ls | %ls | %ls | %ls\n", i, Rows->Group[i], Rows->Kind[i], Rows->Title[i], Rows->Value[i]);
    CheckStructure(Rows);
    CheckScale(Rows);
    CheckVolume();
    CheckPowerMode();
    HeapFree(GetProcessHeap(), 0, Rows);
    CoUninitialize();
}
