/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-token process creation and lifetime management for Linux exec
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winioctl.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include "../include/lxioctl.h"
#include "../include/lxlaunch.h"
#include "../include/lxinterop.h"
#include "../include/lxformat.h"

typedef struct _LX_CHILD_JOB
{
    HANDLE Job, Process, Cancel;
    ULONG64 Id;
} LX_CHILD_JOB;

typedef struct _LX_COMMAND
{
    WCHAR Application[4096];
    WCHAR Directory[4096];
    WCHAR Line[32767];
    WCHAR Arg[32767];
} LX_COMMAND;

static BOOL
LxUserToken(VOID)
{
    BYTE User[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD Size;

    return GetTokenInformation(GetCurrentProcessToken(), TokenUser, User, sizeof(User), &Size) &&
           !IsWellKnownSid(((PTOKEN_USER)User)->User.Sid, WinLocalSystemSid);
}

static ULONG
LxCommandLine(LX_PACKET *Packet, LX_COMMAND *Command)
{
    PCSTR Arg = Packet->Data + Packet->Maps;
    SIZE_T Used = 0, Length;
    ULONG i;
    PCWSTR Extension, Base;
    BOOL Batch, Cmd;

    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Packet->Application, -1, Command->Application, 4096) ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Packet->Directory, -1, Command->Directory, 4096))
        return EINVAL;
    Base = wcsrchr(Command->Application, '\\');
    if (!Base || !Base[1] || Command->Application[1] != ':' || Command->Application[2] != '\\')
        return ENOEXEC;
    Base++;
    Extension = wcsrchr(Base, '.');
    Batch = Extension && (!_wcsicmp(Extension, L".bat") || !_wcsicmp(Extension, L".cmd"));
    Cmd = !_wcsicmp(Base, L"cmd.exe");
    if (Batch)
    {
        UINT Size;
        if (!LxBatchSafe(Command->Application))
            return EINVAL;
        wcscpy(Command->Line, L"cmd.exe /d /c ");
        wcscat(Command->Line, Command->Application);
        Used = wcslen(Command->Line);
        Size = GetSystemDirectoryW(Command->Application, 4096);
        if (!Size || Size >= 4087)
            return ENOENT;
        wcscat(Command->Application, L"\\cmd.exe");
    }
    for (i = 0; i < Packet->ArgCount; i++, Arg += strlen(Arg) + 1)
    {
        if (!i && Batch)
            continue;
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, Arg, -1, Command->Arg, 32767))
            return GetLastError() == ERROR_INSUFFICIENT_BUFFER ? E2BIG : EINVAL;
        if (Used >= 32766)
            return E2BIG;
        if (i)
            Command->Line[Used++] = ' ';
        if (!i)
        {
            PCWSTR Name = Command->Arg;
            if (wcschr(Name, '"'))
                return EINVAL;
            Length = wcslen(Name);
            if (Length > 32764)
                return E2BIG;
            Command->Line[Used++] = '"';
            memcpy(Command->Line + Used, Name, Length * sizeof(WCHAR));
            Used += Length;
            Command->Line[Used++] = '"';
            Command->Line[Used] = 0;
        }
        else if (Batch || Cmd)
        {
            if (!LxBatchSafe(Command->Arg))
                return EINVAL;
            Length = wcslen(Command->Arg);
            if (Length >= 32767 - Used)
                return E2BIG;
            memcpy(Command->Line + Used, Command->Arg, (Length + 1) * sizeof(WCHAR));
            Used += Length;
        }
        else if (!LxQuote(Command->Line, 32767, &Used, Command->Arg))
            return E2BIG;
    }
    return 0;
}

static ULONG
LxCreateChild(LX_PACKET *Packet, LX_TAKE *Take, LX_CHILD_JOB *Child, PROCESS_INFORMATION *Process)
{
    LX_COMMAND *Command = malloc(sizeof(*Command));
    PWSTR Environment;
    STARTUPINFOEXW Start = {0};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = {0};
    SIZE_T Size = 0;
    ULONG Error = Command ? LxCommandLine(Packet, Command) : ENOMEM;
    BOOL Initialized;

    if (Error)
    {
        free(Command);
        return Error;
    }
    Error = EACCES;
    Environment = LxWindowsEnvironment(Packet);
    Child->Job = CreateJobObjectW(NULL, NULL);
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    /* TODO: Attach a pseudoconsole for children that need native console APIs. */
    Start.StartupInfo.cb = sizeof(Start);
    Start.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    Start.StartupInfo.hStdInput = Take->Streams[0];
    Start.StartupInfo.hStdOutput = Take->Streams[1];
    Start.StartupInfo.hStdError = Take->Streams[2];
    InitializeProcThreadAttributeList(NULL, 2, 0, &Size);
    Start.lpAttributeList = Size ? malloc(Size) : NULL;
    Initialized = Start.lpAttributeList && InitializeProcThreadAttributeList(Start.lpAttributeList, 2, 0, &Size);
    if (Environment && Child->Job && Initialized && LxUserToken() &&
        SetInformationJobObject(Child->Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)) &&
        UpdateProcThreadAttribute(Start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                  (PVOID)Take->Streams, sizeof(Take->Streams), NULL, NULL) &&
        UpdateProcThreadAttribute(Start.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                  (PVOID)&Child->Job, sizeof(Child->Job), NULL, NULL) &&
        WaitForSingleObject(Take->Cancel, 0) == WAIT_TIMEOUT)
    {
        if (CreateProcessW(Command->Application, Command->Line, NULL, NULL, TRUE,
                           EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED | CREATE_NO_WINDOW,
                           Environment, Command->Directory[0] ? Command->Directory : NULL, &Start.StartupInfo, Process))
        {
            Child->Process = Process->hProcess;
            Error = 0;
        }
        else
        {
            switch (GetLastError())
            {
                case ERROR_FILE_NOT_FOUND:
                case ERROR_PATH_NOT_FOUND: Error = ENOENT; break;
                case ERROR_BAD_EXE_FORMAT: Error = ENOEXEC; break;
                case ERROR_FILENAME_EXCED_RANGE: Error = E2BIG; break;
                case ERROR_NOT_ENOUGH_MEMORY: Error = ENOMEM; break;
                default: Error = EACCES; break;
            }
        }
    }
    if (Initialized)
        DeleteProcThreadAttributeList(Start.lpAttributeList);
    free(Start.lpAttributeList);
    if (Environment)
        RtlDestroyEnvironment(Environment);
    free(Command);
    return Error;
}

static BOOL
LxReply(LX_BROKER *Broker, ULONG64 Id, BOOL Started, DWORD Result)
{
    LX_REPLY Reply = {Id, Started, Result};
    DWORD Returned;
    return DeviceIoControl(Broker->Device, IOCTL_LX_REPLY, &Reply, sizeof(Reply), NULL, 0, &Returned, NULL);
}

static VOID
LxCloseChild(LX_CHILD_JOB *Child)
{
    if (Child->Job)
        CloseHandle(Child->Job);
    if (Child->Process)
        CloseHandle(Child->Process);
    if (Child->Cancel)
        CloseHandle(Child->Cancel);
    ZeroMemory(Child, sizeof(*Child));
}

static BOOL
LxTakeChild(LX_BROKER *Broker, LX_CHILD_JOB *Child, LX_PACKET *Packet)
{
    SECURITY_ATTRIBUTES Attr = {sizeof(Attr), NULL, TRUE};
    LX_TAKE Take = {0};
    PROCESS_INFORMATION Process = {0};
    ULONG i, Error, Offset = FIELD_OFFSET(LX_PACKET, Data);
    DWORD Size;
    BOOL Ok = TRUE;

    Take.Cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
    Child->Cancel = Take.Cancel;
    for (i = 0; i < 3; i++)
    {
        Take.Streams[i] = CreateFileW(LX_USER_STREAM_NAME, i ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                      &Attr, OPEN_EXISTING, 0, NULL);
        if (Take.Streams[i] == INVALID_HANDLE_VALUE)
            break;
    }
    if (i != 3 || !Take.Cancel)
        Ok = FALSE;
    else if (!DeviceIoControl(Broker->Device, IOCTL_LX_TAKE, &Take, sizeof(Take), Packet, LX_PACKET_LIMIT, &Size, NULL))
        Ok = GetLastError() == ERROR_NO_MORE_ITEMS;
    else if (Size < Offset || !Packet->Id || !Packet->ArgCount ||
             !LxRange(Size, Offset, Packet->Maps) || !LxRange(Size, Offset + Packet->Maps, Packet->Args) ||
             Size - Offset - Packet->Maps - Packet->Args != Packet->Env ||
             !LxPacked(Packet->Data + Packet->Maps, Packet->Args, Packet->ArgCount) ||
             !LxPacked(Packet->Data + Packet->Maps + Packet->Args, Packet->Env, Packet->EnvCount) ||
             !memchr(Packet->Application, 0, sizeof(Packet->Application)) || !memchr(Packet->Directory, 0, sizeof(Packet->Directory)))
        Ok = FALSE;
    else
    {
        Child->Id = Packet->Id;
        Error = LxCreateChild(Packet, &Take, Child, &Process);
        if (!LxReply(Broker, Child->Id, TRUE, Error) || Error)
            LxCloseChild(Child);
        else if (ResumeThread(Process.hThread) == (DWORD)-1)
        {
            LxReply(Broker, Child->Id, FALSE, 127);
            LxCloseChild(Child);
        }
        if (Process.hThread)
            CloseHandle(Process.hThread);
        SetEvent(Broker->Ready);
    }
    for (i = 0; i < 3; i++)
        if (Take.Streams[i] && Take.Streams[i] != INVALID_HANDLE_VALUE)
            CloseHandle(Take.Streams[i]);
    if (!Child->Process)
        LxCloseChild(Child);
    return Ok;
}

static DWORD WINAPI
LxBrokerThread(PVOID Parameter)
{
    LX_BROKER *Broker = Parameter;
    LX_CHILD_JOB Children[LX_SLOTS] = {0};
    HANDLE Events[2 + 2 * LX_SLOTS];
    LX_CHILD_JOB *Jobs[2 + 2 * LX_SLOTS];
    LX_PACKET *Packet = malloc(LX_PACKET_LIMIT);
    ULONG i, Count, Index;
    DWORD Code;

    Events[0] = Broker->Stop;
    while (Packet)
    {
        LX_CHILD_JOB *Empty = NULL;
        Count = 1;
        for (i = 0; i < LX_SLOTS; i++)
        {
            if (!Children[i].Process)
            {
                Empty = &Children[i];
                continue;
            }
            Jobs[Count] = &Children[i];
            Events[Count++] = Children[i].Cancel;
            Jobs[Count] = &Children[i];
            Events[Count++] = Children[i].Process;
        }
        if (Empty)
            Events[Count++] = Broker->Ready;
        Index = WaitForMultipleObjects(Count, Events, FALSE, INFINITE);
        if (!Index || Index >= Count)
            break;
        if (Events[Index] == Broker->Ready)
        {
            if (!LxTakeChild(Broker, Empty, Packet))
                break;
        }
        else
        {
            LX_CHILD_JOB *Child = Jobs[Index];
            if (Child->Process == Events[Index])
            {
                if (!GetExitCodeProcess(Child->Process, &Code))
                    Code = 127;
                LxReply(Broker, Child->Id, FALSE, Code);
            }
            LxCloseChild(Child);
        }
    }
    for (i = 0; i < LX_SLOTS; i++)
        LxCloseChild(&Children[i]);
    free(Packet);
    CloseHandle(Broker->Device);
    return 0;
}

VOID
LxBrokerClose(LX_BROKER *Broker)
{
    if (Broker->Thread)
    {
        SetEvent(Broker->Stop);
        WaitForSingleObject(Broker->Thread, INFINITE);
        CloseHandle(Broker->Thread);
    }
    else if (Broker->Device)
        CloseHandle(Broker->Device);
    if (Broker->Ready)
        CloseHandle(Broker->Ready);
    if (Broker->Stop)
        CloseHandle(Broker->Stop);
}

VOID
LxBrokerPrepare(LX_BROKER *Broker, PLX_LAUNCH Launch, HANDLE Device, PCWSTR Root, PCWSTR NtName, ULONG Length)
{
    Broker->Flags = LxLaunchSettings(Launch, Device, Root, NtName, Length);
    if (!LxUserToken())
        Broker->Flags &= ~LX_ENABLE_INTEROP;
    if (Launch->Detached || !(Broker->Flags & LX_ENABLE_INTEROP))
        return;
    Broker->Device = CreateFileW(LX_USER_STREAM_NAME, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 NULL, OPEN_EXISTING, 0, NULL);
    if (Broker->Device == INVALID_HANDLE_VALUE)
    {
        Broker->Device = NULL;
        return;
    }
    Broker->Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Broker->Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Broker->Ready && Broker->Stop)
        Broker->Thread = CreateThread(NULL, 0, LxBrokerThread, Broker, 0, NULL);
    if (!Broker->Thread)
    {
        CloseHandle(Broker->Device);
        Broker->Device = NULL;
    }
}
