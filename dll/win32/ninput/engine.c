/*
 * PROJECT:     LiberNT Interaction Context
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Gesture recognition for touch, pen and mouse pointers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ninput_private.h"

#define TOUCH_SLOP              270.0
#define MOUSE_SLOP              105.0
#define PEN_SLOP                100.0
#define PEN_FLICK_SLOP          500.0
#define PEN_FLICK_TIME          50
#define PEN_REST_TIME           300
#define PEN_HOLD_TIME           300
#define PEN_HOLD_LIMIT          2800
#define PEN_MINIMUM_RADIUS      50.0
#define PEN_MINIMUM_DELAY       100.0
#define TOUCH_HOLD_TIME         500
#define MOUSE_HOLD_TIME         1000

#define DOUBLE_TAP_TIME         300
#define FIRST_TAP_TIME          300
#define TOUCH_FIRST_TAP_SIZE    200.0
#define TOUCH_SECOND_TAP_SIZE   450.0
#define PEN_FIRST_TAP_SIZE      170.0
#define PEN_SECOND_TAP_SIZE     500.0

#define MINIMUM_RADIUS          529.0

#define RAILS_DISTANCE          270.0
#define TOUCH_RAILS_ANGLE       25.0
#define RAILS_ANGLE             22.5

#define QUICK_FLICK_TIME        150

#define VELOCITY_WINDOW         100
#define VELOCITY_LIMIT          250
#define VELOCITY_MINIMUM_COUNT  4

#define CROSS_SLIDE_ANGLE       22.5
#define CROSS_SLIDE_FRICTION    0.15

#define RAILS_FLAGS (INTERACTION_CONFIGURATION_FLAG_MANIPULATION_RAILS_X | \
                     INTERACTION_CONFIGURATION_FLAG_MANIPULATION_RAILS_Y)

static double Distance(IC_POINT From, IC_POINT To)
{
    return hypot(To.X - From.X, To.Y - From.Y);
}

static double WrapAngle(double Angle)
{
    if (Angle > IC_PI)
        Angle -= 2 * IC_PI;
    else if (Angle <= -IC_PI)
        Angle += 2 * IC_PI;
    return Angle;
}

void IcIdentity(IC_DELTA *Delta)
{
    ZeroMemory(Delta, sizeof(*Delta));
    Delta->Scale = 1.0;
}

ULONGLONG IcMilliseconds(const IC_CONTEXT *Context, LONGLONG Counter)
{
    return (ULONGLONG)(Counter / Context->Frequency) * 1000 +
           (ULONGLONG)(Counter % Context->Frequency) * 1000 / Context->Frequency;
}

double IcHimetricPerPixel(void)
{
    return IC_HIMETRIC_PER_INCH / USER_DEFAULT_SCREEN_DPI;
}

void IcInitialize(PIC_CONTEXT Context)
{
    UINT32 i;

    for (i = INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS; i <= INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS; i++)
        Context->Property[i] = 1;

    Context->Inertia[INERTIA_PARAMETER_TRANSLATION_DECELERATION] = 0.07;
    Context->Inertia[INERTIA_PARAMETER_ROTATION_DECELERATION] = 1.5e-5;
    Context->Inertia[INERTIA_PARAMETER_EXPANSION_DECELERATION] = 0.07;

    Context->Wheel[MOUSE_WHEEL_PARAMETER_CHAR_TRANSLATION_X] = 16.0 * IcHimetricPerPixel();
    Context->Wheel[MOUSE_WHEEL_PARAMETER_CHAR_TRANSLATION_Y] = 16.0 * IcHimetricPerPixel();
    Context->Wheel[MOUSE_WHEEL_PARAMETER_DELTA_SCALE] = 1.1;
    Context->Wheel[MOUSE_WHEEL_PARAMETER_DELTA_ROTATION] = IC_PI / 12;
    Context->Wheel[MOUSE_WHEEL_PARAMETER_PAGE_TRANSLATION_X] = 16.0 * IcHimetricPerPixel();
    Context->Wheel[MOUSE_WHEEL_PARAMETER_PAGE_TRANSLATION_Y] = 16.0 * IcHimetricPerPixel();

    Context->CrossSlide[CROSS_SLIDE_THRESHOLD_SELECT_START] = 605.0;
    Context->CrossSlide[CROSS_SLIDE_THRESHOLD_SPEED_BUMP_START] = 605.0;
    Context->CrossSlide[CROSS_SLIDE_THRESHOLD_SPEED_BUMP_END] = 3965.0;
    Context->CrossSlide[CROSS_SLIDE_THRESHOLD_REARRANGE_START] = 3965.0;

    Context->TapContacts[0] = Context->TranslationContacts[0] = Context->HoldContacts[0] = 1;
    Context->TapContacts[1] = Context->TranslationContacts[1] = Context->HoldContacts[1] = UINT_MAX;
    Context->TouchRadius = TOUCH_SLOP;
    Context->PenRadius = PEN_SLOP;
    Context->TouchDelay = TOUCH_HOLD_TIME;
    Context->PenDelay = PEN_HOLD_TIME;

    IcIdentity(&Context->Cumulative);
}

/* Output */

static void OutputScale(const IC_CONTEXT *Context, double *X, double *Y, double *Length)
{
    int Width, Height;

    *X = *Y = 1.0;
    if (Context->Property[INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS])
    {
        Width = GetSystemMetrics(SM_CXSCREEN);
        Height = GetSystemMetrics(SM_CYSCREEN);
        *X = *Y = 1.0 / IcHimetricPerPixel();
        if (Width > 0 && Height > 0)
        {
            *X = Width / floor(Width * IcHimetricPerPixel());
            *Y = Height / floor(Height * IcHimetricPerPixel());
        }
    }
    *Length = (*X + *Y) / 2;
}

static void Deliver(PIC_CONTEXT Context)
{
    const INTERACTION_CONTEXT_OUTPUT2 Output = Context->Output;
    INTERACTION_CONTEXT_OUTPUT Simple;

    Context->Pending = FALSE;
    Context->InCallback = TRUE;

    if (Context->Callback)
    {
        ZeroMemory(&Simple, sizeof(Simple));
        Simple.interactionId = Output.interactionId;
        Simple.interactionFlags = Output.interactionFlags;
        Simple.inputType = Output.inputType;
        Simple.x = Output.x;
        Simple.y = Output.y;
        CopyMemory(&Simple.arguments, &Output.arguments, sizeof(Simple.arguments));
        Context->Callback(Context->ClientData, &Simple);
    }
    if (Context->Callback2)
        Context->Callback2(Context->ClientData2, &Output);

    Context->InCallback = FALSE;
}

void IcFlush(PIC_CONTEXT Context)
{
    if (Context->Pending)
        Deliver(Context);
}

static BOOL IsUpdate(const INTERACTION_CONTEXT_OUTPUT2 *Output)
{
    return Output->interactionId == INTERACTION_ID_MANIPULATION &&
           Output->interactionFlags == INTERACTION_FLAG_NONE;
}

static void Queue(PIC_CONTEXT Context, INTERACTION_CONTEXT_OUTPUT2 *Output)
{
    if (Context->Pending && IsUpdate(&Context->Output) && IsUpdate(Output))
    {
        const MANIPULATION_TRANSFORM *Earlier = &Context->Output.arguments.manipulation.delta;
        MANIPULATION_TRANSFORM *Delta = &Output->arguments.manipulation.delta;

        Delta->translationX += Earlier->translationX;
        Delta->translationY += Earlier->translationY;
        Delta->scale *= Earlier->scale;
        Delta->expansion += Earlier->expansion;
        Delta->rotation += Earlier->rotation;
        Context->Pending = FALSE;
    }

    IcFlush(Context);
    Context->Output = *Output;
    Context->Pending = TRUE;
}

static void InitializeOutput(
    PIC_CONTEXT Context,
    INTERACTION_CONTEXT_OUTPUT2 *Output,
    INTERACTION_ID Id,
    UINT32 Flags,
    IC_POINT Position)
{
    double X, Y, Length;

    OutputScale(Context, &X, &Y, &Length);
    ZeroMemory(Output, sizeof(*Output));
    Output->interactionId = Id;
    Output->interactionFlags = (INTERACTION_FLAGS)Flags;
    Output->inputType = Context->Type;
    Output->contactCount = Output->currentContactCount = Context->ContactCount;
    Context->Reported = Position;
    Output->x = (float)(Position.X * X);
    Output->y = (float)(Position.Y * Y);
}

void IcEmit(PIC_CONTEXT Context, INTERACTION_ID Id, UINT32 Flags, IC_POINT Position, UINT32 Argument)
{
    INTERACTION_CONTEXT_OUTPUT2 Output;

    InitializeOutput(Context, &Output, Id, Flags, Position);
    Output.arguments.tap.count = Argument;
    Queue(Context, &Output);
}

void IcFillTransform(const IC_CONTEXT *Context, MANIPULATION_TRANSFORM *Transform, const IC_DELTA *Delta)
{
    double X, Y, Length;

    OutputScale(Context, &X, &Y, &Length);
    Transform->translationX = (float)(Delta->Translation.X * X);
    Transform->translationY = (float)(Delta->Translation.Y * Y);
    Transform->scale = (float)Delta->Scale;
    Transform->expansion = (float)(Delta->Expansion * Length);
    Transform->rotation = (float)Delta->Rotation;
}

void IcEmitManipulation(
    PIC_CONTEXT Context,
    UINT32 Flags,
    IC_POINT Position,
    const IC_DELTA *Delta,
    const IC_VELOCITY *Velocity)
{
    INTERACTION_CONTEXT_OUTPUT2 Output;
    INTERACTION_ARGUMENTS_MANIPULATION *Arguments = &Output.arguments.manipulation;
    double X, Y, Length;

    OutputScale(Context, &X, &Y, &Length);
    InitializeOutput(Context, &Output, INTERACTION_ID_MANIPULATION, Flags, Position);
    IcFillTransform(Context, &Arguments->delta, Delta);
    IcFillTransform(Context, &Arguments->cumulative, &Context->Cumulative);
    Arguments->velocity.velocityX = (float)(Velocity->Translation.X * X);
    Arguments->velocity.velocityY = (float)(Velocity->Translation.Y * Y);
    Arguments->velocity.velocityExpansion = (float)(Velocity->Expansion * Length);
    Arguments->velocity.velocityAngular = (float)Velocity->Rotation;
    Arguments->railsState = Context->Rails;
    Queue(Context, &Output);
}

/* Velocity */

static void AddSample(PIC_CONTEXT Context, ULONGLONG Time, const IC_DELTA *Delta)
{
    const double Elapsed = (double)(Time - Context->SampleTime);
    IC_SAMPLE *Sample;

    if (Time <= Context->SampleTime)
        return;

    if (Context->SampleCount == IC_MAX_SAMPLES)
    {
        MoveMemory(Context->Samples, Context->Samples + 1, (IC_MAX_SAMPLES - 1) * sizeof(*Sample));
        Context->SampleCount--;
    }

    Sample = &Context->Samples[Context->SampleCount++];
    Sample->Start = Context->SampleTime;
    Sample->End = Time;
    Sample->Velocity.Translation.X = Delta->Translation.X / Elapsed;
    Sample->Velocity.Translation.Y = Delta->Translation.Y / Elapsed;
    Sample->Velocity.Expansion = Delta->Expansion / Elapsed;
    Sample->Velocity.Rotation = Delta->Rotation / Elapsed;
    Context->SampleTime = Time;
}

static void MaskVelocity(const IC_CONTEXT *Context, IC_VELOCITY *Velocity)
{
    const UINT32 Flags = Context->Configuration[INTERACTION_ID_MANIPULATION];

    if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_X))
        Velocity->Translation.X = 0;
    if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_Y))
        Velocity->Translation.Y = 0;
    if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_SCALING))
        Velocity->Expansion = 0;
    if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_ROTATION))
        Velocity->Rotation = 0;
    if (Context->Rails == MANIPULATION_RAILS_STATE_RAILED)
    {
        if (Context->RailHorizontal)
            Velocity->Translation.Y = 0;
        else
            Velocity->Translation.X = 0;
    }
}

static void ComputeVelocity(const IC_CONTEXT *Context, ULONGLONG Time, IC_VELOCITY *Velocity)
{
    UINT32 Count, i;
    double Total, Weight;

    ZeroMemory(Velocity, sizeof(*Velocity));

    for (Count = 0; Count < Context->SampleCount; Count++)
    {
        const IC_SAMPLE *Sample = &Context->Samples[Context->SampleCount - 1 - Count];
        const ULONGLONG Age = Time - Sample->Start;

        if (Age > (Count < VELOCITY_MINIMUM_COUNT ? VELOCITY_LIMIT : VELOCITY_WINDOW))
            break;
    }
    if (!Count || Context->Rails == MANIPULATION_RAILS_STATE_UNDECIDED)
        return;

    Total = Count * (Count + 1) / 2.0;
    for (i = 0; i < Count; i++)
    {
        const IC_VELOCITY *Sample = &Context->Samples[Context->SampleCount - Count + i].Velocity;

        Weight = (i + 1) / Total;
        Velocity->Translation.X += Sample->Translation.X * Weight;
        Velocity->Translation.Y += Sample->Translation.Y * Weight;
        Velocity->Expansion += Sample->Expansion * Weight;
        Velocity->Rotation += Sample->Rotation * Weight;
    }

    MaskVelocity(Context, Velocity);
}

/* Contacts */

static IC_POINT Centroid(const IC_CONTEXT *Context, BOOL Previous)
{
    IC_POINT Sum = { 0, 0 };
    UINT32 i;

    for (i = 0; i < Context->ContactCount; i++)
    {
        const IC_POINT *Position = Previous ? &Context->Contacts[i].Previous : &Context->Contacts[i].Position;

        Sum.X += Position->X;
        Sum.Y += Position->Y;
    }
    if (Context->ContactCount)
    {
        Sum.X /= Context->ContactCount;
        Sum.Y /= Context->ContactCount;
    }
    return Sum;
}

static double MeanRadius(const IC_CONTEXT *Context)
{
    const IC_POINT Center = Centroid(Context, FALSE);
    double Sum = 0;
    UINT32 i;

    for (i = 0; i < Context->ContactCount; i++)
        Sum += Distance(Center, Context->Contacts[i].Position);
    return Context->ContactCount ? Sum / Context->ContactCount : 0;
}

static double PivotRotation(const IC_CONTEXT *Context, IC_POINT From, IC_POINT To)
{
    const double Radius = Distance(Context->Pivot, From);
    double Angle;

    if (!Context->PivotSet || Radius == 0)
        return 0;

    Angle = WrapAngle(atan2(To.Y - Context->Pivot.Y, To.X - Context->Pivot.X) -
                      atan2(From.Y - Context->Pivot.Y, From.X - Context->Pivot.X));
    if (Radius < Context->PivotRadius)
        Angle *= pow(Radius / Context->PivotRadius, 4);
    return Angle;
}

static void FrameDelta(const IC_CONTEXT *Context, IC_DELTA *Delta)
{
    const IC_POINT From = Centroid(Context, TRUE), To = Centroid(Context, FALSE);
    double Before = 0, After = 0, Rotation = 0;
    UINT32 i, Count = 0;

    IcIdentity(Delta);
    Delta->Translation.X = To.X - From.X;
    Delta->Translation.Y = To.Y - From.Y;

    if (Context->ContactCount == 1)
    {
        Delta->Rotation = PivotRotation(Context, From, To);
        return;
    }

    for (i = 0; i < Context->ContactCount; i++)
    {
        const IC_CONTACT *Contact = &Context->Contacts[i];
        const double FromRadius = Distance(From, Contact->Previous), ToRadius = Distance(To, Contact->Position);

        if (FromRadius < MINIMUM_RADIUS || ToRadius < MINIMUM_RADIUS)
            continue;

        Count++;
        Before += FromRadius;
        After += ToRadius;
        Rotation += WrapAngle(atan2(Contact->Position.Y - To.Y, Contact->Position.X - To.X) -
                              atan2(Contact->Previous.Y - From.Y, Contact->Previous.X - From.X));
    }
    if (!Count)
        return;

    Delta->Scale = After / Before;
    Delta->Expansion = (After - Before) / Count;
    Delta->Rotation = Rotation / Count;
}

static void Settle(PIC_CONTEXT Context)
{
    UINT32 i;

    for (i = 0; i < Context->ContactCount; i++)
        Context->Contacts[i].Previous = Context->Contacts[i].Position;
}

/* Manipulation */

static void MaskDelta(const IC_CONTEXT *Context, IC_DELTA *Delta)
{
    const UINT32 Flags = Context->Configuration[INTERACTION_ID_MANIPULATION];

    if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_X) ||
        (Context->Rails == MANIPULATION_RAILS_STATE_RAILED && !Context->RailHorizontal))
    {
        Delta->Translation.X = 0;
    }
    if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_Y) ||
        (Context->Rails == MANIPULATION_RAILS_STATE_RAILED && Context->RailHorizontal))
    {
        Delta->Translation.Y = 0;
    }
    if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_SCALING))
    {
        Delta->Scale = 1.0;
        Delta->Expansion = 0;
    }
    if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_ROTATION))
        Delta->Rotation = 0;
}

static void Accumulate(PIC_CONTEXT Context, const IC_DELTA *Delta)
{
    Context->Cumulative.Translation.X += Delta->Translation.X;
    Context->Cumulative.Translation.Y += Delta->Translation.Y;
    Context->Cumulative.Scale *= Delta->Scale;
    Context->Cumulative.Expansion += Delta->Expansion;
    Context->Cumulative.Rotation += Delta->Rotation;
}

static IC_POINT RailedPosition(const IC_CONTEXT *Context, IC_POINT Position)
{
    if (Context->Rails == MANIPULATION_RAILS_STATE_RAILED)
    {
        if (Context->RailHorizontal)
            Position.Y = Context->Start.Y;
        else
            Position.X = Context->Start.X;
    }
    return Position;
}

static void DecideRails(PIC_CONTEXT Context, IC_POINT Travel)
{
    const UINT32 Flags = Context->Configuration[INTERACTION_ID_MANIPULATION];
    const double Limit = Context->Type == PT_TOUCH ? TOUCH_RAILS_ANGLE : RAILS_ANGLE;
    const double Angle = atan2(fabs(Travel.Y), fabs(Travel.X)) * 180 / IC_PI;

    if (!(Flags & RAILS_FLAGS))
    {
        Context->Rails = MANIPULATION_RAILS_STATE_FREE;
        return;
    }
    if (hypot(Travel.X, Travel.Y) < RAILS_DISTANCE)
    {
        Context->Rails = MANIPULATION_RAILS_STATE_UNDECIDED;
        return;
    }

    Context->Rails = MANIPULATION_RAILS_STATE_FREE;
    if ((Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_RAILS_X) && Angle <= Limit)
    {
        Context->Rails = MANIPULATION_RAILS_STATE_RAILED;
        Context->RailHorizontal = TRUE;
    }
    else if ((Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_RAILS_Y) && 90 - Angle <= Limit)
    {
        Context->Rails = MANIPULATION_RAILS_STATE_RAILED;
        Context->RailHorizontal = FALSE;
    }
}

static double RemoveSlop(double Value, double Slop)
{
    if (fabs(Value) <= Slop)
        return 0;
    return Value > 0 ? Value - Slop : Value + Slop;
}

static void BeginManipulation(PIC_CONTEXT Context, ULONGLONG Time, double Slop, BOOL Moving)
{
    const UINT32 Flags = Context->Configuration[INTERACTION_ID_MANIPULATION];
    const BOOL HasX = (Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_X) != 0;
    const BOOL HasY = (Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_Y) != 0;
    const IC_POINT Position = Centroid(Context, FALSE);
    IC_POINT Travel = { 0, 0 };
    IC_DELTA Delta, Shape;
    IC_VELOCITY Velocity;
    double Length;
    UINT32 i;

    Context->BeforePanTime = Context->FrameTime;
    Context->MoveTime = Time;
    for (i = 0; Moving && i < Context->ContactCount; i++)
        Context->Contacts[i].Previous = Context->Contacts[i].Origin;
    FrameDelta(Context, &Shape);
    Shape.Translation.X = Shape.Translation.Y = 0;

    IcIdentity(&Delta);
    IcIdentity(&Context->Cumulative);
    Context->Phase = IcPhaseManipulation;
    Context->Rails = MANIPULATION_RAILS_STATE_FREE;
    Context->PanStart = Position;
    Context->PanTime = Time;

    if (Moving)
    {
        Travel.X = Position.X - Context->Start.X;
        Travel.Y = Position.Y - Context->Start.Y;
        DecideRails(Context, Travel);
        if (Context->ContactCount == 1)
            Delta.Rotation = PivotRotation(Context, Context->Start, Position);
        else
            Delta = Shape;

        if (Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_EXACT)
            Slop = 0;

        Length = hypot(Travel.X, Travel.Y);
        if (Context->Rails == MANIPULATION_RAILS_STATE_UNDECIDED)
        {
            IcIdentity(&Delta);
        }
        else if (Context->Rails == MANIPULATION_RAILS_STATE_RAILED || HasX != HasY)
        {
            Delta.Translation.X = RemoveSlop(Travel.X, Slop);
            Delta.Translation.Y = RemoveSlop(Travel.Y, Slop);
        }
        else if (Length > Slop)
        {
            Delta.Translation.X = Travel.X * (1 - Slop / Length);
            Delta.Translation.Y = Travel.Y * (1 - Slop / Length);
        }
    }

    MaskDelta(Context, &Delta);
    Accumulate(Context, &Delta);
    ComputeVelocity(Context, Time, &Velocity);
    IcEmitManipulation(Context, INTERACTION_FLAG_BEGIN, Moving ? Context->Start : Position, &Delta, &Velocity);
    Context->Position = Context->Reported = RailedPosition(Context, Position);
}

static void UpdateManipulation(PIC_CONTEXT Context, ULONGLONG Time, IC_DELTA *Delta, BOOL Joining)
{
    const IC_POINT Position = Centroid(Context, FALSE);
    IC_POINT Travel;
    IC_VELOCITY Velocity;

    if (Context->Rails == MANIPULATION_RAILS_STATE_UNDECIDED)
    {
        Travel.X = Position.X - Context->Start.X;
        Travel.Y = Position.Y - Context->Start.Y;
        DecideRails(Context, Travel);
        if (Context->Rails == MANIPULATION_RAILS_STATE_UNDECIDED)
        {
            Context->Position = Position;
            return;
        }
    }

    MaskDelta(Context, Delta);
    if (Joining)
        Context->Position = RailedPosition(Context, Position);

    if (Delta->Translation.X != 0 || Delta->Translation.Y != 0 || Delta->Scale != 1.0 ||
        Delta->Expansion != 0 || Delta->Rotation != 0)
    {
        Accumulate(Context, Delta);
        ComputeVelocity(Context, Time, &Velocity);
        IcEmitManipulation(Context, INTERACTION_FLAG_NONE, Context->Position, Delta, &Velocity);
    }
    Context->Position = RailedPosition(Context, Position);
}

static void EndManipulation(PIC_CONTEXT Context, ULONGLONG Time, IC_POINT Position, BOOL Cancelled)
{
    IC_DELTA None;
    IC_VELOCITY Velocity;

    ComputeVelocity(Context, Time, &Velocity);
    if (!Cancelled && Context->Type == PT_TOUCH && !Context->SeveralContacts &&
        !(Context->Configuration[INTERACTION_ID_MANIPULATION] & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_EXACT) &&
        Time - Context->DownTime < QUICK_FLICK_TIME && Context->MoveTime > Context->BeforePanTime)
    {
        const BOOL Moved = Context->MoveTime > Context->PanTime;
        const IC_POINT From = Moved ? Context->PanStart : Context->Start;
        const double Elapsed = (double)(Context->MoveTime - (Moved ? Context->PanTime : Context->BeforePanTime));

        Velocity.Translation.X = (Position.X - From.X) / Elapsed;
        Velocity.Translation.Y = (Position.Y - From.Y) / Elapsed;
        MaskVelocity(Context, &Velocity);
    }
    Position = RailedPosition(Context, Position);
    if (!Cancelled && IcStartInertia(Context, Position, &Velocity))
        return;

    IcIdentity(&None);
    IcEmitManipulation(Context, INTERACTION_FLAG_END, Position, &None, &Velocity);
}

/* Cross slide */

static double Truncate(double Value)
{
    return Value < 0 ? ceil(Value) : floor(Value);
}

static void EmitCrossSlide(PIC_CONTEXT Context, UINT32 Flags, IC_POINT Position)
{
    const UINT32 Configuration = Context->Configuration[INTERACTION_ID_CROSS_SLIDE];
    const BOOL Horizontal = (Configuration & INTERACTION_CONFIGURATION_FLAG_CROSS_SLIDE_HORIZONTAL) != 0;
    const double Select = Context->CrossSlide[CROSS_SLIDE_THRESHOLD_SELECT_START];
    const double Along = Context->CrossSign * (Horizontal ? Position.X - Context->Start.X : Position.Y - Context->Start.Y);
    const double Across = Horizontal ? Position.Y - Context->Start.Y : Position.X - Context->Start.X;
    const double Free = max(0.0, Select - TOUCH_SLOP);
    double Main = Along - Context->CrossSlop, Side = 0;
    UINT32 State = CROSS_SLIDE_FLAGS_NONE;

    if (!(Flags & INTERACTION_FLAG_BEGIN))
    {
        if ((Configuration & INTERACTION_CONFIGURATION_FLAG_CROSS_SLIDE_REARRANGE) &&
            Along >= Context->CrossSlide[CROSS_SLIDE_THRESHOLD_REARRANGE_START])
        {
            Context->CrossRearranging = TRUE;
        }

        if (Context->CrossRearranging)
        {
            State = CROSS_SLIDE_FLAGS_REARRANGE;
            Main = Along;
            Side = Across;
        }
        else if (Along >= Select)
        {
            if (Configuration & INTERACTION_CONFIGURATION_FLAG_CROSS_SLIDE_SELECT)
                State |= CROSS_SLIDE_FLAGS_SELECT;
            if (Configuration & INTERACTION_CONFIGURATION_FLAG_CROSS_SLIDE_SPEED_BUMP)
            {
                State |= CROSS_SLIDE_FLAGS_SPEED_BUMP;
                Main = Select - Context->CrossSlop + Truncate(CROSS_SLIDE_FRICTION * (Along - Select));
                if (fabs(Across) > Free)
                    Side = Truncate(CROSS_SLIDE_FRICTION * (Across > 0 ? Across - Free : Across + Free));
            }
        }
    }

    Main *= Context->CrossSign;
    Position.X = Context->Start.X + (Horizontal ? Main : Side);
    Position.Y = Context->Start.Y + (Horizontal ? Side : Main);
    Context->CrossState = State;
    IcEmit(Context, INTERACTION_ID_CROSS_SLIDE, Flags, Position, State);
}

static BOOL BeginCrossSlide(PIC_CONTEXT Context, IC_POINT Position)
{
    const UINT32 Configuration = Context->Configuration[INTERACTION_ID_CROSS_SLIDE];
    const BOOL Horizontal = (Configuration & INTERACTION_CONFIGURATION_FLAG_CROSS_SLIDE_HORIZONTAL) != 0;
    const double X = Position.X - Context->Start.X, Y = Position.Y - Context->Start.Y;
    const double Along = Horizontal ? X : Y, Across = Horizontal ? Y : X;

    if (!(Configuration & INTERACTION_CONFIGURATION_FLAG_CROSS_SLIDE) ||
        atan2(fabs(Across), fabs(Along)) * 180 / IC_PI > CROSS_SLIDE_ANGLE)
    {
        return FALSE;
    }

    Context->Phase = IcPhaseCrossSlide;
    Context->CrossSign = Along < 0 ? -1 : 1;
    Context->CrossRearranging = FALSE;
    Context->CrossSlop = 0;
    if (!(Configuration & INTERACTION_CONFIGURATION_FLAG_CROSS_SLIDE_EXACT))
        Context->CrossSlop = (int)(TOUCH_SLOP * fabs(Along) / hypot(X, Y));
    EmitCrossSlide(Context, INTERACTION_FLAG_BEGIN, Position);
    return TRUE;
}

/* Tracking */

static BOOL OutsideBox(IC_POINT Center, IC_POINT Position, double Size)
{
    return Position.X - Center.X < -Size || Position.X - Center.X >= Size ||
           Position.Y - Center.Y < -Size || Position.Y - Center.Y >= Size;
}

static BOOL HasAll(const IC_CONTEXT *Context, INTERACTION_ID Id, UINT32 Flags)
{
    return (Context->Configuration[Id] & Flags) == Flags;
}

static BOOL TapsWithSeveralContacts(const IC_CONTEXT *Context)
{
    return HasAll(Context, INTERACTION_ID_TAP, INTERACTION_CONFIGURATION_FLAG_TAP |
                                               INTERACTION_CONFIGURATION_FLAG_TAP_MULTIPLE_FINGER);
}

static BOOL HoldsWithSeveralContacts(const IC_CONTEXT *Context)
{
    return HasAll(Context, INTERACTION_ID_HOLD, INTERACTION_CONFIGURATION_FLAG_HOLD |
                                                INTERACTION_CONFIGURATION_FLAG_HOLD_MULTIPLE_FINGER);
}

static BOOL WaitsForSeveralContacts(const IC_CONTEXT *Context)
{
    return TapsWithSeveralContacts(Context) || HoldsWithSeveralContacts(Context);
}

/* Taps and holds of several contacts are reported between the first two of them */
static IC_POINT RestingPoint(const IC_CONTEXT *Context)
{
    return Context->SeveralContacts ? Context->Pair : Context->Start;
}

static void CancelHold(PIC_CONTEXT Context, IC_POINT Position)
{
    if (Context->HoldActive)
        IcEmit(Context, INTERACTION_ID_HOLD, INTERACTION_FLAG_END | INTERACTION_FLAG_CANCEL, Position, 0);
    Context->HoldActive = FALSE;
}

static double TouchReach(const IC_CONTEXT *Context, IC_POINT Position)
{
    double Reach = 0;
    UINT32 i;

    if (!Context->SeveralContacts)
        return Distance(Context->Start, Position);
    for (i = 0; i < Context->ContactCount; i++)
        Reach = max(Reach, Distance(Context->Contacts[i].Origin, Context->Contacts[i].Position));
    return Reach;
}

static BOOL HasLeftStart(PIC_CONTEXT Context, ULONGLONG Time, IC_POINT Position, double *Slop)
{
    if (Context->Type == PT_MOUSE)
    {
        *Slop = MOUSE_SLOP;
        return fabs(Position.X - Context->Start.X) > MOUSE_SLOP ||
               fabs(Position.Y - Context->Start.Y) > MOUSE_SLOP;
    }
    if (Context->Type != PT_PEN)
    {
        const double Reach = TouchReach(Context, Position);
        const BOOL Leaving = Context->Leaving;

        *Slop = Context->TouchRadius;
        if (!WaitsForSeveralContacts(Context))
            return Reach >= *Slop;

        if (Reach >= *Slop)
            Context->Blocked = TRUE;
        if (Reach <= *Slop || Context->SeveralContacts || !HoldsWithSeveralContacts(Context) ||
            HasAll(Context, INTERACTION_ID_CROSS_SLIDE, INTERACTION_CONFIGURATION_FLAG_CROSS_SLIDE))
        {
            return Leaving || Reach > *Slop;
        }
        /* While a hold can take more fingers, the first one starts to move one frame late */
        Context->Leaving = TRUE;
        return Leaving;
    }

    *Slop = Context->PenRadius;
    if (Context->PenStage != IcPenResting && OutsideBox(Context->Start, Position, PEN_FLICK_SLOP))
        return TRUE;
    if (Context->PenStage != IcPenFlick)
        return OutsideBox(Context->PenAnchor, Position, *Slop);

    if (Time - Context->DownTime >= PEN_FLICK_TIME)
    {
        Context->PenStage = IcPenAnchored;
        Context->PenStageTime = Time;
        Context->PenAnchor = Position;
    }
    return FALSE;
}

static void TrackHold(PIC_CONTEXT Context, ULONGLONG Time)
{
    const UINT32 Flags = Context->Configuration[INTERACTION_ID_HOLD];
    const UINT32 Contacts = Context->SeveralContacts ? Context->ContactCount : 1;
    BOOL Enabled = (Flags & INTERACTION_CONFIGURATION_FLAG_HOLD) != 0;
    BOOL Reached = FALSE;

    if (HoldsWithSeveralContacts(Context))
        Enabled = Contacts >= Context->HoldContacts[0] && Contacts <= Context->HoldContacts[1];
    if (Context->SeveralContacts && (!HoldsWithSeveralContacts(Context) || Contacts < 2))
        return;

    if (Context->HoldActive)
    {
        if (Context->Type == PT_PEN && Time - Context->HoldTime >= PEN_HOLD_LIMIT)
        {
            IcEmit(Context, INTERACTION_ID_HOLD, INTERACTION_FLAG_END, Context->Start, 0);
            Context->HoldActive = Context->LongPress = FALSE;
            Context->HoldFinished = TRUE;
        }
        return;
    }
    if (Context->LongPress || Context->HoldFinished)
        return;

    switch (Context->Type)
    {
        case PT_MOUSE:
            if (!(Flags & INTERACTION_CONFIGURATION_FLAG_HOLD_MOUSE))
                return;
            Reached = Time - Context->DownTime >= MOUSE_HOLD_TIME;
            break;

        case PT_PEN:
            if (Context->PenStage == IcPenAnchored && Time - Context->PenStageTime >= PEN_REST_TIME)
            {
                Context->PenStage = IcPenResting;
                Context->PenStageTime = Time;
            }
            Reached = Enabled && Context->PenStage == IcPenResting &&
                      Time - Context->PenStageTime >= Context->PenDelay;
            break;

        default:
            Reached = Context->SeveralContacts ? Time - Context->JoinTime > Context->TouchDelay
                                               : Time - Context->DownTime >= Context->TouchDelay;
            break;
    }

    if (Reached)
    {
        Context->LongPress = TRUE;
        Context->HoldActive = Enabled;
        Context->HoldTime = Time;
        if (Enabled)
        {
            IcEmit(Context, INTERACTION_ID_HOLD, INTERACTION_FLAG_BEGIN,
                   Context->Type == PT_PEN ? Centroid(Context, FALSE) : RestingPoint(Context), 0);
        }
    }
}

static BOOL CanManipulate(const IC_CONTEXT *Context)
{
    return (Context->Configuration[INTERACTION_ID_MANIPULATION] & INTERACTION_CONFIGURATION_FLAG_MANIPULATION) &&
           Context->ContactCount >= Context->TranslationContacts[0] &&
           Context->ContactCount <= Context->TranslationContacts[1];
}

static void LeaveStart(PIC_CONTEXT Context, ULONGLONG Time, IC_POINT Position, double Slop)
{
    CancelHold(Context, Context->Type == PT_MOUSE ? Position : RestingPoint(Context));

    if (Context->ContactCount == 1 && BeginCrossSlide(Context, Position))
        return;

    if ((Context->Configuration[INTERACTION_ID_DRAG] & INTERACTION_CONFIGURATION_FLAG_DRAG) &&
        (Context->Type == PT_MOUSE || Context->Type == PT_PEN))
    {
        Context->Phase = IcPhaseDrag;
        IcEmit(Context, INTERACTION_ID_DRAG, INTERACTION_FLAG_BEGIN,
               Context->Type == PT_MOUSE ? Position : Context->Start, 0);
        return;
    }

    if (CanManipulate(Context))
        BeginManipulation(Context, Time, Slop, TRUE);
    else
        Context->Phase = IcPhaseDone;
}

static void Track(PIC_CONTEXT Context, ULONGLONG Time)
{
    const BOOL Ignoring = Context->ContactCount > 1 && !Context->SeveralContacts;
    const IC_POINT Position = Ignoring ? Context->Contacts[0].Position : Centroid(Context, FALSE);
    double Slop;

    if (Context->ContactCount == 1 && Context->TranslationContacts[0] > 1 &&
        (Context->Configuration[INTERACTION_ID_MANIPULATION] & INTERACTION_CONFIGURATION_FLAG_MANIPULATION))
    {
        TrackHold(Context, Time);
        return;
    }

    if (HasLeftStart(Context, Time, Position, &Slop))
        LeaveStart(Context, Time, Position, Slop);
    else if (!Context->Blocked)
        TrackHold(Context, Time);
}

static BOOL IsSecondTap(const IC_CONTEXT *Context, ULONGLONG Time, IC_POINT Position)
{
    const IC_TAP *Tap = &Context->Tap;
    const double X = fabs(Position.X - Tap->Position.X), Y = fabs(Position.Y - Tap->Position.Y);

    if (!Tap->Armed || Tap->Several || Tap->Type != Context->Type)
        return FALSE;
    if (Context->Type == PT_MOUSE)
    {
        return Time - Tap->DownTime <= GetDoubleClickTime() &&
               X <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 * IcHimetricPerPixel() &&
               Y <= GetSystemMetrics(SM_CYDOUBLECLK) / 2 * IcHimetricPerPixel();
    }
    return Time - Tap->UpTime <= DOUBLE_TAP_TIME &&
           max(X, Y) <= (Context->Type == PT_PEN ? PEN_SECOND_TAP_SIZE : TOUCH_SECOND_TAP_SIZE);
}

static void BeginTracking(PIC_CONTEXT Context, ULONGLONG Time, BOOL Secondary)
{
    Context->Phase = IcPhaseTracking;
    Context->DownTime = Context->FrameTime = Context->SampleTime = Time;
    Context->Start = Context->Position = Context->Contacts[0].Position;
    Context->Secondary = Secondary;
    Context->SeveralContacts = Context->TapReached = FALSE;
    Context->Blocked = Context->Leaving = Context->Doubled = FALSE;
    Context->LongPress = Context->HoldActive = Context->HoldFinished = FALSE;
    Context->PenStage = IcPenFlick;
    Context->SampleCount = 0;
    Context->Radius = 0;
    Context->LiftTime = 0;
    Context->Rails = MANIPULATION_RAILS_STATE_FREE;

    if (!Secondary && IsSecondTap(Context, Time, Context->Start))
    {
        IcEmit(Context, INTERACTION_ID_TAP, INTERACTION_FLAG_BEGIN | INTERACTION_FLAG_END, Context->Tap.Position, 2);
        Context->Phase = IcPhaseDone;
        Context->Doubled = TRUE;
    }
    Context->Tap.Armed = FALSE;
}

static void ArmDoubleTap(PIC_CONTEXT Context, ULONGLONG Time)
{
    if (!HasAll(Context, INTERACTION_ID_TAP, INTERACTION_CONFIGURATION_FLAG_TAP | INTERACTION_CONFIGURATION_FLAG_TAP_DOUBLE) ||
        (Context->SeveralContacts && Context->LiftTime - Context->DownTime > FIRST_TAP_TIME))
    {
        return;
    }
    Context->Tap.Armed = TRUE;
    Context->Tap.Several = Context->SeveralContacts;
    Context->Tap.Type = Context->Type;
    Context->Tap.DownTime = Context->DownTime;
    Context->Tap.UpTime = Time;
    Context->Tap.Position = Context->Start;
}

static void EndTracking(PIC_CONTEXT Context, ULONGLONG Time, IC_POINT Position, UINT32 Lifted)
{
    const UINT32 Both = INTERACTION_FLAG_BEGIN | INTERACTION_FLAG_END;
    const UINT32 TapFlags = Context->Configuration[INTERACTION_ID_TAP];
    const BOOL SecondaryTap = (Context->Configuration[INTERACTION_ID_SECONDARY_TAP] &
                               INTERACTION_CONFIGURATION_FLAG_SECONDARY_TAP) != 0;
    const double Travel = Distance(Context->Start, Position);
    const double Reach = max(fabs(Position.X - Context->Start.X), fabs(Position.Y - Context->Start.Y));
    const double Limit = Context->Type == PT_PEN ? PEN_FIRST_TAP_SIZE : TOUCH_FIRST_TAP_SIZE;
    const BOOL Quick = Time - Context->DownTime <= FIRST_TAP_TIME;
    const BOOL Held = Context->HoldActive;

    if (Held)
    {
        IcEmit(Context, INTERACTION_ID_HOLD, INTERACTION_FLAG_END,
               SecondaryTap || Context->SeveralContacts ? RestingPoint(Context) : Position, 0);
        Context->HoldActive = FALSE;
    }
    if (Context->Blocked)
        return;
    if (Context->SeveralContacts)
    {
        if (TapsWithSeveralContacts(Context) && Context->TapReached && !Held)
            IcEmit(Context, INTERACTION_ID_TAP, Both, Context->Pair, 1);
        ArmDoubleTap(Context, Time);
        return;
    }
    if (Context->LongPress || Context->Secondary)
    {
        if (SecondaryTap)
            IcEmit(Context, INTERACTION_ID_SECONDARY_TAP, Both, Context->Start, 0);
        if (Context->Secondary ? Context->Type == PT_PEN : Context->Type == PT_TOUCH && Quick && Reach <= Limit)
            ArmDoubleTap(Context, Time);
        return;
    }
    if (!(TapFlags & INTERACTION_CONFIGURATION_FLAG_TAP))
        return;

    if (Context->TranslationContacts[0] > 1 && Travel >= TOUCH_SLOP)
        Context->Start = Position;
    if (!TapsWithSeveralContacts(Context) || Context->TapContacts[0] <= 1)
        IcEmit(Context, INTERACTION_ID_TAP, Both, Context->Start, 1);

    if ((TapFlags & INTERACTION_CONFIGURATION_FLAG_TAP_DOUBLE) &&
        (Context->Type == PT_MOUSE || (Quick && Reach <= Limit)))
    {
        ArmDoubleTap(Context, Time);
    }
}

/* Frames */

static IC_CONTACT *FindContact(PIC_CONTEXT Context, UINT32 Id)
{
    UINT32 i;

    for (i = 0; i < Context->ContactCount; i++)
    {
        if (Context->Contacts[i].Id == Id)
            return &Context->Contacts[i];
    }
    return NULL;
}

static BOOL PassesFilter(const IC_CONTEXT *Context, UINT32 Id)
{
    UINT32 i;

    if (!Context->Property[INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS])
        return TRUE;
    for (i = 0; i < Context->FilterCount; i++)
    {
        if (Context->Filter[i] == Id)
            return TRUE;
    }
    return FALSE;
}

static void CancelGesture(PIC_CONTEXT Context, ULONGLONG Time)
{
    switch (Context->Phase)
    {
        case IcPhaseManipulation:
            EndManipulation(Context, Context->SampleTime,
                            Context->Type == PT_TOUCH ? Context->Reported : Context->Position, TRUE);
            break;
        case IcPhaseTracking:
            if (Context->HoldActive)
                IcEmit(Context, INTERACTION_ID_HOLD, INTERACTION_FLAG_END, RestingPoint(Context), 0);
            break;
        case IcPhaseDrag:
            IcEmit(Context, INTERACTION_ID_DRAG, INTERACTION_FLAG_END, Context->Reported, 0);
            break;
        case IcPhaseCrossSlide:
            IcEmit(Context, INTERACTION_ID_CROSS_SLIDE, INTERACTION_FLAG_END, Context->Reported, Context->CrossState);
            break;
        default:
            break;
    }
    Context->HoldActive = FALSE;
    Context->ContactCount = 0;
    Context->Phase = IcPhaseIdle;
}

static void MoveContacts(PIC_CONTEXT Context, ULONGLONG Time, BOOL Joining)
{
    const IC_POINT Position = Centroid(Context, FALSE);
    const BOOL Moved = Distance(Centroid(Context, TRUE), Position) != 0;
    IC_DELTA Delta;

    FrameDelta(Context, &Delta);
    AddSample(Context, Time, &Delta);
    if (Moved)
        Context->MoveTime = Time;

    switch (Context->Phase)
    {
        case IcPhaseTracking:
            Track(Context, Time);
            break;
        case IcPhaseManipulation:
            UpdateManipulation(Context, Time, &Delta, Joining);
            break;
        case IcPhaseDrag:
            if (Moved)
                IcEmit(Context, INTERACTION_ID_DRAG, INTERACTION_FLAG_NONE, Position, 0);
            Context->Position = Position;
            break;
        case IcPhaseCrossSlide:
            if (Moved)
                EmitCrossSlide(Context, INTERACTION_FLAG_NONE, Position);
            Context->Position = Position;
            break;
        default:
            break;
    }
}

static void LiftContacts(PIC_CONTEXT Context, ULONGLONG Time, const BOOL *Up, UINT32 Lifted)
{
    const UINT32 Before = Context->ContactCount;
    IC_POINT Last = { 0, 0 };
    IC_DELTA Delta;
    UINT32 i, Kept = 0;

    if (Before > 1)
        Context->Radius = MeanRadius(Context);
    if (Up[0] && !Context->LiftTime)
        Context->LiftTime = Time;

    if (Lifted < Before)
    {
        for (i = 0; i < Before; i++)
        {
            if (!Up[i])
                Context->Contacts[Kept++] = Context->Contacts[i];
        }
        Context->ContactCount = Kept;
        if (Kept == 1 && Context->Phase == IcPhaseTracking)
            Context->Start = Context->Contacts[0].Origin;
        if (Up[0])
        {
            IcIdentity(&Delta);
            AddSample(Context, Time, &Delta);
        }
        else if (Kept > 1)
        {
            Context->SampleTime = Time;
        }
        Context->Position = RailedPosition(Context, Centroid(Context, FALSE));
        return;
    }

    if (Context->Type == PT_TOUCH && Context->Phase == IcPhaseManipulation)
    {
        for (i = 0; i < Before; i++)
            Context->Contacts[i].Position = Context->Contacts[i].Previous;
    }

    FrameDelta(Context, &Delta);
    if (Delta.Translation.X != 0 || Delta.Translation.Y != 0 || Delta.Expansion != 0 || Delta.Rotation != 0)
        AddSample(Context, Time, &Delta);
    Last = Context->Contacts[Before - 1].Position;
    Context->ContactCount = 0;

    switch (Context->Phase)
    {
        case IcPhaseTracking:
            EndTracking(Context, Time, Last, Lifted);
            break;
        case IcPhaseManipulation:
            EndManipulation(Context, Time, Last, FALSE);
            if (Context->SeveralContacts)
                ArmDoubleTap(Context, Time);
            break;
        case IcPhaseDrag:
            IcEmit(Context, INTERACTION_ID_DRAG, INTERACTION_FLAG_END, Last, 0);
            break;
        case IcPhaseCrossSlide:
            EmitCrossSlide(Context, INTERACTION_FLAG_END, Last);
            break;
        default:
            if (Context->SeveralContacts && !Context->Doubled)
                ArmDoubleTap(Context, Time);
            break;
    }
    Context->Phase = IcPhaseIdle;
}

static void JoinContacts(PIC_CONTEXT Context, ULONGLONG Time, UINT32 Before)
{
    const UINT32 Contacts = Context->ContactCount;
    UINT32 i;

    if (!WaitsForSeveralContacts(Context))
    {
        if (CanManipulate(Context))
        {
            CancelHold(Context, Context->Start);
            Context->SeveralContacts = TRUE;
            Context->ContactCount = 2;
            BeginManipulation(Context, Time, 0, FALSE);
            Context->ContactCount = Contacts;
        }
        else if (!Before)
        {
            Context->SeveralContacts = TRUE;
            Context->Phase = IcPhaseDone;
        }
        return;
    }

    if (Before < 2)
    {
        CancelHold(Context, Context->Start);
        Context->Pair.X = (Context->Contacts[0].Origin.X + Context->Contacts[1].Origin.X) / 2;
        Context->Pair.Y = (Context->Contacts[0].Origin.Y + Context->Contacts[1].Origin.Y) / 2;
    }
    for (i = max(Before + 1, 2); i <= Contacts; i++)
    {
        if (i >= Context->TapContacts[0] && i <= Context->TapContacts[1])
            Context->TapReached = TRUE;
    }
    Context->SeveralContacts = TRUE;
    Context->Leaving = FALSE;
    Context->Start = Centroid(Context, FALSE);
    if (Context->HoldActive)
        return;
    Context->LongPress = Context->HoldFinished = FALSE;
    Context->JoinTime = Time;
}

BOOL IcIsContact(PIC_CONTEXT Context, UINT32 Id)
{
    return !PassesFilter(Context, Id) || FindContact(Context, Id);
}

void IcProcessFrame(PIC_CONTEXT Context, const POINTER_INFO *Pointers, UINT32 Count)
{
    const ULONGLONG Time = IcMilliseconds(Context, (LONGLONG)Pointers->PerformanceCount);
    const UINT32 Existing = Context->ContactCount;
    BOOL Up[IC_MAX_CONTACTS] = { FALSE };
    BOOL Cancelled = FALSE, Secondary = FALSE, Present = FALSE;
    UINT32 i, Lifted = 0, Added = 0;

    for (i = 0; i < Count; i++)
    {
        const POINTER_INFO *Pointer = &Pointers[i];
        const IC_POINT Position = { Pointer->ptHimetricLocationRaw.x, Pointer->ptHimetricLocationRaw.y };
        IC_CONTACT *Contact;

        if (!PassesFilter(Context, Pointer->pointerId))
            continue;

        if (Pointer->pointerFlags & (POINTER_FLAG_WHEEL | POINTER_FLAG_HWHEEL))
        {
            if (!Context->ContactCount)
            {
                Context->Type = Pointer->pointerType;
                IcWheelInput(Context, Pointer);
            }
            continue;
        }

        Contact = FindContact(Context, Pointer->pointerId);
        if (Contact)
        {
            Present = TRUE;
            Contact->Position = Position;
            if (Pointer->pointerFlags & POINTER_FLAG_CANCELED)
                Cancelled = TRUE;
            if ((Pointer->pointerFlags & POINTER_FLAG_UP) || !(Pointer->pointerFlags & POINTER_FLAG_INCONTACT))
            {
                Up[Contact - Context->Contacts] = TRUE;
                Lifted++;
            }
            continue;
        }

        if (!(Pointer->pointerFlags & POINTER_FLAG_INCONTACT) || Context->ContactCount == IC_MAX_CONTACTS)
            continue;

        Context->Contacts[Context->ContactCount].Id = Pointer->pointerId;
        Context->Contacts[Context->ContactCount].Position = Position;
        Context->Contacts[Context->ContactCount].Previous = Position;
        Context->Contacts[Context->ContactCount].Origin = Position;
        Context->ContactCount++;
        Added++;
        if (!Existing)
            Context->Type = Pointer->pointerType;
        if (Pointer->pointerFlags & POINTER_FLAG_SECONDBUTTON)
            Secondary = TRUE;
    }

    if (!Present && !Added)
        return;

    if (Cancelled)
    {
        Context->ContactCount = Existing;
        CancelGesture(Context, Time);
        return;
    }

    if (Lifted)
    {
        LiftContacts(Context, Time, Up, Lifted);
    }
    else if (Existing && Present)
    {
        Context->ContactCount = Existing;
        MoveContacts(Context, Time, Added != 0);
        Context->ContactCount = Existing + Added;
    }

    if (Added)
    {
        if (!Existing)
        {
            IcInterruptGlide(Context);
            BeginTracking(Context, Time, Secondary);
        }
        if (Context->ContactCount > 1 && Context->Phase == IcPhaseTracking)
            JoinContacts(Context, Time, Context->ContactCount - Added);
        else if (Context->ContactCount > 1)
            Context->SeveralContacts = TRUE;
        if (Context->Phase == IcPhaseManipulation)
            Context->Position = RailedPosition(Context, Centroid(Context, FALSE));
    }

    Settle(Context);
    Context->FrameTime = Time;
}

void IcSetHoldRadius(PIC_CONTEXT Context, double Radius)
{
    Context->TouchRadius = max(Radius, 0);
    Context->PenRadius = Radius >= PEN_MINIMUM_RADIUS ? Radius : PEN_SLOP;
}

void IcSetHoldDelay(PIC_CONTEXT Context, double Delay)
{
    Context->TouchDelay = max(Delay, 0);
    Context->PenDelay = Delay >= PEN_MINIMUM_DELAY ? Delay : PEN_HOLD_TIME;
}

void IcReset(PIC_CONTEXT Context)
{
    const ULONG Signature = Context->Signature;
    const LONGLONG Frequency = Context->Frequency;
    UINT32 Tap[2], Translation[2], Hold[2];
    const double Limits[4] = { Context->TouchRadius, Context->PenRadius, Context->TouchDelay, Context->PenDelay };

    CopyMemory(Tap, Context->TapContacts, sizeof(Tap));
    CopyMemory(Translation, Context->TranslationContacts, sizeof(Translation));
    CopyMemory(Hold, Context->HoldContacts, sizeof(Hold));
    ZeroMemory(Context, sizeof(*Context));
    Context->Signature = Signature;
    Context->Frequency = Frequency;
    IcInitialize(Context);
    CopyMemory(Context->TapContacts, Tap, sizeof(Tap));
    CopyMemory(Context->TranslationContacts, Translation, sizeof(Translation));
    CopyMemory(Context->HoldContacts, Hold, sizeof(Hold));
    Context->TouchRadius = Limits[0];
    Context->PenRadius = Limits[1];
    Context->TouchDelay = Limits[2];
    Context->PenDelay = Limits[3];
}

void IcStop(PIC_CONTEXT Context, ULONGLONG Time)
{
    if (Context->Glide == IcGlideWheel)
        IcUpdateWheelSpeed(Context, Time);
    IcInterruptGlide(Context);
    if (Context->ContactCount)
        CancelGesture(Context, Context->FrameTime);
}

INTERACTION_STATE IcState(const IC_CONTEXT *Context, const POINTER_INFO *Pointer)
{
    ULONGLONG Time;

    if (Context->ContactCount || Context->Glide != IcGlideNone)
        return INTERACTION_STATE_IN_INTERACTION;
    if (!Context->Tap.Armed)
        return INTERACTION_STATE_IDLE;

    if (Pointer)
    {
        Time = IcMilliseconds(Context, (LONGLONG)Pointer->PerformanceCount);
        if (Context->Tap.Type == PT_MOUSE ? Time > Context->Tap.DownTime + GetDoubleClickTime()
                                          : Time > Context->Tap.UpTime + DOUBLE_TAP_TIME)
        {
            return INTERACTION_STATE_IDLE;
        }
    }
    return INTERACTION_STATE_POSSIBLE_DOUBLE_TAP;
}
