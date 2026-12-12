/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measures what a draw costs when each draw updates its constants or vertices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define COST_DRAWS 4000
#define COST_SIZE  64

static const char CostShaders[] =
    "cbuffer Colors : register(b0) { float4 color; };\n"
    "float4 main_vs(float2 pos : POSITION) : SV_Position { return float4(pos, 0, 1); }\n"
    "float4 main_ps() : SV_Target { return color; }\n";

typedef enum _COST_MODE
{
    CostMapDiscard,
    CostNoOverwrite,
    CostUpdateSubresource,
} COST_MODE;

typedef struct _COST_STATE
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11Texture2D *Target;
    ID3D11Texture2D *Readback;
    ID3D11RenderTargetView *View;
    ID3D11Buffer *Constants;
    ID3D11Buffer *DefaultConstants;
    ID3D11Buffer *Vertices;
    ID3D11InputLayout *Layout;
    ID3D11VertexShader *Vs;
    ID3D11PixelShader *Ps;
} COST_STATE;

static ID3DBlob *
CostCompile(const char *Entry, const char *Profile)
{
    ID3DBlob *Code = NULL, *Errors = NULL;
    HRESULT hr;

    hr = D3DCompile(CostShaders, sizeof(CostShaders) - 1, "draw_cost", NULL, NULL, Entry, Profile, 0, 0, &Code,
                    &Errors);
    ok(hr == S_OK, "D3DCompile(%s) returned %#lx\n", Entry, hr);
    if (Errors)
        ID3D10Blob_Release(Errors);
    return SUCCEEDED(hr) ? Code : NULL;
}

static BOOL
CostCreate(COST_STATE *State)
{
    static const D3D11_INPUT_ELEMENT_DESC Element = {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0,
                                                     D3D11_INPUT_PER_VERTEX_DATA, 0};
    D3D11_TEXTURE2D_DESC Texture = {0};
    D3D11_BUFFER_DESC Buffer = {0};
    ID3DBlob *VsCode, *PsCode;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &State->Device, NULL,
                           &State->Context);
    ok(hr == S_OK, "D3D11CreateDevice returned %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;

    Texture.Width = Texture.Height = COST_SIZE;
    Texture.MipLevels = Texture.ArraySize = Texture.SampleDesc.Count = 1;
    Texture.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Texture.Usage = D3D11_USAGE_DEFAULT;
    Texture.BindFlags = D3D11_BIND_RENDER_TARGET;
    hr = ID3D11Device_CreateTexture2D(State->Device, &Texture, NULL, &State->Target);
    ok(hr == S_OK, "CreateTexture2D returned %#lx\n", hr);
    Texture.Usage = D3D11_USAGE_STAGING;
    Texture.BindFlags = 0;
    Texture.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateTexture2D(State->Device, &Texture, NULL, &State->Readback);
    ok(hr == S_OK, "CreateTexture2D(staging) returned %#lx\n", hr);
    if (State->Target)
        ID3D11Device_CreateRenderTargetView(State->Device, (ID3D11Resource *)State->Target, NULL, &State->View);

    Buffer.ByteWidth = 16;
    Buffer.Usage = D3D11_USAGE_DYNAMIC;
    Buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    Buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = ID3D11Device_CreateBuffer(State->Device, &Buffer, NULL, &State->Constants);
    ok(hr == S_OK, "CreateBuffer(dynamic constants) returned %#lx\n", hr);
    Buffer.Usage = D3D11_USAGE_DEFAULT;
    Buffer.CPUAccessFlags = 0;
    hr = ID3D11Device_CreateBuffer(State->Device, &Buffer, NULL, &State->DefaultConstants);
    ok(hr == S_OK, "CreateBuffer(constants) returned %#lx\n", hr);
    Buffer.ByteWidth = 3 * 2 * sizeof(float) * 1024;
    Buffer.Usage = D3D11_USAGE_DYNAMIC;
    Buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    Buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = ID3D11Device_CreateBuffer(State->Device, &Buffer, NULL, &State->Vertices);
    ok(hr == S_OK, "CreateBuffer(vertices) returned %#lx\n", hr);

    VsCode = CostCompile("main_vs", "vs_4_0");
    PsCode = CostCompile("main_ps", "ps_4_0");
    if (VsCode)
    {
        ID3D11Device_CreateVertexShader(State->Device, ID3D10Blob_GetBufferPointer(VsCode),
                                        ID3D10Blob_GetBufferSize(VsCode), NULL, &State->Vs);
        ID3D11Device_CreateInputLayout(State->Device, &Element, 1, ID3D10Blob_GetBufferPointer(VsCode),
                                       ID3D10Blob_GetBufferSize(VsCode), &State->Layout);
        ID3D10Blob_Release(VsCode);
    }
    if (PsCode)
    {
        ID3D11Device_CreatePixelShader(State->Device, ID3D10Blob_GetBufferPointer(PsCode),
                                       ID3D10Blob_GetBufferSize(PsCode), NULL, &State->Ps);
        ID3D10Blob_Release(PsCode);
    }
    return State->View && State->Readback && State->Constants && State->DefaultConstants && State->Vertices &&
           State->Vs && State->Ps && State->Layout;
}

static void
CostRelease(COST_STATE *State)
{
    if (State->Ps) ID3D11PixelShader_Release(State->Ps);
    if (State->Vs) ID3D11VertexShader_Release(State->Vs);
    if (State->Layout) ID3D11InputLayout_Release(State->Layout);
    if (State->Vertices) ID3D11Buffer_Release(State->Vertices);
    if (State->DefaultConstants) ID3D11Buffer_Release(State->DefaultConstants);
    if (State->Constants) ID3D11Buffer_Release(State->Constants);
    if (State->View) ID3D11RenderTargetView_Release(State->View);
    if (State->Readback) ID3D11Texture2D_Release(State->Readback);
    if (State->Target) ID3D11Texture2D_Release(State->Target);
    if (State->Context) ID3D11DeviceContext_Release(State->Context);
    if (State->Device) ID3D11Device_Release(State->Device);
}

static void
CostColor(UINT Draw, float Color[4])
{
    Color[0] = (Draw & 255) / 255.0f;
    Color[1] = ((Draw >> 8) & 15) / 15.0f;
    Color[2] = 0.5f;
    Color[3] = 1.0f;
}

static BOOL
CostNear(DWORD Pixel, DWORD Expected)
{
    UINT Shift;

    for (Shift = 0; Shift < 32; Shift += 8)
    {
        if (abs((int)((Pixel >> Shift) & 0xff) - (int)((Expected >> Shift) & 0xff)) > 1)
            return FALSE;
    }
    return TRUE;
}

static void
CostRun(COST_STATE *State, COST_MODE Mode, const char *Name)
{
    static const float Triangle[6] = {-1.0f, 1.0f, 3.0f, 1.0f, -1.0f, -3.0f};
    D3D11_VIEWPORT Viewport = {0, 0, COST_SIZE, COST_SIZE, 0, 1};
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11Buffer *Constants = Mode == CostUpdateSubresource ? State->DefaultConstants : State->Constants;
    LARGE_INTEGER Frequency, Start, End;
    UINT Draw, Stride = 2 * sizeof(float), Offset = 0, Failed = 0;
    float Color[4];
    DWORD Pixel, Expected;
    HRESULT hr;

    ID3D11DeviceContext_OMSetRenderTargets(State->Context, 1, &State->View, NULL);
    ID3D11DeviceContext_RSSetViewports(State->Context, 1, &Viewport);
    ID3D11DeviceContext_IASetPrimitiveTopology(State->Context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_IASetInputLayout(State->Context, State->Layout);
    ID3D11DeviceContext_VSSetShader(State->Context, State->Vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(State->Context, State->Ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(State->Context, 0, 1, &Constants);

    hr = ID3D11DeviceContext_Map(State->Context, (ID3D11Resource *)State->Vertices, 0, D3D11_MAP_WRITE_DISCARD, 0,
                                 &Mapped);
    ok(hr == S_OK, "%s: Map(vertices) returned %#lx\n", Name, hr);
    if (FAILED(hr))
        return;
    memcpy(Mapped.pData, Triangle, sizeof(Triangle));
    ID3D11DeviceContext_Unmap(State->Context, (ID3D11Resource *)State->Vertices, 0);
    ID3D11DeviceContext_IASetVertexBuffers(State->Context, 0, 1, &State->Vertices, &Stride, &Offset);

    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Start);
    for (Draw = 0; Draw < COST_DRAWS; ++Draw)
    {
        CostColor(Draw, Color);
        if (Mode == CostUpdateSubresource)
        {
            ID3D11DeviceContext_UpdateSubresource(State->Context, (ID3D11Resource *)Constants, 0, NULL, Color, 0, 0);
        }
        else if (Mode == CostMapDiscard)
        {
            hr = ID3D11DeviceContext_Map(State->Context, (ID3D11Resource *)Constants, 0, D3D11_MAP_WRITE_DISCARD, 0,
                                         &Mapped);
            if (FAILED(hr))
            {
                ++Failed;
                continue;
            }
            memcpy(Mapped.pData, Color, sizeof(Color));
            ID3D11DeviceContext_Unmap(State->Context, (ID3D11Resource *)Constants, 0);
        }
        else
        {
            UINT Slot = (Draw % 1024) * 3;

            if (Draw == 0 || Slot == 0)
            {
                hr = ID3D11DeviceContext_Map(State->Context, (ID3D11Resource *)State->Constants, 0,
                                             D3D11_MAP_WRITE_DISCARD, 0, &Mapped);
                if (SUCCEEDED(hr))
                {
                    memcpy(Mapped.pData, Color, sizeof(Color));
                    ID3D11DeviceContext_Unmap(State->Context, (ID3D11Resource *)State->Constants, 0);
                }
            }
            hr = ID3D11DeviceContext_Map(State->Context, (ID3D11Resource *)State->Vertices, 0,
                                         Slot ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &Mapped);
            if (FAILED(hr))
            {
                ++Failed;
                continue;
            }
            memcpy((BYTE *)Mapped.pData + Slot * Stride, Triangle, sizeof(Triangle));
            ID3D11DeviceContext_Unmap(State->Context, (ID3D11Resource *)State->Vertices, 0);
        }
        ID3D11DeviceContext_Draw(State->Context, 3, Mode == CostNoOverwrite ? (Draw % 1024) * 3 : 0);
    }
    ID3D11DeviceContext_CopyResource(State->Context, (ID3D11Resource *)State->Readback,
                                     (ID3D11Resource *)State->Target);
    hr = ID3D11DeviceContext_Map(State->Context, (ID3D11Resource *)State->Readback, 0, D3D11_MAP_READ, 0, &Mapped);
    QueryPerformanceCounter(&End);
    ok(Failed == 0, "%s: %u of %u maps failed\n", Name, Failed, COST_DRAWS);
    ok(hr == S_OK, "%s: Map(readback) returned %#lx\n", Name, hr);
    if (FAILED(hr))
        return;
    Pixel = *(const DWORD *)Mapped.pData;
    ID3D11DeviceContext_Unmap(State->Context, (ID3D11Resource *)State->Readback, 0);
    CostColor(Mode == CostNoOverwrite ? ((COST_DRAWS - 1) / 1024) * 1024 : COST_DRAWS - 1, Color);
    Expected = (DWORD)(Color[0] * 255.0f + 0.5f) | ((DWORD)(Color[1] * 255.0f + 0.5f) << 8) |
               ((DWORD)(Color[2] * 255.0f + 0.5f) << 16) | 0xff000000;
    ok(CostNear(Pixel, Expected), "%s: the target holds %#lx after the last draw, expected %#lx\n", Name, Pixel,
       Expected);
    trace("%s: %u draws in %I64u us, %I64u ns per draw\n", Name, COST_DRAWS,
          (End.QuadPart - Start.QuadPart) * 1000000 / Frequency.QuadPart,
          (End.QuadPart - Start.QuadPart) * 1000000000 / Frequency.QuadPart / COST_DRAWS);
    /* TODO: the cost per draw needs a non-timing check */
}

START_TEST(draw_cost)
{
    COST_STATE State = {0};

    if (CostCreate(&State))
    {
        CostRun(&State, CostMapDiscard, "map discard");
        CostRun(&State, CostNoOverwrite, "no overwrite");
        CostRun(&State, CostUpdateSubresource, "update subresource");
    }
    CostRelease(&State);
}
