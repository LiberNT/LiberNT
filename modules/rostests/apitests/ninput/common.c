/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Helpers of the interaction context tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define DEFINE_FUNCTION(Name, Arguments) HRESULT (WINAPI *ic##Name)Arguments;
NINPUT_FUNCTIONS(DEFINE_FUNCTION)

HRESULT (WINAPI *icGetInertiaEnd)(HINTERACTIONCONTEXT, MANIPULATION_TRANSFORM *, UINT32 *, UINT32 *, UINT32 *);
HRESULT (WINAPI *icProcessInertiaWithTime)(HINTERACTIONCONTEXT, UINT64);
HRESULT (WINAPI *icStopWithTime)(HINTERACTIONCONTEXT, UINT64);
HRESULT (WINAPI *icOutputPrediction)(HINTERACTIONCONTEXT, UINT32, UINT32, UINT32, UINT32, MANIPULATION_TRANSFORM *);

LARGE_INTEGER Frequency;

static const WCHAR PredictionKey[] = L"SOFTWARE\\Microsoft\\TouchPrediction";
static BOOL PredictionDisabled;

/* A touch point is moved ahead of the finger unless the machine's touch prediction latency is 0 when ninput loads */
static HMODULE LoadWithoutPrediction(void)
{
    DWORD Zero = 0, Old = 0, Size = sizeof(Old), Type, Disposition;
    HMODULE Module;
    LSTATUS Had;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, PredictionKey, 0, NULL, 0, KEY_READ | KEY_WRITE | DELETE, NULL, &Key,
                        &Disposition) != ERROR_SUCCESS)
    {
        return LoadLibraryW(L"ninput.dll");
    }

    Had = RegQueryValueExW(Key, L"Latency", NULL, &Type, (BYTE *)&Old, &Size);
    PredictionDisabled = RegSetValueExW(Key, L"Latency", 0, REG_DWORD, (BYTE *)&Zero, sizeof(Zero)) == ERROR_SUCCESS;
    Module = LoadLibraryW(L"ninput.dll");
    if (Module)
    {
        HRESULT (WINAPI *Create)(HINTERACTIONCONTEXT *) = (void *)GetProcAddress(Module, "CreateInteractionContext");
        HRESULT (WINAPI *Destroy)(HINTERACTIONCONTEXT) = (void *)GetProcAddress(Module, "DestroyInteractionContext");
        HINTERACTIONCONTEXT Context;

        if (Create && Destroy && SUCCEEDED(Create(&Context)))
            Destroy(Context);
    }

    if (Had == ERROR_SUCCESS)
        RegSetValueExW(Key, L"Latency", 0, Type, (BYTE *)&Old, Size);
    else
        RegDeleteValueW(Key, L"Latency");
    RegCloseKey(Key);
    if (Disposition == REG_CREATED_NEW_KEY)
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, PredictionKey);
    return Module;
}

BOOL TouchIsUnpredicted(void)
{
    return PredictionDisabled;
}

BOOL LoadInteractionContext(void)
{
    static HMODULE Module;
    BOOL Complete = TRUE;

    if (Module)
        return TRUE;

    QueryPerformanceFrequency(&Frequency);
    Module = LoadWithoutPrediction();
    ok(Module != NULL, "ninput.dll does not load, error %lu\n", GetLastError());
    if (!Module)
        return FALSE;

#define LOAD_FUNCTION(Name, Arguments) \
    ic##Name = (void *)GetProcAddress(Module, #Name "InteractionContext"); \
    ok(ic##Name != NULL, #Name "InteractionContext is missing\n"); \
    Complete = Complete && ic##Name;
    NINPUT_FUNCTIONS(LOAD_FUNCTION)

    icGetInertiaEnd = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(2500));
    icProcessInertiaWithTime = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(2501));
    icStopWithTime = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(2502));
    icOutputPrediction = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(2505));
    ok(icGetInertiaEnd && icProcessInertiaWithTime && icStopWithTime && icOutputPrediction,
       "an export by number is missing: 2500 %p 2501 %p 2502 %p 2505 %p\n",
       icGetInertiaEnd, icProcessInertiaWithTime, icStopWithTime, icOutputPrediction);
    Complete = Complete && icGetInertiaEnd && icProcessInertiaWithTime && icStopWithTime && icOutputPrediction;

    if (!Complete)
        Module = NULL;
    return Complete;
}

HINTERACTIONCONTEXT NewContext(UINT32 Manipulation, INTERACTION_CONTEXT_OUTPUT_CALLBACK Callback, void *Data)
{
    INTERACTION_CONTEXT_CONFIGURATION Configuration[] =
    {
        { INTERACTION_ID_MANIPULATION, Manipulation },
        { INTERACTION_ID_TAP, INTERACTION_CONFIGURATION_FLAG_TAP | INTERACTION_CONFIGURATION_FLAG_TAP_DOUBLE },
        { INTERACTION_ID_SECONDARY_TAP, INTERACTION_CONFIGURATION_FLAG_SECONDARY_TAP },
        { INTERACTION_ID_HOLD, INTERACTION_CONFIGURATION_FLAG_HOLD }
    };
    HINTERACTIONCONTEXT Context = NULL;
    HRESULT Result;

    Result = icCreate(&Context);
    ok(Result == S_OK && Context, "create returned 0x%08lx\n", Result);
    if (Result != S_OK)
        return NULL;

    ok_hex(icRegisterOutputCallback(Context, Callback, Data), S_OK);
    ok_hex(icSetInteractionConfiguration(Context, _countof(Configuration), Configuration), S_OK);
    ok_hex(icSetProperty(Context, INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS, FALSE), S_OK);
    ok_hex(icSetProperty(Context, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, FALSE), S_OK);
    return Context;
}

/* Events: d down, r down with the second button, m move in contact, h hover, u up, c canceled, w wheel, x horizontal wheel */
void FillPointer(POINTER_INFO *Pointer, UINT32 Id, POINTER_INPUT_TYPE Type, char Event, LONG X, LONG Y, UINT64 Time)
{
    static UINT32 Frame;
    static UINT64 LastTime;
    UINT32 Flags;

    if (Time != LastTime)
        Frame++;
    LastTime = Time;

    switch (Event | 0x20)
    {
        case 'd':
            Flags = POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON;
            break;
        case 'r':
            Flags = POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_SECONDBUTTON;
            break;
        case 'm':
            Flags = POINTER_FLAG_UPDATE | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON;
            break;
        case 'h':
            Flags = POINTER_FLAG_UPDATE | POINTER_FLAG_INRANGE;
            break;
        case 'c':
            Flags = POINTER_FLAG_UP | POINTER_FLAG_CANCELED;
            break;
        case 'w':
            Flags = POINTER_FLAG_WHEEL | POINTER_FLAG_INRANGE;
            break;
        case 'x':
            Flags = POINTER_FLAG_HWHEEL | POINTER_FLAG_INRANGE;
            break;
        default:
            Flags = POINTER_FLAG_UP;
            break;
    }
    if (!(Event & 0x20))
        Flags |= POINTER_FLAG_PRIMARY;

    ZeroMemory(Pointer, sizeof(*Pointer));
    Pointer->pointerType = Type;
    Pointer->pointerId = Id;
    Pointer->frameId = Frame;
    Pointer->pointerFlags = Flags;
    Pointer->sourceDevice = INVALID_HANDLE_VALUE;
    Pointer->ptHimetricLocation.x = Pointer->ptHimetricLocationRaw.x = X;
    Pointer->ptHimetricLocation.y = Pointer->ptHimetricLocationRaw.y = Y;
    Pointer->ptPixelLocation.x = Pointer->ptPixelLocationRaw.x = MulDiv(X, 96, 2540);
    Pointer->ptPixelLocation.y = Pointer->ptPixelLocationRaw.y = MulDiv(Y, 96, 2540);
    Pointer->historyCount = 1;
    Pointer->dwTime = (DWORD)((PACKET_ORIGIN_US + Time) / 1000);
    Pointer->PerformanceCount = (PACKET_ORIGIN_US + Time) / 1000000 * Frequency.QuadPart +
                                (PACKET_ORIGIN_US + Time) % 1000000 * Frequency.QuadPart / 1000000;
}

UINT64 ClockMicroseconds(void)
{
    LARGE_INTEGER Now;

    QueryPerformanceCounter(&Now);
    return Now.QuadPart / Frequency.QuadPart * 1000000 + Now.QuadPart % Frequency.QuadPart * 1000000 / Frequency.QuadPart;
}
