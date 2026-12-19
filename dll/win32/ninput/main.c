/*
 * PROJECT:     LiberNT Interaction Context
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Interaction context functions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ninput_private.h"

#define IC_SIGNATURE 0x78744349

static PIC_CONTEXT GetContext(HINTERACTIONCONTEXT Handle)
{
    PIC_CONTEXT Context = (PIC_CONTEXT)Handle;

    return Context && Context->Signature == IC_SIGNATURE ? Context : NULL;
}

static BOOL IsBusy(const IC_CONTEXT *Context)
{
    return IcState(Context, NULL) == INTERACTION_STATE_IN_INTERACTION;
}

static BOOL IsConfigurable(INTERACTION_ID Id)
{
    return (UINT32)Id >= INTERACTION_ID_MANIPULATION && (UINT32)Id <= INTERACTION_ID_CROSS_SLIDE;
}

static BOOL IsPositive(float Value)
{
    return !isnan(Value) && Value > 0;
}

static double LengthUnit(const IC_CONTEXT *Context)
{
    return Context->Property[INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS] ? IcHimetricPerPixel() : 1.0;
}

HRESULT WINAPI CreateInteractionContext(HINTERACTIONCONTEXT *interactionContext)
{
    PIC_CONTEXT Context;
    LARGE_INTEGER Frequency;

    if (!interactionContext)
        return E_POINTER;

    Context = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Context));
    if (!Context)
        return E_OUTOFMEMORY;

    QueryPerformanceFrequency(&Frequency);
    Context->Signature = IC_SIGNATURE;
    Context->Frequency = Frequency.QuadPart;
    IcInitialize(Context);
    *interactionContext = (HINTERACTIONCONTEXT)Context;
    return S_OK;
}

HRESULT WINAPI DestroyInteractionContext(HINTERACTIONCONTEXT interactionContext)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (Context->InCallback)
        return INPUT_E_REENTRANCY;

    Context->Signature = 0;
    HeapFree(GetProcessHeap(), 0, Context);
    return S_OK;
}

HRESULT WINAPI RegisterOutputCallbackInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    INTERACTION_CONTEXT_OUTPUT_CALLBACK outputCallback,
    void *clientData)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (!outputCallback)
        return E_POINTER;

    Context->Callback = outputCallback;
    Context->ClientData = clientData;
    return S_OK;
}

HRESULT WINAPI RegisterOutputCallbackInteractionContext2(
    HINTERACTIONCONTEXT interactionContext,
    INTERACTION_CONTEXT_OUTPUT_CALLBACK2 outputCallback,
    void *clientData)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (!outputCallback)
        return E_POINTER;

    Context->Callback2 = outputCallback;
    Context->ClientData2 = clientData;
    return S_OK;
}

HRESULT WINAPI SetInteractionConfigurationInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    UINT32 configurationCount,
    const INTERACTION_CONTEXT_CONFIGURATION *configuration)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    UINT32 i;

    if (!Context)
        return E_HANDLE;
    if (!configuration)
        return E_POINTER;
    if (!configurationCount)
        return E_INVALIDARG;
    for (i = 0; i < configurationCount; i++)
    {
        if (!IsConfigurable(configuration[i].interactionId))
            return E_INVALIDARG;
    }
    if (IsBusy(Context))
        return E_ILLEGAL_METHOD_CALL;

    for (i = 0; i < configurationCount; i++)
        Context->Configuration[configuration[i].interactionId] = configuration[i].enable;
    return S_OK;
}

HRESULT WINAPI GetInteractionConfigurationInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    UINT32 configurationCount,
    INTERACTION_CONTEXT_CONFIGURATION *configuration)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    UINT32 i;

    if (!Context)
        return E_HANDLE;
    if (!configuration)
        return E_POINTER;
    for (i = 0; i < configurationCount; i++)
    {
        if (!IsConfigurable(configuration[i].interactionId))
            return E_INVALIDARG;
    }

    for (i = 0; i < configurationCount; i++)
        configuration[i].enable = (INTERACTION_CONFIGURATION_FLAGS)Context->Configuration[configuration[i].interactionId];
    return S_OK;
}

static BOOL IsProperty(INTERACTION_CONTEXT_PROPERTY Property)
{
    return (UINT32)Property >= INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS &&
           (UINT32)Property <= INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS;
}

HRESULT WINAPI SetPropertyInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    INTERACTION_CONTEXT_PROPERTY contextProperty,
    UINT32 value)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (!IsProperty(contextProperty) || value > 1)
        return E_INVALIDARG;
    if (IsBusy(Context))
        return E_ILLEGAL_METHOD_CALL;

    Context->Property[contextProperty] = value;
    return S_OK;
}

HRESULT WINAPI GetPropertyInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    INTERACTION_CONTEXT_PROPERTY contextProperty,
    UINT32 *value)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (!value)
        return E_POINTER;
    if (!IsProperty(contextProperty))
        return E_INVALIDARG;

    *value = Context->Property[contextProperty];
    return S_OK;
}

HRESULT WINAPI SetInertiaParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    INERTIA_PARAMETER inertiaParameter,
    float value)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    double Scaled = value;

    if (!Context)
        return E_HANDLE;
    if (!IsPositive(value))
        return E_INVALIDARG;

    switch ((UINT32)inertiaParameter)
    {
        case INERTIA_PARAMETER_TRANSLATION_DECELERATION:
        case INERTIA_PARAMETER_EXPANSION_DECELERATION:
            Context->Inertia[inertiaParameter + 1] = 0;
            Scaled *= LengthUnit(Context);
            break;
        case INERTIA_PARAMETER_ROTATION_DECELERATION:
            Context->Inertia[inertiaParameter + 1] = 0;
            break;
        case INERTIA_PARAMETER_TRANSLATION_DISPLACEMENT:
        case INERTIA_PARAMETER_EXPANSION_EXPANSION:
            Scaled *= LengthUnit(Context);
            break;
        case INERTIA_PARAMETER_ROTATION_ANGLE:
            break;
        default:
            return E_INVALIDARG;
    }

    Context->Inertia[inertiaParameter] = Scaled;
    return S_OK;
}

HRESULT WINAPI GetInertiaParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    INERTIA_PARAMETER inertiaParameter,
    float *value)
{
    if (!GetContext(interactionContext))
        return E_HANDLE;
    if (!value)
        return E_POINTER;
    return E_ILLEGAL_METHOD_CALL;
}

HRESULT WINAPI SetCrossSlideParametersInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    UINT32 parameterCount,
    CROSS_SLIDE_PARAMETER *crossSlideParameters)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    double Distances[CROSS_SLIDE_THRESHOLD_COUNT];
    UINT32 i, Given = 0;

    if (!Context)
        return E_HANDLE;
    if (!crossSlideParameters)
        return E_POINTER;
    if (parameterCount > CROSS_SLIDE_THRESHOLD_COUNT)
        return E_INVALIDARG;

    for (i = 0; i < parameterCount; i++)
    {
        const CROSS_SLIDE_PARAMETER *Parameter = &crossSlideParameters[i];

        if ((UINT32)Parameter->threshold > CROSS_SLIDE_THRESHOLD_COUNT || Parameter->distance < 0)
            return E_INVALIDARG;
        if (Parameter->threshold < CROSS_SLIDE_THRESHOLD_COUNT)
        {
            Distances[Parameter->threshold] = Parameter->distance * LengthUnit(Context);
            Given |= 1u << Parameter->threshold;
        }
    }
    if (IsBusy(Context))
        return E_ILLEGAL_METHOD_CALL;
    if (Given != (1u << CROSS_SLIDE_THRESHOLD_COUNT) - 1)
        return S_OK;

    for (i = 1; i < CROSS_SLIDE_THRESHOLD_COUNT; i++)
    {
        if (Distances[i] < Distances[i - 1])
            return E_INVALIDARG;
    }
    CopyMemory(Context->CrossSlide, Distances, sizeof(Distances));
    return S_OK;
}

HRESULT WINAPI GetCrossSlideParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    CROSS_SLIDE_THRESHOLD threshold,
    float *distance)
{
    if (!GetContext(interactionContext))
        return E_HANDLE;
    if (!distance)
        return E_POINTER;
    return E_ILLEGAL_METHOD_CALL;
}

static UINT32 ContactLimit(float Value)
{
    if (isnan(Value) || Value <= 0)
        return 0;
    return Value >= (float)UINT_MAX ? UINT_MAX : (UINT32)floor(Value + 0.5);
}

static HRESULT SetContactRange(HINTERACTIONCONTEXT Handle, UINT32 Parameter, float Value, BOOL Tap)
{
    PIC_CONTEXT Context = GetContext(Handle);

    if (!Context)
        return E_HANDLE;
    if (Parameter > 1)
        return E_INVALIDARG;
    if (IsBusy(Context))
        return E_ILLEGAL_METHOD_CALL;

    (Tap ? Context->TapContacts : Context->TranslationContacts)[Parameter] = ContactLimit(Value);
    return S_OK;
}

static HRESULT GetContactRange(HINTERACTIONCONTEXT Handle, UINT32 Parameter, float *Value, BOOL Tap)
{
    PIC_CONTEXT Context = GetContext(Handle);

    if (!Context)
        return E_HANDLE;
    if (!Value)
        return E_POINTER;
    if (Parameter > 1)
        return E_INVALIDARG;

    *Value = (float)(Tap ? Context->TapContacts : Context->TranslationContacts)[Parameter];
    return S_OK;
}

HRESULT WINAPI SetTapParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    TAP_PARAMETER parameter,
    float value)
{
    return SetContactRange(interactionContext, parameter, value, TRUE);
}

HRESULT WINAPI GetTapParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    TAP_PARAMETER parameter,
    float *value)
{
    return GetContactRange(interactionContext, parameter, value, TRUE);
}

HRESULT WINAPI SetTranslationParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    TRANSLATION_PARAMETER parameter,
    float value)
{
    return SetContactRange(interactionContext, parameter, value, FALSE);
}

HRESULT WINAPI GetTranslationParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    TRANSLATION_PARAMETER parameter,
    float *value)
{
    return GetContactRange(interactionContext, parameter, value, FALSE);
}

HRESULT WINAPI SetHoldParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    HOLD_PARAMETER parameter,
    float value)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if ((UINT32)parameter > HOLD_PARAMETER_THRESHOLD_START_DELAY ||
        (parameter == HOLD_PARAMETER_THRESHOLD_RADIUS && (!isfinite(value) || (value > 0 && value < 1))))
    {
        return E_INVALIDARG;
    }
    if (IsBusy(Context))
        return E_ILLEGAL_METHOD_CALL;

    switch (parameter)
    {
        case HOLD_PARAMETER_MIN_CONTACT_COUNT:
        case HOLD_PARAMETER_MAX_CONTACT_COUNT:
            Context->HoldContacts[parameter] = ContactLimit(value);
            break;
        case HOLD_PARAMETER_THRESHOLD_RADIUS:
            IcSetHoldRadius(Context, value);
            break;
        default:
            IcSetHoldDelay(Context, value);
            break;
    }
    return S_OK;
}

HRESULT WINAPI GetHoldParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    HOLD_PARAMETER parameter,
    float *value)
{
    if (!GetContext(interactionContext))
        return E_HANDLE;
    if (!value)
        return E_POINTER;
    return E_ILLEGAL_METHOD_CALL;
}

static BOOL IsWheelLength(MOUSE_WHEEL_PARAMETER Parameter)
{
    return Parameter != MOUSE_WHEEL_PARAMETER_DELTA_SCALE && Parameter != MOUSE_WHEEL_PARAMETER_DELTA_ROTATION;
}

HRESULT WINAPI SetMouseWheelParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    MOUSE_WHEEL_PARAMETER parameter,
    float value)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if ((UINT32)parameter < MOUSE_WHEEL_PARAMETER_CHAR_TRANSLATION_X ||
        (UINT32)parameter > MOUSE_WHEEL_PARAMETER_PAGE_TRANSLATION_Y || !IsPositive(value) ||
        (parameter == MOUSE_WHEEL_PARAMETER_DELTA_SCALE && value <= 1))
    {
        return E_INVALIDARG;
    }

    Context->Wheel[parameter] = IsWheelLength(parameter) ? (float)(value * LengthUnit(Context)) : value;
    return S_OK;
}

HRESULT WINAPI GetMouseWheelParameterInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    MOUSE_WHEEL_PARAMETER parameter,
    float *value)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (!value)
        return E_POINTER;
    if ((UINT32)parameter < MOUSE_WHEEL_PARAMETER_CHAR_TRANSLATION_X ||
        (UINT32)parameter > MOUSE_WHEEL_PARAMETER_PAGE_TRANSLATION_Y)
    {
        return E_INVALIDARG;
    }

    *value = (float)(Context->Wheel[parameter] / (IsWheelLength(parameter) ? LengthUnit(Context) : 1.0));
    return S_OK;
}

HRESULT WINAPI SetPivotInteractionContext(HINTERACTIONCONTEXT interactionContext, float x, float y, float radius)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    double Unit;

    if (!Context)
        return E_HANDLE;
    if (!isfinite(radius) || (radius > 0 && radius < 1))
        return E_INVALIDARG;

    Unit = LengthUnit(Context);
    Context->PivotSet = TRUE;
    Context->Pivot.X = x * Unit;
    Context->Pivot.Y = y * Unit;
    Context->PivotRadius = radius * Unit;
    return S_OK;
}

HRESULT WINAPI AddPointerInteractionContext(HINTERACTIONCONTEXT interactionContext, UINT32 pointerId)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    UINT32 i;

    if (!Context)
        return E_HANDLE;
    for (i = 0; i < Context->FilterCount; i++)
    {
        if (Context->Filter[i] == pointerId)
            return E_INVALIDARG;
    }
    if (Context->FilterCount == IC_MAX_CONTACTS)
        return E_OUTOFMEMORY;

    Context->Filter[Context->FilterCount++] = pointerId;
    return S_OK;
}

HRESULT WINAPI RemovePointerInteractionContext(HINTERACTIONCONTEXT interactionContext, UINT32 pointerId)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    UINT32 i;

    if (!Context)
        return E_HANDLE;
    for (i = 0; i < Context->FilterCount; i++)
    {
        if (Context->Filter[i] == pointerId)
        {
            Context->Filter[i] = Context->Filter[--Context->FilterCount];
            return S_OK;
        }
    }
    return E_INVALIDARG;
}

static HRESULT ValidateFrame(const POINTER_INFO *Pointers, UINT32 Count)
{
    UINT32 i, j;

    for (i = 0; i < Count; i++)
    {
        if (!Pointers[i].sourceDevice || Pointers[i].pointerType < PT_TOUCH)
            return INPUT_E_PACKET;
    }
    for (i = 0; i < Count; i++)
    {
        if (Pointers[i].pointerType != Pointers->pointerType ||
            Pointers[i].sourceDevice != Pointers->sourceDevice ||
            Pointers[i].frameId != Pointers->frameId ||
            Pointers[i].PerformanceCount != Pointers->PerformanceCount)
        {
            return INPUT_E_FRAME;
        }
        for (j = 0; j < i; j++)
        {
            if (Pointers[i].pointerId == Pointers[j].pointerId)
                return INPUT_E_FRAME;
        }
    }
    return S_OK;
}

static HRESULT ProcessFrames(PIC_CONTEXT Context, UINT32 Entries, UINT32 Count, const POINTER_INFO *Pointers)
{
    HRESULT Result;
    UINT32 i, j;

    if (Count > IC_MAX_CONTACTS)
        return E_INVALIDARG;

    for (i = 0; i < Entries; i++)
    {
        const POINTER_INFO *Frame = &Pointers[i * Count];

        Result = ValidateFrame(Frame, Count);
        if (FAILED(Result))
            return Result;
        if (Entries > 1)
        {
            for (j = 0; j < Count; j++)
            {
                if (!IcIsContact(Context, Frame[j].pointerId))
                    return INPUT_E_HISTORY;
            }
        }
        if (i && Frame->PerformanceCount > Pointers[(i - 1) * Count].PerformanceCount)
            return INPUT_E_HISTORY;
    }
    if (Context->HaveCounter &&
        (LONGLONG)Pointers[(Entries - 1) * Count].PerformanceCount < Context->LastCounter)
    {
        return INPUT_E_OUT_OF_ORDER;
    }

    for (i = Entries; i-- > 0;)
        IcProcessFrame(Context, &Pointers[i * Count], Count);

    Context->LastCounter = (LONGLONG)Pointers->PerformanceCount;
    Context->HaveCounter = TRUE;
    IcFlush(Context);
    return S_OK;
}

static HRESULT ProcessBuffered(PIC_CONTEXT Context)
{
    const UINT32 Count = Context->BufferedCount;

    if (!Count)
        return S_OK;
    Context->BufferedCount = 0;
    return ProcessFrames(Context, 1, Count, Context->Buffered);
}

HRESULT WINAPI ProcessPointerFramesInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    UINT32 entriesCount,
    UINT32 pointerCount,
    const POINTER_INFO *pointerInfo)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (!pointerInfo)
        return E_POINTER;
    if (!entriesCount || !pointerCount)
        return E_INVALIDARG;
    if (Context->InCallback)
        return INPUT_E_REENTRANCY;
    return ProcessFrames(Context, entriesCount, pointerCount, pointerInfo);
}

HRESULT WINAPI BufferPointerPacketsInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    UINT32 entriesCount,
    const POINTER_INFO *pointerInfo)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    HRESULT Result;
    UINT32 i;

    if (!Context)
        return E_HANDLE;
    if (!pointerInfo)
        return E_POINTER;
    if (!entriesCount)
        return E_INVALIDARG;
    if (Context->InCallback)
        return INPUT_E_REENTRANCY;

    for (i = entriesCount; i-- > 0;)
    {
        if (Context->BufferedCount &&
            (Context->Buffered[0].frameId != pointerInfo[i].frameId || Context->BufferedCount == IC_MAX_CONTACTS))
        {
            Result = ProcessBuffered(Context);
            if (FAILED(Result))
                return Result;
        }
        Context->Buffered[Context->BufferedCount++] = pointerInfo[i];
    }
    return S_OK;
}

HRESULT WINAPI ProcessBufferedPacketsInteractionContext(HINTERACTIONCONTEXT interactionContext)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (Context->InCallback)
        return INPUT_E_REENTRANCY;
    return ProcessBuffered(Context);
}

static ULONGLONG CurrentTime(const IC_CONTEXT *Context)
{
    LARGE_INTEGER Now;

    QueryPerformanceCounter(&Now);
    return IcMilliseconds(Context, Now.QuadPart);
}

HRESULT WINAPI ProcessInertiaWithTimeInteractionContext(HINTERACTIONCONTEXT interactionContext, UINT64 time)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    HRESULT Result;

    if (!Context)
        return E_HANDLE;
    if (Context->InCallback)
        return INPUT_E_REENTRANCY;

    Result = IcProcessGlide(Context, time / 1000);
    IcFlush(Context);
    return Result;
}

HRESULT WINAPI ProcessInertiaInteractionContext(HINTERACTIONCONTEXT interactionContext)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    return ProcessInertiaWithTimeInteractionContext(interactionContext, CurrentTime(Context) * 1000);
}

HRESULT WINAPI StopWithTimeInteractionContext(HINTERACTIONCONTEXT interactionContext, UINT64 time)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (Context->InCallback)
        return INPUT_E_REENTRANCY;

    IcStop(Context, time / 1000);
    IcFlush(Context);
    return S_OK;
}

HRESULT WINAPI StopInteractionContext(HINTERACTIONCONTEXT interactionContext)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    return StopWithTimeInteractionContext(interactionContext, CurrentTime(Context) * 1000);
}

HRESULT WINAPI ResetInteractionContext(HINTERACTIONCONTEXT interactionContext)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (Context->InCallback)
        return INPUT_E_REENTRANCY;

    IcReset(Context);
    return S_OK;
}

HRESULT WINAPI GetStateInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    const POINTER_INFO *pointerInfo,
    INTERACTION_STATE *state)
{
    PIC_CONTEXT Context = GetContext(interactionContext);

    if (!Context)
        return E_HANDLE;
    if (!state)
        return E_POINTER;

    *state = IcState(Context, pointerInfo);
    return S_OK;
}

HRESULT WINAPI GetInertiaEndInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    MANIPULATION_TRANSFORM *transform,
    UINT32 *translationTime,
    UINT32 *rotationTime,
    UINT32 *scalingTime)
{
    PIC_CONTEXT Context = GetContext(interactionContext);
    IC_DELTA Remaining;
    UINT32 Times[3];

    if (!Context)
        return E_HANDLE;
    if (!IcGlideEnd(Context, &Remaining, Times))
        return E_ILLEGAL_METHOD_CALL;
    if (!transform || !translationTime || !rotationTime || !scalingTime)
        return E_POINTER;

    IcFillTransform(Context, transform, &Remaining);
    *translationTime = Times[0];
    *rotationTime = Times[1];
    *scalingTime = Times[2];
    return S_OK;
}

/* Windows refuses valid arguments in every state of a gesture, with and without touch prediction */
HRESULT WINAPI OutputPredictionInteractionContext(
    HINTERACTIONCONTEXT interactionContext,
    UINT32 interval,
    UINT32 first,
    UINT32 second,
    UINT32 limit,
    MANIPULATION_TRANSFORM *transform)
{
    if (!GetContext(interactionContext))
        return E_HANDLE;
    if (!transform)
        return E_POINTER;
    if (!interval || limit < first || limit < second)
        return E_INVALIDARG;
    return E_ILLEGAL_METHOD_CALL;
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
