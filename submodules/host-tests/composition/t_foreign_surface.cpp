/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The compositor draws a window surface that belongs to another adapter than its own device
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <math.h>
#include <pthread.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3d11_4.h>
#undef __null
extern "C" {
#include "base/system/dwm/gpucomp.h"
}
#include "base/system/dwm/gpud3d.cpp"
#include <hostcheck.h>

enum { Size = 4, RowPitch = Size * sizeof(ULONG) };
typedef ULONG PICTURE[Size][Size];

static const LUID Own = {10, 0}, Other = {11, 0};
static LUID ShareLuid = Own;
static BOOL LuidKnown = TRUE, RefreshFails, LockFails;
static PICTURE SharedPixels, CachedPixels;
static int Snapshots, LuidQueries, Opens, RefusedOpens, UploadedRows, Locked, Textures, HeapBlocks, Mapped, Answers;
static DWM_CHROME_COPY Answer;
static PICTURE AnswerPixels;

/* An object of any interface: a texture has pixels, a view has the texture it shows. Methods without a role here do nothing. */
struct FakeObject
{
    void **Methods;
    LONG References;
    UINT Width, Height;
    const PICTURE *Shared;
    FakeObject *Shown;
    int Draws;
    PICTURE Pixels;
};

enum { MethodCount = 160 };
static void *ObjectMethods[MethodCount], *DeviceMethods[MethodCount], *ContextMethods[MethodCount];
static FakeObject TheDevice = {DeviceMethods, 1}, TheContext = {ContextMethods, 1};
static FakeObject *BoundSource, *BoundBackdrop, *BoundTarget;
static Constants Uploaded;
static D3D11_RECT Scissor;

template<class Method> static void SetMethod(void **Methods, Method Slot, void *Function)
{
    size_t Offset;

    memcpy(&Offset, &Slot, sizeof(Offset));
    /* The C++ ABI marks a virtual method in this word, except on ARM, which marks it in the next one */
#if defined(__aarch64__)
    Offset /= sizeof(void *);
#else
    Offset = (Offset - 1) / sizeof(void *);
#endif
    HOST_CHECK(Offset < MethodCount);
    Methods[Offset] = Function;
}

static FakeObject *Fake(void *Object) { return (FakeObject *)Object; }
static HRESULT Nothing(void) { return S_OK; }

static ULONG AddReference(FakeObject *Object) { return ++Object->References; }

static ULONG DropReference(FakeObject *Object)
{
    HOST_CHECK(Object->References > 0);
    if (--Object->References != 0)
        return Object->References;
    if (Object->Shown != NULL)
        DropReference(Object->Shown);
    Textures -= Object->Width != 0;
    free(Object);
    return 0;
}

static FakeObject *NewObject(UINT Width, UINT Height, FakeObject *Shown)
{
    FakeObject *Object = (FakeObject *)calloc(1, sizeof(*Object));

    Object->Methods = ObjectMethods;
    Object->References = 1;
    Object->Width = Width;
    Object->Height = Height;
    Object->Shown = Shown;
    if (Shown != NULL)
        AddReference(Shown);
    Textures += Width != 0;
    return Object;
}

static void GetTextureDesc(FakeObject *Texture, D3D11_TEXTURE2D_DESC *Desc)
{
    ZeroMemory(Desc, sizeof(*Desc));
    Desc->Width = Texture->Width;
    Desc->Height = Texture->Height;
    Desc->MipLevels = Desc->ArraySize = Desc->SampleDesc.Count = 1;
    Desc->Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc->BindFlags = D3D11_BIND_SHADER_RESOURCE;
}

static void Upload(FakeObject *Context, FakeObject *To, UINT Subresource, const D3D11_BOX *Box, const void *Pixels, UINT Pitch, UINT Depth)
{
    const D3D11_BOX All = {0, 0, 0, To->Width, To->Height, 1};

    if (To->Width == 0)
        memcpy(&Uploaded, Pixels, sizeof(Uploaded));
    if (To->Width != Size)
        return;
    if (Box == NULL)
        Box = &All;
    for (UINT y = Box->top; y < Box->bottom; y++, UploadedRows++)
        memcpy(&To->Pixels[y][Box->left], (const BYTE *)Pixels + (y - Box->top) * Pitch, (Box->right - Box->left) * sizeof(ULONG));
}

static HRESULT CreateTexture2D(FakeObject *Device, const D3D11_TEXTURE2D_DESC *Desc, const D3D11_SUBRESOURCE_DATA *Initial, FakeObject **Texture)
{
    *Texture = NewObject(Desc->Width, Desc->Height, NULL);
    if (Initial != NULL)
        Upload(&TheContext, *Texture, 0, NULL, Initial->pSysMem, Initial->SysMemPitch, 0);
    return S_OK;
}

static HRESULT CreateView(FakeObject *Device, FakeObject *Resource, const void *Desc, FakeObject **View)
{
    *View = NewObject(0, 0, Resource);
    return S_OK;
}

static HRESULT CreateBuffer(FakeObject *Device, const D3D11_BUFFER_DESC *Desc, const D3D11_SUBRESOURCE_DATA *Initial, FakeObject **Buffer)
{
    if (Initial && Desc->ByteWidth == sizeof(Uploaded))
        memcpy(&Uploaded, Initial->pSysMem, sizeof(Uploaded));
    *Buffer = NewObject(0, 0, NULL);
    return S_OK;
}

static HRESULT OpenShared(FakeObject *Device, HANDLE Share, REFIID Interface, FakeObject **Object)
{
    if (ShareLuid.LowPart != Own.LowPart)
    {
        RefusedOpens++;
        return E_INVALIDARG;
    }
    Opens++;
    *Object = NewObject(Size, Size, NULL);
    (*Object)->Shared = &SharedPixels;
    return S_OK;
}

static void CopyTexture(FakeObject *Context, FakeObject *To, FakeObject *From)
{
    memcpy(To->Pixels, From->Shared != NULL ? *From->Shared : From->Pixels, sizeof(To->Pixels));
}

static HRESULT MapTexture(FakeObject *Context, FakeObject *Texture, UINT Subresource, D3D11_MAP Type, UINT Flags, D3D11_MAPPED_SUBRESOURCE *Map)
{
    Mapped++;
    Map->pData = Texture->Pixels;
    Map->RowPitch = RowPitch;
    return S_OK;
}

static void UnmapTexture(FakeObject *Context, FakeObject *Texture, UINT Subresource) { Mapped--; }

static void ClearTarget(FakeObject *Context, FakeObject *Target, const FLOAT *Color)
{
    ZeroMemory(Target->Shown->Pixels, sizeof(Target->Shown->Pixels));
}

static void BindSources(FakeObject *Context, UINT Start, UINT Count, FakeObject *const *Views)
{
    BoundSource = Views[0] != NULL ? Views[0]->Shown : NULL;
    BoundBackdrop = Count > 1 && Views[1] != NULL ? Views[1]->Shown : NULL;
}

static void BindTarget(FakeObject *Context, UINT Count, FakeObject *const *Views, void *Depth)
{
    BoundTarget = Count != 0 && Views[0] != NULL ? Views[0]->Shown : NULL;
}

static void BindScissor(FakeObject *Context, UINT Count, const D3D11_RECT *Rects) { Scissor = Rects[0]; }

/* Every layer of this test covers the whole output, texel for pixel */
static void DrawQuad(FakeObject *Context, UINT Vertices, UINT Start)
{
    HOST_CHECK(BoundTarget != NULL && BoundTarget->Width == Size);
    for (LONG y = Scissor.top; y < Scissor.bottom; y++)
        for (LONG x = Scissor.left; x < Scissor.right; x++)
            BoundTarget->Pixels[y][x] = BoundSource != NULL && BoundSource->Width == Size ? BoundSource->Pixels[y][x] : 0;
}

/* A handle of this test. Threads of the code under test run one at a time and change places only when one waits. A new
 * thread runs first, up to its first wait. */
struct FakeHandle
{
    BOOL Signaled, Waits;
    DWORD Exit;
    LPTHREAD_START_ROUTINE Start;
    void *Parameter;
};
static pthread_mutex_t Turn = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static __thread FakeHandle *Current;
static ULONG Processors, Helpers, OpenHandles, Posted;
static BOOL HelperThreadsFail, HelperDevicesFail;
static FakeObject *BoundShader;
static int Built[PipelineCount], Drawn[PipelineCount];
static LONG NextOwn;

static HRESULT CreateShader(FakeObject *Device, const void *Code, SIZE_T Bytes, void *Linkage, FakeObject **Shader)
{
    *Shader = NewObject(0, 0, NULL);
    return S_OK;
}

static void BindShader(FakeObject *Context, FakeObject *Shader, void *const *Instances, UINT Count) { BoundShader = Shader; }

static void CheckPipeline(FakeObject *Context, UINT Vertices, UINT Start)
{
    const BOOL Own = BoundShader == (FakeObject *)State.PixelShaders[FramePipelines[NextOwn % PipelineCount].Program];
    const LONG Index = Own ? NextOwn++ : Build.NextFirst <= FirstPipelineCount ? Build.NextFirst - 1 : Build.NextOther - 1;
    if (Index < 0 || Index >= PipelineCount)
    {
        HOST_CHECK_MSG(FALSE, "pipeline %d does not exist", (int)Index);
        return;
    }
    ++(Own ? Drawn : Built)[Index];
    HOST_CHECK_MSG(BoundShader != NULL && (Own || BoundShader->Draws++ == 0), "pipeline %d is built with a used shader", (int)Index);
    const auto &Pipeline = FramePipelines[Index];
    const Constants &Data = Uploaded;
    const FLOAT W = Data.TargetSize[0], H = Data.TargetSize[1];
    HOST_CHECK(Vertices == 4 && Start == 0 && Scissor.left == 0 && Scissor.top == 0 &&
               Scissor.right == 1 && Scissor.bottom == 1 && W > 1 && H > 1);
    HOST_CHECK(BoundSource && (BoundSource->Width > 1) == Pipeline.Source);
    HOST_CHECK(BoundBackdrop && (BoundBackdrop->Width > 1) == Pipeline.Backdrop);
    HOST_CHECK(PlainVariant(Pipeline.Program, Data) == Pipeline.Program);
    if ((Pipeline.Source || Pipeline.Backdrop) && Pipeline.Program != DwmShaderShadow)
        HOST_CHECK(Data.SampleExtent[0] == 1 && Data.SampleExtent[1] == 1 &&
                   Data.SampleOrigin[2] == 0.5f / W && Data.SampleOrigin[3] == 0.5f / H);
    switch (Pipeline.Program)
    {
        case DwmShaderSolid:
            HOST_CHECK(Data.Brush[3] > 0);
            break;
        case DwmShaderFilter:
        case DwmShaderFilterInner:
        case DwmShaderKawase:
        {
            const bool Kawase = Pipeline.Program == DwmShaderKawase;
            HOST_CHECK(Data.Flags[0] == (Pipeline.Program == DwmShaderFilter));
            HOST_CHECK(Data.Filter[0] > 0 && (!Kawase || Data.Filter[1] > 0));
            HOST_CHECK(Data.Filter[2] > 1 && Data.Filter[2] <= ARRAYSIZE(Data.Taps));
            FLOAT Weight = 0;
            for (ULONG i = 0; i < ARRAYSIZE(Data.Taps) && i < Data.Filter[2]; ++i)
                Weight += Kawase ? Data.Taps[i][2] : Data.Taps[i][0] * (i ? 2 : 1);
            HOST_CHECK(fabsf(Weight - 1.0f) < 1e-5f);
            break;
        }
        case DwmShaderProgressive:
        {
            LONG First, End;
            HOST_CHECK(Data.Extra[0] == H && Data.CaptureRect[1] == 0);
            DwmProgressiveLayerRows((ULONG)Data.Extra[2], (LONG)H, Data.Extra[1] != 0, &First, &End);
            HOST_CHECK(First == 0 && End > 0);
            break;
        }
        case DwmShaderVisual:
            HOST_CHECK(Data.WorldMatrix[0] == 1 && Data.WorldMatrix[5] == 1 && Data.WorldMatrix[15] == 1);
            HOST_CHECK(Data.SourceSize[0] == W && Data.SourceSize[1] == H && Data.SourceSize[2] > 0);
            HOST_CHECK(Data.Flags[0] == (Pipeline.Source ? 0 : 2) && Data.Flags[2] == Pipeline.Backdrop);
            if (Pipeline.Source)
                HOST_CHECK(Data.SourceScale[0] == 1 && Data.SourceScale[1] == 1 && Data.Extra[3] == 1);
            else if (Pipeline.Backdrop)
                HOST_CHECK(Data.ClientRect[2] == W && Data.ClientRect[3] == H && Data.Extra[1] == 1);
            else
                HOST_CHECK(Data.Brush[3] > 0);
            break;
        case DwmShaderBackdrop:
        case DwmShaderBackdropPlain:
            HOST_CHECK(Data.ClientRect[0] == W / 2 && Data.ClientRect[1] == H / 2 &&
                       Data.ClientRect[2] == W / 2 && Data.ClientRect[3] == H / 2);
            HOST_CHECK(Data.SourceSize[2] * Data.Extra[3] > 0);
            if (Pipeline.Source)
                HOST_CHECK(Data.CaptureRect[2] == 1 / W && Data.CaptureRect[3] == 1 / H);
            else
                HOST_CHECK(Data.Brush[3] == 1);
            break;
        case DwmShaderBorder:
        case DwmShaderChrome:
            HOST_CHECK(Data.ClientRect[2] == W && Data.ClientRect[3] == H && Data.SourceSize[2] > 0);
            if (Pipeline.Program == DwmShaderBorder)
                HOST_CHECK(Data.Brush[3] > 0 && Data.SourceSize[3] == 0);
            break;
        case DwmShaderShadow:
            HOST_CHECK(BoundSource && BoundSource->Height == 2 && BoundSource->Width >= max(W, H));
            HOST_CHECK((BoundSource->Width & (BoundSource->Width - 1)) != 0);
            break;
        case DwmShaderPointerSprite:
            break;
        default:
            HOST_CHECK_MSG(Data.SourceSize[2] > 0, "shader %u has zero opacity", Pipeline.Program);
            break;
    }
}

static HRESULT CompleteQuery(FakeObject *Context, void *Query, void *Data, UINT Bytes, UINT Flags)
{
    if (!Data && !Bytes)
        return S_OK;
    if (!Data || Bytes != sizeof(BOOL))
        return E_INVALIDARG;
    *(BOOL *)Data = TRUE;
    return S_OK;
}

static void CheckCounts(const char *Case, const char *When, const int *Counts, int First, int Others)
{
    for (LONG Index = 0; Index < PipelineCount; Index++)
        HOST_CHECK_MSG(Counts[Index] == (Index < FirstPipelineCount ? First : Others), "%s, %s: pipeline %d: %d times", Case, When,
                       (int)Index, Counts[Index]);
}

/* What PrepareDevice does for the pipelines; the code is compiled at once */
static void StartPipelines(const char *Case, ULONG ExpectedHelpers, BOOL HelpersBuild)
{
    FakeHandle *Compile = (FakeHandle *)calloc(1, sizeof(*Compile));

    Compile->Signaled = Compile->Exit = TRUE;
    OpenHandles++;
    Build.Compile = Compile;
    for (ID3DBlob *&Entry : Build.Code.Entries)
        Entry = (ID3DBlob *)NewObject(0, 0, NULL);
    for (ID3D11PixelShader *&Shader : State.PixelShaders)
        Shader = (ID3D11PixelShader *)NewObject(0, 0, NULL);
    ZeroMemory(State.Drawn, sizeof(State.Drawn));
    ZeroMemory(Built, sizeof(Built));
    ZeroMemory(Drawn, sizeof(Drawn));
    NextOwn = Helpers = Posted = 0;
    if (State.Software)
        StartPipelineHelpers((IDXGIAdapter *)&TheDevice);
    HOST_CHECK_MSG(DrawFramePipelines() && !State.WorkPending, "%s: the start failed", Case);
    HOST_CHECK_MSG(Helpers == ExpectedHelpers, "%s: %u helpers", Case, Helpers);
    CheckCounts(Case, "built at the start", Built, Build.ThreadCount != 0, 0);
    CheckCounts(Case, "drawn at the start", Drawn, 1, Build.ThreadCount == 0);
    HOST_CHECK(State.PipelinesDrawn == (Build.ThreadCount != 0 ? FirstPipelineCount : PipelineCount));
}

static void EndPipelines(const char *Case, int TexturesBefore)
{
    EndPipelineBuild();
    for (ID3D11PixelShader *&Shader : State.PixelShaders)
        Release(Shader);
    State.Active = FALSE;
    HOST_CHECK_MSG(OpenHandles == 0 && Build.Users == 0 && Build.Adapter == NULL && Build.Code.Entries[0] == NULL,
                   "%s: %u handles, %d users left", Case, OpenHandles, (int)Build.Users);
    HOST_CHECK_MSG(Textures == TexturesBefore, "%s: %d textures left", Case, Textures - TexturesBefore);
}

static void TestPipelineStart(const char *Case, ULONG ExpectedHelpers, BOOL HelpersBuild)
{
    const int TexturesBefore = Textures;

    StartPipelines(Case, ExpectedHelpers, HelpersBuild);
    State.Active = TRUE;
    State.LatePipelines = 0;
    if (Build.ThreadCount != 0)
    {
        if (HelpersBuild)
        {
            DwmD3dFinishPipelines();
            HOST_CHECK_MSG(NextOwn == FirstPipelineCount, "%s: a frame waits for the helpers", Case);
        }
        SetEvent(Build.Started);
        for (ULONG Index = 0; Index < Build.ThreadCount; Index++)
            WaitForSingleObject(Build.Threads[Index], INFINITE);
        CheckCounts(Case, "built", Built, 1, HelpersBuild);
        HOST_CHECK_MSG(Posted == ExpectedHelpers, "%s: %u helpers woke the compositor", Case, Posted);
        for (LONG Index = FirstPipelineCount; Index < PipelineCount; Index++)
        {
            Posted = 0;
            DwmD3dFinishPipelines();
            HOST_CHECK_MSG(NextOwn == Index + 1, "%s: %d pipelines drawn after pass %d", Case, (int)NextOwn, (int)Index);
            HOST_CHECK_MSG(Posted == (Index + 1 < PipelineCount), "%s: pass %d asks for %u more", Case, (int)Index, Posted);
        }
    }
    DwmD3dFinishPipelines();
    CheckCounts(Case, "drawn", Drawn, 1, 1);
    HOST_CHECK_MSG(State.LatePipelines == 0 && PipelinesBuilt, "%s: %u late pipelines", Case, State.LatePipelines);
    for (const auto &Pipeline : FramePipelines)
        HOST_CHECK_MSG(State.Drawn[Pipeline.Program][Pipeline.Blend][Pipeline.Exact],
                       "%s: missed shader %u blend %u exact %d", Case, Pipeline.Program, Pipeline.Blend, Pipeline.Exact);
    EndPipelines(Case, TexturesBefore);
}

static void TestPipelineStop(void)
{
    const int TexturesBefore = Textures;

    StartPipelines("stop", 3, TRUE);
    EndPipelineBuild();
    CheckCounts("stop", "built", Built, 1, 0);
    EndPipelines("stop", TexturesBefore);
}

static void TestFramePipelines(void)
{
    pthread_mutex_lock(&Turn);
    SetMethod(ContextMethods, &ID3D11DeviceContext::Draw, (void *)CheckPipeline);
    SetMethod(ContextMethods, &ID3D11DeviceContext::GetData, (void *)CompleteQuery);
    SetMethod(ContextMethods, &ID3D11DeviceContext::PSSetShader, (void *)BindShader);
    SetMethod(DeviceMethods, &ID3D11Device::CreatePixelShader, (void *)CreateShader);
    State.InvertBlend = (ID3D11BlendState *)&TheDevice;
    State.Software = TRUE;
    Processors = 8;
    TestPipelineStop();
    TestPipelineStart("software renderer", 3, TRUE);
    TestPipelineStart("second device", 0, TRUE);
    for (Processors = 1; Processors <= 3; Processors++)
    {
        PipelinesBuilt = FALSE;
        TestPipelineStart("few processors", Processors - 1, TRUE);
    }
    PipelinesBuilt = FALSE;
    HelperDevicesFail = TRUE;
    TestPipelineStart("no device for a helper", 3, FALSE);
    HelperDevicesFail = FALSE;
    PipelinesBuilt = FALSE;
    HelperThreadsFail = TRUE;
    TestPipelineStart("no thread for a helper", 3, FALSE);
    HelperThreadsFail = FALSE;
    PipelinesBuilt = FALSE;
    State.Software = FALSE;
    TestPipelineStart("graphics card", 0, TRUE);
    State.InvertBlend = NULL;
    SetMethod(ContextMethods, &ID3D11DeviceContext::Draw, (void *)DrawQuad);
    SetMethod(ContextMethods, &ID3D11DeviceContext::GetData, (void *)Nothing);
    SetMethod(ContextMethods, &ID3D11DeviceContext::PSSetShader, (void *)Nothing);
    SetMethod(DeviceMethods, &ID3D11Device::CreatePixelShader, (void *)Nothing);
    pthread_mutex_unlock(&Turn);
}

static void SetMethods(void)
{
    for (int Index = 0; Index < MethodCount; Index++)
        ObjectMethods[Index] = DeviceMethods[Index] = ContextMethods[Index] = (void *)Nothing;
    SetMethod(ObjectMethods, &ID3D11Texture2D::AddRef, (void *)AddReference);
    SetMethod(ObjectMethods, &ID3D11Texture2D::Release, (void *)DropReference);
    SetMethod(ObjectMethods, &ID3D11Texture2D::GetDesc, (void *)GetTextureDesc);
    SetMethod(DeviceMethods, &ID3D11Device::CreateTexture2D, (void *)CreateTexture2D);
    SetMethod(DeviceMethods, &ID3D11Device::CreateShaderResourceView, (void *)CreateView);
    SetMethod(DeviceMethods, &ID3D11Device::CreateRenderTargetView, (void *)CreateView);
    SetMethod(DeviceMethods, &ID3D11Device::CreateBuffer, (void *)CreateBuffer);
    SetMethod(DeviceMethods, &ID3D11Device::OpenSharedResource, (void *)OpenShared);
    SetMethod(ContextMethods, &ID3D11DeviceContext::UpdateSubresource, (void *)Upload);
    SetMethod(ContextMethods, &ID3D11DeviceContext::CopyResource, (void *)CopyTexture);
    SetMethod(ContextMethods, &ID3D11DeviceContext::Map, (void *)MapTexture);
    SetMethod(ContextMethods, &ID3D11DeviceContext::Unmap, (void *)UnmapTexture);
    SetMethod(ContextMethods, &ID3D11DeviceContext::ClearRenderTargetView, (void *)ClearTarget);
    SetMethod(ContextMethods, &ID3D11DeviceContext::PSSetShaderResources, (void *)BindSources);
    SetMethod(ContextMethods, &ID3D11DeviceContext::OMSetRenderTargets, (void *)BindTarget);
    SetMethod(ContextMethods, &ID3D11DeviceContext::RSSetScissorRects, (void *)BindScissor);
    SetMethod(ContextMethods, &ID3D11DeviceContext::Draw, (void *)DrawQuad);
}

extern "C" {

const IID IID_ID3D11Texture2D = {1};
static const RECTL ShapeRect = {0, 0, Size, Size};
DPT_BANK g_DwmPresentTrace;
const RECTL *g_DwmShapeRects = &ShapeRect;
ULONG g_DwmShapeRectTotal = 1;

struct SHARE_QUERY { D3DKMT_HANDLE hGlobalShare; HANDLE hNtHandle; LUID AdapterLuid; };
struct ADAPTER_OPEN { LUID AdapterLuid; D3DKMT_HANDLE hAdapter; };

static NTSTATUS QueryShareAdapter(SHARE_QUERY *Query)
{
    LuidQueries++;
    Query->AdapterLuid = ShareLuid;
    return LuidKnown ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

static NTSTATUS OpenAdapter(ADAPTER_OPEN *Open)
{
    Open->hAdapter = Open->AdapterLuid.LowPart;
    return STATUS_SUCCESS;
}

static NTSTATUS Refresh(const void *Invalidate)
{
    if (RefreshFails)
        return STATUS_UNSUCCESSFUL;
    Snapshots++;
    memcpy(CachedPixels, SharedPixels, sizeof(CachedPixels));
    return STATUS_SUCCESS;
}

HMODULE WINAPI GetModuleHandleW(LPCWSTR Name) { return (HMODULE)&TheDevice; }

static HRESULT WINAPI CreateHelperDevice(IDXGIAdapter *Adapter, D3D_DRIVER_TYPE Type, HMODULE Software, UINT Flags,
                                         const D3D_FEATURE_LEVEL *Levels, UINT LevelCount, UINT Version, ID3D11Device **Device,
                                         D3D_FEATURE_LEVEL *Level, ID3D11DeviceContext **Context)
{
    if (HelperDevicesFail)
        return E_OUTOFMEMORY;
    *Device = (ID3D11Device *)&TheDevice;
    *Context = (ID3D11DeviceContext *)&TheContext;
    return S_OK;
}

VOID WINAPI GetSystemInfo(LPSYSTEM_INFO System)
{
    ZeroMemory(System, sizeof(*System));
    System->dwNumberOfProcessors = Processors;
}

static void Signal(FakeHandle *Handle)
{
    Handle->Signaled = TRUE;
    pthread_cond_broadcast(&Changed);
}

static void *RunThread(void *Parameter)
{
    FakeHandle *Thread = (FakeHandle *)Parameter;

    pthread_mutex_lock(&Turn);
    Current = Thread;
    Thread->Exit = Thread->Start(Thread->Parameter);
    Signal(Thread);
    pthread_mutex_unlock(&Turn);
    return NULL;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Parameter, DWORD Flags,
                           LPDWORD Id)
{
    pthread_t Native;

    Helpers++;
    if (HelperThreadsFail)
        return NULL;
    FakeHandle *Thread = (FakeHandle *)calloc(1, sizeof(*Thread));
    Thread->Start = Start;
    Thread->Parameter = Parameter;
    HOST_CHECK(pthread_create(&Native, NULL, RunThread, Thread) == 0);
    pthread_detach(Native);
    OpenHandles++;
    while (!Thread->Waits && !Thread->Signaled)
        pthread_cond_wait(&Changed, &Turn);
    return Thread;
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL Initial, LPCWSTR Name)
{
    FakeHandle *Event = (FakeHandle *)calloc(1, sizeof(*Event));

    HOST_CHECK(Manual);
    Event->Signaled = Initial;
    OpenHandles++;
    return Event;
}

BOOL WINAPI SetEvent(HANDLE Event)
{
    Signal((FakeHandle *)Event);
    return TRUE;
}

BOOL WINAPI GetExitCodeThread(HANDLE Thread, LPDWORD Code)
{
    HOST_CHECK(((FakeHandle *)Thread)->Signaled);
    *Code = ((FakeHandle *)Thread)->Exit;
    return TRUE;
}

HANDLE WINAPI GetCurrentThread(void) { return NULL; }
DWORD WINAPI GetCurrentThreadId(void) { return 1; }
BOOL WINAPI SetThreadPriority(HANDLE Thread, int Priority) { return TRUE; }

BOOL WINAPI PostThreadMessageW(DWORD Thread, UINT Message, WPARAM wParam, LPARAM lParam)
{
    Posted++;
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Timeout)
{
    HOST_CHECK(Timeout == INFINITE);
    while (!((FakeHandle *)Object)->Signaled)
    {
        if (Current != NULL)
        {
            Current->Waits = TRUE;
            pthread_cond_broadcast(&Changed);
        }
        pthread_cond_wait(&Changed, &Turn);
    }
    return WAIT_OBJECT_0;
}

BOOL WINAPI CloseHandle(HANDLE Object)
{
    HOST_CHECK(OpenHandles > 0);
    OpenHandles--;
    free(Object);
    return TRUE;
}

FARPROC WINAPI GetProcAddress(HMODULE Module, LPCSTR Name)
{
    return !strcmp(Name, "D3DKMTGetSharedResourceAdapterLuid") ? (FARPROC)QueryShareAdapter :
           !strcmp(Name, "D3DKMTOpenAdapterFromLuid") ? (FARPROC)OpenAdapter :
           !strcmp(Name, "D3DKMTInvalidateCache") ? (FARPROC)Refresh :
           !strcmp(Name, "D3D11CreateDevice") ? (FARPROC)CreateHelperDevice : NULL;
}

NTSTATUS APIENTRY D3DKMTCreateDevice(D3DKMT_CREATEDEVICE *Create) { Create->hDevice = Create->hAdapter; return STATUS_SUCCESS; }

NTSTATUS APIENTRY D3DKMTQueryResourceInfo(D3DKMT_QUERYRESOURCEINFO *Query)
{
    DWM_DX_SHARED_SURFACE_INFO Info = {DWM_DX_SURFACE_INFO_MAGIC, DWM_DX_SURFACE_INFO_VERSION, Size, Size, RowPitch, DWM_DX_FORMAT_B8G8R8A8_UNORM};

    HOST_CHECK(Query->PrivateRuntimeDataSize == sizeof(Info));
    memcpy(Query->pPrivateRuntimeData, &Info, sizeof(Info));
    Query->NumAllocations = 1;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY D3DKMTOpenResource(D3DKMT_OPENRESOURCE *Open)
{
    Open->hResource = Open->pOpenAllocationInfo[0].hAllocation = Open->hGlobalShare;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY D3DKMTDestroyAllocation(const D3DKMT_DESTROYALLOCATION *Destroy) { return STATUS_SUCCESS; }

NTSTATUS APIENTRY D3DKMTLock(D3DKMT_LOCK *Lock)
{
    if (LockFails)
        return STATUS_UNSUCCESSFUL;
    Locked++;
    Lock->pData = CachedPixels;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY D3DKMTUnlock(const D3DKMT_UNLOCK *Unlock) { Locked--; return STATUS_SUCCESS; }

LONG NTAPI DwmKmChrome(ULONG_PTR Param)
{
    Answers++;
    Answer = *(const DWM_CHROME_COPY *)Param;
    if (Answer.Pixels != 0)
        memcpy(AnswerPixels, (const void *)(ULONG_PTR)Answer.Pixels, sizeof(AnswerPixels));
    return STATUS_SUCCESS;
}

HANDLE WINAPI GetProcessHeap(void) { return &TheDevice; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes) { HeapBlocks++; return calloc(1, Bytes); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { HeapBlocks--; free(Block); return TRUE; }
VOID WINAPI OutputDebugStringA(LPCSTR Text) { }
DWORD WINAPI GetTickCount(void) { return 0; }
BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *Value) { Value->QuadPart = 1000; return TRUE; }
BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *Value) { Value->QuadPart = 0; return TRUE; }
void DwmPresentTraceGpuWait(DPT_SCOPE Scope, DWM_GPU_WAIT_TIMING *Timing, BOOL Complete) { }
void DwmGpuLog(const char *Text) { }
LONG DwmPublishLatePipelines(HKEY Root, DWORD Count) { return 0; }
void DwmBackdropNotifyWallpaperUpdated(ULONG Color) { }
BOOL DwmBackdropRenderWindow(const DWM_WIN *Window, const RECTL *Blur, LONG OriginX, LONG OriginY, ULONG Radius) { return TRUE; }
BOOL DwmChromeRenderExtendedButtons(const DWM_WIN *Window, LONG OriginX, LONG OriginY) { return TRUE; }
BOOL DwmChromeRenderWindow(const DWM_WIN *Window, LONG OriginX, LONG OriginY) { return TRUE; }
BOOL DwmVisualTreeHasTarget(ULONGLONG Window, BOOL Topmost) { return FALSE; }

BOOL WINAPI SetRect(LPRECT Rect, int Left, int Top, int Right, int Bottom) { *Rect = {Left, Top, Right, Bottom}; return TRUE; }
BOOL WINAPI SetRectEmpty(LPRECT Rect) { return SetRect(Rect, 0, 0, 0, 0); }
BOOL WINAPI InflateRect(LPRECT Rect, int x, int y) { return SetRect(Rect, Rect->left - x, Rect->top - y, Rect->right + x, Rect->bottom + y); }
BOOL WINAPI IsRectEmpty(const RECT *Rect) { return Rect->left >= Rect->right || Rect->top >= Rect->bottom; }
BOOL WINAPI EqualRect(const RECT *A, const RECT *B) { return !memcmp(A, B, sizeof(*A)); }

BOOL WINAPI IntersectRect(LPRECT Out, const RECT *A, const RECT *B)
{
    SetRect(Out, max(A->left, B->left), max(A->top, B->top), min(A->right, B->right), min(A->bottom, B->bottom));
    return !IsRectEmpty(Out) || !SetRectEmpty(Out);
}

BOOL WINAPI UnionRect(LPRECT Out, const RECT *A, const RECT *B)
{
    return SetRect(Out, min(A->left, B->left), min(A->top, B->top), max(A->right, B->right), max(A->bottom, B->bottom));
}

}

static void Publish(DWM_WIN *Window, ULONG Color, LONG Top, LONG Bottom)
{
    for (LONG y = Top; y < Bottom; y++)
        for (LONG x = 0; x < Size; x++)
            SharedPixels[y][x] = Color;
    Window->BasePreviousUpdateId = Window->BaseUpdateId++;
    Window->BaseDirtyRect = {0, Top, Size, Bottom};
}

static void Recreate(DWM_WIN *Window, ULONG Share, LUID Adapter)
{
    Window->Generation++;
    Window->BaseGlobalShare = Share;
    Window->BaseGeneration = Share != 0 ? Window->Generation : 0;
    ShareLuid = Adapter;
}

static BOOL Shown(void) { return !memcmp(Fake(State.Canvas.Resource)->Pixels, SharedPixels, sizeof(SharedPixels)); }

/* One frame of the window, as dwm.c composes it */
static DWM_GPU_RESULT Compose(const DWM_WIN *Window, const BYTE *Pixels = NULL)
{
    BOOL Drawn;

    State.Scene.Windows[0] = *Window;
    State.Scene.Count = 1;
    State.SceneCurrent = TRUE;
    State.WorkPending = FALSE;
    Drawn = DwmD3dBegin(0, NULL, TRUE, NULL, 0, FALSE) &&
            (Window->AnimFlags != 0 ? DwmD3dAnimatedWindow(Window, Pixels, 0, 0) : DwmD3dWindow(Window, Pixels, 0, 0));
    State.FrameValid = State.Scene.Valid = TRUE;
    return Drawn ? DWM_GPU_COMPLETE : DwmGpuComposeAbort();
}

static void Draw(const char *Case, const DWM_WIN *Window)
{
    DWM_GPU_RESULT Result = Compose(Window);

    HOST_CHECK_MSG(Result == DWM_GPU_COMPLETE, "%s: result %d", Case, Result);
    HOST_CHECK_MSG(Shown(), "%s: the picture", Case);
}

/* A frame that misses pixels is repeated as a whole */
static void Repeated(const char *Case, const DWM_WIN *Window)
{
    DWM_GPU_RESULT Result = Compose(Window);

    HOST_CHECK_MSG(Result == DWM_GPU_RETRY, "%s: result %d", Case, Result);
    HOST_CHECK_MSG(!State.FrameValid && !State.Scene.Valid, "%s: the next frame trusts this one", Case);
}

static void TestBase(DWM_WIN *Window)
{
    Recreate(Window, 77, Own);
    Publish(Window, 1, 0, Size);
    Draw("own adapter", Window);
    Publish(Window, 2, 1, 2);
    Draw("own adapter, update", Window);
    HOST_CHECK_MSG(Opens == 1 && Snapshots == 0, "own adapter: %d opens and %d copies through the CPU", Opens, Snapshots);

    Recreate(Window, 78, Other);
    Publish(Window, 3, 0, Size);
    UploadedRows = 0;
    Draw("other adapter", Window);
    HOST_CHECK_MSG(RefusedOpens == 0, "the device was asked to open a surface of another adapter");
    HOST_CHECK_MSG(Snapshots == 1 && UploadedRows == Size, "other adapter: %d copies with %d rows", Snapshots, UploadedRows);
    LuidQueries = 0;
    Draw("other adapter, no update", Window);
    HOST_CHECK_MSG(Snapshots == 1 && LuidQueries == 0, "no update: %d copies and %d adapter queries", Snapshots, LuidQueries);
    UploadedRows = 0;
    Publish(Window, 4, 1, 2);
    Draw("other adapter, small update", Window);
    HOST_CHECK_MSG(Snapshots == 2 && UploadedRows == 1, "small update: %d copies with %d rows", Snapshots, UploadedRows);
    Publish(Window, 5, 0, 1);
    Publish(Window, 6, 3, 4);
    Draw("other adapter, missed update", Window);

    Publish(Window, 7, 0, 1);
    RefreshFails = TRUE;
    Repeated("other adapter, refresh fails", Window);
    RefreshFails = FALSE;
    Draw("other adapter, same update after a failed refresh", Window);
    DwmDxReleaseRedirectionMappings();
    Publish(Window, 8, 0, 1);
    LockFails = TRUE;
    Repeated("other adapter, lock fails", Window);
    LockFails = FALSE;
    Draw("other adapter, same update after a failed lock", Window);
}

/* A window that cannot be read gets one repeated frame and then never stops the desktop */
static void TestUnreadableBase(DWM_WIN *Window)
{
    Publish(Window, 60, 0, Size);
    Draw("window surface", Window);
    RefreshFails = TRUE;
    for (int Update = 0; Update < 12; Update++)
    {
        Publish(Window, 61 + Update, Update % Size, Update % Size + 1);
        DWM_GPU_RESULT Result = Compose(Window);
        HOST_CHECK_MSG(Result == (Update == 0 ? DWM_GPU_RETRY : DWM_GPU_COMPLETE), "unreadable update %d: result %d", Update, Result);
    }
    RefreshFails = FALSE;
    Draw("window surface readable again", Window);
    RefreshFails = TRUE;
    Publish(Window, 80, 0, 1);
    Repeated("window surface fails after a successful read", Window);
    HOST_CHECK_MSG(Compose(Window) == DWM_GPU_COMPLETE, "a window that cannot be read stops the desktop");
    Recreate(Window, Window->BaseGlobalShare + 10, Other);
    Publish(Window, 81, 0, Size);
    Repeated("replaced surface", Window);
    HOST_CHECK_MSG(Compose(Window) == DWM_GPU_COMPLETE, "a replaced surface that cannot be read stops the desktop");
    RefreshFails = FALSE;
    Draw("replaced surface readable again", Window);
}

static void DrawStep(const char *Case, const char *Step, const DWM_WIN *Window)
{
    char Text[128];

    snprintf(Text, sizeof(Text), "%s, %s", Case, Step);
    Draw(Text, Window);
}

static void TestClient(const char *Case, DWM_WIN *Window, ULONG LayerFlags, ULONG AnimFlags)
{
    ULONG Color = 1000 + Window->DxUpdateId * 16;

    Window->LayerFlags = LayerFlags;
    Window->AnimFlags = AnimFlags;
    Window->DxUpdateId++;
    Publish(Window, Color, 0, Size);
    DrawStep(Case, "new picture", Window);
    for (int Failure = 0; Failure < 2; Failure++)
    {
        Window->DxUpdateId++;
        for (ULONG (&Row)[Size] : SharedPixels)
            for (ULONG &Pixel : Row)
                Pixel = Color + 1 + Failure;
        LockFails = Failure == 0;
        RefreshFails = Failure == 1;
        HOST_CHECK_MSG(Compose(Window) == DWM_GPU_RETRY, "%s: a frame without the new picture is acknowledged", Case);
        LockFails = RefreshFails = FALSE;
        DrawStep(Case, "the same update after a failure", Window);
    }

    Window->DxUpdateId++;
    LockFails = TRUE;
    HOST_CHECK_MSG(Compose(Window) == DWM_GPU_RETRY, "%s: a picture that cannot be read is not tried again", Case);
    HOST_CHECK_MSG(Compose(Window) == DWM_GPU_COMPLETE, "%s: a picture that can never be read stops the desktop", Case);
    for (int Update = 0; Update < 12; Update++)
    {
        Window->DxUpdateId++;
        Window->DxGlobalShare = 90 + Update % 2;
        HOST_CHECK_MSG(Compose(Window) == DWM_GPU_COMPLETE, "%s: update %d of an unreadable client stops the desktop", Case, Update);
    }
    Window->DxGlobalShare = 90;
    LockFails = FALSE;
    DrawStep(Case, "readable again", Window);
    Window->DxUpdateId++;
    LockFails = TRUE;
    HOST_CHECK_MSG(Compose(Window) == DWM_GPU_RETRY, "%s: a failure after a successful read is not tried again", Case);
    LockFails = FALSE;
    DrawStep(Case, "readable after one more failure", Window);
    Window->LayerFlags = Window->AnimFlags = 0;
}

enum ANSWER { NoAnswer, NoPicture, Picture };

/* An application reads the window's pixels, as dwm.c asks for them before it draws a frame */
static void Read(const char *Case, const DWM_WIN *Window, BOOL Client, ANSWER Expected)
{
    int TexturesBefore = Textures;
    static ULONGLONG Request;

    Answers = 0;
    Answer = {};
    ZeroMemory(AnswerPixels, sizeof(AnswerPixels));
    State.WorkPending = FALSE;
    BOOL Answered = DwmGpuComposeReadChrome(Window, ++Request, Client, 0, 0, NULL);
    HOST_CHECK_MSG(Answered == (Expected != NoAnswer), "%s: result %d", Case, Answered);
    HOST_CHECK_MSG(Answers == (Expected != NoAnswer), "%s: %d answers", Case, Answers);
    HOST_CHECK_MSG(Expected == NoAnswer || Answer.Request == Request, "%s: the answer is for request %llu", Case, Answer.Request);
    HOST_CHECK_MSG((Answer.Pixels != 0) == (Expected == Picture), "%s: %s picture", Case, Answer.Pixels ? "a" : "no");
    HOST_CHECK_MSG(Expected != Picture || !Client || !memcmp(AnswerPixels, SharedPixels, sizeof(AnswerPixels)), "%s: another picture", Case);
    HOST_CHECK_MSG(Textures == TexturesBefore && Mapped == 0 && Locked <= 1, "%s: %d textures, %d maps and %d locks left", Case,
                   Textures - TexturesBefore, Mapped, Locked);
}

static void TestRead(DWM_WIN *Window)
{
    Window->DxUpdateId++;
    Publish(Window, 2000, 0, Size);
    Draw("read", Window);
    Read("read of the shown picture", Window, TRUE, Picture);

    Window->DxUpdateId++;
    Publish(Window, 2001, 0, Size);
    LockFails = TRUE;
    Read("read of a late picture", Window, TRUE, NoAnswer);
    Repeated("frame after the read of a late picture", Window);
    Read("read of a picture that is still late", Window, TRUE, NoAnswer);
    LockFails = FALSE;
    Read("read once the late picture is there", Window, TRUE, Picture);
    Draw("frame once the late picture is there", Window);

    Window->DxUpdateId++;
    Publish(Window, 2002, 0, Size);
    LockFails = TRUE;
    Repeated("frame of a late picture", Window);
    Window->ChromeFlags = DWM_CHROME_DWM_CAPTION;
    Read("read of the caption over a late picture", Window, FALSE, Picture);
    Window->ChromeFlags = 0;
    HOST_CHECK_MSG(Compose(Window) == DWM_GPU_COMPLETE, "a picture that never comes stops the desktop");
    Read("read of a picture that never comes", Window, TRUE, NoPicture);
    Read("second read of a picture that never comes", Window, TRUE, NoPicture);
    LockFails = FALSE;
    Read("read after the failure", Window, TRUE, Picture);
    Draw("frame after the failure", Window);

    Window->DxAdapterLuid = Own;
    ShareLuid = Other;
    Window->DxGlobalShare++;
    Window->DxUpdateId++;
    Read("read of a picture the device refuses", Window, TRUE, NoPicture);
    RefusedOpens = 0;
    Window->DxGlobalShare--;
    ShareLuid = Own;
    Window->DxAdapterLuid = Other;
}

int main(void)
{
    DWM_WIN Window = {};

    SetMethods();
    State.Device = (ID3D11Device *)&TheDevice;
    State.Context = (ID3D11DeviceContext *)&TheContext;
    State.AdapterLuid = Own;
    State.Width = State.Height = Size;
    HOST_CHECK(CreateTexture(State.Canvas, Size, Size, TRUE) && CreateTexture(State.EmptyTexture, 1, 1, FALSE));
    TestFramePipelines();
    State.Active = TRUE;
    HOST_CHECK_MSG(DwmGpuComposeAbort() == DWM_GPU_FAILED, "a failed frame is repeated without a reason");

    Window.SurfaceId = 3;
    Window.cx = Window.cy = Window.BaseWidth = Window.BaseHeight = Window.AnimCx = Window.AnimCy = Size;
    Window.Stride = Window.BasePitch = RowPitch;
    Window.BaseFormat = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Window.Alpha = 255;
    TestBase(&Window);

    /* The client's own picture covers the window; its surface stays on the device's adapter */
    Recreate(&Window, 79, Own);
    Window.DxAdapterLuid = Other;
    Window.DxGlobalShare = 90;
    Window.DxGeneration = 1;
    Window.DxWidth = Window.DxHeight = Window.DxDrawWidth = Window.DxDrawHeight = Size;
    Window.DxClip = {0, 0, Size, Size};
    Window.DxPitch = RowPitch;
    Window.DxFormat = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Window.ShapeRectCount = 1;
    TestClient("client", &Window, 0, 0);
    TestClient("client of a shaped window", &Window, DWM_WINDOW_SHAPED, 0);
    TestClient("client in an animation", &Window, 0, DWM_ANIM_RESTORE);
    TestRead(&Window);
    Window.DxGlobalShare = 0;

    Recreate(&Window, 100, Other);
    TestUnreadableBase(&Window);

    Recreate(&Window, 130, Own);
    Publish(&Window, 120, 0, Size);
    Opens = Snapshots = 0;
    Draw("back on the own adapter", &Window);
    HOST_CHECK_MSG(Opens == 1 && Snapshots == 0, "back: %d opens and %d copies through the CPU", Opens, Snapshots);

    Recreate(&Window, 0, Own);
    for (ULONG Update = 0; Update < 2; Update++)
    {
        Publish(&Window, 121 + Update, Update ? 2 : 0, Update ? 3 : Size);
        UploadedRows = 0;
        HOST_CHECK(Compose(&Window, (const BYTE *)SharedPixels) == DWM_GPU_COMPLETE && Shown());
        HOST_CHECK_MSG(UploadedRows == (Update ? 1 : Size), "section: %d rows copied", UploadedRows);
    }

    Recreate(&Window, 140, Other);
    LuidKnown = FALSE;
    Publish(&Window, 130, 0, Size);
    HOST_CHECK_MSG(Compose(&Window) == DWM_GPU_FAILED && RefusedOpens == 1, "unknown adapter: %d refused opens", RefusedOpens);

    for (Surface &Slot : State.Surfaces)
        Slot.Reset();
    for (AnimSnapshot &Snapshot : State.AnimSnapshots)
        Snapshot.Reset();
    State.Canvas.Reset();
    State.EmptyTexture.Reset();
    DwmDxReleaseRedirectionMappings();
    HOST_CHECK_MSG(Locked == 0, "%d mappings left", Locked);
    HOST_CHECK_MSG(Textures == 0, "%d textures left", Textures);
    return HOST_CHECK_DONE();
}
