/*
 * PROJECT:     LiberNT audio diagnostics
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Install the Pi 4 HDMI0 endpoint and exercise PCM playback
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <windows.h>
#include <winioctl.h>
#include <rpiq.h>
#include <dpfilter.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static BOOL
PwmClockProperty(HANDLE Device, ULONG Tag, ULONG *Value)
{
    ULONG Message[8] = {0};
    DWORD Bytes = sizeof(Message);
    DWORD Returned = 0;
    Message[0] = Bytes;
    Message[2] = Tag;
    Message[3] = Bytes - 6 * sizeof(ULONG);
    Message[5] = MAILBOX_CLOCK_ID_PWM;
    Message[6] = *Value;
    if (!DeviceIoControl(Device, IOCTL_MAILBOX_PROPERTY, Message, Bytes,
                         Message, Bytes, &Returned, NULL))
    {
        printf("PWM tag %08lx failed: %lu\n", Tag, GetLastError());
        return FALSE;
    }
    printf("PWM tag %08lx: bytes=%lu response=%08lx length=%08lx id=%lu value=%lu\n",
           Tag, Returned, Message[1], Message[4], Message[5], Message[6]);
    if (Returned != Bytes || Message[1] != RESPONSE_SUCCESS || Message[2] != Tag ||
        (Message[4] & 0x80000000) == 0 || (Message[4] & 0x7fffffff) < 8 ||
        Message[5] != MAILBOX_CLOCK_ID_PWM)
    {
        puts("Invalid firmware clock response");
        return FALSE;
    }
    *Value = Message[6];
    return TRUE;
}

static int
QueryPwmClock(void)
{
    static const ULONG Tags[] = {0x30001, TAG_ID_GET_CLOCK_RATE, 0x30047};
    HANDLE Device;
    ULONG Index;
    int Failed = 0;

    Device = CreateFileW(RPIQ_USERMODE_PATH, GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Device == INVALID_HANDLE_VALUE)
    {
        printf("Cannot open RPIQ: %lu\n", GetLastError());
        return 1;
    }
    for (Index = 0; Index < ARRAYSIZE(Tags); ++Index)
    {
        ULONG Value = 0;
        if (!PwmClockProperty(Device, Tags[Index], &Value))
            Failed = 1;
    }
    CloseHandle(Device);
    return Failed;
}

static int
Install(const char *Path)
{
    static const WCHAR HardwareId[] = L"ROOT\\RPI4HDMI\0";
    static const WCHAR InstanceId[] = L"ROOT\\RPI4HDMI\\0000";
    WCHAR Inf[MAX_PATH], FullPath[MAX_PATH], ClassName[MAX_CLASS_NAME_LEN];
    GUID Class;
    HDEVINFO Set;
    SP_DEVINFO_DATA Data;
    SP_DEVINSTALL_PARAMS_W Params;
    SP_DRVINFO_DATA_W Driver;
    BOOL Created = FALSE, Success = FALSE;
    DWORD Length, Error;

    if (!MultiByteToWideChar(CP_ACP, 0, Path, -1, Inf, ARRAYSIZE(Inf)))
    {
        printf("Cannot convert INF path: %lu\n", GetLastError());
        return 1;
    }
    Length = GetFullPathNameW(Inf, ARRAYSIZE(FullPath), FullPath, NULL);
    if (!Length || Length >= ARRAYSIZE(FullPath) ||
        !SetupDiGetINFClassW(FullPath, &Class, ClassName, ARRAYSIZE(ClassName), NULL))
    {
        printf("Cannot read INF: %lu\n", GetLastError());
        return 1;
    }
    Set = SetupDiCreateDeviceInfoList(&Class, NULL);
    if (Set == INVALID_HANDLE_VALUE)
    {
        printf("SetupDiCreateDeviceInfoList: %lu\n", GetLastError());
        return 1;
    }
    ZeroMemory(&Data, sizeof(Data));
    Data.cbSize = sizeof(Data);
    if (!SetupDiOpenDeviceInfoW(Set, InstanceId, NULL, 0, &Data))
    {
        Error = GetLastError();
        if (Error != ERROR_NO_SUCH_DEVINST && Error != ERROR_INVALID_DEVINST_NAME)
        {
            printf("SetupDiOpenDeviceInfo: %lu\n", Error);
            goto Done;
        }
        if (!SetupDiCreateDeviceInfoW(Set, InstanceId, &Class,
                                     L"Raspberry Pi 4 HDMI0 Audio", NULL, 0, &Data) ||
            !SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID,
                                              (const BYTE *)HardwareId, sizeof(HardwareId)) ||
            !SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data))
        {
            printf("Cannot register HDMI0 device: %lu\n", GetLastError());
            goto Done;
        }
        Created = TRUE;
    }
    ZeroMemory(&Params, sizeof(Params));
    Params.cbSize = sizeof(Params);
    ZeroMemory(&Driver, sizeof(Driver));
    Driver.cbSize = sizeof(Driver);
    if (!SetupDiGetDeviceInstallParamsW(Set, &Data, &Params))
    {
        printf("Cannot read install parameters: %lu\n", GetLastError());
        goto Rollback;
    }
    Params.Flags |= DI_ENUMSINGLEINF | DI_QUIETINSTALL;
    wcscpy(Params.DriverPath, FullPath);
    if (!SetupDiSetDeviceInstallParamsW(Set, &Data, &Params) ||
        !SetupDiBuildDriverInfoList(Set, &Data, SPDIT_COMPATDRIVER) ||
        !SetupDiEnumDriverInfoW(Set, &Data, SPDIT_COMPATDRIVER, 0, &Driver) ||
        !SetupDiSetSelectedDriverW(Set, &Data, &Driver))
    {
        printf("Cannot select HDMI0 driver: %lu\n", GetLastError());
        goto Rollback;
    }
    Success = SetupDiCallClassInstaller(DIF_INSTALLDEVICE, Set, &Data);
    Error = GetLastError();
    SetupDiDestroyDriverInfoList(Set, &Data, SPDIT_COMPATDRIVER);
    SetLastError(Error);
Rollback:
    if (!Success)
    {
        printf("Driver installation failed: %lu\n", GetLastError());
        if (Created && !SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data))
            printf("Cannot remove failed device: %lu\n", GetLastError());
    }
    else if (!SetupDiGetDeviceInstallParamsW(Set, &Data, &Params))
    {
        printf("Cannot read completed install parameters: %lu\n", GetLastError());
        Success = FALSE;
    }
    else
        printf("HDMI0 driver installed; reboot required: %s\n",
               (Params.Flags & (DI_NEEDRESTART | DI_NEEDREBOOT)) ? "yes" : "no");
Done:
    SetupDiDestroyDeviceInfoList(Set);
    return Success ? 0 : 1;
}

static int
Play(UINT Device, DWORD SampleRate, BOOL Trace)
{
    WAVEFORMATEX Format = {WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
    WAVEHDR Header;
    HWAVEOUT Wave;
    HANDLE Event;
    SHORT *Samples;
    MMRESULT Result;
    DWORD Wait, Start;
    MMTIME Position;
    int Failed = 1;
    BOOL ClockQueried = FALSE;
    BOOL ClockQueryFailed = FALSE;

    Format.nSamplesPerSec = SampleRate;
    Format.nAvgBytesPerSec = SampleRate * Format.nBlockAlign;
    Samples = HeapAlloc(GetProcessHeap(), 0, Format.nAvgBytesPerSec);
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!Samples || !Event)
    {
        printf("Cannot allocate playback resources: %lu\n", GetLastError());
        goto Done;
    }
    for (UINT Frame = 0; Frame < Format.nSamplesPerSec; ++Frame)
    {
        LONG Phase = (Frame * 440 % Format.nSamplesPerSec) * 4096 / Format.nSamplesPerSec;
        SHORT Value = (SHORT)((Phase < 2048 ? Phase : 4096 - Phase) - 1024);
        Samples[Frame * 2] = Samples[Frame * 2 + 1] = Value;
    }
    Result = waveOutOpen(&Wave, Device, &Format, (DWORD_PTR)Event, 0, CALLBACK_EVENT);
    printf("waveOutOpen(%u): %u\n", Device, Result);
    if (Result != MMSYSERR_NOERROR)
        goto Done;
    ResetEvent(Event);
    ZeroMemory(&Header, sizeof(Header));
    Header.lpData = (LPSTR)Samples;
    Header.dwBufferLength = Format.nAvgBytesPerSec;
    Result = waveOutPrepareHeader(Wave, &Header, sizeof(Header));
    printf("waveOutPrepareHeader: %u\n", Result);
    if (Result == MMSYSERR_NOERROR)
    {
        Result = waveOutWrite(Wave, &Header, sizeof(Header));
        printf("waveOutWrite: %u\n", Result);
        if (Result == MMSYSERR_NOERROR)
        {
            Start = GetTickCount();
            do
            {
                Wait = WaitForSingleObject(Event, 100);
                if (Trace && !ClockQueried && GetTickCount() - Start >= 500)
                {
                    ClockQueryFailed = QueryPwmClock() != 0;
                    if (ClockQueryFailed)
                        break;
                    ClockQueried = TRUE;
                }
            } while (Wait != WAIT_FAILED && !(Header.dwFlags & WHDR_DONE) &&
                     GetTickCount() - Start < 4000);
            ZeroMemory(&Position, sizeof(Position));
            Position.wType = TIME_BYTES;
            Result = waveOutGetPosition(Wave, &Position, sizeof(Position));
            printf("completion=%u elapsed=%lu position status=%u type=%u bytes=%lu\n",
                   !!(Header.dwFlags & WHDR_DONE), GetTickCount() - Start,
                   Result, Position.wType, Position.u.cb);
            Failed = ClockQueryFailed || Wait == WAIT_FAILED || !(Header.dwFlags & WHDR_DONE) ||
                     Result != MMSYSERR_NOERROR;
        }
        Result = waveOutReset(Wave);
        printf("waveOutReset: %u\n", Result);
        Failed |= Result != MMSYSERR_NOERROR;
        Result = waveOutUnprepareHeader(Wave, &Header, sizeof(Header));
        printf("waveOutUnprepareHeader: %u\n", Result);
        Failed |= Result != MMSYSERR_NOERROR;
    }
    Result = waveOutClose(Wave);
    printf("waveOutClose: %u\n", Result);
    Failed |= Result != MMSYSERR_NOERROR;
    if (Result != MMSYSERR_NOERROR)
        return 1;
Done:
    if (Event)
        CloseHandle(Event);
    if (Samples)
        HeapFree(GetProcessHeap(), 0, Samples);
    return Failed;
}

static int
TracePlay(UINT Device, DWORD SampleRate)
{
    typedef LONG (WINAPI *QUERY_FILTER)(ULONG, ULONG);
    typedef LONG (WINAPI *SET_FILTER)(ULONG, ULONG, BOOLEAN);
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    QUERY_FILTER Query;
    SET_FILTER Set;
    LONG Previous, Status;
    HANDLE Token;
    TOKEN_PRIVILEGES Privileges = {0}, SavedPrivileges = {0};
    DWORD SavedSize = sizeof(SavedPrivileges);
    int Failed = 1;

    if (!Ntdll)
    {
        printf("Cannot find ntdll: %lu\n", GetLastError());
        return 1;
    }
    Query = (QUERY_FILTER)GetProcAddress(Ntdll, "DbgQueryDebugFilterState");
    Set = (SET_FILTER)GetProcAddress(Ntdll, "DbgSetDebugFilterState");
    if (!Query || !Set)
    {
        printf("Cannot resolve debug filter functions: %lu\n", GetLastError());
        return 1;
    }
    Previous = Query(DPFLTR_DEFAULT_ID, DPFLTR_INFO_LEVEL);
    if (Previous < 0)
    {
        printf("Cannot query debug filter: %08lx\n", Previous);
        return 1;
    }
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &Token))
    {
        printf("Cannot open process token: %lu\n", GetLastError());
        return 1;
    }
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (!LookupPrivilegeValue(NULL, SE_DEBUG_NAME, &Privileges.Privileges[0].Luid))
    {
        printf("Cannot find debug privilege: %lu\n", GetLastError());
        CloseHandle(Token);
        return 1;
    }
    SetLastError(ERROR_SUCCESS);
    if (!AdjustTokenPrivileges(Token, FALSE, &Privileges, sizeof(SavedPrivileges),
                               &SavedPrivileges, &SavedSize) ||
        GetLastError() != ERROR_SUCCESS)
    {
        printf("Cannot enable debug privilege: %lu\n", GetLastError());
        CloseHandle(Token);
        return 1;
    }
    Status = Set(DPFLTR_DEFAULT_ID, DPFLTR_INFO_LEVEL, TRUE);
    if (Status < 0)
    {
        printf("Cannot enable debug filter: %08lx\n", Status);
        goto RestorePrivilege;
    }
    Failed = Play(Device, SampleRate, TRUE);
    Status = Set(DPFLTR_DEFAULT_ID, DPFLTR_INFO_LEVEL, Previous != 0);
    if (Status < 0)
    {
        printf("Cannot restore debug filter: %08lx\n", Status);
        Failed = 1;
    }
RestorePrivilege:
    if (!AdjustTokenPrivileges(Token, FALSE, &SavedPrivileges, 0, NULL, NULL))
    {
        printf("Cannot restore debug privilege: %lu\n", GetLastError());
        Failed = 1;
    }
    CloseHandle(Token);
    return Failed;
}

int main(int argc, char **argv)
{
    UINT Count, Index;
    UINT Headphones = (UINT)-1;
    UINT HdmiCount = 0;
    BOOL DuplicateHeadphones = FALSE;
    WAVEOUTCAPSA Caps;
    MMRESULT Result;

    if (argc == 3 && !strcmp(argv[1], "--install"))
        return Install(argv[2]);
    if (argc == 2 && !strcmp(argv[1], "--pwm-clock"))
        return QueryPwmClock();
    Count = waveOutGetNumDevs();
    printf("Wave output devices: %u; mixer devices: %u\n", Count, mixerGetNumDevs());
    for (Index = 0; Index < Count; ++Index)
    {
        Result = waveOutGetDevCapsA(Index, &Caps, sizeof(Caps));
        if (Result != MMSYSERR_NOERROR)
        {
            printf("waveOutGetDevCaps(%u): %u\n", Index, Result);
            return 1;
        }
        printf("%u: %s, channels=%u, formats=%08lx\n",
               Index, Caps.szPname, Caps.wChannels, Caps.dwFormats);
        if (strstr(Caps.szPname, "Raspberry Pi HDMI"))
            ++HdmiCount;
        if (strstr(Caps.szPname, "Raspberry Pi Speaker"))
        {
            if (Headphones != (UINT)-1)
                DuplicateHeadphones = TRUE;
            Headphones = Index;
        }
    }
    if (argc == 2 && !strcmp(argv[1], "--require-pi4"))
    {
        if (Headphones == (UINT)-1 || DuplicateHeadphones || HdmiCount != 1)
        {
            puts("FAIL: expected one Raspberry Pi headphone endpoint and one HDMI endpoint");
            return 1;
        }
        puts("PASS: Raspberry Pi headphone and HDMI endpoints are both present");
        return 0;
    }
    if ((argc == 3 || argc == 4) &&
        (!strcmp(argv[1], "--play") || !strcmp(argv[1], "--play-trace")))
    {
        char *End;
        unsigned long Device;
        if (!strcmp(argv[2], "headphones"))
        {
            if (Headphones == (UINT)-1 || DuplicateHeadphones)
            {
                puts("Cannot identify a unique Raspberry Pi Speaker endpoint");
                return 1;
            }
            Device = Headphones;
        }
        else
        {
            Device = strtoul(argv[2], &End, 10);
            if (!argv[2][0] || *End || Device >= Count)
            {
                puts("Invalid output device index");
                return 1;
            }
        }
        DWORD SampleRate = 48000;
        if (argc == 4)
        {
            unsigned long Rate = strtoul(argv[3], &End, 10);
            if (!argv[3][0] || *End || (Rate != 44100 && Rate != 48000))
            {
                puts("Sample rate must be 44100 or 48000");
                return 1;
            }
            SampleRate = Rate;
        }
        return !strcmp(argv[1], "--play-trace") ?
            TracePlay((UINT)Device, SampleRate) : Play((UINT)Device, SampleRate, FALSE);
    }
    if (argc != 1)
    {
        puts("Usage: rpiaudiotest [--play[-trace] <device-index|headphones> [44100|48000] | --install <rpi5hdmi.inf> | --pwm-clock | --require-pi4]");
        return 1;
    }
    return Count ? 0 : 1;
}
