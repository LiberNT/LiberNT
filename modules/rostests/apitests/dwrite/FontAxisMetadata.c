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
        ok(IDWriteFontResource_GetFontAxisAttributes(resource, i) == DWRITE_FONT_AXIS_ATTRIBUTES_NONE,
           "Static axis %u has attributes %#x.\n", i, IDWriteFontResource_GetFontAxisAttributes(resource, i));
    }
}

static void check_variable_axes(IDWriteFontResource *resource, BOOL multiple)
{
    DWRITE_FONT_AXIS_VALUE values[16];
    DWRITE_FONT_AXIS_RANGE ranges[ARRAYSIZE(values)];
    UINT32 count = IDWriteFontResource_GetFontAxisCount(resource);
    unsigned int i, variable_axes = 0, hidden_axes = 0;
    HRESULT hr;

    ok(count == (multiple ? 14 : 4), "Expected %u axes, got %u.\n", multiple ? 14 : 4, count);
    if (!count || count > ARRAYSIZE(values))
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
        DWRITE_FONT_AXIS_ATTRIBUTES attributes = IDWriteFontResource_GetFontAxisAttributes(resource, i);
        BOOL varies = ranges[i].minValue < ranges[i].maxValue;
        ok(values[i].axisTag == ranges[i].axisTag, "Axis %u has inconsistent tags.\n", i);
        ok(values[i].value >= ranges[i].minValue && values[i].value <= ranges[i].maxValue,
           "Default %f falls outside axis %u range %f to %f.\n",
           values[i].value, i, ranges[i].minValue, ranges[i].maxValue);
        ok(!!(attributes & DWRITE_FONT_AXIS_ATTRIBUTES_VARIABLE) == varies,
           "Axis %#x has attributes %#x for range %f to %f.\n",
           values[i].axisTag, attributes, ranges[i].minValue, ranges[i].maxValue);
        variable_axes += !!(attributes & DWRITE_FONT_AXIS_ATTRIBUTES_VARIABLE);
        hidden_axes += !!(attributes & DWRITE_FONT_AXIS_ATTRIBUTES_HIDDEN);
    }
    ok(variable_axes == (multiple ? 13 : 1), "Got %u variable axes.\n", variable_axes);
    ok(hidden_axes == (multiple ? 8 : 0), "Got %u hidden axes.\n", hidden_axes);
    if (!multiple && count == ARRAYSIZE(standard_axes))
        for (i = 0; i < count; ++i)
            ok(values[i].axisTag == standard_axes[i], "Axis %u has tag %#x.\n", i, values[i].axisTag);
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

static void check_resource_buffer_sizes(IDWriteFontResource *resource)
{
    DWRITE_FONT_AXIS_VALUE values[17];
    DWRITE_FONT_AXIS_RANGE ranges[ARRAYSIZE(values)];
    UINT32 count = IDWriteFontResource_GetFontAxisCount(resource);
    HRESULT hr;

    if (!count || count >= ARRAYSIZE(values))
        return;
    hr = IDWriteFontResource_GetDefaultFontAxisValues(resource, values, count - 1);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "GetDefaultFontAxisValues with a small buffer returned %#lx.\n", hr);
    hr = IDWriteFontResource_GetFontAxisRanges(resource, ranges, count - 1);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "GetFontAxisRanges with a small buffer returned %#lx.\n", hr);
    hr = IDWriteFontResource_GetDefaultFontAxisValues(resource, values, count + 1);
    ok(hr == DWRITE_E_CACHEFORMAT, "GetDefaultFontAxisValues with a large buffer returned %#lx.\n", hr);
    hr = IDWriteFontResource_GetFontAxisRanges(resource, ranges, count + 1);
    ok(hr == DWRITE_E_CACHEFORMAT, "GetFontAxisRanges with a large buffer returned %#lx.\n", hr);
}

static void check_font(IDWriteFactory7 *factory, const WCHAR *directory, const WCHAR *filename,
                       FLOAT weight, FLOAT italic, FLOAT slant, BOOL variable, BOOL multiple)
{
    WCHAR path[MAX_PATH];
    IDWriteFontResource *resource;
    IDWriteFontFile *file;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, filename))
    {
        skip("Font path is too long.\n");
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
        ok(!!IDWriteFontResource_HasVariations(resource) == variable,
           "Unexpected HasVariations value for %ls.\n", filename);
        if (variable)
            check_variable_axes(resource, multiple);
        else
            check_fixed_axes(resource, weight, italic, slant);
        check_resource_buffer_sizes(resource);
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
        check_font(factory, directory, L"STATIC.TTF", 400.0f, 0.0f, 0.0f, FALSE, FALSE);
        check_font(factory, directory, L"BOLD.TTF", 700.0f, 0.0f, 0.0f, FALSE, FALSE);
        check_font(factory, directory, L"ITALIC.TTF", 400.0f, 1.0f, -10.0f, FALSE, FALSE);
        check_font(factory, directory, L"VAR.TTF", 0.0f, 0.0f, 0.0f, TRUE, TRUE);
        check_font(factory, directory, L"SINGLE.TTF", 0.0f, 0.0f, 0.0f, TRUE, FALSE);
    }
    else
    {
        length = GetWindowsDirectoryW(directory, ARRAYSIZE(directory));
        if (length && length + ARRAYSIZE(L"\\Fonts") <= ARRAYSIZE(directory))
        {
            lstrcatW(directory, L"\\Fonts");
            check_font(factory, directory, L"tahoma.ttf", 400.0f, 0.0f, 0.0f, FALSE, FALSE);
        }
    }
    IDWriteFactory7_Release(factory);
}
