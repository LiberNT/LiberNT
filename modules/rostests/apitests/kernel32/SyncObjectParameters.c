/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creation flags, object names and wait parameters of the synchronization objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef HANDLE (*PFN_OPEN_BY_NAME)(LPCSTR Name);

#define DEFINE_OPEN(Name, Call) static HANDLE Name(LPCSTR ObjectName) { return Call; }

DEFINE_OPEN(MakeEvent, CreateEventA(NULL, FALSE, FALSE, ObjectName))
DEFINE_OPEN(MakeEventEx, CreateEventExA(NULL, ObjectName, 0, EVENT_ALL_ACCESS))
DEFINE_OPEN(MakeMutex, CreateMutexA(NULL, FALSE, ObjectName))
DEFINE_OPEN(MakeMutexEx, CreateMutexExA(NULL, ObjectName, 0, MUTEX_ALL_ACCESS))
DEFINE_OPEN(MakeSemaphore, CreateSemaphoreA(NULL, 0, 1, ObjectName))
DEFINE_OPEN(MakeSemaphoreEx, CreateSemaphoreExA(NULL, 0, 1, ObjectName, 0, SEMAPHORE_ALL_ACCESS))
DEFINE_OPEN(MakeTimer, CreateWaitableTimerA(NULL, FALSE, ObjectName))
DEFINE_OPEN(MakeTimerEx, CreateWaitableTimerExA(NULL, ObjectName, 0, TIMER_ALL_ACCESS))
DEFINE_OPEN(MakeMapping, CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 1, ObjectName))
DEFINE_OPEN(MakeJob, CreateJobObjectA(NULL, ObjectName))
DEFINE_OPEN(OpenEventByName, OpenEventA(SYNCHRONIZE, FALSE, ObjectName))
DEFINE_OPEN(OpenMutexByName, OpenMutexA(SYNCHRONIZE, FALSE, ObjectName))
DEFINE_OPEN(OpenSemaphoreByName, OpenSemaphoreA(SYNCHRONIZE, FALSE, ObjectName))
DEFINE_OPEN(OpenTimerByName, OpenWaitableTimerA(SYNCHRONIZE, FALSE, ObjectName))
DEFINE_OPEN(OpenMappingByName, OpenFileMappingA(FILE_MAP_READ, FALSE, ObjectName))
DEFINE_OPEN(OpenJobByName, OpenJobObjectA(JOB_OBJECT_QUERY, FALSE, ObjectName))

static const struct
{
    PCSTR What;
    PFN_OPEN_BY_NAME Create;
    PFN_OPEN_BY_NAME Open;
} NamedObjects[] =
{
    { "event", MakeEvent, OpenEventByName },
    { "event (Ex)", MakeEventEx, OpenEventByName },
    { "mutex", MakeMutex, OpenMutexByName },
    { "mutex (Ex)", MakeMutexEx, OpenMutexByName },
    { "semaphore", MakeSemaphore, OpenSemaphoreByName },
    { "semaphore (Ex)", MakeSemaphoreEx, OpenSemaphoreByName },
    { "timer", MakeTimer, OpenTimerByName },
    { "timer (Ex)", MakeTimerEx, OpenTimerByName },
    { "file mapping", MakeMapping, OpenMappingByName },
    { "job", MakeJob, OpenJobByName }
};

static void
ExpectHandle(HANDLE Handle, DWORD Error, BOOL Valid, DWORD ExpectedError, PCSTR What)
{
    ok((Handle != NULL) == Valid, "%s: handle %p, error %lu\n", What, Handle, Error);
    ok(Error == ExpectedError, "%s: error %lu, expected %lu\n", What, Error, ExpectedError);
    if (Handle)
        CloseHandle(Handle);
}

#define EXPECT_HANDLE(Call, Valid, Expected) \
    do { HANDLE Result; SetLastError(0xdeadbeef); Result = (Call); \
         ExpectHandle(Result, GetLastError(), Valid, Expected, #Call); } while (0)

static void
TestNames(void)
{
    static CHAR Name[40001];
    static const ULONG Lengths[] = { 259, 260, 500, 32766 };
    HANDLE First, Second;
    ULONG Object, Index;

    for (Object = 0; Object < RTL_NUMBER_OF(NamedObjects); Object++)
    {
        winetest_push_context("%s", NamedObjects[Object].What);
        for (Index = 0; Index < RTL_NUMBER_OF(Lengths); Index++)
        {
            FillMemory(Name, Lengths[Index], 'n');
            Name[Lengths[Index]] = ANSI_NULL;

            SetLastError(0xdeadbeef);
            Second = NamedObjects[Object].Open(Name);
            ok(Second == NULL, "opened a missing name of %lu characters\n", Lengths[Index]);
            ok(GetLastError() == ERROR_FILE_NOT_FOUND, "length %lu: error %lu\n", Lengths[Index], GetLastError());

            SetLastError(0xdeadbeef);
            First = NamedObjects[Object].Create(Name);
            ok(First != NULL, "length %lu: create error %lu\n", Lengths[Index], GetLastError());
            ok(GetLastError() == ERROR_SUCCESS, "length %lu: error %lu\n", Lengths[Index], GetLastError());
            if (!First)
                continue;

            Second = NamedObjects[Object].Open(Name);
            ok(Second != NULL, "length %lu: open error %lu\n", Lengths[Index], GetLastError());
            if (Second)
                CloseHandle(Second);
            SetLastError(0xdeadbeef);
            Second = NamedObjects[Object].Create(Name);
            ok(Second != NULL, "length %lu: second create error %lu\n", Lengths[Index], GetLastError());
            ok(GetLastError() == ERROR_ALREADY_EXISTS, "length %lu: error %lu\n", Lengths[Index], GetLastError());
            if (Second)
                CloseHandle(Second);
            CloseHandle(First);
        }

        FillMemory(Name, 40000, 'n');
        Name[40000] = ANSI_NULL;
        SetLastError(0xdeadbeef);
        First = NamedObjects[Object].Create(Name);
        ok(First == NULL, "created a name of 40000 characters\n");
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
        if (First)
            CloseHandle(First);
        SetLastError(0xdeadbeef);
        First = NamedObjects[Object].Open(Name);
        ok(First == NULL, "opened a name of 40000 characters\n");
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
        winetest_pop_context();
    }
}

static void
TestFlags(void)
{
    EXPECT_HANDLE(CreateEventExW(NULL, NULL, 4, EVENT_ALL_ACCESS), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT_HANDLE(CreateEventExA(NULL, NULL, 0x80000000, EVENT_ALL_ACCESS), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT_HANDLE(CreateEventExW(NULL, NULL, 3, EVENT_ALL_ACCESS), TRUE, ERROR_SUCCESS);
    EXPECT_HANDLE(CreateMutexExW(NULL, NULL, 2, MUTEX_ALL_ACCESS), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT_HANDLE(CreateMutexExA(NULL, NULL, 0x80000000, MUTEX_ALL_ACCESS), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT_HANDLE(CreateSemaphoreExW(NULL, 0, 1, NULL, 1, SEMAPHORE_ALL_ACCESS), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT_HANDLE(CreateSemaphoreExA(NULL, 0, 1, NULL, 5, SEMAPHORE_ALL_ACCESS), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT_HANDLE(CreateWaitableTimerExW(NULL, NULL, 4, TIMER_ALL_ACCESS), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT_HANDLE(CreateWaitableTimerExW(NULL, NULL, 3, TIMER_ALL_ACCESS), TRUE, ERROR_SUCCESS);
    EXPECT_HANDLE(CreateWaitableTimerExW(NULL, L"SyncObjectParametersHr", 2, TIMER_ALL_ACCESS), FALSE, ERROR_INVALID_PARAMETER);
}

static void
TestTimerDueTime(void)
{
    LARGE_INTEGER Due;
    HANDLE Timer = CreateWaitableTimerW(NULL, TRUE, NULL);

    ok(Timer != NULL, "CreateWaitableTimerW error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!SetWaitableTimer(Timer, NULL, 0, NULL, NULL, FALSE), "a NULL due time was accepted\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    Due.QuadPart = -10000000LL * 3600;
    SetLastError(0xdeadbeef);
    ok(SetWaitableTimer(Timer, &Due, 0, NULL, NULL, FALSE), "SetWaitableTimer error %lu\n", GetLastError());
    ok(GetLastError() == ERROR_SUCCESS, "error %lu\n", GetLastError());
    CloseHandle(Timer);
}

static void
TestDuplicateWaitAll(void)
{
    HANDLE Event = CreateEventW(NULL, TRUE, TRUE, NULL);
    HANDLE Mutex = CreateMutexW(NULL, FALSE, NULL);
    HANDLE Alias = NULL, Handles[3];

    ok(DuplicateHandle(GetCurrentProcess(), Event, GetCurrentProcess(), &Alias, 0, FALSE, DUPLICATE_SAME_ACCESS),
       "DuplicateHandle error %lu\n", GetLastError());

#define EXPECT_WAIT(Count, All, Expected, Error) \
    do { DWORD Wait; SetLastError(0xdeadbeef); Wait = WaitForMultipleObjects(Count, Handles, All, 0); \
         ok(Wait == (Expected), "line %d: wait %lx\n", __LINE__, Wait); \
         ok(GetLastError() == (Error), "line %d: error %lu\n", __LINE__, GetLastError()); } while (0)

    Handles[0] = Handles[1] = Event;
    EXPECT_WAIT(2, FALSE, WAIT_OBJECT_0, 0xdeadbeef);
    EXPECT_WAIT(2, TRUE, WAIT_FAILED, ERROR_INVALID_PARAMETER);
    Handles[1] = Alias;
    EXPECT_WAIT(2, FALSE, WAIT_OBJECT_0, 0xdeadbeef);
    EXPECT_WAIT(2, TRUE, WAIT_FAILED, ERROR_INVALID_PARAMETER);
    Handles[1] = Mutex;
    EXPECT_WAIT(2, TRUE, WAIT_OBJECT_0, 0xdeadbeef);
    ok(ReleaseMutex(Mutex), "ReleaseMutex error %lu\n", GetLastError());
    Handles[2] = Mutex;
    EXPECT_WAIT(3, TRUE, WAIT_FAILED, ERROR_INVALID_PARAMETER);
    ok(!ReleaseMutex(Mutex), "the refused wait took the mutex\n");
    Handles[2] = (HANDLE)(ULONG_PTR)0x7770;
    Handles[1] = Event;
    EXPECT_WAIT(3, TRUE, WAIT_FAILED, ERROR_INVALID_HANDLE);

    CloseHandle(Alias);
    CloseHandle(Mutex);
    CloseHandle(Event);
}

static void
TestPrivateNamespaceEvent(void)
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_WORLD_SID_AUTHORITY };
    SECURITY_DESCRIPTOR Descriptor;
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), &Descriptor, FALSE };
    SID World;
    HANDLE Boundary, Namespace, Created, Opened;

    World.Revision = SID_REVISION;
    World.SubAuthorityCount = 1;
    World.IdentifierAuthority = Authority;
    World.SubAuthority[0] = SECURITY_WORLD_RID;
    InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorDacl(&Descriptor, TRUE, NULL, FALSE);

    Boundary = CreateBoundaryDescriptorW(L"SyncObjectParameters", 0);
    ok(Boundary != NULL, "CreateBoundaryDescriptorW error %lu\n", GetLastError());
    ok(AddSIDToBoundaryDescriptor(&Boundary, &World), "AddSIDToBoundaryDescriptor error %lu\n", GetLastError());
    Namespace = CreatePrivateNamespaceW(&Attributes, Boundary, L"SyncParamNs");
    ok(Namespace != NULL, "CreatePrivateNamespaceW error %lu\n", GetLastError());
    if (!Namespace)
    {
        DeleteBoundaryDescriptor(Boundary);
        return;
    }

    Created = CreateEventExW(NULL, L"SyncParamNs\\Event", 0, EVENT_ALL_ACCESS);
    ok(Created != NULL, "CreateEventExW error %lu\n", GetLastError());
    Opened = OpenEventW(SYNCHRONIZE, FALSE, L"SyncParamNs\\Event");
    ok(Opened != NULL, "OpenEventW error %lu\n", GetLastError());
    if (Opened)
        CloseHandle(Opened);
    if (Created)
        CloseHandle(Created);
    Created = CreateMutexExW(NULL, L"SyncParamNs\\Mutex", 0, MUTEX_ALL_ACCESS);
    ok(Created != NULL, "CreateMutexExW error %lu\n", GetLastError());
    if (Created)
        CloseHandle(Created);

    ok(ClosePrivateNamespace(Namespace, PRIVATE_NAMESPACE_FLAG_DESTROY), "ClosePrivateNamespace error %lu\n", GetLastError());
    DeleteBoundaryDescriptor(Boundary);
}

static VOID CALLBACK
CountApc(ULONG_PTR Context)
{
    ++*(PULONG)Context;
}

static void
TestInfiniteAlertableSleep(void)
{
    ULONG Calls = 0;

    ok(QueueUserAPC(CountApc, GetCurrentThread(), (ULONG_PTR)&Calls) != 0, "QueueUserAPC error %lu\n", GetLastError());
    ok(SleepEx(INFINITE, TRUE) == WAIT_IO_COMPLETION, "the endless sleep did not end with the APC\n");
    ok(Calls == 1, "%lu APC calls\n", Calls);
}

START_TEST(SyncObjectParameters)
{
    TestInfiniteAlertableSleep();
    TestNames();
    TestFlags();
    TestTimerDueTime();
    TestDuplicateWaitAll();
    TestPrivateNamespaceEvent();
}
