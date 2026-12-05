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

static void check_axis_names(IDWriteFontResource *resource, BOOL variable, BOOL multiple)
{
    static const WCHAR *const multiple_names[] =
    {
        L"Optical Size", L"Weight", L"Grade", L"Width", L"Slant", L"Parametric Thick Stroke",
        L"Parametric Thin Stroke", L"Parametric Counter Width", L"Parametric Uppercase Height",
        L"Parametric Lowercase Height", L"Parametric Ascender Height", L"Parametric Descender Depth",
        L"Parametric Figure Height",
    };
    UINT32 count = IDWriteFontResource_GetFontAxisCount(resource), i;

    for (i = 0; i < count; ++i)
    {
        const WCHAR *expected = NULL;
        IDWriteLocalizedStrings *names = NULL;
        WCHAR text[64];
        UINT32 index;
        BOOL exists;
        HRESULT hr;

        if (variable)
        {
            if (multiple && i < ARRAYSIZE(multiple_names))
                expected = multiple_names[i];
            else if (!multiple && i == 0)
                expected = L"Weight";
        }
        hr = IDWriteFontResource_GetAxisNames(resource, i, &names);
        ok(hr == S_OK, "GetAxisNames returned %#lx for axis %u.\n", hr, i);
        ok(!!names, "Expected a localized string list for axis %u.\n", i);
        if (!names)
            continue;
        if (!expected)
            ok(IDWriteLocalizedStrings_GetCount(names) == 0, "Unexpected names for axis %u.\n", i);
        else
        {
            hr = IDWriteLocalizedStrings_FindLocaleName(names, L"en-us", &index, &exists);
            ok(hr == S_OK && exists, "English name for axis %u is missing, hr %#lx.\n", i, hr);
            if (SUCCEEDED(hr) && exists)
            {
                hr = IDWriteLocalizedStrings_GetString(names, index, text, ARRAYSIZE(text));
                ok(hr == S_OK, "GetString returned %#lx for axis %u.\n", hr, i);
                if (SUCCEEDED(hr))
                    ok(!lstrcmpW(text, expected), "Got name %ls for axis %u, expected %ls.\n", text, i, expected);
            }
        }
        IDWriteLocalizedStrings_Release(names);
    }
}

static void check_axis_value_names(IDWriteFontResource *resource, BOOL variable, BOOL multiple)
{
    static const UINT32 multiple_counts[] = {19, 9, 1, 9, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0};
    UINT32 count = IDWriteFontResource_GetFontAxisCount(resource), i;
    UINT32 weight_axis = multiple ? 1 : 0;
    DWRITE_FONT_AXIS_RANGE range;
    IDWriteLocalizedStrings *names = NULL;
    WCHAR text[32];
    UINT32 index;
    BOOL exists;
    HRESULT hr;

    for (i = 0; i < count; ++i)
    {
        UINT32 expected = 0;
        UINT32 values = IDWriteFontResource_GetAxisValueNameCount(resource, i);

        if (variable)
            expected = multiple ? (i < ARRAYSIZE(multiple_counts) ? multiple_counts[i] : 0) : (i == 0 ? 6 : 0);
        ok(values == expected, "Axis %u has %u named values, expected %u.\n", i, values, expected);
    }
    if (!variable || count <= weight_axis)
        return;

    hr = IDWriteFontResource_GetAxisValueNames(resource, weight_axis, 0, &range, &names);
    ok(hr == S_OK, "GetAxisValueNames returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        FLOAT expected = multiple ? 100.0f : 200.0f;
        ok(range.axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT, "Got axis tag %#x.\n", range.axisTag);
        ok(range.minValue == expected && range.maxValue == expected, "Got range %f to %f, expected %f.\n",
           range.minValue, range.maxValue, expected);
    }
    ok(!!names, "Expected a localized string list for the named weight.\n");
    if (names)
    {
        hr = IDWriteLocalizedStrings_FindLocaleName(names, L"en-us", &index, &exists);
        ok(hr == S_OK && exists, "English weight name is missing, hr %#lx.\n", hr);
        if (SUCCEEDED(hr) && exists)
        {
            hr = IDWriteLocalizedStrings_GetString(names, index, text, ARRAYSIZE(text));
            ok(hr == S_OK, "GetString returned %#lx for the named weight.\n", hr);
            if (SUCCEEDED(hr))
                ok(!lstrcmpW(text, multiple ? L"Thin" : L"ExtraLight"), "Got weight name %ls.\n", text);
        }
        IDWriteLocalizedStrings_Release(names);
    }
}

static void check_face_axes(IDWriteFactory7 *factory, IDWriteFontFile *file, IDWriteFontResource *resource,
                            DWRITE_FONT_SIMULATIONS simulations)
{
    DWRITE_FONT_AXIS_VALUE expected[17], values[ARRAYSIZE(expected)];
    IDWriteFontFace *base;
    IDWriteFontFace5 *face;
    UINT32 count, i;
    HRESULT hr;

    count = IDWriteFontResource_GetFontAxisCount(resource);
    if (!count || count >= ARRAYSIZE(expected))
        return;
    hr = IDWriteFontResource_GetDefaultFontAxisValues(resource, expected, count);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0, simulations, &base);
    ok(hr == S_OK, "CreateFontFace returned %#lx for simulations %#x.\n", hr, simulations);
    if (FAILED(hr))
        return;
    hr = IDWriteFontFace_QueryInterface(base, &IID_IDWriteFontFace5, (void **)&face);
    ok(hr == S_OK, "QueryInterface returned %#lx for IDWriteFontFace5.\n", hr);
    IDWriteFontFace_Release(base);
    if (FAILED(hr))
        return;
    ok(IDWriteFontFace5_GetFontAxisValueCount(face) == count, "Face axis count %u differs from resource count %u.\n",
       IDWriteFontFace5_GetFontAxisValueCount(face), count);
    hr = IDWriteFontFace5_GetFontAxisValues(face, values, count - 1);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "GetFontAxisValues with a small buffer returned %#lx.\n", hr);
    hr = IDWriteFontFace5_GetFontAxisValues(face, values, count);
    ok(hr == S_OK, "GetFontAxisValues with an exact buffer returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
        for (i = 0; i < count; ++i)
            ok(values[i].axisTag == expected[i].axisTag && values[i].value == expected[i].value,
               "Font face axis %u has tag %#x and value %f, expected %#x and %f.\n",
               i, values[i].axisTag, values[i].value, expected[i].axisTag, expected[i].value);
    hr = IDWriteFontFace5_GetFontAxisValues(face, values, count + 1);
    ok(hr == S_OK, "GetFontAxisValues with a larger buffer returned %#lx.\n", hr);
    IDWriteFontFace5_Release(face);
}

struct axis_fixture
{
    const WCHAR *filename;
    FLOAT weight, italic, slant;
    BOOL variable, multiple;
};

static void check_font(IDWriteFactory7 *factory, const WCHAR *directory, const struct axis_fixture *fixture)
{
    WCHAR path[MAX_PATH];
    IDWriteFontResource *resource;
    IDWriteFontFile *file;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, fixture->filename))
    {
        skip("Font path is too long.\n");
        return;
    }
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "CreateFontFileReference returned %#lx for %ls.\n", hr, fixture->filename);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontResource(factory, file, 0, &resource);
    ok(hr == S_OK, "CreateFontResource returned %#lx for %ls.\n", hr, fixture->filename);
    if (SUCCEEDED(hr))
    {
        ok(!!IDWriteFontResource_HasVariations(resource) == fixture->variable,
           "Unexpected HasVariations value for %ls.\n", fixture->filename);
        if (fixture->variable)
            check_variable_axes(resource, fixture->multiple);
        else
            check_fixed_axes(resource, fixture->weight, fixture->italic, fixture->slant);
        check_axis_names(resource, fixture->variable, fixture->multiple);
        check_axis_value_names(resource, fixture->variable, fixture->multiple);
        check_resource_buffer_sizes(resource);
        check_face_axes(factory, file, resource, DWRITE_FONT_SIMULATIONS_NONE);
        check_face_axes(factory, file, resource, DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE);
        IDWriteFontResource_Release(resource);
    }
    IDWriteFontFile_Release(file);
}

START_TEST(FontAxisMetadata)
{
    static const struct axis_fixture fixtures[] =
    {
        {L"STATIC.TTF", 400.0f, 0.0f, 0.0f, FALSE, FALSE},
        {L"BOLD.TTF", 700.0f, 0.0f, 0.0f, FALSE, FALSE},
        {L"ITALIC.TTF", 400.0f, 1.0f, -10.0f, FALSE, FALSE},
        {L"VAR.TTF", 0.0f, 0.0f, 0.0f, TRUE, TRUE},
        {L"SINGLE.TTF", 0.0f, 0.0f, 0.0f, TRUE, FALSE},
    };
    static const struct axis_fixture tahoma = {L"tahoma.ttf", 400.0f, 0.0f, 0.0f, FALSE, FALSE};
    WCHAR directory[MAX_PATH];
    IDWriteFactory7 *factory;
    UINT32 length, i;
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
        for (i = 0; i < ARRAYSIZE(fixtures); ++i)
            check_font(factory, directory, &fixtures[i]);
    }
    else
    {
        length = GetWindowsDirectoryW(directory, ARRAYSIZE(directory));
        if (length && length + ARRAYSIZE(L"\\Fonts") <= ARRAYSIZE(directory))
        {
            lstrcatW(directory, L"\\Fonts");
            check_font(factory, directory, &tahoma);
        }
    }
    IDWriteFactory7_Release(factory);
}
