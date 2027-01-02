/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the status registrations and argument checks of the DXGI factory and adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <dxgi1_6.h>
#include <dxgidebug.h>
#include <d3d11_1.h>
#include <cfgmgr32.h>
#include <swdevice.h>

#define STATUS_MESSAGE (WM_USER + 7)
#define DXGI_SHARED_RESOURCE_UNKNOWN ((HRESULT)0x88760873)
#define RESERVED_BYTES (1024 * 1024)
#define ADAPTER_EVENT_LIMIT 20000
#define UPLOAD_WIDTH 1920
#define UPLOAD_HEIGHT 64
#define UPLOAD_DONE 0
#define UPLOAD_NO_DEVICE 2

typedef HRESULT (WINAPI *PFN_CREATE2)(UINT, REFIID, void **);
typedef HRESULT (WINAPI *PFN_CREATE)(REFIID, void **);
typedef HRESULT (WINAPI *PFN_DEBUG1)(UINT, REFIID, void **);

#define check_hr(Result, Wanted, Text) ok((Result) == (Wanted), "%s returned %#lx, expected %#lx\n", Text, (Result), (HRESULT)(Wanted))

static BOOL Signaled(HANDLE Event)
{
    return WaitForSingleObject(Event, 0) == WAIT_OBJECT_0;
}

static void TestAdaptersChanged(IDXGIFactory7 *Factory, IDXGIFactory7 *Second, HANDLE First, HANDLE Other)
{
    DWORD Cookie = 0xdead, Next = 0xdead;
    HRESULT Hr;

    ResetEvent(First);
    Hr = Factory->RegisterAdaptersChangedEvent(First, &Cookie);
    check_hr(Hr, S_OK, "RegisterAdaptersChangedEvent");
    ok(Cookie == 1, "first cookie is %lu\n", Cookie);
    ok(!Signaled(First), "registration signaled the adapters event\n");
    check_hr(Factory->RegisterAdaptersChangedEvent(First, &Next), DXGI_ERROR_INVALID_CALL, "registering an event twice");
    Hr = Factory->RegisterAdaptersChangedEvent(Other, &Next);
    check_hr(Hr, S_OK, "a second event");
    ok(Next == 2, "second cookie is %lu\n", Next);
    check_hr(Factory->RegisterAdaptersChangedEvent(NULL, &Next), DXGI_ERROR_INVALID_CALL, "a NULL event");
    check_hr(Factory->RegisterAdaptersChangedEvent(First, NULL), DXGI_ERROR_INVALID_CALL, "a NULL cookie");
    check_hr(Factory->UnregisterAdaptersChangedEvent(0), DXGI_ERROR_NOT_FOUND, "unregistering 0");
    check_hr(Factory->UnregisterAdaptersChangedEvent(1), S_OK, "unregistering 1");
    check_hr(Factory->UnregisterAdaptersChangedEvent(1), DXGI_ERROR_NOT_FOUND, "unregistering 1 again");
    Hr = Factory->RegisterAdaptersChangedEvent(First, &Cookie);
    check_hr(Hr, S_OK, "registering again");
    ok(Cookie == 1, "the free cookie was not reused, %lu\n", Cookie);
    Hr = Second->RegisterAdaptersChangedEvent(First, &Cookie);
    check_hr(Hr, S_OK, "the same event on another factory");
    ok(Cookie == 1, "cookie on another factory is %lu\n", Cookie);
    check_hr(Second->UnregisterAdaptersChangedEvent(1), S_OK, "unregistering on the other factory");
    check_hr(Factory->UnregisterAdaptersChangedEvent(1), S_OK, "unregistering 1 last");
    check_hr(Factory->UnregisterAdaptersChangedEvent(2), S_OK, "unregistering 2 last");
}

static void TestStatus(IDXGIFactory7 *Factory, HWND Window, HANDLE First, HANDLE Other, BOOL Stereo)
{
    const char *Name = Stereo ? "stereo" : "occlusion";
    DWORD Cookie = 0xdead, Next = 0xdead;
    HANDLE Semaphore = CreateSemaphoreW(NULL, 0, 1, NULL), Duplicate = NULL;
    MSG Message;
    HRESULT Hr;

#define EVENT(E, C) (Stereo ? Factory->RegisterStereoStatusEvent(E, C) : Factory->RegisterOcclusionStatusEvent(E, C))
#define WINDOW(W, M, C) (Stereo ? Factory->RegisterStereoStatusWindow(W, M, C) : Factory->RegisterOcclusionStatusWindow(W, M, C))
#define UNREGISTER(C) do { if (Stereo) Factory->UnregisterStereoStatus(C); else Factory->UnregisterOcclusionStatus(C); } while (0)

    Hr = EVENT(First, NULL);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: fresh event with no cookie returned %#lx\n", Name, Hr);
    Hr = WINDOW(Window, STATUS_MESSAGE, NULL);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: fresh window with no cookie returned %#lx\n", Name, Hr);
    ok(Semaphore != NULL, "%s: CreateSemaphore failed, error %lu\n", Name, GetLastError());
    if (Semaphore)
    {
        Hr = EVENT(Semaphore, &Cookie);
        ok(Hr == DXGI_ERROR_INVALID_CALL && Cookie == 0xdead, "%s: semaphore returned %#lx, cookie %lu\n", Name, Hr, Cookie);
        if (SUCCEEDED(Hr)) UNREGISTER(Cookie);
        CloseHandle(Semaphore);
    }
    Cookie = 0xdead;
    Hr = EVENT(INVALID_HANDLE_VALUE, &Cookie);
    ok(Hr == DXGI_ERROR_INVALID_CALL && Cookie == 0xdead, "%s: process handle returned %#lx, cookie %lu\n", Name, Hr, Cookie);
    if (SUCCEEDED(Hr)) UNREGISTER(Cookie);
    static const DWORD Rights[] = {SYNCHRONIZE, EVENT_MODIFY_STATE};
    for (DWORD Access : Rights)
    {
        HANDLE Restricted = NULL;
        BOOL Created = DuplicateHandle(GetCurrentProcess(), First, GetCurrentProcess(), &Restricted, Access, FALSE, 0);
        ok(Created, "%s: duplicating with access %#lx failed, error %lu\n", Name, Access, GetLastError());
        if (Created)
        {
            ResetEvent(First);
            Cookie = 0xdead;
            Hr = EVENT(Restricted, &Cookie);
            if (Access == SYNCHRONIZE)
                ok(Hr == DXGI_ERROR_INVALID_CALL && Cookie == 0xdead && !Signaled(First),
                        "%s: wait-only event returned %#lx, cookie %lu\n", Name, Hr, Cookie);
            else
                ok(Hr == S_OK && Cookie == 1 && Signaled(First),
                        "%s: modify-only event returned %#lx, cookie %lu\n", Name, Hr, Cookie);
            if (SUCCEEDED(Hr)) UNREGISTER(Cookie);
            CloseHandle(Restricted);
        }
    }
    Cookie = 0xdead;
    Hr = WINDOW(Window, 0x20000, &Cookie);
    ok(Hr == DXGI_ERROR_INVALID_CALL && Cookie == 0xdead, "%s: message 0x20000 returned %#lx, cookie %lu\n", Name, Hr, Cookie);
    if (SUCCEEDED(Hr)) UNREGISTER(Cookie);
    static const UINT Synchronous[] = {WM_CREATE, WM_SETTEXT, WM_GETMINMAXINFO, WM_NCCREATE};
    for (UINT Id : Synchronous)
    {
        Cookie = 0xdead;
        Hr = WINDOW(Window, Id, &Cookie);
        ok(Hr == DXGI_ERROR_INVALID_CALL && Cookie == 0xdead,
                "%s: synchronous message %#x returned %#lx, cookie %lu\n", Name, Id, Hr, Cookie);
        if (SUCCEEDED(Hr)) UNREGISTER(Cookie);
    }
    Cookie = 0xdead;
    Hr = WINDOW(Window, 0x1ffff, &Cookie);
    ok(Hr == S_OK && Cookie == 1, "%s: message 0x1ffff returned %#lx, cookie %lu\n", Name, Hr, Cookie);
    if (SUCCEEDED(Hr)) UNREGISTER(Cookie);
    Hr = WINDOW(Window, WM_USER - 1, &Cookie);
    ok(Hr == S_OK && Cookie == 1, "%s: WM_USER - 1 returned %#lx, cookie %lu\n", Name, Hr, Cookie);
    if (SUCCEEDED(Hr)) UNREGISTER(Cookie);
    Hr = WINDOW(Window, WM_USER, &Cookie);
    ok(Hr == S_OK && Cookie == 1, "%s: WM_USER returned %#lx, cookie %lu\n", Name, Hr, Cookie);
    if (SUCCEEDED(Hr)) UNREGISTER(Cookie);
    ResetEvent(First);
    Hr = EVENT(First, &Cookie);
    ok(Hr == S_OK, "%s: event registration returned %#lx\n", Name, Hr);
    ok(Cookie == 1, "%s: first cookie is %lu\n", Name, Cookie);
    ok(Signaled(First), "%s: registration did not signal the event\n", Name);
    Hr = EVENT(First, &Next);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: the same event again returned %#lx\n", Name, Hr);
    ok(Next == 0xdead, "%s: duplicate event changed cookie to %lu\n", Name, Next);
    ok(DuplicateHandle(GetCurrentProcess(), First, GetCurrentProcess(), &Duplicate, 0, FALSE, DUPLICATE_SAME_ACCESS),
            "%s: DuplicateHandle failed, error %lu\n", Name, GetLastError());
    if (Duplicate)
    {
        Hr = EVENT(Duplicate, &Next);
        ok(Hr == S_OK && Next == 2, "%s: second handle returned %#lx, cookie %lu\n", Name, Hr, Next);
        if (SUCCEEDED(Hr)) UNREGISTER(Next);
        CloseHandle(Duplicate);
    }
    Hr = EVENT(Other, &Next);
    ok(Hr == S_OK, "%s: second event returned %#lx\n", Name, Hr);
    ok(Next == 2, "%s: second cookie is %lu\n", Name, Next);
    Hr = EVENT(NULL, &Next);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: NULL event returned %#lx\n", Name, Hr);
    ok(Next == 2, "%s: NULL event changed cookie to %lu\n", Name, Next);
    Hr = EVENT(First, NULL);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: NULL cookie returned %#lx\n", Name, Hr);
    UNREGISTER(0);
    UNREGISTER(77);

    UNREGISTER(MAXDWORD);
    Hr = EVENT(First, &Next);
    ok(Hr == DXGI_ERROR_INVALID_CALL && Next == 2, "%s: unknown cookie disturbed registration, %#lx %lu\n", Name, Hr, Next);
    while (PeekMessageW(&Message, Window, STATUS_MESSAGE, STATUS_MESSAGE, PM_REMOVE));
    Hr = WINDOW(Window, STATUS_MESSAGE, &Cookie);
    ok(Hr == S_OK, "%s: window registration returned %#lx\n", Name, Hr);
    ok(Cookie == 3, "%s: window cookie is %lu\n", Name, Cookie);
    if (PeekMessageW(&Message, Window, STATUS_MESSAGE, STATUS_MESSAGE, PM_REMOVE))
        ok(Message.wParam == 0 && Message.lParam == 0, "%s: message %#Ix %#Ix\n", Name, Message.wParam, (UINT_PTR)Message.lParam);
    else
        ok(FALSE, "%s: registration did not post the message\n", Name);
    Hr = WINDOW(Window, STATUS_MESSAGE, &Next);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: the same window again returned %#lx\n", Name, Hr);
    Hr = WINDOW(Window, STATUS_MESSAGE + 1, &Next);
    ok(Hr == S_OK, "%s: the same window with another message returned %#lx\n", Name, Hr);
    ok(Next == 4, "%s: cookie for another message is %lu\n", Name, Next);
    Hr = WINDOW(Window, 0, &Next);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: message 0 returned %#lx\n", Name, Hr);
    Hr = WINDOW(HWND_BROADCAST, STATUS_MESSAGE, &Next);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: HWND_BROADCAST returned %#lx\n", Name, Hr);
    Hr = WINDOW(NULL, STATUS_MESSAGE, &Next);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: NULL window returned %#lx\n", Name, Hr);
    Hr = WINDOW((HWND)0xdeadbeee, STATUS_MESSAGE, &Next);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: an unknown window returned %#lx\n", Name, Hr);
    ok(Next == 4, "%s: invalid window changed cookie to %lu\n", Name, Next);
    Hr = WINDOW(Window, STATUS_MESSAGE, NULL);
    ok(Hr == DXGI_ERROR_INVALID_CALL, "%s: window with a NULL cookie returned %#lx\n", Name, Hr);
    UNREGISTER(1);
    Hr = EVENT(First, &Cookie);
    ok(Hr == S_OK && Cookie == 1, "%s: the free cookie was not reused, %#lx %lu\n", Name, Hr, Cookie);
    UNREGISTER(1);
    UNREGISTER(2);
    UNREGISTER(3);
    UNREGISTER(4);
#undef EVENT
#undef WINDOW
#undef UNREGISTER
}

START_TEST(factory_status)
{
    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll");
    PFN_CREATE2 Create2 = (PFN_CREATE2)(void *)GetProcAddress(Dxgi, "CreateDXGIFactory2");
    IDXGIFactory7 *Factory = NULL;
    HANDLE First = CreateEventW(NULL, TRUE, FALSE, NULL), Other = CreateEventW(NULL, TRUE, FALSE, NULL);
    HWND Window = CreateWindowW(L"static", L"factory_status", WS_POPUP, 0, 0, 32, 32, NULL, NULL, NULL, NULL);

    ok(Create2 != NULL, "CreateDXGIFactory2 unavailable, error %lu\n", GetLastError());
    ok(Window && First && Other, "could not create status targets, error %lu\n", GetLastError());
    if (Create2)
    {
        HRESULT Hr = Create2(0, IID_PPV_ARGS(&Factory));
        check_hr(Hr, S_OK, "CreateDXGIFactory2");
    }
    if (Factory && Window && First && Other)
    {
        ok(!Factory->IsWindowedStereoEnabled(), "unexpected windowed stereo on a mono desktop\n");
        TestStatus(Factory, Window, First, Other, FALSE);
        TestStatus(Factory, Window, First, Other, TRUE);
    }
    if (Factory) Factory->Release();
    if (Window) DestroyWindow(Window);
    if (First) CloseHandle(First);
    if (Other) CloseHandle(Other);
    if (Dxgi) FreeLibrary(Dxgi);
}

static void TestAdapter(IDXGIFactory7 *Factory, HANDLE First, HANDLE Other)
{
    IDXGIAdapter4 *Adapter, *Same;
    DWORD Cookie = 0xdead;
    HRESULT Hr;

    if (FAILED(Factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_UNSPECIFIED, IID_PPV_ARGS(&Adapter))))
    {
        skip("No adapter\n");
        return;
    }
    ResetEvent(First);
    Hr = Adapter->RegisterHardwareContentProtectionTeardownStatusEvent(First, &Cookie);
    check_hr(Hr, S_OK, "teardown registration");
    ok(Cookie == 1, "teardown cookie is %lu\n", Cookie);
    ok(!Signaled(First), "registration signaled the teardown event\n");
    check_hr(Adapter->RegisterHardwareContentProtectionTeardownStatusEvent(First, &Cookie), DXGI_ERROR_INVALID_CALL, "teardown event again");
    check_hr(Adapter->RegisterHardwareContentProtectionTeardownStatusEvent(NULL, &Cookie), DXGI_ERROR_INVALID_CALL, "teardown NULL event");
    check_hr(Adapter->RegisterHardwareContentProtectionTeardownStatusEvent(Other, NULL), DXGI_ERROR_INVALID_CALL, "teardown NULL cookie");
    Adapter->UnregisterHardwareContentProtectionTeardownStatus(1);

    Cookie = 0xdead;
    Hr = Adapter->RegisterVideoMemoryBudgetChangeNotificationEvent(First, &Cookie);
    check_hr(Hr, S_OK, "budget registration");
    ok(Cookie == 1, "budget cookie is %lu\n", Cookie);
    ok(Signaled(First), "registration did not signal the budget event\n");
    check_hr(Adapter->RegisterVideoMemoryBudgetChangeNotificationEvent(First, &Cookie), DXGI_ERROR_INVALID_CALL, "budget event again");
    Hr = Adapter->RegisterVideoMemoryBudgetChangeNotificationEvent(Other, &Cookie);
    check_hr(Hr, S_OK, "second budget event");
    ok(Cookie == 2, "second budget cookie is %lu\n", Cookie);
    if (SUCCEEDED(Factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_UNSPECIFIED, IID_PPV_ARGS(&Same))))
    {
        Hr = Same->RegisterVideoMemoryBudgetChangeNotificationEvent(First, &Cookie);
        check_hr(Hr, S_OK, "the budget event on another adapter object");
        ok(Cookie == 1, "cookie on another adapter object is %lu\n", Cookie);
        Same->UnregisterVideoMemoryBudgetChangeNotification(1);
        Same->Release();
    }
    Adapter->UnregisterVideoMemoryBudgetChangeNotification(1);
    Adapter->UnregisterVideoMemoryBudgetChangeNotification(2);
    Adapter->UnregisterVideoMemoryBudgetChangeNotification(2);

    check_hr(Adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, 0), E_INVALIDARG, "a reservation without a device");
    check_hr(Adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, 0), E_INVALIDARG, "a system memory reservation without a device");
    check_hr(Adapter->SetVideoMemoryReservation(9, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, 0), E_INVALIDARG, "a reservation on node 9");
    Adapter->Release();
}

static void TestArguments(HMODULE Dxgi, IDXGIFactory7 *Factory)
{
    PFN_CREATE Create = (PFN_CREATE)(void *)GetProcAddress(Dxgi, "CreateDXGIFactory");
    PFN_CREATE Create1 = (PFN_CREATE)(void *)GetProcAddress(Dxgi, "CreateDXGIFactory1");
    PFN_CREATE2 Create2 = (PFN_CREATE2)(void *)GetProcAddress(Dxgi, "CreateDXGIFactory2");
    PFN_DEBUG1 Debug1 = (PFN_DEBUG1)(void *)GetProcAddress(Dxgi, "DXGIGetDebugInterface1");
    IDXGIFactory7 *Object = NULL;
    IDXGIAdapter *Adapter = (IDXGIAdapter *)0xdeadbeef;
    LUID Luid = { 0x1234, 5 };
    void *Out = (void *)0xdeadbeef;
    HRESULT Hr;

    ok(Factory->GetCreationFlags() == 0, "CreateDXGIFactory2 flags are %#x\n", Factory->GetCreationFlags());
    if (SUCCEEDED(Create(IID_PPV_ARGS(&Object))))
    {
        ok(Object->GetCreationFlags() == 0x40000000, "CreateDXGIFactory flags are %#x\n", Object->GetCreationFlags());
        Object->Release();
    }
    if (SUCCEEDED(Create1(IID_PPV_ARGS(&Object))))
    {
        ok(Object->GetCreationFlags() == 0, "CreateDXGIFactory1 flags are %#x\n", Object->GetCreationFlags());
        Object->Release();
    }
    if (!GetModuleHandleW(L"dxgidebug.dll"))
    {
        Hr = Create2(DXGI_CREATE_FACTORY_DEBUG, __uuidof(IDXGIFactory7), &Out);
        check_hr(Hr, DXGI_ERROR_INVALID_CALL, "a debug factory");
        ok(Out == NULL, "the failed debug factory left %p\n", Out);
        check_hr(Debug1(0, __uuidof(IDXGIInfoQueue), NULL), DXGI_ERROR_INVALID_CALL, "DXGIGetDebugInterface1 without an output");
    }
    Hr = Create2(8, __uuidof(IDXGIFactory7), (void **)&Object);
    check_hr(Hr, S_OK, "an unknown creation flag");
    if (SUCCEEDED(Hr))
    {
        ok(Object->GetCreationFlags() == 8, "creation flags are %#x\n", Object->GetCreationFlags());
        Object->Release();
    }

    check_hr(Factory->GetSharedResourceAdapterLuid(NULL, &Luid), DXGI_ERROR_INVALID_CALL, "the LUID of a NULL resource");
    ok(Luid.LowPart == 0x1234 && Luid.HighPart == 5, "the LUID was written\n");
    check_hr(Factory->GetSharedResourceAdapterLuid((HANDLE)0xdeadbef0, &Luid), DXGI_SHARED_RESOURCE_UNKNOWN, "the LUID of an unknown resource");
    check_hr(Factory->GetSharedResourceAdapterLuid((HANDLE)0xdeadbef0, NULL), DXGI_ERROR_INVALID_CALL, "a NULL LUID");
    check_hr(Factory->CreateSoftwareAdapter(NULL, NULL), DXGI_ERROR_INVALID_CALL, "a software adapter without arguments");
    check_hr(Factory->CreateSoftwareAdapter(NULL, &Adapter), DXGI_ERROR_INVALID_CALL, "a software adapter without a module");
}

static void TestSharedLuid(IDXGIFactory7 *Factory, ID3D11Device *Device, const LUID *Expected)
{
    static const UINT Misc[] = {D3D11_RESOURCE_MISC_SHARED, D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE};
    D3D11_TEXTURE2D_DESC Desc = {16, 16, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Misc); Index++)
    {
        ID3D11Texture2D *Texture = NULL;
        IDXGIResource1 *Resource = NULL;
        HANDLE Shared = NULL;
        LUID Luid = {};
        HRESULT Hr;

        Desc.MiscFlags = Misc[Index];
        Hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
        ok(Hr == S_OK, "%u: CreateTexture2D returned %#lx\n", Index, Hr);
        if (FAILED(Hr))
            continue;
        Texture->QueryInterface(IID_PPV_ARGS(&Resource));
        Hr = Index ? Resource->CreateSharedHandle(NULL, DXGI_SHARED_RESOURCE_READ, NULL, &Shared) : Resource->GetSharedHandle(&Shared);
        ok(Hr == S_OK, "%u: the shared handle returned %#lx\n", Index, Hr);
        Hr = Factory->GetSharedResourceAdapterLuid(Shared, &Luid);
        ok(Hr == S_OK, "%u: GetSharedResourceAdapterLuid returned %#lx\n", Index, Hr);
        ok(!memcmp(&Luid, Expected, sizeof(Luid)), "%u: LUID %08lx:%08lx\n", Index, Luid.HighPart, Luid.LowPart);
        if (Index)
            CloseHandle(Shared);
        Resource->Release();
        Texture->Release();
    }
}

static void TestSoftwareBudget(IDXGIFactory7 *Factory)
{
    PFN_D3D11_CREATE_DEVICE Create = (PFN_D3D11_CREATE_DEVICE)(void *)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    DXGI_QUERY_VIDEO_MEMORY_INFO Info = {};
    MEMORYSTATUSEX Memory = {sizeof(Memory)};
    DXGI_ADAPTER_DESC1 Desc = {};
    ID3D11Device *Device = NULL;
    IDXGIAdapter3 *Adapter;
    UINT64 Group, Buffer, Cap, Limit;

    if (FAILED(Factory->EnumWarpAdapter(IID_PPV_ARGS(&Adapter))))
        return;
    ok_hex(Adapter->GetDesc1(&Desc), S_OK);
    GlobalMemoryStatusEx(&Memory);
    Group = Desc.SharedSystemMemory;
    ok(Desc.DedicatedVideoMemory == 0, "dedicated video memory is %I64u\n", (UINT64)Desc.DedicatedVideoMemory);
    ok(Desc.DedicatedSystemMemory == 0, "dedicated system memory is %I64u\n", (UINT64)Desc.DedicatedSystemMemory);
    ok(Group >= Memory.ullTotalPhys / 2 && Group < Memory.ullTotalPhys, "shared memory is %I64u of %I64u\n", Group, Memory.ullTotalPhys);
    ok_hex(Create(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL), S_OK);

    Buffer = min(Group * 5 / 100, 512ull << 20);
    Cap = min(Group * 5 / 100, 256ull << 20);
    Limit = (Group - Buffer) / 2;
    ok_hex(Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info), S_OK);
    ok(Info.Budget == Group - Buffer - Cap, "budget is %I64u of %I64u\n", Info.Budget, Group);
    ok(Info.AvailableForReservation == Limit, "%I64u available for reservation, expected %I64u\n", Info.AvailableForReservation, Limit);
    ok(Info.CurrentReservation == 0, "reservation is %I64u\n", Info.CurrentReservation);
    ok_hex(Adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, Limit + 1), E_INVALIDARG);
    ok_hex(Adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, Limit), S_OK);
    ok_hex(Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info), S_OK);
    ok(Info.CurrentReservation == Limit, "reservation is %I64u\n", Info.CurrentReservation);
    ok(Info.AvailableForReservation == Limit, "%I64u available beside the reservation\n", Info.AvailableForReservation);
    ok_hex(Adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, 0), S_OK);
    ok_hex(Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &Info), S_OK);
    ok(Info.Budget == 0 && Info.AvailableForReservation == 0, "other group: budget %I64u, available %I64u\n", Info.Budget, Info.AvailableForReservation);

    if (Device)
        Device->Release();
    Adapter->Release();
}

static void TestDevice(IDXGIFactory7 *Factory)
{
    PFN_D3D11_CREATE_DEVICE Create = (PFN_D3D11_CREATE_DEVICE)(void *)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    DXGI_QUERY_VIDEO_MEMORY_INFO Info = {};
    DXGI_ADAPTER_DESC1 Desc;
    ID3D11Device *Device = NULL;
    IDXGIAdapter3 *Adapter;
    HRESULT Hr;

    if (FAILED(Factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_UNSPECIFIED, IID_PPV_ARGS(&Adapter))))
        return;
    Hr = Create(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok_hex(Hr, S_OK);
    if (SUCCEEDED(Hr))
    {
        check_hr(Adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, RESERVED_BYTES), S_OK, "reserving 1 MB");
        Hr = Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info);
        check_hr(Hr, S_OK, "QueryVideoMemoryInfo");
        ok(Info.CurrentReservation == RESERVED_BYTES, "reservation is %I64u\n", Info.CurrentReservation);
        check_hr(Adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, ~0ull), E_INVALIDARG, "reserving everything");
        check_hr(Adapter->SetVideoMemoryReservation(9, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, 0), E_INVALIDARG, "reserving on node 9");
        check_hr(Adapter->SetVideoMemoryReservation(0, (DXGI_MEMORY_SEGMENT_GROUP)2, 0), E_INVALIDARG, "reserving in group 2");
        Hr = Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info);
        ok(Info.CurrentReservation == RESERVED_BYTES, "a refused reservation left %I64u\n", Info.CurrentReservation);
        check_hr(Adapter->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, 0), S_OK, "dropping the reservation");
        Hr = Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info);
        ok(Info.CurrentReservation == 0, "dropped reservation is %I64u\n", Info.CurrentReservation);
        trace("local budget %I64u, available %I64u, usage %I64u\n", Info.Budget, Info.AvailableForReservation, Info.CurrentUsage);
        Hr = Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &Info);
        trace("%#lx non-local budget %I64u, available %I64u, usage %I64u\n", Hr, Info.Budget, Info.AvailableForReservation, Info.CurrentUsage);
        Adapter->GetDesc1(&Desc);
        TestSharedLuid(Factory, Device, &Desc.AdapterLuid);
        Device->Release();
    }
    Adapter->Release();
}

static BOOL ChangeDisplay(const DEVMODEW *Current, DEVMODEW *Changed)
{
    DEVMODEW &Mode = *Changed;
    DWORD Index;

    Mode = *Current;
    Mode.dmDisplayOrientation = DMDO_180;
    Mode.dmFields |= DM_DISPLAYORIENTATION;
    if (ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL)
        return TRUE;
    for (Index = 0; EnumDisplaySettingsW(NULL, Index, &Mode); ++Index)
    {
        if (Mode.dmBitsPerPel == Current->dmBitsPerPel && Mode.dmPelsWidth != Current->dmPelsWidth)
            return ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL;
    }
    return FALSE;
}

/* A factory describes the displays it was created with. */
static void TestIsCurrent(PFN_CREATE2 Create2, IDXGIFactory7 *Factory)
{
    ULONG (WINAPI *Uniqueness)(void) = (ULONG (WINAPI *)(void))(void *)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "GdiEntry13");
    IDXGIFactory7 *Changed = NULL;
    DEVMODEW Current = {}, Mode = {};
    ULONG Before;
    LONG Result;

    Current.dmSize = sizeof(Current);
    ok(Uniqueness != NULL, "gdi32 has no display settings counter\n");
    if (!Uniqueness || !EnumDisplaySettingsExW(NULL, ENUM_CURRENT_SETTINGS, &Current, EDS_ROTATEDMODE))
        return;
    ok(Factory->IsCurrent(), "the factory is stale before any change\n");
    Before = Uniqueness();
    if (!ChangeDisplay(&Current, &Mode))
    {
        ok(Uniqueness() == Before && Factory->IsCurrent(), "a refused change made the factory stale\n");
        skip("the display refuses every change\n");
        return;
    }
    ok(Uniqueness() != Before, "the display changed and the counter stayed at %lu\n", Before);
    ok(!Factory->IsCurrent(), "the factory is current after a display change\n");
    check_hr(Create2(0, IID_PPV_ARGS(&Changed)), S_OK, "CreateDXGIFactory2 after the change");
    if (Changed)
        ok(Changed->IsCurrent(), "a factory created after the change is not current\n");
    Before = Uniqueness();
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, CDS_FULLSCREEN, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "asking for the mode of the display returned %ld\n", Result);
    ok(Uniqueness() == Before, "nothing changed and the counter went from %lu to %lu\n", Before, Uniqueness());
    if (Changed)
        ok(Changed->IsCurrent(), "a display that kept its mode made the factory stale\n");

    Result = ChangeDisplaySettingsExW(NULL, &Current, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "restoring the mode returned %ld\n", Result);
    ok(!Factory->IsCurrent(), "the factory became current again with its mode\n");
    if (Changed)
    {
        ok(!Changed->IsCurrent(), "the second factory is current after the mode was restored\n");
        Changed->Release();
    }
}

static BOOL FindRenderAdapter(DEVINST *Adapter)
{
    static WCHAR List[0x8000];
    WCHAR Ids[512];
    ULONG Size;

    if (CM_Get_Device_ID_ListW(L"ROOT", List, ARRAYSIZE(List), CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS)
        return FALSE;
    for (const WCHAR *Id = List; *Id; Id += wcslen(Id) + 1)
    {
        Size = sizeof(Ids) - sizeof(WCHAR);
        ZeroMemory(Ids, sizeof(Ids));
        if (CM_Locate_DevNodeW(Adapter, (DEVINSTID_W)Id, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS
                && CM_Get_DevNode_Registry_PropertyW(*Adapter, CM_DRP_HARDWAREID, NULL, Ids, &Size, 0) == CR_SUCCESS
                && !lstrcmpiW(Ids, L"ROOT\\BasicRender"))
            return TRUE;
    }
    return FALSE;
}

static void WINAPI AdapterCreated(HSWDEVICE Device, HRESULT Result, PVOID Context, PCWSTR Id)
{
    trace("the second adapter %ls returned %#lx\n", Id ? Id : L"", Result);
    SetEvent((HANDLE)Context);
}

/* Takes the place of a removal where the system refuses one. */
static void TestAdapterArrival(IDXGIFactory7 *Factory, HANDLE Event, ULONG (WINAPI *Population)(void), ULONG Before)
{
    static const WCHAR Ids[] = L"ROOT\\BasicRender\0";
    HANDLE Created = CreateEventW(NULL, TRUE, FALSE, NULL);
    SW_DEVICE_CREATE_INFO Info = {};
    HSWDEVICE Device = NULL;
    HRESULT Result;

    Info.cbSize = sizeof(Info);
    Info.pszInstanceId = L"SecondAdapter";
    Info.pszzHardwareIds = Ids;
    Info.CapabilityFlags = SWDeviceCapabilitiesRemovable | SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"DXGI adapter arrival test";
    Result = SwDeviceCreate(L"DxgiStatusTest", L"HTREE\\ROOT\\0", &Info, 0, NULL, AdapterCreated, Created, &Device);
    if (SUCCEEDED(Result) && WaitForSingleObject(Created, ADAPTER_EVENT_LIMIT) == WAIT_OBJECT_0
            && WaitForSingleObject(Event, ADAPTER_EVENT_LIMIT) == WAIT_OBJECT_0)
    {
        ok(Population && Population() != Before, "an adapter arrived and the counter stayed at %lu\n", Before);
        ok(!Factory->IsCurrent(), "the factory is current after an adapter arrived\n");
        ResetEvent(Event);
        SwDeviceClose(Device);
        Device = NULL;
        ok(WaitForSingleObject(Event, ADAPTER_EVENT_LIMIT) == WAIT_OBJECT_0, "the departure did not signal the event\n");
    }
    else
    {
        skip("no second adapter, SwDeviceCreate returned %#lx\n", Result);
    }
    if (Device)
        SwDeviceClose(Device);
    CloseHandle(Created);
}

/* A factory describes the adapters it was created with. */
static int UploadAcrossRemoval(HANDLE Ready, HANDLE Removed)
{
    PFN_CREATE Create = (PFN_CREATE)(void *)GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1");
    PFN_D3D11_CREATE_DEVICE CreateDevice = (PFN_D3D11_CREATE_DEVICE)(void *)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    D3D11_TEXTURE2D_DESC Desc = { UPLOAD_WIDTH, UPLOAD_HEIGHT, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, D3D11_RESOURCE_MISC_SHARED };
    static DWORD Pixels[UPLOAD_WIDTH * UPLOAD_HEIGHT];
    ID3D11Texture2D *First = NULL, *Second = NULL;
    ID3D11DeviceContext *Context = NULL;
    IDXGIAdapter1 *Adapter = NULL;
    ID3D11Device *Device = NULL;
    IDXGIFactory1 *Factory;
    DXGI_ADAPTER_DESC1 Info;

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (FAILED(Create(IID_PPV_ARGS(&Factory))))
        return UPLOAD_NO_DEVICE;
    for (UINT Index = 0; Factory->EnumAdapters1(Index, &Adapter) == S_OK; Index++)
    {
        Adapter->GetDesc1(&Info);
        if (Info.VendorId == 0x1414 && Info.DeviceId == 0x8c)
            break;
        Adapter->Release();
        Adapter = NULL;
    }
    if (!Adapter || FAILED(CreateDevice(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context))
            || FAILED(Device->CreateTexture2D(&Desc, NULL, &First)) || FAILED(Device->CreateTexture2D(&Desc, NULL, &Second)))
        return UPLOAD_NO_DEVICE;
    Context->UpdateSubresource(First, 0, NULL, Pixels, UPLOAD_WIDTH * sizeof(DWORD), 0);
    Context->CopyResource(Second, First);
    Context->Flush();
    SetEvent(Ready);
    WaitForSingleObject(Removed, INFINITE);
    Context->UpdateSubresource(First, 0, NULL, Pixels, UPLOAD_WIDTH * sizeof(DWORD), 0);
    Context->CopyResource(Second, First);
    Context->Flush();
    Second->Release();
    First->Release();
    Context->Release();
    Device->Release();
    Adapter->Release();
    Factory->Release();
    return UPLOAD_DONE;
}

static void StartUpload(PROCESS_INFORMATION *Child, HANDLE *Removed)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    char Command[MAX_PATH + 96];
    HANDLE Objects[2];
    char **Argv;

    Objects[0] = CreateEventW(&Attributes, TRUE, FALSE, NULL);
    *Removed = CreateEventW(&Attributes, TRUE, FALSE, NULL);
    winetest_get_mainargs(&Argv);
    snprintf(Command, sizeof(Command), "\"%s\" status_events upload %Ix %Ix", Argv[0], (ULONG_PTR)Objects[0], (ULONG_PTR)*Removed);
    if (CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, Child))
    {
        Objects[1] = Child->hProcess;
        WaitForMultipleObjects(2, Objects, FALSE, INFINITE);
    }
    ok(Child->hProcess != NULL, "the upload process did not start, error %lu\n", GetLastError());
    CloseHandle(Objects[0]);
}

static void FinishUpload(PROCESS_INFORMATION *Child, HANDLE Removed)
{
    DWORD Code = ~0u;

    SetEvent(Removed);
    if (Child->hProcess)
    {
        WaitForSingleObject(Child->hProcess, INFINITE);
        GetExitCodeProcess(Child->hProcess, &Code);
        if (Code == UPLOAD_NO_DEVICE)
            skip("no Direct3D 11 device on the software adapter\n");
        else
            ok(Code == UPLOAD_DONE, "uploading after the adapter left ended the process with %#lx\n", Code);
        CloseHandle(Child->hThread);
        CloseHandle(Child->hProcess);
    }
    CloseHandle(Removed);
}

static void TestAdapterPopulation(PFN_CREATE2 Create2, HANDLE Event)
{
    ULONG (WINAPI *Population)(void) = (ULONG (WINAPI *)(void))(void *)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), (LPCSTR)1004);
    IDXGIFactory7 *Factory = NULL, *Changed = NULL;
    PNP_VETO_TYPE Veto = PNP_VetoTypeUnknown;
    WCHAR VetoName[MAX_PATH] = {};
    ULONG Before = 0;
    PROCESS_INFORMATION Upload = {};
    HANDLE Removed;
    DWORD Cookie;
    DEVINST Adapter;
    CONFIGRET Result;

    ok(Population != NULL, "gdi32 has no adapter counter\n");
    if (!FindRenderAdapter(&Adapter))
    {
        skip("no software render adapter\n");
        return;
    }
    check_hr(Create2(0, IID_PPV_ARGS(&Factory)), S_OK, "CreateDXGIFactory2");
    if (!Factory)
        return;
    ResetEvent(Event);
    check_hr(Factory->RegisterAdaptersChangedEvent(Event, &Cookie), S_OK, "RegisterAdaptersChangedEvent");
    ok(Factory->IsCurrent(), "a new factory is not current\n");
    if (Population)
        Before = Population();

    StartUpload(&Upload, &Removed);
    Result = CM_Query_And_Remove_SubTreeW(Adapter, &Veto, VetoName, ARRAYSIZE(VetoName), CM_REMOVE_NO_RESTART);
    FinishUpload(&Upload, Removed);
    if (Result != CR_SUCCESS)
    {
        ok((!Population || Population() == Before) && Factory->IsCurrent(), "a refused removal made the factory stale\n");
        trace("the adapter refuses its removal: %lu, veto %d '%ls'\n", Result, Veto, VetoName);
        TestAdapterArrival(Factory, Event, Population, Before);
        Factory->Release();
        return;
    }
    ok(WaitForSingleObject(Event, ADAPTER_EVENT_LIMIT) == WAIT_OBJECT_0, "the removal did not signal the event\n");
    ok(Population && Population() != Before, "the adapter left and the counter stayed at %lu\n", Before);
    ok(!Factory->IsCurrent(), "the factory is current after an adapter left\n");
    check_hr(Create2(0, IID_PPV_ARGS(&Changed)), S_OK, "CreateDXGIFactory2 after the removal");
    if (Changed)
        ok(Changed->IsCurrent(), "a factory created after the removal is not current\n");

    ResetEvent(Event);
    Result = CM_Setup_DevNode(Adapter, CM_SETUP_DEVNODE_READY);
    ok(Result == CR_SUCCESS, "restarting the adapter returned %lu\n", Result);
    ok(WaitForSingleObject(Event, ADAPTER_EVENT_LIMIT) == WAIT_OBJECT_0, "the arrival did not signal the event\n");
    ok(!Factory->IsCurrent(), "the factory became current again with its adapter\n");
    if (Changed)
    {
        ok(!Changed->IsCurrent(), "the second factory is current after an adapter arrived\n");
        Changed->Release();
    }
    Factory->Release();
}

START_TEST(status_events)
{
    char **Argv;

    if (winetest_get_mainargs(&Argv) == 5 && !strcmp(Argv[2], "upload"))
        ExitProcess(UploadAcrossRemoval((HANDLE)(ULONG_PTR)_strtoui64(Argv[3], NULL, 16), (HANDLE)(ULONG_PTR)_strtoui64(Argv[4], NULL, 16)));

    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll");
    PFN_CREATE2 Create2 = (PFN_CREATE2)(void *)GetProcAddress(Dxgi, "CreateDXGIFactory2");
    IDXGIFactory7 *Factory = NULL, *Second = NULL;
    HANDLE First = CreateEventW(NULL, TRUE, FALSE, NULL), Other = CreateEventW(NULL, TRUE, FALSE, NULL);
    HWND Window = CreateWindowW(L"static", L"status_events", WS_POPUP, 0, 0, 32, 32, NULL, NULL, NULL, NULL);

    TestAdapterPopulation(Create2, First);
    check_hr(Create2(0, IID_PPV_ARGS(&Factory)), S_OK, "CreateDXGIFactory2");
    check_hr(Create2(0, IID_PPV_ARGS(&Second)), S_OK, "CreateDXGIFactory2");
    if (Factory && Second && Window && First && Other)
    {
        ok(Factory->IsCurrent(), "a new factory is not current\n");
        TestAdaptersChanged(Factory, Second, First, Other);
        TestStatus(Factory, Window, First, Other, FALSE);
        TestStatus(Factory, Window, First, Other, TRUE);
        TestAdapter(Factory, First, Other);
        TestArguments(Dxgi, Factory);
        TestSoftwareBudget(Factory);
        TestDevice(Factory);
        TestIsCurrent(Create2, Factory);
    }
    if (Factory) Factory->Release();
    if (Second) Second->Release();
    if (Window) DestroyWindow(Window);
    CloseHandle(First);
    CloseHandle(Other);
}
