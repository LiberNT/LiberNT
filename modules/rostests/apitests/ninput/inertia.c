/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Motion that continues after the contacts lift
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define TRANSLATION_DECELERATION 0.07
#define ROTATION_DECELERATION    1.5e-5
#define EXPANSION_DECELERATION   0.07

typedef struct _RECORD
{
    UINT32 Count;
    UINT32 Callbacks;
    INTERACTION_CONTEXT_OUTPUT Last;
} RECORD;

static void CALLBACK KeepLast(void *Data, const INTERACTION_CONTEXT_OUTPUT *Result)
{
    RECORD *Record = Data;

    Record->Callbacks++;
    Record->Last = *Result;
}

#define ok_near(Value, Expected, Tolerance) \
    ok(fabs((double)(Value) - (Expected)) <= (Tolerance), "%s: " #Value " is %.9g, expected %.9g\n", Name, \
       (double)(Value), (double)(Expected))

/* Moves two mouse or one-finger points at a constant speed and lifts them */
static void Throw(HINTERACTIONCONTEXT Context, POINTER_INPUT_TYPE Type, double X, double Y, double Spread, double Turn)
{
    POINTER_INFO Pointers[2];
    const UINT32 Count = Spread || Turn ? 2 : 1;
    UINT32 Step, i;

    for (Step = 0; Step <= 13; Step++)
    {
        const double Time = min(Step, 12) * 10.0;

        for (i = 0; i < Count; i++)
        {
            const double Radius = Count == 1 ? 0 : (i ? 1 : -1) * (3000 + Spread * Time);
            const double Angle = Turn * Time;

            FillPointer(&Pointers[i], 2 + i, Type, Step == 0 ? 'd' : Step == 13 ? 'u' : 'm',
                        (LONG)floor(40000 + X * Time + Radius * cos(Angle) + 0.5),
                        (LONG)floor(40000 + Y * Time + Radius * sin(Angle) + 0.5), Step * 10000);
        }
        ok_hex(icProcessPointerFrames(Context, 1, Count, Pointers), S_OK);
    }
}

static void CheckMotion(const char *Name, POINTER_INPUT_TYPE Type, double X, double Y, double Spread, double Turn)
{
    static const UINT32 Waits[] = { 100000, 110000, 150000, 151000, 300000, 10000000 };
    MANIPULATION_TRANSFORM Cumulative, End;
    const INTERACTION_ARGUMENTS_MANIPULATION *Result;
    double Speed, Start = 0, Elapsed, First = 0, Velocity[4], Longest;
    UINT32 Times[3] = { 0 }, i;
    INTERACTION_STATE State;
    RECORD Record = { 0 };
    HINTERACTIONCONTEXT Context = NewContext(0xff, KeepLast, &Record);
    UINT64 Clock;
    BOOL Ended = FALSE;

    if (!Context)
        return;

    Throw(Context, Type, X, Y, Spread, Turn);
    Clock = ClockMicroseconds();
    Result = &Record.Last.arguments.manipulation;
    ok(Record.Last.interactionId == INTERACTION_ID_MANIPULATION &&
       Record.Last.interactionFlags == INTERACTION_FLAG_INERTIA, "%s: the lift reported id %d flags 0x%x\n", Name,
       Record.Last.interactionId, Record.Last.interactionFlags);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, INTERACTION_STATE_IN_INTERACTION);

    Cumulative = Result->cumulative;
    Velocity[0] = Result->velocity.velocityX;
    Velocity[1] = Result->velocity.velocityY;
    Velocity[2] = Result->velocity.velocityExpansion;
    Velocity[3] = Result->velocity.velocityAngular;
    ok_near(Velocity[0], X, 0.06);
    ok_near(Velocity[1], Y, 0.06);
    ok_near(Velocity[2], Spread, 0.06);
    ok_near(Velocity[3], Turn, 3e-5);
    Speed = hypot(Velocity[0], Velocity[1]);
    Longest = max(Speed / TRANSLATION_DECELERATION,
                  max(fabs(Velocity[2]) / EXPANSION_DECELERATION, fabs(Velocity[3]) / ROTATION_DECELERATION));

    ok_hex(icGetInertiaEnd(Context, &End, &Times[0], &Times[1], &Times[2]), S_OK);
    ok_near(Times[0], ceil(Speed / TRANSLATION_DECELERATION - 1e-3), 0);
    ok_near(Times[1], ceil(fabs(Velocity[3]) / ROTATION_DECELERATION - 1e-3), 1);
    ok_near(Times[2], ceil(fabs(Velocity[2]) / EXPANSION_DECELERATION - 1e-3), 1);
    if (Speed > 0)
    {
        ok_near(End.translationX, Velocity[0] * Speed / (2 * TRANSLATION_DECELERATION), 0.5);
        ok_near(End.translationY, Velocity[1] * Speed / (2 * TRANSLATION_DECELERATION), 0.5);
    }
    ok_near(End.expansion, Velocity[2] * fabs(Velocity[2]) / (2 * EXPANSION_DECELERATION), 0.5);
    ok_near(End.rotation, Velocity[3] * fabs(Velocity[3]) / (2 * ROTATION_DECELERATION), 1e-3);

    /* The start is the moment of the lift: only the differences between two requested times are known here */
    for (i = 0; i < _countof(Waits); i++)
    {
        const UINT32 Before = Record.Callbacks;

        ok_hex(icProcessInertiaWithTime(Context, Clock + Waits[i]), S_OK);
        if (Ended)
        {
            ok(Record.Callbacks == Before, "%s: output after the end\n", Name);
            continue;
        }
        ok(Record.Callbacks == Before + 1, "%s: %u outputs\n", Name, Record.Callbacks - Before);

        if (Record.Last.interactionFlags == (INTERACTION_FLAG_INERTIA | INTERACTION_FLAG_END))
        {
            Ended = TRUE;
            ok(Waits[i] / 1000.0 + 1 >= floor(Longest), "%s: ended after %u us\n", Name, Waits[i]);
            ok_near(Result->cumulative.translationX, Cumulative.translationX + End.translationX, 1);
            ok_near(Result->cumulative.translationY, Cumulative.translationY + End.translationY, 1);
            ok_near(Result->cumulative.expansion, Cumulative.expansion + End.expansion, 1);
            ok_near(Result->cumulative.rotation, Cumulative.rotation + End.rotation, 2e-3);
            ok_near(Result->delta.translationX, 0, 0);
            ok_near(Result->delta.scale, 1, 0);
            ok_near(Result->velocity.velocityX, 0, 0);
            ok_near(Result->velocity.velocityAngular, 0, 0);
            continue;
        }

        ok(Record.Last.interactionFlags == INTERACTION_FLAG_INERTIA, "%s: flags 0x%x\n", Name, Record.Last.interactionFlags);
        if (Speed > 0 && Result->velocity.velocityX != 0)
        {
            Elapsed = (Speed - hypot(Result->velocity.velocityX, Result->velocity.velocityY)) / TRANSLATION_DECELERATION;
            ok(fabs(Elapsed - floor(Elapsed + 0.5)) < 2e-2, "%s: the speed belongs to %.6f ms\n", Name, Elapsed);
            if (!Start)
            {
                Start = Elapsed;
                First = Waits[i] / 1000.0;
                ok(Elapsed >= First - 1 && Elapsed <= First + 5000, "%s: %.3f ms after %.3f ms\n", Name, Elapsed, First);
            }
            ok_near(Elapsed - Start, Waits[i] / 1000.0 - First, 2e-2);
            ok_near(hypot(Result->cumulative.translationX - Cumulative.translationX,
                          Result->cumulative.translationY - Cumulative.translationY),
                    Speed * Elapsed - TRANSLATION_DECELERATION * Elapsed * Elapsed / 2, 1);
        }
    }
    ok(Ended, "%s: the motion did not end\n", Name);
    ok_hex(icGetState(Context, NULL, &State), S_OK);
    ok_int(State, Spread || Turn ? INTERACTION_STATE_POSSIBLE_DOUBLE_TAP : INTERACTION_STATE_IDLE);
    ok_hex(icGetInertiaEnd(Context, &End, &Times[0], &Times[1], &Times[2]), E_ILLEGAL_METHOD_CALL);
    ok_hex(icDestroy(Context), S_OK);
}

static void CheckParameters(void)
{
    static const struct
    {
        const char *Name;
        INERTIA_PARAMETER Parameter;
        float Value;
        float X;
        UINT32 Time;
    } Tests[] =
    {
        { "slow deceleration", INERTIA_PARAMETER_TRANSLATION_DECELERATION, 0.01f, 45000.0f, 3000 },
        { "fast deceleration", INERTIA_PARAMETER_TRANSLATION_DECELERATION, 0.5f, 900.0f, 60 },
        { "short way", INERTIA_PARAMETER_TRANSLATION_DISPLACEMENT, 500.0f, 500.0f, 34 },
        { "long way", INERTIA_PARAMETER_TRANSLATION_DISPLACEMENT, 60000.0f, 60000.0f, 4000 }
    };
    MANIPULATION_TRANSFORM End;
    UINT32 Times[3], i;

    for (i = 0; i < _countof(Tests); i++)
    {
        const char *Name = Tests[i].Name;
        RECORD Record = { 0 };
        HINTERACTIONCONTEXT Context = NewContext(0xff, KeepLast, &Record);

        if (!Context)
            return;
        ok_hex(icSetInertiaParameter(Context, Tests[i].Parameter, Tests[i].Value), S_OK);
        Throw(Context, PT_MOUSE, 30, 0, 0, 0);
        ok_hex(icGetInertiaEnd(Context, &End, &Times[0], &Times[1], &Times[2]), S_OK);
        ok_near(End.translationX, Tests[i].X, Tests[i].X * 1e-4);
        ok_near(Times[0], Tests[i].Time, 1);
        ok_hex(icDestroy(Context), S_OK);
    }
}

START_TEST(inertia)
{
    if (!LoadInteractionContext())
    {
        skip("The interaction context is not available\n");
        return;
    }

    CheckMotion("mouse right", PT_MOUSE, 30, 0, 0, 0);
    CheckMotion("mouse left", PT_MOUSE, -30, 0, 0, 0);
    CheckMotion("mouse diagonal", PT_MOUSE, 30, -40, 0, 0);
    CheckMotion("mouse slow", PT_MOUSE, 2, 0, 0, 0);
    CheckMotion("pen down", PT_PEN, 0, 25, 0, 0);
    if (TouchIsUnpredicted())
    {
        CheckMotion("touch right", PT_TOUCH, 30, 0, 0, 0);
        CheckMotion("pinch", PT_TOUCH, 0, 0, 10, 0);
        CheckMotion("shrink", PT_TOUCH, 0, 0, -10, 0);
        CheckMotion("turn", PT_TOUCH, 0, 0, 0, 0.005);
        CheckMotion("turn back while moving", PT_TOUCH, 10, 5, 0, -0.005);
    }
    CheckParameters();
}
