/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Random pointer sequences with the rules every interaction keeps
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define SEQUENCES 3000
#define MAX_IDS   4

typedef struct _MONITOR
{
    UINT32 Sequence;
    BOOL Open[INTERACTION_ID_CROSS_SLIDE + 1];
    BOOL Inertia;
    POINTER_INPUT_TYPE Type;
    MANIPULATION_TRANSFORM Sum;
    UINT32 Outputs;
    UINT32 Bad;
} MONITOR;

static UINT32 Seed;

static UINT32 Random(UINT32 Range)
{
    Seed = Seed * 1103515245u + 12345u;
    return (Seed >> 16) % Range;
}

#define RULE(Condition, ...) \
    do \
    { \
        if (!(Condition)) \
        { \
            Monitor->Bad++; \
            ok(FALSE, __VA_ARGS__); \
        } \
    } while (0)

static BOOL Near(double Left, double Right)
{
    return fabs(Left - Right) <= max(0.02, 2e-4 * max(fabs(Left), fabs(Right)));
}

static void CheckManipulation(MONITOR *Monitor, const INTERACTION_CONTEXT_OUTPUT *Result)
{
    const INTERACTION_ARGUMENTS_MANIPULATION *Arguments = &Result->arguments.manipulation;
    const UINT32 Flags = Result->interactionFlags;
    MANIPULATION_TRANSFORM *Sum = &Monitor->Sum;

    if (Flags & INTERACTION_FLAG_BEGIN)
    {
        ZeroMemory(Sum, sizeof(*Sum));
        Sum->scale = 1.0f;
    }
    if ((Flags & INTERACTION_FLAG_INERTIA) && (Flags & INTERACTION_FLAG_END))
        *Sum = Arguments->cumulative;

    Sum->translationX += Arguments->delta.translationX;
    Sum->translationY += Arguments->delta.translationY;
    Sum->expansion += Arguments->delta.expansion;
    Sum->rotation += Arguments->delta.rotation;
    Sum->scale *= Arguments->delta.scale;

    RULE(Near(Sum->translationX, Arguments->cumulative.translationX) &&
         Near(Sum->translationY, Arguments->cumulative.translationY),
         "%u: the deltas add up to %g %g, not to %g %g\n", Monitor->Sequence, Sum->translationX, Sum->translationY,
         Arguments->cumulative.translationX, Arguments->cumulative.translationY);
    RULE(Near(Sum->expansion, Arguments->cumulative.expansion) && Near(Sum->rotation, Arguments->cumulative.rotation) &&
         Near(Sum->scale, Arguments->cumulative.scale),
         "%u: expansion %g/%g rotation %g/%g scale %g/%g\n", Monitor->Sequence, Sum->expansion,
         Arguments->cumulative.expansion, Sum->rotation, Arguments->cumulative.rotation, Sum->scale,
         Arguments->cumulative.scale);
    RULE(_finite(Arguments->velocity.velocityX) && _finite(Arguments->velocity.velocityY) &&
         _finite(Arguments->velocity.velocityExpansion) && _finite(Arguments->velocity.velocityAngular),
         "%u: a velocity is not a number\n", Monitor->Sequence);
    RULE(Arguments->cumulative.scale > 0, "%u: scale %g\n", Monitor->Sequence, Arguments->cumulative.scale);
    RULE(Arguments->railsState == MANIPULATION_RAILS_STATE_FREE, "%u: rails %d\n", Monitor->Sequence, Arguments->railsState);
    *Sum = Arguments->cumulative;
}

static void CALLBACK CheckOutput(void *Data, const INTERACTION_CONTEXT_OUTPUT *Result)
{
    MONITOR *Monitor = Data;
    const UINT32 Id = Result->interactionId, Flags = Result->interactionFlags;
    BOOL *Open;

    Monitor->Outputs++;
    RULE(Id >= INTERACTION_ID_MANIPULATION && Id <= INTERACTION_ID_CROSS_SLIDE, "%u: id %u\n", Monitor->Sequence, Id);
    if (Id < INTERACTION_ID_MANIPULATION || Id > INTERACTION_ID_CROSS_SLIDE)
        return;
    Open = &Monitor->Open[Id];

    RULE(!(Flags & ~0xf), "%u: flags 0x%x\n", Monitor->Sequence, Flags);
    RULE(Result->inputType == Monitor->Type, "%u: type %lu\n", Monitor->Sequence, Result->inputType);
    RULE(_finite(Result->x) && _finite(Result->y), "%u: position %g %g\n", Monitor->Sequence, Result->x, Result->y);
    RULE(((Flags & INTERACTION_FLAG_BEGIN) == 0) == *Open, "%u: id %u flags 0x%x while %s\n", Monitor->Sequence, Id, Flags,
         *Open ? "open" : "closed");

    if (Id == INTERACTION_ID_MANIPULATION)
        CheckManipulation(Monitor, Result);
    if (Id == INTERACTION_ID_TAP)
    {
        RULE(Flags == (INTERACTION_FLAG_BEGIN | INTERACTION_FLAG_END), "%u: tap flags 0x%x\n", Monitor->Sequence, Flags);
        RULE(Result->arguments.tap.count == 1 || Result->arguments.tap.count == 2, "%u: tap %u\n", Monitor->Sequence,
             Result->arguments.tap.count);
    }
    *Open = !(Flags & INTERACTION_FLAG_END);
}

static void CheckClosed(MONITOR *Monitor, const char *When)
{
    UINT32 Id;

    for (Id = 1; Id <= INTERACTION_ID_CROSS_SLIDE; Id++)
        RULE(!Monitor->Open[Id], "%u: interaction %u is open %s\n", Monitor->Sequence, Id, When);
}

static void Configure(HINTERACTIONCONTEXT Context, UINT32 Manipulation, MONITOR *Monitor)
{
    INTERACTION_CONTEXT_CONFIGURATION Configuration[] =
    {
        { INTERACTION_ID_MANIPULATION, Manipulation },
        { INTERACTION_ID_TAP, INTERACTION_CONFIGURATION_FLAG_TAP | INTERACTION_CONFIGURATION_FLAG_TAP_DOUBLE },
        { INTERACTION_ID_SECONDARY_TAP, INTERACTION_CONFIGURATION_FLAG_SECONDARY_TAP },
        { INTERACTION_ID_HOLD, INTERACTION_CONFIGURATION_FLAG_HOLD }
    };

    ok_hex(icRegisterOutputCallback(Context, CheckOutput, Monitor), S_OK);
    ok_hex(icSetInteractionConfiguration(Context, _countof(Configuration), Configuration), S_OK);
    ok_hex(icSetProperty(Context, INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS, FALSE), S_OK);
    ok_hex(icSetProperty(Context, INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS, FALSE), S_OK);
}

static void RunSequence(HINTERACTIONCONTEXT Context, MONITOR *Monitor, UINT64 *Time, BOOL Reset)
{
    const UINT32 Steps = 1 + Random(14), Fingers = Monitor->Type == PT_TOUCH ? 1 + Random(MAX_IDS) : 1;
    LONG X[MAX_IDS], Y[MAX_IDS];
    POINTER_INFO Pointers[MAX_IDS];
    INTERACTION_STATE State;
    UINT32 Step, i;
    HRESULT Result;

    for (i = 0; i < Fingers; i++)
    {
        X[i] = 10000 + (LONG)Random(20000);
        Y[i] = 10000 + (LONG)Random(20000);
    }

    for (Step = 0; Step <= Steps; Step++)
    {
        /* Windows sometimes reports no end for a pen that is canceled right after it moved */
        const char Event = Step == 0 ? 'd' : Step < Steps ? 'm' : Random(12) || Monitor->Type == PT_PEN ? 'u' : 'c';
        const UINT32 Speed = Random(4) ? 400 : 4000;

        *Time += 1000 * (1 + Random(Random(10) ? 20 : 900));
        for (i = 0; i < Fingers; i++)
        {
            if (Step && Step < Steps)
            {
                X[i] += (LONG)Random(Speed) - (LONG)Speed / 2;
                Y[i] += (LONG)Random(Speed) - (LONG)Speed / 2;
            }
            FillPointer(&Pointers[i], 10 + i, Monitor->Type, Event, X[i], Y[i], *Time);
        }
        Result = icProcessPointerFrames(Context, 1, Fingers, Pointers);
        RULE(Result == S_OK, "%u: step %u returned 0x%08lx\n", Monitor->Sequence, Step, Result);

        Result = icGetState(Context, NULL, &State);
        RULE(Result == S_OK && (Step == Steps || State == INTERACTION_STATE_IN_INTERACTION), "%u: state %d at step %u\n",
             Monitor->Sequence, State, Step);
        RULE(!(Monitor->Open[INTERACTION_ID_MANIPULATION] && Monitor->Open[INTERACTION_ID_HOLD]),
             "%u: held and moved at once\n", Monitor->Sequence);

        if (Reset && Step == Steps / 2)
        {
            icReset(Context);
            ZeroMemory(Monitor->Open, sizeof(Monitor->Open));
            icGetState(Context, NULL, &State);
            RULE(State == INTERACTION_STATE_IDLE, "%u: state %d after the reset\n", Monitor->Sequence, State);
            return;
        }
    }
    RULE(!Monitor->Open[INTERACTION_ID_HOLD], "%u: still held\n", Monitor->Sequence);
}

static void Torture(POINTER_INPUT_TYPE Type, UINT32 Manipulation, UINT32 FirstSeed)
{
    MONITOR Memory = { 0 }, *Monitor = &Memory;
    HINTERACTIONCONTEXT Context = NewContext(Manipulation, CheckOutput, Monitor);
    UINT64 Time = 0;
    HRESULT Result;

    if (!Context)
        return;

    Seed = FirstSeed;
    Monitor->Type = Type;
    for (Monitor->Sequence = 0; Monitor->Sequence < SEQUENCES && Monitor->Bad < 20; Monitor->Sequence++)
    {
        const BOOL Reset = !Random(16);

        RunSequence(Context, Monitor, &Time, Reset);
        switch (Random(3))
        {
            case 0:
                Result = icProcessInertiaWithTime(Context, ClockMicroseconds() + 60000000);
                RULE(Result == S_OK, "%u: inertia returned 0x%08lx\n", Monitor->Sequence, Result);
                CheckClosed(Monitor, "after the inertia");
                break;
            case 1:
                Result = icStop(Context);
                RULE(Result == S_OK, "%u: stop returned 0x%08lx\n", Monitor->Sequence, Result);
                CheckClosed(Monitor, "after a stop");
                break;
            default:
                break;
        }
        if (Reset)
            Configure(Context, Manipulation, Monitor);
    }
    ok(!Monitor->Bad, "type %lu, flags 0x%x: %u rules broken\n", Type, Manipulation, Monitor->Bad);
    ok(Monitor->Outputs > SEQUENCES, "type %lu: only %u outputs\n", Type, Monitor->Outputs);
    trace("type %lu, flags 0x%x: %u sequences, %u outputs\n", Type, Manipulation, Monitor->Sequence, Monitor->Outputs);
    ok_hex(icDestroy(Context), S_OK);
}

START_TEST(torture)
{
    if (!LoadInteractionContext())
    {
        skip("The interaction context is not available\n");
        return;
    }

    Torture(PT_MOUSE, 0xff, 1);
    Torture(PT_PEN, 0xff, 2);
    Torture(PT_TOUCH, 0xff, 3);
    Torture(PT_TOUCH, 0xff & ~0x20, 4);
    Torture(PT_TOUCH, 0x19, 5);
}
