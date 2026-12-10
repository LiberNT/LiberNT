/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test object attribute and creator access validation on object creation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *PFN_NT_CREATE_EVENT)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, ULONG, BOOLEAN);

typedef NTSTATUS (NTAPI *PFN_NT_QUERY_OBJECT)(HANDLE, ULONG, PVOID, ULONG, PULONG);

typedef struct
{
    ULONG Attributes;
    ACCESS_MASK GrantedAccess;
    ULONG HandleCount;
    ULONG PointerCount;
    ULONG Reserved[10];
} TEST_OBJECT_BASIC_INFORMATION;

static ACCESS_MASK LastGranted;

static NTSTATUS
CreateWithSystemSecurity(PFN_NT_CREATE_EVENT CreateEvent)
{
    PFN_NT_QUERY_OBJECT Query = (PFN_NT_QUERY_OBJECT)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryObject");
    TEST_OBJECT_BASIC_INFORMATION Info;
    HANDLE Event = NULL;
    ULONG Length;
    NTSTATUS Status = CreateEvent(&Event, EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, NULL, NotificationEvent, FALSE);

    LastGranted = 0xdeadbeef;
    if (NT_SUCCESS(Status))
    {
        if (Query && NT_SUCCESS(Query(Event, 0, &Info, sizeof(Info), &Length)))
            LastGranted = Info.GrantedAccess;
        trace("granted 0x%lx\n", LastGranted);
        CloseHandle(Event);
    }
    return Status;
}

static void
TestNamedExObjects(void)
{
    HANDLE Created, Opened;

    SetLastError(0xdeadbeef);
    Created = CreateEventExW(NULL, L"LiberNTObjectCreationEvent", 0, EVENT_ALL_ACCESS);
    ok(Created != NULL, "named CreateEventExW failed: %lu\n", GetLastError());
    Opened = OpenEventW(EVENT_ALL_ACCESS, FALSE, L"LiberNTObjectCreationEvent");
    ok(Opened != NULL, "OpenEventW of the CreateEventExW event failed: %lu\n", GetLastError());
    if (Opened)
        CloseHandle(Opened);
    if (Created)
        CloseHandle(Created);

    SetLastError(0xdeadbeef);
    Created = CreateMutexExW(NULL, L"LiberNTObjectCreationMutex", 0, MUTEX_ALL_ACCESS);
    ok(Created != NULL, "named CreateMutexExW failed: %lu\n", GetLastError());
    Opened = OpenMutexW(MUTEX_ALL_ACCESS, FALSE, L"LiberNTObjectCreationMutex");
    ok(Opened != NULL, "OpenMutexW of the CreateMutexExW mutex failed: %lu\n", GetLastError());
    if (Opened)
        CloseHandle(Opened);
    if (Created)
        CloseHandle(Created);
}

START_TEST(ObjectCreation)
{
    PFN_NT_CREATE_EVENT CreateEvent = (PFN_NT_CREATE_EVENT)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateEvent");
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Event;
    NTSTATUS Status;

    ok(CreateEvent != NULL, "ntdll does not export NtCreateEvent\n");
    if (!CreateEvent)
        return;

    InitializeObjectAttributes(&Attributes, NULL, 0x4000, NULL, NULL);
    Event = (HANDLE)0xdeadbeef;
    Status = CreateEvent(&Event, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok(Status == STATUS_INVALID_PARAMETER, "an unknown attribute: 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
        CloseHandle(Event);

    InitializeObjectAttributes(&Attributes, NULL, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Event = NULL;
    Status = CreateEvent(&Event, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok(Status == STATUS_SUCCESS, "a defined attribute: 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
        CloseHandle(Event);

    Status = CreateWithSystemSecurity(CreateEvent);
    ok(Status == STATUS_SUCCESS, "ACCESS_SYSTEM_SECURITY: 0x%lx\n", Status);
    ok(LastGranted == (EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY), "ACCESS_SYSTEM_SECURITY: granted 0x%lx\n", LastGranted);

    SetLastError(0xdeadbeef);
    Event = CreateEventExW(NULL, NULL, 0, EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY);
    ok(Event != NULL, "CreateEventExW with ACCESS_SYSTEM_SECURITY failed: %lu\n", GetLastError());
    if (Event)
        CloseHandle(Event);

    TestNamedExObjects();
}
