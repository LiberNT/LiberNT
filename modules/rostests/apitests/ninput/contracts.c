/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Parameter checks and settings of the interaction context
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define UNTOUCHED 77.0f

static void CALLBACK IgnoreOutput(void *Data, const INTERACTION_CONTEXT_OUTPUT *Result)
{
}

static void CALLBACK CountOutput(void *Data, const INTERACTION_CONTEXT_OUTPUT *Result)
{
    ++*(UINT32 *)Data;
}

static float MakeNan(void)
{
    const UINT32 Bits = 0x7fc00000;
    float Value;

    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static float MakeInfinity(void)
{
    const UINT32 Bits = 0x7f800000;
    float Value;

    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static void TestHandles(HINTERACTIONCONTEXT Context)
{
    INTERACTION_CONTEXT_CONFIGURATION Configuration = { INTERACTION_ID_TAP, INTERACTION_CONFIGURATION_FLAG_TAP };
    CROSS_SLIDE_PARAMETER Parameter = { CROSS_SLIDE_THRESHOLD_SELECT_START, 1.0f };
    INTERACTION_STATE State = (INTERACTION_STATE)77;
    MANIPULATION_TRANSFORM Transform;
    POINTER_INFO Pointer;
    UINT32 Value = 77, Times[3];
    float Number = UNTOUCHED;

    FillPointer(&Pointer, 1, PT_MOUSE, 'D', 0, 0, 0);

    ok_hex(icCreate(NULL), E_POINTER);
    ok_hex(icDestroy(NULL), E_HANDLE);
    ok_hex(icRegisterOutputCallback(NULL, IgnoreOutput, NULL), E_HANDLE);
    ok_hex(icRegisterOutputCallback(Context, NULL, NULL), E_POINTER);
    ok_hex(icSetInteractionConfiguration(NULL, 1, &Configuration), E_HANDLE);
    ok_hex(icSetInteractionConfiguration(Context, 1, NULL), E_POINTER);
    ok_hex(icSetInteractionConfiguration(Context, 0, &Configuration), E_INVALIDARG);
    ok_hex(icGetInteractionConfiguration(NULL, 1, &Configuration), E_HANDLE);
    ok_hex(icGetInteractionConfiguration(Context, 1, NULL), E_POINTER);
    ok_hex(icGetInteractionConfiguration(Context, 0, &Configuration), S_OK);
    ok_hex(icGetProperty(Context, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, NULL), E_POINTER);
    ok_hex(icGetProperty(NULL, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, &Value), E_HANDLE);
    ok_hex(icSetProperty(NULL, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, 0), E_HANDLE);
    ok_hex(icSetInertiaParameter(NULL, INERTIA_PARAMETER_TRANSLATION_DECELERATION, 1.0f), E_HANDLE);
    ok_hex(icGetInertiaParameter(NULL, INERTIA_PARAMETER_TRANSLATION_DECELERATION, &Number), E_HANDLE);
    ok_hex(icSetCrossSlideParameters(NULL, 1, &Parameter), E_HANDLE);
    ok_hex(icSetCrossSlideParameters(Context, 1, NULL), E_POINTER);
    ok_hex(icSetCrossSlideParameters(Context, 0, &Parameter), S_OK);
    ok_hex(icSetMouseWheelParameter(NULL, MOUSE_WHEEL_PARAMETER_CHAR_TRANSLATION_X, 1.0f), E_HANDLE);
    ok_hex(icGetMouseWheelParameter(NULL, MOUSE_WHEEL_PARAMETER_CHAR_TRANSLATION_X, &Number), E_HANDLE);
    ok_hex(icSetPivot(NULL, 0, 0, 0), E_HANDLE);
    ok_hex(icAddPointer(NULL, 1), E_HANDLE);
    ok_hex(icRemovePointer(NULL, 1), E_HANDLE);
    ok_hex(icReset(NULL), E_HANDLE);
    ok_hex(icStop(NULL), E_HANDLE);
    ok_hex(icStopWithTime(NULL, 0), E_HANDLE);
    ok_hex(icProcessInertia(NULL), E_HANDLE);
    ok_hex(icProcessInertiaWithTime(NULL, 0), E_HANDLE);
    ok_hex(icProcessBufferedPackets(NULL), E_HANDLE);
    ok_hex(icGetState(NULL, NULL, &State), E_HANDLE);
    ok_hex(icGetState(Context, NULL, NULL), E_POINTER);
    ok_hex(icProcessPointerFrames(NULL, 1, 1, &Pointer), E_HANDLE);
    ok_hex(icProcessPointerFrames(Context, 1, 1, NULL), E_POINTER);
    ok_hex(icProcessPointerFrames(Context, 0, 1, &Pointer), E_INVALIDARG);
    ok_hex(icProcessPointerFrames(Context, 1, 0, &Pointer), E_INVALIDARG);
    ok_hex(icBufferPointerPackets(NULL, 1, &Pointer), E_HANDLE);
    ok_hex(icBufferPointerPackets(Context, 1, NULL), E_POINTER);
    ok_hex(icBufferPointerPackets(Context, 0, &Pointer), E_INVALIDARG);
    ok_hex(icGetInertiaEnd(NULL, &Transform, &Times[0], &Times[1], &Times[2]), E_HANDLE);
    ok_hex(icGetInertiaEnd(Context, &Transform, &Times[0], &Times[1], &Times[2]), E_ILLEGAL_METHOD_CALL);
    ok_hex(icOutputPrediction(NULL, 1, 1, 1, 1, &Transform), E_HANDLE);

    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IDLE);
    State = (INTERACTION_STATE)77;
    ok_hex(icGetState(Context, &Pointer, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IDLE);
    ok_hex(icStop(Context), S_OK);
    ok_hex(icReset(Context), S_OK);
    ok_hex(icProcessInertia(Context), S_OK);
    ok_hex(icProcessBufferedPackets(Context), S_OK);
}

static void TestConfiguration(void)
{
    static const UINT32 Values[] = { 0, 1, 0xfff, 0xffff, 0x80000000, 0xffffffff };
    INTERACTION_CONTEXT_CONFIGURATION All[6], Mixed[2];
    HINTERACTIONCONTEXT Context;
    int Id, i;

    ok_hex(icCreate(&Context), S_OK);
    for (Id = -1; Id <= 8; Id++)
    {
        INTERACTION_CONTEXT_CONFIGURATION Configuration = { (INTERACTION_ID)Id, (INTERACTION_CONFIGURATION_FLAGS)0x5555 };
        const BOOL Valid = Id >= INTERACTION_ID_MANIPULATION && Id <= INTERACTION_ID_CROSS_SLIDE;

        ok_hex(icGetInteractionConfiguration(Context, 1, &Configuration), Valid ? S_OK : E_INVALIDARG);
        ok(Configuration.enable == (Valid ? 0 : 0x5555), "id %d starts as 0x%x\n", Id, Configuration.enable);
        for (i = 0; i < _countof(Values); i++)
        {
            Configuration.enable = (INTERACTION_CONFIGURATION_FLAGS)Values[i];
            ok_hex(icSetInteractionConfiguration(Context, 1, &Configuration), Valid ? S_OK : E_INVALIDARG);
            if (!Valid)
                continue;
            Configuration.enable = (INTERACTION_CONFIGURATION_FLAGS)0x5555;
            ok_hex(icGetInteractionConfiguration(Context, 1, &Configuration), S_OK);
            ok(Configuration.enable == Values[i], "id %d: 0x%x became 0x%x\n", Id, Values[i], Configuration.enable);
        }
    }

    for (i = 0; i < _countof(All); i++)
    {
        All[i].interactionId = (INTERACTION_ID)(_countof(All) - i);
        All[i].enable = (INTERACTION_CONFIGURATION_FLAGS)(0x100 + i);
    }
    ok_hex(icSetInteractionConfiguration(Context, _countof(All), All), S_OK);
    for (i = 0; i < _countof(All); i++)
        All[i].interactionId = (INTERACTION_ID)(i + 1);
    ok_hex(icGetInteractionConfiguration(Context, _countof(All), All), S_OK);
    for (i = 0; i < _countof(All); i++)
        ok(All[i].enable == 0x105 - i, "id %d is 0x%x\n", i + 1, All[i].enable);

    Mixed[0].interactionId = INTERACTION_ID_TAP;
    Mixed[0].enable = INTERACTION_CONFIGURATION_FLAG_NONE;
    Mixed[1].interactionId = (INTERACTION_ID)7;
    Mixed[1].enable = INTERACTION_CONFIGURATION_FLAG_NONE;
    ok_hex(icSetInteractionConfiguration(Context, 2, Mixed), E_INVALIDARG);
    ok_hex(icDestroy(Context), S_OK);
}

static void TestProperties(void)
{
    HINTERACTIONCONTEXT Context;
    UINT32 Value, Got;
    int Id;

    ok_hex(icCreate(&Context), S_OK);
    for (Id = -1; Id <= 7; Id++)
    {
        const INTERACTION_CONTEXT_PROPERTY Property = (INTERACTION_CONTEXT_PROPERTY)Id;
        const BOOL Valid = Id >= 1 && Id <= 3;

        Got = 77;
        ok_hex(icGetProperty(Context, Property, &Got), Valid ? S_OK : E_INVALIDARG);
        ok(Got == (Valid ? 1 : 77), "property %d starts as %u\n", Id, Got);
        for (Value = 0; Value <= 4; Value++)
        {
            ok_hex(icSetProperty(Context, Property, Value), Valid && Value <= 1 ? S_OK : E_INVALIDARG);
            Got = 77;
            icGetProperty(Context, Property, &Got);
            ok(Got == (Valid ? min(Value, 1) : 77), "property %d is %u after %u\n", Id, Got, Value);
        }
        ok_hex(icSetProperty(Context, Property, 0xffffffff), E_INVALIDARG);
    }
    ok_hex(icDestroy(Context), S_OK);
}

static void TestNumbers(void)
{
    const float Values[] = { 0.0f, -1.0f, 0.5f, 1.0f, 1.0001f, 100.0f, FLT_MAX, -FLT_MAX, 1e-20f, MakeNan(), MakeInfinity() };
    static const float WheelDefaults[] = { 0, 16.0f, 16.0f, 1.1f, 0.261799388f, 16.0f, 16.0f };
    HINTERACTIONCONTEXT Context;
    float Got;
    int Id, i;

    ok_hex(icCreate(&Context), S_OK);
    for (Id = -1; Id <= 8; Id++)
    {
        const BOOL Inertia = Id >= 1 && Id <= 6, Wheel = Id >= 1 && Id <= 6, CrossSlide = Id >= 0 && Id <= 4;

        Got = UNTOUCHED;
        ok_hex(icGetInertiaParameter(Context, (INERTIA_PARAMETER)Id, &Got), E_ILLEGAL_METHOD_CALL);
        ok(Got == UNTOUCHED, "inertia %d wrote %g\n", Id, Got);
        ok_hex(icGetCrossSlideParameter(Context, (CROSS_SLIDE_THRESHOLD)Id, &Got), E_ILLEGAL_METHOD_CALL);
        ok(Got == UNTOUCHED, "cross slide %d wrote %g\n", Id, Got);
        ok_hex(icGetMouseWheelParameter(Context, (MOUSE_WHEEL_PARAMETER)Id, &Got), Wheel ? S_OK : E_INVALIDARG);
        ok(fabsf(Got - (Wheel ? WheelDefaults[Id] : UNTOUCHED)) < 1e-5f, "wheel %d starts as %.9g\n", Id, Got);

        for (i = 0; i < _countof(Values); i++)
        {
            const BOOL Positive = Values[i] > 0;
            const BOOL Unordered = Values[i] != Values[i];
            CROSS_SLIDE_PARAMETER Parameter = { (CROSS_SLIDE_THRESHOLD)Id, Values[i] };
            HRESULT Expected;

            ok_hex(icSetInertiaParameter(Context, (INERTIA_PARAMETER)Id, Values[i]),
                   Inertia && Positive ? S_OK : E_INVALIDARG);
            ok_hex(icSetCrossSlideParameters(Context, 1, &Parameter),
                   CrossSlide && (Positive || Values[i] == 0 || Unordered) ? S_OK : E_INVALIDARG);

            Expected = Wheel && Positive && (Id != MOUSE_WHEEL_PARAMETER_DELTA_SCALE || Values[i] > 1) ? S_OK : E_INVALIDARG;
            ok_hex(icSetMouseWheelParameter(Context, (MOUSE_WHEEL_PARAMETER)Id, Values[i]), Expected);
            if (Expected == S_OK && Values[i] < FLT_MAX)
            {
                ok_hex(icGetMouseWheelParameter(Context, (MOUSE_WHEEL_PARAMETER)Id, &Got), S_OK);
                ok(fabsf(Got - Values[i]) <= Values[i] * 1e-5f, "wheel %d: %.9g became %.9g\n", Id, Values[i], Got);
            }
        }
    }
    ok_hex(icDestroy(Context), S_OK);
}

static void TestContactRanges(void)
{
    const struct
    {
        float Value, Stored;
    } Tests[] =
    {
        { 1.0f, 1.0f }, { 2.0f, 2.0f }, { 0.0f, 0.0f }, { -1.0f, 0.0f }, { -FLT_MAX, 0.0f }, { 0.25f, 0.0f }, { 0.5f, 1.0f },
        { 1.49f, 1.0f }, { 1.5f, 2.0f }, { 2.5f, 3.0f }, { 33.0f, 33.0f }, { 1e9f, 1e9f }, { MakeNan(), 0.0f }
    };
    HINTERACTIONCONTEXT Context;
    float Got;
    UINT32 i;
    int Id;

    ok_hex(icCreate(&Context), S_OK);
    for (Id = -1; Id <= 2; Id++)
    {
        const HRESULT Expected = Id == 0 || Id == 1 ? S_OK : E_INVALIDARG;

        Got = UNTOUCHED;
        ok_hex(icGetTapParameter(Context, (TAP_PARAMETER)Id, &Got), Expected);
        ok(Got == (Id == 0 ? 1.0f : Id == 1 ? 4294967296.0f : UNTOUCHED), "tap %d starts as %.9g\n", Id, Got);
        Got = UNTOUCHED;
        ok_hex(icGetTranslationParameter(Context, (TRANSLATION_PARAMETER)Id, &Got), Expected);
        ok(Got == (Id == 0 ? 1.0f : Id == 1 ? 4294967296.0f : UNTOUCHED), "translation %d starts as %.9g\n", Id, Got);
        for (i = 0; i < _countof(Tests); i++)
        {
            ok_hex(icSetTapParameter(Context, (TAP_PARAMETER)Id, Tests[i].Value), Expected);
            ok_hex(icSetTranslationParameter(Context, (TRANSLATION_PARAMETER)Id, Tests[i].Value), Expected);
            if (Expected != S_OK)
                continue;
            ok_hex(icGetTapParameter(Context, (TAP_PARAMETER)Id, &Got), S_OK);
            ok(Got == Tests[i].Stored, "tap %d: %.9g became %.9g\n", Id, Tests[i].Value, Got);
            ok_hex(icGetTranslationParameter(Context, (TRANSLATION_PARAMETER)Id, &Got), S_OK);
            ok(Got == Tests[i].Stored, "translation %d: %.9g became %.9g\n", Id, Tests[i].Value, Got);
        }
    }
    ok_hex(icDestroy(Context), S_OK);
}

/* The hold parameters can only be written */
static void TestHoldParameters(void)
{
    const float Values[] =
    {
        0.0f, -1.0f, -FLT_MAX, 1.0f, 1.5f, 50.0f, 1000.0f, 1e9f, FLT_MAX, MakeNan(), MakeInfinity(), 0.5f, 0.001f, 0.99f
    };
    HINTERACTIONCONTEXT Context;
    float Got = UNTOUCHED;
    UINT32 i;
    int Id;

    ok_hex(icCreate(&Context), S_OK);
    for (Id = -1; Id <= 5; Id++)
    {
        for (i = 0; i < _countof(Values); i++)
        {
            const BOOL Refused = Id < 0 || Id > 3 || (Id == HOLD_PARAMETER_THRESHOLD_RADIUS &&
                                                      (!isfinite(Values[i]) || (Values[i] > 0 && Values[i] < 1)));

            const HRESULT Result = icSetHoldParameter(Context, (HOLD_PARAMETER)Id, Values[i]);

            ok(Result == (Refused ? E_INVALIDARG : S_OK), "hold %d: %.9g gave 0x%08lx\n", Id, Values[i], Result);
        }
        ok_hex(icGetHoldParameter(Context, (HOLD_PARAMETER)Id, &Got), E_ILLEGAL_METHOD_CALL);
        ok(Got == UNTOUCHED, "hold %d wrote %.9g\n", Id, Got);
    }
    ok_hex(icSetHoldParameter(NULL, HOLD_PARAMETER_THRESHOLD_START_DELAY, 1), E_HANDLE);
    ok_hex(icDestroy(Context), S_OK);
}

static void CALLBACK CountHolds(void *Data, const INTERACTION_CONTEXT_OUTPUT *Output)
{
    if (Output->interactionId == INTERACTION_ID_HOLD && Output->interactionFlags == INTERACTION_FLAG_BEGIN)
        ++*(UINT32 *)Data;
}

static void TestResetKeeps(void)
{
    INTERACTION_CONTEXT_CONFIGURATION Configuration = { INTERACTION_ID_HOLD, INTERACTION_CONFIGURATION_FLAG_HOLD };
    HINTERACTIONCONTEXT Context;
    POINTER_INFO Pointer;
    UINT32 Holds = 0;
    float Got;

    ok_hex(icCreate(&Context), S_OK);
    ok_hex(icSetTapParameter(Context, TAP_PARAMETER_MIN_CONTACT_COUNT, 2), S_OK);
    ok_hex(icSetTranslationParameter(Context, TRANSLATION_PARAMETER_MAX_CONTACT_COUNT, 3), S_OK);
    ok_hex(icSetHoldParameter(Context, HOLD_PARAMETER_THRESHOLD_START_DELAY, 100), S_OK);
    ok_hex(icReset(Context), S_OK);
    ok_hex(icGetTapParameter(Context, TAP_PARAMETER_MIN_CONTACT_COUNT, &Got), S_OK);
    ok(Got == 2, "the tap range starts at %.9g\n", Got);
    ok_hex(icGetTranslationParameter(Context, TRANSLATION_PARAMETER_MAX_CONTACT_COUNT, &Got), S_OK);
    ok(Got == 3, "the translation range ends at %.9g\n", Got);

    ok_hex(icRegisterOutputCallback(Context, CountHolds, &Holds), S_OK);
    ok_hex(icSetProperty(Context, INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS, 0), S_OK);
    ok_hex(icSetInteractionConfiguration(Context, 1, &Configuration), S_OK);
    FillPointer(&Pointer, 2, PT_TOUCH, 'D', 20000, 20000, 0);
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    FillPointer(&Pointer, 2, PT_TOUCH, 'M', 20000, 20000, 200000);
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    ok_int(Holds, 1);
    FillPointer(&Pointer, 2, PT_TOUCH, 'M', 20000, 20000, 600000);
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    ok_int(Holds, 1);
    ok_hex(icDestroy(Context), S_OK);
}

static void CheckPrediction(HINTERACTIONCONTEXT Context, const char *When)
{
    static const UINT32 Times[] = { 0, 1, 16, 100, ~0u };
    const UINT32 Count = _countof(Times);
    MANIPULATION_TRANSFORM Transform, Untouched;
    UINT32 i;

    FillMemory(&Untouched, sizeof(Untouched), 0x41);
    for (i = 0; i < Count * Count * Count * Count; i++)
    {
        const UINT32 Interval = Times[i % Count], First = Times[i / Count % Count];
        const UINT32 Second = Times[i / Count / Count % Count], Limit = Times[i / Count / Count / Count];
        const HRESULT Expected = Interval && First <= Limit && Second <= Limit ? E_ILLEGAL_METHOD_CALL : E_INVALIDARG;
        HRESULT Result;

        Transform = Untouched;
        Result = icOutputPrediction(Context, Interval, First, Second, Limit, &Transform);
        ok(Result == Expected, "%s: %u, %u, %u, %u: 0x%08lx\n", When, Interval, First, Second, Limit, Result);
        ok(!memcmp(&Transform, &Untouched, sizeof(Transform)), "%s: %u, %u, %u, %u wrote a transform\n", When, Interval,
           First, Second, Limit);
    }
    ok_hex(icOutputPrediction(Context, 0, 0, 0, 0, NULL), E_POINTER);
    ok_hex(icOutputPrediction(Context, 16, 10, 10, 100, NULL), E_POINTER);
}

static void TestPrediction(void)
{
    static const POINTER_INPUT_TYPE Types[] = { PT_TOUCH, PT_PEN, PT_MOUSE };
    UINT32 i, Frame;

    for (i = 0; i < _countof(Types); i++)
    {
        HINTERACTIONCONTEXT Context = NewContext(0xff, IgnoreOutput, NULL);
        POINTER_INFO Pointer;

        if (!Context)
            return;
        winetest_push_context("type %lu", Types[i]);
        CheckPrediction(Context, "idle");
        for (Frame = 0; Frame < 8; Frame++)
        {
            FillPointer(&Pointer, 2, Types[i], Frame ? 'M' : 'D', 20000 + Frame * 300, 20000, Frame * 10000);
            ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
            CheckPrediction(Context, Frame ? "moving" : "down");
        }
        FillPointer(&Pointer, 2, Types[i], 'U', 22100, 20000, 80000);
        ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
        CheckPrediction(Context, "up");
        winetest_pop_context();
        ok_hex(icDestroy(Context), S_OK);
    }
}

static void TestCrossSlideSets(HINTERACTIONCONTEXT Context)
{
    static const struct
    {
        float Distances[4];
        HRESULT Result;
    } Sets[] =
    {
        { { 0, 0, 0, 0 }, S_OK },
        { { 1, 2, 3, 4 }, S_OK },
        { { 5, 5, 5, 5 }, S_OK },
        { { 4, 3, 2, 1 }, E_INVALIDARG },
        { { 1, 2, 3, 2 }, E_INVALIDARG },
        { { 2, 1, 3, 4 }, E_INVALIDARG }
    };
    CROSS_SLIDE_PARAMETER Parameters[5];
    UINT32 i, j;

    for (i = 0; i < _countof(Sets); i++)
    {
        for (j = 0; j < 4; j++)
        {
            Parameters[j].threshold = (CROSS_SLIDE_THRESHOLD)j;
            Parameters[j].distance = Sets[i].Distances[j];
        }
        ok(icSetCrossSlideParameters(Context, 4, Parameters) == Sets[i].Result, "set %u\n", i);
    }
    Parameters[4] = Parameters[0];
    ok_hex(icSetCrossSlideParameters(Context, 5, Parameters), E_INVALIDARG);
}

static void TestPivot(HINTERACTIONCONTEXT Context)
{
    const struct
    {
        float Radius;
        HRESULT Result;
    } Tests[] =
    {
        { 0.0f, S_OK }, { -1.0f, S_OK }, { 0.5f, E_INVALIDARG }, { 1.0f, S_OK }, { 100.0f, S_OK }, { FLT_MAX, S_OK },
        { -FLT_MAX, S_OK }, { 1e-20f, E_INVALIDARG }, { MakeNan(), E_INVALIDARG }, { MakeInfinity(), E_INVALIDARG }
    };
    UINT32 i;

    for (i = 0; i < _countof(Tests); i++)
    {
        ok(icSetPivot(Context, 0, 0, Tests[i].Radius) == Tests[i].Result, "radius %g\n", Tests[i].Radius);
        ok_hex(icSetPivot(Context, Tests[i].Radius, 0, 10), S_OK);
        ok_hex(icSetPivot(Context, 0, Tests[i].Radius, 0), S_OK);
    }
}

static void TestPointerList(HINTERACTIONCONTEXT Context)
{
    ok_hex(icAddPointer(Context, 5), S_OK);
    ok_hex(icAddPointer(Context, 5), E_INVALIDARG);
    ok_hex(icAddPointer(Context, 0), S_OK);
    ok_hex(icRemovePointer(Context, 6), E_INVALIDARG);
    ok_hex(icRemovePointer(Context, 5), S_OK);
    ok_hex(icRemovePointer(Context, 5), E_INVALIDARG);
    ok_hex(icAddPointer(Context, 5), S_OK);
    ok_hex(icRemovePointer(Context, 0), S_OK);
}

static void TestFrameChecks(void)
{
    HINTERACTIONCONTEXT Context = NewContext(0xff, IgnoreOutput, NULL);
    POINTER_INFO Pointers[2];
    INTERACTION_STATE State;

    if (!Context)
        return;

    FillPointer(&Pointers[0], 2, PT_MOUSE, 'D', 20000, 20000, 100000);
    Pointers[0].sourceDevice = NULL;
    ok_hex(icProcessPointerFrames(Context, 1, 1, Pointers), INPUT_E_PACKET);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IDLE);

    FillPointer(&Pointers[0], 2, PT_MOUSE, 'D', 20000, 20000, 100000);
    FillPointer(&Pointers[1], 2, PT_MOUSE, 'd', 21000, 20000, 100000);
    ok_hex(icProcessPointerFrames(Context, 1, 2, Pointers), INPUT_E_FRAME);
    FillPointer(&Pointers[1], 3, PT_PEN, 'd', 21000, 20000, 100000);
    ok_hex(icProcessPointerFrames(Context, 1, 2, Pointers), INPUT_E_FRAME);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IDLE);

    ok_hex(icProcessPointerFrames(Context, 1, 1, Pointers), S_OK);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IN_INTERACTION);
    FillPointer(&Pointers[0], 2, PT_MOUSE, 'M', 20000, 20000, 50000);
    ok_hex(icProcessPointerFrames(Context, 1, 1, Pointers), INPUT_E_OUT_OF_ORDER);

    FillPointer(&Pointers[0], 2, PT_MOUSE, 'M', 20300, 20000, 120000);
    FillPointer(&Pointers[1], 2, PT_MOUSE, 'M', 20000, 20000, 110000);
    Pointers[0].historyCount = Pointers[1].historyCount = 2;
    ok_hex(icProcessPointerFrames(Context, 2, 1, Pointers), S_OK);
    Pointers[0].pointerId = Pointers[1].pointerId = 3;
    ok_hex(icProcessPointerFrames(Context, 2, 1, Pointers), INPUT_E_HISTORY);

    ok_hex(icReset(Context), S_OK);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IDLE);
    ok_hex(icDestroy(Context), S_OK);
}

static void SetWhile(HINTERACTIONCONTEXT Context, const char *When, HRESULT Busy)
{
    INTERACTION_CONTEXT_CONFIGURATION Configuration = { INTERACTION_ID_DRAG, INTERACTION_CONFIGURATION_FLAG_NONE };
    CROSS_SLIDE_PARAMETER Parameters[4] = { { 0, 100 }, { 1, 200 }, { 2, 300 }, { 3, 400 } };
    HRESULT Result;

#define CHECK_SETTER(Call, Expected) \
    Result = Call; \
    ok(Result == (Expected), "%s: " #Call " returned 0x%08lx\n", When, Result);

    CHECK_SETTER(icSetInteractionConfiguration(Context, 1, &Configuration), Busy);
    CHECK_SETTER(icSetProperty(Context, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, 0), Busy);
    CHECK_SETTER(icSetProperty(Context, INTERACTION_CONTEXT_PROPERTY_INTERACTION_UI_FEEDBACK, 1), Busy);
    CHECK_SETTER(icSetProperty(Context, INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS, 0), Busy);
    CHECK_SETTER(icSetCrossSlideParameters(Context, 4, Parameters), Busy);
    CHECK_SETTER(icSetTapParameter(Context, TAP_PARAMETER_MIN_CONTACT_COUNT, 1), Busy);
    CHECK_SETTER(icSetTranslationParameter(Context, TRANSLATION_PARAMETER_MIN_CONTACT_COUNT, 1), Busy);
    CHECK_SETTER(icSetHoldParameter(Context, HOLD_PARAMETER_MIN_CONTACT_COUNT, 1), Busy);
    CHECK_SETTER(icSetInertiaParameter(Context, INERTIA_PARAMETER_ROTATION_ANGLE, 1.0f), S_OK);
    CHECK_SETTER(icSetMouseWheelParameter(Context, MOUSE_WHEEL_PARAMETER_DELTA_SCALE, 2.0f), S_OK);
    CHECK_SETTER(icSetPivot(Context, 0, 0, 100), S_OK);
    CHECK_SETTER(icAddPointer(Context, 9), S_OK);
    CHECK_SETTER(icRemovePointer(Context, 9), S_OK);
}

static void TestReset(void)
{
    INTERACTION_CONTEXT_CONFIGURATION Configuration[2] = { { INTERACTION_ID_MANIPULATION, 0x1f }, { INTERACTION_ID_TAP, 0x1f } };
    UINT32 Outputs = 0, Value;
    HINTERACTIONCONTEXT Context = NewContext(0xff, CountOutput, &Outputs);
    INTERACTION_STATE State;
    POINTER_INFO Pointer;
    float Number;

    if (!Context)
        return;

    ok_hex(icSetMouseWheelParameter(Context, MOUSE_WHEEL_PARAMETER_DELTA_SCALE, 3.0f), S_OK);
    ok_hex(icAddPointer(Context, 2), S_OK);
    FillPointer(&Pointer, 2, PT_MOUSE, 'D', 20000, 20000, 0);
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    ok_hex(icReset(Context), S_OK);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IDLE);

    ok_hex(icGetInteractionConfiguration(Context, 2, Configuration), S_OK);
    ok_hex(Configuration[0].enable, INTERACTION_CONFIGURATION_FLAG_NONE);
    ok_hex(Configuration[1].enable, INTERACTION_CONFIGURATION_FLAG_NONE);
    ok_hex(icGetProperty(Context, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, &Value), S_OK);
    ok_int(Value, 1);
    ok_hex(icGetProperty(Context, INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS, &Value), S_OK);
    ok_int(Value, 1);
    ok_hex(icGetMouseWheelParameter(Context, MOUSE_WHEEL_PARAMETER_DELTA_SCALE, &Number), S_OK);
    ok(Number == 1.1f, "the wheel scales by %.9g\n", Number);
    ok_hex(icRemovePointer(Context, 2), E_INVALIDARG);

    ok_hex(icSetProperty(Context, INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS, 0), S_OK);
    Configuration[0].enable = 0xff;
    ok_hex(icSetInteractionConfiguration(Context, 1, Configuration), S_OK);
    FillPointer(&Pointer, 2, PT_MOUSE, 'D', 20000, 20000, 0);
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IN_INTERACTION);
    Outputs = 0;
    FillPointer(&Pointer, 2, PT_MOUSE, 'M', 21000, 20000, 10000);
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    ok(Outputs == 0, "the callback survived the reset\n");
    ok_hex(icRegisterOutputCallback(Context, CountOutput, &Outputs), S_OK);
    FillPointer(&Pointer, 2, PT_MOUSE, 'M', 22000, 20000, 20000);
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    ok_int(Outputs, 1);
    ok_hex(icDestroy(Context), S_OK);
}

static void TestBusySetters(void)
{
    HINTERACTIONCONTEXT Context = NewContext(0xff, IgnoreOutput, NULL);
    INTERACTION_STATE State;
    POINTER_INFO Pointer;

    if (!Context)
        return;

    SetWhile(Context, "idle", S_OK);
    FillPointer(&Pointer, 2, PT_MOUSE, 'D', 20000, 20000, 0);
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    SetWhile(Context, "button down", E_ILLEGAL_METHOD_CALL);
    FillPointer(&Pointer, 2, PT_MOUSE, 'U', 20000, 20000, 10000);
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_POSSIBLE_DOUBLE_TAP);
    SetWhile(Context, "possible double tap", S_OK);

    FillPointer(&Pointer, 2, PT_MOUSE, 'W', 20000, 20000, 1000000);
    Pointer.InputData = WHEEL_DELTA;
    ok_hex(icProcessPointerFrames(Context, 1, 1, &Pointer), S_OK);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IN_INTERACTION);
    SetWhile(Context, "wheel", E_ILLEGAL_METHOD_CALL);
    ok_hex(icStopWithTime(Context, PACKET_ORIGIN_US + 1010000), S_OK);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IDLE);
    SetWhile(Context, "stopped", S_OK);
    ok_hex(icDestroy(Context), S_OK);
}

START_TEST(contracts)
{
    HINTERACTIONCONTEXT Context, Other;

    if (!LoadInteractionContext())
    {
        skip("The interaction context is not available\n");
        return;
    }

    Context = Other = NULL;
    ok_hex(icCreate(&Context), S_OK);
    ok_hex(icCreate(&Other), S_OK);
    ok(Context && Other && Context != Other, "contexts %p and %p\n", Context, Other);
    if (!Context || !Other)
        return;

    TestHandles(Context);
    TestCrossSlideSets(Context);
    TestPivot(Context);
    TestPointerList(Context);
    ok_hex(icDestroy(Other), S_OK);
    ok_hex(icDestroy(Context), S_OK);
    TestConfiguration();
    TestProperties();
    TestNumbers();
    TestContactRanges();
    TestHoldParameters();
    TestResetKeeps();
    TestPrediction();
    TestFrameChecks();
    TestReset();
    TestBusySetters();
}
