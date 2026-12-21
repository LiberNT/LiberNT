/*
 * PROJECT:     LiberNT Optimize Drives
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The recurring optimization, kept as a Task Scheduler job
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <string.h>

#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <mstask.h>

#include "schedule.h"

#define SCHEDULE_NAME L"ScheduledDefrag"
#define SCHEDULE_HOUR 1

static HRESULT
ScheduleOpenTask(_In_ ITaskScheduler *Scheduler, _Outptr_ ITask **Task)
{
    return ITaskScheduler_Activate(Scheduler, SCHEDULE_NAME, &IID_ITask, (IUnknown **)Task);
}

static HRESULT
ScheduleCreateScheduler(_Outptr_ ITaskScheduler **Scheduler)
{
    return CoCreateInstance(&CLSID_CTaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskScheduler, (PVOID *)Scheduler);
}

SCHEDULE_FREQUENCY
ScheduleQuery(VOID)
{
    SCHEDULE_FREQUENCY Frequency = ScheduleOff;
    TASK_TRIGGER Data = { sizeof(Data) };
    ITaskScheduler *Scheduler;
    ITaskTrigger *Trigger;
    DWORD Flags = 0;
    ITask *Task;

    if (FAILED(ScheduleCreateScheduler(&Scheduler)))
        return ScheduleOff;
    if (SUCCEEDED(ScheduleOpenTask(Scheduler, &Task)))
    {
        if (SUCCEEDED(ITask_GetFlags(Task, &Flags)) && !(Flags & TASK_FLAG_DISABLED) &&
            SUCCEEDED(ITask_GetTrigger(Task, 0, &Trigger)))
        {
            if (SUCCEEDED(ITaskTrigger_GetTrigger(Trigger, &Data)))
                Frequency = Data.TriggerType == TASK_TIME_TRIGGER_DAILY ? ScheduleDaily :
                            Data.TriggerType == TASK_TIME_TRIGGER_WEEKLY ? ScheduleWeekly : ScheduleMonthly;
            ITaskTrigger_Release(Trigger);
        }
        ITask_Release(Task);
    }
    ITaskScheduler_Release(Scheduler);
    return Frequency;
}

static HRESULT
ScheduleFillTask(_In_ ITask *Task, _In_ SCHEDULE_FREQUENCY Frequency)
{
    WCHAR Command[MAX_PATH + 16];
    TASK_TRIGGER Data = { sizeof(Data) };
    ITaskTrigger *Trigger;
    IPersistFile *File;
    SYSTEMTIME Now;
    UINT Length;
    WORD Index;
    HRESULT Result;

    Length = GetSystemDirectoryW(Command, MAX_PATH);
    if (!Length || Length >= MAX_PATH)
        return E_FAIL;
    wcscat(Command, L"\\defrag.exe");
    Result = ITask_SetApplicationName(Task, Command);
    if (SUCCEEDED(Result))
        Result = ITask_SetParameters(Task, L"-c -h -o -$");
    if (SUCCEEDED(Result))
        Result = ITask_SetAccountInformation(Task, L"", NULL);
    if (SUCCEEDED(Result))
        Result = ITask_CreateTrigger(Task, &Index, &Trigger);
    if (FAILED(Result))
        return Result;

    GetLocalTime(&Now);
    Data.wBeginYear = Now.wYear;
    Data.wBeginMonth = Now.wMonth;
    Data.wBeginDay = Now.wDay;
    Data.wStartHour = SCHEDULE_HOUR;
    switch (Frequency)
    {
        case ScheduleDaily:
            Data.TriggerType = TASK_TIME_TRIGGER_DAILY;
            Data.Type.Daily.DaysInterval = 1;
            break;
        case ScheduleWeekly:
            Data.TriggerType = TASK_TIME_TRIGGER_WEEKLY;
            Data.Type.Weekly.WeeksInterval = 1;
            Data.Type.Weekly.rgfDaysOfTheWeek = TASK_WEDNESDAY;
            break;
        default:
            Data.TriggerType = TASK_TIME_TRIGGER_MONTHLYDATE;
            Data.Type.MonthlyDate.rgfDays = 1;
            Data.Type.MonthlyDate.rgfMonths = 0xFFF;
            break;
    }
    Result = ITaskTrigger_SetTrigger(Trigger, &Data);
    ITaskTrigger_Release(Trigger);
    if (SUCCEEDED(Result))
        Result = ITask_QueryInterface(Task, &IID_IPersistFile, (PVOID *)&File);
    if (SUCCEEDED(Result))
    {
        Result = IPersistFile_Save(File, NULL, TRUE);
        IPersistFile_Release(File);
    }
    return Result;
}

HRESULT
ScheduleSet(_In_ SCHEDULE_FREQUENCY Frequency)
{
    ITaskScheduler *Scheduler;
    HRESULT Result;
    ITask *Task;

    Result = ScheduleCreateScheduler(&Scheduler);
    if (FAILED(Result))
        return Result;
    Result = ITaskScheduler_Delete(Scheduler, SCHEDULE_NAME);
    if (Result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
        Result = S_OK;
    if (SUCCEEDED(Result) && Frequency != ScheduleOff)
    {
        Result = ITaskScheduler_NewWorkItem(Scheduler, SCHEDULE_NAME, &CLSID_CTask, &IID_ITask, (IUnknown **)&Task);
        if (SUCCEEDED(Result))
        {
            Result = ScheduleFillTask(Task, Frequency);
            ITask_Release(Task);
        }
    }
    ITaskScheduler_Release(Scheduler);
    return Result;
}
