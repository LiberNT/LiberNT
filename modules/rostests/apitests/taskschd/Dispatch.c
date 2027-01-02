/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Late binding to every object of the task scheduler: type information, member ids, calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <initguid.h>
#include <stdarg.h>
#include <stdio.h>
#include <taskschd.h>

static const char *const Expected[] =
{
    "library TaskScheduler e34cb9f1 0 1.0 8",
    "ITaskService 4 10c0 16 1 0.0",
    "ITaskService.GetFolder 1 1 0 7 0 8:1 *ITaskFolder",
    "ITaskService.GetRunningTasks 2 1 0 8 0 3:1 *IRunningTaskCollection",
    "ITaskService.NewTask 3 1 0 9 0 19:1 *ITaskDefinition",
    "ITaskService.Connect 4 1 0 10 4 12:11 12:11 12:11 12:11 24",
    "ITaskService.Connected 5 2 0 11 0 11",
    "ITaskService.TargetServer 0 2 0 12 0 8",
    "ITaskService.ConnectedUser 6 2 0 13 0 8",
    "ITaskService.ConnectedDomain 7 2 0 14 0 8",
    "ITaskService.HighestVersion 8 2 0 15 0 19",
    "IRegisteredTask 4 10c0 25 1 0.0",
    "IRegisteredTask.Name 1 2 0 7 0 8",
    "IRegisteredTask.Path 0 2 0 8 0 8",
    "IRegisteredTask.State 2 2 0 9 0 _TASK_STATE",
    "IRegisteredTask.Enabled 3 2 0 10 0 11",
    "IRegisteredTask.Enabled 3 4 0 11 0 11:0 24",
    "IRegisteredTask.Run 5 1 0 12 0 12:1 *IRunningTask",
    "IRegisteredTask.RunEx 6 1 0 13 0 12:1 3:1 3:1 8:1 *IRunningTask",
    "IRegisteredTask.GetInstances 7 1 0 14 0 3:1 *IRunningTaskCollection",
    "IRegisteredTask.LastRunTime 8 2 0 15 0 7",
    "IRegisteredTask.LastTaskResult 9 2 0 16 0 3",
    "IRegisteredTask.NumberOfMissedRuns 11 2 0 17 0 3",
    "IRegisteredTask.NextRunTime 12 2 0 18 0 7",
    "IRegisteredTask.Definition 13 2 0 19 0 *ITaskDefinition",
    "IRegisteredTask.Xml 14 2 0 20 0 8",
    "IRegisteredTask.GetSecurityDescriptor 15 1 0 21 0 3:1 8",
    "IRegisteredTask.SetSecurityDescriptor 16 1 0 22 0 8:1 3:1 24",
    "IRegisteredTask.Stop 17 1 0 23 0 3:1 24",
    "IRegisteredTask.GetRunTimes 1610743825 1 41 24 0 *_SYSTEMTIME:1 *_SYSTEMTIME:1 *19:3 **_SYSTEMTIME:2 24",
    "IRegisteredTaskCollection 4 10c0 10 1 0.0",
    "IRegisteredTaskCollection.Count 1610743808 2 0 7 0 3",
    "IRegisteredTaskCollection.Item 0 2 0 8 0 12:1 *IRegisteredTask",
    "IRegisteredTaskCollection._NewEnum -4 2 0 9 0 13",
    "IRegistrationInfo 4 10c0 25 1 0.0",
    "IRegistrationInfo.Description 1 2 0 7 0 8",
    "IRegistrationInfo.Description 1 4 0 8 0 8:1 24",
    "IRegistrationInfo.Author 2 2 0 9 0 8",
    "IRegistrationInfo.Author 2 4 0 10 0 8:1 24",
    "IRegistrationInfo.Version 4 2 0 11 0 8",
    "IRegistrationInfo.Version 4 4 0 12 0 8:1 24",
    "IRegistrationInfo.Date 5 2 0 13 0 8",
    "IRegistrationInfo.Date 5 4 0 14 0 8:1 24",
    "IRegistrationInfo.Documentation 6 2 0 15 0 8",
    "IRegistrationInfo.Documentation 6 4 0 16 0 8:1 24",
    "IRegistrationInfo.XmlText 9 2 0 17 0 8",
    "IRegistrationInfo.XmlText 9 4 0 18 0 8:1 24",
    "IRegistrationInfo.URI 10 2 0 19 0 8",
    "IRegistrationInfo.URI 10 4 0 20 0 8:1 24",
    "IRegistrationInfo.SecurityDescriptor 11 2 0 21 0 12",
    "IRegistrationInfo.SecurityDescriptor 11 4 0 22 0 12:1 24",
    "IRegistrationInfo.Source 12 2 0 23 0 8",
    "IRegistrationInfo.Source 12 4 0 24 0 8:1 24",
    "ITaskFolder 4 10c0 20 1 0.0",
    "ITaskFolder.Name 1 2 0 7 0 8",
    "ITaskFolder.Path 0 2 0 8 0 8",
    "ITaskFolder.GetFolder 3 1 0 9 0 8:0 *ITaskFolder",
    "ITaskFolder.GetFolders 4 1 0 10 0 3:1 *ITaskFolderCollection",
    "ITaskFolder.CreateFolder 5 1 0 11 1 8:1 12:11 *ITaskFolder",
    "ITaskFolder.DeleteFolder 6 1 0 12 0 8:0 3:1 24",
    "ITaskFolder.GetTask 7 1 0 13 0 8:1 *IRegisteredTask",
    "ITaskFolder.GetTasks 8 1 0 14 0 3:1 *IRegisteredTaskCollection",
    "ITaskFolder.DeleteTask 9 1 0 15 0 8:1 3:1 24",
    "ITaskFolder.RegisterTask 10 1 0 16 1 8:1 8:1 3:1 12:1 12:1 _TASK_LOGON_TYPE:1 12:11 *IRegisteredTask",
    "ITaskFolder.RegisterTaskDefinition 11 1 0 17 1 8:1 *ITaskDefinition:1 3:1 12:1 12:1 _TASK_LOGON_TYPE:1 12:11 *IRegisteredTask",
    "ITaskFolder.GetSecurityDescriptor 12 1 0 18 0 3:0 8",
    "ITaskFolder.SetSecurityDescriptor 13 1 0 19 0 8:1 3:1 24",
    "ITaskFolderCollection 4 10c0 10 1 0.0",
    "ITaskFolderCollection.Count 1610743808 2 0 7 0 3",
    "ITaskFolderCollection.Item 0 2 0 8 0 12:1 *ITaskFolder",
    "ITaskFolderCollection._NewEnum -4 2 0 9 0 13",
    "ITaskDefinition 4 10c0 21 1 0.0",
    "ITaskDefinition.RegistrationInfo 1 2 0 7 0 *IRegistrationInfo",
    "ITaskDefinition.RegistrationInfo 1 4 0 8 0 *IRegistrationInfo:1 24",
    "ITaskDefinition.Triggers 2 2 0 9 0 *ITriggerCollection",
    "ITaskDefinition.Triggers 2 4 0 10 0 *ITriggerCollection:1 24",
    "ITaskDefinition.Settings 7 2 0 11 0 *ITaskSettings",
    "ITaskDefinition.Settings 7 4 0 12 0 *ITaskSettings:1 24",
    "ITaskDefinition.Data 11 2 0 13 0 8",
    "ITaskDefinition.Data 11 4 0 14 0 8:1 24",
    "ITaskDefinition.Principal 12 2 0 15 0 *IPrincipal",
    "ITaskDefinition.Principal 12 4 0 16 0 *IPrincipal:1 24",
    "ITaskDefinition.Actions 13 2 0 17 0 *IActionCollection",
    "ITaskDefinition.Actions 13 4 0 18 0 *IActionCollection:1 24",
    "ITaskDefinition.XmlText 14 2 0 19 0 8",
    "ITaskDefinition.XmlText 14 4 0 20 0 8:1 24",
    "ITaskSettings 4 10c0 47 1 0.0",
    "ITaskSettings.AllowDemandStart 3 2 0 7 0 11",
    "ITaskSettings.AllowDemandStart 3 4 0 8 0 11:1 24",
    "ITaskSettings.RestartInterval 4 2 0 9 0 8",
    "ITaskSettings.RestartInterval 4 4 0 10 0 8:1 24",
    "ITaskSettings.RestartCount 5 2 0 11 0 22",
    "ITaskSettings.RestartCount 5 4 0 12 0 22:1 24",
    "ITaskSettings.MultipleInstances 6 2 0 13 0 _TASK_INSTANCES_POLICY",
    "ITaskSettings.MultipleInstances 6 4 0 14 0 _TASK_INSTANCES_POLICY:1 24",
    "ITaskSettings.StopIfGoingOnBatteries 7 2 0 15 0 11",
    "ITaskSettings.StopIfGoingOnBatteries 7 4 0 16 0 11:1 24",
    "ITaskSettings.DisallowStartIfOnBatteries 8 2 0 17 0 11",
    "ITaskSettings.DisallowStartIfOnBatteries 8 4 0 18 0 11:1 24",
    "ITaskSettings.AllowHardTerminate 9 2 0 19 0 11",
    "ITaskSettings.AllowHardTerminate 9 4 0 20 0 11:1 24",
    "ITaskSettings.StartWhenAvailable 10 2 0 21 0 11",
    "ITaskSettings.StartWhenAvailable 10 4 0 22 0 11:1 24",
    "ITaskSettings.XmlText 11 2 0 23 0 8",
    "ITaskSettings.XmlText 11 4 0 24 0 8:1 24",
    "ITaskSettings.RunOnlyIfNetworkAvailable 12 2 0 25 0 11",
    "ITaskSettings.RunOnlyIfNetworkAvailable 12 4 0 26 0 11:1 24",
    "ITaskSettings.ExecutionTimeLimit 13 2 0 27 0 8",
    "ITaskSettings.ExecutionTimeLimit 13 4 0 28 0 8:1 24",
    "ITaskSettings.Enabled 14 2 0 29 0 11",
    "ITaskSettings.Enabled 14 4 0 30 0 11:1 24",
    "ITaskSettings.DeleteExpiredTaskAfter 15 2 0 31 0 8",
    "ITaskSettings.DeleteExpiredTaskAfter 15 4 0 32 0 8:1 24",
    "ITaskSettings.Priority 16 2 0 33 0 22",
    "ITaskSettings.Priority 16 4 0 34 0 22:1 24",
    "ITaskSettings.Compatibility 17 2 0 35 0 _TASK_COMPATIBILITY",
    "ITaskSettings.Compatibility 17 4 0 36 0 _TASK_COMPATIBILITY:1 24",
    "ITaskSettings.Hidden 18 2 0 37 0 11",
    "ITaskSettings.Hidden 18 4 0 38 0 11:1 24",
    "ITaskSettings.IdleSettings 19 2 0 39 0 *IIdleSettings",
    "ITaskSettings.IdleSettings 19 4 0 40 0 *IIdleSettings:1 24",
    "ITaskSettings.RunOnlyIfIdle 20 2 0 41 0 11",
    "ITaskSettings.RunOnlyIfIdle 20 4 0 42 0 11:1 24",
    "ITaskSettings.WakeToRun 21 2 0 43 0 11",
    "ITaskSettings.WakeToRun 21 4 0 44 0 11:1 24",
    "ITaskSettings.NetworkSettings 22 2 0 45 0 *INetworkSettings",
    "ITaskSettings.NetworkSettings 22 4 0 46 0 *INetworkSettings:1 24",
    "IIdleSettings 4 10c0 15 1 0.0",
    "IIdleSettings.IdleDuration 1 2 0 7 0 8",
    "IIdleSettings.IdleDuration 1 4 0 8 0 8:1 24",
    "IIdleSettings.WaitTimeout 2 2 0 9 0 8",
    "IIdleSettings.WaitTimeout 2 4 0 10 0 8:1 24",
    "IIdleSettings.StopOnIdleEnd 3 2 0 11 0 11",
    "IIdleSettings.StopOnIdleEnd 3 4 0 12 0 11:1 24",
    "IIdleSettings.RestartOnIdle 4 2 0 13 0 11",
    "IIdleSettings.RestartOnIdle 4 4 0 14 0 11:1 24",
    "IRunningTask 4 10c0 15 1 0.0",
    "IRunningTask.Name 1 2 0 7 0 8",
    "IRunningTask.InstanceGuid 0 2 0 8 0 8",
    "IRunningTask.Path 2 2 0 9 0 8",
    "IRunningTask.State 3 2 0 10 0 _TASK_STATE",
    "IRunningTask.CurrentAction 4 2 0 11 0 8",
    "IRunningTask.Stop 5 1 0 12 0 24",
    "IRunningTask.Refresh 6 1 0 13 0 24",
    "IRunningTask.EnginePID 7 2 0 14 0 19",
    "IRunningTaskCollection 4 10c0 10 1 0.0",
    "IRunningTaskCollection.Count 1 2 0 7 0 3",
    "IRunningTaskCollection.Item 0 2 0 8 0 12:1 *IRunningTask",
    "IRunningTaskCollection._NewEnum -4 2 0 9 0 13",
    "ITaskNamedValuePair 4 10c0 11 1 0.0",
    "ITaskNamedValuePair.Name 0 2 0 7 0 8",
    "ITaskNamedValuePair.Name 0 4 0 8 0 8:1 24",
    "ITaskNamedValuePair.Value 1 2 0 9 0 8",
    "ITaskNamedValuePair.Value 1 4 0 10 0 8:1 24",
    "ITaskNamedValueCollection 4 10c0 13 1 0.0",
    "ITaskNamedValueCollection.Count 1 2 0 7 0 3",
    "ITaskNamedValueCollection.Item 0 2 0 8 0 3:1 *ITaskNamedValuePair",
    "ITaskNamedValueCollection._NewEnum -4 2 0 9 0 13",
    "ITaskNamedValueCollection.Create 2 1 0 10 0 8:1 8:1 *ITaskNamedValuePair",
    "ITaskNamedValueCollection.Remove 4 1 0 11 0 3:1 24",
    "ITaskNamedValueCollection.Clear 5 1 0 12 0 24",
    "ITrigger 4 10c0 20 1 0.0",
    "ITrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "ITrigger.Id 2 2 0 8 0 8",
    "ITrigger.Id 2 4 0 9 0 8:1 24",
    "ITrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "ITrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "ITrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "ITrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "ITrigger.StartBoundary 5 2 0 14 0 8",
    "ITrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "ITrigger.EndBoundary 6 2 0 16 0 8",
    "ITrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "ITrigger.Enabled 7 2 0 18 0 11",
    "ITrigger.Enabled 7 4 0 19 0 11:1 24",
    "ITriggerCollection 4 10c0 13 1 0.0",
    "ITriggerCollection.Count 1 2 0 7 0 3",
    "ITriggerCollection.Item 0 2 0 8 0 3:1 *ITrigger",
    "ITriggerCollection._NewEnum -4 2 0 9 0 13",
    "ITriggerCollection.Create 2 1 0 10 0 _TASK_TRIGGER_TYPE2:1 *ITrigger",
    "ITriggerCollection.Remove 4 1 0 11 0 12:1 24",
    "ITriggerCollection.Clear 5 1 0 12 0 24",
    "IIdleTrigger 4 10c0 20 1 0.0",
    "IIdleTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "IIdleTrigger.Id 2 2 0 8 0 8",
    "IIdleTrigger.Id 2 4 0 9 0 8:1 24",
    "IIdleTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "IIdleTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "IIdleTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "IIdleTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "IIdleTrigger.StartBoundary 5 2 0 14 0 8",
    "IIdleTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "IIdleTrigger.EndBoundary 6 2 0 16 0 8",
    "IIdleTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "IIdleTrigger.Enabled 7 2 0 18 0 11",
    "IIdleTrigger.Enabled 7 4 0 19 0 11:1 24",
    "ILogonTrigger 4 10c0 24 1 0.0",
    "ILogonTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "ILogonTrigger.Id 2 2 0 8 0 8",
    "ILogonTrigger.Id 2 4 0 9 0 8:1 24",
    "ILogonTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "ILogonTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "ILogonTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "ILogonTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "ILogonTrigger.StartBoundary 5 2 0 14 0 8",
    "ILogonTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "ILogonTrigger.EndBoundary 6 2 0 16 0 8",
    "ILogonTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "ILogonTrigger.Enabled 7 2 0 18 0 11",
    "ILogonTrigger.Enabled 7 4 0 19 0 11:1 24",
    "ILogonTrigger.Delay 20 2 0 20 0 8",
    "ILogonTrigger.Delay 20 4 0 21 0 8:1 24",
    "ILogonTrigger.UserId 21 2 0 22 0 8",
    "ILogonTrigger.UserId 21 4 0 23 0 8:1 24",
    "ISessionStateChangeTrigger 4 10c0 26 1 0.0",
    "ISessionStateChangeTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "ISessionStateChangeTrigger.Id 2 2 0 8 0 8",
    "ISessionStateChangeTrigger.Id 2 4 0 9 0 8:1 24",
    "ISessionStateChangeTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "ISessionStateChangeTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "ISessionStateChangeTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "ISessionStateChangeTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "ISessionStateChangeTrigger.StartBoundary 5 2 0 14 0 8",
    "ISessionStateChangeTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "ISessionStateChangeTrigger.EndBoundary 6 2 0 16 0 8",
    "ISessionStateChangeTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "ISessionStateChangeTrigger.Enabled 7 2 0 18 0 11",
    "ISessionStateChangeTrigger.Enabled 7 4 0 19 0 11:1 24",
    "ISessionStateChangeTrigger.Delay 20 2 0 20 0 8",
    "ISessionStateChangeTrigger.Delay 20 4 0 21 0 8:1 24",
    "ISessionStateChangeTrigger.UserId 21 2 0 22 0 8",
    "ISessionStateChangeTrigger.UserId 21 4 0 23 0 8:1 24",
    "ISessionStateChangeTrigger.StateChange 22 2 0 24 0 _TASK_SESSION_STATE_CHANGE_TYPE",
    "ISessionStateChangeTrigger.StateChange 22 4 0 25 0 _TASK_SESSION_STATE_CHANGE_TYPE:1 24",
    "IEventTrigger 4 10c0 26 1 0.0",
    "IEventTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "IEventTrigger.Id 2 2 0 8 0 8",
    "IEventTrigger.Id 2 4 0 9 0 8:1 24",
    "IEventTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "IEventTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "IEventTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "IEventTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "IEventTrigger.StartBoundary 5 2 0 14 0 8",
    "IEventTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "IEventTrigger.EndBoundary 6 2 0 16 0 8",
    "IEventTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "IEventTrigger.Enabled 7 2 0 18 0 11",
    "IEventTrigger.Enabled 7 4 0 19 0 11:1 24",
    "IEventTrigger.Subscription 20 2 0 20 0 8",
    "IEventTrigger.Subscription 20 4 0 21 0 8:1 24",
    "IEventTrigger.Delay 21 2 0 22 0 8",
    "IEventTrigger.Delay 21 4 0 23 0 8:1 24",
    "IEventTrigger.ValueQueries 22 2 0 24 0 *ITaskNamedValueCollection",
    "IEventTrigger.ValueQueries 22 4 0 25 0 *ITaskNamedValueCollection:1 24",
    "ITimeTrigger 4 10c0 22 1 0.0",
    "ITimeTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "ITimeTrigger.Id 2 2 0 8 0 8",
    "ITimeTrigger.Id 2 4 0 9 0 8:1 24",
    "ITimeTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "ITimeTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "ITimeTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "ITimeTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "ITimeTrigger.StartBoundary 5 2 0 14 0 8",
    "ITimeTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "ITimeTrigger.EndBoundary 6 2 0 16 0 8",
    "ITimeTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "ITimeTrigger.Enabled 7 2 0 18 0 11",
    "ITimeTrigger.Enabled 7 4 0 19 0 11:1 24",
    "ITimeTrigger.RandomDelay 20 2 0 20 0 8",
    "ITimeTrigger.RandomDelay 20 4 0 21 0 8:1 24",
    "IDailyTrigger 4 10c0 24 1 0.0",
    "IDailyTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "IDailyTrigger.Id 2 2 0 8 0 8",
    "IDailyTrigger.Id 2 4 0 9 0 8:1 24",
    "IDailyTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "IDailyTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "IDailyTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "IDailyTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "IDailyTrigger.StartBoundary 5 2 0 14 0 8",
    "IDailyTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "IDailyTrigger.EndBoundary 6 2 0 16 0 8",
    "IDailyTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "IDailyTrigger.Enabled 7 2 0 18 0 11",
    "IDailyTrigger.Enabled 7 4 0 19 0 11:1 24",
    "IDailyTrigger.DaysInterval 25 2 0 20 0 2",
    "IDailyTrigger.DaysInterval 25 4 0 21 0 2:1 24",
    "IDailyTrigger.RandomDelay 20 2 0 22 0 8",
    "IDailyTrigger.RandomDelay 20 4 0 23 0 8:1 24",
    "IWeeklyTrigger 4 10c0 26 1 0.0",
    "IWeeklyTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "IWeeklyTrigger.Id 2 2 0 8 0 8",
    "IWeeklyTrigger.Id 2 4 0 9 0 8:1 24",
    "IWeeklyTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "IWeeklyTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "IWeeklyTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "IWeeklyTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "IWeeklyTrigger.StartBoundary 5 2 0 14 0 8",
    "IWeeklyTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "IWeeklyTrigger.EndBoundary 6 2 0 16 0 8",
    "IWeeklyTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "IWeeklyTrigger.Enabled 7 2 0 18 0 11",
    "IWeeklyTrigger.Enabled 7 4 0 19 0 11:1 24",
    "IWeeklyTrigger.DaysOfWeek 25 2 0 20 0 2",
    "IWeeklyTrigger.DaysOfWeek 25 4 0 21 0 2:1 24",
    "IWeeklyTrigger.WeeksInterval 26 2 0 22 0 2",
    "IWeeklyTrigger.WeeksInterval 26 4 0 23 0 2:1 24",
    "IWeeklyTrigger.RandomDelay 20 2 0 24 0 8",
    "IWeeklyTrigger.RandomDelay 20 4 0 25 0 8:1 24",
    "IMonthlyTrigger 4 10c0 28 1 0.0",
    "IMonthlyTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "IMonthlyTrigger.Id 2 2 0 8 0 8",
    "IMonthlyTrigger.Id 2 4 0 9 0 8:1 24",
    "IMonthlyTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "IMonthlyTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "IMonthlyTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "IMonthlyTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "IMonthlyTrigger.StartBoundary 5 2 0 14 0 8",
    "IMonthlyTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "IMonthlyTrigger.EndBoundary 6 2 0 16 0 8",
    "IMonthlyTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "IMonthlyTrigger.Enabled 7 2 0 18 0 11",
    "IMonthlyTrigger.Enabled 7 4 0 19 0 11:1 24",
    "IMonthlyTrigger.DaysOfMonth 25 2 0 20 0 3",
    "IMonthlyTrigger.DaysOfMonth 25 4 0 21 0 3:1 24",
    "IMonthlyTrigger.MonthsOfYear 26 2 0 22 0 2",
    "IMonthlyTrigger.MonthsOfYear 26 4 0 23 0 2:1 24",
    "IMonthlyTrigger.RunOnLastDayOfMonth 27 2 0 24 0 11",
    "IMonthlyTrigger.RunOnLastDayOfMonth 27 4 0 25 0 11:1 24",
    "IMonthlyTrigger.RandomDelay 20 2 0 26 0 8",
    "IMonthlyTrigger.RandomDelay 20 4 0 27 0 8:1 24",
    "IMonthlyDOWTrigger 4 10c0 30 1 0.0",
    "IMonthlyDOWTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "IMonthlyDOWTrigger.Id 2 2 0 8 0 8",
    "IMonthlyDOWTrigger.Id 2 4 0 9 0 8:1 24",
    "IMonthlyDOWTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "IMonthlyDOWTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "IMonthlyDOWTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "IMonthlyDOWTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "IMonthlyDOWTrigger.StartBoundary 5 2 0 14 0 8",
    "IMonthlyDOWTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "IMonthlyDOWTrigger.EndBoundary 6 2 0 16 0 8",
    "IMonthlyDOWTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "IMonthlyDOWTrigger.Enabled 7 2 0 18 0 11",
    "IMonthlyDOWTrigger.Enabled 7 4 0 19 0 11:1 24",
    "IMonthlyDOWTrigger.DaysOfWeek 25 2 0 20 0 2",
    "IMonthlyDOWTrigger.DaysOfWeek 25 4 0 21 0 2:1 24",
    "IMonthlyDOWTrigger.WeeksOfMonth 26 2 0 22 0 2",
    "IMonthlyDOWTrigger.WeeksOfMonth 26 4 0 23 0 2:1 24",
    "IMonthlyDOWTrigger.MonthsOfYear 27 2 0 24 0 2",
    "IMonthlyDOWTrigger.MonthsOfYear 27 4 0 25 0 2:1 24",
    "IMonthlyDOWTrigger.RunOnLastWeekOfMonth 28 2 0 26 0 11",
    "IMonthlyDOWTrigger.RunOnLastWeekOfMonth 28 4 0 27 0 11:1 24",
    "IMonthlyDOWTrigger.RandomDelay 20 2 0 28 0 8",
    "IMonthlyDOWTrigger.RandomDelay 20 4 0 29 0 8:1 24",
    "IBootTrigger 4 10c0 22 1 0.0",
    "IBootTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "IBootTrigger.Id 2 2 0 8 0 8",
    "IBootTrigger.Id 2 4 0 9 0 8:1 24",
    "IBootTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "IBootTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "IBootTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "IBootTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "IBootTrigger.StartBoundary 5 2 0 14 0 8",
    "IBootTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "IBootTrigger.EndBoundary 6 2 0 16 0 8",
    "IBootTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "IBootTrigger.Enabled 7 2 0 18 0 11",
    "IBootTrigger.Enabled 7 4 0 19 0 11:1 24",
    "IBootTrigger.Delay 20 2 0 20 0 8",
    "IBootTrigger.Delay 20 4 0 21 0 8:1 24",
    "IRegistrationTrigger 4 10c0 22 1 0.0",
    "IRegistrationTrigger.Type 1 2 0 7 0 _TASK_TRIGGER_TYPE2",
    "IRegistrationTrigger.Id 2 2 0 8 0 8",
    "IRegistrationTrigger.Id 2 4 0 9 0 8:1 24",
    "IRegistrationTrigger.Repetition 3 2 0 10 0 *IRepetitionPattern",
    "IRegistrationTrigger.Repetition 3 4 0 11 0 *IRepetitionPattern:1 24",
    "IRegistrationTrigger.ExecutionTimeLimit 4 2 0 12 0 8",
    "IRegistrationTrigger.ExecutionTimeLimit 4 4 0 13 0 8:1 24",
    "IRegistrationTrigger.StartBoundary 5 2 0 14 0 8",
    "IRegistrationTrigger.StartBoundary 5 4 0 15 0 8:1 24",
    "IRegistrationTrigger.EndBoundary 6 2 0 16 0 8",
    "IRegistrationTrigger.EndBoundary 6 4 0 17 0 8:1 24",
    "IRegistrationTrigger.Enabled 7 2 0 18 0 11",
    "IRegistrationTrigger.Enabled 7 4 0 19 0 11:1 24",
    "IRegistrationTrigger.Delay 20 2 0 20 0 8",
    "IRegistrationTrigger.Delay 20 4 0 21 0 8:1 24",
    "IRepetitionPattern 4 10c0 13 1 0.0",
    "IRepetitionPattern.Interval 1 2 0 7 0 8",
    "IRepetitionPattern.Interval 1 4 0 8 0 8:1 24",
    "IRepetitionPattern.Duration 2 2 0 9 0 8",
    "IRepetitionPattern.Duration 2 4 0 10 0 8:1 24",
    "IRepetitionPattern.StopAtDurationEnd 3 2 0 11 0 11",
    "IRepetitionPattern.StopAtDurationEnd 3 4 0 12 0 11:1 24",
    "IAction 4 10c0 10 1 0.0",
    "IAction.Id 1 2 0 7 0 8",
    "IAction.Id 1 4 0 8 0 8:1 24",
    "IAction.Type 2 2 0 9 0 _TASK_ACTION_TYPE",
    "IActionCollection 4 10c0 17 1 0.0",
    "IActionCollection.Count 1 2 0 7 0 3",
    "IActionCollection.Item 0 2 0 8 0 3:1 *IAction",
    "IActionCollection._NewEnum -4 2 0 9 0 13",
    "IActionCollection.XmlText 2 2 0 10 0 8",
    "IActionCollection.XmlText 2 4 0 11 0 8:1 24",
    "IActionCollection.Create 3 1 0 12 0 _TASK_ACTION_TYPE:1 *IAction",
    "IActionCollection.Remove 4 1 0 13 0 12:1 24",
    "IActionCollection.Clear 5 1 0 14 0 24",
    "IActionCollection.Context 6 2 0 15 0 8",
    "IActionCollection.Context 6 4 0 16 0 8:1 24",
    "IExecAction 4 10c0 16 1 0.0",
    "IExecAction.Id 1 2 0 7 0 8",
    "IExecAction.Id 1 4 0 8 0 8:1 24",
    "IExecAction.Type 2 2 0 9 0 _TASK_ACTION_TYPE",
    "IExecAction.Path 10 2 0 10 0 8",
    "IExecAction.Path 10 4 0 11 0 8:1 24",
    "IExecAction.Arguments 11 2 0 12 0 8",
    "IExecAction.Arguments 11 4 0 13 0 8:1 24",
    "IExecAction.WorkingDirectory 12 2 0 14 0 8",
    "IExecAction.WorkingDirectory 12 4 0 15 0 8:1 24",
    "INetworkSettings 4 10c0 11 1 0.0",
    "INetworkSettings.Name 1 2 0 7 0 8",
    "INetworkSettings.Name 1 4 0 8 0 8:1 24",
    "INetworkSettings.Id 2 2 0 9 0 8",
    "INetworkSettings.Id 2 4 0 10 0 8:1 24",
    "IPrincipal 4 10c0 19 1 0.0",
    "IPrincipal.Id 1 2 0 7 0 8",
    "IPrincipal.Id 1 4 0 8 0 8:1 24",
    "IPrincipal.DisplayName 2 2 0 9 0 8",
    "IPrincipal.DisplayName 2 4 0 10 0 8:1 24",
    "IPrincipal.UserId 3 2 0 11 0 8",
    "IPrincipal.UserId 3 4 0 12 0 8:1 24",
    "IPrincipal.LogonType 4 2 0 13 0 _TASK_LOGON_TYPE",
    "IPrincipal.LogonType 4 4 0 14 0 _TASK_LOGON_TYPE:1 24",
    "IPrincipal.GroupId 5 2 0 15 0 8",
    "IPrincipal.GroupId 5 4 0 16 0 8:1 24",
    "IPrincipal.RunLevel 6 2 0 17 0 _TASK_RUNLEVEL",
    "IPrincipal.RunLevel 6 4 0 18 0 _TASK_RUNLEVEL:1 24",
    "service 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "definition 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "info 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "principal 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "settings 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "idle settings 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "network settings 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "actions 0 1 8002000b 0 80020006/-1 0/1 80020006/-1 80020003/0 80020003/0",
    "exec 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "triggers 0 1 8002000b 0 80020006/-1 0/1 80020006/-1 80020003/0 80020003/0",
    "event 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "time 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "daily 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "weekly 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "monthly 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "monthlydow 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "idle 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "registration 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "boot 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "logon 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "session 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "repetition 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "folder 0 1 8002000b 0 80020006/-1 80020006/-1 80020006/-1 80020003/0 80020003/0",
    "folders 0 1 8002000b 0 80020006/-1 0/1610743808 80020006/-1 80020003/0 80020003/0",
    "tasks 0 1 8002000b 0 80020006/-1 0/1610743808 80020006/-1 80020003/0 80020003/0",
    "children 1 1 1 1",
    "service Connected 0/11/-1",
    "service Connected 80020003/0",
    "service Connected 0/11/-1",
    "service HighestVersion 80070057/0",
    "service GetFolder 8002000e/0",
    "GetFolder 0 9",
    "folder Path 0/8/\\",
    "info Author 0/0",
    "info author 0/8/somebody",
    "info Author 0/0",
    "info Author 0/8/42",
    "settings Hidden 0/0",
    "settings Hidden 0/11/-1",
    "settings Priority 0/3/7",
    "Create 0 9",
    "trigger DaysInterval 0/2",
    "trigger Type 0/3/2",
    "triggers Count 0/3/12",
};

/* TODO: ITaskSettings2, ITaskSettings3, IExecAction2 and IPrincipal2, which Windows also implements */
static char Text[2048];
static ULONG Line;

static
VOID
Add(
    _In_ PCSTR Format,
    ...)
{
    size_t Length = strlen(Text);
    va_list Args;

    va_start(Args, Format);
    _vsnprintf(Text + Length, sizeof(Text) - Length - 1, Format, Args);
    va_end(Args);
}

static
VOID
Check(VOID)
{
    PCSTR Want = Line < _countof(Expected) ? Expected[Line] : "(nothing)";

    ok(!strcmp(Text, Want), "line %lu:\n    got  %s\n    want %s\n", Line, Text, Want);
    Line++;
    Text[0] = 0;
}

static
VOID
AddType(
    _In_ ITypeInfo *Info,
    _In_ const TYPEDESC *Type)
{
    if (Type->vt == VT_PTR || Type->vt == VT_SAFEARRAY)
    {
        Add(Type->vt == VT_PTR ? "*" : "[]");
        AddType(Info, Type->lptdesc);
    }
    else if (Type->vt == VT_USERDEFINED)
    {
        ITypeInfo *Referenced;
        BSTR Name = NULL;

        if (SUCCEEDED(ITypeInfo_GetRefTypeInfo(Info, Type->hreftype, &Referenced)))
        {
            ITypeInfo_GetDocumentation(Referenced, MEMBERID_NIL, &Name, NULL, NULL, NULL);
            ITypeInfo_Release(Referenced);
        }
        Add("%ls", Name ? Name : L"?");
        SysFreeString(Name);
    }
    else
    {
        Add("%u", Type->vt);
    }
}

static
VOID
TestInterface(
    _In_ ITypeLib *Library,
    _In_ REFIID Guid)
{
    ITypeInfo *Info = NULL;
    TYPEATTR *Attributes;
    BSTR Name = NULL;
    HRESULT Result;
    UINT i;

    Result = ITypeLib_GetTypeInfoOfGuid(Library, Guid, &Info);
    ok(Result == S_OK, "%08lx: 0x%08lx\n", Guid->Data1, Result);
    if (Result != S_OK || ITypeInfo_GetTypeAttr(Info, &Attributes) != S_OK)
        return;
    ITypeInfo_GetDocumentation(Info, MEMBERID_NIL, &Name, NULL, NULL, NULL);
    Add("%ls %d %x %u %u %u.%u", Name, Attributes->typekind, Attributes->wTypeFlags, Attributes->cFuncs, Attributes->cImplTypes, Attributes->wMajorVerNum, Attributes->wMinorVerNum);
    Check();
    for (i = 0; i < Attributes->cFuncs; i++)
    {
        FUNCDESC *Function;
        BSTR Member = NULL;
        SHORT j;

        if (ITypeInfo_GetFuncDesc(Info, i, &Function) != S_OK)
            continue;
        if ((ULONG)Function->memid >= 0x60000000 && (ULONG)Function->memid < 0x60020000)
        {
            ITypeInfo_ReleaseFuncDesc(Info, Function);
            continue;
        }
        ITypeInfo_GetDocumentation(Info, Function->memid, &Member, NULL, NULL, NULL);
        Add("%ls.%ls %ld %d %x %d %d ", Name, Member ? Member : L"?", Function->memid, Function->invkind, Function->wFuncFlags, Function->oVft / (int)sizeof(void *), Function->cParamsOpt);
        for (j = 0; j < Function->cParams; j++)
        {
            AddType(Info, &Function->lprgelemdescParam[j].tdesc);
            Add(":%x ", Function->lprgelemdescParam[j].paramdesc.wParamFlags);
        }
        AddType(Info, &Function->elemdescFunc.tdesc);
        Check();
        SysFreeString(Member);
        ITypeInfo_ReleaseFuncDesc(Info, Function);
    }
    SysFreeString(Name);
    ITypeInfo_ReleaseTypeAttr(Info, Attributes);
    ITypeInfo_Release(Info);
}

static
VOID
TestLibrary(
    _In_ ITaskService *Service)
{
    static const IID *const Interfaces[] =
    {
        &IID_ITaskService, &IID_IRegisteredTask, &IID_IRegisteredTaskCollection, &IID_IRegistrationInfo, &IID_ITaskFolder,
        &IID_ITaskFolderCollection, &IID_ITaskDefinition, &IID_ITaskSettings, &IID_IIdleSettings, &IID_IRunningTask,
        &IID_IRunningTaskCollection, &IID_ITaskNamedValuePair, &IID_ITaskNamedValueCollection, &IID_ITrigger,
        &IID_ITriggerCollection, &IID_IIdleTrigger, &IID_ILogonTrigger, &IID_ISessionStateChangeTrigger, &IID_IEventTrigger,
        &IID_ITimeTrigger, &IID_IDailyTrigger, &IID_IWeeklyTrigger, &IID_IMonthlyTrigger, &IID_IMonthlyDOWTrigger,
        &IID_IBootTrigger, &IID_IRegistrationTrigger, &IID_IRepetitionPattern, &IID_IAction, &IID_IActionCollection,
        &IID_IExecAction, &IID_INetworkSettings, &IID_IPrincipal,
    };
    ITypeLib *Library = NULL;
    ITypeInfo *Info = NULL;
    TLIBATTR *Attributes;
    HRESULT Result;
    UINT Index;
    ULONG i;

    Result = ITaskService_GetTypeInfo(Service, 0, LOCALE_USER_DEFAULT, &Info);
    ok(Result == S_OK, "0x%08lx\n", Result);
    if (Result != S_OK)
        return;
    Result = ITypeInfo_GetContainingTypeLib(Info, &Library, &Index);
    ok(Result == S_OK, "0x%08lx\n", Result);
    ITypeInfo_Release(Info);
    if (Result != S_OK)
        return;
    if (ITypeLib_GetLibAttr(Library, &Attributes) == S_OK)
    {
        BSTR Name = NULL;

        ITypeLib_GetDocumentation(Library, -1, &Name, NULL, NULL, NULL);
        Add("library %ls %08lx %lx %u.%u %x", Name, Attributes->guid.Data1, Attributes->lcid, Attributes->wMajorVerNum, Attributes->wMinorVerNum, Attributes->wLibFlags);
        SysFreeString(Name);
        Check();
        ITypeLib_ReleaseTLibAttr(Library, Attributes);
    }
    for (i = 0; i < _countof(Interfaces); i++)
        TestInterface(Library, Interfaces[i]);
    ITypeLib_Release(Library);
}

static
VOID
AddValue(
    _In_ HRESULT Result,
    _In_ VARIANT *Value)
{
    Add(" %lx/%u", Result, V_VT(Value));
    if (V_VT(Value) == VT_BSTR)
        Add("/%ls", V_BSTR(Value) ? V_BSTR(Value) : L"(null)");
    else if (V_VT(Value) == VT_I4 || V_VT(Value) == VT_BOOL)
        Add("/%ld", V_VT(Value) == VT_I4 ? V_I4(Value) : V_BOOL(Value));
    VariantClear(Value);
}

static
VOID
TestObject(
    _In_ PCSTR Name,
    _In_ IUnknown *Object,
    _In_opt_ REFIID Type)
{
    static WCHAR Unknown[] = L"NoSuchMember", LowerCount[] = L"cOUNT";
    LPOLESTR Names[2] = { Unknown, LowerCount };
    DISPPARAMS None = { NULL, NULL, 0, 0 };
    IDispatch *Dispatch = NULL;
    ITypeInfo *Info = NULL, *Other = (ITypeInfo *)0xdead;
    TYPEATTR *Attributes;
    DISPID Ids[2] = { 7, 7 };
    UINT Count = 77;
    VARIANT Value;
    HRESULT Result;

    if (!Object)
    {
        skip("%s: no object\n", Name);
        return;
    }
    Result = IUnknown_QueryInterface(Object, &IID_IDispatch, (void **)&Dispatch);
    ok(Result == S_OK, "%s: 0x%08lx\n", Name, Result);
    if (Result != S_OK)
        return;

    Result = IDispatch_GetTypeInfoCount(Dispatch, &Count);
    Add("%s %lx %u", Name, Result, Count);
    Result = IDispatch_GetTypeInfo(Dispatch, 1, LOCALE_USER_DEFAULT, &Other);
    Add(" %lx", Result);
    if (Result == S_OK && Other && Other != (ITypeInfo *)0xdead)
        ITypeInfo_Release(Other);
    Result = IDispatch_GetTypeInfo(Dispatch, 0, LOCALE_USER_DEFAULT, &Info);
    Add(" %lx", Result);
    Result = IDispatch_GetIDsOfNames(Dispatch, &IID_NULL, Names, 1, LOCALE_USER_DEFAULT, Ids);
    Add(" %lx/%ld", Result, Ids[0]);
    Result = IDispatch_GetIDsOfNames(Dispatch, &IID_NULL, &Names[1], 1, LOCALE_USER_DEFAULT, Ids);
    Add(" %lx/%ld", Result, Ids[0]);
    Ids[0] = 7;
    Result = IDispatch_GetIDsOfNames(Dispatch, &IID_IUnknown, Names, 1, LOCALE_USER_DEFAULT, Ids);
    Add(" %lx/%ld", Result, Ids[0]);
    VariantInit(&Value);
    Result = IDispatch_Invoke(Dispatch, 12345, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &None, &Value, NULL, NULL);
    AddValue(Result, &Value);
    Result = IDispatch_Invoke(Dispatch, 12345, &IID_IUnknown, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &None, &Value, NULL, NULL);
    AddValue(Result, &Value);
    Check();

    if (Info && Type && ITypeInfo_GetTypeAttr(Info, &Attributes) == S_OK)
    {
        ok(IsEqualGUID(&Attributes->guid, Type), "%s: type %08lx\n", Name, Attributes->guid.Data1);
        ITypeInfo_ReleaseTypeAttr(Info, Attributes);
    }
    if (Info)
        ITypeInfo_Release(Info);
    IDispatch_Release(Dispatch);
}

static
HRESULT
Call(
    _In_ IUnknown *Object,
    _In_ PCWSTR Name,
    _In_ WORD Flags,
    _In_opt_ VARIANT *Argument,
    _Out_ VARIANT *Value)
{
    DISPID Id, Put = DISPID_PROPERTYPUT;
    DISPPARAMS Parameters = { Argument, Flags == DISPATCH_PROPERTYPUT ? &Put : NULL, Argument ? 1 : 0, Flags == DISPATCH_PROPERTYPUT ? 1 : 0 };
    LPOLESTR Lookup = (LPOLESTR)Name;
    IDispatch *Dispatch;
    HRESULT Result;

    VariantInit(Value);
    Result = IUnknown_QueryInterface(Object, &IID_IDispatch, (void **)&Dispatch);
    if (Result != S_OK)
        return Result;
    Result = IDispatch_GetIDsOfNames(Dispatch, &IID_NULL, &Lookup, 1, LOCALE_USER_DEFAULT, &Id);
    if (Result == S_OK)
        Result = IDispatch_Invoke(Dispatch, Id, &IID_NULL, LOCALE_USER_DEFAULT, Flags, &Parameters, Flags == DISPATCH_PROPERTYPUT ? NULL : Value, NULL, NULL);
    IDispatch_Release(Dispatch);
    return Result;
}

static
VOID
TestCall(
    _In_ PCSTR Label,
    _In_ IUnknown *Object,
    _In_ PCWSTR Name,
    _In_ WORD Flags,
    _In_opt_ VARIANT *Argument)
{
    VARIANT Value;
    HRESULT Result = Call(Object, Name, Flags, Argument, &Value);

    Add("%s %ls", Label, Name);
    AddValue(Result, &Value);
    Check();
}

static
IUnknown *
Child(
    _In_opt_ IUnknown *Object,
    _In_ PCWSTR Name)
{
    VARIANT Value;

    if (!Object || Call(Object, Name, DISPATCH_PROPERTYGET, NULL, &Value) != S_OK || V_VT(&Value) != VT_DISPATCH)
        return NULL;
    return (IUnknown *)V_DISPATCH(&Value);
}

static
VOID
TestCalls(
    _In_ ITaskService *Service,
    _In_ ITaskDefinition *Definition)
{
    IUnknown *Info = Child((IUnknown *)Definition, L"RegistrationInfo");
    IUnknown *Settings = Child((IUnknown *)Definition, L"Settings");
    IUnknown *Triggers = Child((IUnknown *)Definition, L"Triggers");
    IUnknown *Actions = Child((IUnknown *)Definition, L"Actions");
    VARIANT Argument, Value;
    HRESULT Result;

    Add("children %d %d %d %d", !!Info, !!Settings, !!Triggers, !!Actions);
    Check();
    TestCall("service", (IUnknown *)Service, L"Connected", DISPATCH_PROPERTYGET, NULL);
    TestCall("service", (IUnknown *)Service, L"Connected", DISPATCH_METHOD, NULL);
    TestCall("service", (IUnknown *)Service, L"Connected", DISPATCH_METHOD | DISPATCH_PROPERTYGET, NULL);
    TestCall("service", (IUnknown *)Service, L"HighestVersion", DISPATCH_PROPERTYPUT, NULL);
    TestCall("service", (IUnknown *)Service, L"GetFolder", DISPATCH_METHOD, NULL);
    V_VT(&Argument) = VT_BSTR;
    V_BSTR(&Argument) = SysAllocString(L"\\");
    Result = Call((IUnknown *)Service, L"GetFolder", DISPATCH_METHOD, &Argument, &Value);
    Add("GetFolder %lx %u", Result, V_VT(&Value));
    Check();
    if (Result == S_OK)
        TestCall("folder", (IUnknown *)V_DISPATCH(&Value), L"Path", DISPATCH_PROPERTYGET, NULL);
    VariantClear(&Value);
    VariantClear(&Argument);
    if (Info)
    {
        V_VT(&Argument) = VT_BSTR;
        V_BSTR(&Argument) = SysAllocString(L"somebody");
        TestCall("info", Info, L"Author", DISPATCH_PROPERTYPUT, &Argument);
        TestCall("info", Info, L"author", DISPATCH_PROPERTYGET, NULL);
        VariantClear(&Argument);
        V_VT(&Argument) = VT_I4;
        V_I4(&Argument) = 42;
        TestCall("info", Info, L"Author", DISPATCH_PROPERTYPUT, &Argument);
        TestCall("info", Info, L"Author", DISPATCH_PROPERTYGET, NULL);
        IUnknown_Release(Info);
    }
    if (Settings)
    {
        V_VT(&Argument) = VT_I4;
        V_I4(&Argument) = 1;
        TestCall("settings", Settings, L"Hidden", DISPATCH_PROPERTYPUT, &Argument);
        TestCall("settings", Settings, L"Hidden", DISPATCH_PROPERTYGET, NULL);
        TestCall("settings", Settings, L"Priority", DISPATCH_PROPERTYGET, NULL);
        IUnknown_Release(Settings);
    }
    if (Triggers)
    {
        V_VT(&Argument) = VT_I4;
        V_I4(&Argument) = TASK_TRIGGER_DAILY;
        Result = Call(Triggers, L"Create", DISPATCH_METHOD, &Argument, &Value);
        Add("Create %lx %u", Result, V_VT(&Value));
        Check();
        if (Result == S_OK)
        {
            TestCall("trigger", (IUnknown *)V_DISPATCH(&Value), L"DaysInterval", DISPATCH_PROPERTYGET, NULL);
            TestCall("trigger", (IUnknown *)V_DISPATCH(&Value), L"Type", DISPATCH_PROPERTYGET, NULL);
        }
        VariantClear(&Value);
        TestCall("triggers", Triggers, L"Count", DISPATCH_PROPERTYGET, NULL);
        IUnknown_Release(Triggers);
    }
    if (Actions)
        IUnknown_Release(Actions);
}

START_TEST(Dispatch)
{
    static const struct { PCSTR Name; TASK_TRIGGER_TYPE2 Type; const IID *Guid; } Kinds[] =
    {
        { "event", TASK_TRIGGER_EVENT, &IID_IEventTrigger }, { "time", TASK_TRIGGER_TIME, &IID_ITimeTrigger }, { "daily", TASK_TRIGGER_DAILY, &IID_IDailyTrigger },
        { "weekly", TASK_TRIGGER_WEEKLY, &IID_IWeeklyTrigger }, { "monthly", TASK_TRIGGER_MONTHLY, &IID_IMonthlyTrigger }, { "monthlydow", TASK_TRIGGER_MONTHLYDOW, &IID_IMonthlyDOWTrigger },
        { "idle", TASK_TRIGGER_IDLE, &IID_IIdleTrigger }, { "registration", TASK_TRIGGER_REGISTRATION, &IID_IRegistrationTrigger }, { "boot", TASK_TRIGGER_BOOT, &IID_IBootTrigger },
        { "logon", TASK_TRIGGER_LOGON, &IID_ILogonTrigger }, { "session", TASK_TRIGGER_SESSION_STATE_CHANGE, &IID_ISessionStateChangeTrigger },
    };
    IRepetitionPattern *Repetition = NULL;
    INetworkSettings *Network = NULL;
    IRegistrationInfo *Info = NULL;
    ITriggerCollection *Triggers = NULL;
    IActionCollection *Actions = NULL;
    ITaskFolderCollection *Folders = NULL;
    IRegisteredTaskCollection *Tasks = NULL;
    ITaskDefinition *Definition = NULL;
    ITaskSettings *Settings = NULL;
    IIdleSettings *Idle = NULL;
    IPrincipal *Principal = NULL;
    ITaskService *Service = NULL;
    ITaskFolder *Folder = NULL;
    IAction *Action = NULL;
    VARIANT Empty;
    HRESULT Result;
    BSTR Root;
    ULONG i;

    CoInitialize(NULL);
    Result = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&Service);
    ok(Result == S_OK, "0x%08lx\n", Result);
    if (Result != S_OK)
        return;
    VariantInit(&Empty);
    Result = ITaskService_Connect(Service, Empty, Empty, Empty, Empty);
    ok(Result == S_OK, "0x%08lx\n", Result);
    Result = ITaskService_NewTask(Service, 0, &Definition);
    ok(Result == S_OK, "0x%08lx\n", Result);
    if (Result != S_OK)
        return;

    TestLibrary(Service);
    TestObject("service", (IUnknown *)Service, &IID_ITaskService);
    TestObject("definition", (IUnknown *)Definition, &IID_ITaskDefinition);
    ITaskDefinition_get_RegistrationInfo(Definition, &Info);
    TestObject("info", (IUnknown *)Info, &IID_IRegistrationInfo);
    ITaskDefinition_get_Principal(Definition, &Principal);
    TestObject("principal", (IUnknown *)Principal, &IID_IPrincipal);
    ITaskDefinition_get_Settings(Definition, &Settings);
    TestObject("settings", (IUnknown *)Settings, NULL);
    if (Settings)
    {
        ITaskSettings_get_IdleSettings(Settings, &Idle);
        ITaskSettings_get_NetworkSettings(Settings, &Network);
    }
    TestObject("idle settings", (IUnknown *)Idle, &IID_IIdleSettings);
    TestObject("network settings", (IUnknown *)Network, &IID_INetworkSettings);
    ITaskDefinition_get_Actions(Definition, &Actions);
    TestObject("actions", (IUnknown *)Actions, &IID_IActionCollection);
    if (Actions)
        IActionCollection_Create(Actions, TASK_ACTION_EXEC, &Action);
    TestObject("exec", (IUnknown *)Action, NULL);
    ITaskDefinition_get_Triggers(Definition, &Triggers);
    TestObject("triggers", (IUnknown *)Triggers, &IID_ITriggerCollection);
    for (i = 0; Triggers && i < _countof(Kinds); i++)
    {
        ITrigger *Trigger = NULL;

        Result = ITriggerCollection_Create(Triggers, Kinds[i].Type, &Trigger);
        ok(Result == S_OK, "%s: 0x%08lx\n", Kinds[i].Name, Result);
        TestObject(Kinds[i].Name, (IUnknown *)Trigger, Kinds[i].Guid);
        if (Trigger && !Repetition)
            ITrigger_get_Repetition(Trigger, &Repetition);
        if (Trigger)
            ITrigger_Release(Trigger);
    }
    TestObject("repetition", (IUnknown *)Repetition, &IID_IRepetitionPattern);
    Root = SysAllocString(L"\\");
    Result = ITaskService_GetFolder(Service, Root, &Folder);
    ok(Result == S_OK, "0x%08lx\n", Result);
    TestObject("folder", (IUnknown *)Folder, &IID_ITaskFolder);
    if (Folder)
    {
        ITaskFolder_GetFolders(Folder, 0, &Folders);
        ITaskFolder_GetTasks(Folder, 0, &Tasks);
    }
    TestObject("folders", (IUnknown *)Folders, &IID_ITaskFolderCollection);
    TestObject("tasks", (IUnknown *)Tasks, &IID_IRegisteredTaskCollection);
    TestCalls(Service, Definition);
    ok(Line == _countof(Expected), "%lu lines, %u expected\n", Line, (unsigned)_countof(Expected));

    SysFreeString(Root);
    if (Tasks) IRegisteredTaskCollection_Release(Tasks);
    if (Folders) ITaskFolderCollection_Release(Folders);
    if (Folder) ITaskFolder_Release(Folder);
    if (Repetition) IRepetitionPattern_Release(Repetition);
    if (Triggers) ITriggerCollection_Release(Triggers);
    if (Action) IAction_Release(Action);
    if (Actions) IActionCollection_Release(Actions);
    if (Network) INetworkSettings_Release(Network);
    if (Idle) IIdleSettings_Release(Idle);
    if (Settings) ITaskSettings_Release(Settings);
    if (Principal) IPrincipal_Release(Principal);
    if (Info) IRegistrationInfo_Release(Info);
    ITaskDefinition_Release(Definition);
    ITaskService_Release(Service);
    CoUninitialize();
}
