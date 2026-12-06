#define COBJMACROS
#define CONST_VTABLE
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_3.h>
#include <float.h>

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

static void check_face_reference_axes(IDWriteFontResource *resource, BOOL check_face_reference)
{
    static const DWRITE_FONT_AXIS_VALUE values[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 500.0f},
        {DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, 20.0f},
    };
    static const DWRITE_FONT_AXIS_VALUE reordered[] =
    {
        {DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, 20.0f},
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 500.0f},
    };
    static const DWRITE_FONT_AXIS_VALUE *const requests[] = {NULL, values, values, reordered};
    static const UINT32 counts[] = {0, ARRAYSIZE(values), ARRAYSIZE(values), ARRAYSIZE(reordered)};
    IDWriteFontFaceReference1 *references[ARRAYSIZE(requests)] = {NULL};
    UINT32 i, j;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(references); ++i)
    {
        hr = IDWriteFontResource_CreateFontFaceReference(resource, DWRITE_FONT_SIMULATIONS_NONE, requests[i], counts[i],
                                                        &references[i]);
        ok(hr == S_OK, "CreateFontFaceReference returned %#lx for request %u.\n", hr, i);
        if (FAILED(hr))
            continue;
        ok(IDWriteFontFaceReference1_GetFontAxisValueCount(references[i]) == counts[i],
           "Unexpected axis count for reference %u.\n", i);
    }
    for (i = 0; i < ARRAYSIZE(references); ++i)
    {
        IDWriteFontFaceReference *embedded = NULL;
        IDWriteFontFace5 *face;

        if (!references[i])
            continue;
        if (check_face_reference)
        {
            hr = IDWriteFontFaceReference1_CreateFontFace(references[i], &face);
            ok(hr == S_OK, "Creating face %u returned %#lx.\n", i, hr);
            if (SUCCEEDED(hr))
            {
                hr = IDWriteFontFace5_GetFontFaceReference(face, &embedded);
                ok(hr == S_OK, "Getting the reference from face %u returned %#lx.\n", i, hr);
                IDWriteFontFace5_Release(face);
            }
        }
        for (j = 0; j < ARRAYSIZE(references); ++j)
        {
            BOOL expected = requests[i] == requests[j];
            BOOL equal;

            if (!references[j])
                continue;
            equal = IDWriteFontFaceReference1_Equals(references[i], (IDWriteFontFaceReference *)references[j]);
            ok(!!equal == expected, "Comparison %u to %u returned %d, expected %d.\n", i, j, equal, expected);
            if (embedded)
            {
                equal = IDWriteFontFaceReference_Equals(embedded, (IDWriteFontFaceReference *)references[j]);
                ok(!!equal == expected, "Face reference %u to %u returned %d, expected %d.\n", i, j, equal, expected);
            }
        }
        if (embedded)
            IDWriteFontFaceReference_Release(embedded);
    }
    for (i = 0; i < ARRAYSIZE(references); ++i)
        if (references[i])
            IDWriteFontFaceReference1_Release(references[i]);
}

static void check_face_reference_simulations(IDWriteFontResource *resource)
{
    IDWriteFontFaceReference *regular = NULL, *oblique = NULL;
    IDWriteFontFaceReference1 *resource_ref;
    IDWriteFontFace5 *face;
    HRESULT hr;

    hr = IDWriteFontResource_CreateFontFace(resource, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &face);
    ok(hr == S_OK, "Creating a regular face returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontFace5_GetFontFaceReference(face, &regular);
        ok(hr == S_OK, "Getting the regular face reference returned %#lx.\n", hr);
        IDWriteFontFace5_Release(face);
    }
    hr = IDWriteFontResource_CreateFontFace(resource, DWRITE_FONT_SIMULATIONS_OBLIQUE, NULL, 0, &face);
    ok(hr == S_OK, "Creating an oblique face returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontFace5_GetFontFaceReference(face, &oblique);
        ok(hr == S_OK, "Getting the oblique face reference returned %#lx.\n", hr);
        IDWriteFontFace5_Release(face);
    }
    if (regular)
    {
        ok(!!IDWriteFontFaceReference_Equals(regular, regular), "A face reference differs from itself.\n");
        if (oblique)
            ok(!IDWriteFontFaceReference_Equals(regular, oblique), "Oblique simulation did not change reference equality.\n");
        hr = IDWriteFontResource_CreateFontFaceReference(resource, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0,
                &resource_ref);
        ok(hr == S_OK, "Creating a regular resource reference returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(!!IDWriteFontFaceReference_Equals(regular, (IDWriteFontFaceReference *)resource_ref),
               "The regular face and resource references differ.\n");
            IDWriteFontFaceReference1_Release(resource_ref);
        }
        IDWriteFontFaceReference_Release(regular);
    }
    if (oblique)
        IDWriteFontFaceReference_Release(oblique);
}

static void check_reference_file_info(IDWriteFontFaceReference *reference, const char *name, UINT64 size,
        const FILETIME *write_time)
{
    FILETIME time = {0xcccccccc, 0xcccccccc};
    UINT64 actual;
    HRESULT hr;

    actual = IDWriteFontFaceReference_GetFileSize(reference);
    ok(actual == size, "%s file size is %I64u, expected %I64u.\n", name, actual, size);
    actual = IDWriteFontFaceReference_GetLocalFileSize(reference);
    ok(actual == size, "%s local file size is %I64u, expected %I64u.\n", name, actual, size);
    hr = IDWriteFontFaceReference_GetFileTime(reference, &time);
    ok(hr == S_OK && time.dwLowDateTime == write_time->dwLowDateTime &&
            time.dwHighDateTime == write_time->dwHighDateTime,
            "%s file time returned %#lx and %08lx:%08lx, expected %08lx:%08lx.\n", name, hr,
            time.dwHighDateTime, time.dwLowDateTime, write_time->dwHighDateTime, write_time->dwLowDateTime);
    ok(IDWriteFontFaceReference_GetLocality(reference) == DWRITE_LOCALITY_LOCAL, "%s font is not local.\n", name);
}

static void check_local_font_download_requests(IDWriteFontFaceReference *reference, IDWriteFontDownloadQueue *queue,
        UINT16 glyph, UINT64 size)
{
    static const WCHAR letter = L'A';
    UINT64 generation = IDWriteFontDownloadQueue_GetGenerationCount(queue);
    HRESULT hr;

    ok(IDWriteFontDownloadQueue_IsEmpty(queue), "The download queue was not initially empty.\n");
    hr = IDWriteFontFaceReference_EnqueueFontDownloadRequest(reference);
    ok(hr == S_OK, "Enqueuing the local font returned %#lx.\n", hr);
    hr = IDWriteFontFaceReference_EnqueueCharacterDownloadRequest(reference, &letter, 1);
    ok(hr == S_OK, "Enqueuing the local character returned %#lx.\n", hr);
    hr = IDWriteFontFaceReference_EnqueueGlyphDownloadRequest(reference, &glyph, 1);
    ok(hr == S_OK, "Enqueuing the local glyph returned %#lx.\n", hr);
    hr = IDWriteFontFaceReference_EnqueueFileFragmentDownloadRequest(reference, 0, 16);
    ok(hr == S_OK, "Enqueuing the first local fragment returned %#lx.\n", hr);
    hr = IDWriteFontFaceReference_EnqueueFileFragmentDownloadRequest(reference, size - 16, 16);
    ok(hr == S_OK, "Enqueuing the last local fragment returned %#lx.\n", hr);
    ok(IDWriteFontDownloadQueue_IsEmpty(queue), "The local requests reached the download queue.\n");
    ok(IDWriteFontDownloadQueue_GetGenerationCount(queue) == generation, "The local requests changed the queue generation.\n");
}

static void check_face_locality(IDWriteFontFace5 *face, IDWriteFontDownloadQueue *queue, UINT16 glyph)
{
    static const WCHAR text[] = {'A', 0xe000};
    const UINT32 missing_character = text[1];
    UINT16 glyphs[] = {glyph, 0};
    UINT32 count;
    UINT16 missing_glyph = 0xffff;
    BOOL local;
    HRESULT hr;

    hr = IDWriteFontFace5_GetGlyphIndices(face, &missing_character, 1, &missing_glyph);
    ok(hr == S_OK && !missing_glyph, "The absent character returned %#lx and glyph %u.\n", hr, missing_glyph);
    if (FAILED(hr) || missing_glyph)
        return;
    ok(IDWriteFontFace5_IsCharacterLocal(face, text[0]), "The supported character was not local.\n");
    ok(!IDWriteFontFace5_IsCharacterLocal(face, text[1]), "The absent character was local.\n");
    ok(IDWriteFontFace5_IsGlyphLocal(face, glyph), "The mapped glyph was not local.\n");
    ok(IDWriteFontFace5_IsGlyphLocal(face, 0), "The glyph at index zero was not local.\n");

    for (count = 0; count <= ARRAYSIZE(text); ++count)
    {
        local = 2;
        hr = IDWriteFontFace5_AreCharactersLocal(face, text, count, TRUE, &local);
        ok(hr == S_OK && local == (count < ARRAYSIZE(text)),
           "%u characters returned %#lx and locality %d.\n", count, hr, local);
        local = 2;
        hr = IDWriteFontFace5_AreGlyphsLocal(face, glyphs, count, TRUE, &local);
        ok(hr == S_OK && local == TRUE, "%u glyphs returned %#lx and locality %d.\n", count, hr, local);
    }
    ok(IDWriteFontDownloadQueue_IsEmpty(queue), "The locality queries added a download request.\n");
}

static void check_font_reference_file_info(IDWriteFactory7 *factory, IDWriteFontFile *file,
        const char *source, UINT64 size, const FILETIME *write_time)
{
    const UINT32 letter = 'A';
    IDWriteFontDownloadQueue *queue;
    IDWriteFontFaceReference *embedded;
    IDWriteFontFaceReference1 *reference;
    IDWriteFontFace5 *face;
    UINT16 glyph;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
    ok(hr == S_OK, "Creating the %s file reference returned %#lx.\n", source, hr);
    if (FAILED(hr))
        return;
    check_reference_file_info((IDWriteFontFaceReference *)reference, source, size, write_time);
    hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
    ok(hr == S_OK, "Creating the %s face returned %#lx.\n", source, hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontFace5_GetFontFaceReference(face, &embedded);
    ok(hr == S_OK, "Getting the reference from the %s face returned %#lx.\n", source, hr);
    if (SUCCEEDED(hr))
    {
        check_reference_file_info(embedded, source, size, write_time);
        hr = IDWriteFontFace5_GetGlyphIndices(face, &letter, 1, &glyph);
        ok(hr == S_OK && glyph, "Getting the %s glyph returned %#lx.\n", source, hr);
        if (SUCCEEDED(hr) && glyph && size >= 16)
        {
            hr = IDWriteFactory7_GetFontDownloadQueue(factory, &queue);
            ok(hr == S_OK, "Getting the download queue returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                check_face_locality(face, queue, glyph);
                check_local_font_download_requests((IDWriteFontFaceReference *)reference, queue, glyph, size);
                check_local_font_download_requests(embedded, queue, glyph, size);
                IDWriteFontDownloadQueue_Release(queue);
            }
        }
        IDWriteFontFaceReference_Release(embedded);
    }
    IDWriteFontFace5_Release(face);
done:
    IDWriteFontFaceReference1_Release(reference);
}

static void test_font_reference_file_info(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const FILETIME no_write_time = {0};
    IDWriteInMemoryFontFileLoader *loader;
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    IDWriteFontFile *file;
    WCHAR path[MAX_PATH];
    FILE *input;
    BYTE *bytes;
    DWORD read = 0;
    BOOL success;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"STATIC.TTF"))
        return;
    success = GetFileAttributesExW(path, GetFileExInfoStandard, &attributes);
    ok(success, "Getting font file attributes failed, error %lu.\n", GetLastError());
    if (!success)
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating the local font file returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        const UINT64 size = ((UINT64)attributes.nFileSizeHigh << 32) | attributes.nFileSizeLow;

        check_font_reference_file_info(factory, file, "disk-backed", size, &attributes.ftLastWriteTime);
        IDWriteFontFile_Release(file);
    }
    if (attributes.nFileSizeHigh || !attributes.nFileSizeLow)
        return;
    input = _wfopen(path, L"rb");
    ok(!!input, "Opening the font fixture failed.\n");
    if (!input)
        return;
    bytes = malloc(attributes.nFileSizeLow);
    if (bytes)
        read = fread(bytes, 1, attributes.nFileSizeLow, input);
    fclose(input);
    ok(read == attributes.nFileSizeLow, "Reading the font fixture returned %lu bytes.\n", read);
    if (read != attributes.nFileSizeLow)
        goto done;

    hr = IDWriteFactory7_CreateInMemoryFontFileLoader(factory, &loader);
    ok(hr == S_OK, "Creating the in-memory loader returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFactory7_RegisterFontFileLoader(factory, (IDWriteFontFileLoader *)loader);
    ok(hr == S_OK, "Registering the in-memory loader returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteInMemoryFontFileLoader_CreateInMemoryFontFileReference(loader, (IDWriteFactory *)factory,
                bytes, read, NULL, &file);
        ok(hr == S_OK, "Creating the in-memory file returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            check_font_reference_file_info(factory, file, "memory-backed", read, &no_write_time);
            IDWriteFontFile_Release(file);
        }
        hr = IDWriteFactory7_UnregisterFontFileLoader(factory, (IDWriteFontFileLoader *)loader);
        ok(hr == S_OK, "Unregistering the in-memory loader returned %#lx.\n", hr);
    }
    IDWriteInMemoryFontFileLoader_Release(loader);
done:
    free(bytes);
}

static void check_outline_glyph_image_formats(IDWriteFontFace5 *face)
{
    static const UINT32 ranges[][2] = {{12, 12}, {8, 24}, {0, 0}, {24, 8}};
    const UINT32 letter = 'A';
    DWRITE_GLYPH_IMAGE_FORMATS formats;
    UINT16 glyphs[2] = {0};
    UINT32 i, j;
    HRESULT hr;

    formats = IDWriteFontFace5_GetGlyphImageFormats(face);
    ok(formats == DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE, "Unexpected face image formats %#x.\n", formats);
    hr = IDWriteFontFace5_GetGlyphIndices(face, &letter, 1, &glyphs[1]);
    ok(hr == S_OK && glyphs[1], "Getting the outline glyph returned %#lx, index %u.\n", hr, glyphs[1]);
    if (FAILED(hr) || !glyphs[1])
        return;

    for (i = 0; i < ARRAYSIZE(glyphs); ++i)
    {
        for (j = 0; j < ARRAYSIZE(ranges); ++j)
        {
            formats = DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE;
            hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[i], ranges[j][0], ranges[j][1], &formats);
            ok(hr == S_OK && formats == DWRITE_GLYPH_IMAGE_FORMATS_NONE,
               "Glyph %u at %u to %u ppem returned %#lx, formats %#x.\n",
               glyphs[i], ranges[j][0], ranges[j][1], hr, formats);
        }
    }
}

static void check_outline_glyph_image_data(IDWriteFontFace5 *face)
{
    static const struct
    {
        DWRITE_GLYPH_IMAGE_FORMATS format;
        HRESULT result;
    } requests[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_PNG, S_OK},
        {DWRITE_GLYPH_IMAGE_FORMATS_JPEG, S_OK},
        {DWRITE_GLYPH_IMAGE_FORMATS_SVG, S_OK},
        {DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE, E_INVALIDARG},
        {DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_SVG, E_INVALIDARG},
        {DWRITE_GLYPH_IMAGE_FORMATS_NONE, E_INVALIDARG},
    };
    UINT32 i;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(requests); ++i)
    {
        DWRITE_GLYPH_IMAGE_DATA data = {0};
        void *context = &data;

        data.imageData = &data;
        data.imageDataSize = 1;
        data.pixelsPerEm = 1;
        data.pixelSize.width = data.pixelSize.height = 1;
        hr = IDWriteFontFace5_GetGlyphImageData(face, 0, 12, requests[i].format, &data, &context);
        ok(hr == requests[i].result, "GetGlyphImageData format %#x returned %#lx, expected %#lx.\n",
           requests[i].format, hr, requests[i].result);
        ok(!context && !data.imageData && !data.imageDataSize && !data.pixelsPerEm &&
           !data.pixelSize.width && !data.pixelSize.height, "Image data was not cleared for format %#x.\n",
           requests[i].format);
        if (SUCCEEDED(hr) && context && context != &data)
            IDWriteFontFace5_ReleaseGlyphImageData(face, context);
    }
}

struct glyph_image_origins
{
    D2D1_POINT_2L left, right, top, bottom;
};

struct glyph_image_fixture
{
    const WCHAR *filename;
    UINT32 sizes[2];
    struct glyph_image_origins origins[2];
    UINT32 missing_codepoint;
};

static void test_png_glyph_image_data(IDWriteFactory7 *factory, const WCHAR *path,
        const struct glyph_image_fixture *fixture)
{
    static const UINT32 codepoints[] = {0x1f600, 0x2764};
    const struct glyph_image_origins *origins = fixture->origins;
    static const UINT32 sizes[] = {16, 109, 200};
    static const BYTE signature[] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    IDWriteFontFaceReference1 *reference;
    DWRITE_GLYPH_IMAGE_FORMATS formats;
    DWRITE_GLYPH_IMAGE_DATA data = {0};
    IDWriteFontFace5 *face;
    IDWriteFontFile *file;
    UINT16 glyphs[ARRAYSIZE(codepoints)] = {0}, missing_glyph = 0;
    UINT32 ids[ARRAYSIZE(codepoints)] = {0}, i, j;
    void *context = NULL;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating the bitmap fixture returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating the bitmap font reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
    IDWriteFontFaceReference1_Release(reference);
    ok(hr == S_OK, "Creating the bitmap font face returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    formats = IDWriteFontFace5_GetGlyphImageFormats(face);
    ok(formats == (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_PNG),
       "Unexpected bitmap face formats %#x.\n", formats);
    hr = IDWriteFontFace5_GetGlyphIndices(face, codepoints, ARRAYSIZE(codepoints), glyphs);
    ok(hr == S_OK && glyphs[0] && glyphs[1], "Mapping bitmap glyphs returned %#lx.\n", hr);
    if (SUCCEEDED(hr) && glyphs[0] && glyphs[1])
    {
        for (i = 0; i < ARRAYSIZE(glyphs); ++i)
        {
            formats = DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE;
            hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[i], 100, 120, &formats);
            ok(hr == S_OK && formats == DWRITE_GLYPH_IMAGE_FORMATS_PNG,
               "Glyph %u in range returned %#lx, formats %#x.\n", glyphs[i], hr, formats);
            hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[i], 108, 108, &formats);
            ok(hr == S_OK && formats == DWRITE_GLYPH_IMAGE_FORMATS_NONE,
               "Glyph %u outside the strike returned %#lx, formats %#x.\n", glyphs[i], hr, formats);

            for (j = 0; j < ARRAYSIZE(sizes); ++j)
            {
                hr = IDWriteFontFace5_GetGlyphImageData(face, glyphs[i], sizes[j],
                        DWRITE_GLYPH_IMAGE_FORMATS_PNG, &data, &context);
                ok(hr == S_OK, "Glyph %u at %u ppem returned %#lx.\n", glyphs[i], sizes[j], hr);
                if (FAILED(hr))
                    continue;
                ok(data.imageDataSize == fixture->sizes[i] && data.imageData &&
                   data.imageDataSize >= sizeof(signature) && !memcmp(data.imageData, signature, sizeof(signature)),
                   "Glyph %u at %u ppem returned %u bytes of image data.\n", glyphs[i], sizes[j], data.imageDataSize);
                ok(data.pixelsPerEm == 109 && data.pixelSize.width == 136 && data.pixelSize.height == 128,
                   "Glyph %u returned %u ppem and pixel size %ux%u.\n", glyphs[i], data.pixelsPerEm,
                   data.pixelSize.width, data.pixelSize.height);
                ok(data.horizontalLeftOrigin.x == origins[i].left.x &&
                   data.horizontalLeftOrigin.y == origins[i].left.y &&
                   data.horizontalRightOrigin.x == origins[i].right.x &&
                   data.horizontalRightOrigin.y == origins[i].right.y &&
                   data.verticalTopOrigin.x == origins[i].top.x && data.verticalTopOrigin.y == origins[i].top.y &&
                   data.verticalBottomOrigin.x == origins[i].bottom.x &&
                   data.verticalBottomOrigin.y == origins[i].bottom.y,
                   "Glyph %u returned unexpected bitmap origins.\n", glyphs[i]);
                if (!j)
                    ids[i] = data.uniqueDataId;
                ok(data.uniqueDataId == ids[i], "Glyph %u changed its image ID at %u ppem.\n", glyphs[i], sizes[j]);
                if (data.imageData)
                    IDWriteFontFace5_ReleaseGlyphImageData(face, context);
            }
        }
        ok(ids[0] != ids[1], "Distinct PNG images returned the same ID %u.\n", ids[0]);
    }
    if (fixture->missing_codepoint)
    {
        hr = IDWriteFontFace5_GetGlyphIndices(face, &fixture->missing_codepoint, 1, &missing_glyph);
        ok(hr == S_OK && missing_glyph > min(glyphs[0], glyphs[1]) && missing_glyph < max(glyphs[0], glyphs[1]),
           "Expected a glyph in the sparse range, got %u and HRESULT %#lx.\n", missing_glyph, hr);
        if (SUCCEEDED(hr))
        {
            formats = DWRITE_GLYPH_IMAGE_FORMATS_PNG;
            hr = IDWriteFontFace5_GetGlyphImageFormats_(face, missing_glyph, 109, 109, &formats);
            ok(hr == S_OK && formats == DWRITE_GLYPH_IMAGE_FORMATS_NONE,
               "Sparse glyph %u returned %#lx, formats %#x.\n", missing_glyph, hr, formats);
        }
    }
    hr = IDWriteFontFace5_GetGlyphImageData(face, missing_glyph, 109, DWRITE_GLYPH_IMAGE_FORMATS_PNG, &data, &context);
    ok(hr == S_OK && !data.imageData && !data.imageDataSize && !context,
       "The glyph without a PNG image returned %#lx and %u bytes.\n", hr, data.imageDataSize);
    if (SUCCEEDED(hr) && data.imageData)
        IDWriteFontFace5_ReleaseGlyphImageData(face, context);
    IDWriteFontFace5_Release(face);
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
    if (simulations == DWRITE_FONT_SIMULATIONS_NONE)
    {
        check_outline_glyph_image_formats(face);
        check_outline_glyph_image_data(face);
    }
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
        {
            check_fixed_axes(resource, fixture->weight, fixture->italic, fixture->slant);
            if (!fixture->italic)
                check_face_reference_simulations(resource);
        }
        check_axis_names(resource, fixture->variable, fixture->multiple);
        check_axis_value_names(resource, fixture->variable, fixture->multiple);
        check_face_reference_axes(resource, fixture->multiple);
        check_resource_buffer_sizes(resource);
        check_face_axes(factory, file, resource, DWRITE_FONT_SIMULATIONS_NONE);
        check_face_axes(factory, file, resource, DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE);
        IDWriteFontResource_Release(resource);
    }
    IDWriteFontFile_Release(file);
}

struct stat_fixture
{
    const WCHAR *filename;
    UINT32 count, index;
    DWRITE_FONT_AXIS_TAG tag;
    FLOAT nominal, minimum, maximum;
    DWRITE_FONT_AXIS_ATTRIBUTES attributes;
    const WCHAR *axis_name;
    UINT32 name_count;
    FLOAT named_minimum, named_maximum;
    const WCHAR *value_name;
};

static BOOL stat_range_matches(FLOAT actual, FLOAT expected)
{
    if (expected == -FLT_MAX)
        return actual < -FLT_MAX;
    if (expected == FLT_MAX)
        return actual > FLT_MAX;
    return actual == expected;
}

static void check_stat_name(IDWriteLocalizedStrings *names, const WCHAR *expected)
{
    WCHAR text[64];
    BOOL exists;
    UINT32 index;
    HRESULT hr;

    ok(!!names, "Expected localized strings for %ls.\n", expected);
    if (!names)
        return;

    hr = IDWriteLocalizedStrings_FindLocaleName(names, L"en-us", &index, &exists);
    ok(hr == S_OK && exists, "No English string for %ls, hr %#lx.\n", expected, hr);
    if (SUCCEEDED(hr) && exists)
    {
        hr = IDWriteLocalizedStrings_GetString(names, index, text, ARRAYSIZE(text));
        ok(hr == S_OK, "GetString returned %#lx for %ls.\n", hr, expected);
        if (SUCCEEDED(hr))
            ok(!lstrcmpW(text, expected), "Got %ls, expected %ls.\n", text, expected);
    }
}

static void check_stat_fixture(IDWriteFactory7 *factory, const WCHAR *directory, const struct stat_fixture *fixture)
{
    DWRITE_FONT_AXIS_VALUE defaults[16];
    DWRITE_FONT_AXIS_RANGE ranges[ARRAYSIZE(defaults)], named;
    IDWriteLocalizedStrings *names = NULL;
    WCHAR path[MAX_PATH];
    IDWriteFontResource *resource;
    IDWriteFontFile *file;
    UINT32 count, index = fixture->index;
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
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "CreateFontResource returned %#lx for %ls.\n", hr, fixture->filename);
    if (FAILED(hr))
        return;

    count = IDWriteFontResource_GetFontAxisCount(resource);
    ok(count == fixture->count, "Got %u axes for %ls, expected %u.\n", count, fixture->filename, fixture->count);
    if (count > index && count <= ARRAYSIZE(defaults))
    {
        hr = IDWriteFontResource_GetDefaultFontAxisValues(resource, defaults, count);
        ok(hr == S_OK, "GetDefaultFontAxisValues returned %#lx for %ls.\n", hr, fixture->filename);
        if (SUCCEEDED(hr))
        {
            ok(defaults[index].axisTag == fixture->tag, "Got axis tag %#x at %u for %ls, expected %#x.\n",
               defaults[index].axisTag, index, fixture->filename, fixture->tag);
            ok(defaults[index].value == fixture->nominal, "Got default %f for %ls, expected %f.\n",
               defaults[index].value, fixture->filename, fixture->nominal);
        }
        hr = IDWriteFontResource_GetFontAxisRanges(resource, ranges, count);
        ok(hr == S_OK, "GetFontAxisRanges returned %#lx for %ls.\n", hr, fixture->filename);
        if (SUCCEEDED(hr))
            ok(ranges[index].axisTag == fixture->tag && stat_range_matches(ranges[index].minValue, fixture->minimum) &&
               stat_range_matches(ranges[index].maxValue, fixture->maximum), "Got tag %#x and range %f to %f for %ls.\n",
               ranges[index].axisTag, ranges[index].minValue, ranges[index].maxValue, fixture->filename);
        ok(IDWriteFontResource_GetFontAxisAttributes(resource, index) == fixture->attributes,
           "Unexpected attributes for %ls.\n", fixture->filename);
        hr = IDWriteFontResource_GetAxisNames(resource, index, &names);
        ok(hr == S_OK, "GetAxisNames returned %#lx for %ls.\n", hr, fixture->filename);
        check_stat_name(names, fixture->axis_name);
        if (names)
            IDWriteLocalizedStrings_Release(names);

        count = IDWriteFontResource_GetAxisValueNameCount(resource, index);
        ok(count == fixture->name_count, "Got %u named values for %ls, expected %u.\n",
           count, fixture->filename, fixture->name_count);
        if (count && fixture->value_name)
        {
            names = NULL;
            hr = IDWriteFontResource_GetAxisValueNames(resource, index, 0, &named, &names);
            ok(hr == S_OK, "GetAxisValueNames returned %#lx for %ls.\n", hr, fixture->filename);
            if (SUCCEEDED(hr))
                ok(named.axisTag == fixture->tag && stat_range_matches(named.minValue, fixture->named_minimum) &&
                   stat_range_matches(named.maxValue, fixture->named_maximum), "Got named tag %#x and range %f to %f for %ls.\n",
                   named.axisTag, named.minValue, named.maxValue, fixture->filename);
            check_stat_name(names, fixture->value_name);
            if (names)
                IDWriteLocalizedStrings_Release(names);
        }
    }
    IDWriteFontResource_Release(resource);
}

static void check_font_set_ranges(IDWriteFontSet1 *set, UINT32 index,
                                  const DWRITE_FONT_AXIS_RANGE *expected, UINT32 count, BOOL missing)
{
    const UINT32 capacities[] = {0, 1, count, count + 1};
    UINT32 i, j;

    for (i = 0; i < ARRAYSIZE(capacities); ++i)
    {
        DWRITE_FONT_AXIS_RANGE ranges[16];
        UINT32 capacity = capacities[i], actual = 0xdeadbeef;
        HRESULT expected_hr = missing ? E_FAIL : capacity < count ? E_NOT_SUFFICIENT_BUFFER : S_OK, hr;

        memset(ranges, 0xcc, sizeof(ranges));
        if (index == ~0u)
            hr = IDWriteFontSet1_GetFontAxisRanges(set, capacity ? ranges : NULL, capacity, &actual);
        else
            hr = IDWriteFontSet1_GetFontAxisRanges_(set, index, capacity ? ranges : NULL, capacity, &actual);
        ok(hr == expected_hr && actual == count,
           "Index %u capacity %u returned %#lx and %u axes, expected %#lx and %u.\n",
           index, capacity, hr, actual, expected_hr, count);
        for (j = 0; j < min(capacity, count); ++j)
            ok(ranges[j].axisTag == expected[j].axisTag && ranges[j].minValue == expected[j].minValue &&
               ranges[j].maxValue == expected[j].maxValue, "Unexpected range %u at index %u, capacity %u.\n",
               j, index, capacity);
        for (; j < capacity; ++j)
            ok(!ranges[j].axisTag && ranges[j].minValue == 0 && ranges[j].maxValue == 0,
               "Unused range %u at index %u, capacity %u was not cleared.\n", j, index, capacity);
    }
}

static void check_filtered_set(IDWriteFontSet1 *set, IDWriteFontSet1 *filtered, const UINT32 *indices, UINT32 count)
{
    UINT32 i, actual = IDWriteFontSet1_GetFontCount(filtered);

    ok(actual == count, "Got %u selected fonts, expected %u.\n", actual, count);
    for (i = 0; i < min(actual, count); ++i)
    {
        IDWriteFontFaceReference *expected, *reference;
        HRESULT hr;

        hr = IDWriteFontSet_GetFontFaceReference((IDWriteFontSet *)set, indices[i], &expected);
        ok(hr == S_OK, "Original reference %u returned %#lx.\n", indices[i], hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFontSet_GetFontFaceReference((IDWriteFontSet *)filtered, i, &reference);
        ok(hr == S_OK, "Selected reference %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            ok(IDWriteFontFaceReference_Equals(reference, expected),
               "Selected reference %u does not match source index %u.\n", i, indices[i]);
            IDWriteFontFaceReference_Release(reference);
        }
        IDWriteFontFaceReference_Release(expected);
    }
}

static void check_font_set_selection(IDWriteFontSet1 *set)
{
    static const UINT32 ordered[] = {2, 0, 2, 1};
    static const UINT32 invalid[] = {0, 4, 1};
    static const struct
    {
        const UINT32 *indices;
        UINT32 count;
        HRESULT hr;
    } cases[] =
    {
        {NULL, 0, S_OK},
        {ordered, ARRAYSIZE(ordered), S_OK},
        {invalid, ARRAYSIZE(invalid), E_INVALIDARG},
    };
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        IDWriteFontSet1 *filtered = (void *)0xdeadbeef;
        HRESULT hr = IDWriteFontSet1_GetFilteredFonts__(set, cases[i].indices, cases[i].count, &filtered);

        ok(hr == cases[i].hr, "Index selection %u returned %#lx, expected %#lx.\n", i, hr, cases[i].hr);
        if (SUCCEEDED(hr))
        {
            ok(filtered && filtered != set, "Index selection %u returned %p.\n", i, filtered);
            if (filtered)
            {
                check_filtered_set(set, filtered, cases[i].indices, cases[i].count);
                IDWriteFontSet1_Release(filtered);
            }
        }
        else
            ok(!filtered, "Index selection %u left output %p after failure.\n", i, filtered);
    }
}

static void check_font_set_property_selection(IDWriteFontSet1 *set)
{
    static const DWRITE_FONT_PROPERTY props[] =
    {
        {DWRITE_FONT_PROPERTY_ID_POSTSCRIPT_NAME, L"cascadiacode-regular", L""},
        {DWRITE_FONT_PROPERTY_ID_FULL_NAME, L"Cascadia Code Italic", L"fr-FR"},
        {DWRITE_FONT_PROPERTY_ID_NONE, L"", L""},
        {DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME, L"Cascadia Code", L""},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, L"Cascadia Code", L""},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT, L"400", L""},
    };
    static const struct
    {
        UINT32 first, property_count;
        BOOL any;
        UINT32 count, indices[4];
    } cases[] =
    {
        {0, 0, FALSE, 4, {0, 1, 2, 3}},
        {0, 0, TRUE, 4, {0, 1, 2, 3}},
        {0, 1, FALSE, 1, {0}},
        {1, 1, TRUE, 1, {2}},
        {0, 2, FALSE, 0, {0}},
        {0, 2, TRUE, 2, {0, 2}},
        {1, 2, FALSE, 0, {0}},
        {1, 2, TRUE, 1, {2}},
        {2, 1, FALSE, 0, {0}},
        {3, 1, FALSE, 3, {0, 1, 2}},
        {4, 1, TRUE, 3, {0, 1, 2}},
        {5, 1, FALSE, 0, {0}},
    };
    static const UINT32 capacities[] = {0, 1, 2, 5};
    unsigned int i, j, k;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        const DWRITE_FONT_PROPERTY *filter = cases[i].property_count ? props + cases[i].first : NULL;
        UINT32 index_count = !cases[i].property_count && cases[i].any ? 0 : cases[i].count;
        IDWriteFontSet1 *filtered = NULL;
        HRESULT hr;

        hr = IDWriteFontSet1_GetFilteredFonts(set, filter, cases[i].property_count, cases[i].any, &filtered);
        ok(hr == S_OK && filtered, "Property selection %u returned %#lx and %p.\n", i, hr, filtered);
        if (SUCCEEDED(hr) && filtered)
        {
            check_filtered_set(set, filtered, cases[i].indices, cases[i].count);
            IDWriteFontSet1_Release(filtered);
        }

        for (j = 0; j < ARRAYSIZE(capacities); ++j)
        {
            UINT32 capacity = capacities[j], count = 0xdeadbeef, indices[5];
            HRESULT expected_hr = capacity < index_count ? E_NOT_SUFFICIENT_BUFFER : S_OK;

            memset(indices, 0xcc, sizeof(indices));
            hr = IDWriteFontSet1_GetFilteredFontIndices(set, filter, cases[i].property_count,
                    cases[i].any, capacity ? indices : NULL, capacity, &count);
            ok(hr == expected_hr && count == index_count,
               "Property selection %u capacity %u returned %#lx and %u, expected %#lx and %u.\n",
               i, capacity, hr, count, expected_hr, index_count);
            for (k = 0; k < capacity; ++k)
            {
                UINT32 expected = k < index_count ? cases[i].indices[k] : 0;
                ok(indices[k] == expected, "Property selection %u capacity %u entry %u was %u, expected %u.\n",
                   i, capacity, k, indices[k], expected);
            }
        }
    }
}

static void check_font_set_faces(IDWriteFontSet1 *set, UINT32 index, UINT32 count, HRESULT expected_hr)
{
    IDWriteFontFaceReference1 *reference = (void *)0xdeadbeef;
    IDWriteFontFace5 *face = (void *)0xdeadbeef;
    DWRITE_FONT_AXIS_VALUE reference_axes[14] = {{0}}, face_axes[14] = {{0}};
    unsigned int i;
    HRESULT hr, ref_axes_hr = E_FAIL;

    hr = IDWriteFontSet1_GetFontFaceReference(set, index, &reference);
    ok(hr == expected_hr, "Font set reference %u returned %#lx, expected %#lx.\n", index, hr, expected_hr);
    if (SUCCEEDED(hr))
    {
        ok(IDWriteFontFaceReference1_GetFontFaceIndex(reference) == 0, "Unexpected face index for entry %u.\n", index);
        ok(IDWriteFontFaceReference1_GetFontAxisValueCount(reference) == count, "Unexpected reference axes for %u.\n", index);
        ref_axes_hr = IDWriteFontFaceReference1_GetFontAxisValues(reference, reference_axes, count);
        ok(ref_axes_hr == S_OK, "Reference axis values for %u returned %#lx.\n", index, ref_axes_hr);
        IDWriteFontFaceReference1_Release(reference);
    }
    else
        ok(!reference, "Failed reference selection %u returned %p.\n", index, reference);

    hr = IDWriteFontSet1_CreateFontFace(set, index, &face);
    ok(hr == expected_hr, "Creating face for %u returned %#lx, expected %#lx.\n", index, hr, expected_hr);
    if (SUCCEEDED(hr))
    {
        ok(IDWriteFontFace5_GetIndex(face) == 0, "Unexpected created face index for %u.\n", index);
        ok(IDWriteFontFace5_GetFontAxisValueCount(face) == count, "Unexpected face axes for %u.\n", index);
        hr = IDWriteFontFace5_GetFontAxisValues(face, face_axes, count);
        ok(hr == S_OK, "Face axis values for %u returned %#lx.\n", index, hr);
        if (SUCCEEDED(hr) && SUCCEEDED(ref_axes_hr))
            for (i = 0; i < count; ++i)
                ok(reference_axes[i].axisTag == face_axes[i].axisTag && reference_axes[i].value == face_axes[i].value,
                   "Entry %u axis %u differs between reference and face.\n", index, i);
        IDWriteFontFace5_Release(face);
    }
    else
        ok(!face, "Failed face creation %u returned %p.\n", index, face);
}

static void check_font_set_axis_selection(IDWriteFontSet1 *set, const DWRITE_FONT_AXIS_RANGE *ranges,
        UINT32 range_count, BOOL any, const UINT32 *expected, UINT32 expected_count)
{
    static const UINT32 capacities[] = {0, 1, 5};
    IDWriteFontSet1 *filtered = NULL;
    unsigned int i, j;
    HRESULT hr;

    hr = IDWriteFontSet1_GetFilteredFonts_(set, ranges, range_count, any, &filtered);
    ok(hr == S_OK && filtered, "Axis selection returned %#lx and %p.\n", hr, filtered);
    if (SUCCEEDED(hr) && filtered)
    {
        check_filtered_set(set, filtered, expected, expected_count);
        IDWriteFontSet1_Release(filtered);
    }

    for (i = 0; i < ARRAYSIZE(capacities); ++i)
    {
        UINT32 capacity = capacities[i], count = ~0u, indices[5];
        HRESULT expected_hr = capacity < expected_count ? E_NOT_SUFFICIENT_BUFFER : S_OK;

        memset(indices, 0xcc, sizeof(indices));
        hr = IDWriteFontSet1_GetFilteredFontIndices_(set, ranges, range_count, any,
                capacity ? indices : NULL, capacity, &count);
        ok(hr == expected_hr && count == expected_count,
           "Capacity %u returned %#lx and %u, expected %#lx and %u.\n",
           capacity, hr, count, expected_hr, expected_count);
        for (j = 0; j < capacity; ++j)
        {
            UINT32 index = j < expected_count ? expected[j] : 0;
            ok(indices[j] == index, "Capacity %u entry %u was %u, expected %u.\n", capacity, j, indices[j], index);
        }
    }
}

static void test_font_set_axis_selection(IDWriteFontSet1 *set)
{
    static const DWRITE_FONT_AXIS_RANGE ranges[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 399, 400},
        {DWRITE_FONT_AXIS_TAG_ITALIC, 1, 1},
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 1000, 1000},
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 701, 700},
        {DWRITE_MAKE_OPENTYPE_TAG('X','X','X','X'), 0, 1},
    };
    static const UINT32 all[] = {0, 1, 2, 3}, weight[] = {0, 2, 3}, italic[] = {2};

    check_font_set_axis_selection(set, NULL, 0, FALSE, all, ARRAYSIZE(all));
    check_font_set_axis_selection(set, NULL, 0, TRUE, NULL, 0);
    check_font_set_axis_selection(set, ranges, 1, FALSE, weight, ARRAYSIZE(weight));
    check_font_set_axis_selection(set, ranges, 2, FALSE, italic, ARRAYSIZE(italic));
    check_font_set_axis_selection(set, ranges, 2, TRUE, weight, ARRAYSIZE(weight));
    check_font_set_axis_selection(set, ranges + 2, 1, FALSE, NULL, 0);
    check_font_set_axis_selection(set, ranges + 3, 1, TRUE, NULL, 0);
    check_font_set_axis_selection(set, ranges + 4, 1, TRUE, NULL, 0);
}

static void test_variable_font_faces(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_AXIS_VALUE request[][3] =
    {
        {{DWRITE_FONT_AXIS_TAG_WEIGHT, 650}},
        {{DWRITE_FONT_AXIS_TAG_WEIGHT, 720}},
        {{DWRITE_FONT_AXIS_TAG_WEIGHT, 1250}, {DWRITE_FONT_AXIS_TAG_WIDTH, 50}},
        {{DWRITE_MAKE_OPENTYPE_TAG('D', 'C', 'B', 'A'), 2}, {DWRITE_FONT_AXIS_TAG_WEIGHT, 250},
                {DWRITE_FONT_AXIS_TAG_WEIGHT, 700}},
    };
    static const struct
    {
        UINT32 count;
        FLOAT weight_axis;
        DWRITE_FONT_WEIGHT weight;
        FLOAT width_axis;
        DWRITE_FONT_STRETCH stretch;
        UINT32 advance;
    } expected[] =
    {
        {1, 650, 650, 100, DWRITE_FONT_STRETCH_NORMAL, 1500},
        {1, 720, 720, 100, DWRITE_FONT_STRETCH_NORMAL, 1511},
        {2, 1000, 999, 50, DWRITE_FONT_STRETCH_ULTRA_CONDENSED, 1455},
        {3, 250, 250, 100, DWRITE_FONT_STRETCH_NORMAL, 1433},
    };
    static const UINT32 letter = 'H';
    IDWriteFontFace5 *previous = NULL, *face;
    IDWriteFontResource *resource;
    IDWriteFontFile *file;
    WCHAR path[MAX_PATH];
    unsigned int i;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"VAR.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating variable font file returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontResource(factory, file, 0, &resource);
    ok(hr == S_OK, "Creating variable font resource returned %#lx.\n", hr);
    IDWriteFontFile_Release(file);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(request); ++i)
    {
        UINT32 j, count;
        BOOL weight = FALSE, width = FALSE;
        DWRITE_FONT_AXIS_VALUE values[14];
        DWRITE_GLYPH_METRICS metrics;
        UINT16 glyph;

        hr = IDWriteFontResource_CreateFontFace(resource, DWRITE_FONT_SIMULATIONS_NONE,
                request[i], expected[i].count, &face);
        ok(hr == S_OK, "Creating selected face %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        if (previous)
        {
            ok(!IDWriteFontFace5_Equals(face, (IDWriteFontFace *)previous),
               "Selected faces %u and %u compare equal.\n", i - 1, i);
            IDWriteFontFace5_Release(previous);
        }
        previous = face;

        count = IDWriteFontFace5_GetFontAxisValueCount(face);
        ok(count == ARRAYSIZE(values), "Face %u has %u axes.\n", i, count);
        hr = IDWriteFontFace5_GetFontAxisValues(face, values, ARRAYSIZE(values));
        ok(hr == S_OK, "Reading axes for face %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            for (j = 0; j < min(count, ARRAYSIZE(values)); ++j)
            {
                if (values[j].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT)
                    weight = values[j].value == expected[i].weight_axis;
                if (values[j].axisTag == DWRITE_FONT_AXIS_TAG_WIDTH)
                    width = values[j].value == expected[i].width_axis;
            }
            ok(weight && width, "Face %u has unexpected selected coordinates.\n", i);
        }
        ok(IDWriteFontFace5_GetWeight(face) == expected[i].weight &&
                IDWriteFontFace5_GetStretch(face) == expected[i].stretch,
           "Face %u has weight %u and stretch %u.\n", i,
           IDWriteFontFace5_GetWeight(face), IDWriteFontFace5_GetStretch(face));
        hr = IDWriteFontFace5_GetGlyphIndices(face, &letter, 1, &glyph);
        ok(hr == S_OK && glyph, "Getting H glyph for face %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr) && glyph)
        {
            hr = IDWriteFontFace5_GetDesignGlyphMetrics(face, &glyph, 1, &metrics, FALSE);
            ok(hr == S_OK, "Getting design metrics for face %u returned %#lx.\n", i, hr);
            if (SUCCEEDED(hr))
                ok(metrics.advanceWidth == expected[i].advance, "Face %u has advance %u, expected %u.\n",
                   i, metrics.advanceWidth, expected[i].advance);
        }
    }

    if (previous)
        IDWriteFontFace5_Release(previous);
    IDWriteFontResource_Release(resource);
}

static void check_named_instance_names(IDWriteFontSet1 *set, UINT32 index, const WCHAR *full,
        const WCHAR *postscript, const WCHAR *family, const WCHAR *wss, const WCHAR *typographic)
{
    const struct
    {
        DWRITE_FONT_PROPERTY_ID property;
        const WCHAR *name;
    }
    expected[] =
    {
        {DWRITE_FONT_PROPERTY_ID_FULL_NAME, full},
        {DWRITE_FONT_PROPERTY_ID_POSTSCRIPT_NAME, postscript},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, family},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FACE_NAME, wss},
        {DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME, typographic},
    };
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(expected); ++i)
    {
        IDWriteLocalizedStrings *names = NULL;
        BOOL exists;
        HRESULT hr;

        hr = IDWriteFontSet1_GetPropertyValues(set, index, expected[i].property, &exists, &names);
        ok(hr == S_OK && exists, "Entry %u property %u returned %#lx.\n", index, expected[i].property, hr);
        if (SUCCEEDED(hr) && exists)
            check_stat_name(names, expected[i].name);
        if (names)
            IDWriteLocalizedStrings_Release(names);
    }
}

static void check_named_family_reference(IDWriteFactory7 *factory, IDWriteFontSet1 *set)
{
    IDWriteFontFaceReference1 *extended;
    IDWriteFontFaceReference *reference;
    IDWriteFontCollection2 *collection;
    IDWriteFontFamily2 *family;
    IDWriteFontFace3 *face;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontCollectionFromFontSet(factory, (IDWriteFontSet *)set,
            DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &collection);
    ok(hr == S_OK, "Creating the named-instance collection returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWriteFontCollection2_GetFontFamily(collection, 0, &family);
    IDWriteFontCollection2_Release(collection);
    ok(hr == S_OK, "Getting the named-instance family returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWriteFontFamily2_GetFontFaceReference(family, 0, &reference);
    IDWriteFontFamily2_Release(family);
    ok(hr == S_OK, "Getting the family face reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWriteFontFaceReference_QueryInterface(reference, &IID_IDWriteFontFaceReference1, (void **)&extended);
    ok(hr == S_OK, "Querying the extended family reference returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IDWriteFontFaceReference1_GetFontAxisValueCount(extended) == 4,
           "Family face reference has %u axes.\n", IDWriteFontFaceReference1_GetFontAxisValueCount(extended));
        IDWriteFontFaceReference1_Release(extended);
    }

    hr = IDWriteFontFaceReference_CreateFontFace(reference, &face);
    IDWriteFontFaceReference_Release(reference);
    ok(hr == S_OK, "Creating the family face returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IDWriteFontFace3_GetWeight(face) == DWRITE_FONT_WEIGHT_EXTRA_LIGHT,
           "Family face has weight %u.\n", IDWriteFontFace3_GetWeight(face));
        IDWriteFontFace3_Release(face);
    }
}

static void check_named_family_order(IDWriteFactory7 *factory, IDWriteFontSet1 *set)
{
    static const DWRITE_FONT_FAMILY_MODEL models[] =
    {
        DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE,
    };
    unsigned int i, j;

    for (i = 0; i < ARRAYSIZE(models); ++i)
    {
        IDWriteFontCollection2 *collection;
        IDWriteFontFamily2 *family;
        HRESULT hr;
        UINT32 count;

        hr = IDWriteFactory7_CreateFontCollectionFromFontSet(factory, (IDWriteFontSet *)set, models[i], &collection);
        ok(hr == S_OK, "Creating collection model %u returned %#lx.\n", models[i], hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFontCollection2_GetFontFamily(collection, 0, &family);
        IDWriteFontCollection2_Release(collection);
        ok(hr == S_OK, "Getting family in model %u returned %#lx.\n", models[i], hr);
        if (FAILED(hr))
            continue;
        count = IDWriteFontFamily2_GetFontCount(family);
        ok(count == (i ? 40 : 20), "Model %u has %u entries.\n", models[i], count);
        for (j = 0; j < count; ++j)
        {
            IDWriteFontFaceReference1 *extended;
            IDWriteFontFaceReference *ref;
            DWRITE_FONT_AXIS_VALUE axes[14] = {0};
            float weight = -1.0f, slant = 100.0f;
            unsigned int axis;

            hr = IDWriteFontFamily2_GetFontFaceReference(family, j, &ref);
            ok(hr == S_OK, "Getting family position %u returned %#lx.\n", j, hr);
            if (FAILED(hr))
                continue;
            ok(IDWriteFontFaceReference_GetSimulations(ref) ==
                    (j >= 20 ? DWRITE_FONT_SIMULATIONS_OBLIQUE : DWRITE_FONT_SIMULATIONS_NONE),
                    "Model %u, position %u has simulations %#x.\n", models[i], j,
                    IDWriteFontFaceReference_GetSimulations(ref));
            hr = IDWriteFontFaceReference_QueryInterface(ref, &IID_IDWriteFontFaceReference1, (void **)&extended);
            IDWriteFontFaceReference_Release(ref);
            ok(hr == S_OK, "Querying family position %u returned %#lx.\n", j, hr);
            if (FAILED(hr))
                continue;
            hr = IDWriteFontFaceReference1_GetFontAxisValues(extended, axes, ARRAYSIZE(axes));
            IDWriteFontFaceReference1_Release(extended);
            ok(hr == S_OK, "Reading family position %u returned %#lx.\n", j, hr);
            if (FAILED(hr))
                continue;
            for (axis = 0; axis < ARRAYSIZE(axes); ++axis)
            {
                if (axes[axis].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT)
                    weight = axes[axis].value;
                else if (axes[axis].axisTag == DWRITE_FONT_AXIS_TAG_SLANT)
                    slant = axes[axis].value;
            }
            ok(weight == 100 + ((j % 20) / 2) * 100 && slant == (j % 2 ? -10.0f : 0.0f),
                    "Model %u, position %u has weight %f and slant %f.\n", models[i], j, weight, slant);
        }
        IDWriteFontFamily2_Release(family);
    }
}

static void check_find_reference(IDWriteFontSet1 *set, IDWriteFontFaceReference *reference, UINT32 expected)
{
    UINT32 index = 0xdeadbeef;
    BOOL exists = 2;
    HRESULT hr;

    hr = IDWriteFontSet1_FindFontFaceReference(set, reference, &index, &exists);
    ok(hr == S_OK && index == expected && exists == (expected != ~0u),
       "FindFontFaceReference returned %#lx, index %u, exists %d, expected index %u.\n", hr, index, exists, expected);
}

static void check_find_face(IDWriteFontSet1 *set, IDWriteFontFace *face, UINT32 expected)
{
    UINT32 index = 0xdeadbeef;
    BOOL exists = 2;
    HRESULT hr;

    hr = IDWriteFontSet1_FindFontFace(set, face, &index, &exists);
    ok(hr == S_OK && index == expected && exists == (expected != ~0u),
       "FindFontFace returned %#lx, index %u, exists %d, expected index %u.\n", hr, index, exists, expected);
}

static IDWriteFontFace5 *check_face_lookup_from_reference(IDWriteFontSet1 *set, IDWriteFontFaceReference1 *input,
        UINT32 index)
{
    IDWriteFontFaceReference *reference;
    IDWriteFontFace5 *face;
    HRESULT hr;

    hr = IDWriteFontFaceReference1_CreateFontFace(input, &face);
    ok(hr == S_OK, "Creating a face from the recreated reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return NULL;
    check_find_face(set, (IDWriteFontFace *)face, index);
    hr = IDWriteFontFace5_GetFontFaceReference(face, &reference);
    ok(hr == S_OK, "Getting the recreated face reference returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        check_find_reference(set, reference, index);
        IDWriteFontFaceReference_Release(reference);
    }
    return face;
}

static void check_recreated_font_set_reference(IDWriteFactory7 *factory, IDWriteFontSet1 *set, UINT32 index,
        BOOL check_order)
{
    DWRITE_FONT_AXIS_VALUE values[16];
    IDWriteFontFaceReference1 *original, *recreated;
    IDWriteFontFace5 *face = NULL, *reversed;
    IDWriteFontFile *file;
    UINT32 count, face_index, i;
    HRESULT hr;

    hr = IDWriteFontSet1_GetFontFaceReference(set, index, &original);
    ok(hr == S_OK, "Getting reference for entry %u returned %#lx.\n", index, hr);
    if (FAILED(hr))
        return;

    count = IDWriteFontFaceReference1_GetFontAxisValueCount(original);
    ok(count && count <= ARRAYSIZE(values), "Unexpected reference axis count %u.\n", count);
    if (!count || count > ARRAYSIZE(values))
        goto done;
    hr = IDWriteFontFaceReference1_GetFontAxisValues(original, values, count);
    ok(hr == S_OK, "Reading reference axes returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontFaceReference1_GetFontFile(original, &file);
    ok(hr == S_OK, "Getting the reference file returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    face_index = IDWriteFontFaceReference1_GetFontFaceIndex(original);
    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, face_index, DWRITE_FONT_SIMULATIONS_NONE,
            values, count, &recreated);
    ok(hr == S_OK, "Recreating the font set reference returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        check_find_reference(set, (IDWriteFontFaceReference *)recreated, index);
        face = check_face_lookup_from_reference(set, recreated, index);
        IDWriteFontFaceReference1_Release(recreated);
    }
    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, face_index, DWRITE_FONT_SIMULATIONS_OBLIQUE,
            values, count, &recreated);
    ok(hr == S_OK, "Creating the simulated reference returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        check_find_reference(set, (IDWriteFontFaceReference *)recreated, ~0u);
        IDWriteFontFaceReference1_Release(recreated);
    }
    if (check_order && face)
    {
        for (i = 0; i < count / 2; ++i)
        {
            DWRITE_FONT_AXIS_VALUE value = values[i];

            values[i] = values[count - i - 1];
            values[count - i - 1] = value;
        }
        hr = IDWriteFactory7_CreateFontFaceReference(factory, file, face_index, DWRITE_FONT_SIMULATIONS_NONE,
                values, count, &recreated);
        ok(hr == S_OK, "Creating the reordered reference returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            reversed = check_face_lookup_from_reference(set, recreated, ~0u);
            if (reversed)
            {
                ok(reversed != face && IDWriteFontFace5_Equals(face, (IDWriteFontFace *)reversed),
                   "Replacing the axis order changed face equality or reused the same instance.\n");
                IDWriteFontFace5_Release(reversed);
            }
            IDWriteFontFaceReference1_Release(recreated);
        }
    }
    if (face)
        IDWriteFontFace5_Release(face);
    IDWriteFontFile_Release(file);

done:
    IDWriteFontFaceReference1_Release(original);
}

static void test_font_set_explicit_lookup(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_AXIS_VALUE values[][2] =
    {
        {{DWRITE_FONT_AXIS_TAG_WEIGHT, 615}},
        {{DWRITE_FONT_AXIS_TAG_WEIGHT, 615}, {DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, 14}},
        {{DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, 14}, {DWRITE_FONT_AXIS_TAG_WEIGHT, 615}},
        {{DWRITE_FONT_AXIS_TAG_WEIGHT, 615}},
        {{DWRITE_FONT_AXIS_TAG_WEIGHT, 700}, {DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, 14}},
    };
    static const UINT32 axis_counts[] = {1, 2, 2, 1, 2};
    static const UINT32 order[] = {3, 2, 1, 0, 4};
    static const UINT32 expected[] = {0, 1, 2, 0, 4};
    static const UINT32 expected_filtered[] = {0, 2, 1, 0, 4};
    static const WCHAR *const names[] = {L"One", L"Two", L"Three", L"Four", L"Five"};
    IDWriteFontSetBuilder2 *builder = NULL;
    IDWriteFontSet1 *set = NULL, *filtered = NULL;
    IDWriteFontSet *base = NULL;
    IDWriteFontFile *file;
    WCHAR path[MAX_PATH];
    UINT32 i, j;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"VAR.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating the explicit lookup font file returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating the explicit lookup builder returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    for (i = 0; i < ARRAYSIZE(values); ++i)
    {
        DWRITE_FONT_PROPERTY property = {DWRITE_FONT_PROPERTY_ID_FULL_NAME, names[i], L"en-us"};
        DWRITE_FONT_AXIS_RANGE ranges[2];

        for (j = 0; j < axis_counts[i]; ++j)
        {
            ranges[j].axisTag = values[i][j].axisTag;
            ranges[j].minValue = ranges[j].maxValue = values[i][j].value;
        }
        hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, DWRITE_FONT_SIMULATIONS_NONE,
                values[i], axis_counts[i], ranges, axis_counts[i], &property, 1);
        ok(hr == S_OK, "Adding explicit lookup entry %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
    }
    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
    ok(hr == S_OK, "Creating the explicit lookup set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
    ok(hr == S_OK, "Querying the explicit lookup set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontSet1_GetFilteredFonts__(set, order, ARRAYSIZE(order), &filtered);
    ok(hr == S_OK, "Reordering the explicit lookup set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    for (i = 0; i < ARRAYSIZE(values); ++i)
    {
        IDWriteFontFaceReference1 *reference;
        IDWriteFontFace5 *face;

        hr = IDWriteFontSet1_GetFontFaceReference(set, i, &reference);
        ok(hr == S_OK, "Getting explicit lookup entry %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        check_find_reference(set, (IDWriteFontFaceReference *)reference, expected[i]);
        check_find_reference(filtered, (IDWriteFontFaceReference *)reference, expected_filtered[i]);
        face = check_face_lookup_from_reference(set, reference, expected[i]);
        if (face)
        {
            check_find_face(filtered, (IDWriteFontFace *)face, expected_filtered[i]);
            IDWriteFontFace5_Release(face);
        }
        IDWriteFontFaceReference1_Release(reference);
    }

done:
    if (filtered)
        IDWriteFontSet1_Release(filtered);
    if (set)
        IDWriteFontSet1_Release(set);
    if (base)
        IDWriteFontSet_Release(base);
    if (builder)
        IDWriteFontSetBuilder2_Release(builder);
    IDWriteFontFile_Release(file);
}

static void test_font_set_named_instances(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const struct
    {
        const WCHAR *filename;
        UINT32 count, axes;
    }
    fixtures[] =
    {
        {L"VAR.TTF", 20, 14},
        {L"SINGLE.TTF", 6, 4},
    };
    IDWriteFontFaceReference1 *reference;
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet1 *set;
    IDWriteFontSet *base;
    IDWriteFontFile *file;
    WCHAR path[MAX_PATH];
    unsigned int i, api, index;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(fixtures); ++i)
    {
        if (!make_font_path(path, ARRAYSIZE(path), directory, fixtures[i].filename))
            continue;
        hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
        ok(hr == S_OK, "CreateFontFileReference returned %#lx.\n", hr);
        if (FAILED(hr))
            continue;

        for (api = 0; api < 2; ++api)
        {
            hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
            ok(hr == S_OK, "CreateFontSetBuilder returned %#lx.\n", hr);
            if (FAILED(hr))
                continue;
            if (api)
                hr = IDWriteFontSetBuilder2_AddFontFile(builder, path);
            else
                hr = IDWriteFontSetBuilder1_AddFontFile((IDWriteFontSetBuilder1 *)builder, file);
            ok(hr == S_OK, "Adding %ls by API %u returned %#lx.\n", fixtures[i].filename, api, hr);
            hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
            IDWriteFontSetBuilder2_Release(builder);
            ok(hr == S_OK, "CreateFontSet returned %#lx.\n", hr);
            if (FAILED(hr))
                continue;
            hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
            IDWriteFontSet_Release(base);
            ok(hr == S_OK, "QueryInterface returned %#lx.\n", hr);
            if (FAILED(hr))
                continue;

            ok(IDWriteFontSet1_GetFontCount(set) == fixtures[i].count,
               "%ls by API %u has %u entries.\n", fixtures[i].filename, api, IDWriteFontSet1_GetFontCount(set));
            if (IDWriteFontSet1_GetFontCount(set) == fixtures[i].count)
            {
                if (i)
                {
                    check_named_instance_names(set, 0, L"Oswald ExtraLight", L"Oswald-ExtraLight",
                            L"Oswald", L"ExtraLight", L"ExtraLight");
                    check_named_instance_names(set, 2, L"Oswald", L"Oswald", L"Oswald", L"Regular", L"Regular");
                    if (!api)
                        check_named_family_reference(factory, set);
                }
                else
                {
                    check_named_instance_names(set, 3, L"Roboto Flex", L"RobotoFlex", L"Roboto Flex",
                            L"Regular", L"Regular");
                    check_named_instance_names(set, 9, L"Roboto Flex Black", L"RobotoFlex-Black", L"Roboto Flex",
                            L"Black", L"Black");
                    check_named_instance_names(set, 19, L"Roboto Flex Black", L"RobotoFlex-Black", L"Roboto Flex",
                            L"Black", L"Black");
                    if (!api)
                    {
                        check_named_family_order(factory, set);
                        check_recreated_font_set_reference(factory, set, 0, TRUE);
                    }
                }
            }
            for (index = 0; index < min(IDWriteFontSet1_GetFontCount(set), fixtures[i].count); ++index)
            {
                DWRITE_FONT_AXIS_VALUE values[14] = {0};
                float weight = -1.0f, slant = 0.0f;
                unsigned int axis;

                hr = IDWriteFontSet1_GetFontFaceReference(set, index, &reference);
                ok(hr == S_OK, "Getting reference %u returned %#lx.\n", index, hr);
                if (FAILED(hr))
                    continue;
                ok(!IDWriteFontFaceReference1_GetFontFaceIndex(reference) &&
                        IDWriteFontFaceReference1_GetFontAxisValueCount(reference) == fixtures[i].axes,
                   "Entry %u has face index %u and %u axes.\n", index,
                   IDWriteFontFaceReference1_GetFontFaceIndex(reference),
                   IDWriteFontFaceReference1_GetFontAxisValueCount(reference));
                hr = IDWriteFontFaceReference1_GetFontAxisValues(reference, values, ARRAYSIZE(values));
                IDWriteFontFaceReference1_Release(reference);
                ok(hr == S_OK, "Getting axes for reference %u returned %#lx.\n", index, hr);
                if (FAILED(hr))
                    continue;
                for (axis = 0; axis < fixtures[i].axes; ++axis)
                {
                    if (values[axis].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT)
                        weight = values[axis].value;
                    else if (values[axis].axisTag == DWRITE_FONT_AXIS_TAG_SLANT)
                        slant = values[axis].value;
                }
                ok(weight == (i ? 200 + index * 100 : 100 + index % 10 * 100) &&
                        slant == (!i && index >= 10 ? -10.0f : 0.0f),
                   "Entry %u has weight %f and slant %f.\n", index, weight, slant);
            }
            IDWriteFontSet1_Release(set);
        }
        IDWriteFontFile_Release(file);
    }
}

static void test_font_set_hybrid_matching(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_AXIS_VALUE explicit_axes[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 532.0f},
        {DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, 45.0f},
    };
    static const DWRITE_FONT_AXIS_VALUE derived_axes[] =
    {
        {DWRITE_FONT_AXIS_TAG_WIDTH, 87.5f},
        {DWRITE_FONT_AXIS_TAG_ITALIC, 1.0f},
        {DWRITE_FONT_AXIS_TAG_SLANT, -12.0f},
    };
    static const DWRITE_FONT_AXIS_VALUE requested[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 1250.0f},
        {DWRITE_FONT_AXIS_TAG_SLANT, -20.0f},
    };
    DWRITE_FONT_AXIS_VALUE values[5];
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet4 *set, *matches;
    IDWriteFontSet *base;
    IUnknown *identity;
    WCHAR path[MAX_PATH];
    unsigned int count, i;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"STATIC.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating a hybrid matching fixture returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSetBuilder2_AddFontFile(builder, path);
    ok(hr == S_OK, "Adding the hybrid fixture font returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
        ok(hr == S_OK, "Creating the hybrid fixture set returned %#lx.\n", hr);
    }
    IDWriteFontSetBuilder2_Release(builder);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet4, (void **)&set);
    IDWriteFontSet_Release(base);
    ok(hr == S_OK, "Querying the hybrid font set returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWriteFontSet4_QueryInterface(set, &IID_IUnknown, (void **)&identity);
    ok(hr == S_OK, "Querying the font set identity returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(identity == (IUnknown *)set, "The font set identity was %p, expected %p.\n", identity, set);
        IUnknown_Release(identity);
    }

    count = IDWriteFontSet4_ConvertWeightStretchStyleToFontAxisValues(set, explicit_axes, ARRAYSIZE(explicit_axes),
            DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STRETCH_SEMI_CONDENSED, DWRITE_FONT_STYLE_ITALIC, 16.0f, values);
    ok(count == ARRAYSIZE(derived_axes), "The explicit-axis conversion returned %u axes.\n", count);
    for (i = 0; i < min(count, ARRAYSIZE(derived_axes)); ++i)
        ok(values[i].axisTag == derived_axes[i].axisTag && values[i].value == derived_axes[i].value,
                "Derived axis %u is %#x at %f.\n", i, values[i].axisTag, values[i].value);
    count = IDWriteFontSet4_ConvertWeightStretchStyleToFontAxisValues(set, NULL, 0, DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STRETCH_UNDEFINED, DWRITE_FONT_STYLE_OBLIQUE, 16.0f, values);
    ok(count == 5 && values[0].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && values[0].value == 400.0f &&
            values[1].axisTag == DWRITE_FONT_AXIS_TAG_WIDTH && values[1].value == 100.0f &&
            values[2].axisTag == DWRITE_FONT_AXIS_TAG_ITALIC && values[2].value == 0.0f &&
            values[3].axisTag == DWRITE_FONT_AXIS_TAG_SLANT && values[3].value == -20.0f &&
            values[4].axisTag == DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE && values[4].value == 12.0f,
            "The default conversion returned %u axes.\n", count);

    for (i = 0; i <= (DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE); ++i)
    {
        IDWriteFontFaceReference1 *ref;

        hr = IDWriteFontSet4_GetMatchingFonts(set, L"Cascadia Code", requested, ARRAYSIZE(requested),
                i, &matches);
        ok(hr == S_OK, "Matching the family name with simulations %#x returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        ok(IDWriteFontSet4_GetFontCount(matches) == 1, "Matching the family name returned %u fonts.\n",
                IDWriteFontSet4_GetFontCount(matches));
        if (IDWriteFontSet4_GetFontCount(matches))
        {
            hr = IDWriteFontSet1_GetFontFaceReference((IDWriteFontSet1 *)matches, 0, &ref);
            ok(hr == S_OK, "Getting the hybrid reference returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                ok(IDWriteFontFaceReference1_GetSimulations(ref) == i,
                        "Requested simulations %#x returned %#x.\n", i, IDWriteFontFaceReference1_GetSimulations(ref));
                hr = IDWriteFontFaceReference1_GetFontAxisValues(ref, values, ARRAYSIZE(values));
                ok(hr == S_OK && values[0].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && values[0].value == 400.0f,
                        "Getting the original coordinate returned %#lx and %f.\n", hr,
                        SUCCEEDED(hr) ? values[0].value : 0.0f);
                IDWriteFontFaceReference1_Release(ref);
            }
        }
        IDWriteFontSet4_Release(matches);
    }
    hr = IDWriteFontSet4_GetMatchingFonts(set, L"Cascadia Code Regular", requested, ARRAYSIZE(requested),
            DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, &matches);
    ok(hr == S_OK, "Matching the full name returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        IDWriteFontFaceReference1 *ref;

        ok(IDWriteFontSet4_GetFontCount(matches) == 1, "Matching the full name returned %u fonts.\n",
                IDWriteFontSet4_GetFontCount(matches));
        hr = IDWriteFontSet1_GetFontFaceReference((IDWriteFontSet1 *)matches, 0, &ref);
        ok(hr == S_OK, "Getting the full-name reference returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(IDWriteFontFaceReference1_GetSimulations(ref) == DWRITE_FONT_SIMULATIONS_NONE,
                    "The full-name match returned simulations %#x.\n", IDWriteFontFaceReference1_GetSimulations(ref));
            IDWriteFontFaceReference1_Release(ref);
        }
        IDWriteFontSet4_Release(matches);
    }
    IDWriteFontSet4_Release(set);
}

static void test_font_set_hybrid_name_precedence(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const WCHAR *const files[] = {L"STATIC.TTF", L"BOLD.TTF"};
    static const DWRITE_FONT_PROPERTY_ID ids[] = {DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME,
            DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME};
    static const DWRITE_FONT_AXIS_VALUE requested = {DWRITE_FONT_AXIS_TAG_WEIGHT, 700.0f};
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet4 *set, *matches;
    IDWriteFontSet *base;
    WCHAR path[MAX_PATH];
    unsigned int i;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating a name precedence fixture returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    for (i = 0; i < ARRAYSIZE(files); ++i)
    {
        const DWRITE_FONT_PROPERTY properties[] =
        {
            {ids[i], L"Selection fixture", L"en-us"},
            {ids[1 - i], L"Other family", L"en-us"},
        };
        const DWRITE_FONT_AXIS_VALUE value = {DWRITE_FONT_AXIS_TAG_WEIGHT, i ? 700.0f : 400.0f};
        IDWriteFontFile *file;

        if (!make_font_path(path, ARRAYSIZE(path), directory, files[i]))
            break;
        hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
        ok(hr == S_OK, "Creating fixture file %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            break;
        hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, DWRITE_FONT_SIMULATIONS_NONE, &value, 1, NULL, 0,
                properties, ARRAYSIZE(properties));
        IDWriteFontFile_Release(file);
        ok(hr == S_OK, "Adding fixture font %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            break;
    }
    if (i == ARRAYSIZE(files))
    {
        hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
        ok(hr == S_OK, "Creating the precedence set returned %#lx.\n", hr);
    }
    IDWriteFontSetBuilder2_Release(builder);
    if (i != ARRAYSIZE(files) || FAILED(hr))
        return;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet4, (void **)&set);
    IDWriteFontSet_Release(base);
    ok(hr == S_OK, "Querying the precedence set returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSet4_GetMatchingFonts(set, L"Selection fixture", &requested, 1, DWRITE_FONT_SIMULATIONS_NONE, &matches);
    ok(hr == S_OK, "Matching the shared name returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        IDWriteFontFaceReference1 *ref;
        DWRITE_FONT_AXIS_VALUE axis;

        ok(IDWriteFontSet4_GetFontCount(matches) == 1, "The shared name returned %u entries.\n",
                IDWriteFontSet4_GetFontCount(matches));
        hr = IDWriteFontSet1_GetFontFaceReference((IDWriteFontSet1 *)matches, 0, &ref);
        ok(hr == S_OK, "Reading the preferred name returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IDWriteFontFaceReference1_GetFontAxisValues(ref, &axis, 1);
            ok(hr == S_OK && axis.axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && axis.value == 400.0f,
                    "The typographic match returned %#lx and %f.\n", hr, SUCCEEDED(hr) ? axis.value : 0.0f);
            IDWriteFontFaceReference1_Release(ref);
        }
        IDWriteFontSet4_Release(matches);
    }
    IDWriteFontSet4_Release(set);
}

static void test_font_set_hybrid_variable(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const struct
    {
        const WCHAR *lookup, *name;
        float weight, selected, width, size;
    } tests[] =
    {
        {L"Roboto Flex", L"Roboto Flex ExtraLight", 150.0f, 150.0f, 60.0f, 52.0f},
        {L"Roboto Flex", L"Roboto Flex Medium", 550.0f, 550.0f, 60.0f, 52.0f},
        {L"Roboto Flex Black", L"Roboto Flex Black", 100.0f, 100.0f, 100.0f, 14.0f},
        {L"Roboto Flex Bold", L"Roboto Flex Bold", 100.0f, 700.0f, 100.0f, 14.0f},
    };
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet4 *set;
    IDWriteFontSet *base;
    WCHAR path[MAX_PATH];
    unsigned int i;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"VAR.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating the variable matching builder returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSetBuilder2_AddFontFile(builder, path);
    ok(hr == S_OK, "Adding the variable matching file returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
        ok(hr == S_OK, "Creating the variable matching set returned %#lx.\n", hr);
    }
    IDWriteFontSetBuilder2_Release(builder);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet4, (void **)&set);
    IDWriteFontSet_Release(base);
    ok(hr == S_OK, "Querying the variable matching set returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(tests); ++i)
    {
        const DWRITE_FONT_AXIS_VALUE request[] = {{DWRITE_FONT_AXIS_TAG_WEIGHT, tests[i].weight},
                {DWRITE_FONT_AXIS_TAG_WIDTH, 60.0f}, {DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, 52.0f}};
        DWRITE_FONT_AXIS_VALUE values[14];
        IDWriteFontFaceReference1 *reference;
        IDWriteLocalizedStrings *names;
        IDWriteFontSet4 *matches;
        unsigned int j, count;
        float weight = 0.0f, width = 0.0f, size = 0.0f;
        BOOL exists;

        hr = IDWriteFontSet4_GetMatchingFonts(set, tests[i].lookup, request, ARRAYSIZE(request),
                DWRITE_FONT_SIMULATIONS_NONE, &matches);
        ok(hr == S_OK, "Matching %ls at weight %f returned %#lx.\n", tests[i].lookup, tests[i].weight, hr);
        if (FAILED(hr))
            continue;
        ok(IDWriteFontSet4_GetFontCount(matches) == 1, "Matching %ls returned %u entries.\n",
                tests[i].lookup, IDWriteFontSet4_GetFontCount(matches));
        hr = IDWriteFontSet1_GetFontFaceReference((IDWriteFontSet1 *)matches, 0, &reference);
        ok(hr == S_OK, "Reading the variable reference returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            count = IDWriteFontFaceReference1_GetFontAxisValueCount(reference);
            hr = IDWriteFontFaceReference1_GetFontAxisValues(reference, values, ARRAYSIZE(values));
            ok(hr == S_OK && count <= ARRAYSIZE(values), "Reading %u variable coordinates returned %#lx.\n", count, hr);
            if (SUCCEEDED(hr))
            {
                for (j = 0; j < min(count, ARRAYSIZE(values)); ++j)
                {
                    if (values[j].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT) weight = values[j].value;
                    if (values[j].axisTag == DWRITE_FONT_AXIS_TAG_WIDTH) width = values[j].value;
                    if (values[j].axisTag == DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE) size = values[j].value;
                }
                ok(weight == tests[i].selected && width == tests[i].width && size == tests[i].size,
                        "Match %u returned weight %f, width %f and size %f.\n", i, weight, width, size);
            }
            IDWriteFontFaceReference1_Release(reference);
        }
        hr = IDWriteFontSet4_GetPropertyValues(matches, 0, DWRITE_FONT_PROPERTY_ID_FULL_NAME, &exists, &names);
        ok(hr == S_OK && exists, "Reading the selected full name returned %#lx.\n", hr);
        if (SUCCEEDED(hr) && exists)
        {
            check_stat_name(names, tests[i].name);
            IDWriteLocalizedStrings_Release(names);
        }
        IDWriteFontSet4_Release(matches);
    }
    IDWriteFontSet4_Release(set);
}

static void check_font_resource_weights(IDWriteFontSet1 *set, const float *weights, unsigned int count)
{
    unsigned int i, actual = IDWriteFontSet1_GetFontCount(set);

    ok(actual == count, "The set has %u entries, expected %u.\n", actual, count);
    for (i = 0; i < min(count, actual); ++i)
    {
        DWRITE_FONT_AXIS_VALUE value = {0};
        IDWriteFontFaceReference1 *reference;
        HRESULT hr = IDWriteFontSet1_GetFontFaceReference(set, i, &reference);

        ok(hr == S_OK, "Getting the reference at %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFontFaceReference1_GetFontAxisValues(reference, &value, 1);
        ok(hr == S_OK && value.axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && value.value == weights[i],
                "Entry %u returned %#lx and axis %#x at %f, expected weight %f.\n",
                i, hr, value.axisTag, value.value, weights[i]);
        IDWriteFontFaceReference1_Release(reference);
    }
}

static void test_font_set_first_resources(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const WCHAR *const names[] = {L"STATIC.TTF", L"BOLD.TTF"};
    static const unsigned int file_indices[] = {0, 0, 1, 1, 0};
    static const float all_weights[] = {430.0f, 400.0f, 720.0f, 700.0f, 420.0f};
    static const float first_weights[] = {430.0f, 720.0f};
    IDWriteFontFile *files[ARRAYSIZE(names)] = {0};
    IDWriteFontSet1 *set, *copy, *second;
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet *base;
    WCHAR path[MAX_PATH];
    unsigned int i;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating the first-resource builder returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(names); ++i)
    {
        if (!make_font_path(path, ARRAYSIZE(path), directory, names[i]))
            goto done;
        hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &files[i]);
        ok(hr == S_OK, "Creating resource file %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
    }
    for (i = 0; i < ARRAYSIZE(file_indices); ++i)
    {
        const DWRITE_FONT_AXIS_VALUE axis = {DWRITE_FONT_AXIS_TAG_WEIGHT, all_weights[i]};

        hr = IDWriteFontSetBuilder2_AddFont(builder, files[file_indices[i]], 0, DWRITE_FONT_SIMULATIONS_NONE,
                &axis, 1, NULL, 0, NULL, 0);
        ok(hr == S_OK, "Adding resource entry %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
    }
    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
    ok(hr == S_OK, "Creating the first-resource set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
    IDWriteFontSet_Release(base);
    ok(hr == S_OK, "Querying the first-resource set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    check_font_resource_weights(set, all_weights, ARRAYSIZE(all_weights));
    hr = IDWriteFontSet1_GetFirstFontResources(set, &copy);
    ok(hr == S_OK, "Getting the first resources returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(copy != set, "Getting first resources returned the original set.\n");
        check_font_resource_weights(set, first_weights, ARRAYSIZE(first_weights));
        check_font_resource_weights(copy, all_weights, ARRAYSIZE(all_weights));
        hr = IDWriteFontSet1_GetFirstFontResources(copy, &second);
        ok(hr == S_OK, "Getting the first resources of a copy returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(second != copy && second != set, "Getting first resources reused a font set.\n");
            check_font_resource_weights(copy, first_weights, ARRAYSIZE(first_weights));
            check_font_resource_weights(second, all_weights, ARRAYSIZE(all_weights));
            IDWriteFontSet1_Release(second);
        }
        IDWriteFontSet1_Release(copy);
        check_font_resource_weights(set, first_weights, ARRAYSIZE(first_weights));
    }
    IDWriteFontSet1_Release(set);

done:
    for (i = 0; i < ARRAYSIZE(files); ++i)
        if (files[i])
            IDWriteFontFile_Release(files[i]);
    IDWriteFontSetBuilder2_Release(builder);
}

static void test_font_set_builder_family_names(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_PROPERTY_ID ids[] = {DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME,
            DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME};
    static const WCHAR *const english[] = {L"Family Name", L"WSS Family Name"};
    static const WCHAR *const french[] = {L"Nom de famille", L"Famille WSS"};
    const DWRITE_FONT_AXIS_VALUE axis = {DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f};
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontFile *file;
    WCHAR path[MAX_PATH];
    unsigned int scenario, i;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"STATIC.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating the family metadata file returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    for (scenario = 1; scenario < 4; ++scenario)
    {
        DWRITE_FONT_PROPERTY properties[4];
        unsigned int count = 0;
        IDWriteFontSet *set;

        for (i = 0; i < ARRAYSIZE(ids); ++i)
        {
            if (!(scenario & (1u << i)))
                continue;
            properties[count++] = (DWRITE_FONT_PROPERTY){ids[i], english[i], L"en-us"};
            properties[count++] = (DWRITE_FONT_PROPERTY){ids[i], french[i], L"fr-fr"};
        }
        hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
        ok(hr == S_OK, "Creating the family metadata builder returned %#lx.\n", hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, DWRITE_FONT_SIMULATIONS_NONE, &axis, 1, NULL, 0,
                properties, count);
        ok(hr == S_OK, "Adding the family properties returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &set);
            ok(hr == S_OK, "Creating the family metadata set returned %#lx.\n", hr);
        }
        IDWriteFontSetBuilder2_Release(builder);
        if (FAILED(hr))
            continue;

        for (i = 0; i < ARRAYSIZE(ids); ++i)
        {
            unsigned int expected = scenario & (1u << i) ? i : 1 - i;
            const DWRITE_FONT_PROPERTY query = {ids[i], french[expected], L"en-us"};
            IDWriteLocalizedStrings *names;
            IDWriteFontSet *filtered;
            WCHAR text[32];
            BOOL exists;
            UINT32 matches;

            hr = IDWriteFontSet_GetPropertyValues(set, 0, ids[i], &exists, &names);
            ok(hr == S_OK && exists, "Reading family property %u returned %#lx, exists %d.\n", ids[i], hr, exists);
            if (SUCCEEDED(hr) && exists)
            {
                ok(IDWriteLocalizedStrings_GetCount(names) == 2, "Family property %u has %u values.\n",
                        ids[i], IDWriteLocalizedStrings_GetCount(names));
                hr = IDWriteLocalizedStrings_GetString(names, 0, text, ARRAYSIZE(text));
                ok(hr == S_OK && !wcscmp(text, english[expected]), "The English family value returned %#lx.\n", hr);
                hr = IDWriteLocalizedStrings_GetString(names, 1, text, ARRAYSIZE(text));
                ok(hr == S_OK && !wcscmp(text, french[expected]), "The French family value returned %#lx.\n", hr);
                IDWriteLocalizedStrings_Release(names);
            }
            hr = IDWriteFontSet_GetMatchingFonts(set, &query, 1, &filtered);
            ok(hr == S_OK, "Filtering family property %u returned %#lx.\n", ids[i], hr);
            if (SUCCEEDED(hr))
            {
                ok(IDWriteFontSet_GetFontCount(filtered) == 1, "Filtering family property %u returned %u entries.\n",
                        ids[i], IDWriteFontSet_GetFontCount(filtered));
                IDWriteFontSet_Release(filtered);
            }
            hr = IDWriteFontSet_GetPropertyOccurrenceCount(set, &query, &matches);
            ok(hr == S_OK && matches == 1, "Counting family property %u returned %#lx and %u.\n", ids[i], hr, matches);
        }
        IDWriteFontSet_Release(set);
    }
    IDWriteFontFile_Release(file);
}

static void test_font_set_builder_simulations(IDWriteFactory7 *factory, const WCHAR *directory)
{
    const DWRITE_FONT_SIMULATIONS both = DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE;
    const DWRITE_FONT_AXIS_VALUE value = {DWRITE_FONT_AXIS_TAG_WEIGHT, 470.0f};
    IDWriteFontFaceReference *original;
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet *base;
    IDWriteFontSet1 *set;
    IDWriteFontFile *file;
    WCHAR path[MAX_PATH];
    unsigned int i;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"STATIC.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating the simulation fixture file returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating the simulation fixture builder returned %#lx.\n", hr);
    if (FAILED(hr))
    {
        IDWriteFontFile_Release(file);
        return;
    }

    hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, both + 1, &value, 1, NULL, 0, NULL, 0);
    ok(hr == E_INVALIDARG, "Adding a font with an unknown simulation returned %#lx.\n", hr);
    for (i = 0; i <= both; ++i)
    {
        hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, i, &value, 1, NULL, 0, NULL, 0);
        ok(hr == S_OK, "Adding an explicit font with simulations %#x returned %#lx.\n", i, hr);
    }
    hr = IDWriteFactory7_CreateFontFaceReference_(factory, file, 0, both, &original);
    ok(hr == S_OK, "Creating the simulated reference returned %#lx.\n", hr);
    IDWriteFontFile_Release(file);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSetBuilder2_AddFontFaceReference(builder, original);
        ok(hr == S_OK, "Adding the simulated reference returned %#lx.\n", hr);
        IDWriteFontFaceReference_Release(original);
    }
    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
    ok(hr == S_OK, "Creating the simulation fixture set returned %#lx.\n", hr);
    IDWriteFontSetBuilder2_Release(builder);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
    IDWriteFontSet_Release(base);
    ok(hr == S_OK, "Querying the simulation fixture set returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    ok(IDWriteFontSet1_GetFontCount(set) == 5, "The simulation fixture has %u entries.\n",
            IDWriteFontSet1_GetFontCount(set));
    for (i = 0; i < min(IDWriteFontSet1_GetFontCount(set), 5); ++i)
    {
        DWRITE_FONT_SIMULATIONS expected = i < 4 ? DWRITE_FONT_SIMULATIONS_NONE : both;
        IDWriteFontFaceReference1 *reference;
        IDWriteFontFace5 *face;

        hr = IDWriteFontSet1_GetFontFaceReference(set, i, &reference);
        ok(hr == S_OK, "Getting the simulation fixture reference %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            ok(IDWriteFontFaceReference1_GetSimulations(reference) == expected,
                    "Reference %u used simulation flags %#x.\n", i, IDWriteFontFaceReference1_GetSimulations(reference));
            IDWriteFontFaceReference1_Release(reference);
        }
        hr = IDWriteFontSet1_CreateFontFace(set, i, &face);
        ok(hr == S_OK, "Creating the simulation fixture face %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            ok(IDWriteFontFace5_GetSimulations(face) == expected, "Face %u used simulation flags %#x.\n",
                    i, IDWriteFontFace5_GetSimulations(face));
            IDWriteFontFace5_Release(face);
        }
    }
    IDWriteFontSet1_Release(set);
}

static void test_font_set_axis_matching(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_AXIS_VALUE request[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 555.0f},
        {DWRITE_FONT_AXIS_TAG_WIDTH, 65.0f},
    };
    static const DWRITE_FONT_AXIS_VALUE simulated_request[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 1250.0f},
        {DWRITE_FONT_AXIS_TAG_SLANT, -20.0f},
    };
    DWRITE_FONT_PROPERTY property = {DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME, L"ROBOTO FLEX", L""};
    DWRITE_FONT_AXIS_VALUE axes[14];
    IDWriteFontFaceReference1 *reference;
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet1 *set, *matches;
    IDWriteFontFace5 *face;
    IDWriteFontSet *base;
    WCHAR path[MAX_PATH];
    unsigned int i;
    BOOL width = FALSE, weight = FALSE;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"VAR.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "CreateFontSetBuilder returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSetBuilder2_AddFontFile(builder, path);
    ok(hr == S_OK, "Adding the variable font returned %#lx.\n", hr);
    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
    IDWriteFontSetBuilder2_Release(builder);
    ok(hr == S_OK, "CreateFontSet returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
    IDWriteFontSet_Release(base);
    ok(hr == S_OK, "Querying IDWriteFontSet1 returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWriteFontSet1_GetMatchingFonts(set, &property, request, ARRAYSIZE(request), &matches);
    ok(hr == S_OK, "Getting matching fonts returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IDWriteFontSet1_GetFontCount(matches) == 1, "Expected one match, got %u.\n",
                IDWriteFontSet1_GetFontCount(matches));
        hr = IDWriteFontSet1_GetFontFaceReference(matches, 0, &reference);
        ok(hr == S_OK, "Getting the matched face reference returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            UINT32 count = IDWriteFontFaceReference1_GetFontAxisValueCount(reference);

            ok(count == ARRAYSIZE(axes), "Expected 14 axes, got %u.\n", count);
            hr = IDWriteFontFaceReference1_GetFontAxisValues(reference, axes, ARRAYSIZE(axes));
            ok(hr == S_OK, "Getting the matched axes returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                for (i = 0; i < min(count, ARRAYSIZE(axes)); ++i)
                {
                    if (axes[i].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT)
                        weight = axes[i].value == 555.0f;
                    else if (axes[i].axisTag == DWRITE_FONT_AXIS_TAG_WIDTH)
                        width = axes[i].value == 65.0f;
                }
                ok(weight && width, "The match did not retain both requested variable coordinates.\n");
            }
            IDWriteFontFaceReference1_Release(reference);
        }
        hr = IDWriteFontSet1_CreateFontFace(matches, 0, &face);
        ok(hr == S_OK, "Creating the matched face returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(IDWriteFontFace5_GetWeight(face) == 555 && IDWriteFontFace5_GetStretch(face) == DWRITE_FONT_STRETCH_EXTRA_CONDENSED,
                    "Got weight %u and stretch %u.\n", IDWriteFontFace5_GetWeight(face), IDWriteFontFace5_GetStretch(face));
            IDWriteFontFace5_Release(face);
        }
        IDWriteFontSet1_Release(matches);
    }
    ok(IDWriteFontSet1_GetFontCount(set) == 20, "The input set has %u entries.\n", IDWriteFontSet1_GetFontCount(set));

    hr = IDWriteFontSet1_GetMatchingFonts(set, &property, simulated_request, ARRAYSIZE(simulated_request), &matches);
    ok(hr == S_OK, "Matching a simulated font returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSet1_CreateFontFace(matches, 0, &face);
        ok(hr == S_OK, "Creating the simulated match returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(IDWriteFontFace5_GetSimulations(face) ==
                    (DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE),
                    "The matched face has simulations %#x.\n", IDWriteFontFace5_GetSimulations(face));
            ok(IDWriteFontFace5_GetWeight(face) == DWRITE_FONT_WEIGHT_BOLD &&
                    IDWriteFontFace5_GetStyle(face) == DWRITE_FONT_STYLE_OBLIQUE,
                    "The simulated face has weight %u and style %u.\n",
                    IDWriteFontFace5_GetWeight(face), IDWriteFontFace5_GetStyle(face));
            IDWriteFontFace5_Release(face);
        }
        IDWriteFontSet1_Release(matches);
    }

    property.propertyValue = L"This font family does not exist";
    hr = IDWriteFontSet1_GetMatchingFonts(set, &property, NULL, 0, &matches);
    ok(hr == S_OK, "Matching an absent family returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(!IDWriteFontSet1_GetFontCount(matches), "The absent family has matches.\n");
        IDWriteFontSet1_Release(matches);
    }
    IDWriteFontSet1_Release(set);
}

static void test_font_set_wss_matching(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const WCHAR *const files[] = {L"STATIC.TTF", L"BOLD.TTF", L"ITALIC.TTF", L"STATIC.TTF"};
    static const struct
    {
        DWRITE_FONT_WEIGHT weight;
        DWRITE_FONT_STYLE style;
        unsigned int weights[ARRAYSIZE(files)];
        DWRITE_FONT_SIMULATIONS simulations[ARRAYSIZE(files)];
    } requests[] =
    {
        {400, DWRITE_FONT_STYLE_NORMAL, {400, 400, 400, 700}, {0, 0, 0, 0}},
        {550, DWRITE_FONT_STYLE_NORMAL, {700, 400, 400, 400}, {0, 0, 0, 0}},
        {551, DWRITE_FONT_STYLE_NORMAL, {700, 400, 400, 400}, {0, 1, 1, 1}},
        {700, DWRITE_FONT_STYLE_ITALIC, {400, 700, 400, 400}, {1, 2, 3, 3}},
    };
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet *set, *matches;
    unsigned int i, j;
    WCHAR path[MAX_PATH];
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating a font-set builder returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    for (i = 0; i < ARRAYSIZE(files); ++i)
    {
        IDWriteFontFile *file;

        if (!make_font_path(path, ARRAYSIZE(path), directory, files[i]))
            break;
        hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
        ok(hr == S_OK, "Creating a reference to %ls returned %#lx.\n", path, hr);
        if (FAILED(hr))
            break;
        hr = IDWriteFontSetBuilder1_AddFontFile((IDWriteFontSetBuilder1 *)builder, file);
        IDWriteFontFile_Release(file);
        ok(hr == S_OK, "Adding %ls returned %#lx.\n", path, hr);
        if (FAILED(hr))
            break;
    }
    if (i == ARRAYSIZE(files))
    {
        hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &set);
        ok(hr == S_OK, "Creating the fixture font set returned %#lx.\n", hr);
    }
    IDWriteFontSetBuilder2_Release(builder);
    if (i != ARRAYSIZE(files) || FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(requests); ++i)
    {
        IDWriteFontSet1 *match_set;

        hr = IDWriteFontSet_GetMatchingFonts_(set, L"cascadia code", requests[i].weight,
                DWRITE_FONT_STRETCH_NORMAL, requests[i].style, &matches);
        ok(hr == S_OK, "WSS match %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        ok(IDWriteFontSet_GetFontCount(matches) == ARRAYSIZE(files), "WSS match %u lost a font.\n", i);
        hr = IDWriteFontSet_QueryInterface(matches, &IID_IDWriteFontSet1, (void **)&match_set);
        IDWriteFontSet_Release(matches);
        ok(hr == S_OK, "Querying WSS match %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        for (j = 0; j < min(IDWriteFontSet1_GetFontCount(match_set), ARRAYSIZE(files)); ++j)
        {
            IDWriteFontFaceReference1 *ref;
            DWRITE_FONT_AXIS_VALUE axes[4];

            hr = IDWriteFontSet1_GetFontFaceReference(match_set, j, &ref);
            ok(hr == S_OK, "Getting WSS reference %u, %u returned %#lx.\n", i, j, hr);
            if (FAILED(hr))
                continue;
            ok(IDWriteFontFaceReference1_GetSimulations(ref) == requests[i].simulations[j],
                    "WSS match %u, %u has simulations %#x.\n", i, j, IDWriteFontFaceReference1_GetSimulations(ref));
            hr = IDWriteFontFaceReference1_GetFontAxisValues(ref, axes, ARRAYSIZE(axes));
            ok(hr == S_OK && axes[0].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && axes[0].value == requests[i].weights[j],
                    "WSS match %u, %u returned %#lx and weight %f.\n", i, j, hr, SUCCEEDED(hr) ? axes[0].value : 0.0f);
            IDWriteFontFaceReference1_Release(ref);
        }
        IDWriteFontSet1_Release(match_set);
    }
    matches = (void *)0xdeadbeef;
    hr = IDWriteFontSet_GetMatchingFonts_(set, L"cascadia code", 1000, DWRITE_FONT_STRETCH_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, &matches);
    ok(hr == E_INVALIDARG && !matches, "An invalid WSS match returned %#lx, %p.\n", hr, matches);
    hr = IDWriteFontSet_GetMatchingFonts_(set, L"Absent fixture family", DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &matches);
    ok(hr == S_OK, "Matching an absent WSS family returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(!IDWriteFontSet_GetFontCount(matches), "The absent WSS family has matches.\n");
        IDWriteFontSet_Release(matches);
    }
    IDWriteFontSet_Release(set);
}

static void test_font_set_simulated_weight_order(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const WCHAR *const weights[] = {L"400", L"700", L"650"};
    static const WCHAR *const styles[] = {L"1", L"0", L"0"};
    static const unsigned int expected[][3] = {{2, 0, 1}, {0, 1, 2}};
    IDWriteFontFile *file;
    WCHAR path[MAX_PATH];
    unsigned int i, j;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"STATIC.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating the simulated weight fixture returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(expected); ++i)
    {
        IDWriteFontSetBuilder2 *builder;
        IDWriteFontSet *source, *matches;
        IDWriteFontSet1 *set;

        hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
        ok(hr == S_OK, "Creating builder %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        for (j = 0; j < ARRAYSIZE(weights); ++j)
        {
            unsigned int entry = i ? ARRAYSIZE(weights) - 1 - j : j;
            const DWRITE_FONT_AXIS_VALUE axis = {DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f + entry};
            const DWRITE_FONT_PROPERTY properties[] =
            {
                {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, L"Simulated weight fixture", L"en-us"},
                {DWRITE_FONT_PROPERTY_ID_WEIGHT, weights[entry], L""},
                {DWRITE_FONT_PROPERTY_ID_STRETCH, L"5", L""},
                {DWRITE_FONT_PROPERTY_ID_STYLE, styles[entry], L""},
            };

            hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, DWRITE_FONT_SIMULATIONS_NONE, &axis, 1, NULL, 0,
                    properties, ARRAYSIZE(properties));
            ok(hr == S_OK, "Adding entry %u, %u returned %#lx.\n", i, entry, hr);
            if (FAILED(hr))
                break;
        }
        if (SUCCEEDED(hr))
        {
            hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &source);
            ok(hr == S_OK, "Creating source %u returned %#lx.\n", i, hr);
        }
        IDWriteFontSetBuilder2_Release(builder);
        if (FAILED(hr))
            continue;
        hr = IDWriteFontSet_GetMatchingFonts_(source, L"Simulated weight fixture", DWRITE_FONT_WEIGHT_BOLD,
                DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_ITALIC, &matches);
        IDWriteFontSet_Release(source);
        ok(hr == S_OK, "Matching simulated weights %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFontSet_QueryInterface(matches, &IID_IDWriteFontSet1, (void **)&set);
        IDWriteFontSet_Release(matches);
        ok(hr == S_OK, "Querying simulated weights %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        ok(IDWriteFontSet1_GetFontCount(set) == ARRAYSIZE(weights), "Matching simulated weights %u lost entries.\n", i);
        for (j = 0; j < min(IDWriteFontSet1_GetFontCount(set), ARRAYSIZE(weights)); ++j)
        {
            unsigned int entry = expected[i][j];
            DWRITE_FONT_SIMULATIONS sims = entry ? DWRITE_FONT_SIMULATIONS_OBLIQUE : DWRITE_FONT_SIMULATIONS_BOLD;
            IDWriteFontFaceReference1 *ref;
            DWRITE_FONT_AXIS_VALUE axis;

            hr = IDWriteFontSet1_GetFontFaceReference(set, j, &ref);
            ok(hr == S_OK, "Getting reference %u, %u returned %#lx.\n", i, j, hr);
            if (FAILED(hr))
                continue;
            hr = IDWriteFontFaceReference1_GetFontAxisValues(ref, &axis, 1);
            ok(hr == S_OK && axis.axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && axis.value == 400.0f + entry,
                    "Reference %u, %u returned %#lx, weight %f.\n", i, j, hr, SUCCEEDED(hr) ? axis.value : 0.0f);
            ok(IDWriteFontFaceReference1_GetSimulations(ref) == sims, "Reference %u, %u has simulations %#x.\n", i, j,
                    IDWriteFontFaceReference1_GetSimulations(ref));
            IDWriteFontFaceReference1_Release(ref);
        }
        IDWriteFontSet1_Release(set);
    }
    IDWriteFontFile_Release(file);
}

static void test_bounded_axis_matching(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_AXIS_RANGE ranges[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 200, 500},
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 600, 900},
    };
    static const DWRITE_FONT_AXIS_VALUE positions[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 300},
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 750},
    };
    static const DWRITE_FONT_PROPERTY property =
    {
        DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, L"Range matching fixture", L"en-us",
    };
    static const DWRITE_FONT_PROPERTY range_only_property =
    {
        DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, L"Range without a position", L"en-us",
    };
    static const DWRITE_FONT_AXIS_VALUE range_only_request = {DWRITE_FONT_AXIS_TAG_WEIGHT, 650};
    static const float requested[] = {0, 549, 550, 650, 900, 1051};
    static const float expected[] = {300, 500, 600, 650, 900, 900};
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet1 *set, *matches;
    IDWriteFontFile *file;
    IDWriteFontSet *base;
    WCHAR path[MAX_PATH];
    unsigned int i;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"VAR.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating a variable font file returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating a font-set builder returned %#lx.\n", hr);
    if (FAILED(hr))
    {
        IDWriteFontFile_Release(file);
        return;
    }
    for (i = 0; i < ARRAYSIZE(ranges); ++i)
    {
        hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, DWRITE_FONT_SIMULATIONS_NONE,
                &positions[i], 1, &ranges[i], 1, &property, 1);
        ok(hr == S_OK, "Adding a bounded entry returned %#lx.\n", hr);
    }
    hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, DWRITE_FONT_SIMULATIONS_NONE,
            NULL, 0, &ranges[0], 1, &range_only_property, 1);
    ok(hr == S_OK, "Adding a range without a selected coordinate returned %#lx.\n", hr);
    IDWriteFontFile_Release(file);
    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
    IDWriteFontSetBuilder2_Release(builder);
    ok(hr == S_OK, "Creating a bounded set returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
    IDWriteFontSet_Release(base);
    ok(hr == S_OK, "Querying the bounded font set returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(requested); ++i)
    {
        DWRITE_FONT_AXIS_VALUE input = {DWRITE_FONT_AXIS_TAG_WEIGHT, requested[i]}, matched = {0};
        IDWriteFontFaceReference1 *ref;
        DWRITE_FONT_SIMULATIONS simulations = i == ARRAYSIZE(requested) - 1 ?
                DWRITE_FONT_SIMULATIONS_BOLD : DWRITE_FONT_SIMULATIONS_NONE;

        hr = IDWriteFontSet1_GetMatchingFonts(set, &property, i ? &input : NULL, !!i, &matches);
        ok(hr == S_OK, "Bounded match %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        ok(IDWriteFontSet1_GetFontCount(matches) == 1, "Expected one resource match.\n");
        hr = IDWriteFontSet1_GetFontFaceReference(matches, 0, &ref);
        if (SUCCEEDED(hr))
        {
            ok(IDWriteFontFaceReference1_GetSimulations(ref) == simulations, "Unexpected match simulations.\n");
            hr = IDWriteFontFaceReference1_GetFontAxisValues(ref, &matched, 1);
            IDWriteFontFaceReference1_Release(ref);
            ok(hr == S_OK && matched.axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && matched.value == expected[i],
                    "Bounded match %u returned %#lx and weight %f.\n", i, hr, matched.value);
        }
        else
            ok(FALSE, "Getting bounded match reference %u returned %#lx.\n", i, hr);
        IDWriteFontSet1_Release(matches);
    }
    hr = IDWriteFontSet1_GetMatchingFonts(set, &range_only_property, &range_only_request, 1, &matches);
    ok(hr == S_OK, "Matching a range without a selected coordinate returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        IDWriteFontFaceReference1 *ref;

        ok(IDWriteFontSet1_GetFontCount(matches) == 1, "Expected one match for the range without a position.\n");
        hr = IDWriteFontSet1_GetFontFaceReference(matches, 0, &ref);
        ok(hr == S_OK, "Getting the range-only reference returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(!IDWriteFontFaceReference1_GetFontAxisValueCount(ref), "The match added a coordinate.\n");
            ok(IDWriteFontFaceReference1_GetSimulations(ref) == DWRITE_FONT_SIMULATIONS_BOLD,
                    "Unexpected simulations for the range-only match.\n");
            IDWriteFontFaceReference1_Release(ref);
        }
        IDWriteFontSet1_Release(matches);
    }
    IDWriteFontSet1_Release(set);
}

static void test_font_set_compound_names(IDWriteFactory7 *factory, const WCHAR *directory)
{
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet1 *set;
    IDWriteFontSet *base;
    WCHAR path[MAX_PATH];
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"STATREC.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "CreateFontSetBuilder returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSetBuilder2_AddFontFile(builder, path);
    ok(hr == S_OK, "Adding Recursive returned %#lx.\n", hr);
    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
    IDWriteFontSetBuilder2_Release(builder);
    ok(hr == S_OK, "CreateFontSet returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
    IDWriteFontSet_Release(base);
    ok(hr == S_OK, "QueryInterface returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    ok(IDWriteFontSet1_GetFontCount(set) == 64, "Recursive has %u entries.\n", IDWriteFontSet1_GetFontCount(set));
    if (IDWriteFontSet1_GetFontCount(set) == 64)
    {
        check_named_instance_names(set, 0, L"Recursive Mono Linear Light", L"Recursive-Mono-Linear-Light",
                L"Recursive Mono Linear", L"Light", L"Mono Linear Light");
        check_named_instance_names(set, 5, L"Recursive Mono Linear Italic", L"Recursive-Mono-Linear-Italic",
                L"Recursive Mono Linear", L"Italic", L"Mono Linear Italic");
    }
    IDWriteFontSet1_Release(set);
}

static void test_font_set_selected_axes(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_AXIS_VALUE weight = {DWRITE_FONT_AXIS_TAG_WEIGHT, 650};
    static const DWRITE_FONT_AXIS_RANGE selected = {DWRITE_FONT_AXIS_TAG_WEIGHT, 650, 650};
    static const UINT32 index[] = {0};
    DWRITE_FONT_AXIS_VALUE values[14];
    IDWriteFontFaceReference1 *reference, *retrieved;
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontFile *file;
    IDWriteFontSet1 *set;
    IDWriteFontSet *base;
    WCHAR path[MAX_PATH];
    HRESULT hr;
    UINT32 i;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"VAR.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "CreateFontFileReference returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE,
            &weight, 1, &reference);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating a 650-weight reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "CreateFontSetBuilder returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSetBuilder2_AddFontFaceReference(builder, (IDWriteFontFaceReference *)reference);
        ok(hr == S_OK, "Adding the 650-weight reference returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
            ok(hr == S_OK, "CreateFontSet returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
                ok(hr == S_OK, "QueryInterface returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                {
                    check_font_set_axis_selection(set, &selected, 1, FALSE, index, ARRAYSIZE(index));
                    {
                        IDWriteLocalizedStrings *weights;
                        WCHAR text[16] = {0};
                        BOOL exists;

                        hr = IDWriteFontSet1_GetPropertyValues(set, 0, DWRITE_FONT_PROPERTY_ID_WEIGHT, &exists, &weights);
                        ok(hr == S_OK && exists && weights, "Reading selected weight returned %#lx and %d.\n", hr, exists);
                        if (SUCCEEDED(hr) && exists && weights)
                        {
                            hr = IDWriteLocalizedStrings_GetString(weights, 0, text, ARRAYSIZE(text));
                            ok(hr == S_OK && !lstrcmpW(text, L"650"), "Selected weight returned %#lx and %ls.\n", hr, text);
                            IDWriteLocalizedStrings_Release(weights);
                        }
                    }
                    hr = IDWriteFontSet1_GetFontFaceReference(set, 0, &retrieved);
                    ok(hr == S_OK, "GetFontFaceReference returned %#lx.\n", hr);
                    if (SUCCEEDED(hr))
                    {
                        hr = IDWriteFontFaceReference1_GetFontAxisValues(retrieved, values, ARRAYSIZE(values));
                        ok(hr == S_OK, "GetFontAxisValues returned %#lx.\n", hr);
                        if (SUCCEEDED(hr))
                        {
                            for (i = 0; i < ARRAYSIZE(values) && values[i].axisTag != weight.axisTag; ++i) {}
                            ok(i < ARRAYSIZE(values) && values[i].value == weight.value,
                               "The retrieved face reference lost the selected weight.\n");
                        }
                        IDWriteFontFaceReference1_Release(retrieved);
                    }
                    IDWriteFontSet1_Release(set);
                }
                IDWriteFontSet_Release(base);
            }
        }
        IDWriteFontSetBuilder2_Release(builder);
    }
    IDWriteFontFaceReference1_Release(reference);
}

static void test_font_set_lookup(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_AXIS_VALUE weights[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 650}, {DWRITE_FONT_AXIS_TAG_WEIGHT, 720},
    };
    static const UINT32 cases[] = {0, 1, 0, 2, 3, 2};
    static const UINT32 expected[] = {0, 1, 0, 3, 4, 3};
    static const UINT32 subset[] = {2, 1, 0};
    IDWriteFontFaceReference *inputs[4] = {0}, *reference, *roundtrip;
    IDWriteFontSetBuilder2 *builder = NULL;
    IDWriteFontSet1 *set = NULL, *filtered;
    IDWriteFontSet *base = NULL;
    IDWriteFontFile *files[2] = {0};
    WCHAR path[MAX_PATH];
    HRESULT hr;
    UINT32 i;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"STATIC.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &files[0]);
    ok(hr == S_OK, "Creating static font file returned %#lx.\n", hr);
    if (FAILED(hr) || !make_font_path(path, ARRAYSIZE(path), directory, L"VAR.TTF"))
        goto done;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &files[1]);
    ok(hr == S_OK, "Creating variable font file returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    for (i = 0; i < ARRAYSIZE(inputs); ++i)
    {
        if (i < 2)
            hr = IDWriteFactory7_CreateFontFaceReference_(factory, files[0], 0,
                    i ? DWRITE_FONT_SIMULATIONS_BOLD : DWRITE_FONT_SIMULATIONS_NONE, &inputs[i]);
        else
            hr = IDWriteFactory7_CreateFontFaceReference(factory, files[1], 0, DWRITE_FONT_SIMULATIONS_NONE,
                    &weights[i - 2], 1, (IDWriteFontFaceReference1 **)&inputs[i]);
        ok(hr == S_OK, "Creating input reference %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
    }

    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "CreateFontSetBuilder returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        hr = IDWriteFontSetBuilder2_AddFontFaceReference(builder, inputs[cases[i]]);
        ok(hr == S_OK, "Adding face reference %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
    }

    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
    ok(hr == S_OK, "CreateFontSet returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
    ok(hr == S_OK, "QueryInterface returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    for (i = 0; i < ARRAYSIZE(inputs); ++i)
        check_find_reference(set, inputs[i], ~0u);

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        IDWriteFontFaceReference1 *modern;
        IDWriteFontFace5 *face, *cached;
        IDWriteFontFace3 *from_reference;

        hr = IDWriteFontSet_GetFontFaceReference(base, i, &reference);
        ok(hr == S_OK, "Getting classic reference %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            check_find_reference(set, reference, expected[i]);
            hr = IDWriteFontFaceReference_CreateFontFace(reference, &from_reference);
            ok(hr == S_OK, "Creating face from entry %u returned %#lx.\n", i, hr);
            if (SUCCEEDED(hr))
            {
                check_find_face(set, (IDWriteFontFace *)from_reference, expected[i]);
                IDWriteFontFace3_Release(from_reference);
            }
            if (i < 2)
            {
                hr = IDWriteFontFaceReference_CreateFontFaceWithSimulations(reference,
                        DWRITE_FONT_SIMULATIONS_BOLD, &from_reference);
                ok(hr == S_OK, "Creating face with simulations returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                {
                    check_find_face(set, (IDWriteFontFace *)from_reference, 1);
                    IDWriteFontFace3_Release(from_reference);
                }
            }
            IDWriteFontFaceReference_Release(reference);
        }

        hr = IDWriteFontSet1_GetFontFaceReference(set, i, &modern);
        ok(hr == S_OK, "Getting modern reference %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            check_find_reference(set, (IDWriteFontFaceReference *)modern, expected[i]);
            IDWriteFontFaceReference1_Release(modern);
        }

        hr = IDWriteFontSet1_CreateFontFace(set, i, &face);
        ok(hr == S_OK, "Creating face %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            continue;
        check_find_face(set, (IDWriteFontFace *)face, expected[i]);
        hr = IDWriteFontFace5_GetFontFaceReference(face, &roundtrip);
        ok(hr == S_OK, "Getting reference from face %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            check_find_reference(set, roundtrip, expected[i]);
            ok(!IDWriteFontFaceReference_Equals(roundtrip, inputs[cases[i] < 2 ? 2 : 0]),
               "The reference from face %u equals a reference to another file.\n", i);
            IDWriteFontFaceReference_Release(roundtrip);
        }
        hr = IDWriteFontSet1_CreateFontFace(set, i, &cached);
        ok(hr == S_OK && cached == face, "Repeated creation for %u returned %#lx and %p, expected %p.\n",
           i, hr, cached, face);
        if (SUCCEEDED(hr))
            IDWriteFontFace5_Release(cached);
        IDWriteFontFace5_Release(face);
    }

    hr = IDWriteFontSet1_GetFilteredFonts__(set, subset, ARRAYSIZE(subset), &filtered);
    ok(hr == S_OK, "Filtering lookup fixtures returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSet_GetFontFaceReference(base, 0, &reference);
        ok(hr == S_OK, "Getting reference for subset lookup returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            check_find_reference(filtered, reference, 0);
            IDWriteFontFaceReference_Release(reference);
        }
        IDWriteFontSet1_Release(filtered);
    }

done:
    if (set)
        IDWriteFontSet1_Release(set);
    if (base)
        IDWriteFontSet_Release(base);
    if (builder)
        IDWriteFontSetBuilder2_Release(builder);
    for (i = 0; i < ARRAYSIZE(inputs); ++i)
        if (inputs[i])
            IDWriteFontFaceReference_Release(inputs[i]);
    for (i = 0; i < ARRAYSIZE(files); ++i)
        if (files[i])
            IDWriteFontFile_Release(files[i]);
}

static void check_font_set_source(IDWriteFontSet3 *set, UINT32 index, DWRITE_FONT_SOURCE_TYPE type, BOOL valid)
{
    WCHAR name[2] = {0xcccc, 0xcccc};
    DWRITE_LOCALITY locality = IDWriteFontSet3_GetFontLocality(set, index);
    HRESULT hr;

    ok(locality == (valid ? DWRITE_LOCALITY_LOCAL : DWRITE_LOCALITY_REMOTE),
       "Index %u has locality %u.\n", index, locality);
    ok(IDWriteFontSet3_GetFontSourceType(set, index) == type, "Index %u has a different source type.\n", index);
    ok(IDWriteFontSet3_GetFontSourceNameLength(set, index) == 0, "Index %u has a source name.\n", index);
    hr = IDWriteFontSet3_GetFontSourceName(set, index, name, 0);
    ok(hr == E_NOT_SUFFICIENT_BUFFER && name[0] == 0xcccc, "Empty buffer returned %#lx and %#x.\n", hr, name[0]);
    hr = IDWriteFontSet3_GetFontSourceName(set, index, name, ARRAYSIZE(name));
    ok(hr == (valid ? S_OK : E_INVALIDARG) && !name[0] && name[1] == 0xcccc,
       "Name for index %u returned %#lx and %#x, %#x.\n", index, hr, name[0], name[1]);
}

static void test_system_font_set_source(IDWriteFactory7 *factory)
{
    IDWriteFontSet2 *base;
    IDWriteFontSet3 *set;
    HRESULT hr;

    hr = IDWriteFactory7_GetSystemFontSet(factory, FALSE, &base);
    ok(hr == S_OK, "Getting local system font set returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSet2_QueryInterface(base, &IID_IDWriteFontSet3, (void **)&set);
    ok(hr == S_OK, "Querying system font set returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        UINT32 count = IDWriteFontSet3_GetFontCount(set);

        ok(count > 0, "System font set is empty.\n");
        if (count)
            check_font_set_source(set, 0, DWRITE_FONT_SOURCE_TYPE_PER_MACHINE, TRUE);
        check_font_set_source(set, count, DWRITE_FONT_SOURCE_TYPE_UNKNOWN, FALSE);
        IDWriteFontSet3_Release(set);
    }
    IDWriteFontSet2_Release(base);
}

static BOOL same_font_set(IUnknown *left, IUnknown *right)
{
    IUnknown *left_identity = NULL, *right_identity = NULL;
    BOOL same;
    HRESULT hr;

    hr = IUnknown_QueryInterface(left, &IID_IUnknown, (void **)&left_identity);
    ok(hr == S_OK, "Getting the first font set identity returned %#lx.\n", hr);
    hr = IUnknown_QueryInterface(right, &IID_IUnknown, (void **)&right_identity);
    ok(hr == S_OK, "Getting the second font set identity returned %#lx.\n", hr);
    same = left_identity && left_identity == right_identity;
    if (right_identity)
        IUnknown_Release(right_identity);
    if (left_identity)
        IUnknown_Release(left_identity);
    return same;
}

static void check_system_collection_set(IDWriteFactory7 *factory, DWRITE_FONT_FAMILY_MODEL model,
        IDWriteFontSet1 *system_set, UINT32 count)
{
    IDWriteFontCollection3 *collection;
    IDWriteFontSet1 *set;
    HRESULT hr;

    hr = IDWriteFactory7_GetSystemFontCollection(factory, FALSE, model, &collection);
    ok(hr == S_OK, "Getting the system collection for model %u returned %#lx.\n", model, hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontCollection3_GetFontSet(collection, &set);
    ok(hr == S_OK, "Getting the collection font set returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(!same_font_set((IUnknown *)set, (IUnknown *)system_set), "The collection uses the same system set.\n");
        ok(IDWriteFontSet1_GetFontCount(set) == count, "The collection set did not retain %u entries.\n", count);
        IDWriteFontSet1_Release(set);
    }
    IDWriteFontCollection3_Release(collection);
}

enum system_font_set_kind
{
    SYSTEM_SET_LOCAL,
    SYSTEM_SET_LEGACY,
    SYSTEM_SET_DOWNLOADABLE,
    SYSTEM_SET_COUNT,
};

static HRESULT get_system_set(IDWriteFactory7 *factory, enum system_font_set_kind kind,
        BOOL use_latest_factory, IDWriteFontSet1 **set)
{
    HRESULT hr;

    if (kind == SYSTEM_SET_LEGACY)
    {
        IDWriteFontSet *legacy;

        hr = IDWriteFactory3_GetSystemFontSet((IDWriteFactory3 *)factory, &legacy);
        if (SUCCEEDED(hr))
        {
            hr = IDWriteFontSet_QueryInterface(legacy, &IID_IDWriteFontSet1, (void **)set);
            IDWriteFontSet_Release(legacy);
        }
        return hr;
    }
    if (use_latest_factory)
    {
        IDWriteFontSet2 *latest;

        hr = IDWriteFactory7_GetSystemFontSet(factory, kind == SYSTEM_SET_DOWNLOADABLE, &latest);
        if (SUCCEEDED(hr))
            *set = (IDWriteFontSet1 *)latest;
        return hr;
    }
    return IDWriteFactory6_GetSystemFontSet((IDWriteFactory6 *)factory, kind == SYSTEM_SET_DOWNLOADABLE, set);
}

static void check_font_set_expiration(IDWriteFontSet1 *set, HANDLE expected)
{
    IDWriteFontSet2 *extended;
    HANDLE event;
    HRESULT hr;

    hr = IDWriteFontSet1_QueryInterface(set, &IID_IDWriteFontSet2, (void **)&extended);
    ok(hr == S_OK, "Querying the font set event interface returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    event = IDWriteFontSet2_GetExpirationEvent(extended);
    ok(event == expected, "Expected expiration event %p, got %p.\n", expected, event);
    IDWriteFontSet2_Release(extended);
}

static void check_collection_matching_list(IDWriteFontCollection3 *collection, IDWriteFontList2 *list,
        UINT32 expected_count, FLOAT expected_weight)
{
    DWRITE_FONT_AXIS_VALUE axes[16];
    IDWriteFontFaceReference *reference, *font_reference;
    IDWriteFontFaceReference1 *reference1;
    IDWriteFontCollection *parent;
    IDWriteFontSet1 *set;
    IDWriteFont3 *font;
    IDWriteFont *base_font;
    UINT32 count, i;
    FLOAT weight = 0.0f;
    HRESULT hr;

    count = IDWriteFontList2_GetFontCount(list);
    ok(count == expected_count, "Expected %u matched fonts, got %u.\n", expected_count, count);
    hr = IDWriteFontList2_GetFontCollection(list, &parent);
    ok(hr == S_OK, "Getting the matching list collection returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(parent == (IDWriteFontCollection *)collection, "The matching list returned a different collection.\n");
        IDWriteFontCollection_Release(parent);
    }
    hr = IDWriteFontList2_GetFontSet(list, &set);
    ok(hr == S_OK, "Getting the matching list font set returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IDWriteFontSet1_GetFontCount(set) == count, "The font list and set have different sizes.\n");
        check_font_set_expiration(set, IDWriteFontCollection3_GetExpirationEvent(collection));
        IDWriteFontSet1_Release(set);
    }
    base_font = (void *)0xdeadbeef;
    hr = IDWriteFontList_GetFont((IDWriteFontList *)list, count, &base_font);
    ok(hr == E_FAIL && !base_font, "Out-of-range base font returned %#lx and %p.\n", hr, base_font);
    font = (void *)0xdeadbeef;
    hr = IDWriteFontList2_GetFont(list, count, &font);
    ok(hr == E_FAIL && !font, "Out-of-range font returned %#lx and %p.\n", hr, font);
    reference = (void *)0xdeadbeef;
    hr = IDWriteFontList2_GetFontFaceReference(list, count, &reference);
    ok(hr == E_FAIL && !reference, "Out-of-range reference returned %#lx and %p.\n", hr, reference);
    ok(IDWriteFontList2_GetFontLocality(list, count) == DWRITE_LOCALITY_REMOTE,
            "Out-of-range matching font was not remote.\n");
    if (!count || !expected_count)
        return;

    hr = IDWriteFontList2_GetFontFaceReference(list, 0, &reference);
    ok(hr == S_OK, "Getting the first matching reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontFaceReference_QueryInterface(reference, &IID_IDWriteFontFaceReference1, (void **)&reference1);
    ok(hr == S_OK, "Querying the first matching reference returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        count = IDWriteFontFaceReference1_GetFontAxisValueCount(reference1);
        ok(count && count <= ARRAYSIZE(axes), "Unexpected axis count %u.\n", count);
        if (count && count <= ARRAYSIZE(axes))
        {
            hr = IDWriteFontFaceReference1_GetFontAxisValues(reference1, axes, count);
            ok(hr == S_OK, "Reading the first matching axes returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                for (i = 0; i < count; ++i)
                    if (axes[i].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT)
                        weight = axes[i].value;
                ok(weight == expected_weight, "Expected matched weight %f, got %f.\n", expected_weight, weight);
            }
        }
        IDWriteFontFaceReference1_Release(reference1);
    }
    hr = IDWriteFontList2_GetFont(list, 0, &font);
    ok(hr == S_OK, "Getting the first matching font returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFont3_GetFontFaceReference(font, &font_reference);
        ok(hr == S_OK, "Getting the matching font's reference returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(IDWriteFontFaceReference_Equals(reference, font_reference), "The first matching font has different axes.\n");
            IDWriteFontFaceReference_Release(font_reference);
        }
        IDWriteFont3_Release(font);
    }
    IDWriteFontFaceReference_Release(reference);
}

static void check_system_collection_axis_matching(IDWriteFactory7 *factory, DWRITE_FONT_FAMILY_MODEL model)
{
    static const DWRITE_FONT_AXIS_VALUE axis = {DWRITE_FONT_AXIS_TAG_WEIGHT, 555.0f};
    IDWriteFontList2 *collection_list, *family_list;
    IDWriteFontCollection3 *collection;
    IDWriteFontFamily2 *family;
    IDWriteFontSet1 *set;
    UINT32 index, count;
    HRESULT hr;
    BOOL exists;

    hr = IDWriteFactory7_GetSystemFontCollection(factory, FALSE, model, &collection);
    ok(hr == S_OK, "Getting system collection model %u returned %#lx.\n", model, hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontCollection3_FindFamilyName(collection, L"Segoe UI", &index, &exists);
    if (SUCCEEDED(hr) && exists)
    {
        hr = IDWriteFontCollection3_GetFontFamily(collection, index, &family);
        ok(hr == S_OK, "Getting the system font family returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IDWriteFontFamily2_GetMatchingFonts(family, &axis, 1, &family_list);
            ok(hr == S_OK, "Matching the system font family returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                count = IDWriteFontList2_GetFontCount(family_list);
                IDWriteFontList2_Release(family_list);
                hr = IDWriteFontCollection3_GetMatchingFonts(collection, L"Segoe UI", &axis, 1, &collection_list);
                ok(hr == S_OK, "Matching the system collection returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                {
                    ok(count && IDWriteFontList2_GetFontCount(collection_list) == count,
                            "Collection and family matching returned different counts.\n");
                    hr = IDWriteFontList2_GetFontSet(collection_list, &set);
                    ok(hr == S_OK, "Getting the matched system font set returned %#lx.\n", hr);
                    if (SUCCEEDED(hr))
                    {
                        check_font_set_expiration(set, IDWriteFontCollection3_GetExpirationEvent(collection));
                        IDWriteFontSet1_Release(set);
                    }
                    IDWriteFontList2_Release(collection_list);
                }
            }
            IDWriteFontFamily2_Release(family);
        }
    }
    IDWriteFontCollection3_Release(collection);
}

static void test_collection_axis_matching(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_AXIS_VALUE requested = {DWRITE_FONT_AXIS_TAG_WEIGHT, 555.0f};
    static const WCHAR *fixtures[] = {L"VAR.TTF", L"STATIC.TTF", L"BOLD.TTF", L"ITALIC.TTF"};
    static const struct
    {
        const WCHAR *name;
        UINT32 count;
        FLOAT weight;
    } cases[] =
    {
        {L"Roboto Flex", 1, 555.0f},
        {L"CASCADIA CODE", 3, 700.0f},
        {L"Cascadia Code Bold", 1, 700.0f},
        {L"Missing axis fixture", 0, 0.0f},
    };
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontCollection3 *collection;
    IDWriteFontCollection2 *base;
    IDWriteFontFamily2 *family;
    IDWriteFontSet *set;
    IDWriteFontList2 *list;
    UINT32 i, model, index;
    WCHAR path[MAX_PATH];
    BOOL exists;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating a collection matching fixture returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    for (i = 0; i < ARRAYSIZE(fixtures); ++i)
    {
        if (!make_font_path(path, ARRAYSIZE(path), directory, fixtures[i]))
        {
            IDWriteFontSetBuilder2_Release(builder);
            return;
        }
        hr = IDWriteFontSetBuilder2_AddFontFile(builder, path);
        ok(hr == S_OK, "Adding collection matching fixture %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
        {
            IDWriteFontSetBuilder2_Release(builder);
            return;
        }
    }
    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &set);
    IDWriteFontSetBuilder2_Release(builder);
    ok(hr == S_OK, "Creating the collection matching set returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    for (model = DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC; model <= DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE; ++model)
    {
        hr = IDWriteFactory7_CreateFontCollectionFromFontSet(factory, set, model, &base);
        ok(hr == S_OK, "Creating collection matching model %u returned %#lx.\n", model, hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFontCollection2_QueryInterface(base, &IID_IDWriteFontCollection3, (void **)&collection);
        IDWriteFontCollection2_Release(base);
        ok(hr == S_OK, "Querying collection model %u returned %#lx.\n", model, hr);
        if (FAILED(hr))
            continue;
        for (i = 0; i < ARRAYSIZE(cases); ++i)
        {
            hr = IDWriteFontCollection3_GetMatchingFonts(collection, cases[i].name, &requested, 1, &list);
            ok(hr == S_OK, "Collection matching case %u in model %u returned %#lx.\n", i, model, hr);
            if (SUCCEEDED(hr))
            {
                check_collection_matching_list(collection, list, cases[i].count, cases[i].weight);
                IDWriteFontList2_Release(list);
            }
        }
        hr = IDWriteFontCollection3_FindFamilyName(collection, L"Roboto Flex", &index, &exists);
        ok(hr == S_OK && exists, "Finding the variable font family in model %u returned %#lx.\n", model, hr);
        if (SUCCEEDED(hr) && exists)
        {
            hr = IDWriteFontCollection3_GetFontFamily(collection, index, &family);
            ok(hr == S_OK, "Getting the variable font family returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                hr = IDWriteFontFamily2_GetMatchingFonts(family, &requested, 1, &list);
                ok(hr == S_OK, "Family axis matching in model %u returned %#lx.\n", model, hr);
                if (SUCCEEDED(hr))
                {
                    check_collection_matching_list(collection, list, 1, 555.0f);
                    IDWriteFontList2_Release(list);
                }
                IDWriteFontFamily2_Release(family);
            }
        }
        IDWriteFontCollection3_Release(collection);
        check_system_collection_axis_matching(factory, model);
    }
    IDWriteFontSet_Release(set);
}

static void test_collection_font_from_face(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const WCHAR *files[] = {L"VAR.TTF", L"BOLD.TTF", L"STATIC.TTF"};
    static const DWRITE_FONT_PROPERTY names[] =
    {
        {DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME, L"Round-trip Typographic", L"en-us"},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, L"Round-trip Weight", L"en-us"},
    };
    static const DWRITE_FONT_AXIS_VALUE selection = {DWRITE_FONT_AXIS_TAG_WEIGHT, 615.0f};
    static const DWRITE_FONT_AXIS_RANGE range = {DWRITE_FONT_AXIS_TAG_WEIGHT, 615.0f, 615.0f};
    static const struct
    {
        unsigned int set;
        unsigned int file;
        unsigned int weight;
        DWRITE_FONT_SIMULATIONS simulations;
        HRESULT expected;
    } cases[] =
    {
        {0, 0, 400, DWRITE_FONT_SIMULATIONS_NONE, S_OK},
        {0, 0, 500, DWRITE_FONT_SIMULATIONS_NONE, S_OK},
        {0, 0, 650, DWRITE_FONT_SIMULATIONS_NONE, DWRITE_E_NOFONT},
        {0, 0, 700, DWRITE_FONT_SIMULATIONS_NONE, S_OK},
        {0, 0, 700, DWRITE_FONT_SIMULATIONS_OBLIQUE, S_OK},
        {0, 1, 700, DWRITE_FONT_SIMULATIONS_NONE, S_OK},
        {0, 1, 700, DWRITE_FONT_SIMULATIONS_OBLIQUE, S_OK},
        {0, 2, 400, DWRITE_FONT_SIMULATIONS_NONE, DWRITE_E_NOFONT},
        {0, 0, 400, DWRITE_FONT_SIMULATIONS_BOLD, S_OK},
        {0, 1, 700, DWRITE_FONT_SIMULATIONS_BOLD, S_OK},
        {0, 1, 700, DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, S_OK},
        {1, 0, 400, DWRITE_FONT_SIMULATIONS_NONE, DWRITE_E_NOFONT},
        {1, 0, 615, DWRITE_FONT_SIMULATIONS_NONE, S_OK},
        {1, 0, 700, DWRITE_FONT_SIMULATIONS_NONE, DWRITE_E_NOFONT},
    };
    IDWriteFontFile *font_files[ARRAYSIZE(files)] = {0};
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet *sets[2] = {0};
    unsigned int i, model;
    WCHAR path[MAX_PATH];
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating the font round-trip builder returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(files); ++i)
    {
        if (!make_font_path(path, ARRAYSIZE(path), directory, files[i]))
            goto done;
        hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &font_files[i]);
        ok(hr == S_OK, "Opening round-trip fixture %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
        if (i < ARRAYSIZE(files) - 1)
        {
            hr = IDWriteFontSetBuilder2_AddFontFile(builder, path);
            ok(hr == S_OK, "Adding round-trip fixture %u returned %#lx.\n", i, hr);
            if (FAILED(hr))
                goto done;
        }
    }

    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &sets[0]);
    IDWriteFontSetBuilder2_Release(builder);
    builder = NULL;
    ok(hr == S_OK, "Creating the font round-trip set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating the explicit round-trip builder returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontSetBuilder2_AddFont(builder, font_files[0], 0, DWRITE_FONT_SIMULATIONS_NONE,
            &selection, 1, &range, 1, names, ARRAYSIZE(names));
    ok(hr == S_OK, "Adding an explicit round-trip font returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &sets[1]);
    ok(hr == S_OK, "Creating the explicit round-trip set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    for (model = DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC; model <= DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE; ++model)
    {
        IDWriteFontCollection2 *collections[ARRAYSIZE(sets)] = {0};

        for (i = 0; i < ARRAYSIZE(sets); ++i)
        {
            hr = IDWriteFactory7_CreateFontCollectionFromFontSet(factory, sets[i], model, &collections[i]);
            ok(hr == S_OK, "Creating round-trip collection %u in model %u returned %#lx.\n", i, model, hr);
        }

        for (i = 0; i < ARRAYSIZE(cases); ++i)
        {
            DWRITE_FONT_AXIS_VALUE request = {DWRITE_FONT_AXIS_TAG_WEIGHT, (FLOAT)cases[i].weight};
            IDWriteFontFaceReference1 *reference;
            IDWriteFontFace5 *face, *mapped;
            IDWriteFontFace *base;
            BOOL variable = !cases[i].file;
            IDWriteFont *font = NULL;
            unsigned int expected_weight = cases[i].weight;
            DWRITE_FONT_STYLE expected_style;

            if (!collections[cases[i].set])
                continue;
            hr = IDWriteFactory7_CreateFontFaceReference(factory, font_files[cases[i].file], 0,
                    cases[i].simulations, variable ? &request : NULL, variable, &reference);
            ok(hr == S_OK, "Creating source reference %u returned %#lx.\n", i, hr);
            if (FAILED(hr))
                continue;
            hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
            IDWriteFontFaceReference1_Release(reference);
            ok(hr == S_OK, "Creating source face %u returned %#lx.\n", i, hr);
            if (FAILED(hr))
                continue;
            hr = IDWriteFontCollection2_GetFontFromFontFace(collections[cases[i].set], (IDWriteFontFace *)face, &font);
            ok(hr == cases[i].expected, "Mapping face %u in model %u returned %#lx, expected %#lx.\n",
                    i, model, hr, cases[i].expected);
            ok(!!font == SUCCEEDED(cases[i].expected), "Mapping face %u in model %u returned %p.\n", i, model, font);
            IDWriteFontFace5_Release(face);
            if (!font)
                continue;

            if ((cases[i].simulations & DWRITE_FONT_SIMULATIONS_BOLD) && expected_weight < DWRITE_FONT_WEIGHT_BOLD)
                expected_weight = DWRITE_FONT_WEIGHT_BOLD;
            expected_style = (cases[i].simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) ?
                    DWRITE_FONT_STYLE_OBLIQUE : DWRITE_FONT_STYLE_NORMAL;
            ok(IDWriteFont_GetWeight(font) == expected_weight, "Round-trip case %u in model %u returned weight %u.\n",
                    i, model, IDWriteFont_GetWeight(font));
            ok(IDWriteFont_GetStyle(font) == expected_style, "Round-trip case %u in model %u returned style %u.\n",
                    i, model, IDWriteFont_GetStyle(font));
            ok(IDWriteFont_GetSimulations(font) == cases[i].simulations,
                    "Round-trip case %u in model %u returned simulations %#x.\n",
                    i, model, IDWriteFont_GetSimulations(font));
            hr = IDWriteFont_CreateFontFace(font, &base);
            IDWriteFont_Release(font);
            ok(hr == S_OK, "Creating the mapped face %u in model %u returned %#lx.\n", i, model, hr);
            if (FAILED(hr))
                continue;
            hr = IDWriteFontFace_QueryInterface(base, &IID_IDWriteFontFace5, (void **)&mapped);
            IDWriteFontFace_Release(base);
            ok(hr == S_OK, "Querying the mapped face %u in model %u returned %#lx.\n", i, model, hr);
            if (SUCCEEDED(hr))
            {
                DWRITE_FONT_AXIS_VALUE values[32];
                unsigned int count = IDWriteFontFace5_GetFontAxisValueCount(mapped), j;

                hr = IDWriteFontFace5_GetFontAxisValues(mapped, values, ARRAYSIZE(values));
                ok(hr == S_OK && count <= ARRAYSIZE(values), "Reading mapped axes returned %#lx, count %u.\n", hr, count);
                if (SUCCEEDED(hr) && count <= ARRAYSIZE(values))
                {
                    for (j = 0; j < count && values[j].axisTag != DWRITE_FONT_AXIS_TAG_WEIGHT; ++j) {}
                    ok(j < count && values[j].value == (FLOAT)cases[i].weight,
                            "Mapped face %u in model %u returned the wrong weight coordinate.\n", i, model);
                }
                ok(IDWriteFontFace5_GetSimulations(mapped) == cases[i].simulations,
                        "Mapped face %u in model %u returned simulations %#x.\n",
                        i, model, IDWriteFontFace5_GetSimulations(mapped));
                IDWriteFontFace5_Release(mapped);
            }
        }
        for (i = 0; i < ARRAYSIZE(collections); ++i)
            if (collections[i])
                IDWriteFontCollection2_Release(collections[i]);
    }

done:
    for (i = 0; i < ARRAYSIZE(sets); ++i)
        if (sets[i])
            IDWriteFontSet_Release(sets[i]);
    for (i = 0; i < ARRAYSIZE(font_files); ++i)
        if (font_files[i])
            IDWriteFontFile_Release(font_files[i]);
    if (builder)
        IDWriteFontSetBuilder2_Release(builder);
}

static void test_collection_builder_family_names(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_PROPERTY names[] =
    {
        {DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME, L"Collection Typographic", L"en-us"},
        {DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME, L"Nom typographique", L"fr-fr"},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, L"Collection WSS", L"en-us"},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, L"Nom WSS", L"fr-fr"},
    };
    static const DWRITE_FONT_AXIS_VALUE axis = {DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f};
    const WCHAR *queries[] = {names[0].propertyValue, names[1].propertyValue, names[2].propertyValue,
            names[3].propertyValue, L"Cascadia Code", L"Missing builder family"};
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontFile *file;
    IDWriteFontSet *set;
    WCHAR path[MAX_PATH];
    unsigned int model, i;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"STATIC.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating the collection names builder returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating the collection names font file returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, DWRITE_FONT_SIMULATIONS_NONE, &axis, 1,
                NULL, 0, names, ARRAYSIZE(names));
        ok(hr == S_OK, "Adding explicit collection names returned %#lx.\n", hr);
        IDWriteFontFile_Release(file);
    }
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &set);
        ok(hr == S_OK, "Creating the collection names font set returned %#lx.\n", hr);
    }
    IDWriteFontSetBuilder2_Release(builder);
    if (FAILED(hr))
        return;

    for (model = DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC; model <= DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE; ++model)
    {
        IDWriteFontCollection2 *collection;

        hr = IDWriteFactory7_CreateFontCollectionFromFontSet(factory, set, model, &collection);
        ok(hr == S_OK, "Creating the collection with explicit names for model %u returned %#lx.\n", model, hr);
        if (FAILED(hr))
            continue;
        for (i = 0; i < ARRAYSIZE(queries); ++i)
        {
            IDWriteFontList2 *list;
            UINT32 index;
            BOOL exists;

            hr = IDWriteFontCollection2_FindFamilyName(collection, queries[i], &index, &exists);
            ok(hr == S_OK, "Finding family %u in model %u returned %#lx.\n", i, model, hr);
            if (SUCCEEDED(hr))
                ok(exists == (i < ARRAYSIZE(names) && i / 2 == model),
                        "Finding family %u in model %u reported exists %d.\n", i, model, exists);
            hr = IDWriteFontCollection2_GetMatchingFonts(collection, queries[i], NULL, 0, &list);
            ok(hr == S_OK, "Matching family %u in model %u returned %#lx.\n", i, model, hr);
            if (SUCCEEDED(hr))
            {
                ok(IDWriteFontList2_GetFontCount(list) == (i < ARRAYSIZE(names)),
                        "Matching family %u in model %u returned %u fonts.\n", i, model,
                        IDWriteFontList2_GetFontCount(list));
                IDWriteFontList2_Release(list);
            }
        }
        IDWriteFontCollection2_Release(collection);
    }
    IDWriteFontSet_Release(set);
}

static void check_collection_from_set_expiration(IDWriteFactory7 *factory, IDWriteFontSet *set, HANDLE expected)
{
    IDWriteFontCollection2 *base;
    IDWriteFontCollection3 *collection;
    HRESULT hr;

    hr = IDWriteFactory6_CreateFontCollectionFromFontSet((IDWriteFactory6 *)factory, set,
            DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &base);
    ok(hr == S_OK, "Creating a collection from the set returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontCollection2_QueryInterface(base, &IID_IDWriteFontCollection3, (void **)&collection);
    ok(hr == S_OK, "Querying the collection event interface returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IDWriteFontCollection3_GetExpirationEvent(collection) == expected,
                "The collection from the set has an unexpected expiration event.\n");
        IDWriteFontCollection3_Release(collection);
    }
    IDWriteFontCollection2_Release(base);
}

static void test_system_font_expiration(void)
{
    static const DWRITE_FONT_PROPERTY property =
    {
        DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME, L"Axis Metadata Sample", L"en-us",
    };
    static const UINT32 first_index[] = {0};
    IDWriteFontCollection3 *collection;
    IDWriteFontFamily2 *family;
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet2 *system_set;
    IDWriteFontSet1 *set;
    IDWriteFontSet *base;
    IDWriteFactory7 *factory;
    DWRITE_FONT_FAMILY_MODEL model;
    unsigned int i;
    HANDLE event;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory7, (IUnknown **)&factory);
    ok(hr == S_OK, "Creating the isolated factory returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_GetSystemFontSet(factory, FALSE, &system_set);
    ok(hr == S_OK, "Getting the local system set returned %#lx.\n", hr);
    if (FAILED(hr))
    {
        IDWriteFactory7_Release(factory);
        return;
    }

    event = IDWriteFontSet2_GetExpirationEvent(system_set);
    ok(event != NULL, "The system set has no expiration event.\n");
    if (event)
        ok(WaitForSingleObject(event, 0) == WAIT_TIMEOUT, "The current system set is already expired.\n");

    for (i = 0; i < SYSTEM_SET_COUNT; ++i)
    {
        hr = get_system_set(factory, i, TRUE, &set);
        ok(hr == S_OK, "Getting system set %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            check_font_set_expiration(set, event);
            IDWriteFontSet1_Release(set);
        }
    }
    hr = IDWriteFontSet2_GetFirstFontResources(system_set, &set);
    ok(hr == S_OK, "Getting the first resources returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        check_font_set_expiration(set, event);
        IDWriteFontSet1_Release(set);
    }
    hr = IDWriteFontSet_GetMatchingFonts((IDWriteFontSet *)system_set, &property, 1, &base);
    ok(hr == S_OK, "Filtering the system set returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        check_font_set_expiration((IDWriteFontSet1 *)base, event);
        IDWriteFontSet_Release(base);
    }
    if (IDWriteFontSet2_GetFontCount(system_set))
    {
        hr = IDWriteFontSet2_GetFilteredFonts__(system_set, first_index, ARRAYSIZE(first_index), &set);
        ok(hr == S_OK, "Filtering the system set by index returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            check_font_set_expiration(set, event);
            IDWriteFontSet1_Release(set);
        }
    }

    for (model = DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC; model <= DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE; ++model)
    {
        hr = IDWriteFactory7_GetSystemFontCollection(factory, FALSE, model, &collection);
        ok(hr == S_OK, "Getting collection for model %u returned %#lx.\n", model, hr);
        if (FAILED(hr))
            continue;
        ok(IDWriteFontCollection3_GetExpirationEvent(collection) == event,
                "Collection model %u has a different expiration event.\n", model);
        hr = IDWriteFontCollection3_GetFontSet(collection, &set);
        ok(hr == S_OK, "Getting the collection font set returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            check_font_set_expiration(set, event);
            IDWriteFontSet1_Release(set);
        }
        if (model == DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC && IDWriteFontCollection3_GetFontFamilyCount(collection))
        {
            hr = IDWriteFontCollection3_GetFontFamily(collection, 0, &family);
            ok(hr == S_OK, "Getting the first system font family returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                hr = IDWriteFontFamily2_GetFontSet(family, &set);
                ok(hr == S_OK, "Getting the font family set returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                {
                    check_font_set_expiration(set, event);
                    IDWriteFontSet1_Release(set);
                }
                IDWriteFontFamily2_Release(family);
            }
        }
        IDWriteFontCollection3_Release(collection);
    }

    check_collection_from_set_expiration(factory, (IDWriteFontSet *)system_set, event);
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Creating the custom font set builder returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSetBuilder2_AddFontSet(builder, (IDWriteFontSet *)system_set);
        ok(hr == S_OK, "Adding the system set to the builder returned %#lx.\n", hr);
        hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
        ok(hr == S_OK, "Creating a custom font set returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            check_font_set_expiration((IDWriteFontSet1 *)base, NULL);
            check_collection_from_set_expiration(factory, base, NULL);
            IDWriteFontSet_Release(base);
        }
        IDWriteFontSetBuilder2_Release(builder);
    }
    IDWriteFontSet2_Release(system_set);
    IDWriteFactory7_Release(factory);
}

static void check_per_user_font_source(IDWriteFontSet *set, UINT32 expected)
{
    static const DWRITE_FONT_PROPERTY property =
    {
        DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME, L"Axis Metadata Sample", L"en-us",
    };
    IDWriteFontSet3 *sources;
    IDWriteFontSet *matches;
    UINT32 count;
    HRESULT hr;

    hr = IDWriteFontSet_GetMatchingFonts(set, &property, 1, &matches);
    ok(hr == S_OK, "Matching the installed per-user font returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    count = IDWriteFontSet_GetFontCount(matches);
    ok(count == expected, "Expected %u installed per-user fonts, got %u.\n", expected, count);
    hr = IDWriteFontSet_QueryInterface(matches, &IID_IDWriteFontSet3, (void **)&sources);
    ok(hr == S_OK, "Getting source information returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        if (count)
            check_font_set_source(sources, 0, DWRITE_FONT_SOURCE_TYPE_PER_USER, TRUE);
        IDWriteFontSet3_Release(sources);
    }
    IDWriteFontSet_Release(matches);
}

static void check_per_user_collection_font(IDWriteFontCollection3 *collection, UINT32 expected)
{
    IDWriteFontSet1 *set;
    HRESULT hr;

    hr = IDWriteFontCollection3_GetFontSet(collection, &set);
    ok(hr == S_OK, "Getting the collection font set returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        check_per_user_font_source((IDWriteFontSet *)set, expected);
        IDWriteFontSet1_Release(set);
    }
}

static void test_per_user_system_font(IDWriteFactory7 *factory)
{
    IDWriteFontCollection3 *collection;
    IDWriteFontSet1 *set;
    DWRITE_FONT_FAMILY_MODEL model;
    unsigned int i;
    HRESULT hr;

    for (i = 0; i < SYSTEM_SET_COUNT; ++i)
    {
        hr = get_system_set(factory, i, TRUE, &set);
        ok(hr == S_OK, "Getting system set %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            check_per_user_font_source((IDWriteFontSet *)set, 1);
            IDWriteFontSet1_Release(set);
        }
    }
    for (model = DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC; model <= DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE; ++model)
    {
        hr = IDWriteFactory7_GetSystemFontCollection(factory, FALSE, model, &collection);
        ok(hr == S_OK, "Getting collection for model %u returned %#lx.\n", model, hr);
        if (FAILED(hr))
            continue;
        check_per_user_collection_font(collection, 1);
        IDWriteFontCollection3_Release(collection);
    }
}

static void test_per_user_font_refresh(IDWriteFactory7 *factory)
{
    IDWriteFontCollection3 *collections[2] = {0};
    IDWriteFontSet2 *sets[2] = {0};
    HANDLE events[2];
    unsigned int i;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(sets); ++i)
    {
        hr = IDWriteFactory7_GetSystemFontCollection(factory, FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC,
                &collections[i]);
        ok(hr == S_OK, "Getting system collection %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            break;
        hr = IDWriteFactory7_GetSystemFontSet(factory, FALSE, &sets[i]);
        ok(hr == S_OK, "Getting system font set %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            break;
        events[i] = IDWriteFontSet2_GetExpirationEvent(sets[i]);
        ok(events[i] != NULL, "The system font set has no expiration event.\n");
        ok(IDWriteFontCollection3_GetExpirationEvent(collections[i]) == events[i],
                "The collection and system set have different expiration events.\n");
        if (events[i])
            ok(WaitForSingleObject(events[i], 0) == WAIT_TIMEOUT, "The current system set is already expired.\n");
        check_per_user_collection_font(collections[i], i);
        check_per_user_font_source((IDWriteFontSet *)sets[i], i);
        if (!i)
        {
            trace("Per-user font installation baseline captured.\n");
            Sleep(115000);
            if (events[0])
                ok(WaitForSingleObject(events[0], 0) == WAIT_OBJECT_0,
                        "The old system set event was not signaled before re-query.\n");
        }
    }
    if (i == ARRAYSIZE(sets))
    {
        if (events[0] && events[1])
            ok(events[0] != events[1], "The replacement system set uses the old expiration event.\n");
        ok(!same_font_set((IUnknown *)sets[0], (IUnknown *)sets[1]), "The system set identity did not change.\n");
        ok(!same_font_set((IUnknown *)collections[0], (IUnknown *)collections[1]),
                "The system collection identity did not change.\n");
        check_per_user_collection_font(collections[0], 0);
        check_per_user_font_source((IDWriteFontSet *)sets[0], 0);
    }
    for (i = 0; i < ARRAYSIZE(sets); ++i)
    {
        if (sets[i])
            IDWriteFontSet2_Release(sets[i]);
        if (collections[i])
            IDWriteFontCollection3_Release(collections[i]);
    }
}

static void test_system_font_set_lifetime(IDWriteFactory7 *shared)
{
    static const enum system_font_set_kind isolated_kind[SYSTEM_SET_COUNT] =
    {
        SYSTEM_SET_LOCAL, SYSTEM_SET_LEGACY, SYSTEM_SET_LEGACY,
    };
    IDWriteFontSet1 *sets[SYSTEM_SET_COUNT] = {0}, *aliases[SYSTEM_SET_COUNT] = {0}, *other = NULL;
    UINT32 expected[SYSTEM_SET_COUNT], other_count, before, after;
    IDWriteFontFaceReference1 *reference;
    IDWriteFactory7 *factory;
    unsigned int i, j;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory7, (IUnknown **)&factory);
    ok(hr == S_OK, "Creating the isolated factory returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = get_system_set(shared, SYSTEM_SET_LOCAL, FALSE, &other);
    ok(hr == S_OK, "Getting the shared system set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    other_count = IDWriteFontSet1_GetFontCount(other);
    for (i = 0; i < SYSTEM_SET_COUNT; ++i)
    {
        hr = get_system_set(factory, i, FALSE, &sets[i]);
        ok(hr == S_OK, "Getting system set %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
        hr = get_system_set(factory, i, TRUE, &aliases[i]);
        ok(hr == S_OK, "Getting the alias for system set %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
        ok(same_font_set((IUnknown *)sets[i], (IUnknown *)aliases[i]),
                "Repeated queries for system set %u returned different objects.\n", i);
        for (j = 0; j < i; ++j)
            ok(same_font_set((IUnknown *)sets[i], (IUnknown *)sets[j]) == (isolated_kind[i] == isolated_kind[j]),
                    "Isolated system sets %u and %u have unexpected identity.\n", i, j);
        expected[i] = IDWriteFontSet1_GetFontCount(sets[i]);
        ok(expected[i] > 0, "System set %u is empty.\n", i);
    }
    ok(!same_font_set((IUnknown *)sets[SYSTEM_SET_LOCAL], (IUnknown *)other),
            "The isolated factory returned the shared system set.\n");
    for (i = 0; i < SYSTEM_SET_COUNT; ++i)
    {
        IDWriteFontSet1 *snapshot;

        before = expected[i];
        hr = IDWriteFontSet1_GetFirstFontResources(sets[i], &snapshot);
        ok(hr == S_OK, "Getting the first resources of system set %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
        after = IDWriteFontSet1_GetFontCount(sets[i]);
        ok(after <= before, "System set %u grew from %u to %u.\n", i, before, after);
        trace("System set %u selected %u first resources from %u fonts.\n", i, after, before);
        ok(!same_font_set((IUnknown *)sets[i], (IUnknown *)snapshot), "The result aliases system set %u.\n", i);
        ok(IDWriteFontSet1_GetFontCount(snapshot) == before, "The result lost its original %u entries.\n", before);
        IDWriteFontSet1_Release(snapshot);
        for (j = 0; j < SYSTEM_SET_COUNT; ++j)
        {
            if (isolated_kind[i] == isolated_kind[j])
                expected[j] = after;
            ok(IDWriteFontSet1_GetFontCount(aliases[j]) == expected[j],
                    "The alias for system set %u did not retain %u entries after selecting from %u.\n", j, expected[j], i);
        }
        if (i == SYSTEM_SET_LOCAL)
            check_system_collection_set(factory, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, sets[i], before);
    }
    ok(IDWriteFontSet1_GetFontCount(other) == other_count, "The shared set changed from %u entries.\n", other_count);
    for (i = 0; i < SYSTEM_SET_COUNT; ++i)
    {
        IDWriteFontSet1_Release(aliases[i]);
        aliases[i] = NULL;
        IDWriteFontSet1_Release(sets[i]);
        sets[i] = NULL;
    }
    for (i = 0; i < SYSTEM_SET_COUNT; ++i)
    {
        hr = get_system_set(factory, i, TRUE, &sets[i]);
        ok(hr == S_OK, "Reacquiring system set %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
            goto done;
        ok(IDWriteFontSet1_GetFontCount(sets[i]) == expected[i],
                "The reacquired system set %u did not retain %u entries.\n", i, expected[i]);
    }

    IDWriteFactory7_Release(factory);
    factory = NULL;
    hr = IDWriteFontSet1_GetFontFaceReference(sets[SYSTEM_SET_LOCAL], 0, &reference);
    ok(hr == S_OK, "Getting a font reference after releasing the factory returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
        IDWriteFontFaceReference1_Release(reference);

done:
    for (i = 0; i < SYSTEM_SET_COUNT; ++i)
    {
        if (sets[i])
            IDWriteFontSet1_Release(sets[i]);
        if (aliases[i])
            IDWriteFontSet1_Release(aliases[i]);
    }
    if (other)
        IDWriteFontSet1_Release(other);
    if (factory)
        IDWriteFactory7_Release(factory);
}

static void test_system_font_set_late_view(void)
{
    unsigned int legacy_first;

    for (legacy_first = 0; legacy_first < 2; ++legacy_first)
    {
        IDWriteFontSet1 *first = NULL, *second = NULL, *snapshot;
        UINT32 original, compact, expected;
        IDWriteFactory7 *factory;
        ULONG refcount;
        HRESULT hr;

        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory7, (IUnknown **)&factory);
        ok(hr == S_OK, "Creating a fresh factory returned %#lx.\n", hr);
        if (FAILED(hr))
            continue;

        hr = get_system_set(factory, legacy_first ? SYSTEM_SET_LEGACY : SYSTEM_SET_LOCAL, FALSE, &first);
        ok(hr == S_OK, "Getting the first system view returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            original = IDWriteFontSet1_GetFontCount(first);
            hr = IDWriteFontSet1_GetFirstFontResources(first, &snapshot);
            ok(hr == S_OK, "Selecting the first resources returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                compact = IDWriteFontSet1_GetFontCount(first);
                expected = legacy_first ? compact : original;
                IDWriteFontSet1_Release(snapshot);
                check_system_collection_set(factory, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, first, expected);
                check_system_collection_set(factory, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE, first, expected);
                hr = get_system_set(factory, legacy_first ? SYSTEM_SET_LOCAL : SYSTEM_SET_LEGACY, FALSE, &second);
                ok(hr == S_OK, "Getting the second system view returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                {
                    ok(!same_font_set((IUnknown *)first, (IUnknown *)second), "The system views share identity.\n");
                    ok(IDWriteFontSet1_GetFontCount(second) == expected,
                            "The second system view has %u fonts, expected %u with legacy first %u.\n",
                            IDWriteFontSet1_GetFontCount(second), expected, legacy_first);
                    IDWriteFontSet1_Release(second);
                }
            }
            IDWriteFontSet1_Release(first);
        }
        refcount = IDWriteFactory7_Release(factory);
        ok(!refcount, "Releasing the factory left %lu references.\n", refcount);
    }
}

static void check_font_property_inventory(IDWriteFontSet1 *set)
{
    static const WCHAR *const preferred[] = {L"", L"fr-fr", L"zz-ZZ;fr-fr", L"zz-ZZ,fr-fr"};
    static const WCHAR *const names[] = {L"Zulu name", L"Alpha name", L"Nom francais"};
    static const WCHAR *const locales[] = {L"en-us", L"en-us", L"fr-fr"};
    static const DWRITE_FONT_PROPERTY queries[] =
    {
        {DWRITE_FONT_PROPERTY_ID_FULL_NAME, L"ZULU NAME", L"de-de"},
        {DWRITE_FONT_PROPERTY_ID_FULL_NAME, L"Absent", NULL},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT, L"730", NULL},
    };
    static const UINT32 occurrences[] = {2, 0, 0};
    IDWriteStringList *strings;
    IDWriteLocalizedStrings *localized;
    WCHAR text[32] = {0};
    UINT32 i, count;
    HRESULT hr;

    hr = IDWriteFontSet1_GetPropertyValues__(set, DWRITE_FONT_PROPERTY_ID_FULL_NAME, &strings);
    ok(hr == S_OK && strings, "Getting full-name inventory returned %#lx.\n", hr);
    if (SUCCEEDED(hr) && strings)
    {
        ok(IDWriteStringList_GetCount(strings) == ARRAYSIZE(names), "Unexpected number of distinct names.\n");
        for (i = 0; i < ARRAYSIZE(names); ++i)
        {
            hr = IDWriteStringList_GetString(strings, i, text, ARRAYSIZE(text));
            ok(hr == S_OK && !lstrcmpW(text, names[i]), "Name %u returned %#lx and %ls.\n", i, hr, text);
            hr = IDWriteStringList_GetLocaleName(strings, i, text, ARRAYSIZE(text));
            ok(hr == S_OK && !lstrcmpW(text, locales[i]), "Locale %u returned %#lx and %ls.\n", i, hr, text);
        }
        text[0] = 0xcccc;
        hr = IDWriteStringList_GetString(strings, 0, text, 0);
        ok(hr == E_NOT_SUFFICIENT_BUFFER && text[0] == 0xcccc, "Zero capacity returned %#lx and %#x.\n", hr, text[0]);
        hr = IDWriteStringList_GetStringLength(strings, ARRAYSIZE(names), &count);
        ok(hr == E_FAIL && count == ~0u, "Reading length beyond inventory returned %#lx and %u.\n", hr, count);
        hr = IDWriteStringList_QueryInterface(strings, &IID_IDWriteLocalizedStrings, (void **)&localized);
        ok(hr == S_OK, "Querying localized strings returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(IDWriteLocalizedStrings_GetCount(localized) == ARRAYSIZE(names), "Unexpected localized inventory count.\n");
            IDWriteLocalizedStrings_Release(localized);
        }
        IDWriteStringList_Release(strings);
    }

    for (i = 0; i < ARRAYSIZE(preferred); ++i)
    {
        hr = IDWriteFontSet1_GetPropertyValues_(set, DWRITE_FONT_PROPERTY_ID_FULL_NAME, preferred[i], &strings);
        ok(hr == S_OK && strings, "Inventory with locale preference %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr) && strings)
        {
            ok(IDWriteStringList_GetCount(strings) == 1, "Unexpected result count for locale preference %u.\n", i);
            hr = IDWriteStringList_GetString(strings, 0, text, ARRAYSIZE(text));
            ok(hr == S_OK && !lstrcmpW(text, i ? names[2] : names[0]),
               "Locale preference %u returned %#lx and %ls.\n", i, hr, text);
            IDWriteStringList_Release(strings);
        }
    }

    hr = IDWriteFontSet1_GetPropertyValues__(set, DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, &strings);
    ok(hr == S_OK && strings, "Inventory of missing property returned %#lx.\n", hr);
    if (SUCCEEDED(hr) && strings)
    {
        ok(!IDWriteStringList_GetCount(strings), "Missing family property has values.\n");
        IDWriteStringList_Release(strings);
    }
    strings = (void *)0xdeadbeef;
    hr = IDWriteFontSet1_GetPropertyValues__(set, (DWRITE_FONT_PROPERTY_ID)0xff, &strings);
    ok(hr == E_INVALIDARG && !strings, "Invalid property returned %#lx and %p.\n", hr, strings);
    for (i = 0; i < ARRAYSIZE(queries); ++i)
    {
        hr = IDWriteFontSet1_GetPropertyOccurrenceCount(set, &queries[i], &count);
        ok(hr == S_OK && count == occurrences[i], "Occurrence query %u returned %#lx and %u.\n", i, hr, count);
    }
}

static void test_explicit_font_set_builder(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const DWRITE_FONT_PROPERTY props[] =
    {
        {DWRITE_FONT_PROPERTY_ID_FULL_NAME, L"Zulu name", L"en-us"},
        {DWRITE_FONT_PROPERTY_ID_FULL_NAME, L"Nom francais", L"fr-fr"},
        {DWRITE_FONT_PROPERTY_ID_FULL_NAME, L"Alpha name", L"en-us"},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT, L"730", L""},
        {DWRITE_FONT_PROPERTY_ID_STRETCH, L"3", L""},
        {DWRITE_FONT_PROPERTY_ID_STYLE, L"2", L""},
    };
    static const WCHAR *const names[] = {L"Zulu name", L"Alpha name", L"Nom francais"};
    static const WCHAR *const locales[] = {L"en-us", L"en-us", L"fr-fr"};
    static const DWRITE_FONT_AXIS_VALUE values[] =
    {
        {DWRITE_MAKE_OPENTYPE_TAG('D', 'C', 'B', 'A'), 65}, {DWRITE_FONT_AXIS_TAG_WEIGHT, 710},
    };
    static const DWRITE_FONT_AXIS_RANGE bounds[] =
    {
        {DWRITE_MAKE_OPENTYPE_TAG('D', 'C', 'B', 'A'), 20, 75},
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 500, 800},
        {DWRITE_FONT_AXIS_TAG_WIDTH, 75, 75},
        {DWRITE_FONT_AXIS_TAG_ITALIC, 1, 1},
        {DWRITE_FONT_AXIS_TAG_SLANT, -12, -12},
    };
    static const DWRITE_FONT_AXIS_RANGE reference_bounds[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 730, 730},
        {DWRITE_FONT_AXIS_TAG_WIDTH, 75, 75},
        {DWRITE_FONT_AXIS_TAG_ITALIC, 1, 1},
        {DWRITE_FONT_AXIS_TAG_SLANT, -12, -12},
    };
    static const DWRITE_FONT_AXIS_RANGE selected[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 710, 710}, {DWRITE_FONT_AXIS_TAG_ITALIC, 1, 1},
        {DWRITE_MAKE_OPENTYPE_TAG('D', 'C', 'B', 'A'), 65, 65},
    };
    static const UINT32 index[] = {0};
    IDWriteFontSetBuilder2 *builder = NULL, *aggregate = NULL;
    IDWriteFontSet *source = NULL, *base = NULL;
    IDWriteFontSet1 *set = NULL;
    IDWriteFontFile *file = NULL;
    IDWriteFontFaceReference *reference = NULL;
    IDWriteFontFaceReference1 *retrieved;
    IDWriteLocalizedStrings *strings;
    WCHAR path[MAX_PATH], text[32] = {0};
    UINT32 i;
    BOOL exists;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, L"VAR.TTF"))
        return;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating explicit font file returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "CreateFontSetBuilder returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IDWriteFontSetBuilder2_AddFont(builder, file, 0, DWRITE_FONT_SIMULATIONS_NONE, values, ARRAYSIZE(values),
            bounds, 2, props, ARRAYSIZE(props));
    ok(hr == S_OK, "Adding explicit font returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFactory7_CreateFontFaceReference_(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, &reference);
    ok(hr == S_OK, "Creating input reference returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontSetBuilder2_AddFontFaceReference_(builder, reference, props, ARRAYSIZE(props));
    ok(hr == S_OK, "Adding reference with properties returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &source);
    ok(hr == S_OK, "Creating source set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &aggregate);
    ok(hr == S_OK, "Creating aggregate builder returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontSetBuilder2_AddFontSet(aggregate, source);
    ok(hr == S_OK, "Appending font set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    IDWriteFontSet_Release(source);
    source = NULL;
    IDWriteFontSetBuilder2_Release(builder);
    builder = NULL;
    hr = IDWriteFontSetBuilder2_CreateFontSet(aggregate, &base);
    ok(hr == S_OK, "Creating aggregated font set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
    ok(hr == S_OK, "Querying aggregated font set returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    {
        IDWriteFontSet3 *source_set;

        hr = IDWriteFontSet1_QueryInterface(set, &IID_IDWriteFontSet3, (void **)&source_set);
        ok(hr == S_OK, "Querying custom font set source returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            check_font_set_source(source_set, 0, DWRITE_FONT_SOURCE_TYPE_UNKNOWN, TRUE);
            check_font_set_source(source_set, 2, DWRITE_FONT_SOURCE_TYPE_UNKNOWN, FALSE);
            IDWriteFontSet3_Release(source_set);
        }
    }

    ok(IDWriteFontSet1_GetFontCount(set) == 2, "Unexpected number of appended entries.\n");
    check_font_set_ranges(set, 0, bounds, ARRAYSIZE(bounds), FALSE);
    check_font_set_ranges(set, 1, reference_bounds, ARRAYSIZE(reference_bounds), FALSE);
    check_font_set_axis_selection(set, selected, 1, FALSE, index, ARRAYSIZE(index));
    check_font_set_axis_selection(set, selected + 1, 1, FALSE, NULL, 0);
    check_font_set_axis_selection(set, selected + 2, 1, FALSE, index, ARRAYSIZE(index));
    check_recreated_font_set_reference(factory, set, 0, FALSE);

    hr = IDWriteFontSet1_GetFontFaceReference(set, 0, &retrieved);
    ok(hr == S_OK, "Retrieving explicit reference returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        DWRITE_FONT_AXIS_VALUE actual[ARRAYSIZE(values)];

        ok(IDWriteFontFaceReference1_GetFontAxisValueCount(retrieved) == ARRAYSIZE(values),
           "Unexpected number of explicit coordinates.\n");
        hr = IDWriteFontFaceReference1_GetFontAxisValues(retrieved, actual, ARRAYSIZE(actual));
        ok(hr == S_OK, "Reading explicit coordinates returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            for (i = 0; i < ARRAYSIZE(values); ++i)
                ok(actual[i].axisTag == values[i].axisTag && actual[i].value == values[i].value,
                   "Unexpected explicit coordinate %u.\n", i);
        }
        IDWriteFontFaceReference1_Release(retrieved);
    }

    check_font_property_inventory(set);

    hr = IDWriteFontSet1_GetPropertyValues(set, 1, DWRITE_FONT_PROPERTY_ID_FULL_NAME, &exists, &strings);
    ok(hr == S_OK && exists, "Reading explicit full name returned %#lx, exists %d.\n", hr, exists);
    if (SUCCEEDED(hr) && exists)
    {
        ok(IDWriteLocalizedStrings_GetCount(strings) == ARRAYSIZE(names), "Unexpected localized name count.\n");
        for (i = 0; i < ARRAYSIZE(names); ++i)
        {
            hr = IDWriteLocalizedStrings_GetString(strings, i, text, ARRAYSIZE(text));
            ok(hr == S_OK && !lstrcmpW(text, names[i]), "Name %u returned %#lx and %ls.\n", i, hr, text);
            hr = IDWriteLocalizedStrings_GetLocaleName(strings, i, text, ARRAYSIZE(text));
            ok(hr == S_OK && !lstrcmpW(text, locales[i]), "Locale %u returned %#lx and %ls.\n", i, hr, text);
        }
        IDWriteLocalizedStrings_Release(strings);
    }

    hr = IDWriteFontSet1_GetPropertyValues(set, 1, DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME,
            &exists, &strings);
    ok(hr == S_OK && !exists && !strings, "Reading unspecified family returned %#lx, exists %d.\n", hr, exists);
    if (strings)
        IDWriteLocalizedStrings_Release(strings);

done:
    if (set)
        IDWriteFontSet1_Release(set);
    if (base)
        IDWriteFontSet_Release(base);
    if (source)
        IDWriteFontSet_Release(source);
    if (aggregate)
        IDWriteFontSetBuilder2_Release(aggregate);
    if (builder)
        IDWriteFontSetBuilder2_Release(builder);
    if (reference)
        IDWriteFontFaceReference_Release(reference);
    if (file)
        IDWriteFontFile_Release(file);
}

static void test_vector_glyph_image_data(IDWriteFactory7 *factory, const WCHAR *path, BOOL compressed, BOOL vertical,
        DWRITE_GLYPH_IMAGE_FORMATS vector_formats)
{
    static const UINT32 codepoints[] = {'A', '!', 'B'};
    static const UINT32 sizes[] = {0, 16, 2048};
    static const BYTE plain_signature[] = {'<', 's', 'v', 'g'};
    static const BYTE gzip_signature[] = {0x1f, 0x8b, 8, 0};
    const BYTE *signature = compressed ? gzip_signature : plain_signature;
    UINT32 image_size = compressed ? 179 : 241;
    IDWriteFontFaceReference1 *reference;
    DWRITE_GLYPH_IMAGE_FORMATS formats;
    UINT16 glyphs[ARRAYSIZE(codepoints)] = {0};
    UINT32 id = 0, i, j;
    IDWriteFontFace5 *face;
    IDWriteFontFile *file;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating vector fixture %ls returned %#lx.\n", path, hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating the vector font reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
    IDWriteFontFaceReference1_Release(reference);
    ok(hr == S_OK, "Creating the vector font face returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    formats = IDWriteFontFace5_GetGlyphImageFormats(face);
    if (vector_formats & DWRITE_GLYPH_IMAGE_FORMATS_COLR)
        formats &= ~DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE;
    ok(formats == (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | vector_formats),
       "Unexpected vector face formats %#x.\n", formats);
    hr = IDWriteFontFace5_GetGlyphIndices(face, codepoints, ARRAYSIZE(codepoints), glyphs);
    ok(hr == S_OK && glyphs[0] == 4 && glyphs[1] == 3 && glyphs[2] == 5,
       "Mapping vector fixture glyphs returned %#lx and %u, %u, %u.\n", hr, glyphs[0], glyphs[1], glyphs[2]);

    for (i = 0; i < ARRAYSIZE(glyphs); ++i)
    {
        BOOL has_image = i < 2 && (vector_formats & DWRITE_GLYPH_IMAGE_FORMATS_SVG);
        INT32 advance = !i ? 1000 : 0;
        INT32 top = vertical ? (!i ? -1935 : -90) : -1638;
        INT32 bottom = vertical ? (!i ? 565 : 2310) : 410;

        formats = DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE;
        hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[i], 16, 0, &formats);
        ok(hr == S_OK && formats == (has_image ? DWRITE_GLYPH_IMAGE_FORMATS_SVG : DWRITE_GLYPH_IMAGE_FORMATS_NONE),
           "SVG glyph %u returned %#lx, formats %#x.\n", glyphs[i], hr, formats);
        for (j = 0; j < ARRAYSIZE(sizes); ++j)
        {
            DWRITE_GLYPH_IMAGE_DATA data = {0};
            void *context = &data;

            hr = IDWriteFontFace5_GetGlyphImageData(face, glyphs[i], sizes[j],
                    DWRITE_GLYPH_IMAGE_FORMATS_SVG, &data, &context);
            ok(hr == S_OK && !context, "SVG glyph %u at %u ppem returned %#lx, context %p.\n",
               glyphs[i], sizes[j], hr, context);
            if (FAILED(hr))
                continue;
            if (!has_image)
            {
                ok(!data.imageData && !data.imageDataSize && !data.pixelsPerEm,
                   "SVG glyph %u outside the document returned data.\n", glyphs[i]);
            }
            else
            {
                ok(data.imageData && data.imageDataSize == image_size &&
                   !memcmp(data.imageData, signature, sizeof(plain_signature)),
                   "SVG glyph %u returned %u bytes.\n", glyphs[i], data.imageDataSize);
                ok(data.pixelsPerEm == 2048 && !data.pixelSize.width && !data.pixelSize.height,
                   "SVG glyph %u returned %u ppem and pixel size %ux%u.\n", glyphs[i],
                   data.pixelsPerEm, data.pixelSize.width, data.pixelSize.height);
                ok(!data.horizontalLeftOrigin.x && !data.horizontalLeftOrigin.y &&
                   data.horizontalRightOrigin.x == advance && !data.horizontalRightOrigin.y &&
                   data.verticalTopOrigin.x == advance / 2 && data.verticalTopOrigin.y == top &&
                   data.verticalBottomOrigin.x == advance / 2 && data.verticalBottomOrigin.y == bottom,
                   "SVG glyph %u returned unexpected origins.\n", glyphs[i]);
                if (!i && !j)
                    id = data.uniqueDataId;
                ok(data.uniqueDataId == id, "A shared SVG document returned ID %u, expected %u.\n",
                   data.uniqueDataId, id);
            }
            if (data.imageData)
                IDWriteFontFace5_ReleaseGlyphImageData(face, context);
        }
    }

    IDWriteFontFace5_Release(face);
}

static void test_sbix_png_glyph_data(IDWriteFactory7 *factory, const WCHAR *path, BOOL dual, BOOL vertical)
{
    static const UINT32 codepoints[] = {'A', '!', 'B'};
    static const UINT32 requests[] = {12, 36, 72};
    static const BYTE png_signature[] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    static const struct
    {
        UINT32 ppem, size, width, height;
        struct glyph_image_origins origins[2];
    } images[] =
    {
        {24, 78, 10, 12, {{{ 2,  8}, {14,  8}, { 6, -11}, { 6, 13}},
                          {{ 2,  8}, {14,  8}, { 6, -15}, { 6, 14}}}},
        {48, 92, 20, 25, {{{-4, 18}, {19, 18}, {12, -20}, {12, 28}},
                          {{-4, 18}, {19, 18}, {12, -27}, {12, 32}}}},
        {48, 92, 20, 25, {{{-4, 18}, {-4, 18}, { 0, -20}, { 0, 28}},
                          {{-4, 18}, {-4, 18}, { 0,  16}, { 0, 72}}}},
        {48, 79,  9, 18, {{{ 3, 24}, {51, 24}, {24, -14}, {24, 34}},
                          {{ 3, 24}, {51, 24}, {24,  10}, {24, 66}}}},
    };
    IDWriteFontFaceReference1 *reference;
    DWRITE_GLYPH_IMAGE_FORMATS formats;
    UINT32 ids[ARRAYSIZE(images)] = {0};
    BOOL seen[ARRAYSIZE(images)] = {0};
    UINT16 glyphs[ARRAYSIZE(codepoints)] = {0};
    IDWriteFontFace5 *face;
    IDWriteFontFile *file;
    unsigned int i, j;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating sbix fixture %ls returned %#lx.\n", path, hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating the sbix font reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
    IDWriteFontFaceReference1_Release(reference);
    ok(hr == S_OK, "Creating the sbix font face returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    formats = IDWriteFontFace5_GetGlyphImageFormats(face);
    ok(formats == (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_PNG),
       "Unexpected sbix face formats %#x.\n", formats);
    hr = IDWriteFontFace5_GetGlyphIndices(face, codepoints, ARRAYSIZE(codepoints), glyphs);
    ok(hr == S_OK && glyphs[0] == 4 && glyphs[1] == 3 && glyphs[2] == 5,
       "Mapping the sbix fixture glyphs returned %#lx and %u, %u, %u.\n", hr, glyphs[0], glyphs[1], glyphs[2]);
    for (i = 0; i < ARRAYSIZE(glyphs); ++i)
    {
        formats = DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE;
        hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[i], 24, 24, &formats);
        ok(hr == S_OK && formats == (i ? DWRITE_GLYPH_IMAGE_FORMATS_NONE : DWRITE_GLYPH_IMAGE_FORMATS_PNG),
           "sbix glyph %u at 24 ppem returned %#lx, formats %#x.\n", glyphs[i], hr, formats);
        hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[i], 48, 48, &formats);
        ok(hr == S_OK && formats == (dual ? DWRITE_GLYPH_IMAGE_FORMATS_PNG : DWRITE_GLYPH_IMAGE_FORMATS_NONE),
           "sbix glyph %u at 48 ppem returned %#lx, formats %#x.\n", glyphs[i], hr, formats);
        for (j = 0; j < ARRAYSIZE(requests); ++j)
        {
            DWRITE_GLYPH_IMAGE_DATA data = {0};
            void *context = &data;
            const struct glyph_image_origins *origins;
            unsigned int index;

            hr = IDWriteFontFace5_GetGlyphImageData(face, glyphs[i], requests[j],
                    DWRITE_GLYPH_IMAGE_FORMATS_PNG, &data, &context);
            ok(hr == S_OK && !context, "sbix glyph %u at %u ppem returned %#lx, context %p.\n",
               glyphs[i], requests[j], hr, context);
            if (FAILED(hr))
                continue;
            if (!dual && i)
            {
                ok(!data.imageData && !data.imageDataSize && !data.pixelsPerEm,
                   "sbix glyph %u outside the strike returned data.\n", glyphs[i]);
                continue;
            }

            index = i ? i + 1 : dual && j;
            origins = &images[index].origins[vertical];
            ok(data.imageData && data.imageDataSize == images[index].size &&
               !memcmp(data.imageData, png_signature, sizeof(png_signature)),
               "sbix glyph %u returned %u image bytes.\n", glyphs[i], data.imageDataSize);
            ok(data.pixelsPerEm == images[index].ppem &&
               data.pixelSize.width == images[index].width && data.pixelSize.height == images[index].height,
               "sbix glyph %u returned %u ppem and pixel size %ux%u.\n", glyphs[i],
               data.pixelsPerEm, data.pixelSize.width, data.pixelSize.height);
            ok(data.horizontalLeftOrigin.x == origins->left.x && data.horizontalLeftOrigin.y == origins->left.y &&
               data.horizontalRightOrigin.x == origins->right.x && data.horizontalRightOrigin.y == origins->right.y &&
               data.verticalTopOrigin.x == origins->top.x && data.verticalTopOrigin.y == origins->top.y &&
               data.verticalBottomOrigin.x == origins->bottom.x && data.verticalBottomOrigin.y == origins->bottom.y,
               "sbix glyph %u at %u ppem returned unexpected origins.\n", glyphs[i], requests[j]);
            if (!seen[index])
                ids[index] = data.uniqueDataId;
            ok(data.uniqueDataId == ids[index], "sbix glyph %u changed its image ID at %u ppem.\n",
               glyphs[i], requests[j]);
            seen[index] = TRUE;
            if (data.imageData)
                IDWriteFontFace5_ReleaseGlyphImageData(face, context);
        }
    }
    if (dual && seen[1] && seen[2] && seen[3])
    {
        ok(ids[1] == ids[2], "A duplicate sbix glyph changed the image ID.\n");
        ok(ids[0] != ids[1] && ids[1] != ids[3], "Distinct sbix records shared the image ID.\n");
    }
    IDWriteFontFace5_Release(face);
}

static void test_sbix_encoded_glyph_data(IDWriteFactory7 *factory, const WCHAR *path, BOOL dual, BOOL jpeg)
{
    static const UINT32 codepoints[] = {'A', '!', 'B'};
    static const UINT32 requests[] = {12, 36, 72};
    static const BYTE little_endian[] = {'I', 'I', 42, 0}, big_endian[] = {'M', 'M', 0, 42};
    static const BYTE jpeg_signature[] = {0xff, 0xd8, 0xff, 0xe0};
    static const struct sbix_encoded_image
    {
        UINT32 size, width, height;
        BOOL big_endian;
        struct glyph_image_origins origins;
    } tiff_images[2][3] =
    {
        {
            {265, 11, 13, FALSE, {{ 2,  9}, {14,  9}, { 6, -10}, { 6, 14}}},
            {265, 11, 13, FALSE, {{ 2,  9}, { 2,  9}, { 0, -10}, { 0, 14}}},
            {343, 13, 17, TRUE,  {{ 3, 23}, {27, 23}, {12,   4}, {12, 28}}},
        },
        {
            {647, 21, 25, TRUE,  {{-4, 18}, {19, 18}, {12, -20}, {12, 28}}},
            {647, 21, 25, TRUE,  {{-4, 18}, {-4, 18}, { 0, -20}, { 0, 28}}},
            {284,  9, 18, FALSE, {{ 3, 24}, {51, 24}, {24, -14}, {24, 34}}},
        },
    };
    static const struct sbix_encoded_image jpeg_images[2][3] =
    {
        {
            {0}, {0},
            {227, 16, 18, FALSE, {{ 3, 24}, {27, 24}, {12,   5}, {12, 29}}},
        },
        {
            {227, 16, 18, FALSE, {{-4, 11}, {19, 11}, {12, -27}, {12, 21}}},
            {227, 16, 18, FALSE, {{-4, 11}, {-4, 11}, { 0, -27}, { 0, 21}}},
            {0},
        },
    };
    DWRITE_GLYPH_IMAGE_FORMATS encoded_format = jpeg ? DWRITE_GLYPH_IMAGE_FORMATS_JPEG : DWRITE_GLYPH_IMAGE_FORMATS_TIFF;
    IDWriteFontFaceReference1 *reference;
    DWRITE_GLYPH_IMAGE_FORMATS formats;
    UINT32 ids[ARRAYSIZE(codepoints)] = {0};
    BOOL seen[ARRAYSIZE(codepoints)] = {0};
    UINT16 glyphs[ARRAYSIZE(codepoints)] = {0};
    IDWriteFontFace5 *face;
    IDWriteFontFile *file;
    unsigned int i, j;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating sbix bitmap fixture %ls returned %#lx.\n", path, hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating the bitmap font reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
    IDWriteFontFaceReference1_Release(reference);
    ok(hr == S_OK, "Creating the bitmap font face returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    formats = IDWriteFontFace5_GetGlyphImageFormats(face);
    ok(formats == (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | encoded_format |
       (dual ? DWRITE_GLYPH_IMAGE_FORMATS_PNG : DWRITE_GLYPH_IMAGE_FORMATS_NONE)),
       "Unexpected bitmap face formats %#x.\n", formats);
    hr = IDWriteFontFace5_GetGlyphIndices(face, codepoints, ARRAYSIZE(codepoints), glyphs);
    ok(hr == S_OK && glyphs[0] == 4 && glyphs[1] == 3 && glyphs[2] == 5,
       "Mapping bitmap fixture glyphs returned %#lx and %u, %u, %u.\n", hr, glyphs[0], glyphs[1], glyphs[2]);

    for (i = 0; i < ARRAYSIZE(glyphs); ++i)
    {
        const struct sbix_encoded_image *image = jpeg ? &jpeg_images[dual][i] : &tiff_images[dual][i];
        const struct glyph_image_origins *origins = &image->origins;
        const BYTE *signature = jpeg ? jpeg_signature : (image->big_endian ? big_endian : little_endian);
        DWRITE_GLYPH_IMAGE_FORMATS expected = image->size ? encoded_format : DWRITE_GLYPH_IMAGE_FORMATS_NONE;
        BOOL has_png = dual && !i;
        DWRITE_GLYPH_IMAGE_DATA png = {0};
        void *png_context = NULL;

        formats = DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE;
        hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[i], 24, 24, &formats);
        ok(hr == S_OK && formats == (dual ? (has_png ? DWRITE_GLYPH_IMAGE_FORMATS_PNG :
           DWRITE_GLYPH_IMAGE_FORMATS_NONE) : expected),
           "Bitmap glyph %u at 24 ppem returned %#lx, formats %#x.\n", glyphs[i], hr, formats);
        hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[i], 48, 48, &formats);
        ok(hr == S_OK && formats == (dual ? expected : DWRITE_GLYPH_IMAGE_FORMATS_NONE),
           "Bitmap glyph %u at 48 ppem returned %#lx, formats %#x.\n", glyphs[i], hr, formats);
        hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[i], 24, 48, &formats);
        ok(hr == S_OK && formats == (expected |
           (has_png ? DWRITE_GLYPH_IMAGE_FORMATS_PNG : DWRITE_GLYPH_IMAGE_FORMATS_NONE)),
           "Bitmap glyph %u from 24 to 48 ppem returned %#lx, formats %#x.\n", glyphs[i], hr, formats);

        for (j = 0; j < ARRAYSIZE(requests); ++j)
        {
            DWRITE_GLYPH_IMAGE_DATA data = {0};
            void *context = &data;

            hr = IDWriteFontFace5_GetGlyphImageData(face, glyphs[i], requests[j],
                    encoded_format, &data, &context);
            ok(hr == S_OK && !context, "Bitmap glyph %u at %u ppem returned %#lx, context %p.\n",
               glyphs[i], requests[j], hr, context);
            if (FAILED(hr))
                continue;
            if (!image->size)
            {
                ok(!data.imageData && !data.imageDataSize && !data.pixelsPerEm,
                   "Bitmap glyph %u outside the strike returned data.\n", glyphs[i]);
                continue;
            }
            ok(data.imageData && data.imageDataSize == image->size &&
               !memcmp(data.imageData, signature, sizeof(little_endian)),
               "Bitmap glyph %u returned %u image bytes.\n", glyphs[i], data.imageDataSize);
            ok(data.pixelsPerEm == (dual ? 48 : 24) && data.pixelSize.width == image->width &&
               data.pixelSize.height == image->height,
               "Bitmap glyph %u returned %u ppem and pixel size %ux%u.\n", glyphs[i],
               data.pixelsPerEm, data.pixelSize.width, data.pixelSize.height);
            ok(data.horizontalLeftOrigin.x == origins->left.x && data.horizontalLeftOrigin.y == origins->left.y &&
               data.horizontalRightOrigin.x == origins->right.x && data.horizontalRightOrigin.y == origins->right.y &&
               data.verticalTopOrigin.x == origins->top.x && data.verticalTopOrigin.y == origins->top.y &&
               data.verticalBottomOrigin.x == origins->bottom.x && data.verticalBottomOrigin.y == origins->bottom.y,
               "Bitmap glyph %u at %u ppem returned unexpected origins.\n", glyphs[i], requests[j]);
            if (!seen[i])
                ids[i] = data.uniqueDataId;
            ok(data.uniqueDataId == ids[i], "Bitmap glyph %u changed its image ID at %u ppem.\n",
               glyphs[i], requests[j]);
            seen[i] = TRUE;
            if (data.imageData)
                IDWriteFontFace5_ReleaseGlyphImageData(face, context);
        }

        hr = IDWriteFontFace5_GetGlyphImageData(face, glyphs[i], 36, DWRITE_GLYPH_IMAGE_FORMATS_PNG, &png, &png_context);
        ok(hr == S_OK && !png_context, "Requesting PNG for bitmap glyph %u returned %#lx, context %p.\n",
           glyphs[i], hr, png_context);
        ok(has_png ? png.imageData != NULL && png.pixelsPerEm == 24 : !png.imageData && !png.imageDataSize,
           "Glyph %u selected %u ppem and %u PNG bytes.\n", glyphs[i], png.pixelsPerEm, png.imageDataSize);
        if (png.imageData)
            IDWriteFontFace5_ReleaseGlyphImageData(face, png_context);
    }
    if (seen[0] && seen[1])
        ok(ids[0] == ids[1], "A duplicate bitmap glyph changed the image ID.\n");
    if (seen[0] && seen[2])
        ok(ids[0] != ids[2], "Distinct bitmap records shared the image ID.\n");
    IDWriteFontFace5_Release(face);
}

static void test_mixed_glyph_image_formats(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const struct glyph_image_origins cbdt_svg_origins = {{0, 0}, {2550, 0}, {1275, 0}, {1275, 2500}};
    static const struct
    {
        const WCHAR *filename;
        UINT32 ppem[2];
        UINT32 codepoints[3];
        DWRITE_GLYPH_IMAGE_FORMATS formats;
        struct
        {
            DWRITE_GLYPH_IMAGE_FORMATS vector, first_bitmap, last_bitmap;
        } glyph[3];
        const struct glyph_image_origins *svg_origins;
    } fixtures[] =
    {
        {L"MIXPNG.TTF", {24, 48}, {'A', '!', 'B'}, DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_SVG,
         {{DWRITE_GLYPH_IMAGE_FORMATS_SVG, DWRITE_GLYPH_IMAGE_FORMATS_PNG, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
          {DWRITE_GLYPH_IMAGE_FORMATS_SVG, DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
          {DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_GLYPH_IMAGE_FORMATS_PNG}}, NULL},
        {L"MIXTIFF.TTF", {24, 48}, {'A', '!', 'B'},
         DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF | DWRITE_GLYPH_IMAGE_FORMATS_SVG,
         {{DWRITE_GLYPH_IMAGE_FORMATS_SVG, DWRITE_GLYPH_IMAGE_FORMATS_PNG, DWRITE_GLYPH_IMAGE_FORMATS_TIFF},
          {DWRITE_GLYPH_IMAGE_FORMATS_SVG, DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_GLYPH_IMAGE_FORMATS_TIFF},
          {DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_GLYPH_IMAGE_FORMATS_TIFF}}, NULL},
        {L"CBDTSVG.TTF", {109, 110}, {0x1f600, 0x2764, 'A'}, DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_SVG,
         {{DWRITE_GLYPH_IMAGE_FORMATS_SVG, DWRITE_GLYPH_IMAGE_FORMATS_PNG, DWRITE_GLYPH_IMAGE_FORMATS_NONE},
          {DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_GLYPH_IMAGE_FORMATS_PNG, DWRITE_GLYPH_IMAGE_FORMATS_NONE},
          {DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_GLYPH_IMAGE_FORMATS_NONE}}, &cbdt_svg_origins},
    };
    unsigned int i, j, k;

    for (i = 0; i < ARRAYSIZE(fixtures); ++i)
    {
        const UINT32 first = fixtures[i].ppem[0], last = fixtures[i].ppem[1];
        const UINT32 ranges[][2] = {{0, 0}, {first, first}, {last, last}, {first, last}, {last, first}};
        UINT16 glyphs[ARRAYSIZE(fixtures[i].codepoints)] = {0};
        IDWriteFontFaceReference1 *reference;
        DWRITE_GLYPH_IMAGE_FORMATS formats;
        WCHAR path[MAX_PATH];
        IDWriteFontFace5 *face;
        IDWriteFontFile *file;
        HRESULT hr;

        if (!make_font_path(path, ARRAYSIZE(path), directory, fixtures[i].filename))
            continue;

        hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
        ok(hr == S_OK, "Creating mixed image fixture %ls returned %#lx.\n", path, hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
        IDWriteFontFile_Release(file);
        ok(hr == S_OK, "Creating the mixed image reference returned %#lx.\n", hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
        IDWriteFontFaceReference1_Release(reference);
        ok(hr == S_OK, "Creating the mixed image face returned %#lx.\n", hr);
        if (FAILED(hr))
            continue;

        formats = IDWriteFontFace5_GetGlyphImageFormats(face);
        ok(formats == (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | fixtures[i].formats),
           "Unexpected mixed face formats %#x.\n", formats);
        hr = IDWriteFontFace5_GetGlyphIndices(face, fixtures[i].codepoints, ARRAYSIZE(glyphs), glyphs);
        ok(hr == S_OK && glyphs[0] && glyphs[1], "Mapping mixed image glyphs returned %#lx.\n", hr);
        for (j = 0; j < ARRAYSIZE(glyphs); ++j)
        {
            DWRITE_GLYPH_IMAGE_FORMATS vector = fixtures[i].glyph[j].vector;
            DWRITE_GLYPH_IMAGE_FORMATS first_bitmap = fixtures[i].glyph[j].first_bitmap;
            DWRITE_GLYPH_IMAGE_FORMATS last_bitmap = fixtures[i].glyph[j].last_bitmap;
            const DWRITE_GLYPH_IMAGE_FORMATS expected[] = {vector, vector | first_bitmap, vector | last_bitmap,
                    vector | first_bitmap | last_bitmap, vector};

            for (k = 0; k < ARRAYSIZE(ranges); ++k)
            {
                formats = DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE;
                hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[j], ranges[k][0], ranges[k][1], &formats);
                ok(hr == S_OK && formats == expected[k],
                   "Glyph %u of %ls at %u to %u ppem returned %#lx and %#x, expected %#x.\n",
                   glyphs[j], fixtures[i].filename, ranges[k][0], ranges[k][1], hr, formats, expected[k]);
            }
        }
        if (fixtures[i].svg_origins)
        {
            const struct glyph_image_origins *origins = fixtures[i].svg_origins;
            DWRITE_GLYPH_IMAGE_DATA data = {0};
            void *context = NULL;

            hr = IDWriteFontFace5_GetGlyphImageData(face, glyphs[0], first, DWRITE_GLYPH_IMAGE_FORMATS_SVG,
                    &data, &context);
            ok(hr == S_OK && !context, "Retrieving the mixed SVG image returned %#lx, context %p.\n", hr, context);
            ok(data.imageData && data.imageDataSize == 123 && data.pixelsPerEm == 2048,
               "The mixed SVG image has %u bytes and %u ppem.\n", data.imageDataSize, data.pixelsPerEm);
            ok(data.horizontalLeftOrigin.x == origins->left.x && data.horizontalLeftOrigin.y == origins->left.y &&
               data.horizontalRightOrigin.x == origins->right.x && data.horizontalRightOrigin.y == origins->right.y &&
               data.verticalTopOrigin.x == origins->top.x && data.verticalTopOrigin.y == origins->top.y &&
               data.verticalBottomOrigin.x == origins->bottom.x && data.verticalBottomOrigin.y == origins->bottom.y,
               "The mixed SVG image returned unexpected origins.\n");
            if (data.imageData)
                IDWriteFontFace5_ReleaseGlyphImageData(face, context);
        }
        IDWriteFontFace5_Release(face);
    }
}

static void test_dual_bitmap_glyph_images(IDWriteFactory7 *factory, const WCHAR *path, BOOL tied)
{
    static const DWRITE_GLYPH_IMAGE_FORMATS png = DWRITE_GLYPH_IMAGE_FORMATS_PNG;
    static const DWRITE_GLYPH_IMAGE_FORMATS tiff = DWRITE_GLYPH_IMAGE_FORMATS_TIFF;
    static const UINT32 codepoints[] = {0x1f600, 0x2764, 'A'};
    static const struct
    {
        UINT32 glyph, first, last;
        DWRITE_GLYPH_IMAGE_FORMATS formats;
    } queries[] =
    {
        {0, 24, 24, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
        {0, 48, 48, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
        {0, 109, 109, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
        {1, 24, 24, DWRITE_GLYPH_IMAGE_FORMATS_TIFF},
        {1, 24, 109, DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF},
        {1, 109, 109, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
        {2, 24, 109, DWRITE_GLYPH_IMAGE_FORMATS_NONE},
    };
    static const struct dual_bitmap_image
    {
        UINT32 glyph, request, ppem, size, width, height;
        DWRITE_GLYPH_IMAGE_FORMATS format;
    } images[] =
    {
        {0, 24, 24, 78, 10, 12, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
        {0, 80, 109, 3390, 136, 128, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
        {0, 109, 109, 3390, 136, 128, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
        {0, 200, 109, 3390, 136, 128, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
        {1, 24, 109, 1145, 136, 128, DWRITE_GLYPH_IMAGE_FORMATS_PNG},
        {1, 109, 24, 445, 19, 17, DWRITE_GLYPH_IMAGE_FORMATS_TIFF},
    };
    static const struct dual_bitmap_image shared_strike = {0, 109, 109, 87, 20, 18, DWRITE_GLYPH_IMAGE_FORMATS_PNG};
    static const BYTE png_signature[] = {0x89, 'P', 'N', 'G'}, tiff_signature[] = {'I', 'I', 42, 0};
    IDWriteFontFaceReference1 *reference;
    UINT16 glyphs[ARRAYSIZE(codepoints)] = {0};
    DWRITE_GLYPH_IMAGE_FORMATS formats;
    IDWriteFontFace5 *face;
    IDWriteFontFile *file;
    unsigned int i;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating dual bitmap fixture %ls returned %#lx.\n", path, hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating the dual bitmap font reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
    IDWriteFontFaceReference1_Release(reference);
    ok(hr == S_OK, "Creating the dual bitmap font face returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    formats = IDWriteFontFace5_GetGlyphImageFormats(face);
    ok(formats == (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | png | tiff), "Unexpected dual bitmap face formats %#x.\n", formats);
    hr = IDWriteFontFace5_GetGlyphIndices(face, codepoints, ARRAYSIZE(codepoints), glyphs);
    ok(hr == S_OK && glyphs[0] == 883 && glyphs[1] == 168 && !glyphs[2],
       "Mapping dual bitmap fixture glyphs returned %#lx and %u, %u, %u.\n", hr, glyphs[0], glyphs[1], glyphs[2]);

    for (i = 0; i < ARRAYSIZE(queries); ++i)
    {
        DWRITE_GLYPH_IMAGE_FORMATS expected = tied && queries[i].first == 48 ?
                DWRITE_GLYPH_IMAGE_FORMATS_NONE : queries[i].formats;

        formats = DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE;
        hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[queries[i].glyph], queries[i].first, queries[i].last, &formats);
        ok(hr == S_OK && formats == expected, "Query %u returned %#lx and %#x, expected %#x.\n",
           i, hr, formats, expected);
    }
    for (i = 0; i < ARRAYSIZE(images); ++i)
    {
        const struct dual_bitmap_image *expected = &images[i];
        const BYTE *signature = images[i].format == png ? png_signature : tiff_signature;
        DWRITE_GLYPH_IMAGE_DATA data = {0};
        void *context = NULL;

        if (tied && !images[i].glyph && (images[i].request == 80 || images[i].request == 109))
            expected = &shared_strike;

        hr = IDWriteFontFace5_GetGlyphImageData(face, glyphs[images[i].glyph], images[i].request, images[i].format,
                &data, &context);
        ok(hr == S_OK && data.imageData && data.imageDataSize == expected->size &&
           !memcmp(data.imageData, signature, sizeof(png_signature)),
           "Image %u returned %#lx, data %p and %u bytes.\n", i, hr, data.imageData, data.imageDataSize);
        ok(data.pixelsPerEm == expected->ppem && data.pixelSize.width == expected->width &&
           data.pixelSize.height == expected->height,
           "Image %u returned %u ppem and %ux%u pixels.\n", i, data.pixelsPerEm,
           data.pixelSize.width, data.pixelSize.height);
        if (data.imageData)
            IDWriteFontFace5_ReleaseGlyphImageData(face, context);
    }
    IDWriteFontFace5_Release(face);
}

static void test_cbdt_bgra_glyph_images(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const struct
    {
        const WCHAR *filename;
        BOOL big;
    } fixtures[] =
    {
        {L"BGRA1.TTF", FALSE},
        {L"BGRA2.TTF", FALSE},
        {L"BGRA5.TTF", TRUE},
        {L"BGRA6.TTF", TRUE},
        {L"BGRA7.TTF", TRUE},
    };
    static const struct glyph_image_origins small_origins = {{1, 4}, {6, 4}, {4, -9}, {4, 7}};
    static const struct glyph_image_origins big_origins = {{1, 4}, {6, 4}, {2, -3}, {2, 6}};
    static const DWRITE_GLYPH_IMAGE_FORMATS bgra = DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8;
    static const UINT32 codepoints[] = {'A', '!', 'B'};
    static const UINT32 sizes[] = {12, 16, 24};
    static const BYTE pixels[] = {48, 12, 80, 128, 20, 30, 60, 96};
    unsigned int i, j;

    for (i = 0; i < ARRAYSIZE(fixtures); ++i)
    {
        const struct glyph_image_origins *origins = fixtures[i].big ? &big_origins : &small_origins;
        IDWriteFontFaceReference1 *reference;
        UINT16 glyphs[ARRAYSIZE(codepoints)] = {0};
        DWRITE_GLYPH_IMAGE_FORMATS formats;
        IDWriteFontFace5 *face;
        IDWriteFontFile *file;
        WCHAR path[MAX_PATH];
        HRESULT hr;

        if (!make_font_path(path, ARRAYSIZE(path), directory, fixtures[i].filename))
            continue;

        hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
        ok(hr == S_OK, "Creating BGRA fixture %ls returned %#lx.\n", path, hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
        IDWriteFontFile_Release(file);
        ok(hr == S_OK, "Creating the BGRA font reference returned %#lx.\n", hr);
        if (FAILED(hr))
            continue;
        hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
        IDWriteFontFaceReference1_Release(reference);
        ok(hr == S_OK, "Creating the BGRA font face returned %#lx.\n", hr);
        if (FAILED(hr))
            continue;

        formats = IDWriteFontFace5_GetGlyphImageFormats(face);
        ok(formats == (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | bgra), "Unexpected BGRA face formats %#x.\n", formats);
        hr = IDWriteFontFace5_GetGlyphIndices(face, codepoints, ARRAYSIZE(codepoints), glyphs);
        ok(hr == S_OK && glyphs[0] == 4 && glyphs[1] == 3 && glyphs[2] == 5,
           "Mapping BGRA fixture glyphs returned %#lx and %u, %u, %u.\n", hr, glyphs[0], glyphs[1], glyphs[2]);
        for (j = 0; j < ARRAYSIZE(glyphs); ++j)
        {
            hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[j], 16, 16, &formats);
            ok(hr == S_OK && formats == (j == 1 ? DWRITE_GLYPH_IMAGE_FORMATS_NONE : bgra),
               "BGRA glyph %u returned %#lx and %#x.\n", glyphs[j], hr, formats);
        }
        hr = IDWriteFontFace5_GetGlyphImageFormats_(face, glyphs[0], 12, 12, &formats);
        ok(hr == S_OK && formats == DWRITE_GLYPH_IMAGE_FORMATS_NONE,
           "The BGRA glyph query at 12 ppem returned %#lx and %#x.\n", hr, formats);

        for (j = 0; j < ARRAYSIZE(sizes); ++j)
        {
            DWRITE_GLYPH_IMAGE_DATA data = {0};
            void *context = NULL;

            hr = IDWriteFontFace5_GetGlyphImageData(face, glyphs[0], sizes[j], bgra, &data, &context);
            ok(hr == S_OK && data.imageData && data.imageDataSize == 60 && !memcmp(data.imageData, pixels, sizeof(pixels)),
               "BGRA image at %u ppem returned %#lx, data %p and %u bytes.\n", sizes[j], hr,
               data.imageData, data.imageDataSize);
            ok(data.pixelsPerEm == 16 && data.pixelSize.width == 3 && data.pixelSize.height == 5,
               "BGRA image returned %u ppem and %ux%u pixels.\n", data.pixelsPerEm, data.pixelSize.width, data.pixelSize.height);
            ok(data.horizontalLeftOrigin.x == origins->left.x && data.horizontalLeftOrigin.y == origins->left.y &&
               data.horizontalRightOrigin.x == origins->right.x && data.horizontalRightOrigin.y == origins->right.y &&
               data.verticalTopOrigin.x == origins->top.x && data.verticalTopOrigin.y == origins->top.y &&
               data.verticalBottomOrigin.x == origins->bottom.x && data.verticalBottomOrigin.y == origins->bottom.y,
               "The BGRA image at %u ppem returned unexpected origins.\n", sizes[j]);
            if (data.imageData)
                IDWriteFontFace5_ReleaseGlyphImageData(face, context);
        }
        IDWriteFontFace5_Release(face);
    }
}

static void test_font_set_ranges(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const WCHAR *const filenames[] = {L"STATIC.TTF", L"BOLD.TTF", L"ITALIC.TTF", L"VAR.TTF"};
    static const DWRITE_FONT_AXIS_RANGE regular[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 400, 400},
        {DWRITE_FONT_AXIS_TAG_WIDTH, 100, 100},
        {DWRITE_FONT_AXIS_TAG_ITALIC, 0, 0},
        {DWRITE_FONT_AXIS_TAG_SLANT, 0, 0},
    };
    static const DWRITE_FONT_AXIS_RANGE variable[] =
    {
        {DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, 8, 144},
        {DWRITE_FONT_AXIS_TAG_WEIGHT, 100, 1000},
        {DWRITE_MAKE_OPENTYPE_TAG('G','R','A','D'), -200, 150},
        {DWRITE_FONT_AXIS_TAG_WIDTH, 25, 151},
        {DWRITE_FONT_AXIS_TAG_SLANT, -10, 0},
        {DWRITE_MAKE_OPENTYPE_TAG('X','O','P','Q'), 27, 175},
        {DWRITE_MAKE_OPENTYPE_TAG('Y','O','P','Q'), 25, 135},
        {DWRITE_MAKE_OPENTYPE_TAG('X','T','R','A'), 323, 603},
        {DWRITE_MAKE_OPENTYPE_TAG('Y','T','U','C'), 528, 760},
        {DWRITE_MAKE_OPENTYPE_TAG('Y','T','L','C'), 416, 570},
        {DWRITE_MAKE_OPENTYPE_TAG('Y','T','A','S'), 649, 854},
        {DWRITE_MAKE_OPENTYPE_TAG('Y','T','D','E'), -305, -98},
        {DWRITE_MAKE_OPENTYPE_TAG('Y','T','F','I'), 560, 788},
        {DWRITE_FONT_AXIS_TAG_ITALIC, 0, 0},
    };
    DWRITE_FONT_AXIS_RANGE combined[ARRAYSIZE(variable)];
    IDWriteFontSetBuilder2 *builder;
    IDWriteFontSet *base;
    IDWriteFontSet1 *set;
    unsigned int i;
    HRESULT hr;

    hr = IDWriteFactory7_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "CreateFontSetBuilder returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
    ok(hr == S_OK, "Creating the empty font set returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
        ok(hr == S_OK, "QueryInterface for the empty font set returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            check_font_set_ranges(set, ~0u, NULL, 0, FALSE);
            check_font_set_ranges(set, 0, NULL, 0, TRUE);
            IDWriteFontSet1_Release(set);
        }
        IDWriteFontSet_Release(base);
    }
    if (directory)
    {
        for (i = 0; i < ARRAYSIZE(filenames); ++i)
        {
            WCHAR path[MAX_PATH];
            IDWriteFontFaceReference *reference;
            IDWriteFontFile *file;

            if (!make_font_path(path, ARRAYSIZE(path), directory, filenames[i]))
                break;
            hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
            ok(hr == S_OK, "Creating a file reference for %ls returned %#lx.\n", path, hr);
            if (FAILED(hr))
                break;
            hr = IDWriteFactory7_CreateFontFaceReference_(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, &reference);
            IDWriteFontFile_Release(file);
            ok(hr == S_OK, "Creating a face reference for %ls returned %#lx.\n", path, hr);
            if (FAILED(hr))
                break;
            hr = IDWriteFontSetBuilder2_AddFontFaceReference(builder, reference);
            IDWriteFontFaceReference_Release(reference);
            ok(hr == S_OK, "Adding %ls to the font set returned %#lx.\n", path, hr);
            if (FAILED(hr))
                break;
        }
        if (i == ARRAYSIZE(filenames))
        {
            hr = IDWriteFontSetBuilder2_CreateFontSet(builder, &base);
            ok(hr == S_OK, "Creating the fixture font set returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                hr = IDWriteFontSet_QueryInterface(base, &IID_IDWriteFontSet1, (void **)&set);
                ok(hr == S_OK, "QueryInterface for the fixture font set returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                {
                    combined[0] = variable[1];
                    combined[1] = variable[3];
                    combined[2] = regular[2];
                    combined[2].maxValue = 1;
                    combined[3] = variable[4];
                    combined[4] = variable[0];
                    combined[5] = variable[2];
                    memcpy(combined + 6, variable + 5, 8 * sizeof(*combined));
                    check_font_set_ranges(set, 0, regular, ARRAYSIZE(regular), FALSE);
                    check_font_set_ranges(set, 3, variable, ARRAYSIZE(variable), FALSE);
                    check_font_set_ranges(set, 4, NULL, 0, TRUE);
                    check_font_set_ranges(set, ~0u, combined, ARRAYSIZE(combined), FALSE);
                    check_font_set_selection(set);
                    check_font_set_property_selection(set);
                    check_font_set_faces(set, 0, ARRAYSIZE(regular), S_OK);
                    check_font_set_faces(set, 3, ARRAYSIZE(variable), S_OK);
                    check_font_set_faces(set, 4, 0, E_INVALIDARG);
                    test_font_set_axis_selection(set);
                    IDWriteFontSet1_Release(set);
                }
                IDWriteFontSet_Release(base);
            }
        }
    }
    IDWriteFontSetBuilder2_Release(builder);
}

static IDWriteFontFace5 *create_color_run_face(IDWriteFactory7 *factory, const WCHAR *directory, const WCHAR *name)
{
    WCHAR path[MAX_PATH];
    IDWriteFontFaceReference1 *reference;
    IDWriteFontFile *file;
    IDWriteFontFace5 *face = NULL;
    HRESULT hr;

    if (!make_font_path(path, ARRAYSIZE(path), directory, name))
        return NULL;
    hr = IDWriteFactory7_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Creating color-run fixture %ls returned %#lx.\n", path, hr);
    if (FAILED(hr))
        return NULL;
    hr = IDWriteFactory7_CreateFontFaceReference(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating the color-run font reference returned %#lx.\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = IDWriteFontFaceReference1_CreateFontFace(reference, &face);
    IDWriteFontFaceReference1_Release(reference);
    ok(hr == S_OK, "Creating the color-run font face returned %#lx.\n", hr);
    return face;
}

static void test_colr_run_formats(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const UINT32 points[] = {'A', '!', 'B'};
    static const FLOAT advances[] = {17.0f, 9.0f, 30.0f};
    static const struct
    {
        DWRITE_GLYPH_IMAGE_FORMATS request, outline;
        HRESULT result;
    } cases[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_COLR, DWRITE_GLYPH_IMAGE_FORMATS_NONE, S_OK},
        {DWRITE_GLYPH_IMAGE_FORMATS_COLR | DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE |
         DWRITE_GLYPH_IMAGE_FORMATS_CFF | DWRITE_GLYPH_IMAGE_FORMATS_SVG | DWRITE_GLYPH_IMAGE_FORMATS_PNG |
         DWRITE_GLYPH_IMAGE_FORMATS_TIFF, DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE, S_OK},
        {DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE, DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_E_NOCOLOR},
        {DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
         DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_E_NOCOLOR},
    };
    const D2D1_POINT_2F origin = {40.0f, 7.0f};
    IDWriteFontFace5 *face = create_color_run_face(factory, directory, L"COLR.TTF");
    UINT16 glyphs[ARRAYSIZE(points)] = {0};
    DWRITE_GLYPH_RUN run = {0};
    unsigned int i, j;
    HRESULT hr;

    if (!face)
        return;
    hr = IDWriteFontFace5_GetGlyphIndices(face, points, ARRAYSIZE(points), glyphs);
    ok(hr == S_OK && glyphs[0] == 4 && glyphs[1] == 3 && glyphs[2] == 5,
       "Mapping COLR fixture glyphs returned %#lx and %u, %u, %u.\n", hr, glyphs[0], glyphs[1], glyphs[2]);

    run.fontFace = (IDWriteFontFace *)face;
    run.fontEmSize = 24.0f;
    run.glyphCount = ARRAYSIZE(glyphs);
    run.glyphIndices = glyphs;
    run.glyphAdvances = advances;
    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        IDWriteColorGlyphRunEnumerator1 *layers = NULL;
        DWRITE_MEASURING_MODE mode = i == 1 ? DWRITE_MEASURING_MODE_GDI_CLASSIC : DWRITE_MEASURING_MODE_NATURAL;
        BOOL has_run = FALSE;

        hr = IDWriteFactory7_TranslateColorGlyphRun(factory, origin, &run, NULL, cases[i].request,
                mode, NULL, 0, &layers);
        ok(hr == cases[i].result && !!layers == SUCCEEDED(cases[i].result),
           "Translating formats %#x returned %#lx, enumerator %p.\n", cases[i].request, hr, layers);
        if (!layers)
            continue;
        for (j = 0; j < 4; ++j)
        {
            const DWRITE_COLOR_GLYPH_RUN1 *layer = NULL;
            DWRITE_GLYPH_IMAGE_FORMATS expected = cases[i].outline | (j ? DWRITE_GLYPH_IMAGE_FORMATS_COLR : 0);

            hr = IDWriteColorGlyphRunEnumerator1_MoveNext(layers, &has_run);
            ok(hr == S_OK && has_run, "Advancing to color run %u returned %#lx, present %d.\n", j, hr, has_run);
            if (FAILED(hr) || !has_run)
                break;
            hr = IDWriteColorGlyphRunEnumerator1_GetCurrentRun(layers, &layer);
            ok(hr == S_OK && layer && layer->glyphImageFormat == expected && layer->measuringMode == mode,
               "Run %u for formats %#x returned %#lx, format %#x and mode %u, expected format %#x and mode %u.\n",
               j, cases[i].request, hr, layer ? layer->glyphImageFormat : 0,
               layer ? layer->measuringMode : 0, expected, mode);
        }
        hr = IDWriteColorGlyphRunEnumerator1_MoveNext(layers, &has_run);
        ok(hr == S_OK && !has_run, "Advancing past all color runs returned %#lx, present %d.\n", hr, has_run);
        IDWriteColorGlyphRunEnumerator1_Release(layers);
    }
    IDWriteFontFace5_Release(face);
}

struct expected_color_run
{
    DWRITE_GLYPH_IMAGE_FORMATS format;
    UINT16 palette;
    FLOAT x;
    UINT32 count;
    UINT16 glyphs[6];
    FLOAT advances[6];
};

static void test_image_color_runs(IDWriteFactory7 *factory, const WCHAR *directory)
{
    static const UINT32 points[] = {'A', 'B', '!', 'A', 'B', '!'};
    static const FLOAT advances[] = {17.0f, 9.0f, 30.0f, 14.0f, 22.0f, 12.0f};
    static const DWRITE_GLYPH_OFFSET offsets[] =
    {
        {0.0f, 1.0f}, {2.0f, 3.0f}, {-4.0f, 5.0f}, {1.0f, 6.0f}, {-3.0f, 4.0f}, {8.0f, 2.0f},
    };
    static const struct expected_color_run svg[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_NONE, 0xffff, 40, 6, {1, 5, 1, 1, 5, 1}, {17, 9, 30, 14, 22, 12}},
        {DWRITE_GLYPH_IMAGE_FORMATS_SVG, 0xffff, 40, 4, {4, 3, 4, 3}, {26, 30, 36, 12}},
    };
    static const struct expected_color_run png[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_PNG, 0xffff, 40, 6, {4, 5, 3, 4, 5, 3}, {17, 9, 30, 14, 22, 12}},
    };
    static const struct expected_color_run sideways_png[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_PNG, 0xffff, 40, 6, {4, 5, 3, 4, 5, 3}, {24, 24, 24, 24, 24, 24}},
    };
    static const struct expected_color_run png_tiff[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_PNG, 0xffff, 40, 1, {4}, {17}},
        {DWRITE_GLYPH_IMAGE_FORMATS_TIFF, 0xffff, 57, 2, {5, 3}, {9, 30}},
        {DWRITE_GLYPH_IMAGE_FORMATS_PNG, 0xffff, 96, 1, {4}, {9}},
        {DWRITE_GLYPH_IMAGE_FORMATS_TIFF, 0xffff, 110, 2, {5, 3}, {22, 12}},
    };
    static const struct expected_color_run tiff[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_TIFF, 0xffff, 40, 6, {4, 5, 3, 4, 5, 3}, {17, 9, 30, 14, 22, 12}},
    };
    static const struct expected_color_run colr_svg[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_SVG, 0xffff, 40, 1, {4}, {17}},
        {DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_COLR, 1, 57, 1, {7}, {17}},
        {DWRITE_GLYPH_IMAGE_FORMATS_SVG, 0xffff, 66, 2, {3, 4}, {30, 14}},
        {DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_COLR, 1, 110, 1, {7}, {30}},
        {DWRITE_GLYPH_IMAGE_FORMATS_SVG, 0xffff, 132, 1, {3}, {30}},
    };
    static const struct expected_color_run bgra[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE, 0xffff, 40, 6, {1, 1, 3, 1, 1, 3}, {17, 9, 30, 14, 22, 12}},
        {DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8, 0xffff, 40, 4, {4, 5, 4, 5}, {17, 39, 14, 22}},
    };
    static const struct expected_color_run png_jpeg[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE, 0xffff, 40, 6, {1, 5, 1, 1, 5, 1}, {17, 9, 30, 14, 22, 12}},
        {DWRITE_GLYPH_IMAGE_FORMATS_PNG, 0xffff, 40, 1, {4}, {17}},
        {DWRITE_GLYPH_IMAGE_FORMATS_JPEG, 0xffff, 66, 1, {3}, {17}},
        {DWRITE_GLYPH_IMAGE_FORMATS_PNG, 0xffff, 96, 1, {4}, {17}},
        {DWRITE_GLYPH_IMAGE_FORMATS_JPEG, 0xffff, 132, 1, {3}, {17}},
    };
    static const struct expected_color_run gdi_tiff[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_TIFF, 0xffff, 40, 6, {4, 5, 3, 4, 5, 3},
         {17.994140625f, 37, 0, 17.994140625f, 37, 0}},
    };
    static const struct expected_color_run sideways_gdi_tiff[] =
    {
        {DWRITE_GLYPH_IMAGE_FORMATS_TIFF, 0xffff, 40, 6, {4, 5, 3, 4, 5, 3}, {37, 37, 37, 37, 37, 37}},
    };
    static const DWRITE_MATRIX vertical_scale = {1.0f, 0.0f, 0.0f, 2.0f, 11.0f, 13.0f};
    static const DWRITE_MATRIX shear = {1.0f, 0.4f, 0.0f, 1.0f, 0.0f, 0.0f};
    static const struct
    {
        const WCHAR *fixture;
        DWRITE_GLYPH_IMAGE_FORMATS formats;
        FLOAT em;
        UINT32 bidi_level;
        UINT32 palette;
        BOOL sideways;
        const struct expected_color_run *runs;
        UINT32 count;
        const DWRITE_MATRIX *transform;
        DWRITE_MEASURING_MODE measuring_mode;
    } cases[] =
    {
        {L"MIXPNG.TTF", DWRITE_GLYPH_IMAGE_FORMATS_SVG, 24, 0, 0, FALSE, svg, ARRAYSIZE(svg), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"MIXPNG.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_SVG,
         24, 0, 1, FALSE, png, ARRAYSIZE(png), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"MIXPNG.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG, 24, 0, 0, TRUE, sideways_png, ARRAYSIZE(sideways_png), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"MIXTIFF.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
         24, 3, 0, FALSE, png_tiff, ARRAYSIZE(png_tiff), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"MIXTIFF.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
         48, 0, 0, FALSE, tiff, ARRAYSIZE(tiff), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"MIXTIFF.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
         24.49f, 0, 0, FALSE, png_tiff, ARRAYSIZE(png_tiff), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"MIXTIFF.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
         24.5f, 0, 0, FALSE, tiff, ARRAYSIZE(tiff), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"MIXTIFF.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
         24, 0, 0, FALSE, tiff, ARRAYSIZE(tiff), &vertical_scale, DWRITE_MEASURING_MODE_NATURAL},
        {L"MIXTIFF.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
         21, 0, 0, FALSE, tiff, ARRAYSIZE(tiff), &shear, DWRITE_MEASURING_MODE_NATURAL},
        {L"COLRSVG.TTF", DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_COLR |
         DWRITE_GLYPH_IMAGE_FORMATS_SVG, 24, 0, 0, FALSE, colr_svg, ARRAYSIZE(colr_svg), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"BGRA1.TTF", DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8,
         24, 0, 0, FALSE, bgra, ARRAYSIZE(bgra), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"JPEG48.TTF", DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_PNG |
         DWRITE_GLYPH_IMAGE_FORMATS_JPEG, 24, 0, 0, FALSE, png_jpeg, ARRAYSIZE(png_jpeg), NULL, DWRITE_MEASURING_MODE_NATURAL},
        {L"MIXTIFF.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
         37, 0, 0, FALSE, gdi_tiff, ARRAYSIZE(gdi_tiff), NULL, DWRITE_MEASURING_MODE_GDI_NATURAL},
        {L"MIXTIFF.TTF", DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
         37, 0, 0, TRUE, sideways_gdi_tiff, ARRAYSIZE(sideways_gdi_tiff), NULL, DWRITE_MEASURING_MODE_GDI_CLASSIC},
    };
    const D2D1_POINT_2F origin = {40.0f, 7.0f};
    UINT32 i, j, g;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        IDWriteFontFace5 *face = create_color_run_face(factory, directory, cases[i].fixture);
        IDWriteColorGlyphRunEnumerator1 *layers = NULL;
        UINT16 glyphs[ARRAYSIZE(points)] = {0};
        DWRITE_GLYPH_RUN run = {0};
        BOOL has_run = FALSE;
        HRESULT hr;

        if (!face)
            continue;
        hr = IDWriteFontFace5_GetGlyphIndices(face, points, ARRAYSIZE(points), glyphs);
        ok(hr == S_OK, "Mapping color-run glyphs for case %u returned %#lx.\n", i, hr);

        run.fontFace = (IDWriteFontFace *)face;
        run.fontEmSize = cases[i].em;
        run.glyphCount = ARRAYSIZE(glyphs);
        run.glyphIndices = glyphs;
        run.glyphAdvances = cases[i].sideways || cases[i].measuring_mode != DWRITE_MEASURING_MODE_NATURAL
                ? NULL : advances;
        run.glyphOffsets = offsets;
        run.bidiLevel = cases[i].bidi_level;
        run.isSideways = cases[i].sideways;
        hr = IDWriteFactory7_TranslateColorGlyphRun(factory, origin, &run, NULL, cases[i].formats,
                cases[i].measuring_mode, cases[i].transform, cases[i].palette, &layers);
        ok(hr == S_OK && layers, "Color-run case %u returned %#lx, enumerator %p.\n", i, hr, layers);

        if (layers)
        {
            for (j = 0; j < cases[i].count; ++j)
            {
                const struct expected_color_run *expected = &cases[i].runs[j];
                const DWRITE_COLOR_GLYPH_RUN1 *layer = NULL;
                FLOAT x = cases[i].bidi_level ? 2 * origin.x - expected->x : expected->x;

                hr = IDWriteColorGlyphRunEnumerator1_MoveNext(layers, &has_run);
                ok(hr == S_OK && has_run, "Color-run case %u run %u returned %#lx, present %d.\n", i, j, hr, has_run);
                if (FAILED(hr) || !has_run)
                    break;
                hr = IDWriteColorGlyphRunEnumerator1_GetCurrentRun(layers, &layer);
                ok(hr == S_OK && layer, "Reading case %u run %u returned %#lx, layer %p.\n", i, j, hr, layer);
                if (!layer)
                    continue;

                ok(layer->glyphImageFormat == expected->format && layer->paletteIndex == expected->palette,
                   "Case %u run %u has format %#x and palette %u.\n", i, j, layer->glyphImageFormat, layer->paletteIndex);
                ok(layer->baselineOriginX == x && layer->baselineOriginY == origin.y,
                   "Case %u run %u has origin (%f, %f), expected (%f, %f).\n", i, j,
                   layer->baselineOriginX, layer->baselineOriginY, x, origin.y);
                ok(layer->glyphRun.bidiLevel == cases[i].bidi_level && layer->glyphRun.isSideways == cases[i].sideways &&
                   layer->measuringMode == DWRITE_MEASURING_MODE_NATURAL,
                   "Case %u run %u has bidi level %u, sideways flag %d and measuring mode %d.\n",
                   i, j, layer->glyphRun.bidiLevel, layer->glyphRun.isSideways, layer->measuringMode);
                ok(layer->glyphRun.glyphCount == expected->count && layer->glyphRun.glyphIndices &&
                   layer->glyphRun.glyphAdvances && layer->glyphRun.glyphOffsets,
                   "Case %u run %u has %u glyphs, expected %u with geometry.\n", i, j,
                   layer->glyphRun.glyphCount, expected->count);
                if (layer->glyphRun.glyphIndices && layer->glyphRun.glyphAdvances)
                {
                    for (g = 0; g < min(layer->glyphRun.glyphCount, expected->count); ++g)
                    {
                        ok(layer->glyphRun.glyphIndices[g] == expected->glyphs[g] &&
                           layer->glyphRun.glyphAdvances[g] == expected->advances[g],
                           "Case %u run %u glyph %u is %u with advance %f, expected %u and %f.\n", i, j, g,
                           layer->glyphRun.glyphIndices[g], layer->glyphRun.glyphAdvances[g],
                           expected->glyphs[g], expected->advances[g]);
                    }
                }
            }
            hr = IDWriteColorGlyphRunEnumerator1_MoveNext(layers, &has_run);
            ok(hr == S_OK && !has_run, "Color-run case %u ended with %#lx, present %d.\n", i, hr, has_run);
            IDWriteColorGlyphRunEnumerator1_Release(layers);
        }
        IDWriteFontFace5_Release(face);
    }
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
    static const struct stat_fixture stat_fixtures[] =
    {
        {L"STATINT.TTF", 5, 2, DWRITE_FONT_AXIS_TAG_ITALIC, 0.0f, 0.0f, 0.0f,
         DWRITE_FONT_AXIS_ATTRIBUTES_NONE, L"Italic", 1, 0.0f, 0.0f, L"Roman"},
        {L"STATFRA.TTF", 7, 0, DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, 9.0f, 9.0f, 144.0f,
         DWRITE_FONT_AXIS_ATTRIBUTES_VARIABLE, L"Optical Size", 3, 9.0f, 40.5f, L"9pt"},
        {L"STATFRA.TTF", 7, 4, DWRITE_FONT_AXIS_TAG_ITALIC, 0.0f, -FLT_MAX, FLT_MAX,
         DWRITE_FONT_AXIS_ATTRIBUTES_NONE, L"Italic", 1, -FLT_MAX, FLT_MAX, L"Roman"},
        {L"STATREC.TTF", 7, 3, DWRITE_FONT_AXIS_TAG_SLANT, 0.0f, -15.0f, 0.0f,
         DWRITE_FONT_AXIS_ATTRIBUTES_VARIABLE, L"Slant", 0, 0.0f, 0.0f, NULL},
        {L"STATINC.TTF", 4, 0, DWRITE_FONT_AXIS_TAG_WIDTH, 100.0f, 50.0f, 200.0f,
         DWRITE_FONT_AXIS_ATTRIBUTES_VARIABLE, L"Width", 9, 50.0f, 50.0f, L"UltraCondensed"},
        {L"STATFXA.TTF", 6, 1, DWRITE_MAKE_OPENTYPE_TAG('A', 'B', 'C', 'D'), 2.5f, 2.5f, 2.5f,
         DWRITE_FONT_AXIS_ATTRIBUTES_NONE, L"Detail", 1, 2.5f, 2.5f, L"Detailed"},
        {L"STATFXB.TTF", 6, 2, DWRITE_MAKE_OPENTYPE_TAG('A', 'B', 'C', 'D'), 3.0f, 3.0f, 7.0f,
         DWRITE_FONT_AXIS_ATTRIBUTES_NONE, L"Detail", 2, 3.0f, 3.0f, L"Plain"},
    };
    static const struct axis_fixture tahoma = {L"tahoma.ttf", 400.0f, 0.0f, 0.0f, FALSE, FALSE};
    static const struct glyph_image_fixture png_fixture =
    {
        NULL, {3390, 1145},
        {{{0, 101}, {136, 101}, {68, 101}, {68, 234}}, {{0, 101}, {136, 101}, {68, 101}, {68, 234}}},
    };
    static const struct glyph_image_fixture bitmap_metrics[] =
    {
        {L"BIG.TTF", {3390, 1145}, {{{3, 97}, {143, 97}, {68, 97}, {68, 230}},
                                    {{-5, 104}, {133, 104}, {68, 104}, {68, 237}}}},
        {L"CONST.TTF", {3390, 1145}, {{{3, 97}, {143, 97}, {66, 7}, {66, 154}},
                                      {{-5, 104}, {133, 104}, {62, 11}, {62, 162}}}},
    };
    static const struct glyph_image_fixture bitmap_sparse[] =
    {
        {L"SPARSE4.TTF", {3390, 1145}, {{{0, 101}, {136, 101}, {68, 101}, {68, 234}},
                                        {{0, 101}, {136, 101}, {68, 101}, {68, 234}}}, 0x1f308},
        {L"SPARSE5.TTF", {1145, 1145}, {{{3, 97}, {143, 97}, {66, 7}, {66, 154}},
                                        {{3, 97}, {143, 97}, {66, 7}, {66, 154}}}, 0x1f308},
    };
    WCHAR directory[MAX_PATH], installed[2];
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

    if (GetEnvironmentVariableW(L"LIBERNT_DWRITE_USER_FONT_REFRESH", installed, ARRAYSIZE(installed)) == 1 &&
            installed[0] == '1')
    {
        test_per_user_font_refresh(factory);
        IDWriteFactory7_Release(factory);
        return;
    }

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
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_AXIS_FIXTURES", directory, ARRAYSIZE(directory));
    test_font_set_ranges(factory, length && length < ARRAYSIZE(directory) ? directory : NULL);
    if (length && length < ARRAYSIZE(directory))
    {
        test_font_reference_file_info(factory, directory);
        test_font_set_selected_axes(factory, directory);
        test_font_set_lookup(factory, directory);
        test_font_set_explicit_lookup(factory, directory);
        test_explicit_font_set_builder(factory, directory);
        test_system_font_set_source(factory);
        test_variable_font_faces(factory, directory);
        test_font_set_named_instances(factory, directory);
        test_font_set_axis_matching(factory, directory);
        test_font_set_hybrid_matching(factory, directory);
        test_collection_axis_matching(factory, directory);
        test_collection_font_from_face(factory, directory);
        test_collection_builder_family_names(factory, directory);
        test_font_set_hybrid_name_precedence(factory, directory);
        test_font_set_hybrid_variable(factory, directory);
        test_font_set_first_resources(factory, directory);
        test_font_set_builder_family_names(factory, directory);
        test_font_set_builder_simulations(factory, directory);
        test_font_set_wss_matching(factory, directory);
        test_font_set_simulated_weight_order(factory, directory);
        test_bounded_axis_matching(factory, directory);
    }
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_AXIS_STAT_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        for (i = 0; i < ARRAYSIZE(stat_fixtures); ++i)
            check_stat_fixture(factory, directory, &stat_fixtures[i]);
        test_font_set_compound_names(factory, directory);
    }
    if (GetEnvironmentVariableW(L"LIBERNT_DWRITE_USER_FONT_INSTALLED", installed, ARRAYSIZE(installed)) == 1 &&
            installed[0] == '1')
        test_per_user_system_font(factory);
    test_system_font_set_lifetime(factory);
    test_system_font_set_late_view();
    test_system_font_expiration();
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_BITMAP_FIXTURE", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
        test_png_glyph_image_data(factory, directory, &png_fixture);
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_BITMAP_METRICS_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        WCHAR path[MAX_PATH];

        for (i = 0; i < ARRAYSIZE(bitmap_metrics); ++i)
            if (make_font_path(path, ARRAYSIZE(path), directory, bitmap_metrics[i].filename))
                test_png_glyph_image_data(factory, path, &bitmap_metrics[i]);
    }
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_SVG_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        WCHAR path[MAX_PATH];

        if (make_font_path(path, ARRAYSIZE(path), directory, L"PLAIN.TTF"))
            test_vector_glyph_image_data(factory, path, FALSE, FALSE, DWRITE_GLYPH_IMAGE_FORMATS_SVG);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"GZIP.TTF"))
            test_vector_glyph_image_data(factory, path, TRUE, FALSE, DWRITE_GLYPH_IMAGE_FORMATS_SVG);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"VPLAIN.TTF"))
            test_vector_glyph_image_data(factory, path, FALSE, TRUE, DWRITE_GLYPH_IMAGE_FORMATS_SVG);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"VGZIP.TTF"))
            test_vector_glyph_image_data(factory, path, TRUE, TRUE, DWRITE_GLYPH_IMAGE_FORMATS_SVG);
    }
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_COLR_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        WCHAR path[MAX_PATH];

        if (make_font_path(path, ARRAYSIZE(path), directory, L"COLR.TTF"))
            test_vector_glyph_image_data(factory, path, FALSE, FALSE, DWRITE_GLYPH_IMAGE_FORMATS_COLR);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"COLRSVG.TTF"))
            test_vector_glyph_image_data(factory, path, FALSE, FALSE,
                    DWRITE_GLYPH_IMAGE_FORMATS_COLR | DWRITE_GLYPH_IMAGE_FORMATS_SVG);
    }
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_SBIX_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        WCHAR path[MAX_PATH];

        if (make_font_path(path, ARRAYSIZE(path), directory, L"SBIX24.TTF"))
            test_sbix_png_glyph_data(factory, path, FALSE, FALSE);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"SBIX48.TTF"))
            test_sbix_png_glyph_data(factory, path, TRUE, FALSE);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"SBIX24V.TTF"))
            test_sbix_png_glyph_data(factory, path, FALSE, TRUE);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"SBIX48V.TTF"))
            test_sbix_png_glyph_data(factory, path, TRUE, TRUE);
    }
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_TIFF_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        WCHAR path[MAX_PATH];

        if (make_font_path(path, ARRAYSIZE(path), directory, L"TIFF24.TTF"))
            test_sbix_encoded_glyph_data(factory, path, FALSE, FALSE);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"TIFF48.TTF"))
            test_sbix_encoded_glyph_data(factory, path, TRUE, FALSE);
    }
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_JPEG_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        WCHAR path[MAX_PATH];

        if (make_font_path(path, ARRAYSIZE(path), directory, L"JPEG24.TTF"))
            test_sbix_encoded_glyph_data(factory, path, FALSE, TRUE);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"JPEG48.TTF"))
            test_sbix_encoded_glyph_data(factory, path, TRUE, TRUE);
    }
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_MIXED_IMAGE_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
        test_mixed_glyph_image_formats(factory, directory);
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_DUAL_BITMAP_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        WCHAR path[MAX_PATH];

        if (make_font_path(path, ARRAYSIZE(path), directory, L"CBDTSBIX.TTF"))
            test_dual_bitmap_glyph_images(factory, path, FALSE);
        if (make_font_path(path, ARRAYSIZE(path), directory, L"CBDTTIE.TTF"))
            test_dual_bitmap_glyph_images(factory, path, TRUE);
    }
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_COLOR_RUN_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        test_colr_run_formats(factory, directory);
        test_image_color_runs(factory, directory);
    }
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_BGRA_BITMAP_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
        test_cbdt_bgra_glyph_images(factory, directory);
    length = GetEnvironmentVariableW(L"LIBERNT_DWRITE_BITMAP_SPARSE_FIXTURES", directory, ARRAYSIZE(directory));
    if (length && length < ARRAYSIZE(directory))
    {
        WCHAR path[MAX_PATH];

        for (i = 0; i < ARRAYSIZE(bitmap_sparse); ++i)
            if (make_font_path(path, ARRAYSIZE(path), directory, bitmap_sparse[i].filename))
                test_png_glyph_image_data(factory, path, &bitmap_sparse[i]);
    }
    IDWriteFactory7_Release(factory);
}
