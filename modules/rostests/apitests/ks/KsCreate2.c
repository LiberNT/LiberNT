/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the HRESULT kernel streaming object creation exports of ksuser
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <ks.h>

typedef HRESULT (WINAPI *PFN_KS_CREATE_PIN2)(HANDLE, PKSPIN_CONNECT, ACCESS_MASK, PHANDLE);
typedef HRESULT (WINAPI *PFN_KS_CREATE_ALLOCATOR2)(HANDLE, PKSALLOCATOR_FRAMING, PHANDLE);
typedef HRESULT (WINAPI *PFN_KS_CREATE_CLOCK2)(HANDLE, PKSCLOCK_CREATE, PHANDLE);
typedef HRESULT (WINAPI *PFN_KS_CREATE_TOPOLOGY_NODE2)(HANDLE, PKSNODE_CREATE, ACCESS_MASK, PHANDLE);

START_TEST(KsCreate2)
{
    PFN_KS_CREATE_PIN2 pKsCreatePin2;
    PFN_KS_CREATE_ALLOCATOR2 pKsCreateAllocator2;
    PFN_KS_CREATE_CLOCK2 pKsCreateClock2;
    PFN_KS_CREATE_TOPOLOGY_NODE2 pKsCreateTopologyNode2;
    struct
    {
        KSPIN_CONNECT Connect;
        KSDATAFORMAT Format;
    } Pin;
    KSALLOCATOR_FRAMING Framing;
    KSCLOCK_CREATE ClockCreate;
    KSNODE_CREATE NodeCreate;
    HMODULE Module;
    HANDLE Event, Handle;
    HRESULT Hr;

    Module = LoadLibraryW(L"ksuser.dll");
    ok(Module != NULL, "LoadLibrary(ksuser.dll) failed with %lu\n", GetLastError());
    if (Module == NULL)
        return;

    pKsCreatePin2 = (PFN_KS_CREATE_PIN2)GetProcAddress(Module, "KsCreatePin2");
    pKsCreateAllocator2 = (PFN_KS_CREATE_ALLOCATOR2)GetProcAddress(Module, "KsCreateAllocator2");
    pKsCreateClock2 = (PFN_KS_CREATE_CLOCK2)GetProcAddress(Module, "KsCreateClock2");
    pKsCreateTopologyNode2 = (PFN_KS_CREATE_TOPOLOGY_NODE2)GetProcAddress(Module, "KsCreateTopologyNode2");
    ok(pKsCreatePin2 != NULL, "KsCreatePin2 is not exported\n");
    ok(pKsCreateAllocator2 != NULL, "KsCreateAllocator2 is not exported\n");
    ok(pKsCreateClock2 != NULL, "KsCreateClock2 is not exported\n");
    ok(pKsCreateTopologyNode2 != NULL, "KsCreateTopologyNode2 is not exported\n");
    if (!pKsCreatePin2 || !pKsCreateAllocator2 || !pKsCreateClock2 || !pKsCreateTopologyNode2)
    {
        FreeLibrary(Module);
        return;
    }

    ok_hr(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent failed with %lu\n", GetLastError());

    ZeroMemory(&Pin, sizeof(Pin));
    Pin.Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Pin.Format.FormatSize = sizeof(Pin.Format);
    ZeroMemory(&Framing, sizeof(Framing));
    ZeroMemory(&ClockCreate, sizeof(ClockCreate));
    ZeroMemory(&NodeCreate, sizeof(NodeCreate));

    /* An event is not a kernel streaming object: every create on it fails with an error HRESULT. */
    Handle = (HANDLE)(ULONG_PTR)0x1234;
    Hr = pKsCreatePin2(Event, &Pin.Connect, GENERIC_READ | GENERIC_WRITE, &Handle);
    ok(FAILED(Hr), "KsCreatePin2 on an event returned 0x%lx\n", Hr);
    Handle = (HANDLE)(ULONG_PTR)0x1234;
    Hr = pKsCreateAllocator2(Event, &Framing, &Handle);
    ok(FAILED(Hr), "KsCreateAllocator2 on an event returned 0x%lx\n", Hr);
    Handle = (HANDLE)(ULONG_PTR)0x1234;
    Hr = pKsCreateClock2(Event, &ClockCreate, &Handle);
    ok(FAILED(Hr), "KsCreateClock2 on an event returned 0x%lx\n", Hr);
    Handle = (HANDLE)(ULONG_PTR)0x1234;
    Hr = pKsCreateTopologyNode2(Event, &NodeCreate, GENERIC_READ, &Handle);
    ok(FAILED(Hr), "KsCreateTopologyNode2 on an event returned 0x%lx\n", Hr);

    CloseHandle(Event);
    CoUninitialize();
    FreeLibrary(Module);
}
