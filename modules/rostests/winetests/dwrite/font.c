/*
 *    Font related tests
 *
 * Copyright 2012, 2014-2020 Nikolay Sivov for CodeWeavers
 * Copyright 2014 Aric Stewart for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <math.h>
#include <limits.h>

#define COBJMACROS

#include "windows.h"
#include "winternl.h"
#include "dwrite_3.h"
#include "initguid.h"
#include "d2d1.h"

#include "wine/test.h"

#include "font_containers.h"

#define MS_CMAP_TAG DWRITE_MAKE_OPENTYPE_TAG('c','m','a','p')
#define MS_VDMX_TAG DWRITE_MAKE_OPENTYPE_TAG('V','D','M','X')
#define MS_GASP_TAG DWRITE_MAKE_OPENTYPE_TAG('g','a','s','p')
#define MS_CPAL_TAG DWRITE_MAKE_OPENTYPE_TAG('C','P','A','L')
#define MS_OS2_TAG  DWRITE_MAKE_OPENTYPE_TAG('O','S','/','2')
#define MS_HEAD_TAG DWRITE_MAKE_OPENTYPE_TAG('h','e','a','d')
#define MS_HHEA_TAG DWRITE_MAKE_OPENTYPE_TAG('h','h','e','a')
#define MS_POST_TAG DWRITE_MAKE_OPENTYPE_TAG('p','o','s','t')
#define MS_GSUB_TAG DWRITE_MAKE_OPENTYPE_TAG('G','S','U','B')
#define MS_KERN_TAG DWRITE_MAKE_OPENTYPE_TAG('k','e','r','n')
#define MS_GLYF_TAG DWRITE_MAKE_OPENTYPE_TAG('g','l','y','f')
#define MS_CFF__TAG DWRITE_MAKE_OPENTYPE_TAG('C','F','F',' ')
#define MS_CFF2_TAG DWRITE_MAKE_OPENTYPE_TAG('C','F','F','2')
#define MS_COLR_TAG DWRITE_MAKE_OPENTYPE_TAG('C','O','L','R')
#define MS_SVG__TAG DWRITE_MAKE_OPENTYPE_TAG('S','V','G',' ')
#define MS_SBIX_TAG DWRITE_MAKE_OPENTYPE_TAG('s','b','i','x')
#define MS_MAXP_TAG DWRITE_MAKE_OPENTYPE_TAG('m','a','x','p')
#define MS_CBLC_TAG DWRITE_MAKE_OPENTYPE_TAG('C','B','L','C')

/* 'sbix' formats */
#define MS_PNG__TAG DWRITE_MAKE_OPENTYPE_TAG('p','n','g',' ')
#define MS_JPG__TAG DWRITE_MAKE_OPENTYPE_TAG('j','p','g',' ')
#define MS_TIFF_TAG DWRITE_MAKE_OPENTYPE_TAG('t','i','f','f')

#define MS_WOFF_TAG DWRITE_MAKE_OPENTYPE_TAG('w','O','F','F')
#define MS_WOF2_TAG DWRITE_MAKE_OPENTYPE_TAG('w','O','F','2')

#ifdef WORDS_BIGENDIAN
#define GET_BE_WORD(x) (x)
#define GET_BE_DWORD(x) (x)
#define GET_LE_WORD(x) RtlUshortByteSwap(x)
#define GET_LE_DWORD(x) RtlUlongByteSwap(x)
#else
#define GET_BE_WORD(x) RtlUshortByteSwap(x)
#define GET_BE_DWORD(x) RtlUlongByteSwap(x)
#define GET_LE_WORD(x) (x)
#define GET_LE_DWORD(x) (x)
#endif

#define DEFINE_EXPECT(func) \
    static BOOL expect_ ## func = FALSE, called_ ## func = FALSE

#define SET_EXPECT(func) \
    do { called_ ## func = FALSE; expect_ ## func = TRUE; } while(0)

#define CHECK_EXPECT2(func) \
    do { \
        ok(expect_ ##func, "unexpected call " #func "\n"); \
        called_ ## func = TRUE; \
    }while(0)

#define CHECK_EXPECT(func) \
    do { \
        CHECK_EXPECT2(func); \
        expect_ ## func = FALSE; \
    }while(0)

#define CHECK_CALLED(func) \
    do { \
        ok(called_ ## func, "expected " #func "\n"); \
        expect_ ## func = called_ ## func = FALSE; \
    }while(0)

#define CLEAR_CALLED(func) \
    expect_ ## func = called_ ## func = FALSE

DEFINE_EXPECT(setfillmode);

#define EXPECT_REF(obj,ref) _expect_ref((IUnknown*)obj, ref, __LINE__)
static void _expect_ref(IUnknown* obj, ULONG ref, int line)
{
    ULONG rc;
    IUnknown_AddRef(obj);
    rc = IUnknown_Release(obj);
    ok_(__FILE__,line)(rc == ref, "expected refcount %ld, got %ld\n", ref, rc);
}

#define EXPECT_REF_BROKEN(obj,ref,brokenref) _expect_ref_broken((IUnknown*)obj, ref, brokenref, __LINE__)
static void _expect_ref_broken(IUnknown* obj, ULONG ref, ULONG brokenref, int line)
{
    ULONG rc;
    IUnknown_AddRef(obj);
    rc = IUnknown_Release(obj);
    ok_(__FILE__,line)(rc == ref || broken(rc == brokenref), "expected refcount %ld, got %ld\n", ref, rc);
}

static BOOL (WINAPI *pGetFontRealizationInfo)(HDC hdc, void *);

static const WCHAR test_fontfile[] = L"wine_test_font.ttf";

/* PANOSE is 10 bytes in size, need to pack the structure properly */
#pragma pack(push,2)
typedef struct
{
    USHORT majorVersion;
    USHORT minorVersion;
    ULONG revision;
    ULONG checksumadj;
    ULONG magic;
    USHORT flags;
    USHORT unitsPerEm;
    ULONGLONG created;
    ULONGLONG modified;
    SHORT xMin;
    SHORT yMin;
    SHORT xMax;
    SHORT yMax;
    USHORT macStyle;
    USHORT lowestRecPPEM;
    SHORT direction_hint;
    SHORT index_format;
    SHORT glyphdata_format;
} TT_HEAD;

enum TT_HEAD_MACSTYLE
{
    TT_HEAD_MACSTYLE_BOLD      = 1 << 0,
    TT_HEAD_MACSTYLE_ITALIC    = 1 << 1,
    TT_HEAD_MACSTYLE_UNDERLINE = 1 << 2,
    TT_HEAD_MACSTYLE_OUTLINE   = 1 << 3,
    TT_HEAD_MACSTYLE_SHADOW    = 1 << 4,
    TT_HEAD_MACSTYLE_CONDENSED = 1 << 5,
    TT_HEAD_MACSTYLE_EXTENDED  = 1 << 6,
};

struct tt_os2
{
    USHORT version;
    SHORT xAvgCharWidth;
    USHORT usWeightClass;
    USHORT usWidthClass;
    SHORT fsType;
    SHORT ySubscriptXSize;
    SHORT ySubscriptYSize;
    SHORT ySubscriptXOffset;
    SHORT ySubscriptYOffset;
    SHORT ySuperscriptXSize;
    SHORT ySuperscriptYSize;
    SHORT ySuperscriptXOffset;
    SHORT ySuperscriptYOffset;
    SHORT yStrikeoutSize;
    SHORT yStrikeoutPosition;
    SHORT sFamilyClass;
    PANOSE panose;
    ULONG ulUnicodeRange1;
    ULONG ulUnicodeRange2;
    ULONG ulUnicodeRange3;
    ULONG ulUnicodeRange4;
    CHAR achVendID[4];
    USHORT fsSelection;
    USHORT usFirstCharIndex;
    USHORT usLastCharIndex;
    /* According to the Apple spec, original version didn't have the below fields,
     * version numbers were taken from the OpenType spec.
     */
    /* version 0 (TrueType 1.5) */
    USHORT sTypoAscender;
    USHORT sTypoDescender;
    USHORT sTypoLineGap;
    USHORT usWinAscent;
    USHORT usWinDescent;
    /* version 1 (TrueType 1.66) */
    ULONG ulCodePageRange1;
    ULONG ulCodePageRange2;
    /* version 2 (OpenType 1.2) */
    SHORT sxHeight;
    SHORT sCapHeight;
    USHORT usDefaultChar;
    USHORT usBreakChar;
    USHORT usMaxContext;
};

enum OS2_FSSELECTION {
    OS2_FSSELECTION_ITALIC           = 1 << 0,
    OS2_FSSELECTION_UNDERSCORE       = 1 << 1,
    OS2_FSSELECTION_NEGATIVE         = 1 << 2,
    OS2_FSSELECTION_OUTLINED         = 1 << 3,
    OS2_FSSELECTION_STRIKEOUT        = 1 << 4,
    OS2_FSSELECTION_BOLD             = 1 << 5,
    OS2_FSSELECTION_REGULAR          = 1 << 6,
    OS2_FSSELECTION_USE_TYPO_METRICS = 1 << 7,
    OS2_FSSELECTION_WWS              = 1 << 8,
    OS2_FSSELECTION_OBLIQUE          = 1 << 9
};

typedef struct {
    ULONG Version;
    ULONG italicAngle;
    SHORT underlinePosition;
    SHORT underlineThickness;
    ULONG fixed_pitch;
    ULONG minmemType42;
    ULONG maxmemType42;
    ULONG minmemType1;
    ULONG maxmemType1;
} TT_POST;

typedef struct {
    USHORT majorVersion;
    USHORT minorVersion;
    SHORT  ascender;
    SHORT  descender;
    SHORT  linegap;
    USHORT advanceWidthMax;
    SHORT  minLeftSideBearing;
    SHORT  minRightSideBearing;
    SHORT  xMaxExtent;
    SHORT  caretSlopeRise;
    SHORT  caretSlopeRun;
    SHORT  caretOffset;
    SHORT  reserved[4];
    SHORT  metricDataFormat;
    USHORT numberOfHMetrics;
} TT_HHEA;

typedef struct {
    DWORD version;
    WORD ScriptList;
    WORD FeatureList;
    WORD LookupList;
} GSUB_Header;

typedef struct {
    CHAR FeatureTag[4];
    WORD Feature;
} OT_FeatureRecord;

typedef struct {
    WORD FeatureCount;
    OT_FeatureRecord FeatureRecord[1];
} OT_FeatureList;

typedef struct {
    WORD FeatureParams;
    WORD LookupCount;
    WORD LookupListIndex[1];
} OT_Feature;

typedef struct {
    WORD LookupCount;
    WORD Lookup[1];
} OT_LookupList;

typedef struct {
    WORD LookupType;
    WORD LookupFlag;
    WORD SubTableCount;
    WORD SubTable[1];
} OT_LookupTable;

typedef struct {
    WORD SubstFormat;
    WORD Coverage;
    WORD DeltaGlyphID;
} GSUB_SingleSubstFormat1;

typedef struct {
    WORD SubstFormat;
    WORD Coverage;
    WORD GlyphCount;
    WORD Substitute[1];
} GSUB_SingleSubstFormat2;

typedef struct {
    WORD SubstFormat;
    WORD ExtensionLookupType;
    DWORD ExtensionOffset;
} GSUB_ExtensionPosFormat1;

typedef struct {
    WORD version;
    WORD flags;
    DWORD numStrikes;
    DWORD strikeOffset[1];
} sbix_header;

typedef struct {
    WORD ppem;
    WORD ppi;
    DWORD glyphDataOffsets[1];
} sbix_strike;

typedef struct {
    WORD originOffsetX;
    WORD originOffsetY;
    DWORD graphicType;
    BYTE data[1];
} sbix_glyph_data;

struct cblc_header
{
    WORD majorVersion;
    WORD minorVersion;
    DWORD numSizes;
};

typedef struct {
    BYTE res[12];
} sbitLineMetrics;

typedef struct {
    DWORD indexSubTableArrayOffset;
    DWORD indexTablesSize;
    DWORD numberofIndexSubTables;
    DWORD colorRef;
    sbitLineMetrics hori;
    sbitLineMetrics vert;
    WORD startGlyphIndex;
    WORD endGlyphIndex;
    BYTE ppemX;
    BYTE ppemY;
    BYTE bitDepth;
    BYTE flags;
} CBLCBitmapSizeTable;

typedef struct {
    DWORD version;
    WORD numGlyphs;
} maxp;

struct WOFFHeader
{
    ULONG  signature;
    ULONG  flavor;
    ULONG  length;
    USHORT numTables;
    USHORT reserved;
    ULONG  totalSfntSize;
    USHORT majorVersion;
    USHORT minorVersion;
    ULONG  metaOffset;
    ULONG  metaLength;
    ULONG  metaOrigLength;
    ULONG  privOffset;
    ULONG  privLength;
};

struct WOFFHeader2
{
    ULONG  signature;
    ULONG  flavor;
    ULONG  length;
    USHORT numTables;
    USHORT reserved;
    ULONG  totalSfntSize;
    ULONG  totalCompressedSize;
    USHORT majorVersion;
    USHORT minorVersion;
    ULONG  metaOffset;
    ULONG  metaLength;
    ULONG  metaOrigLength;
    ULONG  privOffset;
    ULONG  privLength;
};

struct cmap_encoding_record
{
    WORD platformID;
    WORD encodingID;
    DWORD offset;
};

struct cmap_header
{
    WORD version;
    WORD num_tables;
    struct cmap_encoding_record tables[1];
};

struct cmap_segmented_coverage_group
{
    DWORD startCharCode;
    DWORD endCharCode;
    DWORD startGlyphID;
};

struct cmap_segmented_coverage
{
    WORD format;
    WORD reserved;
    DWORD length;
    DWORD language;
    DWORD nGroups;
    struct cmap_segmented_coverage_group groups[1];
};

struct cmap_segmented_mapping_0
{
    WORD format;
    WORD length;
    WORD language;
    WORD segCountX2;
    WORD searchRange;
    WORD entrySelector;
    WORD rangeShift;
    WORD endCode[1];
};

enum opentype_cmap_table_platform
{
    OPENTYPE_CMAP_TABLE_PLATFORM_WIN = 3,
};

enum opentype_cmap_table_encoding
{
    OPENTYPE_CMAP_TABLE_ENCODING_SYMBOL = 0,
    OPENTYPE_CMAP_TABLE_ENCODING_UNICODE_BMP = 1,
    OPENTYPE_CMAP_TABLE_ENCODING_UNICODE_FULL = 10,
};

enum opentype_cmap_table_format
{
    OPENTYPE_CMAP_TABLE_SEGMENT_MAPPING = 4,
    OPENTYPE_CMAP_TABLE_SEGMENTED_COVERAGE = 12,
};

#pragma pack(pop)

static void *create_factory_iid(REFIID riid)
{
    IUnknown *factory = NULL;
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, riid, &factory);
    return factory;
}

static IDWriteFactory *create_factory(void)
{
    IDWriteFactory *factory = create_factory_iid(&IID_IDWriteFactory);
    ok(factory != NULL, "Failed to create factory.\n");
    return factory;
}

static IDWriteFontFace *create_fontface(IDWriteFactory *factory)
{
    IDWriteGdiInterop *interop;
    IDWriteFontFace *fontface;
    IDWriteFont *font;
    LOGFONTW logfont;
    HRESULT hr;

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFont_Release(font);
    IDWriteGdiInterop_Release(interop);

    return fontface;
}

static IDWriteFont *get_font(IDWriteFactory *factory, const WCHAR *name, DWRITE_FONT_STYLE style)
{
    IDWriteFontCollection *collection;
    IDWriteFontFamily *family;
    IDWriteFont *font = NULL;
    UINT32 index;
    BOOL exists;
    HRESULT hr;

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    index = ~0;
    exists = FALSE;
    hr = IDWriteFontCollection_FindFamilyName(collection, name, &index, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    if (!exists) goto not_found;

    hr = IDWriteFontCollection_GetFontFamily(collection, index, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, style, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFontFamily_Release(family);
not_found:
    IDWriteFontCollection_Release(collection);
    return font;
}

static IDWriteFont *get_tahoma_instance(IDWriteFactory *factory, DWRITE_FONT_STYLE style)
{
    IDWriteFont *font = get_font(factory, L"Tahoma", style);
    ok(font != NULL, "failed to get Tahoma\n");
    return font;
}

static WCHAR *create_testfontfile(const WCHAR *filename)
{
    static WCHAR pathW[MAX_PATH];
    DWORD written;
    HANDLE file;
    HRSRC res;
    void *ptr;

    GetTempPathW(ARRAY_SIZE(pathW), pathW);
    lstrcatW(pathW, filename);

    file = CreateFileW(pathW, GENERIC_READ|GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, 0);
    ok(file != INVALID_HANDLE_VALUE, "file creation failed, at %s, error %ld\n", wine_dbgstr_w(pathW),
        GetLastError());

    res = FindResourceA(GetModuleHandleA(NULL), (LPCSTR)MAKEINTRESOURCE(1), (LPCSTR)RT_RCDATA);
    ok( res != 0, "couldn't find resource\n" );
    ptr = LockResource( LoadResource( GetModuleHandleA(NULL), res ));
    WriteFile( file, ptr, SizeofResource( GetModuleHandleA(NULL), res ), &written, NULL );
    ok( written == SizeofResource( GetModuleHandleA(NULL), res ), "couldn't write resource\n" );
    CloseHandle( file );

    return pathW;
}

#define DELETE_FONTFILE(filename) _delete_testfontfile(filename, __LINE__)
static void _delete_testfontfile(const WCHAR *filename, int line)
{
    BOOL ret = DeleteFileW(filename);
    ok_(__FILE__,line)(ret, "failed to delete file %s, error %ld\n", wine_dbgstr_w(filename), GetLastError());
}

static void get_combined_font_name(const WCHAR *familyW, const WCHAR *faceW, WCHAR *nameW)
{
    lstrcpyW(nameW, familyW);
    lstrcatW(nameW, L" ");
    lstrcatW(nameW, faceW);
}

static BOOL has_face_variations(IDWriteFontFace *fontface)
{
    IDWriteFontFace5 *fontface5;
    BOOL ret = FALSE;

    if (SUCCEEDED(IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace5, (void **)&fontface5))) {
        ret = IDWriteFontFace5_HasVariations(fontface5);
        IDWriteFontFace5_Release(fontface5);
    }

    return ret;
}

#define check_familymodel(a,b) _check_familymodel(a,b,__LINE__)
static void _check_familymodel(void *iface_ptr, DWRITE_FONT_FAMILY_MODEL expected_model, unsigned int line)
{
    IDWriteFontCollection2 *collection;
    DWRITE_FONT_FAMILY_MODEL model;

    if (SUCCEEDED(IUnknown_QueryInterface((IUnknown *)iface_ptr, &IID_IDWriteFontCollection2, (void **)&collection)))
    {
        model = IDWriteFontCollection2_GetFontFamilyModel(collection);
        ok_(__FILE__,line)(model == expected_model, "Unexpected family model %d, expected %d.\n", model, expected_model);
        IDWriteFontCollection2_Release(collection);
    }
}

struct test_fontenumerator
{
    IDWriteFontFileEnumerator IDWriteFontFileEnumerator_iface;
    LONG ref;

    DWORD index;
    IDWriteFontFile *font_file;
};

static inline struct test_fontenumerator *impl_from_IDWriteFontFileEnumerator(IDWriteFontFileEnumerator* iface)
{
    return CONTAINING_RECORD(iface, struct test_fontenumerator, IDWriteFontFileEnumerator_iface);
}

static HRESULT WINAPI singlefontfileenumerator_QueryInterface(IDWriteFontFileEnumerator *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDWriteFontFileEnumerator))
    {
        *obj = iface;
        IDWriteFontFileEnumerator_AddRef(iface);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG WINAPI singlefontfileenumerator_AddRef(IDWriteFontFileEnumerator *iface)
{
    struct test_fontenumerator *This = impl_from_IDWriteFontFileEnumerator(iface);
    return InterlockedIncrement(&This->ref);
}

static ULONG WINAPI singlefontfileenumerator_Release(IDWriteFontFileEnumerator *iface)
{
    struct test_fontenumerator *enumerator = impl_from_IDWriteFontFileEnumerator(iface);
    ULONG ref = InterlockedDecrement(&enumerator->ref);
    if (!ref)
    {
        IDWriteFontFile_Release(enumerator->font_file);
        free(enumerator);
    }
    return ref;
}

static HRESULT WINAPI singlefontfileenumerator_GetCurrentFontFile(IDWriteFontFileEnumerator *iface, IDWriteFontFile **font_file)
{
    struct test_fontenumerator *This = impl_from_IDWriteFontFileEnumerator(iface);
    IDWriteFontFile_AddRef(This->font_file);
    *font_file = This->font_file;
    return S_OK;
}

static HRESULT WINAPI singlefontfileenumerator_MoveNext(IDWriteFontFileEnumerator *iface, BOOL *current)
{
    struct test_fontenumerator *This = impl_from_IDWriteFontFileEnumerator(iface);

    if (This->index > 1) {
        *current = FALSE;
        return S_OK;
    }

    This->index++;
    *current = TRUE;
    return S_OK;
}

static const struct IDWriteFontFileEnumeratorVtbl singlefontfileenumeratorvtbl =
{
    singlefontfileenumerator_QueryInterface,
    singlefontfileenumerator_AddRef,
    singlefontfileenumerator_Release,
    singlefontfileenumerator_MoveNext,
    singlefontfileenumerator_GetCurrentFontFile
};

static HRESULT create_enumerator(IDWriteFontFile *font_file, IDWriteFontFileEnumerator **ret)
{
    struct test_fontenumerator *enumerator;

    if (!(enumerator = calloc(1, sizeof(*enumerator))))
        return E_OUTOFMEMORY;

    enumerator->IDWriteFontFileEnumerator_iface.lpVtbl = &singlefontfileenumeratorvtbl;
    enumerator->ref = 1;
    enumerator->index = 0;
    enumerator->font_file = font_file;
    IDWriteFontFile_AddRef(font_file);

    *ret = &enumerator->IDWriteFontFileEnumerator_iface;
    return S_OK;
}

struct test_fontcollectionloader
{
    IDWriteFontCollectionLoader IDWriteFontFileCollectionLoader_iface;
    IDWriteFontFileLoader *loader;
};

static inline struct test_fontcollectionloader *impl_from_IDWriteFontFileCollectionLoader(IDWriteFontCollectionLoader* iface)
{
    return CONTAINING_RECORD(iface, struct test_fontcollectionloader, IDWriteFontFileCollectionLoader_iface);
}

static HRESULT WINAPI resourcecollectionloader_QueryInterface(IDWriteFontCollectionLoader *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDWriteFontCollectionLoader))
    {
        *obj = iface;
        IDWriteFontCollectionLoader_AddRef(iface);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG WINAPI resourcecollectionloader_AddRef(IDWriteFontCollectionLoader *iface)
{
    return 2;
}

static ULONG WINAPI resourcecollectionloader_Release(IDWriteFontCollectionLoader *iface)
{
    return 1;
}

static HRESULT WINAPI resourcecollectionloader_CreateEnumeratorFromKey(IDWriteFontCollectionLoader *iface, IDWriteFactory *factory,
    const void * collectionKey, UINT32  collectionKeySize, IDWriteFontFileEnumerator ** fontFileEnumerator)
{
    struct test_fontcollectionloader *This = impl_from_IDWriteFontFileCollectionLoader(iface);
    IDWriteFontFile *font_file;
    HRESULT hr;

    hr = IDWriteFactory_CreateCustomFontFileReference(factory, collectionKey, collectionKeySize, This->loader, &font_file);
    ok(hr == S_OK, "Failed to create custom file reference, hr %#lx.\n", hr);

    hr = create_enumerator(font_file, fontFileEnumerator);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFontFile_Release(font_file);
    return hr;
}

static const struct IDWriteFontCollectionLoaderVtbl resourcecollectionloadervtbl = {
    resourcecollectionloader_QueryInterface,
    resourcecollectionloader_AddRef,
    resourcecollectionloader_Release,
    resourcecollectionloader_CreateEnumeratorFromKey
};

/* Here is a functional custom font set of interfaces */
struct test_fontdatastream
{
    IDWriteFontFileStream IDWriteFontFileStream_iface;
    LONG ref;

    LPVOID data;
    DWORD size;
};

static inline struct test_fontdatastream *impl_from_IDWriteFontFileStream(IDWriteFontFileStream* iface)
{
    return CONTAINING_RECORD(iface, struct test_fontdatastream, IDWriteFontFileStream_iface);
}

static HRESULT WINAPI fontdatastream_QueryInterface(IDWriteFontFileStream *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDWriteFontFileStream))
    {
        *obj = iface;
        IDWriteFontFileStream_AddRef(iface);
        return S_OK;
    }
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI fontdatastream_AddRef(IDWriteFontFileStream *iface)
{
    struct test_fontdatastream *This = impl_from_IDWriteFontFileStream(iface);
    ULONG ref = InterlockedIncrement(&This->ref);
    return ref;
}

static ULONG WINAPI fontdatastream_Release(IDWriteFontFileStream *iface)
{
    struct test_fontdatastream *stream = impl_from_IDWriteFontFileStream(iface);
    ULONG refcount = InterlockedDecrement(&stream->ref);

    if (!refcount)
        free(stream);

    return refcount;
}

static HRESULT WINAPI fontdatastream_ReadFileFragment(IDWriteFontFileStream *iface, void const **fragment_start, UINT64 offset, UINT64 fragment_size, void **fragment_context)
{
    struct test_fontdatastream *This = impl_from_IDWriteFontFileStream(iface);
    *fragment_context = NULL;
    if (offset+fragment_size > This->size)
    {
        *fragment_start = NULL;
        return E_FAIL;
    }
    else
    {
        *fragment_start = (BYTE*)This->data + offset;
        return S_OK;
    }
}

static void WINAPI fontdatastream_ReleaseFileFragment(IDWriteFontFileStream *iface, void *fragment_context)
{
    /* Do Nothing */
}

static HRESULT WINAPI fontdatastream_GetFileSize(IDWriteFontFileStream *iface, UINT64 *size)
{
    struct test_fontdatastream *This = impl_from_IDWriteFontFileStream(iface);
    *size = This->size;
    return S_OK;
}

static HRESULT WINAPI fontdatastream_GetLastWriteTime(IDWriteFontFileStream *iface, UINT64 *last_writetime)
{
    return E_NOTIMPL;
}

static const IDWriteFontFileStreamVtbl fontdatastreamvtbl =
{
    fontdatastream_QueryInterface,
    fontdatastream_AddRef,
    fontdatastream_Release,
    fontdatastream_ReadFileFragment,
    fontdatastream_ReleaseFileFragment,
    fontdatastream_GetFileSize,
    fontdatastream_GetLastWriteTime
};

static HRESULT create_fontdatastream(LPVOID data, UINT size, IDWriteFontFileStream** iface)
{
    struct test_fontdatastream *object = calloc(1, sizeof(*object));
    if (!object)
        return E_OUTOFMEMORY;

    object->IDWriteFontFileStream_iface.lpVtbl = &fontdatastreamvtbl;
    object->ref = 1;
    object->data = data;
    object->size = size;

    *iface = &object->IDWriteFontFileStream_iface;

    return S_OK;
}

static HRESULT WINAPI resourcefontfileloader_QueryInterface(IDWriteFontFileLoader *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDWriteFontFileLoader))
    {
        *obj = iface;
        return S_OK;
    }
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI resourcefontfileloader_AddRef(IDWriteFontFileLoader *iface)
{
    return 2;
}

static ULONG WINAPI resourcefontfileloader_Release(IDWriteFontFileLoader *iface)
{
    return 1;
}

static HRESULT WINAPI resourcefontfileloader_CreateStreamFromKey(IDWriteFontFileLoader *iface, const void *ref_key, UINT32 key_size,
    IDWriteFontFileStream **stream)
{
    LPVOID data;
    DWORD size;
    HGLOBAL mem;

    mem = LoadResource(GetModuleHandleA(NULL), *(HRSRC*)ref_key);
    ok(mem != NULL, "Failed to lock font resource\n");
    if (mem)
    {
        size = SizeofResource(GetModuleHandleA(NULL), *(HRSRC*)ref_key);
        data = LockResource(mem);
        return create_fontdatastream(data, size, stream);
    }
    return E_FAIL;
}

static const struct IDWriteFontFileLoaderVtbl resourcefontfileloadervtbl = {
    resourcefontfileloader_QueryInterface,
    resourcefontfileloader_AddRef,
    resourcefontfileloader_Release,
    resourcefontfileloader_CreateStreamFromKey
};

static IDWriteFontFileLoader rloader = { &resourcefontfileloadervtbl };

static D2D1_BEZIER_SEGMENT g_first_outline_bezier;
static unsigned int g_outline_bezier_count;
static D2D1_POINT_2F g_startpoints[2];
static int g_startpoint_count, g_outline_line_count;

static HRESULT WINAPI test_geometrysink_QueryInterface(ID2D1SimplifiedGeometrySink *iface, REFIID riid, void **ret)
{
    if (IsEqualIID(riid, &IID_ID2D1SimplifiedGeometrySink) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *ret = iface;
        ID2D1SimplifiedGeometrySink_AddRef(iface);
        return S_OK;
    }

    *ret = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI test_geometrysink_AddRef(ID2D1SimplifiedGeometrySink *iface)
{
    return 2;
}

static ULONG WINAPI test_geometrysink_Release(ID2D1SimplifiedGeometrySink *iface)
{
    return 1;
}

static void WINAPI test_geometrysink_SetFillMode(ID2D1SimplifiedGeometrySink *iface, D2D1_FILL_MODE mode)
{
    CHECK_EXPECT(setfillmode);
    ok(mode == D2D1_FILL_MODE_WINDING, "fill mode %d\n", mode);
}

static void WINAPI test_geometrysink_SetSegmentFlags(ID2D1SimplifiedGeometrySink *iface, D2D1_PATH_SEGMENT flags)
{
    ok(0, "unexpected SetSegmentFlags() - flags %d\n", flags);
}

static void WINAPI test_geometrysink_BeginFigure(ID2D1SimplifiedGeometrySink *iface,
    D2D1_POINT_2F startPoint, D2D1_FIGURE_BEGIN figureBegin)
{
    ok(figureBegin == D2D1_FIGURE_BEGIN_FILLED, "begin figure %d\n", figureBegin);
    if (g_startpoint_count < ARRAY_SIZE(g_startpoints))
        g_startpoints[g_startpoint_count] = startPoint;
    g_startpoint_count++;
}

static void WINAPI test_geometrysink_AddLines(ID2D1SimplifiedGeometrySink *iface,
    const D2D1_POINT_2F *points, UINT32 count)
{
    g_outline_line_count += count;
}

static void WINAPI test_geometrysink_AddBeziers(ID2D1SimplifiedGeometrySink *iface,
    const D2D1_BEZIER_SEGMENT *beziers, UINT32 count)
{
    if (count && !g_outline_bezier_count)
        g_first_outline_bezier = beziers[0];
    g_outline_bezier_count += count;
}

static void WINAPI test_geometrysink_EndFigure(ID2D1SimplifiedGeometrySink *iface, D2D1_FIGURE_END figureEnd)
{
    ok(figureEnd == D2D1_FIGURE_END_CLOSED, "end figure %d\n", figureEnd);
}

static HRESULT WINAPI test_geometrysink_Close(ID2D1SimplifiedGeometrySink *iface)
{
    ok(0, "unexpected Close()\n");
    return E_NOTIMPL;
}

static const ID2D1SimplifiedGeometrySinkVtbl test_geometrysink_vtbl = {
    test_geometrysink_QueryInterface,
    test_geometrysink_AddRef,
    test_geometrysink_Release,
    test_geometrysink_SetFillMode,
    test_geometrysink_SetSegmentFlags,
    test_geometrysink_BeginFigure,
    test_geometrysink_AddLines,
    test_geometrysink_AddBeziers,
    test_geometrysink_EndFigure,
    test_geometrysink_Close
};

static void WINAPI test_geometrysink2_BeginFigure(ID2D1SimplifiedGeometrySink *iface,
    D2D1_POINT_2F startPoint, D2D1_FIGURE_BEGIN figureBegin)
{
    ok(0, "unexpected call\n");
}

static void WINAPI test_geometrysink2_AddLines(ID2D1SimplifiedGeometrySink *iface,
    const D2D1_POINT_2F *points, UINT32 count)
{
    ok(0, "unexpected call\n");
}

static void WINAPI test_geometrysink2_AddBeziers(ID2D1SimplifiedGeometrySink *iface,
    const D2D1_BEZIER_SEGMENT *beziers, UINT32 count)
{
    ok(0, "unexpected call\n");
}

static void WINAPI test_geometrysink2_EndFigure(ID2D1SimplifiedGeometrySink *iface, D2D1_FIGURE_END figureEnd)
{
    ok(0, "unexpected call\n");
}

static const ID2D1SimplifiedGeometrySinkVtbl test_geometrysink2_vtbl = {
    test_geometrysink_QueryInterface,
    test_geometrysink_AddRef,
    test_geometrysink_Release,
    test_geometrysink_SetFillMode,
    test_geometrysink_SetSegmentFlags,
    test_geometrysink2_BeginFigure,
    test_geometrysink2_AddLines,
    test_geometrysink2_AddBeziers,
    test_geometrysink2_EndFigure,
    test_geometrysink_Close
};

static ID2D1SimplifiedGeometrySink test_geomsink = { &test_geometrysink_vtbl };
static ID2D1SimplifiedGeometrySink test_geomsink2 = { &test_geometrysink2_vtbl };

static void test_CreateFontFromLOGFONT(void)
{
    IDWriteGdiInterop1 *interop1;
    IDWriteGdiInterop *interop;
    DWRITE_FONT_WEIGHT weight;
    DWRITE_FONT_STYLE style;
    IDWriteFont *font;
    LOGFONTW logfont;
    LONG weights[][2] = {
        {FW_NORMAL, DWRITE_FONT_WEIGHT_NORMAL},
        {FW_BOLD, DWRITE_FONT_WEIGHT_BOLD},
        {  0, DWRITE_FONT_WEIGHT_NORMAL},
        { 50, DWRITE_FONT_WEIGHT_NORMAL},
        {150, DWRITE_FONT_WEIGHT_NORMAL},
        {250, DWRITE_FONT_WEIGHT_NORMAL},
        {350, DWRITE_FONT_WEIGHT_NORMAL},
        {450, DWRITE_FONT_WEIGHT_NORMAL},
        {650, DWRITE_FONT_WEIGHT_BOLD},
        {750, DWRITE_FONT_WEIGHT_BOLD},
        {850, DWRITE_FONT_WEIGHT_BOLD},
        {950, DWRITE_FONT_WEIGHT_BOLD},
        {960, DWRITE_FONT_WEIGHT_BOLD},
    };
    OUTLINETEXTMETRICW otm;
    IDWriteFactory *factory;
    HRESULT hr;
    BOOL ret;
    HDC hdc;
    HFONT hfont;
    BOOL exists;
    ULONG ref;
    int i;
    UINT r;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "got %#lx\n", hr);

    if (0)
        /* null out parameter crashes this call */
        hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, NULL, NULL);

    font = (void*)0xdeadbeef;
    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, NULL, &font);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(font == NULL, "got %p\n", font);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hfont = CreateFontIndirectW(&logfont);
    hdc = CreateCompatibleDC(0);
    SelectObject(hdc, hfont);

    otm.otmSize = sizeof(otm);
    r = GetOutlineTextMetricsW(hdc, otm.otmSize, &otm);
    ok(r, "got %d\n", r);
    DeleteDC(hdc);
    DeleteObject(hfont);

    exists = TRUE;
    hr = IDWriteFont_HasCharacter(font, 0xd800, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(exists == FALSE, "got %d\n", exists);

    exists = FALSE;
    hr = IDWriteFont_HasCharacter(font, 0x20, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(exists == TRUE, "got %d\n", exists);

    /* now check properties */
    weight = IDWriteFont_GetWeight(font);
    ok(weight == DWRITE_FONT_WEIGHT_NORMAL, "got %d\n", weight);

    style = IDWriteFont_GetStyle(font);
    ok(style == DWRITE_FONT_STYLE_OBLIQUE, "got %d\n", style);
    ok(otm.otmfsSelection & 1, "got 0x%08x\n", otm.otmfsSelection);

    ret = IDWriteFont_IsSymbolFont(font);
    ok(!ret, "got %d\n", ret);

    IDWriteFont_Release(font);

    /* weight values */
    for (i = 0; i < ARRAY_SIZE(weights); i++)
    {
        memset(&logfont, 0, sizeof(logfont));
        logfont.lfHeight = 12;
        logfont.lfWidth  = 12;
        logfont.lfWeight = weights[i][0];
        lstrcpyW(logfont.lfFaceName, L"Tahoma");

        hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        weight = IDWriteFont_GetWeight(font);
        ok(weight == weights[i][1],
            "%d: got %d, expected %ld\n", i, weight, weights[i][1]);

        IDWriteFont_Release(font);
    }

    /* weight not from enum */
    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = 550;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    font = NULL;
    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    weight = IDWriteFont_GetWeight(font);
    ok(weight == DWRITE_FONT_WEIGHT_NORMAL || weight == DWRITE_FONT_WEIGHT_BOLD,
        "got %d\n", weight);

    IDWriteFont_Release(font);

    /* empty or nonexistent face name */
    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    lstrcpyW(logfont.lfFaceName, L"Blah!");

    font = (void*)0xdeadbeef;
    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == DWRITE_E_NOFONT, "Unexpected hr %#lx.\n", hr);
    ok(font == NULL, "got %p\n", font);

    /* Try with name 'Tahoma ' */
    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    lstrcpyW(logfont.lfFaceName, L"Tahoma ");

    font = (void*)0xdeadbeef;
    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == DWRITE_E_NOFONT, "Unexpected hr %#lx.\n", hr);
    ok(font == NULL, "got %p\n", font);

    /* empty string as a facename */
    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;

    font = (void*)0xdeadbeef;
    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == DWRITE_E_NOFONT, "Unexpected hr %#lx.\n", hr);
    ok(font == NULL, "got %p\n", font);

    /* IDWriteGdiInterop1::CreateFontFromLOGFONT() */
    hr = IDWriteGdiInterop_QueryInterface(interop, &IID_IDWriteGdiInterop1, (void**)&interop1);
    if (hr == S_OK) {
        memset(&logfont, 0, sizeof(logfont));
        logfont.lfHeight = 12;
        logfont.lfWidth  = 12;
        logfont.lfWeight = FW_NORMAL;
        logfont.lfItalic = 1;
        lstrcpyW(logfont.lfFaceName, L"Tahoma");

        hr = IDWriteGdiInterop1_CreateFontFromLOGFONT(interop1, &logfont, NULL, &font);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        IDWriteFont_Release(font);
        IDWriteGdiInterop1_Release(interop1);
    }
    else
        win_skip("IDWriteGdiInterop1 is not supported, skipping CreateFontFromLOGFONT() tests.\n");

    ref = IDWriteGdiInterop_Release(interop);
    ok(ref == 0, "interop is not released, %lu\n", ref);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory is not released, %lu\n", ref);
}

static void test_CreateBitmapRenderTarget(void)
{
    IDWriteBitmapRenderTarget *target, *target2;
    IDWriteBitmapRenderTarget1 *target1;
    IDWriteRenderingParams *params;
    IDWriteGdiInterop *interop;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    DWRITE_GLYPH_RUN run;
    HBITMAP hbm, hbm2;
    UINT16 glyphs[2];
    DWRITE_MATRIX m;
    DIBSECTION ds;
    XFORM xform;
    COLORREF c;
    HRESULT hr;
    FLOAT pdip;
    SIZE size;
    ULONG ref;
    UINT32 ch;
    RECT box;
    HDC hdc;
    int ret;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    target = NULL;
    hr = IDWriteGdiInterop_CreateBitmapRenderTarget(interop, NULL, 0, 0, &target);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    if (0) /* crashes on native */
        hr = IDWriteBitmapRenderTarget_GetSize(target, NULL);

    size.cx = size.cy = -1;
    hr = IDWriteBitmapRenderTarget_GetSize(target, &size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(size.cx == 0, "got %ld\n", size.cx);
    ok(size.cy == 0, "got %ld\n", size.cy);

    target2 = NULL;
    hr = IDWriteGdiInterop_CreateBitmapRenderTarget(interop, NULL, 0, 0, &target2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(target != target2, "got %p, %p\n", target2, target);
    IDWriteBitmapRenderTarget_Release(target2);

    hdc = IDWriteBitmapRenderTarget_GetMemoryDC(target);
    ok(hdc != NULL, "got %p\n", hdc);

    /* test mode */
    ret = GetGraphicsMode(hdc);
    ok(ret == GM_ADVANCED, "got %d\n", ret);

    hbm = GetCurrentObject(hdc, OBJ_BITMAP);
    ok(hbm != NULL, "got %p\n", hbm);

    /* check DIB properties */
    ret = GetObjectW(hbm, sizeof(ds), &ds);
    ok(ret == sizeof(BITMAP), "got %d\n", ret);
    ok(ds.dsBm.bmWidth == 1, "got %ld\n", ds.dsBm.bmWidth);
    ok(ds.dsBm.bmHeight == 1, "got %ld\n", ds.dsBm.bmHeight);
    ok(ds.dsBm.bmPlanes == 1, "got %d\n", ds.dsBm.bmPlanes);
    ok(ds.dsBm.bmBitsPixel == 1, "got %d\n", ds.dsBm.bmBitsPixel);
    ok(!ds.dsBm.bmBits, "got %p\n", ds.dsBm.bmBits);

    IDWriteBitmapRenderTarget_Release(target);

    hbm = GetCurrentObject(hdc, OBJ_BITMAP);
    ok(!hbm, "got %p\n", hbm);

    target = NULL;
    hr = IDWriteGdiInterop_CreateBitmapRenderTarget(interop, NULL, 10, 5, &target);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hdc = IDWriteBitmapRenderTarget_GetMemoryDC(target);
    ok(hdc != NULL, "got %p\n", hdc);

    /* test context settings */
    c = GetTextColor(hdc);
    ok(c == RGB(0, 0, 0), "got 0x%08lx\n", c);
    ret = GetBkMode(hdc);
    ok(ret == OPAQUE, "got %d\n", ret);
    c = GetBkColor(hdc);
    ok(c == RGB(255, 255, 255), "got 0x%08lx\n", c);

    hbm = GetCurrentObject(hdc, OBJ_BITMAP);
    ok(hbm != NULL, "got %p\n", hbm);

    /* check DIB properties */
    ret = GetObjectW(hbm, sizeof(ds), &ds);
    ok(ret == sizeof(ds), "got %d\n", ret);
    ok(ds.dsBm.bmWidth == 10, "got %ld\n", ds.dsBm.bmWidth);
    ok(ds.dsBm.bmHeight == 5, "got %ld\n", ds.dsBm.bmHeight);
    ok(ds.dsBm.bmPlanes == 1, "got %d\n", ds.dsBm.bmPlanes);
    ok(ds.dsBm.bmBitsPixel == 32, "got %d\n", ds.dsBm.bmBitsPixel);
    ok(ds.dsBm.bmBits != NULL, "got %p\n", ds.dsBm.bmBits);

    size.cx = size.cy = -1;
    hr = IDWriteBitmapRenderTarget_GetSize(target, &size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(size.cx == 10, "got %ld\n", size.cx);
    ok(size.cy == 5, "got %ld\n", size.cy);

    /* resize to same size */
    hr = IDWriteBitmapRenderTarget_Resize(target, 10, 5);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hbm2 = GetCurrentObject(hdc, OBJ_BITMAP);
    ok(hbm2 == hbm, "got %p, %p\n", hbm2, hbm);

    /* shrink */
    hr = IDWriteBitmapRenderTarget_Resize(target, 5, 5);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    size.cx = size.cy = -1;
    hr = IDWriteBitmapRenderTarget_GetSize(target, &size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(size.cx == 5, "got %ld\n", size.cx);
    ok(size.cy == 5, "got %ld\n", size.cy);

    hbm2 = GetCurrentObject(hdc, OBJ_BITMAP);
    ok(hbm2 != hbm, "got %p, %p\n", hbm2, hbm);

    hr = IDWriteBitmapRenderTarget_Resize(target, 20, 5);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    size.cx = size.cy = -1;
    hr = IDWriteBitmapRenderTarget_GetSize(target, &size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(size.cx == 20, "got %ld\n", size.cx);
    ok(size.cy == 5, "got %ld\n", size.cy);

    hbm2 = GetCurrentObject(hdc, OBJ_BITMAP);
    ok(hbm2 != hbm, "got %p, %p\n", hbm2, hbm);

    hr = IDWriteBitmapRenderTarget_Resize(target, 1, 5);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    size.cx = size.cy = -1;
    hr = IDWriteBitmapRenderTarget_GetSize(target, &size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(size.cx == 1, "got %ld\n", size.cx);
    ok(size.cy == 5, "got %ld\n", size.cy);

    hbm2 = GetCurrentObject(hdc, OBJ_BITMAP);
    ok(hbm2 != hbm, "got %p, %p\n", hbm2, hbm);

    ret = GetObjectW(hbm2, sizeof(ds), &ds);
    ok(ret == sizeof(ds), "got %d\n", ret);
    ok(ds.dsBm.bmWidth == 1, "got %ld\n", ds.dsBm.bmWidth);
    ok(ds.dsBm.bmHeight == 5, "got %ld\n", ds.dsBm.bmHeight);
    ok(ds.dsBm.bmPlanes == 1, "got %d\n", ds.dsBm.bmPlanes);
    ok(ds.dsBm.bmBitsPixel == 32, "got %d\n", ds.dsBm.bmBitsPixel);
    ok(ds.dsBm.bmBits != NULL, "got %p\n", ds.dsBm.bmBits);

    /* empty rectangle */
    hr = IDWriteBitmapRenderTarget_Resize(target, 0, 5);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    size.cx = size.cy = -1;
    hr = IDWriteBitmapRenderTarget_GetSize(target, &size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(size.cx == 0, "got %ld\n", size.cx);
    ok(size.cy == 5, "got %ld\n", size.cy);

    hbm2 = GetCurrentObject(hdc, OBJ_BITMAP);
    ok(hbm2 != hbm, "got %p, %p\n", hbm2, hbm);

    ret = GetObjectW(hbm2, sizeof(ds), &ds);
    ok(ret == sizeof(BITMAP), "got %d\n", ret);
    ok(ds.dsBm.bmWidth == 1, "got %ld\n", ds.dsBm.bmWidth);
    ok(ds.dsBm.bmHeight == 1, "got %ld\n", ds.dsBm.bmHeight);
    ok(ds.dsBm.bmPlanes == 1, "got %d\n", ds.dsBm.bmPlanes);
    ok(ds.dsBm.bmBitsPixel == 1, "got %d\n", ds.dsBm.bmBitsPixel);
    ok(!ds.dsBm.bmBits, "got %p\n", ds.dsBm.bmBits);

    /* transform tests, current hdc transform is not immediately affected */
    if (0) /* crashes on native */
        hr = IDWriteBitmapRenderTarget_GetCurrentTransform(target, NULL);

    memset(&m, 0xcc, sizeof(m));
    hr = IDWriteBitmapRenderTarget_GetCurrentTransform(target, &m);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(m.m11 == 1.0 && m.m22 == 1.0 && m.m12 == 0.0 && m.m21 == 0.0, "got %.1f,%.1f,%.1f,%.1f\n", m.m11, m.m22, m.m12, m.m21);
    ok(m.dx == 0.0 && m.dy == 0.0, "got %.1f,%.1f\n", m.dx, m.dy);
    ret = GetWorldTransform(hdc, &xform);
    ok(ret, "got %d\n", ret);
    ok(xform.eM11 == 1.0 && xform.eM22 == 1.0 && xform.eM12 == 0.0 && xform.eM21 == 0.0, "got wrong transform\n");
    ok(xform.eDx == 0.0 && xform.eDy == 0.0, "got %.1f,%.1f\n", xform.eDx, xform.eDy);

    memset(&m, 0, sizeof(m));
    hr = IDWriteBitmapRenderTarget_SetCurrentTransform(target, &m);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&m, 0xcc, sizeof(m));
    hr = IDWriteBitmapRenderTarget_GetCurrentTransform(target, &m);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(m.m11 == 0.0 && m.m22 == 0.0 && m.m12 == 0.0 && m.m21 == 0.0, "got %.1f,%.1f,%.1f,%.1f\n", m.m11, m.m22, m.m12, m.m21);
    ok(m.dx == 0.0 && m.dy == 0.0, "got %.1f,%.1f\n", m.dx, m.dy);
    ret = GetWorldTransform(hdc, &xform);
    ok(ret, "got %d\n", ret);
    ok(xform.eM11 == 1.0 && xform.eM22 == 1.0 && xform.eM12 == 0.0 && xform.eM21 == 0.0, "got wrong transform\n");
    ok(xform.eDx == 0.0 && xform.eDy == 0.0, "got %.1f,%.1f\n", xform.eDx, xform.eDy);

    memset(&m, 0, sizeof(m));
    m.m11 = 2.0; m.m22 = 1.0;
    hr = IDWriteBitmapRenderTarget_SetCurrentTransform(target, &m);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ret = GetWorldTransform(hdc, &xform);
    ok(ret, "got %d\n", ret);
    ok(xform.eM11 == 1.0 && xform.eM22 == 1.0 && xform.eM12 == 0.0 && xform.eM21 == 0.0, "got wrong transform\n");
    ok(xform.eDx == 0.0 && xform.eDy == 0.0, "got %.1f,%.1f\n", xform.eDx, xform.eDy);

    hr = IDWriteBitmapRenderTarget_SetCurrentTransform(target, NULL);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&m, 0xcc, sizeof(m));
    hr = IDWriteBitmapRenderTarget_GetCurrentTransform(target, &m);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(m.m11 == 1.0 && m.m22 == 1.0 && m.m12 == 0.0 && m.m21 == 0.0, "got %.1f,%.1f,%.1f,%.1f\n", m.m11, m.m22, m.m12, m.m21);
    ok(m.dx == 0.0 && m.dy == 0.0, "got %.1f,%.1f\n", m.dx, m.dy);

    /* pixels per dip */
    pdip = IDWriteBitmapRenderTarget_GetPixelsPerDip(target);
    ok(pdip == 1.0, "got %.2f\n", pdip);

    hr = IDWriteBitmapRenderTarget_SetPixelsPerDip(target, 2.0);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteBitmapRenderTarget_SetPixelsPerDip(target, -1.0);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteBitmapRenderTarget_SetPixelsPerDip(target, 0.0);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    pdip = IDWriteBitmapRenderTarget_GetPixelsPerDip(target);
    ok(pdip == 2.0, "got %.2f\n", pdip);

    hr = IDWriteBitmapRenderTarget_QueryInterface(target, &IID_IDWriteBitmapRenderTarget1, (void**)&target1);
    if (hr == S_OK) {
        DWRITE_TEXT_ANTIALIAS_MODE mode;

        mode = IDWriteBitmapRenderTarget1_GetTextAntialiasMode(target1);
        ok(mode == DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE, "got %d\n", mode);

        hr = IDWriteBitmapRenderTarget1_SetTextAntialiasMode(target1, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE+1);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        mode = IDWriteBitmapRenderTarget1_GetTextAntialiasMode(target1);
        ok(mode == DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE, "got %d\n", mode);

        hr = IDWriteBitmapRenderTarget1_SetTextAntialiasMode(target1, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        mode = IDWriteBitmapRenderTarget1_GetTextAntialiasMode(target1);
        ok(mode == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, "got %d\n", mode);

        IDWriteBitmapRenderTarget1_Release(target1);
    }
    else
        win_skip("IDWriteBitmapRenderTarget1 is not supported.\n");

    /* DrawGlyphRun() argument validation. */
    hr = IDWriteBitmapRenderTarget_Resize(target, 16, 16);
    ok(hr == S_OK, "Failed to resize target, hr %#lx.\n", hr);

    fontface = create_fontface(factory);

    ch = 'A';
    glyphs[0] = 0;
    hr = IDWriteFontFace_GetGlyphIndices(fontface, &ch, 1, glyphs);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(glyphs[0] > 0, "got %u\n", glyphs[0]);
    glyphs[1] = glyphs[0];

    memset(&run, 0, sizeof(run));
    run.fontFace = fontface;
    run.fontEmSize = 12.0f;
    run.glyphCount = 2;
    run.glyphIndices = glyphs;

    hr = IDWriteFactory_CreateCustomRenderingParams(factory, 1.0f, 0.0f, 0.0f, DWRITE_PIXEL_GEOMETRY_FLAT,
            DWRITE_RENDERING_MODE_DEFAULT, &params);
    ok(hr == S_OK, "Failed to create rendering params, hr %#lx.\n", hr);

    hr = IDWriteBitmapRenderTarget_DrawGlyphRun(target, 0.0f, 0.0f, DWRITE_MEASURING_MODE_NATURAL,
        &run, NULL, RGB(255, 0, 0), NULL);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteBitmapRenderTarget_DrawGlyphRun(target, 0.0f, 0.0f, DWRITE_MEASURING_MODE_GDI_NATURAL + 1,
        &run, NULL, RGB(255, 0, 0), NULL);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteBitmapRenderTarget_DrawGlyphRun(target, 0.0f, 0.0f, DWRITE_MEASURING_MODE_GDI_NATURAL + 1,
        &run, params, RGB(255, 0, 0), NULL);
    ok(hr == E_INVALIDARG || broken(hr == S_OK) /* Vista */, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteBitmapRenderTarget_DrawGlyphRun(target, 0.0f, 0.0f, DWRITE_MEASURING_MODE_GDI_NATURAL,
        &run, params, RGB(255, 0, 0), NULL);
    ok(hr == S_OK, "Failed to draw a run, hr %#lx.\n", hr);

    /* Glyph bitmap outside of the target bitmap. */
    SetRectEmpty(&box);
    hr = IDWriteBitmapRenderTarget_DrawGlyphRun(target, -500.0f, -500.0f, DWRITE_MEASURING_MODE_GDI_NATURAL,
       &run, params, RGB(255, 0, 0), &box);
    ok(hr == S_OK, "Failed to draw a run, hr %#lx.\n", hr);
    ok(!IsRectEmpty(&box), "Got unexpected rectangle %s.\n", wine_dbgstr_rect(&box));

    IDWriteRenderingParams_Release(params);

    /* Zero sized target returns earlier. */
    hr = IDWriteBitmapRenderTarget_Resize(target, 0, 16);
    ok(hr == S_OK, "Failed to resize target, hr %#lx.\n", hr);

    hr = IDWriteBitmapRenderTarget_DrawGlyphRun(target, 0.0f, 0.0f, DWRITE_MEASURING_MODE_NATURAL,
        &run, NULL, RGB(255, 0, 0), NULL);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteBitmapRenderTarget_DrawGlyphRun(target, 0.0f, 0.0f, DWRITE_MEASURING_MODE_GDI_NATURAL + 1,
        &run, params, RGB(255, 0, 0), NULL);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFontFace_Release(fontface);

    ref = IDWriteBitmapRenderTarget_Release(target);
    ok(ref == 0, "render target not released, %lu\n", ref);
    ref = IDWriteGdiInterop_Release(interop);
    ok(ref == 0, "interop not released, %lu\n", ref);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetFontFamily(void)
{
    IDWriteFontCollection *collection, *collection2;
    IDWriteFontCollection *syscoll;
    IDWriteFontCollection2 *coll2;
    IDWriteFontFamily *family, *family2;
    IDWriteFontFamily1 *family1;
    IDWriteGdiInterop *interop;
    IDWriteFont *font, *font2;
    IDWriteFactory *factory;
    LOGFONTW logfont;
    ULONG ref, count;
    HRESULT hr;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_GetSystemFontCollection(factory, &syscoll, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(font2 != font, "got %p, %p\n", font2, font);

    if (0) /* crashes on native */
        hr = IDWriteFont_GetFontFamily(font, NULL);

    EXPECT_REF(font, 1);
    hr = IDWriteFont_GetFontFamily(font, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(font, 1);
    EXPECT_REF(family, 2);

    hr = IDWriteFont_GetFontFamily(font, &family2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(family2 == family, "got %p, previous %p\n", family2, family);
    EXPECT_REF(font, 1);
    EXPECT_REF(family, 3);
    IDWriteFontFamily_Release(family2);

    hr = IDWriteFont_QueryInterface(font, &IID_IDWriteFontFamily, (void**)&family2);
    ok(hr == E_NOINTERFACE, "Unexpected hr %#lx.\n", hr);
    ok(family2 == NULL, "got %p\n", family2);

    hr = IDWriteFont_GetFontFamily(font2, &family2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(family2 != family, "got %p, %p\n", family2, family);

    collection = NULL;
    hr = IDWriteFontFamily_GetFontCollection(family, &collection);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    collection2 = NULL;
    hr = IDWriteFontFamily_GetFontCollection(family2, &collection2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(collection == collection2, "got %p, %p\n", collection, collection2);
    ok(collection == syscoll, "got %p, %p\n", collection, syscoll);

    IDWriteFont_Release(font);
    IDWriteFont_Release(font2);

    hr = IDWriteFontFamily_QueryInterface(family, &IID_IDWriteFontFamily1, (void**)&family1);
    if (hr == S_OK) {
        IDWriteFontFaceReference *ref, *ref1;
        IDWriteFontList1 *fontlist1;
        IDWriteFontList2 *fontlist2;
        IDWriteFontList *fontlist;
        IDWriteFont3 *font3;
        IDWriteFont1 *font1;

        font3 = (void*)0xdeadbeef;
        hr = IDWriteFontFamily1_GetFont(family1, ~0u, &font3);
        ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
        ok(font3 == NULL, "got %p\n", font3);

        hr = IDWriteFontFamily1_GetFont(family1, 0, &font3);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFont3_QueryInterface(font3, &IID_IDWriteFont, (void**)&font);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        IDWriteFont_Release(font);

        hr = IDWriteFont3_QueryInterface(font3, &IID_IDWriteFont1, (void**)&font1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        IDWriteFont1_Release(font1);

        hr = IDWriteFontFamily1_QueryInterface(family1, &IID_IDWriteFontList1, (void **)&fontlist1);
        ok(hr == S_OK || broken(hr == E_NOINTERFACE), "Failed to get interface, hr %#lx.\n", hr);
        if (hr == S_OK) {
            hr = IDWriteFontFamily1_QueryInterface(family1, &IID_IDWriteFontList, (void **)&fontlist);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(fontlist == (IDWriteFontList *)fontlist1, "Unexpected interface pointer.\n");
            ok(fontlist != (IDWriteFontList *)family1, "Unexpected interface pointer.\n");
            ok(fontlist != (IDWriteFontList *)family, "Unexpected interface pointer.\n");

            if (SUCCEEDED(IDWriteFontFamily1_QueryInterface(family1, &IID_IDWriteFontList2, (void **)&fontlist2)))
            {
                IDWriteFontSet1 *fontset = NULL, *fontset2 = NULL;

                ok(fontlist == (IDWriteFontList *)fontlist2, "Unexpected interface pointer.\n");

                hr = IDWriteFontList2_GetFontSet(fontlist2, &fontset);
                ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

                hr = IDWriteFontList2_GetFontSet(fontlist2, &fontset2);
                ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                ok(fontset != fontset2, "Unexpected instance.\n");

                IDWriteFontSet1_Release(fontset2);
                IDWriteFontSet1_Release(fontset);

                IDWriteFontList2_Release(fontlist2);
            }
            else
                win_skip("IDWriteFontList2 is not supported.\n");

            IDWriteFontList1_Release(fontlist1);
            IDWriteFontList_Release(fontlist);
        }

        hr = IDWriteFontFamily1_QueryInterface(family1, &IID_IDWriteFontList, (void**)&fontlist);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        IDWriteFontList_Release(fontlist);

        IDWriteFont3_Release(font3);

        hr = IDWriteFontFamily1_GetFontFaceReference(family1, 0, &ref);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily1_GetFontFaceReference(family1, 0, &ref1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(ref != ref1, "got %p, %p\n", ref, ref1);

        IDWriteFontFaceReference_Release(ref);
        IDWriteFontFaceReference_Release(ref1);

        IDWriteFontFamily1_Release(family1);
    }
    else
        win_skip("IDWriteFontFamily1 is not supported.\n");

    /* IDWriteFontCollection2::GetFontFamily() */
    if (SUCCEEDED(IDWriteFontCollection_QueryInterface(syscoll, &IID_IDWriteFontCollection2, (void **)&coll2)))
    {
        IDWriteFontFamily2 *family2;

        count = IDWriteFontCollection2_GetFontFamilyCount(coll2);
        ok(!!count, "Unexpected family count.\n");

        family2 = (void *)0xdeadbeef;
        hr = IDWriteFontCollection2_GetFontFamily(coll2, count, &family2);
        ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
        ok(!family2, "Unexpected pointer.\n");

        hr = IDWriteFontCollection2_GetFontFamily(coll2, 0, &family2);
        ok(hr == S_OK, "Failed to get family, hr %#lx.\n", hr);
        IDWriteFontFamily2_Release(family2);

        IDWriteFontCollection2_Release(coll2);
    }
    else
        win_skip("IDWriteFontCollection2 is not supported.\n");

    IDWriteFontCollection_Release(syscoll);
    IDWriteFontCollection_Release(collection2);
    IDWriteFontCollection_Release(collection);
    IDWriteFontFamily_Release(family2);
    IDWriteFontFamily_Release(family);
    IDWriteGdiInterop_Release(interop);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetFamilyNames(void)
{
    IDWriteLocalizedStrings *names, *names2;
    IDWriteFontFace3 *fontface3;
    IDWriteGdiInterop *interop;
    IDWriteFontFamily *family;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFont *font;
    LOGFONTW logfont;
    WCHAR buffer[100];
    HRESULT hr;
    UINT32 len;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFont_GetFontFamily(font, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    if (0) /* crashes on native */
        hr = IDWriteFontFamily_GetFamilyNames(family, NULL);

    hr = IDWriteFontFamily_GetFamilyNames(family, &names);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(names, 1);

    hr = IDWriteFontFamily_GetFamilyNames(family, &names2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(names2, 1);
    ok(names != names2, "got %p, was %p\n", names2, names);

    IDWriteLocalizedStrings_Release(names2);

    /* GetStringLength */
    if (0) /* crashes on native */
        hr = IDWriteLocalizedStrings_GetStringLength(names, 0, NULL);

    len = 100;
    hr = IDWriteLocalizedStrings_GetStringLength(names, 10, &len);
    ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
    ok(len == (UINT32)-1, "got %u\n", len);

    len = 0;
    hr = IDWriteLocalizedStrings_GetStringLength(names, 0, &len);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(len > 0, "got %u\n", len);

    /* GetString */
    hr = IDWriteLocalizedStrings_GetString(names, 0, NULL, 0);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteLocalizedStrings_GetString(names, 10, NULL, 0);
    ok(FAILED(hr), "Unexpected hr %#lx.\n", hr);

    if (0)
        hr = IDWriteLocalizedStrings_GetString(names, 0, NULL, 100);

    buffer[0] = 1;
    hr = IDWriteLocalizedStrings_GetString(names, 10, buffer, 100);
    ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
    ok(buffer[0] == 0, "got %x\n", buffer[0]);

    buffer[0] = 1;
    hr = IDWriteLocalizedStrings_GetString(names, 0, buffer, len-1);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(buffer[0] == 0 || broken(buffer[0] == 'T'), "Unexpected buffer contents, %#x.\n", buffer[0]);

    buffer[0] = 1;
    hr = IDWriteLocalizedStrings_GetString(names, 0, buffer, len);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(buffer[0] == 0 || broken(buffer[0] == 'T'), "Unexpected buffer contents, %#x.\n", buffer[0]);

    buffer[0] = 0;
    hr = IDWriteLocalizedStrings_GetString(names, 0, buffer, len+1);
    ok(hr == S_OK, "Failed to get a string, hr %#lx.\n", hr);
    ok(!lstrcmpW(buffer, L"Tahoma"), "Unexpected family name %s.\n", wine_dbgstr_w(buffer));

    IDWriteLocalizedStrings_Release(names);

    /* GetFamilyNames() on font face */
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Failed to create fontface, hr %#lx.\n", hr);

    if (SUCCEEDED(IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace3, (void **)&fontface3)))
    {
        hr = IDWriteFontFace3_GetFamilyNames(fontface3, &names);
        ok(hr == S_OK, "Failed to get family names, hr %#lx.\n", hr);

        buffer[0] = 0;
        hr = IDWriteLocalizedStrings_GetString(names, 0, buffer, len+1);
        ok(hr == S_OK, "Failed to get a string, hr %#lx.\n", hr);
        ok(!lstrcmpW(buffer, L"Tahoma"), "Unexpected family name %s.\n", wine_dbgstr_w(buffer));

        IDWriteLocalizedStrings_Release(names);
        IDWriteFontFace3_Release(fontface3);
    }
    else
        win_skip("IDWriteFontFace3::GetFamilyNames() is not supported.\n");

    IDWriteFontFace_Release(fontface);

    IDWriteFontFamily_Release(family);
    IDWriteFont_Release(font);
    IDWriteGdiInterop_Release(interop);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_CreateFontFace(void)
{
    IDWriteFontFace *fontface, *fontface2;
    IDWriteFontCollection *collection;
    DWRITE_FONT_FILE_TYPE file_type;
    DWRITE_FONT_FACE_TYPE face_type;
    IDWriteFontFace5 *fontface5;
    IDWriteGdiInterop *interop;
    IDWriteFont *font, *font2;
    IDWriteFontFamily *family;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    BOOL supported, ret;
    LOGFONTW logfont;
    UINT32 count;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    font = NULL;
    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    font2 = NULL;
    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(font != font2, "got %p, %p\n", font, font2);

    hr = IDWriteFont_QueryInterface(font, &IID_IDWriteFontFace, (void**)&fontface);
    ok(hr == E_NOINTERFACE, "Unexpected hr %#lx.\n", hr);

    if (0) /* crashes on native */
        hr = IDWriteFont_CreateFontFace(font, NULL);

    fontface = NULL;
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    fontface2 = NULL;
    hr = IDWriteFont_CreateFontFace(font, &fontface2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(fontface == fontface2, "got %p, was %p\n", fontface2, fontface);
    IDWriteFontFace_Release(fontface2);

    fontface2 = NULL;
    hr = IDWriteFont_CreateFontFace(font2, &fontface2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(fontface == fontface2, "got %p, was %p\n", fontface2, fontface);
    IDWriteFontFace_Release(fontface2);

    IDWriteFont_Release(font2);
    IDWriteFont_Release(font);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFont, (void**)&font);
    ok(hr == E_NOINTERFACE || broken(hr == E_NOTIMPL), "Unexpected hr %#lx.\n", hr);

    IDWriteFontFace_Release(fontface);
    IDWriteGdiInterop_Release(interop);

    /* Create from system collection */
    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontCollection_GetFontFamily(collection, 0, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    font = NULL;
    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    font2 = NULL;
    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(font != font2, "got %p, %p\n", font, font2);

    fontface = NULL;
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    fontface2 = NULL;
    hr = IDWriteFont_CreateFontFace(font2, &fontface2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(fontface == fontface2, "got %p, was %p\n", fontface2, fontface);

    /* Trivial equality test */
    if (SUCCEEDED(IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace5, (void **)&fontface5)))
    {
        ret = IDWriteFontFace5_Equals(fontface5, fontface2);
        ok(ret, "Unexpected result %d.\n", ret);
        IDWriteFontFace5_Release(fontface5);
    }

    IDWriteFontFace_Release(fontface);
    IDWriteFontFace_Release(fontface2);
    IDWriteFont_Release(font2);
    IDWriteFont_Release(font);
    IDWriteFontFamily_Release(family);
    IDWriteFontCollection_Release(collection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu.\n", ref);

    /* IDWriteFactory::CreateFontFace() */
    path = create_testfontfile(test_fontfile);
    factory = create_factory();

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    supported = FALSE;
    file_type = DWRITE_FONT_FILE_TYPE_UNKNOWN;
    face_type = DWRITE_FONT_FACE_TYPE_CFF;
    count = 0;
    hr = IDWriteFontFile_Analyze(file, &supported, &file_type, &face_type, &count);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(supported == TRUE, "got %i\n", supported);
    ok(file_type == DWRITE_FONT_FILE_TYPE_TRUETYPE, "got %i\n", file_type);
    ok(face_type == DWRITE_FONT_FACE_TYPE_TRUETYPE, "got %i\n", face_type);
    ok(count == 1, "got %i\n", count);

    /* invalid simulation flags */
    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_CFF, 1, &file, 0, ~0u, &fontface);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_CFF, 1, &file, 0, 0xf, &fontface);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    /* try mismatching face type, the one that's not supported */
    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_CFF, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == DWRITE_E_FILEFORMAT, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, 0,
        DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == DWRITE_E_FILEFORMAT || broken(hr == E_FAIL) /* < win10 */, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_RAW_CFF, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    todo_wine
    ok(hr == DWRITE_E_UNSUPPORTEDOPERATION || broken(hr == E_INVALIDARG) /* older versions */, "Unexpected hr %#lx.\n", hr);

    fontface = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TYPE1, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(fontface == NULL, "got %p\n", fontface);

    fontface = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_VECTOR, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(fontface == NULL, "got %p\n", fontface);

    fontface = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_BITMAP, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(fontface == NULL, "got %p\n", fontface);

    fontface = NULL;
    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_UNKNOWN, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    todo_wine
    ok(hr == S_OK || broken(hr == E_INVALIDARG) /* < win10 */, "Unexpected hr %#lx.\n", hr);
    if (hr == S_OK) {
        ok(fontface != NULL, "got %p\n", fontface);
        face_type = IDWriteFontFace_GetType(fontface);
        ok(face_type == DWRITE_FONT_FACE_TYPE_TRUETYPE, "got %d\n", face_type);
        IDWriteFontFace_Release(fontface);
    }

    IDWriteFontFile_Release(file);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu.\n", ref);
    DELETE_FONTFILE(path);
}

static void get_expected_font_metrics(IDWriteFontFace *fontface, DWRITE_FONT_METRICS1 *metrics)
{
    void *os2_context, *head_context, *post_context, *hhea_context;
    const struct tt_os2 *tt_os2;
    const TT_HEAD *tt_head;
    const TT_POST *tt_post;
    const TT_HHEA *tt_hhea;
    UINT32 size;
    BOOL exists;
    HRESULT hr;

    memset(metrics, 0, sizeof(*metrics));

    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_OS2_TAG, (const void **)&tt_os2, &size, &os2_context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_HEAD_TAG, (const void**)&tt_head, &size, &head_context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_HHEA_TAG, (const void**)&tt_hhea, &size, &hhea_context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_POST_TAG, (const void**)&tt_post, &size, &post_context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    if (tt_head) {
        metrics->designUnitsPerEm = GET_BE_WORD(tt_head->unitsPerEm);
        metrics->glyphBoxLeft = GET_BE_WORD(tt_head->xMin);
        metrics->glyphBoxTop = GET_BE_WORD(tt_head->yMax);
        metrics->glyphBoxRight = GET_BE_WORD(tt_head->xMax);
        metrics->glyphBoxBottom = GET_BE_WORD(tt_head->yMin);
    }

    if (tt_os2) {
        if (GET_BE_WORD(tt_os2->fsSelection) & OS2_FSSELECTION_USE_TYPO_METRICS) {
            SHORT descent = GET_BE_WORD(tt_os2->sTypoDescender);
            metrics->ascent = GET_BE_WORD(tt_os2->sTypoAscender);
            metrics->descent = descent < 0 ? -descent : 0;
            metrics->lineGap = GET_BE_WORD(tt_os2->sTypoLineGap);
            metrics->hasTypographicMetrics = TRUE;
        }
        else {
            metrics->ascent  = GET_BE_WORD(tt_os2->usWinAscent);
            /* Some fonts have usWinDescent value stored as signed short, which could be wrongly
               interpreted as large unsigned value. */
            metrics->descent = abs((SHORT)GET_BE_WORD(tt_os2->usWinDescent));

            if (tt_hhea) {
                SHORT descender = (SHORT)GET_BE_WORD(tt_hhea->descender);
                INT32 linegap;

                linegap = GET_BE_WORD(tt_hhea->ascender) + abs(descender) + GET_BE_WORD(tt_hhea->linegap) -
                    metrics->ascent - metrics->descent;
                metrics->lineGap = linegap > 0 ? linegap : 0;
            }
        }

        metrics->strikethroughPosition  = GET_BE_WORD(tt_os2->yStrikeoutPosition);
        metrics->strikethroughThickness = GET_BE_WORD(tt_os2->yStrikeoutSize);

        metrics->subscriptPositionX = GET_BE_WORD(tt_os2->ySubscriptXOffset);
        metrics->subscriptPositionY = -GET_BE_WORD(tt_os2->ySubscriptYOffset);
        metrics->subscriptSizeX = GET_BE_WORD(tt_os2->ySubscriptXSize);
        metrics->subscriptSizeY = GET_BE_WORD(tt_os2->ySubscriptYSize);
        metrics->superscriptPositionX = GET_BE_WORD(tt_os2->ySuperscriptXOffset);
        metrics->superscriptPositionY = GET_BE_WORD(tt_os2->ySuperscriptYOffset);
        metrics->superscriptSizeX = GET_BE_WORD(tt_os2->ySuperscriptXSize);
        metrics->superscriptSizeY = GET_BE_WORD(tt_os2->ySuperscriptYSize);
    }
    else {
        metrics->strikethroughPosition = metrics->designUnitsPerEm / 3;
        if (tt_hhea) {
            metrics->ascent = GET_BE_WORD(tt_hhea->ascender);
            metrics->descent = abs((SHORT)GET_BE_WORD(tt_hhea->descender));
        }
    }

    if (tt_post) {
        metrics->underlinePosition = GET_BE_WORD(tt_post->underlinePosition);
        metrics->underlineThickness = GET_BE_WORD(tt_post->underlineThickness);
    }

    if (metrics->underlineThickness == 0)
        metrics->underlineThickness = (metrics->designUnitsPerEm + 7) / 14;
    if (metrics->strikethroughThickness == 0)
        metrics->strikethroughThickness = metrics->underlineThickness;

    if (tt_os2)
        IDWriteFontFace_ReleaseFontTable(fontface, os2_context);
    if (tt_head)
        IDWriteFontFace_ReleaseFontTable(fontface, head_context);
    if (tt_hhea)
        IDWriteFontFace_ReleaseFontTable(fontface, hhea_context);
    if (tt_post)
        IDWriteFontFace_ReleaseFontTable(fontface, post_context);
}

static void check_font_metrics(const WCHAR *nameW, IDWriteFontFace *fontface, const DWRITE_FONT_METRICS1 *expected)
{
    IDWriteFontFace1 *fontface1 = NULL;
    DWRITE_FONT_METRICS1 metrics;
    DWORD simulations;
    BOOL has_metrics1;

    has_metrics1 = SUCCEEDED(IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void **)&fontface1));
    simulations = IDWriteFontFace_GetSimulations(fontface);

    if (fontface1) {
        IDWriteFontFace1_GetMetrics(fontface1, &metrics);
        IDWriteFontFace1_Release(fontface1);
    }
    else
        IDWriteFontFace_GetMetrics(fontface, (DWRITE_FONT_METRICS *)&metrics);

    winetest_push_context("Font %s", wine_dbgstr_w(nameW));

    ok(metrics.designUnitsPerEm == expected->designUnitsPerEm, "designUnitsPerEm %u, expected %u.\n",
            metrics.designUnitsPerEm, expected->designUnitsPerEm);
    ok(metrics.ascent == expected->ascent, "ascent %u, expected %u.\n", metrics.ascent, expected->ascent);
    ok(metrics.descent == expected->descent, "descent %u, expected %u.\n", metrics.descent, expected->descent);
    ok(metrics.lineGap == expected->lineGap, "lineGap %d, expected %d.\n", metrics.lineGap, expected->lineGap);
    ok(metrics.underlinePosition == expected->underlinePosition, "underlinePosition %d, expected %d.\n",
            metrics.underlinePosition, expected->underlinePosition);
    ok(metrics.underlineThickness == expected->underlineThickness, "underlineThickness %u, expected %u.\n",
            metrics.underlineThickness, expected->underlineThickness);
    ok(metrics.strikethroughPosition == expected->strikethroughPosition, "strikethroughPosition %d, expected %d.\n",
            metrics.strikethroughPosition, expected->strikethroughPosition);
    ok(metrics.strikethroughThickness == expected->strikethroughThickness, "strikethroughThickness %u, "
            "expected %u.\n", metrics.strikethroughThickness, expected->strikethroughThickness);

    if (has_metrics1)
    {
        /* For simulated faces metrics are adjusted. Enable tests when exact pattern is understood. */
        if (simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE)
        {
            winetest_pop_context();
            return;
        }

        ok(metrics.hasTypographicMetrics == expected->hasTypographicMetrics, "hasTypographicMetrics %d, "
                "expected %d.\n", metrics.hasTypographicMetrics, expected->hasTypographicMetrics);
        ok(metrics.glyphBoxLeft == expected->glyphBoxLeft, "glyphBoxLeft %d, expected %d.\n",
                metrics.glyphBoxLeft, expected->glyphBoxLeft);
        ok(metrics.glyphBoxTop == expected->glyphBoxTop, "glyphBoxTop %d, expected %d.\n",
                metrics.glyphBoxTop, expected->glyphBoxTop);
        ok(metrics.glyphBoxRight == expected->glyphBoxRight, "glyphBoxRight %d, expected %d.\n",
                metrics.glyphBoxRight, expected->glyphBoxRight);
        ok(metrics.glyphBoxBottom == expected->glyphBoxBottom, "glyphBoxBottom %d, expected %d.\n",
                metrics.glyphBoxBottom, expected->glyphBoxBottom);

        ok(metrics.subscriptPositionX == expected->subscriptPositionX, "subscriptPositionX %d, expected %d.\n",
                metrics.subscriptPositionX, expected->subscriptPositionX);
        ok(metrics.subscriptPositionY == expected->subscriptPositionY, "subscriptPositionY %d, expected %d.\n",
                metrics.subscriptPositionY, expected->subscriptPositionY);
        ok(metrics.subscriptSizeX == expected->subscriptSizeX, "subscriptSizeX %d, expected %d.\n",
                metrics.subscriptSizeX, expected->subscriptSizeX);
        ok(metrics.subscriptSizeY == expected->subscriptSizeY, "subscriptSizeY %d, expected %d.\n",
                metrics.subscriptSizeY, expected->subscriptSizeY);
        ok(metrics.superscriptPositionX == expected->superscriptPositionX, "superscriptPositionX %d, expected %d.\n",
                metrics.superscriptPositionX, expected->superscriptPositionX);
        ok(metrics.superscriptPositionY == expected->superscriptPositionY, "superscriptPositionY %d, expected %d.\n",
                metrics.superscriptPositionY, expected->superscriptPositionY);
        ok(metrics.superscriptSizeX == expected->superscriptSizeX, "superscriptSizeX %d, expected %d.\n",
                metrics.superscriptSizeX, expected->superscriptSizeX);
        ok(metrics.superscriptSizeY == expected->superscriptSizeY, "superscriptSizeY %d, expected %d.\n",
                metrics.superscriptSizeY, expected->superscriptSizeY);
    }

    winetest_pop_context();
}

static void get_enus_string(IDWriteLocalizedStrings *strings, WCHAR *buff, UINT32 size)
{
    BOOL exists = FALSE;
    UINT32 index;
    HRESULT hr;

    hr = IDWriteLocalizedStrings_FindLocaleName(strings, L"en-us", &index, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    if (!exists)
        index = 0;
    hr = IDWriteLocalizedStrings_GetString(strings, index, buff, size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
}

static void test_GetMetrics(void)
{
    DWRITE_FONT_METRICS metrics, metrics2;
    IDWriteFontCollection *syscollection;
    IDWriteGdiInterop *interop;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    OUTLINETEXTMETRICW otm;
    IDWriteFontFile *file;
    IDWriteFont1 *font1;
    IDWriteFont *font;
    LOGFONTW logfont;
    UINT32 count, i;
    HRESULT hr;
    HDC hdc;
    HFONT hfont;
    ULONG ref;
    int ret;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hfont = CreateFontIndirectW(&logfont);
    hdc = CreateCompatibleDC(0);
    SelectObject(hdc, hfont);

    otm.otmSize = sizeof(otm);
    ret = GetOutlineTextMetricsW(hdc, otm.otmSize, &otm);
    ok(ret, "got %d\n", ret);
    DeleteDC(hdc);
    DeleteObject(hfont);

    if (0) /* crashes on native */
        IDWriteFont_GetMetrics(font, NULL);

    memset(&metrics, 0, sizeof(metrics));
    IDWriteFont_GetMetrics(font, &metrics);

    ok(metrics.designUnitsPerEm != 0, "designUnitsPerEm %u\n", metrics.designUnitsPerEm);
    ok(metrics.ascent != 0, "ascent %u\n", metrics.ascent);
    ok(metrics.descent != 0, "descent %u\n", metrics.descent);
    ok(metrics.lineGap == 0, "lineGap %d\n", metrics.lineGap);
    ok(metrics.capHeight, "capHeight %u\n", metrics.capHeight);
    ok(metrics.xHeight != 0, "xHeight %u\n", metrics.xHeight);
    ok(metrics.underlinePosition < 0, "underlinePosition %d\n", metrics.underlinePosition);
    ok(metrics.underlineThickness != 0, "underlineThickness %u\n", metrics.underlineThickness);
    ok(metrics.strikethroughPosition > 0, "strikethroughPosition %d\n", metrics.strikethroughPosition);
    ok(metrics.strikethroughThickness != 0, "strikethroughThickness %u\n", metrics.strikethroughThickness);

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&metrics, 0, sizeof(metrics));
    IDWriteFontFace_GetMetrics(fontface, &metrics);

    ok(metrics.designUnitsPerEm != 0, "designUnitsPerEm %u\n", metrics.designUnitsPerEm);
    ok(metrics.ascent != 0, "ascent %u\n", metrics.ascent);
    ok(metrics.descent != 0, "descent %u\n", metrics.descent);
    ok(metrics.lineGap == 0, "lineGap %d\n", metrics.lineGap);
    ok(metrics.capHeight, "capHeight %u\n", metrics.capHeight);
    ok(metrics.xHeight != 0, "xHeight %u\n", metrics.xHeight);
    ok(metrics.underlinePosition < 0, "underlinePosition %d\n", metrics.underlinePosition);
    ok(metrics.underlineThickness != 0, "underlineThickness %u\n", metrics.underlineThickness);
    ok(metrics.strikethroughPosition > 0, "strikethroughPosition %d\n", metrics.strikethroughPosition);
    ok(metrics.strikethroughThickness != 0, "strikethroughThickness %u\n", metrics.strikethroughThickness);

    hr = IDWriteFont_QueryInterface(font, &IID_IDWriteFont1, (void**)&font1);
    if (hr == S_OK) {
        DWRITE_FONT_METRICS1 metrics1;
        IDWriteFontFace1 *fontface1;

        memset(&metrics1, 0, sizeof(metrics1));
        IDWriteFont1_GetMetrics(font1, &metrics1);

        ok(metrics1.designUnitsPerEm != 0, "designUnitsPerEm %u\n", metrics1.designUnitsPerEm);
        ok(metrics1.ascent != 0, "ascent %u\n", metrics1.ascent);
        ok(metrics1.descent != 0, "descent %u\n", metrics1.descent);
        ok(metrics1.lineGap == 0, "lineGap %d\n", metrics1.lineGap);
        ok(metrics1.capHeight, "capHeight %u\n", metrics1.capHeight);
        ok(metrics1.xHeight != 0, "xHeight %u\n", metrics1.xHeight);
        ok(metrics1.underlinePosition < 0, "underlinePosition %d\n", metrics1.underlinePosition);
        ok(metrics1.underlineThickness != 0, "underlineThickness %u\n", metrics1.underlineThickness);
        ok(metrics1.strikethroughPosition > 0, "strikethroughPosition %d\n", metrics1.strikethroughPosition);
        ok(metrics1.strikethroughThickness != 0, "strikethroughThickness %u\n", metrics1.strikethroughThickness);
        ok(metrics1.glyphBoxLeft < 0, "glyphBoxLeft %d\n", metrics1.glyphBoxLeft);
        ok(metrics1.glyphBoxTop > 0, "glyphBoxTop %d\n", metrics1.glyphBoxTop);
        ok(metrics1.glyphBoxRight > 0, "glyphBoxRight %d\n", metrics1.glyphBoxRight);
        ok(metrics1.glyphBoxBottom < 0, "glyphBoxBottom %d\n", metrics1.glyphBoxBottom);
        ok(metrics1.subscriptPositionY < 0, "subscriptPositionY %d\n", metrics1.subscriptPositionY);
        ok(metrics1.subscriptSizeX > 0, "subscriptSizeX %d\n", metrics1.subscriptSizeX);
        ok(metrics1.subscriptSizeY > 0, "subscriptSizeY %d\n", metrics1.subscriptSizeY);
        ok(metrics1.superscriptPositionY > 0, "superscriptPositionY %d\n", metrics1.superscriptPositionY);
        ok(metrics1.superscriptSizeX > 0, "superscriptSizeX %d\n", metrics1.superscriptSizeX);
        ok(metrics1.superscriptSizeY > 0, "superscriptSizeY %d\n", metrics1.superscriptSizeY);
        ok(!metrics1.hasTypographicMetrics, "hasTypographicMetrics %d\n", metrics1.hasTypographicMetrics);

        hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        memset(&metrics1, 0, sizeof(metrics1));
        IDWriteFontFace1_GetMetrics(fontface1, &metrics1);

        ok(metrics1.designUnitsPerEm != 0, "designUnitsPerEm %u\n", metrics1.designUnitsPerEm);
        ok(metrics1.ascent != 0, "ascent %u\n", metrics1.ascent);
        ok(metrics1.descent != 0, "descent %u\n", metrics1.descent);
        ok(metrics1.lineGap == 0, "lineGap %d\n", metrics1.lineGap);
        ok(metrics1.capHeight, "capHeight %u\n", metrics1.capHeight);
        ok(metrics1.xHeight != 0, "xHeight %u\n", metrics1.xHeight);
        ok(metrics1.underlinePosition < 0, "underlinePosition %d\n", metrics1.underlinePosition);
        ok(metrics1.underlineThickness != 0, "underlineThickness %u\n", metrics1.underlineThickness);
        ok(metrics1.strikethroughPosition > 0, "strikethroughPosition %d\n", metrics1.strikethroughPosition);
        ok(metrics1.strikethroughThickness != 0, "strikethroughThickness %u\n", metrics1.strikethroughThickness);
        ok(metrics1.glyphBoxLeft < 0, "glyphBoxLeft %d\n", metrics1.glyphBoxLeft);
        ok(metrics1.glyphBoxTop > 0, "glyphBoxTop %d\n", metrics1.glyphBoxTop);
        ok(metrics1.glyphBoxRight > 0, "glyphBoxRight %d\n", metrics1.glyphBoxRight);
        ok(metrics1.glyphBoxBottom < 0, "glyphBoxBottom %d\n", metrics1.glyphBoxBottom);
        ok(metrics1.subscriptPositionY < 0, "subscriptPositionY %d\n", metrics1.subscriptPositionY);
        ok(metrics1.subscriptSizeX > 0, "subscriptSizeX %d\n", metrics1.subscriptSizeX);
        ok(metrics1.subscriptSizeY > 0, "subscriptSizeY %d\n", metrics1.subscriptSizeY);
        ok(metrics1.superscriptPositionY > 0, "superscriptPositionY %d\n", metrics1.superscriptPositionY);
        ok(metrics1.superscriptSizeX > 0, "superscriptSizeX %d\n", metrics1.superscriptSizeX);
        ok(metrics1.superscriptSizeY > 0, "superscriptSizeY %d\n", metrics1.superscriptSizeY);
        ok(!metrics1.hasTypographicMetrics, "hasTypographicMetrics %d\n", metrics1.hasTypographicMetrics);

        IDWriteFontFace1_Release(fontface1);
        IDWriteFont1_Release(font1);
    }
    else
        win_skip("DWRITE_FONT_METRICS1 is not supported.\n");

    IDWriteFontFace_Release(fontface);
    IDWriteFont_Release(font);
    IDWriteGdiInterop_Release(interop);

    /* bold simulation affects returned font metrics */
    font = get_tahoma_instance(factory, DWRITE_FONT_STYLE_NORMAL);

    /* create regulat Tahoma with bold simulation */
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    count = 1;
    hr = IDWriteFontFace_GetFiles(fontface, &count, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFontFace_GetMetrics(fontface, &metrics);
    ok(IDWriteFontFace_GetSimulations(fontface) == 0, "wrong simulations flags\n");
    IDWriteFontFace_Release(fontface);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file,
        0, DWRITE_FONT_SIMULATIONS_BOLD, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFace_GetMetrics(fontface, &metrics2);
    ok(IDWriteFontFace_GetSimulations(fontface) == DWRITE_FONT_SIMULATIONS_BOLD, "wrong simulations flags\n");

    ok(metrics.ascent == metrics2.ascent, "got %u, %u\n", metrics2.ascent, metrics.ascent);
    ok(metrics.descent == metrics2.descent, "got %u, %u\n", metrics2.descent, metrics.descent);
    ok(metrics.lineGap == metrics2.lineGap, "got %d, %d\n", metrics2.lineGap, metrics.lineGap);
    ok(metrics.capHeight == metrics2.capHeight, "got %u, %u\n", metrics2.capHeight, metrics.capHeight);
    ok(metrics.xHeight == metrics2.xHeight, "got %u, %u\n", metrics2.xHeight, metrics.xHeight);
    ok(metrics.underlinePosition == metrics2.underlinePosition, "got %d, %d\n", metrics2.underlinePosition,
        metrics.underlinePosition);
    ok(metrics.underlineThickness == metrics2.underlineThickness, "got %u, %u\n", metrics2.underlineThickness,
        metrics.underlineThickness);
    ok(metrics.strikethroughPosition == metrics2.strikethroughPosition, "got %d, %d\n", metrics2.strikethroughPosition,
        metrics.strikethroughPosition);
    ok(metrics.strikethroughThickness == metrics2.strikethroughThickness, "got %u, %u\n", metrics2.strikethroughThickness,
        metrics.strikethroughThickness);

    IDWriteFontFile_Release(file);
    IDWriteFontFace_Release(fontface);
    IDWriteFont_Release(font);

    /* test metrics for whole system collection */
    hr = IDWriteFactory_GetSystemFontCollection(factory, &syscollection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    count = IDWriteFontCollection_GetFontFamilyCount(syscollection);

    for (i = 0; i < count; i++) {
        DWRITE_FONT_METRICS1 expected_metrics;
        WCHAR familyW[256], faceW[256];
        IDWriteLocalizedStrings *names;
        IDWriteFontFamily *family;
        UINT32 fontcount, j;
        IDWriteFont *font;

        hr = IDWriteFontCollection_GetFontFamily(syscollection, i, &family);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        fontcount = IDWriteFontFamily_GetFontCount(family);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Failed to get family names, hr %#lx.\n", hr);
        get_enus_string(names, familyW, ARRAY_SIZE(familyW));
        IDWriteLocalizedStrings_Release(names);

        for (j = 0; j < fontcount; j++) {
            WCHAR nameW[256];

            hr = IDWriteFontFamily_GetFont(family, j, &font);
            ok(hr == S_OK, "Failed to get a font, hr %#lx.\n", hr);

            hr = IDWriteFont_CreateFontFace(font, &fontface);
            ok(hr == S_OK, "Failed to create face instance, hr %#lx.\n", hr);

            hr = IDWriteFont_GetFaceNames(font, &names);
            ok(hr == S_OK, "Failed to get face names, hr %#lx.\n", hr);
            get_enus_string(names, faceW, ARRAY_SIZE(faceW));
            IDWriteLocalizedStrings_Release(names);

            IDWriteFont_Release(font);

            get_combined_font_name(familyW, faceW, nameW);

            if (has_face_variations(fontface))
            {
                static int once;
                if (!once++)
                    skip("GetMetrics() test does not support variable fonts.\n");
                IDWriteFontFace_Release(fontface);
                continue;
            }

            get_expected_font_metrics(fontface, &expected_metrics);
            check_font_metrics(nameW, fontface, &expected_metrics);

            IDWriteFontFace_Release(fontface);
        }

        IDWriteFontFamily_Release(family);
    }
    IDWriteFontCollection_Release(syscollection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_system_fontcollection(void)
{
    IDWriteFontCollection *collection, *coll2;
    IDWriteLocalFontFileLoader *localloader;
    IDWriteFontCollection1 *collection1;
    IDWriteFontCollection2 *collection2;
    IDWriteFontCollection3 *collection3;
    IDWriteFactory *factory, *factory2;
    IDWriteFontFileLoader *loader;
    IDWriteFontFamily *family;
    IDWriteFontFace *fontface;
    IDWriteFactory6 *factory6;
    IDWriteFontFile *file;
    IDWriteFont *font;
    HRESULT hr;
    ULONG ref;
    UINT32 i;
    BOOL ret;

    factory = create_factory();

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_GetSystemFontCollection(factory, &coll2, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(coll2 == collection, "got %p, was %p\n", coll2, collection);
    IDWriteFontCollection_Release(coll2);

    factory2 = create_factory();
    hr = IDWriteFactory_GetSystemFontCollection(factory2, &coll2, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(coll2 != collection, "got %p, was %p\n", coll2, collection);
    IDWriteFontCollection_Release(coll2);
    IDWriteFactory_Release(factory2);

    i = IDWriteFontCollection_GetFontFamilyCount(collection);
    ok(i, "got %u\n", i);

    /* invalid index */
    family = (void*)0xdeadbeef;
    hr = IDWriteFontCollection_GetFontFamily(collection, i, &family);
    ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
    ok(family == NULL, "got %p\n", family);

    ret = FALSE;
    i = (UINT32)-1;
    hr = IDWriteFontCollection_FindFamilyName(collection, L"Tahoma", &i, &ret);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(ret, "got %d\n", ret);
    ok(i != (UINT32)-1, "got %u\n", i);

    ret = FALSE;
    i = (UINT32)-1;
    hr = IDWriteFontCollection_FindFamilyName(collection, L"TAHOMA", &i, &ret);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(ret, "got %d\n", ret);
    ok(i != (UINT32)-1, "got %u\n", i);

    ret = FALSE;
    i = (UINT32)-1;
    hr = IDWriteFontCollection_FindFamilyName(collection, L"tAhOmA", &i, &ret);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(ret, "got %d\n", ret);
    ok(i != (UINT32)-1, "got %u\n", i);

    /* get back local file loader */
    hr = IDWriteFontCollection_GetFontFamily(collection, i, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFamily_Release(family);

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);

    i = 1;
    file = NULL;
    hr = IDWriteFontFace_GetFiles(fontface, &i, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(file != NULL, "got %p\n", file);
    IDWriteFontFace_Release(fontface);

    hr = IDWriteFontFile_GetLoader(file, &loader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(file);

    hr = IDWriteFontFileLoader_QueryInterface(loader, &IID_IDWriteLocalFontFileLoader, (void**)&localloader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteLocalFontFileLoader_Release(localloader);

    /* local loader is not registered by default */
    hr = IDWriteFactory_RegisterFontFileLoader(factory, loader);
    ok(hr == S_OK || broken(hr == DWRITE_E_ALREADYREGISTERED), "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontFileLoader(factory, loader);
    ok(hr == S_OK || broken(hr == E_INVALIDARG), "Unexpected hr %#lx.\n", hr);

    /* try with a different factory */
    factory2 = create_factory();
    hr = IDWriteFactory_RegisterFontFileLoader(factory2, loader);
    ok(hr == S_OK || broken(hr == DWRITE_E_ALREADYREGISTERED), "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_RegisterFontFileLoader(factory2, loader);
    ok(hr == DWRITE_E_ALREADYREGISTERED, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontFileLoader(factory2, loader);
    ok(hr == S_OK || broken(hr == E_INVALIDARG), "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontFileLoader(factory2, loader);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    IDWriteFactory_Release(factory2);

    IDWriteFontFileLoader_Release(loader);

    ret = TRUE;
    i = 0;
    hr = IDWriteFontCollection_FindFamilyName(collection, L"Blah!", &i, &ret);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!ret, "got %d\n", ret);
    ok(i == (UINT32)-1, "got %u\n", i);

    hr = IDWriteFontCollection_QueryInterface(collection, &IID_IDWriteFontCollection1, (void**)&collection1);
    if (hr == S_OK)
    {
        IDWriteFontSet *fontset, *fontset2, *fontset3;
        IDWriteFontFamily1 *family1;
        IDWriteFactory3 *factory3;

        hr = IDWriteFontCollection1_QueryInterface(collection1, &IID_IDWriteFontCollection, (void**)&coll2);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(coll2 == collection, "got %p, %p\n", collection, coll2);
        IDWriteFontCollection_Release(coll2);

        family1 = (void*)0xdeadbeef;
        hr = IDWriteFontCollection1_GetFontFamily(collection1, ~0u, &family1);
        ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
        ok(family1 == NULL, "got %p\n", family1);

        hr = IDWriteFontCollection1_GetFontFamily(collection1, 0, &family1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        IDWriteFontFamily1_Release(family1);

        /* system fontset */
        EXPECT_REF(collection1, 2);
        EXPECT_REF(factory, 2);
        hr = IDWriteFontCollection1_GetFontSet(collection1, &fontset);
        ok(hr == S_OK, "Failed to get fontset, hr %#lx.\n", hr);
        EXPECT_REF(collection1, 2);
        todo_wine
        EXPECT_REF(factory, 2);
        EXPECT_REF(fontset, 1);

        hr = IDWriteFontCollection1_GetFontSet(collection1, &fontset2);
        ok(hr == S_OK, "Failed to get fontset, hr %#lx.\n", hr);
        ok(fontset != fontset2, "Expected new fontset instance.\n");
        EXPECT_REF(fontset2, 1);
        IDWriteFontSet_Release(fontset2);

        hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory3, (void **)&factory3);
        ok(hr == S_OK, "Failed to get IDWriteFactory3 interface, hr %#lx.\n", hr);

        todo_wine
        EXPECT_REF(factory, 3);
        hr = IDWriteFactory3_GetSystemFontSet(factory3, &fontset2);
        ok(hr == S_OK, "Failed to get system font set, hr %#lx.\n", hr);
        ok(fontset != fontset2, "Expected new fontset instance.\n");
        EXPECT_REF(fontset2, 1);
        todo_wine
        EXPECT_REF(factory, 4);

        hr = IDWriteFactory3_GetSystemFontSet(factory3, &fontset3);
        ok(hr == S_OK, "Failed to get system font set, hr %#lx.\n", hr);
        todo_wine
        ok(fontset2 == fontset3, "Expected new fontset instance.\n");

        IDWriteFontSet_Release(fontset3);
        IDWriteFontSet_Release(fontset2);
        IDWriteFontSet_Release(fontset);

        IDWriteFactory3_Release(factory3);
        IDWriteFontCollection1_Release(collection1);
    }
    else
        win_skip("IDWriteFontCollection1 is not supported.\n");

    hr = IDWriteFontCollection_QueryInterface(collection, &IID_IDWriteFontCollection3, (void **)&collection3);
    if (SUCCEEDED(hr))
    {
        HANDLE event;

        event = IDWriteFontCollection3_GetExpirationEvent(collection3);
        todo_wine
        ok(!!event, "Expected event handle.\n");

        check_familymodel(collection3, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE);

        IDWriteFontCollection3_Release(collection3);
    }
    else
        win_skip("IDWriteFontCollection3 is not supported.\n");

    /* With specified family model. */
    hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory6, (void **)&factory6);
    if (SUCCEEDED(hr))
    {
        IDWriteFontCollection2 *c2;

        hr = IDWriteFactory6_GetSystemFontCollection(factory6, FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC,
                &collection2);
        ok(hr == S_OK, "Failed to get collection, hr %#lx.\n", hr);

        hr = IDWriteFactory6_GetSystemFontCollection(factory6, FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &c2);
        ok(hr == S_OK, "Failed to get collection, hr %#lx.\n", hr);
        ok(c2 == collection2 && collection != (IDWriteFontCollection *)c2, "Unexpected collection instance.\n");
        IDWriteFontCollection2_Release(c2);
        IDWriteFontCollection2_Release(collection2);

        hr = IDWriteFactory6_GetSystemFontCollection(factory6, FALSE, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE,
                &collection2);
        ok(hr == S_OK, "Failed to get collection, hr %#lx.\n", hr);
        IDWriteFontCollection2_Release(collection2);
        IDWriteFactory6_Release(factory6);
    }
    else
        win_skip("IDWriteFactory6 is not supported.\n");

    ref = IDWriteFontCollection_Release(collection);
    ok(!ref, "Collection wasn't released, %lu.\n", ref);
    ref = IDWriteFactory_Release(factory);
    ok(!ref, "Factory wasn't released, %lu.\n", ref);
}

static void get_logfont_from_font(IDWriteFont *font, LOGFONTW *logfont)
{
    void *os2_context, *head_context;
    IDWriteLocalizedStrings *names;
    DWRITE_FONT_SIMULATIONS sim;
    const struct tt_os2 *tt_os2;
    IDWriteFontFace *fontface;
    DWRITE_FONT_STYLE style;
    const TT_HEAD *tt_head;
    LONG weight;
    UINT32 size;
    BOOL exists;
    HRESULT hr;

    /* These are rendering time properties. */
    logfont->lfHeight = 0;
    logfont->lfWidth = 0;
    logfont->lfEscapement = 0;
    logfont->lfOrientation = 0;
    logfont->lfUnderline = 0;
    logfont->lfStrikeOut = 0;

    logfont->lfWeight = 0;
    logfont->lfItalic = 0;

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Failed to create font face, %#lx\n", hr);

    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_OS2_TAG, (const void **)&tt_os2, &size,
        &os2_context, &exists);
    ok(hr == S_OK, "Failed to get OS/2 table, %#lx\n", hr);

    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_HEAD_TAG, (const void **)&tt_head, &size,
        &head_context, &exists);
    ok(hr == S_OK, "Failed to get head table, %#lx\n", hr);

    sim = IDWriteFont_GetSimulations(font);

    /* lfWeight */
    weight = FW_REGULAR;
    if (tt_os2) {
        USHORT usWeightClass = GET_BE_WORD(tt_os2->usWeightClass);

        if (usWeightClass >= 1 && usWeightClass <= 9)
            usWeightClass *= 100;

        if (usWeightClass > DWRITE_FONT_WEIGHT_ULTRA_BLACK)
            weight = DWRITE_FONT_WEIGHT_ULTRA_BLACK;
        else if (usWeightClass > 0)
            weight = usWeightClass;
    }
    else if (tt_head) {
        USHORT macStyle = GET_BE_WORD(tt_head->macStyle);
        if (macStyle & TT_HEAD_MACSTYLE_BOLD)
            weight = DWRITE_FONT_WEIGHT_BOLD;
    }
    if (sim & DWRITE_FONT_SIMULATIONS_BOLD)
        weight += (FW_BOLD - FW_REGULAR) / 2 + 1;
    logfont->lfWeight = weight;

    /* lfItalic */
    if (IDWriteFont_GetSimulations(font) & DWRITE_FONT_SIMULATIONS_OBLIQUE)
        logfont->lfItalic = 1;

    style = IDWriteFont_GetStyle(font);
    if (!logfont->lfItalic && ((style == DWRITE_FONT_STYLE_ITALIC) || (style == DWRITE_FONT_STYLE_OBLIQUE))) {
        if (tt_os2) {
            USHORT fsSelection = GET_BE_WORD(tt_os2->fsSelection);
            logfont->lfItalic = !!(fsSelection & OS2_FSSELECTION_ITALIC);
        }
        else if (tt_head) {
            USHORT macStyle = GET_BE_WORD(tt_head->macStyle);
            logfont->lfItalic = !!(macStyle & TT_HEAD_MACSTYLE_ITALIC);
        }
    }

    /* lfFaceName */
    exists = FALSE;
    logfont->lfFaceName[0] = 0;
    hr = IDWriteFont_GetInformationalStrings(font, DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES, &names, &exists);
    if (SUCCEEDED(hr))
    {
        if (exists)
        {
            WCHAR localeW[LOCALE_NAME_MAX_LENGTH];
            WCHAR nameW[256];
            UINT32 index;

            /* Fallback to en-us if there's no string for user locale. */
            exists = FALSE;
            if (GetSystemDefaultLocaleName(localeW, ARRAY_SIZE(localeW)))
                IDWriteLocalizedStrings_FindLocaleName(names, localeW, &index, &exists);

            if (!exists)
                IDWriteLocalizedStrings_FindLocaleName(names, L"en-us", &index, &exists);

            if (exists) {
                nameW[0] = 0;
                hr = IDWriteLocalizedStrings_GetString(names, index, nameW, ARRAY_SIZE(nameW));
                ok(hr == S_OK, "Failed to get name string, hr %#lx.\n", hr);
                lstrcpynW(logfont->lfFaceName, nameW, ARRAY_SIZE(logfont->lfFaceName));
            }
        }

        IDWriteLocalizedStrings_Release(names);
    }

    if (tt_os2)
        IDWriteFontFace_ReleaseFontTable(fontface, os2_context);
    if (tt_head)
        IDWriteFontFace_ReleaseFontTable(fontface, head_context);
    IDWriteFontFace_Release(fontface);
}

static void test_ConvertFontFaceToLOGFONT(void)
{
    IDWriteFontCollection *collection;
    IDWriteGdiInterop *interop;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    LOGFONTW logfont;
    UINT32 count, i;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

if (0) /* crashes on native */
{
    hr = IDWriteGdiInterop_ConvertFontFaceToLOGFONT(interop, NULL, NULL);
    hr = IDWriteGdiInterop_ConvertFontFaceToLOGFONT(interop, fontface, NULL);
}
    memset(&logfont, 0xcc, sizeof(logfont));
    hr = IDWriteGdiInterop_ConvertFontFaceToLOGFONT(interop, NULL, &logfont);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(logfont.lfFaceName[0] == 0, "got face name %s\n", wine_dbgstr_w(logfont.lfFaceName));

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    count = IDWriteFontCollection_GetFontFamilyCount(collection);
    for (i = 0; i < count; i++) {
        WCHAR nameW[128], familynameW[64], facenameW[64];
        IDWriteLocalizedStrings *names;
        DWRITE_FONT_SIMULATIONS sim;
        IDWriteFontFamily *family;
        UINT32 font_count, j;
        IDWriteFont *font;
        LOGFONTW lf;

        hr = IDWriteFontCollection_GetFontFamily(collection, i, &family);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        get_enus_string(names, familynameW, ARRAY_SIZE(familynameW));
        IDWriteLocalizedStrings_Release(names);

        font_count = IDWriteFontFamily_GetFontCount(family);

        for (j = 0; j < font_count; j++) {
            IDWriteFontFace *fontface;

            hr = IDWriteFontFamily_GetFont(family, j, &font);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            hr = IDWriteFont_GetFaceNames(font, &names);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            get_enus_string(names, facenameW, ARRAY_SIZE(facenameW));
            IDWriteLocalizedStrings_Release(names);

            get_combined_font_name(familynameW, facenameW, nameW);

            hr = IDWriteFont_CreateFontFace(font, &fontface);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            if (has_face_variations(fontface))
            {
                static int once;
                if (!once++)
                    skip("ConvertFontFaceToLOGFONT() test does not support variable fonts.\n");
                IDWriteFontFace_Release(fontface);
                IDWriteFont_Release(font);
                continue;
            }

            memset(&logfont, 0xcc, sizeof(logfont));
            hr = IDWriteGdiInterop_ConvertFontFaceToLOGFONT(interop, fontface, &logfont);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            sim = IDWriteFontFace_GetSimulations(fontface);
            get_logfont_from_font(font, &lf);

            winetest_push_context("Font %s", wine_dbgstr_w(nameW));

            ok(logfont.lfWeight == lf.lfWeight, "Unexpected lfWeight %ld, expected lfWeight %ld, font weight %d, "
                    "bold simulation %s.\n", logfont.lfWeight, lf.lfWeight, IDWriteFont_GetWeight(font),
                    sim & DWRITE_FONT_SIMULATIONS_BOLD ? "yes" : "no");
            ok(logfont.lfItalic == lf.lfItalic, "Unexpected italic flag %d, oblique simulation %s.\n",
                    logfont.lfItalic, sim & DWRITE_FONT_SIMULATIONS_OBLIQUE ? "yes" : "no");
            ok(!lstrcmpW(logfont.lfFaceName, lf.lfFaceName), "Unexpected facename %s, expected %s\n",
                    wine_dbgstr_w(logfont.lfFaceName), wine_dbgstr_w(lf.lfFaceName));

            ok(logfont.lfOutPrecision == OUT_OUTLINE_PRECIS, "Unexpected output precision %d.\n", logfont.lfOutPrecision);
            ok(logfont.lfClipPrecision == CLIP_DEFAULT_PRECIS, "Unexpected clipping precision %d.\n", logfont.lfClipPrecision);
            ok(logfont.lfQuality == DEFAULT_QUALITY, "Unexpected quality %d.\n", logfont.lfQuality);
            ok(logfont.lfPitchAndFamily == DEFAULT_PITCH, "Unexpected pitch %d.\n", logfont.lfPitchAndFamily);

            winetest_pop_context();

            IDWriteFontFace_Release(fontface);
            IDWriteFont_Release(font);
        }

        IDWriteFontFamily_Release(family);
    }

    IDWriteFontCollection_Release(collection);
    IDWriteGdiInterop_Release(interop);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static HRESULT WINAPI fontfileenumerator_QueryInterface(IDWriteFontFileEnumerator *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDWriteFontFileEnumerator))
    {
        *obj = iface;
        IDWriteFontFileEnumerator_AddRef(iface);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG WINAPI fontfileenumerator_AddRef(IDWriteFontFileEnumerator *iface)
{
    return 2;
}

static ULONG WINAPI fontfileenumerator_Release(IDWriteFontFileEnumerator *iface)
{
    return 1;
}

static HRESULT WINAPI fontfileenumerator_GetCurrentFontFile(IDWriteFontFileEnumerator *iface, IDWriteFontFile **file)
{
    *file = NULL;
    return E_FAIL;
}

static HRESULT WINAPI fontfileenumerator_MoveNext(IDWriteFontFileEnumerator *iface, BOOL *current)
{
    *current = FALSE;
    return S_OK;
}

static const struct IDWriteFontFileEnumeratorVtbl dwritefontfileenumeratorvtbl =
{
    fontfileenumerator_QueryInterface,
    fontfileenumerator_AddRef,
    fontfileenumerator_Release,
    fontfileenumerator_MoveNext,
    fontfileenumerator_GetCurrentFontFile,
};

struct collection_loader
{
    IDWriteFontCollectionLoader IDWriteFontCollectionLoader_iface;
    LONG ref;
};

static inline struct collection_loader *impl_from_IDWriteFontCollectionLoader(IDWriteFontCollectionLoader *iface)
{
    return CONTAINING_RECORD(iface, struct collection_loader, IDWriteFontCollectionLoader_iface);
}

static HRESULT WINAPI fontcollectionloader_QueryInterface(IDWriteFontCollectionLoader *iface, REFIID riid, void **obj)
{
    struct collection_loader *loader = impl_from_IDWriteFontCollectionLoader(iface);

    if (IsEqualIID(&IID_IDWriteFontCollectionLoader, riid) ||
            IsEqualIID(&IID_IUnknown, riid))
    {
        *obj = &loader->IDWriteFontCollectionLoader_iface;
        IDWriteFontCollectionLoader_AddRef(iface);
        return S_OK;
    }

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI fontcollectionloader_AddRef(IDWriteFontCollectionLoader *iface)
{
    struct collection_loader *loader = impl_from_IDWriteFontCollectionLoader(iface);
    return InterlockedIncrement(&loader->ref);
}

static ULONG WINAPI fontcollectionloader_Release(IDWriteFontCollectionLoader *iface)
{
    struct collection_loader *loader = impl_from_IDWriteFontCollectionLoader(iface);
    ULONG ref = InterlockedDecrement(&loader->ref);

    if (!ref)
        free(loader);

    return ref;
}

static HRESULT WINAPI fontcollectionloader_CreateEnumeratorFromKey(IDWriteFontCollectionLoader *iface, IDWriteFactory *factory, const void *key,
    UINT32 key_size, IDWriteFontFileEnumerator **ret)
{
    static IDWriteFontFileEnumerator enumerator = { &dwritefontfileenumeratorvtbl };
    *ret = &enumerator;
    return S_OK;
}

static const struct IDWriteFontCollectionLoaderVtbl dwritefontcollectionloadervtbl = {
    fontcollectionloader_QueryInterface,
    fontcollectionloader_AddRef,
    fontcollectionloader_Release,
    fontcollectionloader_CreateEnumeratorFromKey
};

static IDWriteFontCollectionLoader *create_collection_loader(void)
{
    struct collection_loader *loader = malloc(sizeof(*loader));

    loader->IDWriteFontCollectionLoader_iface.lpVtbl = &dwritefontcollectionloadervtbl;
    loader->ref = 1;

    return &loader->IDWriteFontCollectionLoader_iface;
}

static void test_CustomFontCollection(void)
{
    IDWriteFontCollectionLoader *loader, *loader2, *loader3;
    IDWriteFontCollection *font_collection = NULL;
    static IDWriteFontFileLoader rloader = { &resourcefontfileloadervtbl };
    struct test_fontcollectionloader resource_collection = { { &resourcecollectionloadervtbl }, &rloader };
    IDWriteFontFamily *family, *family2, *family3;
    IDWriteFontFace *idfontface, *idfontface2;
    IDWriteFontFile *fontfile, *fontfile2;
    IDWriteLocalizedStrings *string;
    IDWriteFont *idfont, *idfont2;
    IDWriteGdiInterop *interop;
    IDWriteFactory *factory;
    UINT32 index, count;
    BOOL system, exists;
    LOGFONTW logfont;
    HRESULT hr;
    HRSRC font;
    ULONG ref;

    factory = create_factory();

    loader = create_collection_loader();
    loader2 = create_collection_loader();
    loader3 = create_collection_loader();

    hr = IDWriteFactory_RegisterFontCollectionLoader(factory, NULL);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_UnregisterFontCollectionLoader(factory, NULL);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    EXPECT_REF(loader, 1);
    EXPECT_REF(loader2, 1);

    hr = IDWriteFactory_RegisterFontCollectionLoader(factory, loader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_RegisterFontCollectionLoader(factory, loader2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_RegisterFontCollectionLoader(factory, loader);
    ok(hr == DWRITE_E_ALREADYREGISTERED, "Unexpected hr %#lx.\n", hr);

    EXPECT_REF(loader, 2);
    EXPECT_REF(loader2, 2);

    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_RegisterFontCollectionLoader(factory, &resource_collection.IDWriteFontFileCollectionLoader_iface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* Loader wasn't registered. */
    font_collection = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateCustomFontCollection(factory, loader3, "Billy", 6, &font_collection);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(font_collection == NULL, "got %p\n", font_collection);

    EXPECT_REF(factory, 1);
    hr = IDWriteFactory_CreateCustomFontCollection(factory, loader, "Billy", 6, &font_collection);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    todo_wine
    EXPECT_REF(factory, 1);
    EXPECT_REF(loader, 2);
    IDWriteFontCollection_Release(font_collection);

    hr = IDWriteFactory_CreateCustomFontCollection(factory, loader2, "Billy", 6, &font_collection);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontCollection_Release(font_collection);

    font_collection = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateCustomFontCollection(factory, (IDWriteFontCollectionLoader*)0xdeadbeef, "Billy", 6, &font_collection);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(font_collection == NULL, "got %p\n", font_collection);

    font = FindResourceA(GetModuleHandleA(NULL), (LPCSTR)MAKEINTRESOURCE(1), (LPCSTR)RT_RCDATA);
    ok(font != NULL, "Failed to find font resource\n");

    hr = IDWriteFactory_CreateCustomFontCollection(factory, &resource_collection.IDWriteFontFileCollectionLoader_iface,
        &font, sizeof(HRSRC), &font_collection);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
    EXPECT_REF(font_collection, 1);

    index = 1;
    exists = FALSE;
    hr = IDWriteFontCollection_FindFamilyName(font_collection, L"wine_test", &index, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(index == 0, "got index %i\n", index);
    ok(exists, "got exists %i\n", exists);

    count = IDWriteFontCollection_GetFontFamilyCount(font_collection);
    ok(count == 1, "got %u\n", count);

    family = NULL;
    hr = IDWriteFontCollection_GetFontFamily(font_collection, 0, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(family, 1);

    family2 = NULL;
    hr = IDWriteFontCollection_GetFontFamily(font_collection, 0, &family2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(family2, 1);
    ok(family != family2, "got %p, %p\n", family, family2);

    hr = IDWriteFontFamily_GetFont(family, 0, &idfont);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* Font created using a custom loader */
    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    system = TRUE;
    memset(&logfont, 0, sizeof(logfont));
    hr = IDWriteGdiInterop_ConvertFontToLOGFONT(interop, idfont, &logfont, &system);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!system, "Unexpected flag %d.\n", system);

    IDWriteGdiInterop_Release(interop);

    EXPECT_REF(idfont, 1);
    EXPECT_REF(family, 2);
    hr = IDWriteFontFamily_GetFont(family, 0, &idfont2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(idfont2, 1);
    EXPECT_REF(family, 3);
    ok(idfont != idfont2, "got %p, %p\n", idfont, idfont2);
    IDWriteFont_Release(idfont2);

    hr = IDWriteFont_GetInformationalStrings(idfont, DWRITE_INFORMATIONAL_STRING_COPYRIGHT_NOTICE, &string, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(exists, "got %d\n", exists);
    EXPECT_REF(string, 1);
    IDWriteLocalizedStrings_Release(string);

    family3 = NULL;
    hr = IDWriteFont_GetFontFamily(idfont, &family3);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(family, 3);
    ok(family == family3, "got %p, %p\n", family, family3);
    IDWriteFontFamily_Release(family3);

    idfontface = NULL;
    hr = IDWriteFont_CreateFontFace(idfont, &idfontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(idfont, 1);

    idfont2 = NULL;
    hr = IDWriteFontFamily_GetFont(family2, 0, &idfont2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(idfont2, 1);
    EXPECT_REF(idfont, 1);
    ok(idfont2 != idfont, "Font instances should not match\n");

    idfontface2 = NULL;
    hr = IDWriteFont_CreateFontFace(idfont2, &idfontface2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(idfontface2 == idfontface, "fontfaces should match\n");

    index = 1;
    fontfile = NULL;
    hr = IDWriteFontFace_GetFiles(idfontface, &index, &fontfile);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    index = 1;
    fontfile2 = NULL;
    hr = IDWriteFontFace_GetFiles(idfontface2, &index, &fontfile2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(fontfile == fontfile2, "fontfiles should match\n");

    IDWriteFont_Release(idfont);
    IDWriteFont_Release(idfont2);
    IDWriteFontFile_Release(fontfile);
    IDWriteFontFile_Release(fontfile2);
    IDWriteFontFace_Release(idfontface);
    IDWriteFontFace_Release(idfontface2);
    IDWriteFontFamily_Release(family2);
    IDWriteFontFamily_Release(family);
    IDWriteFontCollection_Release(font_collection);

    hr = IDWriteFactory_UnregisterFontCollectionLoader(factory, loader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontCollectionLoader(factory, loader);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontCollectionLoader(factory, loader2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontCollectionLoader(factory, &resource_collection.IDWriteFontFileCollectionLoader_iface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFontCollectionLoader_Release(loader);
    IDWriteFontCollectionLoader_Release(loader2);
    IDWriteFontCollectionLoader_Release(loader3);

    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static HRESULT WINAPI fontfileloader_QueryInterface(IDWriteFontFileLoader *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDWriteFontFileLoader))
    {
        *obj = iface;
        IDWriteFontFileLoader_AddRef(iface);
        return S_OK;
    }

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI fontfileloader_AddRef(IDWriteFontFileLoader *iface)
{
    return 2;
}

static ULONG WINAPI fontfileloader_Release(IDWriteFontFileLoader *iface)
{
    return 1;
}

static HRESULT WINAPI fontfileloader_CreateStreamFromKey(IDWriteFontFileLoader *iface, const void *ref_key, UINT32 key_size,
    IDWriteFontFileStream **stream)
{
    return 0x8faecafe;
}

static const struct IDWriteFontFileLoaderVtbl dwritefontfileloadervtbl = {
    fontfileloader_QueryInterface,
    fontfileloader_AddRef,
    fontfileloader_Release,
    fontfileloader_CreateStreamFromKey
};

static void test_CreateCustomFontFileReference(void)
{
    IDWriteFontFileLoader floader = { &dwritefontfileloadervtbl };
    IDWriteFontFileLoader floader2 = { &dwritefontfileloadervtbl };
    IDWriteFontFileLoader floader3 = { &dwritefontfileloadervtbl };
    IDWriteFactory *factory, *factory2;
    IDWriteFontFileLoader *loader;
    IDWriteFontFile *file, *file2;
    BOOL support;
    DWRITE_FONT_FILE_TYPE file_type;
    DWRITE_FONT_FACE_TYPE face_type;
    UINT32 count;
    IDWriteFontFace *face, *face2;
    HRESULT hr;
    HRSRC fontrsrc;
    UINT32 codePoints[1] = {0xa8};
    UINT16 indices[2];
    const void *key;
    UINT32 key_size;
    WCHAR *path;
    ULONG ref;

    path = create_testfontfile(test_fontfile);

    factory = create_factory();
    factory2 = create_factory();

if (0) { /* crashes on win10 */
    hr = IDWriteFactory_RegisterFontFileLoader(factory, NULL);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
}
    /* local loader is accepted too */
    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFile_GetLoader(file, &loader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFile_GetReferenceKey(file, &key, &key_size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateCustomFontFileReference(factory, key, key_size, loader, &file2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFontFile_Release(file2);
    IDWriteFontFile_Release(file);
    IDWriteFontFileLoader_Release(loader);

    hr = IDWriteFactory_RegisterFontFileLoader(factory, &floader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &floader2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &floader);
    ok(hr == DWRITE_E_ALREADYREGISTERED, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    file = NULL;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, "test", 4, &floader, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(file);

    file = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, "test", 4, &floader3, &file);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(file == NULL, "got %p\n", file);

    file = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, "test", 4, NULL, &file);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(file == NULL, "got %p\n", file);

    file = NULL;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, "test", 4, &floader, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    file_type = DWRITE_FONT_FILE_TYPE_TRUETYPE;
    face_type = DWRITE_FONT_FACE_TYPE_TRUETYPE;
    support = TRUE;
    count = 1;
    hr = IDWriteFontFile_Analyze(file, &support, &file_type, &face_type, &count);
    ok(hr == 0x8faecafe, "Unexpected hr %#lx.\n", hr);
    ok(support == FALSE, "got %i\n", support);
    ok(file_type == DWRITE_FONT_FILE_TYPE_UNKNOWN, "got %i\n", file_type);
    ok(face_type == DWRITE_FONT_FACE_TYPE_UNKNOWN, "got %i\n", face_type);
    ok(count == 0, "got %i\n", count);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_CFF, 1, &file, 0, 0, &face);
    ok(hr == 0x8faecafe, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(file);

    fontrsrc = FindResourceA(GetModuleHandleA(NULL), (LPCSTR)MAKEINTRESOURCE(1), (LPCSTR)RT_RCDATA);
    ok(fontrsrc != NULL, "Failed to find font resource\n");

    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &fontrsrc, sizeof(HRSRC), &rloader, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    file_type = DWRITE_FONT_FILE_TYPE_UNKNOWN;
    face_type = DWRITE_FONT_FACE_TYPE_UNKNOWN;
    support = FALSE;
    count = 0;
    hr = IDWriteFontFile_Analyze(file, &support, &file_type, &face_type, &count);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(support == TRUE, "got %i\n", support);
    ok(file_type == DWRITE_FONT_FILE_TYPE_TRUETYPE, "got %i\n", file_type);
    ok(face_type == DWRITE_FONT_FACE_TYPE_TRUETYPE, "got %i\n", face_type);
    ok(count == 1, "got %i\n", count);

    /* invalid index */
    face = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateFontFace(factory, face_type, 1, &file, 1, DWRITE_FONT_SIMULATIONS_NONE, &face);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(face == NULL, "got %p\n", face);

    hr = IDWriteFactory_CreateFontFace(factory, face_type, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &face);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFace(factory, face_type, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &face2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    /* fontface instances are reused starting with win7 */
    ok(face == face2 || broken(face != face2), "got %p, %p\n", face, face2);
    IDWriteFontFace_Release(face2);

    /* file was created with different factory */
    face2 = NULL;
    hr = IDWriteFactory_CreateFontFace(factory2, face_type, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &face2);
    todo_wine
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
if (face2) {
    IDWriteFontFace_Release(face2);
}
    file2 = NULL;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &fontrsrc, sizeof(HRSRC), &rloader, &file2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(file != file2, "got %p, %p\n", file, file2);

    hr = IDWriteFactory_CreateFontFace(factory, face_type, 1, &file2, 0, DWRITE_FONT_SIMULATIONS_NONE, &face2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    /* fontface instances are reused starting with win7 */
    ok(face == face2 || broken(face != face2), "got %p, %p\n", face, face2);
    IDWriteFontFace_Release(face2);
    IDWriteFontFile_Release(file2);

    hr = IDWriteFontFace_GetGlyphIndices(face, NULL, 0, NULL);
    ok(hr == E_INVALIDARG || broken(hr == S_OK) /* win8 */, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFace_GetGlyphIndices(face, codePoints, 0, NULL);
    ok(hr == E_INVALIDARG || broken(hr == S_OK) /* win8 */, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFace_GetGlyphIndices(face, codePoints, 0, indices);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFace_GetGlyphIndices(face, NULL, 0, indices);
    ok(hr == E_INVALIDARG || broken(hr == S_OK) /* win8 */, "Unexpected hr %#lx.\n", hr);

    indices[0] = indices[1] = 11;
    hr = IDWriteFontFace_GetGlyphIndices(face, NULL, 1, indices);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(indices[0] == 0, "got index %i\n", indices[0]);
    ok(indices[1] == 11, "got index %i\n", indices[1]);

    if (0) /* crashes on native */
        hr = IDWriteFontFace_GetGlyphIndices(face, NULL, 1, NULL);

    hr = IDWriteFontFace_GetGlyphIndices(face, codePoints, 1, indices);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(indices[0] == 7, "Unexpected glyph index, %u.\n", indices[0]);
    IDWriteFontFace_Release(face);
    IDWriteFontFile_Release(file);

    hr = IDWriteFactory_UnregisterFontFileLoader(factory, &floader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontFileLoader(factory, &floader);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontFileLoader(factory, &floader2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    ref = IDWriteFactory_Release(factory2);
    ok(ref == 0, "factory not released, %lu\n", ref);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_CreateFontFileReference(void)
{
    IDWriteFontFile *file, *file2;
    IDWriteFontFileLoader *loader;
    IDWriteFontFileStream *stream;
    UINT32 key1_size, key2_size;
    const void *key1, *key2;
    HRESULT hr;
    BOOL support;
    DWRITE_FONT_FILE_TYPE type;
    DWRITE_FONT_FACE_TYPE face;
    UINT32 count;
    IDWriteFontFace *fface = NULL;
    IDWriteFactory *factory;
    FILETIME timestamp;
    WCHAR *path;
    ULONG ref;

    path = create_testfontfile(test_fontfile);
    factory = create_factory();

    file = (void *)0xdeadbeef;
    hr = IDWriteFactory_CreateFontFileReference(factory, NULL, NULL, &file);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n",hr);
    ok(!file, "Unexpected pointer %p.\n", file);

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    support = FALSE;
    type = DWRITE_FONT_FILE_TYPE_UNKNOWN;
    face = DWRITE_FONT_FACE_TYPE_CFF;
    count = 0;
    hr = IDWriteFontFile_Analyze(file, &support, &type, &face, &count);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(support == TRUE, "got %i\n", support);
    ok(type == DWRITE_FONT_FILE_TYPE_TRUETYPE, "got %i\n", type);
    ok(face == DWRITE_FONT_FACE_TYPE_TRUETYPE, "got %i\n", face);
    ok(count == 1, "got %i\n", count);

    hr = IDWriteFactory_CreateFontFace(factory, face, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFontFace_Release(fface);
    IDWriteFontFile_Release(file);

    /* File does not have to exist, if timestamp is provided. */
    file = (void *)0xdeadbeef;
    hr = IDWriteFactory_CreateFontFileReference(factory, L"[hello].ttf", NULL, &file);
    ok(hr == DWRITE_E_FILENOTFOUND, "Unexpected hr %#lx.\n",hr);
    ok(!file, "Unexpected pointer %p.\n", file);

    memset(&timestamp, 0xab, sizeof(timestamp));
    hr = IDWriteFactory_CreateFontFileReference(factory, L"[hello].ttf", &timestamp, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    hr = IDWriteFactory_CreateFontFileReference(factory, L"[Hello].ttf", &timestamp, &file2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
    ok(file != file2, "Unexpected pointer.\n");

    hr = IDWriteFontFile_GetReferenceKey(file, &key1, &key1_size);
    ok(hr == S_OK, "Failed to get ref key, hr %#lx.\n", hr);
    hr = IDWriteFontFile_GetReferenceKey(file2, &key2, &key2_size);
    ok(hr == S_OK, "Failed to get ref key, hr %#lx.\n", hr);
    ok(key1_size == key2_size, "Unexpected key sizes %u, %u.\n", key1_size, key2_size);
    if (key1_size == key2_size)
        todo_wine ok(!memcmp(key1, key2, key1_size), "Expected matching keys.\n");

    hr = IDWriteFontFile_GetLoader(file, &loader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    hr = IDWriteFontFileLoader_CreateStreamFromKey(loader, key1, key1_size, &stream);
    todo_wine
    ok(hr == DWRITE_E_FILENOTFOUND, "Unexpected hr %#lx.\n",hr);

    IDWriteFontFileLoader_Release(loader);

    IDWriteFontFile_Release(file2);
    IDWriteFontFile_Release(file);

    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);

    DELETE_FONTFILE(path);
}

static void test_shared_isolated(void)
{
    IDWriteFactory *isolated, *isolated2;
    IDWriteFactory *shared, *shared2;
    HRESULT hr;
    ULONG ref;

    /* invalid type */
    shared = NULL;
    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED+1, &IID_IDWriteFactory, (IUnknown**)&shared);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(shared != NULL, "got %p\n", shared);
    IDWriteFactory_Release(shared);

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown**)&shared);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown**)&shared2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(shared == shared2, "got %p, and %p\n", shared, shared2);
    IDWriteFactory_Release(shared2);

    IDWriteFactory_Release(shared);

    /* we got 2 references, released 2 - still same pointer is returned */
    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown**)&shared2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(shared == shared2, "got %p, and %p\n", shared, shared2);
    IDWriteFactory_Release(shared2);

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown**)&isolated);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown**)&isolated2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(isolated != isolated2, "got %p, and %p\n", isolated, isolated2);
    IDWriteFactory_Release(isolated2);

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IUnknown, (IUnknown**)&isolated2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFactory_Release(isolated2);

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED+1, &IID_IDWriteFactory, (IUnknown**)&isolated2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(shared != isolated2, "got %p, and %p\n", shared, isolated2);

    ref = IDWriteFactory_Release(isolated);
    ok(ref == 0, "factory not released, %lu\n", ref);
    ref = IDWriteFactory_Release(isolated2);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

struct dwrite_fonttable
{
    BYTE *data;
    void  *context;
    UINT32 size;
};

static const void *table_read_ensure(const struct dwrite_fonttable *table, unsigned int offset, unsigned int size)
{
    if (size > table->size || offset > table->size - size)
        return NULL;

    return table->data + offset;
}

static WORD table_read_be_word(const struct dwrite_fonttable *table, void *ptr, DWORD offset)
{
    if (!ptr)
        ptr = table->data;

    if ((BYTE *)ptr < table->data || (BYTE *)ptr - table->data >= table->size)
        return 0;

    if (offset > table->size - sizeof(WORD))
        return 0;

    return GET_BE_WORD(*(WORD *)((BYTE *)ptr + offset));
}

static DWORD table_read_be_dword(const struct dwrite_fonttable *table, void *ptr, DWORD offset)
{
    if (!ptr)
        ptr = table->data;

    if ((BYTE *)ptr < table->data || (BYTE *)ptr - table->data >= table->size)
        return 0;

    if (offset > table->size - sizeof(WORD))
        return 0;

    return GET_BE_DWORD(*(DWORD *)((BYTE *)ptr + offset));
}

static void array_reserve(void **elements, size_t *capacity, size_t count, size_t size)
{
    size_t new_capacity, max_capacity;
    void *new_elements;

    if (count <= *capacity)
        return;

    max_capacity = ~(SIZE_T)0 / size;
    if (count > max_capacity)
        return;

    new_capacity = max(4, *capacity);
    while (new_capacity < count && new_capacity <= max_capacity / 2)
        new_capacity *= 2;
    if (new_capacity < count)
        new_capacity = max_capacity;

    if (!(new_elements = realloc(*elements, new_capacity * size)))
        return;

    *elements = new_elements;
    *capacity = new_capacity;
}

static void opentype_cmap_read_table(const struct dwrite_fonttable *table, UINT16 cmap_index, UINT32 *count,
        size_t *capacity, DWRITE_UNICODE_RANGE **ranges)
{
    const BYTE *tables = table->data + FIELD_OFFSET(struct cmap_header, tables);
    struct cmap_encoding_record *record;
    DWORD table_offset;
    WORD format;
    int j;

    record = (struct cmap_encoding_record *)(tables + cmap_index * sizeof(*record));

    if (!(table_offset = table_read_be_dword(table, record, FIELD_OFFSET(struct cmap_encoding_record, offset))))
        return;

    format = table_read_be_word(table, NULL, table_offset);
    switch (format)
    {
        case OPENTYPE_CMAP_TABLE_SEGMENT_MAPPING:
        {
            UINT16 segment_count = table_read_be_word(table, NULL, table_offset +
                    FIELD_OFFSET(struct cmap_segmented_mapping_0, segCountX2)) / 2;
            DWORD start_code_offset = table_offset + sizeof(struct cmap_segmented_mapping_0) +
                    sizeof(WORD) * segment_count;

            for (j = 0; j < segment_count; ++j) {
                WORD endcode = table_read_be_word(table, NULL, table_offset +
                        FIELD_OFFSET(struct cmap_segmented_mapping_0, endCode) + j * sizeof(WORD));
                WORD first;

                if (endcode == 0xffff)
                    break;

                first = table_read_be_word(table, NULL, start_code_offset + j * sizeof(WORD));

                array_reserve((void **)ranges, capacity, *count + 1, sizeof(**ranges));
                (*ranges)[*count].first = first;
                (*ranges)[*count].last = endcode;
                (*count)++;
            }
            break;
        }
        case OPENTYPE_CMAP_TABLE_SEGMENTED_COVERAGE:
        {
            DWORD num_groups = table_read_be_dword(table, NULL, table_offset +
                    FIELD_OFFSET(struct cmap_segmented_coverage, nGroups));

            for (j = 0; j < num_groups; ++j) {
                DWORD group_offset = table_offset + FIELD_OFFSET(struct cmap_segmented_coverage, groups) +
                        j * sizeof(struct cmap_segmented_coverage_group);
                DWORD first = table_read_be_dword(table, NULL, group_offset +
                        FIELD_OFFSET(struct cmap_segmented_coverage_group, startCharCode));
                DWORD last = table_read_be_dword(table, NULL, group_offset +
                        FIELD_OFFSET(struct cmap_segmented_coverage_group, endCharCode));

                array_reserve((void **)ranges, capacity, *count + 1, sizeof(**ranges));
                (*ranges)[*count].first = first;
                (*ranges)[*count].last = last;
                (*count)++;
            }
            break;
        }
        default:
            ok(0, "%u table format %#x unhandled.\n", cmap_index, format);
    }
}

static UINT32 opentype_cmap_get_unicode_ranges(const struct dwrite_fonttable *table, DWRITE_UNICODE_RANGE **ranges)
{
    int index_full = -1, index_bmp = -1;
    unsigned int i, count = 0;
    size_t capacity = 0;
    const BYTE *tables;
    WORD num_tables;

    *ranges = NULL;

    num_tables = table_read_be_word(table, 0, FIELD_OFFSET(struct cmap_header, num_tables));
    tables = table->data + FIELD_OFFSET(struct cmap_header, tables);

    for (i = 0; i < num_tables; ++i)
    {
        struct cmap_encoding_record *record = (struct cmap_encoding_record *)(tables + i * sizeof(*record));
        WORD platform, encoding;

        platform = table_read_be_word(table, record, FIELD_OFFSET(struct cmap_encoding_record, platformID));
        encoding = table_read_be_word(table, record, FIELD_OFFSET(struct cmap_encoding_record, encodingID));

        if (platform == OPENTYPE_CMAP_TABLE_PLATFORM_WIN)
        {
            if (encoding == OPENTYPE_CMAP_TABLE_ENCODING_UNICODE_FULL)
            {
                index_full = i;
                break;
            }
            else if (encoding == OPENTYPE_CMAP_TABLE_ENCODING_UNICODE_BMP)
                index_bmp = i;
        }
    }

    if (index_full != -1)
        opentype_cmap_read_table(table, index_full, &count, &capacity, ranges);
    else if (index_bmp != -1)
        opentype_cmap_read_table(table, index_bmp, &count, &capacity, ranges);

    return count;
}

static UINT32 fontface_get_expected_unicode_ranges(IDWriteFontFace1 *fontface, DWRITE_UNICODE_RANGE **out)
{
    struct dwrite_fonttable cmap;
    DWRITE_UNICODE_RANGE *ranges;
    UINT32 i, j, count;
    BOOL exists;
    HRESULT hr;

    *out = NULL;

    hr = IDWriteFontFace1_TryGetFontTable(fontface, MS_CMAP_TAG, (const void **)&cmap.data,
            &cmap.size, &cmap.context, &exists);
    if (FAILED(hr) || !exists)
        return 0;

    count = opentype_cmap_get_unicode_ranges(&cmap, &ranges);
    IDWriteFontFace1_ReleaseFontTable(fontface, cmap.context);

    *out = malloc(count * sizeof(**out));

    /* Eliminate duplicates and merge ranges together. */
    for (i = 0, j = 0; i < count; ++i) {
        if (j) {
            DWRITE_UNICODE_RANGE *prev = &(*out)[j-1];
            /* Merge adjacent ranges. */
            if (ranges[i].first == prev->last + 1) {
                prev->last = ranges[i].last;
                continue;
            }
        }
        (*out)[j++] = ranges[i];
    }

    free(ranges);

    return j;
}

static void test_GetUnicodeRanges(void)
{
    IDWriteFontCollection *syscollection;
    DWRITE_UNICODE_RANGE *ranges, r;
    IDWriteFontFile *ffile = NULL;
    IDWriteFontFace1 *fontface1;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    UINT32 count, i;
    HRESULT hr;
    HRSRC font;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    font = FindResourceA(GetModuleHandleA(NULL), (LPCSTR)MAKEINTRESOURCE(1), (LPCSTR)RT_RCDATA);
    ok(font != NULL, "Failed to find font resource\n");

    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &font, sizeof(HRSRC), &rloader, &ffile);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &ffile, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(ffile);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
    IDWriteFontFace_Release(fontface);
    if (hr != S_OK) {
        win_skip("GetUnicodeRanges() is not supported.\n");
        IDWriteFactory_Release(factory);
        return;
    }

    count = 0;
    hr = IDWriteFontFace1_GetUnicodeRanges(fontface1, 0, NULL, &count);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(count > 0, "got %u\n", count);

    count = 1;
    hr = IDWriteFontFace1_GetUnicodeRanges(fontface1, 1, NULL, &count);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(count == 0, "got %u\n", count);

    count = 0;
    hr = IDWriteFontFace1_GetUnicodeRanges(fontface1, 1, &r, &count);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(count > 1, "got %u\n", count);

    ranges = malloc(count*sizeof(DWRITE_UNICODE_RANGE));
    hr = IDWriteFontFace1_GetUnicodeRanges(fontface1, count, ranges, &count);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    ranges[0].first = ranges[0].last = 0;
    hr = IDWriteFontFace1_GetUnicodeRanges(fontface1, 1, ranges, &count);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(ranges[0].first != 0 && ranges[0].last != 0, "got 0x%x-0x%0x\n", ranges[0].first, ranges[0].last);

    free(ranges);

    hr = IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFontFace1_Release(fontface1);

if (strcmp(winetest_platform, "wine")) {

    hr = IDWriteFactory_GetSystemFontCollection(factory, &syscollection, FALSE);
    ok(hr == S_OK, "Failed to get system collection, hr %#lx.\n", hr);

    count = IDWriteFontCollection_GetFontFamilyCount(syscollection);

    for (i = 0; i < count; i++) {
        WCHAR familynameW[256], facenameW[128];
        IDWriteLocalizedStrings *names;
        IDWriteFontFamily *family;
        UINT32 j, k, fontcount;
        IDWriteFont *font;

        hr = IDWriteFontCollection_GetFontFamily(syscollection, i, &family);
        ok(hr == S_OK, "Failed to get font family, hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Failed to get family names, hr %#lx.\n", hr);

        get_enus_string(names, familynameW, ARRAY_SIZE(familynameW));
        IDWriteLocalizedStrings_Release(names);

        fontcount = IDWriteFontFamily_GetFontCount(family);
        for (j = 0; j < fontcount; j++) {
            DWRITE_UNICODE_RANGE *expected_ranges = NULL;
            UINT32 range_count, expected_count;

            hr = IDWriteFontFamily_GetFont(family, j, &font);
            ok(hr == S_OK, "Failed to get font, hr %#lx.\n", hr);

            hr = IDWriteFont_CreateFontFace(font, &fontface);
            ok(hr == S_OK, "Failed to create fontface, hr %#lx.\n", hr);

            hr = IDWriteFont_GetFaceNames(font, &names);
            ok(hr == S_OK, "Failed to get face names, hr %#lx.\n", hr);
            IDWriteFont_Release(font);

            get_enus_string(names, facenameW, ARRAY_SIZE(facenameW));

            IDWriteLocalizedStrings_Release(names);

            if (IDWriteFontFace_IsSymbolFont(fontface))
            {
                static int once;
                if (!once++)
                    skip("GetUnicodeRanges() test does not support symbol fonts.\n");
                IDWriteFontFace_Release(fontface);
                continue;
            }

            IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void **)&fontface1);

            hr = IDWriteFontFace1_GetUnicodeRanges(fontface1, 0, NULL, &range_count);
            ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);

            ranges = malloc(range_count * sizeof(*ranges));

            hr = IDWriteFontFace1_GetUnicodeRanges(fontface1, range_count, ranges, &range_count);
            ok(hr == S_OK, "Failed to get ranges, hr %#lx.\n", hr);

            expected_count = fontface_get_expected_unicode_ranges(fontface1, &expected_ranges);
            ok(expected_count == range_count, "%s - %s: unexpected range count %u, expected %u.\n",
                    wine_dbgstr_w(familynameW), wine_dbgstr_w(facenameW), range_count, expected_count);

            if (expected_count == range_count) {
                if (memcmp(expected_ranges, ranges, expected_count * sizeof(*ranges))) {
                    for (k = 0; k < expected_count; ++k) {
                        BOOL failed = memcmp(&expected_ranges[k], &ranges[k], sizeof(*ranges));
                        ok(!failed, "%u: %s - %s mismatching range [%#x, %#x] vs [%#x, %#x].\n", k,
                                wine_dbgstr_w(familynameW), wine_dbgstr_w(facenameW), ranges[k].first, ranges[k].last,
                                expected_ranges[k].first, expected_ranges[k].last);
                        if (failed)
                            break;
                    }
                }
            }

            free(expected_ranges);
            free(ranges);

            IDWriteFontFace1_Release(fontface1);
            IDWriteFontFace_Release(fontface);
        }

        IDWriteFontFamily_Release(family);
    }

    IDWriteFontCollection_Release(syscollection);
}
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetFontFromFontFace(void)
{
    IDWriteFontFace *fontface, *fontface2;
    IDWriteFontCollection *collection;
    IDWriteFont *font, *font2, *font3;
    IDWriteFontFamily *family;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontCollection_GetFontFamily(collection, 0, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    font2 = NULL;
    hr = IDWriteFontCollection_GetFontFromFontFace(collection, fontface, &font2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(font2 != font, "got %p, %p\n", font2, font);

    font3 = NULL;
    hr = IDWriteFontCollection_GetFontFromFontFace(collection, fontface, &font3);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(font3 != font && font3 != font2, "got %p, %p, %p\n", font3, font2, font);

    hr = IDWriteFont_CreateFontFace(font2, &fontface2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(fontface2 == fontface, "got %p, %p\n", fontface2, fontface);
    IDWriteFontFace_Release(fontface2);

    hr = IDWriteFont_CreateFontFace(font3, &fontface2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(fontface2 == fontface, "got %p, %p\n", fontface2, fontface);
    IDWriteFontFace_Release(fontface2);
    IDWriteFontFace_Release(fontface);
    IDWriteFont_Release(font3);
    IDWriteFactory_Release(factory);

    /* fontface that wasn't created from this collection */
    factory = create_factory();
    path = create_testfontfile(test_fontfile);

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(file);

    hr = IDWriteFontCollection_GetFontFromFontFace(collection, fontface, &font3);
    ok(hr == DWRITE_E_NOFONT, "Unexpected hr %#lx.\n", hr);
    ok(font3 == NULL, "got %p\n", font3);
    IDWriteFontFace_Release(fontface);

    IDWriteFont_Release(font);
    IDWriteFont_Release(font2);
    IDWriteFontFamily_Release(family);
    IDWriteFontCollection_Release(collection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_GetFirstMatchingFont(void)
{
    DWRITE_FONT_SIMULATIONS simulations;
    IDWriteFontCollection *collection;
    IDWriteFontFamily *family;
    IDWriteFont *font, *font2;
    IDWriteFactory *factory;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontCollection_GetFontFamily(collection, 0, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(font != font2, "got %p, %p\n", font, font2);
    IDWriteFont_Release(font);
    IDWriteFont_Release(font2);

    /* out-of-range font props are allowed */
    hr = IDWriteFontFamily_GetFirstMatchingFont(family, 1000, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL, 10, DWRITE_FONT_STYLE_NORMAL, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        10, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);

    IDWriteFontFamily_Release(family);

    font = get_tahoma_instance(factory, DWRITE_FONT_STYLE_ITALIC);
    simulations = IDWriteFont_GetSimulations(font);
    ok(simulations == DWRITE_FONT_SIMULATIONS_OBLIQUE, "%d\n", simulations);
    IDWriteFont_Release(font);

    IDWriteFontCollection_Release(collection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetMatchingFonts(void)
{
    IDWriteFontCollection *collection;
    IDWriteFontFamily *family;
    IDWriteFactory *factory;
    IDWriteFontList *fontlist, *fontlist2;
    IDWriteFontList1 *fontlist1;
    IDWriteFontList2 *fontlist3;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontCollection_GetFontFamily(collection, 0, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* out-of-range font props are allowed */
    hr = IDWriteFontFamily_GetMatchingFonts(family, 1000, DWRITE_FONT_STRETCH_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, &fontlist);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontList_Release(fontlist);

    hr = IDWriteFontFamily_GetMatchingFonts(family, DWRITE_FONT_WEIGHT_NORMAL, 10,
        DWRITE_FONT_STYLE_NORMAL, &fontlist);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontList_Release(fontlist);

    hr = IDWriteFontFamily_GetMatchingFonts(family, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        10, &fontlist);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontList_Release(fontlist);

    hr = IDWriteFontFamily_GetMatchingFonts(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &fontlist);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFamily_GetMatchingFonts(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &fontlist2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(fontlist != fontlist2, "got %p, %p\n", fontlist, fontlist2);
    IDWriteFontList_Release(fontlist2);

    hr = IDWriteFontList_QueryInterface(fontlist, &IID_IDWriteFontList1, (void**)&fontlist1);
    if (hr == S_OK) {
        IDWriteFontFaceReference *ref, *ref1;
        IDWriteFont3 *font;
        UINT32 count;

        count = IDWriteFontList1_GetFontCount(fontlist1);
        ok(count > 0, "got %u\n", count);

        font = (void*)0xdeadbeef;
        hr = IDWriteFontList1_GetFont(fontlist1, ~0u, &font);
        ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
        ok(font == NULL, "got %p\n", font);

        font = (void*)0xdeadbeef;
        hr = IDWriteFontList1_GetFont(fontlist1, count, &font);
        ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
        ok(font == NULL, "got %p\n", font);

        hr = IDWriteFontList1_GetFont(fontlist1, 0, &font);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        IDWriteFont3_Release(font);

        hr = IDWriteFontList1_GetFontFaceReference(fontlist1, 0, &ref);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontList1_GetFontFaceReference(fontlist1, 0, &ref1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(ref != ref1, "got %p, %p\n", ref, ref1);

        IDWriteFontFaceReference_Release(ref1);
        IDWriteFontFaceReference_Release(ref);
        IDWriteFontList1_Release(fontlist1);
    }
    else
        win_skip("IDWriteFontList1 is not supported.\n");

    if (SUCCEEDED(IDWriteFontList_QueryInterface(fontlist, &IID_IDWriteFontList2, (void **)&fontlist3)))
    {
        IDWriteFontSet1 *fontset, *fontset2;

        hr = IDWriteFontList2_GetFontSet(fontlist3, &fontset);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontList2_GetFontSet(fontlist3, &fontset2);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(fontset != fontset2, "Unexpected instance.\n");

        IDWriteFontSet1_Release(fontset2);
        IDWriteFontSet1_Release(fontset);

        IDWriteFontList2_Release(fontlist3);
    }
    else
        win_skip("IDWriteFontList2 is not supported.\n");

    IDWriteFontList_Release(fontlist);
    IDWriteFontFamily_Release(family);

    IDWriteFontCollection_Release(collection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetInformationalStrings(void)
{
    IDWriteLocalizedStrings *strings, *strings2;
    IDWriteFontCollection *collection;
    IDWriteFontFace3 *fontface3;
    IDWriteFontFace *fontface;
    IDWriteFontFamily *family;
    IDWriteFactory *factory;
    IDWriteFont *font;
    BOOL exists;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontCollection_GetFontFamily(collection, 0, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    exists = TRUE;
    strings = (void *)0xdeadbeef;
    hr = IDWriteFont_GetInformationalStrings(font, 0xdead, &strings, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(exists == FALSE, "got %d\n", exists);
    ok(strings == NULL, "got %p\n", strings);

    exists = TRUE;
    strings = NULL;
    hr = IDWriteFont_GetInformationalStrings(font, DWRITE_INFORMATIONAL_STRING_NONE, &strings, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(exists == FALSE, "got %d\n", exists);

    exists = FALSE;
    strings = NULL;
    hr = IDWriteFont_GetInformationalStrings(font, DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES, &strings, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(exists == TRUE, "got %d\n", exists);

    /* strings instance is not reused */
    strings2 = NULL;
    hr = IDWriteFont_GetInformationalStrings(font, DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES, &strings2, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(strings2 != strings, "got %p, %p\n", strings2, strings);

    IDWriteLocalizedStrings_Release(strings);
    IDWriteLocalizedStrings_Release(strings2);

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Failed to create fontface, hr %#lx.\n", hr);

    if (SUCCEEDED(hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace3, (void **)&fontface3)))
    {
        hr = IDWriteFontFace3_GetInformationalStrings(fontface3, DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES,
                &strings, &exists);
        ok(hr == S_OK, "Failed to get info strings, hr %#lx.\n", hr);
        IDWriteLocalizedStrings_Release(strings);

        IDWriteFontFace3_Release(fontface3);
    }
    else
        win_skip("IDWriteFontFace3::GetInformationalStrings() is not supported.\n");

    IDWriteFontFace_Release(fontface);

    IDWriteFont_Release(font);
    IDWriteFontFamily_Release(family);
    IDWriteFontCollection_Release(collection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetGdiInterop(void)
{
    IDWriteGdiInterop *interop, *interop2;
    IDWriteFactory *factory, *factory2;
    IDWriteFont *font;
    LOGFONTW logfont;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    interop = NULL;
    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    interop2 = NULL;
    hr = IDWriteFactory_GetGdiInterop(factory, &interop2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(interop == interop2, "got %p, %p\n", interop, interop2);
    IDWriteGdiInterop_Release(interop2);

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown**)&factory2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* each factory gets its own interop */
    interop2 = NULL;
    hr = IDWriteFactory_GetGdiInterop(factory2, &interop2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(interop != interop2, "got %p, %p\n", interop, interop2);

    /* release factory - interop still works */
    IDWriteFactory_Release(factory2);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop2, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);

    IDWriteGdiInterop_Release(interop2);
    IDWriteGdiInterop_Release(interop);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void *map_font_file(const WCHAR *filename, DWORD *file_size)
{
    HANDLE file, mapping;
    void *ptr;

    file = CreateFileW(filename, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, 0);
    if (file == INVALID_HANDLE_VALUE) return NULL;

    *file_size = GetFileSize(file, NULL);

    mapping = CreateFileMappingA(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!mapping)
    {
        CloseHandle(file);
        return NULL;
    }

    ptr = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);

    CloseHandle(file);
    CloseHandle(mapping);
    return ptr;
}

struct font_realization_info
{
    DWORD size;
    DWORD flags;
    DWORD cache_num;
    DWORD instance_id;
    DWORD file_count;
    WORD  face_index;
    WORD  simulations;
};

static void test_CreateFontFaceFromHdc(void)
{
    IDWriteFontFileStream *stream, *stream2;
    void *font_data, *fragment_context;
    struct font_realization_info info;
    const void *refkey, *fragment;
    IDWriteFontFileLoader *loader;
    DWORD data_size, num_fonts;
    IDWriteGdiInterop *interop;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    UINT64 size, writetime;
    IDWriteFontFile *file;
    HFONT hfont, oldhfont;
    UINT32 count, dummy;
    LOGFONTW logfont;
    HANDLE resource;
    IUnknown *unk;
    LOGFONTA lf;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;
    BOOL ret;
    HDC hdc;

    factory = create_factory();

    pGetFontRealizationInfo = (void *)GetProcAddress(GetModuleHandleA("gdi32"), "GetFontRealizationInfo");

    interop = NULL;
    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* Invalid HDC. */
    fontface = (void*)0xdeadbeef;
    hr = IDWriteGdiInterop_CreateFontFaceFromHdc(interop, NULL, &fontface);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(fontface == NULL, "got %p\n", fontface);

    fontface = (void *)0xdeadbeef;
    hr = IDWriteGdiInterop_CreateFontFaceFromHdc(interop, (HDC)0xdeadbeef, &fontface);
    ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
    ok(fontface == NULL, "got %p\n", fontface);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hfont = CreateFontIndirectW(&logfont);
    hdc = CreateCompatibleDC(0);
    oldhfont = SelectObject(hdc, hfont);

    fontface = NULL;
    hr = IDWriteGdiInterop_CreateFontFaceFromHdc(interop, hdc, &fontface);
    ok(hr == S_OK, "Failed to create font face, hr %#lx.\n", hr);

    count = 1;
    hr = IDWriteFontFace_GetFiles(fontface, &count, &file);
    ok(hr == S_OK, "Failed to get font files, hr %#lx.\n", hr);

    hr = IDWriteFontFile_GetLoader(file, &loader);
    ok(hr == S_OK, "Failed to get file loader, hr %#lx.\n", hr);

    hr = IDWriteFontFileLoader_QueryInterface(loader, &IID_IDWriteLocalFontFileLoader, (void **)&unk);
    ok(hr == S_OK || broken(hr == E_NOINTERFACE) /* Vista */, "Expected local loader, hr %#lx.\n", hr);
    if (unk)
        IUnknown_Release(unk);

    IDWriteFontFileLoader_Release(loader);
    IDWriteFontFile_Release(file);

    IDWriteFontFace_Release(fontface);
    DeleteObject(SelectObject(hdc, oldhfont));

    /* Select bitmap font MS Sans Serif, format that's not supported by DirectWrite. */
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -12;
    strcpy(lf.lfFaceName, "MS Sans Serif");

    hfont = CreateFontIndirectA(&lf);
    oldhfont = SelectObject(hdc, hfont);

    fontface = (void *)0xdeadbeef;
    hr = IDWriteGdiInterop_CreateFontFaceFromHdc(interop, hdc, &fontface);
    ok(hr == DWRITE_E_FILEFORMAT || broken(hr == E_FAIL) /* Vista */, "Unexpected hr %#lx.\n", hr);
    ok(fontface == NULL, "got %p\n", fontface);

    DeleteObject(SelectObject(hdc, oldhfont));

    /* Memory resource font */
    path = create_testfontfile(test_fontfile);

    data_size = 0;
    font_data = map_font_file(path, &data_size);

    num_fonts = 0;
    resource = AddFontMemResourceEx(font_data, data_size, NULL, &num_fonts);
    ok(resource != NULL, "Failed to add memory resource font, %ld.\n", GetLastError());
    ok(num_fonts == 1, "Unexpected number of fonts.\n");

    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -12;
    strcpy(lf.lfFaceName, "wine_test");

    hfont = CreateFontIndirectA(&lf);
    ok(hfont != NULL, "Failed to create a font.\n");
    oldhfont = SelectObject(hdc, hfont);

    hr = IDWriteGdiInterop_CreateFontFaceFromHdc(interop, hdc, &fontface);
    ok(hr == S_OK, "Failed to create fontface, hr %#lx.\n", hr);

    count = 1;
    hr = IDWriteFontFace_GetFiles(fontface, &count, &file);
    ok(hr == S_OK, "Failed to get font files, hr %#lx.\n", hr);

    hr = IDWriteFontFile_GetLoader(file, &loader);
    ok(hr == S_OK, "Failed to get file loader, hr %#lx.\n", hr);

    hr = IDWriteFactory_RegisterFontFileLoader(factory, loader);
    ok(hr == DWRITE_E_ALREADYREGISTERED, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFileLoader_QueryInterface(loader, &IID_IDWriteInMemoryFontFileLoader, (void **)&unk);
    ok(hr == E_NOINTERFACE, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFileLoader_QueryInterface(loader, &IID_IDWriteLocalFontFileLoader, (void **)&unk);
    ok(hr == E_NOINTERFACE, "Unexpected hr %#lx.\n", hr);

    count = 0;
    hr = IDWriteFontFile_GetReferenceKey(file, &refkey, &count);
    ok(hr == S_OK, "Failed to get ref key, hr %#lx.\n", hr);
    ok(count > 0, "Unexpected key length %u.\n", count);

    if (pGetFontRealizationInfo)
    {
        info.size = sizeof(info);
        ret = pGetFontRealizationInfo(hdc, &info);
        ok(ret, "Failed to get realization info.\n");
        ok(count == sizeof(info.instance_id), "Unexpected key size.\n");
        ok(*(DWORD *)refkey == info.instance_id, "Unexpected stream key.\n");
    }
    else
        win_skip("GetFontRealizationInfo() is not available.\n");

    hr = IDWriteFontFileLoader_CreateStreamFromKey(loader, refkey, count, &stream);
    ok(hr == S_OK, "Failed to create file stream, hr %#lx.\n", hr);

    hr = IDWriteFontFileLoader_CreateStreamFromKey(loader, refkey, count, &stream2);
    ok(hr == S_OK, "Failed to create file stream, hr %#lx.\n", hr);
    ok(stream2 != stream, "Unexpected stream instance.\n");
    IDWriteFontFileStream_Release(stream2);

    dummy = 1;
    hr = IDWriteFontFileLoader_CreateStreamFromKey(loader, &dummy, count, &stream2);
    ok(hr == S_OK, "Failed to create file stream, hr %#lx.\n", hr);

    writetime = 1;
    hr = IDWriteFontFileStream_GetLastWriteTime(stream2, &writetime);
    ok(hr == E_NOTIMPL, "Unexpected hr %#lx.\n", hr);
    ok(writetime == 1, "Unexpected write time.\n");

    IDWriteFontFileStream_Release(stream2);

    hr = IDWriteFontFileStream_GetFileSize(stream, &size);
    ok(hr == S_OK, "Failed to get stream size, hr %#lx.\n", hr);
    ok(size == data_size, "Unexpected stream size.\n");

    hr = IDWriteFontFileStream_GetLastWriteTime(stream, &writetime);
    ok(hr == E_NOTIMPL, "Unexpected hr %#lx.\n", hr);

    fragment_context = NULL;
    hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment, 0, size, &fragment_context);
    ok(hr == S_OK, "Failed to read fragment, hr %#lx.\n", hr);
    ok(fragment_context != NULL, "Unexpected context %p.\n", fragment_context);
    ok(fragment == fragment_context, "Unexpected data pointer %p, context %p.\n", fragment, fragment_context);
    IDWriteFontFileStream_ReleaseFileFragment(stream, fragment_context);

    hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment, 0, size + 1, &fragment_context);
    ok(FAILED(hr), "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment, size - 1, size / 2, &fragment_context);
    ok(FAILED(hr), "Unexpected hr %#lx.\n", hr);

    IDWriteFontFileStream_Release(stream);

    IDWriteFontFileLoader_Release(loader);
    IDWriteFontFile_Release(file);

    IDWriteFontFace_Release(fontface);

    ret = RemoveFontMemResourceEx(resource);
    ok(ret, "Failed to remove memory resource font, %ld.\n", GetLastError());

    UnmapViewOfFile(font_data);

    DELETE_FONTFILE(path);

    DeleteObject(SelectObject(hdc, oldhfont));
    DeleteDC(hdc);
    IDWriteGdiInterop_Release(interop);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetSimulations(void)
{
    DWRITE_FONT_SIMULATIONS simulations;
    IDWriteGdiInterop *interop;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFont *font;
    LOGFONTW logfont;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    simulations = IDWriteFont_GetSimulations(font);
    ok(simulations == DWRITE_FONT_SIMULATIONS_OBLIQUE, "got %d\n", simulations);
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    simulations = IDWriteFontFace_GetSimulations(fontface);
    ok(simulations == DWRITE_FONT_SIMULATIONS_OBLIQUE, "got %d\n", simulations);
    IDWriteFontFace_Release(fontface);
    IDWriteFont_Release(font);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 0;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    simulations = IDWriteFont_GetSimulations(font);
    ok(simulations == DWRITE_FONT_SIMULATIONS_NONE, "got %d\n", simulations);
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    simulations = IDWriteFontFace_GetSimulations(fontface);
    ok(simulations == DWRITE_FONT_SIMULATIONS_NONE, "got %d\n", simulations);
    IDWriteFontFace_Release(fontface);
    IDWriteFont_Release(font);

    IDWriteGdiInterop_Release(interop);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetFaceNames(void)
{
    IDWriteLocalizedStrings *strings, *strings2, *strings3;
    IDWriteFontFace3 *fontface3;
    IDWriteGdiInterop *interop;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    UINT32 count, index;
    IDWriteFont *font;
    LOGFONTW logfont;
    WCHAR buffW[255];
    BOOL exists;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hr = IDWriteGdiInterop_CreateFontFromLOGFONT(interop, &logfont, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFont_GetFaceNames(font, &strings);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFont_GetFaceNames(font, &strings2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(strings != strings2, "got %p, %p\n", strings2, strings);
    IDWriteLocalizedStrings_Release(strings2);

    count = IDWriteLocalizedStrings_GetCount(strings);
    ok(count == 1, "got %d\n", count);

    index = 1;
    exists = FALSE;
    hr = IDWriteLocalizedStrings_FindLocaleName(strings, L"en-Us", &index, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(index == 0 && exists, "got %d, %d\n", index, exists);

    count = 0;
    hr = IDWriteLocalizedStrings_GetLocaleNameLength(strings, 1, &count);
    ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
    ok(count == ~0, "got %d\n", count);

    /* for simulated faces names are also simulated */
    buffW[0] = 0;
    hr = IDWriteLocalizedStrings_GetLocaleName(strings, 0, buffW, ARRAY_SIZE(buffW));
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!lstrcmpW(buffW, L"en-us"), "Unexpected locale name %s.\n", wine_dbgstr_w(buffW));

    buffW[0] = 0;
    hr = IDWriteLocalizedStrings_GetString(strings, 0, buffW, ARRAY_SIZE(buffW));
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!lstrcmpW(buffW, L"Oblique"), "got %s\n", wine_dbgstr_w(buffW));
    IDWriteLocalizedStrings_Release(strings);

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Failed to create a font face, hr %#lx.\n", hr);

    if (SUCCEEDED(IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace3, (void **)&fontface3)))
    {
        hr = IDWriteFontFace3_GetFaceNames(fontface3, &strings2);
        ok(hr == S_OK, "Failed to get face names, hr %#lx.\n", hr);

        hr = IDWriteFontFace3_GetFaceNames(fontface3, &strings3);
        ok(hr == S_OK, "Failed to get face names, hr %#lx.\n", hr);
        ok(strings2 != strings3, "Unexpected instance.\n");
        IDWriteLocalizedStrings_Release(strings3);

        buffW[0] = 0;
        hr = IDWriteLocalizedStrings_GetString(strings2, 0, buffW, ARRAY_SIZE(buffW));
        ok(hr == S_OK, "Failed to get a string, hr %#lx.\n", hr);
        ok(!lstrcmpW(buffW, L"Oblique"), "Unexpected name %s.\n", wine_dbgstr_w(buffW));
        IDWriteLocalizedStrings_Release(strings2);

        IDWriteFontFace3_Release(fontface3);
    }
    else
        win_skip("GetFaceNames() is not supported.\n");

    IDWriteFontFace_Release(fontface);

    IDWriteFont_Release(font);
    IDWriteGdiInterop_Release(interop);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

struct local_refkey
{
    FILETIME writetime;
    WCHAR name[1];
};

static void test_TryGetFontTable(void)
{
    IDWriteLocalFontFileLoader *localloader;
    WIN32_FILE_ATTRIBUTE_DATA info;
    const struct local_refkey *key;
    IDWriteFontFileLoader *loader;
    const void *table, *table2;
    IDWriteFontFace *fontface;
    void *context, *context2;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    WCHAR buffW[MAX_PATH];
    BOOL exists, ret;
    UINT32 size, len;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    path = create_testfontfile(test_fontfile);

    factory = create_factory();

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    key = NULL;
    size = 0;
    hr = IDWriteFontFile_GetReferenceKey(file, (const void**)&key, &size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(size != 0, "got %u\n", size);

    ret = GetFileAttributesExW(path, GetFileExInfoStandard, &info);
    ok(ret, "got %d\n", ret);
    ok(!memcmp(&info.ftLastWriteTime, &key->writetime, sizeof(key->writetime)), "got wrong write time\n");

    hr = IDWriteFontFile_GetLoader(file, &loader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFileLoader_QueryInterface(loader, &IID_IDWriteLocalFontFileLoader, (void**)&localloader);
    IDWriteFontFileLoader_Release(loader);

    hr = IDWriteLocalFontFileLoader_GetFilePathLengthFromKey(localloader, key, size, &len);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(lstrlenW(key->name) == len, "path length %d\n", len);

    hr = IDWriteLocalFontFileLoader_GetFilePathFromKey(localloader, key, size, buffW, ARRAY_SIZE(buffW));
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!lstrcmpW(buffW, key->name), "got %s, expected %s\n", wine_dbgstr_w(buffW), wine_dbgstr_w(key->name));
    IDWriteLocalFontFileLoader_Release(localloader);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0, 0, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    exists = FALSE;
    context = (void*)0xdeadbeef;
    table = NULL;
    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_CMAP_TAG, &table, &size, &context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
    ok(exists == TRUE, "got %d\n", exists);
    ok(context == NULL && table != NULL, "cmap: context %p, table %p\n", context, table);

    exists = FALSE;
    context2 = (void*)0xdeadbeef;
    table2 = NULL;
    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_CMAP_TAG, &table2, &size, &context2, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
    ok(exists == TRUE, "got %d\n", exists);
    ok(context2 == context && table2 == table, "cmap: context2 %p, table2 %p\n", context2, table2);

    IDWriteFontFace_ReleaseFontTable(fontface, context2);
    IDWriteFontFace_ReleaseFontTable(fontface, context);

    /* table does not exist */
    exists = TRUE;
    context = (void*)0xdeadbeef;
    table = (void*)0xdeadbeef;
    hr = IDWriteFontFace_TryGetFontTable(fontface, 0xabababab, &table, &size, &context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(exists == FALSE, "got %d\n", exists);
    ok(context == NULL && table == NULL, "got context %p, table pointer %p\n", context, table);

    IDWriteFontFace_Release(fontface);
    IDWriteFontFile_Release(file);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_ConvertFontToLOGFONT(void)
{
    IDWriteFactory *factory, *factory2;
    IDWriteFontCollection *collection;
    IDWriteGdiInterop *interop;
    IDWriteFontFamily *family;
    IDWriteFactory3 *factory3;
    IDWriteFont *font;
    LOGFONTW logfont;
    UINT32 i, count;
    BOOL system;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();
    factory2 = create_factory();

    interop = NULL;
    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_GetSystemFontCollection(factory2, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontCollection_GetFontFamily(collection, 0, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

if (0) { /* crashes on native */
    IDWriteGdiInterop_ConvertFontToLOGFONT(interop, NULL, NULL, NULL);
    IDWriteGdiInterop_ConvertFontToLOGFONT(interop, NULL, &logfont, NULL);
    IDWriteGdiInterop_ConvertFontToLOGFONT(interop, font, NULL, &system);
}

    memset(&logfont, 0xcc, sizeof(logfont));
    system = TRUE;
    hr = IDWriteGdiInterop_ConvertFontToLOGFONT(interop, NULL, &logfont, &system);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(!system, "got %d\n", system);
    ok(logfont.lfFaceName[0] == 0, "got face name %s\n", wine_dbgstr_w(logfont.lfFaceName));

    IDWriteFontFamily_Release(family);
    IDWriteFont_Release(font);

    count = IDWriteFontCollection_GetFontFamilyCount(collection);
    for (i = 0; i < count; i++) {
        WCHAR nameW[128], familynameW[64], facenameW[64];
        IDWriteLocalizedStrings *names;
        DWRITE_FONT_SIMULATIONS sim;
        IDWriteFontFamily *family;
        UINT32 font_count, j;
        IDWriteFont *font;
        LOGFONTW lf;

        hr = IDWriteFontCollection_GetFontFamily(collection, i, &family);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        get_enus_string(names, familynameW, ARRAY_SIZE(familynameW));
        IDWriteLocalizedStrings_Release(names);

        font_count = IDWriteFontFamily_GetFontCount(family);

        for (j = 0; j < font_count; ++j)
        {
            IDWriteFontFace *fontface;
            BOOL has_variations;

            hr = IDWriteFontFamily_GetFont(family, j, &font);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            hr = IDWriteFont_GetFaceNames(font, &names);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            get_enus_string(names, facenameW, ARRAY_SIZE(facenameW));
            IDWriteLocalizedStrings_Release(names);

            lstrcpyW(nameW, familynameW);
            lstrcatW(nameW, L" ");
            lstrcatW(nameW, facenameW);

            hr = IDWriteFont_CreateFontFace(font, &fontface);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            has_variations = has_face_variations(fontface);
            IDWriteFontFace_Release(fontface);

            if (has_variations)
            {
                static int once;
                if (!once++)
                    skip("ConvertFontToLOGFONT() test does not support variable fonts.\n");
                IDWriteFont_Release(font);
                continue;
            }

            system = FALSE;
            memset(&logfont, 0xcc, sizeof(logfont));
            hr = IDWriteGdiInterop_ConvertFontToLOGFONT(interop, font, &logfont, &system);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(system, "got %d\n", system);

            sim = IDWriteFont_GetSimulations(font);

            winetest_push_context("Font %s", wine_dbgstr_w(nameW));

            get_logfont_from_font(font, &lf);
            ok(logfont.lfWeight == lf.lfWeight, "Unexpected lfWeight %ld, expected lfWeight %ld, font weight %d, "
                    "bold simulation %s.\n", logfont.lfWeight, lf.lfWeight, IDWriteFont_GetWeight(font),
                    sim & DWRITE_FONT_SIMULATIONS_BOLD ? "yes" : "no");
            ok(logfont.lfItalic == lf.lfItalic, "Unexpected italic flag %d, oblique simulation %s.\n",
                    logfont.lfItalic, sim & DWRITE_FONT_SIMULATIONS_OBLIQUE ? "yes" : "no");
            ok(!lstrcmpW(logfont.lfFaceName, lf.lfFaceName), "Unexpected facename %s, expected %s.\n",
                    wine_dbgstr_w(logfont.lfFaceName), wine_dbgstr_w(lf.lfFaceName));

            ok(logfont.lfOutPrecision == OUT_OUTLINE_PRECIS, "Unexpected output precision %d.\n", logfont.lfOutPrecision);
            ok(logfont.lfClipPrecision == CLIP_DEFAULT_PRECIS, "Unexpected clipping precision %d.\n", logfont.lfClipPrecision);
            ok(logfont.lfQuality == DEFAULT_QUALITY, "Unexpected quality %d.\n", logfont.lfQuality);
            ok(logfont.lfPitchAndFamily == DEFAULT_PITCH, "Unexpected pitch %d.\n", logfont.lfPitchAndFamily);

            winetest_pop_context();

            IDWriteFont_Release(font);
        }

        IDWriteFontFamily_Release(family);
    }

    IDWriteFactory_Release(factory2);

    if (SUCCEEDED(IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory3, (void **)&factory3)))
    {
        IDWriteFontCollection1 *collection2;
        IDWriteFontSet *fontset, *fontset2;
        IDWriteFontSetBuilder2 *builder2;
        IDWriteFontSetBuilder *builder;
        WCHAR *path;

        /* System font set -> collection -> ConvertFontToLOGFONT() */
        hr = IDWriteFactory3_GetSystemFontSet(factory3, &fontset);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFactory3_CreateFontCollectionFromFontSet(factory3, fontset, &collection2);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontCollection1_GetFontFamily(collection2, 0, (IDWriteFontFamily1 **)&family);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFont(family, 0, &font);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        system = FALSE;
        memset(&logfont, 0, sizeof(logfont));
        hr = IDWriteGdiInterop_ConvertFontToLOGFONT(interop, font, &logfont, &system);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(system, "Unexpected flag %d.\n", system);

        IDWriteFont_Release(font);
        IDWriteFontSet_Release(fontset);
        IDWriteFontFamily_Release(family);
        IDWriteFontCollection1_Release(collection2);

        /* User font set using local file -> custom collection -> ConvertFontToLOGFONT() */
        hr = IDWriteFactory3_CreateFontSetBuilder(factory3, &builder);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        if (SUCCEEDED(IDWriteFontSetBuilder_QueryInterface(builder, &IID_IDWriteFontSetBuilder2, (void **)&builder2)))
        {
            path = create_testfontfile(test_fontfile);

            hr = IDWriteFontSetBuilder2_AddFontFile(builder2, path);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            hr = IDWriteFontSetBuilder_CreateFontSet(builder, &fontset2);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            hr = IDWriteFactory3_CreateFontCollectionFromFontSet(factory3, fontset2, &collection2);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            hr = IDWriteFontCollection1_GetFontFamily(collection2, 0, (IDWriteFontFamily1 **)&family);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            hr = IDWriteFontFamily_GetFont(family, 0, &font);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            system = FALSE;
            memset(&logfont, 0, sizeof(logfont));
            hr = IDWriteGdiInterop_ConvertFontToLOGFONT(interop, font, &logfont, &system);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(system, "Unexpected flag %d.\n", system);

            IDWriteFont_Release(font);
            IDWriteFontSet_Release(fontset2);
            IDWriteFontFamily_Release(family);
            IDWriteFontCollection1_Release(collection2);

            IDWriteFontSetBuilder2_Release(builder2);
            DeleteFileW(path);
        }

        IDWriteFontSetBuilder_Release(builder);

        IDWriteFactory3_Release(factory3);
    }

    IDWriteFontCollection_Release(collection);
    IDWriteGdiInterop_Release(interop);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_CreateStreamFromKey(void)
{
    IDWriteLocalFontFileLoader *localloader;
    IDWriteFontFileStream *stream, *stream2;
    IDWriteFontFileLoader *loader;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    UINT64 writetime;
    WCHAR *path;
    void *key;
    UINT32 size;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    path = create_testfontfile(test_fontfile);

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    key = NULL;
    size = 0;
    hr = IDWriteFontFile_GetReferenceKey(file, (const void**)&key, &size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(size != 0, "got %u\n", size);

    hr = IDWriteFontFile_GetLoader(file, &loader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFileLoader_QueryInterface(loader, &IID_IDWriteLocalFontFileLoader, (void**)&localloader);
    IDWriteFontFileLoader_Release(loader);

    hr = IDWriteLocalFontFileLoader_CreateStreamFromKey(localloader, key, size, &stream);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(stream, 1);

    hr = IDWriteLocalFontFileLoader_CreateStreamFromKey(localloader, key, size, &stream2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(stream == stream2 || broken(stream != stream2) /* Win7 SP0 */, "got %p, %p\n", stream, stream2);
    if (stream == stream2)
        EXPECT_REF(stream, 2);
    IDWriteFontFileStream_Release(stream);
    IDWriteFontFileStream_Release(stream2);

    hr = IDWriteLocalFontFileLoader_CreateStreamFromKey(localloader, key, size, &stream);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(stream, 1);

    writetime = 0;
    hr = IDWriteFontFileStream_GetLastWriteTime(stream, &writetime);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(writetime != 0, "got %s\n", wine_dbgstr_longlong(writetime));

    IDWriteFontFileStream_Release(stream);
    IDWriteFontFile_Release(file);

    IDWriteLocalFontFileLoader_Release(localloader);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_ReadFileFragment(void)
{
    IDWriteLocalFontFileLoader *localloader;
    IDWriteFontFileStream *stream;
    IDWriteFontFileLoader *loader;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    const void *fragment, *fragment2;
    void *key, *context, *context2;
    UINT64 filesize;
    UINT32 size;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    path = create_testfontfile(test_fontfile);

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    key = NULL;
    size = 0;
    hr = IDWriteFontFile_GetReferenceKey(file, (const void**)&key, &size);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(size != 0, "got %u\n", size);

    hr = IDWriteFontFile_GetLoader(file, &loader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFileLoader_QueryInterface(loader, &IID_IDWriteLocalFontFileLoader, (void**)&localloader);
    IDWriteFontFileLoader_Release(loader);

    hr = IDWriteLocalFontFileLoader_CreateStreamFromKey(localloader, key, size, &stream);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFileStream_GetFileSize(stream, &filesize);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* reading past the end of the stream */
    fragment = (void*)0xdeadbeef;
    context = (void*)0xdeadbeef;
    hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment, 0, filesize+1, &context);
    ok(hr == E_FAIL, "Unexpected hr %#lx.\n", hr);
    ok(context == NULL, "got %p\n", context);
    ok(fragment == NULL, "got %p\n", fragment);

    fragment = (void*)0xdeadbeef;
    context = (void*)0xdeadbeef;
    hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment, 0, filesize, &context);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(context == NULL, "got %p\n", context);
    ok(fragment != NULL, "got %p\n", fragment);

    fragment2 = (void*)0xdeadbeef;
    context2 = (void*)0xdeadbeef;
    hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment2, 0, filesize, &context2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(context2 == NULL, "got %p\n", context2);
    ok(fragment == fragment2, "got %p, %p\n", fragment, fragment2);

    IDWriteFontFileStream_ReleaseFileFragment(stream, context);
    IDWriteFontFileStream_ReleaseFileFragment(stream, context2);

    /* fragment is released, try again */
    fragment = (void*)0xdeadbeef;
    context = (void*)0xdeadbeef;
    hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment, 0, filesize, &context);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(context == NULL, "got %p\n", context);
    ok(fragment == fragment2, "got %p, %p\n", fragment, fragment2);
    IDWriteFontFileStream_ReleaseFileFragment(stream, context);

    IDWriteFontFile_Release(file);
    IDWriteFontFileStream_Release(stream);
    IDWriteLocalFontFileLoader_Release(localloader);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_GetDesignGlyphMetrics(void)
{
    DWRITE_GLYPH_METRICS metrics[2];
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    UINT16 indices[2];
    UINT32 codepoint;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    path = create_testfontfile(test_fontfile);

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file,
        0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
    IDWriteFontFile_Release(file);

    codepoint = 'A';
    indices[0] = 0;
    hr = IDWriteFontFace_GetGlyphIndices(fontface, &codepoint, 1, &indices[0]);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(indices[0] > 0, "got %u\n", indices[0]);

    hr = IDWriteFontFace_GetDesignGlyphMetrics(fontface, NULL, 0, metrics, FALSE);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n",hr);

    hr = IDWriteFontFace_GetDesignGlyphMetrics(fontface, NULL, 1, metrics, FALSE);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n",hr);

    hr = IDWriteFontFace_GetDesignGlyphMetrics(fontface, indices, 0, metrics, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    /* missing glyphs are ignored */
    indices[1] = 1;
    memset(metrics, 0xcc, sizeof(metrics));
    hr = IDWriteFontFace_GetDesignGlyphMetrics(fontface, indices, 2, metrics, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
    ok(metrics[0].advanceWidth == 1000, "got %d\n", metrics[0].advanceWidth);
    ok(metrics[1].advanceWidth == 0, "got %d\n", metrics[1].advanceWidth);

    IDWriteFontFace_Release(fontface);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static BOOL get_expected_is_monospaced(IDWriteFontFace1 *fontface, const DWRITE_PANOSE *panose)
{
    BOOL exists, is_monospaced = FALSE;
    const TT_POST *tt_post;
    void *post_context;
    UINT32 size;
    HRESULT hr;

    hr = IDWriteFontFace1_TryGetFontTable(fontface, MS_POST_TAG, (const void **)&tt_post, &size,
            &post_context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    if (tt_post)
    {
        is_monospaced = !!tt_post->fixed_pitch;
        IDWriteFontFace1_ReleaseFontTable(fontface, post_context);
    }

    if (!is_monospaced)
        is_monospaced |= panose->text.proportion == DWRITE_PANOSE_PROPORTION_MONOSPACED;

    return is_monospaced;
}

static void test_IsMonospacedFont(void)
{
    IDWriteFontCollection *collection;
    IDWriteFactory1 *factory;
    UINT32 count, i;
    HRESULT hr;
    ULONG ref;

    factory = create_factory_iid(&IID_IDWriteFactory1);

    if (!factory)
    {
        win_skip("IsMonospacedFont() is not supported.\n");
        return;
    }

    hr = IDWriteFactory1_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Failed to get font collection, hr %#lx.\n", hr);

    count = IDWriteFontCollection_GetFontFamilyCount(collection);
    for (i = 0; i < count; ++i)
    {
        IDWriteLocalizedStrings *names;
        IDWriteFontFamily *family;
        UINT32 font_count, j;
        WCHAR nameW[256];

        hr = IDWriteFontCollection_GetFontFamily(collection, i, &family);
        ok(hr == S_OK, "Failed to get family, hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Failed to get names, hr %#lx.\n", hr);
        get_enus_string(names, nameW, ARRAY_SIZE(nameW));
        IDWriteLocalizedStrings_Release(names);

        font_count = IDWriteFontFamily_GetFontCount(family);

        for (j = 0; j < font_count; ++j)
        {
            BOOL is_monospaced_font, is_monospaced_face, is_monospaced_expected;
            IDWriteFontFace1 *fontface1;
            IDWriteFontFace *fontface;
            DWRITE_PANOSE panose;
            IDWriteFont1 *font1;
            IDWriteFont *font;

            hr = IDWriteFontFamily_GetFont(family, j, &font);
            ok(hr == S_OK, "Failed to get font, hr %#lx.\n", hr);

            hr = IDWriteFont_QueryInterface(font, &IID_IDWriteFont1, (void **)&font1);
            ok(hr == S_OK, "Failed to get interface, hr %#lx.\n", hr);
            IDWriteFont_Release(font);

            hr = IDWriteFont1_CreateFontFace(font1, &fontface);
            ok(hr == S_OK, "Failed to create fontface, hr %#lx.\n", hr);

            hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void **)&fontface1);
            ok(hr == S_OK, "Failed to get interface, hr %#lx.\n", hr);
            IDWriteFontFace_Release(fontface);

            is_monospaced_font = IDWriteFont1_IsMonospacedFont(font1);
            is_monospaced_face = IDWriteFontFace1_IsMonospacedFont(fontface1);
            ok(is_monospaced_font == is_monospaced_face, "Unexpected monospaced flag.\n");

            IDWriteFont1_GetPanose(font1, &panose);

            is_monospaced_expected = get_expected_is_monospaced(fontface1, &panose);
            ok(is_monospaced_expected == is_monospaced_face, "Unexpected is_monospaced flag %d for %s, font %d.\n",
                    is_monospaced_face, wine_dbgstr_w(nameW), j);

            IDWriteFontFace1_Release(fontface1);
            IDWriteFont1_Release(font1);
        }

        IDWriteFontFamily_Release(family);
    }

    IDWriteFontCollection_Release(collection);
    ref = IDWriteFactory1_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetDesignGlyphAdvances(void)
{
    IDWriteFontFace1 *fontface1;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    path = create_testfontfile(test_fontfile);

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file,
        0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(file);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
    if (hr == S_OK) {
        UINT32 codepoint;
        UINT16 index;
        INT32 advance;

        codepoint = 'A';
        index = 0;
        hr = IDWriteFontFace1_GetGlyphIndices(fontface1, &codepoint, 1, &index);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(index > 0, "got %u\n", index);

        advance = 0;
        hr = IDWriteFontFace1_GetDesignGlyphAdvances(fontface1, 1, &index, &advance, FALSE);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(advance == 1000, "got %i\n", advance);

        advance = 0;
        hr = IDWriteFontFace1_GetDesignGlyphAdvances(fontface1, 1, &index, &advance, TRUE);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        todo_wine
        ok(advance == 2048, "got %i\n", advance);

        IDWriteFontFace1_Release(fontface1);
    }
    else
        win_skip("GetDesignGlyphAdvances() is not supported.\n");

    IDWriteFontFace_Release(fontface);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_GetGlyphRunOutline(void)
{
    DWRITE_GLYPH_OFFSET offsets[2];
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    IDWriteFontFace *face;
    UINT32 codepoint;
    FLOAT advances[2];
    UINT16 glyphs[2];
    WCHAR *path;
    HRESULT hr;
    unsigned int i;
    ULONG ref;
    static const float bezier_sizes[] = { 2048.0f, 13.5f };

    path = create_testfontfile(test_fontfile);
    factory = create_factory();

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &face);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    codepoint = 'A';
    glyphs[0] = 0;
    hr = IDWriteFontFace_GetGlyphIndices(face, &codepoint, 1, glyphs);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(glyphs[0] > 0, "got %u\n", glyphs[0]);
    glyphs[1] = glyphs[0];

    hr = IDWriteFontFace_GetGlyphRunOutline(face, 2048.0, glyphs, advances, offsets, 1, FALSE, FALSE, NULL);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFace_GetGlyphRunOutline(face, 2048.0, NULL, NULL, offsets, 1, FALSE, FALSE, &test_geomsink);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    advances[0] = 1.0;
    advances[1] = 0.0;

    offsets[0].advanceOffset = 1.0;
    offsets[0].ascenderOffset = 1.0;
    offsets[1].advanceOffset = 0.0;
    offsets[1].ascenderOffset = 0.0;

    /* default advances, no offsets */
    memset(g_startpoints, 0, sizeof(g_startpoints));
    g_startpoint_count = g_outline_line_count = 0;
    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace_GetGlyphRunOutline(face, 1024.0, glyphs, NULL, NULL, 2, FALSE, FALSE, &test_geomsink);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(g_outline_line_count == 12, "Closed glyph outline has %u line endpoints, expected 12.\n",
            g_outline_line_count);
    ok(g_startpoint_count == 2, "got %d\n", g_startpoint_count);
    if (g_startpoint_count == 2) {
        /* glyph advance of 500 is applied */
        ok(g_startpoints[0].x == 229.5 && g_startpoints[0].y == -629.0, "0: got (%.2f,%.2f)\n", g_startpoints[0].x, g_startpoints[0].y);
        ok(g_startpoints[1].x == 729.5 && g_startpoints[1].y == -629.0, "1: got (%.2f,%.2f)\n", g_startpoints[1].x, g_startpoints[1].y);
    }
    CHECK_CALLED(setfillmode);

    /* default advances, no offsets, RTL */
    memset(g_startpoints, 0, sizeof(g_startpoints));
    g_startpoint_count = 0;
    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace_GetGlyphRunOutline(face, 1024.0, glyphs, NULL, NULL, 2, FALSE, TRUE, &test_geomsink);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(g_startpoint_count == 2, "got %d\n", g_startpoint_count);
    if (g_startpoint_count == 2) {
        /* advance is -500 now */
        ok(g_startpoints[0].x == -270.5 && g_startpoints[0].y == -629.0, "0: got (%.2f,%.2f)\n", g_startpoints[0].x, g_startpoints[0].y);
        ok(g_startpoints[1].x == -770.5 && g_startpoints[1].y == -629.0, "1: got (%.2f,%.2f)\n", g_startpoints[1].x, g_startpoints[1].y);
    }
    CHECK_CALLED(setfillmode);

    /* default advances, additional offsets */
    memset(g_startpoints, 0, sizeof(g_startpoints));
    g_startpoint_count = 0;
    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace_GetGlyphRunOutline(face, 1024.0, glyphs, NULL, offsets, 2, FALSE, FALSE, &test_geomsink);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(g_startpoint_count == 2, "got %d\n", g_startpoint_count);
    if (g_startpoint_count == 2) {
        /* offsets applied to first contour */
        ok(g_startpoints[0].x == 230.5 && g_startpoints[0].y == -630.0, "0: got (%.2f,%.2f)\n", g_startpoints[0].x, g_startpoints[0].y);
        ok(g_startpoints[1].x == 729.5 && g_startpoints[1].y == -629.0, "1: got (%.2f,%.2f)\n", g_startpoints[1].x, g_startpoints[1].y);
    }
    CHECK_CALLED(setfillmode);

    /* default advances, additional offsets, RTL */
    memset(g_startpoints, 0, sizeof(g_startpoints));
    g_startpoint_count = 0;
    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace_GetGlyphRunOutline(face, 1024.0, glyphs, NULL, offsets, 2, FALSE, TRUE, &test_geomsink);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(g_startpoint_count == 2, "got %d\n", g_startpoint_count);
    if (g_startpoint_count == 2) {
        ok(g_startpoints[0].x == -271.5 && g_startpoints[0].y == -630.0, "0: got (%.2f,%.2f)\n", g_startpoints[0].x, g_startpoints[0].y);
        ok(g_startpoints[1].x == -770.5 && g_startpoints[1].y == -629.0, "1: got (%.2f,%.2f)\n", g_startpoints[1].x, g_startpoints[1].y);
    }
    CHECK_CALLED(setfillmode);

    /* custom advances and offsets, offset turns total advance value to zero */
    memset(g_startpoints, 0, sizeof(g_startpoints));
    g_startpoint_count = 0;
    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace_GetGlyphRunOutline(face, 1024.0, glyphs, advances, offsets, 2, FALSE, FALSE, &test_geomsink);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(g_startpoint_count == 2, "got %d\n", g_startpoint_count);
    if (g_startpoint_count == 2) {
        ok(g_startpoints[0].x == 230.5 && g_startpoints[0].y == -630.0, "0: got (%.2f,%.2f)\n", g_startpoints[0].x, g_startpoints[0].y);
        ok(g_startpoints[1].x == 230.5 && g_startpoints[1].y == -629.0, "1: got (%.2f,%.2f)\n", g_startpoints[1].x, g_startpoints[1].y);
    }
    CHECK_CALLED(setfillmode);

    for (i = 0; i < 2; ++i)
    {
        FLOAT expected_x = i ? 23487.0f / 64.0f : 380.0f;
        IDWriteFontFace *outline_face = face;

        if (i)
        {
            hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0,
                    DWRITE_FONT_SIMULATIONS_OBLIQUE, &outline_face);
            ok(hr == S_OK, "Creating the oblique font face returned %#lx.\n", hr);
            if (FAILED(hr))
                break;
        }

        g_startpoint_count = 0;
        SET_EXPECT(setfillmode);
        hr = IDWriteFontFace_GetGlyphRunOutline(outline_face, 2048.0f, glyphs, NULL, NULL, 1, TRUE, FALSE, &test_geomsink);
        ok(hr == S_OK, "Reading the sideways glyph outline (oblique %u) returned %#lx.\n", i, hr);
        ok(g_startpoint_count == 1, "Sideways glyph outline (oblique %u) has %u contours.\n", i, g_startpoint_count);
        if (g_startpoint_count == 1)
            ok(g_startpoints[0].x == expected_x && g_startpoints[0].y == 41.0f,
                    "Sideways glyph outline (oblique %u) starts at (%.3f, %.3f), expected (%.3f, 41).\n",
                    i, g_startpoints[0].x, g_startpoints[0].y, expected_x);
        CHECK_CALLED(setfillmode);

        expected_x = i ? 886.53125f : 459.0f;
        g_startpoint_count = 0;
        SET_EXPECT(setfillmode);
        hr = IDWriteFontFace_GetGlyphRunOutline(outline_face, 2048.0f, glyphs, NULL, NULL, 1, FALSE, FALSE,
                &test_geomsink);
        ok(hr == S_OK, "Reading the upright glyph outline (oblique %u) returned %#lx.\n", i, hr);
        ok(g_startpoint_count == 1, "Upright glyph outline (oblique %u) has %u contours.\n", i, g_startpoint_count);
        if (g_startpoint_count == 1)
            ok(fabsf(g_startpoints[0].x - expected_x) <= 1.0f / 64.0f && g_startpoints[0].y == -1258.0f,
                    "Upright glyph outline (oblique %u) starts at (%.3f, %.3f), expected (%.3f, -1258).\n",
                    i, g_startpoints[0].x, g_startpoints[0].y, expected_x);
        CHECK_CALLED(setfillmode);

        g_startpoint_count = 0;
        SET_EXPECT(setfillmode);
        hr = IDWriteFontFace_GetGlyphRunOutline(outline_face, 13.5f, glyphs, NULL, NULL, 1, FALSE, FALSE,
                &test_geomsink);
        ok(hr == S_OK, "Reading the fractional outline (oblique %u) returned %#lx.\n", i, hr);
        ok(g_startpoint_count == 1, "Fractional TrueType outline (oblique %u) has %u contours.\n",
                i, g_startpoint_count);
        if (g_startpoint_count == 1)
            ok(fabsf(g_startpoints[0].x - expected_x * (13.5f / 2048.0f)) < 0.001f &&
                    fabsf(g_startpoints[0].y + 1258.0f * (13.5f / 2048.0f)) < 0.001f,
                    "Fractional TrueType outline (oblique %u) starts at (%.5f, %.5f).\n",
                    i, g_startpoints[0].x, g_startpoints[0].y);
        CHECK_CALLED(setfillmode);
        if (i)
            IDWriteFontFace_Release(outline_face);
    }
    IDWriteFontFile_Release(file);

    /* 0 glyph count */
    hr = IDWriteFontFace_GetGlyphRunOutline(face, 1024.0, glyphs, NULL, NULL, 0, FALSE, FALSE, &test_geomsink2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* Glyph with open figure, single contour point. */
    codepoint = 'B';
    glyphs[0] = 0;
    hr = IDWriteFontFace_GetGlyphIndices(face, &codepoint, 1, glyphs);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(glyphs[0] > 0, "got %u\n", glyphs[0]);

    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace_GetGlyphRunOutline(face, 1024.0, glyphs, NULL, NULL, 1, FALSE, FALSE, &test_geomsink2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    CHECK_CALLED(setfillmode);

    codepoint = 0x00a8;
    hr = IDWriteFontFace_GetGlyphIndices(face, &codepoint, 1, glyphs);
    ok(hr == S_OK && glyphs[0], "Reading the quadratic outline glyph returned %#lx, glyph %u.\n", hr, glyphs[0]);

    for (i = 0; i < ARRAY_SIZE(bezier_sizes); ++i)
    {
        float scale = bezier_sizes[i] / 2048.0f;
        float tolerance = 0.001f * scale;
        const D2D1_BEZIER_SEGMENT *curve = &g_first_outline_bezier;

        g_outline_bezier_count = 0;
        SET_EXPECT(setfillmode);
        hr = IDWriteFontFace_GetGlyphRunOutline(face, bezier_sizes[i], glyphs, NULL, NULL, 1, FALSE, FALSE,
                &test_geomsink);
        ok(hr == S_OK, "Reading the quadratic outline returned %#lx.\n", hr);
        CHECK_CALLED(setfillmode);
        ok(g_outline_bezier_count > 0, "The quadratic outline has no cubic segments.\n");
        if (!g_outline_bezier_count) continue;
        ok(fabsf(curve->point1.x - 714.0f * scale) < tolerance &&
                fabsf(curve->point1.y + (2380.0f / 3.0f) * scale) < tolerance,
                "Quadratic outline control point 1 at size %.2f is (%.6f, %.6f).\n",
                bezier_sizes[i], curve->point1.x, curve->point1.y);
        ok(fabsf(curve->point2.x - (2236.0f / 3.0f) * scale) < tolerance &&
                fabsf(curve->point2.y + 731.0f * scale) < tolerance,
                "Quadratic outline control point 2 at size %.2f is (%.6f, %.6f).\n",
                bezier_sizes[i], curve->point2.x, curve->point2.y);
    }

    IDWriteFactory_Release(factory);
    IDWriteFontFace_Release(face);
    DELETE_FONTFILE(path);

    /* space glyph */
    factory = create_factory();
    face = create_fontface(factory);

    codepoint = ' ';
    glyphs[0] = 0;
    hr = IDWriteFontFace_GetGlyphIndices(face, &codepoint, 1, glyphs);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(glyphs[0] > 0, "got %u\n", glyphs[0]);

    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace_GetGlyphRunOutline(face, 1024.0, glyphs, NULL, NULL, 1, FALSE, FALSE, &test_geomsink2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    CHECK_CALLED(setfillmode);

    IDWriteFontFace_Release(face);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetEudcFontCollection(void)
{
    IDWriteFontCollection *coll, *coll2;
    IDWriteFontCollection1 *collection1;
    IDWriteFactory1 *factory;
    IDWriteFontSet *fontset;
    HRESULT hr;
    ULONG ref;

    factory = create_factory_iid(&IID_IDWriteFactory1);
    if (!factory) {
        win_skip("GetEudcFontCollection() is not supported.\n");
        return;
    }

    EXPECT_REF(factory, 1);
    hr = IDWriteFactory1_GetEudcFontCollection(factory, &coll, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(factory, 2);
    hr = IDWriteFactory1_GetEudcFontCollection(factory, &coll2, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(factory, 2);
    ok(coll == coll2, "got %p, %p\n", coll, coll2);
    IDWriteFontCollection_Release(coll2);

    if (SUCCEEDED(IDWriteFontCollection_QueryInterface(coll, &IID_IDWriteFontCollection1, (void **)&collection1)))
    {
        hr = IDWriteFontCollection1_GetFontSet(collection1, &fontset);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        IDWriteFontSet_Release(fontset);
        IDWriteFontCollection1_Release(collection1);
    }

    IDWriteFontCollection_Release(coll);

    ref = IDWriteFactory1_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_GetCaretMetrics(void)
{
    DWRITE_FONT_METRICS1 metrics;
    IDWriteFontFace1 *fontface1;
    DWRITE_CARET_METRICS caret;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    IDWriteFont *font;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    path = create_testfontfile(test_fontfile);
    factory = create_factory();

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(file);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
    IDWriteFontFace_Release(fontface);
    if (hr != S_OK) {
        win_skip("GetCaretMetrics() is not supported.\n");
        ref = IDWriteFactory_Release(factory);
        ok(ref == 0, "factory not released, %lu\n", ref);
        DELETE_FONTFILE(path);
        return;
    }

    memset(&caret, 0xcc, sizeof(caret));
    IDWriteFontFace1_GetCaretMetrics(fontface1, &caret);
    ok(caret.slopeRise == 1, "got %d\n", caret.slopeRise);
    ok(caret.slopeRun == 0, "got %d\n", caret.slopeRun);
    ok(caret.offset == 0, "got %d\n", caret.offset);
    IDWriteFontFace1_Release(fontface1);
    IDWriteFactory_Release(factory);

    /* now with Tahoma Normal */
    factory = create_factory();
    font = get_tahoma_instance(factory, DWRITE_FONT_STYLE_NORMAL);
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);
    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFace_Release(fontface);

    memset(&caret, 0xcc, sizeof(caret));
    IDWriteFontFace1_GetCaretMetrics(fontface1, &caret);
    ok(caret.slopeRise == 1, "got %d\n", caret.slopeRise);
    ok(caret.slopeRun == 0, "got %d\n", caret.slopeRun);
    ok(caret.offset == 0, "got %d\n", caret.offset);
    IDWriteFontFace1_Release(fontface1);

    /* simulated italic */
    font = get_tahoma_instance(factory, DWRITE_FONT_STYLE_ITALIC);
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);
    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFace_Release(fontface);

    IDWriteFontFace1_GetMetrics(fontface1, &metrics);

    memset(&caret, 0xcc, sizeof(caret));
    IDWriteFontFace1_GetCaretMetrics(fontface1, &caret);
    ok(caret.slopeRise == metrics.designUnitsPerEm, "got %d\n", caret.slopeRise);
    ok(caret.slopeRun > 0, "got %d\n", caret.slopeRun);
    ok(caret.offset == 0, "got %d\n", caret.offset);
    IDWriteFontFace1_Release(fontface1);

    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_GetGlyphCount(void)
{
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    UINT16 count;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    path = create_testfontfile(test_fontfile);
    factory = create_factory();

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(file);

    count = IDWriteFontFace_GetGlyphCount(fontface);
    ok(count == 8, "got %u\n", count);

    IDWriteFontFace_Release(fontface);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_GetKerningPairAdjustments(void)
{
    IDWriteFontFace1 *fontface1;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    path = create_testfontfile(test_fontfile);
    factory = create_factory();

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(file);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
    if (hr == S_OK) {
        INT32 adjustments[1];

        hr = IDWriteFontFace1_GetKerningPairAdjustments(fontface1, 0, NULL, NULL);
        ok(hr == E_INVALIDARG || broken(hr == S_OK) /* win8 */, "Unexpected hr %#lx.\n", hr);

        if (0) /* crashes on native */
            hr = IDWriteFontFace1_GetKerningPairAdjustments(fontface1, 1, NULL, NULL);

        adjustments[0] = 1;
        hr = IDWriteFontFace1_GetKerningPairAdjustments(fontface1, 1, NULL, adjustments);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
        ok(adjustments[0] == 0, "got %d\n", adjustments[0]);

        IDWriteFontFace1_Release(fontface1);
    }
    else
        win_skip("GetKerningPairAdjustments() is not supported.\n");

    IDWriteFontFace_Release(fontface);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_rendering_gamma_limits(IDWriteFactory3 *factory)
{
    static const struct
    {
        float gamma;
        HRESULT expected;
    } cases[] =
    {
        {0.0f, E_INVALIDARG}, {0.25f, S_OK}, {255.75f, S_OK}, {256.0f, S_OK},
        {256.25f, E_INVALIDARG}, {512.0f, E_INVALIDARG},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        IDWriteRenderingParams *params[4] = {0};
        IDWriteRenderingParams1 *params1 = NULL;
        IDWriteRenderingParams2 *params2 = NULL;
        IDWriteRenderingParams3 *params3 = NULL;
        HRESULT results[4];
        unsigned int version;
        float gamma = cases[i].gamma;

        results[0] = IDWriteFactory_CreateCustomRenderingParams((IDWriteFactory *)factory, gamma, 1.0f, 0.5f,
                DWRITE_PIXEL_GEOMETRY_RGB, DWRITE_RENDERING_MODE_NATURAL, &params[0]);
        results[1] = IDWriteFactory1_CreateCustomRenderingParams((IDWriteFactory1 *)factory, gamma, 1.0f, 1.0f, 0.5f,
                DWRITE_PIXEL_GEOMETRY_RGB, DWRITE_RENDERING_MODE_NATURAL, &params1);
        results[2] = IDWriteFactory2_CreateCustomRenderingParams((IDWriteFactory2 *)factory, gamma, 1.0f, 1.0f, 0.5f,
                DWRITE_PIXEL_GEOMETRY_RGB, DWRITE_RENDERING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT, &params2);
        results[3] = IDWriteFactory3_CreateCustomRenderingParams(factory, gamma, 1.0f, 1.0f, 0.5f,
                DWRITE_PIXEL_GEOMETRY_RGB, DWRITE_RENDERING_MODE1_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT, &params3);
        params[1] = (IDWriteRenderingParams *)params1;
        params[2] = (IDWriteRenderingParams *)params2;
        params[3] = (IDWriteRenderingParams *)params3;

        for (version = 0; version < ARRAY_SIZE(results); ++version)
        {
            ok(results[version] == cases[i].expected, "Factory %u gamma %.2f returned %#lx, expected %#lx.\n",
                    version, gamma, results[version], cases[i].expected);
            if (params[version])
            {
                if (results[version] == S_OK && cases[i].expected == S_OK)
                    ok(IDWriteRenderingParams_GetGamma(params[version]) == gamma,
                            "Factory %u gamma %.2f was not preserved.\n", version, gamma);
                IDWriteRenderingParams_Release(params[version]);
            }
        }
    }
}

static void test_CreateRenderingParams(void)
{
    IDWriteRenderingParams2 *params2;
    IDWriteRenderingParams1 *params1;
    IDWriteRenderingParams *params;
    DWRITE_RENDERING_MODE mode;
    IDWriteFactory3 *factory3;
    IDWriteFactory *factory;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_CreateCustomRenderingParams(factory, 1.0, 0.0, 0.0, DWRITE_PIXEL_GEOMETRY_FLAT,
        DWRITE_RENDERING_MODE_DEFAULT, &params);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteRenderingParams_QueryInterface(params, &IID_IDWriteRenderingParams1, (void**)&params1);
    if (hr == S_OK) {
        FLOAT enhcontrast;

        /* test what enhanced contrast setting set by default to */
        enhcontrast = IDWriteRenderingParams1_GetGrayscaleEnhancedContrast(params1);
        ok(enhcontrast == 1.0, "got %.2f\n", enhcontrast);
        IDWriteRenderingParams1_Release(params1);

        hr = IDWriteRenderingParams_QueryInterface(params, &IID_IDWriteRenderingParams2, (void**)&params2);
        if (hr == S_OK) {
            DWRITE_GRID_FIT_MODE gridfit;

            /* default gridfit mode */
            gridfit = IDWriteRenderingParams2_GetGridFitMode(params2);
            ok(gridfit == DWRITE_GRID_FIT_MODE_DEFAULT, "got %d\n", gridfit);

            IDWriteRenderingParams2_Release(params2);
        }
        else
            win_skip("IDWriteRenderingParams2 not supported.\n");
    }
    else
        win_skip("IDWriteRenderingParams1 not supported.\n");

    IDWriteRenderingParams_Release(params);

    hr = IDWriteFactory_CreateRenderingParams(factory, &params);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    mode = IDWriteRenderingParams_GetRenderingMode(params);
    ok(mode == DWRITE_RENDERING_MODE_DEFAULT, "got %d\n", mode);
    IDWriteRenderingParams_Release(params);

    hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory3, (void**)&factory3);
    if (hr == S_OK) {
        IDWriteRenderingParams3 *params3;

        test_rendering_gamma_limits(factory3);

        hr = IDWriteFactory3_CreateCustomRenderingParams(factory3, 1.0f, 0.0f, 0.0f, 1.0f, DWRITE_PIXEL_GEOMETRY_FLAT,
            DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED, DWRITE_GRID_FIT_MODE_DEFAULT, &params3);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteRenderingParams3_QueryInterface(params3, &IID_IDWriteRenderingParams, (void**)&params);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        mode = IDWriteRenderingParams_GetRenderingMode(params);
        ok(mode == DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, "got %d\n", mode);

        IDWriteRenderingParams_Release(params);
        IDWriteRenderingParams3_Release(params3);
        IDWriteFactory3_Release(factory3);
    }
    else
        win_skip("IDWriteRenderingParams3 not supported.\n");

    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_downsampled_cleartype_analysis(IDWriteFactory3 *factory, const DWRITE_GLYPH_RUN *run)
{
    static const DWRITE_RENDERING_MODE1 modes[] =
    {
        DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
        DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED,
    };
    static const DWRITE_TEXTURE_TYPE type = DWRITE_TEXTURE_CLEARTYPE_3x1;
    IDWriteGlyphRunAnalysis *analysis;
    DWRITE_GLYPH_RUN sample = *run;
    RECT bounds[ARRAY_SIZE(modes)];
    BYTE *textures[ARRAY_SIZE(modes)] = {NULL};
    UINT32 sizes[ARRAY_SIZE(modes)];
    unsigned int i;
    HRESULT hr;

    sample.glyphCount = 1;
    for (i = 0; i < ARRAY_SIZE(modes); ++i)
    {
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory, &sample, NULL, modes[i], DWRITE_MEASURING_MODE_NATURAL,
                DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE, 0.25f, 0.5f, &analysis);
        ok(hr == S_OK, "ClearType analysis for mode %u returned %#lx.\n", modes[i], hr);
        if (FAILED(hr)) break;
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, type, &bounds[i]);
        ok(hr == S_OK && !IsRectEmpty(&bounds[i]), "ClearType bounds for mode %u returned %#lx.\n", modes[i], hr);
        if (SUCCEEDED(hr) && !IsRectEmpty(&bounds[i]))
        {
            sizes[i] = (bounds[i].right - bounds[i].left) * (bounds[i].bottom - bounds[i].top) * 3;
            textures[i] = malloc(sizes[i]);
            ok(!!textures[i], "Could not allocate the ClearType texture.\n");
            if (textures[i])
            {
                hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, type, &bounds[i], textures[i], sizes[i]);
                ok(hr == S_OK, "ClearType texture for mode %u returned %#lx.\n", modes[i], hr);
            }
        }
        IDWriteGlyphRunAnalysis_Release(analysis);
        if (FAILED(hr) || !textures[i]) break;
    }
    if (i == ARRAY_SIZE(modes))
    {
        ok(EqualRect(&bounds[0], &bounds[1]), "Downsampled ClearType bounds differed.\n");
        ok(sizes[0] == sizes[1] && !memcmp(textures[0], textures[1], sizes[0]),
                "Downsampled ClearType texture differed.\n");
    }
    for (i = 0; i < ARRAY_SIZE(modes); ++i)
        free(textures[i]);
}

static void test_sideways_alpha_sample(IDWriteFactory3 *factory, IDWriteFontFace *upright,
        IDWriteFontFace *sideways, float slope)
{
    const DWRITE_TEXTURE_TYPE type = DWRITE_TEXTURE_ALIASED_1x1;
    IDWriteGlyphRunAnalysis *analysis;
    const UINT32 character = 'A';
    UINT16 glyph = 0;
    DWRITE_GLYPH_RUN sample = { .fontFace = sideways, .fontEmSize = 24.0f, .glyphCount = 1, .glyphIndices = &glyph };
    DWRITE_FONT_METRICS font_metrics;
    DWRITE_GLYPH_METRICS glyph_metrics;
    DWRITE_MATRIX rotation = {slope, -1, 1, 0, 0, 0};
    const DWRITE_MATRIX *transforms[] = {NULL, &rotation};
    BYTE textures[ARRAY_SIZE(transforms)][4096];
    RECT bounds[ARRAY_SIZE(transforms)];
    unsigned int sizes[ARRAY_SIZE(transforms)];
    unsigned int i;
    float scale;
    HRESULT hr;

    hr = IDWriteFontFace_GetGlyphIndices(sideways, &character, 1, &glyph);
    ok(hr == S_OK && glyph, "Sideways analysis glyph %u returned %#lx.\n", glyph, hr);
    if (FAILED(hr) || !glyph) return;
    IDWriteFontFace_GetMetrics(sample.fontFace, &font_metrics);
    hr = IDWriteFontFace_GetDesignGlyphMetrics(sample.fontFace, sample.glyphIndices, 1, &glyph_metrics, TRUE);
    ok(hr == S_OK, "Sideways analysis metrics returned %#lx.\n", hr);
    if (FAILED(hr) || !font_metrics.designUnitsPerEm) return;
    scale = sample.fontEmSize / font_metrics.designUnitsPerEm;
    rotation.dx = glyph_metrics.verticalOriginY * scale;
    rotation.dy = glyph_metrics.advanceWidth * scale / 2.0f;

    for (i = 0; i < ARRAY_SIZE(transforms); ++i)
    {
        sample.isSideways = !i;
        sample.fontFace = i ? upright : sideways;
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory, &sample, transforms[i],
                DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL,
                DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, 0.0f, 0.0f, &analysis);
        ok(hr == S_OK, "Sideways analysis %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) return;
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, type, &bounds[i]);
        ok(hr == S_OK && !IsRectEmpty(&bounds[i]), "Sideways texture bounds %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr) && !IsRectEmpty(&bounds[i]))
        {
            sizes[i] = (bounds[i].right - bounds[i].left) * (bounds[i].bottom - bounds[i].top);
            ok(sizes[i] <= sizeof(textures[i]), "Sideways texture %u was too large (size %u).\n", i, sizes[i]);
            if (sizes[i] <= sizeof(textures[i]))
                hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, type, &bounds[i], textures[i], sizes[i]);
            else
                hr = E_FAIL;
            ok(hr == S_OK, "Sideways texture %u returned %#lx.\n", i, hr);
        }
        else hr = E_FAIL;
        IDWriteGlyphRunAnalysis_Release(analysis);
        if (FAILED(hr)) return;
    }

    ok(EqualRect(&bounds[0], &bounds[1]), "Sideways texture bounds differed from the rotated glyph.\n");
    ok(sizes[0] == sizes[1] && !memcmp(textures[0], textures[1], sizes[0]),
            "Sideways texture differed from the rotated glyph.\n");
}

static void test_cff_downsampled_origin(IDWriteFactory3 *factory)
{
    static const struct
    {
        FLOAT em_size, x, y, shift;
        unsigned int glyph_count;
        RECT bounds;
        BYTE first, last;
    }
    cases[] =
    {
        {44.0f, -0.75f, 0.0f, 0.0f, 1, {1, -18, 20, 0}, 64, 64},
        {44.0f, -0.25f, 0.0f, 0.0f, 1, {2, -18, 20, 0}, 191, 191},
        {44.0f, 0.0f, 0.0f, 0.0f, 1, {2, -18, 20, 0}, 191, 191},
        {44.0f, 0.25f, 0.0f, 0.0f, 1, {2, -18, 21, 0}, 64, 64},
        {44.0f, 0.75f, 0.0f, 0.0f, 1, {3, -18, 21, 0}, 191, 191},
        {48.0f, 0.53125f, 0.03125f, 0.0f, 2, {2, -20, 23, 0}, 0, 0},
        {48.0f, 0.03125f, 0.03125f, 0.5f, 2, {2, -20, 23, 0}, 128, 0},
        {48.0f, 0.53125f, 0.03125f, 0.5f, 2, {2, -20, 23, 0}, 0, 128},
        {48.0f, 0.53125f, 0.03125f, 5.25f, 2, {2, -20, 28, 0}, 0, 128},
        {48.0f, 0.0f, -0.5f, 0.0f, 1, {2, -21, 22, 0}, 64, 128},
        {48.0f, 0.0f, 0.5f, 0.0f, 1, {2, -20, 22, 1}, 64, 128},
        {48.0f, 0.03125f, -0.46875f, 0.0f, 2, {2, -21, 22, 0}, 128, 64},
    };
    const UINT32 characters[] = {'A', 'B'};
    const FLOAT advances[] = {0.0f, 0.0f};
    DWRITE_GLYPH_OFFSET offsets[2] = {0};
    IDWriteGlyphRunAnalysis *analysis;
    IDWriteFontFile *file;
    IDWriteFontFace *face;
    DWRITE_GLYPH_RUN run = {0};
    BYTE pixels[26 * 21];
    HRSRC resource;
    RECT bounds = {0};
    UINT16 glyphs[2] = {0};
    unsigned int i, width;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(6), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "CFF fixture is missing.\n");
    if (!resource) return;
    hr = IDWriteFactory3_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the CFF loader returned %#lx.\n", hr);
    if (FAILED(hr)) return;
    hr = IDWriteFactory3_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the CFF fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;
    hr = IDWriteFactory3_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_CFF, 1, &file, 0,
            DWRITE_FONT_SIMULATIONS_NONE, &face);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating the CFF fixture face returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    hr = IDWriteFontFace_GetGlyphIndices(face, characters, ARRAY_SIZE(characters), glyphs);
    ok(hr == S_OK && glyphs[0] && glyphs[1], "Getting the CFF glyphs returned %#lx, glyphs %u/%u.\n",
            hr, glyphs[0], glyphs[1]);
    if (FAILED(hr) || !glyphs[0] || !glyphs[1]) goto release_face;

    run.fontFace = face;
    run.glyphIndices = glyphs;
    run.glyphAdvances = advances;
    run.glyphOffsets = offsets;
    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        run.fontEmSize = cases[i].em_size;
        run.glyphCount = cases[i].glyph_count;
        offsets[1].advanceOffset = cases[i].shift;
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory, &run, NULL,
                DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED, DWRITE_MEASURING_MODE_NATURAL,
                DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, cases[i].x, cases[i].y, &analysis);
        ok(hr == S_OK, "Creating the CFF analysis %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &bounds);
        ok(hr == S_OK && EqualRect(&bounds, &cases[i].bounds),
                "CFF texture %u returned %#lx, bounds %s, expected %s.\n", i, hr,
                wine_dbgstr_rect(&bounds), wine_dbgstr_rect(&cases[i].bounds));
        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1,
                &cases[i].bounds, pixels, sizeof(pixels));
        ok(hr == S_OK, "Reading the CFF texture %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            width = cases[i].bounds.right - cases[i].bounds.left;
            ok(pixels[width] == cases[i].first && pixels[2 * width - 1] == cases[i].last,
                    "CFF texture %u had edge alpha %u/%u, expected %u/%u.\n",
                    i, pixels[width], pixels[2 * width - 1], cases[i].first, cases[i].last);
        }
        IDWriteGlyphRunAnalysis_Release(analysis);
    }

release_face:
    IDWriteFontFace_Release(face);
unregister_loader:
    IDWriteFactory3_UnregisterFontFileLoader(factory, &rloader);
}

struct cff_grayscale_case
{
    UINT32 character;
    FLOAT emsize, origin_x, origin_y;
    BOOL downsampled;
    RECT bounds;
    unsigned int x, y;
    BYTE alpha;
};

static void test_cff_cleartype_extents(IDWriteFactory3 *factory, IDWriteFontFace *face)
{
    static const struct
    {
        UINT32 character;
        FLOAT emsize;
        LONG top, bottom;
        BOOL natural;
    }
    cases[] =
    {
        {0xe000, 16.0f, -8, 0, FALSE},
        {0xe000, 24.0f, -11, 0, FALSE},
        {0xe001, 28.0f, -12, 0, FALSE},
        {0xe001, 32.0f, -14, 0, FALSE},
        {0xe000, 40.0f, -17, 0, FALSE},
        {0xe000, 32.0f, -13, -1, TRUE},
        {0xe002, 46.0f, -18, 1, TRUE},
    };
    const FLOAT advance = 0.0f;
    DWRITE_GLYPH_RUN run = {0};
    IDWriteGlyphRunAnalysis *analysis;
    UINT16 glyph = 0;
    unsigned int i;
    RECT bounds = {0};
    HRESULT hr;

    run.fontFace = face;
    run.glyphCount = 1;
    run.glyphIndices = &glyph;
    run.glyphAdvances = &advance;
    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        hr = IDWriteFontFace_GetGlyphIndices(face, &cases[i].character, 1, &glyph);
        ok(hr == S_OK && glyph, "CFF ClearType glyph %u returned %#lx, glyph %u.\n", i, hr, glyph);
        if (FAILED(hr) || !glyph) continue;
        run.fontEmSize = cases[i].emsize;
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory, &run, NULL,
                cases[i].natural ? DWRITE_RENDERING_MODE1_NATURAL : DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE,
                0.03125f, cases[i].natural ? 0.0f : -0.36875f, &analysis);
        ok(hr == S_OK, "CFF ClearType analysis %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds);
        ok(hr == S_OK && bounds.top == cases[i].top && bounds.bottom == cases[i].bottom,
                "CFF ClearType extent %u returned %#lx, top %ld and bottom %ld, expected %ld and %ld.\n",
                i, hr, bounds.top, bounds.bottom, cases[i].top, cases[i].bottom);
        IDWriteGlyphRunAnalysis_Release(analysis);
    }
}

static void test_cff_cleartype_sampling(IDWriteFactory3 *factory, IDWriteFontFace *face, BOOL curve)
{
    static const DWRITE_MATRIX scale = {2.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f};
    static const DWRITE_MATRIX scale_xy = {1.25f, 0.0f, 0.0f, 0.75f, 0.125f, -0.25f};
    static const DWRITE_MATRIX scale_y = {1.0f, 0.0f, 0.0f, 0.5f, 0.125f, -0.25f};
    static const struct cleartype_sampling_case
    {
        UINT32 character;
        FLOAT emsize, origin_x, origin_y;
        RECT rect;
        BYTE rgb[3];
        BOOL natural;
        const DWRITE_MATRIX *transform;
    }
    outlines[] =
    {
        {0xe001, 32.0f, 0.0f, 0.0f, {8, -3, 9, -2}, {163, 163, 163}, FALSE, NULL},
        {0xe002, 46.0f, 0.0f, -0.6f, {11, -19, 12, -18}, {151, 163, 163}, FALSE, NULL},
        {0xe000, 28.375f, 0.0f, 0.0f, {8, -2, 9, -1}, {255, 208, 123}, FALSE, NULL},
        {0xe001, 24.0f, 0.0f, 0.0f, {3, -5, 4, -4}, {255, 213, 128}, FALSE, NULL},
        {0xe002, 32.0f, 0.0f, -0.8f, {4, -6, 5, -5}, {255, 192, 107}, FALSE, NULL},
        {0xe000, 32.0f, 0.0f, 0.0f, {8, -1, 9, 0}, {92, 92, 92}, FALSE, NULL},
        {0xe000, 32.0f, 0.0f, -0.2f, {8, -1, 9, 0}, {28, 28, 28}, FALSE, NULL},
        {0xe001, 32.0f, 0.0f, 0.0f, {8, -3, 9, -2}, {255, 255, 255}, TRUE, NULL},
        {0xe002, 32.0f, 0.0f, 0.0f, {5, -12, 6, -11}, {85, 170, 255}, TRUE, NULL},
        {0xe000, 64.0f, 0.0f, 0.0f, {5, -6, 6, -5}, {85, 170, 255}, TRUE, NULL},
        {0xe001, 16.0f, 0.0f, 0.0f, {8, -3, 9, -2}, {255, 255, 255}, TRUE, &scale},
        {0xe000, 16.0f, 0.0f, 0.0f, {8, -1, 9, 0}, {92, 92, 92}, FALSE, &scale},
        {0xe000, 28.16006f, 0.03125f, 0.03125f, {9, -6, 10, -5}, {43, 0, 0}, FALSE, NULL},
        {0xe000, 33.28f, 0.03125f, 0.03125f, {10, -7, 11, -6}, {155, 70, 0}, FALSE, NULL},
        {0xe000, 48.64f, 0.03125f, 0.03125f, {15, -10, 16, -9}, {0, 0, 0}, FALSE, NULL},
        {0xe000, 11.25f, 0.0f, -0.375f, {4, -2, 5, -1}, {255, 213, 128}, FALSE, &scale_xy},
        {0xe000, 16.0f, 0.375f, 0.375f, {5, -2, 6, -1}, {255, 170, 85}, FALSE, &scale_y},
        {0xe000, 66.665367f, 0.0f, 0.5f, {18, -26, 19, -25}, {255, 255, 255}, TRUE, NULL},
        {0xe000, 68.0f, 0.0f, 0.5f, {20, -1, 21, 0}, {128, 43, 0}, TRUE, NULL},
        {0xe000, 67.0f, 0.0f, 0.5f, {5, -26, 6, -25}, {85, 170, 255}, TRUE, NULL},
        {0xe001, 72.0f, 0.0f, 0.0f, {11, -28, 12, -27}, {0, 0, 43}, TRUE, NULL},
    },
    rectangles[] =
    {
        {0xe000, 18.0f, 0.03125f, 0.03125f, {1, 0, 7, 0}, {0}, FALSE, NULL},
        {0xe000, 24.0f, 0.53125f, -0.46875f, {1, 0, 9, 0}, {0}, FALSE, NULL},
        {0xe002, 32.0f, -0.75f, -0.375f, {1, 0, 10, 0}, {0}, FALSE, NULL},
        {0xe000, 40.0f, -0.25f, 0.125f, {2, 0, 13, 0}, {0}, FALSE, NULL},
    };
    const struct cleartype_sampling_case *cases = curve ? outlines : rectangles;
    unsigned int count = curve ? ARRAY_SIZE(outlines) : ARRAY_SIZE(rectangles);
    const FLOAT advance = 0.0f;
    DWRITE_GLYPH_RUN run = {0};
    IDWriteGlyphRunAnalysis *analysis;
    UINT16 glyph = 0;
    unsigned int i;
    HRESULT hr;

    run.fontFace = face;
    run.glyphCount = 1;
    run.glyphIndices = &glyph;
    run.glyphAdvances = &advance;
    for (i = 0; i < count; ++i)
    {
        hr = IDWriteFontFace_GetGlyphIndices(face, &cases[i].character, 1, &glyph);
        ok(hr == S_OK && glyph, "CFF ClearType sampling glyph %u returned %#lx, glyph %u.\n", i, hr, glyph);
        if (FAILED(hr) || !glyph) continue;
        run.fontEmSize = cases[i].emsize;
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory, &run, cases[i].transform,
                cases[i].natural ? DWRITE_RENDERING_MODE1_NATURAL : DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE,
                cases[i].origin_x, cases[i].origin_y, &analysis);
        ok(hr == S_OK, "CFF ClearType sampling analysis %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        if (curve)
        {
            BYTE rgb[3] = {0};

            hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &cases[i].rect,
                    rgb, sizeof(rgb));
            ok(hr == S_OK, "CFF ClearType sampling texture %u returned %#lx.\n", i, hr);
            ok(!memcmp(rgb, cases[i].rgb, sizeof(rgb)), "CFF ClearType sampling RGB %u was %u/%u/%u.\n",
                    i, rgb[0], rgb[1], rgb[2]);
        }
        else
        {
            RECT bounds = {0};

            hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds);
            ok(hr == S_OK && bounds.left == cases[i].rect.left && bounds.right == cases[i].rect.right,
                    "CFF ClearType sampling bounds %u returned %#lx, left %ld and right %ld, expected %ld and %ld.\n",
                    i, hr, bounds.left, bounds.right, cases[i].rect.left, cases[i].rect.right);
        }
        IDWriteGlyphRunAnalysis_Release(analysis);
    }
}

static void test_cff_grayscale_scaling(IDWriteFactory3 *factory, IDWriteFontFace *face)
{
    static const DWRITE_MATRIX scale = {1.25f, 0.0f, 0.0f, 1.25f, 0.125f, -0.25f};
    static const struct
    {
        UINT32 character;
        FLOAT emsize;
        DWRITE_RENDERING_MODE1 mode;
        RECT rect;
        BYTE alpha;
    }
    cases[] =
    {
        {0xe000, 16.0f, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC, {6, -2, 7, -1}, 191},
        {0xe002, 28.375f, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED, {4, 0, 5, 1}, 191},
    };
    const FLOAT advance = 0.0f;
    DWRITE_GLYPH_RUN run = {0};
    IDWriteGlyphRunAnalysis *analysis;
    UINT16 glyph;
    unsigned int i;
    HRESULT hr;

    run.fontFace = face;
    run.glyphCount = 1;
    run.glyphIndices = &glyph;
    run.glyphAdvances = &advance;
    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        BYTE alpha = 0;

        glyph = 0;
        hr = IDWriteFontFace_GetGlyphIndices(face, &cases[i].character, 1, &glyph);
        ok(hr == S_OK && glyph, "Scaled CFF glyph %u returned %#lx, glyph %u.\n", i, hr, glyph);
        if (FAILED(hr) || !glyph) continue;
        run.fontEmSize = cases[i].emsize;
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory, &run, &scale, cases[i].mode,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f, 0.0f, &analysis);
        ok(hr == S_OK, "Scaled CFF analysis %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1,
                &cases[i].rect, &alpha, sizeof(alpha));
        ok(hr == S_OK && alpha == cases[i].alpha, "Scaled CFF alpha %u returned %#lx and %u, expected %u.\n",
                i, hr, alpha, cases[i].alpha);
        IDWriteGlyphRunAnalysis_Release(analysis);
    }
}

static void check_cff_grayscale_darkening(IDWriteFactory3 *factory, DWRITE_FONT_FACE_TYPE type,
        unsigned int resource_id, unsigned int face_index, const struct cff_grayscale_case *cases, unsigned int count)
{
    const FLOAT advance = 0.0f;
    DWRITE_GLYPH_RUN run = {0};
    IDWriteGlyphRunAnalysis *analysis;
    IDWriteFontFile *file;
    IDWriteFontFace *face;
    BYTE pixels[16 * 20];
    UINT16 glyph = 0;
    unsigned int i;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(resource_id), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "CFF stem fixture is missing.\n");
    if (!resource) return;
    hr = IDWriteFactory3_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the CFF stem loader returned %#lx.\n", hr);
    if (FAILED(hr)) return;
    hr = IDWriteFactory3_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the CFF stem fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;
    hr = IDWriteFactory3_CreateFontFace(factory, type, 1, &file, face_index, DWRITE_FONT_SIMULATIONS_NONE, &face);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating the CFF stem fixture face returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    run.fontFace = face;
    run.glyphCount = 1;
    run.glyphIndices = &glyph;
    run.glyphAdvances = &advance;
    for (i = 0; i < count; ++i)
    {
        RECT bounds;
        unsigned int width = cases[i].bounds.right - cases[i].bounds.left;

        hr = IDWriteFontFace_GetGlyphIndices(face, &cases[i].character, 1, &glyph);
        ok(hr == S_OK && glyph, "Getting the CFF stem glyph %u returned %#lx, glyph %u.\n", i, hr, glyph);
        if (FAILED(hr) || !glyph) continue;
        run.fontEmSize = cases[i].emsize;
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory, &run, NULL, cases[i].downsampled ?
                DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED : DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                cases[i].origin_x, cases[i].origin_y, &analysis);
        ok(hr == S_OK, "Creating the CFF stem analysis %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &bounds);
        ok(hr == S_OK && EqualRect(&bounds, &cases[i].bounds),
                "CFF stem %u returned %#lx, bounds %s, expected %s.\n", i, hr,
                wine_dbgstr_rect(&bounds), wine_dbgstr_rect(&cases[i].bounds));
        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1,
                &cases[i].bounds, pixels, sizeof(pixels));
        ok(hr == S_OK, "Reading the CFF stem texture %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            BYTE alpha = pixels[cases[i].y * width + cases[i].x];

            ok(alpha == cases[i].alpha, "CFF stem texture %u had alpha %u, expected %u.\n",
                    i, alpha, cases[i].alpha);
        }
        IDWriteGlyphRunAnalysis_Release(analysis);
    }

    if (type == DWRITE_FONT_FACE_TYPE_CFF)
    {
        test_cff_cleartype_extents(factory, face);
        test_cff_grayscale_scaling(factory, face);
    }
    test_cff_cleartype_sampling(factory, face, type == DWRITE_FONT_FACE_TYPE_CFF);
    IDWriteFontFace_Release(face);
unregister_loader:
    IDWriteFactory3_UnregisterFontFileLoader(factory, &rloader);
}

static void test_cff_variable_stem_width(IDWriteFactory3 *factory)
{
    static const struct
    {
        FLOAT weight, emsize, origin_x, origin_y;
        UINT32 character;
        DWRITE_TEXT_ANTIALIAS_MODE antialias;
        RECT rect;
        BYTE coverage[3];
    }
    cases[] =
    {
        {100.0f, 24.0f, 0.03125f, 0.03125f, 0xe004, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                {7, -2, 8, -1}, {128}},
        {900.0f, 24.0f, 0.03125f, 0.03125f, 0xe002, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE,
                {7, -2, 8, -1}, {255, 170, 85}},
        {400.0f, 24.0f, 0.03125f, 0.03125f, 0xe003, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE,
                {7, -2, 8, -1}, {255, 170, 85}},
        {325.0f, 16.0f, -0.25f, 0.125f, 0xe007, DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE,
                {4, -1, 5, 0}, {250, 165, 80}},
    };
    const FLOAT advance = 0.0f;
    DWRITE_GLYPH_RUN run = {0};
    IDWriteFactory6 *factory6;
    IDWriteFontResource *font_resource;
    IDWriteFontFile *file;
    HRSRC resource;
    unsigned int i;
    HRESULT hr;

    hr = IDWriteFactory3_QueryInterface(factory, &IID_IDWriteFactory6, (void **)&factory6);
    if (FAILED(hr))
    {
        win_skip("Variable CFF2 font resources are not supported.\n");
        return;
    }
    resource = FindResourceW(NULL, MAKEINTRESOURCEW(19), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "CFF2 stem fixture is missing.\n");
    if (!resource) goto release_factory;
    hr = IDWriteFactory6_RegisterFontFileLoader(factory6, &rloader);
    ok(hr == S_OK, "Registering the CFF2 stem loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory6_CreateCustomFontFileReference(factory6, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the CFF2 stem fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;
    hr = IDWriteFactory6_CreateFontResource(factory6, file, 0, &font_resource);
    ok(hr == S_OK, "Creating the CFF2 stem resource returned %#lx.\n", hr);
    IDWriteFontFile_Release(file);
    if (FAILED(hr)) goto unregister_loader;

    run.glyphCount = 1;
    run.glyphAdvances = &advance;
    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        DWRITE_FONT_AXIS_VALUE axis = {DWRITE_FONT_AXIS_TAG_WEIGHT, cases[i].weight};
        DWRITE_TEXTURE_TYPE type = cases[i].antialias == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE ?
                DWRITE_TEXTURE_ALIASED_1x1 : DWRITE_TEXTURE_CLEARTYPE_3x1;
        unsigned int channels = type == DWRITE_TEXTURE_ALIASED_1x1 ? 1 : 3;
        IDWriteGlyphRunAnalysis *analysis;
        IDWriteFontFace5 *face;
        BYTE coverage[3] = {0};
        UINT16 glyph = 0;

        hr = IDWriteFontResource_CreateFontFace(font_resource, DWRITE_FONT_SIMULATIONS_NONE, &axis, 1, &face);
        ok(hr == S_OK, "Creating CFF2 stem face %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        hr = IDWriteFontFace5_GetGlyphIndices(face, &cases[i].character, 1, &glyph);
        ok(hr == S_OK && glyph, "CFF2 stem glyph %u returned %#lx, glyph %u.\n", i, hr, glyph);
        if (SUCCEEDED(hr) && glyph)
        {
            run.fontFace = (IDWriteFontFace *)face;
            run.fontEmSize = cases[i].emsize;
            run.glyphIndices = &glyph;
            hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory, &run, NULL, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                    DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED, cases[i].antialias,
                    cases[i].origin_x, cases[i].origin_y, &analysis);
            ok(hr == S_OK, "CFF2 stem analysis %u returned %#lx.\n", i, hr);
            if (SUCCEEDED(hr))
            {
                hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, type, &cases[i].rect, coverage, channels);
                ok(hr == S_OK, "CFF2 stem texture %u returned %#lx.\n", i, hr);
                ok(!memcmp(coverage, cases[i].coverage, channels), "CFF2 stem coverage %u was %u/%u/%u.\n",
                        i, coverage[0], coverage[1], coverage[2]);
                IDWriteGlyphRunAnalysis_Release(analysis);
            }
        }
        IDWriteFontFace5_Release(face);
    }
    IDWriteFontResource_Release(font_resource);
unregister_loader:
    IDWriteFactory6_UnregisterFontFileLoader(factory6, &rloader);
release_factory:
    IDWriteFactory6_Release(factory6);
}

static void test_cff_grayscale_darkening(IDWriteFactory3 *factory)
{
    static const struct cff_grayscale_case name_keyed[] =
    {
        {0xe000, 18.0f, 0.0f, 0.0f, FALSE, {1, -7, 7, 0}, 4, 1, 191},
        {0xe000, 32.0f, -0.75f, -0.75f, FALSE, {1, -14, 10, 0}, 7, 1, 255},
        {0xe000, 32.0f, -0.25f, -0.25f, FALSE, {1, -14, 11, 0}, 8, 2, 175},
        {0xe000, 32.0f, 0.25f, 0.25f, FALSE, {2, -13, 11, 1}, 7, 1, 255},
        {0xe000, 40.0f, 0.625f, 0.625f, FALSE, {3, -16, 14, 1}, 9, 1, 223},
        {0xe003, 24.0f, 0.03125f, -0.46875f, FALSE, {0, -13, 7, 0}, 6, 1, 128},
        {0xe003, 24.0f, 0.03125f, 0.03125f, FALSE, {0, -12, 7, 0}, 6, 1, 128},
        {0xe000, 18.0f, 0.0f, 0.0f, TRUE, {1, -7, 7, 0}, 4, 1, 191},
        {0xe000, 32.0f, -0.75f, -0.75f, TRUE, {1, -14, 10, 0}, 8, 1, 128},
        {0xe000, 32.0f, -0.25f, -0.25f, TRUE, {2, -13, 11, 0}, 7, 1, 255},
        {0xe000, 32.0f, 0.25f, 0.25f, TRUE, {2, -13, 11, 1}, 8, 1, 128},
        {0xe000, 44.0f, 0.875f, 0.875f, TRUE, {4, -17, 15, 1}, 10, 1, 128},
    };
    static const struct cff_grayscale_case subfonts[] =
    {
        {0xe000, 32.0f, 0.03125f, 0.03125f, FALSE, {3, -13, 10, 0}, 6, 1, 128},
        {0xe001, 32.0f, 0.03125f, 0.03125f, FALSE, {3, -13, 11, 0}, 6, 1, 239},
        {0xe002, 32.0f, 0.53125f, -0.46875f, FALSE, {3, -14, 11, 0}, 0, 1, 128},
        {0xe001, 36.0f, -0.25f, 0.125f, FALSE, {2, -15, 12, 1}, 8, 1, 239},
        {0xe000, 32.0f, 0.03125f, 0.03125f, TRUE, {3, -13, 10, 0}, 6, 1, 128},
        {0xe001, 32.0f, 0.03125f, 0.03125f, TRUE, {3, -13, 11, 0}, 6, 1, 255},
    };

    check_cff_grayscale_darkening(factory, DWRITE_FONT_FACE_TYPE_CFF, 17, 0, name_keyed, ARRAY_SIZE(name_keyed));
    check_cff_grayscale_darkening(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 18, 0, subfonts, ARRAY_SIZE(subfonts));
    check_cff_grayscale_darkening(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 18, 1, subfonts, ARRAY_SIZE(subfonts));
    test_cff_variable_stem_width(factory);
}

static void test_rectangle_coverage(IDWriteFactory3 *factory)
{
    static const BYTE top[] = {38, 113, 189, 227, 227, 227, 227, 227, 151, 76, 0, 0};
    static const BYTE bottom[] = {5, 14, 24, 28, 28, 28, 28, 28, 19, 9, 0, 0};
    static const BYTE body[] = {255, 0, 0};
    static const BYTE gray_top[] = {48, 191, 191, 48};
    static const BYTE gray_bottom[] = {16, 64, 64, 16};
    static const BYTE natural_dot[] = {0, 32};
    static const BYTE symmetric_dot[] = {0, 0, 16};
    static const BYTE downsampled_left_top[] = {64, 128, 128, 128};
    static const BYTE downsampled_right_top[] = {128, 128, 128, 64};
    static const BYTE downsampled_pair_bottom[] = {64, 128, 128, 64};
    static const struct
    {
        UINT32 character;
        float origin_x, origin_y;
        RECT bounds;
        BYTE row[12];
        const BYTE *top, *bottom;
        UINT32 second_character;
        float second_offset;
        BOOL natural;
        BOOL grayscale;
        float emsize;
        BOOL gridfit;
        BOOL downsampled;
    }
    cases[] =
    {
        {'A', 0.0f, 0.0f, {0, -8, 4, 0}, {43, 128, 213, 255, 255, 255, 255, 255, 170, 85, 0, 0}},
        {'A', 0.1875f, 0.0f, {0, -8, 4, 0}, {0, 85, 170, 255, 255, 255, 255, 255, 213, 128, 43, 0}},
        {'A', 0.75f, 0.0f, {1, -8, 5, 0}, {85, 170, 255, 255, 255, 255, 255, 213, 128, 43, 0, 0}},
        {'g', 0.03125f, 0.0f, {0, -8, 1, 0}, {85, 85, 85}},
        {'g', 0.53125f, 0.0f, {0, -8, 2, 0}, {0, 43, 85, 85, 43, 0}},
        {'A', 0.0f, 0.1875f, {0, -8, 4, 1}, {43, 128, 213, 255, 255, 255, 255, 255, 170, 85, 0, 0}, top, bottom},
        {'A', 0.0f, 0.0f, {0, -8, 4, 0}, {43, 128, 213, 255, 255, 255, 255, 255, 255, 170, 85, 0},
                NULL, NULL, 'g', 2.625f},
        {'A', 0.0f, -0.5f, {0, -8, 4, 0}, {43, 128, 213, 255, 255, 255, 255, 255, 170, 85, 0, 0},
                NULL, NULL, 0, 0.0f, TRUE},
        {'A', 0.0f, 0.5f, {0, -7, 4, 1}, {43, 128, 213, 255, 255, 255, 255, 255, 170, 85, 0, 0},
                NULL, NULL, 0, 0.0f, TRUE},
        {'A', -0.5625f, -0.5f, {0, -8, 3, 0}, {255, 255, 128}, NULL, NULL, 0, 0.0f, TRUE, TRUE},
        {'A', 0.0625f, 0.5f, {0, -7, 4, 1}, {96, 255, 255, 32}, NULL, NULL, 0, 0.0f, TRUE, TRUE},
        {'g', 0.0f, 0.0f, {0, -16, 2, 0}, {96, 96}, NULL, NULL, 0, 0.0f, TRUE, TRUE, 32.0f},
        {'A', 0.0625f, 0.0f, {0, -8, 4, 0}, {96, 255, 255, 96}, NULL, NULL, 'g', 2.625f, TRUE, TRUE},
        {'A', 0.03125f, 0.03125f, {0, -10, 4, 0}, {128, 255, 255, 191},
                NULL, NULL, 0, 0.0f, FALSE, TRUE, 20.0f},
        {'A', 0.03125f, 0.03125f, {0, -14, 6, 0}, {64, 255, 255, 255, 255, 64},
                NULL, NULL, 0, 0.0f, FALSE, TRUE, 28.0f},
        {'i', 0.0f, 0.0f, {0, -3, 3, 0}, {0}, body, NULL, 0, 0.0f, TRUE, TRUE},
        {'i', 0.0f, 0.0f, {0, -3, 3, 1}, {0}, body, NULL, 0, 0.0f, FALSE, TRUE},
        {'A', 0.0625f, 0.5f, {0, -7, 4, 1}, {96, 255, 255, 32}, NULL, NULL, 0, 0.0f, TRUE, TRUE, 16.0f, TRUE},
        {'A', 0.1875f, 0.1875f, {0, -8, 4, 1}, {64, 255, 255, 64}, gray_top, gray_bottom, 0, 0.0f,
                FALSE, TRUE, 16.0f, TRUE},
        {'j', 0.0f, 0.0f, {0, -3, 2, 1}, {0}, body, natural_dot, 0, 0.0f, TRUE, TRUE},
        {'k', 0.0f, 0.0f, {0, -3, 3, 0}, {0}, body, symmetric_dot, 0, 0.0f, FALSE, TRUE},
        {'A', 0.03125f, 0.03125f, {0, -12, 4, 0}, {128, 255, 255, 255}, downsampled_left_top,
                NULL, 0, 0.0f, FALSE, TRUE, 23.0f, FALSE, TRUE},
        {'A', 0.53125f, 0.03125f, {1, -12, 5, 0}, {255, 255, 255, 128}, downsampled_right_top,
                NULL, 0, 0.0f, FALSE, TRUE, 23.0f, FALSE, TRUE},
        {'A', 0.03125f, -0.46875f, {0, -11, 4, 0}, {128, 255, 255, 191}, downsampled_left_top,
                downsampled_pair_bottom, 'g', 3.1875f, FALSE, TRUE, 20.0f, FALSE, TRUE},
    };
    const float advances[2] = {0};
    IDWriteGlyphRunAnalysis *analysis;
    IDWriteFontFile *file;
    IDWriteFontFace *face;
    DWRITE_GLYPH_OFFSET offsets[2] = {{0}};
    DWRITE_GLYPH_RUN run;
    unsigned int i, row, width, height;
    BYTE pixels[108];
    BOOL match;
    UINT16 glyphs[2];
    HRSRC resource;
    RECT bounds;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(16), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "ClearType rectangle fixture is missing.\n");
    if (!resource) return;
    hr = IDWriteFactory3_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the ClearType rectangle loader returned %#lx.\n", hr);
    if (FAILED(hr)) return;
    hr = IDWriteFactory3_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the ClearType rectangle font returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;
    hr = IDWriteFactory3_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0,
            DWRITE_FONT_SIMULATIONS_NONE, &face);
    IDWriteFontFile_Release(file);
    ok(hr == S_OK, "Creating the ClearType rectangle face returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    run = (DWRITE_GLYPH_RUN){ .fontFace = face, .glyphIndices = glyphs,
            .glyphAdvances = advances, .glyphOffsets = offsets };
    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        const UINT32 characters[] = {cases[i].character, cases[i].second_character};
        DWRITE_RENDERING_MODE1 mode = cases[i].downsampled ? DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED :
                cases[i].natural ? DWRITE_RENDERING_MODE1_NATURAL : DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;
        DWRITE_TEXT_ANTIALIAS_MODE antialias = cases[i].grayscale ? DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE :
                DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE;
        DWRITE_TEXTURE_TYPE type = cases[i].grayscale ? DWRITE_TEXTURE_ALIASED_1x1 : DWRITE_TEXTURE_CLEARTYPE_3x1;
        DWRITE_GRID_FIT_MODE gridfit = cases[i].gridfit ? DWRITE_GRID_FIT_MODE_ENABLED : DWRITE_GRID_FIT_MODE_DISABLED;
        const char *format = cases[i].downsampled ? "Downsampled grayscale" : cases[i].gridfit ? "Grid-fitted grayscale" :
                cases[i].grayscale ? "Grayscale" : "ClearType";

        run.fontEmSize = cases[i].emsize ? cases[i].emsize : 16.0f;
        run.glyphCount = cases[i].second_character ? 2 : 1;
        offsets[1].advanceOffset = cases[i].second_offset;
        memset(glyphs, 0, sizeof(glyphs));
        hr = IDWriteFontFace_GetGlyphIndices(face, characters, run.glyphCount, glyphs);
        ok(hr == S_OK && glyphs[0] && (run.glyphCount == 1 || glyphs[1]),
                "%s rectangle case %u glyphs %u and %u returned %#lx.\n", format, i, glyphs[0], glyphs[1], hr);
        if (FAILED(hr) || !glyphs[0] || (run.glyphCount == 2 && !glyphs[1])) continue;
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory, &run, NULL, mode, DWRITE_MEASURING_MODE_NATURAL,
                gridfit, antialias, cases[i].origin_x, cases[i].origin_y, &analysis);
        ok(hr == S_OK, "%s rectangle case %u analysis returned %#lx.\n", format, i, hr);
        if (FAILED(hr)) continue;
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, type, &bounds);
        ok(hr == S_OK && EqualRect(&bounds, &cases[i].bounds),
                "%s rectangle case %u bounds %s returned %#lx.\n", format, i, wine_dbgstr_rect(&bounds), hr);
        width = (cases[i].bounds.right - cases[i].bounds.left) * (cases[i].grayscale ? 1 : 3);
        height = cases[i].bounds.bottom - cases[i].bounds.top;
        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, type, &cases[i].bounds, pixels, width * height);
        ok(hr == S_OK, "%s rectangle case %u texture returned %#lx.\n", format, i, hr);
        if (SUCCEEDED(hr))
        {
            match = TRUE;
            for (row = 0; row < height; ++row)
            {
                const BYTE *expected = cases[i].row;

                if (!row && cases[i].top) expected = cases[i].top;
                if (row == height - 1 && cases[i].bottom) expected = cases[i].bottom;
                match &= !memcmp(pixels + row * width, expected, width);
            }
            ok(match, "%s rectangle case %u had unexpected coverage.\n", format, i);
        }
        IDWriteGlyphRunAnalysis_Release(analysis);
    }
    IDWriteFontFace_Release(face);

unregister_loader:
    IDWriteFactory3_UnregisterFontFileLoader(factory, &rloader);
}

static void test_sideways_alpha_analysis(IDWriteFactory3 *factory)
{
    IDWriteFontFace *regular, *oblique;
    IDWriteFontFile *file;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(1), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Sideways analysis fixture is missing.\n");
    if (!resource) return;
    hr = IDWriteFactory3_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the sideways analysis font loader returned %#lx.\n", hr);
    if (FAILED(hr)) return;
    hr = IDWriteFactory3_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the sideways analysis font returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    hr = IDWriteFactory3_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0,
            DWRITE_FONT_SIMULATIONS_NONE, &regular);
    ok(hr == S_OK, "Creating the regular analysis face returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        test_sideways_alpha_sample(factory, regular, regular, 0.0f);
        hr = IDWriteFactory3_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0,
                DWRITE_FONT_SIMULATIONS_OBLIQUE, &oblique);
        ok(hr == S_OK, "Creating the oblique analysis face returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            test_sideways_alpha_sample(factory, regular, oblique, 87.0f / 256.0f);
            IDWriteFontFace_Release(oblique);
        }
        IDWriteFontFace_Release(regular);
    }
    IDWriteFontFile_Release(file);
unregister_loader:
    IDWriteFactory3_UnregisterFontFileLoader(factory, &rloader);
}

static void test_CreateGlyphRunAnalysis(void)
{
    static const DWRITE_RENDERING_MODE rendermodes[] = {
        DWRITE_RENDERING_MODE_ALIASED,
        DWRITE_RENDERING_MODE_GDI_CLASSIC,
        DWRITE_RENDERING_MODE_GDI_NATURAL,
        DWRITE_RENDERING_MODE_NATURAL,
        DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
    };

    IDWriteGlyphRunAnalysis *analysis, *analysis2;
    IDWriteRenderingParams *params;
    IDWriteFactory3 *factory3;
    IDWriteFactory2 *factory2;
    IDWriteFactory *factory;
    DWRITE_GLYPH_RUN run;
    IDWriteFontFace *face;
    UINT16 glyph, glyphs[10];
    FLOAT advances[2];
    HRESULT hr;
    UINT32 ch;
    RECT rect, rect2;
    DWRITE_GLYPH_OFFSET offsets[2];
    DWRITE_GLYPH_METRICS metrics;
    DWRITE_FONT_METRICS fm;
    DWRITE_MATRIX m;
    ULONG size;
    BYTE *bits;
    ULONG ref;
    int i;

    factory = create_factory();
    face = create_fontface(factory);

    ch = 'A';
    glyph = 0;
    hr = IDWriteFontFace_GetGlyphIndices(face, &ch, 1, &glyph);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(glyph > 0, "got %u\n", glyph);

    hr = IDWriteFontFace_GetDesignGlyphMetrics(face, &glyph, 1, &metrics, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    advances[0] = metrics.advanceWidth;

    offsets[0].advanceOffset = 0.0;
    offsets[0].ascenderOffset = 0.0;

    run.fontFace = face;
    run.fontEmSize = 24.0;
    run.glyphCount = 1;
    run.glyphIndices = &glyph;
    run.glyphAdvances = advances;
    run.glyphOffsets = offsets;
    run.isSideways = FALSE;
    run.bidiLevel = 0;

    /* zero ppdip */
    analysis = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 0.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(analysis == NULL, "got %p\n", analysis);

    /* negative ppdip */
    analysis = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, -1.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(analysis == NULL, "got %p\n", analysis);

    /* default mode is not allowed */
    analysis = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_DEFAULT, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(analysis == NULL, "got %p\n", analysis);

    /* outline too */
    analysis = (void*)0xdeadbeef;
    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_OUTLINE, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(analysis == NULL, "got %p\n", analysis);

    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* invalid texture type */
    memset(&rect, 0xcc, sizeof(rect));
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1+1, &rect);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(rect.left == 0 && rect.right == 0 &&
       rect.top == 0 && rect.bottom == 0, "unexpected rect\n");

    /* check how origin affects bounds */
    SetRectEmpty(&rect);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!IsRectEmpty(&rect), "got empty rect\n");
    IDWriteGlyphRunAnalysis_Release(analysis);

    /* doubled ppdip */
    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 2.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    SetRectEmpty(&rect2);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(rect.right - rect.left < rect2.right - rect2.left, "expected wider rect\n");
    ok(rect.bottom - rect.top < rect2.bottom - rect2.top, "expected taller rect\n");
    IDWriteGlyphRunAnalysis_Release(analysis);

    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        10.0, -5.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    SetRectEmpty(&rect2);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!IsRectEmpty(&rect2), "got empty rect\n");
    IDWriteGlyphRunAnalysis_Release(analysis);

    ok(!EqualRect(&rect, &rect2), "got equal bounds\n");
    OffsetRect(&rect, 10, -5);
    ok(EqualRect(&rect, &rect2), "got different bounds\n");

    for (i = 0; i < ARRAY_SIZE(rendermodes); i++) {
        hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
            rendermodes[i], DWRITE_MEASURING_MODE_NATURAL,
            0.0, 0.0, &analysis);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        if (rendermodes[i] == DWRITE_RENDERING_MODE_ALIASED) {
            SetRectEmpty(&rect);
            hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(!IsRectEmpty(&rect), "got empty rect\n");

            SetRect(&rect, 0, 0, 1, 1);
            hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &rect);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(IsRectEmpty(&rect), "unexpected empty rect\n");
        }
        else {
            SetRect(&rect, 0, 0, 1, 1);
            hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(IsRectEmpty(&rect), "got empty rect\n");

            SetRectEmpty(&rect);
            hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &rect);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(!IsRectEmpty(&rect), "got empty rect\n");
        }

        IDWriteGlyphRunAnalysis_Release(analysis);
    }

    IDWriteFontFace_GetMetrics(run.fontFace, &fm);

    /* check bbox for a single glyph run */
    for (run.fontEmSize = 1.0; run.fontEmSize <= 100.0; run.fontEmSize += 1.0) {
        DWRITE_GLYPH_METRICS gm;
        LONG bboxX, bboxY;

        hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
            DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_GDI_CLASSIC,
            0.0, 0.0, &analysis);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        SetRectEmpty(&rect);
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(run.fontFace, run.fontEmSize, 1.0, NULL,
             DWRITE_MEASURING_MODE_GDI_CLASSIC, run.glyphIndices, 1, &gm, run.isSideways);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        /* metrics are in design units */
        bboxX = (int)floorf((gm.advanceWidth - gm.leftSideBearing - gm.rightSideBearing) * run.fontEmSize / fm.designUnitsPerEm + 0.5f);
        bboxY = (int)floorf((gm.advanceHeight - gm.topSideBearing - gm.bottomSideBearing) * run.fontEmSize / fm.designUnitsPerEm + 0.5f);

        rect.right -= rect.left;
        rect.bottom -= rect.top;
        ok(abs(bboxX - rect.right) <= 2, "%.0f: bbox width %ld, from metrics %ld\n", run.fontEmSize, rect.right, bboxX);
        ok(abs(bboxY - rect.bottom) <= 2, "%.0f: bbox height %ld, from metrics %ld\n", run.fontEmSize, rect.bottom, bboxY);

        IDWriteGlyphRunAnalysis_Release(analysis);
    }

    /* without offsets */
    run.fontFace = face;
    run.fontEmSize = 24.0;
    run.glyphCount = 1;
    run.glyphIndices = &glyph;
    run.glyphAdvances = advances;
    run.glyphOffsets = NULL;
    run.isSideways = FALSE;
    run.bidiLevel = 0;

    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    SetRectEmpty(&rect);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!IsRectEmpty(&rect), "got empty bounds\n");

    IDWriteGlyphRunAnalysis_Release(analysis);

    /* without explicit advances */
    run.fontFace = face;
    run.fontEmSize = 24.0;
    run.glyphCount = 1;
    run.glyphIndices = &glyph;
    run.glyphAdvances = NULL;
    run.glyphOffsets = NULL;
    run.isSideways = FALSE;
    run.bidiLevel = 0;

    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    SetRectEmpty(&rect);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!IsRectEmpty(&rect), "got empty bounds\n");

    IDWriteGlyphRunAnalysis_Release(analysis);

    /* test that advances are scaled according to ppdip too */
    glyphs[0] = glyphs[1] = glyph;
    advances[0] = advances[1] = 100.0f;
    run.fontFace = face;
    run.fontEmSize = 24.0;
    run.glyphCount = 2;
    run.glyphIndices = glyphs;
    run.glyphAdvances = advances;
    run.glyphOffsets = NULL;
    run.isSideways = FALSE;
    run.bidiLevel = 0;

    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    SetRectEmpty(&rect2);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!IsRectEmpty(&rect2), "got empty bounds\n");
    ok(!EqualRect(&rect, &rect2), "got wrong rect2\n");
    ok((rect2.right - rect.left) > advances[0], "got rect width %ld for advance %f\n", rect.right - rect.left, advances[0]);
    IDWriteGlyphRunAnalysis_Release(analysis);

    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 2.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    SetRectEmpty(&rect);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok((rect.right - rect.left) > 2 * advances[0], "got rect width %ld for advance %f\n", rect.right - rect.left, advances[0]);
    IDWriteGlyphRunAnalysis_Release(analysis);

    /* with scaling transform */
    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    SetRectEmpty(&rect);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!IsRectEmpty(&rect), "got rect width %ld\n", rect.right - rect.left);
    IDWriteGlyphRunAnalysis_Release(analysis);

    memset(&m, 0, sizeof(m));
    m.m11 = 2.0;
    m.m22 = 1.0;
    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, &m,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    SetRectEmpty(&rect2);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok((rect2.right - rect2.left) > (rect.right - rect.left), "got rect width %ld\n", rect2.right - rect2.left);

    /* instances are not reused for same runs */
    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, &m,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(analysis2 != analysis, "got %p, previous instance %p\n", analysis2, analysis);
    IDWriteGlyphRunAnalysis_Release(analysis2);

    IDWriteGlyphRunAnalysis_Release(analysis);

    if (IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory2, (void **)&factory2) == S_OK) {
        FLOAT gamma, contrast, cleartype_level;

        /* Invalid antialias mode. */
        hr = IDWriteFactory2_CreateGlyphRunAnalysis(factory2, &run, NULL, DWRITE_RENDERING_MODE_ALIASED,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE + 1,
                0.0f, 0.0f, &analysis);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        /* Invalid grid fit mode. */
        hr = IDWriteFactory2_CreateGlyphRunAnalysis(factory2, &run, NULL, DWRITE_RENDERING_MODE_ALIASED,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_ENABLED + 1, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f, 0.0f, &analysis);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        /* Invalid rendering mode. */
        hr = IDWriteFactory2_CreateGlyphRunAnalysis(factory2, &run, NULL, DWRITE_RENDERING_MODE_OUTLINE,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f, 0.0f, &analysis);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        /* Invalid measuring mode. */
        hr = IDWriteFactory2_CreateGlyphRunAnalysis(factory2, &run, NULL, DWRITE_RENDERING_MODE_ALIASED,
                DWRITE_MEASURING_MODE_GDI_NATURAL + 1, DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f, 0.0f, &analysis);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        /* Win8 does not accept default grid fitting mode. */
        hr = IDWriteFactory2_CreateGlyphRunAnalysis(factory2, &run, NULL, DWRITE_RENDERING_MODE_NATURAL,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f,  0.0f, &analysis);
        ok(hr == S_OK || broken(hr == E_INVALIDARG) /* Win8 */, "Failed to create analysis, hr %#lx.\n", hr);
        if (hr == S_OK)
            IDWriteGlyphRunAnalysis_Release(analysis);

        /* Natural mode, grayscale antialiased. */
        hr = IDWriteFactory2_CreateGlyphRunAnalysis(factory2, &run, NULL, DWRITE_RENDERING_MODE_NATURAL,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f,  0.0f, &analysis);
        ok(hr == S_OK, "Failed to create analysis, hr %#lx.\n", hr);

        SetRect(&rect, 0, 1, 0, 1);
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &rect);
        ok(hr == S_OK, "Failed to get texture bounds, hr %#lx.\n", hr);
        ok(IsRectEmpty(&rect), "Expected empty bbox.\n");

        SetRectEmpty(&rect);
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
        ok(hr == S_OK, "Failed to get texture bounds, hr %#lx.\n", hr);
        ok(!IsRectEmpty(&rect), "Unexpected empty bbox.\n");

        size = (rect.right - rect.left) * (rect.bottom - rect.top);
        bits = malloc(size);

        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect, bits, size);
        ok(hr == S_OK, "Failed to get alpha texture, hr %#lx.\n", hr);

        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect, bits, size - 1);
        ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &rect, bits, size);
        ok(hr == DWRITE_E_UNSUPPORTEDOPERATION, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &rect, bits, size - 1);
        todo_wine
        ok(hr == DWRITE_E_UNSUPPORTEDOPERATION, "Unexpected hr %#lx.\n", hr);

        free(bits);

        hr = IDWriteFactory_CreateCustomRenderingParams(factory, 0.1f, 0.0f, 1.0f, DWRITE_PIXEL_GEOMETRY_FLAT,
                DWRITE_RENDERING_MODE_NATURAL, &params);
        ok(hr == S_OK, "Failed to create custom parameters, hr %#lx.\n", hr);

        hr = IDWriteGlyphRunAnalysis_GetAlphaBlendParams(analysis, params, &gamma, &contrast, &cleartype_level);
        ok(hr == S_OK, "Failed to get alpha blend params, hr %#lx.\n", hr);
        todo_wine
        ok(cleartype_level == 0.0f, "Unexpected cleartype level %f.\n", cleartype_level);

        IDWriteRenderingParams_Release(params);
        IDWriteGlyphRunAnalysis_Release(analysis);

        IDWriteFactory2_Release(factory2);
    }

    if (IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory3, (void **)&factory3) == S_OK) {

        /* Invalid antialias mode. */
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory3, &run, NULL, DWRITE_RENDERING_MODE1_ALIASED,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE + 1,
                0.0f, 0.0f, &analysis);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        /* Invalid grid fit mode. */
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory3, &run, NULL, DWRITE_RENDERING_MODE1_ALIASED,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_ENABLED + 1, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f, 0.0f, &analysis);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        /* Invalid rendering mode. */
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory3, &run, NULL, DWRITE_RENDERING_MODE1_OUTLINE,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f, 0.0f, &analysis);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        /* Invalid measuring mode. */
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory3, &run, NULL, DWRITE_RENDERING_MODE1_ALIASED,
                DWRITE_MEASURING_MODE_GDI_NATURAL + 1, DWRITE_GRID_FIT_MODE_ENABLED,
                DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, 0.0f, 0.0f, &analysis);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory3, &run, NULL, DWRITE_RENDERING_MODE1_NATURAL,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f,  0.0f, &analysis);
        ok(hr == S_OK, "Failed to create analysis, hr %#lx.\n", hr);
        IDWriteGlyphRunAnalysis_Release(analysis);

        /* Natural mode, grayscale antialiased. */
        hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory3, &run, NULL, DWRITE_RENDERING_MODE1_NATURAL,
                DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                0.0f,  0.0f, &analysis);
        ok(hr == S_OK, "Failed to create analysis, hr %#lx.\n", hr);

        SetRect(&rect, 0, 1, 0, 1);
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &rect);
        ok(hr == S_OK, "Failed to get texture bounds, hr %#lx.\n", hr);
        ok(IsRectEmpty(&rect), "Expected empty bbox.\n");

        SetRectEmpty(&rect);
        hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect);
        ok(hr == S_OK, "Failed to get texture bounds, hr %#lx.\n", hr);
        ok(!IsRectEmpty(&rect), "Unexpected empty bbox.\n");

        size = (rect.right - rect.left) * (rect.bottom - rect.top);
        bits = malloc(size);

        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect, bits, size);
        ok(hr == S_OK, "Failed to get alpha texture, hr %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            ULONG pixel;

            for (pixel = 0; pixel < size; ++pixel)
            {
                unsigned int samples = (bits[pixel] * 8 + 127) / 255;

                if (bits[pixel] != (samples * 255 + 4) / 8)
                    break;
            }
            ok(pixel == size, "Natural grayscale texture had an unexpected coverage level at pixel %lu.\n", pixel);
        }

        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &rect, bits, size - 1);
        ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &rect, bits, size);
        ok(hr == DWRITE_E_UNSUPPORTEDOPERATION, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &rect, bits, size - 1);
        todo_wine
        ok(hr == DWRITE_E_UNSUPPORTEDOPERATION, "Unexpected hr %#lx.\n", hr);

        free(bits);

        IDWriteGlyphRunAnalysis_Release(analysis);

        test_downsampled_cleartype_analysis(factory3, &run);
        test_sideways_alpha_analysis(factory3);
        test_rectangle_coverage(factory3);
        test_cff_downsampled_origin(factory3);
        test_cff_grayscale_darkening(factory3);

        IDWriteFactory3_Release(factory3);
    }

    IDWriteFontFace_Release(face);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

#define round(x) ((int)floor((x) + 0.5))

struct VDMX_Header
{
    WORD version;
    WORD numRecs;
    WORD numRatios;
};

struct VDMX_Ratio
{
    BYTE bCharSet;
    BYTE xRatio;
    BYTE yStartRatio;
    BYTE yEndRatio;
};

struct VDMX_group
{
    WORD recs;
    BYTE startsz;
    BYTE endsz;
};

struct VDMX_vTable
{
    WORD yPelHeight;
    SHORT yMax;
    SHORT yMin;
};

static const struct VDMX_group *find_vdmx_group(const struct VDMX_Header *hdr)
{
    WORD num_ratios, i, group_offset = 0;
    struct VDMX_Ratio *ratios = (struct VDMX_Ratio*)(hdr + 1);
    BYTE dev_x_ratio = 1, dev_y_ratio = 1;

    num_ratios = GET_BE_WORD(hdr->numRatios);

    for (i = 0; i < num_ratios; i++)
    {
        if (!ratios[i].bCharSet) continue;

        if ((ratios[i].xRatio == 0 && ratios[i].yStartRatio == 0 &&
             ratios[i].yEndRatio == 0) ||
	   (ratios[i].xRatio == dev_x_ratio && ratios[i].yStartRatio <= dev_y_ratio &&
            ratios[i].yEndRatio >= dev_y_ratio))
        {
            group_offset = GET_BE_WORD(*((WORD *)(ratios + num_ratios) + i));
            break;
        }
    }
    if (group_offset)
        return (const struct VDMX_group *)((BYTE *)hdr + group_offset);
    return NULL;
}

static BOOL get_vdmx_size(const struct VDMX_group *group, int emsize, int *a, int *d)
{
    WORD recs, i;
    const struct VDMX_vTable *tables;

    if (!group) return FALSE;

    recs = GET_BE_WORD(group->recs);
    if (emsize < group->startsz || emsize >= group->endsz) return FALSE;

    tables = (const struct VDMX_vTable *)(group + 1);
    for (i = 0; i < recs; i++)
    {
        WORD ppem = GET_BE_WORD(tables[i].yPelHeight);
        if (ppem > emsize)
        {
            /* FIXME: Supposed to interpolate */
            trace("FIXME interpolate %d\n", emsize);
            return FALSE;
        }

        if (ppem == emsize)
        {
            *a = (SHORT)GET_BE_WORD(tables[i].yMax);
            *d = -(SHORT)GET_BE_WORD(tables[i].yMin);
            return TRUE;
        }
    }
    return FALSE;
}

static void test_metrics_cmp(FLOAT emsize, const DWRITE_FONT_METRICS *metrics, const DWRITE_FONT_METRICS1 *expected)
{
    winetest_push_context("Size %.2f", emsize);

    ok(metrics->designUnitsPerEm == expected->designUnitsPerEm, "got %u expect %u.\n",
            metrics->designUnitsPerEm, expected->designUnitsPerEm);
    ok(metrics->ascent == expected->ascent, "a: got %u expect %u.\n", metrics->ascent, expected->ascent);
    ok(metrics->descent == expected->descent, "d: got %u expect %u.\n", metrics->descent, expected->descent);
    ok(metrics->lineGap == expected->lineGap, "lg: got %d expect %d.\n", metrics->lineGap, expected->lineGap);
    ok(metrics->capHeight == expected->capHeight, "capH: got %u expect %u.\n", metrics->capHeight, expected->capHeight);
    ok(metrics->xHeight == expected->xHeight, "xH: got %u expect %u.\n", metrics->xHeight, expected->xHeight);
    ok(metrics->underlinePosition == expected->underlinePosition, "ulP: got %d expect %d.\n",
            metrics->underlinePosition, expected->underlinePosition);
    ok(metrics->underlineThickness == expected->underlineThickness, "ulTh: got %u expect %u.\n",
            metrics->underlineThickness, expected->underlineThickness);
    ok(metrics->strikethroughPosition == expected->strikethroughPosition, "stP: got %d expect %d.\n",
            metrics->strikethroughPosition, expected->strikethroughPosition);
    ok(metrics->strikethroughThickness == expected->strikethroughThickness, "stTh: got %u expect %u.\n",
            metrics->strikethroughThickness, expected->strikethroughThickness);

    winetest_pop_context();
}

static void test_metrics1_cmp(FLOAT emsize, const DWRITE_FONT_METRICS1 *metrics, const DWRITE_FONT_METRICS1 *expected)
{
    winetest_push_context("Size %.2f", emsize);

    ok(metrics->designUnitsPerEm == expected->designUnitsPerEm, "got %u expect %u.\n",
            metrics->designUnitsPerEm, expected->designUnitsPerEm);
    ok(metrics->ascent == expected->ascent, "a: got %u expect %u.\n", metrics->ascent, expected->ascent);
    ok(metrics->descent == expected->descent, "d: got %u expect %u.\n", metrics->descent, expected->descent);
    ok(metrics->lineGap == expected->lineGap, "lg: got %d expect %d.\n", metrics->lineGap, expected->lineGap);
    ok(metrics->capHeight == expected->capHeight, "capH: got %u expect %u.\n", metrics->capHeight, expected->capHeight);
    ok(metrics->xHeight == expected->xHeight, "xH: got %u expect %u.\n", metrics->xHeight, expected->xHeight);
    ok(metrics->underlinePosition == expected->underlinePosition, "ulP: got %d expect %d.\n",
            metrics->underlinePosition, expected->underlinePosition);
    ok(metrics->underlineThickness == expected->underlineThickness, "ulTh: got %u expect %u.\n",
            metrics->underlineThickness, expected->underlineThickness);
    ok(metrics->strikethroughPosition == expected->strikethroughPosition, "stP: got %d expect %d.\n",
            metrics->strikethroughPosition, expected->strikethroughPosition);
    ok(metrics->strikethroughThickness == expected->strikethroughThickness, "stTh: got %u expect %u.\n",
            metrics->strikethroughThickness, expected->strikethroughThickness);
    ok(metrics->glyphBoxLeft == expected->glyphBoxLeft, "box left: got %d expect %d.\n",
            metrics->glyphBoxLeft, expected->glyphBoxLeft);
if (0) { /* this is not consistent */
    ok(metrics->glyphBoxTop == expected->glyphBoxTop, "box top: got %d expect %d.\n",
            metrics->glyphBoxTop, expected->glyphBoxTop);
    ok(metrics->glyphBoxRight == expected->glyphBoxRight, "box right: got %d expect %d.\n",
            metrics->glyphBoxRight, expected->glyphBoxRight);
}
    ok(metrics->glyphBoxBottom == expected->glyphBoxBottom, "box bottom: got %d expect %d.\n",
            metrics->glyphBoxBottom, expected->glyphBoxBottom);
    ok(metrics->subscriptPositionX == expected->subscriptPositionX, "subX: got %d expect %d.\n",
            metrics->subscriptPositionX, expected->subscriptPositionX);
    ok(metrics->subscriptPositionY == expected->subscriptPositionY, "subY: got %d expect %d.\n",
            metrics->subscriptPositionY, expected->subscriptPositionY);
    ok(metrics->subscriptSizeX == expected->subscriptSizeX, "subsizeX: got %d expect %d.\n",
            metrics->subscriptSizeX, expected->subscriptSizeX);
    ok(metrics->subscriptPositionY == expected->subscriptPositionY, "subsizeY: got %d expect %d.\n",
            metrics->subscriptSizeY, expected->subscriptSizeY);
    ok(metrics->superscriptPositionX == expected->superscriptPositionX, "supX: got %d expect %d.\n",
            metrics->superscriptPositionX, expected->superscriptPositionX);
    if (0)
        ok(metrics->superscriptPositionY == expected->superscriptPositionY, "supY: got %d expect %d.\n",
            metrics->superscriptPositionY, expected->superscriptPositionY);
    ok(metrics->superscriptSizeX == expected->superscriptSizeX, "supsizeX: got %d expect %d.\n",
            metrics->superscriptSizeX, expected->superscriptSizeX);
    ok(metrics->superscriptSizeY == expected->superscriptSizeY, "supsizeY: got %d expect %d.\n",
            metrics->superscriptSizeY, expected->superscriptSizeY);
    ok(metrics->hasTypographicMetrics == expected->hasTypographicMetrics, "hastypo: got %d expect %d.\n",
            metrics->hasTypographicMetrics, expected->hasTypographicMetrics);

    winetest_pop_context();
}

struct compatmetrics_test {
    DWRITE_MATRIX m;
    FLOAT ppdip;
    FLOAT emsize;
};

static struct compatmetrics_test compatmetrics_tests[] = {
    { { 0.0, 0.0, 0.0,  1.0, 0.0, 0.0 }, 1.0, 5.0 },
    { { 0.0, 0.0, 0.0, -1.0, 0.0, 0.0 }, 1.0, 5.0 },
    { { 0.0, 0.0, 0.0, -1.0, 0.0, 0.0 }, 2.0, 5.0 },
    { { 0.0, 0.0, 0.0,  3.0, 0.0, 0.0 }, 2.0, 5.0 },
    { { 0.0, 0.0, 0.0, -3.0, 0.0, 0.0 }, 2.0, 5.0 },
    { { 1.0, 0.0, 0.0,  1.0, 0.0, 0.0 }, 2.0, 5.0 },
    { { 1.0, 0.0, 0.0,  1.0, 5.0, 0.0 }, 2.0, 5.0 },
    { { 1.0, 0.0, 0.0,  1.0, 0.0, 5.0 }, 2.0, 5.0 },
};

static void get_expected_metrics(IDWriteFontFace *fontface, struct compatmetrics_test *ptr,
    DWRITE_FONT_METRICS *expected)
{
    HRESULT hr;

    memset(expected, 0, sizeof(*expected));
    hr = IDWriteFontFace_GetGdiCompatibleMetrics(fontface, ptr->ppdip * fabsf(ptr->m.m22) * ptr->emsize, 1.0, NULL, expected);
    ok(hr == S_OK, "got %08lx\n", hr);
}

static void test_gdicompat_metrics(IDWriteFontFace *face)
{
    IDWriteFontFace1 *fontface1 = NULL;
    HRESULT hr;
    DWRITE_FONT_METRICS design_metrics, comp_metrics;
    DWRITE_FONT_METRICS1 design_metrics1, expected;
    FLOAT emsize, scale;
    int ascent, descent;
    const struct VDMX_Header *vdmx;
    UINT32 vdmx_len;
    void *vdmx_ctx;
    BOOL exists;
    const struct VDMX_group *vdmx_group = NULL;
    int i;

    hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace1, (void**)&fontface1);
    if (hr != S_OK)
        win_skip("gdi compatible DWRITE_FONT_METRICS1 are not supported.\n");

    if (fontface1) {
        IDWriteFontFace1_GetMetrics(fontface1, &design_metrics1);
        memcpy(&design_metrics, &design_metrics1, sizeof(design_metrics));
    }
    else
        IDWriteFontFace_GetMetrics(face, &design_metrics);

    hr = IDWriteFontFace_TryGetFontTable(face, MS_VDMX_TAG, (const void **)&vdmx,
                                         &vdmx_len, &vdmx_ctx, &exists);
    if (hr != S_OK || !exists)
        vdmx = NULL;
    else
        vdmx_group = find_vdmx_group(vdmx);

    /* negative emsize */
    memset(&comp_metrics, 0xcc, sizeof(comp_metrics));
    memset(&expected, 0, sizeof(expected));
    hr = IDWriteFontFace_GetGdiCompatibleMetrics(face, -10.0, 1.0, NULL, &comp_metrics);
    ok(hr == E_INVALIDARG, "got %08lx\n", hr);
    test_metrics_cmp(0.0, &comp_metrics, &expected);

    /* zero emsize */
    memset(&comp_metrics, 0xcc, sizeof(comp_metrics));
    memset(&expected, 0, sizeof(expected));
    hr = IDWriteFontFace_GetGdiCompatibleMetrics(face, 0.0, 1.0, NULL, &comp_metrics);
    ok(hr == E_INVALIDARG, "got %08lx\n", hr);
    test_metrics_cmp(0.0, &comp_metrics, &expected);

    /* zero pixels per dip */
    memset(&comp_metrics, 0xcc, sizeof(comp_metrics));
    memset(&expected, 0, sizeof(expected));
    hr = IDWriteFontFace_GetGdiCompatibleMetrics(face, 5.0, 0.0, NULL, &comp_metrics);
    ok(hr == E_INVALIDARG, "got %08lx\n", hr);
    test_metrics_cmp(5.0, &comp_metrics, &expected);

    memset(&comp_metrics, 0xcc, sizeof(comp_metrics));
    hr = IDWriteFontFace_GetGdiCompatibleMetrics(face, 5.0, -1.0, NULL, &comp_metrics);
    ok(hr == E_INVALIDARG, "got %08lx\n", hr);
    test_metrics_cmp(5.0, &comp_metrics, &expected);

    for (i = 0; i < ARRAY_SIZE(compatmetrics_tests); i++) {
        struct compatmetrics_test *ptr = &compatmetrics_tests[i];

        get_expected_metrics(face, ptr, (DWRITE_FONT_METRICS*)&expected);
        hr = IDWriteFontFace_GetGdiCompatibleMetrics(face, ptr->emsize, ptr->ppdip, &ptr->m, &comp_metrics);
        ok(hr == S_OK, "got %08lx\n", hr);
        test_metrics_cmp(ptr->emsize, &comp_metrics, &expected);
    }

    for (emsize = 5; emsize <= design_metrics.designUnitsPerEm; emsize++)
    {
        DWRITE_FONT_METRICS1 comp_metrics1, expected;

        if (fontface1) {
            hr = IDWriteFontFace1_GetGdiCompatibleMetrics(fontface1, emsize, 1.0, NULL, &comp_metrics1);
            ok(hr == S_OK, "got %08lx\n", hr);
        }
        else {
            hr = IDWriteFontFace_GetGdiCompatibleMetrics(face, emsize, 1.0, NULL, &comp_metrics);
            ok(hr == S_OK, "got %08lx\n", hr);
        }

        scale = emsize / design_metrics.designUnitsPerEm;
        if (!get_vdmx_size(vdmx_group, emsize, &ascent, &descent))
        {
            ascent = round(design_metrics.ascent * scale);
            descent = round(design_metrics.descent * scale);
        }

        expected.designUnitsPerEm = design_metrics.designUnitsPerEm;
        expected.ascent = round(ascent / scale );
        expected.descent = round(descent / scale );
        expected.lineGap = round(round(design_metrics.lineGap * scale) / scale);
        expected.capHeight = round(round(design_metrics.capHeight * scale) / scale);
        expected.xHeight = round(round(design_metrics.xHeight * scale) / scale);
        expected.underlinePosition = round(round(design_metrics.underlinePosition * scale) / scale);
        expected.underlineThickness = round(round(design_metrics.underlineThickness * scale) / scale);
        expected.strikethroughPosition = round(round(design_metrics.strikethroughPosition * scale) / scale);
        expected.strikethroughThickness = round(round(design_metrics.strikethroughThickness * scale) / scale);

        if (fontface1) {
            expected.glyphBoxLeft = round(round(design_metrics1.glyphBoxLeft * scale) / scale);

        if (0) { /* those two fail on Tahoma and Win7 */
            expected.glyphBoxTop = round(round(design_metrics1.glyphBoxTop * scale) / scale);
            expected.glyphBoxRight = round(round(design_metrics1.glyphBoxRight * scale) / scale);
        }
            expected.glyphBoxBottom = round(round(design_metrics1.glyphBoxBottom * scale) / scale);
            expected.subscriptPositionX = round(round(design_metrics1.subscriptPositionX * scale) / scale);
            expected.subscriptPositionY = round(round(design_metrics1.subscriptPositionY * scale) / scale);
            expected.subscriptSizeX = round(round(design_metrics1.subscriptSizeX * scale) / scale);
            expected.subscriptSizeY = round(round(design_metrics1.subscriptSizeY * scale) / scale);
            expected.superscriptPositionX = round(round(design_metrics1.superscriptPositionX * scale) / scale);
        if (0) /* this fails for 3 emsizes, Tahoma from [5, 2048] range */ {
            expected.superscriptPositionY = round(round(design_metrics1.superscriptPositionY * scale) / scale);
        }
            expected.superscriptSizeX = round(round(design_metrics1.superscriptSizeX * scale) / scale);
            expected.superscriptSizeY = round(round(design_metrics1.superscriptSizeY * scale) / scale);
            expected.hasTypographicMetrics = design_metrics1.hasTypographicMetrics;

            test_metrics1_cmp(emsize, &comp_metrics1, &expected);
        }
        else
            test_metrics_cmp(emsize, &comp_metrics, &expected);

    }

    if (fontface1)
        IDWriteFontFace1_Release(fontface1);
    if (vdmx) IDWriteFontFace_ReleaseFontTable(face, vdmx_ctx);
}

static void test_GetGdiCompatibleMetrics(void)
{
    IDWriteFactory *factory;
    IDWriteFont *font;
    IDWriteFontFace *fontface;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    font = get_font(factory, L"Tahoma", DWRITE_FONT_STYLE_NORMAL);
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);
    test_gdicompat_metrics(fontface);
    IDWriteFontFace_Release(fontface);

    font = get_font(factory, L"Arial", DWRITE_FONT_STYLE_NORMAL);
    if (!font)
        skip("Skipping tests with Arial\n");
    else
    {
        hr = IDWriteFont_CreateFontFace(font, &fontface);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        IDWriteFont_Release(font);

        test_gdicompat_metrics(fontface);
        IDWriteFontFace_Release(fontface);
    }

    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void get_expected_panose(IDWriteFont1 *font, DWRITE_PANOSE *panose)
{
    const struct tt_os2 *tt_os2;
    IDWriteFontFace *fontface;
    void *os2_context;
    UINT32 size;
    BOOL exists;
    HRESULT hr;

    memset(panose, 0, sizeof(*panose));

    hr = IDWriteFont1_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_OS2_TAG, (const void **)&tt_os2, &size, &os2_context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    if (tt_os2) {
        memcpy(panose, &tt_os2->panose, sizeof(*panose));
        IDWriteFontFace_ReleaseFontTable(fontface, os2_context);
    }

    IDWriteFontFace_Release(fontface);
}

static void test_GetPanose(void)
{
    IDWriteFontCollection *syscollection;
    IDWriteFactory *factory;
    IDWriteFont1 *font1;
    IDWriteFont *font;
    UINT count, i;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();
    font = get_tahoma_instance(factory, DWRITE_FONT_STYLE_NORMAL);

    hr = IDWriteFont_QueryInterface(font, &IID_IDWriteFont1, (void **)&font1);
    IDWriteFont_Release(font);

    if (FAILED(hr)) {
        ref = IDWriteFactory_Release(factory);
        ok(ref == 0, "factory not released, %lu\n", ref);
        win_skip("GetPanose() is not supported.\n");
        return;
    }
    IDWriteFont1_Release(font1);

    hr = IDWriteFactory_GetSystemFontCollection(factory, &syscollection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    count = IDWriteFontCollection_GetFontFamilyCount(syscollection);

    for (i = 0; i < count; i++) {
        DWRITE_PANOSE panose, expected_panose;
        IDWriteLocalizedStrings *names;
        IDWriteFontFace3 *fontface3;
        IDWriteFontFace *fontface;
        IDWriteFontFamily *family;
        IDWriteFont1 *font1;
        IDWriteFont *font;
        WCHAR nameW[256];

        hr = IDWriteFontCollection_GetFontFamily(syscollection, i, &family);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, &font);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFont_QueryInterface(font, &IID_IDWriteFont1, (void **)&font1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        IDWriteFont_Release(font);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        get_enus_string(names, nameW, ARRAY_SIZE(nameW));

        IDWriteLocalizedStrings_Release(names);

        IDWriteFont1_GetPanose(font1, &panose);
        get_expected_panose(font1, &expected_panose);

        winetest_push_context("Font %s", wine_dbgstr_w(nameW));

        ok(panose.values[0] == expected_panose.values[0], "values[0] %#x, expected %#x.\n",
            panose.values[0], expected_panose.values[0]);
        ok(panose.values[1] == expected_panose.values[1], "values[1] %#x, expected %#x.\n",
            panose.values[1], expected_panose.values[1]);
        ok(panose.values[2] == expected_panose.values[2], "values[2] %#x, expected %#x.\n",
            panose.values[2], expected_panose.values[2]);
        ok(panose.values[3] == expected_panose.values[3], "values[3] %#x, expected %#x.\n",
            panose.values[3], expected_panose.values[3]);
        ok(panose.values[4] == expected_panose.values[4], "values[4] %#x, expected %#x.\n",
            panose.values[4], expected_panose.values[4]);
        ok(panose.values[5] == expected_panose.values[5], "values[5] %#x, expected %#x.\n",
            panose.values[5], expected_panose.values[5]);
        ok(panose.values[6] == expected_panose.values[6], "values[6] %#x, expected %#x.\n",
            panose.values[6], expected_panose.values[6]);
        ok(panose.values[7] == expected_panose.values[7], "values[7] %#x, expected %#x.\n",
            panose.values[7], expected_panose.values[7]);
        ok(panose.values[8] == expected_panose.values[8], "values[8] %#x, expected %#x.\n",
            panose.values[8], expected_panose.values[8]);
        ok(panose.values[9] == expected_panose.values[9], "values[9] %#x, expected %#x.\n",
            panose.values[9], expected_panose.values[9]);

        winetest_pop_context();

        hr = IDWriteFont1_CreateFontFace(font1, &fontface);
        ok(hr == S_OK, "Failed to create a font face, %#lx.\n", hr);
        if (IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace3, (void **)&fontface3) == S_OK) {
            ok(!memcmp(&panose, &expected_panose, sizeof(panose)), "%s: Unexpected panose from font face.\n",
                wine_dbgstr_w(nameW));
            IDWriteFontFace3_Release(fontface3);
        }
        IDWriteFontFace_Release(fontface);

        IDWriteFont1_Release(font1);
        IDWriteFontFamily_Release(family);
    }

    IDWriteFontCollection_Release(syscollection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static INT32 get_gdi_font_advance(HDC hdc, FLOAT emsize)
{
    LOGFONTW logfont;
    HFONT hfont;
    BOOL ret;
    ABC abc;

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = (LONG)-emsize;
    logfont.lfWeight = FW_NORMAL;
    logfont.lfQuality = CLEARTYPE_QUALITY;
    lstrcpyW(logfont.lfFaceName, L"Tahoma");

    hfont = CreateFontIndirectW(&logfont);
    SelectObject(hdc, hfont);

    ret = GetCharABCWidthsW(hdc, 'A', 'A', &abc);
    ok(ret, "got %d\n", ret);

    DeleteObject(hfont);

    return abc.abcA + abc.abcB + abc.abcC;
}

static void test_GetGdiCompatibleGlyphAdvances(void)
{
    IDWriteFontFace1 *fontface1;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFont *font;
    HRESULT hr;
    HDC hdc;
    UINT32 codepoint;
    UINT16 glyph;
    FLOAT emsize;
    DWRITE_FONT_METRICS1 fm;
    INT32 advance;
    ULONG ref;

    factory = create_factory();
    font = get_tahoma_instance(factory, DWRITE_FONT_STYLE_NORMAL);

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void **)&fontface1);
    IDWriteFontFace_Release(fontface);

    if (hr != S_OK) {
        ref = IDWriteFactory_Release(factory);
        ok(ref == 0, "factory not released, %lu\n", ref);
        win_skip("GetGdiCompatibleGlyphAdvances() is not supported\n");
        return;
    }

    codepoint = 'A';
    glyph = 0;
    hr = IDWriteFontFace1_GetGlyphIndices(fontface1, &codepoint, 1, &glyph);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(glyph > 0, "got %u\n", glyph);

    /* zero emsize */
    advance = 1;
    hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(fontface1, 0.0,
        1.0, NULL, FALSE, FALSE, 1, &glyph, &advance);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(advance == 0, "got %d\n", advance);

    /* negative emsize */
    advance = 1;
    hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(fontface1, -1.0,
        1.0, NULL, FALSE, FALSE, 1, &glyph, &advance);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(advance == 0, "got %d\n", advance);

    /* zero ppdip */
    advance = 1;
    hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(fontface1, 1.0,
        0.0, NULL, FALSE, FALSE, 1, &glyph, &advance);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(advance == 0, "got %d\n", advance);

    /* negative ppdip */
    advance = 1;
    hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(fontface1, 1.0,
        -1.0, NULL, FALSE, FALSE, 1, &glyph, &advance);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(advance == 0, "got %d\n", advance);

    IDWriteFontFace1_GetMetrics(fontface1, &fm);

    hdc = CreateCompatibleDC(0);

    for (emsize = 1.0; emsize <= fm.designUnitsPerEm; emsize += 1.0) {
        INT32 gdi_advance;

        gdi_advance = get_gdi_font_advance(hdc, emsize);
        hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(fontface1, emsize,
            1.0, NULL, FALSE, FALSE, 1, &glyph, &advance);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        /* advance is in design units */
        advance = (int)floorf(emsize * advance / fm.designUnitsPerEm + 0.5f);
        ok((advance - gdi_advance) <= 2, "%.0f: got advance %d, expected %d\n", emsize, advance, gdi_advance);
    }

    DeleteObject(hdc);

    IDWriteFontFace1_Release(fontface1);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static WORD get_gasp_flags(IDWriteFontFace *fontface, FLOAT emsize, FLOAT ppdip, WORD *gasp_version)
{
    WORD num_recs, version;
    const WORD *ptr;
    WORD flags = 0;
    UINT32 size;
    BOOL exists;
    void *ctxt;
    HRESULT hr;

    emsize *= ppdip;

    if (gasp_version) *gasp_version = 0;
    exists = FALSE;
    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_GASP_TAG,
        (const void**)&ptr, &size, &ctxt, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    if (!exists)
        goto done;

    version  = GET_BE_WORD( *ptr++ );
    num_recs = GET_BE_WORD( *ptr++ );
    if (version > 1 || size < (num_recs * 2 + 2) * sizeof(WORD)) {
        ok(0, "unsupported gasp table: ver %d size %d recs %d\n", version, size, num_recs);
        goto done;
    }

    if (gasp_version) *gasp_version = version;
    while (num_recs--)
    {
        flags = GET_BE_WORD( *(ptr + 1) );
        if (emsize <= GET_BE_WORD( *ptr )) break;
        ptr += 2;
    }

done:
    IDWriteFontFace_ReleaseFontTable(fontface, ctxt);
    return flags;
}

#define GASP_GRIDFIT             0x0001
#define GASP_DOGRAY              0x0002
#define GASP_SYMMETRIC_GRIDFIT   0x0004
#define GASP_SYMMETRIC_SMOOTHING 0x0008

static BOOL g_is_vista;
static DWRITE_RENDERING_MODE get_expected_rendering_mode(FLOAT emsize, WORD gasp, WORD gasp_version,
    DWRITE_MEASURING_MODE mode, DWRITE_OUTLINE_THRESHOLD threshold)
{
    static const FLOAT aa_threshold = 100.0f;
    static const FLOAT a_threshold = 350.0f;
    FLOAT v;

    /* outline threshold */
    if (g_is_vista)
        v = mode == DWRITE_MEASURING_MODE_NATURAL ? aa_threshold : a_threshold;
    else
        v = threshold == DWRITE_OUTLINE_THRESHOLD_ANTIALIASED ? aa_threshold : a_threshold;

    if (emsize >= v)
        return DWRITE_RENDERING_MODE_OUTLINE;

    switch (mode)
    {
    case DWRITE_MEASURING_MODE_NATURAL:
        if (gasp_version == 1 && !(gasp & GASP_SYMMETRIC_SMOOTHING))
            return DWRITE_RENDERING_MODE_NATURAL;
        else
            return DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
    case DWRITE_MEASURING_MODE_GDI_CLASSIC:
        return DWRITE_RENDERING_MODE_GDI_CLASSIC;
    case DWRITE_MEASURING_MODE_GDI_NATURAL:
        return DWRITE_RENDERING_MODE_GDI_NATURAL;
    default:
        ;
    }

    /* should be unreachable */
    return DWRITE_RENDERING_MODE_DEFAULT;
}

static DWRITE_GRID_FIT_MODE get_expected_gridfit_mode(FLOAT emsize, WORD gasp, WORD gasp_version,
    DWRITE_MEASURING_MODE mode, DWRITE_OUTLINE_THRESHOLD threshold)
{
    static const FLOAT aa_threshold = 100.0f;
    static const FLOAT a_threshold = 350.0f;
    FLOAT v;

    v = threshold == DWRITE_OUTLINE_THRESHOLD_ANTIALIASED ? aa_threshold : a_threshold;
    if (emsize >= v)
        return DWRITE_GRID_FIT_MODE_DISABLED;

    if (mode == DWRITE_MEASURING_MODE_GDI_CLASSIC || mode == DWRITE_MEASURING_MODE_GDI_NATURAL)
        return DWRITE_GRID_FIT_MODE_ENABLED;

    return !gasp_version || (gasp & GASP_SYMMETRIC_GRIDFIT) ? DWRITE_GRID_FIT_MODE_ENABLED :
            DWRITE_GRID_FIT_MODE_DISABLED;
}

static void check_recommended_outline_dpi(IDWriteFontFace1 *face1, IDWriteFontFace2 *face2, IDWriteFontFace3 *face3)
{
    static const struct
    {
        DWRITE_MATRIX transform;
        float dpi_x, dpi_y, size;
        BOOL sideways;
        DWRITE_OUTLINE_THRESHOLD threshold;
        DWRITE_RENDERING_MODE mode;
        DWRITE_GRID_FIT_MODE gridfit;
    } cases[] =
    {
        {{0.5f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f}, 192.0f, 96.0f, 26.0f, FALSE,
            DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, DWRITE_RENDERING_MODE_GDI_CLASSIC, DWRITE_GRID_FIT_MODE_ENABLED},
        {{2.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f}, 96.0f, 192.0f, 26.0f, TRUE,
            DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, DWRITE_RENDERING_MODE_GDI_CLASSIC, DWRITE_GRID_FIT_MODE_ENABLED},
        {{0.0f, 2.0f, -0.5f, 0.0f, 13.0f, -7.0f}, 192.0f, 96.0f, 98.0f, TRUE,
            DWRITE_OUTLINE_THRESHOLD_ALIASED, DWRITE_RENDERING_MODE_GDI_CLASSIC, DWRITE_GRID_FIT_MODE_ENABLED},
        {{0.5f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f}, 192.0f, 96.0f, 50.0f, FALSE,
            DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, DWRITE_RENDERING_MODE_OUTLINE, DWRITE_GRID_FIT_MODE_DISABLED},
    };
    unsigned int i;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        DWRITE_RENDERING_MODE mode = DWRITE_RENDERING_MODE_DEFAULT;
        DWRITE_RENDERING_MODE1 mode1 = DWRITE_RENDERING_MODE1_DEFAULT;
        DWRITE_GRID_FIT_MODE gridfit = DWRITE_GRID_FIT_MODE_DEFAULT;

        if (face1)
        {
            hr = IDWriteFontFace1_GetRecommendedRenderingMode(face1, cases[i].size, cases[i].dpi_x, cases[i].dpi_y,
                    &cases[i].transform, cases[i].sideways, cases[i].threshold, DWRITE_MEASURING_MODE_GDI_CLASSIC, &mode);
            ok(hr == S_OK, "Reading outline DPI face1 mode %u returned %#lx.\n", i, hr);
            ok(mode == cases[i].mode, "Outline DPI face1 mode %u was %u, expected %u.\n", i, mode, cases[i].mode);
        }

        if (face2)
        {
            hr = IDWriteFontFace2_GetRecommendedRenderingMode(face2, cases[i].size, cases[i].dpi_x, cases[i].dpi_y,
                    &cases[i].transform, cases[i].sideways, cases[i].threshold, DWRITE_MEASURING_MODE_GDI_CLASSIC,
                    NULL, &mode, &gridfit);
            ok(hr == S_OK, "Reading outline DPI face2 mode %u returned %#lx.\n", i, hr);
            ok(mode == cases[i].mode, "Outline DPI face2 mode %u was %u, expected %u.\n", i, mode, cases[i].mode);
            ok(gridfit == cases[i].gridfit, "Outline DPI face2 grid fit %u was %u, expected %u.\n", i, gridfit, cases[i].gridfit);
        }

        if (face3)
        {
            hr = IDWriteFontFace3_GetRecommendedRenderingMode(face3, cases[i].size, cases[i].dpi_x, cases[i].dpi_y,
                    &cases[i].transform, cases[i].sideways, cases[i].threshold, DWRITE_MEASURING_MODE_GDI_CLASSIC,
                    NULL, &mode1, &gridfit);
            ok(hr == S_OK, "Reading outline DPI face3 mode %u returned %#lx.\n", i, hr);
            ok(mode1 == (DWRITE_RENDERING_MODE1)cases[i].mode,
                    "Outline DPI face3 mode %u was %u, expected %u.\n", i, mode1, cases[i].mode);
            ok(gridfit == cases[i].gridfit, "Outline DPI face3 grid fit %u was %u, expected %u.\n", i, gridfit, cases[i].gridfit);
        }
    }
}

struct recommendedmode_test
{
    DWRITE_MEASURING_MODE measuring;
    DWRITE_OUTLINE_THRESHOLD threshold;
};

static const struct recommendedmode_test recmode_tests[] = {
    { DWRITE_MEASURING_MODE_NATURAL,     DWRITE_OUTLINE_THRESHOLD_ANTIALIASED },
    { DWRITE_MEASURING_MODE_GDI_CLASSIC, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED },
    { DWRITE_MEASURING_MODE_GDI_NATURAL, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED },
};

static const struct recommendedmode_test recmode_tests1[] = {
    { DWRITE_MEASURING_MODE_NATURAL,     DWRITE_OUTLINE_THRESHOLD_ANTIALIASED },
    { DWRITE_MEASURING_MODE_GDI_CLASSIC, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED },
    { DWRITE_MEASURING_MODE_GDI_NATURAL, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED },
    { DWRITE_MEASURING_MODE_NATURAL,     DWRITE_OUTLINE_THRESHOLD_ALIASED },
    { DWRITE_MEASURING_MODE_GDI_CLASSIC, DWRITE_OUTLINE_THRESHOLD_ALIASED },
    { DWRITE_MEASURING_MODE_GDI_NATURAL, DWRITE_OUTLINE_THRESHOLD_ALIASED },
};

static UINT32 truncated_font_size;

static HRESULT WINAPI truncatedfontfileloader_CreateStreamFromKey(IDWriteFontFileLoader *iface, const void *ref_key,
    UINT32 key_size, IDWriteFontFileStream **stream)
{
    HGLOBAL mem = LoadResource(GetModuleHandleA(NULL), *(HRSRC *)ref_key);

    ok(mem != NULL, "Failed to load font resource.\n");
    if (!mem)
        return E_FAIL;
    return create_fontdatastream(LockResource(mem), truncated_font_size, stream);
}

static const struct IDWriteFontFileLoaderVtbl truncatedfontfileloadervtbl =
{
    resourcefontfileloader_QueryInterface,
    resourcefontfileloader_AddRef,
    resourcefontfileloader_Release,
    truncatedfontfileloader_CreateStreamFromKey
};

static IDWriteFontFileLoader truncatedloader = { &truncatedfontfileloadervtbl };

static void test_unreadable_font_table(void)
{
    IDWriteRenderingParams *params;
    DWRITE_RENDERING_MODE mode;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    const BYTE *font_data;
    const void *data;
    UINT32 size, i;
    void *context;
    BOOL exists;
    HRSRC font;
    HRESULT hr;

    font = FindResourceA(GetModuleHandleA(NULL), (LPCSTR)MAKEINTRESOURCE(1), (LPCSTR)RT_RCDATA);
    ok(font != NULL, "Failed to find font resource.\n");
    font_data = LockResource(LoadResource(GetModuleHandleA(NULL), font));

    truncated_font_size = 0;
    for (i = 0; i < GET_BE_WORD(*(const WORD *)(font_data + 4)); ++i)
    {
        const BYTE *record = font_data + 12 + 16 * i;

        if (*(const DWORD *)record == MS_GASP_TAG)
            truncated_font_size = GET_BE_DWORD(*(const DWORD *)(record + 8)) + GET_BE_DWORD(*(const DWORD *)(record + 12)) - 1;
    }
    ok(truncated_font_size != 0, "Test font has no gasp table.\n");

    factory = create_factory();
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &truncatedloader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &font, sizeof(font), &truncatedloader, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0,
        DWRITE_FONT_SIMULATIONS_NONE, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    exists = TRUE;
    size = 1;
    data = (void *)0xdeadbeef;
    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_GASP_TAG, &data, &size, &context, &exists);
    ok(hr == DWRITE_E_FILEFORMAT, "Unexpected hr %#lx.\n", hr);
    ok(!exists, "Unexpected table presence.\n");
    ok(size == 0, "Unexpected table size %u.\n", size);
    ok(data == NULL, "Unexpected table data %p.\n", data);
    if (SUCCEEDED(hr) && exists)
        IDWriteFontFace_ReleaseFontTable(fontface, context);

    hr = IDWriteFactory_CreateCustomRenderingParams(factory, 2.2f, 1.0f, 0.0f, DWRITE_PIXEL_GEOMETRY_FLAT,
        DWRITE_RENDERING_MODE_DEFAULT, &params);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    mode = 10;
    hr = IDWriteFontFace_GetRecommendedRenderingMode(fontface, 10.0f, 1.0f, DWRITE_MEASURING_MODE_NATURAL, params, &mode);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(mode != 10, "Rendering mode was not set.\n");

    IDWriteRenderingParams_Release(params);
    IDWriteFontFace_Release(fontface);
    IDWriteFontFile_Release(file);
    hr = IDWriteFactory_UnregisterFontFileLoader(factory, &truncatedloader);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFactory_Release(factory);
}

static void test_GetRecommendedRenderingMode(void)
{
    IDWriteRenderingParams *params;
    IDWriteFontFace3 *fontface3;
    IDWriteFontFace2 *fontface2;
    IDWriteFontFace1 *fontface1;
    IDWriteFontFace  *fontface;
    DWRITE_RENDERING_MODE mode;
    IDWriteFactory *factory;
    FLOAT emsize;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();
    fontface = create_fontface(factory);

    fontface1 = NULL;
    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
    if (hr != S_OK)
        win_skip("IDWriteFontFace1::GetRecommendedRenderingMode() is not supported.\n");

    fontface2 = NULL;
    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace2, (void**)&fontface2);
    if (hr != S_OK)
        win_skip("IDWriteFontFace2::GetRecommendedRenderingMode() is not supported.\n");

    fontface3 = NULL;
    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace3, (void**)&fontface3);
    if (hr != S_OK)
        win_skip("IDWriteFontFace3::GetRecommendedRenderingMode() is not supported.\n");

    if (0) /* crashes on native */
        hr = IDWriteFontFace_GetRecommendedRenderingMode(fontface, 3.0, 1.0,
            DWRITE_MEASURING_MODE_GDI_CLASSIC, NULL, NULL);

    mode = 10;
    hr = IDWriteFontFace_GetRecommendedRenderingMode(fontface, 3.0, 1.0,
        DWRITE_MEASURING_MODE_GDI_CLASSIC, NULL, &mode);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(mode == DWRITE_RENDERING_MODE_DEFAULT, "got %d\n", mode);

    hr = IDWriteFactory_CreateRenderingParams(factory, &params);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* detect old dwrite version, that is using higher threshold value */
    g_is_vista = fontface1 == NULL;

    for (emsize = 1.0; emsize < 500.0; emsize += 1.0)
    {
        DWRITE_RENDERING_MODE expected;
        unsigned int i;
        FLOAT ppdip;
        WORD gasp, gasp_version;

        winetest_push_context("Size %.2f", emsize);

        for (i = 0; i < ARRAY_SIZE(recmode_tests); ++i)
        {
            winetest_push_context("%u", i);

            ppdip = 1.0f;
            mode = 10;
            gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
            expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests[i].measuring, recmode_tests[i].threshold);
            hr = IDWriteFontFace_GetRecommendedRenderingMode(fontface, emsize, ppdip, recmode_tests[i].measuring, params, &mode);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(mode == expected, "got %d, ppdip %f, flags 0x%04x, expected %d.\n", mode, ppdip, gasp, expected);

            /* some ppdip variants */
            ppdip = 0.5f;
            mode = 10;
            gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
            expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests[i].measuring, recmode_tests[i].threshold);
            hr = IDWriteFontFace_GetRecommendedRenderingMode(fontface, emsize, ppdip, recmode_tests[i].measuring, params, &mode);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(mode == expected, "got %d, ppdip %f, flags 0x%04x, expected %d.\n", mode, ppdip, gasp, expected);

            /* Only test larger sizes to workaround Win7 differences, where unscaled natural emsize threshold is used;
               Win8 and Win10 handle this as expected. */
            if (emsize > 20.0f)
            {
                ppdip = 1.5f;
                mode = 10;
                gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
                expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests[i].measuring, recmode_tests[i].threshold);
                hr = IDWriteFontFace_GetRecommendedRenderingMode(fontface, emsize, ppdip, recmode_tests[i].measuring, params, &mode);
                ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                ok(mode == expected, "got %d, ppdip %f, flags 0x%04x, expected %d.\n", mode, ppdip, gasp, expected);

                ppdip = 2.0f;
                mode = 10;
                gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
                expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests[i].measuring, recmode_tests[i].threshold);
                hr = IDWriteFontFace_GetRecommendedRenderingMode(fontface, emsize, ppdip, recmode_tests[i].measuring, params, &mode);
                ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                ok(mode == expected, "got %d, ppdip %f, flags 0x%04x, expected %d.\n", mode, ppdip, gasp, expected);
            }

            winetest_pop_context();
        }

        /* IDWriteFontFace1 offers another variant of this method */
        if (fontface1)
        {
            for (i = 0; i < ARRAY_SIZE(recmode_tests1); ++i)
            {
                FLOAT dpi;

                winetest_push_context("%u", i);

                ppdip = 1.0f;
                dpi = 96.0f * ppdip;
                mode = 10;
                gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
                expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                hr = IDWriteFontFace1_GetRecommendedRenderingMode(fontface1, emsize, dpi, dpi,
                    NULL, FALSE, recmode_tests1[i].threshold, recmode_tests1[i].measuring, &mode);
                ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                ok(mode == expected, "got %d, dpi %f, flags 0x%04x, expected %d.\n", mode, dpi, gasp, expected);

                /* Only test larger sizes to workaround Win7 differences, where unscaled natural emsize threshold is used;
                   Win8 and Win10 handle this as expected. */
                if (emsize > 20.0f)
                {
                    ppdip = 2.0f;
                    dpi = 96.0f * ppdip;
                    mode = 10;
                    gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
                    expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                    hr = IDWriteFontFace1_GetRecommendedRenderingMode(fontface1, emsize, dpi, dpi,
                        NULL, FALSE, recmode_tests1[i].threshold, recmode_tests1[i].measuring, &mode);
                    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                    ok(mode == expected, "got %d, dpi %f, flags 0x%04x, expected %d.\n", mode, dpi, gasp, expected);

                    ppdip = 0.5f;
                    dpi = 96.0f * ppdip;
                    mode = 10;
                    gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
                    expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                    hr = IDWriteFontFace1_GetRecommendedRenderingMode(fontface1, emsize, dpi, dpi,
                        NULL, FALSE, recmode_tests1[i].threshold, recmode_tests1[i].measuring, &mode);
                    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                    ok(mode == expected, "got %d, dpi %f, flags 0x%04x, expected %d.\n", mode, dpi, gasp, expected);

                    /* try different dpis for X and Y direction */
                    ppdip = 1.0f;
                    dpi = 96.0f * ppdip;
                    mode = 10;
                    gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
                    expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                    hr = IDWriteFontFace1_GetRecommendedRenderingMode(fontface1, emsize, dpi * 0.5f, dpi,
                        NULL, FALSE, recmode_tests1[i].threshold, recmode_tests1[i].measuring, &mode);
                    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                    ok(mode == expected, "got %d, dpi %f, flags 0x%04x, expected %d.\n", mode, dpi, gasp, expected);

                    ppdip = 1.0f;
                    dpi = 96.0f * ppdip;
                    mode = 10;
                    gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
                    expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                    hr = IDWriteFontFace1_GetRecommendedRenderingMode(fontface1, emsize, dpi, dpi * 0.5f,
                        NULL, FALSE, recmode_tests1[i].threshold, recmode_tests1[i].measuring, &mode);
                    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                    ok(mode == expected, "got %d, dpi %f, flags 0x%04x, expected %d.\n", mode, dpi, gasp, expected);

                    ppdip = 2.0f;
                    dpi = 96.0f * ppdip;
                    mode = 10;
                    gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
                    expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                    hr = IDWriteFontFace1_GetRecommendedRenderingMode(fontface1, emsize, dpi * 0.5f, dpi,
                        NULL, FALSE, recmode_tests1[i].threshold, recmode_tests1[i].measuring, &mode);
                    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                    ok(mode == expected, "got %d, dpi %f, flags 0x%04x, expected %d.\n", mode, dpi, gasp, expected);

                    ppdip = 2.0f;
                    dpi = 96.0f * ppdip;
                    mode = 10;
                    gasp = get_gasp_flags(fontface, floorf(emsize * ppdip + 0.5f), 1.0f, &gasp_version);
                    expected = get_expected_rendering_mode(emsize * ppdip, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                    hr = IDWriteFontFace1_GetRecommendedRenderingMode(fontface1, emsize, dpi, dpi * 0.5f,
                        NULL, FALSE, recmode_tests1[i].threshold, recmode_tests1[i].measuring, &mode);
                    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                    ok(mode == expected, "got %d, dpi %f, flags 0x%04x, expected %d.\n", mode, dpi, gasp, expected);
                }

                winetest_pop_context();
            }
        }

        /* IDWriteFontFace2 - another one */
        if (fontface2) {
            DWRITE_GRID_FIT_MODE gridfit, expected_gridfit;

            gasp = get_gasp_flags(fontface, emsize, 1.0f, &gasp_version);
            for (i = 0; i < ARRAY_SIZE(recmode_tests1); ++i)
            {
                winetest_push_context("%u", i);

                mode = 10;
                expected = get_expected_rendering_mode(emsize, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                expected_gridfit = get_expected_gridfit_mode(emsize, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                hr = IDWriteFontFace2_GetRecommendedRenderingMode(fontface2, emsize, 96.0f, 96.0f,
                    NULL, FALSE, recmode_tests1[i].threshold, recmode_tests1[i].measuring, params, &mode, &gridfit);
                ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                ok(mode == expected, "got %d, flags 0x%04x, expected %d.\n", mode, gasp, expected);
                ok(gridfit == expected_gridfit, "gridfit: got %d, flags 0x%04x, expected %d.\n", gridfit, gasp, expected_gridfit);

                winetest_pop_context();
            }
        }

        /* IDWriteFontFace3 - and another one */
        if (fontface3) {
            DWRITE_GRID_FIT_MODE gridfit, expected_gridfit;
            DWRITE_RENDERING_MODE1 mode1;
            unsigned int expected1;

            gasp = get_gasp_flags(fontface, emsize, 1.0f, &gasp_version);
            for (i = 0; i < ARRAY_SIZE(recmode_tests1); ++i)
            {
                winetest_push_context("%u", i);

                mode1 = 10;
                expected1 = get_expected_rendering_mode(emsize, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                expected_gridfit = get_expected_gridfit_mode(emsize, gasp, gasp_version, recmode_tests1[i].measuring, recmode_tests1[i].threshold);
                hr = IDWriteFontFace3_GetRecommendedRenderingMode(fontface3, emsize, 96.0f, 96.0f,
                    NULL, FALSE, recmode_tests1[i].threshold, recmode_tests1[i].measuring, params, &mode1, &gridfit);
                ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
                ok(mode1 == expected1, "got %d, flags 0x%04x, expected %d.\n", mode1, gasp, expected1);
                ok(gridfit == expected_gridfit, "gridfit: got %d, flags 0x%04x, expected %d.\n", gridfit, gasp, expected_gridfit);

                winetest_pop_context();
            }
        }

        winetest_pop_context();
    }

    IDWriteRenderingParams_Release(params);

    /* test how parameters override returned modes */
    hr = IDWriteFactory_CreateCustomRenderingParams(factory, 1.0, 0.0, 0.0, DWRITE_PIXEL_GEOMETRY_FLAT,
        DWRITE_RENDERING_MODE_GDI_CLASSIC, &params);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    mode = 10;
    hr = IDWriteFontFace_GetRecommendedRenderingMode(fontface, 500.0, 1.0, DWRITE_MEASURING_MODE_NATURAL, params, &mode);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(mode == DWRITE_RENDERING_MODE_GDI_CLASSIC, "got %d\n", mode);

    IDWriteRenderingParams_Release(params);

    if (fontface2) {
        IDWriteRenderingParams2 *params2;
        IDWriteFactory2 *factory2;
        DWRITE_GRID_FIT_MODE gridfit;

        hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory2, (void**)&factory2);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFactory2_CreateCustomRenderingParams(factory2, 1.0, 0.0, 0.0, 0.5, DWRITE_PIXEL_GEOMETRY_FLAT,
            DWRITE_RENDERING_MODE_OUTLINE, DWRITE_GRID_FIT_MODE_ENABLED, &params2);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        gridfit = IDWriteRenderingParams2_GetGridFitMode(params2);
        ok(gridfit == DWRITE_GRID_FIT_MODE_ENABLED, "Factory2 custom grid-fit was %u, expected enabled.\n", gridfit);

        mode = 10;
        gridfit = 10;
        hr = IDWriteFontFace2_GetRecommendedRenderingMode(fontface2, 5.0, 96.0, 96.0,
            NULL, FALSE, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, DWRITE_MEASURING_MODE_GDI_CLASSIC,
            NULL, &mode, &gridfit);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(mode == DWRITE_RENDERING_MODE_GDI_CLASSIC, "got %d\n", mode);
        ok(gridfit == DWRITE_GRID_FIT_MODE_ENABLED, "got %d\n", gridfit);

        mode = 10;
        gridfit = 10;
        hr = IDWriteFontFace2_GetRecommendedRenderingMode(fontface2, 5.0, 96.0, 96.0,
            NULL, FALSE, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, DWRITE_MEASURING_MODE_GDI_CLASSIC,
            (IDWriteRenderingParams*)params2, &mode, &gridfit);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(mode == DWRITE_RENDERING_MODE_OUTLINE, "got %d\n", mode);
        ok(gridfit == DWRITE_GRID_FIT_MODE_ENABLED, "got %d\n", gridfit);

        IDWriteRenderingParams2_Release(params2);
        IDWriteFactory2_Release(factory2);
    }

    if (fontface3) {
        IDWriteRenderingParams3 *params3;
        IDWriteRenderingParams2 *params2;
        IDWriteRenderingParams *params;
        IDWriteFactory3 *factory3;
        DWRITE_GRID_FIT_MODE gridfit;
        DWRITE_RENDERING_MODE1 mode1;

        hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory3, (void**)&factory3);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFactory3_CreateCustomRenderingParams(factory3, 1.0f, 0.0f, 0.0f, 0.5f, DWRITE_PIXEL_GEOMETRY_FLAT,
            DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED, DWRITE_GRID_FIT_MODE_ENABLED, &params3);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        mode1 = IDWriteRenderingParams3_GetRenderingMode1(params3);
        ok(mode1 == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED, "got %d\n", mode1);

        mode = IDWriteRenderingParams3_GetRenderingMode(params3);
        ok(mode == DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, "got %d\n", mode);

        hr = IDWriteRenderingParams3_QueryInterface(params3, &IID_IDWriteRenderingParams, (void**)&params);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(params == (IDWriteRenderingParams*)params3, "got %p, %p\n", params3, params);
        mode = IDWriteRenderingParams_GetRenderingMode(params);
        ok(mode == DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, "got %d\n", mode);
        IDWriteRenderingParams_Release(params);

        hr = IDWriteRenderingParams3_QueryInterface(params3, &IID_IDWriteRenderingParams2, (void**)&params2);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(params2 == (IDWriteRenderingParams2*)params3, "got %p, %p\n", params3, params2);
        mode = IDWriteRenderingParams2_GetRenderingMode(params2);
        ok(mode == DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, "got %d\n", mode);
        IDWriteRenderingParams2_Release(params2);

        mode = 10;
        gridfit = 10;
        hr = IDWriteFontFace2_GetRecommendedRenderingMode(fontface2, 5.0f, 96.0f, 96.0f,
            NULL, FALSE, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, DWRITE_MEASURING_MODE_GDI_CLASSIC,
            NULL, &mode, &gridfit);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(mode == DWRITE_RENDERING_MODE_GDI_CLASSIC, "got %d\n", mode);
        ok(gridfit == DWRITE_GRID_FIT_MODE_ENABLED, "got %d\n", gridfit);

        mode = 10;
        gridfit = 10;
        hr = IDWriteFontFace2_GetRecommendedRenderingMode(fontface2, 5.0f, 96.0f, 96.0f,
            NULL, FALSE, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, DWRITE_MEASURING_MODE_GDI_CLASSIC,
            (IDWriteRenderingParams*)params3, &mode, &gridfit);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(mode == DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, "got %d\n", mode);
        ok(gridfit == DWRITE_GRID_FIT_MODE_ENABLED, "got %d\n", gridfit);

        IDWriteRenderingParams3_Release(params3);
        IDWriteFactory3_Release(factory3);
    }

    check_recommended_outline_dpi(fontface1, fontface2, fontface3);
    if (fontface3)
        IDWriteFontFace3_Release(fontface3);
    if (fontface2)
        IDWriteFontFace2_Release(fontface2);
    if (fontface1)
        IDWriteFontFace1_Release(fontface1);
    IDWriteFontFace_Release(fontface);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static inline BOOL float_eq(FLOAT left, FLOAT right)
{
    int x = *(int *)&left;
    int y = *(int *)&right;

    if (x < 0)
        x = INT_MIN - x;
    if (y < 0)
        y = INT_MIN - y;

    return abs(x - y) <= 8;
}

static void test_grayscale_alpha_blend(IDWriteFactory *factory, const DWRITE_GLYPH_RUN *run)
{
    static const DWRITE_RENDERING_MODE1 modes[] =
    {
        DWRITE_RENDERING_MODE1_ALIASED,
        DWRITE_RENDERING_MODE1_GDI_CLASSIC,
        DWRITE_RENDERING_MODE1_GDI_NATURAL,
        DWRITE_RENDERING_MODE1_NATURAL,
        DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
    };
    static const struct
    {
        float gamma, contrast, grayscale, level;
    } settings[] =
    {
        {1.5f, 0.25f, 0.75f, 0.5f},
        {2.0f, 0.5f, 0.125f, 1.0f},
    };
    IDWriteRenderingParams3 *params;
    IDWriteGlyphRunAnalysis *analysis;
    IDWriteFactory3 *factory3;
    unsigned int i, j;
    float gamma, contrast, level, expected;
    HRESULT hr;

    hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory3, (void **)&factory3);
    if (FAILED(hr))
    {
        win_skip("Factory3 is unavailable.\n");
        return;
    }

    for (i = 0; i < ARRAY_SIZE(settings); ++i)
    {
        hr = IDWriteFactory3_CreateCustomRenderingParams(factory3, settings[i].gamma, settings[i].contrast,
                settings[i].grayscale, settings[i].level, DWRITE_PIXEL_GEOMETRY_RGB, DWRITE_RENDERING_MODE1_DEFAULT,
                DWRITE_GRID_FIT_MODE_DEFAULT, &params);
        ok(hr == S_OK, "Grayscale rendering parameters %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        for (j = 0; j < ARRAY_SIZE(modes); ++j)
        {
            hr = IDWriteFactory3_CreateGlyphRunAnalysis(factory3, run, NULL, modes[j], DWRITE_MEASURING_MODE_NATURAL,
                    DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, 0.0f, 0.0f, &analysis);
            ok(hr == S_OK, "Grayscale analysis for mode %u returned %#lx.\n", modes[j], hr);
            if (FAILED(hr)) continue;
            gamma = contrast = level = -1.0f;
            hr = IDWriteGlyphRunAnalysis_GetAlphaBlendParams(analysis, (IDWriteRenderingParams *)params,
                    &gamma, &contrast, &level);
            ok(hr == S_OK, "Grayscale blend for mode %u returned %#lx.\n", modes[j], hr);
            expected = modes[j] == DWRITE_RENDERING_MODE1_ALIASED ? settings[i].contrast : settings[i].grayscale;
            ok(gamma == settings[i].gamma, "Grayscale gamma for mode %u was %.8g, expected %.8g.\n",
                    modes[j], gamma, settings[i].gamma);
            ok(contrast == expected, "Grayscale contrast for mode %u was %.8g, expected %.8g.\n",
                    modes[j], contrast, expected);
            ok(level == 0.0f, "Grayscale ClearType level for mode %u was %.8g.\n", modes[j], level);
            IDWriteGlyphRunAnalysis_Release(analysis);
        }
        IDWriteRenderingParams3_Release(params);
    }
    IDWriteFactory3_Release(factory3);
}

static void test_GetAlphaBlendParams(void)
{
    static const DWRITE_RENDERING_MODE rendermodes[] = {
        DWRITE_RENDERING_MODE_ALIASED,
        DWRITE_RENDERING_MODE_GDI_CLASSIC,
        DWRITE_RENDERING_MODE_GDI_NATURAL,
        DWRITE_RENDERING_MODE_NATURAL,
        DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
    };

    IDWriteGlyphRunAnalysis *analysis;
    FLOAT gamma, contrast, ctlevel;
    IDWriteRenderingParams *params;
    DWRITE_GLYPH_METRICS metrics;
    DWRITE_GLYPH_OFFSET offset;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    DWRITE_GLYPH_RUN run;
    FLOAT advance, expected_gdi_gamma;
    UINT value = 0;
    UINT16 glyph;
    UINT32 ch, i;
    HRESULT hr;
    ULONG ref;
    BOOL ret;

    factory = create_factory();
    fontface = create_fontface(factory);

    ch = 'A';
    glyph = 0;
    hr = IDWriteFontFace_GetGlyphIndices(fontface, &ch, 1, &glyph);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(glyph > 0, "got %u\n", glyph);

    hr = IDWriteFontFace_GetDesignGlyphMetrics(fontface, &glyph, 1, &metrics, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    advance = metrics.advanceWidth;

    offset.advanceOffset = 0.0;
    offset.ascenderOffset = 0.0;

    run.fontFace = fontface;
    run.fontEmSize = 24.0;
    run.glyphCount = 1;
    run.glyphIndices = &glyph;
    run.glyphAdvances = &advance;
    run.glyphOffsets = &offset;
    run.isSideways = FALSE;
    run.bidiLevel = 0;

    hr = IDWriteFactory_CreateCustomRenderingParams(factory, 0.9, 0.3, 0.1, DWRITE_PIXEL_GEOMETRY_RGB,
        DWRITE_RENDERING_MODE_DEFAULT, &params);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    value = 0;
    ret = SystemParametersInfoW(SPI_GETFONTSMOOTHINGCONTRAST, 0, &value, 0);
    ok(ret, "got %d\n", ret);
    expected_gdi_gamma = (FLOAT)(value / 1000.0);

    for (i = 0; i < ARRAY_SIZE(rendermodes); i++) {
        hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
            rendermodes[i], DWRITE_MEASURING_MODE_NATURAL,
            0.0, 0.0, &analysis);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        gamma = contrast = ctlevel = -1.0;
        hr = IDWriteGlyphRunAnalysis_GetAlphaBlendParams(analysis, NULL, &gamma, &contrast, &ctlevel);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
        ok(gamma == -1.0, "got %.2f\n", gamma);
        ok(contrast == -1.0, "got %.2f\n", contrast);
        ok(ctlevel == -1.0, "got %.2f\n", ctlevel);

        gamma = contrast = ctlevel = -1.0;
        hr = IDWriteGlyphRunAnalysis_GetAlphaBlendParams(analysis, params, &gamma, &contrast, &ctlevel);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        if (rendermodes[i] == DWRITE_RENDERING_MODE_GDI_CLASSIC || rendermodes[i] == DWRITE_RENDERING_MODE_GDI_NATURAL) {
            ok(float_eq(gamma, expected_gdi_gamma), "got %.2f, expected %.2f\n", gamma, expected_gdi_gamma);
            ok(contrast == 0.0f, "got %.2f\n", contrast);
            ok(ctlevel == 1.0f, "got %.2f\n", ctlevel);
        }
        else {
            ok(gamma == 0.9f, "got %.2f\n", gamma);
            ok(contrast == 0.3f, "got %.2f\n", contrast);
            ok(ctlevel == 0.1f, "got %.2f\n", ctlevel);
        }

        IDWriteGlyphRunAnalysis_Release(analysis);
    }

    IDWriteRenderingParams_Release(params);
    test_grayscale_alpha_blend(factory, &run);
    IDWriteFontFace_Release(fontface);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_empty_alpha_texture(IDWriteGlyphRunAnalysis *analysis, DWRITE_TEXTURE_TYPE type)
{
    const RECT empty[] = {{11, 12, 11, 13}, {11, 12, 15, 12}, {11, 12, 11, 12}};
    BYTE texture[16], sentinel[16];
    unsigned int i;
    HRESULT hr;

    memset(sentinel, 0xcf, sizeof(sentinel));
    for (i = 0; i < ARRAY_SIZE(empty); ++i)
    {
        memcpy(texture, sentinel, sizeof(texture));
        hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, type, &empty[i], texture, sizeof(texture));
        ok(hr == E_INVALIDARG, "Empty alpha texture %u, type %u returned %#lx.\n", i, type, hr);
        ok(!memcmp(texture, sentinel, sizeof(texture)), "Empty alpha texture %u, type %u changed the buffer.\n", i, type);
    }
}

static void test_CreateAlphaTexture(void)
{
    static const BYTE zeros[1024];
    const BOOL allow_unsupported_alias = !is_reactos() && broken(TRUE);
    IDWriteGlyphRunAnalysis *analysis;
    DWRITE_GLYPH_METRICS metrics;
    DWRITE_GLYPH_OFFSET offset;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    DWRITE_GLYPH_RUN run;
    UINT32 ch, size;
    BYTE buff[1024];
    RECT bounds, r;
    FLOAT advance;
    UINT16 glyph;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();
    fontface = create_fontface(factory);

    ch = 'A';
    glyph = 0;
    hr = IDWriteFontFace_GetGlyphIndices(fontface, &ch, 1, &glyph);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(glyph > 0, "got %u\n", glyph);

    hr = IDWriteFontFace_GetDesignGlyphMetrics(fontface, &glyph, 1, &metrics, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    advance = metrics.advanceWidth;

    offset.advanceOffset = 0.0;
    offset.ascenderOffset = 0.0;

    run.fontFace = fontface;
    run.fontEmSize = 24.0;
    run.glyphCount = 1;
    run.glyphIndices = &glyph;
    run.glyphAdvances = &advance;
    run.glyphOffsets = &offset;
    run.isSideways = FALSE;
    run.bidiLevel = 0;

    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_NATURAL, DWRITE_MEASURING_MODE_NATURAL,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    SetRectEmpty(&bounds);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!IsRectEmpty(&bounds), "got empty rect\n");
    size = (bounds.right - bounds.left)*(bounds.bottom - bounds.top)*3;
    ok(sizeof(buff) >= size, "required %u\n", size);

    /* invalid type value */
    memset(buff, 0xcf, sizeof(buff));
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1+1, &bounds, buff, sizeof(buff));
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0xcf, "got %1x\n", buff[0]);

    memset(buff, 0xcf, sizeof(buff));
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &bounds, buff, 2);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0xcf, "got %1x\n", buff[0]);

    memset(buff, 0xcf, sizeof(buff));
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &bounds, buff, sizeof(buff));
    ok(hr == S_OK || (allow_unsupported_alias && hr == DWRITE_E_UNSUPPORTEDOPERATION), "Unexpected hr %#lx.\n", hr);
    ok(!memcmp(buff, zeros, sizeof(buff)) || (allow_unsupported_alias && hr == DWRITE_E_UNSUPPORTEDOPERATION && buff[0] == 0xcf),
            "Aliased request did not clear the supplied buffer.\n");

    memset(buff, 0xcf, sizeof(buff));
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &bounds, buff, size / 3);
    ok(hr == S_OK || (allow_unsupported_alias && hr == DWRITE_E_UNSUPPORTEDOPERATION), "Unexpected hr %#lx.\n", hr);
    ok(!memcmp(buff, zeros, size / 3) || (allow_unsupported_alias && hr == DWRITE_E_UNSUPPORTEDOPERATION && buff[0] == 0xcf),
            "Aliased request did not clear the required bytes.\n");
    ok(buff[size / 3] == 0xcf, "Aliased request modified the byte after the supplied range.\n");

    memset(buff, 0xcf, sizeof(buff));
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds, buff, size-1);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0xcf, "got %1x\n", buff[0]);

    test_empty_alpha_texture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1);
    IDWriteGlyphRunAnalysis_Release(analysis);

    hr = IDWriteFactory_CreateGlyphRunAnalysis(factory, &run, 1.0, NULL,
        DWRITE_RENDERING_MODE_ALIASED, DWRITE_MEASURING_MODE_GDI_CLASSIC,
        0.0, 0.0, &analysis);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    SetRectEmpty(&bounds);
    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &bounds);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!IsRectEmpty(&bounds), "got empty rect\n");
    size = (bounds.right - bounds.left)*(bounds.bottom - bounds.top);
    ok(sizeof(buff) >= size, "required %u\n", size);

    memset(buff, 0xcf, sizeof(buff));
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, NULL, buff, sizeof(buff));
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0xcf, "got %1x\n", buff[0]);

    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, NULL, NULL, sizeof(buff));
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    memset(buff, 0xcf, sizeof(buff));
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, NULL, buff, 0);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0xcf, "got %1x\n", buff[0]);

    /* buffer size is not enough */
    memset(buff, 0xcf, sizeof(buff));
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &bounds, buff, size-1);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0xcf, "got %1x\n", buff[0]);

    /* request texture for rectangle that doesn't intersect */
    memset(buff, 0xcf, sizeof(buff));
    r = bounds;
    OffsetRect(&r, (bounds.right - bounds.left)*2, 0);
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &r, buff, sizeof(buff));
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0, "got %1x\n", buff[0]);

    memset(buff, 0xcf, sizeof(buff));
    r = bounds;
    OffsetRect(&r, (bounds.right - bounds.left)*2, 0);
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &r, buff, sizeof(buff));
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0, "got %1x\n", buff[0]);

    /* request texture for rectangle that doesn't intersect, small buffer */
    memset(buff, 0xcf, sizeof(buff));
    r = bounds;
    OffsetRect(&r, (bounds.right - bounds.left)*2, 0);
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &r, buff, size-1);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0xcf, "got %1x\n", buff[0]);

    /* vista version allows texture type mismatch, mark it broken for now */
    memset(buff, 0xcf, sizeof(buff));
    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1, &bounds, buff, sizeof(buff));
    ok(hr == DWRITE_E_UNSUPPORTEDOPERATION || broken(hr == S_OK), "Unexpected hr %#lx.\n", hr);
    ok(buff[0] == 0xcf || broken(buff[0] == 0), "got %1x\n", buff[0]);

    test_empty_alpha_texture(analysis, DWRITE_TEXTURE_ALIASED_1x1);
    IDWriteGlyphRunAnalysis_Release(analysis);
    IDWriteFontFace_Release(fontface);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static BOOL get_expected_is_symbol(IDWriteFontFace *fontface)
{
    BOOL exists, is_symbol = FALSE;
    struct dwrite_fonttable cmap;
    const struct tt_os2 *tt_os2;
    const BYTE *tables;
    void *os2_context;
    WORD num_tables;
    unsigned int i;
    UINT32 size;
    HRESULT hr;

    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_OS2_TAG, (const void **)&tt_os2, &size, &os2_context, &exists);
    ok(hr == S_OK, "Failed to get OS/2 table, hr %#lx.\n", hr);

    if (tt_os2)
    {
        is_symbol = tt_os2->panose.bFamilyType == PAN_FAMILY_PICTORIAL;
        IDWriteFontFace_ReleaseFontTable(fontface, os2_context);
    }

    if (is_symbol)
        return is_symbol;

    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_CMAP_TAG, (const void **)&cmap.data,
            &cmap.size, &cmap.context, &exists);
    if (FAILED(hr) || !exists)
        return is_symbol;

    num_tables = table_read_be_word(&cmap, 0, FIELD_OFFSET(struct cmap_header, num_tables));
    tables = cmap.data + FIELD_OFFSET(struct cmap_header, tables);

    for (i = 0; i < num_tables; ++i)
    {
        struct cmap_encoding_record *record = (struct cmap_encoding_record *)(tables + i * sizeof(*record));
        WORD platform, encoding;

        platform = table_read_be_word(&cmap, record, FIELD_OFFSET(struct cmap_encoding_record, platformID));
        encoding = table_read_be_word(&cmap, record, FIELD_OFFSET(struct cmap_encoding_record, encodingID));

        if (platform == OPENTYPE_CMAP_TABLE_PLATFORM_WIN && encoding == OPENTYPE_CMAP_TABLE_ENCODING_SYMBOL)
        {
            is_symbol = TRUE;
            break;
        }
    }

    IDWriteFontFace_ReleaseFontTable(fontface, cmap.context);

    return is_symbol;
}

static void test_IsSymbolFont(void)
{
    IDWriteFontCollection *collection;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFont *font;
    UINT32 count, i;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    count = IDWriteFontCollection_GetFontFamilyCount(collection);
    for (i = 0; i < count; ++i)
    {
        IDWriteLocalizedStrings *names;
        IDWriteFontFamily *family;
        UINT32 font_count, j;
        WCHAR nameW[256];

        hr = IDWriteFontCollection_GetFontFamily(collection, i, &family);
        ok(hr == S_OK, "Failed to get family, hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Failed to get names, hr %#lx.\n", hr);
        get_enus_string(names, nameW, ARRAY_SIZE(nameW));
        IDWriteLocalizedStrings_Release(names);

        font_count = IDWriteFontFamily_GetFontCount(family);

        for (j = 0; j < font_count; ++j)
        {
            BOOL is_symbol_font, is_symbol_face, is_symbol_expected;

            hr = IDWriteFontFamily_GetFont(family, j, &font);
            ok(hr == S_OK, "Failed to get font, hr %#lx.\n", hr);

            hr = IDWriteFont_CreateFontFace(font, &fontface);
            ok(hr == S_OK, "Failed to create fontface, hr %#lx.\n", hr);

            is_symbol_font = IDWriteFont_IsSymbolFont(font);
            is_symbol_face = IDWriteFontFace_IsSymbolFont(fontface);
            ok(is_symbol_font == is_symbol_face, "Unexpected symbol flag.\n");

            is_symbol_expected = get_expected_is_symbol(fontface);
            ok(is_symbol_expected == is_symbol_face, "Unexpected is_symbol flag %d for %s, font %d.\n",
                    is_symbol_face, wine_dbgstr_w(nameW), j);

            IDWriteFontFace_Release(fontface);
            IDWriteFont_Release(font);
        }

        IDWriteFontFamily_Release(family);
    }

    IDWriteFontCollection_Release(collection);

    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

struct CPAL_Header_0
{
    USHORT version;
    USHORT numPaletteEntries;
    USHORT numPalette;
    USHORT numColorRecords;
    ULONG  offsetFirstColorRecord;
    USHORT colorRecordIndices[1];
};

static void test_GetPaletteEntries(void)
{
    IDWriteFontFace2 *fontface2;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    IDWriteFont *font;
    DWRITE_COLOR_F color;
    UINT32 palettecount, entrycount, size, colorrecords;
    void *ctxt;
    const struct CPAL_Header_0 *cpal_header;
    HRESULT hr;
    BOOL exists;
    ULONG ref;

    factory = create_factory();

    /* Tahoma, no color support */
    fontface = create_fontface(factory);
    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace2, (void**)&fontface2);
    IDWriteFontFace_Release(fontface);
    if (hr != S_OK) {
        ref = IDWriteFactory_Release(factory);
        ok(ref == 0, "factory not released, %lu\n", ref);
        win_skip("GetPaletteEntries() is not supported.\n");
        return;
    }

    hr = IDWriteFontFace2_GetPaletteEntries(fontface2, 0, 0, 1, &color);
    ok(hr == DWRITE_E_NOCOLOR, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFace2_Release(fontface2);

    /* Segoe UI Emoji, with color support */
    font = get_font(factory, L"Segoe UI Emoji", DWRITE_FONT_STYLE_NORMAL);
    if (!font) {
        ref = IDWriteFactory_Release(factory);
        ok(ref == 0, "factory not released, %lu\n", ref);
        skip("Segoe UI Emoji font not found.\n");
        return;
    }

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace2, (void**)&fontface2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFace_Release(fontface);

    palettecount = IDWriteFontFace2_GetColorPaletteCount(fontface2);
    ok(palettecount >= 1, "got %u\n", palettecount);

    entrycount = IDWriteFontFace2_GetPaletteEntryCount(fontface2);
    ok(entrycount >= 1, "got %u\n", entrycount);

    exists = FALSE;
    hr = IDWriteFontFace2_TryGetFontTable(fontface2, MS_CPAL_TAG, (const void**)&cpal_header, &size, &ctxt, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(exists, "got %d\n", exists);
    colorrecords = GET_BE_WORD(cpal_header->numColorRecords);
    ok(colorrecords >= 1, "got %u\n", colorrecords);

    /* invalid palette index */
    color.r = color.g = color.b = color.a = 123.0;
    hr = IDWriteFontFace2_GetPaletteEntries(fontface2, palettecount, 0, 1, &color);
    ok(hr == DWRITE_E_NOCOLOR, "Unexpected hr %#lx.\n", hr);
    ok(color.r == 123.0 && color.g == 123.0 && color.b == 123.0 && color.a == 123.0,
        "got wrong color %.2fx%.2fx%.2fx%.2f\n", color.r, color.g, color.b, color.a);

    /* invalid entry index */
    color.r = color.g = color.b = color.a = 123.0;
    hr = IDWriteFontFace2_GetPaletteEntries(fontface2, 0, entrycount, 1, &color);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
    ok(color.r == 123.0 && color.g == 123.0 && color.b == 123.0 && color.a == 123.0,
        "got wrong color %.2fx%.2fx%.2fx%.2f\n", color.r, color.g, color.b, color.a);

    color.r = color.g = color.b = color.a = 123.0;
    hr = IDWriteFontFace2_GetPaletteEntries(fontface2, 0, entrycount - 1, 1, &color);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(color.r != 123.0 && color.g != 123.0 && color.b != 123.0 && color.a != 123.0,
        "got wrong color %.2fx%.2fx%.2fx%.2f\n", color.r, color.g, color.b, color.a);

    /* zero return length */
    color.r = color.g = color.b = color.a = 123.0;
    hr = IDWriteFontFace2_GetPaletteEntries(fontface2, 0, 0, 0, &color);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(color.r == 123.0 && color.g == 123.0 && color.b == 123.0 && color.a == 123.0,
        "got wrong color %.2fx%.2fx%.2fx%.2f\n", color.r, color.g, color.b, color.a);

    IDWriteFontFace2_Release(fontface2);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_TranslateColorGlyphRun(void)
{
    IDWriteColorGlyphRunEnumerator1 *layers1;
    IDWriteColorGlyphRunEnumerator *layers;
    const DWRITE_COLOR_GLYPH_RUN1 *colorrun1;
    const DWRITE_COLOR_GLYPH_RUN *colorrun;
    IDWriteFontFace2 *fontface2;
    IDWriteFontFace *fontface;
    IDWriteFactory4 *factory4;
    IDWriteFactory2 *factory;
    DWRITE_GLYPH_RUN run;
    UINT32 codepoints[2];
    IDWriteFont *font;
    UINT16 glyphs[2];
    BOOL hasrun;
    HRESULT hr;
    ULONG ref;

    factory = create_factory_iid(&IID_IDWriteFactory2);
    if (!factory) {
        win_skip("TranslateColorGlyphRun() is not supported.\n");
        return;
    }

    /* Tahoma, no color support */
    fontface = create_fontface((IDWriteFactory *)factory);

    codepoints[0] = 'A';
    hr = IDWriteFontFace_GetGlyphIndices(fontface, codepoints, 1, glyphs);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    run.fontFace = fontface;
    run.fontEmSize = 20.0f;
    run.glyphCount = 1;
    run.glyphIndices = glyphs;
    run.glyphAdvances = NULL;
    run.glyphOffsets = NULL;
    run.isSideways = FALSE;
    run.bidiLevel = 0;

    layers = (void*)0xdeadbeef;
    hr = IDWriteFactory2_TranslateColorGlyphRun(factory, 0.0f, 0.0f, &run, NULL,
        DWRITE_MEASURING_MODE_NATURAL, NULL, 0, &layers);
    ok(hr == DWRITE_E_NOCOLOR, "Unexpected hr %#lx.\n", hr);
    ok(layers == NULL, "got %p\n", layers);
    IDWriteFontFace_Release(fontface);

    /* Segoe UI Emoji, with color support */
    font = get_font((IDWriteFactory *)factory, L"Segoe UI Emoji", DWRITE_FONT_STYLE_NORMAL);
    if (!font) {
        IDWriteFactory2_Release(factory);
        skip("Segoe UI Emoji font not found.\n");
        return;
    }

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFont_Release(font);

    codepoints[0] = 0x26c4;
    hr = IDWriteFontFace_GetGlyphIndices(fontface, codepoints, 1, glyphs);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    run.fontFace = fontface;

    layers = NULL;
    hr = IDWriteFactory2_TranslateColorGlyphRun(factory, 0.0f, 0.0f, &run, NULL,
        DWRITE_MEASURING_MODE_NATURAL, NULL, 0, &layers);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(layers != NULL, "got %p\n", layers);

    hr = IDWriteColorGlyphRunEnumerator_QueryInterface(layers, &IID_IDWriteColorGlyphRunEnumerator1, (void **)&layers1);
    if (FAILED(hr))
    {
        layers1 = NULL;
        win_skip("IDWriteColorGlyphRunEnumerator1 is not supported.\n");
    }

    for (;;)
    {
        hasrun = FALSE;
        hr = IDWriteColorGlyphRunEnumerator_MoveNext(layers, &hasrun);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        if (!hasrun)
            break;

        hr = IDWriteColorGlyphRunEnumerator_GetCurrentRun(layers, &colorrun);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(colorrun->glyphRun.fontFace == fontface, "Unexpected fontface %p.\n", colorrun->glyphRun.fontFace);
        ok(colorrun->glyphRun.fontEmSize == 20.0f, "got wrong font size %f\n", colorrun->glyphRun.fontEmSize);
        ok(colorrun->glyphRun.glyphCount == 1, "Unexpected glyph count %u.\n", colorrun->glyphRun.glyphCount);
        ok(colorrun->glyphRun.glyphIndices != NULL, "got null glyph indices %p\n", colorrun->glyphRun.glyphIndices);
        ok(colorrun->glyphRun.glyphAdvances != NULL, "got null glyph advances %p\n", colorrun->glyphRun.glyphAdvances);
        ok(!colorrun->glyphRunDescription, "Unexpected description pointer.\n");

        if (layers1)
        {
            hr = IDWriteColorGlyphRunEnumerator1_GetCurrentRun(layers1, &colorrun1);
            ok(hr == S_OK, "Failed to get color runt, hr %#lx.\n", hr);
            ok((const DWRITE_COLOR_GLYPH_RUN *)colorrun1 == colorrun, "Unexpected pointer.\n");
            ok(colorrun1->glyphImageFormat == (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_COLR) ||
                    colorrun1->glyphImageFormat == DWRITE_GLYPH_IMAGE_FORMATS_NONE,
                    "Unexpected glyph image format %#x.\n", colorrun1->glyphImageFormat);
            ok(colorrun1->measuringMode == DWRITE_MEASURING_MODE_NATURAL, "Unexpected measuring mode %d.\n",
                    colorrun1->measuringMode);
        }
    }

    /* iterated all way through */
    hr = IDWriteColorGlyphRunEnumerator_GetCurrentRun(layers, &colorrun);
    ok(hr == E_NOT_VALID_STATE, "Unexpected hr %#lx.\n", hr);

    if (layers1)
    {
        hr = IDWriteColorGlyphRunEnumerator1_GetCurrentRun(layers1, &colorrun1);
        ok(hr == E_NOT_VALID_STATE, "Unexpected hr %#lx.\n", hr);
    }

    IDWriteColorGlyphRunEnumerator_Release(layers);
    if (layers1)
        IDWriteColorGlyphRunEnumerator1_Release(layers1);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace2, (void**)&fontface2);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    /* invalid palette index */
    layers = (void*)0xdeadbeef;
    hr = IDWriteFactory2_TranslateColorGlyphRun(factory, 0.0f, 0.0f, &run, NULL,
        DWRITE_MEASURING_MODE_NATURAL, NULL, IDWriteFontFace2_GetColorPaletteCount(fontface2),
        &layers);
    ok(hr == DWRITE_E_NOCOLOR, "Unexpected hr %#lx.\n", hr);
    ok(layers == NULL, "got %p\n", layers);

    layers = NULL;
    hr = IDWriteFactory2_TranslateColorGlyphRun(factory, 0.0f, 0.0f, &run, NULL,
        DWRITE_MEASURING_MODE_NATURAL, NULL, IDWriteFontFace2_GetColorPaletteCount(fontface2) - 1,
        &layers);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteColorGlyphRunEnumerator_Release(layers);

    /* color font, glyph without color info */
    codepoints[0] = 'A';
    hr = IDWriteFontFace_GetGlyphIndices(fontface, codepoints, 1, glyphs);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!!*glyphs, "Unexpected glyph.\n");

    layers = (void*)0xdeadbeef;
    hr = IDWriteFactory2_TranslateColorGlyphRun(factory, 0.0f, 0.0f, &run, NULL,
        DWRITE_MEASURING_MODE_NATURAL, NULL, 0, &layers);
    ok(hr == DWRITE_E_NOCOLOR, "Unexpected hr %#lx.\n", hr);
    ok(layers == NULL, "got %p\n", layers);

    /* one glyph with, one without */
    codepoints[0] = 'A';
    codepoints[1] = 0x26c4;

    hr = IDWriteFontFace_GetGlyphIndices(fontface, codepoints, 2, glyphs);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    run.glyphCount = 2;

    layers = NULL;
    hr = IDWriteFactory2_TranslateColorGlyphRun(factory, 0.0f, 0.0f, &run, NULL,
            DWRITE_MEASURING_MODE_NATURAL, NULL, 0, &layers);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(layers != NULL, "got %p\n", layers);

    hr = IDWriteColorGlyphRunEnumerator_QueryInterface(layers, &IID_IDWriteColorGlyphRunEnumerator1, (void **)&layers1);
    if (SUCCEEDED(hr))
    {
        for (;;)
        {
            hasrun = FALSE;
            hr = IDWriteColorGlyphRunEnumerator1_MoveNext(layers1, &hasrun);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            if (!hasrun)
                break;

            hr = IDWriteColorGlyphRunEnumerator1_GetCurrentRun(layers1, &colorrun1);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(!!colorrun1->glyphRun.fontFace, "Unexpected fontface %p.\n", colorrun1->glyphRun.fontFace);
            ok(colorrun1->glyphRun.fontEmSize == 20.0f, "got wrong font size %f\n", colorrun1->glyphRun.fontEmSize);
            ok(colorrun1->glyphRun.glyphCount > 0, "Unexpected glyph count %u.\n", colorrun1->glyphRun.glyphCount);
            ok(!!colorrun1->glyphRun.glyphIndices, "Unexpected indices %p.\n", colorrun1->glyphRun.glyphIndices);
            ok(!!colorrun1->glyphRun.glyphAdvances, "Unexpected advances %p.\n", colorrun1->glyphRun.glyphAdvances);
            ok(!colorrun1->glyphRunDescription, "Unexpected description pointer.\n");
            todo_wine
            ok(colorrun1->glyphImageFormat == (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_COLR) ||
                    colorrun1->glyphImageFormat == DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE, "Unexpected glyph image format %#x.\n",
                    colorrun1->glyphImageFormat);
            ok(colorrun1->measuringMode == DWRITE_MEASURING_MODE_NATURAL, "Unexpected measuring mode %d.\n",
                    colorrun1->measuringMode);
        }

        IDWriteColorGlyphRunEnumerator1_Release(layers1);
    }
    IDWriteColorGlyphRunEnumerator_Release(layers);

    if (SUCCEEDED(IDWriteFactory2_QueryInterface(factory, &IID_IDWriteFactory4, (void **)&factory4)))
    {
        D2D1_POINT_2F origin;

        origin.x = origin.y = 0.0f;
        hr = IDWriteFactory4_TranslateColorGlyphRun(factory4, origin, &run, NULL,
                DWRITE_GLYPH_IMAGE_FORMATS_NONE, DWRITE_MEASURING_MODE_NATURAL, NULL, 0, &layers1);
        ok(hr == DWRITE_E_NOCOLOR, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFactory4_TranslateColorGlyphRun(factory4, origin, &run, NULL,
                DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE, DWRITE_MEASURING_MODE_NATURAL, NULL, 0, &layers1);
        ok(hr == DWRITE_E_NOCOLOR, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFactory4_TranslateColorGlyphRun(factory4, origin, &run, NULL,
                DWRITE_GLYPH_IMAGE_FORMATS_CFF, DWRITE_MEASURING_MODE_NATURAL, NULL, 0, &layers1);
        ok(hr == DWRITE_E_NOCOLOR, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFactory4_TranslateColorGlyphRun(factory4, origin, &run, NULL,
                DWRITE_GLYPH_IMAGE_FORMATS_COLR, DWRITE_MEASURING_MODE_NATURAL, NULL, 0, &layers1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        for (;;)
        {
            hasrun = FALSE;
            hr = IDWriteColorGlyphRunEnumerator1_MoveNext(layers1, &hasrun);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            if (!hasrun)
                break;

            hr = IDWriteColorGlyphRunEnumerator1_GetCurrentRun(layers1, &colorrun1);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            ok(!!colorrun1->glyphRun.fontFace, "Unexpected fontface %p.\n", colorrun1->glyphRun.fontFace);
            ok(colorrun1->glyphRun.fontEmSize == 20.0f, "got wrong font size %f\n", colorrun1->glyphRun.fontEmSize);
            ok(colorrun1->glyphRun.glyphCount > 0, "Unexpected glyph count %u.\n", colorrun1->glyphRun.glyphCount);
            ok(!!colorrun1->glyphRun.glyphIndices, "Unexpected indices %p.\n", colorrun1->glyphRun.glyphIndices);
            ok(!!colorrun1->glyphRun.glyphAdvances, "Unexpected advances %p.\n", colorrun1->glyphRun.glyphAdvances);
            ok(!colorrun1->glyphRunDescription, "Unexpected description pointer.\n");
            ok(colorrun1->glyphImageFormat == DWRITE_GLYPH_IMAGE_FORMATS_COLR ||
                    colorrun1->glyphImageFormat == DWRITE_GLYPH_IMAGE_FORMATS_NONE, "Unexpected glyph image format %#x.\n",
                    colorrun1->glyphImageFormat);
            ok(colorrun1->measuringMode == DWRITE_MEASURING_MODE_NATURAL, "Unexpected measuring mode %d.\n",
                    colorrun1->measuringMode);
        }

        IDWriteColorGlyphRunEnumerator1_Release(layers1);

        IDWriteFactory4_Release(factory4);
    }
    else
        win_skip("IDWriteFactory4::TranslateColorGlyphRun() is not supported.\n");

    IDWriteFontFace2_Release(fontface2);
    IDWriteFontFace_Release(fontface);
    ref = IDWriteFactory2_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_HasCharacter(void)
{
    IDWriteFactory3 *factory3;
    IDWriteFactory *factory;
    IDWriteFont3 *font3;
    IDWriteFont *font;
    HRESULT hr;
    ULONG ref;
    BOOL ret;

    factory = create_factory();

    font = get_tahoma_instance(factory, DWRITE_FONT_STYLE_NORMAL);
    ok(font != NULL, "failed to create font\n");

    /* Win8 is broken, QI claims to support IDWriteFont3, but in fact it does not */
    hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory3, (void**)&factory3);
    if (hr == S_OK) {
        hr = IDWriteFont_QueryInterface(font, &IID_IDWriteFont3, (void**)&font3);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        ret = IDWriteFont3_HasCharacter(font3, 'A');
        ok(ret, "got %d\n", ret);

        IDWriteFont3_Release(font3);
        IDWriteFactory3_Release(factory3);
    }
    else
        win_skip("IDWriteFont3 is not supported.\n");

    IDWriteFont_Release(font);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static BOOL has_main_axis_values(const DWRITE_FONT_AXIS_VALUE *values, unsigned int count)
{
    BOOL has_wght = FALSE, has_wdth = FALSE, has_ital = FALSE, has_slnt = FALSE;
    unsigned int i;

    for (i = 0; i < count; ++i)
    {
        if (values[i].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT)
            has_wght = TRUE;
        else if (values[i].axisTag == DWRITE_FONT_AXIS_TAG_WIDTH)
            has_wdth = TRUE;
        else if (values[i].axisTag == DWRITE_FONT_AXIS_TAG_ITALIC)
            has_ital = TRUE;
        else if (values[i].axisTag == DWRITE_FONT_AXIS_TAG_SLANT)
            has_slnt = TRUE;
    }

    return has_wght && has_wdth && has_ital && has_slnt;
}

static void test_CreateFontFaceReference(void)
{
    IDWriteFontFaceReference *ref, *ref1, *ref3;
    IDWriteFontFace3 *fontface, *fontface1;
    DWRITE_FONT_AXIS_VALUE axis_values[16];
    IDWriteFontCollection1 *collection;
    UINT32 axis_count, index, count, i;
    IDWriteFontFaceReference1 *ref2;
    IDWriteFontFile *file, *file1;
    IDWriteFactory3 *factory;
    IDWriteFont3 *font3;
    FILETIME timestamp;
    ULONG refcount;
    WCHAR *path;
    HRESULT hr;
    BOOL ret;

    factory = create_factory_iid(&IID_IDWriteFactory3);
    if (!factory) {
        win_skip("CreateFontFaceReference() is not supported.\n");
        return;
    }

    path = create_testfontfile(test_fontfile);

    hr = IDWriteFactory3_CreateFontFaceReference(factory, NULL, NULL, 0, DWRITE_FONT_SIMULATIONS_NONE, &ref);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    /* out of range simulation flags */
    hr = IDWriteFactory3_CreateFontFaceReference(factory, path, NULL, 0, ~0u, &ref);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    /* test file is not a collection, but reference could still be created with non-zero face index */
    hr = IDWriteFactory3_CreateFontFaceReference(factory, path, NULL, 1, DWRITE_FONT_SIMULATIONS_NONE, &ref);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    index = IDWriteFontFaceReference_GetFontFaceIndex(ref);
    ok(index == 1, "got %u\n", index);

    hr = IDWriteFontFaceReference_GetFontFile(ref, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFile_Release(file);

    hr = IDWriteFontFaceReference_CreateFontFace(ref, &fontface);
    todo_wine
    ok(hr == DWRITE_E_FILEFORMAT, "Unexpected hr %#lx.\n", hr);

    IDWriteFontFaceReference_Release(ref);

    /* path however has to be valid */
    hr = IDWriteFactory3_CreateFontFaceReference(factory, L"dummy", NULL, 0, DWRITE_FONT_SIMULATIONS_NONE, &ref);
    ok(hr == DWRITE_E_FILENOTFOUND, "Unexpected hr %#lx.\n", hr);

    memset(&timestamp, 0, sizeof(timestamp));
    hr = IDWriteFactory3_CreateFontFaceReference(factory, L"dummy", &timestamp, 0, DWRITE_FONT_SIMULATIONS_NONE, &ref);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteFontFaceReference_Release(ref);

    EXPECT_REF(factory, 1);
    hr = IDWriteFactory3_CreateFontFaceReference(factory, path, NULL, 0, DWRITE_FONT_SIMULATIONS_NONE, &ref);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    EXPECT_REF(factory, 2);

    /* new file is returned */
    hr = IDWriteFontFaceReference_GetFontFile(ref, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFaceReference_GetFontFile(ref, &file1);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(file != file1, "got %p, previous file %p\n", file1, file);

    IDWriteFontFile_Release(file);
    IDWriteFontFile_Release(file1);

    /* references are not reused */
    hr = IDWriteFactory3_CreateFontFaceReference(factory, path, NULL, 0, DWRITE_FONT_SIMULATIONS_NONE, &ref1);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(ref1 != ref, "got %p, previous ref %p\n", ref1, ref);

    /* created fontfaces are cached */
    hr = IDWriteFontFaceReference_CreateFontFace(ref, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFaceReference_CreateFontFace(ref1, &fontface1);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(fontface == fontface1, "got %p, expected %p\n", fontface1, fontface);
    IDWriteFontFace3_Release(fontface);
    IDWriteFontFace3_Release(fontface1);

    /* reference equality */
    ret = IDWriteFontFaceReference_Equals(ref, ref1);
    ok(ret, "got %d\n", ret);
    IDWriteFontFaceReference_Release(ref1);

    hr = IDWriteFactory3_CreateFontFaceReference(factory, path, NULL, 1, DWRITE_FONT_SIMULATIONS_NONE, &ref1);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ret = IDWriteFontFaceReference_Equals(ref, ref1);
    ok(!ret, "got %d\n", ret);
    IDWriteFontFaceReference_Release(ref1);

    hr = IDWriteFactory3_CreateFontFaceReference(factory, path, NULL, 0, DWRITE_FONT_SIMULATIONS_BOLD, &ref1);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ret = IDWriteFontFaceReference_Equals(ref, ref1);
    ok(!ret, "got %d\n", ret);
    IDWriteFontFaceReference_Release(ref1);

    IDWriteFontFaceReference_Release(ref);

    /* create reference from a file */
    hr = IDWriteFactory3_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory3_CreateFontFaceReference_(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, &ref);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFaceReference_GetFontFile(ref, &file1);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(file != file1, "got %p, previous file %p\n", file1, file);

    if (SUCCEEDED(IDWriteFontFaceReference_QueryInterface(ref, &IID_IDWriteFontFaceReference1, (void **)&ref2)))
    {
        axis_count = IDWriteFontFaceReference1_GetFontAxisValueCount(ref2);
        ok(!axis_count, "Unexpected axis value count.\n");
        IDWriteFontFaceReference1_Release(ref2);
    }

    IDWriteFontFaceReference_Release(ref);
    IDWriteFontFile_Release(file);
    IDWriteFontFile_Release(file1);

    /* References returned from IDWriteFont3/IDWriteFontFace3. */
    hr = IDWriteFactory3_GetSystemFontCollection(factory, FALSE, &collection, FALSE);
    ok(hr == S_OK, "Failed to get system collection, hr %#lx.\n", hr);

    count = IDWriteFontCollection1_GetFontFamilyCount(collection);
    for (i = 0; i < count; i++)
    {
        IDWriteFontFamily1 *family;
        UINT32 font_count, j;

        hr = IDWriteFontCollection1_GetFontFamily(collection, i, &family);
        ok(hr == S_OK, "Failed to get family, hr %#lx.\n", hr);

        font_count = IDWriteFontFamily1_GetFontCount(family);

        for (j = 0; j < font_count; j++)
        {
            hr = IDWriteFontFamily1_GetFont(family, j, &font3);
            ok(hr == S_OK, "Failed to get font, hr %#lx.\n", hr);

            hr = IDWriteFont3_GetFontFaceReference(font3, &ref);
            ok(hr == S_OK, "Failed to get reference object, hr %#lx.\n", hr);

            hr = IDWriteFont3_GetFontFaceReference(font3, &ref1);
            ok(hr == S_OK, "Failed to get reference object, hr %#lx.\n", hr);
            ok(ref != ref1, "Unexpected reference object %p, %p.\n", ref1, ref);

            hr = IDWriteFont3_CreateFontFace(font3, &fontface);
            ok(hr == S_OK, "Failed to create a fontface, hr %#lx.\n", hr);

            /* Fonts present regular properties as axis values, for non-variable fonts too.
               Normally it would include weight/width/slant/italic, but could also contain optical size axis. */
            if (SUCCEEDED(hr = IDWriteFontFaceReference_QueryInterface(ref, &IID_IDWriteFontFaceReference1,
                    (void **)&ref2)))
            {
                axis_count = IDWriteFontFaceReference1_GetFontAxisValueCount(ref2);
                todo_wine
                ok(axis_count >= 4, "Unexpected axis value count.\n");

                hr = IDWriteFontFaceReference1_GetFontAxisValues(ref2, axis_values, ARRAY_SIZE(axis_values));
                ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

                todo_wine
                ok(has_main_axis_values(axis_values, axis_count), "Unexpected axis returned.\n");

                IDWriteFontFaceReference1_Release(ref2);
            }

            IDWriteFontFaceReference_Release(ref);
            IDWriteFontFaceReference_Release(ref1);

            hr = IDWriteFontFace3_GetFontFaceReference(fontface, &ref);
            ok(hr == S_OK, "Failed to get a reference, hr %#lx.\n", hr);
            EXPECT_REF(fontface, 2);

            hr = IDWriteFontFace3_GetFontFaceReference(fontface, &ref1);
            ok(hr == S_OK, "Failed to get a reference, hr %#lx.\n", hr);
            ok(ref == ref1, "Unexpected reference %p, %p.\n", ref1, ref);
            EXPECT_REF(fontface, 3);

            hr = IDWriteFontFace3_QueryInterface(fontface, &IID_IDWriteFontFaceReference, (void **)&ref3);
            ok(hr == S_OK || broken(FAILED(hr)), "Failed to get interface, hr %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                ok(ref == ref3, "Unexpected reference %p.\n", ref3);
                IDWriteFontFaceReference_Release(ref3);
            }

            hr = IDWriteFontFaceReference_CreateFontFace(ref, &fontface1);
            ok(hr == S_OK, "Failed to create fontface, hr %#lx.\n", hr);
            ok(fontface1 == fontface, "Unexpected fontface %p, %p.\n", fontface1, fontface);
            IDWriteFontFace3_Release(fontface1);

            IDWriteFontFaceReference_Release(ref);
            IDWriteFontFaceReference_Release(ref1);

            IDWriteFontFace3_Release(fontface);
            IDWriteFont3_Release(font3);
        }

        IDWriteFontFamily1_Release(family);
    }
    IDWriteFontCollection1_Release(collection);

    refcount = IDWriteFactory3_Release(factory);
    ok(refcount == 0, "factory not released, %lu\n", refcount);
    DELETE_FONTFILE(path);
}

static void get_expected_fontsig(IDWriteFont *font, FONTSIGNATURE *fontsig)
{
    struct dwrite_fonttable os2;
    IDWriteFontFace *fontface;
    WORD version;
    BOOL exists;
    HRESULT hr;

    memset(fontsig, 0, sizeof(*fontsig));

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFace_TryGetFontTable(fontface, MS_OS2_TAG, (const void **)&os2.data, &os2.size, &os2.context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    if (os2.data)
    {
        fontsig->fsUsb[0] = table_read_be_dword(&os2, NULL, FIELD_OFFSET(struct tt_os2, ulUnicodeRange1));
        fontsig->fsUsb[1] = table_read_be_dword(&os2, NULL, FIELD_OFFSET(struct tt_os2, ulUnicodeRange2));
        fontsig->fsUsb[2] = table_read_be_dword(&os2, NULL, FIELD_OFFSET(struct tt_os2, ulUnicodeRange3));
        fontsig->fsUsb[3] = table_read_be_dword(&os2, NULL, FIELD_OFFSET(struct tt_os2, ulUnicodeRange4));

        version = table_read_be_word(&os2, NULL, FIELD_OFFSET(struct tt_os2, version));
        if (version == 0)
        {
            fontsig->fsCsb[0] = 0;
            fontsig->fsCsb[1] = 0;
        }
        else
        {
            fontsig->fsCsb[0] = table_read_be_dword(&os2, NULL, FIELD_OFFSET(struct tt_os2, ulCodePageRange1));
            fontsig->fsCsb[1] = table_read_be_dword(&os2, NULL, FIELD_OFFSET(struct tt_os2, ulCodePageRange2));
        }

        IDWriteFontFace_ReleaseFontTable(fontface, os2.context);
    }

    IDWriteFontFace_Release(fontface);
}

static void test_GetFontSignature(void)
{
    IDWriteFontCollection *syscollection;
    IDWriteGdiInterop1 *interop1;
    IDWriteGdiInterop *interop;
    IDWriteFactory *factory;
    FONTSIGNATURE fontsig;
    UINT count, i;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteGdiInterop_QueryInterface(interop, &IID_IDWriteGdiInterop1, (void**)&interop1);
    IDWriteGdiInterop_Release(interop);
    if (FAILED(hr)) {
        win_skip("GetFontSignature() is not supported.\n");
        IDWriteGdiInterop_Release(interop);
        IDWriteFactory_Release(factory);
        return;
    };
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteGdiInterop1_GetFontSignature(interop1, NULL, &fontsig);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFactory_GetSystemFontCollection(factory, &syscollection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    count = IDWriteFontCollection_GetFontFamilyCount(syscollection);

    for (i = 0; i < count; i++) {
        FONTSIGNATURE expected_signature;
        IDWriteLocalizedStrings *names;
        IDWriteFontFamily *family;
        IDWriteFont *font;
        WCHAR nameW[256];

        hr = IDWriteFontCollection_GetFontFamily(syscollection, i, &family);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, &font);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        get_enus_string(names, nameW, ARRAY_SIZE(nameW));

        IDWriteLocalizedStrings_Release(names);

        hr = IDWriteGdiInterop1_GetFontSignature(interop1, font, &fontsig);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        get_expected_fontsig(font, &expected_signature);

        winetest_push_context("Font %s", wine_dbgstr_w(nameW));

        ok(fontsig.fsUsb[0] == expected_signature.fsUsb[0], "fsUsb[0] %#lx, expected %#lx.\n",
                fontsig.fsUsb[0], expected_signature.fsUsb[0]);
        ok(fontsig.fsUsb[1] == expected_signature.fsUsb[1], "fsUsb[1] %#lx, expected %#lx.\n",
                fontsig.fsUsb[1], expected_signature.fsUsb[1]);
        ok(fontsig.fsUsb[2] == expected_signature.fsUsb[2], "fsUsb[2] %#lx, expected %#lx.\n",
                fontsig.fsUsb[2], expected_signature.fsUsb[2]);
        ok(fontsig.fsUsb[3] == expected_signature.fsUsb[3], "fsUsb[3] %#lx, expected %#lx.\n",
                fontsig.fsUsb[3], expected_signature.fsUsb[3]);

        ok(fontsig.fsCsb[0] == expected_signature.fsCsb[0], "fsCsb[0] %#lx, expected %#lx.\n",
                fontsig.fsCsb[0], expected_signature.fsCsb[0]);
        ok(fontsig.fsCsb[1] == expected_signature.fsCsb[1], "fsCsb[1] %#lx, expected %#lx.\n",
                fontsig.fsCsb[1], expected_signature.fsCsb[1]);

        winetest_pop_context();

        IDWriteFont_Release(font);
        IDWriteFontFamily_Release(family);
    }

    IDWriteGdiInterop1_Release(interop1);
    IDWriteFontCollection_Release(syscollection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_font_properties(void)
{
    IDWriteFontFace3 *fontface3;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    DWRITE_FONT_STYLE style;
    IDWriteFont *font;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    /* this creates simulated font */
    font = get_tahoma_instance(factory, DWRITE_FONT_STYLE_ITALIC);

    style = IDWriteFont_GetStyle(font);
    ok(style == DWRITE_FONT_STYLE_OBLIQUE, "got %u\n", style);

    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace3, (void**)&fontface3);
    IDWriteFontFace_Release(fontface);
    if (hr == S_OK) {
        style = IDWriteFontFace3_GetStyle(fontface3);
        ok(style == DWRITE_FONT_STYLE_OBLIQUE, "got %u\n", style);

        IDWriteFontFace3_Release(fontface3);
    }

    IDWriteFont_Release(font);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static BOOL has_vertical_glyph_variants(IDWriteFontFace1 *fontface)
{
    const OT_FeatureList *featurelist;
    const OT_LookupList *lookup_list;
    BOOL exists = FALSE, ret = FALSE;
    const GSUB_Header *header;
    const void *data;
    void *context;
    UINT32 size;
    HRESULT hr;
    UINT16 i;

    hr = IDWriteFontFace1_TryGetFontTable(fontface, MS_GSUB_TAG, &data, &size, &context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    if (!exists)
        return FALSE;

    header = data;
    featurelist = (OT_FeatureList*)((BYTE*)header + GET_BE_WORD(header->FeatureList));
    lookup_list = (const OT_LookupList*)((BYTE*)header + GET_BE_WORD(header->LookupList));

    for (i = 0; i < GET_BE_WORD(featurelist->FeatureCount); i++) {
        if (*(UINT32*)featurelist->FeatureRecord[i].FeatureTag == DWRITE_FONT_FEATURE_TAG_VERTICAL_WRITING) {
            const OT_Feature *feature = (const OT_Feature*)((BYTE*)featurelist + GET_BE_WORD(featurelist->FeatureRecord[i].Feature));
            UINT16 lookup_count = GET_BE_WORD(feature->LookupCount), i, index, count, type;
            const GSUB_SingleSubstFormat2 *subst2;
            const OT_LookupTable *lookup_table;
            UINT32 offset;

            if (lookup_count == 0)
                continue;

            for (i = 0; i < lookup_count; i++) {
                /* check if lookup is empty */
                index = GET_BE_WORD(feature->LookupListIndex[i]);
                lookup_table = (const OT_LookupTable*)((BYTE*)lookup_list + GET_BE_WORD(lookup_list->Lookup[index]));

                type = GET_BE_WORD(lookup_table->LookupType);
                ok(type == 1 || type == 7, "got unexpected lookup type %u\n", type);

                count = GET_BE_WORD(lookup_table->SubTableCount);
                if (count == 0)
                    continue;

                ok(count > 0, "got unexpected subtable count %u\n", count);

                offset = GET_BE_WORD(lookup_table->SubTable[0]);
                if (type == 7) {
                    const GSUB_ExtensionPosFormat1 *ext = (const GSUB_ExtensionPosFormat1 *)((const BYTE *)lookup_table + offset);
                    if (GET_BE_WORD(ext->SubstFormat) == 1)
                        offset += GET_BE_DWORD(ext->ExtensionOffset);
                    else
                        ok(0, "Unhandled Extension Substitution Format %u\n", GET_BE_WORD(ext->SubstFormat));
                }

                subst2 = (const GSUB_SingleSubstFormat2*)((BYTE*)lookup_table + offset);
                index = GET_BE_WORD(subst2->SubstFormat);
                if (index == 1)
                    ret = TRUE;
                else if (index == 2) {
                    /* SimSun-ExtB has 0 glyph count for this substitution */
                    if (GET_BE_WORD(subst2->GlyphCount) > 0)
                        ret = TRUE;
                }
                else
                    ok(0, "unknown Single Substitution Format, %u\n", index);

                if (ret)
                    break;
            }
        }
    }

    IDWriteFontFace1_ReleaseFontTable(fontface, context);

    return ret;
}

static void test_HasVerticalGlyphVariants(void)
{
    IDWriteFontCollection *syscollection;
    IDWriteFontFace1 *fontface1;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    UINT32 count, i;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();
    fontface = create_fontface(factory);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
    IDWriteFontFace_Release(fontface);
    if (hr != S_OK) {
        win_skip("HasVerticalGlyphVariants() is not supported.\n");
        IDWriteFactory_Release(factory);
        return;
    }
    IDWriteFontFace1_Release(fontface1);

    hr = IDWriteFactory_GetSystemFontCollection(factory, &syscollection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    count = IDWriteFontCollection_GetFontFamilyCount(syscollection);

    for (i = 0; i < count; i++) {
        IDWriteLocalizedStrings *names;
        BOOL expected_vert, has_vert;
        IDWriteFontFamily *family;
        IDWriteFont *font;
        WCHAR nameW[256];

        hr = IDWriteFontCollection_GetFontFamily(syscollection, i, &family);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, &font);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFont_CreateFontFace(font, &fontface);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        get_enus_string(names, nameW, ARRAY_SIZE(nameW));

        expected_vert = has_vertical_glyph_variants(fontface1);
        has_vert = IDWriteFontFace1_HasVerticalGlyphVariants(fontface1);

        ok(expected_vert == has_vert, "%s: expected vertical feature %d, got %d\n",
            wine_dbgstr_w(nameW), expected_vert, has_vert);

        IDWriteLocalizedStrings_Release(names);
        IDWriteFont_Release(font);

        IDWriteFontFace1_Release(fontface1);
        IDWriteFontFace_Release(fontface);
        IDWriteFontFamily_Release(family);
    }

    IDWriteFontCollection_Release(syscollection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_HasKerningPairs(void)
{
    IDWriteFontCollection *syscollection;
    IDWriteFontFace1 *fontface1;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    UINT32 count, i;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();
    fontface = create_fontface(factory);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void**)&fontface1);
    IDWriteFontFace_Release(fontface);
    if (hr != S_OK) {
        win_skip("HasKerningPairs() is not supported.\n");
        IDWriteFactory_Release(factory);
        return;
    }
    IDWriteFontFace1_Release(fontface1);

    hr = IDWriteFactory_GetSystemFontCollection(factory, &syscollection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    count = IDWriteFontCollection_GetFontFamilyCount(syscollection);

    for (i = 0; i < count; i++) {
        IDWriteLocalizedStrings *names;
        BOOL exists, has_kerningpairs;
        IDWriteFontFamily *family;
        IDWriteFont *font;
        WCHAR nameW[256];
        const void *data;
        void *context;
        UINT32 size;

        hr = IDWriteFontCollection_GetFontFamily(syscollection, i, &family);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, &font);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFont_CreateFontFace(font, &fontface);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void **)&fontface1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        get_enus_string(names, nameW, ARRAY_SIZE(nameW));

        exists = FALSE;
        hr = IDWriteFontFace1_TryGetFontTable(fontface1, MS_KERN_TAG, &data, &size, &context, &exists);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        IDWriteFontFace1_ReleaseFontTable(fontface1, context);

        has_kerningpairs = IDWriteFontFace1_HasKerningPairs(fontface1);
        if (!exists)
            ok(!has_kerningpairs, "%s: expected %d, got %d\n", wine_dbgstr_w(nameW), exists, has_kerningpairs);

        IDWriteLocalizedStrings_Release(names);
        IDWriteFont_Release(font);

        IDWriteFontFace1_Release(fontface1);
        IDWriteFontFace_Release(fontface);
        IDWriteFontFamily_Release(family);
    }

    IDWriteFontCollection_Release(syscollection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static float get_scaled_metric(const DWRITE_GLYPH_RUN *run, float metric, const DWRITE_FONT_METRICS *m)
{
    return run->fontEmSize * metric / m->designUnitsPerEm;
}

static void get_expected_glyph_origins(D2D1_POINT_2F baseline_origin, const DWRITE_GLYPH_RUN *run,
        D2D1_POINT_2F *origins)
{
    DWRITE_GLYPH_METRICS glyph_metrics[2];
    DWRITE_FONT_METRICS metrics;
    unsigned int i;
    HRESULT hr;

    IDWriteFontFace_GetMetrics(run->fontFace, &metrics);

    hr = IDWriteFontFace_GetDesignGlyphMetrics(run->fontFace, run->glyphIndices, run->glyphCount, glyph_metrics,
            run->isSideways);
    ok(hr == S_OK, "Failed to get glyph metrics, hr %#lx.\n", hr);

    if (run->bidiLevel & 1)
    {
        float advance;

        advance = get_scaled_metric(run, run->isSideways ? glyph_metrics[0].advanceHeight :
                glyph_metrics[0].advanceWidth, &metrics);

        baseline_origin.x -= advance;

        for (i = 0; i < run->glyphCount; ++i)
        {
            origins[i] = baseline_origin;

            if (run->isSideways)
            {
                origins[i].x += get_scaled_metric(run, glyph_metrics[i].verticalOriginY, &metrics);
                origins[i].y += get_scaled_metric(run, glyph_metrics[i].advanceWidth, &metrics) * 0.5f;
            }

            origins[i].x -= run->glyphOffsets[i].advanceOffset;
            origins[i].y -= run->glyphOffsets[i].ascenderOffset;

            baseline_origin.x -= run->glyphAdvances[i];
        }
    }
    else
    {
        for (i = 0; i < run->glyphCount; ++i)
        {
            origins[i] = baseline_origin;

            if (run->isSideways)
            {
                origins[i].x += get_scaled_metric(run, glyph_metrics[i].verticalOriginY, &metrics);
                origins[i].y += get_scaled_metric(run, glyph_metrics[i].advanceWidth, &metrics) * 0.5f;
            }

            origins[i].x += run->glyphOffsets[i].advanceOffset;
            origins[i].y -= run->glyphOffsets[i].ascenderOffset;

            baseline_origin.x += run->glyphAdvances[i];
        }
    }
}

static void test_ComputeGlyphOrigins(void)
{
    static const struct origins_test
    {
        D2D1_POINT_2F baseline_origin;
        float advances[2];
        DWRITE_GLYPH_OFFSET offsets[2];
        unsigned int bidi_level;
        unsigned int sideways;
        FLOAT em_size;
    }
    origins_tests[] =
    {
        { { 123.0f, 321.0f }, { 10.0f, 20.0f }, { { 0 } } },
        { { 123.0f, 321.0f }, { 10.0f, 20.0f }, { { 0.3f, 0.5f }, { -0.1f, 0.9f } } },
        { { 123.0f, 321.0f }, { 10.0f, 20.0f }, { { 0 } }, 1 },

        { { 123.0f, 321.0f }, { 10.0f, 20.0f }, { { 0 } }, 0, 1 },
        { { 123.0f, 321.0f }, { 10.0f, 20.0f }, { { 0.3f, 0.5f }, { -0.1f, 0.9f } }, 0, 1 },
        { { 123.0f, 321.0f }, { 10.0f, 20.0f }, { { 0 } }, 1, 1 },
        { { 123.0f, 321.0f }, { 10.0f, 20.0f }, { { 0.3f, 0.5f }, { -0.1f, 0.9f } }, 1, 1 },
        { { 123.0f, 321.0f }, { 10.0f, 20.0f }, { { 0.3f, 0.5f }, { -0.1f, 0.9f } }, 0, 1, 16.0f },
        { { 123.0f, 321.0f }, { 10.0f, 20.0f }, { { 0.3f, 0.5f }, { -0.1f, 0.9f } }, 1, 1, 45.0f },
    };
    IDWriteFactory4 *factory;
    DWRITE_GLYPH_RUN run;
    HRESULT hr;
    D2D1_POINT_2F origins[2], expected_origins[2];
    D2D1_POINT_2F baseline_origin;
    UINT16 glyphs[2] = { 0 };
    FLOAT advances[2];
    DWRITE_MATRIX m;
    ULONG ref;
    unsigned int i, j;
    IDWriteFontFace *fontface;

    factory = create_factory_iid(&IID_IDWriteFactory4);
    if (!factory) {
        win_skip("ComputeGlyphOrigins() is not supported.\n");
        return;
    }

    fontface = create_fontface((IDWriteFactory *)factory);

    for (i = 0; i < ARRAY_SIZE(origins_tests); ++i)
    {
        run.fontFace = fontface;
        run.fontEmSize = origins_tests[i].em_size ? origins_tests[i].em_size : 32.0f;
        run.glyphCount = 2;
        run.glyphIndices = glyphs;
        run.glyphAdvances = origins_tests[i].advances;
        run.glyphOffsets = origins_tests[i].offsets;
        run.isSideways = !!origins_tests[i].sideways;
        run.bidiLevel = origins_tests[i].bidi_level;

        get_expected_glyph_origins(origins_tests[i].baseline_origin, &run, expected_origins);

        memset(origins, 0, sizeof(origins));
        hr = IDWriteFactory4_ComputeGlyphOrigins_(factory, &run, origins_tests[i].baseline_origin, origins);
        ok(hr == S_OK, "%u: failed to compute glyph origins, hr %#lx.\n", i, hr);
        for (j = 0; j < run.glyphCount; ++j)
        {
            todo_wine_if(run.isSideways)
            ok(!memcmp(&origins[j], &expected_origins[j], sizeof(origins[j])),
                    "%u: unexpected origin[%u] (%f, %f) - (%f, %f).\n", i, j, origins[j].x, origins[j].y,
                    expected_origins[j].x, expected_origins[j].y);
        }
    }

    IDWriteFontFace_Release(fontface);

    advances[0] = 10.0f;
    advances[1] = 20.0f;

    run.fontFace = NULL;
    run.fontEmSize = 16.0f;
    run.glyphCount = 2;
    run.glyphIndices = glyphs;
    run.glyphAdvances = advances;
    run.glyphOffsets = NULL;
    run.isSideways = FALSE;
    run.bidiLevel = 0;

    baseline_origin.x = 123.0f;
    baseline_origin.y = 321.0f;

    memset(origins, 0, sizeof(origins));
    hr = IDWriteFactory4_ComputeGlyphOrigins_(factory, &run, baseline_origin, origins);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(origins[0].x == 123.0f && origins[0].y == 321.0f, "origins[0] %f,%f\n", origins[0].x, origins[0].y);
    ok(origins[1].x == 133.0f && origins[1].y == 321.0f, "origins[1] %f,%f\n", origins[1].x, origins[1].y);

    memset(origins, 0, sizeof(origins));
    hr = IDWriteFactory4_ComputeGlyphOrigins(factory, &run, DWRITE_MEASURING_MODE_NATURAL, baseline_origin,
        NULL, origins);
    ok(origins[0].x == 123.0f && origins[0].y == 321.0f, "origins[0] %f,%f\n", origins[0].x, origins[0].y);
    ok(origins[1].x == 133.0f && origins[1].y == 321.0f, "origins[1] %f,%f\n", origins[1].x, origins[1].y);

    /* transform is not applied to returned origins */
    m.m11 = 2.0f;
    m.m12 = 0.0f;
    m.m21 = 0.0f;
    m.m22 = 1.0f;
    m.dx = 0.0f;
    m.dy = 0.0f;

    memset(origins, 0, sizeof(origins));
    hr = IDWriteFactory4_ComputeGlyphOrigins(factory, &run, DWRITE_MEASURING_MODE_NATURAL, baseline_origin,
        &m, origins);
    ok(origins[0].x == 123.0f && origins[0].y == 321.0f, "origins[0] %f,%f\n", origins[0].x, origins[0].y);
    ok(origins[1].x == 133.0f && origins[1].y == 321.0f, "origins[1] %f,%f\n", origins[1].x, origins[1].y);

    ref = IDWriteFactory4_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_object_lifetime(void)
{
    IDWriteFontCollection *collection, *collection2;
    IDWriteFontList *fontlist, *fontlist2;
    IDWriteGdiInterop *interop, *interop2;
    IDWriteFontFamily *family, *family2;
    IDWriteFontFace *fontface;
    IDWriteFont *font, *font2;
    IDWriteFactory *factory;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();
    EXPECT_REF(factory, 1);

    /* system collection takes factory reference */
    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "got %#lx\n", hr);

    EXPECT_REF(collection, 1);
    EXPECT_REF(factory, 2);

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection2, FALSE);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(collection2 == collection, "expected same collection\n");

    EXPECT_REF(collection, 2);
    EXPECT_REF(factory, 2);

    IDWriteFontCollection_Release(collection2);

    IDWriteFontCollection_AddRef(collection);
    EXPECT_REF(collection, 2);
    EXPECT_REF(factory, 2);
    IDWriteFontCollection_Release(collection);

    EXPECT_REF(collection, 1);

    /* family takes collection reference */
    hr = IDWriteFontCollection_GetFontFamily(collection, 0, &family);
    ok(hr == S_OK, "got %#lx\n", hr);

    EXPECT_REF(family, 1);
    EXPECT_REF(collection, 2);
    EXPECT_REF(factory, 2);

    hr = IDWriteFontCollection_GetFontFamily(collection, 0, &family2);
    ok(hr == S_OK, "got %#lx\n", hr);

    EXPECT_REF(family2, 1);
    EXPECT_REF(collection, 3);
    EXPECT_REF(factory, 2);

    IDWriteFontFamily_Release(family2);

    EXPECT_REF(family, 1);
    EXPECT_REF(collection, 2);
    EXPECT_REF(factory, 2);

    /* font takes family reference */
    hr = IDWriteFontFamily_GetFirstMatchingFont(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font);
    ok(hr == S_OK, "got %#lx\n", hr);

    EXPECT_REF(family, 2);
    EXPECT_REF(collection, 2);
    EXPECT_REF(factory, 2);

    hr = IDWriteFont_GetFontFamily(font, &family2);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(family2 == family, "unexpected family pointer\n");
    IDWriteFontFamily_Release(family2);

    EXPECT_REF(font, 1);
    EXPECT_REF(factory, 2);

    /* Fontface takes factory reference and nothing else. */
    hr = IDWriteFont_CreateFontFace(font, &fontface);
    ok(hr == S_OK, "got %#lx\n", hr);

    EXPECT_REF(font, 1);
    EXPECT_REF_BROKEN(fontface, 1, 2);
    EXPECT_REF(family, 2);
    EXPECT_REF(collection, 2);
    EXPECT_REF_BROKEN(factory, 3, 2);

    /* get font from fontface */
    hr = IDWriteFontCollection_GetFontFromFontFace(collection, fontface, &font2);
    ok(hr == S_OK, "got %#lx\n", hr);

    EXPECT_REF(font, 1);
    EXPECT_REF(font2, 1);
    EXPECT_REF_BROKEN(fontface, 1, 2);
    EXPECT_REF(family, 2);
    EXPECT_REF(collection, 3);
    EXPECT_REF_BROKEN(factory, 3, 2);

    IDWriteFont_Release(font2);
    IDWriteFontFace_Release(fontface);

    EXPECT_REF(font, 1);
    EXPECT_REF(family, 2);
    EXPECT_REF(collection, 2);
    EXPECT_REF(factory, 2);

    IDWriteFont_Release(font);

    EXPECT_REF(family, 1);
    EXPECT_REF(collection, 2);
    EXPECT_REF(factory, 2);

    /* Matching fonts list takes family reference. */
    hr = IDWriteFontFamily_GetMatchingFonts(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &fontlist);
    ok(hr == S_OK, "got %#lx\n", hr);

    EXPECT_REF(family, 2);
    EXPECT_REF(collection, 2);
    EXPECT_REF(factory, 2);

    hr = IDWriteFontFamily_GetMatchingFonts(family, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &fontlist2);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(fontlist2 != fontlist, "unexpected font list\n");
    IDWriteFontList_Release(fontlist2);

    IDWriteFontList_Release(fontlist);

    IDWriteFontFamily_Release(family);
    EXPECT_REF(collection, 1);

    EXPECT_REF(factory, 2);
    ref = IDWriteFontCollection_Release(collection);
    ok(ref == 0, "collection not released, %lu\n", ref);
    EXPECT_REF(factory, 1);

    /* GDI interop object takes factory reference */
    hr = IDWriteFactory_GetGdiInterop(factory, &interop);
    ok(hr == S_OK, "got %#lx\n", hr);
    EXPECT_REF(interop, 1);
    EXPECT_REF(factory, 2);

    hr = IDWriteFactory_GetGdiInterop(factory, &interop2);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(interop == interop2, "got unexpected interop pointer\n");

    EXPECT_REF(interop, 2);
    EXPECT_REF(factory, 2);

    IDWriteGdiInterop_Release(interop2);
    ref = IDWriteGdiInterop_Release(interop);
    ok(ref == 0, "interop not released, %lu\n", ref);

    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

struct testowner_object
{
    IUnknown IUnknown_iface;
    LONG ref;
};

static inline struct testowner_object *impl_from_IUnknown(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, struct testowner_object, IUnknown_iface);
}

static HRESULT WINAPI testowner_QueryInterface(IUnknown *iface, REFIID riid, void **obj)
{
    if (IsEqualIID(riid, &IID_IUnknown)) {
        *obj = iface;
        IUnknown_AddRef(iface);
        return S_OK;
    }

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI testowner_AddRef(IUnknown *iface)
{
    struct testowner_object *object = impl_from_IUnknown(iface);
    return InterlockedIncrement(&object->ref);
}

static ULONG WINAPI testowner_Release(IUnknown *iface)
{
    struct testowner_object *object = impl_from_IUnknown(iface);
    return InterlockedDecrement(&object->ref);
}

static const IUnknownVtbl testownervtbl = {
    testowner_QueryInterface,
    testowner_AddRef,
    testowner_Release,
};

static void testowner_init(struct testowner_object *object)
{
    object->IUnknown_iface.lpVtbl = &testownervtbl;
    object->ref = 1;
}

static void check_gdi_bold_advances(IDWriteFontResource *resource)
{
    static const struct
    {
        FLOAT size, ppdip;
        INT32 regular, bold;
    } cases[] =
    {
        {12.0f, 1.0f, 500, 583},
        {20.0f, 1.0f, 550, 600},
        {40.0f, 1.0f, 525, 550},
        {64.0f, 1.0f, 531, 547},
        {96.0f, 1.0f, 521, 531},
        {128.0f, 1.0f, 523, 531},
        {256.0f, 1.0f, 523, 527},
        {37.0f, 1.5f, 518, 536},
    };
    const DWRITE_FONT_AXIS_VALUE width = { DWRITE_FONT_AXIS_TAG_WIDTH, 87.5f };
    const UINT16 glyph = 1;
    unsigned int i, bold, natural;
    IDWriteFontFace5 *face;
    HRESULT hr;

    for (bold = 0; bold < 2; ++bold)
    {
        hr = IDWriteFontResource_CreateFontFace(resource, bold ? DWRITE_FONT_SIMULATIONS_BOLD :
                DWRITE_FONT_SIMULATIONS_NONE, &width, 1, &face);
        ok(hr == S_OK, "Creating GDI advance face %u returned %#lx.\n", bold, hr);
        if (FAILED(hr)) continue;

        for (i = 0; i < ARRAY_SIZE(cases); ++i)
        {
            for (natural = 0; natural < 2; ++natural)
            {
                INT32 expected = bold ? cases[i].bold : cases[i].regular;
                DWRITE_GLYPH_METRICS metrics;
                INT32 advance;

                hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, cases[i].size, cases[i].ppdip,
                        NULL, natural, FALSE, 1, &glyph, &advance);
                ok(hr == S_OK, "Reading GDI advance %u/%u/%u returned %#lx.\n", bold, i, natural, hr);
                if (SUCCEEDED(hr))
                    ok(advance == expected, "GDI advance %u/%u/%u was %d, expected %d.\n",
                            bold, i, natural, advance, expected);

                hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, cases[i].size, cases[i].ppdip,
                        NULL, natural, &glyph, 1, &metrics, FALSE);
                ok(hr == S_OK, "Reading GDI metrics %u/%u/%u returned %#lx.\n", bold, i, natural, hr);
                if (SUCCEEDED(hr))
                    ok(metrics.advanceWidth == expected, "GDI metric advance %u/%u/%u was %u, expected %d.\n",
                            bold, i, natural, metrics.advanceWidth, expected);
            }
        }
        IDWriteFontFace5_Release(face);
    }
}

static void check_gdi_wide_placements(IDWriteFactory6 *factory, IDWriteFontResource *resource)
{
    static const WCHAR text[] = L"AB";
    static const DWRITE_MATRIX transforms[] =
    {
        {1.5f, 0.0f, 0.0f, 1.5f, 0.0f, 0.0f},
        {0.0f, 1.5f, -1.5f, 0.0f, 0.0f, 0.0f},
        {-1.5f, 0.0f, 0.0f, 1.5f, 0.0f, 0.0f},
    };
    static const INT32 expected_advances[][2] = {{940, 1422}, {952, 1434}};
    const DWRITE_FONT_AXIS_VALUE width = {DWRITE_FONT_AXIS_TAG_WIDTH, 87.5f};
    const DWRITE_SCRIPT_ANALYSIS analysis = {0};
    DWRITE_SHAPING_TEXT_PROPERTIES text_props[2];
    DWRITE_SHAPING_GLYPH_PROPERTIES glyph_props[2];
    DWRITE_GLYPH_OFFSET offsets[2];
    UINT16 clusters[2], glyphs[2];
    IDWriteTextAnalyzer *analyzer;
    IDWriteFontFace5 *face;
    UINT32 bold, natural, count, i;
    FLOAT advances[2];
    HRESULT hr;

    hr = IDWriteFactory6_CreateTextAnalyzer(factory, &analyzer);
    ok(hr == S_OK, "Creating a text analyzer returned %#lx.\n", hr);
    if (FAILED(hr)) return;

    for (bold = 0; bold < 2; ++bold)
    {
        hr = IDWriteFontResource_CreateFontFace(resource, bold ? DWRITE_FONT_SIMULATIONS_BOLD :
                DWRITE_FONT_SIMULATIONS_NONE, &width, 1, &face);
        ok(hr == S_OK, "Creating the wide advance face %u returned %#lx.\n", bold, hr);
        if (FAILED(hr)) continue;
        count = 0;
        hr = IDWriteTextAnalyzer_GetGlyphs(analyzer, text, 2, (IDWriteFontFace *)face, FALSE, FALSE,
                &analysis, L"en-us", NULL, NULL, NULL, 0, ARRAY_SIZE(glyphs), clusters, text_props,
                glyphs, glyph_props, &count);
        ok(hr == S_OK && count == 2, "Shaping the wide glyphs returned %#lx and %u glyphs.\n", hr, count);
        if (SUCCEEDED(hr) && count == 2)
        {
            for (natural = 0; natural < 2; ++natural)
            {
                hr = IDWriteTextAnalyzer_GetGdiCompatibleGlyphPlacements(analyzer, text, clusters, text_props,
                        2, glyphs, glyph_props, count, (IDWriteFontFace *)face, 37.0f, 1.5f, NULL, natural,
                        FALSE, FALSE, &analysis, L"en-us", NULL, NULL, 0, advances, offsets);
                ok(hr == S_OK, "Reading GDI placements %u/%u returned %#lx.\n", bold, natural, hr);
                if (SUCCEEDED(hr))
                {
                    ok(float_eq(advances[0], (53 + bold) / 1.5f), "Placement %u/%u for A was %.8f.\n",
                            bold, natural, advances[0]);
                    ok(float_eq(advances[1], (79 + bold) / 1.5f), "Placement %u/%u for B was %.8f.\n",
                            bold, natural, advances[1]);
                }

                for (i = 0; i < ARRAY_SIZE(transforms); ++i)
                {
                    DWRITE_GLYPH_METRICS metrics[2];
                    INT32 design[2];

                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, 37.0f, 1.5f, &transforms[i], natural,
                            FALSE, count, glyphs, design);
                    ok(hr == S_OK, "Transformed GDI advances %u/%u/%u returned %#lx.\n", bold, natural, i, hr);
                    if (SUCCEEDED(hr))
                        ok(design[0] == expected_advances[bold][0] && design[1] == expected_advances[bold][1],
                                "Transformed GDI advances %u/%u/%u were %d and %d.\n", bold, natural, i,
                                design[0], design[1]);

                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 37.0f, 1.5f, &transforms[i], natural,
                            glyphs, count, metrics, FALSE);
                    ok(hr == S_OK, "Transformed GDI metrics %u/%u/%u returned %#lx.\n", bold, natural, i, hr);
                    if (SUCCEEDED(hr))
                        ok(metrics[0].advanceWidth == expected_advances[bold][0] &&
                                metrics[1].advanceWidth == expected_advances[bold][1],
                                "Transformed GDI widths %u/%u/%u were %u and %u.\n", bold, natural, i,
                                metrics[0].advanceWidth, metrics[1].advanceWidth);

                    hr = IDWriteTextAnalyzer_GetGdiCompatibleGlyphPlacements(analyzer, text, clusters, text_props,
                            2, glyphs, glyph_props, count, (IDWriteFontFace *)face, 37.0f, 1.5f, &transforms[i],
                            natural, FALSE, FALSE, &analysis, L"en-us", NULL, NULL, 0, advances, offsets);
                    ok(hr == S_OK, "Transformed GDI placements %u/%u/%u returned %#lx.\n", bold, natural, i, hr);
                    if (SUCCEEDED(hr))
                        ok(float_eq(advances[0], (78 + bold) / 2.25f) && float_eq(advances[1], (118 + bold) / 2.25f),
                                "Transformed GDI placements %u/%u/%u were %.8f and %.8f.\n", bold, natural, i,
                                advances[0], advances[1]);
                }
            }
        }
        IDWriteFontFace5_Release(face);
    }
    IDWriteTextAnalyzer_Release(analyzer);
}

static void check_gdi_vertical_bearing_rounding(IDWriteFontFace5 *face, BOOL bold)
{
    static const struct bearing_case
    {
        UINT16 size;
        UINT16 glyph;
        INT32 top;
        INT32 bottom;
    }
    regular_cases[] =
    {
        {80, 2, 200, 162},
        {242, 1, 198, 360},
        {398, 1, 199, 362},
        {401, 2, 199, 160},
        {409, 1, 200, 359},
        {724, 1, 200, 360},
    },
    bold_cases[] =
    {
        {665, 0, 200, 802},
        {796, 0, 200, 801},
    };
    const struct bearing_case *cases = bold ? bold_cases : regular_cases;
    unsigned int i, mode, count = bold ? ARRAY_SIZE(bold_cases) : ARRAY_SIZE(regular_cases);
    DWRITE_GLYPH_METRICS metric;
    HRESULT hr;

    for (i = 0; i < count; ++i)
        for (mode = 0; mode < 2; ++mode)
        {
            hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, cases[i].size, 1.0f, NULL, mode,
                    &cases[i].glyph, 1, &metric, FALSE);
            ok(hr == S_OK, "Reading GDI vertical bearing rounding %u/%u/%u returned %#lx.\n",
                    bold, cases[i].size, mode, hr);
            if (SUCCEEDED(hr))
            {
                ok(metric.topSideBearing == cases[i].top,
                        "Rounded GDI top bearing %u/%u/%u was %d, expected %d.\n",
                        bold, cases[i].size, mode, metric.topSideBearing, cases[i].top);
                ok(metric.bottomSideBearing == cases[i].bottom,
                        "Rounded GDI bottom bearing %u/%u/%u was %d, expected %d.\n",
                        bold, cases[i].size, mode, metric.bottomSideBearing, cases[i].bottom);
            }
        }
}

static void check_sideways_advances(IDWriteFactory6 *factory, IDWriteFontResource *resource, unsigned int variant)
{
    static const WCHAR text[] = L"AB";
    static const DWRITE_MATRIX double_scale = {2.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f};
    static const UINT16 glyph_indices[] = {1, 2};
    static const INT32 design_advances[][2] = {{1400, 1400}, {1200, 900}, {1150, 860}};
    static const INT32 gdi_advances[][2][2] =
    {
        {{1393, 1393}, {1411, 1411}},
        {{1196, 893}, {1214, 911}},
        {{1143, 857}, {1161, 875}}
    };
    static const INT32 placement_pixels[][2] = {{77, 77}, {66, 50}, {63, 48}};
    const DWRITE_FONT_AXIS_VALUE width = {DWRITE_FONT_AXIS_TAG_WIDTH, 87.5f};
    const DWRITE_SCRIPT_ANALYSIS analysis = {0};
    DWRITE_SHAPING_TEXT_PROPERTIES text_props[2];
    DWRITE_SHAPING_GLYPH_PROPERTIES glyph_props[2];
    DWRITE_GLYPH_OFFSET offsets[2];
    UINT16 clusters[2], glyphs[2];
    IDWriteTextAnalyzer *analyzer;
    IDWriteFontFace5 *face;
    unsigned int bold, natural, i;
    INT32 advances[2], blank_advance = -1;
    FLOAT placements[2];
    UINT32 count;
    HRESULT hr;

    hr = IDWriteFactory6_CreateTextAnalyzer(factory, &analyzer);
    ok(hr == S_OK, "Creating the sideways text analyzer returned %#lx.\n", hr);
    if (FAILED(hr)) return;

    for (bold = 0; bold < 2; ++bold)
    {
        hr = IDWriteFontResource_CreateFontFace(resource, bold ? DWRITE_FONT_SIMULATIONS_BOLD :
                DWRITE_FONT_SIMULATIONS_NONE, &width, 1, &face);
        ok(hr == S_OK, "Creating the sideways face %u returned %#lx.\n", bold, hr);
        if (FAILED(hr)) continue;

        {
            static const INT32 vertical_origins[] = {840, 740};
            static const INT32 bottom_bearings[] = {360, 160};
            static const UINT16 blank_glyph = 0;
            DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyph_indices)];
            INT32 advance;

            hr = IDWriteFontFace5_GetDesignGlyphMetrics(face, glyph_indices, ARRAY_SIZE(glyph_indices), metrics, TRUE);
            ok(hr == S_OK, "Reading design vertical bearings %u returned %#lx.\n", bold, hr);
            if (SUCCEEDED(hr))
                for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                {
                    ok(metrics[i].advanceHeight == design_advances[variant][i] + 20 * bold,
                            "Design advance height %u/%u/%u was %u.\n", variant, bold, i, metrics[i].advanceHeight);
                    if (variant == 1)
                    {
                        ok(metrics[i].verticalOriginY == vertical_origins[i] + 20 * bold,
                                "Design vertical origin %u/%u was %d.\n", bold, i, metrics[i].verticalOriginY);
                        ok(metrics[i].topSideBearing == 200,
                                "Design top bearing %u/%u was %d.\n", bold, i, metrics[i].topSideBearing);
                        ok(metrics[i].bottomSideBearing == bottom_bearings[i],
                                "Design bottom bearing %u/%u was %d.\n", bold, i, metrics[i].bottomSideBearing);
                    }
                }

            if (variant == 0 && SUCCEEDED(hr))
            {
                static const DWRITE_MATRIX transform = {0.5f, 0.5f, -0.5f, 0.5f, 0.0f, 0.0f};
                INT32 origins[ARRAYSIZE(metrics)] = {metrics[0].verticalOriginY, metrics[1].verticalOriginY};
                unsigned int sideways;

                for (sideways = 0; sideways < 2; ++sideways)
                {
                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 22.0f, 1.25f, &transform, FALSE,
                            glyph_indices, ARRAY_SIZE(glyph_indices), metrics, sideways);
                    ok(hr == S_OK, "Reading fallback affine GDI vertical origins %u/%u returned %#lx.\n",
                            bold, sideways, hr);
                    if (SUCCEEDED(hr))
                        for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                        {
                            ok(metrics[i].verticalOriginY == origins[i],
                                    "Fallback affine GDI vertical origin %u/%u/%u was %d, expected %d.\n",
                                    bold, sideways, i, metrics[i].verticalOriginY, origins[i]);
                            ok(metrics[i].advanceHeight == design_advances[variant][i] + 20 * bold,
                                    "Fallback affine GDI advance height %u/%u/%u was %u, expected %u.\n",
                                    bold, sideways, i, metrics[i].advanceHeight, design_advances[variant][i] + 20 * bold);
                        }
                }
            }

            if (variant == 1)
            {
                static const DWRITE_MATRIX double_width = {2.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
                static const DWRITE_MATRIX transforms[] =
                {
                    {0.5f, 0.5f, -0.5f, 0.5f, 0.0f, 0.0f},
                    {1.0f, 0.25f, 0.5f, 1.0f, 0.0f, 0.0f},
                };
                static const DWRITE_MATRIX shears[] =
                {
                    {1.5f, 0.5f, 0.0f, 0.75f, 0.0f, 0.0f},
                    {1.5f, 0.0f, 0.5f, 0.75f, 0.0f, 0.0f},
                };
                static const UINT32 shear_heights[][2][2] =
                {
                    {{1190, 903}, {1190, 903}},
                    {{1231, 944}, {1210, 923}},
                };
                static const INT32 expected[2][2] = {{836, 727}, {836, 745}};
                unsigned int transform, sideways;

                check_gdi_vertical_bearing_rounding(face, bold);
                if (!bold)
                {
                    static const INT32 top[] = {212, 182};
                    static const INT32 bottom[] = {364, 182};

                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 22.0f, 1.5f, NULL, FALSE,
                            glyph_indices, ARRAY_SIZE(glyph_indices), metrics, FALSE);
                    ok(hr == S_OK, "Reading GDI vertical top bearings returned %#lx.\n", hr);
                    if (SUCCEEDED(hr))
                        for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                        {
                            ok(metrics[i].topSideBearing == top[i], "GDI top bearing %u was %d, expected %d.\n",
                                    i, metrics[i].topSideBearing, top[i]);
                            ok(metrics[i].bottomSideBearing == bottom[i],
                                    "GDI bottom bearing %u was %d, expected %d.\n", i,
                                    metrics[i].bottomSideBearing, bottom[i]);
                        }
                }
                if (bold)
                {
                    static const FLOAT sizes[] = {33.0f, 56.0f, 50.0f, 101.0f, 151.0f, 201.0f};
                    static const INT32 top[] = {182, 179, 200, 178, 179, 179};
                    static const INT32 bearings[] = {212, 179};
                    unsigned int sample, mode;

                    for (sample = 0; sample < ARRAY_SIZE(sizes); ++sample)
                        for (mode = 0; mode < 2; ++mode)
                        {
                            hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, sizes[sample], 1.0f, NULL,
                                    mode, glyph_indices + 1, 1, metrics, FALSE);
                            ok(hr == S_OK, "Reading bold GDI bottom bearing %u/%u returned %#lx.\n",
                                    sample, mode, hr);
                            if (SUCCEEDED(hr))
                            {
                                if (sample < ARRAY_SIZE(bearings))
                                    ok(metrics[0].bottomSideBearing == bearings[sample],
                                            "Bold GDI bottom bearing %u/%u was %d, expected %d.\n",
                                            sample, mode, metrics[0].bottomSideBearing, bearings[sample]);
                                ok(metrics[0].topSideBearing == top[sample],
                                        "Bold GDI top bearing %u/%u was %d, expected %d.\n",
                                        sample, mode, metrics[0].topSideBearing, top[sample]);
                            }
                        }
                }
                for (sideways = 0; sideways < 2; ++sideways)
                {
                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 22.0f, 1.25f, &double_width, FALSE,
                            glyph_indices, ARRAY_SIZE(glyph_indices), metrics, sideways);
                    ok(hr == S_OK, "Reading GDI vertical origins %u/%u returned %#lx.\n", bold, sideways, hr);
                    if (SUCCEEDED(hr))
                        for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                            ok(metrics[i].verticalOriginY == expected[sideways][i],
                                    "GDI vertical origin %u/%u/%u was %d, expected %d.\n",
                                    bold, sideways, i, metrics[i].verticalOriginY, expected[sideways][i]);

                    for (transform = 0; transform < ARRAY_SIZE(transforms); ++transform)
                    {
                        hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 22.0f, 1.25f,
                                &transforms[transform], FALSE, glyph_indices, ARRAY_SIZE(glyph_indices), metrics,
                                sideways);
                        ok(hr == S_OK, "Reading affine GDI vertical origins %u/%u/%u returned %#lx.\n",
                                bold, sideways, transform, hr);
                        if (SUCCEEDED(hr))
                            for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                            {
                                ok(metrics[i].verticalOriginY == vertical_origins[i] + 20 * bold,
                                        "Affine GDI vertical origin %u/%u/%u/%u was %d, expected %d.\n",
                                        bold, sideways, transform, i, metrics[i].verticalOriginY,
                                        vertical_origins[i] + 20 * bold);
                                ok(metrics[i].advanceHeight == design_advances[variant][i] + 20 * bold,
                                        "Affine GDI advance height %u/%u/%u/%u was %u, expected %u.\n",
                                        bold, sideways, transform, i, metrics[i].advanceHeight,
                                        design_advances[variant][i] + 20 * bold);
                            }
                    }

                    for (transform = 0; transform < ARRAY_SIZE(shears); ++transform)
                        for (natural = 0; natural < 2; ++natural)
                        {
                            hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 26.0f, 1.25f,
                                    &shears[transform], natural, glyph_indices, ARRAY_SIZE(glyph_indices), metrics, sideways);
                            ok(hr == S_OK, "Reading sheared GDI advance height %u/%u/%u/%u returned %#lx.\n",
                                    bold, sideways, transform, natural, hr);
                            if (SUCCEEDED(hr))
                                for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                                    ok(metrics[i].advanceHeight == shear_heights[bold][sideways][i],
                                            "Sheared GDI advance height %u/%u/%u/%u/%u was %u, expected %u.\n",
                                            bold, sideways, transform, natural, i, metrics[i].advanceHeight,
                                            shear_heights[bold][sideways][i]);
                        }
                }
            }

            hr = IDWriteFontFace5_GetDesignGlyphAdvances(face, 1, &blank_glyph, &advance, TRUE);
            ok(hr == S_OK, "Reading sideways blank advance %u/%u returned %#lx.\n", variant, bold, hr);
            if (SUCCEEDED(hr))
            {
                if (!bold)
                    blank_advance = advance;
                else if (blank_advance >= 0)
                    ok(advance == blank_advance, "Bold sideways blank advance %u was %d, expected %d.\n",
                            variant, advance, blank_advance);
            }
        }

        hr = IDWriteFontFace5_GetDesignGlyphAdvances(face, ARRAY_SIZE(glyph_indices), glyph_indices, advances, TRUE);
        ok(hr == S_OK, "Reading sideways design advances %u returned %#lx.\n", bold, hr);
        if (SUCCEEDED(hr))
            for (i = 0; i < ARRAY_SIZE(advances); ++i)
                ok(advances[i] == design_advances[variant][i] + 20 * bold,
                        "Sideways design advance %u/%u was %d.\n", bold, i, advances[i]);

        count = 0;
        hr = IDWriteTextAnalyzer_GetGlyphs(analyzer, text, 2, (IDWriteFontFace *)face, TRUE, FALSE, &analysis,
                L"en-us", NULL, NULL, NULL, 0, ARRAY_SIZE(glyphs), clusters, text_props, glyphs, glyph_props, &count);
        ok(hr == S_OK && count == 2, "Shaping the sideways glyphs returned %#lx and %u glyphs.\n", hr, count);
        if (SUCCEEDED(hr) && count == 2)
        {
            hr = IDWriteTextAnalyzer_GetGlyphPlacements(analyzer, text, clusters, text_props, 2, glyphs,
                    glyph_props, count, (IDWriteFontFace *)face, 20.0f, TRUE, FALSE, &analysis, L"en-us",
                    NULL, NULL, 0, placements, offsets);
            ok(hr == S_OK, "Reading natural sideways placements %u returned %#lx.\n", bold, hr);
            if (SUCCEEDED(hr))
                for (i = 0; i < count; ++i)
                    ok(float_eq(placements[i], (design_advances[variant][i] + 20 * bold) * 0.02f),
                            "Natural sideways placement %u/%u was %.8f.\n", bold, i, placements[i]);

            for (natural = 0; natural < 2; ++natural)
            {
                hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, 37.0f, 1.5f, NULL, natural, TRUE,
                        count, glyphs, advances);
                ok(hr == S_OK, "Reading sideways GDI advances %u/%u returned %#lx.\n", bold, natural, hr);
                if (SUCCEEDED(hr))
                    for (i = 0; i < count; ++i)
                        ok(advances[i] == gdi_advances[variant][bold][i],
                                "Sideways GDI advance %u/%u/%u was %d.\n", bold, natural, i, advances[i]);

                hr = IDWriteTextAnalyzer_GetGdiCompatibleGlyphPlacements(analyzer, text, clusters, text_props,
                        2, glyphs, glyph_props, count, (IDWriteFontFace *)face, 37.0f, 1.5f, NULL, natural,
                        TRUE, FALSE, &analysis, L"en-us", NULL, NULL, 0, placements, offsets);
                ok(hr == S_OK, "Reading sideways GDI placements %u/%u returned %#lx.\n", bold, natural, hr);
                if (SUCCEEDED(hr))
                    for (i = 0; i < count; ++i)
                        ok(float_eq(placements[i], (placement_pixels[variant][i] + bold) / 1.5f),
                                "Sideways GDI placement %u/%u/%u was %.8f.\n", bold, natural, i, placements[i]);

                if (variant == 1)
                {
                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, 55.0f, 1.0f, NULL, natural, TRUE,
                            count, glyphs, advances);
                    ok(hr == S_OK, "Reading half-pixel GDI advances %u/%u returned %#lx.\n", bold, natural, hr);
                    if (SUCCEEDED(hr))
                        ok(advances[1] == (bold ? 909 : 891), "Half-pixel GDI advance %u/%u was %d.\n",
                                bold, natural, advances[1]);

                    hr = IDWriteTextAnalyzer_GetGdiCompatibleGlyphPlacements(analyzer, text, clusters, text_props,
                            2, glyphs, glyph_props, count, (IDWriteFontFace *)face, 22.0f, 1.25f, &double_scale,
                            natural, TRUE, FALSE, &analysis, L"en-us", NULL, NULL, 0, placements, offsets);
                    ok(hr == S_OK, "Reading half-pixel GDI placements %u/%u returned %#lx.\n", bold, natural, hr);
                    if (SUCCEEDED(hr))
                        ok(float_eq(placements[1], (49 + bold) / 2.5f),
                                "Half-pixel GDI placement %u/%u was %.8f.\n", bold, natural, placements[1]);
                }
            }
        }
        IDWriteFontFace5_Release(face);
    }
    IDWriteTextAnalyzer_Release(analyzer);
}

static void check_nonuniform_sideways_advances(IDWriteFactory6 *factory, IDWriteFontResource *resource,
        unsigned int variant)
{
    static const WCHAR text[] = L"AB";
    static const DWRITE_MATRIX transforms[] =
    {
        {1.5f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, -1.5f, 0.0f, 0.0f, 0.0f}
    };
    static const struct
    {
        INT32 advance;
        float placement;
    }
    expected[][2][2] =
    {
        {{{1188, 26.4f}, {1200, 26.136f}}, {{1212, 27.192f}, {1236, 26.664f}}},
        {{{2036, 22.3974609375f}, {2085, 21.87109375f}}, {{2085, 23.203125f}, {2160, 22.3974609375f}}},
        {{{1150, 25.3f}, {1150, 25.3f}}, {{1150, 25.3f}, {1150, 25.3f}}},
        {{{1200, 26.4f}, {1200, 26.4f}}, {{1200, 26.4f}, {1200, 26.4f}}}
    };
    static const UINT32 heights[][2][3][2] =
    {
        {{{1200, 1188}, {1188, 1200}, {1214, 1214}}, {{1236, 1212}, {1212, 1236}, {1250, 1250}}},
        {{{2085, 2036}, {2036, 2085}, {2048, 2048}}, {{2160, 2085}, {2085, 2160}, {2121, 2121}}},
        {{{1150, 1150}, {1150, 1150}, {1150, 1150}}, {{1150, 1150}, {1150, 1150}, {1150, 1150}}},
        {{{1200, 1200}, {1200, 1200}, {1200, 1200}}, {{1200, 1200}, {1200, 1200}, {1200, 1200}}}
    };
    const DWRITE_FONT_AXIS_VALUE width = {DWRITE_FONT_AXIS_TAG_WIDTH, 87.5f};
    const DWRITE_SCRIPT_ANALYSIS analysis = {0};
    DWRITE_SHAPING_TEXT_PROPERTIES text_props[2];
    DWRITE_SHAPING_GLYPH_PROPERTIES glyph_props[2];
    DWRITE_GLYPH_METRICS metrics[2];
    DWRITE_GLYPH_OFFSET offsets[2];
    UINT16 clusters[2], glyphs[2];
    IDWriteTextAnalyzer *analyzer;
    IDWriteFontFace5 *face;
    unsigned int bold, natural, i, sideways;
    INT32 advances[2];
    FLOAT placements[2];
    UINT32 count;
    HRESULT hr;

    hr = IDWriteFactory6_CreateTextAnalyzer(factory, &analyzer);
    ok(hr == S_OK, "Creating the nonuniform text analyzer returned %#lx.\n", hr);
    if (FAILED(hr)) return;

    for (bold = 0; bold < 2; ++bold)
    {
        hr = IDWriteFontResource_CreateFontFace(resource, bold ? DWRITE_FONT_SIMULATIONS_BOLD :
                DWRITE_FONT_SIMULATIONS_NONE, variant == 3 ? NULL : &width, variant != 3, &face);
        ok(hr == S_OK, "Creating the nonuniform test face %u/%u returned %#lx.\n", variant, bold, hr);
        if (FAILED(hr)) continue;

        count = 0;
        hr = IDWriteTextAnalyzer_GetGlyphs(analyzer, text, 2, (IDWriteFontFace *)face, TRUE, FALSE, &analysis,
                L"en-us", NULL, NULL, NULL, 0, ARRAY_SIZE(glyphs), clusters, text_props, glyphs, glyph_props, &count);
        ok(hr == S_OK && count == 2, "Shaping the nonuniform test glyphs returned %#lx and %u glyphs.\n", hr, count);
        if (SUCCEEDED(hr) && count == 2)
        {
            if (variant < 2)
            {
                static const FLOAT edge_sizes[] = {17.921875f, 12.1875f};
                static const INT32 edge_heights[][2] = {{1172, 1228}, {2017, 2185}};

                for (natural = 0; natural < 2; ++natural)
                {
                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, edge_sizes[variant], 1.0f, &transforms[1],
                            natural, glyphs, 1, metrics, TRUE);
                    ok(hr == S_OK, "Reading rounded GDI vertical metrics %u/%u/%u returned %#lx.\n",
                            variant, bold, natural, hr);
                    if (SUCCEEDED(hr))
                        ok(metrics[0].advanceHeight == edge_heights[variant][bold],
                                "Rounded GDI vertical height %u/%u/%u was %u.\n",
                                variant, bold, natural, metrics[0].advanceHeight);

                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, edge_sizes[variant], 1.0f, &transforms[1],
                            natural, TRUE, 1, glyphs, advances);
                    ok(hr == S_OK, "Reading rounded GDI vertical advances %u/%u/%u returned %#lx.\n",
                            variant, bold, natural, hr);
                    if (SUCCEEDED(hr))
                        ok(advances[0] == edge_heights[variant][bold], "Rounded GDI vertical advance %u/%u/%u was %d.\n",
                                variant, bold, natural, advances[0]);
                }
            }
            for (i = 0; i < ARRAY_SIZE(transforms); ++i)
            {
                for (natural = 0; natural < 2; ++natural)
                {
                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, 22.0f, 1.25f, &transforms[i],
                            natural, TRUE, count, glyphs, advances);
                    ok(hr == S_OK, "Reading nonuniform GDI advances returned %#lx.\n", hr);
                    if (SUCCEEDED(hr))
                        ok(advances[0] == expected[variant][bold][i].advance,
                                "Nonuniform GDI advance %u/%u/%u/%u was %d.\n",
                                variant, bold, i, natural, advances[0]);

                    hr = IDWriteTextAnalyzer_GetGdiCompatibleGlyphPlacements(analyzer, text, clusters, text_props,
                            2, glyphs, glyph_props, count, (IDWriteFontFace *)face, 22.0f, 1.25f, &transforms[i],
                            natural, TRUE, FALSE, &analysis, L"en-us", NULL, NULL, 0, placements, offsets);
                    ok(hr == S_OK, "Reading nonuniform GDI placements returned %#lx.\n", hr);
                    if (SUCCEEDED(hr))
                        ok(float_eq(placements[0], expected[variant][bold][i].placement),
                                "Nonuniform GDI placement %u/%u/%u/%u was %.8f.\n",
                                variant, bold, i, natural, placements[0]);
                }
            }
            for (i = 0; i < ARRAY_SIZE(heights[0][0]); ++i)
            {
                const DWRITE_MATRIX *transform = i < ARRAY_SIZE(transforms) ? &transforms[i] : NULL;

                for (natural = 0; natural < 2; ++natural)
                    for (sideways = 0; sideways < 2; ++sideways)
                    {
                        hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 22.0f, 1.25f, transform, natural,
                                glyphs, count, metrics, sideways);
                        ok(hr == S_OK, "Reading GDI advance heights returned %#lx.\n", hr);
                        if (SUCCEEDED(hr))
                            ok(metrics[0].advanceHeight == heights[variant][bold][i][sideways],
                                    "GDI advance height %u/%u/%u/%u/%u was %u.\n",
                                    variant, bold, i, natural, sideways, metrics[0].advanceHeight);
                    }
            }
        }
        IDWriteFontFace5_Release(face);
    }
    IDWriteTextAnalyzer_Release(analyzer);
}

static void check_variable_oblique_bearings(IDWriteFactory *factory, IDWriteFontFile *file)
{
    static const FLOAT weights[] = {400.0f, 100.0f, 900.0f};
    static const INT32 right[][2][2] =
    {
        {{-192, -158}, {-199, -165}},
        {{-182, -148}, {-189, -155}},
        {{-209, -175}, {-216, -182}},
    };
    static const UINT16 glyphs[] = {1, 2};
    IDWriteFontResource *resource;
    IDWriteFactory6 *factory6;
    unsigned int i, bold, glyph;
    HRESULT hr;

    hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory6, (void **)&factory6);
    if (FAILED(hr))
    {
        win_skip("Font resources are unavailable.\n");
        return;
    }
    hr = IDWriteFactory6_CreateFontResource(factory6, file, 0, &resource);
    ok(hr == S_OK, "Creating the variable oblique resource returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;

    for (i = 0; i < ARRAY_SIZE(weights); ++i)
    {
        const DWRITE_FONT_AXIS_VALUE axis = {DWRITE_FONT_AXIS_TAG_WEIGHT, weights[i]};

        for (bold = 0; bold < 2; ++bold)
        {
            DWRITE_FONT_SIMULATIONS simulations = DWRITE_FONT_SIMULATIONS_OBLIQUE;
            DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
            IDWriteFontFace5 *face;

            if (bold) simulations |= DWRITE_FONT_SIMULATIONS_BOLD;
            hr = IDWriteFontResource_CreateFontFace(resource, simulations, &axis, 1, &face);
            ok(hr == S_OK, "Creating variable oblique face %u/%u returned %#lx.\n", i, bold, hr);
            if (FAILED(hr)) continue;
            hr = IDWriteFontFace5_GetDesignGlyphMetrics(face, glyphs, ARRAY_SIZE(glyphs), metrics, FALSE);
            ok(hr == S_OK, "Reading variable oblique bearings %u/%u returned %#lx.\n", i, bold, hr);
            if (SUCCEEDED(hr))
            {
                for (glyph = 0; glyph < ARRAY_SIZE(glyphs); ++glyph)
                    ok(metrics[glyph].rightSideBearing == right[i][bold][glyph],
                            "Variable oblique right bearing %u/%u/%u was %d, expected %d.\n",
                            i, bold, glyph, metrics[glyph].rightSideBearing, right[i][bold][glyph]);
            }
            IDWriteFontFace5_Release(face);
        }
    }

    IDWriteFontResource_Release(resource);
release_factory:
    IDWriteFactory6_Release(factory6);
}

static void test_bold_design_width(DWRITE_FONT_FACE_TYPE type, unsigned int resource_id)
{
    static const UINT16 glyph = 1;
    HRSRC resource;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    unsigned int bold;
    UINT32 regular_width = 0;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(resource_id), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the bold width fixture failed, error %lu.\n", GetLastError());
    if (!resource) return;

    factory = create_factory();
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the bold width fixture loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the bold width fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (bold = 0; bold < 2; ++bold)
    {
        DWRITE_GLYPH_METRICS metrics;
        IDWriteFontFace *face;
        IDWriteFontFace1 *face1;
        INT32 advance;

        hr = IDWriteFactory_CreateFontFace(factory, type, 1, &file, 0,
                bold ? DWRITE_FONT_SIMULATIONS_BOLD : DWRITE_FONT_SIMULATIONS_NONE, &face);
        ok(hr == S_OK, "Creating the bold width face %u returned %#lx.\n", bold, hr);
        if (FAILED(hr)) break;
        hr = IDWriteFontFace_GetDesignGlyphMetrics(face, &glyph, 1, &metrics, FALSE);
        ok(hr == S_OK, "Reading design width %u returned %#lx.\n", bold, hr);
        if (FAILED(hr))
        {
            IDWriteFontFace_Release(face);
            break;
        }
        if (!bold) regular_width = metrics.advanceWidth;
        else
            ok(metrics.advanceWidth == regular_width + 20, "Simulated bold design width %u was %u, expected %u.\n",
                    type, metrics.advanceWidth, regular_width + 20);

        if (type == DWRITE_FONT_FACE_TYPE_CFF)
        {
            ok(metrics.advanceHeight == 1229 + 20 * bold && metrics.verticalOriginY == 487 + 20 * bold,
                    "CFF bold design height and origin %u were %u and %d.\n",
                    bold, metrics.advanceHeight, metrics.verticalOriginY);
        }

        hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace1, (void **)&face1);
        ok(hr == S_OK, "Querying the bold width face %u returned %#lx.\n", bold, hr);
        if (SUCCEEDED(hr))
        {
            hr = IDWriteFontFace1_GetDesignGlyphAdvances(face1, 1, &glyph, &advance, FALSE);
            ok(hr == S_OK, "Reading design advance %u returned %#lx.\n", bold, hr);
            if (SUCCEEDED(hr))
                ok(advance == regular_width + bold * 20, "Design advance %u/%u was %d, expected %u.\n",
                        type, bold, advance, regular_width + bold * 20);
            IDWriteFontFace1_Release(face1);
        }
        IDWriteFontFace_Release(face);
    }
    if (type == DWRITE_FONT_FACE_TYPE_TRUETYPE)
        check_variable_oblique_bearings(factory, file);
    IDWriteFontFile_Release(file);

unregister_loader:
    IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
release_factory:
    IDWriteFactory_Release(factory);
}

static void test_design_glyph_bearings(void)
{
    static const UINT16 glyphs[] = {1, 2, 3, 4};
    static const INT32 left[] = {20, 20, 34, -120}, right[] = {24, 24, -126, 246};
    static const INT32 oblique_right[2][4] = {{-193, -159, -343, 29}, {-200, -166, -350, 22}};
    static const INT32 oblique_top[2][4] = {{85, 185, 113, 24}, {81, 181, 109, 20}};
    static const INT32 oblique_bottom[2][4] = {{86, 86, 58, 147}, {83, 83, 55, 144}};
    static const INT32 oblique_origin[2][4] = {{719, 719, 742, 705}, {735, 735, 758, 721}};
    static const UINT32 widths[] = {600, 600, 465, 683};
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    unsigned int i, simulation, sideways;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(4), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the design bearings fixture failed, error %lu.\n", GetLastError());
    if (!resource) return;

    factory = create_factory();
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the design bearings fixture loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the design bearings fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (simulation = 0; simulation < 4; ++simulation)
    {
        DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
        BOOL bold = !!(simulation & DWRITE_FONT_SIMULATIONS_BOLD);
        IDWriteFontFace1 *face1;
        IDWriteFontFace *face;

        hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0,
                simulation, &face);
        ok(hr == S_OK, "Creating the design bearings face %u returned %#lx.\n", simulation, hr);
        if (FAILED(hr)) break;
        for (sideways = 0; sideways < 2; ++sideways)
        {
            hr = IDWriteFontFace_GetDesignGlyphMetrics(face, glyphs, ARRAY_SIZE(glyphs), metrics, sideways);
            ok(hr == S_OK, "Reading design bearings %u/%u returned %#lx.\n", simulation, sideways, hr);
            if (FAILED(hr)) continue;
            for (i = 0; i < ARRAY_SIZE(metrics); ++i)
            {
                UINT32 expected_width = widths[i] + (bold ? 20 : 0);

                ok(metrics[i].advanceWidth == expected_width,
                        "Static design width %u/%u/%u was %u, expected %u.\n",
                        simulation, sideways, i, metrics[i].advanceWidth, expected_width);
                ok(metrics[i].leftSideBearing == left[i], "Static left design bearing %u/%u/%u was %d, expected %d.\n",
                        simulation, sideways, i, metrics[i].leftSideBearing, left[i]);
                if (!sideways && (simulation & DWRITE_FONT_SIMULATIONS_OBLIQUE))
                {
                    INT32 expected = oblique_right[!!(simulation & DWRITE_FONT_SIMULATIONS_BOLD)][i];

                    ok(metrics[i].rightSideBearing == expected,
                            "Static oblique right design bearing %u/%u was %d, expected %d.\n",
                            simulation, i, metrics[i].rightSideBearing, expected);
                }
                else
                    ok(metrics[i].rightSideBearing == right[i],
                            "Static right design bearing %u/%u/%u was %d, expected %d.\n",
                            simulation, sideways, i, metrics[i].rightSideBearing, right[i]);

                if (sideways && (simulation & DWRITE_FONT_SIMULATIONS_OBLIQUE))
                {
                    ok(metrics[i].topSideBearing == oblique_top[bold][i],
                            "Sideways oblique top %u/%u was %d, expected %d.\n",
                            simulation, i, metrics[i].topSideBearing, oblique_top[bold][i]);
                    ok(metrics[i].bottomSideBearing == oblique_bottom[bold][i],
                            "Sideways oblique bottom %u/%u was %d, expected %d.\n",
                            simulation, i, metrics[i].bottomSideBearing, oblique_bottom[bold][i]);
                    ok(metrics[i].verticalOriginY == oblique_origin[bold][i],
                            "Sideways oblique origin %u/%u was %d, expected %d.\n",
                            simulation, i, metrics[i].verticalOriginY, oblique_origin[bold][i]);
                }
            }
        }
        hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace1, (void **)&face1);
        if (SUCCEEDED(hr))
        {
            INT32 advances[ARRAY_SIZE(glyphs)];

            hr = IDWriteFontFace1_GetDesignGlyphAdvances(face1, ARRAY_SIZE(glyphs), glyphs, advances, FALSE);
            ok(hr == S_OK, "Reading static design advances %u returned %#lx.\n", simulation, hr);
            if (SUCCEEDED(hr))
            {
                for (i = 0; i < ARRAY_SIZE(advances); ++i)
                {
                    INT32 expected = widths[i] + (bold ? 20 : 0);

                    ok(advances[i] == expected, "Static design advance %u/%u was %d, expected %d.\n",
                            simulation, i, advances[i], expected);
                }
            }
            IDWriteFontFace1_Release(face1);
        }
        IDWriteFontFace_Release(face);
    }
    IDWriteFontFile_Release(file);

unregister_loader:
    IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
release_factory:
    IDWriteFactory_Release(factory);
}

static void test_zero_advance_bold_design(void)
{
    static const INT32 right[2][2] = {{-616, -616}, {-681, -616}};
    static const UINT16 glyph = 2;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    unsigned int oblique, sideways;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(5), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the zero advance fixture failed, error %lu.\n", GetLastError());
    if (!resource) return;

    factory = create_factory();
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the zero advance fixture loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the zero advance fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (oblique = 0; oblique < 2; ++oblique)
    {
        DWRITE_FONT_SIMULATIONS simulations = DWRITE_FONT_SIMULATIONS_BOLD;
        IDWriteFontFace *face;
        IDWriteFontFace1 *face1;

        if (oblique) simulations |= DWRITE_FONT_SIMULATIONS_OBLIQUE;
        hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0, simulations, &face);
        ok(hr == S_OK, "Creating zero advance face %u returned %#lx.\n", oblique, hr);
        if (FAILED(hr)) continue;

        for (sideways = 0; sideways < 2; ++sideways)
        {
            DWRITE_GLYPH_METRICS metrics;

            hr = IDWriteFontFace_GetDesignGlyphMetrics(face, &glyph, 1, &metrics, sideways);
            ok(hr == S_OK, "Reading zero advance metrics %u/%u returned %#lx.\n", oblique, sideways, hr);
            if (FAILED(hr)) continue;
            ok(!metrics.advanceWidth, "Bold zero advance width %u/%u was %u.\n", oblique, sideways, metrics.advanceWidth);
            ok(metrics.rightSideBearing == right[oblique][sideways],
                    "Bold zero advance right bearing %u/%u was %d, expected %d.\n",
                    oblique, sideways, metrics.rightSideBearing, right[oblique][sideways]);
        }

        hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace1, (void **)&face1);
        if (SUCCEEDED(hr))
        {
            INT32 advance;

            hr = IDWriteFontFace1_GetDesignGlyphAdvances(face1, 1, &glyph, &advance, FALSE);
            ok(hr == S_OK, "Reading zero design advance %u returned %#lx.\n", oblique, hr);
            if (SUCCEEDED(hr))
                ok(!advance, "Bold zero design advance %u was %d.\n", oblique, advance);
            IDWriteFontFace1_Release(face1);
        }
        IDWriteFontFace_Release(face);
    }
    IDWriteFontFile_Release(file);

unregister_loader:
    IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
release_factory:
    IDWriteFactory_Release(factory);
}

static void check_cff_gdi_vertical_metrics(IDWriteFontFace5 *face, const UINT16 glyphs[3],
        const DWRITE_GLYPH_METRICS design[3], unsigned int simulation, BOOL sideways)
{
    static const DWRITE_MATRIX affine = {1.5f, 0.25f, -0.5f, 1.0f, 0.0f, 0.0f};
    static const DWRITE_MATRIX nonuniform = {1.5f, 0.0f, 0.0f, 0.75f, 0.0f, 0.0f};
    static const DWRITE_MATRIX rotated = {0.0f, 1.5f, -1.5f, 0.0f, 0.0f, 0.0f};
    static const DWRITE_MATRIX *const transforms[] = {&affine, NULL, &nonuniform, &rotated};
    DWRITE_GLYPH_METRICS metrics[3];
    unsigned int i, mode, transform, count = ARRAY_SIZE(transforms);
    HRESULT hr;

    if ((simulation & DWRITE_FONT_SIMULATIONS_BOLD) ||
            (sideways && (simulation & DWRITE_FONT_SIMULATIONS_OBLIQUE)))
        count = 1;

    for (transform = 0; transform < count; ++transform)
        for (mode = 0; mode < 2; ++mode)
        {
            hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 33.0f, 1.25f, transforms[transform],
                    mode, glyphs, ARRAY_SIZE(metrics), metrics, sideways);
            ok(hr == S_OK, "Reading CFF GDI metrics %u/%u/%u/%u returned %#lx.\n",
                    simulation, sideways, transform, mode, hr);
            if (FAILED(hr)) continue;

            for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                ok(metrics[i].advanceHeight == design[i].advanceHeight &&
                        metrics[i].verticalOriginY == design[i].verticalOriginY &&
                        metrics[i].topSideBearing == design[i].topSideBearing &&
                        metrics[i].bottomSideBearing == design[i].bottomSideBearing,
                        "CFF GDI vertical metrics %u/%u/%u/%u/%u were %u, %d, %d, %d, expected %u, %d, %d, %d.\n",
                        simulation, sideways, transform, mode, i, metrics[i].advanceHeight, metrics[i].verticalOriginY,
                        metrics[i].topSideBearing, metrics[i].bottomSideBearing, design[i].advanceHeight,
                        design[i].verticalOriginY, design[i].topSideBearing, design[i].bottomSideBearing);
        }
}

static void check_cff_upright_gdi_advances(IDWriteFontFace5 *face, const UINT16 glyphs[3],
        const DWRITE_GLYPH_METRICS design[3], unsigned int simulation, BOOL cff2)
{
    static const DWRITE_MATRIX affine = {0.75f, 0.25f, -0.125f, 1.25f, 0.0f, 0.0f};
    static const struct
    {
        FLOAT size;
        const DWRITE_MATRIX *transform;
    }
    cases[] = {{9.5f, NULL}, {33.0f, NULL}, {100.0f, &affine}};
    INT32 design_advances[3], advances[3];
    DWRITE_GLYPH_METRICS metrics[3];
    unsigned int i, natural, index;
    INT32 adjustment;
    HRESULT hr;

    hr = IDWriteFontFace5_GetDesignGlyphAdvances(face, ARRAY_SIZE(advances), glyphs, design_advances, FALSE);
    ok(hr == S_OK, "Reading upright CFF design advances %u returned %#lx.\n", simulation, hr);
    if (FAILED(hr)) return;

    for (index = 0; index < ARRAY_SIZE(cases); ++index)
        for (natural = 0; natural < 2; ++natural)
        {
            adjustment = (simulation & DWRITE_FONT_SIMULATIONS_BOLD) && !cases[index].transform ? 20 : 0;
            hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, cases[index].size, 1.0f, cases[index].transform,
                    natural, FALSE, ARRAY_SIZE(advances), glyphs, advances);
            ok(hr == S_OK, "Reading upright CFF GDI advances %u/%u/%u returned %#lx.\n",
                    simulation, index, natural, hr);
            if (SUCCEEDED(hr))
                for (i = 0; i < ARRAY_SIZE(advances); ++i)
                {
                    INT32 expected = design_advances[i];

                    if (cff2 && i) expected -= adjustment;
                    if (!cff2 && !i) expected += adjustment;
                    ok(advances[i] == expected, "Upright CFF GDI advance %u/%u/%u/%u was %d, expected %d.\n",
                            simulation, index, natural, i, advances[i], expected);
                }

            hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, cases[index].size, 1.0f, cases[index].transform,
                    natural, glyphs, ARRAY_SIZE(metrics), metrics, FALSE);
            ok(hr == S_OK, "Reading upright CFF GDI metrics %u/%u/%u returned %#lx.\n",
                    simulation, index, natural, hr);
            if (SUCCEEDED(hr))
                for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                {
                    UINT32 expected = design[i].advanceWidth;

                    if (cff2 && i) expected -= adjustment;
                    if (!cff2 && !i) expected += adjustment;
                    ok(metrics[i].advanceWidth == expected, "Upright CFF GDI width %u/%u/%u/%u was %u, expected %u.\n",
                            simulation, index, natural, i, metrics[i].advanceWidth, expected);
                }
        }
}

static void check_cff_sideways_gdi_widths(IDWriteFontFace5 *face, const UINT16 glyphs[3],
        const DWRITE_GLYPH_METRICS design[3], unsigned int simulation, BOOL cff2)
{
    static const DWRITE_MATRIX transforms[] =
    {
        {1.0f, 0.25f, 0.0f, 1.0f, 13.0f, 0.0f},
        {1.0f, 0.0f, -0.5f, 1.75f, 0.0f, 0.0f},
        {0.75f, 0.25f, -0.125f, 1.25f, 0.0f, 0.0f},
    };
    static const struct
    {
        FLOAT size;
        const DWRITE_MATRIX *transform;
        BOOL design_bold;
    } cases[] = {{9.5f, NULL, FALSE}, {33.0f, &transforms[0], FALSE}, {33.0f, &transforms[1], FALSE},
            {100.0f, &transforms[2], TRUE}};
    DWRITE_GLYPH_METRICS metrics[3];
    unsigned int sample, natural, i;
    BOOL bold = !!(simulation & DWRITE_FONT_SIMULATIONS_BOLD);
    HRESULT hr;

    for (sample = 0; sample < ARRAY_SIZE(cases); ++sample)
        for (natural = 0; natural < 2; ++natural)
        {
            hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, cases[sample].size, 1.0f, cases[sample].transform,
                    natural, glyphs, ARRAY_SIZE(metrics), metrics, TRUE);
            ok(hr == S_OK, "Reading sideways CFF GDI widths returned %#lx.\n", hr);
            if (FAILED(hr)) continue;

            for (i = 0; i < ARRAY_SIZE(metrics); ++i)
            {
                UINT32 expected = design[i].advanceWidth;

                if (bold && !cases[sample].design_bold)
                {
                    if (cff2 && i) expected -= 20;
                    if (!cff2)
                    {
                        if (!i) expected += 20;
                        if (simulation & DWRITE_FONT_SIMULATIONS_OBLIQUE) expected += 3;
                    }
                }
                ok(metrics[i].advanceWidth == expected, "Sideways CFF GDI width %u/%u/%u/%u/%u was %u, expected %u.\n",
                        cff2, simulation, sample, natural, i, metrics[i].advanceWidth, expected);
            }
        }
}

static void check_cff_vertical_design_metrics(IDWriteFontResource *resource, BOOL variable)
{
    static const UINT16 glyphs[] = {0, 1, 2};
    static const INT32 heights[][3] = {{1000, 1200, 900}, {1000, 1150, 863}};
    static const INT32 bottoms[][3] = {{1000, 725, 350}, {1000, 675, 313}};
    static const INT32 origins[] = {0, 475, 550};
    static const INT32 tops[] = {0, 75, 150};
    const DWRITE_FONT_AXIS_VALUE width = {DWRITE_FONT_AXIS_TAG_WIDTH, 87.5f};
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
    INT32 advances[ARRAY_SIZE(glyphs)];
    unsigned int simulation, sideways, i;
    IDWriteFontFace5 *face;
    HRESULT hr;

    for (simulation = 0; simulation < 4; ++simulation)
    {
        hr = IDWriteFontResource_CreateFontFace(resource, simulation, variable ? &width : NULL, variable, &face);
        ok(hr == S_OK, "Creating CFF vertical design face %u/%u returned %#lx.\n", variable, simulation, hr);
        if (FAILED(hr)) continue;

        hr = IDWriteFontFace5_GetDesignGlyphAdvances(face, ARRAY_SIZE(glyphs), glyphs, advances, TRUE);
        ok(hr == S_OK, "Reading CFF vertical design advances %u/%u returned %#lx.\n", variable, simulation, hr);
        if (SUCCEEDED(hr))
            for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
            {
                INT32 height = heights[variable][i] + (i && (simulation & DWRITE_FONT_SIMULATIONS_BOLD) ? 20 : 0);

                ok(advances[i] == height, "CFF design vertical advance %u/%u/%u was %d, expected %d.\n",
                        variable, simulation, i, advances[i], height);
            }

        for (sideways = 0; sideways < 2; ++sideways)
        {
            hr = IDWriteFontFace5_GetDesignGlyphMetrics(face, glyphs, ARRAY_SIZE(glyphs), metrics, sideways);
            ok(hr == S_OK, "Reading CFF vertical design glyphs %u/%u/%u returned %#lx.\n",
                    variable, simulation, sideways, hr);
            if (FAILED(hr)) continue;

            for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
            {
                BOOL bold = i && (simulation & DWRITE_FONT_SIMULATIONS_BOLD);
                INT32 height = heights[variable][i] + 20 * bold, origin = origins[i] + 20 * bold;
                INT32 top = tops[i], bottom = bottoms[variable][i];

                if (i && sideways && (simulation & DWRITE_FONT_SIMULATIONS_OBLIQUE))
                {
                    origin -= 110 + 3 * bold;
                    top -= 94 + 3 * bold;
                    bottom -= (variable ? 38 : 42) + 4 * bold;
                }
                ok(metrics[i].advanceHeight == height && metrics[i].verticalOriginY == origin &&
                        metrics[i].topSideBearing == top && metrics[i].bottomSideBearing == bottom,
                        "CFF vertical design metrics %u/%u/%u/%u were %u, %d, %d, %d, expected %d, %d, %d, %d.\n",
                        variable, simulation, sideways, i, metrics[i].advanceHeight, metrics[i].verticalOriginY,
                        metrics[i].topSideBearing, metrics[i].bottomSideBearing, height, origin, top, bottom);
            }
            check_cff_gdi_vertical_metrics(face, glyphs, metrics, simulation, sideways);
            if (!sideways)
                check_cff_upright_gdi_advances(face, glyphs, metrics, simulation, variable);
            else
                check_cff_sideways_gdi_widths(face, glyphs, metrics, simulation, variable);
        }
        IDWriteFontFace5_Release(face);
    }
}

static void check_cff_bold_gdi_metrics(IDWriteFontFace5 *face, const UINT16 glyphs[3], unsigned int variant, BOOL oblique)
{
    static const struct cff_vertical_metrics
    {
        UINT32 height;
        INT32 origin;
        INT32 top;
        INT32 bottom;
    }
    expected[][3] =
    {
        {{1000, 0, 0, 1000}, {1200, 565, 75, 624}, {900, 640, 150, 249}},
        {{1000, 0, 0, 1000}, {1150, 494, 75, 645}, {863, 570, 150, 282}},
        {{950, 650, 650, 300}, {950, 650, 231, 300}, {950, 650, 231, 300}},
    };
    static const struct cff_vertical_metrics expected_oblique[][3] =
    {
        {{1000, 0, 0, 1000}, {1200, 568, 75, 621}, {900, 643, 150, 246}},
        {{1000, 0, 0, 1000}, {1150, 497, 75, 642}, {863, 573, 150, 279}},
        {{950, 650, 650, 300}, {950, 650, 228, 300}, {950, 650, 228, 300}},
    };
    const struct cff_vertical_metrics *reference = oblique ? expected_oblique[variant] : expected[variant];
    static const FLOAT sizes[] = {22.0f, 33.0f};
    DWRITE_GLYPH_METRICS metrics[3];
    unsigned int size, sideways, natural, i;
    HRESULT hr;

    for (size = 0; size < ARRAY_SIZE(sizes); ++size)
        for (sideways = 0; sideways < (oblique ? 1 : 2); ++sideways)
            for (natural = 0; natural < 2; ++natural)
            {
                hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, sizes[size], 1.25f, NULL,
                        natural, glyphs, ARRAY_SIZE(metrics), metrics, sideways);
                ok(hr == S_OK, "Reading bold CFF GDI metrics %u/%u/%u/%u returned %#lx.\n",
                        variant, size, sideways, natural, hr);
                if (FAILED(hr)) continue;

                for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                    ok(metrics[i].advanceHeight == reference[i].height &&
                            metrics[i].verticalOriginY == reference[i].origin &&
                            metrics[i].topSideBearing == reference[i].top &&
                            metrics[i].bottomSideBearing == reference[i].bottom,
                            "Bold CFF GDI vertical metrics %u/%u/%u/%u/%u/%u were %u, %d, %d, %d.\n",
                            variant, oblique, size, sideways, natural, i, metrics[i].advanceHeight,
                            metrics[i].verticalOriginY, metrics[i].topSideBearing, metrics[i].bottomSideBearing);
            }
}

static void check_cff_oblique_design_bearings(IDWriteFontResource *resource, unsigned int variant,
        const DWRITE_FONT_AXIS_VALUE *axis, const UINT16 glyphs[3])
{
    static const INT32 expected_right[][2][2] =
    {
        {{-161, -161}, {-167, -167}},
        {{65, 64}, {58, 57}},
    };
    DWRITE_GLYPH_METRICS metrics[3];
    IDWriteFontFace5 *face;
    unsigned int bold, sideways, i;
    HRESULT hr;

    for (bold = 0; bold < 2; ++bold)
    {
        DWRITE_FONT_SIMULATIONS simulations = DWRITE_FONT_SIMULATIONS_OBLIQUE;

        if (bold)
            simulations |= DWRITE_FONT_SIMULATIONS_BOLD;
        hr = IDWriteFontResource_CreateFontFace(resource, simulations, axis, !!axis, &face);
        ok(hr == S_OK, "Creating the oblique CFF face %u/%u returned %#lx.\n", variant, bold, hr);
        if (FAILED(hr)) continue;

        for (sideways = 0; sideways < 2; ++sideways)
        {
            hr = IDWriteFontFace5_GetDesignGlyphMetrics(face, glyphs, ARRAY_SIZE(metrics), metrics, sideways);
            ok(hr == S_OK, "Reading oblique CFF design bearings %u/%u/%u returned %#lx.\n",
                    variant, bold, sideways, hr);
            if (FAILED(hr)) continue;

            ok(!metrics[0].leftSideBearing && metrics[0].advanceWidth == 650 && metrics[0].rightSideBearing == 650,
                    "Oblique CFF design bearings for the blank glyph were %d, %u, %d.\n",
                    metrics[0].leftSideBearing, metrics[0].advanceWidth, metrics[0].rightSideBearing);
            for (i = 1; i < ARRAY_SIZE(metrics); ++i)
            {
                INT32 right = sideways ? (variant ? 200 : -1) : expected_right[variant][bold][i - 1];

                ok(metrics[i].leftSideBearing == (sideways ? 50 : 46) &&
                        metrics[i].advanceWidth == (bold ? 670 : 650) && metrics[i].rightSideBearing == right,
                        "Oblique CFF design bearings %u/%u/%u/%u were %d, %u, %d, expected right %d.\n",
                        variant, bold, sideways, i, metrics[i].leftSideBearing, metrics[i].advanceWidth,
                        metrics[i].rightSideBearing, right);
            }
        }

        IDWriteFontFace5_Release(face);
    }
}

static void check_cff_oblique_gdi_metrics(IDWriteFontResource *resource, unsigned int variant,
        const DWRITE_FONT_AXIS_VALUE *axis, const UINT16 glyphs[3])
{
    static const struct
    {
        UINT32 height;
        INT32 origin, top, bottom;
    }
    expected[][2][3] =
    {
        {{{1000, 0, 0, 1000}, {1200, 478, 75, 558}, {900, 553, 150, 183}},
         {{1000, 0, 0, 1000}, {1200, 497, 75, 539}, {900, 572, 150, 164}}},
        {{{1000, 0, 0, 1000}, {1150, 458, 75, 528}, {863, 534, 150, 165}},
         {{1000, 0, 0, 1000}, {1150, 477, 75, 509}, {863, 553, 150, 146}}},
    };
    DWRITE_GLYPH_METRICS metrics[3];
    IDWriteFontFace5 *face;
    unsigned int bold, natural, i;
    HRESULT hr;

    for (bold = 0; bold < 2; ++bold)
    {
        DWRITE_FONT_SIMULATIONS simulations = DWRITE_FONT_SIMULATIONS_OBLIQUE;

        if (bold)
            simulations |= DWRITE_FONT_SIMULATIONS_BOLD;
        hr = IDWriteFontResource_CreateFontFace(resource, simulations, axis, !!axis, &face);
        ok(hr == S_OK, "Creating the oblique CFF GDI face %u/%u returned %#lx.\n", variant, bold, hr);
        if (FAILED(hr)) continue;

        for (natural = 0; natural < 2; ++natural)
        {
            hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 33.0f, 1.0f, NULL, natural, glyphs,
                    ARRAY_SIZE(metrics), metrics, TRUE);
            ok(hr == S_OK, "Reading sideways oblique CFF GDI metrics %u/%u/%u returned %#lx.\n",
                    variant, bold, natural, hr);
            if (FAILED(hr)) continue;
            for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                ok(metrics[i].advanceHeight == expected[variant][bold][i].height &&
                        metrics[i].verticalOriginY == expected[variant][bold][i].origin &&
                        metrics[i].topSideBearing == expected[variant][bold][i].top &&
                        metrics[i].bottomSideBearing == expected[variant][bold][i].bottom,
                        "Sideways oblique CFF GDI metrics %u/%u/%u/%u were %u, %d, %d, %d.\n",
                        variant, bold, natural, i, metrics[i].advanceHeight, metrics[i].verticalOriginY,
                        metrics[i].topSideBearing, metrics[i].bottomSideBearing);
        }

        IDWriteFontFace5_Release(face);
    }
}

struct cff_outline_sink
{
    ID2D1SimplifiedGeometrySink iface;
    D2D1_POINT_2F min, max, points[8];
    unsigned int count;
};

static void cff_outline_add_point(ID2D1SimplifiedGeometrySink *iface, D2D1_POINT_2F point)
{
    struct cff_outline_sink *sink = CONTAINING_RECORD(iface, struct cff_outline_sink, iface);

    if (sink->count < ARRAY_SIZE(sink->points))
        sink->points[sink->count] = point;
    if (!sink->count++)
        sink->min = sink->max = point;
    sink->min.x = min(sink->min.x, point.x);
    sink->min.y = min(sink->min.y, point.y);
    sink->max.x = max(sink->max.x, point.x);
    sink->max.y = max(sink->max.y, point.y);
}

static void WINAPI cff_outline_begin(ID2D1SimplifiedGeometrySink *iface, D2D1_POINT_2F point,
        D2D1_FIGURE_BEGIN begin)
{
    cff_outline_add_point(iface, point);
}

static void WINAPI cff_outline_add_lines(ID2D1SimplifiedGeometrySink *iface,
        const D2D1_POINT_2F *points, UINT32 count)
{
    unsigned int i;

    for (i = 0; i < count; ++i)
        cff_outline_add_point(iface, points[i]);
}

static void WINAPI cff_outline_add_beziers(ID2D1SimplifiedGeometrySink *iface,
        const D2D1_BEZIER_SEGMENT *beziers, UINT32 count)
{
    unsigned int i;

    for (i = 0; i < count; ++i)
    {
        cff_outline_add_point(iface, beziers[i].point1);
        cff_outline_add_point(iface, beziers[i].point2);
        cff_outline_add_point(iface, beziers[i].point3);
    }
}

static const ID2D1SimplifiedGeometrySinkVtbl cff_outline_vtbl =
{
    test_geometrysink_QueryInterface,
    test_geometrysink_AddRef,
    test_geometrysink_Release,
    test_geometrysink_SetFillMode,
    test_geometrysink_SetSegmentFlags,
    cff_outline_begin,
    cff_outline_add_lines,
    cff_outline_add_beziers,
    test_geometrysink_EndFigure,
    test_geometrysink_Close,
};

static void check_truetype_bold_oblique_outline(IDWriteFontFace *bold, IDWriteFontFace *oblique, UINT16 glyph,
        float emsize, float upem, BOOL sideways)
{
    struct cff_outline_sink regular = {{&cff_outline_vtbl}}, slanted = {{&cff_outline_vtbl}};
    float scale = emsize / upem, tolerance = scale / 32.0f, offset_x = 0.0f;
    DWRITE_GLYPH_METRICS metrics;
    unsigned int i;
    HRESULT hr;

    if (sideways)
    {
        hr = IDWriteFontFace_GetDesignGlyphMetrics(bold, &glyph, 1, &metrics, TRUE);
        ok(hr == S_OK, "Reading the bold sideways TrueType metrics returned %#lx.\n", hr);
        if (FAILED(hr)) return;
        offset_x = (metrics.advanceWidth * (87.0f / 512.0f) - ((metrics.advanceWidth / 2 * 87) >> 8)) * scale;
    }

    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace_GetGlyphRunOutline(bold, emsize, &glyph, NULL, NULL, 1, sideways, FALSE, &regular.iface);
    ok(hr == S_OK, "Reading the reference bold TrueType outline returned %#lx.\n", hr);
    CHECK_CALLED(setfillmode);
    if (FAILED(hr)) return;
    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace_GetGlyphRunOutline(oblique, emsize, &glyph, NULL, NULL, 1, sideways, FALSE, &slanted.iface);
    ok(hr == S_OK, "Reading the bold oblique TrueType outline returned %#lx.\n", hr);
    CHECK_CALLED(setfillmode);
    if (FAILED(hr)) return;

    ok(slanted.count == regular.count && regular.count && regular.count <= ARRAY_SIZE(regular.points),
            "Bold oblique TrueType outline %u at %.2f has %u points, expected %u.\n",
            sideways, emsize, slanted.count, regular.count);
    if (slanted.count != regular.count || regular.count > ARRAY_SIZE(regular.points)) return;
    for (i = 0; i < regular.count; ++i)
    {
        float expected_x = regular.points[i].x - regular.points[i].y * (87.0f / 256.0f) + offset_x;

        ok(fabsf(slanted.points[i].x - expected_x) <= tolerance &&
                fabsf(slanted.points[i].y - regular.points[i].y) <= tolerance,
                "Bold oblique TrueType outline %u at %.2f point %u is (%.6f, %.6f), expected (%.6f, %.6f).\n",
                sideways, emsize, i, slanted.points[i].x, slanted.points[i].y, expected_x, regular.points[i].y);
    }
}

static void test_truetype_bold_outline(void)
{
    static const struct
    {
        unsigned int resource;
        float upem, left, top, right, bottom;
    } fixtures[] =
    {
        {3, 1024.0f, 20.0f, -660.0f, 596.0f, 0.0f},
        {1, 2048.0f, 389.0f, -1855.0f, 650.0f, -1258.0f},
    };
    IDWriteFactory *factory = create_factory();
    unsigned int i, j;
    HRESULT hr;

    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the TrueType outline fixture loader returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        for (i = 0; i < ARRAY_SIZE(fixtures); ++i)
        {
            HRSRC resource = FindResourceW(NULL, MAKEINTRESOURCEW(fixtures[i].resource), (LPCWSTR)RT_RCDATA);
            const UINT32 codepoint = 'A';
            IDWriteFontFile *file;
            IDWriteFontFace *face, *oblique;
            UINT16 glyph;

            ok(!!resource, "Looking up the TrueType outline fixture %u failed.\n", i);
            if (!resource) continue;
            hr = IDWriteFactory_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
            ok(hr == S_OK, "Opening the TrueType outline fixture %u returned %#lx.\n", i, hr);
            if (FAILED(hr)) continue;
            hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0,
                    DWRITE_FONT_SIMULATIONS_BOLD, &face);
            ok(hr == S_OK, "Creating the bold TrueType face %u returned %#lx.\n", i, hr);
            if (FAILED(hr))
            {
                IDWriteFontFile_Release(file);
                continue;
            }
            hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &file, 0,
                    DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, &oblique);
            ok(hr == S_OK, "Creating the bold oblique TrueType face %u returned %#lx.\n", i, hr);
            IDWriteFontFile_Release(file);
            if (FAILED(hr)) oblique = NULL;
            hr = IDWriteFontFace_GetGlyphIndices(face, &codepoint, 1, &glyph);
            ok(hr == S_OK && glyph, "Reading the bold TrueType glyph %u returned %#lx, glyph %u.\n", i, hr, glyph);

            for (j = 0; j < 2 && SUCCEEDED(hr) && glyph; ++j)
            {
                struct cff_outline_sink sink = {{&cff_outline_vtbl}};
                float emsize = j ? 13.5f : fixtures[i].upem;
                float scale = emsize / fixtures[i].upem;
                float tolerance = scale / 32.0f;

                SET_EXPECT(setfillmode);
                hr = IDWriteFontFace_GetGlyphRunOutline(face, emsize, &glyph, NULL, NULL, 1, FALSE, FALSE,
                        &sink.iface);
                ok(hr == S_OK, "Reading the bold TrueType outline %u/%u returned %#lx.\n", i, j, hr);
                CHECK_CALLED(setfillmode);
                ok(sink.count > 0, "The bold TrueType outline %u/%u is empty.\n", i, j);
                if (!sink.count) continue;
                ok(fabsf(sink.min.x - fixtures[i].left * scale) <= tolerance &&
                        fabsf(sink.max.x - fixtures[i].right * scale) <= tolerance,
                        "Bold TrueType outline %u/%u has horizontal bounds %.6f, %.6f.\n",
                        i, j, sink.min.x, sink.max.x);
                ok(fabsf(sink.min.y - fixtures[i].top * scale) <= tolerance &&
                        fabsf(sink.max.y - fixtures[i].bottom * scale) <= tolerance,
                        "Bold TrueType outline %u/%u has vertical bounds %.6f, %.6f.\n",
                        i, j, sink.min.y, sink.max.y);
                if (oblique)
                {
                    check_truetype_bold_oblique_outline(face, oblique, glyph, emsize, fixtures[i].upem, FALSE);
                    check_truetype_bold_oblique_outline(face, oblique, glyph, emsize, fixtures[i].upem, TRUE);
                }
            }
            if (oblique) IDWriteFontFace_Release(oblique);
            IDWriteFontFace_Release(face);
        }
        IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
    }
    IDWriteFactory_Release(factory);
}

static void test_composite_vertical_metrics(void)
{
    static const struct
    {
        UINT32 height;
        INT32 origin, top, bottom;
    }
    expected[][2] =
    {
        {{1157, 653, 171, 543}, {1177, 673, 171, 543}},
        {{0, 455, -27, -416}, {0, 455, -68, -416}},
    };
    static const UINT32 gdi_heights[][2][3] = {{{1143, 1152, 1157}, {1214, 1182, 1158}}, {{0}, {0}}};
    static const INT32 gdi_origins[][3] = {{643, 667, 653}, {439, 434, 455}};
    static const float upem[] = {1000.0f, 2048.0f};
    const UINT16 glyph = 9;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    unsigned int i, bold, sideways;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(9), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the composite vertical metrics fixture failed.\n");
    if (!resource) return;

    factory = create_factory();
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the composite vertical metrics loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the composite vertical metrics fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (i = 0; i < ARRAY_SIZE(expected); ++i)
    {
        for (bold = 0; bold < 2; ++bold)
        {
            struct cff_outline_sink upright = {{&cff_outline_vtbl}}, rotated = {{&cff_outline_vtbl}};
            float sizes[] = {13.5f, 33.0f, upem[i]};
            unsigned int natural, size;
            IDWriteFontFace1 *face1;
            IDWriteFontFace *face;
            INT32 advance;

            hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, i,
                    bold ? DWRITE_FONT_SIMULATIONS_BOLD : DWRITE_FONT_SIMULATIONS_NONE, &face);
            ok(hr == S_OK, "Creating the composite vertical metrics face %u/%u returned %#lx.\n", i, bold, hr);
            if (FAILED(hr)) continue;
            for (sideways = 0; sideways < 2; ++sideways)
            {
                DWRITE_GLYPH_METRICS metrics;

                hr = IDWriteFontFace_GetDesignGlyphMetrics(face, &glyph, 1, &metrics, sideways);
                ok(hr == S_OK, "Reading the composite vertical metrics %u/%u/%u returned %#lx.\n",
                        i, bold, sideways, hr);
                if (FAILED(hr)) continue;
                ok(metrics.advanceHeight == expected[i][bold].height && metrics.verticalOriginY == expected[i][bold].origin,
                        "Composite vertical advance and origin %u/%u/%u were %u and %d.\n",
                        i, bold, sideways, metrics.advanceHeight, metrics.verticalOriginY);
                ok(metrics.topSideBearing == expected[i][bold].top && metrics.bottomSideBearing == expected[i][bold].bottom,
                        "Composite vertical bearings %u/%u/%u were %d and %d.\n",
                        i, bold, sideways, metrics.topSideBearing, metrics.bottomSideBearing);
            }

            SET_EXPECT(setfillmode);
            hr = IDWriteFontFace_GetGlyphRunOutline(face, upem[i], &glyph, NULL, NULL, 1, FALSE, FALSE, &upright.iface);
            ok(hr == S_OK, "Reading the upright composite outline returned %#lx.\n", hr);
            CHECK_CALLED(setfillmode);
            SET_EXPECT(setfillmode);
            hr = IDWriteFontFace_GetGlyphRunOutline(face, upem[i], &glyph, NULL, NULL, 1, TRUE, FALSE, &rotated.iface);
            ok(hr == S_OK, "Reading the sideways composite outline returned %#lx.\n", hr);
            CHECK_CALLED(setfillmode);
            ok(upright.count && rotated.count && fabsf(rotated.points[0].x - upright.points[0].y -
                    expected[i][bold].origin) < 0.03125f, "Composite sideways outline origin %u/%u was %.6f.\n",
                    i, bold, rotated.points[0].x - upright.points[0].y);

            hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace1, (void **)&face1);
            ok(hr == S_OK, "Querying the composite vertical metrics face returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                hr = IDWriteFontFace1_GetDesignGlyphAdvances(face1, 1, &glyph, &advance, TRUE);
                ok(hr == S_OK, "Reading the composite sideways design advance returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                    ok(advance == expected[i][bold].height, "Composite sideways design advance %u/%u was %d.\n",
                            i, bold, advance);

                for (natural = 0; natural < 2; ++natural)
                {
                    for (size = 0; size < ARRAY_SIZE(sizes); ++size)
                    {
                        UINT32 height = gdi_heights[i][bold][size];
                        INT32 origin = gdi_origins[i][size];

                        hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(face1, sizes[size], 1.0f, NULL,
                                natural, TRUE, 1, &glyph, &advance);
                        ok(hr == S_OK, "Reading the composite GDI advance returned %#lx.\n", hr);
                        if (SUCCEEDED(hr))
                            ok(advance == height, "Composite sideways GDI advance %u/%u/%u/%u was %d.\n",
                                    i, bold, natural, size, advance);

                        for (sideways = 0; sideways < 2; ++sideways)
                        {
                            DWRITE_GLYPH_METRICS metrics;

                            hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, sizes[size], 1.0f, NULL,
                                    natural, &glyph, 1, &metrics, sideways);
                            ok(hr == S_OK, "Reading the composite GDI metrics returned %#lx.\n", hr);
                            if (SUCCEEDED(hr))
                                ok(metrics.advanceHeight == height && metrics.verticalOriginY == origin,
                                        "Composite GDI height and origin %u/%u/%u/%u/%u were %u and %d.\n",
                                        i, bold, natural, size, sideways, metrics.advanceHeight, metrics.verticalOriginY);
                        }
                    }
                }
                IDWriteFontFace1_Release(face1);
            }
            IDWriteFontFace_Release(face);
        }
    }
    IDWriteFontFile_Release(file);
unregister_loader:
    IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
release_factory:
    IDWriteFactory_Release(factory);
}

static void check_variable_composite_vertical_metrics(IDWriteFontResource *resource, unsigned int index)
{
    static const UINT16 glyphs[] = {2, 4, 6};
    static const INT32 widths[] = {520, 550, 580};
    static const INT32 gdi_at_80_ppem[][2] = {{525, 538}, {550, 563}, {575, 587}};
    static const UINT32 sheared_widths[][2][2] = {{{519, 521}, {593, 563}}, {{551, 550}, {625, 593}}, {{579, 579}, {653, 622}}};
    static const INT32 hvar_advances[][3] = {{700, 640, 720}, {765, 640, 773}, {830, 640, 825}};
    static const struct
    {
        INT32 height, origin, top, bottom;
    } expected[][3] =
    {
        {{1200, 630, 200, 630}, {0, 395, -35, -335}, {1300, 699, 234, 696}},
        {{1300, 663, 220, 702}, {0, 417, -26, -352}, {1395, 744, 248, 769}},
        {{1400, 695, 240, 775}, {0, 438, -17, -368}, {1490, 788, 263, 842}},
    };
    static const INT32 gdi_heights[][2][3] =
    {
        {{1214, 0, 1286}, {1286, 0, 1357}},
        {{1286, 0, 1429}, {1357, 0, 1500}},
        {{1429, 0, 1500}, {1500, 0, 1571}},
    };
    static const DWRITE_MATRIX shears[] =
    {
        {1.0f, 0.25f, 0.0f, 1.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, -0.5f, 1.75f, 0.0f, 0.0f},
    };
    static const DWRITE_MATRIX identity = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
    static const DWRITE_MATRIX translated = {1.0f, 0.0f, 0.0f, 1.0f, 17.0f, -8.0f};
    static const DWRITE_MATRIX double_scale = {2.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f};
    static const DWRITE_MATRIX vertical_scale = {1.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f};
    static const struct
    {
        float size, ppdip;
        const DWRITE_MATRIX *transform;
        BOOL uses_hvar;
    } horizontal_gdi_cases[] =
    {
        {1000.0f, 1.0f, NULL, TRUE},
        {1000.0f, 1.0f, &identity, TRUE},
        {1000.0f, 1.0f, &translated, TRUE},
        {999.5f, 1.0f, NULL, FALSE},
        {1000.5f, 1.0f, NULL, FALSE},
        {500.0f, 2.0f, NULL, FALSE},
        {500.0f, 1.0f, &double_scale, FALSE},
        {1000.0f, 1.0f, &vertical_scale, FALSE},
    };
    DWRITE_FONT_AXIS_VALUE axis = {DWRITE_MAKE_OPENTYPE_TAG('V','R','T','M'), 0.0f};
    unsigned int position, bold, sideways, natural, sample, i;
    IDWriteFontFace5 *face;
    HRESULT hr;

    for (position = 0; position < ARRAY_SIZE(expected); ++position)
    {
        axis.value = position * 50.0f;
        for (bold = 0; bold < 2; ++bold)
        {
            DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
            INT32 advances[ARRAY_SIZE(glyphs)];

            hr = IDWriteFontResource_CreateFontFace(resource,
                    bold ? DWRITE_FONT_SIMULATIONS_BOLD : DWRITE_FONT_SIMULATIONS_NONE, &axis, 1, &face);
            ok(hr == S_OK, "Creating the variable composite face %u/%u/%u returned %#lx.\n", index, position, bold, hr);
            if (FAILED(hr)) continue;

            for (sideways = 0; sideways < 2; ++sideways)
            {
                hr = IDWriteFontFace5_GetDesignGlyphMetrics(face, glyphs, ARRAY_SIZE(glyphs), metrics, sideways);
                ok(hr == S_OK, "Reading variable composite glyph metrics returned %#lx.\n", hr);
                if (FAILED(hr)) continue;
                for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                {
                    INT32 height = expected[position][i].height;
                    INT32 adjustment = height ? 20 * bold : 0;
                    INT32 origin = expected[position][i].origin + adjustment;
                    INT32 top = expected[position][i].top - (height ? 0 : 20 * bold);

                    ok(metrics[i].advanceWidth == widths[position] + 20 * bold,
                            "Variable composite horizontal advance %u/%u/%u/%u/%u was %u.\n",
                            index, position, bold, sideways, i, metrics[i].advanceWidth);
                    ok(metrics[i].advanceHeight == height + adjustment && metrics[i].verticalOriginY == origin,
                            "Variable composite vertical height and origin %u/%u/%u/%u/%u were %u and %d.\n",
                            index, position, bold, sideways, i, metrics[i].advanceHeight, metrics[i].verticalOriginY);
                    ok(metrics[i].topSideBearing == top && metrics[i].bottomSideBearing == expected[position][i].bottom,
                            "Variable composite vertical bearings %u/%u/%u/%u/%u were %d and %d.\n",
                            index, position, bold, sideways, i, metrics[i].topSideBearing, metrics[i].bottomSideBearing);
                }
            }

            hr = IDWriteFontFace5_GetDesignGlyphAdvances(face, ARRAY_SIZE(glyphs), glyphs, advances, FALSE);
            ok(hr == S_OK, "Reading variable composite horizontal design advances returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
                for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                {
                    INT32 expected_width = !index && !bold ? hvar_advances[position][i] : widths[position] + 20 * bold;

                    ok(advances[i] == expected_width,
                            "Variable composite horizontal design advance %u/%u/%u/%u was %d, expected %d.\n",
                            index, position, bold, i, advances[i], expected_width);
                }

            hr = IDWriteFontFace5_GetDesignGlyphAdvances(face, ARRAY_SIZE(glyphs), glyphs, advances, TRUE);
            ok(hr == S_OK, "Reading variable composite design advances returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
                for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                {
                    INT32 height = expected[position][i].height;

                    ok(advances[i] == height + (height ? 20 * bold : 0),
                            "Variable composite vertical design advance %u/%u/%u/%u was %d.\n",
                            index, position, bold, i, advances[i]);
                }

            hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, 13.5f, 1.0f, NULL, FALSE,
                    TRUE, ARRAY_SIZE(glyphs), glyphs, advances);
            ok(hr == S_OK, "Reading variable composite GDI advances returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
                for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                    ok(advances[i] == gdi_heights[position][bold][i],
                            "Variable composite vertical GDI advance %u/%u/%u/%u was %d.\n",
                            index, position, bold, i, advances[i]);
            for (natural = 0; natural < 2; ++natural)
                for (sample = 0; sample < ARRAY_SIZE(horizontal_gdi_cases); ++sample)
                {
                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, horizontal_gdi_cases[sample].size,
                            horizontal_gdi_cases[sample].ppdip, horizontal_gdi_cases[sample].transform,
                            natural, FALSE, ARRAY_SIZE(glyphs), glyphs, advances);
                    ok(hr == S_OK, "Reading variable composite horizontal GDI advances returned %#lx.\n", hr);
                    if (SUCCEEDED(hr))
                        for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                        {
                            INT32 expected_width = !index && !bold && horizontal_gdi_cases[sample].uses_hvar ?
                                    hvar_advances[position][i] : widths[position] + bold;

                            ok(advances[i] == expected_width,
                                    "Variable composite horizontal GDI advance %u/%u/%u/%u/%u/%u was %d, expected %d.\n",
                                    index, position, bold, natural, sample, i, advances[i], expected_width);
                        }
                }

            for (natural = 0; natural < 2; ++natural)
            {
                for (sideways = 0; sideways < ARRAY_SIZE(shears); ++sideways)
                {
                    hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 13.5f, 1.0f, &shears[sideways], natural,
                            glyphs, ARRAY_SIZE(glyphs), metrics, sideways);
                    ok(hr == S_OK, "Reading variable composite sheared GDI widths returned %#lx.\n", hr);
                    if (SUCCEEDED(hr))
                        for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                            ok(metrics[i].advanceWidth == sheared_widths[position][bold][sideways],
                                    "Variable composite sheared GDI width %u/%u/%u/%u/%u/%u was %u, expected %u.\n",
                                    index, position, bold, natural, sideways, i,
                                    metrics[i].advanceWidth, sheared_widths[position][bold][sideways]);
                }

                hr = IDWriteFontFace5_GetGdiCompatibleGlyphAdvances(face, 80.0f, 1.0f, NULL, natural,
                        FALSE, ARRAY_SIZE(glyphs), glyphs, advances);
                ok(hr == S_OK, "Reading fractional variable GDI advances returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                    for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                        ok(advances[i] == gdi_at_80_ppem[position][bold],
                                "Fractional variable GDI advance %u/%u/%u/%u/%u was %d, expected %d.\n",
                                index, position, bold, natural, i, advances[i], gdi_at_80_ppem[position][bold]);

                hr = IDWriteFontFace5_GetGdiCompatibleGlyphMetrics(face, 80.0f, 1.0f, NULL, natural,
                        glyphs, ARRAY_SIZE(glyphs), metrics, FALSE);
                ok(hr == S_OK, "Reading fractional variable GDI glyph metrics returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                    for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                        ok(metrics[i].advanceWidth == gdi_at_80_ppem[position][bold],
                                "Fractional variable GDI width %u/%u/%u/%u/%u was %u, expected %d.\n",
                                index, position, bold, natural, i, metrics[i].advanceWidth, gdi_at_80_ppem[position][bold]);
            }

            IDWriteFontFace5_Release(face);
        }
    }
}

static void test_variable_composite_vertical_metrics(void)
{
    IDWriteFactory6 *factory6;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    unsigned int i;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(12), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the variable composite vertical fixture failed.\n");
    if (!resource) return;

    factory = create_factory();
    hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory6, (void **)&factory6);
    if (FAILED(hr))
    {
        win_skip("IDWriteFactory6 is unavailable.\n");
        goto release_factory;
    }
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the variable composite vertical loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory6;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the variable composite vertical fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (i = 0; i < 2; ++i)
    {
        IDWriteFontResource *font_resource;

        hr = IDWriteFactory6_CreateFontResource(factory6, file, i, &font_resource);
        ok(hr == S_OK, "Creating the variable composite vertical font resource %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        check_variable_composite_vertical_metrics(font_resource, i);
        IDWriteFontResource_Release(font_resource);
    }
    IDWriteFontFile_Release(file);
unregister_loader:
    IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
release_factory6:
    IDWriteFactory6_Release(factory6);
release_factory:
    IDWriteFactory_Release(factory);
}

static void check_sideways_gdi_transformed_bearings(IDWriteFontFace *face, unsigned int index, BOOL bold)
{
    static const DWRITE_MATRIX transforms[] =
    {
        {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
        {0.75f, 0.0f, 0.0f, 0.75f, 17.0f, -8.0f},
        {1.25f, 0.0f, 0.0f, 0.75f, 0.0f, 0.0f},
        {0.75f, 0.0f, 0.0f, 1.25f, 0.0f, 0.0f},
        {-1.25f, 0.0f, 0.0f, 1.25f, 0.0f, 0.0f},
        {0.0f, 1.0f, -1.0f, 0.0f, 0.0f, 0.0f},
    };
    static const struct
    {
        INT32 top, bottom;
    } expected[][2][6][3] =
    {
        {
            {
                {{179, 607}, {-107, -333}, {167, 560}},
                {{167, 600}, {-100, -333}, {167, 617}},
                {{227, 514}, {-109, -336}, {198, 563}},
                {{247, 494}, {-99, -329}, {165, 609}},
                {{225, 510}, {-108, -333}, {196, 559}},
                {{143, 571}, {-143, -357}, {143, 571}},
            },
            {
                {{179, 679}, {-107, -333}, {167, 631}},
                {{167, 700}, {-100, -333}, {167, 717}},
                {{227, 573}, {-109, -336}, {198, 622}},
                {{247, 593}, {-99, -329}, {165, 708}},
                {{225, 569}, {-108, -333}, {196, 618}},
                {{143, 643}, {-143, -357}, {143, 643}},
            },
        },
        {
            {
                {{195, 536}, {-98, -341}, {98, 634}},
                {{273, 512}, {-102, -341}, {68, 717}},
                {{182, 587}, {-101, -324}, {142, 647}},
                {{270, 506}, {-101, -337}, {67, 708}},
                {{181, 582}, {-100, -341}, {141, 643}},
                {{146, 585}, {-146, -293}, {146, 585}},
            },
            {
                {{195, 683}, {-98, -341}, {98, 780}},
                {{273, 717}, {-102, -341}, {68, 922}},
                {{182, 708}, {-101, -324}, {142, 769}},
                {{270, 708}, {-101, -337}, {67, 910}},
                {{181, 703}, {-100, -341}, {141, 763}},
                {{146, 731}, {-146, -293}, {146, 731}},
            },
        },
    };
    static const UINT16 glyphs[] = {2, 4, 5};
    unsigned int i, j;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(transforms); ++i)
    {
        DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];

        hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, 13.5f, 1.0f, &transforms[i],
                FALSE, glyphs, ARRAY_SIZE(glyphs), metrics, TRUE);
        ok(hr == S_OK, "Reading transformed sideways GDI metrics %u/%u/%u returned %#lx.\n", index, bold, i, hr);
        if (FAILED(hr)) continue;
        for (j = 0; j < ARRAY_SIZE(glyphs); ++j)
            ok(metrics[j].topSideBearing == expected[index][bold][i][j].top &&
                    metrics[j].bottomSideBearing == expected[index][bold][i][j].bottom,
                    "Transformed sideways GDI vertical bearings %u/%u/%u/%u were %d and %d.\n",
                    index, bold, i, j, metrics[j].topSideBearing, metrics[j].bottomSideBearing);
    }
}

static void check_mixed_transform_gdi_bearings(IDWriteFactory *factory, IDWriteFontFile *file, unsigned int index)
{
    static const DWRITE_MATRIX transforms[] =
    {
        {0.70710678f, 0.70710678f, -0.70710678f, 0.70710678f, 0.0f, 0.0f},
        {1.25f, -0.25f, 0.375f, 0.75f, 0.0f, 0.0f},
    };
    static const struct
    {
        INT32 origin, top, bottom;
    } expected[][4][2][3] =
    {
        {
            {{{746, 207, 555}, {-14, -121, -317}, {504, 171, 566}}, {{746, 207, 555}, {-14, -121, -317}, {504, 171, 566}}},
            {{{766, 207, 555}, {-14, -141, -317}, {524, 171, 566}}, {{766, 207, 555}, {-14, -141, -317}, {524, 171, 566}}},
            {{{746, 207, 555}, {-14, -121, -317}, {504, 171, 566}}, {{643, 113, 547}, {-117, -215, -325}, {401, 77, 558}}},
            {{{766, 207, 555}, {-14, -141, -317}, {524, 171, 566}}, {{659, 109, 545}, {-121, -239, -327}, {417, 73, 556}}},
        },
        {
            {{{746, 207, 555}, {-14, -121, -317}, {504, 171, 566}}, {{746, 207, 555}, {-14, -121, -317}, {504, 171, 566}}},
            {{{787, 207, 555}, {-14, -162, -317}, {545, 171, 566}}, {{787, 207, 555}, {-14, -162, -317}, {545, 171, 566}}},
            {{{746, 207, 555}, {-14, -121, -317}, {504, 171, 566}}, {{643, 113, 547}, {-117, -215, -325}, {401, 77, 558}}},
            {{{787, 207, 555}, {-14, -162, -317}, {545, 171, 566}}, {{677, 106, 540}, {-124, -263, -332}, {435, 70, 551}}},
        },
    };
    static const UINT16 glyphs[] = {2, 4, 5};
    unsigned int simulation, matrix, side, i;
    IDWriteFontFace *face;
    HRESULT hr;

    for (simulation = 0; simulation < ARRAY_SIZE(expected[index]); ++simulation)
    {
        hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, index,
                simulation, &face);
        ok(hr == S_OK, "Creating the mixed-transform GDI face %u/%u returned %#lx.\n", index, simulation, hr);
        if (FAILED(hr)) continue;

        for (matrix = 0; matrix < ARRAY_SIZE(transforms); ++matrix)
            for (side = 0; side < 2; ++side)
            {
                DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];

                hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, 13.5f, 1.0f, &transforms[matrix],
                        FALSE, glyphs, ARRAY_SIZE(glyphs), metrics, side);
                ok(hr == S_OK, "Reading mixed-transform GDI metrics %u/%u/%u/%u returned %#lx.\n",
                        index, simulation, matrix, side, hr);
                if (FAILED(hr)) continue;
                for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                    ok(metrics[i].verticalOriginY == expected[index][simulation][side][i].origin &&
                            metrics[i].topSideBearing == expected[index][simulation][side][i].top &&
                            metrics[i].bottomSideBearing == expected[index][simulation][side][i].bottom,
                            "Mixed-transform vertical bearings and origin %u/%u/%u/%u/%u were %d, %d and %d.\n",
                            index, simulation, matrix, side, i, metrics[i].topSideBearing, metrics[i].bottomSideBearing,
                            metrics[i].verticalOriginY);
            }
        IDWriteFontFace_Release(face);
    }
}

static void check_sideways_oblique_gdi_widths(IDWriteFactory *factory, IDWriteFontFile *file, unsigned int index)
{
    static const DWRITE_MATRIX diagonal = {0.75f, 0.0f, 0.0f, 1.25f, 0.0f, 0.0f};
    static const UINT32 characters[] = {'A', 'B', 'C', 'D'};
    static const float sizes[] = {13.5f, 33.5f};
    static const UINT32 widths[][2][2][2] =
    {
        {{{612, 610}, {611, 610}}, {{683, 640}, {670, 634}}},
        {{{613, 610}, {614, 611}}, {{759, 670}, {736, 660}}},
    };
    unsigned int bold, transform, natural, size, i;
    UINT16 glyphs[ARRAY_SIZE(characters)];
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(characters)];
    IDWriteFontFace *face;
    HRESULT hr;

    for (bold = 0; bold < ARRAY_SIZE(widths[index]); ++bold)
    {
        DWRITE_FONT_SIMULATIONS simulations = DWRITE_FONT_SIMULATIONS_OBLIQUE;

        if (bold)
            simulations |= DWRITE_FONT_SIMULATIONS_BOLD;
        hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, index,
                simulations, &face);
        ok(hr == S_OK, "Creating the sideways oblique GDI face %u/%u returned %#lx.\n", index, bold, hr);
        if (FAILED(hr)) continue;

        hr = IDWriteFontFace_GetGlyphIndices(face, characters, ARRAY_SIZE(characters), glyphs);
        ok(hr == S_OK, "Reading sideways oblique GDI glyph indices returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
            for (transform = 0; transform < ARRAY_SIZE(widths[index][bold]); ++transform)
                for (size = 0; size < ARRAY_SIZE(sizes); ++size)
                    for (natural = 0; natural < 2; ++natural)
                    {
                        hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, sizes[size], 1.0f,
                                transform ? &diagonal : NULL, natural, glyphs, ARRAY_SIZE(glyphs), metrics, TRUE);
                        ok(hr == S_OK, "Reading sideways oblique GDI widths %u/%u/%u/%u/%u returned %#lx.\n",
                                index, bold, transform, size, natural, hr);
                        if (FAILED(hr)) continue;
                        for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                            ok(metrics[i].advanceWidth == widths[index][bold][transform][size],
                                    "Sideways oblique GDI width %u/%u/%u/%u/%u/%u was %u, expected %u.\n",
                                    index, bold, transform, size, natural, i, metrics[i].advanceWidth,
                                    widths[index][bold][transform][size]);
                    }
        IDWriteFontFace_Release(face);
    }
}

static void check_sheared_sideways_gdi_origins(IDWriteFontFace *face, BOOL bold)
{
    static const DWRITE_MATRIX transforms[] =
    {
        {1.0f, 0.25f, 0.0f, 1.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 0.375f, 1.0f, 0.0f, 0.0f},
        {0.75f, -0.375f, 0.0f, 1.25f, 0.0f, 0.0f},
        {1.25f, 0.0f, -0.25f, 0.75f, 17.0f, -8.0f},
    };
    static const UINT16 glyphs[] = {2, 4, 5};
    static const float sizes[] = {13.5f, 33.0f, 1000.0f};
    static const INT32 expected[][3][3] =
    {
        {{741, 0, 519}, {758, 0, 515}, {746, -14, 504}},
        {{741, 0, 519}, {758, 0, 515}, {746, -14, 504}},
        {{790, 0, 494}, {727, 0, 485}, {747, -13, 504}},
        {{770, 0, 533}, {752, -24, 509}, {746, -14, 504}},
    };
    static const INT32 expected_top[][2][3][3] =
    {
        {
            {{198, -111, 185}, {217, -106, 182}, {207, -121, 171}},
            {{247, -99, 165}, {189, -108, 155}, {208, -120, 171}},
        },
        {
            {{198, -111, 185}, {217, -106, 182}, {188, -140, 152}},
            {{247, -99, 165}, {189, -108, 155}, {189, -139, 152}},
        },
    };
    static const INT32 expected_bottom[][2][3][3] =
    {
        {
            {{556, -321, 593}, {561, -328, 556}, {555, -317, 566}},
            {{510, -313, 626}, {593, -323, 606}, {554, -318, 566}},
        },
        {
            {{630, -321, 667}, {591, -328, 586}, {556, -317, 567}},
            {{609, -313, 724}, {633, -323, 646}, {556, -318, 568}},
        },
    };
    unsigned int matrix, size, i;
    HRESULT hr;

    for (matrix = 0; matrix < ARRAY_SIZE(transforms); ++matrix)
        for (size = 0; size < ARRAY_SIZE(sizes); ++size)
        {
            DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];

            hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, sizes[size], 1.0f, &transforms[matrix],
                    FALSE, glyphs, ARRAY_SIZE(glyphs), metrics, TRUE);
            ok(hr == S_OK, "Reading sheared sideways GDI metrics %u/%u/%u returned %#lx.\n", bold, matrix, size, hr);
            if (FAILED(hr)) continue;
            for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
            {
                ok(metrics[i].verticalOriginY == expected[matrix][size][i],
                        "Sheared sideways GDI vertical origin %u/%u/%u/%u was %d.\n",
                        bold, matrix, size, i, metrics[i].verticalOriginY);
                if (!transforms[matrix].m21)
                {
                    ok(metrics[i].topSideBearing == expected_top[bold][matrix / 2][size][i],
                            "Sheared sideways GDI top bearing %u/%u/%u/%u was %d.\n",
                            bold, matrix, size, i, metrics[i].topSideBearing);
                    ok(metrics[i].bottomSideBearing == expected_bottom[bold][matrix / 2][size][i],
                            "Sheared sideways GDI bottom bearing %u/%u/%u/%u was %d.\n",
                            bold, matrix, size, i, metrics[i].bottomSideBearing);
                }
            }
        }
}

static void check_design_sized_sideways_shear(IDWriteFontFace *face, float upem, BOOL bold)
{
    static const DWRITE_MATRIX transforms[] =
    {
        {1.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.0f},
        {0.75f, 0.0f, -0.25f, 1.25f, 17.0f, -8.0f},
    };
    static const UINT16 glyphs[] = {2, 4, 5};
    DWRITE_GLYPH_METRICS identity[ARRAY_SIZE(glyphs)], metrics[ARRAY_SIZE(glyphs)];
    unsigned int natural, matrix, i;
    HRESULT hr;

    for (natural = 0; natural < 2; ++natural)
    {
        hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, upem, 1.0f, NULL,
                natural, glyphs, ARRAY_SIZE(glyphs), identity, TRUE);
        ok(hr == S_OK, "Reading design-sized sideways metrics %.0f/%u/%u returned %#lx.\n", upem, bold, natural, hr);
        if (FAILED(hr)) continue;

        for (matrix = 0; matrix < ARRAY_SIZE(transforms); ++matrix)
        {
            hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, upem / transforms[matrix].m11, 1.0f,
                    &transforms[matrix], natural, glyphs, ARRAY_SIZE(glyphs), metrics, TRUE);
            ok(hr == S_OK, "Reading design-sized sideways shear %.0f/%u/%u/%u returned %#lx.\n",
                    upem, bold, natural, matrix, hr);
            if (FAILED(hr)) continue;

            for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                ok(metrics[i].topSideBearing == identity[i].topSideBearing &&
                        metrics[i].bottomSideBearing == identity[i].bottomSideBearing,
                        "Design-sized sideways shear bearing %.0f/%u/%u/%u/%u was %d, %d, expected %d, %d.\n",
                        upem, bold, natural, matrix, i, metrics[i].topSideBearing, metrics[i].bottomSideBearing,
                        identity[i].topSideBearing, identity[i].bottomSideBearing);
        }
    }
}

static void check_design_sized_gdi_advances(IDWriteFactory *factory, IDWriteFontFace *face,
        IDWriteFontFace1 *face1, const UINT16 *glyphs, unsigned int fixture, BOOL oblique)
{
    static const WCHAR text[] = L"ABCD";
    static const UINT32 fitted_widths[][ARRAY_SIZE(text) - 1] = {{417, 672, 506, 84}, {417, 672, 672, 84}};
    static const INT32 design_widths[] = {417, 671, 507, 83};
    DWRITE_MATRIX transform = {1.0f, 0.0f, 0.0f, 1.0f, 17.0f, -8.0f};
    float size = 2048.0f;
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(design_widths)];
    DWRITE_SHAPING_TEXT_PROPERTIES text_props[ARRAY_SIZE(design_widths)];
    DWRITE_SHAPING_GLYPH_PROPERTIES glyph_props[ARRAY_SIZE(design_widths)];
    UINT16 clusters[ARRAY_SIZE(design_widths)], shaped[ARRAY_SIZE(design_widths)];
    DWRITE_GLYPH_OFFSET offsets[ARRAY_SIZE(design_widths)];
    float placements[ARRAY_SIZE(design_widths)];
    INT32 advances[ARRAY_SIZE(design_widths)];
    DWRITE_SCRIPT_ANALYSIS script = {0};
    unsigned int count = 0, i, mode;
    IDWriteTextAnalyzer *analyzer;
    HRESULT hr;

    if (!oblique)
    {
        transform.m11 = transform.m22 = 2.0f;
        size /= 2.0f;
    }

    hr = IDWriteFactory_CreateTextAnalyzer(factory, &analyzer);
    ok(hr == S_OK, "Creating the design-sized advance analyzer returned %#lx.\n", hr);
    if (FAILED(hr)) return;

    hr = IDWriteTextAnalyzer_GetGlyphs(analyzer, text, ARRAY_SIZE(design_widths), face, FALSE, FALSE, &script, NULL,
            NULL, NULL, NULL, 0, ARRAY_SIZE(shaped), clusters, text_props, shaped, glyph_props, &count);
    ok(hr == S_OK && count == ARRAY_SIZE(shaped), "Shaping design-sized upright glyphs returned %#lx and %u glyphs.\n", hr, count);
    if (FAILED(hr) || count != ARRAY_SIZE(shaped)) goto release;

    for (mode = 0; mode < 2; ++mode)
    {
        hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, size, 1.0f, &transform, mode, glyphs,
                ARRAY_SIZE(metrics), metrics, FALSE);
        ok(hr == S_OK, "Reading design-sized upright metrics returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
            for (i = 0; i < ARRAY_SIZE(metrics); ++i)
            {
                UINT32 expected = oblique ? fitted_widths[fixture][i] : design_widths[i];

                ok(metrics[i].advanceWidth == expected,
                        "Design-sized upright width %u/%u/%u/%u was %u, expected %u.\n",
                        fixture, oblique, mode, i, metrics[i].advanceWidth, expected);
            }

        hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(face1, size, 1.0f, &transform, mode, FALSE,
                ARRAY_SIZE(advances), glyphs, advances);
        ok(hr == S_OK, "Reading design-sized upright advances returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
            for (i = 0; i < ARRAY_SIZE(advances); ++i)
                ok(advances[i] == design_widths[i], "Design-sized upright advance %u/%u/%u was %d, expected %d.\n",
                        fixture, mode, i, advances[i], design_widths[i]);

        hr = IDWriteTextAnalyzer_GetGdiCompatibleGlyphPlacements(analyzer, text, clusters, text_props,
                ARRAY_SIZE(design_widths), shaped, glyph_props, count, face, size, 1.0f, &transform, mode,
                FALSE, FALSE, &script, NULL, NULL, NULL, 0, placements, offsets);
        ok(hr == S_OK, "Reading design-sized upright placements returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
            for (i = 0; i < ARRAY_SIZE(placements); ++i)
            {
                float expected = design_widths[i] / transform.m11;

                ok(placements[i] == expected, "Design-sized upright placement %u/%u/%u/%u was %.8g, expected %.8g.\n",
                        fixture, oblique, mode, i, placements[i], expected);
            }
    }

release:
    IDWriteTextAnalyzer_Release(analyzer);
}

static void check_tiny_instructed_gdi_widths(IDWriteFactory *factory, IDWriteFontFile *file)
{
    static const struct
    {
        UINT32 fixture;
        UINT32 characters[2];
        float size;
        UINT32 widths[2];
    } cases[] =
    {
        {2, {'B', 'C'}, 0.125f, {0, 0}},
        {2, {'B', 'C'}, 0.25f, {0, 0}},
        {5, {'A', 'B'}, 1.0f, {0, 1001}},
    };
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(cases[0].characters)];
    INT32 advances[ARRAY_SIZE(cases[0].characters)];
    UINT16 glyphs[ARRAY_SIZE(cases[0].characters)];
    IDWriteFontFace *face;
    IDWriteFontFace1 *face1;
    unsigned int i, size, mode;
    HRESULT hr;

    for (size = 0; size < ARRAY_SIZE(cases); ++size)
    {
        hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, cases[size].fixture,
                DWRITE_FONT_SIMULATIONS_NONE, &face);
        ok(hr == S_OK, "Creating tiny instructed face %u returned %#lx.\n", size, hr);
        if (FAILED(hr)) continue;

        hr = IDWriteFontFace_GetGlyphIndices(face, cases[size].characters, ARRAY_SIZE(glyphs), glyphs);
        ok(hr == S_OK, "Reading tiny instructed glyph indices returned %#lx.\n", hr);
        if (FAILED(hr))
        {
            IDWriteFontFace_Release(face);
            continue;
        }
        hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace1, (void **)&face1);
        if (FAILED(hr)) face1 = NULL;
        for (mode = 0; mode < 2; ++mode)
        {
            hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, cases[size].size, 1.0f, NULL, mode, glyphs,
                    ARRAY_SIZE(glyphs), metrics, FALSE);
            ok(hr == S_OK, "Reading tiny instructed widths returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
                for (i = 0; i < ARRAY_SIZE(metrics); ++i)
                    ok(metrics[i].advanceWidth == cases[size].widths[mode], "Tiny instructed width %u/%u/%u was %u, expected %u.\n",
                            size, mode, i, metrics[i].advanceWidth, cases[size].widths[mode]);

            if (!face1) continue;
            hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(face1, cases[size].size, 1.0f, NULL, mode,
                    FALSE, ARRAY_SIZE(glyphs), glyphs, advances);
            ok(hr == S_OK, "Reading tiny instructed advances returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
                for (i = 0; i < ARRAY_SIZE(advances); ++i)
                    ok(advances[i] == (INT32)cases[size].widths[mode], "Tiny instructed advance %u/%u/%u was %d, expected %u.\n",
                            size, mode, i, advances[i], cases[size].widths[mode]);
        }
        if (face1) IDWriteFontFace1_Release(face1);
        IDWriteFontFace_Release(face);
    }
}

static void check_recommended_gasp_gridfit(IDWriteFactory *factory, IDWriteFontFile *file)
{
    static const struct
    {
        UINT32 fixture;
        float size;
        DWRITE_GRID_FIT_MODE expected;
        BOOL symmetric;
    } cases[] =
    {
        {2, 13.0f, DWRITE_GRID_FIT_MODE_ENABLED, TRUE},
        {3, 13.0f, DWRITE_GRID_FIT_MODE_ENABLED, FALSE},
        {3, 17.0f, DWRITE_GRID_FIT_MODE_DISABLED, FALSE},
        {3, 16.25f, DWRITE_GRID_FIT_MODE_DISABLED, FALSE},
        {4, 8.0f, DWRITE_GRID_FIT_MODE_ENABLED, TRUE},
    };
    IDWriteRenderingParams *params;
    DWRITE_RENDERING_MODE1 mode;
    DWRITE_GRID_FIT_MODE gridfit;
    IDWriteFontFace *face;
    IDWriteFontFace3 *face3;
    HRESULT hr;
    unsigned int i;

    hr = IDWriteFactory_CreateCustomRenderingParams(factory, 2.2f, 1.0f, 1.0f, DWRITE_PIXEL_GEOMETRY_RGB,
            DWRITE_RENDERING_MODE_DEFAULT, &params);
    ok(hr == S_OK, "Creating default rendering parameters returned %#lx.\n", hr);
    if (FAILED(hr)) return;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file,
                cases[i].fixture, DWRITE_FONT_SIMULATIONS_NONE, &face);
        ok(hr == S_OK, "Creating grid-fit fixture %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;

        if (cases[i].symmetric)
        {
            DWRITE_RENDERING_MODE legacy_mode;

            hr = IDWriteFontFace_GetRecommendedRenderingMode(face, cases[i].size, 1.0f,
                    DWRITE_MEASURING_MODE_NATURAL, params, &legacy_mode);
            ok(hr == S_OK, "Reading default legacy rendering mode %u returned %#lx.\n", i, hr);
            if (SUCCEEDED(hr))
                ok(legacy_mode == DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
                        "Default GASP legacy rendering mode %u was %u.\n", i, legacy_mode);
        }

        hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace3, (void **)&face3);
        IDWriteFontFace_Release(face);
        if (FAILED(hr)) continue;

        hr = IDWriteFontFace3_GetRecommendedRenderingMode(face3, cases[i].size, 96.0f, 96.0f, NULL, FALSE,
                DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, DWRITE_MEASURING_MODE_NATURAL, NULL, &mode, &gridfit);
        ok(hr == S_OK, "Reading GASP grid fit %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
            ok(gridfit == cases[i].expected, "Recommended GASP grid fit %u was %u, expected %u.\n",
                    i, gridfit, cases[i].expected);
        if (SUCCEEDED(hr) && cases[i].symmetric)
            ok(mode == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                    "Default GASP rendering mode %u was %u.\n", i, mode);
        IDWriteFontFace3_Release(face3);
    }
    IDWriteRenderingParams_Release(params);
}

static void check_recommended_gridfit_overrides(IDWriteFactory *factory, IDWriteFontFile *file)
{
    static const DWRITE_MATRIX scale = {0.5f, 0.0f, 0.0f, 2.0f, 3.0f, -5.0f};
    static const struct
    {
        UINT32 fixture;
        float size, dpi_x;
        const DWRITE_MATRIX *transform;
        DWRITE_RENDERING_MODE1 mode;
        DWRITE_MEASURING_MODE measuring;
        DWRITE_GRID_FIT_MODE requested_gridfit, expected_gridfit;
    } cases[] =
    {
        {3, 13.0f, 96.0f, NULL, DWRITE_RENDERING_MODE1_OUTLINE, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_GRID_FIT_MODE_DISABLED},
        {3, 13.0f, 96.0f, NULL, DWRITE_RENDERING_MODE1_OUTLINE, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_GRID_FIT_MODE_ENABLED},
        {3, 50.0f, 96.0f, NULL, DWRITE_RENDERING_MODE1_NATURAL, DWRITE_MEASURING_MODE_GDI_CLASSIC,
            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_GRID_FIT_MODE_DISABLED},
        {3, 174.5f, 96.0f, NULL, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_GRID_FIT_MODE_ENABLED},
        {3, 99.5f, 192.0f, &scale, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_GRID_FIT_MODE_ENABLED},
        {3, 100.0f, 96.0f, NULL, DWRITE_RENDERING_MODE1_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_GRID_FIT_MODE_ENABLED},
        {3, 100.0f, 96.0f, NULL, DWRITE_RENDERING_MODE1_GDI_CLASSIC, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_GRID_FIT_MODE_ENABLED},
        {3, 100.0f, 96.0f, NULL, DWRITE_RENDERING_MODE1_GDI_NATURAL, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_GRID_FIT_MODE_ENABLED},
        {4, 174.5f, 96.0f, NULL, DWRITE_RENDERING_MODE1_NATURAL, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_GRID_FIT_MODE_DISABLED},
        {4, 174.5f, 96.0f, NULL, DWRITE_RENDERING_MODE1_NATURAL, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_GRID_FIT_MODE_ENABLED},
    };
    IDWriteFactory3 *factory3;
    unsigned int i;
    HRESULT hr;

    hr = IDWriteFactory_QueryInterface(factory, &IID_IDWriteFactory3, (void **)&factory3);
    if (FAILED(hr))
    {
        win_skip("IDWriteFactory3 is unavailable.\n");
        return;
    }

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        IDWriteRenderingParams3 *params;
        DWRITE_RENDERING_MODE1 mode;
        DWRITE_RENDERING_MODE old_mode, expected_old_mode;
        DWRITE_GRID_FIT_MODE gridfit;
        IDWriteFontFace *face;
        IDWriteFontFace3 *face3;

        hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file,
                cases[i].fixture, DWRITE_FONT_SIMULATIONS_NONE, &face);
        ok(hr == S_OK, "Creating the grid-fit override face %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;

        hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace3, (void **)&face3);
        IDWriteFontFace_Release(face);
        ok(hr == S_OK, "Querying the grid-fit override face %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;

        hr = IDWriteFactory3_CreateCustomRenderingParams(factory3, 2.2f, 1.0f, 1.0f, 1.0f, DWRITE_PIXEL_GEOMETRY_RGB,
                cases[i].mode, cases[i].requested_gridfit, &params);
        ok(hr == S_OK, "Creating grid-fit override parameters %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            expected_old_mode = cases[i].mode == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED ?
                    DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC : (DWRITE_RENDERING_MODE)cases[i].mode;
            hr = IDWriteFontFace2_GetRecommendedRenderingMode((IDWriteFontFace2 *)face3, cases[i].size, cases[i].dpi_x,
                    96.0f, cases[i].transform, FALSE, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, cases[i].measuring,
                    (IDWriteRenderingParams *)params, &old_mode, &gridfit);
            ok(hr == S_OK, "Reading the Face2 rendering override %u returned %#lx.\n", i, hr);
            if (SUCCEEDED(hr))
            {
                ok(old_mode == expected_old_mode, "Face2 rendering override %u was %u.\n", i, old_mode);
                ok(gridfit == cases[i].expected_gridfit, "Face2 grid-fit override %u was %u, expected %u.\n",
                        i, gridfit, cases[i].expected_gridfit);
            }
            hr = IDWriteFontFace3_GetRecommendedRenderingMode(face3, cases[i].size, cases[i].dpi_x,
                    96.0f, cases[i].transform, FALSE, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED, cases[i].measuring,
                    (IDWriteRenderingParams *)params, &mode, &gridfit);
            ok(hr == S_OK, "Reading the Face3 rendering override %u returned %#lx.\n", i, hr);
            if (SUCCEEDED(hr))
            {
                ok(mode == cases[i].mode, "Face3 rendering override %u was %u.\n", i, mode);
                ok(gridfit == cases[i].expected_gridfit, "Face3 grid-fit override %u was %u, expected %u.\n",
                        i, gridfit, cases[i].expected_gridfit);
            }
            IDWriteRenderingParams3_Release(params);
        }
        IDWriteFontFace3_Release(face3);
    }
    IDWriteFactory3_Release(factory3);
}

static void check_recommended_gasp_orientation(IDWriteFactory *factory, IDWriteFontFile *file)
{
    static const struct
    {
        DWRITE_MATRIX transform;
        float size, dpi_x, dpi_y;
        BOOL sideways;
        DWRITE_RENDERING_MODE1 mode;
    } cases[] =
    {
        {{1.0f, 0.0f, 0x1.fffffep-17f, 1.0f, 3.0f, -5.0f},
            13.0f, 96.0f, 96.0f, FALSE, DWRITE_RENDERING_MODE1_NATURAL},
        {{1.0f, 0.0f, 0x1p-16f, 1.0f, 3.0f, -5.0f},
            13.0f, 96.0f, 96.0f, FALSE, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC},
        {{1.0f, 0x1p-17f, 0.0f, 1.0f, 3.0f, -5.0f},
            13.0f, 192.0f, 96.0f, FALSE, DWRITE_RENDERING_MODE1_NATURAL},
        {{1.0f, 0.0f, 0x1p-17f, 1.0f, 3.0f, -5.0f},
            13.0f, 192.0f, 96.0f, FALSE, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC},
        {{0.0f, 1.0f, -1.0f, 0.0f, 3.0f, -5.0f},
            13.0f, 96.0f, 96.0f, TRUE, DWRITE_RENDERING_MODE1_NATURAL},
        {{1.0f, 0.0f, 0.0f, 1.0f, 3.0f, -5.0f},
            13.0f, 96.0f, 96.0f, TRUE, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC},
        {{1.0f, 0.0f, 0.0f, 1.0f, 3.0f, -5.0f},
            20.125f, 192.0f, 96.0f, FALSE, DWRITE_RENDERING_MODE1_NATURAL},
        {{1.0f, 0.0f, 0.0f, 1.0f, 3.0f, -5.0f},
            40.5f, 96.0f, 96.0f, FALSE, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC},
    };
    static const struct
    {
        float size, pixels_per_dip;
        DWRITE_RENDERING_MODE mode;
    } legacy_cases[] =
    {
        {20.125f, 2.0f, DWRITE_RENDERING_MODE_NATURAL},
        {40.25f, 1.0f, DWRITE_RENDERING_MODE_NATURAL},
        {40.5f, 1.0f, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC},
    };
    IDWriteRenderingParams *params;
    IDWriteFontFace *face;
    IDWriteFontFace3 *face3;
    unsigned int i;
    HRESULT hr;

    hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, 6,
            DWRITE_FONT_SIMULATIONS_NONE, &face);
    ok(hr == S_OK, "Creating the GASP orientation fixture returned %#lx.\n", hr);
    if (FAILED(hr)) return;
    hr = IDWriteFactory_CreateCustomRenderingParams(factory, 2.2f, 1.0f, 1.0f, DWRITE_PIXEL_GEOMETRY_RGB,
            DWRITE_RENDERING_MODE_DEFAULT, &params);
    ok(hr == S_OK, "Creating default legacy GASP size parameters returned %#lx.\n", hr);
    if (SUCCEEDED(hr))
    {
        for (i = 0; i < ARRAY_SIZE(legacy_cases); ++i)
        {
            DWRITE_RENDERING_MODE mode;

            hr = IDWriteFontFace_GetRecommendedRenderingMode(face, legacy_cases[i].size, legacy_cases[i].pixels_per_dip,
                    DWRITE_MEASURING_MODE_NATURAL, params, &mode);
            ok(hr == S_OK, "Reading legacy GASP size mode %u returned %#lx.\n", i, hr);
            if (SUCCEEDED(hr))
                ok(mode == legacy_cases[i].mode, "Recommended legacy GASP size mode %u was %u, expected %u.\n",
                        i, mode, legacy_cases[i].mode);
        }
        IDWriteRenderingParams_Release(params);
    }
    hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace3, (void **)&face3);
    IDWriteFontFace_Release(face);
    if (FAILED(hr)) return;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        DWRITE_RENDERING_MODE1 mode;
        DWRITE_GRID_FIT_MODE gridfit;

        hr = IDWriteFontFace3_GetRecommendedRenderingMode(face3, cases[i].size, cases[i].dpi_x, cases[i].dpi_y,
                &cases[i].transform, cases[i].sideways, DWRITE_OUTLINE_THRESHOLD_ANTIALIASED,
                DWRITE_MEASURING_MODE_NATURAL, NULL, &mode, &gridfit);
        ok(hr == S_OK, "Reading GASP orientation case %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
            ok(mode == cases[i].mode, "Recommended GASP orientation mode %u was %u, expected %u.\n",
                    i, mode, cases[i].mode);
    }
    IDWriteFontFace3_Release(face3);
}

static void test_instructed_gdi_widths(void)
{
    static const UINT32 characters[] = {'A', 'B', 'C', 'D'};
    static const struct
    {
        DWRITE_MATRIX transform;
        float size;
        DWRITE_FONT_SIMULATIONS simulations;
        BOOL sideways, natural;
        UINT32 widths[2][ARRAY_SIZE(characters)];
    } cases[] =
    {
        {{1.0f, 0.25f, 0.0f, 1.0f, 0.0f, 0.0f}, 13.5f, DWRITE_FONT_SIMULATIONS_NONE, FALSE, FALSE,
            {{417, 787, 360, 199}, {417, 787, 787, 161}}},
        {{1.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.0f}, 9.5f, DWRITE_FONT_SIMULATIONS_NONE, FALSE, TRUE,
            {{418, 835, 296, 243}, {418, 835, 835, 189}}},
        {{0.75f, -0.375f, 0.0f, 1.25f, 0.0f, 0.0f}, 9.5f, DWRITE_FONT_SIMULATIONS_NONE, TRUE, FALSE,
            {{345, 819, 345, 129}, {345, 819, 819, 86}}},
        {{1.0f, 0.0f, -0.5f, 1.75f, 0.0f, 0.0f}, 13.5f, DWRITE_FONT_SIMULATIONS_NONE, TRUE, TRUE,
            {{417, 737, 423, 146}, {417, 737, 737, 125}}},
        {{1.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.0f}, 13.5f, DWRITE_FONT_SIMULATIONS_BOLD, FALSE, FALSE,
            {{607, 872, 455, 417}, {607, 872, 872, 379}}},
        {{1.0f, 0.25f, 0.0f, 1.0f, 0.0f, 0.0f}, 9.5f, DWRITE_FONT_SIMULATIONS_BOLD, TRUE, TRUE,
            {{647, 1024, 431, 377}, {647, 1024, 1024, 323}}},
        {{0}, 13.5f, DWRITE_FONT_SIMULATIONS_NONE, TRUE, FALSE,
            {{439, 841, 293, 256}, {439, 841, 841, 219}}},
        {{0}, 9.5f, DWRITE_FONT_SIMULATIONS_OBLIQUE, TRUE, TRUE,
            {{422, 832, 307, 243}, {422, 832, 832, 192}}},
        {{0.75f, 0.0f, 0.0f, 1.25f, 0.0f, 0.0f}, 13.5f, DWRITE_FONT_SIMULATIONS_BOLD, TRUE, FALSE,
            {{485, 941, 485, 334}, {485, 941, 941, 303}}},
        {{0.75f, 0.0f, 0.0f, 1.25f, 0.0f, 0.0f}, 33.5f, DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, TRUE, TRUE,
            {{468, 758, 507, 168}, {468, 758, 758, 156}}},
        {{0}, 13.5f, DWRITE_FONT_SIMULATIONS_NONE, FALSE, FALSE,
            {{439, 878, 293, 293}, {439, 878, 878, 293}}},
        {{0}, 14.0f, DWRITE_FONT_SIMULATIONS_OBLIQUE, FALSE, FALSE,
            {{439, 878, 293, 293}, {439, 878, 878, 293}}},
        {{0.75f, 0.0f, 0.0f, 1.25f, 0.0f, 0.0f}, 14.0f, DWRITE_FONT_SIMULATIONS_BOLD, FALSE, TRUE,
            {{585, 975, 585, 390}, {585, 975, 975, 390}}},
        {{0.75f, 0.0f, 0.0f, 1.25f, 0.0f, 0.0f}, 33.5f, DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, FALSE, TRUE,
            {{489, 815, 489, 245}, {489, 815, 815, 245}}},
        {{1.46875f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f}, 14.0f, DWRITE_FONT_SIMULATIONS_OBLIQUE, TRUE, FALSE,
            {{421, 896, 219, 311}, {421, 896, 896, 238}}},
        {{1.375f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f}, 14.0f, DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, TRUE, TRUE,
            {{713, 1189, 512, 603}, {713, 1189, 1189, 530}}},
        {{1.25f, 0.0f, 0.0f, 0.75f, 0.0f, 0.0f}, 1638.4f, DWRITE_FONT_SIMULATIONS_NONE, FALSE, FALSE,
            {{417, 672, 506, 84}, {417, 672, 672, 84}}},
        {{1.25f, 0.0f, 0.0f, 0.75f, 0.0f, 0.0f}, 1638.4f, DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, FALSE, TRUE,
            {{418, 673, 507, 85}, {418, 673, 673, 85}}},
        {{2.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f}, 1024.0f, DWRITE_FONT_SIMULATIONS_BOLD, FALSE, FALSE,
            {{418, 673, 507, 85}, {418, 673, 673, 85}}},
        {{2.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f}, 1024.0f, DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, FALSE, TRUE,
            {{418, 673, 507, 85}, {418, 673, 673, 85}}},
        {{1.25f, 0.0f, 0.0f, 1.25f, 0.0f, 0.0f}, 1638.4f, DWRITE_FONT_SIMULATIONS_OBLIQUE, FALSE, TRUE,
            {{417, 672, 506, 84}, {417, 672, 672, 84}}},
        {{0}, 0.125f, DWRITE_FONT_SIMULATIONS_NONE, FALSE, FALSE,
            {{0, 0, 0, 0}, {0, 0, 0, 0}}},
        {{0.5f, 0.0f, 0.0f, 0.5f, -5.0f, 13.0f}, 0.75f, DWRITE_FONT_SIMULATIONS_BOLD, FALSE, TRUE,
            {{0, 0, 0, 0}, {0, 0, 0, 0}}},
    };
    UINT16 glyphs[ARRAY_SIZE(characters)];
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(characters)];
    unsigned int i, j, simulation, fixture;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(14), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the instructed width fixture failed.\n");
    if (!resource) return;

    factory = create_factory();
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the instructed width loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the instructed width fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (fixture = 0; fixture < ARRAY_SIZE(cases[0].widths); ++fixture)
    {
        for (simulation = 0; simulation < 4; ++simulation)
        {
            IDWriteFontFace1 *face1;
            IDWriteFontFace *face;

            hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, fixture,
                    simulation, &face);
            ok(hr == S_OK, "Creating the instructed width face %u/%u returned %#lx.\n", fixture, simulation, hr);
            if (FAILED(hr)) continue;
            hr = IDWriteFontFace_GetGlyphIndices(face, characters, ARRAY_SIZE(characters), glyphs);
            ok(hr == S_OK, "Reading the instructed width glyph indices returned %#lx.\n", hr);
            if (FAILED(hr))
            {
                IDWriteFontFace_Release(face);
                continue;
            }
            hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace1, (void **)&face1);
            if (FAILED(hr)) face1 = NULL;

            for (i = 0; i < ARRAY_SIZE(cases); ++i)
            {
                if (cases[i].simulations != simulation) continue;
                hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, cases[i].size, 1.0f,
                        cases[i].transform.m11 ? &cases[i].transform : NULL,
                        cases[i].natural, glyphs, ARRAY_SIZE(glyphs), metrics, cases[i].sideways);
                ok(hr == S_OK, "Reading instructed GDI widths for case %u returned %#lx.\n", i, hr);
                if (SUCCEEDED(hr))
                    for (j = 0; j < ARRAY_SIZE(glyphs); ++j)
                        ok(metrics[j].advanceWidth == cases[i].widths[fixture][j],
                                "Instructed GDI width %u/%u/%u was %u, expected %u.\n", fixture, i, j,
                                metrics[j].advanceWidth, cases[i].widths[fixture][j]);

                if (face1 && !cases[i].sideways)
                {
                    INT32 advances[ARRAY_SIZE(characters)];

                    hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(face1, cases[i].size, 1.0f,
                            cases[i].transform.m11 ? &cases[i].transform : NULL,
                            cases[i].natural, FALSE, ARRAY_SIZE(glyphs), glyphs, advances);
                    ok(hr == S_OK, "Reading instructed GDI advances for case %u returned %#lx.\n", i, hr);
                    if (SUCCEEDED(hr))
                        for (j = 0; j < ARRAY_SIZE(glyphs); ++j)
                            ok(advances[j] == (INT32)cases[i].widths[fixture][j],
                                    "Instructed GDI advance %u/%u/%u was %d, expected %u.\n", fixture, i, j, advances[j],
                                    cases[i].widths[fixture][j]);
                }
            }

            if (face1 && (simulation == DWRITE_FONT_SIMULATIONS_OBLIQUE || simulation == DWRITE_FONT_SIMULATIONS_NONE))
                check_design_sized_gdi_advances(factory, face, face1, glyphs, fixture,
                        simulation == DWRITE_FONT_SIMULATIONS_OBLIQUE);
            if (face1) IDWriteFontFace1_Release(face1);
            IDWriteFontFace_Release(face);
        }
    }

    check_tiny_instructed_gdi_widths(factory, file);
    check_recommended_gasp_gridfit(factory, file);
    check_recommended_gridfit_overrides(factory, file);
    check_recommended_gasp_orientation(factory, file);
    IDWriteFontFile_Release(file);
unregister_loader:
    IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
release_factory:
    IDWriteFactory_Release(factory);
}

static void check_sheared_gdi_width(IDWriteFontFace *face, unsigned int variant, BOOL bold)
{
    static const DWRITE_MATRIX transforms[] =
    {
        {1.0f, 0.25f, 0.0f, 1.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.0f},
        {0.75f, -0.375f, 0.0f, 1.25f, 0.0f, 0.0f},
        {1.0f, 0.0f, -0.5f, 1.75f, -17.0f, 13.0f},
    };
    static const UINT16 glyphs[] = {1, 2, 4};
    static const float sizes[] = {13.5f, 14.0f, 33.5f};
    static const UINT32 widths[][2][4][3] =
    {
        {
            {{611, 612, 610}, {611, 612, 610}, {611, 613, 609}, {611, 610, 610}},
            {{685, 683, 640}, {685, 683, 640}, {710, 708, 649}, {653, 651, 627}},
        },
        {
            {{607, 613, 611}, {607, 613, 611}, {607, 610, 611}, {612, 611, 611}},
            {{759, 759, 672}, {759, 759, 672}, {809, 805, 693}, {699, 695, 646}},
        },
    };
    unsigned int mode, matrix, size, i;
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
    IDWriteFontFace1 *face1;
    HRESULT hr;

    hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace1, (void **)&face1);
    if (FAILED(hr)) face1 = NULL;

    for (mode = 0; mode < 2; ++mode)
        for (matrix = 0; matrix < ARRAY_SIZE(transforms); ++matrix)
            for (size = 0; size < ARRAY_SIZE(sizes); ++size)
            {
                hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, sizes[size], 1.0f, &transforms[matrix],
                        mode, glyphs, ARRAY_SIZE(glyphs), metrics, !!(matrix & 1));
                ok(hr == S_OK, "Reading sheared GDI widths %u/%u/%u/%u/%u returned %#lx.\n",
                        variant, bold, mode, matrix, size, hr);
                if (FAILED(hr)) continue;
                for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                    ok(metrics[i].advanceWidth == widths[variant][bold][matrix][size],
                            "Sheared GDI width %u/%u/%u/%u/%u/%u was %u, expected %u.\n", variant, bold, mode,
                            matrix, size, i, metrics[i].advanceWidth, widths[variant][bold][matrix][size]);
                if (face1 && !(matrix & 1))
                {
                    INT32 advances[ARRAY_SIZE(glyphs)];

                    hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(face1, sizes[size], 1.0f, &transforms[matrix],
                            mode, FALSE, ARRAY_SIZE(glyphs), glyphs, advances);
                    ok(hr == S_OK, "Reading upright GDI shear advances returned %#lx.\n", hr);
                    if (SUCCEEDED(hr))
                        for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                            ok(advances[i] == (INT32)widths[variant][bold][matrix][size],
                                    "Upright GDI shear advance %u/%u/%u/%u/%u/%u was %d, expected %u.\n",
                                    variant, bold, mode, matrix, size, i, advances[i], widths[variant][bold][matrix][size]);
                }
            }

    if (face1) IDWriteFontFace1_Release(face1);
}

static void check_gdi_width_grid(IDWriteFontFace *face, unsigned int variant, BOOL bold)
{
    static const DWRITE_MATRIX transforms[] =
    {
        {1.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.0f},
        {1.0f, 0.25f, 0.0f, 1.0f, 0.0f, 0.0f},
        {0.75f, 0.0f, -0.375f, 1.25f, 0.0f, 0.0f},
        {1.0f, -0.5f, 0.0f, 1.75f, -17.0f, 13.0f},
    };
    static const UINT16 glyphs[] = {1, 2, 4};
    static const float sizes[] = {13.5f, 14.0f, 33.5f};
    static const UINT32 widths[][2][4][2][3] =
    {
        {
            {
                {{593, 643, 597}, {611, 612, 610}},
                {{593, 643, 597}, {593, 643, 597}},
                {{593, 571, 597}, {611, 613, 609}},
                {{593, 612, 614}, {593, 612, 614}},
            },
            {
                {{667, 714, 627}, {685, 683, 640}},
                {{667, 714, 627}, {667, 714, 627}},
                {{691, 667, 637}, {710, 708, 649}},
                {{635, 653, 631}, {635, 653, 631}},
            },
        },
        {
            {
                {{607, 585, 611}, {607, 613, 611}},
                {{607, 585, 611}, {607, 585, 611}},
                {{607, 585, 571}, {607, 610, 611}},
                {{607, 585, 594}, {607, 585, 594}},
            },
            {
                {{759, 731, 672}, {759, 759, 672}},
                {{759, 731, 672}, {759, 731, 672}},
                {{809, 780, 652}, {809, 805, 693}},
                {{694, 669, 629}, {694, 669, 629}},
            },
        },
    };
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
    unsigned int matrix, natural, size, i;
    IDWriteFontFace1 *face1;
    HRESULT hr;

    hr = IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace1, (void **)&face1);
    if (FAILED(hr)) face1 = NULL;

    for (matrix = 0; matrix < ARRAY_SIZE(transforms); ++matrix)
        for (natural = 0; natural < 2; ++natural)
            for (size = 0; size < ARRAY_SIZE(sizes); ++size)
            {
                hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, sizes[size], 1.0f, &transforms[matrix],
                        natural, glyphs, ARRAY_SIZE(glyphs), metrics, !!(matrix & 1));
                ok(hr == S_OK, "Reading GDI width grid %u/%u/%u/%u/%u returned %#lx.\n",
                        variant, bold, matrix, natural, size, hr);
                if (FAILED(hr)) continue;
                for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                    ok(metrics[i].advanceWidth == widths[variant][bold][matrix][natural][size],
                            "GDI width grid %u/%u/%u/%u/%u/%u was %u, expected %u.\n", variant, bold, matrix, natural,
                            size, i, metrics[i].advanceWidth, widths[variant][bold][matrix][natural][size]);
                if (face1 && !(matrix & 1))
                {
                    INT32 advances[ARRAY_SIZE(glyphs)];

                    hr = IDWriteFontFace1_GetGdiCompatibleGlyphAdvances(face1, sizes[size], 1.0f, &transforms[matrix],
                            natural, FALSE, ARRAY_SIZE(glyphs), glyphs, advances);
                    ok(hr == S_OK, "Reading upright GDI shear advances returned %#lx.\n", hr);
                    if (SUCCEEDED(hr))
                        for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                            ok(advances[i] == (INT32)widths[variant][bold][matrix][natural][size],
                                    "Upright GDI shear advance %u/%u/%u/%u/%u/%u was %d, expected %u.\n",
                                    variant, bold, natural, matrix, size, i, advances[i], widths[variant][bold][matrix][natural][size]);
                }
            }

    if (face1) IDWriteFontFace1_Release(face1);
}

static void check_gdi_sheared_origin_offset(IDWriteFontFace *face, unsigned int variant)
{
    static const DWRITE_MATRIX transforms[] =
    {
        {1.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 0.25f, 1.0f, 8.0f, -6.0f},
    };
    static const UINT16 glyphs[] = {1, 2, 4};
    static const float sizes[] = {9.5f, 13.0f, 13.5f, 14.0f, 32.5f, 33.0f};
    static const INT32 origins[][6][3] =
    {
        {{631, 736, 0}, {616, 770, 1}, {593, 741, 0}, {643, 714, 0}, {616, 739, 0}, {606, 758, 0}},
        {{648, 648, 1}, {630, 788, 0}, {606, 758, -1}, {585, 731, -1}, {631, 757, 1}, {621, 745, 0}},
    };
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
    unsigned int mode, matrix, size, i;
    HRESULT hr;

    for (mode = 0; mode < 2; ++mode)
        for (matrix = 0; matrix < ARRAY_SIZE(transforms); ++matrix)
            for (size = 0; size < ARRAY_SIZE(sizes); ++size)
            {
                hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, sizes[size], 1.0f, &transforms[matrix],
                        mode, glyphs, ARRAY_SIZE(glyphs), metrics, TRUE);
                ok(hr == S_OK, "Reading sheared GDI origin offsets returned %#lx.\n", hr);
                if (FAILED(hr)) continue;

                for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                    ok(metrics[i].verticalOriginY == origins[variant][size][i],
                            "Sheared GDI origin offset %u/%u/%u/%u/%u was %d, expected %d.\n",
                            variant, mode, matrix, size, i, metrics[i].verticalOriginY, origins[variant][size][i]);
            }
}

static void check_scaled_gdi_shear_origins(IDWriteFontFace *face, unsigned int variant)
{
    static const DWRITE_MATRIX transforms[] =
    {
        {0.5f, 0.0f, 0.375f, 0.5f, 0.0f, 0.0f},
        {0.5f, 0.375f, 0.0f, 0.5f, 0.0f, 0.0f},
        {2.0f, 0.0f, -0.375f, 2.0f, 0.0f, 0.0f},
        {2.0f, -0.375f, 0.0f, 2.0f, 0.0f, 0.0f},
    };
    static const UINT32 characters[] = {'A', 'B', 'C', 'D'};
    static const INT32 origins[][4][ARRAY_SIZE(characters)] =
    {
        {{632, 843, 843, 1}, {632, 842, 842, 0}, {631, 736, 736, 0}, {632, 737, 737, 0}},
        {{433, 864, 864, 2}, {431, 862, 862, 0}, {647, 754, 754, 0}, {647, 755, 755, 0}},
    };
    UINT16 glyphs[ARRAY_SIZE(characters)];
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(characters)];
    unsigned int i, natural, matrix;
    HRESULT hr;

    hr = IDWriteFontFace_GetGlyphIndices(face, characters, ARRAY_SIZE(characters), glyphs);
    ok(hr == S_OK, "Reading the scaled GDI shear glyph indices returned %#lx.\n", hr);
    if (FAILED(hr)) return;

    for (natural = 0; natural < 2; ++natural)
        for (matrix = 0; matrix < ARRAY_SIZE(transforms); ++matrix)
        {
            hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, 9.5f, 1.0f, &transforms[matrix],
                    natural, glyphs, ARRAY_SIZE(glyphs), metrics, TRUE);
            ok(hr == S_OK, "Reading scaled GDI shear origins %u/%u/%u returned %#lx.\n",
                    variant, natural, matrix, hr);
            if (FAILED(hr)) continue;
            for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                ok(metrics[i].verticalOriginY == origins[variant][matrix][i],
                        "Scaled GDI shear origin %u/%u/%u/%u was %d, expected %d.\n",
                        variant, natural, matrix, i, metrics[i].verticalOriginY, origins[variant][matrix][i]);
        }
}

static void check_half_design_size_sideways_shear(IDWriteFontFace *face, float upem, BOOL bold)
{
    static const DWRITE_MATRIX shears[] =
    {
        {1.0f, 0.0f, 0.25f, 1.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, -0.25f, 1.0f, 0.0f, 0.0f},
    };
    static const UINT16 glyphs[] = {2, 4, 5};
    DWRITE_GLYPH_METRICS diagonal[ARRAY_SIZE(glyphs)], fitted[ARRAY_SIZE(glyphs)];
    const float size = upem * 0.5f;
    unsigned int natural, transform, i;
    HRESULT hr;

    for (natural = 0; natural < 2; ++natural)
    {
        hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, size, 1.0f, NULL, natural,
                glyphs, ARRAY_SIZE(glyphs), diagonal, TRUE);
        ok(hr == S_OK, "Reading half-design-size sideways metrics returned %#lx.\n", hr);
        if (FAILED(hr)) continue;

        for (transform = 0; transform < ARRAY_SIZE(shears); ++transform)
        {
            hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, size, 1.0f, &shears[transform], natural,
                    glyphs, ARRAY_SIZE(glyphs), fitted, TRUE);
            ok(hr == S_OK, "Reading half-design-size sideways shear returned %#lx.\n", hr);
            if (FAILED(hr)) continue;

            for (i = 0; i < ARRAY_SIZE(glyphs); ++i)
                ok(abs(fitted[i].topSideBearing - diagonal[i].topSideBearing) <= 1 &&
                        fitted[i].bottomSideBearing == diagonal[i].bottomSideBearing,
                        "Half-design-size sideways shear %.0f/%u/%u/%u/%u was %d, %d, expected %d, %d.\n",
                        size, bold, natural, transform, i, fitted[i].topSideBearing, fitted[i].bottomSideBearing,
                        diagonal[i].topSideBearing, diagonal[i].bottomSideBearing);
        }
    }
}

static void test_sideways_gdi_bearings(void)
{
    static const struct sideways_bearings
    {
        INT32 top, bottom;
    } expected[][3][2][3] =
    {
        {
            {{{179, 607}, {-107, -333}, {167, 560}}, {{225, 510}, {-108, -333}, {196, 559}}},
            {{{217, 556}, {-106, -333}, {182, 551}}, {{215, 541}, {-130, -305}, {179, 549}}},
            {{{207, 555}, {-121, -317}, {171, 566}}, {{207, 555}, {-121, -317}, {171, 566}}},
        },
        {
            {{{195, 536}, {-98, -341}, {98, 634}}, {{181, 582}, {-100, -341}, {141, 643}}},
            {{{207, 538}, {-103, -331}, {166, 600}}, {{208, 549}, {-108, -333}, {167, 566}}},
            {{{207, 555}, {-121, -317}, {171, 566}}, {{207, 555}, {-121, -317}, {171, 566}}},
        },
    };
    static const struct sideways_bearings bold_expected[][2][2][3] =
    {
        {
            {{{179, 679}, {-107, -333}, {167, 631}}, {{225, 569}, {-108, -333}, {196, 618}}},
            {{{217, 586}, {-106, -333}, {182, 581}}, {{215, 565}, {-130, -305}, {179, 573}}},
        },
        {
            {{{195, 683}, {-98, -341}, {98, 780}}, {{181, 703}, {-100, -341}, {141, 763}}},
            {{{207, 600}, {-103, -331}, {166, 662}}, {{208, 599}, {-108, -333}, {167, 616}}},
        },
    };
    static const UINT16 glyphs[] = {2, 4, 5};
    static const float upem[] = {1000.0f, 2048.0f};
    static const float pixels_per_dip[] = {1.0f, 1.25f};
    unsigned int i, bold, size, scale, natural, j;
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(13), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the sideways GDI bearing fixture failed.\n");
    if (!resource) return;

    factory = create_factory();
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the sideways GDI bearing loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the sideways GDI bearing fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (i = 0; i < ARRAY_SIZE(expected); ++i)
    {
        for (bold = 0; bold < 2; ++bold)
        {
            unsigned int size_count = bold ? ARRAY_SIZE(bold_expected[i]) : ARRAY_SIZE(expected[i]);
            const struct sideways_bearings (*bearings)[2][3] = bold ? bold_expected[i] : expected[i];
            float sizes[] = {13.5f, 33.0f, upem[i]};
            IDWriteFontFace *face;

            hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, i,
                    bold ? DWRITE_FONT_SIMULATIONS_BOLD : DWRITE_FONT_SIMULATIONS_NONE, &face);
            ok(hr == S_OK, "Creating the sideways GDI bearing face %u/%u returned %#lx.\n", i, bold, hr);
            if (FAILED(hr)) continue;
            for (size = 0; size < size_count; ++size)
                for (scale = 0; scale < ARRAY_SIZE(pixels_per_dip); ++scale)
                    for (natural = 0; natural < 2; ++natural)
                    {
                        DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];

                        hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, sizes[size], pixels_per_dip[scale],
                                NULL, natural, glyphs, ARRAY_SIZE(glyphs), metrics, TRUE);
                        ok(hr == S_OK, "Reading sideways GDI metrics %u/%u/%u/%u/%u returned %#lx.\n",
                                i, bold, size, scale, natural, hr);
                        if (FAILED(hr)) continue;
                        for (j = 0; j < ARRAY_SIZE(glyphs); ++j)
                        {
                            const struct sideways_bearings *bearing = &bearings[size][scale][j];

                            ok(metrics[j].topSideBearing == bearing->top && metrics[j].bottomSideBearing == bearing->bottom,
                                    "Sideways GDI vertical bearings %u/%u/%u/%u/%u/%u were %d and %d.\n",
                                    i, bold, size, scale, natural, j, metrics[j].topSideBearing, metrics[j].bottomSideBearing);
                        }
                    }
            check_sideways_gdi_transformed_bearings(face, i, bold);
            check_design_sized_sideways_shear(face, upem[i], bold);
            if (i) check_half_design_size_sideways_shear(face, upem[i], bold);
            check_sheared_gdi_width(face, i, bold);
            check_gdi_width_grid(face, i, bold);
            check_gdi_sheared_origin_offset(face, i);
            check_scaled_gdi_shear_origins(face, i);
            if (!i) check_sheared_sideways_gdi_origins(face, bold);
            IDWriteFontFace_Release(face);
        }
        check_mixed_transform_gdi_bearings(factory, file, i);
        check_sideways_oblique_gdi_widths(factory, file, i);
    }
    IDWriteFontFile_Release(file);
unregister_loader:
    IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
release_factory:
    IDWriteFactory_Release(factory);
}

static void check_composite_outline_offsets(unsigned int resource_id, const D2D1_POINT_2F expected[][4])
{
    static const float upem[] = {1000.0f, 2048.0f};
    IDWriteFactory *factory;
    IDWriteFontFile *file;
    unsigned int i, size, pair, j;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(resource_id), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the composite outline offset fixture failed.\n");
    if (!resource) return;

    factory = create_factory();
    hr = IDWriteFactory_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the composite outline offset loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the composite outline offset fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (i = 0; i < ARRAY_SIZE(upem); ++i)
    {
        IDWriteFontFace *face;

        hr = IDWriteFactory_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, i,
                DWRITE_FONT_SIMULATIONS_NONE, &face);
        ok(hr == S_OK, "Creating the composite outline offset face %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        for (size = 0; size < 2; ++size)
        {
            float emsize = size ? 13.5f : upem[i];
            float scale = emsize / upem[i];

            for (pair = 0; pair < ARRAY_SIZE(expected[i]); ++pair)
            {
                struct cff_outline_sink scaled = {{&cff_outline_vtbl}}, unscaled = {{&cff_outline_vtbl}};
                UINT16 scaled_glyph = 2 + pair * 2, unscaled_glyph = scaled_glyph + 1;

                SET_EXPECT(setfillmode);
                hr = IDWriteFontFace_GetGlyphRunOutline(face, emsize, &scaled_glyph, NULL, NULL, 1, FALSE, FALSE,
                        &scaled.iface);
                ok(hr == S_OK, "Reading the scaled composite outline returned %#lx.\n", hr);
                CHECK_CALLED(setfillmode);
                SET_EXPECT(setfillmode);
                hr = IDWriteFontFace_GetGlyphRunOutline(face, emsize, &unscaled_glyph, NULL, NULL, 1, FALSE, FALSE,
                        &unscaled.iface);
                ok(hr == S_OK, "Reading the unscaled composite outline returned %#lx.\n", hr);
                CHECK_CALLED(setfillmode);
                ok(scaled.count == 5 && unscaled.count == 5, "Composite outline point counts were %u and %u.\n",
                        scaled.count, unscaled.count);
                if (scaled.count != 5 || unscaled.count != 5) continue;
                for (j = 0; j < scaled.count; ++j)
                {
                    float x = scaled.points[j].x - unscaled.points[j].x;
                    float y = scaled.points[j].y - unscaled.points[j].y;

                    ok(fabsf(x - expected[i][pair].x * scale) <= scale / 64.0f &&
                            fabsf(y - expected[i][pair].y * scale) <= scale / 64.0f,
                            "Composite outline offset %u/%u/%u/%u/%u was (%.6f, %.6f).\n",
                            resource_id, i, size, pair, j, x, y);
                }
            }
        }
        IDWriteFontFace_Release(face);
    }
    IDWriteFontFile_Release(file);
unregister_loader:
    IDWriteFactory_UnregisterFontFileLoader(factory, &rloader);
release_factory:
    IDWriteFactory_Release(factory);
}

static void test_composite_outline_offsets(void)
{
    static const D2D1_POINT_2F expected[][4] =
    {
        {{-38.53125f, 9.5625f}, {38.53125f, -9.5625f}, {-38.53125f, -9.5625f}, {-25.6875f, 14.34375f}},
        {{-68.4375f, 25.5f}, {68.4375f, -25.5f}, {-68.421875f, -25.5f}, {-68.5f, 25.5f}},
    };
    static const D2D1_POINT_2F rounded[][4] =
    {
        {{0.25f, -0.375f}, {-0.25f, 0.375f}, {0.5f, -0.5f}, {0.5f, -0.5f}},
        {{0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, -0.5f}},
    };

    check_composite_outline_offsets(10, expected);
    check_composite_outline_offsets(11, rounded);
}

static void check_cff_fractional_outline(IDWriteFontFace5 *face, unsigned int variant, const UINT16 glyphs[3])
{
    static const struct
    {
        float left, top, right, bottom;
    } expected[] =
    {
        {50.25f, -470.25f, 650.75f, 10.75f},
        {50.25f, -399.75f, 449.75f, 10.25f},
        {50.0f, -400.0f, 450.0f, 0.0f},
    };
    struct cff_outline_sink sink = {{&cff_outline_vtbl}};
    const float scale = 13.5f / 1000.0f;
    HRESULT hr;

    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace5_GetGlyphRunOutline(face, 13.5f, glyphs + 1, NULL, NULL, 1, FALSE, FALSE, &sink.iface);
    ok(hr == S_OK, "Reading the fractional CFF outline %u returned %#lx.\n", variant, hr);
    CHECK_CALLED(setfillmode);
    ok(fabsf(sink.min.x - expected[variant].left * scale) < 0.001f &&
            fabsf(sink.min.y - expected[variant].top * scale) < 0.001f &&
            fabsf(sink.max.x - expected[variant].right * scale) < 0.001f &&
            fabsf(sink.max.y - expected[variant].bottom * scale) < 0.001f,
            "Fractional CFF outline %u has bounds (%.5f, %.5f)-(%.5f, %.5f).\n",
            variant, sink.min.x, sink.min.y, sink.max.x, sink.max.y);
}

static void check_cff_fractional_cleartype(IDWriteFactory6 *factory, IDWriteFontFace5 *face,
        unsigned int variant, const UINT16 glyphs[3])
{
    static const struct
    {
        float emsize;
        RECT rect;
        BYTE rgb[3];
    } cases[] =
    {
        {127.0f, {42, -51, 43, -50}, {255, 170, 85}},
        {80.0f, {34, -33, 35, -32}, {255, 255, 255}},
    };
    const FLOAT advance = 0.0f;
    IDWriteGlyphRunAnalysis *analysis;
    DWRITE_GLYPH_RUN run = {0};
    BYTE rgb[3] = {0};
    HRESULT hr;

    if (variant >= ARRAY_SIZE(cases))
        return;

    run.fontFace = (IDWriteFontFace *)face;
    run.fontEmSize = cases[variant].emsize;
    run.glyphCount = 1;
    run.glyphIndices = glyphs + 2;
    run.glyphAdvances = &advance;
    hr = IDWriteFactory3_CreateGlyphRunAnalysis((IDWriteFactory3 *)factory, &run, NULL,
            DWRITE_RENDERING_MODE1_NATURAL, DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED,
            DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE, -0.16666667f, -0.25f, &analysis);
    ok(hr == S_OK, "CFF ClearType fractional analysis %u returned %#lx.\n", variant, hr);
    if (FAILED(hr))
        return;

    hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(analysis, DWRITE_TEXTURE_CLEARTYPE_3x1,
            &cases[variant].rect, rgb, sizeof(rgb));
    ok(hr == S_OK, "CFF ClearType fractional texture %u returned %#lx.\n", variant, hr);
    ok(!memcmp(rgb, cases[variant].rgb, sizeof(rgb)), "CFF ClearType fractional coverage %u was %u/%u/%u.\n",
            variant, rgb[0], rgb[1], rgb[2]);
    IDWriteGlyphRunAnalysis_Release(analysis);
}

static void check_cff_extended_outline(IDWriteFontResource *resource, UINT16 glyph)
{
    const DWRITE_FONT_AXIS_VALUE width = {DWRITE_FONT_AXIS_TAG_WIDTH, 91.6875f};
    struct cff_outline_sink sink = {{&cff_outline_vtbl}};
    IDWriteFontFace5 *face;
    HRESULT hr;

    hr = IDWriteFontResource_CreateFontFace(resource, DWRITE_FONT_SIMULATIONS_NONE, &width, 1, &face);
    ok(hr == S_OK, "Creating the extended CFF outline face returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    SET_EXPECT(setfillmode);
    hr = IDWriteFontFace5_GetGlyphRunOutline(face, 1000.0f, &glyph, NULL, NULL, 1, FALSE, FALSE, &sink.iface);
    ok(hr == S_OK, "Reading the extended CFF outline returned %#lx.\n", hr);
    CHECK_CALLED(setfillmode);
    ok(fabsf(sink.min.y + 399.91748046875f) < 1.0f / 2048.0f,
            "CFF extended design outline top was %.8f.\n", sink.min.y);
    IDWriteFontFace5_Release(face);
}

static void check_cff_bold_outline(IDWriteFontFace5 *face, unsigned int variant, const UINT16 glyphs[3])
{
    static const struct
    {
        float left, top, right, bottom;
    } expected[] =
    {
        {50.25f, -490.239f, 670.739f, 10.75f},
        {50.25f, -419.739f, 469.739f, 10.25f},
        {50.0f, -419.989f, 469.989f, 0.0f},
    };
    static const float sizes[] = {1000.0f, 13.5f};
    unsigned int i, sideways;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(sizes); ++i)
    {
        float scale = sizes[i] / 1000.0f;

        for (sideways = 0; sideways < 2; ++sideways)
        {
            struct cff_outline_sink sink = {{&cff_outline_vtbl}};

            SET_EXPECT(setfillmode);
            hr = IDWriteFontFace5_GetGlyphRunOutline(face, sizes[i], glyphs + 1, NULL, NULL, 1,
                    sideways, FALSE, &sink.iface);
            ok(hr == S_OK, "Reading the bold CFF outline %u/%u/%u returned %#lx.\n", variant, i, sideways, hr);
            CHECK_CALLED(setfillmode);
            ok(sink.count == (variant ? 4 : 5), "Closed CFF outline %u/%u/%u has %u points.\n",
                    variant, i, sideways, sink.count);
            if (sideways)
            {
                float width = (expected[variant].bottom - expected[variant].top) * scale;
                float height = (expected[variant].right - expected[variant].left) * scale;

                ok(fabsf(sink.max.x - sink.min.x - width) < 0.02f &&
                        fabsf(sink.max.y - sink.min.y - height) < 0.02f,
                        "Bold CFF outline dimensions %u/%u were %.4f x %.4f, expected %.4f x %.4f.\n",
                        variant, i, sink.max.x - sink.min.x, sink.max.y - sink.min.y, width, height);
            }
            else
            {
                ok(fabsf(sink.min.x - expected[variant].left * scale) < 0.02f &&
                        fabsf(sink.min.y - expected[variant].top * scale) < 0.02f &&
                        fabsf(sink.max.x - expected[variant].right * scale) < 0.02f &&
                        fabsf(sink.max.y - expected[variant].bottom * scale) < 0.02f,
                        "Bold CFF outline bounds %u/%u were (%.4f, %.4f)-(%.4f, %.4f).\n",
                        variant, i, sink.min.x, sink.min.y, sink.max.x, sink.max.y);
            }
        }
    }
}

static void check_cff_outline_extrema(IDWriteFactory6 *factory)
{
    static const struct cff_outline_point
    {
        UINT16 glyph;
        unsigned int point;
        float x, y;
    }
    expected[][3] =
    {
        {{1, 2, 721.875f, -731.875f}, {2, 5, 505.0f, -620.0f}, {2, 7, 226.875f, -246.875f}},
        {{1, 2, 942.7734f, -741.2351f}, {2, 5, 715.7031f, -620.0f}, {2, 7, 282.9492f, -256.2351f}},
        {{1, 2, 89.625f, 234.7649f}, {2, 5, 155.6211f, 461.0f}, {2, 7, 406.4023f, 729.7649f}},
    };
    IDWriteFontFace *face;
    IDWriteFontFile *file;
    HRSRC resource;
    HRESULT hr;
    unsigned int style, i;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(8), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the CFF contour fixture failed.\n");
    if (!resource) return;

    hr = IDWriteFactory6_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Reading the CFF contour fixture returned %#lx.\n", hr);
    if (FAILED(hr)) return;

    for (style = 0; style < ARRAY_SIZE(expected); ++style)
    {
        DWRITE_FONT_SIMULATIONS simulations = DWRITE_FONT_SIMULATIONS_BOLD;

        if (style)
            simulations |= DWRITE_FONT_SIMULATIONS_OBLIQUE;
        hr = IDWriteFactory6_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_CFF, 1, &file, 0, simulations, &face);
        ok(hr == S_OK, "Creating the bold CFF contour face %u returned %#lx.\n", style, hr);
        if (FAILED(hr)) continue;

        for (i = 0; i < ARRAY_SIZE(expected[style]); ++i)
        {
            const struct cff_outline_point *want = &expected[style][i];
            struct cff_outline_sink sink = {{&cff_outline_vtbl}};
            unsigned int point = want->point;

            SET_EXPECT(setfillmode);
            hr = IDWriteFontFace_GetGlyphRunOutline(face, 4096.0f, &want->glyph, NULL, NULL, 1, style == 2, FALSE,
                    &sink.iface);
            ok(hr == S_OK, "Reading the bold CFF contours %u/%u returned %#lx.\n", style, i, hr);
            CHECK_CALLED(setfillmode);
            ok(sink.count > point && fabsf(sink.points[point].x - want->x) < 0.02f &&
                    fabsf(sink.points[point].y - want->y) < 0.02f,
                    "Bold CFF contour extremum %u/%u was (%.4f, %.4f), expected (%.4f, %.4f).\n",
                    style, i, sink.points[point].x, sink.points[point].y, want->x, want->y);
        }

        IDWriteFontFace_Release(face);
    }
    IDWriteFontFile_Release(file);
}

static void check_cff_gdi_bold_oblique_limits(IDWriteFactory6 *factory)
{
    static const UINT16 glyphs[] = {1, 2, 3};
    static const UINT32 widths[][ARRAY_SIZE(glyphs)] = {{0, 3378, 2112}, {0, 3478, 2174}, {0, 3261, 1956}};
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
    IDWriteFontFile *file;
    IDWriteFontFace *face;
    unsigned int i, j;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(15), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the CFF advance limit fixture failed.\n");
    if (!resource) return;
    hr = IDWriteFactory6_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Opening the CFF advance limit fixture returned %#lx.\n", hr);
    if (FAILED(hr)) return;

    for (i = 0; i < ARRAY_SIZE(widths); ++i)
    {
        hr = IDWriteFactory6_CreateFontFace(factory, DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION, 1, &file, i,
                DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, &face);
        ok(hr == S_OK, "Creating CFF advance limit face %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        hr = IDWriteFontFace_GetGdiCompatibleGlyphMetrics(face, 13.0f, 1.0f, NULL, FALSE,
                glyphs, ARRAY_SIZE(glyphs), metrics, TRUE);
        ok(hr == S_OK, "Reading CFF advance limit metrics %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
            for (j = 0; j < ARRAY_SIZE(glyphs); ++j)
                ok(metrics[j].advanceWidth == widths[i][j], "Sideways CFF GDI width at limit %u/%u was %u, expected %u.\n",
                        i, j, metrics[j].advanceWidth, widths[i][j]);
        IDWriteFontFace_Release(face);
    }
    IDWriteFontFile_Release(file);
}

static void test_cff_design_bounds(void)
{
    static const UINT16 glyphs[] = {0, 1, 2};
    static const DWRITE_GLYPH_METRICS expected[][3] =
    {
        {{0, 650, 650, 0, 1000, 1000, 0}, {50, 650, -1, 75, 1200, 643, 546}, {50, 650, -1, 150, 900, 268, 621}},
        {{0, 650, 650, 0, 1000, 1000, 0}, {50, 650, 200, 75, 1150, 664, 475}, {50, 650, 200, 150, 863, 301, 551}},
        {{0, 650, 650, 650, 950, 300, 650}, {50, 650, 200, 250, 950, 300, 650}, {50, 650, 200, 250, 950, 300, 650}},
    };
    const DWRITE_FONT_AXIS_VALUE width = {DWRITE_FONT_AXIS_TAG_WIDTH, 87.5f};
    DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
    IDWriteFactory6 *factory;
    IDWriteFontFile *file;
    unsigned int i, j;
    HRSRC resource;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(7), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the CFF bounds fixture failed.\n");
    if (!resource) return;
    if (!(factory = create_factory_iid(&IID_IDWriteFactory6)))
    {
        win_skip("Font resources are unavailable.\n");
        return;
    }

    hr = IDWriteFactory6_RegisterFontFileLoader(factory, &rloader);
    ok(hr == S_OK, "Registering the CFF bounds fixture loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory6_CreateCustomFontFileReference(factory, &resource, sizeof(resource), &rloader, &file);
    ok(hr == S_OK, "Reading the CFF bounds fixture returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (i = 0; i < ARRAY_SIZE(expected); ++i)
    {
        IDWriteFontResource *font_resource;
        IDWriteFontFace5 *face;

        hr = IDWriteFactory6_CreateFontResource(factory, file, i, &font_resource);
        ok(hr == S_OK, "Creating the CFF bounds resource %u returned %#lx.\n", i, hr);
        if (FAILED(hr)) continue;
        hr = IDWriteFontResource_CreateFontFace(font_resource, DWRITE_FONT_SIMULATIONS_NONE,
                i == 1 ? &width : NULL, i == 1, &face);
        ok(hr == S_OK, "Creating the CFF bounds face %u returned %#lx.\n", i, hr);
        if (FAILED(hr))
        {
            IDWriteFontResource_Release(font_resource);
            continue;
        }

        hr = IDWriteFontFace5_GetDesignGlyphMetrics(face, glyphs, ARRAY_SIZE(glyphs), metrics, FALSE);
        ok(hr == S_OK, "Reading the CFF design bounds %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
            for (j = 0; j < ARRAY_SIZE(glyphs); ++j)
            {
                const DWRITE_GLYPH_METRICS *want = &expected[i][j];

                ok(metrics[j].leftSideBearing == want->leftSideBearing && metrics[j].rightSideBearing == want->rightSideBearing,
                        "CFF design horizontal bounds %u/%u were %d and %d, expected %d and %d.\n",
                        i, j, metrics[j].leftSideBearing, metrics[j].rightSideBearing,
                        want->leftSideBearing, want->rightSideBearing);
                ok(metrics[j].advanceHeight == want->advanceHeight && metrics[j].verticalOriginY == want->verticalOriginY &&
                        metrics[j].topSideBearing == want->topSideBearing && metrics[j].bottomSideBearing == want->bottomSideBearing,
                        "CFF design vertical bounds %u/%u were %u, %d, %d, %d.\n", i, j, metrics[j].advanceHeight,
                        metrics[j].verticalOriginY, metrics[j].topSideBearing, metrics[j].bottomSideBearing);
            }

        check_cff_gdi_vertical_metrics(face, glyphs, expected[i], 0, FALSE);
        check_cff_fractional_outline(face, i, glyphs);
        check_cff_fractional_cleartype(factory, face, i, glyphs);
        if (i == 1)
            check_cff_extended_outline(font_resource, glyphs[1]);
        IDWriteFontFace5_Release(face);

        hr = IDWriteFontResource_CreateFontFace(font_resource, DWRITE_FONT_SIMULATIONS_BOLD,
                i == 1 ? &width : NULL, i == 1, &face);
        ok(hr == S_OK, "Creating the bold CFF bounds face %u returned %#lx.\n", i, hr);
        if (i < 2)
        {
            check_cff_oblique_design_bearings(font_resource, i, i ? &width : NULL, glyphs);
            check_cff_oblique_gdi_metrics(font_resource, i, i ? &width : NULL, glyphs);
        }
        if (SUCCEEDED(hr))
        {
            check_cff_bold_gdi_metrics(face, glyphs, i, FALSE);
            check_cff_bold_outline(face, i, glyphs);
            IDWriteFontFace5_Release(face);
        }
        hr = IDWriteFontResource_CreateFontFace(font_resource,
                DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE,
                i == 1 ? &width : NULL, i == 1, &face);
        ok(hr == S_OK, "Creating the bold oblique CFF bounds face %u returned %#lx.\n", i, hr);
        IDWriteFontResource_Release(font_resource);
        if (SUCCEEDED(hr))
        {
            check_cff_bold_gdi_metrics(face, glyphs, i, TRUE);
            IDWriteFontFace5_Release(face);
        }
    }
    IDWriteFontFile_Release(file);
    check_cff_outline_extrema(factory);
    check_cff_gdi_bold_oblique_limits(factory);
unregister_loader:
    IDWriteFactory6_UnregisterFontFileLoader(factory, &rloader);
release_factory:
    IDWriteFactory6_Release(factory);
}

static void test_variable_glyph_advances(void)
{
    static const float widths[] = {75.0f, 100.0f, 125.0f};
    static const UINT16 glyphs[] = {1, 2};
    static const INT32 varied_advances[] = {450, 600, 750};
    IDWriteInMemoryFontFileLoader *loader;
    IDWriteFactory6 *factory;
    IDWriteFontFile *file;
    HRSRC resource;
    HGLOBAL data_handle;
    const void *data;
    DWORD size;
    unsigned int index, i, glyph;
    HRESULT hr;

    resource = FindResourceW(NULL, MAKEINTRESOURCEW(2), (LPCWSTR)RT_RCDATA);
    ok(!!resource, "Looking up the advance fixture failed, error %lu.\n", GetLastError());
    if (!resource) return;
    data_handle = LoadResource(NULL, resource);
    data = data_handle ? LockResource(data_handle) : NULL;
    size = SizeofResource(NULL, resource);
    ok(!!data && !!size, "Loading the advance fixture failed.\n");
    if (!data || !size) return;

    if (!(factory = create_factory_iid(&IID_IDWriteFactory6)))
    {
        win_skip("Font resources are unavailable.\n");
        return;
    }

    hr = IDWriteFactory6_CreateInMemoryFontFileLoader(factory, &loader);
    ok(hr == S_OK, "Creating a memory font loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_factory;
    hr = IDWriteFactory6_RegisterFontFileLoader(factory, (IDWriteFontFileLoader *)loader);
    ok(hr == S_OK, "Registering the memory font loader returned %#lx.\n", hr);
    if (FAILED(hr)) goto release_loader;
    hr = IDWriteInMemoryFontFileLoader_CreateInMemoryFontFileReference(loader, (IDWriteFactory *)factory,
            data, size, NULL, &file);
    ok(hr == S_OK, "Creating the fixture reference returned %#lx.\n", hr);
    if (FAILED(hr)) goto unregister_loader;

    for (index = 0; index < 12; ++index)
    {
        IDWriteFontResource *font_resource;

        hr = IDWriteFactory6_CreateFontResource(factory, file, index, &font_resource);
        ok(hr == S_OK, "Opening fixture face %u returned %#lx.\n", index, hr);
        if (FAILED(hr)) continue;
        if (index >= 3)
        {
            if (index == 3)
                check_gdi_wide_placements(factory, font_resource);
            else if (index < 7)
                check_sideways_advances(factory, font_resource, index - 4);
            else if (index == 8 || index == 9)
                check_sideways_advances(factory, font_resource, index == 8 ? 1 : 2);
            if (index == 5 || index == 7)
                check_nonuniform_sideways_advances(factory, font_resource, index == 7);
            else if (index >= 10)
            {
                check_nonuniform_sideways_advances(factory, font_resource, index - 8);
                check_cff_vertical_design_metrics(font_resource, index == 10);
            }
            IDWriteFontResource_Release(font_resource);
            continue;
        }
        for (i = 0; i < ARRAY_SIZE(widths); ++i)
        {
            DWRITE_FONT_AXIS_VALUE axis = { DWRITE_FONT_AXIS_TAG_WIDTH, widths[i] };
            DWRITE_GLYPH_METRICS metrics[ARRAY_SIZE(glyphs)];
            INT32 advances[ARRAY_SIZE(glyphs)];
            IDWriteFontFace5 *face;

            hr = IDWriteFontResource_CreateFontFace(font_resource, DWRITE_FONT_SIMULATIONS_NONE, &axis, 1, &face);
            ok(hr == S_OK, "Creating face %u at width %.1f returned %#lx.\n", index, widths[i], hr);
            if (FAILED(hr)) continue;
            hr = IDWriteFontFace5_GetDesignGlyphAdvances(face, ARRAY_SIZE(glyphs), glyphs, advances, FALSE);
            ok(hr == S_OK, "Reading design advances on face %u returned %#lx.\n", index, hr);
            if (SUCCEEDED(hr))
                for (glyph = 0; glyph < ARRAY_SIZE(glyphs); ++glyph)
                    ok(advances[glyph] == (index ? varied_advances[i] : 600),
                            "Face %u at width %.1f glyph %u returned design advance %d.\n",
                            index, widths[i], glyphs[glyph], advances[glyph]);
            hr = IDWriteFontFace5_GetDesignGlyphMetrics(face, glyphs, ARRAY_SIZE(glyphs), metrics, FALSE);
            ok(hr == S_OK, "Reading design metrics on face %u returned %#lx.\n", index, hr);
            if (SUCCEEDED(hr))
                for (glyph = 0; glyph < ARRAY_SIZE(glyphs); ++glyph)
                    ok(metrics[glyph].advanceWidth == varied_advances[i],
                            "Face %u at width %.1f glyph %u returned metric advance %u.\n",
                            index, widths[i], glyphs[glyph], metrics[glyph].advanceWidth);
            IDWriteFontFace5_Release(face);
        }
        if (index == 2) check_gdi_bold_advances(font_resource);
        IDWriteFontResource_Release(font_resource);
    }
    IDWriteFontFile_Release(file);

unregister_loader:
    IDWriteFactory6_UnregisterFontFileLoader(factory, (IDWriteFontFileLoader *)loader);
release_loader:
    IDWriteInMemoryFontFileLoader_Release(loader);
release_factory:
    IDWriteFactory6_Release(factory);
}

static void test_inmemory_file_loader(void)
{
    IDWriteFontFileStream *stream, *stream2, *stream3;
    IDWriteInMemoryFontFileLoader *loader, *loader2;
    IDWriteInMemoryFontFileLoader *inmemory;
    IDWriteFontFileLoader *fileloader;
    struct testowner_object ownerobject;
    const void *key, *data, *frag_start;
    UINT64 file_size, size, writetime;
    IDWriteFontFile *file, *file2;
    IDWriteFontFace *fontface;
    void *context, *context2;
    IDWriteFactory5 *factory;
    UINT32 count, key_size;
    DWORD ref_key;
    HRESULT hr;
    ULONG ref;

    factory = create_factory_iid(&IID_IDWriteFactory5);
    if (!factory) {
        win_skip("CreateInMemoryFontFileLoader() is not supported\n");
        return;
    }

    EXPECT_REF(factory, 1);
    hr = IDWriteFactory5_CreateInMemoryFontFileLoader(factory, &loader);
    ok(hr == S_OK, "got %#lx\n", hr);
    EXPECT_REF(factory, 1);

    testowner_init(&ownerobject);
    fontface = create_fontface((IDWriteFactory *)factory);

    hr = IDWriteFactory5_CreateInMemoryFontFileLoader(factory, &loader2);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(loader != loader2, "unexpected pointer\n");
    IDWriteInMemoryFontFileLoader_Release(loader2);

    inmemory = loader;

    count = IDWriteInMemoryFontFileLoader_GetFileCount(inmemory);
    ok(!count, "Unexpected file count %u.\n", count);

    /* Use whole font blob to construct in-memory file. */
    count = 1;
    hr = IDWriteFontFace_GetFiles(fontface, &count, &file);
    ok(hr == S_OK, "got %#lx\n", hr);

    hr = IDWriteFontFile_GetLoader(file, &fileloader);
    ok(hr == S_OK, "got %#lx\n", hr);

    hr = IDWriteFontFile_GetReferenceKey(file, &key, &key_size);
    ok(hr == S_OK, "got %#lx\n", hr);

    hr = IDWriteFontFileLoader_CreateStreamFromKey(fileloader, key, key_size, &stream);
    ok(hr == S_OK, "got %#lx\n", hr);
    IDWriteFontFileLoader_Release(fileloader);
    IDWriteFontFile_Release(file);

    hr = IDWriteFontFileStream_GetFileSize(stream, &file_size);
    ok(hr == S_OK, "got %#lx\n", hr);

    hr = IDWriteFontFileStream_ReadFileFragment(stream, &data, 0, file_size, &context);
    ok(hr == S_OK, "got %#lx\n", hr);

    /* Not registered yet. */
    hr = IDWriteInMemoryFontFileLoader_CreateInMemoryFontFileReference(inmemory, (IDWriteFactory *)factory, data,
        file_size, NULL, &file);
    ok(hr == E_INVALIDARG, "got %#lx\n", hr);

    count = IDWriteInMemoryFontFileLoader_GetFileCount(inmemory);
    ok(count == 1, "Unexpected file count %u.\n", count);

    hr = IDWriteFactory5_RegisterFontFileLoader(factory, (IDWriteFontFileLoader *)inmemory);
    ok(hr == S_OK, "got %#lx\n", hr);
    EXPECT_REF(inmemory, 2);

    EXPECT_REF(&ownerobject.IUnknown_iface, 1);
    hr = IDWriteInMemoryFontFileLoader_CreateInMemoryFontFileReference(inmemory, (IDWriteFactory *)factory, data,
        file_size, &ownerobject.IUnknown_iface, &file);
    ok(hr == S_OK, "got %#lx\n", hr);
    EXPECT_REF(&ownerobject.IUnknown_iface, 2);
    EXPECT_REF(inmemory, 3);

    count = IDWriteInMemoryFontFileLoader_GetFileCount(inmemory);
    ok(count == 2, "Unexpected file count %u.\n", count);

    hr = IDWriteInMemoryFontFileLoader_CreateInMemoryFontFileReference(inmemory, (IDWriteFactory *)factory, data,
        file_size, &ownerobject.IUnknown_iface, &file2);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(file2 != file, "got unexpected file\n");
    EXPECT_REF(&ownerobject.IUnknown_iface, 3);
    EXPECT_REF(inmemory, 4);

    count = IDWriteInMemoryFontFileLoader_GetFileCount(inmemory);
    ok(count == 3, "Unexpected file count %u.\n", count);

    /* Check in-memory reference key format. */
    hr = IDWriteFontFile_GetReferenceKey(file, &key, &key_size);
    ok(hr == S_OK, "got %#lx\n", hr);

    ok(key && *(DWORD*)key == 1, "got wrong ref key\n");
    ok(key_size == 4, "ref key size %u\n", key_size);

    hr = IDWriteFontFile_GetReferenceKey(file2, &key, &key_size);
    ok(hr == S_OK, "got %#lx\n", hr);

    ok(key && *(DWORD*)key == 2, "got wrong ref key\n");
    ok(key_size == 4, "ref key size %u\n", key_size);

    EXPECT_REF(inmemory, 4);
    hr = IDWriteInMemoryFontFileLoader_CreateStreamFromKey(inmemory, key, key_size, &stream2);
    ok(hr == S_OK, "Failed to create a stream, hr %#lx.\n", hr);
    EXPECT_REF(stream2, 1);
    EXPECT_REF(inmemory, 4);

    hr = IDWriteInMemoryFontFileLoader_CreateStreamFromKey(inmemory, key, key_size, &stream3);
    ok(hr == S_OK, "Failed to create a stream, hr %#lx.\n", hr);

    ok(stream2 != stream3, "Unexpected stream.\n");

    IDWriteFontFileStream_Release(stream2);
    IDWriteFontFileStream_Release(stream3);

    /* Release file at index 1, create new one to see if index is reused. */
    EXPECT_REF(&ownerobject.IUnknown_iface, 3);
    ref = IDWriteFontFile_Release(file);
    ok(ref == 0, "File object not released, %lu.\n", ref);
    EXPECT_REF(&ownerobject.IUnknown_iface, 3);

    count = IDWriteInMemoryFontFileLoader_GetFileCount(inmemory);
    ok(count == 3, "Unexpected file count %u.\n", count);

    EXPECT_REF(&ownerobject.IUnknown_iface, 3);
    ref = IDWriteFontFile_Release(file2);
    ok(ref == 0, "File object not released, %lu.\n", ref);
    EXPECT_REF(&ownerobject.IUnknown_iface, 3);

    count = IDWriteInMemoryFontFileLoader_GetFileCount(inmemory);
    ok(count == 3, "Unexpected file count %u.\n", count);

    hr = IDWriteFactory5_UnregisterFontFileLoader(factory, (IDWriteFontFileLoader *)inmemory);
    ok(hr == S_OK, "got %#lx\n", hr);
    EXPECT_REF(&ownerobject.IUnknown_iface, 3);

    EXPECT_REF(&ownerobject.IUnknown_iface, 3);
    ref = IDWriteInMemoryFontFileLoader_Release(inmemory);
    ok(ref == 0, "loader not released, %lu.\n", ref);
    EXPECT_REF(&ownerobject.IUnknown_iface, 1);

    /* Test reference key for first added file. */
    hr = IDWriteFactory5_CreateInMemoryFontFileLoader(factory, &loader);
    ok(hr == S_OK, "Failed to create loader, hr %#lx.\n", hr);

    inmemory = loader;

    hr = IDWriteFactory5_RegisterFontFileLoader(factory, (IDWriteFontFileLoader *)inmemory);
    ok(hr == S_OK, "Failed to register loader, hr %#lx.\n", hr);

    ref_key = 0;
    hr = IDWriteInMemoryFontFileLoader_CreateStreamFromKey(inmemory, &ref_key, sizeof(ref_key), &stream2);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    /* With owner object. */
    hr = IDWriteInMemoryFontFileLoader_CreateInMemoryFontFileReference(inmemory, (IDWriteFactory *)factory, data,
        file_size, &ownerobject.IUnknown_iface, &file);
    ok(hr == S_OK, "Failed to create in-memory file reference, hr %#lx.\n", hr);

    ref_key = 0;
    hr = IDWriteInMemoryFontFileLoader_CreateStreamFromKey(inmemory, &ref_key, sizeof(ref_key), &stream2);
    ok(hr == S_OK, "Failed to create a stream, hr %#lx.\n", hr);

    context2 = (void *)0xdeadbeef;
    hr = IDWriteFontFileStream_ReadFileFragment(stream2, &frag_start, 0, file_size, &context2);
    ok(hr == S_OK, "Failed to read a fragment, hr %#lx.\n", hr);
    ok(context2 == NULL, "Unexpected context %p.\n", context2);
    ok(frag_start == data, "Unexpected fragment pointer %p.\n", frag_start);

    hr = IDWriteFontFileStream_GetFileSize(stream2, &size);
    ok(hr == S_OK, "Failed to get file size, hr %#lx.\n", hr);
    ok(size == file_size, "Unexpected file size.\n");

    IDWriteFontFileStream_ReleaseFileFragment(stream2, context2);

    writetime = 1;
    hr = IDWriteFontFileStream_GetLastWriteTime(stream2, &writetime);
    ok(hr == E_NOTIMPL, "Unexpected hr %#lx.\n", hr);
    ok(writetime == 0, "Unexpected writetime.\n");

    IDWriteFontFileStream_Release(stream2);

    /* Without owner object. */
    hr = IDWriteInMemoryFontFileLoader_CreateInMemoryFontFileReference(inmemory, (IDWriteFactory *)factory, data,
        file_size, NULL, &file2);
    ok(hr == S_OK, "Failed to create in-memory file reference, hr %#lx.\n", hr);

    ref_key = 1;
    hr = IDWriteInMemoryFontFileLoader_CreateStreamFromKey(inmemory, &ref_key, sizeof(ref_key), &stream2);
    ok(hr == S_OK, "Failed to create a stream, hr %#lx.\n", hr);

    context2 = (void *)0xdeadbeef;
    hr = IDWriteFontFileStream_ReadFileFragment(stream2, &frag_start, 0, file_size, &context2);
    ok(hr == S_OK, "Failed to read a fragment, hr %#lx.\n", hr);
    ok(context2 == NULL, "Unexpected context %p.\n", context2);
    ok(frag_start != data, "Unexpected fragment pointer %p.\n", frag_start);

    hr = IDWriteFontFileStream_GetFileSize(stream2, &size);
    ok(hr == S_OK, "Failed to get file size, hr %#lx.\n", hr);
    ok(size == file_size, "Unexpected file size.\n");

    IDWriteFontFileStream_ReleaseFileFragment(stream2, context2);

    writetime = 1;
    hr = IDWriteFontFileStream_GetLastWriteTime(stream2, &writetime);
    ok(hr == E_NOTIMPL, "Unexpected hr %#lx.\n", hr);
    ok(writetime == 0, "Unexpected writetime.\n");

    IDWriteFontFileStream_Release(stream2);
    IDWriteFontFile_Release(file2);

    /* Key size validation. */
    ref_key = 0;
    hr = IDWriteInMemoryFontFileLoader_CreateStreamFromKey(inmemory, NULL, sizeof(ref_key) - 1, &stream2);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    ref_key = 0;
    hr = IDWriteInMemoryFontFileLoader_CreateStreamFromKey(inmemory, &ref_key, sizeof(ref_key) - 1, &stream2);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    ref_key = 0;
    hr = IDWriteInMemoryFontFileLoader_CreateStreamFromKey(inmemory, &ref_key, sizeof(ref_key) + 1, &stream2);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    count = IDWriteInMemoryFontFileLoader_GetFileCount(inmemory);
    ok(count == 2, "Unexpected file count %u.\n", count);

    hr = IDWriteFontFile_GetReferenceKey(file, &key, &key_size);
    ok(hr == S_OK, "Failed to get reference key, hr %#lx.\n", hr);

    ok(key && *(DWORD*)key == 0, "Unexpected reference key.\n");
    ok(key_size == 4, "Unexpected key size %u.\n", key_size);

    IDWriteFontFile_Release(file);

    count = IDWriteInMemoryFontFileLoader_GetFileCount(inmemory);
    ok(count == 2, "Unexpected file count %u.\n", count);

    hr = IDWriteFactory5_UnregisterFontFileLoader(factory, (IDWriteFontFileLoader *)inmemory);
    ok(hr == S_OK, "Failed to unregister loader, hr %#lx.\n", hr);

    IDWriteFontFileStream_ReleaseFileFragment(stream, context);
    IDWriteFontFileStream_Release(stream);
    IDWriteFontFace_Release(fontface);

    ref = IDWriteInMemoryFontFileLoader_Release(inmemory);
    ok(ref == 0, "loader not released, %lu.\n", ref);

    ref = IDWriteFactory5_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static BOOL face_has_table(IDWriteFontFace4 *fontface, UINT32 tag)
{
    BOOL exists = FALSE;
    const void *data;
    void *context;
    UINT32 size;
    HRESULT hr;

    hr = IDWriteFontFace4_TryGetFontTable(fontface, tag, &data, &size, &context, &exists);
    ok(hr == S_OK, "TryGetFontTable() failed, %#lx\n", hr);
    if (exists)
        IDWriteFontFace4_ReleaseFontTable(fontface, context);

    return exists;
}

static DWORD get_sbix_formats(IDWriteFontFace4 *fontface)
{
    UINT32 size, s, num_strikes;
    const sbix_header *header;
    UINT16 g, num_glyphs;
    BOOL exists = FALSE;
    const maxp *maxp;
    const void *data;
    DWORD ret = 0;
    void *context;
    HRESULT hr;

    hr = IDWriteFontFace4_TryGetFontTable(fontface, MS_MAXP_TAG, &data, &size, &context, &exists);
    ok(hr == S_OK, "TryGetFontTable() failed, %#lx\n", hr);
    ok(exists, "Expected maxp table\n");

    if (!exists)
        return 0;

    maxp = data;
    num_glyphs = GET_BE_WORD(maxp->numGlyphs);

    hr = IDWriteFontFace4_TryGetFontTable(fontface, MS_SBIX_TAG, &data, &size, &context, &exists);
    ok(hr == S_OK, "TryGetFontTable() failed, %#lx\n", hr);
    ok(exists, "Expected sbix table\n");

    header = data;
    num_strikes = GET_BE_DWORD(header->numStrikes);

    for (s = 0; s < num_strikes; s++) {
        sbix_strike *strike = (sbix_strike *)((BYTE *)header + GET_BE_DWORD(header->strikeOffset[s]));

        for (g = 0; g < num_glyphs; g++) {
            DWORD offset = GET_BE_DWORD(strike->glyphDataOffsets[g]);
            DWORD offset_next = GET_BE_DWORD(strike->glyphDataOffsets[g + 1]);
            sbix_glyph_data *glyph_data;
            DWORD format;

            if (offset == offset_next)
                continue;

            glyph_data = (sbix_glyph_data *)((BYTE *)strike + offset);
            switch (format = glyph_data->graphicType)
            {
            case MS_PNG__TAG:
                ret |= DWRITE_GLYPH_IMAGE_FORMATS_PNG;
                break;
            case MS_JPG__TAG:
                ret |= DWRITE_GLYPH_IMAGE_FORMATS_JPEG;
                break;
            case MS_TIFF_TAG:
                ret |= DWRITE_GLYPH_IMAGE_FORMATS_TIFF;
                break;
            case DWRITE_MAKE_OPENTYPE_TAG('f','l','i','p'):
                /* ignore macOS-specific tag */
                break;
            default:
                ok(0, "unexpected format, %#lx\n", GET_BE_DWORD(format));
            }
        }
    }

    IDWriteFontFace4_ReleaseFontTable(fontface, context);

    return ret;
}

static DWORD get_cblc_formats(IDWriteFontFace4 *fontface)
{
    const CBLCBitmapSizeTable *sizes;
    struct dwrite_fonttable cblc;
    unsigned int i, num_sizes;
    BOOL exists = FALSE;
    DWORD ret = 0;
    HRESULT hr;

    hr = IDWriteFontFace4_TryGetFontTable(fontface, MS_CBLC_TAG, (const void **)&cblc.data, &cblc.size, &cblc.context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(exists, "Expected CBLC table.\n");

    if (!exists)
        return 0;

    num_sizes = table_read_be_dword(&cblc, NULL, FIELD_OFFSET(struct cblc_header, numSizes));
    if (!(sizes = table_read_ensure(&cblc, sizeof(struct cblc_header), num_sizes * sizeof(*sizes))))
    {
        skip("Malformed CBLC table.\n");
        num_sizes = 0;
    }

    for (i = 0; i < num_sizes; ++i)
    {
        BYTE bpp = sizes[i].bitDepth;
        if (bpp == 1 || bpp == 2 || bpp == 4 || bpp == 8)
            ret |= DWRITE_GLYPH_IMAGE_FORMATS_PNG;
        else if (bpp == 32)
            ret |= DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8;

        if (ret == (DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8))
            break;
    }

    IDWriteFontFace4_ReleaseFontTable(fontface, cblc.context);

    return ret;
}

static DWORD get_colr_formats(IDWriteFontFace4 *fontface)
{
    DWORD ret = DWRITE_GLYPH_IMAGE_FORMATS_COLR;
    struct dwrite_fonttable colr;
    BOOL exists = FALSE;
    WORD version;
    HRESULT hr;

    hr = IDWriteFontFace4_TryGetFontTable(fontface, MS_COLR_TAG, (const void **)&colr.data, &colr.size, &colr.context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(!!exists, "Expected COLR table.\n");

    if (!exists)
        return 0;

    version = table_read_be_word(&colr, NULL, 0);
    if (version == 1)
        ret |= DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE;

    IDWriteFontFace4_ReleaseFontTable(fontface, colr.context);

    return ret;
}

static DWORD get_face_glyph_image_formats(IDWriteFontFace4 *fontface)
{
    DWORD ret = DWRITE_GLYPH_IMAGE_FORMATS_NONE;

    if (face_has_table(fontface, MS_GLYF_TAG))
        ret |= DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE;

    if (face_has_table(fontface, MS_CFF__TAG) ||
            face_has_table(fontface, MS_CFF2_TAG))
        ret |= DWRITE_GLYPH_IMAGE_FORMATS_CFF;

    if (face_has_table(fontface, MS_COLR_TAG))
        ret |= get_colr_formats(fontface);

    if (face_has_table(fontface, MS_SVG__TAG))
        ret |= DWRITE_GLYPH_IMAGE_FORMATS_SVG;

    if (face_has_table(fontface, MS_SBIX_TAG))
        ret |= get_sbix_formats(fontface);

    if (face_has_table(fontface, MS_CBLC_TAG))
        ret |= get_cblc_formats(fontface);

    return ret;
}

static void test_GetGlyphImageFormats(void)
{
    IDWriteFontCollection *syscollection;
    IDWriteFactory *factory;
    UINT32 i, count;
    HRESULT hr;
    ULONG ref;
    IDWriteFontFace *fontface;
    IDWriteFontFace4 *fontface4;

    factory = create_factory();

    fontface = create_fontface(factory);
    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace4, (void **)&fontface4);
    IDWriteFontFace_Release(fontface);
    if (FAILED(hr)) {
        win_skip("GetGlyphImageFormats() is not supported\n");
        IDWriteFactory_Release(factory);
        return;
    }
    IDWriteFontFace4_Release(fontface4);

    hr = IDWriteFactory_GetSystemFontCollection(factory, &syscollection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    count = IDWriteFontCollection_GetFontFamilyCount(syscollection);

    for (i = 0; i < count; i++) {
        WCHAR familynameW[256], facenameW[128];
        IDWriteLocalizedStrings *names;
        IDWriteFontFamily *family;
        UINT32 j, fontcount;
        IDWriteFont *font;

        hr = IDWriteFontCollection_GetFontFamily(syscollection, i, &family);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

        get_enus_string(names, familynameW, ARRAY_SIZE(familynameW));
        IDWriteLocalizedStrings_Release(names);

        fontcount = IDWriteFontFamily_GetFontCount(family);
        for (j = 0; j < fontcount; j++) {
            DWORD formats, expected_formats;

            hr = IDWriteFontFamily_GetFont(family, j, &font);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            hr = IDWriteFont_CreateFontFace(font, &fontface);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            hr = IDWriteFont_GetFaceNames(font, &names);
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

            get_enus_string(names, facenameW, ARRAY_SIZE(facenameW));

            IDWriteLocalizedStrings_Release(names);

            IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace4, (void **)&fontface4);

            /* Mask describes font as a whole. */
            formats = IDWriteFontFace4_GetGlyphImageFormats(fontface4);
            expected_formats = get_face_glyph_image_formats(fontface4);
            ok(formats == expected_formats, "%s - %s, expected formats %#lx, got formats %#lx.\n",
                wine_dbgstr_w(familynameW), wine_dbgstr_w(facenameW), expected_formats, formats);

            IDWriteFontFace4_Release(fontface4);
            IDWriteFontFace_Release(fontface);
            IDWriteFont_Release(font);
        }

        IDWriteFontFamily_Release(family);
    }

    IDWriteFontCollection_Release(syscollection);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_CreateCustomRenderingParams(void)
{
    static const struct custom_params_test
    {
        FLOAT gamma;
        FLOAT contrast;
        FLOAT cleartype_level;
        DWRITE_PIXEL_GEOMETRY geometry;
        DWRITE_RENDERING_MODE rendering_mode;
        HRESULT hr;
    } params_tests[] =
    {
        {  0.0f,  0.0f,  0.0f, DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE_NATURAL, E_INVALIDARG },
        {  0.0f,  0.1f,  0.0f, DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE_NATURAL, E_INVALIDARG },
        {  0.0f,  0.0f,  0.1f, DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE_NATURAL, E_INVALIDARG },
        { -0.1f,  0.0f,  0.0f, DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE_NATURAL, E_INVALIDARG },
        {  0.1f, -0.1f,  0.0f, DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE_NATURAL, E_INVALIDARG },
        {  0.1f,  0.0f, -0.1f, DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE_NATURAL, E_INVALIDARG },
        {  0.1f,  0.0f,  0.0f, DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE_NATURAL },
        {  0.01f, 0.0f,  0.0f, DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE_NATURAL },
        {  0.1f,  0.0f,  0.0f, DWRITE_PIXEL_GEOMETRY_BGR + 1, DWRITE_RENDERING_MODE_NATURAL, E_INVALIDARG },
        {  0.1f,  0.0f,  0.0f, DWRITE_PIXEL_GEOMETRY_BGR, DWRITE_RENDERING_MODE_OUTLINE + 1, E_INVALIDARG },
        {  0.1f,  0.0f,  2.0f, DWRITE_PIXEL_GEOMETRY_BGR, DWRITE_RENDERING_MODE_NATURAL },
    };
    IDWriteFactory *factory;
    unsigned int i;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();

    for (i = 0; i < ARRAY_SIZE(params_tests); i++) {
        IDWriteRenderingParams *params;

        winetest_push_context("%u", i);

        params = (void *)0xdeadbeef;
        hr = IDWriteFactory_CreateCustomRenderingParams(factory, params_tests[i].gamma, params_tests[i].contrast,
                params_tests[i].cleartype_level, params_tests[i].geometry, params_tests[i].rendering_mode, &params);
        ok(hr == params_tests[i].hr, "unexpected hr %#lx, expected %#lx.\n", hr, params_tests[i].hr);

        if (hr == S_OK) {
            ok(params_tests[i].gamma == IDWriteRenderingParams_GetGamma(params), "unexpected gamma %f, expected %f.\n",
                    IDWriteRenderingParams_GetGamma(params), params_tests[i].gamma);
            ok(params_tests[i].contrast == IDWriteRenderingParams_GetEnhancedContrast(params),
                    "unexpected contrast %f, expected %f.\n",
                    IDWriteRenderingParams_GetEnhancedContrast(params), params_tests[i].contrast);
            ok(params_tests[i].cleartype_level == IDWriteRenderingParams_GetClearTypeLevel(params),
                    "unexpected ClearType level %f, expected %f.\n",
                    IDWriteRenderingParams_GetClearTypeLevel(params), params_tests[i].cleartype_level);
            ok(params_tests[i].geometry == IDWriteRenderingParams_GetPixelGeometry(params),
                    "unexpected pixel geometry %u, expected %u.\n", IDWriteRenderingParams_GetPixelGeometry(params),
                    params_tests[i].geometry);
            ok(params_tests[i].rendering_mode == IDWriteRenderingParams_GetRenderingMode(params),
                    "unexpected rendering mode %u, expected %u.\n", IDWriteRenderingParams_GetRenderingMode(params),
                    params_tests[i].rendering_mode);
            IDWriteRenderingParams_Release(params);
        }
        else
            ok(params == NULL, "%u: expected NULL interface pointer on failure.\n", i);

        winetest_pop_context();
    }

    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
}

static void test_localfontfileloader(void)
{
    IDWriteFontFileLoader *loader, *loader2;
    IDWriteFactory *factory, *factory2;
    IDWriteFontFile *file, *file2;
    WCHAR *path;
    HRESULT hr;
    ULONG ref;

    factory = create_factory();
    factory2 = create_factory();

    path = create_testfontfile(test_fontfile);

    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Failed to create file reference, hr %#lx.\n", hr);

    hr = IDWriteFactory_CreateFontFileReference(factory2, path, NULL, &file2);
    ok(hr == S_OK, "Failed to create file reference, hr %#lx.\n", hr);
    ok(file != file2, "Unexpected file instance.\n");

    hr = IDWriteFontFile_GetLoader(file, &loader);
    ok(hr == S_OK, "Failed to get loader, hr %#lx.\n", hr);

    hr = IDWriteFontFile_GetLoader(file2, &loader2);
    ok(hr == S_OK, "Failed to get loader, hr %#lx.\n", hr);
    ok(loader == loader2, "Unexpected loader instance\n");

    IDWriteFontFile_Release(file);
    IDWriteFontFile_Release(file2);
    IDWriteFontFileLoader_Release(loader);
    IDWriteFontFileLoader_Release(loader2);
    ref = IDWriteFactory_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    ref = IDWriteFactory_Release(factory2);
    ok(ref == 0, "factory not released, %lu\n", ref);
    DELETE_FONTFILE(path);
}

static void test_AnalyzeContainerType(void)
{
    struct WOFFHeader2 woff2_header;
    struct WOFFHeader woff_header;
    DWRITE_CONTAINER_TYPE type;
    IDWriteFactory5 *factory;

    factory = create_factory_iid(&IID_IDWriteFactory5);
    if (!factory) {
        win_skip("AnalyzeContainerType() is not supported.\n");
        return;
    }

    type = IDWriteFactory5_AnalyzeContainerType(factory, NULL, 0);
    ok(type == DWRITE_CONTAINER_TYPE_UNKNOWN, "Unexpected container type %u.\n", type);

    type = IDWriteFactory5_AnalyzeContainerType(factory, (void const *)0xdeadbeef, 0);
    ok(type == DWRITE_CONTAINER_TYPE_UNKNOWN, "Unexpected container type %u.\n", type);

    memset(&woff_header, 0xff, sizeof(woff_header));
    woff_header.signature = GET_LE_DWORD(MS_WOFF_TAG);
    woff_header.length = 0;
    type = IDWriteFactory5_AnalyzeContainerType(factory, &woff_header, sizeof(woff_header));
    ok(type == DWRITE_CONTAINER_TYPE_WOFF, "Unexpected container type %u.\n", type);

    memset(&woff_header, 0xff, sizeof(woff_header));
    woff_header.signature = GET_LE_DWORD(MS_WOFF_TAG);
    type = IDWriteFactory5_AnalyzeContainerType(factory, &woff_header, sizeof(woff_header.signature));
    ok(type == DWRITE_CONTAINER_TYPE_WOFF, "Unexpected container type %u.\n", type);

    memset(&woff_header, 0xff, sizeof(woff_header));
    woff_header.signature = GET_LE_DWORD(MS_WOFF_TAG);
    type = IDWriteFactory5_AnalyzeContainerType(factory, &woff_header, sizeof(woff_header.signature) - 1);
    ok(type == DWRITE_CONTAINER_TYPE_UNKNOWN, "Unexpected container type %u.\n", type);

    memset(&woff2_header, 0xff, sizeof(woff2_header));
    woff2_header.signature = GET_LE_DWORD(MS_WOF2_TAG);
    type = IDWriteFactory5_AnalyzeContainerType(factory, &woff2_header, sizeof(woff2_header));
    ok(type == DWRITE_CONTAINER_TYPE_WOFF2, "Unexpected container type %u.\n", type);

    memset(&woff2_header, 0xff, sizeof(woff2_header));
    woff2_header.signature = GET_LE_DWORD(MS_WOF2_TAG);
    type = IDWriteFactory5_AnalyzeContainerType(factory, &woff2_header, sizeof(woff2_header.signature));
    ok(type == DWRITE_CONTAINER_TYPE_WOFF2, "Unexpected container type %u.\n", type);

    memset(&woff2_header, 0xff, sizeof(woff2_header));
    woff2_header.signature = GET_LE_DWORD(MS_WOF2_TAG);
    type = IDWriteFactory5_AnalyzeContainerType(factory, &woff2_header, sizeof(woff2_header.signature) - 1);
    ok(type == DWRITE_CONTAINER_TYPE_UNKNOWN, "Unexpected container type %u.\n", type);

    IDWriteFactory5_Release(factory);
}

static void test_UnpackFontFile(void)
{
    static const BYTE header[] = {0x00, 0x01, 0x00, 0x00, 0x00, 0x0a};
    static const struct
    {
        DWRITE_CONTAINER_TYPE type;
        const BYTE *data;
        UINT32 size;
    } cases[] =
    {
        {DWRITE_CONTAINER_TYPE_WOFF, container_fixture_woff, sizeof(container_fixture_woff)},
        {DWRITE_CONTAINER_TYPE_WOFF2, container_fixture_woff2, sizeof(container_fixture_woff2)},
    };
    IDWriteFontFileStream *stream, *second;
    const void *fragment;
    IDWriteFactory5 *factory;
    UINT64 size, time;
    unsigned int i;
    void *context;
    HRESULT hr;

    if (!(factory = create_factory_iid(&IID_IDWriteFactory5)))
    {
        win_skip("UnpackFontFile() is not supported.\n");
        return;
    }

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        winetest_push_context("Container %u", cases[i].type);
        stream = NULL;
        hr = IDWriteFactory5_UnpackFontFile(factory, cases[i].type, cases[i].data, cases[i].size, &stream);
        ok(hr == S_OK && stream, "UnpackFontFile returned %#lx, stream %p.\n", hr, stream);
        if (SUCCEEDED(hr) && stream)
        {
            size = 0;
            hr = IDWriteFontFileStream_GetFileSize(stream, &size);
            ok(hr == S_OK && size == 988, "GetFileSize returned %#lx, size %s.\n", hr, wine_dbgstr_longlong(size));
            time = 1;
            hr = IDWriteFontFileStream_GetLastWriteTime(stream, &time);
            ok(hr == E_NOTIMPL && !time, "GetLastWriteTime returned %#lx, time %s.\n", hr, wine_dbgstr_longlong(time));
            hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment, 0, sizeof(header), &context);
            ok(hr == S_OK, "Reading the sfnt header returned %#lx.\n", hr);
            if (SUCCEEDED(hr))
            {
                ok(!memcmp(fragment, header, sizeof(header)), "Unexpected sfnt header.\n");
                IDWriteFontFileStream_ReleaseFileFragment(stream, context);
            }
            if (size)
            {
                hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment, size - 1, 1, &context);
                ok(hr == S_OK, "Reading the last byte returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                    IDWriteFontFileStream_ReleaseFileFragment(stream, context);
                hr = IDWriteFontFileStream_ReadFileFragment(stream, &fragment, size, 0, &context);
                ok(hr == S_OK, "Reading an empty fragment at EOF returned %#lx.\n", hr);
                if (SUCCEEDED(hr))
                    IDWriteFontFileStream_ReleaseFileFragment(stream, context);
            }
            second = NULL;
            hr = IDWriteFactory5_UnpackFontFile(factory, cases[i].type, cases[i].data, cases[i].size, &second);
            ok(hr == S_OK && second && second != stream, "Second unpack returned %#lx, stream %p.\n", hr, second);
            if (second)
                IDWriteFontFileStream_Release(second);
            IDWriteFontFileStream_Release(stream);
        }
        winetest_pop_context();
    }
    IDWriteFactory5_Release(factory);
}

static void test_fontsetbuilder(void)
{
    IDWriteFontFaceReference *ref, *ref2, *ref3;
    IDWriteFontCollection1 *collection;
    IDWriteFontFaceReference1 *ref1;
    IDWriteFontSetBuilder1 *builder1;
    IDWriteFontSetBuilder *builder;
    DWRITE_FONT_AXIS_VALUE axis_values[4];
    IDWriteFactory3 *factory;
    UINT32 count, i, refcount;
    IDWriteFontSet *fontset;
    IDWriteFontFile *file;
    WCHAR *path;
    HRESULT hr;

    factory = create_factory_iid(&IID_IDWriteFactory3);
    if (!factory)
    {
        win_skip("IDWriteFontSetBuilder is not supported.\n");
        return;
    }

    EXPECT_REF(factory, 1);
    hr = IDWriteFactory3_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Failed to create font set builder, hr %#lx.\n", hr);
    EXPECT_REF(factory, 2);

    if (SUCCEEDED(hr = IDWriteFontSetBuilder_QueryInterface(builder, &IID_IDWriteFontSetBuilder1, (void **)&builder1)))
    {
        path = create_testfontfile(test_fontfile);

        hr = IDWriteFactory3_CreateFontFileReference(factory, path, NULL, &file);
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

        hr = IDWriteFontSetBuilder1_AddFontFile(builder1, file);
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

        hr = IDWriteFontSetBuilder1_CreateFontSet(builder1, &fontset);
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
        hr = IDWriteFactory3_CreateFontCollectionFromFontSet(factory, fontset, &collection);
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
        count = IDWriteFontCollection1_GetFontFamilyCount(collection);
        ok(count == 1, "Unexpected family count %u.\n", count);
        IDWriteFontCollection1_Release(collection);
        IDWriteFontSet_Release(fontset);

        hr = IDWriteFontSetBuilder1_AddFontFile(builder1, file);
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

        hr = IDWriteFontSetBuilder1_CreateFontSet(builder1, &fontset);
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

        hr = IDWriteFactory3_CreateFontCollectionFromFontSet(factory, fontset, &collection);
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
        check_familymodel(collection, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE);
        count = IDWriteFontCollection1_GetFontFamilyCount(collection);
        ok(count == 1, "Unexpected family count %u.\n", count);
        IDWriteFontCollection1_Release(collection);

        /* No attempt to eliminate duplicates. */
        count = IDWriteFontSet_GetFontCount(fontset);
        ok(count == 2, "Unexpected font count %u.\n", count);

        hr = IDWriteFontSet_GetFontFaceReference(fontset, 0, &ref);
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

        hr = IDWriteFontFaceReference_QueryInterface(ref, &IID_IDWriteFontFaceReference1, (void **)&ref1);
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

        count = IDWriteFontFaceReference1_GetFontAxisValueCount(ref1);
        todo_wine
        ok(count == 4, "Unexpected axis count %u.\n", count);

    if (count == 4)
    {
        hr = IDWriteFontFaceReference1_GetFontAxisValues(ref1, axis_values, ARRAY_SIZE(axis_values));
        ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

        ok(axis_values[0].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT, "Unexpected tag[0] %s.\n",
                wine_dbgstr_an((char *)&axis_values[0].axisTag, 4));
        ok(axis_values[0].value == 500.0f, "Unexpected value[0] %f.\n", axis_values[0].value);
        ok(axis_values[1].axisTag == DWRITE_FONT_AXIS_TAG_WIDTH, "Unexpected tag[1] %s.\n",
                wine_dbgstr_an((char *)&axis_values[1].axisTag, 4));
        ok(axis_values[1].value == 100.0f, "Unexpected value[1] %f.\n", axis_values[1].value);
        ok(axis_values[2].axisTag == DWRITE_FONT_AXIS_TAG_ITALIC, "Unexpected tag[2] %s.\n",
                wine_dbgstr_an((char *)&axis_values[2].axisTag, 4));
        ok(axis_values[2].value == 0.0f, "Unexpected value[2] %f.\n", axis_values[2].value);
        ok(axis_values[3].axisTag == DWRITE_FONT_AXIS_TAG_SLANT, "Unexpected tag[3] %s.\n",
                wine_dbgstr_an((char *)&axis_values[3].axisTag, 4));
        ok(axis_values[3].value == 0.0f, "Unexpected value[3] %f.\n", axis_values[3].value);
    }

        IDWriteFontFaceReference1_Release(ref1);

        IDWriteFontFaceReference_Release(ref);

        IDWriteFontSet_Release(fontset);

        IDWriteFontFile_Release(file);
        IDWriteFontSetBuilder1_Release(builder1);
    }
    else
        win_skip("IDWriteFontSetBuilder1 is not available.\n");
    IDWriteFontSetBuilder_Release(builder);

    hr = IDWriteFactory3_GetSystemFontCollection(factory, FALSE, &collection, FALSE);
    ok(hr == S_OK, "Failed to get system collection, hr %#lx.\n", hr);
    count = IDWriteFontCollection1_GetFontFamilyCount(collection);

    for (i = 0; i < count; i++) {
        IDWriteFontFamily1 *family;
        UINT32 j, fontcount;
        IDWriteFont3 *font;

        hr = IDWriteFontCollection1_GetFontFamily(collection, i, &family);
        ok(hr == S_OK, "Failed to get family, hr %#lx.\n", hr);

        fontcount = IDWriteFontFamily1_GetFontCount(family);
        for (j = 0; j < fontcount; ++j)
        {
            IDWriteFontSet *fontset;
            UINT32 setcount, id;

            hr = IDWriteFontFamily1_GetFont(family, j, &font);
            ok(hr == S_OK, "Failed to get font, hr %#lx.\n", hr);

            /* Create a set with a single font reference, test set properties. */
            hr = IDWriteFactory3_CreateFontSetBuilder(factory, &builder);
            ok(hr == S_OK, "Failed to create font set builder, hr %#lx.\n", hr);

            hr = IDWriteFont3_GetFontFaceReference(font, &ref);
            ok(hr == S_OK, "Failed to get fontface reference, hr %#lx.\n", hr);

            EXPECT_REF(ref, 1);
            hr = IDWriteFontSetBuilder_AddFontFaceReference(builder, ref);
            ok(hr == S_OK, "Failed to add fontface reference, hr %#lx.\n", hr);
            EXPECT_REF(ref, 1);

            hr = IDWriteFontSetBuilder_CreateFontSet(builder, &fontset);
            ok(hr == S_OK, "Failed to create a font set, hr %#lx.\n", hr);

            setcount = IDWriteFontSet_GetFontCount(fontset);
            ok(setcount == 1, "Unexpected font count %u.\n", setcount);

            ref2 = (void *)0xdeadbeef;
            hr = IDWriteFontSet_GetFontFaceReference(fontset, setcount, &ref2);
            ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);
            ok(!ref2, "Unexpected pointer.\n");

            ref2 = NULL;
            hr = IDWriteFontSet_GetFontFaceReference(fontset, 0, &ref2);
            ok(hr == S_OK, "Failed to get font face reference, hr %#lx.\n", hr);
            ok(ref2 != ref, "Unexpected reference.\n");

            ref3 = NULL;
            hr = IDWriteFontSet_GetFontFaceReference(fontset, 0, &ref3);
            ok(hr == S_OK, "Failed to get font face reference, hr %#lx.\n", hr);
            ok(ref2 != ref3, "Unexpected reference.\n");

            IDWriteFontFaceReference_Release(ref3);
            IDWriteFontFaceReference_Release(ref2);

            for (id = DWRITE_FONT_PROPERTY_ID_FAMILY_NAME; id < DWRITE_FONT_PROPERTY_ID_TOTAL; ++id)
            {
                IDWriteLocalizedStrings *values;
                WCHAR buffW[255], buff2W[255];
                UINT32 c, ivalue = 0;
                BOOL exists = FALSE;

                hr = IDWriteFontSet_GetPropertyValues(fontset, 0, id, &exists, &values);
                ok(hr == S_OK, "Failed to get property value, hr %#lx.\n", hr);

                if (id == DWRITE_FONT_PROPERTY_ID_WEIGHT || id == DWRITE_FONT_PROPERTY_ID_STRETCH
                        || id == DWRITE_FONT_PROPERTY_ID_STYLE)
                {
                    todo_wine
                    ok(exists, "Property %u expected to exist.\n", id);
                }

                if (!exists)
                    continue;

                switch (id)
                {
                case DWRITE_FONT_PROPERTY_ID_WEIGHT:
                    ivalue = IDWriteFont3_GetWeight(font);
                    break;
                case DWRITE_FONT_PROPERTY_ID_STRETCH:
                    ivalue = IDWriteFont3_GetStretch(font);
                    break;
                case DWRITE_FONT_PROPERTY_ID_STYLE:
                    ivalue = IDWriteFont3_GetStyle(font);
                    break;
                default:
                    ;
                }

                switch (id)
                {
                case DWRITE_FONT_PROPERTY_ID_WEIGHT:
                case DWRITE_FONT_PROPERTY_ID_STRETCH:
                case DWRITE_FONT_PROPERTY_ID_STYLE:
                    c = IDWriteLocalizedStrings_GetCount(values);
                    ok(c == 1, "Unexpected string count %u.\n", c);

                    buffW[0] = 'a';
                    hr = IDWriteLocalizedStrings_GetLocaleName(values, 0, buffW, ARRAY_SIZE(buffW));
                    ok(hr == S_OK, "Failed to get locale name, hr %#lx.\n", hr);
                    ok(!*buffW, "Unexpected locale %s.\n", wine_dbgstr_w(buffW));

                    buff2W[0] = 0;
                    hr = IDWriteLocalizedStrings_GetString(values, 0, buff2W, ARRAY_SIZE(buff2W));
                    ok(hr == S_OK, "Failed to get property string, hr %#lx.\n", hr);

                    wsprintfW(buffW, L"%u", ivalue);
                    ok(!lstrcmpW(buffW, buff2W), "Unexpected property value %s, expected %s.\n", wine_dbgstr_w(buff2W),
                        wine_dbgstr_w(buffW));
                    break;
                default:
                    ;
                }

                IDWriteLocalizedStrings_Release(values);
            }

            IDWriteFontSet_Release(fontset);
            IDWriteFontFaceReference_Release(ref);
            IDWriteFontSetBuilder_Release(builder);

            IDWriteFont3_Release(font);
        }

        IDWriteFontFamily1_Release(family);
    }

    IDWriteFontCollection1_Release(collection);

    refcount = IDWriteFactory3_Release(factory);
    ok(!refcount, "Factory not released, %u.\n", refcount);
}

static void test_font_resource(void)
{
    IDWriteFontFaceReference1 *reference, *reference2;
    IDWriteFontResource *resource, *resource2;
    IDWriteFontFile *fontfile, *fontfile2;
    DWRITE_FONT_AXIS_VALUE axis_values[2];
    IDWriteFontFace5 *fontface5;
    IDWriteFontFace *fontface;
    IDWriteFactory6 *factory;
    UINT32 count, index;
    HRESULT hr;
    ULONG ref;
    BOOL ret;

    if (!(factory = create_factory_iid(&IID_IDWriteFactory6)))
    {
        win_skip("IDWriteFactory6 is not supported.\n");
        return;
    }

    fontface = create_fontface((IDWriteFactory *)factory);

    count = 1;
    hr = IDWriteFontFace_GetFiles(fontface, &count, &fontfile);
    ok(hr == S_OK, "Failed to get file object, hr %#lx.\n", hr);

    hr = IDWriteFactory6_CreateFontResource(factory, fontfile, 0, &resource);
    ok(hr == S_OK, "Failed to create font resource, hr %#lx.\n", hr);

    hr = IDWriteFactory6_CreateFontResource(factory, fontfile, 0, &resource2);
    ok(hr == S_OK, "Failed to create font resource, hr %#lx.\n", hr);
    ok(resource != resource2, "Unexpected instance.\n");
    IDWriteFontResource_Release(resource2);

    hr = IDWriteFontResource_GetFontFile(resource, &fontfile2);
    ok(hr == S_OK, "Failed to get font file, hr %#lx.\n", hr);
    ok(fontfile2 == fontfile, "Unexpected file instance.\n");
    IDWriteFontFile_Release(fontfile2);

    index = IDWriteFontResource_GetFontFaceIndex(resource);
    ok(!index, "Unexpected index %u.\n", index);

    /* Specify axis value, font has no variations. */
    axis_values[0].axisTag = DWRITE_FONT_AXIS_TAG_WEIGHT;
    axis_values[0].value = 400.0f;
    hr = IDWriteFontResource_CreateFontFaceReference(resource, DWRITE_FONT_SIMULATIONS_NONE, axis_values, 1, &reference);
    ok(hr == S_OK, "Failed to create reference object, hr %#lx.\n", hr);

    count = IDWriteFontFaceReference1_GetFontAxisValueCount(reference);
    ok(count == 1, "Unexpected axis value count.\n");

    IDWriteFontFaceReference1_Release(reference);

    hr = IDWriteFactory6_CreateFontFaceReference(factory, fontfile, 0, DWRITE_FONT_SIMULATIONS_NONE, axis_values, 1,
            &reference);
    count = IDWriteFontFaceReference1_GetFontAxisValueCount(reference);
    ok(count == 1, "Unexpected axis value count.\n");
    IDWriteFontFaceReference1_Release(reference);

    EXPECT_REF(resource, 1);
    hr = IDWriteFontResource_CreateFontFaceReference(resource, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference);
    ok(hr == S_OK, "Failed to create reference object, hr %#lx.\n", hr);
    EXPECT_REF(resource, 1);

    hr = IDWriteFontResource_CreateFontFaceReference(resource, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0, &reference2);
    ok(hr == S_OK, "Failed to create reference object, hr %#lx.\n", hr);
    ok(reference != reference2, "Unexpected reference instance.\n");
    IDWriteFontFaceReference1_Release(reference2);
    IDWriteFontFaceReference1_Release(reference);

    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace5, (void **)&fontface5);
    ok(hr == S_OK, "Failed to get interface, hr %#lx.\n", hr);

    hr = IDWriteFontFace5_GetFontResource(fontface5, &resource2);
    ok(hr == S_OK, "Failed to get font resource, hr %#lx.\n", hr);
    ok(resource != resource2, "Unexpected resource instance.\n");
    IDWriteFontResource_Release(resource);

    hr = IDWriteFontFace5_GetFontResource(fontface5, &resource);
    ok(hr == S_OK, "Failed to get font resource, hr %#lx.\n", hr);
    ok(resource != resource2, "Unexpected resource instance.\n");
    EXPECT_REF(resource, 1);
    IDWriteFontResource_Release(resource);
    IDWriteFontResource_Release(resource2);

    IDWriteFontFace5_Release(fontface5);

    /* Reference equality regarding set axis values. */
    axis_values[0].axisTag = DWRITE_FONT_AXIS_TAG_WEIGHT;
    axis_values[0].value = 400.0f;
    axis_values[1].axisTag = DWRITE_FONT_AXIS_TAG_ITALIC;
    axis_values[1].value = 1.0f;
    hr = IDWriteFactory6_CreateFontFaceReference(factory, fontfile, 0, DWRITE_FONT_SIMULATIONS_NONE, axis_values, 2,
            &reference);
    count = IDWriteFontFaceReference1_GetFontAxisValueCount(reference);
    ok(count == 2, "Unexpected axis value count.\n");

    hr = IDWriteFactory6_CreateFontFaceReference(factory, fontfile, 0, DWRITE_FONT_SIMULATIONS_NONE, NULL, 0,
            &reference2);
    count = IDWriteFontFaceReference1_GetFontAxisValueCount(reference2);
    ok(!count, "Unexpected axis value count.\n");

    ret = IDWriteFontFaceReference1_Equals(reference, (IDWriteFontFaceReference *)reference2);
    ok(!ret, "Unexpected result.\n");
    IDWriteFontFaceReference1_Release(reference2);

    /* Different values order. */
    axis_values[0].axisTag = DWRITE_FONT_AXIS_TAG_ITALIC;
    axis_values[0].value = 1.0f;
    axis_values[1].axisTag = DWRITE_FONT_AXIS_TAG_WEIGHT;
    axis_values[1].value = 400.0f;
    hr = IDWriteFactory6_CreateFontFaceReference(factory, fontfile, 0, DWRITE_FONT_SIMULATIONS_NONE, axis_values, 2,
            &reference2);
    count = IDWriteFontFaceReference1_GetFontAxisValueCount(reference2);
    ok(count == 2, "Unexpected axis value count.\n");

    ret = IDWriteFontFaceReference1_Equals(reference, (IDWriteFontFaceReference *)reference2);
    ok(!ret, "Unexpected result.\n");
    IDWriteFontFaceReference1_Release(reference2);

    /* Different axis values. */
    axis_values[0].axisTag = DWRITE_FONT_AXIS_TAG_ITALIC;
    axis_values[0].value = 1.0f;
    axis_values[1].axisTag = DWRITE_FONT_AXIS_TAG_WEIGHT;
    axis_values[1].value = 401.0f;
    hr = IDWriteFactory6_CreateFontFaceReference(factory, fontfile, 0, DWRITE_FONT_SIMULATIONS_NONE, axis_values, 2,
            &reference2);
    count = IDWriteFontFaceReference1_GetFontAxisValueCount(reference2);
    ok(count == 2, "Unexpected axis value count.\n");

    ret = IDWriteFontFaceReference1_Equals(reference, (IDWriteFontFaceReference *)reference2);
    ok(!ret, "Unexpected result.\n");
    IDWriteFontFaceReference1_Release(reference2);

    memset(axis_values, 0, sizeof(axis_values));
    hr = IDWriteFontFaceReference1_GetFontAxisValues(reference, axis_values, 1);
    ok(hr == E_NOT_SUFFICIENT_BUFFER, "Unexpected hr %#lx.\n", hr);
    ok(!axis_values[0].axisTag, "Unexpected axis tag.\n");

    memset(axis_values, 0, sizeof(axis_values));
    hr = IDWriteFontFaceReference1_GetFontAxisValues(reference, axis_values, 2);
    ok(hr == S_OK, "Failed to get axis values, hr %#lx.\n", hr);
    ok(axis_values[0].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT, "Unexpected axis tag.\n");

    hr = IDWriteFontFaceReference1_CreateFontFace(reference, &fontface5);
    ok(hr == S_OK, "Failed to create a font face, hr %#lx.\n", hr);
    IDWriteFontFace5_Release(fontface5);

    IDWriteFontFaceReference1_Release(reference);

    IDWriteFontFile_Release(fontfile);

    IDWriteFontFace_Release(fontface);
    ref = IDWriteFactory6_Release(factory);
    ok(ref == 0, "Factory wasn't released, %lu.\n", ref);
}

static BOOL get_expected_is_color(IDWriteFontFace2 *fontface)
{
    void *context;
    UINT32 size;
    BOOL exists;
    void *data;
    HRESULT hr;

    hr = IDWriteFontFace2_TryGetFontTable(fontface, MS_CPAL_TAG, (const void **)&data, &size, &context, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    if (context)
        IDWriteFontFace2_ReleaseFontTable(fontface, context);

    if (exists)
    {
        hr = IDWriteFontFace2_TryGetFontTable(fontface, MS_COLR_TAG, (const void **)&data, &size, &context, &exists);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        if (context)
            IDWriteFontFace2_ReleaseFontTable(fontface, context);
    }

    return exists;
}

static void test_IsColorFont(void)
{
    IDWriteFontCollection *collection;
    IDWriteFactory2 *factory;
    UINT32 count, i;
    ULONG refcount;
    HRESULT hr;

    factory = create_factory_iid(&IID_IDWriteFactory2);

    if (!factory)
    {
        win_skip("IsColorFont() is not supported.\n");
        return;
    }

    hr = IDWriteFactory2_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Failed to get font collection, hr %#lx.\n", hr);

    count = IDWriteFontCollection_GetFontFamilyCount(collection);
    for (i = 0; i < count; ++i)
    {
        IDWriteLocalizedStrings *names;
        IDWriteFontFamily *family;
        UINT32 font_count, j;
        WCHAR nameW[256];

        hr = IDWriteFontCollection_GetFontFamily(collection, i, &family);
        ok(hr == S_OK, "Failed to get family, hr %#lx.\n", hr);

        hr = IDWriteFontFamily_GetFamilyNames(family, &names);
        ok(hr == S_OK, "Failed to get names, hr %#lx.\n", hr);
        get_enus_string(names, nameW, ARRAY_SIZE(nameW));
        IDWriteLocalizedStrings_Release(names);

        font_count = IDWriteFontFamily_GetFontCount(family);

        for (j = 0; j < font_count; ++j)
        {
            BOOL is_color_font, is_color_face, is_color_expected;
            IDWriteFontFace2 *fontface2;
            IDWriteFontFace *fontface;
            IDWriteFont2 *font2;
            IDWriteFont *font;

            hr = IDWriteFontFamily_GetFont(family, j, &font);
            ok(hr == S_OK, "Failed to get font, hr %#lx.\n", hr);

            hr = IDWriteFont_QueryInterface(font, &IID_IDWriteFont2, (void **)&font2);
            ok(hr == S_OK, "Failed to get interface, hr %#lx.\n", hr);
            IDWriteFont_Release(font);

            hr = IDWriteFont2_CreateFontFace(font2, &fontface);
            ok(hr == S_OK, "Failed to create fontface, hr %#lx.\n", hr);

            hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace2, (void **)&fontface2);
            ok(hr == S_OK, "Failed to get interface, hr %#lx.\n", hr);
            IDWriteFontFace_Release(fontface);

            is_color_font = IDWriteFont2_IsColorFont(font2);
            is_color_face = IDWriteFontFace2_IsColorFont(fontface2);
            ok(is_color_font == is_color_face, "Unexpected color flag.\n");

            is_color_expected = get_expected_is_color(fontface2);
            ok(is_color_expected == is_color_face, "Unexpected is_color flag %d for %s, font %d.\n",
                    is_color_face, wine_dbgstr_w(nameW), j);

            IDWriteFontFace2_Release(fontface2);
            IDWriteFont2_Release(font2);
        }

        IDWriteFontFamily_Release(family);
    }

    IDWriteFontCollection_Release(collection);
    refcount = IDWriteFactory2_Release(factory);
    ok(refcount == 0, "Factory not released, refcount %lu.\n", refcount);
}

static void test_GetVerticalGlyphVariants(void)
{
    UINT16 glyphs[1], glyph_variants[1];
    IDWriteFontFace1 *fontface1;
    IDWriteFontFace *fontface;
    IDWriteFactory *factory;
    unsigned int ch;
    ULONG refcount;
    HRESULT hr;
    BOOL ret;

    factory = create_factory();

    fontface = create_fontface(factory);
    hr = IDWriteFontFace_QueryInterface(fontface, &IID_IDWriteFontFace1, (void **)&fontface1);
    IDWriteFontFace_Release(fontface);
    if (FAILED(hr))
    {
        win_skip("GetVerticalGlyphVariants() is not supported.\n");
        IDWriteFactory_Release(factory);
        return;
    }

    ch = 'A';
    *glyphs = 0;
    hr = IDWriteFontFace1_GetGlyphIndices(fontface1, &ch, 1, glyphs);
    ok(hr == S_OK, "Failed to get glyph, hr %#lx.\n", hr);
    ok(!!*glyphs, "Unexpected glyph %u.\n", glyphs[0]);

    memset(glyph_variants, 0, sizeof(glyph_variants));
    hr = IDWriteFontFace1_GetVerticalGlyphVariants(fontface1, 1, glyphs, glyph_variants);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    ok(glyphs[0] == glyph_variants[0], "Unexpected glyph.\n");

    ret = IDWriteFontFace1_HasVerticalGlyphVariants(fontface1);
    ok(!ret, "Unexpected flag.\n");

    IDWriteFontFace1_Release(fontface1);
    refcount = IDWriteFactory_Release(factory);
    ok(!refcount, "Factory not released, refcount %lu.\n", refcount);
}

static HANDLE get_collection_expiration_event(IDWriteFontCollection *collection)
{
    IDWriteFontCollection3 *collection3;
    HANDLE event;
    HRESULT hr;

    hr = IDWriteFontCollection_QueryInterface(collection, &IID_IDWriteFontCollection3, (void **)&collection3);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    event = IDWriteFontCollection3_GetExpirationEvent(collection3);
    IDWriteFontCollection3_Release(collection3);

    return event;
}

static void test_expiration_event(void)
{
    IDWriteFontCollection *collection, *collection2;
    IDWriteFontCollection3 *collection3;
    IDWriteFactory *factory, *factory2;
    unsigned int refcount;
    HANDLE event, event2;
    HRESULT hr;

    factory = create_factory();

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontCollection_QueryInterface(collection, &IID_IDWriteFontCollection3, (void **)&collection3);
    if (FAILED(hr))
    {
        win_skip("Expiration events are not supported.\n");
        IDWriteFontCollection_Release(collection);
        IDWriteFactory_Release(factory);
        return;
    }
    IDWriteFontCollection3_Release(collection3);

    event = get_collection_expiration_event(collection);
    todo_wine
    ok(!!event, "Unexpected event handle.\n");

    /* Compare handles with another isolated factory. */
    factory2 = create_factory();

    hr = IDWriteFactory_GetSystemFontCollection(factory2, &collection2, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    event2 = get_collection_expiration_event(collection2);
todo_wine {
    ok(!!event2, "Unexpected event handle.\n");
    ok(event != event2, "Unexpected event handle.\n");
}
    IDWriteFontCollection_Release(collection2);

    IDWriteFontCollection_Release(collection);

    refcount = IDWriteFactory_Release(factory2);
    ok(!refcount, "Unexpected factory refcount %u.\n", refcount);
    refcount = IDWriteFactory_Release(factory);
    ok(!refcount, "Unexpected factory refcount %u.\n", refcount);
}

static void test_family_font_set(void)
{
    IDWriteFontCollection *collection;
    IDWriteFontFamily2 *family2;
    IDWriteFontFamily *family;
    IDWriteFactory *factory;
    unsigned int count, refcount;
    IDWriteFontSet1 *fontset, *fontset2;
    IDWriteLocalizedStrings *values;
    IDWriteFontResource *resource;
    WCHAR buffW[64];
    BOOL exists;
    HRESULT hr;

    factory = create_factory();

    hr = IDWriteFactory_GetSystemFontCollection(factory, &collection, FALSE);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontCollection_GetFontFamily(collection, 0, &family);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    if (SUCCEEDED(IDWriteFontFamily_QueryInterface(family, &IID_IDWriteFontFamily2, (void **)&family2)))
    {
        hr = IDWriteFontFamily2_GetFontSet(family2, &fontset);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        hr = IDWriteFontFamily2_GetFontSet(family2, &fontset2);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(fontset != fontset2, "Unexpected fontset instance.\n");

        count = IDWriteFontSet1_GetFontCount(fontset);

        /* Invalid property id. */
        exists = TRUE;
        values = (void *)0xdeadbeef;
        hr = IDWriteFontSet1_GetPropertyValues(fontset, 0, 100, &exists, &values);
        ok(FAILED(hr), "Unexpected hr %#lx.\n", hr);
        ok(!exists && !values, "Unexpected return value.\n");

        /* Invalid index. */
        exists = TRUE;
        values = (void *)0xdeadbeef;
        hr = IDWriteFontSet1_GetPropertyValues(fontset, count, DWRITE_FONT_PROPERTY_ID_POSTSCRIPT_NAME, &exists, &values);
        ok(FAILED(hr), "Unexpected hr %#lx.\n", hr);
        ok(!exists && !values, "Unexpected return value.\n");

        exists = TRUE;
        values = (void *)0xdeadbeef;
        hr = IDWriteFontSet1_GetPropertyValues(fontset, count, 100, &exists, &values);
        ok(FAILED(hr), "Unexpected hr %#lx.\n", hr);
        ok(!exists && !values, "Unexpected return value.\n");

        hr = IDWriteFontSet1_GetPropertyValues(fontset, 0, DWRITE_FONT_PROPERTY_ID_POSTSCRIPT_NAME, &exists, &values);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        ok(exists == !!values, "Unexpected return value.\n");
        if (values)
        {
            hr = IDWriteLocalizedStrings_GetString(values, 0, buffW, ARRAY_SIZE(buffW));
            ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
            IDWriteLocalizedStrings_Release(values);
        }

        hr = IDWriteFontSet1_CreateFontResource(fontset, 100, &resource);
        ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

        hr = IDWriteFontSet1_CreateFontResource(fontset, 0, &resource);
        ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
        IDWriteFontResource_Release(resource);

        IDWriteFontSet1_Release(fontset2);
        IDWriteFontSet1_Release(fontset);

        IDWriteFontFamily2_Release(family2);
    }
    else
        win_skip("IDWriteFontFamily2 is not supported.\n");

    IDWriteFontFamily_Release(family);
    IDWriteFontCollection_Release(collection);

    refcount = IDWriteFactory_Release(factory);
    ok(!refcount, "Unexpected factory refcount %u.\n", refcount);
}

static void test_system_font_set(void)
{
    IDWriteFontSet *fontset, *filtered_set;
    IDWriteFontFaceReference *ref;
    IDWriteFontFace3 *fontface;
    IDWriteFactory3 *factory;
    DWRITE_FONT_PROPERTY p;
    unsigned int count;
    HRESULT hr;

    if (!(factory = create_factory_iid(&IID_IDWriteFactory3)))
    {
        win_skip("System font set is not supported.\n");
        return;
    }

    hr = IDWriteFactory3_GetSystemFontSet(factory, &fontset);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    count = IDWriteFontSet_GetFontCount(fontset);
    ok(!!count, "Unexpected font count %u.\n", count);

    p.propertyId = DWRITE_FONT_PROPERTY_ID_FULL_NAME;
    p.propertyValue = L"Tahoma";
    p.localeName = L"";
    hr = IDWriteFontSet_GetMatchingFonts(fontset, &p, 1, &filtered_set);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    count = IDWriteFontSet_GetFontCount(filtered_set);
    ok(!!count, "Unexpected font count %u.\n", count);

    hr = IDWriteFontSet_GetFontFaceReference(filtered_set, 0, &ref);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteFontFaceReference_CreateFontFace(ref, &fontface);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    IDWriteFontFace3_Release(fontface);
    IDWriteFontFaceReference_Release(ref);

    IDWriteFontSet_Release(filtered_set);

    IDWriteFontSet_Release(fontset);

    IDWriteFactory3_Release(factory);
}

static void test_CreateFontCollectionFromFontSet(void)
{
    unsigned int index, count, refcount;
    IDWriteFontCollection1 *collection;
    IDWriteFontSetBuilder1 *builder;
    DWRITE_FONT_PROPERTY props[1];
    IDWriteFontFaceReference *ref;
    IDWriteFactory5 *factory;
    IDWriteFontSet *fontset;
    IDWriteFontFile *file;
    WCHAR *path;
    BOOL exists;
    HRESULT hr;

    if (!(factory = create_factory_iid(&IID_IDWriteFactory5)))
    {
        win_skip("_CreateFontCollectionFromFontSet() is not available.\n");
        return;
    }

    hr = IDWriteFactory5_CreateFontSetBuilder(factory, &builder);
    ok(hr == S_OK, "Failed to create font set builder, hr %#lx.\n", hr);

    path = create_testfontfile(test_fontfile);

    hr = IDWriteFactory5_CreateFontFileReference(factory, path, NULL, &file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    hr = IDWriteFontSetBuilder1_AddFontFile(builder, file);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    /* Add same file, with explicit properties. */
    hr = IDWriteFactory5_CreateFontFaceReference_(factory, file, 0, DWRITE_FONT_SIMULATIONS_NONE, &ref);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
    props[0].propertyId = DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME;
    props[0].propertyValue = L"Another Font";
    props[0].localeName = L"en-US";
    hr = IDWriteFontSetBuilder1_AddFontFaceReference_(builder, ref, props, 1);
    todo_wine
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
    IDWriteFontFaceReference_Release(ref);

    hr = IDWriteFontSetBuilder1_CreateFontSet(builder, &fontset);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    hr = IDWriteFactory5_CreateFontCollectionFromFontSet(factory, fontset, &collection);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);

    count = IDWriteFontCollection1_GetFontFamilyCount(collection);
    todo_wine
    ok(count == 2, "Unexpected family count %u.\n", count);

    /* Explicit fontset properties are prioritized and not replaced by actual properties from a file. */
    exists = FALSE;
    hr = IDWriteFontCollection1_FindFamilyName(collection, L"Another Font", &index, &exists);
    ok(hr == S_OK, "Unexpected hr %#lx.\n",hr);
    todo_wine
    ok(!!exists, "Unexpected return value %d.\n", exists);

    IDWriteFontCollection1_Release(collection);
    IDWriteFontSet_Release(fontset);

    IDWriteFontSetBuilder1_Release(builder);

    IDWriteFontFile_Release(file);
    refcount = IDWriteFactory5_Release(factory);
    ok(!refcount, "Unexpected factory refcount %u.\n", refcount);
    DELETE_FONTFILE(path);
}

static void test_GetMatchingFontsByLOGFONT(void)
{
    IDWriteFontSet *systemset, *set;
    IDWriteGdiInterop1 *interop;
    IDWriteGdiInterop *interop0;
    IDWriteFactory3 *factory;
    ULONG refcount, count;
    LOGFONTW logfont;
    HRESULT hr;

    factory = create_factory_iid(&IID_IDWriteFactory3);
    if (!factory)
    {
        win_skip("Skipping GetMatchingFontsByLOGFONT() tests.\n");
        return;
    }

    hr = IDWriteFactory3_GetSystemFontSet(factory, &systemset);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    interop = NULL;
    hr = IDWriteFactory3_GetGdiInterop(factory, &interop0);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteGdiInterop_QueryInterface(interop0, &IID_IDWriteGdiInterop1, (void **)&interop);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);
    IDWriteGdiInterop_Release(interop0);

    memset(&logfont, 0, sizeof(logfont));
    logfont.lfHeight = 12;
    logfont.lfWidth  = 12;
    logfont.lfWeight = FW_BOLD;
    logfont.lfItalic = 1;
    lstrcpyW(logfont.lfFaceName, L"tahoma");

    hr = IDWriteGdiInterop1_GetMatchingFontsByLOGFONT(interop, NULL, systemset, &set);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteGdiInterop1_GetMatchingFontsByLOGFONT(interop, &logfont, NULL, &set);
    ok(hr == E_INVALIDARG, "Unexpected hr %#lx.\n", hr);

    hr = IDWriteGdiInterop1_GetMatchingFontsByLOGFONT(interop, &logfont, systemset, &set);
    ok(hr == S_OK, "Unexpected hr %#lx.\n", hr);

    count = IDWriteFontSet_GetFontCount(set);
    ok(count > 0, "Unexpected count %lu.\n", count);

    IDWriteFontSet_Release(set);

    IDWriteGdiInterop1_Release(interop);
    IDWriteFontSet_Release(systemset);

    refcount = IDWriteFactory3_Release(factory);
    ok(!refcount, "Factory wasn't released, %lu.\n", refcount);
}

struct test_download_listener
{
    IDWriteFontDownloadListener IDWriteFontDownloadListener_iface;
    LONG refcount;
    unsigned int calls;
    IDWriteFontDownloadQueue *queue;
    IUnknown *context;
    HRESULT result;
    DWORD thread;
    UINT64 generation;
    UINT32 remove_token;
    HRESULT remove_hr;
};

static ULONG WINAPI download_listener_AddRef(IDWriteFontDownloadListener *iface)
{
    struct test_download_listener *listener = CONTAINING_RECORD(iface, struct test_download_listener,
            IDWriteFontDownloadListener_iface);

    return InterlockedIncrement(&listener->refcount);
}

static ULONG WINAPI download_listener_Release(IDWriteFontDownloadListener *iface)
{
    struct test_download_listener *listener = CONTAINING_RECORD(iface, struct test_download_listener,
            IDWriteFontDownloadListener_iface);

    return InterlockedDecrement(&listener->refcount);
}

static HRESULT WINAPI download_listener_QueryInterface(IDWriteFontDownloadListener *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDWriteFontDownloadListener))
        return E_NOINTERFACE;
    *out = iface;
    IDWriteFontDownloadListener_AddRef(iface);
    return S_OK;
}

static void WINAPI download_listener_DownloadCompleted(IDWriteFontDownloadListener *iface,
        IDWriteFontDownloadQueue *queue, IUnknown *context, HRESULT result)
{
    struct test_download_listener *listener = CONTAINING_RECORD(iface, struct test_download_listener,
            IDWriteFontDownloadListener_iface);

    ++listener->calls;
    listener->queue = queue;
    listener->context = context;
    listener->result = result;
    listener->thread = GetCurrentThreadId();
    listener->generation = IDWriteFontDownloadQueue_GetGenerationCount(queue);
    if (listener->remove_token)
    {
        listener->remove_hr = IDWriteFontDownloadQueue_RemoveListener(queue, listener->remove_token);
        listener->remove_token = 0;
    }
}

static const IDWriteFontDownloadListenerVtbl download_listener_vtbl =
{
    download_listener_QueryInterface,
    download_listener_AddRef,
    download_listener_Release,
    download_listener_DownloadCompleted,
};

static void test_font_download_queue(void)
{
    struct test_download_listener listener =
    {
        .IDWriteFontDownloadListener_iface = {&download_listener_vtbl}, .refcount = 1,
    };
    IDWriteFontDownloadQueue *queue, *queue2;
    IDWriteFactory3 *factory, *factory2;
    UINT32 token = 0, duplicate = 0, reused = 0;
    BOOL is_empty;
    UINT64 count;
    HRESULT hr;
    ULONG ref;

    factory = create_factory_iid(&IID_IDWriteFactory3);
    if (!factory)
    {
        win_skip("GetFontDownloadQueue() is not supported\n");
        return;
    }

    hr = IDWriteFactory3_GetFontDownloadQueue(factory, &queue);
    ok(hr == S_OK, "got %#lx\n", hr);

    hr = IDWriteFactory3_GetFontDownloadQueue(factory, &queue2);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(queue == queue2, "Got unexpected object\n");
    IDWriteFontDownloadQueue_Release(queue2);

    factory2 = create_factory_iid(&IID_IDWriteFactory3);
    ok(!!factory2, "Create factory failed\n");
    hr = IDWriteFactory3_GetFontDownloadQueue(factory2, &queue2);
    ok(hr == S_OK, "got %#lx\n", hr);
    ok(queue != queue2, "Got unexpected object\n");
    IDWriteFontDownloadQueue_Release(queue2);
    IDWriteFactory3_Release(factory2);

    is_empty = IDWriteFontDownloadQueue_IsEmpty(queue);
    ok(is_empty, "Expected empty queue\n");

    count = IDWriteFontDownloadQueue_GetGenerationCount(queue);
    ok(count == 0, "Got unexpected generation count %I64u\n", count);

    hr = IDWriteFontDownloadQueue_RemoveListener(queue, ~0u);
    ok(hr == E_INVALIDARG, "Removing an unused token returned %#lx.\n", hr);
    hr = IDWriteFontDownloadQueue_AddListener(queue, &listener.IDWriteFontDownloadListener_iface, &token);
    ok(hr == S_OK && token == 1 && listener.refcount == 2,
            "First registration returned %#lx, token %u, references %ld.\n", hr, token, listener.refcount);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontDownloadQueue_AddListener(queue, &listener.IDWriteFontDownloadListener_iface, &duplicate);
        ok(hr == S_OK && duplicate == 2 && listener.refcount == 3,
                "Duplicate registration returned %#lx, token %u, references %ld.\n", hr, duplicate, listener.refcount);
        hr = IDWriteFontDownloadQueue_RemoveListener(queue, token);
        ok(hr == S_OK && listener.refcount == 2, "Removing the listener returned %#lx, references %ld.\n",
                hr, listener.refcount);
        hr = IDWriteFontDownloadQueue_RemoveListener(queue, token);
        ok(hr == E_INVALIDARG, "Removing the listener again returned %#lx.\n", hr);
        hr = IDWriteFontDownloadQueue_AddListener(queue, &listener.IDWriteFontDownloadListener_iface, &reused);
        ok(hr == S_OK && reused == token && listener.refcount == 3,
                "Registration after removal returned %#lx, token %u, references %ld.\n", hr, reused, listener.refcount);
    }

    IDWriteFontDownloadQueue_Release(queue);
    ref = IDWriteFactory3_Release(factory);
    ok(ref == 0, "factory not released, %lu\n", ref);
    ok(listener.refcount == 1, "Factory teardown left %ld listener references.\n", listener.refcount);
}

static void test_font_download_notifications(void)
{
    struct test_download_listener first =
    {
        .IDWriteFontDownloadListener_iface = {&download_listener_vtbl}, .refcount = 1, .remove_hr = E_PENDING,
    };
    struct test_download_listener second =
    {
        .IDWriteFontDownloadListener_iface = {&download_listener_vtbl}, .refcount = 1,
    };
    IUnknown *context = (IUnknown *)&first.IDWriteFontDownloadListener_iface;
    IDWriteFontDownloadQueue *queue;
    IDWriteFactory3 *factory;
    UINT32 first_token = 0, second_token = 0;
    HRESULT hr;

    if (!(factory = create_factory_iid(&IID_IDWriteFactory3)))
    {
        win_skip("GetFontDownloadQueue() is not supported.\n");
        return;
    }
    hr = IDWriteFactory3_GetFontDownloadQueue(factory, &queue);
    ok(hr == S_OK, "GetFontDownloadQueue returned %#lx.\n", hr);
    IDWriteFactory3_Release(factory);
    if (FAILED(hr))
        return;

    hr = IDWriteFontDownloadQueue_AddListener(queue, &first.IDWriteFontDownloadListener_iface, &first_token);
    ok(hr == S_OK, "Adding the first listener returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IDWriteFontDownloadQueue_BeginDownload(queue, context);
    ok(hr == S_OK && first.calls == 2, "BeginDownload returned %#lx and made %u callbacks.\n", hr, first.calls);
    ok(first.queue == queue && first.context == context && first.thread == GetCurrentThreadId() && first.result == S_OK,
            "Unexpected callback queue %p, context %p, thread %lu and result %#lx.\n",
            first.queue, first.context, first.thread, first.result);
    ok(first.generation == 1, "Callback observed generation %I64u.\n", first.generation);

    hr = IDWriteFontDownloadQueue_AddListener(queue, &second.IDWriteFontDownloadListener_iface, &second_token);
    ok(hr == S_OK, "Adding the second listener returned %#lx.\n", hr);
    if (FAILED(hr))
        goto done;

    first.remove_token = second_token;
    hr = IDWriteFontDownloadQueue_BeginDownload(queue, NULL);
    ok(hr == S_OK && first.calls == 3 && second.calls == 0,
            "BeginDownload returned %#lx with %u and %u callbacks.\n", hr, first.calls, second.calls);
    ok(first.remove_hr == S_OK && second.refcount == 1 && first.generation == 2,
            "Callback removal returned %#lx, references %ld, generation %I64u.\n",
            first.remove_hr, second.refcount, first.generation);
    hr = IDWriteFontDownloadQueue_CancelDownload(queue);
    ok(hr == S_OK && IDWriteFontDownloadQueue_IsEmpty(queue) &&
            IDWriteFontDownloadQueue_GetGenerationCount(queue) == 2,
            "CancelDownload returned %#lx or changed an empty queue.\n", hr);

done:
    IDWriteFontDownloadQueue_Release(queue);
    ok(first.refcount == 1 && second.refcount == 1, "Listener references are %ld and %ld.\n",
            first.refcount, second.refcount);
}

START_TEST(font)
{
    IDWriteFactory *factory;

    if (!(factory = create_factory())) {
        win_skip("failed to create factory\n");
        return;
    }

    test_object_lifetime();
    test_CreateFontFromLOGFONT();
    test_CreateBitmapRenderTarget();
    test_GetFontFamily();
    test_GetFamilyNames();
    test_CreateFontFace();
    test_GetMetrics();
    test_system_fontcollection();
    test_ConvertFontFaceToLOGFONT();
    test_CustomFontCollection();
    test_CreateCustomFontFileReference();
    test_CreateFontFileReference();
    test_shared_isolated();
    test_GetUnicodeRanges();
    test_GetFontFromFontFace();
    test_GetFirstMatchingFont();
    test_GetMatchingFonts();
    test_GetInformationalStrings();
    test_GetGdiInterop();
    test_CreateFontFaceFromHdc();
    test_GetSimulations();
    test_GetFaceNames();
    test_TryGetFontTable();
    test_ConvertFontToLOGFONT();
    test_CreateStreamFromKey();
    test_ReadFileFragment();
    test_GetDesignGlyphMetrics();
    test_GetDesignGlyphAdvances();
    test_variable_glyph_advances();
    test_cff_design_bounds();
    test_bold_design_width(DWRITE_FONT_FACE_TYPE_TRUETYPE, 3);
    test_bold_design_width(DWRITE_FONT_FACE_TYPE_CFF, 6);
    test_design_glyph_bearings();
    test_zero_advance_bold_design();
    test_IsMonospacedFont();
    test_GetGlyphRunOutline();
    test_truetype_bold_outline();
    test_composite_vertical_metrics();
    test_variable_composite_vertical_metrics();
    test_sideways_gdi_bearings();
    test_instructed_gdi_widths();
    test_composite_outline_offsets();
    test_GetEudcFontCollection();
    test_GetCaretMetrics();
    test_GetGlyphCount();
    test_GetKerningPairAdjustments();
    test_CreateRenderingParams();
    test_CreateGlyphRunAnalysis();
    test_GetGdiCompatibleMetrics();
    test_GetPanose();
    test_GetGdiCompatibleGlyphAdvances();
    test_GetRecommendedRenderingMode();
    test_unreadable_font_table();
    test_GetAlphaBlendParams();
    test_CreateAlphaTexture();
    test_IsSymbolFont();
    test_GetPaletteEntries();
    test_TranslateColorGlyphRun();
    test_HasCharacter();
    test_CreateFontFaceReference();
    test_GetFontSignature();
    test_font_properties();
    test_HasVerticalGlyphVariants();
    test_HasKerningPairs();
    test_ComputeGlyphOrigins();
    test_inmemory_file_loader();
    test_GetGlyphImageFormats();
    test_CreateCustomRenderingParams();
    test_localfontfileloader();
    test_AnalyzeContainerType();
    test_UnpackFontFile();
    test_fontsetbuilder();
    test_font_resource();
    test_IsColorFont();
    test_GetVerticalGlyphVariants();
    test_expiration_event();
    test_family_font_set();
    test_system_font_set();
    test_CreateFontCollectionFromFontSet();
    test_GetMatchingFontsByLOGFONT();
    test_font_download_queue();
    test_font_download_notifications();

    IDWriteFactory_Release(factory);
}
