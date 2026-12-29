/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for visuals and targets that belong to more than one dcomp device, as WebView2 hosts a page
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <winternl.h>
#include <stdio.h>

static const GUID IID_DesktopDevice = {0x5f4633fe, 0x1e08, 0x4cb8, {0x8c, 0x75, 0xce, 0x24, 0x33, 0x3f, 0x56, 0x02}};
static const GUID IID_DevicePartner = {0xd14b6158, 0xc3fa, 0x4bce, {0x9c, 0x1f, 0xb6, 0x1d, 0x86, 0x65, 0xea, 0xb0}};
static const GUID IID_Target = {0xeacdd04c, 0x117e, 0x4e17, {0x88, 0xf4, 0xd1, 0xb1, 0x2b, 0x0e, 0x3d, 0x89}};
static const GUID IID_Visual = {0x4d93059d, 0x097b, 0x4651, {0x9a, 0x60, 0xf0, 0xf2, 0x51, 0x16, 0xe2, 0xf3}};
static const GUID IID_Visual2 = {0xe8de1639, 0x4331, 0x4b26, {0xbc, 0x5f, 0x6a, 0x32, 0x1d, 0x34, 0x7a, 0x85}};
static const GUID IID_VisualPartner = {0x2c4eef28, 0x1bc0, 0x4736, {0xb7, 0xdd, 0xb6, 0x26, 0x92, 0xf9, 0xbd, 0x67}};
static const GUID IID_Surface = {0xbb8a4953, 0x2c99, 0x4f5a, {0x96, 0xf5, 0x48, 0x19, 0x02, 0x7f, 0xa3, 0xac}};

enum
{
    DeviceCommit = 3, DeviceWait = 4, DeviceCreateVisual = 6, DeviceTargetForHwnd = 24, DeviceSurfaceFromHwnd = 26,
    DeviceCreateShared = 27, DeviceGetHandle = 28, DeviceOpenShared = 29,
    VisualSetOffsetX = 4, VisualSetOffsetY = 6,
    VisualSetContent = 15, VisualAdd = 16, VisualRemove = 17, VisualRemoveAll = 18,
    TargetSetRoot = 3
};

#define METHOD(Object, Slot, Types) ((HRESULT (STDMETHODCALLTYPE *)Types)(*(void ***)(Object))[Slot])
#define CALL0(Object, Slot) METHOD(Object, Slot, (void *))(Object)
#define CALL1(Object, Slot, A) METHOD(Object, Slot, (void *, ULONG_PTR))(Object, (ULONG_PTR)(A))
#define CALL2(Object, Slot, A, B) \
    METHOD(Object, Slot, (void *, ULONG_PTR, ULONG_PTR))(Object, (ULONG_PTR)(A), (ULONG_PTR)(B))
#define CALL3(Object, Slot, A, B, C) \
    METHOD(Object, Slot, (void *, ULONG_PTR, ULONG_PTR, ULONG_PTR)) \
    (Object, (ULONG_PTR)(A), (ULONG_PTR)(B), (ULONG_PTR)(C))

#define RED   RGB(255, 0, 0)
#define GREEN RGB(0, 255, 0)
#define BLUE  RGB(0, 0, 255)
#define WHITE RGB(255, 255, 255)

static ID3D11Device *D3d;
static IDXGIDevice *Dxgi;
static HRESULT (WINAPI *pFlush)(void);

static BOOL
CreateDevices(IUnknown **Devices, UINT Count)
{
    HRESULT (WINAPI *pCreate)(IUnknown *, REFIID, void **);
    IUnknown *Device;
    HRESULT hr;
    UINT i;

    pCreate = (void *)GetProcAddress(LoadLibraryW(L"dcomp.dll"), "DCompositionCreateDevice3");
    pFlush = (void *)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    if (!pCreate || !pFlush)
        return FALSE;
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &D3d, NULL, NULL);
    ok(hr == S_OK, "D3D11CreateDevice gave 0x%08lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    ID3D11Device_QueryInterface(D3d, &IID_IDXGIDevice, (void **)&Dxgi);
    for (i = 0; i < Count; i++)
    {
        hr = pCreate((IUnknown *)Dxgi, &IID_DesktopDevice, (void **)&Device);
        if (SUCCEEDED(hr))
        {
            hr = IUnknown_QueryInterface(Device, &IID_DevicePartner, (void **)&Devices[i]);
            IUnknown_Release(Device);
        }
        ok(hr == S_OK, "device %u gave 0x%08lx\n", i, hr);
        if (FAILED(hr))
            return FALSE;
    }
    return TRUE;
}

static void
Release(IUnknown **Object)
{
    if (*Object)
        IUnknown_Release(*Object);
    *Object = NULL;
}

static HRESULT
Open(IUnknown *Device, HANDLE Handle, REFIID Iid, IUnknown **Out)
{
    HRESULT hr;

    *Out = (IUnknown *)1;
    hr = CALL3(Device, DeviceOpenShared, Handle, Iid, Out);
    ok(SUCCEEDED(hr) == (*Out != NULL) && *Out != (IUnknown *)1, "0x%08lx left %p\n", hr, *Out);
    if (FAILED(hr))
        *Out = NULL;
    return hr;
}

static ACCESS_MASK
HandleAccess(HANDLE Handle)
{
    PUBLIC_OBJECT_BASIC_INFORMATION Information = { 0 };

    NtQueryObject(Handle, ObjectBasicInformation, &Information, sizeof(Information), NULL);
    return Information.GrantedAccess;
}

static BOOL
SameObject(HANDLE First, HANDLE Second)
{
    BOOL (WINAPI *pCompare)(HANDLE, HANDLE);

    pCompare = (void *)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "CompareObjectHandles");
    return pCompare && pCompare(First, Second);
}

static HANDLE
WithAccess(HANDLE Handle, DWORD Access)
{
    HANDLE Duplicate = NULL;

    ok(DuplicateHandle(GetCurrentProcess(), Handle, GetCurrentProcess(), &Duplicate, Access, FALSE, 0),
       "error %lu\n", GetLastError());
    return Duplicate;
}

START_TEST(shared_resource)
{
    static const struct
    {
        const GUID *Iid;
        PCSTR Name;
        HRESULT Create;
    } Types[] =
    {
        { &IID_Target, "target", S_OK }, { &IID_Visual, "visual", S_OK }, { &IID_Visual2, "visual2", S_OK },
        { &IID_VisualPartner, "visual partner", S_OK }, { &IID_Surface, "surface", E_INVALIDARG },
        { &IID_IUnknown, "unknown", E_INVALIDARG }, { &IID_DesktopDevice, "device", E_INVALIDARG },
    };
    HRESULT (WINAPI *pCreatePair)(HANDLE *), (WINAPI *pCreateSurface)(DWORD, void *, HANDLE *);
    IUnknown *Devices[2], *Target, *Visual, *Other, *Third, *Child;
    HANDLE Handle, Second, Pair = NULL, Surface = NULL, Event;
    BYTE Buffer[256];
    PUBLIC_OBJECT_TYPE_INFORMATION *Type = (void *)Buffer;
    DWORD Flags;
    HRESULT hr;
    UINT i, j;

    if (!CreateDevices(Devices, 2))
    {
        skip("no composition device\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        winetest_push_context("%s", Types[i].Name);
        Target = (IUnknown *)1;
        hr = CALL2(Devices[0], DeviceCreateShared, Types[i].Iid, &Target);
        ok(hr == Types[i].Create, "got 0x%08lx\n", hr);
        if (hr != S_OK)
        {
            ok(!Target, "a refused type left %p\n", Target);
            winetest_pop_context();
            continue;
        }

        Handle = (HANDLE)1;
        hr = CALL2(Devices[0], DeviceGetHandle, Target, &Handle);
        ok(hr == S_OK, "no handle, 0x%08lx\n", hr);
        ok(HandleAccess(Handle) == 3, "access 0x%lx\n", HandleAccess(Handle));
        Flags = 77;
        ok(GetHandleInformation(Handle, &Flags) && !Flags, "flags 0x%lx\n", Flags);
        memset(Buffer, 0, sizeof(Buffer));
        NtQueryObject(Handle, ObjectTypeInformation, Buffer, sizeof(Buffer), NULL);
        ok(Type->TypeName.Buffer && !wcscmp(Type->TypeName.Buffer, L"Composition"), "type %ls\n",
           Type->TypeName.Buffer);
        hr = CALL2(Devices[0], DeviceGetHandle, Target, &Second);
        ok(hr == S_OK && Second != Handle && SameObject(Handle, Second), "0x%08lx, handles %p and %p\n",
           hr, Handle, Second);
        CloseHandle(Second);
        Second = (HANDLE)1;
        hr = CALL2(Devices[1], DeviceGetHandle, Target, &Second);
        ok(hr == E_INVALIDARG && !Second, "another device gave 0x%08lx and %p\n", hr, Second);

        for (j = 0; j < ARRAYSIZE(Types); j++)
        {
            HRESULT Expected = Types[j].Create != S_OK ? E_INVALIDARG : (i == 0) == (j == 0) ? E_ACCESSDENIED : S_OK;

            hr = Open(Devices[1], Handle, Types[j].Iid, &Other);
            ok(hr == Expected, "opened as %s: 0x%08lx instead of 0x%08lx\n", Types[j].Name, hr, Expected);
            if (Other)
            {
                hr = Open(Devices[1], Handle, Types[j].Iid, &Third);
                ok(hr == E_ACCESSDENIED, "opened twice as %s: 0x%08lx\n", Types[j].Name, hr);
                Release(&Third);
                Second = NULL;
                hr = CALL2(Devices[1], DeviceGetHandle, Other, &Second);
                ok(hr == S_OK && SameObject(Handle, Second), "handle of the opened one: 0x%08lx\n", hr);
                CloseHandle(Second);
            }
            Release(&Other);
        }
        CloseHandle(Handle);
        Release(&Target);
        winetest_pop_context();
    }

    hr = CALL2(Devices[0], DeviceCreateShared, &IID_Target, NULL);
    ok(hr == E_INVALIDARG, "no result pointer gave 0x%08lx\n", hr);
    Target = Visual = NULL;
    if (CALL2(Devices[0], DeviceCreateShared, &IID_Target, &Target) == S_OK &&
        CALL2(Devices[0], DeviceCreateShared, &IID_Visual, &Visual) == S_OK)
    {
        ok(CALL2(Devices[0], DeviceGetHandle, Target, NULL) == E_INVALIDARG, "no handle pointer was accepted\n");
        Handle = (HANDLE)1;
        hr = CALL2(Devices[0], DeviceGetHandle, NULL, &Handle);
        ok(hr == E_INVALIDARG && !Handle, "no resource gave 0x%08lx and %p\n", hr, Handle);
        ok(CALL1(Devices[0], DeviceCreateVisual, &Child) == S_OK, "no plain visual\n");
        Handle = (HANDLE)1;
        hr = CALL2(Devices[0], DeviceGetHandle, Child, &Handle);
        ok(hr == E_INVALIDARG && !Handle, "a plain visual gave 0x%08lx and %p\n", hr, Handle);

        hr = CALL3(Visual, VisualAdd, Child, TRUE, NULL);
        ok(hr == E_INVALIDARG, "a child of a shared visual gave 0x%08lx\n", hr);
        hr = CALL1(Visual, VisualRemove, Child);
        ok(hr == E_INVALIDARG, "removing it gave 0x%08lx\n", hr);
        hr = CALL0(Visual, VisualRemoveAll);
        ok(hr == E_FAIL, "removing all gave 0x%08lx\n", hr);
        hr = CALL3(Child, VisualAdd, Visual, TRUE, NULL);
        ok(hr == S_OK, "a shared visual as a child gave 0x%08lx\n", hr);
        Release(&Child);

        CALL2(Devices[0], DeviceGetHandle, Target, &Handle);
        for (i = 0; i < 4; i++)
        {
            Second = WithAccess(Handle, i);
            hr = Open(Devices[1], Second, &IID_Visual, &Other);
            ok(hr == ((i & 2) ? S_OK : E_ACCESSDENIED), "visual with access %u: 0x%08lx\n", i, hr);
            Release(&Other);
            CloseHandle(Second);
        }
        Release(&Target);
        hr = Open(Devices[1], Handle, &IID_Target, &Other);
        ok(hr == E_ACCESSDENIED, "the target before the release was committed: 0x%08lx\n", hr);
        Release(&Other);
        ok(CALL0(Devices[0], DeviceCommit) == S_OK, "no commit\n");
        hr = Open(Devices[1], Handle, &IID_Target, &Other);
        ok(hr == S_OK, "the target after the release: 0x%08lx\n", hr);
        Release(&Other);
        CloseHandle(Handle);

        CALL2(Devices[0], DeviceGetHandle, Visual, &Handle);
        for (i = 0; i < 4; i++)
        {
            Second = WithAccess(Handle, i);
            hr = Open(Devices[1], Second, &IID_Target, &Other);
            ok(hr == ((i & 1) ? S_OK : E_ACCESSDENIED), "target with access %u: 0x%08lx\n", i, hr);
            Release(&Other);
            CloseHandle(Second);
        }
        CloseHandle(Handle);
    }
    Release(&Target);
    Release(&Visual);

    pCreatePair = (void *)GetProcAddress(GetModuleHandleW(L"dcomp.dll"), MAKEINTRESOURCEA(1040));
    pCreateSurface = (void *)GetProcAddress(GetModuleHandleW(L"dcomp.dll"), "DCompositionCreateSurfaceHandle");
    ok(pCreatePair(&Pair) == S_OK, "no pair\n");
    ok(pCreateSurface(3, NULL, &Surface) == S_OK, "no surface\n");
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    for (i = 0; i < 2; i++)
    {
        const GUID *Iid = i ? &IID_Visual : &IID_Target;

        hr = Open(Devices[0], Pair, Iid, i ? &Visual : &Target);
        ok(hr == S_OK, "%u: a new pair gave 0x%08lx\n", i, hr);
        hr = Open(Devices[1], Pair, Iid, &Other);
        ok(hr == E_ACCESSDENIED, "%u: a second one gave 0x%08lx\n", i, hr);
        Release(&Other);
        hr = Open(Devices[0], Surface, Iid, &Other);
        ok(hr == E_HANDLE, "%u: a surface gave 0x%08lx\n", i, hr);
        Release(&Other);
        hr = Open(Devices[0], Event, Iid, &Other);
        ok(hr == E_HANDLE, "%u: an event gave 0x%08lx\n", i, hr);
        Release(&Other);
        hr = Open(Devices[0], NULL, Iid, &Other);
        ok(hr == E_HANDLE, "%u: no handle gave 0x%08lx\n", i, hr);
        Release(&Other);
        hr = CALL3(Devices[0], DeviceOpenShared, Pair, Iid, NULL);
        ok(hr == E_INVALIDARG, "%u: no result pointer gave 0x%08lx\n", i, hr);
    }
    Release(&Target);
    Release(&Visual);
    CloseHandle(Event);
    CloseHandle(Surface);
    CloseHandle(Pair);
    Release(&Devices[0]);
    Release(&Devices[1]);
}

static IUnknown *
CreateContent(IUnknown *Device, COLORREF Color)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = { 0 };
    float Values[4] = { GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1.0f };
    ID3D11RenderTargetView *View = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Texture2D *Texture = NULL;
    IDXGISwapChain1 *Chain = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGIAdapter *Adapter = NULL;
    IUnknown *Visual = NULL;

    IDXGIDevice_GetAdapter(Dxgi, &Adapter);
    IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void **)&Factory);
    Desc.Width = Desc.Height = 100;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    ok(IDXGIFactory2_CreateSwapChainForComposition(Factory, (IUnknown *)D3d, &Desc, NULL, &Chain) == S_OK,
       "no swap chain\n");
    if (Chain)
    {
        IDXGISwapChain1_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Texture);
        ID3D11Device_CreateRenderTargetView(D3d, (ID3D11Resource *)Texture, NULL, &View);
        ID3D11Device_GetImmediateContext(D3d, &Context);
        ID3D11DeviceContext_ClearRenderTargetView(Context, View, Values);
        ok(IDXGISwapChain1_Present(Chain, 0, 0) == S_OK, "no present\n");
        ok(CALL1(Device, DeviceCreateVisual, &Visual) == S_OK, "no visual\n");
        ok(CALL1(Visual, VisualSetContent, Chain) == S_OK, "no content\n");
        ID3D11DeviceContext_Release(Context);
        ID3D11RenderTargetView_Release(View);
        ID3D11Texture2D_Release(Texture);
        IDXGISwapChain1_Release(Chain);
    }
    IDXGIFactory2_Release(Factory);
    IDXGIAdapter_Release(Adapter);
    return Visual;
}

static void
Show(IUnknown *Device)
{
    ok(CALL0(Device, DeviceCommit) == S_OK, "no commit\n");
    ok(CALL0(Device, DeviceWait) == S_OK, "no completion\n");
    pFlush();
    pFlush();
}

static COLORREF
PixelOf(HWND Window)
{
    POINT Point = { 30, 30 };
    COLORREF Color;
    HDC Dc = GetDC(NULL);

    ClientToScreen(Window, &Point);
    Color = GetPixel(Dc, Point.x, Point.y);
    ReleaseDC(NULL, Dc);
    return Color;
}

static HWND
CreateHost(void)
{
    WNDCLASSW Class = { 0 };
    HWND Window;
    MSG Message;

    Class.lpfnWndProc = DefWindowProcW;
    Class.lpszClassName = L"SharedResource";
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 200, 200, 150, 150,
                             NULL, NULL, NULL, NULL);
    UpdateWindow(Window);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    return Window;
}

static void
RunChild(char **Arguments)
{
    HANDLE Handle, Ready, Finish;
    IUnknown *Device, *Target, *Content;
    HRESULT hr;

    Handle = (HANDLE)(ULONG_PTR)strtoul(Arguments[3], NULL, 16);
    Ready = (HANDLE)(ULONG_PTR)strtoul(Arguments[4], NULL, 16);
    Finish = (HANDLE)(ULONG_PTR)strtoul(Arguments[5], NULL, 16);
    if (CreateDevices(&Device, 1))
    {
        hr = Open(Device, Handle, &IID_Target, &Target);
        ok(hr == S_OK, "the child got no target, 0x%08lx\n", hr);
        Content = CreateContent(Device, RED);
        if (Target && Content)
        {
            ok(CALL1(Target, TargetSetRoot, Content) == S_OK, "the child set no root\n");
            Show(Device);
        }
    }
    SetEvent(Ready);
    WaitForSingleObject(Finish, INFINITE);
}

START_TEST(shared_resource_content)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    HWND Window;
    IUnknown *Devices[2], *Root = NULL, *WindowTarget = NULL, *Target = NULL, *Visual = NULL, *Red, *Green;
    HANDLE Handle = NULL, Shared = NULL, Ready, Finish, Waits[2];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char Command[MAX_PATH + 100], **Arguments;
    HRESULT hr;

    if (winetest_get_mainargs(&Arguments) == 6)
    {
        RunChild(Arguments);
        return;
    }
    if (!CreateDevices(Devices, 2))
    {
        skip("no composition device\n");
        return;
    }

    Window = CreateHost();

    ok(CALL3(Devices[1], DeviceTargetForHwnd, Window, TRUE, &WindowTarget) == S_OK, "no window target\n");
    ok(CALL1(Devices[1], DeviceCreateVisual, &Root) == S_OK, "no root\n");
    ok(CALL1(WindowTarget, TargetSetRoot, Root) == S_OK, "no root set\n");
    Show(Devices[1]);
    ok(PixelOf(Window) == WHITE, "empty: 0x%06lx\n", PixelOf(Window));

    hr = CALL2(Devices[0], DeviceCreateShared, &IID_Target, &Target);
    ok(hr == S_OK, "no shared target, 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    ok(CALL2(Devices[0], DeviceGetHandle, Target, &Handle) == S_OK, "no handle\n");
    ok(Open(Devices[1], Handle, &IID_Visual, &Visual) == S_OK, "no visual for the target\n");
    ok(CALL3(Root, VisualAdd, Visual, TRUE, NULL) == S_OK, "the visual was not added\n");
    CloseHandle(Handle);
    Show(Devices[1]);
    ok(PixelOf(Window) == WHITE, "no content: 0x%06lx\n", PixelOf(Window));
    Red = CreateContent(Devices[0], RED);
    Green = CreateContent(Devices[0], GREEN);
    ok(CALL1(Target, TargetSetRoot, Red) == S_OK, "no shared root\n");
    Show(Devices[0]);
    ok(PixelOf(Window) == RED, "content of the other device: 0x%06lx\n", PixelOf(Window));
    ok(CALL1(Target, TargetSetRoot, Green) == S_OK, "no other shared root\n");
    Show(Devices[0]);
    ok(PixelOf(Window) == GREEN, "changed content: 0x%06lx\n", PixelOf(Window));
    ok(CALL1(Target, TargetSetRoot, NULL) == S_OK, "the root was not removed\n");
    Show(Devices[0]);
    ok(PixelOf(Window) == WHITE, "removed content: 0x%06lx\n", PixelOf(Window));
    ok(CALL0(Root, VisualRemoveAll) == S_OK, "the visual was not removed\n");
    Release(&Red);
    Release(&Green);
    Release(&Visual);
    Release(&Target);

    hr = CALL2(Devices[1], DeviceCreateShared, &IID_Visual, &Visual);
    ok(hr == S_OK, "no shared visual, 0x%08lx\n", hr);
    ok(CALL2(Devices[1], DeviceGetHandle, Visual, &Handle) == S_OK, "no handle\n");
    ok(DuplicateHandle(GetCurrentProcess(), Handle, GetCurrentProcess(), &Shared, 0, TRUE, DUPLICATE_SAME_ACCESS),
       "error %lu\n", GetLastError());
    ok(CALL3(Root, VisualAdd, Visual, TRUE, NULL) == S_OK, "the visual was not added\n");
    Show(Devices[1]);
    Ready = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    Finish = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    winetest_get_mainargs(&Arguments);
    sprintf(Command, "\"%s\" shared_resource_content child %lx %lx %lx", Arguments[0], (ULONG)(ULONG_PTR)Shared,
            (ULONG)(ULONG_PTR)Ready, (ULONG)(ULONG_PTR)Finish);
    if (CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        Waits[0] = Ready;
        Waits[1] = Process.hProcess;
        ok(WaitForMultipleObjects(2, Waits, FALSE, INFINITE) == WAIT_OBJECT_0, "the child ended early\n");
        ok(PixelOf(Window) == RED, "content of the other process: 0x%06lx\n", PixelOf(Window));
        hr = Open(Devices[0], Handle, &IID_Target, &Target);
        ok(hr == E_ACCESSDENIED, "the target of the child was opened, 0x%08lx\n", hr);
        SetEvent(Finish);
        wait_child_process(Process.hProcess);
        hr = Open(Devices[0], Handle, &IID_Target, &Target);
        ok(hr == S_OK, "the target is still taken, 0x%08lx\n", hr);
        Release(&Target);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    else
        ok(0, "no child, error %lu\n", GetLastError());
    CloseHandle(Ready);
    CloseHandle(Finish);
    CloseHandle(Shared);
    CloseHandle(Handle);

Cleanup:
    Release(&Visual);
    Release(&Root);
    Release(&WindowTarget);
    Release(&Devices[0]);
    Release(&Devices[1]);
    DestroyWindow(Window);
}

static void
SetOffset(IUnknown *Visual, FLOAT X)
{
    ok(METHOD(Visual, VisualSetOffsetX, (void *, FLOAT))(Visual, X) == S_OK, "no offset\n");
}

START_TEST(visual_other_device)
{
    IUnknown *Devices[2], *Root = NULL, *WindowTarget = NULL, *Red, *Green, *Blue, *Plain;
    ULONG Count;
    HWND Window;
    HRESULT hr;

    if (!CreateDevices(Devices, 2))
    {
        skip("no composition device\n");
        return;
    }
    Window = CreateHost();
    ok(CALL3(Devices[0], DeviceTargetForHwnd, Window, TRUE, &WindowTarget) == S_OK, "no window target\n");
    ok(CALL1(Devices[0], DeviceCreateVisual, &Root) == S_OK, "no root\n");
    ok(CALL1(Devices[1], DeviceCreateVisual, &Plain) == S_OK, "no visual\n");
    hr = CALL1(WindowTarget, TargetSetRoot, Plain);
    ok(hr == E_INVALIDARG, "the visual of the other device as the root gave 0x%08lx\n", hr);
    ok(CALL1(WindowTarget, TargetSetRoot, Root) == S_OK, "no root set\n");

    Red = CreateContent(Devices[1], RED);
    hr = CALL3(Root, VisualAdd, Red, TRUE, NULL);
    ok(hr == S_OK, "adding it gave 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    hr = CALL3(Root, VisualAdd, Red, TRUE, NULL);
    ok(hr == E_INVALIDARG, "adding it again gave 0x%08lx\n", hr);
    Show(Devices[0]);
    ok(PixelOf(Window) == WHITE, "before its device committed: 0x%06lx\n", PixelOf(Window));
    Show(Devices[1]);
    ok(PixelOf(Window) == RED, "after its device committed: 0x%06lx\n", PixelOf(Window));
    SetOffset(Red, 40.0f);
    Show(Devices[1]);
    ok(PixelOf(Window) == WHITE, "moved away: 0x%06lx\n", PixelOf(Window));
    SetOffset(Red, 0.0f);
    Show(Devices[1]);
    ok(PixelOf(Window) == RED, "moved back: 0x%06lx\n", PixelOf(Window));

    hr = CALL1(Root, VisualRemove, Plain);
    ok(hr == E_INVALIDARG, "removing one that is no child gave 0x%08lx\n", hr);
    hr = CALL1(Root, VisualRemove, Red);
    ok(hr == S_OK, "removing it gave 0x%08lx\n", hr);
    Show(Devices[0]);
    ok(PixelOf(Window) == WHITE, "removed: 0x%06lx\n", PixelOf(Window));
    ok(CALL3(Root, VisualAdd, Red, TRUE, NULL) == S_OK, "it was not added again\n");
    Show(Devices[0]);
    ok(PixelOf(Window) == WHITE, "added again, before its device committed: 0x%06lx\n", PixelOf(Window));
    Show(Devices[1]);
    ok(PixelOf(Window) == RED, "added again: 0x%06lx\n", PixelOf(Window));

    Green = CreateContent(Devices[0], GREEN);
    hr = CALL3(Root, VisualAdd, Green, TRUE, Red);
    ok(hr == S_OK, "adding above it gave 0x%08lx\n", hr);
    Show(Devices[0]);
    ok(PixelOf(Window) == GREEN, "above it: 0x%06lx\n", PixelOf(Window));
    ok(CALL1(Root, VisualRemove, Green) == S_OK, "the own visual was not removed\n");
    hr = CALL3(Root, VisualAdd, Green, FALSE, Red);
    ok(hr == S_OK, "adding below it gave 0x%08lx\n", hr);
    Show(Devices[0]);
    ok(PixelOf(Window) == RED, "below it: 0x%06lx\n", PixelOf(Window));

    Blue = CreateContent(Devices[0], BLUE);
    ok(CALL3(Red, VisualAdd, Blue, TRUE, NULL) == S_OK, "no child of it\n");
    Show(Devices[0]);
    Show(Devices[1]);
    ok(PixelOf(Window) == BLUE, "a child of it: 0x%06lx\n", PixelOf(Window));
    ok(CALL0(Red, VisualRemoveAll) == S_OK, "its child was not removed\n");
    Show(Devices[1]);
    ok(PixelOf(Window) == RED, "without its child: 0x%06lx\n", PixelOf(Window));

    Count = IUnknown_Release(Red);
    Red = NULL;
    ok(Count == 0, "its parent holds %lu references\n", Count);
    Show(Devices[1]);
    ok(PixelOf(Window) == GREEN, "released: 0x%06lx\n", PixelOf(Window));
    ok(CALL0(Root, VisualRemoveAll) == S_OK, "the children were not removed\n");
    Show(Devices[0]);
    ok(PixelOf(Window) == WHITE, "all removed: 0x%06lx\n", PixelOf(Window));
    Release(&Green);
    Release(&Blue);

Cleanup:
    Release(&Red);
    Release(&Plain);
    Release(&Root);
    Release(&WindowTarget);
    Release(&Devices[0]);
    Release(&Devices[1]);
    DestroyWindow(Window);
}

static LRESULT CALLBACK
SourceProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PAINTSTRUCT Paint;
    HBRUSH Brush;
    RECT Client;

    if (Message != WM_PAINT)
        return DefWindowProcW(Window, Message, WParam, LParam);
    GetClientRect(Window, &Client);
    BeginPaint(Window, &Paint);
    Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));
    FillRect(Paint.hdc, &Client, Brush);
    DeleteObject(Brush);
    EndPaint(Window, &Paint);
    return 0;
}

static void
Paint(HWND Window, COLORREF Color)
{
    SetWindowLongPtrW(Window, GWLP_USERDATA, Color);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    pFlush();
    pFlush();
}

static HWND
CreateSource(DWORD ExStyle, DWORD Style, HWND Parent, LONG Size, COLORREF Color)
{
    HWND Window = CreateWindowExW(ExStyle, L"WindowSurfaceSource", L"", Style, Parent ? 0 : 500, Parent ? 0 : 200,
                                  Size, Size, Parent, NULL, NULL, NULL);

    ok(Window != NULL, "no window, error %lu\n", GetLastError());
    if (ExStyle & WS_EX_LAYERED)
        SetLayeredWindowAttributes(Window, 0, 0, LWA_ALPHA);
    Paint(Window, Color);
    return Window;
}

static HRESULT
FromWindow(IUnknown *Device, HWND Window, IUnknown **Out)
{
    HRESULT hr;

    *Out = (IUnknown *)1;
    hr = CALL2(Device, DeviceSurfaceFromHwnd, Window, Out);
    ok(SUCCEEDED(hr) == (*Out != NULL) && *Out != (IUnknown *)1, "0x%08lx left %p\n", hr, *Out);
    if (FAILED(hr))
        *Out = NULL;
    return hr;
}

static void
Settle(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    pFlush();
    pFlush();
}

static COLORREF
ShowWindowSurface(IUnknown *Device, IUnknown *Visual, HWND Host, HWND Source)
{
    IUnknown *Surface;
    COLORREF Color;
    HRESULT hr;

    hr = FromWindow(Device, Source, &Surface);
    ok(hr == S_OK, "the window gave 0x%08lx\n", hr);
    if (FAILED(hr))
        return CLR_INVALID;
    hr = CALL1(Visual, VisualSetContent, Surface);
    ok(hr == S_OK, "the content gave 0x%08lx\n", hr);
    Show(Device);
    Color = PixelOf(Host);
    ok(CALL1(Visual, VisualSetContent, NULL) == S_OK, "the content stayed\n");
    Release(&Surface);
    Show(Device);
    ok(PixelOf(Host) == WHITE, "without content: 0x%06lx\n", PixelOf(Host));
    return Color;
}

START_TEST(window_surface)
{
    static const DWORD Plain = WS_POPUP | WS_VISIBLE;
    HRESULT (WINAPI *pSetAttribute)(HWND, DWORD, LPCVOID, DWORD);
    IUnknown *Devices[2], *Root = NULL, *Foreign = NULL, *Target = NULL, *Surface = NULL, *Other = NULL;
    IUnknown *ChildTarget = NULL, *Content;
    WNDCLASSW Class = { 0 };
    HWND Host, Source, Child;
    BOOL Cloak = TRUE;
    COLORREF Color;
    HRESULT hr;

    if (!CreateDevices(Devices, 2))
    {
        skip("no composition device\n");
        return;
    }
    pSetAttribute = (void *)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), "DwmSetWindowAttribute");
    Class.lpfnWndProc = SourceProc;
    Class.lpszClassName = L"WindowSurfaceSource";
    RegisterClassW(&Class);
    Host = CreateHost();
    ok(CALL3(Devices[0], DeviceTargetForHwnd, Host, TRUE, &Target) == S_OK, "no window target\n");
    ok(CALL1(Devices[0], DeviceCreateVisual, &Root) == S_OK, "no root\n");
    ok(CALL1(Devices[1], DeviceCreateVisual, &Foreign) == S_OK, "no visual\n");
    ok(CALL1(Target, TargetSetRoot, Root) == S_OK, "no root set\n");

    hr = CALL2(Devices[0], DeviceSurfaceFromHwnd, Host, NULL);
    ok(hr == E_INVALIDARG, "no result pointer gave 0x%08lx\n", hr);
    hr = FromWindow(Devices[0], NULL, &Other);
    ok(hr == E_INVALIDARG, "no window gave 0x%08lx\n", hr);
    hr = FromWindow(Devices[0], (HWND)(ULONG_PTR)0x1234567, &Other);
    ok(hr == E_INVALIDARG, "a bad window gave 0x%08lx\n", hr);
    hr = FromWindow(Devices[0], GetDesktopWindow(), &Other);
    ok(hr == E_INVALIDARG, "the desktop gave 0x%08lx\n", hr);
    ok(FindWindowW(L"Shell_TrayWnd", NULL) != NULL, "no window of another process\n");
    hr = FromWindow(Devices[0], FindWindowW(L"Shell_TrayWnd", NULL), &Other);
    ok(hr == E_INVALIDARG, "a window of another process gave 0x%08lx\n", hr);

    Source = CreateSource(0, Plain, NULL, 80, RED);
    Color = ShowWindowSurface(Devices[0], Root, Host, Source);
    ok(Color == RED, "a plain window: 0x%06lx\n", Color);
    Child = CreateSource(0, WS_CHILD | WS_VISIBLE, Source, 60, GREEN);
    Color = ShowWindowSurface(Devices[0], Root, Host, Child);
    ok(Color == WHITE, "a child window: 0x%06lx\n", Color);
    Color = ShowWindowSurface(Devices[0], Root, Host, Source);
    ok(Color == GREEN, "a window with a child: 0x%06lx\n", Color);
    DestroyWindow(Source);
    Source = CreateSource(0, WS_POPUP, NULL, 80, RED);
    Color = ShowWindowSurface(Devices[0], Root, Host, Source);
    ok(Color == WHITE, "a hidden window: 0x%06lx\n", Color);
    DestroyWindow(Source);
    Source = CreateSource(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL, 200, BLUE);
    Color = ShowWindowSurface(Devices[0], Root, Host, Source);
    ok(Color == BLUE, "a window with a frame: 0x%06lx\n", Color);
    DestroyWindow(Source);

    Source = CreateSource(WS_EX_LAYERED, Plain, NULL, 80, RED);
    hr = FromWindow(Devices[0], Source, &Surface);
    ok(hr == S_OK, "a transparent window gave 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    ok(IUnknown_QueryInterface(Surface, &IID_Surface, (void **)&Other) == E_NOINTERFACE, "it is a surface\n");
    ok(IUnknown_QueryInterface(Surface, &IID_IDXGIObject, (void **)&Other) == E_NOINTERFACE, "it is of DXGI\n");
    hr = CALL1(Foreign, VisualSetContent, Surface);
    ok(hr == E_INVALIDARG, "a visual of the other device gave 0x%08lx\n", hr);
    ok(CALL1(Root, VisualSetContent, Surface) == S_OK, "no content set\n");
    Settle();
    ok(PixelOf(Host) == WHITE, "before the commit: 0x%06lx\n", PixelOf(Host));
    Show(Devices[0]);
    ok(PixelOf(Host) == RED, "a transparent window: 0x%06lx\n", PixelOf(Host));
    Paint(Source, GREEN);
    ok(PixelOf(Host) == GREEN, "painted again: 0x%06lx\n", PixelOf(Host));
    SetLayeredWindowAttributes(Source, 0, 128, LWA_ALPHA);
    Settle();
    ok(PixelOf(Host) == GREEN, "with half its opacity: 0x%06lx\n", PixelOf(Host));
    SetLayeredWindowAttributes(Source, 0, 0, LWA_ALPHA);
    SetWindowPos(Source, NULL, -2000, -2000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle();
    ok(PixelOf(Host) == GREEN, "off the screen: 0x%06lx\n", PixelOf(Host));
    Paint(Source, BLUE);
    ok(PixelOf(Host) == BLUE, "painted off the screen: 0x%06lx\n", PixelOf(Host));
    pSetAttribute(Source, 13, &Cloak, sizeof(Cloak));
    Settle();
    ok(PixelOf(Host) == BLUE, "cloaked: 0x%06lx\n", PixelOf(Host));
    Cloak = FALSE;
    pSetAttribute(Source, 13, &Cloak, sizeof(Cloak));
    SetWindowPos(Source, NULL, 0, 0, 20, 20, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Settle();
    ok(PixelOf(Host) == WHITE, "made smaller: 0x%06lx\n", PixelOf(Host));
    SetWindowPos(Source, NULL, 0, 0, 80, 80, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Paint(Source, BLUE);
    ok(PixelOf(Host) == BLUE, "made larger: 0x%06lx\n", PixelOf(Host));
    ShowWindow(Source, SW_HIDE);
    Settle();
    ok(PixelOf(Host) == BLUE, "hidden after it was shown: 0x%06lx\n", PixelOf(Host));
    ShowWindow(Source, SW_SHOWNA);
    Settle();
    ok(PixelOf(Host) == BLUE, "shown again: 0x%06lx\n", PixelOf(Host));
    SetOffset(Root, 40.0f);
    Show(Devices[0]);
    ok(PixelOf(Host) == WHITE, "moved away: 0x%06lx\n", PixelOf(Host));
    SetOffset(Root, 0.0f);
    Show(Devices[0]);
    ok(PixelOf(Host) == BLUE, "moved back: 0x%06lx\n", PixelOf(Host));
    DestroyWindow(Source);
    Settle();
    ok(PixelOf(Host) == WHITE, "destroyed: 0x%06lx\n", PixelOf(Host));
    ok(CALL1(Root, VisualSetContent, Surface) == S_OK, "it was refused after its window\n");
    Release(&Surface);

    Source = CreateSource(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP, Plain, NULL, 100, RED);
    Child = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, L"SharedResource", L"", WS_CHILD | WS_VISIBLE, 20, 20, 60, 60,
                            Source, NULL, NULL, NULL);
    ok(CALL3(Devices[1], DeviceTargetForHwnd, Child, TRUE, &ChildTarget) == S_OK, "no target of the child\n");
    Content = CreateContent(Devices[1], GREEN);
    ok(CALL1(ChildTarget, TargetSetRoot, Content) == S_OK, "no root of the child\n");
    Show(Devices[1]);
    hr = FromWindow(Devices[0], Source, &Surface);
    ok(hr == S_OK, "a window without a bitmap gave 0x%08lx\n", hr);
    ok(CALL1(Root, VisualSetContent, Surface) == S_OK, "no content set\n");
    Show(Devices[0]);
    ok(PixelOf(Host) == GREEN, "the visuals of its child: 0x%06lx\n", PixelOf(Host));
    SetOffset(Content, 40.0f);
    Show(Devices[1]);
    ok(PixelOf(Host) == WHITE, "its visual moved away: 0x%06lx\n", PixelOf(Host));
    SetOffset(Content, 0.0f);
    Show(Devices[1]);
    ok(PixelOf(Host) == GREEN, "its visual moved back: 0x%06lx\n", PixelOf(Host));
    ShowWindow(Source, SW_HIDE);
    Settle();
    ok(PixelOf(Host) == WHITE, "hidden with its child: 0x%06lx\n", PixelOf(Host));
    ShowWindow(Source, SW_SHOWNA);
    Settle();
    ok(PixelOf(Host) == GREEN, "shown with its child: 0x%06lx\n", PixelOf(Host));
    Release(&Content);
    Release(&ChildTarget);

Cleanup:
    DestroyWindow(Source);
    Release(&Surface);
    Release(&Foreign);
    Release(&Root);
    Release(&Target);
    Release(&Devices[0]);
    Release(&Devices[1]);
    DestroyWindow(Host);
}

/* A solid frame for a window. The hardware driver type matters: a WARP frame reaches the compositor another way. */
static IDXGISwapChain1 *
CreateWindowChain(ID3D11Device *Device, HWND Window, UINT Size)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = { 0 };
    IDXGISwapChain1 *Chain = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *Dxgi2 = NULL;
    HRESULT hr;

    ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&Dxgi2);
    IDXGIDevice_GetAdapter(Dxgi2, &Adapter);
    IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void **)&Factory);
    Desc.Width = Desc.Height = Size;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    hr = IDXGIFactory2_CreateSwapChainForHwnd(Factory, (IUnknown *)Device, Window, &Desc, NULL, NULL, &Chain);
    ok(hr == S_OK, "no swap chain, 0x%08lx\n", hr);
    IDXGIFactory2_Release(Factory);
    IDXGIAdapter_Release(Adapter);
    IDXGIDevice_Release(Dxgi2);
    return Chain;
}

static void
PresentColor(ID3D11Device *Device, IDXGISwapChain1 *Chain, COLORREF Color)
{
    FLOAT Values[4] = { GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1.0f };
    ID3D11RenderTargetView *View = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Texture2D *Texture = NULL;
    HRESULT hr;
    UINT i;

    IDXGISwapChain1_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void **)&Texture);
    ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Texture, NULL, &View);
    ID3D11Device_GetImmediateContext(Device, &Context);
    ID3D11DeviceContext_ClearRenderTargetView(Context, View, Values);
    hr = IDXGISwapChain1_Present(Chain, 1, 0);
    ok(hr == S_OK, "Present gave 0x%08lx\n", hr);
    ID3D11DeviceContext_Release(Context);
    ID3D11RenderTargetView_Release(View);
    ID3D11Texture2D_Release(Texture);
    /* The frame is shown when its drawing is done, not at the next flush */
    for (i = 0; i < 20; i++)
        pFlush();
}

static BOOL
BeginSources(IUnknown **Devices, HWND *Host, IUnknown **Target, IUnknown **Root)
{
    WNDCLASSW Class = { 0 };

    if (!CreateDevices(Devices, 2))
    {
        skip("no composition device\n");
        return FALSE;
    }
    Class.lpfnWndProc = SourceProc;
    Class.lpszClassName = L"WindowSurfaceSource";
    RegisterClassW(&Class);
    *Host = CreateHost();
    ok(CALL3(Devices[0], DeviceTargetForHwnd, *Host, TRUE, Target) == S_OK, "no window target\n");
    ok(CALL1(Devices[0], DeviceCreateVisual, Root) == S_OK, "no root\n");
    ok(CALL1(*Target, TargetSetRoot, *Root) == S_OK, "no root set\n");
    return TRUE;
}

static void
SetSource(IUnknown *Device, IUnknown *Visual, HWND Source)
{
    IUnknown *Surface;
    HRESULT hr;

    hr = FromWindow(Device, Source, &Surface);
    ok(hr == S_OK, "the window gave 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ok(CALL1(Visual, VisualSetContent, Surface) == S_OK, "no content set\n");
    Release(&Surface);
    Show(Device);
    Settle();
}

START_TEST(window_surface_child_frames)
{
    IUnknown *Devices[2], *Root = NULL, *Target = NULL, *Topmost = NULL, *Content = NULL;
    IDXGISwapChain1 *First = NULL, *Second = NULL;
    HRESULT (WINAPI *pSetAttribute)(HWND, DWORD, LPCVOID, DWORD);
    HWND Host, Source, Children[2];
    ID3D11Device *Device = NULL;
    DWORD Round = 2;
    HRESULT hr;
    UINT i;

    if (!BeginSources(Devices, &Host, &Target, &Root))
        return;
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(hr))
        skip("no device of the hardware type, 0x%08lx\n", hr);
    Source = CreateSource(0, WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, NULL, 100, BLUE);
    for (i = 0; i < 2; i++)
    {
        Children[i] = CreateWindowExW(0, L"SharedResource", L"", WS_CHILD | WS_VISIBLE, i * 60, 0, 60 - i * 20, 60,
                                      Source, NULL, NULL, NULL);
        ValidateRect(Children[i], NULL);
    }
    if (FAILED(hr) || !(First = CreateWindowChain(Device, Children[0], 60)))
        goto Cleanup;
    PresentColor(Device, First, RED);
    SetSource(Devices[0], Root, Source);
    ok(PixelOf(Source) == RED, "the window: 0x%06lx\n", PixelOf(Source));
    ok(PixelOf(Host) == RED, "the frame of its child: 0x%06lx\n", PixelOf(Host));
    PresentColor(Device, First, GREEN);
    ok(PixelOf(Host) == GREEN, "the next frame: 0x%06lx\n", PixelOf(Host));

    if (!(Second = CreateWindowChain(Device, Children[1], 40)))
        goto Cleanup;
    PresentColor(Device, Second, RED);
    SetOffset(Root, -60.0f);
    Show(Devices[0]);
    ok(PixelOf(Host) == RED, "the frame of the second child: 0x%06lx\n", PixelOf(Host));
    PresentColor(Device, Second, WHITE);
    PresentColor(Device, First, RED);
    PresentColor(Device, Second, GREEN);
    ok(PixelOf(Host) == GREEN, "the next frame of the second child: 0x%06lx\n", PixelOf(Host));
    SetOffset(Root, 0.0f);
    Show(Devices[0]);
    ok(PixelOf(Host) == RED, "the first child again: 0x%06lx\n", PixelOf(Host));

    ok(CALL3(Devices[1], DeviceTargetForHwnd, Source, TRUE, &Topmost) == S_OK, "no topmost target\n");
    Content = CreateContent(Devices[1], GREEN);
    ok(CALL1(Topmost, TargetSetRoot, Content) == S_OK, "no topmost root\n");
    Show(Devices[1]);
    Settle();
    ok(PixelOf(Source) == GREEN, "the window with a topmost visual: 0x%06lx\n", PixelOf(Source));
    ok(PixelOf(Host) == GREEN, "a topmost visual above the frames: 0x%06lx\n", PixelOf(Host));
    SetOffset(Content, 200.0f);
    Show(Devices[1]);
    Settle();
    ok(PixelOf(Host) == RED, "without it: 0x%06lx\n", PixelOf(Host));

    /* The corners of the window on the screen are not those of its picture */
    pSetAttribute = (void *)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), "DwmSetWindowAttribute");
    pSetAttribute(Source, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &Round, sizeof(Round));
    SetOffset(Root, 30.0f);
    ok(METHOD(Root, VisualSetOffsetY, (void *, FLOAT))(Root, 30.0f) == S_OK, "no vertical offset\n");
    Show(Devices[0]);
    PresentColor(Device, First, GREEN);
    ok(PixelOf(Host) == GREEN, "the corner of a round window: 0x%06lx\n", PixelOf(Host));
    SetOffset(Root, 0.0f);
    ok(METHOD(Root, VisualSetOffsetY, (void *, FLOAT))(Root, 0.0f) == S_OK, "no vertical offset\n");
    Show(Devices[0]);

    ShowWindow(Children[0], SW_HIDE);
    Paint(Source, BLUE);
    Settle();
    ok(PixelOf(Host) == BLUE, "with the child hidden: 0x%06lx\n", PixelOf(Host));

Cleanup:
    if (First)
        IDXGISwapChain1_Release(First);
    if (Second)
        IDXGISwapChain1_Release(Second);
    if (Device)
        ID3D11Device_Release(Device);
    DestroyWindow(Source);
    Release(&Content);
    Release(&Topmost);
    Release(&Root);
    Release(&Target);
    Release(&Devices[0]);
    Release(&Devices[1]);
    DestroyWindow(Host);
}

/* A window with more pixels in a row than a Direct3D 11 texture can have */
START_TEST(window_surface_large)
{
    IUnknown *Devices[2], *Root = NULL, *Target = NULL;
    HWND Host, Source, Other;
    RECT Client;

    if (!BeginSources(Devices, &Host, &Target, &Root))
        return;
    Source = CreateSource(0, WS_POPUP | WS_VISIBLE, NULL, 80, RED);
    Other = CreateSource(WS_EX_TOPMOST, WS_POPUP | WS_VISIBLE, NULL, 80, BLUE);
    SetWindowPos(Other, NULL, 200, 400, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(Source, NULL, 0, 0, 16384, 80, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Paint(Source, RED);
    SetSource(Devices[0], Root, Source);
    ok(PixelOf(Host) == RED, "16384 wide: 0x%06lx\n", PixelOf(Host));
    SetWindowPos(Source, NULL, 0, 0, 16385, 80, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Paint(Source, GREEN);
    Settle();
    ok(GetClientRect(Source, &Client) && Client.right == 16385, "it is %ld wide\n", Client.right);
    ok(PixelOf(Host) == GREEN, "16385 wide: 0x%06lx\n", PixelOf(Host));
    Paint(Other, GREEN);
    ok(PixelOf(Other) == GREEN, "another window meanwhile: 0x%06lx\n", PixelOf(Other));
    SetWindowPos(Source, NULL, 0, 0, 80, 16385, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Paint(Source, BLUE);
    Settle();
    ok(GetClientRect(Source, &Client) && Client.bottom == 16385, "it is %ld high\n", Client.bottom);
    ok(PixelOf(Host) == BLUE, "16385 high: 0x%06lx\n", PixelOf(Host));
    SetWindowPos(Source, NULL, 0, 0, 80, 80, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Paint(Source, RED);
    Settle();
    ok(PixelOf(Host) == RED, "made smaller: 0x%06lx\n", PixelOf(Host));

    DestroyWindow(Other);
    DestroyWindow(Source);
    Release(&Root);
    Release(&Target);
    Release(&Devices[0]);
    Release(&Devices[1]);
    DestroyWindow(Host);
}

/* Windows whose visuals show the next one, in both orders on the screen */
START_TEST(window_surface_chain)
{
    IUnknown *Devices[2], *Root = NULL, *Target = NULL, *Targets[2], *Visuals[2];
    HWND Host, Windows[3];
    UINT Order, i;

    if (!BeginSources(Devices, &Host, &Target, &Root))
        return;
    for (Order = 0; Order < 2; Order++)
    {
        for (i = 0; i < 3; i++)
        {
            Windows[i] = CreateSource(0, WS_POPUP | WS_VISIBLE, NULL, 80, i == 2 ? RED : WHITE);
            SetWindowPos(Windows[i], Order ? HWND_BOTTOM : HWND_TOP, 500 + i * 100, 200, 0, 0,
                         SWP_NOSIZE | SWP_NOACTIVATE);
        }
        for (i = 0; i < 2; i++)
        {
            ok(CALL3(Devices[1], DeviceTargetForHwnd, Windows[i], TRUE, &Targets[i]) == S_OK, "no target\n");
            ok(CALL1(Devices[1], DeviceCreateVisual, &Visuals[i]) == S_OK, "no visual\n");
            ok(CALL1(Targets[i], TargetSetRoot, Visuals[i]) == S_OK, "no root\n");
            SetSource(Devices[1], Visuals[i], Windows[i + 1]);
        }
        SetSource(Devices[0], Root, Windows[0]);
        ok(PixelOf(Host) == RED, "order %u: 0x%06lx\n", Order, PixelOf(Host));
        Paint(Windows[2], GREEN);
        Settle();
        if (Order == 0) /* otherwise it can be covered */
            ok(PixelOf(Windows[0]) == GREEN, "the first window: 0x%06lx\n", PixelOf(Windows[0]));
        ok(PixelOf(Host) == GREEN, "order %u, painted again: 0x%06lx\n", Order, PixelOf(Host));
        DestroyWindow(Windows[2]);
        Settle();
        ok(PixelOf(Host) == WHITE, "order %u, the last window destroyed: 0x%06lx\n", Order, PixelOf(Host));
        for (i = 0; i < 2; i++)
        {
            Release(&Visuals[i]);
            Release(&Targets[i]);
            DestroyWindow(Windows[i]);
        }
        Settle();
    }
    Release(&Root);
    Release(&Target);
    Release(&Devices[0]);
    Release(&Devices[1]);
    DestroyWindow(Host);
}

/* Two windows whose visuals, below their child windows, show each other. The first has a child that presents and is
 * shown by a third window too. */
START_TEST(window_surface_mutual)
{
    IUnknown *Devices[2], *Root = NULL, *Target = NULL, *Targets[3] = { NULL }, *Visuals[3] = { NULL }, *Extra = NULL;
    IDXGISwapChain1 *Chain = NULL;
    ID3D11Device *Device = NULL;
    HWND Host, Windows[3], Child;
    COLORREF Color;
    HRESULT hr;
    UINT i;

    if (!BeginSources(Devices, &Host, &Target, &Root))
        return;
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(hr))
        skip("no device of the hardware type, 0x%08lx\n", hr);
    for (i = 0; i < 3; i++)
    {
        Windows[i] = CreateSource(0, WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, NULL, 100, i == 1 ? RED : WHITE);
        SetWindowPos(Windows[i], i == 2 ? HWND_BOTTOM : HWND_TOP, 500 + i * 120, 200, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
        ok(CALL3(Devices[1], DeviceTargetForHwnd, Windows[i], FALSE, &Targets[i]) == S_OK, "no target\n");
        ok(CALL1(Devices[1], DeviceCreateVisual, &Visuals[i]) == S_OK, "no visual\n");
        ok(CALL1(Targets[i], TargetSetRoot, Visuals[i]) == S_OK, "no root\n");
    }
    Child = CreateWindowExW(0, L"SharedResource", L"", WS_CHILD | WS_VISIBLE, 60, 0, 40, 60,
                            Windows[0], NULL, NULL, NULL);
    ValidateRect(Child, NULL);
    if (FAILED(hr) || !(Chain = CreateWindowChain(Device, Child, 40)))
        goto Cleanup;
    PresentColor(Device, Chain, BLUE);
    SetSource(Devices[1], Visuals[0], Windows[1]);
    SetSource(Devices[0], Root, Windows[0]);
    ok(PixelOf(Host) == RED, "a visual below a child: 0x%06lx\n", PixelOf(Host));
    SetOffset(Visuals[1], 60.0f);
    SetSource(Devices[1], Visuals[1], Windows[0]);
    ok(CALL1(Devices[1], DeviceCreateVisual, &Extra) == S_OK, "no second visual\n");
    ok(CALL3(Visuals[1], VisualAdd, Extra, TRUE, NULL) == S_OK, "no child visual\n");
    SetSource(Devices[1], Extra, Windows[0]);
    for (i = 0; i < 6; i++)
    {
        Color = i & 1 ? RED : GREEN;
        Paint(Windows[1], Color);
        Settle();
        ok(PixelOf(Host) == Color, "round %u: 0x%06lx\n", i, PixelOf(Host));
    }
    SetSource(Devices[1], Visuals[2], Windows[0]);
    SetSource(Devices[0], Root, Windows[2]);
    for (i = 0; i < 6; i++)
    {
        Color = i & 1 ? RED : GREEN;
        /* All three change at once */
        SetWindowLongPtrW(Windows[1], GWLP_USERDATA, Color);
        RedrawWindow(Windows[1], NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        SetOffset(Visuals[2], i & 1 ? 0.0f : 1.0f);
        Show(Devices[1]);
        Settle();
        ok(PixelOf(Host) == Color, "the third window, round %u: 0x%06lx\n", i, PixelOf(Host));
    }
    PresentColor(Device, Chain, GREEN);
    SetOffset(Root, -60.0f);
    Show(Devices[0]);
    ok(PixelOf(Host) == GREEN, "the child: 0x%06lx\n", PixelOf(Host));

Cleanup:
    if (Chain)
        IDXGISwapChain1_Release(Chain);
    if (Device)
        ID3D11Device_Release(Device);
    Release(&Extra);
    for (i = 0; i < 3; i++)
    {
        Release(&Visuals[i]);
        Release(&Targets[i]);
        DestroyWindow(Windows[i]);
    }
    Release(&Root);
    Release(&Target);
    Release(&Devices[0]);
    Release(&Devices[1]);
    DestroyWindow(Host);
}
