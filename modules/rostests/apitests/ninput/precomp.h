/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Common definitions of the interaction context tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <apitest.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <interactioncontext.h>

#ifndef INPUT_E_OUT_OF_ORDER
#define INPUT_E_OUT_OF_ORDER ((HRESULT)0x80400000L)
#define INPUT_E_PACKET       ((HRESULT)0x80400003L)
#define INPUT_E_FRAME        ((HRESULT)0x80400004L)
#define INPUT_E_HISTORY      ((HRESULT)0x80400005L)
#endif

#define NINPUT_FUNCTIONS(X) \
    X(Create, (HINTERACTIONCONTEXT *)) \
    X(Destroy, (HINTERACTIONCONTEXT)) \
    X(RegisterOutputCallback, (HINTERACTIONCONTEXT, INTERACTION_CONTEXT_OUTPUT_CALLBACK, void *)) \
    X(SetInteractionConfiguration, (HINTERACTIONCONTEXT, UINT32, const INTERACTION_CONTEXT_CONFIGURATION *)) \
    X(GetInteractionConfiguration, (HINTERACTIONCONTEXT, UINT32, INTERACTION_CONTEXT_CONFIGURATION *)) \
    X(SetProperty, (HINTERACTIONCONTEXT, INTERACTION_CONTEXT_PROPERTY, UINT32)) \
    X(GetProperty, (HINTERACTIONCONTEXT, INTERACTION_CONTEXT_PROPERTY, UINT32 *)) \
    X(SetInertiaParameter, (HINTERACTIONCONTEXT, INERTIA_PARAMETER, float)) \
    X(GetInertiaParameter, (HINTERACTIONCONTEXT, INERTIA_PARAMETER, float *)) \
    X(SetCrossSlideParameters, (HINTERACTIONCONTEXT, UINT32, CROSS_SLIDE_PARAMETER *)) \
    X(GetCrossSlideParameter, (HINTERACTIONCONTEXT, CROSS_SLIDE_THRESHOLD, float *)) \
    X(SetMouseWheelParameter, (HINTERACTIONCONTEXT, MOUSE_WHEEL_PARAMETER, float)) \
    X(GetMouseWheelParameter, (HINTERACTIONCONTEXT, MOUSE_WHEEL_PARAMETER, float *)) \
    X(SetTapParameter, (HINTERACTIONCONTEXT, TAP_PARAMETER, float)) \
    X(GetTapParameter, (HINTERACTIONCONTEXT, TAP_PARAMETER, float *)) \
    X(SetTranslationParameter, (HINTERACTIONCONTEXT, TRANSLATION_PARAMETER, float)) \
    X(GetTranslationParameter, (HINTERACTIONCONTEXT, TRANSLATION_PARAMETER, float *)) \
    X(SetHoldParameter, (HINTERACTIONCONTEXT, HOLD_PARAMETER, float)) \
    X(GetHoldParameter, (HINTERACTIONCONTEXT, HOLD_PARAMETER, float *)) \
    X(Reset, (HINTERACTIONCONTEXT)) \
    X(GetState, (HINTERACTIONCONTEXT, const POINTER_INFO *, INTERACTION_STATE *)) \
    X(AddPointer, (HINTERACTIONCONTEXT, UINT32)) \
    X(RemovePointer, (HINTERACTIONCONTEXT, UINT32)) \
    X(ProcessPointerFrames, (HINTERACTIONCONTEXT, UINT32, UINT32, const POINTER_INFO *)) \
    X(BufferPointerPackets, (HINTERACTIONCONTEXT, UINT32, const POINTER_INFO *)) \
    X(ProcessBufferedPackets, (HINTERACTIONCONTEXT)) \
    X(ProcessInertia, (HINTERACTIONCONTEXT)) \
    X(Stop, (HINTERACTIONCONTEXT)) \
    X(SetPivot, (HINTERACTIONCONTEXT, float, float, float))

#define DECLARE_FUNCTION(Name, Arguments) extern HRESULT (WINAPI *ic##Name)Arguments;
NINPUT_FUNCTIONS(DECLARE_FUNCTION)
#undef DECLARE_FUNCTION

extern HRESULT (WINAPI *icGetInertiaEnd)(HINTERACTIONCONTEXT, MANIPULATION_TRANSFORM *, UINT32 *, UINT32 *, UINT32 *);
extern HRESULT (WINAPI *icProcessInertiaWithTime)(HINTERACTIONCONTEXT, UINT64);
extern HRESULT (WINAPI *icStopWithTime)(HINTERACTIONCONTEXT, UINT64);
extern HRESULT (WINAPI *icOutputPrediction)(HINTERACTIONCONTEXT, UINT32, UINT32, UINT32, UINT32, MANIPULATION_TRANSFORM *);

extern LARGE_INTEGER Frequency;

/* Packets start 1000 seconds after the counter's origin, far from what the processor's clock can return here */
#define PACKET_ORIGIN_US 1000000000ULL

BOOL LoadInteractionContext(void);
BOOL TouchIsUnpredicted(void);
HINTERACTIONCONTEXT NewContext(UINT32 Manipulation, INTERACTION_CONTEXT_OUTPUT_CALLBACK Callback, void *Data);
void FillPointer(POINTER_INFO *Pointer, UINT32 Id, POINTER_INPUT_TYPE Type, char Event, LONG X, LONG Y, UINT64 Time);
UINT64 ClockMicroseconds(void);
