/*
 * PROJECT: LiberNT API tests
 * LICENSE: GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE: Verify system and private font names across face cache hits.
 * COPYRIGHT: Copyright 2026 LiberNT
 */
#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_3.h>


#define REQUIRE(call) do { HRESULT result = (call); \
    ok(result == S_OK, "%s returned %#lx\n", #call, result); \
    if (result != S_OK) goto done; } while (0)
#define DROP(obj) do { if (obj) IUnknown_Release((IUnknown *)(obj)); } while (0)

static void check_name(IDWriteLocalizedStrings *names, const WCHAR *expected, const char *label)
{
    WCHAR value[128] = {0};
    UINT32 i;
    for (i = 0; i < IDWriteLocalizedStrings_GetCount(names); ++i)
    {
        if (SUCCEEDED(IDWriteLocalizedStrings_GetString(names, i, value, 128)) && !lstrcmpiW(value, expected))
            break;
    }
    ok(i < IDWriteLocalizedStrings_GetCount(names), "%s: expected %ls, saw %ls\n", label, expected, value);
}

static void check_face(IDWriteFontFace *face, const WCHAR *expected, const char *label)
{
    IDWriteFontFace3 *face3 = NULL;
    IDWriteLocalizedStrings *names = NULL;
    REQUIRE(IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace3, (void **)&face3));
    REQUIRE(IDWriteFontFace3_GetFamilyNames(face3, &names));
    check_name(names, expected, label);
done:
    DROP(names);
    DROP(face3);
}

static void trace_face_family(IDWriteFontFace *face, const char *label)
{
    IDWriteFontFace3 *face3 = NULL;
    IDWriteLocalizedStrings *names = NULL;
    WCHAR value[128] = {0};

    if (SUCCEEDED(IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace3, (void **)&face3)) &&
            SUCCEEDED(IDWriteFontFace3_GetFamilyNames(face3, &names)) &&
            IDWriteLocalizedStrings_GetCount(names) &&
            SUCCEEDED(IDWriteLocalizedStrings_GetString(names, 0, value, 128)))
        trace("%s family: %ls\n", label, value);
    DROP(names);
    DROP(face3);
}

static void check_both_families(IDWriteFactory3 *factory, IDWriteFontFaceReference *segoe,
        IDWriteFontFaceReference *selawik, BOOL private_first)
{
    IDWriteFontSetBuilder *builder = NULL;
    IDWriteFontSet *set = NULL;
    IDWriteFontCollection1 *collection = NULL;
    IDWriteFontFamily *family = NULL;
    IDWriteFont *font = NULL;
    IDWriteFontFace *face = NULL;
    UINT32 index, other;
    BOOL exists;

    REQUIRE(IDWriteFactory3_CreateFontSetBuilder(factory, &builder));
    REQUIRE(IDWriteFontSetBuilder_AddFontFaceReference(builder, private_first ? selawik : segoe));
    REQUIRE(IDWriteFontSetBuilder_AddFontFaceReference(builder, private_first ? segoe : selawik));
    REQUIRE(IDWriteFontSetBuilder_CreateFontSet(builder, &set));
    REQUIRE(IDWriteFactory3_CreateFontCollectionFromFontSet(factory, set, &collection));
    REQUIRE(IDWriteFontCollection1_FindFamilyName(collection, L"Selawik", &other, &exists));
    ok(exists, "Missing Selawik alongside Segoe UI\n");
    REQUIRE(IDWriteFontCollection1_FindFamilyName(collection, L"Segoe UI", &index, &exists));
    ok(exists && index != other, "Genuine Segoe UI must have its own family\n");
    if (!exists) goto done;
    REQUIRE(IDWriteFontCollection_GetFontFamily((IDWriteFontCollection *)collection, index, &family));
    REQUIRE(IDWriteFontFamily_GetFont(family, 0, &font));
    REQUIRE(IDWriteFont_CreateFontFace(font, &face));
    check_face(face, L"Segoe UI", "genuine Segoe UI alongside Selawik");
done:
    DROP(face); DROP(font); DROP(family); DROP(collection); DROP(set); DROP(builder);
}

static void run_order(BOOL direct_first)
{
    IDWriteFactory *factory = NULL;
    IDWriteFactory3 *factory3 = NULL;
    IDWriteFontCollection *system = NULL;
    IDWriteFontFamily *family = NULL, *custom_family = NULL;
    IDWriteFont *font = NULL, *custom_font = NULL;
    IDWriteFont3 *font3 = NULL;
    IDWriteFontFaceReference *ref = NULL, *private_ref = NULL;
    IDWriteFontFile *source = NULL, *fixture = NULL;
    IDWriteFontFace *mapped = NULL, *direct = NULL, *private_face = NULL, *custom_face = NULL, *again = NULL;
    IDWriteFontFace3 *ref_face = NULL, *ref_again = NULL, *mapped3 = NULL;
    IDWriteFontFace3 *roundtrip = NULL, *roundtrip_same = NULL, *roundtrip_bold = NULL;
    IDWriteFontFaceReference *embedded_ref = NULL;
    IDWriteLocalizedStrings *names = NULL, *custom_names = NULL;
    IDWriteFontSetBuilder *builder = NULL;
    IDWriteFontSet *set = NULL;
    IDWriteFontCollection1 *custom = NULL;
    WCHAR path[MAX_PATH];
    UINT32 index, original, face_index;
    BOOL exists, has_selawik;
    const WCHAR *raw;
    DWRITE_FONT_SIMULATIONS simulations, embedded_simulations;

    trace("%s first\n", direct_first ? "Direct" : "System");
    REQUIRE(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&factory));
    REQUIRE(IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory3, (void **)&factory3));
    REQUIRE(IDWriteFactory_GetSystemFontCollection(factory, &system, FALSE));
    REQUIRE(IDWriteFontCollection_FindFamilyName(system, L"Segoe UI", &index, &exists));
    ok(exists, "Missing Segoe UI\n");
    if (!exists) goto done;
    REQUIRE(IDWriteFontCollection_FindFamilyName(system, L"Selawik", &original, &has_selawik));
    raw = has_selawik && index == original ? L"Selawik" : L"Segoe UI";
    trace("Underlying family: %ls\n", raw);
    REQUIRE(IDWriteFontCollection_GetFontFamily(system, index, &family));
    REQUIRE(IDWriteFontFamily_GetFamilyNames(family, &names));
    check_name(names, L"Segoe UI", "system family");
    REQUIRE(IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font));
    REQUIRE(IDWriteFont_QueryInterface(font, &IID_IDWriteFont3, (void **)&font3));
    REQUIRE(IDWriteFont3_GetFontFaceReference(font3, &ref));
    REQUIRE(IDWriteFontFaceReference_GetFontFile(ref, &source));
    face_index = IDWriteFontFaceReference_GetFontFaceIndex(ref);
    simulations = IDWriteFontFaceReference_GetSimulations(ref);
    if (!direct_first)
    {
        REQUIRE(IDWriteFont_CreateFontFace(font, &mapped));
        REQUIRE(IDWriteFontFaceReference_CreateFontFace(ref, &ref_face));
    }
    REQUIRE(IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &source,
            face_index, simulations, &direct));
    if (direct_first)
    {
        REQUIRE(IDWriteFont_CreateFontFace(font, &mapped));
        REQUIRE(IDWriteFontFaceReference_CreateFontFace(ref, &ref_face));
    }
    check_face(mapped, L"Segoe UI", "system face");
    check_face((IDWriteFontFace *)ref_face, L"Segoe UI", "system reference face");
    check_face(direct, raw, "same file direct face");
    trace_face_family((IDWriteFontFace *)ref_face, "system reference");
    trace_face_family(direct, "direct file");
    REQUIRE(IDWriteFont_CreateFontFace(font, &again));
    check_face(again, L"Segoe UI", "system cache hit");
    DROP(again);
    again = NULL;
    REQUIRE(IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &source,
            face_index, simulations, &again));
    check_face(again, raw, "direct cache hit");
    REQUIRE(IDWriteFontFaceReference_CreateFontFace(ref, &ref_again));
    check_face((IDWriteFontFace *)ref_again, L"Segoe UI", "system reference cache hit");

    REQUIRE(IDWriteFontFace_QueryInterface(mapped, &IID_IDWriteFontFace3, (void **)&mapped3));
    REQUIRE(IDWriteFontFace3_GetFontFaceReference(mapped3, &embedded_ref));
    embedded_simulations = IDWriteFontFaceReference_GetSimulations(embedded_ref);
    REQUIRE(IDWriteFontFaceReference_CreateFontFace(embedded_ref, &roundtrip));
    check_face((IDWriteFontFace *)roundtrip, L"Segoe UI", "embedded reference face");
    REQUIRE(IDWriteFontFaceReference_CreateFontFaceWithSimulations(embedded_ref,
            embedded_simulations, &roundtrip_same));
    check_face((IDWriteFontFace *)roundtrip_same, L"Segoe UI", "embedded reference same simulations");
    REQUIRE(IDWriteFontFaceReference_CreateFontFaceWithSimulations(embedded_ref,
            DWRITE_FONT_SIMULATIONS_BOLD, &roundtrip_bold));
    check_face((IDWriteFontFace *)roundtrip_bold, L"Segoe UI", "embedded reference bold simulations");

    /* Use a second path so this checks a privately supplied file too. */
    index = GetFullPathNameW(L"selawk.ttf", MAX_PATH, path, NULL);
    if (!index || index >= MAX_PATH || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
    {
        index = GetWindowsDirectoryW(path, MAX_PATH);
        if (!index || index > MAX_PATH - ARRAY_SIZE(L"\\Fonts\\selawk.ttf"))
            goto done;
        lstrcatW(path, L"\\Fonts\\selawk.ttf");
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        {
            skip("Supply selawk.ttf in the working directory for private collection checks.\n");
            goto done;
        }
    }
    REQUIRE(IDWriteFactory_CreateFontFileReference(factory, path, NULL, &fixture));
    REQUIRE(IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &fixture,
            0, DWRITE_FONT_SIMULATIONS_NONE, &private_face));
    check_face(private_face, L"Selawik", "private file");
    REQUIRE(IDWriteFactory3_CreateFontFaceReference_(factory3, fixture, 0, DWRITE_FONT_SIMULATIONS_NONE, &private_ref));
    if (!lstrcmpW(raw, L"Segoe UI"))
        check_both_families(factory3, ref, private_ref, direct_first);
    REQUIRE(IDWriteFactory3_CreateFontSetBuilder(factory3, &builder));
    REQUIRE(IDWriteFontSetBuilder_AddFontFaceReference(builder, private_ref));
    REQUIRE(IDWriteFontSetBuilder_CreateFontSet(builder, &set));
    REQUIRE(IDWriteFactory3_CreateFontCollectionFromFontSet(factory3, set, &custom));
    REQUIRE(IDWriteFontCollection_FindFamilyName((IDWriteFontCollection *)custom, L"Selawik", &index, &exists));
    ok(exists, "Missing private Selawik\n");
    if (!exists) goto done;
    REQUIRE(IDWriteFontCollection_GetFontFamily((IDWriteFontCollection *)custom, index, &custom_family));
    REQUIRE(IDWriteFontFamily_GetFamilyNames(custom_family, &custom_names));
    check_name(custom_names, L"Selawik", "private family");
    REQUIRE(IDWriteFontFamily_GetFont(custom_family, 0, &custom_font));
    REQUIRE(IDWriteFont_CreateFontFace(custom_font, &custom_face));
    check_face(custom_face, L"Selawik", "private collection face");
    REQUIRE(IDWriteFontCollection_FindFamilyName((IDWriteFontCollection *)custom, L"Segoe UI", &index, &exists));
    ok(!exists, "Unexpected Segoe UI fallback in private collection\n");
done:
    DROP(custom_face); DROP(custom_font); DROP(custom_names); DROP(custom_family);
    DROP(custom); DROP(set); DROP(builder); DROP(private_ref); DROP(private_face); DROP(fixture);
    DROP(roundtrip_bold); DROP(roundtrip_same); DROP(roundtrip); DROP(embedded_ref); DROP(mapped3);
    DROP(ref_again); DROP(again); DROP(direct); DROP(ref_face); DROP(mapped); DROP(source); DROP(ref); DROP(font3);
    DROP(font); DROP(names); DROP(family); DROP(system); DROP(factory3); DROP(factory);
}

struct mapped_font
{
    IDWriteFontFileLoader loader;
    IDWriteFontCollectionLoader collection_loader;
    IDWriteFontFileEnumerator enumerator;
    IDWriteFontFileStream stream;
    IDWriteFontFile *file;
    const BYTE *data;
    UINT64 size;
    BOOL current;
    LONG refs;
};

#define OWNER(field) CONTAINING_RECORD(iface, struct mapped_font, field)
#define METHODS(type, field) \
static ULONG WINAPI field##_addref(type *iface) \
{ \
    return InterlockedIncrement(&OWNER(field)->refs); \
} \
static ULONG WINAPI field##_release(type *iface) \
{ \
    return InterlockedDecrement(&OWNER(field)->refs); \
} \
static HRESULT WINAPI field##_query(type *iface, REFIID iid, void **out) \
{ \
    *out = NULL; \
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_##type)) *out = iface; \
    if (!*out) return E_NOINTERFACE; \
    field##_addref(iface); \
    return S_OK; \
}

METHODS(IDWriteFontFileLoader, loader)
METHODS(IDWriteFontCollectionLoader, collection_loader)
METHODS(IDWriteFontFileEnumerator, enumerator)
METHODS(IDWriteFontFileStream, stream)

static HRESULT WINAPI read_fragment(IDWriteFontFileStream *iface, const void **start,
        UINT64 offset, UINT64 length, void **context)
{
    struct mapped_font *font = OWNER(stream);
    *context = NULL;
    if (offset > font->size || length > font->size - offset)
        return E_FAIL;
    *start = font->data + offset;
    return S_OK;
}

static void WINAPI release_fragment(IDWriteFontFileStream *iface, void *context)
{
}

static HRESULT WINAPI file_size(IDWriteFontFileStream *iface, UINT64 *size)
{
    *size = OWNER(stream)->size;
    return S_OK;
}

static HRESULT WINAPI write_time(IDWriteFontFileStream *iface, UINT64 *time)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI open_stream(IDWriteFontFileLoader *iface, const void *key,
        UINT32 size, IDWriteFontFileStream **stream)
{
    *stream = &OWNER(loader)->stream;
    IDWriteFontFileStream_AddRef(*stream);
    return S_OK;
}

static HRESULT WINAPI open_family(IDWriteFontCollectionLoader *iface, IDWriteFactory *factory,
        const void *key, UINT32 size, IDWriteFontFileEnumerator **enumerator)
{
    struct mapped_font *font = OWNER(collection_loader);
    font->current = FALSE;
    *enumerator = &font->enumerator;
    IDWriteFontFileEnumerator_AddRef(*enumerator);
    return S_OK;
}

static HRESULT WINAPI move_next(IDWriteFontFileEnumerator *iface, BOOL *current)
{
    struct mapped_font *font = OWNER(enumerator);
    *current = !font->current;
    font->current = TRUE;
    return S_OK;
}

static HRESULT WINAPI current_file(IDWriteFontFileEnumerator *iface, IDWriteFontFile **file)
{
    *file = OWNER(enumerator)->file;
    IDWriteFontFile_AddRef(*file);
    return S_OK;
}

static IDWriteFontFileLoaderVtbl loader_vtbl =
    {loader_query, loader_addref, loader_release, open_stream};
static IDWriteFontCollectionLoaderVtbl collection_loader_vtbl =
    {collection_loader_query, collection_loader_addref, collection_loader_release, open_family};
static IDWriteFontFileEnumeratorVtbl enum_vtbl =
    {enumerator_query, enumerator_addref, enumerator_release, move_next, current_file};
static IDWriteFontFileStreamVtbl stream_vtbl =
    {stream_query, stream_addref, stream_release, read_fragment, release_fragment, file_size, write_time};

static void check_mapping(const WCHAR *path, BOOL direct_first, BOOL keyed)
{
    struct mapped_font mapped = {{&loader_vtbl}, {&collection_loader_vtbl}, {&enum_vtbl}, {&stream_vtbl}};
    IDWriteFactory *factory = NULL;
    IDWriteFontCollection *custom = NULL, *system = NULL;
    IDWriteFontFamily *family = NULL;
    IDWriteLocalizedStrings *names = NULL;
    IDWriteFont *font = NULL;
    IDWriteFontFace *direct = NULL, *collection_face = NULL, *again = NULL;
    HANDLE file, mapping = NULL;
    LARGE_INTEGER size;
    BOOL found, registered = FALSE, collection_registered = FALSE;
    UINT32 index, key = 0;

    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
    {
        skip("Supply %ls for the mapped font test.\n", path);
        return;
    }
    if (GetFileSizeEx(file, &size))
        mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (mapping)
        mapped.data = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    if (!mapped.data)
    {
        ok(FALSE, "Cannot map %ls, error %lu\n", path, GetLastError());
        goto done;
    }
    mapped.size = size.QuadPart;
    REQUIRE(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&factory));
    REQUIRE(IDWriteFactory_GetSystemFontCollection(factory, &system, FALSE));
    REQUIRE(IDWriteFontCollection_FindFamilyName(system, L"Segoe UI", &index, &found));
    trace("Private mapping %ls, direct first %d, keyed %d\n", path, direct_first, keyed);

    REQUIRE(IDWriteFactory_RegisterFontFileLoader(factory, &mapped.loader));
    registered = TRUE;
    REQUIRE(IDWriteFactory_RegisterFontCollectionLoader(factory, &mapped.collection_loader));
    collection_registered = TRUE;
    REQUIRE(IDWriteFactory_CreateCustomFontFileReference(factory, &key, sizeof(key),
            &mapped.loader, &mapped.file));
    if (direct_first)
        REQUIRE(IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1,
                &mapped.file, 0, DWRITE_FONT_SIMULATIONS_NONE, &direct));
    REQUIRE(IDWriteFactory_CreateCustomFontCollection(factory, &mapped.collection_loader,
            keyed ? &key : NULL, keyed ? sizeof(key) : 0, &custom));
    REQUIRE(IDWriteFontCollection_FindFamilyName(custom, L"Segoe UI", &index, &found));
    ok(!found, "Unexpected Segoe UI fallback in mapped private collection\n");
    REQUIRE(IDWriteFontCollection_GetFontFamily(custom, 0, &family));
    REQUIRE(IDWriteFontFamily_GetFamilyNames(family, &names));
    check_name(names, L"Selawik", "private collection family");
    REQUIRE(IDWriteFontFamily_GetFont(family, 0, &font));
    REQUIRE(IDWriteFont_CreateFontFace(font, &collection_face));
    if (!direct_first)
        REQUIRE(IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1,
                &mapped.file, 0, DWRITE_FONT_SIMULATIONS_NONE, &direct));
    check_face(direct, L"Selawik", "private mapping");
    check_face(collection_face, L"Selawik", "private collection face");
    REQUIRE(IDWriteFont_CreateFontFace(font, &again));
    check_face(again, L"Selawik", "private collection cache hit");
    DROP(again);
    again = NULL;
    REQUIRE(IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1,
            &mapped.file, 0, DWRITE_FONT_SIMULATIONS_NONE, &again));
    check_face(again, L"Selawik", "private cache hit");
done:
    DROP(again); DROP(direct); DROP(collection_face); DROP(font); DROP(names); DROP(family);
    DROP(custom); DROP(mapped.file);
    if (collection_registered) IDWriteFactory_UnregisterFontCollectionLoader(factory, &mapped.collection_loader);
    if (registered) IDWriteFactory_UnregisterFontFileLoader(factory, &mapped.loader);
    DROP(system); DROP(factory);
    if (mapped.data) UnmapViewOfFile(mapped.data);
    if (mapping) CloseHandle(mapping);
    CloseHandle(file);
}

START_TEST(FontFamilySubstitution)
{
    WCHAR path[MAX_PATH];
    UINT length = GetWindowsDirectoryW(path, MAX_PATH);
    if (length && length <= MAX_PATH - ARRAY_SIZE(L"\\Fonts\\selawk.ttf"))
    {
        lstrcatW(path, L"\\Fonts\\selawk.ttf");
        check_mapping(path, FALSE, FALSE);
        check_mapping(path, TRUE, FALSE);
        check_mapping(path, FALSE, TRUE);
        check_mapping(path, TRUE, TRUE);
    }
    check_mapping(L"selawk.ttf", FALSE, FALSE);
    check_mapping(L"selawk.ttf", TRUE, FALSE);
    run_order(FALSE);
    run_order(TRUE);
}
