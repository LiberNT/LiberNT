/*
 * PROJECT:     LiberNT Interaction Context
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Inertia and mouse wheel motion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ninput_private.h"

#define WHEEL_DURATION 250.0

/* Contacts cannot glide closer to their center than this */
#define SMALLEST_RADIUS 1.0

static double Travelled(double Velocity, double Deceleration, double Elapsed)
{
    const double Speed = fabs(Velocity);

    if (Speed == 0)
        return 0;
    Elapsed = min(Elapsed, Speed / Deceleration);
    return (Velocity < 0 ? -1 : 1) * (Speed * Elapsed - Deceleration * Elapsed * Elapsed / 2);
}

static double Remaining(double Velocity, double Deceleration, double Elapsed)
{
    const double Speed = max(0.0, fabs(Velocity) - Deceleration * Elapsed);

    return Velocity < 0 ? -Speed : Speed;
}

static double Duration(double Velocity, double Deceleration)
{
    return Velocity == 0 ? 0 : fabs(Velocity) / Deceleration;
}

static double ExpansionDuration(const IC_INERTIA *Throw)
{
    const double Speed = -Throw->Initial.Expansion;
    const double Room = Throw->Radius - SMALLEST_RADIUS;

    if (Speed <= 0 || Speed * Speed <= 2 * Throw->ExpansionDeceleration * Room)
        return Duration(Throw->Initial.Expansion, Throw->ExpansionDeceleration);
    if (Room <= 0)
        return 0;
    return (Speed - sqrt(Speed * Speed - 2 * Throw->ExpansionDeceleration * Room)) / Throw->ExpansionDeceleration;
}

static double ChooseDeceleration(const IC_CONTEXT *Context, INERTIA_PARAMETER Rate, INERTIA_PARAMETER Length, double Velocity)
{
    if (Context->Inertia[Length] > 0)
        return Velocity * Velocity / (2 * Context->Inertia[Length]);
    return Context->Inertia[Rate];
}

BOOL IcStartInertia(PIC_CONTEXT Context, IC_POINT Position, const IC_VELOCITY *Velocity)
{
    const UINT32 Flags = Context->Configuration[INTERACTION_ID_MANIPULATION];
    IC_INERTIA *Throw = &Context->Throw;
    LARGE_INTEGER Now;
    IC_DELTA None;

    ZeroMemory(Throw, sizeof(*Throw));
    if (Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_INERTIA)
        Throw->Initial.Translation = Velocity->Translation;
    if (Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_SCALING_INERTIA)
        Throw->Initial.Expansion = Velocity->Expansion;
    if (Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_ROTATION_INERTIA)
        Throw->Initial.Rotation = Velocity->Rotation;

    Throw->Speed = hypot(Throw->Initial.Translation.X, Throw->Initial.Translation.Y);
    if (Throw->Speed == 0 && Throw->Initial.Expansion == 0 && Throw->Initial.Rotation == 0)
        return FALSE;

    Throw->TranslationDeceleration = ChooseDeceleration(Context, INERTIA_PARAMETER_TRANSLATION_DECELERATION,
                                                        INERTIA_PARAMETER_TRANSLATION_DISPLACEMENT, Throw->Speed);
    Throw->RotationDeceleration = ChooseDeceleration(Context, INERTIA_PARAMETER_ROTATION_DECELERATION,
                                                     INERTIA_PARAMETER_ROTATION_ANGLE, Throw->Initial.Rotation);
    Throw->ExpansionDeceleration = ChooseDeceleration(Context, INERTIA_PARAMETER_EXPANSION_DECELERATION,
                                                      INERTIA_PARAMETER_EXPANSION_EXPANSION, Throw->Initial.Expansion);
    Throw->Radius = Context->Radius;

    QueryPerformanceCounter(&Now);
    Context->Glide = IcGlideInertia;
    Context->GlideStart = Context->GlideTime = IcMilliseconds(Context, Now.QuadPart);
    Context->GlideOrigin = Context->Position = Position;
    Context->GlideBase = Context->Cumulative;
    Context->LastVelocity = Throw->Initial;

    IcIdentity(&None);
    IcEmitManipulation(Context, INTERACTION_FLAG_INERTIA, Position, &None, &Throw->Initial);
    return TRUE;
}

static void InertiaOffset(const IC_CONTEXT *Context, double Elapsed, IC_DELTA *Offset)
{
    const IC_INERTIA *Throw = &Context->Throw;
    double Length;

    IcIdentity(Offset);
    if (Throw->Speed > 0)
    {
        Length = Travelled(Throw->Speed, Throw->TranslationDeceleration, Elapsed);
        Offset->Translation.X = Throw->Initial.Translation.X / Throw->Speed * Length;
        Offset->Translation.Y = Throw->Initial.Translation.Y / Throw->Speed * Length;
    }
    Offset->Rotation = Travelled(Throw->Initial.Rotation, Throw->RotationDeceleration, Elapsed);
    Offset->Expansion = Travelled(Throw->Initial.Expansion, Throw->ExpansionDeceleration,
                                  min(Elapsed, ExpansionDuration(Throw)));
    if (Throw->Radius > 0)
        Offset->Scale = 1 + Offset->Expansion / Throw->Radius;
}

static double InertiaDuration(const IC_INERTIA *Throw)
{
    double Longest = Duration(Throw->Speed, Throw->TranslationDeceleration);

    Longest = max(Longest, Duration(Throw->Initial.Rotation, Throw->RotationDeceleration));
    return max(Longest, ExpansionDuration(Throw));
}

static void DeltaBetween(const IC_DELTA *From, const IC_DELTA *To, IC_DELTA *Delta)
{
    Delta->Translation.X = To->Translation.X - From->Translation.X;
    Delta->Translation.Y = To->Translation.Y - From->Translation.Y;
    Delta->Scale = From->Scale != 0 ? To->Scale / From->Scale : 1.0;
    Delta->Expansion = To->Expansion - From->Expansion;
    Delta->Rotation = To->Rotation - From->Rotation;
}

static void ApplyOffset(PIC_CONTEXT Context, const IC_DELTA *Offset, IC_DELTA *Delta)
{
    const IC_DELTA Before = Context->Cumulative;

    Context->Cumulative.Translation.X = Context->GlideBase.Translation.X + Offset->Translation.X;
    Context->Cumulative.Translation.Y = Context->GlideBase.Translation.Y + Offset->Translation.Y;
    Context->Cumulative.Scale = Context->GlideBase.Scale * Offset->Scale;
    Context->Cumulative.Expansion = Context->GlideBase.Expansion + Offset->Expansion;
    Context->Cumulative.Rotation = Context->GlideBase.Rotation + Offset->Rotation;
    Context->Position.X = Context->GlideOrigin.X + Offset->Translation.X;
    Context->Position.Y = Context->GlideOrigin.Y + Offset->Translation.Y;
    DeltaBetween(&Before, &Context->Cumulative, Delta);
}

static void ProcessInertia(PIC_CONTEXT Context, double Elapsed)
{
    const IC_INERTIA *Throw = &Context->Throw;
    IC_VELOCITY *Velocity = &Context->LastVelocity;
    IC_DELTA Offset, Delta;
    double Speed;

    InertiaOffset(Context, Elapsed, &Offset);
    ApplyOffset(Context, &Offset, &Delta);

    if (Elapsed >= InertiaDuration(Throw))
    {
        ZeroMemory(Velocity, sizeof(*Velocity));
        IcEndGlide(Context);
        return;
    }

    Speed = Remaining(Throw->Speed, Throw->TranslationDeceleration, Elapsed);
    Velocity->Translation.X = Throw->Speed > 0 ? Throw->Initial.Translation.X / Throw->Speed * Speed : 0;
    Velocity->Translation.Y = Throw->Speed > 0 ? Throw->Initial.Translation.Y / Throw->Speed * Speed : 0;
    Velocity->Rotation = Remaining(Throw->Initial.Rotation, Throw->RotationDeceleration, Elapsed);
    Velocity->Expansion = Elapsed < ExpansionDuration(Throw) ?
                          Remaining(Throw->Initial.Expansion, Throw->ExpansionDeceleration, Elapsed) : 0;
    IcEmitManipulation(Context, INTERACTION_FLAG_INERTIA, Context->Position, &Delta, Velocity);
}

/* The wheel follows a cubic curve that keeps its current speed and comes to rest after WHEEL_DURATION */
static void WheelCurve(const IC_WHEEL *Roll, double Elapsed, double *Value, double *Velocity)
{
    const double X1 = 0.25, X2 = 0.5, Y2 = Roll->Target;
    const double Y1 = Roll->StartVelocity * WHEEL_DURATION * X1;
    const double Progress = Elapsed / WHEEL_DURATION;
    double Low = 0, High = 1, U = 0, V, DX, DY;
    int i;

    if (Progress >= 1)
    {
        *Value = Roll->Target;
        *Velocity = 0;
        return;
    }

    for (i = 0; i < 60; i++)
    {
        U = (Low + High) / 2;
        V = 1 - U;
        if (3 * V * V * U * X1 + 3 * V * U * U * X2 + U * U * U < Progress)
            Low = U;
        else
            High = U;
    }
    V = 1 - U;
    *Value = 3 * V * V * U * Y1 + 3 * V * U * U * Y2 + U * U * U * Roll->Target;
    DX = 3 * V * V * X1 + 6 * V * U * (X2 - X1) + 3 * U * U * (1 - X2);
    DY = 3 * V * V * Y1 + 6 * V * U * (Y2 - Y1) + 3 * U * U * (Roll->Target - Y2);
    *Velocity = DY / DX / WHEEL_DURATION;
}

static void WheelOffset(const IC_WHEEL *Roll, double Value, IC_DELTA *Offset)
{
    IcIdentity(Offset);
    switch (Roll->Kind)
    {
        case IcWheelTranslateX:
            Offset->Translation.X = Value;
            break;
        case IcWheelTranslateY:
            Offset->Translation.Y = Value;
            break;
        case IcWheelScale:
            Offset->Expansion = Value;
            if (Roll->Target != 0)
                Offset->Scale = 1 + (Roll->Scale - 1) * Value / Roll->Target;
            break;
        case IcWheelRotate:
            Offset->Rotation = Value;
            break;
    }
}

static void WheelVelocity(const IC_WHEEL *Roll, double Speed, IC_VELOCITY *Velocity)
{
    ZeroMemory(Velocity, sizeof(*Velocity));
    switch (Roll->Kind)
    {
        case IcWheelTranslateX:
            Velocity->Translation.X = Speed;
            break;
        case IcWheelTranslateY:
            Velocity->Translation.Y = Speed;
            break;
        case IcWheelScale:
            Velocity->Expansion = Speed;
            break;
        case IcWheelRotate:
            Velocity->Rotation = Speed;
            break;
    }
}

static void ProcessWheel(PIC_CONTEXT Context, double Elapsed)
{
    IC_WHEEL *Roll = &Context->Roll;
    IC_DELTA Offset, Delta;

    WheelCurve(Roll, Elapsed, &Roll->Value, &Roll->Velocity);
    WheelOffset(Roll, Roll->Value, &Offset);
    ApplyOffset(Context, &Offset, &Delta);
    WheelVelocity(Roll, Roll->Velocity, &Context->LastVelocity);
    IcEmitManipulation(Context, INTERACTION_FLAG_INERTIA, Context->Position, &Delta, &Context->LastVelocity);
    ZeroMemory(&Context->LastVelocity, sizeof(Context->LastVelocity));
    if (Elapsed >= WHEEL_DURATION)
        IcEndGlide(Context);
}

HRESULT IcProcessGlide(PIC_CONTEXT Context, ULONGLONG Time)
{
    if (Context->Glide == IcGlideNone)
        return S_OK;
    if (Time < Context->GlideTime)
        return INPUT_E_OUT_OF_ORDER;

    Context->GlideTime = Time;
    if (Context->Glide == IcGlideInertia)
        ProcessInertia(Context, (double)(Time - Context->GlideStart));
    else
        ProcessWheel(Context, (double)(Time - Context->GlideStart));
    return S_OK;
}

void IcEndGlide(PIC_CONTEXT Context)
{
    IC_DELTA None;

    if (Context->Glide == IcGlideNone)
        return;

    IcIdentity(&None);
    if (Context->Glide == IcGlideWheel)
        ZeroMemory(&Context->LastVelocity, sizeof(Context->LastVelocity));
    IcEmitManipulation(Context, INTERACTION_FLAG_INERTIA | INTERACTION_FLAG_END, Context->Position,
                       &None, &Context->LastVelocity);
    Context->Glide = IcGlideNone;
}

void IcUpdateWheelSpeed(PIC_CONTEXT Context, ULONGLONG Time)
{
    double Value;

    if (Time > Context->GlideTime)
        WheelCurve(&Context->Roll, (double)(Time - Context->GlideStart), &Value, &Context->Roll.Velocity);
}

void IcInterruptGlide(PIC_CONTEXT Context)
{
    IC_DELTA None;
    IC_VELOCITY Velocity;

    if (Context->Glide == IcGlideWheel)
    {
        IcIdentity(&None);
        WheelVelocity(&Context->Roll, Context->Roll.Velocity, &Velocity);
        IcEmitManipulation(Context, INTERACTION_FLAG_INERTIA, Context->Position, &None, &Velocity);
    }
    IcEndGlide(Context);
}

BOOL IcGlideEnd(const IC_CONTEXT *Context, IC_DELTA *Rest, UINT32 Times[3])
{
    const double Elapsed = (double)(Context->GlideTime - Context->GlideStart);
    const IC_INERTIA *Throw = &Context->Throw;
    IC_DELTA Now, End;
    UINT32 Left;

    ZeroMemory(Times, 3 * sizeof(*Times));
    if (Context->Glide == IcGlideNone)
        return FALSE;

    if (Context->Glide == IcGlideInertia)
    {
        InertiaOffset(Context, Elapsed, &Now);
        InertiaOffset(Context, InertiaDuration(Throw), &End);
        Times[0] = (UINT32)ceil(max(0.0, Duration(Throw->Speed, Throw->TranslationDeceleration) - Elapsed));
        Times[1] = (UINT32)ceil(max(0.0, Duration(Throw->Initial.Rotation, Throw->RotationDeceleration) - Elapsed));
        Times[2] = (UINT32)ceil(max(0.0, ExpansionDuration(Throw) - Elapsed));
    }
    else
    {
        WheelOffset(&Context->Roll, Context->Roll.Value, &Now);
        WheelOffset(&Context->Roll, Context->Roll.Target, &End);
        Left = (UINT32)max(0.0, WHEEL_DURATION - Elapsed);
        Times[Context->Roll.Kind == IcWheelRotate ? 1 : Context->Roll.Kind == IcWheelScale ? 2 : 0] = Left;
    }
    DeltaBetween(&Now, &End, Rest);
    return TRUE;
}

static double ScrollDistance(const IC_CONTEXT *Context, BOOL Horizontal)
{
    UINT Lines = 3;

    SystemParametersInfoW(Horizontal ? SPI_GETWHEELSCROLLCHARS : SPI_GETWHEELSCROLLLINES, 0, &Lines, 0);
    if (Lines == WHEEL_PAGESCROLL)
    {
        return Context->Wheel[Horizontal ? MOUSE_WHEEL_PARAMETER_PAGE_TRANSLATION_X
                                         : MOUSE_WHEEL_PARAMETER_PAGE_TRANSLATION_Y];
    }
    return Lines * Context->Wheel[Horizontal ? MOUSE_WHEEL_PARAMETER_CHAR_TRANSLATION_X
                                             : MOUSE_WHEEL_PARAMETER_CHAR_TRANSLATION_Y];
}

void IcWheelInput(PIC_CONTEXT Context, const POINTER_INFO *Pointer)
{
    const UINT32 Flags = Context->Configuration[INTERACTION_ID_MANIPULATION];
    const ULONGLONG Time = IcMilliseconds(Context, (LONGLONG)Pointer->PerformanceCount);
    const double Notches = (double)Pointer->InputData / WHEEL_DELTA;
    const BOOL Horizontal = (Pointer->pointerFlags & POINTER_FLAG_HWHEEL) != 0;
    const IC_POINT Position = { Pointer->ptHimetricLocationRaw.x, Pointer->ptHimetricLocationRaw.y };
    IC_WHEEL Roll = { IcWheelTranslateY };
    UINT32 InertiaFlag = INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_INERTIA;
    IC_DELTA None, Offset;
    IC_VELOCITY Velocity;

    if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION) || Notches == 0)
        return;

    if (!Horizontal && (Pointer->dwKeyStates & POINTER_MOD_CTRL) && (Pointer->dwKeyStates & POINTER_MOD_SHIFT))
    {
        if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_ROTATION))
            return;
        Roll.Kind = IcWheelRotate;
        Roll.Target = Notches * Context->Wheel[MOUSE_WHEEL_PARAMETER_DELTA_ROTATION];
        InertiaFlag = INTERACTION_CONFIGURATION_FLAG_MANIPULATION_ROTATION_INERTIA;
    }
    else if (!Horizontal && (Pointer->dwKeyStates & POINTER_MOD_CTRL))
    {
        if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_SCALING))
            return;
        Roll.Kind = IcWheelScale;
        Roll.Target = Notches * 16 * IcHimetricPerPixel();
        InertiaFlag = INTERACTION_CONFIGURATION_FLAG_MANIPULATION_SCALING_INERTIA;
    }
    else
    {
        if (!(Flags & (INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_X |
                       INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_Y)))
        {
            return;
        }
        Roll.Target = Notches * ScrollDistance(Context, Horizontal);
        if (Horizontal)
            Roll.Target = -Roll.Target;
        if (!(Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_Y) ||
            (Horizontal && (Flags & INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_X)))
        {
            Roll.Kind = IcWheelTranslateX;
        }
    }
    Roll.Scale = pow(Context->Wheel[MOUSE_WHEEL_PARAMETER_DELTA_SCALE], Notches);
    Roll.StartVelocity = 2 * Roll.Target / WHEEL_DURATION;

    if (Context->Glide == IcGlideInertia)
    {
        IcEndGlide(Context);
    }
    else if (Context->Glide == IcGlideWheel)
    {
        IcProcessGlide(Context, max(Time, Context->GlideTime));
        if (Context->Glide == IcGlideWheel)
        {
            const IC_WHEEL *Old = &Context->Roll;

            if (Old->Kind == Roll.Kind)
            {
                const double Left = Old->Target != 0 ? 1 - Old->Value / Old->Target : 0;

                Roll.Target += Old->Target - Old->Value;
                Roll.Scale *= pow(Old->Scale, Left);
                Roll.StartVelocity = Old->Velocity * Roll.Target > 0 ? Old->Velocity
                                                                     : 2 * Roll.Target / WHEEL_DURATION;
            }
            IcEndGlide(Context);
        }
    }
    if (Roll.Target == 0)
        return;

    Roll.Velocity = Roll.StartVelocity;
    Context->Roll = Roll;
    Context->Rails = MANIPULATION_RAILS_STATE_FREE;
    Context->GlideStart = Context->GlideTime = Time;
    Context->GlideOrigin = Context->Position = Position;
    IcIdentity(&Context->Cumulative);
    IcIdentity(&Context->GlideBase);
    IcIdentity(&None);
    WheelVelocity(&Roll, Roll.StartVelocity, &Velocity);
    Context->Tap.Armed = FALSE;

    if (!(Flags & InertiaFlag))
    {
        IcEmitManipulation(Context, INTERACTION_FLAG_BEGIN, Position, &None, &Velocity);
        WheelOffset(&Roll, Roll.Target, &Offset);
        ApplyOffset(Context, &Offset, &None);
        ZeroMemory(&Velocity, sizeof(Velocity));
        IcEmitManipulation(Context, INTERACTION_FLAG_NONE, Context->Position, &None, &Velocity);
        IcIdentity(&None);
        IcEmitManipulation(Context, INTERACTION_FLAG_END, Context->Position, &None, &Velocity);
        return;
    }

    Context->Glide = IcGlideWheel;
    IcEmitManipulation(Context, INTERACTION_FLAG_BEGIN | INTERACTION_FLAG_INERTIA, Position, &None, &Velocity);
}
