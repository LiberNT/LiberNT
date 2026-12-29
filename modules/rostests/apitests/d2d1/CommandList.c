/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test for recording Direct2D command lists and drawing them as images
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <dwrite.h>

#define SIZE 64
#define RED 0xffff0000
#define GREEN 0xff00ff00
#define BLUE 0xff0000ff
#define WHITE 0xffffffff
#define NOTHING 0x00000000

#define CHECK(expr, expected) do { Result = expr; ok(Result == (expected), #expr " gave %#lx\n", Result); } while (0)

static ID2D1DeviceContext *Context;
static ID2D1Bitmap1 *Target, *Staging;

static const D2D1_MATRIX_3X2_F Identity = {{{ 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f }}};

static void Fill(UINT32 Color, float Left, float Top, float Right, float Bottom)
{
    const D2D1_COLOR_F Value = { (Color >> 16 & 0xff) / 255.0f, (Color >> 8 & 0xff) / 255.0f, (Color & 0xff) / 255.0f, (Color >> 24) / 255.0f };
    const D2D1_RECT_F Rect = { Left, Top, Right, Bottom };
    ID2D1SolidColorBrush *Brush;
    HRESULT Result;

    CHECK(ID2D1DeviceContext_CreateSolidColorBrush(Context, &Value, NULL, &Brush), S_OK);
    ID2D1DeviceContext_FillRectangle(Context, &Rect, (ID2D1Brush *)Brush);
    ID2D1SolidColorBrush_Release(Brush);
}

static ID2D1CommandList *Begin(void)
{
    ID2D1CommandList *List;
    HRESULT Result;

    CHECK(ID2D1DeviceContext_CreateCommandList(Context, &List), S_OK);
    ID2D1DeviceContext_SetTarget(Context, (ID2D1Image *)List);
    ID2D1DeviceContext_BeginDraw(Context);
    return List;
}

static ID2D1CommandList *End(ID2D1CommandList *List)
{
    HRESULT Result;

    CHECK(ID2D1DeviceContext_EndDraw(Context, NULL, NULL), S_OK);
    CHECK(ID2D1CommandList_Close(List), S_OK);
    ID2D1DeviceContext_SetTransform(Context, &Identity);
    return List;
}

static ID2D1CommandList *Pair(void)
{
    ID2D1CommandList *List = Begin();

    Fill(RED, 0.0f, 0.0f, 8.0f, 8.0f);
    Fill(GREEN, 4.0f, 4.0f, 12.0f, 12.0f);
    return End(List);
}

static void Pixel_(int Line, UINT x, UINT y, UINT32 Expected)
{
    D2D1_MAPPED_RECT Map;
    UINT32 Color = 0x12345678;

    if (SUCCEEDED(ID2D1Bitmap1_CopyFromBitmap(Staging, NULL, (ID2D1Bitmap *)Target, NULL)) &&
        SUCCEEDED(ID2D1Bitmap1_Map(Staging, D2D1_MAP_OPTIONS_READ, &Map)))
    {
        Color = *(UINT32 *)(Map.bits + y * Map.pitch + x * 4);
        ID2D1Bitmap1_Unmap(Staging);
    }
    ok_(__FILE__, Line)(Color == Expected, "(%u, %u) is %08x, not %08x\n", x, y, Color, Expected);
}
#define Pixel(...) Pixel_(__LINE__, __VA_ARGS__)

static void Paint(ID2D1CommandList *List, const D2D1_MATRIX_3X2_F *Transform, const D2D1_POINT_2F *Offset, const D2D1_RECT_F *Rect)
{
    static const D2D1_COLOR_F White = { 1.0f, 1.0f, 1.0f, 1.0f };
    HRESULT Result;

    ID2D1DeviceContext_SetTarget(Context, (ID2D1Image *)Target);
    ID2D1DeviceContext_BeginDraw(Context);
    ID2D1DeviceContext_SetTransform(Context, &Identity);
    ID2D1DeviceContext_Clear(Context, &White);
    ID2D1DeviceContext_SetTransform(Context, Transform ? Transform : &Identity);
    ID2D1DeviceContext_DrawImage(Context, (ID2D1Image *)List, Offset, Rect, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                                 D2D1_COMPOSITE_MODE_SOURCE_OVER);
    CHECK(ID2D1DeviceContext_EndDraw(Context, NULL, NULL), S_OK);
    ID2D1DeviceContext_SetTransform(Context, &Identity);
}

static void TestRecording(void)
{
    ID2D1CommandList *List;
    ID2D1Image *Current;
    D2D1_TAG Tag1 = 1, Tag2 = 2;
    HRESULT Result;

    List = Begin();
    ID2D1DeviceContext_SetTags(Context, 5, 6);
    Fill(RED, 0.0f, 0.0f, 8.0f, 8.0f);
    CHECK(ID2D1DeviceContext_EndDraw(Context, &Tag1, &Tag2), S_OK);
    ok(Tag1 == 0 && Tag2 == 0, "the tags are %u and %u\n", (UINT)Tag1, (UINT)Tag2);
    ID2D1DeviceContext_SetTags(Context, 0, 0);
    ID2D1DeviceContext_GetTarget(Context, &Current);
    ok(Current == (ID2D1Image *)List, "EndDraw changed the target to %p\n", Current);
    if (Current)
        ID2D1Image_Release(Current);
    CHECK(ID2D1CommandList_Close(List), S_OK);
    ID2D1DeviceContext_GetTarget(Context, &Current);
    ok(Current == NULL, "a closed list is still the target\n");
    if (Current)
        ID2D1Image_Release(Current);
    CHECK(ID2D1CommandList_Close(List), D2DERR_WRONG_STATE);
    ID2D1CommandList_Release(List);

    CHECK(ID2D1DeviceContext_CreateCommandList(Context, &List), S_OK);
    CHECK(ID2D1CommandList_Close(List), S_OK);
    Paint(List, NULL, NULL, NULL);
    Pixel(4, 4, WHITE);
    ID2D1CommandList_Release(List);

    List = Begin();
    End(List);
    Paint(List, NULL, NULL, NULL);
    Pixel(4, 4, WHITE);
    ID2D1CommandList_Release(List);
}

static void TestDrawing(void)
{
    static const D2D1_MATRIX_3X2_F Double = {{{ 2.0f, 0.0f, 0.0f, 2.0f, 10.0f, 0.0f }}};
    static const D2D1_MATRIX_3X2_F Shift = {{{ 1.0f, 0.0f, 0.0f, 1.0f, 20.0f, 0.0f }}};
    static const D2D1_POINT_2F Offset = { 16.0f, 8.0f };
    static const D2D1_RECT_F Part = { 2.0f, 2.0f, 10.0f, 6.0f };
    static const D2D1_RECT_F Clip = { 2.0f, 0.0f, 6.0f, 64.0f };
    static const D2D1_COLOR_F Blue = { 0.0f, 0.0f, 1.0f, 1.0f }, Clear = { 0.0f, 0.0f, 0.0f, 0.0f };
    ID2D1CommandList *List = Pair(), *Outer;
    Paint(List, NULL, NULL, NULL);
    Pixel(0, 0, RED);
    Pixel(7, 3, RED);
    Pixel(8, 3, WHITE);
    Pixel(4, 4, GREEN);
    Pixel(11, 11, GREEN);
    Pixel(12, 12, WHITE);

    Paint(List, NULL, &Offset, NULL);
    Pixel(0, 0, WHITE);
    Pixel(16, 8, RED);
    Pixel(27, 19, GREEN);
    Pixel(28, 20, WHITE);

    Paint(List, &Double, NULL, NULL);
    Pixel(9, 0, WHITE);
    Pixel(10, 0, RED);
    Pixel(25, 7, RED);
    Pixel(18, 8, GREEN);
    Pixel(33, 23, GREEN);
    Pixel(34, 24, WHITE);

    /* The corner of the part goes to the offset */
    Paint(List, NULL, NULL, &Part);
    Pixel(0, 0, RED);
    Pixel(2, 2, GREEN);
    Pixel(5, 1, RED);
    Pixel(6, 1, WHITE);
    Pixel(7, 3, GREEN);
    Pixel(8, 3, WHITE);
    Pixel(7, 4, WHITE);
    Paint(List, NULL, &Offset, &Part);
    Pixel(15, 8, WHITE);
    Pixel(16, 8, RED);
    Pixel(18, 10, GREEN);
    Pixel(23, 11, GREEN);
    Pixel(24, 11, WHITE);

    /* A list in a list */
    Outer = Begin();
    ID2D1DeviceContext_SetTransform(Context, &Shift);
    ID2D1DeviceContext_DrawImage(Context, (ID2D1Image *)List, NULL, NULL, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                                 D2D1_COMPOSITE_MODE_SOURCE_OVER);
    End(Outer);
    Paint(Outer, NULL, &Offset, NULL);
    Pixel(16, 8, WHITE);
    Pixel(36, 8, RED);
    Pixel(47, 19, GREEN);
    ID2D1CommandList_Release(Outer);
    ID2D1CommandList_Release(List);

    /* A recorded transform and clip */
    List = Begin();
    ID2D1DeviceContext_SetTransform(Context, &Shift);
    ID2D1DeviceContext_PushAxisAlignedClip(Context, &Clip, D2D1_ANTIALIAS_MODE_ALIASED);
    Fill(BLUE, 0.0f, 0.0f, 8.0f, 8.0f);
    ID2D1DeviceContext_PopAxisAlignedClip(Context);
    End(List);
    Paint(List, NULL, &Offset, NULL);
    Pixel(37, 8, WHITE);
    Pixel(38, 8, BLUE);
    Pixel(41, 15, BLUE);
    Pixel(42, 15, WHITE);
    ID2D1CommandList_Release(List);

    /* Clearing changes the list, not what is under it */
    List = Begin();
    Fill(RED, 0.0f, 0.0f, 8.0f, 8.0f);
    ID2D1DeviceContext_Clear(Context, &Clear);
    Fill(GREEN, 4.0f, 4.0f, 12.0f, 12.0f);
    End(List);
    Paint(List, NULL, NULL, NULL);
    Pixel(1, 1, WHITE);
    Pixel(5, 5, GREEN);
    Pixel(30, 30, WHITE);
    ID2D1CommandList_Release(List);

    List = Begin();
    ID2D1DeviceContext_Clear(Context, &Blue);
    End(List);
    Paint(List, NULL, NULL, NULL);
    Pixel(1, 1, BLUE);
    Pixel(63, 63, BLUE);
    Paint(List, NULL, &Offset, &Part);
    Pixel(15, 8, WHITE);
    Pixel(16, 8, BLUE);
    Pixel(23, 11, BLUE);
    Pixel(24, 12, WHITE);
    ID2D1CommandList_Release(List);
}

static void TestGlyphRunDescription(void)
{
    static const D2D1_COLOR_F Black = { 0.0f, 0.0f, 0.0f, 1.0f };
    static const D2D1_POINT_2F Origin = { 8.0f, 48.0f };
    static const UINT16 Clusters[1] = { 0 };
    static const UINT32 Letter = 'I';
    DWRITE_GLYPH_RUN_DESCRIPTION Description = { NULL, L"I", 1, Clusters, 0 };
    DWRITE_GLYPH_RUN Run = { 0 };
    IDWriteFontCollection *Fonts;
    ID2D1SolidColorBrush *Brush;
    IDWriteFontFamily *Family;
    ID2D1CommandList *List;
    IDWriteFactory *Write;
    IDWriteFontFace *Face;
    IDWriteFont *Font;
    FLOAT Advance = 0.0f;
    UINT16 Glyph = 0;
    HRESULT Result;

    CHECK(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown **)&Write), S_OK);
    CHECK(IDWriteFactory_GetSystemFontCollection(Write, &Fonts, FALSE), S_OK);
    CHECK(IDWriteFontCollection_GetFontFamily(Fonts, 0, &Family), S_OK);
    CHECK(IDWriteFontFamily_GetFont(Family, 0, &Font), S_OK);
    CHECK(IDWriteFont_CreateFontFace(Font, &Face), S_OK);
    CHECK(IDWriteFontFace_GetGlyphIndices(Face, &Letter, 1, &Glyph), S_OK);
    Run.fontFace = Face;
    Run.fontEmSize = 32.0f;
    Run.glyphCount = 1;
    Run.glyphIndices = &Glyph;
    Run.glyphAdvances = &Advance;

    /* Every member of the description is optional */
    List = Begin();
    CHECK(ID2D1DeviceContext_CreateSolidColorBrush(Context, &Black, NULL, &Brush), S_OK);
    ID2D1DeviceContext_DrawGlyphRun(Context, Origin, &Run, &Description, (ID2D1Brush *)Brush, DWRITE_MEASURING_MODE_NATURAL);
    Description.localeName = L"en-us";
    ID2D1DeviceContext_DrawGlyphRun(Context, Origin, &Run, &Description, (ID2D1Brush *)Brush, DWRITE_MEASURING_MODE_NATURAL);
    End(List);

    ID2D1CommandList_Release(List);
    ID2D1SolidColorBrush_Release(Brush);
    IDWriteFontFace_Release(Face);
    IDWriteFont_Release(Font);
    IDWriteFontFamily_Release(Family);
    IDWriteFontCollection_Release(Fonts);
    IDWriteFactory_Release(Write);
}

static void TestReleasedContext(ID2D1Device *Device)
{
    ID2D1DeviceContext *Other;
    ID2D1CommandList *List;
    HRESULT Result;
    ULONG Count;

    CHECK(ID2D1Device_CreateDeviceContext(Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Other), S_OK);
    CHECK(ID2D1DeviceContext_CreateCommandList(Other, &List), S_OK);
    ID2D1DeviceContext_SetTarget(Other, (ID2D1Image *)List);
    Count = ID2D1DeviceContext_Release(Other);
    ok(Count == 0, "The context has %lu references\n", Count);
    CHECK(ID2D1CommandList_Close(List), S_OK);
    Count = ID2D1CommandList_Release(List);
    ok(Count == 0, "The list has %lu references\n", Count);
}

START_TEST(CommandList)
{
    static const D2D1_FACTORY_OPTIONS Options = { D2D1_DEBUG_LEVEL_NONE };
    D2D1_BITMAP_PROPERTIES1 Properties = {{ DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f, 96.0f, D2D1_BITMAP_OPTIONS_TARGET };
    static const D2D1_SIZE_U Size = { SIZE, SIZE };
    ID2D1Factory1 *Factory;
    ID3D11Device *Device3D;
    IDXGIDevice *Dxgi;
    ID2D1Device *Device;
    HRESULT Result;

    Result = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &Device3D, NULL, NULL);
    ok(Result == S_OK, "D3D11CreateDevice gave %#lx\n", Result);
    if (FAILED(Result))
        return;
    CHECK(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, &Options, (void **)&Factory), S_OK);
    CHECK(ID3D11Device_QueryInterface(Device3D, &IID_IDXGIDevice, (void **)&Dxgi), S_OK);
    CHECK(ID2D1Factory1_CreateDevice(Factory, Dxgi, &Device), S_OK);
    CHECK(ID2D1Device_CreateDeviceContext(Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Context), S_OK);
    CHECK(ID2D1DeviceContext_CreateBitmap(Context, Size, NULL, 0, &Properties, &Target), S_OK);
    Properties.bitmapOptions = D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    CHECK(ID2D1DeviceContext_CreateBitmap(Context, Size, NULL, 0, &Properties, &Staging), S_OK);

    TestRecording();
    TestDrawing();
    TestReleasedContext(Device);
    TestGlyphRunDescription();

    ID2D1DeviceContext_SetTarget(Context, NULL);
    ID2D1Bitmap1_Release(Staging);
    ID2D1Bitmap1_Release(Target);
    ID2D1DeviceContext_Release(Context);
    ID2D1Device_Release(Device);
    IDXGIDevice_Release(Dxgi);
    ID2D1Factory1_Release(Factory);
    ID3D11Device_Release(Device3D);
}
