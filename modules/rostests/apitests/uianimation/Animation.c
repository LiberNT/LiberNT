/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the Windows Animation manager, transitions and timer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <uianimation.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static IUIAnimationManager *Manager;
static IUIAnimationTransitionLibrary *Library;
static char Log[4096];

static IUIAnimationStoryboard *Storyboards[4];
static IUIAnimationVariable *Variables[4];

static void LogAppend(const char *Format, ...)
{
    size_t Length = strlen(Log);
    va_list Args;

    va_start(Args, Format);
    _vsnprintf(Log + Length, sizeof(Log) - Length - 1, Format, Args);
    va_end(Args);
}

static char StoryboardName(IUIAnimationStoryboard *Storyboard)
{
    unsigned int i;

    if (!Storyboard)
        return '-';
    for (i = 0; i < ARRAYSIZE(Storyboards); i++)
    {
        if (Storyboards[i] == Storyboard)
            return (char)('A' + i);
    }
    return '?';
}

static int VariableIndex(IUIAnimationVariable *Variable)
{
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Variables); i++)
    {
        if (Variables[i] == Variable)
            return i;
    }
    return 9;
}

static BOOL Near(double Value, double Expected)
{
    return fabs(Value - Expected) <= 1e-3 * max(1.0, fabs(Expected));
}

#define ok_log(Expected) do { ok(!strcmp(Log, Expected), "log '%s', expected '%s'\n", Log, Expected); Log[0] = 0; } while (0)

/* Event handlers that write to the log */

static HRESULT WINAPI Handler_QueryInterface(void *This, REFIID Iid, void **Out)
{
    *Out = This;
    return S_OK;
}

static ULONG WINAPI Handler_AddRef(void *This)
{
    return 2;
}

static ULONG WINAPI Handler_Release(void *This)
{
    return 1;
}

static HRESULT WINAPI StoryboardHandler_OnStoryboardStatusChanged(IUIAnimationStoryboardEventHandler *This,
    IUIAnimationStoryboard *Storyboard, UI_ANIMATION_STORYBOARD_STATUS Status, UI_ANIMATION_STORYBOARD_STATUS Previous)
{
    LogAppend("%c %d>%d;", StoryboardName(Storyboard), Previous, Status);
    return S_OK;
}

static HRESULT WINAPI StoryboardHandler_OnStoryboardUpdated(IUIAnimationStoryboardEventHandler *This,
                                                            IUIAnimationStoryboard *Storyboard)
{
    LogAppend("%c upd;", StoryboardName(Storyboard));
    return S_OK;
}

static IUIAnimationStoryboardEventHandlerVtbl StoryboardHandlerVtbl =
{
    (void *)Handler_QueryInterface,
    (void *)Handler_AddRef,
    (void *)Handler_Release,
    StoryboardHandler_OnStoryboardStatusChanged,
    StoryboardHandler_OnStoryboardUpdated,
};
static IUIAnimationStoryboardEventHandler StoryboardHandler = { &StoryboardHandlerVtbl };

static HRESULT WINAPI VariableHandler_OnValueChanged(IUIAnimationVariableChangeHandler *This,
    IUIAnimationStoryboard *Storyboard, IUIAnimationVariable *Variable, DOUBLE Value, DOUBLE Previous)
{
    LogAppend("v%d %c %g>%g;", VariableIndex(Variable), StoryboardName(Storyboard), Previous, Value);
    return S_OK;
}

static IUIAnimationVariableChangeHandlerVtbl VariableHandlerVtbl =
{
    (void *)Handler_QueryInterface,
    (void *)Handler_AddRef,
    (void *)Handler_Release,
    VariableHandler_OnValueChanged,
};
static IUIAnimationVariableChangeHandler VariableHandler = { &VariableHandlerVtbl };

static HRESULT WINAPI IntegerHandler_OnIntegerValueChanged(IUIAnimationVariableIntegerChangeHandler *This,
    IUIAnimationStoryboard *Storyboard, IUIAnimationVariable *Variable, INT32 Value, INT32 Previous)
{
    LogAppend("i%d %c %d>%d;", VariableIndex(Variable), StoryboardName(Storyboard), Previous, Value);
    return S_OK;
}

static IUIAnimationVariableIntegerChangeHandlerVtbl IntegerHandlerVtbl =
{
    (void *)Handler_QueryInterface,
    (void *)Handler_AddRef,
    (void *)Handler_Release,
    IntegerHandler_OnIntegerValueChanged,
};
static IUIAnimationVariableIntegerChangeHandler IntegerHandler = { &IntegerHandlerVtbl };

static HRESULT WINAPI ManagerHandler_OnManagerStatusChanged(IUIAnimationManagerEventHandler *This,
    UI_ANIMATION_MANAGER_STATUS Status, UI_ANIMATION_MANAGER_STATUS Previous)
{
    LogAppend("M %d>%d;", Previous, Status);
    return S_OK;
}

static IUIAnimationManagerEventHandlerVtbl ManagerHandlerVtbl =
{
    (void *)Handler_QueryInterface,
    (void *)Handler_AddRef,
    (void *)Handler_Release,
    ManagerHandler_OnManagerStatusChanged,
};
static IUIAnimationManagerEventHandler ManagerHandler = { &ManagerHandlerVtbl };

typedef struct _COMPARISON
{
    IUIAnimationPriorityComparison IUIAnimationPriorityComparison_iface;
    const char *Name;
    HRESULT Result;
} COMPARISON;

static HRESULT WINAPI Comparison_HasPriority(IUIAnimationPriorityComparison *This, IUIAnimationStoryboard *Scheduled,
                                             IUIAnimationStoryboard *New, UI_ANIMATION_PRIORITY_EFFECT Effect)
{
    COMPARISON *Comparison = CONTAINING_RECORD(This, COMPARISON, IUIAnimationPriorityComparison_iface);

    LogAppend("%s(%c,%c,%d)=%lx;", Comparison->Name, StoryboardName(Scheduled), StoryboardName(New), Effect,
              Comparison->Result);
    return Comparison->Result;
}

static IUIAnimationPriorityComparisonVtbl ComparisonVtbl =
{
    (void *)Handler_QueryInterface,
    (void *)Handler_AddRef,
    (void *)Handler_Release,
    Comparison_HasPriority,
};
static COMPARISON Comparisons[4] =
{
    { { &ComparisonVtbl }, "cancel" },
    { { &ComparisonVtbl }, "trim" },
    { { &ComparisonVtbl }, "compress" },
    { { &ComparisonVtbl }, "conclude" },
};

/* Helpers */

static BOOL NewManager(void)
{
    HRESULT hr;

    if (Manager)
    {
        IUIAnimationManager_Shutdown(Manager);
        IUIAnimationManager_Release(Manager);
        Manager = NULL;
    }
    hr = CoCreateInstance(&CLSID_UIAnimationManager, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAnimationManager,
                          (void **)&Manager);
    ok(hr == S_OK, "CoCreateInstance(UIAnimationManager) returned 0x%lx\n", hr);
    memset(Storyboards, 0, sizeof(Storyboards));
    memset(Variables, 0, sizeof(Variables));
    Log[0] = 0;
    return hr == S_OK;
}

static IUIAnimationVariable *NewVariable(double Initial)
{
    IUIAnimationVariable *Variable = NULL;
    HRESULT hr;

    hr = IUIAnimationManager_CreateAnimationVariable(Manager, Initial, &Variable);
    ok(hr == S_OK, "CreateAnimationVariable returned 0x%lx\n", hr);
    return Variable;
}

static IUIAnimationStoryboard *NewStoryboard(void)
{
    IUIAnimationStoryboard *Storyboard = NULL;
    HRESULT hr;

    hr = IUIAnimationManager_CreateStoryboard(Manager, &Storyboard);
    ok(hr == S_OK, "CreateStoryboard returned 0x%lx\n", hr);
    return Storyboard;
}

static IUIAnimationTransition *Linear(double Duration, double Final)
{
    IUIAnimationTransition *Transition = NULL;
    HRESULT hr;

    hr = IUIAnimationTransitionLibrary_CreateLinearTransition(Library, Duration, Final, &Transition);
    ok(hr == S_OK, "CreateLinearTransition returned 0x%lx\n", hr);
    return Transition;
}

static void AddTransition(IUIAnimationStoryboard *Storyboard, IUIAnimationVariable *Variable,
                          IUIAnimationTransition *Transition)
{
    HRESULT hr;

    hr = IUIAnimationStoryboard_AddTransition(Storyboard, Variable, Transition);
    ok(hr == S_OK, "AddTransition returned 0x%lx\n", hr);
    IUIAnimationTransition_Release(Transition);
}

static void Update(double Time)
{
    HRESULT hr;

    hr = IUIAnimationManager_Update(Manager, Time, NULL);
    ok(hr == S_OK, "Update(%g) returned 0x%lx\n", Time, hr);
}

static double Value(IUIAnimationVariable *Variable)
{
    double Result = NAN;

    IUIAnimationVariable_GetValue(Variable, &Result);
    return Result;
}

static double FinalValue(IUIAnimationVariable *Variable)
{
    double Result = NAN;

    IUIAnimationVariable_GetFinalValue(Variable, &Result);
    return Result;
}

static UI_ANIMATION_STORYBOARD_STATUS Status(IUIAnimationStoryboard *Storyboard)
{
    UI_ANIMATION_STORYBOARD_STATUS Result = 77;

    IUIAnimationStoryboard_GetStatus(Storyboard, &Result);
    return Result;
}

static void ReleaseAll(void)
{
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Storyboards); i++)
    {
        if (Storyboards[i])
            IUIAnimationStoryboard_Release(Storyboards[i]);
        Storyboards[i] = NULL;
    }
    for (i = 0; i < ARRAYSIZE(Variables); i++)
    {
        if (Variables[i])
            IUIAnimationVariable_Release(Variables[i]);
        Variables[i] = NULL;
    }
}

/* Tests */

static void TestObjects(void)
{
    IUIAnimationTransitionFactory *Factory = NULL;
    IUIAnimationTimer *Timer = NULL;
    IUnknown *Unknown;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_UIAnimationTransitionFactory, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IUIAnimationTransitionFactory, (void **)&Factory);
    ok(hr == S_OK, "CoCreateInstance(UIAnimationTransitionFactory) returned 0x%lx\n", hr);
    hr = CoCreateInstance(&CLSID_UIAnimationTimer, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAnimationTimer, (void **)&Timer);
    ok(hr == S_OK, "CoCreateInstance(UIAnimationTimer) returned 0x%lx\n", hr);

    hr = IUIAnimationManager_QueryInterface(Manager, &IID_IUIAnimationTimerUpdateHandler, (void **)&Unknown);
    ok(hr == S_OK, "manager QueryInterface(IUIAnimationTimerUpdateHandler) returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release(Unknown);
    hr = IUIAnimationManager_QueryInterface(Manager, &IID_IMarshal, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "manager QueryInterface(IMarshal) returned 0x%lx\n", hr);
    hr = IUIAnimationTransitionLibrary_QueryInterface(Library, &IID_IMarshal, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "library QueryInterface(IMarshal) returned 0x%lx\n", hr);
    if (Timer)
    {
        hr = IUIAnimationTimer_QueryInterface(Timer, &IID_IUIAnimationTimerClientEventHandler, (void **)&Unknown);
        ok(hr == S_OK, "timer QueryInterface(IUIAnimationTimerClientEventHandler) returned 0x%lx\n", hr);
        if (SUCCEEDED(hr))
            IUnknown_Release(Unknown);
        IUIAnimationTimer_Release(Timer);
    }
    if (Factory)
        IUIAnimationTransitionFactory_Release(Factory);
}

static void TestVariables(void)
{
    IUIAnimationVariable *Variable;
    IUIAnimationStoryboard *Storyboard;
    IUnknown *Object;
    UINT32 Id;
    INT32 Integer;
    double Result;
    HRESULT hr;

    hr = IUIAnimationManager_CreateAnimationVariable(Manager, 1.0, NULL);
    ok(hr == E_POINTER, "CreateAnimationVariable(NULL) returned 0x%lx\n", hr);

    Variable = NewVariable(2.5);
    if (!Variable)
        return;
    hr = IUIAnimationVariable_GetValue(Variable, NULL);
    ok(hr == E_POINTER, "GetValue(NULL) returned 0x%lx\n", hr);
    hr = IUIAnimationVariable_GetIntegerValue(Variable, &Integer);
    ok(hr == S_OK && Integer == 3, "GetIntegerValue returned 0x%lx, %d\n", hr, Integer);
    hr = IUIAnimationVariable_SetRoundingMode(Variable, UI_ANIMATION_ROUNDING_FLOOR);
    ok(hr == S_OK, "SetRoundingMode(FLOOR) returned 0x%lx\n", hr);
    hr = IUIAnimationVariable_GetIntegerValue(Variable, &Integer);
    ok(hr == S_OK && Integer == 2, "floor GetIntegerValue returned 0x%lx, %d\n", hr, Integer);
    hr = IUIAnimationVariable_SetRoundingMode(Variable, 3);
    ok(hr == E_INVALIDARG, "SetRoundingMode(3) returned 0x%lx\n", hr);

    hr = IUIAnimationVariable_SetUpperBound(Variable, 2.0);
    ok(hr == S_OK, "SetUpperBound returned 0x%lx\n", hr);
    ok(Value(Variable) == 2.0, "bounded value %g\n", Value(Variable));
    hr = IUIAnimationVariable_SetLowerBound(Variable, 3.0);
    ok(hr == S_OK, "SetLowerBound above the upper bound returned 0x%lx\n", hr);

    Object = (IUnknown *)0xdead;
    Id = 5;
    hr = IUIAnimationVariable_GetTag(Variable, &Object, &Id);
    ok(hr == UI_E_VALUE_NOT_SET, "GetTag without a tag returned 0x%lx\n", hr);
    hr = IUIAnimationVariable_SetTag(Variable, NULL, 7);
    ok(hr == S_OK, "SetTag returned 0x%lx\n", hr);
    Object = (IUnknown *)0xdead;
    hr = IUIAnimationVariable_GetTag(Variable, &Object, &Id);
    ok(hr == S_OK && !Object && Id == 7, "GetTag returned 0x%lx, %p, %u\n", hr, Object, Id);

    Storyboard = (IUIAnimationStoryboard *)0xdead;
    hr = IUIAnimationVariable_GetCurrentStoryboard(Variable, &Storyboard);
    ok(hr == S_OK && !Storyboard, "GetCurrentStoryboard returned 0x%lx, %p\n", hr, Storyboard);
    Result = -1;
    hr = IUIAnimationVariable_GetPreviousValue(Variable, &Result);
    ok(hr == S_OK, "GetPreviousValue returned 0x%lx\n", hr);
    IUIAnimationVariable_Release(Variable);
}

static void TestUpdate(void)
{
    UI_ANIMATION_UPDATE_RESULT Result;
    HRESULT hr;

    if (!NewManager())
        return;
    hr = IUIAnimationManager_Update(Manager, -1.0, &Result);
    ok(hr == E_INVALIDARG, "Update(-1) returned 0x%lx\n", hr);
    hr = IUIAnimationManager_Update(Manager, 0.001, &Result);
    ok(hr == S_OK && Result == UI_ANIMATION_UPDATE_NO_CHANGE, "Update(0.001) returned 0x%lx, %d\n", hr, Result);
    hr = IUIAnimationManager_Update(Manager, 1.0, &Result);
    ok(hr == S_OK, "Update(1) returned 0x%lx\n", hr);
    Result = 7;
    hr = IUIAnimationManager_Update(Manager, 1.0, &Result);
    ok(hr == S_OK && Result == UI_ANIMATION_UPDATE_NO_CHANGE, "same-time Update returned 0x%lx, %d\n", hr, Result);
    hr = IUIAnimationManager_Update(Manager, 0.5, &Result);
    ok(hr == UI_E_TIME_BEFORE_LAST_UPDATE, "earlier Update returned 0x%lx\n", hr);
}

static void TestStoryboard(void)
{
    IUIAnimationStoryboard *Storyboard, *Current;
    IUIAnimationTransition *Transition, *Other;
    UI_ANIMATION_SCHEDULING_RESULT Result;
    UI_ANIMATION_UPDATE_RESULT UpdateResult;
    UI_ANIMATION_KEYFRAME Keyframe;
    IUIAnimationVariable *Variable;
    double Elapsed;
    HRESULT hr;

    if (!NewManager())
        return;
    hr = IUIAnimationManager_SetManagerEventHandler(Manager, &ManagerHandler);
    ok(hr == S_OK, "SetManagerEventHandler returned 0x%lx\n", hr);
    Variables[0] = Variable = NewVariable(0.0);
    Storyboards[0] = Storyboard = NewStoryboard();
    if (!Variable || !Storyboard)
        return;
    IUIAnimationVariable_SetVariableChangeHandler(Variable, &VariableHandler);
    IUIAnimationVariable_SetVariableIntegerChangeHandler(Variable, &IntegerHandler);
    IUIAnimationStoryboard_SetStoryboardEventHandler(Storyboard, &StoryboardHandler);

    ok(Status(Storyboard) == UI_ANIMATION_STORYBOARD_BUILDING, "status %d\n", Status(Storyboard));
    Elapsed = -1;
    hr = IUIAnimationStoryboard_GetElapsedTime(Storyboard, &Elapsed);
    ok(hr == UI_E_STORYBOARD_NOT_PLAYING && Elapsed == 0.0, "GetElapsedTime returned 0x%lx, %g\n", hr, Elapsed);
    hr = IUIAnimationStoryboard_GetTag(Storyboard, NULL, NULL);
    ok(hr == UI_E_VALUE_NOT_SET, "GetTag returned 0x%lx\n", hr);

    Transition = Linear(1.0, 4.0);
    hr = IUIAnimationStoryboard_AddTransition(Storyboard, NULL, Transition);
    ok(hr == E_POINTER, "AddTransition(NULL variable) returned 0x%lx\n", hr);
    hr = IUIAnimationStoryboard_AddTransition(Storyboard, Variable, NULL);
    ok(hr == E_POINTER, "AddTransition(NULL transition) returned 0x%lx\n", hr);
    hr = IUIAnimationStoryboard_AddTransition(Storyboard, Variable, Transition);
    ok(hr == S_OK, "AddTransition returned 0x%lx\n", hr);
    hr = IUIAnimationStoryboard_AddTransition(Storyboard, Variable, Transition);
    ok(hr == UI_E_TRANSITION_ALREADY_USED, "second AddTransition returned 0x%lx\n", hr);
    Other = Linear(1.0, 0.0);
    hr = IUIAnimationStoryboard_AddKeyframeAfterTransition(Storyboard, Other, &Keyframe);
    ok(hr == UI_E_TRANSITION_NOT_IN_STORYBOARD, "AddKeyframeAfterTransition(foreign) returned 0x%lx\n", hr);
    hr = IUIAnimationStoryboard_SetLongestAcceptableDelay(Storyboard, -2.0);
    ok(hr == E_INVALIDARG, "SetLongestAcceptableDelay(-2) returned 0x%lx\n", hr);
    hr = IUIAnimationStoryboard_Finish(Storyboard, -1.0);
    ok(hr == E_INVALIDARG, "Finish(-1) returned 0x%lx\n", hr);

    Current = (IUIAnimationStoryboard *)0xdead;
    IUIAnimationVariable_GetCurrentStoryboard(Variable, &Current);
    ok(!Current, "current storyboard before Schedule %p\n", Current);
    ok(FinalValue(Variable) == 0.0, "final value before Schedule %g\n", FinalValue(Variable));

    hr = IUIAnimationTransition_GetDuration(Transition, &Elapsed);
    ok(hr == S_OK && Elapsed == 1.0, "GetDuration returned 0x%lx, %g\n", hr, Elapsed);
    Result = 77;
    hr = IUIAnimationStoryboard_Schedule(Storyboard, 10.0, &Result);
    ok(hr == S_OK && Result == UI_ANIMATION_SCHEDULING_SUCCEEDED, "Schedule returned 0x%lx, %d\n", hr, Result);
    ok_log("A 0>1;M 0>1;");
    hr = IUIAnimationTransition_GetDuration(Transition, &Elapsed);
    ok(hr == UI_E_STORYBOARD_ACTIVE, "GetDuration of a scheduled transition returned 0x%lx\n", hr);
    hr = IUIAnimationStoryboard_Schedule(Storyboard, 10.0, &Result);
    ok(hr == S_OK && Result == UI_ANIMATION_SCHEDULING_ALREADY_SCHEDULED, "second Schedule returned 0x%lx, %d\n", hr, Result);
    hr = IUIAnimationStoryboard_AddTransition(Storyboard, Variable, Other);
    ok(hr == UI_E_OBJECT_SEALED, "AddTransition after Schedule returned 0x%lx\n", hr);
    IUIAnimationTransition_Release(Other);
    IUIAnimationTransition_Release(Transition);
    ok(FinalValue(Variable) == 4.0, "final value %g\n", FinalValue(Variable));
    Current = NULL;
    IUIAnimationVariable_GetCurrentStoryboard(Variable, &Current);
    ok(Current == Storyboard, "current storyboard %p\n", Current);
    if (Current)
        IUIAnimationStoryboard_Release(Current);

    hr = IUIAnimationManager_Update(Manager, 10.0, &UpdateResult);
    ok(hr == S_OK && UpdateResult == UI_ANIMATION_UPDATE_NO_CHANGE, "Update at start returned 0x%lx, %d\n", hr, UpdateResult);
    ok_log("A 1>3;");
    hr = IUIAnimationManager_Update(Manager, 10.25, &UpdateResult);
    ok(hr == S_OK && UpdateResult == UI_ANIMATION_UPDATE_VARIABLES_CHANGED, "Update returned 0x%lx, %d\n", hr, UpdateResult);
    ok_log("A upd;v0 A 0>1;i0 A 0>1;");
    Elapsed = -1;
    hr = IUIAnimationStoryboard_GetElapsedTime(Storyboard, &Elapsed);
    ok(hr == S_OK && Near(Elapsed, 0.25), "GetElapsedTime returned 0x%lx, %g\n", hr, Elapsed);
    Update(10.5);
    ok_log("A upd;v0 A 1>2;i0 A 1>2;");
    ok(Value(Variable) == 2.0, "value %g\n", Value(Variable));
    Elapsed = -1;
    hr = IUIAnimationVariable_GetPreviousValue(Variable, &Elapsed);
    ok(hr == S_OK && Elapsed == 1.0, "GetPreviousValue returned 0x%lx, %g\n", hr, Elapsed);
    Update(11.5);
    ok_log("A upd;A 3>5;A 5>6;v0 - 2>4;i0 - 2>4;M 1>0;");
    ok(Status(Storyboard) == UI_ANIMATION_STORYBOARD_READY, "status %d\n", Status(Storyboard));
    Current = (IUIAnimationStoryboard *)0xdead;
    IUIAnimationVariable_GetCurrentStoryboard(Variable, &Current);
    ok(!Current, "current storyboard after the end %p\n", Current);

    hr = IUIAnimationStoryboard_Schedule(Storyboard, 20.0, &Result);
    ok(hr == S_OK && Result == UI_ANIMATION_SCHEDULING_SUCCEEDED, "rescheduling returned 0x%lx, %d\n", hr, Result);
    ok_log("A 6>1;M 0>1;");
    hr = IUIAnimationStoryboard_Abandon(Storyboard);
    ok(hr == S_OK, "Abandon returned 0x%lx\n", hr);
    ok_log("A 1>2;A 2>6;M 1>0;");

    hr = IUIAnimationManager_Shutdown(Manager);
    ok(hr == S_OK, "Shutdown returned 0x%lx\n", hr);
    hr = IUIAnimationManager_Shutdown(Manager);
    ok(hr == S_OK, "second Shutdown returned 0x%lx\n", hr);
    Variable = (IUIAnimationVariable *)0xdead;
    hr = IUIAnimationManager_CreateAnimationVariable(Manager, 0.0, &Variable);
    ok(hr == UI_E_SHUTDOWN_CALLED && !Variable, "CreateAnimationVariable after Shutdown returned 0x%lx, %p\n", hr, Variable);
    hr = IUIAnimationManager_Update(Manager, 30.0, NULL);
    ok(hr == UI_E_SHUTDOWN_CALLED, "Update after Shutdown returned 0x%lx\n", hr);
    ReleaseAll();
}

static void TestFinishAndPause(void)
{
    IUIAnimationVariable *Variable;
    HRESULT hr;

    if (!NewManager())
        return;
    IUIAnimationManager_SetManagerEventHandler(Manager, &ManagerHandler);
    Variables[0] = Variable = NewVariable(1.0);
    if (!Variable)
        return;
    IUIAnimationVariable_SetVariableChangeHandler(Variable, &VariableHandler);

    hr = IUIAnimationManager_ScheduleTransition(Manager, Variable, Linear(2.0, 5.0), 30.0);
    ok(hr == S_OK, "ScheduleTransition returned 0x%lx\n", hr);
    ok_log("M 0>1;");
    Update(31.0);
    ok(Value(Variable) == 3.0, "value %g\n", Value(Variable));
    Log[0] = 0;
    hr = IUIAnimationManager_FinishAllStoryboards(Manager, 0.0);
    ok(hr == S_OK, "FinishAllStoryboards(0) returned 0x%lx\n", hr);
    ok(Value(Variable) == 3.0, "value after FinishAllStoryboards %g\n", Value(Variable));
    ok_log("");
    Update(31.5);
    ok(Value(Variable) == 5.0, "value after the update %g\n", Value(Variable));
    ok_log("v0 - 3>5;M 1>0;");

    hr = IUIAnimationManager_ScheduleTransition(Manager, Variable, Linear(4.0, 1.0), 40.0);
    ok(hr == S_OK, "ScheduleTransition returned 0x%lx\n", hr);
    Update(41.0);
    ok(Value(Variable) == 4.0, "value %g\n", Value(Variable));
    Log[0] = 0;
    hr = IUIAnimationManager_FinishAllStoryboards(Manager, 0.5);
    ok(hr == S_OK, "FinishAllStoryboards(0.5) returned 0x%lx\n", hr);
    Update(41.25);
    ok(Value(Variable) == 2.5, "compressed value %g\n", Value(Variable));
    Update(41.5);
    ok(Value(Variable) == 1.0, "compressed final value %g\n", Value(Variable));
    ok_log("v0 ? 4>2.5;v0 - 2.5>1;M 1>0;");

    hr = IUIAnimationManager_ScheduleTransition(Manager, Variable, Linear(2.0, 9.0), 50.0);
    ok(hr == S_OK, "ScheduleTransition returned 0x%lx\n", hr);
    Update(50.5);
    ok(Value(Variable) == 3.0, "value %g\n", Value(Variable));
    Log[0] = 0;
    hr = IUIAnimationManager_Pause(Manager);
    ok(hr == S_OK, "Pause returned 0x%lx\n", hr);
    hr = IUIAnimationManager_Pause(Manager);
    ok(hr == S_OK, "second Pause returned 0x%lx\n", hr);
    ok_log("M 1>0;");
    Update(51.0);
    Update(52.0);
    ok(Value(Variable) == 3.0, "paused value %g\n", Value(Variable));
    hr = IUIAnimationManager_Resume(Manager);
    ok(hr == S_OK, "Resume returned 0x%lx\n", hr);
    ok_log("M 0>1;");
    Update(52.5);
    ok(Value(Variable) == 3.0, "value at the first update after Resume %g\n", Value(Variable));
    Update(53.0);
    ok(Value(Variable) == 5.0, "resumed value %g\n", Value(Variable));
    Log[0] = 0;
    hr = IUIAnimationManager_AbandonAllStoryboards(Manager);
    ok(hr == S_OK, "AbandonAllStoryboards returned 0x%lx\n", hr);
    ok_log("M 1>0;");
    ok(Value(Variable) == 5.0 && FinalValue(Variable) == 5.0, "abandoned value %g, final %g\n", Value(Variable),
       FinalValue(Variable));
    Update(60.0);
    ok_log("");
    ReleaseAll();
}

static void TestTransitionValidation(void)
{
    IUIAnimationTransition *Transition = NULL;
    double Duration;
    HRESULT hr;

    hr = IUIAnimationTransitionLibrary_CreateAccelerateDecelerateTransition(Library, 1.0, 1.0, 0.6, 0.6, &Transition);
    ok(hr == E_INVALIDARG, "accelerate-decelerate with ratios above 1 returned 0x%lx\n", hr);
    hr = IUIAnimationTransitionLibrary_CreateAccelerateDecelerateTransition(Library, 1.0, 1.0, -0.1, 0.5, &Transition);
    ok(hr == E_INVALIDARG, "accelerate-decelerate with a negative ratio returned 0x%lx\n", hr);
    hr = IUIAnimationTransitionLibrary_CreateLinearTransitionFromSpeed(Library, 0.0, 1.0, &Transition);
    ok(hr == E_INVALIDARG, "linear from speed 0 returned 0x%lx\n", hr);
    hr = IUIAnimationTransitionLibrary_CreateSinusoidalTransitionFromRange(Library, 1.0, 0.0, 1.0, 0.0,
                                                                          UI_ANIMATION_SLOPE_INCREASING, &Transition);
    ok(hr == E_INVALIDARG, "sinusoidal range with period 0 returned 0x%lx\n", hr);
    hr = IUIAnimationTransitionLibrary_CreateSinusoidalTransitionFromRange(Library, 1.0, 0.0, 1.0, 1.0, 2, &Transition);
    ok(hr == E_INVALIDARG, "sinusoidal range with slope 2 returned 0x%lx\n", hr);
    hr = IUIAnimationTransitionLibrary_CreateDiscreteTransition(Library, -1.0, 1.0, 0.5, &Transition);
    ok(hr == E_INVALIDARG, "discrete with a negative delay returned 0x%lx\n", hr);
    hr = IUIAnimationTransitionLibrary_CreateConstantTransition(Library, -1.0, &Transition);
    ok(hr == E_INVALIDARG, "constant with a negative duration returned 0x%lx\n", hr);
    hr = IUIAnimationTransitionLibrary_CreateParabolicTransitionFromAcceleration(Library, 6.0, 0.0, 0.0, &Transition);
    ok(hr == E_INVALIDARG, "parabolic with no acceleration returned 0x%lx\n", hr);
    hr = IUIAnimationTransitionLibrary_CreateLinearTransition(Library, 1.0, 1.0, NULL);
    ok(hr == E_POINTER, "NULL output returned 0x%lx\n", hr);

    hr = IUIAnimationTransitionLibrary_CreateLinearTransitionFromSpeed(Library, 2.0, 5.0, &Transition);
    ok(hr == S_OK, "linear from speed returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IUIAnimationTransition_IsDurationKnown(Transition);
        ok(hr == S_FALSE, "IsDurationKnown returned 0x%lx\n", hr);
        hr = IUIAnimationTransition_GetDuration(Transition, &Duration);
        ok(hr == UI_E_VALUE_NOT_DETERMINED, "GetDuration returned 0x%lx\n", hr);
        IUIAnimationTransition_SetInitialValue(Transition, 1.0);
        hr = IUIAnimationTransition_IsDurationKnown(Transition);
        ok(hr == S_OK, "IsDurationKnown with an initial value returned 0x%lx\n", hr);
        Duration = -1;
        hr = IUIAnimationTransition_GetDuration(Transition, &Duration);
        ok(hr == S_OK && Duration == 2.0, "GetDuration returned 0x%lx, %g\n", hr, Duration);
        IUIAnimationTransition_Release(Transition);
    }

    hr = IUIAnimationTransitionLibrary_CreateAccelerateDecelerateTransition(Library, 2.0, 10.0, 0.25, 0.5, &Transition);
    ok(hr == S_OK, "accelerate-decelerate returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        IUIAnimationTransition_SetInitialValue(Transition, 5.0);
        hr = IUIAnimationTransition_IsDurationKnown(Transition);
        ok(hr == S_FALSE, "IsDurationKnown with an initial value only returned 0x%lx\n", hr);
        IUIAnimationTransition_SetInitialVelocity(Transition, 1.0);
        hr = IUIAnimationTransition_IsDurationKnown(Transition);
        ok(hr == S_OK, "IsDurationKnown with an initial velocity returned 0x%lx\n", hr);
        IUIAnimationTransition_Release(Transition);
    }

    hr = IUIAnimationTransitionLibrary_CreateLinearTransition(Library, -1.0, 1.0, &Transition);
    ok(hr == S_OK, "linear with a negative duration returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IUIAnimationTransition_IsDurationKnown(Transition);
        ok(hr == UI_E_INVALID_OUTPUT, "IsDurationKnown returned 0x%lx\n", hr);
        IUIAnimationTransition_Release(Transition);
    }
}

typedef struct _CURVE
{
    const char *Name;
    double Lead;
    int Kind;
    double P[5];
    double Final;
    double Samples[17];
    int ReadyFrom;
} CURVE;

enum { ACCDEC, PARABOLIC, SINRANGE, SMOOTHSTOP, LINSPEED, DISCRETE, SINVEL, REVERSAL, CUBIC };

/* Values sampled every 0.25 s from the start of the transition, after a 1 s linear lead from 2 to Lead */
static const CURVE Curves[] =
{
    { "accdec-vneg", 0.0, ACCDEC, { 2.0, 10.0, 0.25, 0.5 }, 10,
      { 0, 0.066294, 1.2652, 3.3433, 5.4834, 7.4517, 8.8674, 9.7169, 10 }, 8 },
    { "accdec-vbig", 10.0, ACCDEC, { 2.0, 16.0, 0.25, 0.5 }, 16, { 10, 12, 13.917, 15.25, 15.917, 16 }, 5 },
    { "accdec-vhuge", 10.0, ACCDEC, { 2.0, 12.0, 0.25, 0.5 }, 12, { 10, 11.75, 12 }, 2 },
    { "accdec-back", 4.0, ACCDEC, { 2.0, 0.0, 0.25, 0.5 }, 0,
      { 4, 4.2296, 3.9182, 3.0914, 2.1347, 1.217, 0.54089, 0.13522, 0 }, 8 },
    { "accdec-a5", 4.0, ACCDEC, { 2.0, 10.0, 0.5, 0.5 }, 10,
      { 4, 4.6324, 5.5295, 6.6914, 7.882, 8.8086, 9.4705, 9.8676, 10 }, 8 },
    { "accdec-d0", 4.0, ACCDEC, { 2.0, 10.0, 0.5, 0.0 }, 10,
      { 4, 4.5673, 5.2693, 6.0566, 6.8453, 7.634, 8.4226, 9.2113, 10 }, 8 },
    { "parabolic-back", 4.0, PARABOLIC, { 0.0, 0.0, 2.0 }, 0,
      { 4, 4.4375, 4.75, 4.9375, 5, 4.9375, 4.75, 4.4375, 4, 3.4375, 2.75, 1.9945, 1.3509, 0.83225, 0.43861,
        0.16997, 0.026334 }, 99 },
    { "parabolic-neg-v1", 4.0, PARABOLIC, { 6.0, -2.0, 2.0 }, 6,
      { 4, 4.5625, 5.2353, 5.837, 6.3137, 6.6654, 6.8921, 6.9938, 6.9706, 6.8223, 6.549, 6.1507, 6 }, 12 },
    { "parabolic-negacc", 4.0, PARABOLIC, { 6.0, 0.0, -1.0 }, 6,
      { 4, 4.46875, 4.875, 5.21875, 5.5, 5.71875, 5.875, 5.96875, 6 }, 8 },
    { "sinrange-above", 12.0, SINRANGE, { 2.0, 0.0, 8.0, 2.0, UI_ANIMATION_SLOPE_INCREASING }, 8,
      { 8, 6.8284, 4, 1.1716, 0, 1.1716, 4, 6.8284, 8 }, 8 },
    { "sinrange-inc", 6.0, SINRANGE, { 2.0, 0.0, 8.0, 2.0, UI_ANIMATION_SLOPE_INCREASING }, 6,
      { 6, 7.8637, 7.4641, 5.0353, 2, 0.1363, 0.5359, 2.9647, 6 }, 8 },
    { "sinrange-dec", 6.0, SINRANGE, { 2.0, 0.0, 8.0, 2.0, UI_ANIMATION_SLOPE_DECREASING }, 6,
      { 6, 2.9647, 0.5359, 0.1363, 2, 5.0353, 7.4641, 7.8637, 6 }, 8 },
    { "smoothstop-same", 4.0, SMOOTHSTOP, { 2.0, 4.0 }, 4, { 4 }, 0 },
    { "smoothstop-short", 4.0, SMOOTHSTOP, { 1.0, 6.0 }, 6, { 4, 4.5938, 5.25, 5.7812, 6 }, 4 },
    { "linspeed-same", 4.0, LINSPEED, { 4.0, 4.0 }, 4, { 4 }, 0 },
    { "discrete", 4.0, DISCRETE, { 0.0, 9.0, 0.5 }, 9, { 9, 9, 9 }, 2 },
    { "sinvel", 0.0, SINVEL, { 2.0, 2.0 }, 0, { 0, -0.45016, -0.63662, -0.45016, 0, 0.45016, 0.63662, 0.45016, 0 }, 8 },
    { "reversal-rest", NAN, REVERSAL, { 2.0 }, 2, { 2, 2, 2, 2, 2, 2, 2, 2, 2 }, 8 },
    { "cubic-rest", NAN, CUBIC, { 2.0, 10.0, 0.0 }, 10, { 2, 2.3438, 3.25, 4.5312, 6, 7.4688, 8.75, 9.6562, 10 }, 8 },
};

static IUIAnimationTransition *CreateCurve(const CURVE *Curve)
{
    IUIAnimationTransitionLibrary *L = Library;
    IUIAnimationTransition *T = NULL;
    const double *P = Curve->P;
    HRESULT hr = E_FAIL;

    switch (Curve->Kind)
    {
    case ACCDEC: hr = IUIAnimationTransitionLibrary_CreateAccelerateDecelerateTransition(L, P[0], P[1], P[2], P[3], &T); break;
    case PARABOLIC: hr = IUIAnimationTransitionLibrary_CreateParabolicTransitionFromAcceleration(L, P[0], P[1], P[2], &T); break;
    case SINRANGE: hr = IUIAnimationTransitionLibrary_CreateSinusoidalTransitionFromRange(L, P[0], P[1], P[2], P[3], (UI_ANIMATION_SLOPE)P[4], &T); break;
    case SMOOTHSTOP: hr = IUIAnimationTransitionLibrary_CreateSmoothStopTransition(L, P[0], P[1], &T); break;
    case LINSPEED: hr = IUIAnimationTransitionLibrary_CreateLinearTransitionFromSpeed(L, P[0], P[1], &T); break;
    case DISCRETE: hr = IUIAnimationTransitionLibrary_CreateDiscreteTransition(L, P[0], P[1], P[2], &T); break;
    case SINVEL: hr = IUIAnimationTransitionLibrary_CreateSinusoidalTransitionFromVelocity(L, P[0], P[1], &T); break;
    case REVERSAL: hr = IUIAnimationTransitionLibrary_CreateReversalTransition(L, P[0], &T); break;
    case CUBIC: hr = IUIAnimationTransitionLibrary_CreateCubicTransition(L, P[0], P[1], P[2], &T); break;
    }
    ok(hr == S_OK, "[%s] creation returned 0x%lx\n", Curve->Name, hr);
    return T;
}

static void TestCurves(void)
{
    IUIAnimationStoryboard *Storyboard;
    IUIAnimationVariable *Variable;
    IUIAnimationTransition *Transition;
    double Base = 100.0, Start, Expected;
    unsigned int i, s;
    HRESULT hr;

    if (!NewManager())
        return;
    for (i = 0; i < ARRAYSIZE(Curves); i++, Base += 100.0)
    {
        const CURVE *Curve = &Curves[i];

        Transition = CreateCurve(Curve);
        Variable = NewVariable(2.0);
        Storyboard = NewStoryboard();
        if (!Transition || !Variable || !Storyboard)
            break;
        Start = Base;
        if (!isnan(Curve->Lead))
        {
            AddTransition(Storyboard, Variable, Linear(1.0, Curve->Lead));
            Start += 1.0;
        }
        AddTransition(Storyboard, Variable, Transition);
        hr = IUIAnimationStoryboard_Schedule(Storyboard, Base, NULL);
        ok(hr == S_OK, "[%s] Schedule returned 0x%lx\n", Curve->Name, hr);
        ok(Near(FinalValue(Variable), Curve->Final), "[%s] final value %g, expected %g\n", Curve->Name,
           FinalValue(Variable), Curve->Final);
        for (s = 0; s <= 16; s++)
        {
            Update(Start + s * 0.25);
            Expected = (s > Curve->ReadyFrom && Curve->ReadyFrom < 17) ? Curve->Samples[Curve->ReadyFrom] : Curve->Samples[s];
            ok(Near(Value(Variable), Expected), "[%s] value at %g is %.6g, expected %.6g\n", Curve->Name, s * 0.25,
               Value(Variable), Expected);
            ok((Status(Storyboard) == UI_ANIMATION_STORYBOARD_READY) == ((int)s >= Curve->ReadyFrom),
               "[%s] status at %g is %d\n", Curve->Name, s * 0.25, Status(Storyboard));
        }
        IUIAnimationManager_AbandonAllStoryboards(Manager);
        IUIAnimationStoryboard_Release(Storyboard);
        IUIAnimationVariable_Release(Variable);
    }
}

static void TestTrimEvents(void)
{
    IUIAnimationStoryboard *A, *B, *C;
    UI_ANIMATION_SCHEDULING_RESULT Result;
    double Elapsed;
    unsigned int i;
    HRESULT hr;

    if (!NewManager())
        return;
    Variables[0] = NewVariable(0.0);
    Variables[1] = NewVariable(10.0);
    Variables[2] = NewVariable(5.0);
    Storyboards[0] = A = NewStoryboard();
    Storyboards[1] = B = NewStoryboard();
    Storyboards[2] = C = NewStoryboard();
    if (!A || !B || !C || !Variables[0] || !Variables[1] || !Variables[2])
        return;
    for (i = 0; i < 3; i++)
    {
        IUIAnimationVariable_SetVariableChangeHandler(Variables[i], &VariableHandler);
        IUIAnimationStoryboard_SetStoryboardEventHandler(Storyboards[i], &StoryboardHandler);
    }
    AddTransition(A, Variables[0], Linear(2.0, 8.0));
    AddTransition(A, Variables[1], Linear(1.0, 0.0));
    AddTransition(B, Variables[0], Linear(0.5, -4.0));
    {
        IUIAnimationTransition *Constant = NULL;

        IUIAnimationTransitionLibrary_CreateConstantTransition(Library, 1.0, &Constant);
        AddTransition(C, Variables[2], Constant);
    }

    IUIAnimationStoryboard_Schedule(A, 100.0, NULL);
    IUIAnimationStoryboard_Schedule(C, 100.0, NULL);
    ok_log("A 0>1;C 0>1;");
    Update(100.25);
    ok_log("A 1>3;C 1>3;A upd;v0 A 0>1;v1 A 10>7.5;");
    Result = 77;
    hr = IUIAnimationStoryboard_Schedule(B, 100.25, &Result);
    ok(hr == S_OK && Result == UI_ANIMATION_SCHEDULING_SUCCEEDED, "Schedule returned 0x%lx, %d\n", hr, Result);
    ok_log("B 0>1;");
    Update(100.5);
    ok_log("B 1>3;A upd;B upd;v0 B 1>-1.5;v1 A 7.5>5;");
    hr = IUIAnimationStoryboard_GetElapsedTime(A, &Elapsed);
    ok(hr == S_OK && Near(Elapsed, 0.5), "GetElapsedTime returned 0x%lx, %g\n", hr, Elapsed);
    Update(100.75);
    ok_log("B upd;B 3>5;B 5>6;A upd;v0 - -1.5>-4;v1 A 5>2.5;");
    Update(101.0);
    ok_log("A 3>4;A 4>6;C 3>5;C 5>6;v1 - 2.5>0;");
    Elapsed = -1;
    hr = IUIAnimationStoryboard_GetElapsedTime(A, &Elapsed);
    ok(hr == UI_E_STORYBOARD_NOT_PLAYING && Elapsed == 0.0, "GetElapsedTime returned 0x%lx, %g\n", hr, Elapsed);
    Update(101.25);
    Update(102.5);
    ok_log("");
    ReleaseAll();
}

typedef struct _SCENARIO
{
    const char *Name;
    int Use;
    HRESULT Results[4];
    BOOL Loop;
    double Delay;
    BOOL StartA;
    double AtB;
    const char *ScheduleLog;
    UI_ANIMATION_SCHEDULING_RESULT Result;
    double Final;
    const char *UpdateLog;
    double Values[8];
} SCENARIO;

/* A: linear 0 -> 8 over 2 s (repeated forever with Loop); B: linear to -4 over 1 s; updates every 0.25 s from 0.25 */
static const SCENARIO Scenarios[] =
{
    { "default-pending", 0, { 0 }, FALSE, -9, FALSE, 0.25, "A 0>1;B 0>1;", 3, -4,
      "A 1>4;A 4>6;B 1>3;B upd;B upd;B upd;B upd;B 3>5;B 5>6;", { -1, -2, -3, -4, -4, -4, -4, -4 } },
    { "default-loop", 0, { 0 }, TRUE, -9, TRUE, 0.25, "A 0>1;A 1>3;A upd;B 0>1;", 3, -4,
      "A 3>4;A 4>6;B 1>3;B upd;B upd;B upd;B upd;B 3>5;B 5>6;", { -0.25, -1.5, -2.75, -4, -4, -4, -4, -4 } },
    { "all-yes-pending", 15, { S_OK, S_OK, S_OK, S_OK }, FALSE, -9, FALSE, 0.25,
      "A 0>1;cancel(A,B,0)=0;A 1>2;A 2>6;B 0>1;", 3, -4, "B 1>3;B upd;B upd;B upd;B upd;B 3>5;B 5>6;", { -1, -2, -3, -4, -4, -4, -4, -4 } },
    { "all-yes-playing", 15, { S_OK, S_OK, S_OK, S_OK }, FALSE, -9, TRUE, 0.25,
      "A 0>1;A 1>3;A upd;trim(A,B,0)=0;B 0>1;", 3, -4, "A 3>4;A 4>6;B 1>3;B upd;B upd;B upd;B upd;B 3>5;B 5>6;",
      { -0.25, -1.5, -2.75, -4, -4, -4, -4, -4 } },
    { "all-no-playing", 15, { S_FALSE, S_FALSE, S_FALSE, S_FALSE }, FALSE, -9, TRUE, 0.25,
      "A 0>1;A 1>3;A upd;trim(A,B,0)=1;compress(A,B,0)=1;B 1>7;B 7>6;", 1, 8, "A upd;A upd;A upd;A upd;A upd;A upd;A upd;A 3>5;A 5>6;", { 2, 3, 4, 5, 6, 7, 8, 8 } },
    { "all-no-playing-d1", 15, { S_FALSE, S_FALSE, S_FALSE, S_FALSE }, FALSE, 1.0, TRUE, 0.25,
      "A 0>1;A 1>3;A upd;trim(A,B,0)=1;compress(A,B,0)=1;B 1>7;B 7>6;", 1, 8, "A upd;A upd;A upd;A upd;A upd;A upd;A upd;A 3>5;A 5>6;", { 2, 3, 4, 5, 6, 7, 8, 8 } },
    { "all-no-playing-eventually", 15, { S_FALSE, S_FALSE, S_FALSE, S_FALSE }, FALSE, -1.0, TRUE, 0.25,
      "A 0>1;A 1>3;A upd;trim(A,B,1)=1;B 0>1;", 3, -4, "A upd;A upd;A upd;A upd;A upd;A upd;A 3>5;A 5>6;B 1>3;B upd;B upd;", { 2, 3, 4, 5, 6, 7, 8, 5 } },
    { "trim-no-compress-yes", 15, { S_FALSE, S_FALSE, S_OK, S_FALSE }, FALSE, -9, TRUE, 0.25,
      "A 0>1;A 1>3;A upd;trim(A,B,0)=1;compress(A,B,0)=0;B 0>1;", 3, -4, "A 3>5;A 5>6;B 1>3;B upd;B upd;B upd;B upd;B 3>5;B 5>6;",
      { 5, 2, -1, -4, -4, -4, -4, -4 } },
    { "all-no-loop", 15, { S_FALSE, S_FALSE, S_FALSE, S_FALSE }, TRUE, -9, TRUE, 0.25,
      "A 0>1;A 1>3;A upd;trim(A,B,0)=1;conclude(A,B,0)=1;B 1>7;B 7>6;", 1, 8, "A upd;A upd;A upd;A upd;A upd;A upd;A upd;A upd;", { 2, 3, 4, 5, 6, 7, 0, 1 } },
    { "conclude-yes-loop", 15, { S_FALSE, S_FALSE, S_FALSE, S_OK }, TRUE, -9, TRUE, 0.25,
      "A 0>1;A 1>3;A upd;trim(A,B,0)=1;conclude(A,B,0)=0;trim(A,B,0)=1;compress(A,B,0)=1;B 1>7;B 7>6;", 1, 8, "A upd;A upd;A upd;A upd;A upd;A upd;A upd;A upd;",
      { 2, 3, 4, 5, 6, 7, 0, 1 } },
    { "all-no-pending", 15, { S_FALSE, S_FALSE, S_FALSE, S_FALSE }, FALSE, -9, FALSE, 0.25,
      "A 0>1;cancel(A,B,0)=1;trim(A,B,0)=1;B 0>1;", 3, -4, "A 1>5;A 5>6;B 1>3;B upd;B upd;B upd;B upd;B 3>5;B 5>6;",
      { 5, 2, -1, -4, -4, -4, -4, -4 } },
    { "default-future-B", 0, { 0 }, FALSE, -9, TRUE, 1.0, "A 0>1;A 1>3;A upd;B 0>1;", 3, -4,
      "A upd;A upd;A 3>4;A 4>6;B 1>3;B upd;B upd;B upd;B upd;B upd;B 3>5;B 5>6;", { 2, 3, 4, 2, 0, -2, -4, -4 } },
};

static void TestConflicts(void)
{
    UI_ANIMATION_SCHEDULING_RESULT Result;
    IUIAnimationStoryboard *A, *B;
    IUIAnimationTransition *Transition;
    UI_ANIMATION_KEYFRAME Keyframe;
    IUIAnimationVariable *Variable;
    char UpdateLog[1024];
    double Base;
    unsigned int i, s;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(Scenarios); i++)
    {
        const SCENARIO *Scenario = &Scenarios[i];

        if (!NewManager())
            return;
        Base = 100.0;
        for (s = 0; s < 4; s++)
            Comparisons[s].Result = Scenario->Results[s];
        IUIAnimationManager_SetCancelPriorityComparison(Manager, (Scenario->Use & 1) ? &Comparisons[0].IUIAnimationPriorityComparison_iface : NULL);
        IUIAnimationManager_SetTrimPriorityComparison(Manager, (Scenario->Use & 2) ? &Comparisons[1].IUIAnimationPriorityComparison_iface : NULL);
        IUIAnimationManager_SetCompressPriorityComparison(Manager, (Scenario->Use & 4) ? &Comparisons[2].IUIAnimationPriorityComparison_iface : NULL);
        IUIAnimationManager_SetConcludePriorityComparison(Manager, (Scenario->Use & 8) ? &Comparisons[3].IUIAnimationPriorityComparison_iface : NULL);
        Variables[0] = Variable = NewVariable(0.0);
        Storyboards[0] = A = NewStoryboard();
        Storyboards[1] = B = NewStoryboard();
        if (!Variable || !A || !B)
            return;
        IUIAnimationStoryboard_SetStoryboardEventHandler(A, &StoryboardHandler);
        IUIAnimationStoryboard_SetStoryboardEventHandler(B, &StoryboardHandler);
        Transition = Linear(2.0, 8.0);
        IUIAnimationStoryboard_AddTransition(A, Variable, Transition);
        if (Scenario->Loop)
        {
            IUIAnimationStoryboard_AddKeyframeAfterTransition(A, Transition, &Keyframe);
            hr = IUIAnimationStoryboard_RepeatBetweenKeyframes(A, UI_ANIMATION_KEYFRAME_STORYBOARD_START, Keyframe,
                                                               UI_ANIMATION_REPEAT_INDEFINITELY);
            ok(hr == S_OK, "[%s] RepeatBetweenKeyframes returned 0x%lx\n", Scenario->Name, hr);
        }
        IUIAnimationTransition_Release(Transition);
        AddTransition(B, Variable, Linear(1.0, -4.0));
        if (Scenario->Delay != -9)
        {
            hr = IUIAnimationStoryboard_SetLongestAcceptableDelay(B, Scenario->Delay);
            ok(hr == S_OK, "[%s] SetLongestAcceptableDelay returned 0x%lx\n", Scenario->Name, hr);
        }

        IUIAnimationStoryboard_Schedule(A, Base + (Scenario->StartA ? 0.0 : 0.5), NULL);
        Update(Base + 0.25);
        Result = 77;
        hr = IUIAnimationStoryboard_Schedule(B, Base + Scenario->AtB, &Result);
        ok(hr == S_OK && Result == Scenario->Result, "[%s] Schedule returned 0x%lx, %d\n", Scenario->Name, hr, Result);
        ok(!strcmp(Log, Scenario->ScheduleLog), "[%s] schedule log '%s', expected '%s'\n", Scenario->Name, Log,
           Scenario->ScheduleLog);
        Log[0] = 0;
        ok(Near(FinalValue(Variable), Scenario->Final), "[%s] final value %g\n", Scenario->Name, FinalValue(Variable));
        for (s = 0; s < ARRAYSIZE(Scenario->Values); s++)
        {
            Update(Base + 0.5 + s * 0.25);
            ok(Near(Value(Variable), Scenario->Values[s]), "[%s] value at %g is %g, expected %g\n", Scenario->Name,
               0.5 + s * 0.25, Value(Variable), Scenario->Values[s]);
        }
        lstrcpynA(UpdateLog, Log, ARRAYSIZE(UpdateLog));
        Log[0] = 0;
        ok(!strcmp(UpdateLog, Scenario->UpdateLog), "[%s] update log '%s', expected '%s'\n", Scenario->Name, UpdateLog,
           Scenario->UpdateLog);
        ReleaseAll();
    }
}

static void TestTimer(void)
{
    IUIAnimationTimerUpdateHandler *UpdateHandler = NULL;
    IUIAnimationTimer *Timer = NULL;
    IUIAnimationVariable *Variable;
    LARGE_INTEGER Counter, Frequency;
    double Time, Before, After;
    HRESULT hr;

    if (!NewManager())
        return;
    hr = CoCreateInstance(&CLSID_UIAnimationTimer, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAnimationTimer, (void **)&Timer);
    ok(hr == S_OK, "CoCreateInstance(UIAnimationTimer) returned 0x%lx\n", hr);
    if (!Timer)
        return;

    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Counter);
    Before = (double)Counter.QuadPart / (double)Frequency.QuadPart;
    hr = IUIAnimationTimer_GetTime(Timer, &Time);
    QueryPerformanceCounter(&Counter);
    After = (double)Counter.QuadPart / (double)Frequency.QuadPart;
    ok(hr == S_OK && Time >= Before && Time <= After, "GetTime returned 0x%lx, %.9f (counter %.9f to %.9f)\n", hr, Time,
       Before, After);
    hr = IUIAnimationTimer_IsEnabled(Timer);
    ok(hr == S_FALSE, "IsEnabled returned 0x%lx\n", hr);
    hr = IUIAnimationTimer_Enable(Timer);
    ok(hr == S_OK, "Enable returned 0x%lx\n", hr);
    hr = IUIAnimationTimer_Enable(Timer);
    ok(hr == S_FALSE, "second Enable returned 0x%lx\n", hr);
    hr = IUIAnimationTimer_IsEnabled(Timer);
    ok(hr == S_OK, "IsEnabled returned 0x%lx\n", hr);
    hr = IUIAnimationTimer_Disable(Timer);
    ok(hr == S_OK, "Disable returned 0x%lx\n", hr);
    hr = IUIAnimationTimer_Disable(Timer);
    ok(hr == S_FALSE, "second Disable returned 0x%lx\n", hr);
    hr = IUIAnimationTimer_SetFrameRateThreshold(Timer, 0);
    ok(hr == S_OK, "SetFrameRateThreshold(0) returned 0x%lx\n", hr);

    IUIAnimationManager_QueryInterface(Manager, &IID_IUIAnimationTimerUpdateHandler, (void **)&UpdateHandler);
    hr = IUIAnimationTimer_SetTimerUpdateHandler(Timer, UpdateHandler, 2);
    ok(hr == E_INVALIDARG, "SetTimerUpdateHandler with a bad idle behavior returned 0x%lx\n", hr);
    hr = IUIAnimationTimer_SetTimerUpdateHandler(Timer, UpdateHandler, UI_ANIMATION_IDLE_BEHAVIOR_DISABLE);
    ok(hr == S_OK, "SetTimerUpdateHandler returned 0x%lx\n", hr);

    Variables[0] = Variable = NewVariable(0.0);
    if (Variable)
    {
        hr = IUIAnimationManager_ScheduleTransition(Manager, Variable, Linear(100.0, 1.0), 0.5);
        ok(hr == S_OK, "ScheduleTransition returned 0x%lx\n", hr);
        hr = IUIAnimationTimer_IsEnabled(Timer);
        ok(hr == S_OK, "IsEnabled while the manager is busy returned 0x%lx\n", hr);
        IUIAnimationManager_AbandonAllStoryboards(Manager);
        hr = IUIAnimationTimer_IsEnabled(Timer);
        ok(hr == S_FALSE, "IsEnabled once the manager is idle returned 0x%lx\n", hr);
    }
    hr = IUIAnimationTimer_SetTimerUpdateHandler(Timer, NULL, UI_ANIMATION_IDLE_BEHAVIOR_DISABLE);
    ok(hr == S_OK, "clearing the update handler returned 0x%lx\n", hr);
    if (UpdateHandler)
        IUIAnimationTimerUpdateHandler_Release(UpdateHandler);
    IUIAnimationTimer_Release(Timer);
    ReleaseAll();
}

START_TEST(Animation)
{
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    hr = CoCreateInstance(&CLSID_UIAnimationTransitionLibrary, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IUIAnimationTransitionLibrary, (void **)&Library);
    ok(hr == S_OK, "CoCreateInstance(UIAnimationTransitionLibrary) returned 0x%lx\n", hr);
    if (FAILED(hr) || !NewManager())
    {
        CoUninitialize();
        return;
    }

    TestObjects();
    TestVariables();
    TestUpdate();
    TestStoryboard();
    TestFinishAndPause();
    TestTransitionValidation();
    TestCurves();
    TestTrimEvents();
    TestConflicts();
    TestTimer();

    if (Manager)
    {
        IUIAnimationManager_Shutdown(Manager);
        IUIAnimationManager_Release(Manager);
    }
    IUIAnimationTransitionLibrary_Release(Library);
    CoUninitialize();
}
