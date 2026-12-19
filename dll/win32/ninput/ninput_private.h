/*
 * PROJECT:     LiberNT Interaction Context
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private definitions of the gesture engine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windows.h>
#include <math.h>
#include <float.h>
#include <interactioncontext.h>

#ifndef INPUT_E_OUT_OF_ORDER
#define INPUT_E_OUT_OF_ORDER ((HRESULT)0x80400000L)
#define INPUT_E_REENTRANCY   ((HRESULT)0x80400001L)
#define INPUT_E_PACKET       ((HRESULT)0x80400003L)
#define INPUT_E_FRAME        ((HRESULT)0x80400004L)
#define INPUT_E_HISTORY      ((HRESULT)0x80400005L)
#endif

#define IC_PI 3.14159265358979323846

#define IC_MAX_CONTACTS 32
#define IC_MAX_SAMPLES  64

#define IC_HIMETRIC_PER_INCH 2540.0

typedef struct _IC_POINT
{
    double X;
    double Y;
} IC_POINT;

typedef struct _IC_DELTA
{
    IC_POINT Translation;
    double Scale;
    double Expansion;
    double Rotation;
} IC_DELTA;

typedef struct _IC_VELOCITY
{
    IC_POINT Translation;
    double Expansion;
    double Rotation;
} IC_VELOCITY;

typedef struct _IC_SAMPLE
{
    ULONGLONG Start;
    ULONGLONG End;
    IC_VELOCITY Velocity;
} IC_SAMPLE;

typedef struct _IC_CONTACT
{
    UINT32 Id;
    IC_POINT Position;
    IC_POINT Previous;
    IC_POINT Origin;
} IC_CONTACT;

typedef enum _IC_PHASE
{
    IcPhaseIdle,
    IcPhaseTracking,
    IcPhaseDone,
    IcPhaseManipulation,
    IcPhaseDrag,
    IcPhaseCrossSlide
} IC_PHASE;

typedef enum _IC_PEN_STAGE
{
    IcPenFlick,
    IcPenAnchored,
    IcPenResting
} IC_PEN_STAGE;

typedef enum _IC_GLIDE
{
    IcGlideNone,
    IcGlideInertia,
    IcGlideWheel
} IC_GLIDE;

typedef enum _IC_WHEEL_KIND
{
    IcWheelTranslateX,
    IcWheelTranslateY,
    IcWheelScale,
    IcWheelRotate
} IC_WHEEL_KIND;

typedef struct _IC_TAP
{
    BOOL Armed;
    BOOL Several;
    POINTER_INPUT_TYPE Type;
    ULONGLONG DownTime;
    ULONGLONG UpTime;
    IC_POINT Position;
} IC_TAP;

typedef struct _IC_INERTIA
{
    IC_VELOCITY Initial;
    double Speed;
    double TranslationDeceleration;
    double RotationDeceleration;
    double ExpansionDeceleration;
    double Radius;
} IC_INERTIA;

typedef struct _IC_WHEEL
{
    IC_WHEEL_KIND Kind;
    double Target;
    double Expansion;
    double Scale;
    double StartVelocity;
    double Value;
    double Velocity;
} IC_WHEEL;

typedef struct _IC_CONTEXT
{
    ULONG Signature;
    LONGLONG Frequency;

    INTERACTION_CONTEXT_OUTPUT_CALLBACK Callback;
    INTERACTION_CONTEXT_OUTPUT_CALLBACK2 Callback2;
    void *ClientData;
    void *ClientData2;
    BOOL InCallback;

    UINT32 Configuration[INTERACTION_ID_CROSS_SLIDE + 1];
    UINT32 Property[INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS + 1];
    double Inertia[INERTIA_PARAMETER_EXPANSION_EXPANSION + 1];
    double Wheel[MOUSE_WHEEL_PARAMETER_PAGE_TRANSLATION_Y + 1];
    double CrossSlide[CROSS_SLIDE_THRESHOLD_COUNT];
    UINT32 TapContacts[2];
    UINT32 TranslationContacts[2];
    UINT32 HoldContacts[2];
    double TouchRadius;
    double PenRadius;
    double TouchDelay;
    double PenDelay;
    BOOL PivotSet;
    IC_POINT Pivot;
    double PivotRadius;

    UINT32 Filter[IC_MAX_CONTACTS];
    UINT32 FilterCount;

    POINTER_INFO Buffered[IC_MAX_CONTACTS];
    UINT32 BufferedCount;

    LONGLONG LastCounter;
    BOOL HaveCounter;

    IC_PHASE Phase;
    POINTER_INPUT_TYPE Type;
    IC_CONTACT Contacts[IC_MAX_CONTACTS];
    UINT32 ContactCount;
    BOOL SeveralContacts;
    BOOL TapReached;
    BOOL Blocked;
    BOOL Leaving;
    BOOL Doubled;
    ULONGLONG JoinTime;
    ULONGLONG LiftTime;
    IC_POINT Pair;
    BOOL Secondary;
    BOOL LongPress;
    BOOL HoldActive;
    BOOL HoldFinished;
    ULONGLONG HoldTime;
    ULONGLONG DownTime;
    ULONGLONG FrameTime;
    ULONGLONG SampleTime;
    ULONGLONG PanTime;
    IC_POINT PanStart;
    ULONGLONG BeforePanTime;
    ULONGLONG MoveTime;
    IC_POINT Start;
    IC_PEN_STAGE PenStage;
    ULONGLONG PenStageTime;
    IC_POINT PenAnchor;
    IC_TAP Tap;

    IC_POINT Position;
    IC_POINT Reported;
    IC_DELTA Cumulative;
    IC_VELOCITY LastVelocity;
    MANIPULATION_RAILS_STATE Rails;
    BOOL RailHorizontal;
    double Radius;

    IC_SAMPLE Samples[IC_MAX_SAMPLES];
    UINT32 SampleCount;

    int CrossSign;
    int CrossSlop;
    BOOL CrossRearranging;
    UINT32 CrossState;

    IC_GLIDE Glide;
    ULONGLONG GlideStart;
    ULONGLONG GlideTime;
    IC_POINT GlideOrigin;
    IC_DELTA GlideBase;
    IC_INERTIA Throw;
    IC_WHEEL Roll;

    BOOL Pending;
    INTERACTION_CONTEXT_OUTPUT2 Output;
} IC_CONTEXT, *PIC_CONTEXT;

/* engine.c */
void IcInitialize(PIC_CONTEXT Context);
ULONGLONG IcMilliseconds(const IC_CONTEXT *Context, LONGLONG Counter);
double IcHimetricPerPixel(void);
void IcProcessFrame(PIC_CONTEXT Context, const POINTER_INFO *Pointers, UINT32 Count);
BOOL IcIsContact(PIC_CONTEXT Context, UINT32 Id);
void IcFlush(PIC_CONTEXT Context);
void IcReset(PIC_CONTEXT Context);
void IcSetHoldRadius(PIC_CONTEXT Context, double Radius);
void IcSetHoldDelay(PIC_CONTEXT Context, double Delay);
void IcStop(PIC_CONTEXT Context, ULONGLONG Time);
INTERACTION_STATE IcState(const IC_CONTEXT *Context, const POINTER_INFO *Pointer);
void IcEmit(PIC_CONTEXT Context, INTERACTION_ID Id, UINT32 Flags, IC_POINT Position, UINT32 Argument);
void IcEmitManipulation(PIC_CONTEXT Context, UINT32 Flags, IC_POINT Position, const IC_DELTA *Delta, const IC_VELOCITY *Velocity);
void IcIdentity(IC_DELTA *Delta);
void IcFillTransform(const IC_CONTEXT *Context, MANIPULATION_TRANSFORM *Transform, const IC_DELTA *Delta);

/* glide.c */
BOOL IcStartInertia(PIC_CONTEXT Context, IC_POINT Position, const IC_VELOCITY *Velocity);
void IcWheelInput(PIC_CONTEXT Context, const POINTER_INFO *Pointer);
HRESULT IcProcessGlide(PIC_CONTEXT Context, ULONGLONG Time);
void IcEndGlide(PIC_CONTEXT Context);
void IcInterruptGlide(PIC_CONTEXT Context);
void IcUpdateWheelSpeed(PIC_CONTEXT Context, ULONGLONG Time);
BOOL IcGlideEnd(const IC_CONTEXT *Context, IC_DELTA *Remaining, UINT32 Times[3]);
