/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     csrss starts the session's window manager with its power request and media change events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/connect.c"
#include <hostrt.h>

#define POWER_HANDLE ((HANDLE)(ULONG_PTR)0xe8)
#define MEDIA_HANDLE ((HANDLE)(ULONG_PTR)0xec)
#define BAD_HANDLE ((HANDLE)(ULONG_PTR)0x44)
#define MAX_REFERENCES 8

typedef NTSTATUS (NTAPI *SESSION_START)(HANDLE, HANDLE);

typedef struct _REFERENCE
{
    HANDLE Handle;
    ACCESS_MASK Access;
    POBJECT_TYPE Type;
    KPROCESSOR_MODE Mode;
} REFERENCE;

W32K_SESSION W32kSession;
W32K_FULL_CALLBACKS W32kFullCallbacks;

static OBJECT_TYPE EventType;
POBJECT_TYPE *ExEventObjectType = (POBJECT_TYPE *)&EventType;
static KEVENT PowerEventObject;
static KEVENT MediaEventObject;
static UCHAR CsrProcess[0x1000];
static W32K_PROCESS CsrW32Process;
static REFERENCE References[MAX_REFERENCES];
static ULONG ReferenceCount;
static LONG Outstanding;
static LONG LockDepth;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kEnterUserShared(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID) { return &CsrW32Process; }
PEPROCESS NTAPI PsGetCurrentProcess(VOID) { return (PEPROCESS)CsrProcess; }
ULONG NTAPI PsGetCurrentProcessSessionId(VOID) { return 0; }
NTSTATUS WddmBridgeInit(VOID) { return STATUS_UNSUCCESSFUL; }

NTSTATUS NTAPI ZwCreateDirectoryObject(PHANDLE Directory, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    (VOID)Access;
    (VOID)Attributes;
    *Directory = (HANDLE)(ULONG_PTR)0x100;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                                         PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    (VOID)Information;
    if (ReferenceCount < MAX_REFERENCES)
    {
        References[ReferenceCount].Handle = Handle;
        References[ReferenceCount].Access = Access;
        References[ReferenceCount].Type = Type;
        References[ReferenceCount].Mode = Mode;
    }
    ReferenceCount++;

    if (Handle == POWER_HANDLE)
        *Object = &PowerEventObject;
    else if (Handle == MEDIA_HANDLE)
        *Object = &MediaEventObject;
    else
        return STATUS_INVALID_HANDLE;
    Outstanding++;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &PowerEventObject || Object == &MediaEventObject);
    Outstanding--;
    return 0;
}

static VOID ResetSession(VOID)
{
    RtlZeroMemory(&W32kSession, sizeof(W32kSession));
    RtlZeroMemory(&CsrW32Process, sizeof(CsrW32Process));
    RtlZeroMemory(References, sizeof(References));
    ReferenceCount = 0;
    Outstanding = 0;
}

static VOID CheckEventReference(ULONG Index, HANDLE Handle)
{
    HOST_CHECK_MSG(References[Index].Handle == Handle, "reference %u is of handle %p", (unsigned)Index,
                   References[Index].Handle);
    HOST_CHECK_MSG(References[Index].Access == EVENT_ALL_ACCESS, "reference %u asks access %#x", (unsigned)Index,
                   (unsigned)References[Index].Access);
    HOST_CHECK(References[Index].Type == *ExEventObjectType);
    HOST_CHECK(References[Index].Mode == UserMode);
}

int main(void)
{
    SESSION_START Start = (SESSION_START)(PVOID)NtUserInitialize;
    NTSTATUS Status;

    /* Both handles are events of csrss, referenced with every event right from user mode */
    ResetSession();
    Status = Start(POWER_HANDLE, MEDIA_HANDLE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the session start answers %#x", (unsigned)Status);
    HOST_CHECK_MSG(ReferenceCount == 2, "%u references were taken", (unsigned)ReferenceCount);
    CheckEventReference(0, POWER_HANDLE);
    CheckEventReference(1, MEDIA_HANDLE);
    HOST_CHECK(W32kSession.CsrProcess == PsGetCurrentProcess());
    HOST_CHECK(Outstanding == 2);
    HOST_CHECK((CsrW32Process.Flags & W32K_PROCESS_CSRSS) != 0);
    HOST_CHECK(LockDepth == 0);

    /* The session is started once */
    ReferenceCount = 0;
    Status = Start(POWER_HANDLE, MEDIA_HANDLE);
    HOST_CHECK_MSG(Status == STATUS_ACCESS_DENIED, "a second start answers %#x", (unsigned)Status);
    HOST_CHECK(Outstanding == 2);
    HOST_CHECK(LockDepth == 0);

    /* A handle that is no event fails the start and leaves nothing referenced */
    ResetSession();
    Status = Start(POWER_HANDLE, BAD_HANDLE);
    HOST_CHECK_MSG(Status == STATUS_INVALID_HANDLE, "a bad media change handle answers %#x", (unsigned)Status);
    HOST_CHECK(Outstanding == 0);
    HOST_CHECK(W32kSession.CsrProcess == NULL);
    HOST_CHECK((CsrW32Process.Flags & W32K_PROCESS_CSRSS) == 0);

    ResetSession();
    Status = Start(BAD_HANDLE, MEDIA_HANDLE);
    HOST_CHECK_MSG(Status == STATUS_INVALID_HANDLE, "a bad power request handle answers %#x", (unsigned)Status);
    HOST_CHECK(Outstanding == 0);
    HOST_CHECK(W32kSession.CsrProcess == NULL);
    HOST_CHECK(LockDepth == 0);
    return HOST_CHECK_DONE();
}
