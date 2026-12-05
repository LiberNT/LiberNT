#define COBJMACROS
#define CONST_VTABLE
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_3.h>

static const DWRITE_FONT_AXIS_TAG standard_axes[] =
{
    DWRITE_FONT_AXIS_TAG_WEIGHT,
    DWRITE_FONT_AXIS_TAG_WIDTH,
    DWRITE_FONT_AXIS_TAG_ITALIC,
    DWRITE_FONT_AXIS_TAG_SLANT,
};

static void check_fixed_axes(IDWriteFontResource *resource, FLOAT weight, FLOAT italic, FLOAT slant)
{
    DWRITE_FONT_AXIS_VALUE values[ARRAYSIZE(standard_axes)];
    DWRITE_FONT_AXIS_RANGE ranges[ARRAYSIZE(standard_axes)];
    const FLOAT expected_values[] = {weight, 100.0f, italic, slant};
    UINT32 count, i;
    HRESULT hr;

    count = IDWriteFontResource_GetFontAxisCount(resource);
    ok(count == ARRAYSIZE(standard_axes), "Expected four static axes, got %u.\n", count);
    if (count != ARRAYSIZE(standard_axes))
        return;
    hr = IDWriteFontResource_GetDefaultFontAxisValues(resource, values, count);
    ok(hr == S_OK, "GetDefaultFontAxisValues returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontResource_GetFontAxisRanges(resource, ranges, count);
    ok(hr == S_OK, "GetFontAxisRanges returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < count; ++i)
    {
        ok(values[i].axisTag == standard_axes[i], "Default axis %u has tag %#x.\n", i, values[i].axisTag);
        ok(values[i].value == expected_values[i], "Default axis %u has value %f.\n", i, values[i].value);
        ok(ranges[i].axisTag == standard_axes[i], "Range %u has tag %#x.\n", i, ranges[i].axisTag);
        ok(ranges[i].minValue == values[i].value && ranges[i].maxValue == values[i].value,
           "Range %u is %f to %f for static value %f.\n", i, ranges[i].minValue, ranges[i].maxValue, values[i].value);
    }
}

static BOOL make_font_path(WCHAR *path, UINT32 capacity, const WCHAR *directory, const WCHAR *file)
{
    if (lstrlenW(directory) + 1 + lstrlenW(file) >= capacity)
        return FALSE;
    lstrcpyW(path, directory);
    lstrcatW(path, L"\\");
    lstrcatW(path, file);
    return TRUE;
}

static void check_fixed_font(IDWriteFactory7 *factory, const WCHAR *directory, const WCHAR *filename,
                             FLOAT weight, FLOAT italic, FLOAT slant)
{
    WCHAR path[MAX_PATH];
    IDWriteFontResource *resource;
    IDWriteFontFile *file;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, filename))
    {
        skip("Static font path is too long.\n");
        return;
    }
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "CreateFontFileReference returned %#lx for %ls.\n", hr, filename);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontResource(factory, file, 0, &resource);
    ok(hr == S_OK, "CreateFontResource returned %#lx for %ls.\n", hr, filename);
    if (SUCCEEDED(hr))
    {
        check_fixed_axes(resource, weight, italic, slant);
        IDWriteFontResource_Release(resource);
    }
    IDWriteFontFile_Release(file);
}

START_TEST(FontAxisMetadata)
{
    WCHAR directory[MAX_PATH];
    IDWriteFactory7 *factory;
    UINT32 length;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory7, (IUnknown **)&factory);
    if (hr == E_NOINTERFACE)
    {
        win_skip("IDWriteFactory7 is unavailable.\n");
        return;
    }
    ok(hr == S_OK, "DWriteCreateFactory returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_AXIS_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        check_fixed_font(factory, directory, L"STATIC.TTF", 400.0f, 0.0f, 0.0f);
        check_fixed_font(factory, directory, L"BOLD.TTF", 700.0f, 0.0f, 0.0f);
        check_fixed_font(factory, directory, L"ITALIC.TTF", 400.0f, 1.0f, -10.0f);
    }
    else
    {
        length = GetWindowsDirectoryW(directory, ARRAYSIZE(directory));
        if (length && length + ARRAYSIZE(L"\\Fonts") <= ARRAYSIZE(directory))
        {
            lstrcatW(directory, L"\\Fonts");
            check_fixed_font(factory, directory, L"tahoma.ttf", 400.0f, 0.0f, 0.0f);
        }
    }
    IDWriteFactory7_Release(factory);
}
