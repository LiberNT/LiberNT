/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opening an existing desktop with traces on does not read the caller's attributes after the open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

POBJECT_TYPE ExDesktopObjectType;
static PROCESSINFO Process;
static CLIENTINFO Client;
static THREADINFO Thread;
static POBJECT_ATTRIBUTES Callers;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return &Process;
}

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID)
{
    return &Thread;
}

BOOL FASTCALL UserIsEnteredExclusive(VOID)
{
    return TRUE;
}

PTHREADINFO FASTCALL UserGetDesktopThread(VOID)
{
    return &Thread;
}

/* The desktop exists, and the caller's attributes are gone once it is opened */
NTSTATUS NTAPI ObOpenObjectByName(POBJECT_ATTRIBUTES ObjectAttributes, POBJECT_TYPE ObjectType, KPROCESSOR_MODE AccessMode,
                                  PACCESS_STATE PassedAccessState, ACCESS_MASK DesiredAccess, PVOID ParseContext,
                                  PHANDLE Handle)
{
    *(PBOOLEAN)ParseContext = FALSE;
    *Handle = (HANDLE)0x44;
    mprotect(Callers, getpagesize(), PROT_NONE);
    return STATUS_SUCCESS;
}

static int Child(VOID)
{
    HDESK Desktop = NULL;
    NTSTATUS Status;

    Thread.pClientInfo = &Client;
    Process.DbgChannelLevel[DbgChUserDesktop] = TRACE_LEVEL;
    Callers = mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    Callers->Length = sizeof(*Callers);
    Status = IntCreateDesktop(&Desktop, Callers, UserMode, NULL, NULL, 0, 0x1ff);
    if (Status != STATUS_SUCCESS || Desktop != (HDESK)0x44)
        return 2;
    return (Thread.TIF_flags & TIF_DISABLEHOOKS) ? 3 : 0;
}

int main(void)
{
    pid_t Pid = fork();
    int Status;

    if (!Pid)
        _exit(Child());
    waitpid(Pid, &Status, 0);
    HOST_CHECK_MSG(WIFEXITED(Status), "the attributes of the caller were read after the open");
    HOST_CHECK_MSG(!WIFEXITED(Status) || WEXITSTATUS(Status) != 2, "the existing desktop was not opened with its handle");
    HOST_CHECK_MSG(!WIFEXITED(Status) || WEXITSTATUS(Status) != 3, "hooks were not turned on again");
    return HOST_CHECK_DONE();
}
