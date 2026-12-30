/*
 * PROJECT:     LiberNT XInput
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bluetooth gamepads that XInput reads through their HID reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "hidpad.h"

#define HIDPAD_GUIDE 0x0400
#define HIDPAD_USAGE_AC_HOME 0x223
#define HIDPAD_USAGE_AC_BACK 0x224
#define HIDPAD_USAGE_MAIN_MENU 0x85

#define HIDPAD_PID_DURATION 0x50
#define HIDPAD_PID_MAGNITUDE 0x70
#define HIDPAD_PID_LOOP_COUNT 0x7C
#define HIDPAD_PID_ENABLE_ACTUATORS 0x97
#define HIDPAD_PID_START_DELAY 0xA7
#define HIDPAD_ACTUATORS 4
#define HIDPAD_BOTH_MOTORS 3
#define HIDPAD_ALL_MOTORS 15

#define HIDPAD_REQUIRED_BUTTONS \
    (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_LEFT_SHOULDER | \
     XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB)
#define HIDPAD_DPAD \
    (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT)

typedef struct _HIDPAD_LAYOUT
{
    struct
    {
        USAGE UsagePage;
        USAGE Usage;
    } Axes[HidPadAxes];
    struct
    {
        USAGE UsagePage;
        USAGE Usage;
        WORD Button;
    } Buttons[14];
} HIDPAD_LAYOUT;

static const HIDPAD_LAYOUT Layouts[] =
{
    {
        {
            { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X }, { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Y },
            { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Z }, { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_RZ },
            { HID_USAGE_PAGE_SIMULATION, HID_USAGE_SIMULATION_BRAKE },
            { HID_USAGE_PAGE_SIMULATION, HID_USAGE_SIMULATION_ACCELERATOR },
            { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_HATSWITCH }
        },
        {
            { HID_USAGE_PAGE_BUTTON, 1, XINPUT_GAMEPAD_A }, { HID_USAGE_PAGE_BUTTON, 2, XINPUT_GAMEPAD_B },
            { HID_USAGE_PAGE_BUTTON, 4, XINPUT_GAMEPAD_X }, { HID_USAGE_PAGE_BUTTON, 5, XINPUT_GAMEPAD_Y },
            { HID_USAGE_PAGE_BUTTON, 7, XINPUT_GAMEPAD_LEFT_SHOULDER },
            { HID_USAGE_PAGE_BUTTON, 8, XINPUT_GAMEPAD_RIGHT_SHOULDER },
            { HID_USAGE_PAGE_BUTTON, 11, XINPUT_GAMEPAD_BACK }, { HID_USAGE_PAGE_BUTTON, 12, XINPUT_GAMEPAD_START },
            { HID_USAGE_PAGE_BUTTON, 13, HIDPAD_GUIDE },
            { HID_USAGE_PAGE_BUTTON, 14, XINPUT_GAMEPAD_LEFT_THUMB },
            { HID_USAGE_PAGE_BUTTON, 15, XINPUT_GAMEPAD_RIGHT_THUMB },
            { HID_USAGE_PAGE_CONSUMER, HIDPAD_USAGE_AC_BACK, XINPUT_GAMEPAD_BACK },
            { HID_USAGE_PAGE_CONSUMER, HIDPAD_USAGE_AC_HOME, HIDPAD_GUIDE }
        }
    },
    {
        {
            { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X }, { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Y },
            { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_RX }, { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_RY },
            { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Z }, { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_RZ },
            { HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_HATSWITCH }
        },
        {
            { HID_USAGE_PAGE_BUTTON, 1, XINPUT_GAMEPAD_A }, { HID_USAGE_PAGE_BUTTON, 2, XINPUT_GAMEPAD_B },
            { HID_USAGE_PAGE_BUTTON, 3, XINPUT_GAMEPAD_X }, { HID_USAGE_PAGE_BUTTON, 4, XINPUT_GAMEPAD_Y },
            { HID_USAGE_PAGE_BUTTON, 5, XINPUT_GAMEPAD_LEFT_SHOULDER },
            { HID_USAGE_PAGE_BUTTON, 6, XINPUT_GAMEPAD_RIGHT_SHOULDER },
            { HID_USAGE_PAGE_BUTTON, 7, XINPUT_GAMEPAD_BACK }, { HID_USAGE_PAGE_BUTTON, 8, XINPUT_GAMEPAD_START },
            { HID_USAGE_PAGE_BUTTON, 9, XINPUT_GAMEPAD_LEFT_THUMB },
            { HID_USAGE_PAGE_BUTTON, 10, XINPUT_GAMEPAD_RIGHT_THUMB },
            { HID_USAGE_PAGE_GENERIC, HIDPAD_USAGE_MAIN_MENU, HIDPAD_GUIDE },
            { HID_USAGE_PAGE_CONSUMER, HIDPAD_USAGE_AC_HOME, HIDPAD_GUIDE }
        }
    }
};

static const USAGE ButtonPages[] = { HID_USAGE_PAGE_BUTTON, HID_USAGE_PAGE_CONSUMER, HID_USAGE_PAGE_GENERIC };

static BOOL
HidPadContains(
    _In_ PCWSTR Text,
    _In_ PCWSTR Part)
{
    SIZE_T Length = wcslen(Part);

    for (; *Text; ++Text)
    {
        if (!_wcsnicmp(Text, Part, Length))
            return TRUE;
    }
    return FALSE;
}

/* The HID service of Bluetooth names the device: classic 0x1124, low energy 0x1812 */
BOOL
HidPadIsCandidate(
    _In_ PCWSTR DevicePath)
{
    return HidPadContains(DevicePath, L"{4d1e55b2-f16f-11cf-88cb-001111000030}") && HidPadContains(DevicePath, L"&ig_") &&
           (HidPadContains(DevicePath, L"{00001124-0000-1000-8000-00805f9b34fb}") ||
            HidPadContains(DevicePath, L"{00001812-0000-1000-8000-00805f9b34fb}"));
}

static BOOL
HidPadFindField(
    _In_reads_(Count) const HIDP_VALUE_CAPS *Values,
    _In_ ULONG Count,
    _In_ USAGE UsagePage,
    _In_ USAGE Usage,
    _Out_ HIDPAD_FIELD *Field)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const HIDP_VALUE_CAPS *Value = &Values[Index];
        USAGE First = Value->IsRange ? Value->Range.UsageMin : Value->NotRange.Usage;
        USAGE Last = Value->IsRange ? Value->Range.UsageMax : Value->NotRange.Usage;

        if (Value->UsagePage != UsagePage || Usage < First || Usage > Last)
            continue;
        if (!Value->BitSize || Value->BitSize > 32 || Value->LogicalMin < 0)
            return FALSE;
        Field->UsagePage = UsagePage;
        Field->Usage = Usage;
        Field->LinkCollection = Value->LinkCollection;
        Field->ReportId = Value->ReportID;
        Field->Minimum = Value->LogicalMin;
        Field->Maximum = Value->LogicalMax;
        if (Value->LogicalMax <= Value->LogicalMin)
            Field->Maximum = MAXDWORD >> (32 - Value->BitSize);
        return Field->Maximum > Field->Minimum;
    }
    return FALSE;
}

static WORD
HidPadFindButtons(
    _Inout_ PHIDPAD Pad,
    _In_ const HIDPAD_LAYOUT *Layout,
    _In_reads_(Count) const HIDP_BUTTON_CAPS *Caps,
    _In_ ULONG Count)
{
    WORD Found = 0;
    ULONG Index, Entry;

    Pad->ButtonCount = 0;
    for (Entry = 0; Entry < ARRAYSIZE(Layout->Buttons) && Layout->Buttons[Entry].Button; ++Entry)
    {
        for (Index = 0; Index < Count; ++Index)
        {
            USAGE First = Caps[Index].IsRange ? Caps[Index].Range.UsageMin : Caps[Index].NotRange.Usage;
            USAGE Last = Caps[Index].IsRange ? Caps[Index].Range.UsageMax : Caps[Index].NotRange.Usage;

            if (Caps[Index].UsagePage == Layout->Buttons[Entry].UsagePage && Layout->Buttons[Entry].Usage >= First &&
                Layout->Buttons[Entry].Usage <= Last && Pad->ButtonCount < HIDPAD_BUTTONS)
            {
                HIDPAD_BUTTON *Button = &Pad->Buttons[Pad->ButtonCount++];

                Button->UsagePage = Layout->Buttons[Entry].UsagePage;
                Button->Usage = Layout->Buttons[Entry].Usage;
                Button->Button = Layout->Buttons[Entry].Button;
                Button->ReportId = Caps[Index].ReportID;
                Found |= Button->Button;
            }
        }
    }
    return Found;
}

static VOID
HidPadFindRumble(
    _Inout_ PHIDPAD Pad,
    _In_ PHIDP_PREPARSED_DATA Preparsed,
    _In_ const HIDP_CAPS *Caps)
{
    USHORT Count = Caps->NumberOutputValueCaps;
    HIDP_VALUE_CAPS *Values;
    HIDPAD_FIELD Enable;
    ULONG Index;

    if (!Count || !(Values = calloc(Count, sizeof(*Values))))
        return;
    if (HidP_GetValueCaps(HidP_Output, Values, &Count, Preparsed) == HIDP_STATUS_SUCCESS &&
        HidPadFindField(Values, Count, HID_USAGE_PAGE_PID, HIDPAD_PID_ENABLE_ACTUATORS, &Enable) &&
        HidPadFindField(Values, Count, HID_USAGE_PAGE_PID, HIDPAD_PID_MAGNITUDE, &Pad->Magnitude) &&
        Enable.ReportId == Pad->Magnitude.ReportId)
    {
        for (Index = 0; Index < Count; ++Index)
        {
            if (!Values[Index].IsRange && Values[Index].UsagePage == HID_USAGE_PAGE_PID &&
                Values[Index].NotRange.Usage == HIDPAD_PID_MAGNITUDE)
            {
                Pad->Rumble = Values[Index].BitSize == 8 && Values[Index].ReportCount == HIDPAD_ACTUATORS;
                break;
            }
        }
    }
    free(Values);
}

/* Fails with ERROR_NOT_SUPPORTED when the layout is unknown, with another error when it may succeed later */
BOOL
HidPadInitialize(
    _Out_ PHIDPAD Pad,
    _In_ PHIDP_PREPARSED_DATA Preparsed,
    _In_ const HIDP_CAPS *Caps,
    _Out_ XINPUT_CAPABILITIES *Capabilities)
{
    USHORT ValueCount = Caps->NumberInputValueCaps;
    USHORT ButtonCount = Caps->NumberInputButtonCaps;
    HIDP_BUTTON_CAPS *Buttons = NULL;
    HIDP_VALUE_CAPS *Values = NULL;
    WORD Found = 0;
    ULONG Index, Axis;

    ZeroMemory(Pad, sizeof(*Pad));
    ZeroMemory(Capabilities, sizeof(*Capabilities));
    if (ValueCount && ButtonCount)
    {
        Values = calloc(ValueCount, sizeof(*Values));
        Buttons = calloc(ButtonCount, sizeof(*Buttons));
        if (!Values || !Buttons)
        {
            free(Values);
            free(Buttons);
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
    }
    if (Values && Buttons && HidP_GetValueCaps(HidP_Input, Values, &ValueCount, Preparsed) == HIDP_STATUS_SUCCESS &&
        HidP_GetButtonCaps(HidP_Input, Buttons, &ButtonCount, Preparsed) == HIDP_STATUS_SUCCESS)
    {
        for (Index = 0; Index < ARRAYSIZE(Layouts) && !Pad->Active; ++Index)
        {
            for (Axis = 0; Axis < HidPadAxes; ++Axis)
            {
                if (!HidPadFindField(Values, ValueCount, Layouts[Index].Axes[Axis].UsagePage,
                                     Layouts[Index].Axes[Axis].Usage, &Pad->Axes[Axis]))
                {
                    break;
                }
            }
            if (Axis != HidPadAxes)
                continue;
            Found = HidPadFindButtons(Pad, &Layouts[Index], Buttons, ButtonCount);
            Pad->Active = (Found & HIDPAD_REQUIRED_BUTTONS) == HIDPAD_REQUIRED_BUTTONS;
        }
    }
    free(Values);
    free(Buttons);
    if (!Pad->Active)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }

    HidPadFindRumble(Pad, Preparsed, Caps);
    Capabilities->Type = XINPUT_DEVTYPE_GAMEPAD;
    Capabilities->SubType = XINPUT_DEVSUBTYPE_GAMEPAD;
    Capabilities->Flags = XINPUT_CAPS_WIRELESS;
    Capabilities->Gamepad.wButtons = (Found & ~HIDPAD_GUIDE) | HIDPAD_DPAD;
    Capabilities->Gamepad.bLeftTrigger = MAXBYTE;
    Capabilities->Gamepad.bRightTrigger = MAXBYTE;
    Capabilities->Gamepad.sThumbLX = -1;
    Capabilities->Gamepad.sThumbLY = -1;
    Capabilities->Gamepad.sThumbRX = -1;
    Capabilities->Gamepad.sThumbRY = -1;
    if (Pad->Rumble)
    {
        Capabilities->Flags |= XINPUT_CAPS_FFB_SUPPORTED;
        Capabilities->Vibration.wLeftMotorSpeed = MAXBYTE;
        Capabilities->Vibration.wRightMotorSpeed = MAXBYTE;
    }
    return TRUE;
}

static LONG
HidPadScale(
    _In_ const HIDPAD_FIELD *Field,
    _In_ ULONG Value,
    _In_ ULONG Range)
{
    ULONG Width = Field->Maximum - Field->Minimum;

    Value = min(max(Value, Field->Minimum), Field->Maximum) - Field->Minimum;
    return (LONG)(((ULONGLONG)Value * Range + Width / 2) / Width);
}

static WORD
HidPadHatButtons(
    _In_ const HIDPAD_FIELD *Field,
    _In_ ULONG Value)
{
    static const WORD Directions[8] =
    {
        XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT,
        XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN,
        XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT,
        XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_UP
    };

    if (Value < Field->Minimum || Value - Field->Minimum >= ARRAYSIZE(Directions))
        return 0;
    return Directions[Value - Field->Minimum];
}

static VOID
HidPadReadButtons(
    _Inout_ PHIDPAD Pad,
    _In_ PHIDP_PREPARSED_DATA Preparsed,
    _In_reads_bytes_(Length) PCHAR Report,
    _In_ ULONG Length)
{
    ULONG Page, Index, Entry;

    for (Page = 0; Page < ARRAYSIZE(ButtonPages); ++Page)
    {
        USAGE Usages[64];
        ULONG Count = ARRAYSIZE(Usages);

        if (HidP_GetUsages(HidP_Input, ButtonPages[Page], 0, Usages, &Count, Preparsed, Report, Length) != HIDP_STATUS_SUCCESS)
            continue;
        for (Entry = 0; Entry < Pad->ButtonCount; ++Entry)
        {
            const HIDPAD_BUTTON *Button = &Pad->Buttons[Entry];

            if (Button->UsagePage != ButtonPages[Page] || Button->ReportId != (UCHAR)Report[0])
                continue;
            for (Index = 0; Index < Count && Usages[Index] != Button->Usage; ++Index);
            Pad->Pressed &= ~(1u << Entry);
            if (Index < Count)
                Pad->Pressed |= 1u << Entry;
        }
    }
}

BOOL
HidPadTranslate(
    _Inout_ PHIDPAD Pad,
    _In_ PHIDP_PREPARSED_DATA Preparsed,
    _In_reads_bytes_(Length) PCHAR Report,
    _In_ ULONG Length,
    _Inout_ XINPUT_GAMEPAD *Gamepad)
{
    XINPUT_GAMEPAD Before = *Gamepad;
    WORD Direction = Gamepad->wButtons & HIDPAD_DPAD;
    ULONG Axis, Entry, Value;

    if (!Pad->Active || !Length)
        return FALSE;

    HidPadReadButtons(Pad, Preparsed, Report, Length);
    for (Axis = 0; Axis < HidPadAxes; ++Axis)
    {
        const HIDPAD_FIELD *Field = &Pad->Axes[Axis];

        if (Field->ReportId != (UCHAR)Report[0] ||
            HidP_GetUsageValue(HidP_Input, Field->UsagePage, Field->LinkCollection, Field->Usage, &Value, Preparsed,
                               Report, Length) != HIDP_STATUS_SUCCESS)
        {
            continue;
        }
        switch (Axis)
        {
            case HidPadLeftX:
                Gamepad->sThumbLX = (SHORT)(HidPadScale(Field, Value, MAXWORD) + MINSHORT);
                break;
            case HidPadLeftY:
                Gamepad->sThumbLY = (SHORT)(MAXSHORT - HidPadScale(Field, Value, MAXWORD));
                break;
            case HidPadRightX:
                Gamepad->sThumbRX = (SHORT)(HidPadScale(Field, Value, MAXWORD) + MINSHORT);
                break;
            case HidPadRightY:
                Gamepad->sThumbRY = (SHORT)(MAXSHORT - HidPadScale(Field, Value, MAXWORD));
                break;
            case HidPadLeftTrigger:
                Gamepad->bLeftTrigger = (BYTE)HidPadScale(Field, Value, MAXBYTE);
                break;
            case HidPadRightTrigger:
                Gamepad->bRightTrigger = (BYTE)HidPadScale(Field, Value, MAXBYTE);
                break;
            default:
                Direction = HidPadHatButtons(Field, Value);
                break;
        }
    }

    Gamepad->wButtons = Direction;
    for (Entry = 0; Entry < Pad->ButtonCount; ++Entry)
    {
        if (Pad->Pressed & (1u << Entry))
            Gamepad->wButtons |= Pad->Buttons[Entry].Button;
    }
    return memcmp(&Before, Gamepad, sizeof(Before)) != 0;
}

BOOL
HidPadBuildRumble(
    _In_ const HIDPAD *Pad,
    _In_ PHIDP_PREPARSED_DATA Preparsed,
    _In_ const XINPUT_VIBRATION *Vibration,
    _In_opt_ const HIDPAD_TRIGGERS *Triggers,
    _Out_writes_bytes_(Length) PCHAR Report,
    _In_ ULONG Length)
{
    static const HIDPAD_FIELD Motor = { 0, 0, 0, 0, 0, MAXWORD };
    ULONG Range = Pad->Magnitude.Maximum - Pad->Magnitude.Minimum;
    CHAR Levels[HIDPAD_ACTUATORS] = {0};

    ZeroMemory(Report, Length);
    if (!Pad->Active || !Pad->Rumble)
        return FALSE;
    /* The first two actuators sit in the triggers, which XInput cannot address */
    if (Triggers)
    {
        Levels[0] = (CHAR)(Pad->Magnitude.Minimum + HidPadScale(&Motor, Triggers->Left, Range));
        Levels[1] = (CHAR)(Pad->Magnitude.Minimum + HidPadScale(&Motor, Triggers->Right, Range));
    }
    Levels[2] = (CHAR)(Pad->Magnitude.Minimum + HidPadScale(&Motor, Vibration->wLeftMotorSpeed, Range));
    Levels[3] = (CHAR)(Pad->Magnitude.Minimum + HidPadScale(&Motor, Vibration->wRightMotorSpeed, Range));
    if (HidP_InitializeReportForID(HidP_Output, Pad->Magnitude.ReportId, Preparsed, Report, Length) != HIDP_STATUS_SUCCESS ||
        HidP_SetUsageValue(HidP_Output, HID_USAGE_PAGE_PID, 0, HIDPAD_PID_ENABLE_ACTUATORS,
                           Triggers ? HIDPAD_ALL_MOTORS : HIDPAD_BOTH_MOTORS, Preparsed, Report, Length) != HIDP_STATUS_SUCCESS ||
        HidP_SetUsageValueArray(HidP_Output, HID_USAGE_PAGE_PID, 0, HIDPAD_PID_MAGNITUDE, Levels, sizeof(Levels), Preparsed, Report, Length) != HIDP_STATUS_SUCCESS)
    {
        return FALSE;
    }
    (VOID)HidP_SetUsageValue(HidP_Output, HID_USAGE_PAGE_PID, 0, HIDPAD_PID_DURATION, MAXBYTE, Preparsed, Report, Length);
    (VOID)HidP_SetUsageValue(HidP_Output, HID_USAGE_PAGE_PID, 0, HIDPAD_PID_START_DELAY, 0, Preparsed, Report, Length);
    (VOID)HidP_SetUsageValue(HidP_Output, HID_USAGE_PAGE_PID, 0, HIDPAD_PID_LOOP_COUNT, MAXBYTE, Preparsed, Report, Length);
    return TRUE;
}
