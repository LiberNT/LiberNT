/*
 * togglekeys_probe: records the sound ToggleKeys plays, for
 * the ToggleKeys tones in LiberNT/LiberNT#1015.
 *
 * Questions it answers on Windows 11 (and later, on LiberNT with the same
 * binary):
 *   - What sound plays when Caps/Num/Scroll Lock turns on, and when it turns
 *     off? Is it a fixed tone (frequency, duration, sweep) or a sound-scheme
 *     file?
 *   - Does it play for injected input (SendInput)?
 *   - Nothing plays with ToggleKeys off (control).
 *
 * How: it captures everything the default playback device plays (WASAPI
 * loopback), logs each lock-key press with a low-level keyboard hook on the
 * same clock (QPC), then measures the sound after each press: onset delay,
 * duration and the dominant frequency every 10 ms. The whole capture is also
 * saved as togglekeys_probe.wav for listening or offline analysis.
 *
 * ToggleKeys is changed with fWinIni = 0 (nothing is written to the
 * registry) and restored on exit and on Ctrl+C. The lock keys' on/off states
 * are put back as they were.
 *
 * Requirements: an audio playback device (in a VM, add a sound card). Keep
 * other sounds quiet while it runs (close media players, mute notifications).
 *
 * Output: togglekeys_probe_log.txt and togglekeys_probe.wav in the current
 * directory.
 */

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>

/* GUIDs as published in the Windows SDK (mmdeviceapi.h, audioclient.h, ksmedia.h). */
static const GUID Probe_CLSID_MMDeviceEnumerator =
    { 0xBCDE0395, 0xE52F, 0x467C, { 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E } };
static const GUID Probe_IID_IMMDeviceEnumerator =
    { 0xA95664D2, 0x9614, 0x4F35, { 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6 } };
static const GUID Probe_IID_IAudioClient =
    { 0x1CB9AD4C, 0xDBFA, 0x4C32, { 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2 } };
static const GUID Probe_IID_IAudioCaptureClient =
    { 0xC8ADBD64, 0xE71E, 0x48A0, { 0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17 } };
static const GUID Probe_KSDATAFORMAT_SUBTYPE_IEEE_FLOAT =
    { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID Probe_KSDATAFORMAT_SUBTYPE_PCM =
    { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };

#define MAX_SECONDS   240
#define MAX_KEYS      256
#define WINDOW_MS     1500    /* sound searched for after each press */
#define FRAME_MS      10
#define SILENCE_DBFS  (-50.0)

/* ------------------------------------------------------------------------ */
/* Logging                                                                  */
/* ------------------------------------------------------------------------ */

static FILE *g_Log;

static void
Log(const char *Format, ...)
{
    va_list Args;

    va_start(Args, Format);
    vprintf(Format, Args);
    va_end(Args);
    if (g_Log)
    {
        va_start(Args, Format);
        vfprintf(g_Log, Format, Args);
        va_end(Args);
        fflush(g_Log);
    }
    fflush(stdout);
}

/* ------------------------------------------------------------------------ */
/* Settings save / restore                                                  */
/* ------------------------------------------------------------------------ */

static TOGGLEKEYS g_OrigTk;
static BOOL g_OrigLock[3];
static const UINT g_LockVk[3] = { VK_CAPITAL, VK_NUMLOCK, VK_SCROLL };
static volatile LONG g_Saved;

static BOOL
GetTk(TOGGLEKEYS *Tk)
{
    ZeroMemory(Tk, sizeof(*Tk));
    Tk->cbSize = sizeof(*Tk);
    return SystemParametersInfoW(SPI_GETTOGGLEKEYS, sizeof(*Tk), Tk, 0);
}

static BOOL
SetToggleKeys(BOOL On)
{
    TOGGLEKEYS Tk = g_OrigTk;

    Tk.cbSize = sizeof(Tk);
    Tk.dwFlags &= ~TKF_TOGGLEKEYSON;
    Tk.dwFlags |= TKF_AVAILABLE;
    if (On)
        Tk.dwFlags |= TKF_TOGGLEKEYSON;
    return SystemParametersInfoW(SPI_SETTOGGLEKEYS, sizeof(Tk), &Tk, 0);
}

static void
TapKey(UINT Vk)
{
    INPUT In[2];

    ZeroMemory(In, sizeof(In));
    In[0].type = INPUT_KEYBOARD;
    In[0].ki.wVk = (WORD)Vk;
    In[1] = In[0];
    In[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, In, sizeof(INPUT));
}

static BOOL
IsLocked(UINT Vk)
{
    return (GetKeyState((int)Vk) & 1) != 0;
}

static void
RestoreAll(void)
{
    UINT i;

    if (!InterlockedCompareExchange(&g_Saved, 0, 0))
        return;
    /* Put the lock states back first, with ToggleKeys off so it stays quiet. */
    SetToggleKeys(FALSE);
    for (i = 0; i < 3; i++)
    {
        if (IsLocked(g_LockVk[i]) != g_OrigLock[i])
            TapKey(g_LockVk[i]);
    }
    Sleep(100);
    SystemParametersInfoW(SPI_SETTOGGLEKEYS, sizeof(g_OrigTk), &g_OrigTk, 0);
}

static BOOL WINAPI
CtrlHandler(DWORD CtrlType)
{
    (void)CtrlType;
    RestoreAll();
    return FALSE;
}

/* ------------------------------------------------------------------------ */
/* Loopback capture                                                         */
/* ------------------------------------------------------------------------ */

static float *g_Audio;            /* mono, indexed by time since g_AudioQpc0 */
static UINT32 g_AudioCap;         /* capacity in samples */
static volatile UINT32 g_AudioLen;
static UINT32 g_Rate;
static UINT64 g_AudioQpc0;        /* 100 ns units, from IAudioCaptureClient */
static BOOL g_HaveQpc0;
static volatile LONG g_StopCapture;
static HANDLE g_CaptureThread;
static IAudioClient *g_Client;
static IAudioCaptureClient *g_Capture;
static WAVEFORMATEX *g_Fmt;
static BOOL g_IsFloat;

static UINT64
Qpc100ns(void)
{
    LARGE_INTEGER Now, Freq;

    QueryPerformanceCounter(&Now);
    QueryPerformanceFrequency(&Freq);
    return (UINT64)((double)Now.QuadPart * 1e7 / (double)Freq.QuadPart);
}

static float
ReadSample(const BYTE *Frame, UINT Channel)
{
    UINT Bytes = g_Fmt->wBitsPerSample / 8;
    const BYTE *P = Frame + Channel * Bytes;

    if (g_IsFloat)
        return *(const float *)P;
    if (Bytes == 2)
        return *(const SHORT *)P / 32768.0f;
    if (Bytes == 4)
        return (float)(*(const LONG *)P / 2147483648.0);
    if (Bytes == 3)
    {
        LONG V = (LONG)((P[0] << 8) | (P[1] << 16) | (P[2] << 24));
        return (float)(V / 2147483648.0);
    }
    return 0.0f;
}

static DWORD WINAPI
CaptureThread(void *Param)
{
    (void)Param;
    while (!InterlockedCompareExchange(&g_StopCapture, 0, 0))
    {
        UINT32 Packet = 0;

        Sleep(5);
        while (SUCCEEDED(IAudioCaptureClient_GetNextPacketSize(g_Capture, &Packet)) && Packet)
        {
            BYTE *Data;
            UINT32 Frames, i, c;
            DWORD Flags;
            UINT64 DevPos, QpcPos;
            UINT64 Index;

            if (FAILED(IAudioCaptureClient_GetBuffer(g_Capture, &Data, &Frames, &Flags, &DevPos, &QpcPos)))
                break;
            if (!g_HaveQpc0)
            {
                g_AudioQpc0 = QpcPos;
                g_HaveQpc0 = TRUE;
            }
            /*
             * Loopback delivers no packets while nothing plays, so place each
             * packet by its QPC timestamp instead of appending.
             */
            Index = (QpcPos - g_AudioQpc0) * g_Rate / 10000000ULL;
            for (i = 0; i < Frames; i++, Index++)
            {
                float Sum = 0.0f;

                if (Index >= g_AudioCap)
                    break;
                if (!(Flags & AUDCLNT_BUFFERFLAGS_SILENT))
                {
                    const BYTE *Frame = Data + (SIZE_T)i * g_Fmt->nBlockAlign;

                    for (c = 0; c < g_Fmt->nChannels; c++)
                        Sum += ReadSample(Frame, c);
                    Sum /= g_Fmt->nChannels;
                }
                g_Audio[Index] = Sum;
            }
            if (Index > g_AudioLen)
                g_AudioLen = (UINT32)min(Index, (UINT64)g_AudioCap);
            IAudioCaptureClient_ReleaseBuffer(g_Capture, Frames);
        }
    }
    return 0;
}

static BOOL
StartCapture(void)
{
    IMMDeviceEnumerator *Enum = NULL;
    IMMDevice *Dev = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&Probe_CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &Probe_IID_IMMDeviceEnumerator,
                          (void **)&Enum);
    if (FAILED(hr))
        goto Fail;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enum, eRender, eConsole, &Dev);
    if (FAILED(hr))
        goto Fail;
    hr = IMMDevice_Activate(Dev, &Probe_IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&g_Client);
    if (FAILED(hr))
        goto Fail;
    hr = IAudioClient_GetMixFormat(g_Client, &g_Fmt);
    if (FAILED(hr))
        goto Fail;

    g_IsFloat = g_Fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
    if (g_Fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
    {
        const WAVEFORMATEXTENSIBLE *Ext = (const WAVEFORMATEXTENSIBLE *)g_Fmt;

        if (IsEqualGUID(&Ext->SubFormat, &Probe_KSDATAFORMAT_SUBTYPE_IEEE_FLOAT))
            g_IsFloat = TRUE;
        else if (!IsEqualGUID(&Ext->SubFormat, &Probe_KSDATAFORMAT_SUBTYPE_PCM))
        {
            Log("Unsupported mix format subtype\n");
            goto Fail;
        }
    }
    g_Rate = g_Fmt->nSamplesPerSec;
    Log("Capture format: %u Hz, %u channel(s), %u bit, %s\n", g_Rate, g_Fmt->nChannels,
        g_Fmt->wBitsPerSample, g_IsFloat ? "float" : "PCM");

    hr = IAudioClient_Initialize(g_Client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                 10000000 /* 1 s buffer */, 0, g_Fmt, NULL);
    if (FAILED(hr))
        goto Fail;
    hr = IAudioClient_GetService(g_Client, &Probe_IID_IAudioCaptureClient, (void **)&g_Capture);
    if (FAILED(hr))
        goto Fail;

    g_AudioCap = g_Rate * MAX_SECONDS;
    g_Audio = (float *)calloc(g_AudioCap, sizeof(float));
    if (!g_Audio)
        goto Fail;

    hr = IAudioClient_Start(g_Client);
    if (FAILED(hr))
        goto Fail;
    g_CaptureThread = CreateThread(NULL, 0, CaptureThread, NULL, 0, NULL);
    if (Dev)
        IMMDevice_Release(Dev);
    if (Enum)
        IMMDeviceEnumerator_Release(Enum);
    return g_CaptureThread != NULL;

Fail:
    Log("Audio loopback capture failed (hr=0x%08lx). Is there a playback device?\n", hr);
    if (Dev)
        IMMDevice_Release(Dev);
    if (Enum)
        IMMDeviceEnumerator_Release(Enum);
    return FALSE;
}

static void
StopCapture(void)
{
    InterlockedExchange(&g_StopCapture, 1);
    if (g_CaptureThread)
    {
        WaitForSingleObject(g_CaptureThread, INFINITE);
        CloseHandle(g_CaptureThread);
    }
    if (g_Client)
        IAudioClient_Stop(g_Client);
}

/* ------------------------------------------------------------------------ */
/* Key log (low-level hook on its own thread)                               */
/* ------------------------------------------------------------------------ */

typedef struct _KEY_EVENT
{
    const char *Phase;
    UINT Vk;
    BOOL Injected;
    BOOL ExpectOn;       /* lock state expected after this press */
    UINT64 Qpc;          /* 100 ns */
} KEY_EVENT;

static KEY_EVENT g_Keys[MAX_KEYS];
static volatile LONG g_KeyCount;
static const char *volatile g_Phase = "";
static BOOL g_ExpectState[3];
static HHOOK g_Hook;
static DWORD g_HookThreadId;

static int
LockIndex(UINT Vk)
{
    int i;

    for (i = 0; i < 3; i++)
    {
        if (g_LockVk[i] == Vk)
            return i;
    }
    return -1;
}

static UINT g_LastDownVk;   /* filters typematic repeats: set on key down, cleared on its key up */

static LRESULT CALLBACK
LowLevelKeyboardProc(int Code, WPARAM wParam, LPARAM lParam)
{
    const KBDLLHOOKSTRUCT *Kb = (const KBDLLHOOKSTRUCT *)lParam;

    if (Code == HC_ACTION && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN))
    {
        int Lock = LockIndex(Kb->vkCode);

        /* Typematic repeats of a held lock key do not toggle it; log presses only. */
        if (Lock >= 0 && Kb->vkCode != g_LastDownVk)
        {
            LONG n = g_KeyCount;

            if (n < MAX_KEYS)
            {
                g_ExpectState[Lock] = !g_ExpectState[Lock];
                g_Keys[n].Phase = g_Phase;
                g_Keys[n].Vk = Kb->vkCode;
                g_Keys[n].Injected = (Kb->flags & LLKHF_INJECTED) != 0;
                g_Keys[n].ExpectOn = g_ExpectState[Lock];
                g_Keys[n].Qpc = Qpc100ns();
                InterlockedIncrement(&g_KeyCount);
            }
        }
        g_LastDownVk = Kb->vkCode;
    }
    else if (Code == HC_ACTION && (wParam == WM_KEYUP || wParam == WM_SYSKEYUP))
    {
        if (Kb->vkCode == g_LastDownVk)
            g_LastDownVk = 0;
    }
    return CallNextHookEx(g_Hook, Code, wParam, lParam);
}

static DWORD WINAPI
HookThread(void *Param)
{
    MSG Msg;

    (void)Param;
    g_Hook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, GetModuleHandleW(NULL), 0);
    if (!g_Hook)
    {
        Log("SetWindowsHookEx failed (%lu)\n", GetLastError());
        return 1;
    }
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
    UnhookWindowsHookEx(g_Hook);
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Analysis                                                                 */
/* ------------------------------------------------------------------------ */

static double
FrameDbfs(UINT32 Start, UINT32 Len)
{
    double Sum = 0.0;
    UINT32 i;

    for (i = 0; i < Len && Start + i < g_AudioLen; i++)
        Sum += (double)g_Audio[Start + i] * g_Audio[Start + i];
    if (!Len || Sum <= 0.0)
        return -200.0;
    return 10.0 * log10(Sum / Len);
}

/* Dominant frequency of a frame: DFT magnitude scan 50-8000 Hz, 5 Hz steps, with a Hann window. */
static double
FrameFreq(UINT32 Start, UINT32 Len)
{
    double Best = 0.0, BestMag = -1.0, F;
    const double Pi = 3.14159265358979323846;

    for (F = 50.0; F <= 8000.0 && F < g_Rate / 2.0; F += 5.0)
    {
        double Re = 0.0, Im = 0.0, W = 2.0 * Pi * F / g_Rate;
        UINT32 i;

        for (i = 0; i < Len && Start + i < g_AudioLen; i++)
        {
            double Hann = 0.5 - 0.5 * cos(2.0 * Pi * i / (Len - 1));
            double S = g_Audio[Start + i] * Hann;

            Re += S * cos(W * i);
            Im -= S * sin(W * i);
        }
        if (Re * Re + Im * Im > BestMag)
        {
            BestMag = Re * Re + Im * Im;
            Best = F;
        }
    }
    return Best;
}

static const char *
VkName(UINT Vk)
{
    switch (Vk)
    {
        case VK_CAPITAL: return "CapsLock";
        case VK_NUMLOCK: return "NumLock";
        case VK_SCROLL:  return "ScrollLock";
    }
    return "?";
}

static void
Analyze(void)
{
    LONG k, Count = g_KeyCount;
    UINT32 Frame = g_Rate * FRAME_MS / 1000;
    UINT32 FreqFrame = g_Rate * 40 / 1000;   /* 40 ms for frequency resolution */

    Log("\n=== Analysis: sound after each lock-key press (window %u ms) ===\n", WINDOW_MS);
    for (k = 0; k < Count; k++)
    {
        const KEY_EVENT *Ev = &g_Keys[k];
        INT64 Rel = (INT64)Ev->Qpc - (INT64)g_AudioQpc0;
        UINT32 Start, End, f, OnsetFrame = 0, LastLoud = 0, Loud = 0;
        double PeakDb = -200.0;

        Log("\n[%ld] phase=%s key=%s%s expected=%s at %.3f s\n", k, Ev->Phase, VkName(Ev->Vk),
            Ev->Injected ? " (INJECTED)" : "", Ev->ExpectOn ? "ON" : "OFF", Rel / 1e7);
        if (!g_HaveQpc0 || Rel < 0)
        {
            Log("    no audio captured at that time\n");
            continue;
        }
        Start = (UINT32)((UINT64)Rel * g_Rate / 10000000ULL);
        End = Start + g_Rate * WINDOW_MS / 1000;
        if (End > g_AudioLen)
            End = g_AudioLen;
        if (Start >= End)
        {
            Log("    SUMMARY: silence (no audio after the press)\n");
            continue;
        }

        for (f = Start; f + Frame <= End; f += Frame)
        {
            double Db = FrameDbfs(f, Frame);

            if (Db > PeakDb)
                PeakDb = Db;
            if (Db > SILENCE_DBFS)
            {
                if (!Loud)
                    OnsetFrame = f;
                Loud++;
                LastLoud = f;
            }
        }
        if (!Loud)
        {
            Log("    SUMMARY: silence (peak %.1f dBFS)\n", PeakDb);
            continue;
        }

        Log("    frequency track (every %u ms while loud):\n", FRAME_MS);
        {
            double FirstF = 0.0, LastF = 0.0, MinF = 1e9, MaxF = 0.0;
            BOOL First = TRUE;

            for (f = OnsetFrame; f <= LastLoud; f += Frame)
            {
                double Db = FrameDbfs(f, Frame), Hz;

                if (Db <= SILENCE_DBFS)
                    continue;
                Hz = FrameFreq(f, min(FreqFrame, End - f));
                Log("      +%6.1f ms  %7.1f Hz  %6.1f dBFS\n", (f - Start) * 1000.0 / g_Rate, Hz, Db);
                if (First)
                {
                    FirstF = Hz;
                    First = FALSE;
                }
                LastF = Hz;
                if (Hz < MinF)
                    MinF = Hz;
                if (Hz > MaxF)
                    MaxF = Hz;
            }
            Log("    SUMMARY: onset +%.1f ms, duration %.1f ms, peak %.1f dBFS, freq start %.0f Hz, end %.0f Hz, "
                "min %.0f, max %.0f\n",
                (OnsetFrame - Start) * 1000.0 / g_Rate, (LastLoud + Frame - OnsetFrame) * 1000.0 / g_Rate,
                PeakDb, FirstF, LastF, MinF, MaxF);
        }
    }
}

static void
WriteWav(const char *Path)
{
    FILE *F = fopen(Path, "wb");
    UINT32 i, DataBytes = g_AudioLen * 2, ByteRate = g_Rate * 2;
    UINT16 Pcm = 1, Channels = 1, Align = 2, Bits = 16;
    UINT32 FmtSize = 16, RiffSize = 36 + DataBytes;

    if (!F)
        return;
    fwrite("RIFF", 1, 4, F);
    fwrite(&RiffSize, 4, 1, F);
    fwrite("WAVEfmt ", 1, 8, F);
    fwrite(&FmtSize, 4, 1, F);
    fwrite(&Pcm, 2, 1, F);
    fwrite(&Channels, 2, 1, F);
    fwrite(&g_Rate, 4, 1, F);
    fwrite(&ByteRate, 4, 1, F);
    fwrite(&Align, 2, 1, F);
    fwrite(&Bits, 2, 1, F);
    fwrite("data", 1, 4, F);
    fwrite(&DataBytes, 4, 1, F);
    for (i = 0; i < g_AudioLen; i++)
    {
        float S = g_Audio[i];
        SHORT V;

        if (S > 1.0f)
            S = 1.0f;
        if (S < -1.0f)
            S = -1.0f;
        V = (SHORT)(S * 32767.0f);
        fwrite(&V, 2, 1, F);
    }
    fclose(F);
}

/* ------------------------------------------------------------------------ */
/* Scheme sounds, for comparison                                            */
/* ------------------------------------------------------------------------ */

static void
LogSchemeSound(const WCHAR *Event)
{
    WCHAR Key[256], Value[MAX_PATH];
    DWORD Size = sizeof(Value);

    _snwprintf(Key, ARRAYSIZE(Key), L"AppEvents\\Schemes\\Apps\\.Default\\%s\\.Current", Event);
    Key[ARRAYSIZE(Key) - 1] = 0;
    Value[0] = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, Key, NULL, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL,
                     Value, &Size) != ERROR_SUCCESS)
    {
        lstrcpyW(Value, L"(not set)");
    }
    Log("    %-18ls %ls\n", Event, Value);
}

/* ------------------------------------------------------------------------ */
/* Main                                                                     */
/* ------------------------------------------------------------------------ */

static void
WaitEnter(const char *Prompt)
{
    char Line[16];

    Log("\n%s\n", Prompt);
    printf("Press Enter here when done... ");
    fflush(stdout);
    fgets(Line, sizeof(Line), stdin);
}

static void
SyncExpected(void)
{
    UINT i;

    for (i = 0; i < 3; i++)
        g_ExpectState[i] = IsLocked(g_LockVk[i]);
}

int
main(void)
{
    UINT i;
    HANDLE Hook;

    g_Log = fopen("togglekeys_probe_log.txt", "w");
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED)))
    {
        Log("CoInitializeEx failed\n");
        return 1;
    }

    if (!GetTk(&g_OrigTk))
    {
        Log("SPI_GETTOGGLEKEYS failed (%lu)\n", GetLastError());
        return 1;
    }
    for (i = 0; i < 3; i++)
        g_OrigLock[i] = IsLocked(g_LockVk[i]);
    InterlockedExchange(&g_Saved, 1);
    SetConsoleCtrlHandler(CtrlHandler, TRUE);

    Log("togglekeys_probe\nOriginal TOGGLEKEYS dwFlags=0x%08lx; CapsLock=%d NumLock=%d ScrollLock=%d\n",
        g_OrigTk.dwFlags, g_OrigLock[0], g_OrigLock[1], g_OrigLock[2]);
    Log("Current scheme sounds (LiberNT today plays SystemAsterisk for on, SystemDefault for off):\n");
    LogSchemeSound(L"SystemAsterisk");
    LogSchemeSound(L"SystemDefault");
    LogSchemeSound(L".Default");

    if (!StartCapture())
    {
        RestoreAll();
        return 1;
    }
    Hook = CreateThread(NULL, 0, HookThread, NULL, 0, &g_HookThreadId);
    Sleep(300);

    /* Phase A: ToggleKeys on, physical keys. */
    SyncExpected();
    g_Phase = "A-on-physical";
    if (!SetToggleKeys(TRUE))
        Log("SPI_SETTOGGLEKEYS(on) failed (%lu)\n", GetLastError());
    WaitEnter("PHASE A (ToggleKeys ON): on the PHYSICAL keyboard, press and release each key with about 2 s "
              "between presses:\n  Caps Lock x4, then Num Lock x2, then Scroll Lock x2 (if you have one).");

    /* Phase B: ToggleKeys off, control. */
    SyncExpected();
    g_Phase = "B-off-physical";
    SetToggleKeys(FALSE);
    WaitEnter("PHASE B (ToggleKeys OFF, control): press Caps Lock x2, about 2 s apart.");

    /* Phase C: ToggleKeys on, injected input. */
    SyncExpected();
    g_Phase = "C-on-injected";
    SetToggleKeys(TRUE);
    Log("\nPHASE C (ToggleKeys ON, injected): the probe sends Caps Lock x2 with SendInput. Don't type.\n");
    Sleep(1000);
    TapKey(VK_CAPITAL);
    Sleep(2000);
    TapKey(VK_CAPITAL);
    Sleep(2000);

    g_Phase = "";
    PostThreadMessageW(g_HookThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Hook, 2000);
    StopCapture();
    RestoreAll();

    Analyze();
    WriteWav("togglekeys_probe.wav");
    Log("\nSaved togglekeys_probe.wav (%.1f s, %u Hz mono). Settings restored.\n",
        g_Rate ? (double)g_AudioLen / g_Rate : 0.0, g_Rate);

    if (g_Log)
        fclose(g_Log);
    CoUninitialize();
    return 0;
}
