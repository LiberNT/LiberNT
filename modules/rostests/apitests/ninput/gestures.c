/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Replays pointer sequences and compares every interaction with the ones of Windows 11
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include "gesturedata.h"

#define MAX_POINTERS 16
#define MAX_HISTORY  64
#define OUTPUT_SIZE  65536

static char *Output;
static size_t OutputLength;

static void Print(const char *Format, ...)
{
    va_list Arguments;
    int Length;

    va_start(Arguments, Format);
    Length = _vsnprintf(Output + OutputLength, OUTPUT_SIZE - OutputLength - 1, Format, Arguments);
    va_end(Arguments);
    if (Length > 0)
        OutputLength += Length;
}

static void CALLBACK RecordOutput(void *Data, const INTERACTION_CONTEXT_OUTPUT *Result)
{
    const float *Values = (const float *)&Result->arguments.manipulation;
    int i;

    Print(" > %d %x %d %.9g %.9g", (int)Result->interactionId, (int)Result->interactionFlags, (int)Result->inputType,
          Result->x, Result->y);
    if (Result->interactionId == INTERACTION_ID_MANIPULATION)
    {
        for (i = 0; i < 14; i++)
            Print(" %.9g", Values[i]);
        Print(" r%d", (int)Result->arguments.manipulation.railsState);
    }
    else if (Result->interactionId == INTERACTION_ID_TAP || Result->interactionId == INTERACTION_ID_SECONDARY_TAP ||
             Result->interactionId == INTERACTION_ID_CROSS_SLIDE)
    {
        Print(" %u", Result->arguments.tap.count);
    }
    Print("\n");
}

static const char *NextNumber(const char *Text, double *Value)
{
    char *End;

    *Value = strtod(Text, &End);
    return End;
}

static UINT32 ParseFrame(const char *Text, POINTER_INFO *Pointers, double *Time)
{
    double Count, Id, X, Y, Type, Extra;
    UINT32 i;
    char Event;

    Text = NextNumber(Text, Time);
    Text = NextNumber(Text, &Count);
    for (i = 0; i < (UINT32)Count && i < MAX_POINTERS; i++)
    {
        Text = NextNumber(Text, &Id);
        while (*Text == ' ')
            Text++;
        Event = *Text++;
        Text = NextNumber(Text, &X);
        Text = NextNumber(Text, &Y);
        Text = NextNumber(Text, &Type);
        FillPointer(&Pointers[i], (UINT32)Id, (POINTER_INPUT_TYPE)Type, Event, (LONG)X, (LONG)Y, (UINT64)*Time);
        if (*Text == ',')
        {
            Text = NextNumber(Text + 1, &Extra);
            Pointers[i].InputData = (INT32)Extra;
        }
        if (*Text == ',')
        {
            Text = NextNumber(Text + 1, &Extra);
            Pointers[i].dwKeyStates = (DWORD)Extra;
        }
        if (*Text == ',')
            Text = NextNumber(Text + 1, &Extra);
    }
    return i;
}

static void PrintInertiaEnd(HINTERACTIONCONTEXT Context)
{
    MANIPULATION_TRANSFORM End = { 0 };
    UINT32 Times[3] = { 77, 77, 77 };
    HRESULT Result;

    Result = icGetInertiaEnd(Context, &End, &Times[0], &Times[1], &Times[2]);
    if (SUCCEEDED(Result))
    {
        Print("end %.9g %.9g %.9g %.9g %.9g t %u %u %u\n", End.translationX, End.translationY, End.scale, End.expansion,
              End.rotation, Times[0], Times[1], Times[2]);
    }
    Print("g %lx\n", Result);
}

static void RunScript(HINTERACTIONCONTEXT Context, const char *Script)
{
    static POINTER_INFO Pointers[MAX_POINTERS], History[MAX_HISTORY];
    UINT32 Count, HistoryCount = 0, i;
    UINT64 Clock = 0;
    double Last = 0;

    while (*Script)
    {
        INTERACTION_CONTEXT_CONFIGURATION Configuration;
        CROSS_SLIDE_PARAMETER Thresholds[CROSS_SLIDE_THRESHOLD_COUNT];
        INTERACTION_STATE State = (INTERACTION_STATE)77;
        const char Command = *Script;
        double Values[4] = { 0 };
        const char *Text = Script + 1;
        HRESULT Result = E_UNEXPECTED;

        switch (Command)
        {
            case 'F':
            case 'B':
                Count = ParseFrame(Text, Pointers, &Last);
                Clock = ClockMicroseconds();
                Result = Command == 'F' ? icProcessPointerFrames(Context, 1, Count, Pointers)
                                        : icBufferPointerPackets(Context, Count, Pointers);
                icGetState(Context, NULL, &State);
                Print("= %lx s%d\n", Result, (int)State);
                break;

            case 'H':
                Count = ParseFrame(Text, Pointers, &Last);
                HistoryCount += Count;
                CopyMemory(&History[MAX_HISTORY - HistoryCount], Pointers, Count * sizeof(*Pointers));
                break;

            default:
                for (i = 0; i < _countof(Values) && *Text && *Text != '\n'; i++)
                    Text = NextNumber(Text, &Values[i]);
                switch (Command)
                {
                    case 'O':
                        Count = (UINT32)Values[0];
                        for (i = 0; i < HistoryCount; i++)
                            History[MAX_HISTORY - HistoryCount + i].historyCount = HistoryCount / Count;
                        Result = icProcessPointerFrames(Context, HistoryCount / Count, Count,
                                                        &History[MAX_HISTORY - HistoryCount]);
                        HistoryCount = 0;
                        break;
                    case 'C':
                        Configuration.interactionId = (INTERACTION_ID)(int)Values[0];
                        Configuration.enable = (INTERACTION_CONFIGURATION_FLAGS)(UINT32)Values[1];
                        Result = icSetInteractionConfiguration(Context, 1, &Configuration);
                        break;
                    case 'P':
                        Result = icSetProperty(Context, (INTERACTION_CONTEXT_PROPERTY)(int)Values[0], (UINT32)Values[1]);
                        break;
                    case 'W':
                        Result = icSetMouseWheelParameter(Context, (MOUSE_WHEEL_PARAMETER)(int)Values[0], (float)Values[1]);
                        break;
                    case 'X':
                    case 'x':
                        for (i = 0; i < CROSS_SLIDE_THRESHOLD_COUNT; i++)
                        {
                            Thresholds[i].threshold = (CROSS_SLIDE_THRESHOLD)i;
                            Thresholds[i].distance = (float)Values[i];
                        }
                        if (Command == 'X')
                        {
                            Thresholds[0].threshold = (CROSS_SLIDE_THRESHOLD)(int)Values[0];
                            Thresholds[0].distance = (float)Values[1];
                        }
                        Result = icSetCrossSlideParameters(Context, Command == 'X' ? 1 : CROSS_SLIDE_THRESHOLD_COUNT,
                                                           Thresholds);
                        break;
                    case 'T':
                        Result = icSetTapParameter(Context, (TAP_PARAMETER)(int)Values[0], (float)Values[1]);
                        break;
                    case 'K':
                        Result = icSetHoldParameter(Context, (HOLD_PARAMETER)(int)Values[0], (float)Values[1]);
                        break;
                    case 't':
                        Result = icSetTranslationParameter(Context, (TRANSLATION_PARAMETER)(int)Values[0], (float)Values[1]);
                        break;
                    case 'Y':
                        Result = icStopWithTime(Context, PACKET_ORIGIN_US + (UINT64)Values[0]);
                        break;
                    case 'V':
                        Result = icSetPivot(Context, (float)Values[0], (float)Values[1], (float)Values[2]);
                        break;
                    case 'R':
                        Result = icReset(Context);
                        break;
                    case 'A':
                        Result = icAddPointer(Context, (UINT32)Values[0]);
                        break;
                    case 'D':
                        Result = icRemovePointer(Context, (UINT32)Values[0]);
                        break;
                    case 'b':
                        Result = icProcessBufferedPackets(Context);
                        break;
                    case 'y':
                        Result = icProcessInertiaWithTime(Context, PACKET_ORIGIN_US + (UINT64)Values[0]);
                        break;
                    case 'i':
                        Result = icProcessInertiaWithTime(Context, Clock + (UINT64)(Values[0] - Last));
                        break;
                    case 'g':
                        PrintInertiaEnd(Context);
                        break;
                }
                if (Command != 'g')
                    Print("%c %lx\n", Command, Result);
                break;
        }

        while (*Script && *Script != '\n')
            Script++;
        if (*Script)
            Script++;
    }
}

static BOOL SameField(const char *Left, size_t LeftLength, const char *Right, size_t RightLength)
{
    double A, B;
    char *EndA, *EndB;

    if (LeftLength == RightLength && !memcmp(Left, Right, LeftLength))
        return TRUE;
    A = strtod(Left, &EndA);
    B = strtod(Right, &EndB);
    if (EndA != Left + LeftLength || EndB != Right + RightLength)
        return FALSE;
    return fabs(A - B) <= max(3e-3, 3e-4 * max(fabs(A), fabs(B)));
}

static BOOL SameLine(const char *Left, size_t LeftLength, const char *Right, size_t RightLength)
{
    const char *LeftEnd = Left + LeftLength, *RightEnd = Right + RightLength;

    for (;;)
    {
        const char *LeftField, *RightField;

        while (Left < LeftEnd && *Left == ' ')
            Left++;
        while (Right < RightEnd && *Right == ' ')
            Right++;
        if (Left == LeftEnd || Right == RightEnd)
            return Left == LeftEnd && Right == RightEnd;

        LeftField = Left;
        RightField = Right;
        while (Left < LeftEnd && *Left != ' ')
            Left++;
        while (Right < RightEnd && *Right != ' ')
            Right++;
        if (!SameField(LeftField, Left - LeftField, RightField, Right - RightField))
            return FALSE;
    }
}

static void CompareOutput(const char *Name, const char *Expected)
{
    const char *Got = Output;
    int Line = 1;

    while (*Expected || *Got)
    {
        const size_t ExpectedLength = strcspn(Expected, "\n"), GotLength = strcspn(Got, "\n");

        ok(SameLine(Expected, ExpectedLength, Got, GotLength), "%s, line %d: expected \"%.*s\", got \"%.*s\"\n",
           Name, Line, (int)ExpectedLength, Expected, (int)GotLength, Got);
        Expected += ExpectedLength + (Expected[ExpectedLength] != 0);
        Got += GotLength + (Got[GotLength] != 0);
        Line++;
    }
}

/* Windows predicts the frames of touch and pen, whose types are 2 and 3 */
static BOOL UsesPrediction(const char *Script)
{
    const char *Line = strchr(Script, 'F');

    while (Line)
    {
        const size_t Length = strcspn(Line, "\n");

        if (Length && (Line[Length - 1] == '2' || Line[Length - 1] == '3') && Line[Length - 2] == ' ')
            return TRUE;
        Line = strchr(Line + 1, 'F');
    }
    return FALSE;
}

START_TEST(gestures)
{
    UINT Lines = 0, Characters = 0, i;
    HINTERACTIONCONTEXT Context;

    if (!LoadInteractionContext())
    {
        skip("The interaction context is not available\n");
        return;
    }

    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &Lines, 0);
    SystemParametersInfoW(SPI_GETWHEELSCROLLCHARS, 0, &Characters, 0);
    if (Lines != 3 || Characters != 3 || GetDoubleClickTime() != 500 || GetSystemMetrics(SM_CXDOUBLECLK) != 4)
    {
        skip("The mouse settings of the user are not the default ones\n");
        return;
    }
    if (!TouchIsUnpredicted())
        skip("Touch prediction cannot be turned off without administrator rights\n");

    Output = HeapAlloc(GetProcessHeap(), 0, OUTPUT_SIZE);
    for (i = 0; Output && i < _countof(Gestures); i++)
    {
        if (!TouchIsUnpredicted() && UsesPrediction(Gestures[i].Script))
            continue;

        OutputLength = 0;
        ZeroMemory(Output, OUTPUT_SIZE);
        Context = NewContext(0xff, RecordOutput, NULL);
        if (!Context)
            break;
        RunScript(Context, Gestures[i].Script);
        OutputLength = min(OutputLength, OUTPUT_SIZE - 1);
        Output[OutputLength] = 0;
        ok_hex(icDestroy(Context), S_OK);
        CompareOutput(Gestures[i].Name, Gestures[i].Expected);
    }
    HeapFree(GetProcessHeap(), 0, Output);
}
