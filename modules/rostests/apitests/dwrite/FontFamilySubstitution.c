/*
 * PROJECT: LiberNT API tests
 * LICENSE: GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE: Verify system and private font names across face cache hits.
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
    IDWriteLocalizedStrings *names = NULL, *custom_names = NULL;
    IDWriteFontSetBuilder *builder = NULL;
    IDWriteFontSet *set = NULL;
    IDWriteFontCollection1 *custom = NULL;
    WCHAR path[MAX_PATH];
    UINT32 index, original, face_index;
    BOOL exists, has_selawik;
    const WCHAR *raw;
    DWRITE_FONT_SIMULATIONS simulations;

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
        REQUIRE(IDWriteFont_CreateFontFace(font, &mapped));
    REQUIRE(IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &source,
            face_index, simulations, &direct));
    if (direct_first)
        REQUIRE(IDWriteFont_CreateFontFace(font, &mapped));
    check_face(mapped, L"Segoe UI", "system face");
    check_face(direct, raw, "same file direct face");
    REQUIRE(IDWriteFont_CreateFontFace(font, &again));
    check_face(again, L"Segoe UI", "system cache hit");
    DROP(again);
    again = NULL;
    REQUIRE(IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &source,
            face_index, simulations, &again));
    check_face(again, raw, "direct cache hit");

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
    DROP(again); DROP(direct); DROP(mapped); DROP(source); DROP(ref); DROP(font3);
    DROP(font); DROP(names); DROP(family); DROP(system); DROP(factory3); DROP(factory);
}

START_TEST(FontFamilySubstitution)
{
    run_order(FALSE);
    run_order(TRUE);
}
