/*
 *    Font and collections
 *
 * Copyright 2011 Huw Davies
 * Copyright 2012, 2014-2022 Nikolay Sivov for CodeWeavers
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

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>

#define COBJMACROS

#include "dwrite_private.h"
#include "unixlib.h"

WINE_DEFAULT_DEBUG_CHANNEL(dwrite);
WINE_DECLARE_DEBUG_CHANNEL(dwrite_file);

#define MS_HEAD_TAG DWRITE_MAKE_OPENTYPE_TAG('h','e','a','d')
#define MS_OS2_TAG  DWRITE_MAKE_OPENTYPE_TAG('O','S','/','2')
#define MS_CMAP_TAG DWRITE_MAKE_OPENTYPE_TAG('c','m','a','p')
#define MS_NAME_TAG DWRITE_MAKE_OPENTYPE_TAG('n','a','m','e')
#define MS_VDMX_TAG DWRITE_MAKE_OPENTYPE_TAG('V','D','M','X')
#define MS_GASP_TAG DWRITE_MAKE_OPENTYPE_TAG('g','a','s','p')
#define MS_CPAL_TAG DWRITE_MAKE_OPENTYPE_TAG('C','P','A','L')
#define MS_COLR_TAG DWRITE_MAKE_OPENTYPE_TAG('C','O','L','R')

static const FLOAT RECOMMENDED_OUTLINE_AA_THRESHOLD = 100.0f;
static const FLOAT RECOMMENDED_OUTLINE_A_THRESHOLD = 350.0f;
static const FLOAT RECOMMENDED_NATURAL_PPEM = 20.0f;

struct cache_key
{
    float size;
    unsigned short glyph;
    unsigned short mode;
};

struct cache_entry
{
    struct wine_rb_entry entry;
    struct list mru;
    struct cache_key key;
    int advance;
    RECT bbox;
    BYTE *bitmap;
    unsigned int bitmap_size;
    unsigned int is_1bpp : 1;
    unsigned int has_contours : 1;
    unsigned int has_advance : 1;
    unsigned int has_bbox : 1;
    unsigned int has_bitmap : 1;
};

/* Ignore dx and dy because FreeType doesn't actually use it */
static inline void matrix_2x2_from_dwrite_matrix(MATRIX_2X2 *m1, const DWRITE_MATRIX *m2)
{
    m1->m11 = m2->m11;
    m1->m12 = m2->m12;
    m1->m21 = m2->m21;
    m1->m22 = m2->m22;
}

static void fontface_release_cache_entry(struct cache_entry *entry)
{
    free(entry->bitmap);
    free(entry);
}

static struct cache_entry * fontface_get_cache_entry(struct dwrite_fontface *fontface, size_t size,
        const struct cache_key *key)
{
    struct cache_entry *entry, *old_entry;
    struct wine_rb_entry *e;

    if (!(e = wine_rb_get(&fontface->cache.tree, key)))
    {
        if (!(entry = calloc(1, sizeof(*entry)))) return NULL;
        entry->key = *key;
        list_init(&entry->mru);

        size += sizeof(*entry);

        if ((fontface->cache.size + size > fontface->cache.max_size) && !list_empty(&fontface->cache.mru))
        {
            old_entry = LIST_ENTRY(list_tail(&fontface->cache.mru), struct cache_entry, mru);
            fontface->cache.size -= (old_entry->bitmap_size + sizeof(*old_entry));
            wine_rb_remove(&fontface->cache.tree, &old_entry->entry);
            list_remove(&old_entry->mru);
            fontface_release_cache_entry(old_entry);
        }

        if (wine_rb_put(&fontface->cache.tree, key, &entry->entry) == -1)
        {
            WARN("Failed to add cache entry.\n");
            free(entry);
            return NULL;
        }

        fontface->cache.size += size;
    }
    else
        entry = WINE_RB_ENTRY_VALUE(e, struct cache_entry, entry);

    list_remove(&entry->mru);
    list_add_head(&fontface->cache.mru, &entry->mru);

    return entry;
}

static int fontface_get_glyph_advance(struct dwrite_fontface *fontface, float fontsize, unsigned short glyph,
        unsigned short mode, BOOL *has_contours)
{
    struct cache_key key = { .size = fontsize, .glyph = glyph, .mode = mode };
    struct get_glyph_advance_params params;
    struct cache_entry *entry;
    unsigned int value;

    if (has_contours)
        *has_contours = FALSE;

    if (!(entry = fontface_get_cache_entry(fontface, 0, &key)))
        return 0;

    if (!entry->has_advance)
    {
        params.object = fontface->get_font_object(fontface);
        params.glyph = glyph;
        params.mode = mode;
        params.emsize = fontsize;
        params.use_hvar = fontface->has_hvar && mode == DWRITE_MEASURING_MODE_NATURAL &&
                (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE);
        params.advance = &entry->advance;
        params.has_contours = &value;

        UNIX_CALL(get_glyph_advance, &params);

        entry->has_contours = !!value;
        entry->has_advance = 1;
    }

    if (has_contours)
        *has_contours = entry->has_contours;
    return entry->advance;
}

BOOL fontface_glyph_has_contours(struct dwrite_fontface *fontface, UINT16 glyph)
{
    BOOL has_contours;

    EnterCriticalSection(&fontface->cs);
    fontface_get_glyph_advance(fontface, fontface->metrics.designUnitsPerEm, glyph,
            DWRITE_MEASURING_MODE_NATURAL, &has_contours);
    LeaveCriticalSection(&fontface->cs);
    return has_contours;
}

void dwrite_fontface_get_glyph_bbox(IDWriteFontFace *iface, struct dwrite_glyphbitmap *bitmap)
{
    struct cache_key key = { .size = bitmap->emsize, .glyph = bitmap->glyph,
            .mode = bitmap->gridfit ? DWRITE_MEASURING_MODE_GDI_CLASSIC : DWRITE_MEASURING_MODE_NATURAL };
    struct dwrite_fontface *fontface = unsafe_impl_from_IDWriteFontFace(iface);
    struct get_glyph_bbox_params params;
    struct cache_entry *entry;

    params.object = fontface->get_font_object(fontface);
    params.glyph_image_formats = fontface->glyph_image_formats;
    params.simulations = bitmap->simulations;
    params.glyph = bitmap->glyph;
    params.gridfit = bitmap->gridfit;
    params.rounding = bitmap->sampling;
    params.emsize = bitmap->emsize;
    params.offset_x = bitmap->offset_x;
    params.offset_y = bitmap->offset_y;
    matrix_2x2_from_dwrite_matrix(&params.m, bitmap->m ? bitmap->m : &identity);

    EnterCriticalSection(&fontface->cs);
    if (bitmap->sampling || bitmap->simulations != fontface->simulations ||
            (bitmap->m && memcmp(&params.m, &identity_2x2, sizeof(params.m))) || bitmap->offset_x || bitmap->offset_y)
    {
        params.bbox = &bitmap->bbox;
        UNIX_CALL(get_glyph_bbox, &params);
    }
    else if ((entry = fontface_get_cache_entry(fontface, 0, &key)))
    {
        if (!entry->has_bbox)
        {
            params.bbox = &entry->bbox;
            UNIX_CALL(get_glyph_bbox, &params);
            entry->has_bbox = 1;
        }
        bitmap->bbox = entry->bbox;
    }
    LeaveCriticalSection(&fontface->cs);
}

static unsigned int get_glyph_bitmap_pitch(DWRITE_RENDERING_MODE1 rendering_mode, INT width)
{
    return rendering_mode == DWRITE_RENDERING_MODE1_ALIASED ? ((width + 31) >> 5) << 2 : (width + 3) / 4 * 4;
}

static size_t get_sample_size(const RECT *bounds, struct dwrite_sample_grid grid, int *pitch, unsigned int *rows)
{
    LONGLONG width = (LONGLONG)bounds->right - bounds->left;
    LONGLONG height = (LONGLONG)bounds->bottom - bounds->top;

    if (width <= 0 || height <= 0 || width > (INT_MAX - 2 * grid.padding) / grid.horizontal ||
            height > INT_MAX / grid.vertical)
        return 0;

    *pitch = width * grid.horizontal + 2 * grid.padding;
    *rows = height * grid.vertical;
    return *rows <= SIZE_MAX / *pitch ? (size_t)*pitch * *rows : 0;
}

static HRESULT dwrite_fontface_get_glyph_bitmap(struct dwrite_fontface *fontface, DWRITE_RENDERING_MODE1 rendering_mode,
        unsigned int *is_1bpp, struct dwrite_glyphbitmap *bitmap)
{
    struct cache_key key = { .size = bitmap->emsize, .glyph = bitmap->glyph,
            .mode = bitmap->gridfit ? DWRITE_MEASURING_MODE_GDI_CLASSIC : DWRITE_MEASURING_MODE_NATURAL };
    struct get_glyph_bitmap_params params;
    const RECT *bbox = &bitmap->bbox;
    unsigned int bitmap_size, _1bpp;
    struct cache_entry *entry;
    HRESULT hr = S_OK;

    bitmap_size = bitmap->sampling ? 0 : bitmap->pitch * (bbox->bottom - bbox->top);

    params.object = fontface->get_font_object(fontface);
    params.glyph_image_formats = fontface->glyph_image_formats;
    params.simulations = bitmap->simulations;
    params.glyph = bitmap->glyph;
    params.mode = rendering_mode;
    params.gridfit = bitmap->gridfit;
    params.emsize = bitmap->emsize;
    params.offset_x = bitmap->offset_x;
    params.offset_y = bitmap->offset_y;
    params.bbox = bitmap->bbox;
    params.sampling = bitmap->sampling;
    params.pitch = bitmap->pitch;
    params.bitmap = bitmap->buf;
    params.is_1bpp = is_1bpp;
    matrix_2x2_from_dwrite_matrix(&params.m, bitmap->m ? bitmap->m : &identity);

    EnterCriticalSection(&fontface->cs);
    if (bitmap->sampling)
        hr = !UNIX_CALL(get_glyph_bitmap, &params) ? S_OK : E_FAIL;
    else if (bitmap->simulations != fontface->simulations ||
            (bitmap->m && memcmp(&params.m, &identity_2x2, sizeof(params.m))) || bitmap->offset_x || bitmap->offset_y)
    {
        UNIX_CALL(get_glyph_bitmap, &params);
    }
    else if ((entry = fontface_get_cache_entry(fontface, bitmap_size, &key)))
    {
        if (entry->has_bitmap)
        {
            memcpy(bitmap->buf, entry->bitmap, entry->bitmap_size);
        }
        else
        {
            params.is_1bpp = &_1bpp;
            UNIX_CALL(get_glyph_bitmap, &params);

            entry->bitmap_size = bitmap_size;
            if ((entry->bitmap = malloc(entry->bitmap_size)))
                memcpy(entry->bitmap, bitmap->buf, entry->bitmap_size);
            entry->is_1bpp = !!_1bpp;
            entry->has_bitmap = 1;
        }
        *is_1bpp = entry->is_1bpp;
    }
    else
        hr = E_FAIL;
    LeaveCriticalSection(&fontface->cs);

    return hr;
}

static int fontface_cache_compare(const void *k, const struct wine_rb_entry *e)
{
    const struct cache_entry *entry = WINE_RB_ENTRY_VALUE(e, const struct cache_entry, entry);
    const struct cache_key *key = k, *key2 = &entry->key;

    if (key->size != key2->size) return key->size < key2->size ? -1 : 1;
    if (key->glyph != key2->glyph) return (int)key->glyph - (int)key2->glyph;
    if (key->mode != key2->mode) return (int)key->mode - (int)key2->mode;
    return 0;
}

static void fontface_cache_init(struct dwrite_fontface *fontface)
{
    wine_rb_init(&fontface->cache.tree, fontface_cache_compare);
    list_init(&fontface->cache.mru);
    fontface->cache.max_size = 0x8000;
}

static void fontface_cache_clear(struct dwrite_fontface *fontface)
{
    struct cache_entry *entry, *entry2;

    LIST_FOR_EACH_ENTRY_SAFE(entry, entry2, &fontface->cache.mru, struct cache_entry, mru)
    {
        list_remove(&entry->mru);
        fontface_release_cache_entry(entry);
    }
    memset(&fontface->cache, 0, sizeof(fontface->cache));
}

struct dwrite_font_propvec {
    FLOAT stretch;
    FLOAT style;
    FLOAT weight;
};

struct dwrite_font_data
{
    LONG refcount;

    DWRITE_FONT_STYLE style;
    DWRITE_FONT_STRETCH stretch;
    DWRITE_FONT_WEIGHT weight;
    DWRITE_PANOSE panose;
    FONTSIGNATURE fontsig;
    UINT32 flags; /* enum font_flags */
    struct dwrite_font_propvec propvec;
    struct dwrite_cmap cmap;
    /* Static axis for weight/width/italic. */
    DWRITE_FONT_AXIS_VALUE axis[4];

    DWRITE_FONT_METRICS1 metrics;
    IDWriteLocalizedStrings *info_strings[DWRITE_INFORMATIONAL_STRING_SUPPORTED_SCRIPT_LANGUAGE_TAG + 1];
    IDWriteLocalizedStrings *family_names;
    IDWriteLocalizedStrings *names;

    /* data needed to create fontface instance */
    DWRITE_FONT_FACE_TYPE face_type;
    IDWriteFontFile *file;
    UINT32 face_index;
    struct dwrite_fontset_entry *fontset_entry;

    WCHAR *facename;

    USHORT simulations;

    LOGFONTW lf;

    /* used to mark font as tested when scanning for simulation candidate */
    unsigned int bold_sim_tested : 1;
    unsigned int oblique_sim_tested : 1;
};

struct dwrite_fontfamily_data
{
    LONG refcount;

    IDWriteLocalizedStrings *familyname;
    IDWriteLocalizedStrings *system_alias;

    struct dwrite_font_data **fonts;
    size_t size;
    size_t count;

    unsigned int has_normal_face : 1;
    unsigned int has_oblique_face : 1;
    unsigned int has_italic_face : 1;
};

struct dwrite_fontcollection
{
    IDWriteFontCollection3 IDWriteFontCollection3_iface;
    LONG refcount;

    IDWriteFactory7 *factory;
#ifdef __LIBERNT__
    BOOL com_factory_ref; /* a system collection also holds a COM reference on the factory */
#endif
    struct font_expiration *expiration;
    DWRITE_FONT_FAMILY_MODEL family_model;
    struct dwrite_fontfamily_data **family_data;
    size_t size;
    size_t count;

    struct
    {
        struct dwrite_fontset_entry **entries;
        unsigned int count;
    } set;
};

struct dwrite_fontfamily
{
    IDWriteFontFamily2 IDWriteFontFamily2_iface;
    IDWriteFontList2 IDWriteFontList2_iface;
    LONG refcount;

    struct dwrite_fontfamily_data *data;
    struct dwrite_fontcollection *collection;
};

struct dwrite_fontlist
{
    IDWriteFontList2 IDWriteFontList2_iface;
    LONG refcount;

    struct dwrite_font_data **fonts;
    UINT32 font_count;
    struct dwrite_fontfamily *family;
    struct dwrite_fontcollection *collection;
    IDWriteFontSet4 *matches;
};

struct dwrite_font
{
    IDWriteFont3 IDWriteFont3_iface;
    LONG refcount;

    DWRITE_FONT_STYLE style;
    DWRITE_FONT_SIMULATIONS simulations;
    struct dwrite_font_data *data;
    struct dwrite_fontfamily *family;
};

enum runanalysis_flags {
    RUNANALYSIS_BOUNDS_READY  = 1 << 0,
    RUNANALYSIS_BITMAP_READY  = 1 << 1,
    RUNANALYSIS_USE_TRANSFORM = 1 << 2
};

struct dwrite_glyphrunanalysis
{
    IDWriteGlyphRunAnalysis IDWriteGlyphRunAnalysis_iface;
    LONG refcount;

    DWRITE_RENDERING_MODE1 rendering_mode;
    DWRITE_TEXT_ANTIALIAS_MODE aa_mode;
    DWRITE_FONT_SIMULATIONS simulations;
    unsigned int gridfit;
    unsigned int sampling;
    DWRITE_TEXTURE_TYPE texture_type; /* derived from rendering mode specified on creation */
    DWRITE_GLYPH_RUN run; /* glyphAdvances and glyphOffsets are not used */
    DWRITE_MATRIX m;
    UINT16 *glyphs;
    D2D_POINT_2F *origins;

    UINT8 flags;
    RECT bounds;
    BYTE *bitmap;
    size_t max_glyph_bitmap_size;
};

struct color_run_glyph
{
    struct dwrite_colorglyph colr;
    DWRITE_GLYPH_IMAGE_FORMATS format;
    UINT16 index;
};

struct dwrite_colorglyphenum
{
    IDWriteColorGlyphRunEnumerator1 IDWriteColorGlyphRunEnumerator1_iface;
    LONG refcount;

    D2D1_POINT_2F origin;             /* original run origin */

    IDWriteFontFace7 *fontface;       /* for convenience */
    DWRITE_COLOR_GLYPH_RUN1 colorrun; /* returned with GetCurrentRun() */
    UINT32 glyph_count;
    UINT32 position;
    FLOAT distance;
    UINT32 palette;                   /* palette index to get layer color from */
    DWRITE_GLYPH_IMAGE_FORMATS outline_format;
    DWRITE_MEASURING_MODE measuring_mode;
    FLOAT *advances;                  /* original or measured advances for base glyphs */
    FLOAT *color_advances;            /* returned color run points to this */
    DWRITE_GLYPH_OFFSET *offsets;     /* original offsets, or NULL */
    DWRITE_GLYPH_OFFSET *color_offsets; /* returned color run offsets, or NULL */
    UINT16 *glyphindices;             /* returned color run points to this */
    struct color_run_glyph *glyphs;
    BOOL has_regular_glyphs;          /* TRUE if there's any glyph without a color */
    struct dwrite_fonttable colr;     /* used to access layers */
};

struct dwrite_fontfile
{
    IDWriteFontFile IDWriteFontFile_iface;
    LONG refcount;

    IDWriteFontFileLoader *loader;
    void *reference_key;
    UINT32 key_size;
    IDWriteFontFileStream *stream;
};

struct dwrite_fontfacereference
{
    IDWriteFontFaceReference1 IDWriteFontFaceReference1_iface;
    LONG refcount;

    IDWriteFontFile *file;
    UINT32 index;
    USHORT simulations;
    DWRITE_FONT_AXIS_VALUE *axis_values;
    UINT32 axis_values_count;
    IDWriteFactory7 *factory;
    struct dwrite_fontset_entry *fontset_entry;
    IDWriteLocalizedStrings *system_alias;
};

static const IDWriteFontFaceReference1Vtbl fontfacereferencevtbl;

struct dwrite_fontresource
{
    IDWriteFontResource IDWriteFontResource_iface;
    LONG refcount;

    IDWriteFontFile *file;
    UINT32 face_index;
    IDWriteFactory7 *factory;
    DWRITE_FONT_FACE_TYPE face_type;

    struct dwrite_var_axis *axis;
    unsigned int axis_count;
};

struct dwrite_fontset_entry_desc
{
    IDWriteFontFile *file;
    DWRITE_FONT_FACE_TYPE face_type;
    unsigned int face_index;
    unsigned int simulations;
    DWRITE_FONT_SOURCE_TYPE source_type;
    DWRITE_FONT_AXIS_VALUE *axis_values;
    unsigned int axis_value_count;
    const DWRITE_FONT_AXIS_RANGE *axis_ranges;
    unsigned int axis_range_count;
    const DWRITE_FONT_PROPERTY *props;
    unsigned int property_count;
    BOOL explicit_metadata;
    BOOL named_instance;
};

struct dwrite_fontset_entry
{
    LONG refcount;
    IDWriteFontFile *file;
    DWRITE_FONT_FACE_TYPE face_type;
    unsigned int face_index;
    unsigned int simulations;
    DWRITE_FONT_SOURCE_TYPE source_type;
    DWRITE_FONT_AXIS_VALUE *axis_values;
    unsigned int axis_value_count;
    struct dwrite_var_axis *axes;
    unsigned int axis_count;
    BOOL named_instance;
    IDWriteLocalizedStrings *props[DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME + 1];
};

enum fontset_owner
{
    FONTSET_CALLER,
    FONTSET_PARENT,
    FONTSET_FACTORY,
};

struct dwrite_fontset
{
    IDWriteFontSet4 IDWriteFontSet4_iface;
    LONG refcount;
    IDWriteFactory7 *factory;
    struct font_expiration *expiration;

    struct dwrite_fontset_entry **entries;
    unsigned int count;
    struct dwrite_fontset *first_resources;

    BOOL is_system;
    BOOL factory_cached;
    LONG factory_refs;
#ifdef __LIBERNT__
    BOOL internal_ref;  /* keeps the factory alive without a COM reference */
#endif
};

#ifdef __LIBERNT__
static void fontset_use_internal_factory_ref(IDWriteFontSet1 *iface);
#endif

struct dwrite_font_match
{
    struct dwrite_fontset_entry *entry;
    double distance;
    double dot;
    double source_distance;
    double source_deviation;
    unsigned int index;
    BOOL wss_family_match;
};

struct dwrite_fontset_builder
{
    IDWriteFontSetBuilder2 IDWriteFontSetBuilder2_iface;
    LONG refcount;
    IDWriteFactory7 *factory;

    struct dwrite_fontset_entry **entries;
    size_t count;
    size_t capacity;

    BOOL is_system;
};

static HRESULT fontset_create_from_font_data(IDWriteFactory7 *factory, struct dwrite_font_data **fonts,
        unsigned int count, struct font_expiration *expiration, IDWriteFontSet1 **ret);
static HRESULT fontset_create_from_set(IDWriteFactory7 *factory, struct dwrite_fontset_entry **src_entries,
        unsigned int count, BOOL is_system, struct font_expiration *expiration, IDWriteFontSet **ret);
static HRESULT fontset_create_entry(IDWriteFontFile *file, DWRITE_FONT_FACE_TYPE face_type,
        unsigned int face_index, unsigned int simulations, struct dwrite_fontset_entry **ret);
static HRESULT fontset_entry_create_reference(IDWriteFactory7 *factory, const struct dwrite_fontset_entry *entry,
        DWRITE_FONT_SIMULATIONS simulations, IDWriteFontFaceReference1 **reference);
static BOOL fontset_is_same_fontfile(IDWriteFontFile *left, IDWriteFontFile *right);
static BOOL fontset_is_same_resource(const struct dwrite_fontset_entry *left, const struct dwrite_fontset_entry *right);
static HRESULT fontset_get_file_axes(const struct dwrite_fontset_entry *entry,
        struct dwrite_var_axis **axes, unsigned int *count);
static float fontset_entry_axis_value(const struct dwrite_fontset_entry *entry, const struct dwrite_var_axis *axis);
static IDWriteLocalizedStrings *fontset_entry_get_property(struct dwrite_fontset_entry *entry,
        DWRITE_FONT_PROPERTY_ID property);

static struct dwrite_fontset_entry * addref_fontset_entry(struct dwrite_fontset_entry *entry)
{
    InterlockedIncrement(&entry->refcount);
    return entry;
}

static HRESULT fontset_create_fontface(IDWriteFactory7 *factory, struct dwrite_fontset_entry *entry,
        IDWriteLocalizedStrings *system_alias,
        DWRITE_FONT_SIMULATIONS simulations, IDWriteFontFace7 **fontface)
{
    struct fontface_desc desc = { 0 };

    desc.system_alias = system_alias;
    desc.factory = factory;
    desc.face_type = entry->face_type;
    desc.file = entry->file;
    desc.index = entry->face_index;
    desc.simulations = simulations;
    desc.fontset_entry = entry;
    desc.axis_values = entry->axis_values;
    desc.axis_value_count = entry->axis_value_count;
    return factory_create_fontface(&desc, fontface);
}

static void dwrite_grab_font_table(void *context, UINT32 table, const BYTE **data, UINT32 *size, void **data_context)
{
    struct dwrite_fontface *fontface = context;
    BOOL exists = FALSE;

    if (FAILED(IDWriteFontFace7_TryGetFontTable(&fontface->IDWriteFontFace7_iface, table, (const void **)data,
            size, data_context, &exists)) || !exists)
    {
        *data = NULL;
        *size = 0;
        *data_context = NULL;
    }
}

static void dwrite_release_font_table(void *context, void *data_context)
{
    struct dwrite_fontface *fontface = context;
    IDWriteFontFace7_ReleaseFontTable(&fontface->IDWriteFontFace7_iface, data_context);
}

static UINT16 dwrite_get_font_upem(void *context)
{
    struct dwrite_fontface *fontface = context;
    return fontface->metrics.designUnitsPerEm;
}

static UINT16 dwritefontface_get_glyph(struct dwrite_fontface *fontface, unsigned int ch)
{
    dwrite_cmap_init(&fontface->cmap, NULL, fontface->index, fontface->type);
    return opentype_cmap_get_glyph(&fontface->cmap, ch);
}

static BOOL dwrite_has_glyph(void *context, unsigned int codepoint)
{
    struct dwrite_fontface *fontface = context;
    return !!dwritefontface_get_glyph(fontface, codepoint);
}

static UINT16 dwrite_get_glyph(void *context, unsigned int codepoint)
{
    struct dwrite_fontface *fontface = context;
    return dwritefontface_get_glyph(fontface, codepoint);
}

static const struct shaping_font_ops dwrite_font_ops =
{
    dwrite_grab_font_table,
    dwrite_release_font_table,
    dwrite_get_font_upem,
    dwrite_has_glyph,
    dwrite_get_glyph,
};

struct scriptshaping_cache *fontface_get_shaping_cache(struct dwrite_fontface *fontface)
{
    if (fontface->shaping_cache)
        return fontface->shaping_cache;

    return fontface->shaping_cache = create_scriptshaping_cache(fontface, &dwrite_font_ops);
}

static inline struct dwrite_fontface *impl_from_IDWriteFontFace7(IDWriteFontFace7 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontface, IDWriteFontFace7_iface);
}

static struct dwrite_fontface *impl_from_IDWriteFontFaceReference(IDWriteFontFaceReference *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontface, IDWriteFontFaceReference_iface);
}

static inline struct dwrite_font *impl_from_IDWriteFont3(IDWriteFont3 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_font, IDWriteFont3_iface);
}

static struct dwrite_font *unsafe_impl_from_IDWriteFont(IDWriteFont *iface);
static struct dwrite_fontfacereference *unsafe_impl_from_IDWriteFontFaceReference(IDWriteFontFaceReference *iface);

static inline struct dwrite_fontfile *impl_from_IDWriteFontFile(IDWriteFontFile *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontfile, IDWriteFontFile_iface);
}

static inline struct dwrite_fontfamily *impl_from_IDWriteFontFamily2(IDWriteFontFamily2 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontfamily, IDWriteFontFamily2_iface);
}

static inline struct dwrite_fontfamily *impl_family_from_IDWriteFontList2(IDWriteFontList2 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontfamily, IDWriteFontList2_iface);
}

static inline struct dwrite_fontcollection *impl_from_IDWriteFontCollection3(IDWriteFontCollection3 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontcollection, IDWriteFontCollection3_iface);
}

static inline struct dwrite_glyphrunanalysis *impl_from_IDWriteGlyphRunAnalysis(IDWriteGlyphRunAnalysis *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_glyphrunanalysis, IDWriteGlyphRunAnalysis_iface);
}

static inline struct dwrite_colorglyphenum *impl_from_IDWriteColorGlyphRunEnumerator1(IDWriteColorGlyphRunEnumerator1 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_colorglyphenum, IDWriteColorGlyphRunEnumerator1_iface);
}

static inline struct dwrite_fontlist *impl_from_IDWriteFontList2(IDWriteFontList2 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontlist, IDWriteFontList2_iface);
}

static inline struct dwrite_fontfacereference *impl_from_IDWriteFontFaceReference1(IDWriteFontFaceReference1 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontfacereference, IDWriteFontFaceReference1_iface);
}

static struct dwrite_fontresource *impl_from_IDWriteFontResource(IDWriteFontResource *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontresource, IDWriteFontResource_iface);
}

static struct dwrite_fontset_builder *impl_from_IDWriteFontSetBuilder2(IDWriteFontSetBuilder2 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontset_builder, IDWriteFontSetBuilder2_iface);
}

static struct dwrite_fontset *fontset_from_iface(IDWriteFontSet4 *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_fontset, IDWriteFontSet4_iface);
}

static struct dwrite_fontset *impl_from_IDWriteFontSet4(IDWriteFontSet4 *iface)
{
    struct dwrite_fontset *set = fontset_from_iface(iface);
    struct dwrite_fontset *first = InterlockedCompareExchangePointer((void **)&set->first_resources, NULL, NULL);

    return first ? first : set;
}

static struct dwrite_fontset *unsafe_impl_from_IDWriteFontSet(IDWriteFontSet *iface);
static HRESULT fontset_match_axis_values(struct dwrite_fontset *source, const DWRITE_FONT_PROPERTY *property,
        const DWRITE_FONT_AXIS_VALUE *axis_values, unsigned int num_values, DWRITE_FONT_SIMULATIONS allowed_simulations,
        BOOL hybrid, IDWriteFontSet4 **fontset);
static HRESULT create_matched_font(const struct dwrite_fontlist *list, UINT32 index, IDWriteFont3 **font);

static HRESULT get_cached_glyph_metrics(struct dwrite_fontface *fontface, UINT16 glyph, struct dwrite_glyph_metrics *metrics)
{
    static const struct dwrite_glyph_metrics nil;
    struct dwrite_glyph_metrics *block = fontface->glyphs[glyph >> GLYPH_BLOCK_SHIFT];

    if (!block || !memcmp(&block[glyph & GLYPH_BLOCK_MASK], &nil, sizeof(*metrics))) return S_FALSE;
    memcpy(metrics, &block[glyph & GLYPH_BLOCK_MASK], sizeof(*metrics));
    return S_OK;
}

static HRESULT set_cached_glyph_metrics(struct dwrite_fontface *fontface, UINT16 glyph, struct dwrite_glyph_metrics *metrics)
{
    struct dwrite_glyph_metrics **block = &fontface->glyphs[glyph >> GLYPH_BLOCK_SHIFT];

    if (!*block)
    {
        /* start new block */
        if (!(*block = calloc(GLYPH_BLOCK_SIZE, sizeof(*metrics))))
            return E_OUTOFMEMORY;
    }

    memcpy(&(*block)[glyph & GLYPH_BLOCK_MASK], metrics, sizeof(*metrics));
    return S_OK;
}

const void* get_fontface_table(IDWriteFontFace7 *fontface, UINT32 tag, struct dwrite_fonttable *table)
{
    HRESULT hr;

    if (table->data || !table->exists)
        return table->data;

    table->exists = FALSE;
    hr = IDWriteFontFace7_TryGetFontTable(fontface, tag, (const void **)&table->data, &table->size, &table->context,
        &table->exists);
    if (FAILED(hr) || !table->exists) {
        TRACE("Font does not have %s table\n", debugstr_fourcc(tag));
        return NULL;
    }

    return table->data;
}

static void init_font_prop_vec(DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STRETCH stretch, DWRITE_FONT_STYLE style,
    struct dwrite_font_propvec *vec)
{
    vec->stretch = ((INT32)stretch - DWRITE_FONT_STRETCH_NORMAL) * 11.0f;
    vec->style = (float)style * 7.0f;
    vec->weight = ((INT32)weight - DWRITE_FONT_WEIGHT_NORMAL) / 100.0f * 5.0f;
}

static FLOAT get_font_prop_vec_distance(const struct dwrite_font_propvec *left, const struct dwrite_font_propvec *right)
{
    return powf(left->stretch - right->stretch, 2) + powf(left->style - right->style, 2) + powf(left->weight - right->weight, 2);
}

static FLOAT get_font_prop_vec_dotproduct(const struct dwrite_font_propvec *left, const struct dwrite_font_propvec *right)
{
    return left->stretch * right->stretch + left->style * right->style + left->weight * right->weight;
}

static const struct dwrite_fonttable *get_fontface_vdmx(struct dwrite_fontface *fontface)
{
    get_fontface_table(&fontface->IDWriteFontFace7_iface, MS_VDMX_TAG, &fontface->vdmx);
    return &fontface->vdmx;
}

static const struct dwrite_fonttable *get_fontface_gasp(struct dwrite_fontface *fontface)
{
    get_fontface_table(&fontface->IDWriteFontFace7_iface, MS_GASP_TAG, &fontface->gasp);
    return &fontface->gasp;
}

static const struct dwrite_fonttable *get_fontface_cpal(struct dwrite_fontface *fontface)
{
    get_fontface_table(&fontface->IDWriteFontFace7_iface, MS_CPAL_TAG, &fontface->cpal);
    return &fontface->cpal;
}

static struct dwrite_font_data * addref_font_data(struct dwrite_font_data *data)
{
    InterlockedIncrement(&data->refcount);
    return data;
}

static void release_font_data(struct dwrite_font_data *data)
{
    int i;

    if (InterlockedDecrement(&data->refcount) > 0)
        return;

    for (i = 0; i < ARRAY_SIZE(data->info_strings); ++i)
    {
        if (data->info_strings[i])
            IDWriteLocalizedStrings_Release(data->info_strings[i]);
    }
    if (data->names)
        IDWriteLocalizedStrings_Release(data->names);

    if (data->family_names)
        IDWriteLocalizedStrings_Release(data->family_names);

    dwrite_cmap_release(&data->cmap);
    if (data->fontset_entry)
        release_fontset_entry(data->fontset_entry);
    IDWriteFontFile_Release(data->file);
    free(data->facename);
    free(data);
}

static void release_fontfamily_data(struct dwrite_fontfamily_data *data)
{
    size_t i;

    if (InterlockedDecrement(&data->refcount) > 0)
        return;

    for (i = 0; i < data->count; ++i)
        release_font_data(data->fonts[i]);
    free(data->fonts);
    if (data->system_alias)
        IDWriteLocalizedStrings_Release(data->system_alias);
    IDWriteLocalizedStrings_Release(data->familyname);
    free(data);
}

void fontface_detach_from_cache(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    fontface->cached = NULL;
}

static BOOL is_same_fontfile(IDWriteFontFile *left, IDWriteFontFile *right)
{
    UINT32 left_key_size, right_key_size;
    const void *left_key, *right_key;
    HRESULT hr;

    if (left == right)
        return TRUE;

    hr = IDWriteFontFile_GetReferenceKey(left, &left_key, &left_key_size);
    if (FAILED(hr))
        return FALSE;

    hr = IDWriteFontFile_GetReferenceKey(right, &right_key, &right_key_size);
    if (FAILED(hr))
        return FALSE;

    if (left_key_size != right_key_size)
        return FALSE;

    return !memcmp(left_key, right_key, left_key_size);
}

static HRESULT WINAPI dwritefontface_QueryInterface(IDWriteFontFace7 *iface, REFIID riid, void **obj)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontFace7) ||
        IsEqualIID(riid, &IID_IDWriteFontFace6) ||
        IsEqualIID(riid, &IID_IDWriteFontFace5) ||
        IsEqualIID(riid, &IID_IDWriteFontFace4) ||
        IsEqualIID(riid, &IID_IDWriteFontFace3) ||
        IsEqualIID(riid, &IID_IDWriteFontFace2) ||
        IsEqualIID(riid, &IID_IDWriteFontFace1) ||
        IsEqualIID(riid, &IID_IDWriteFontFace) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
    }
    else if (IsEqualIID(riid, &IID_IDWriteFontFaceReference))
        *obj = &fontface->IDWriteFontFaceReference_iface;
    else
        *obj = NULL;

    if (*obj)
    {
        if (InterlockedIncrement(&fontface->refcount) == 1)
        {
            InterlockedDecrement(&fontface->refcount);
            *obj = NULL;
            return E_FAIL;
        }
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefontface_AddRef(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    ULONG refcount = InterlockedIncrement(&fontface->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI dwritefontface_Release(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    ULONG refcount = InterlockedDecrement(&fontface->refcount);
    struct release_font_object_params params = { fontface->font_object };

    TRACE("%p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        UINT32 i;

        if (fontface->cached)
        {
            factory_lock(fontface->factory);
            list_remove(&fontface->cached->entry);
            factory_unlock(fontface->factory);
            free(fontface->cached);
        }
        release_scriptshaping_cache(fontface->shaping_cache);
        if (fontface->vdmx.context)
            IDWriteFontFace7_ReleaseFontTable(iface, fontface->vdmx.context);
        if (fontface->gasp.context)
            IDWriteFontFace7_ReleaseFontTable(iface, fontface->gasp.context);
        if (fontface->cpal.context)
            IDWriteFontFace7_ReleaseFontTable(iface, fontface->cpal.context);
        if (fontface->colr.context)
            IDWriteFontFace7_ReleaseFontTable(iface, fontface->colr.context);
        if (fontface->svg.context)
            IDWriteFontFace7_ReleaseFontTable(iface, fontface->svg.context);
        if (fontface->sbix.context)
            IDWriteFontFace7_ReleaseFontTable(iface, fontface->sbix.context);
        if (fontface->kern.context)
            IDWriteFontFace7_ReleaseFontTable(iface, fontface->kern.context);
        if (fontface->file)
            IDWriteFontFile_Release(fontface->file);
        if (fontface->names)
            IDWriteLocalizedStrings_Release(fontface->names);
        if (fontface->family_names)
            IDWriteLocalizedStrings_Release(fontface->family_names);
        for (i = 0; i < ARRAY_SIZE(fontface->info_strings); ++i)
        {
            if (fontface->info_strings[i])
                IDWriteLocalizedStrings_Release(fontface->info_strings[i]);
        }

        for (i = 0; i < ARRAY_SIZE(fontface->glyphs); i++)
            free(fontface->glyphs[i]);

        UNIX_CALL(release_font_object, &params);
        if (fontface->stream)
        {
            IDWriteFontFileStream_ReleaseFileFragment(fontface->stream, fontface->data_context);
            IDWriteFontFileStream_Release(fontface->stream);
        }
        fontface_cache_clear(fontface);
        if (fontface->fontset_entry)
            release_fontset_entry(fontface->fontset_entry);

        free(fontface->axis_values);
        free(fontface->reference_axis_values);
        dwrite_cmap_release(&fontface->cmap);
        IDWriteFactory7_Release(fontface->factory);
        DeleteCriticalSection(&fontface->cs);
        free(fontface);
    }

    return refcount;
}

static DWRITE_FONT_FACE_TYPE WINAPI dwritefontface_GetType(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return fontface->type;
}

static HRESULT WINAPI dwritefontface_GetFiles(IDWriteFontFace7 *iface, UINT32 *number_of_files,
    IDWriteFontFile **fontfiles)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p, %p.\n", iface, number_of_files, fontfiles);

    if (!fontfiles)
    {
        *number_of_files = 1;
        return S_OK;
    }

    if (!*number_of_files)
        return E_INVALIDARG;

    IDWriteFontFile_AddRef(fontface->file);
    *fontfiles = fontface->file;

    return S_OK;
}

static UINT32 WINAPI dwritefontface_GetIndex(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return fontface->index;
}

static DWRITE_FONT_SIMULATIONS WINAPI dwritefontface_GetSimulations(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return fontface->simulations;
}

static BOOL WINAPI dwritefontface_IsSymbolFont(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return !!(fontface->flags & FONT_IS_SYMBOL);
}

static void WINAPI dwritefontface_GetMetrics(IDWriteFontFace7 *iface, DWRITE_FONT_METRICS *metrics)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p.\n", iface, metrics);

    memcpy(metrics, &fontface->metrics, sizeof(*metrics));
}

static UINT16 WINAPI dwritefontface_GetGlyphCount(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    struct get_glyph_count_params params;
    unsigned int count;

    TRACE("%p.\n", iface);

    params.object = fontface->get_font_object(fontface);
    params.count = &count;
    UNIX_CALL(get_glyph_count, &params);

    return count;
}

HRESULT fontface_get_design_glyph_metrics(struct dwrite_fontface *fontface,
        UINT16 const *glyphs, UINT32 glyph_count, DWRITE_GLYPH_METRICS *ret, BOOL gdi_compatible,
        struct dwrite_glyph_metrics *original)
{
    struct get_design_glyph_metrics_params params;
    struct dwrite_glyph_metrics metrics;
    HRESULT hr = S_OK;
    unsigned int i;

    if (!glyphs)
        return E_INVALIDARG;

    params.object = fontface->get_font_object(fontface);
    params.simulations = fontface->simulations;
    params.upem = fontface->metrics.designUnitsPerEm;
    params.ascent = fontface->typo_metrics.ascent;
    params.glyph_image_formats = fontface->glyph_image_formats;
    params.metrics = &metrics;

    EnterCriticalSection(&fontface->cs);
    for (i = 0; i < glyph_count; ++i)
    {

        if (get_cached_glyph_metrics(fontface, glyphs[i], &metrics) != S_OK)
        {
            params.glyph = glyphs[i];
            UNIX_CALL(get_design_glyph_metrics, &params);
            if (metrics.has_vertical_metrics && (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE))
                opentype_adjust_composite_vertical_metrics(fontface, glyphs[i], &metrics);
            if (FAILED(hr = set_cached_glyph_metrics(fontface, glyphs[i], &metrics))) break;
        }
        ret[i] = metrics.design;
        if (original)
            original[i] = metrics;
        if (gdi_compatible)
        {
            ret[i].advanceHeight = metrics.gdi_advance_height;
            ret[i].bottomSideBearing = metrics.gdi_bottom_side_bearing;
            ret[i].topSideBearing = metrics.gdi_top_side_bearing;
            ret[i].verticalOriginY = metrics.gdi_vertical_origin;
        }
    }
    LeaveCriticalSection(&fontface->cs);

    return hr;
}

static void fontface_adjust_sideways_oblique_metrics(struct dwrite_fontface *fontface, const UINT16 *glyphs,
        UINT32 glyph_count, DWRITE_GLYPH_METRICS *metrics)
{
    UINT32 i;

    for (i = 0; i < glyph_count; ++i)
    {
        DWRITE_GLYPH_METRICS *glyph = metrics + i;
        INT64 width = glyph->advanceWidth, right_edge = width - glyph->rightSideBearing;
        INT64 center, origin, top, bottom;

        if (!fontface_glyph_has_contours(fontface, glyphs[i]))
            continue;

        center = ((width / 2) * 87) >> 8;
        origin = glyph->verticalOriginY - center;
        top = glyph->topSideBearing - center + (((INT64)glyph->leftSideBearing * 87) >> 8);
        bottom = glyph->bottomSideBearing + center - ((right_edge * 87) >> 8);
        if (origin < INT32_MIN || origin > INT32_MAX || top < INT32_MIN || top > INT32_MAX ||
                bottom < INT32_MIN || bottom > INT32_MAX)
            continue;

        glyph->verticalOriginY = origin;
        glyph->topSideBearing = top;
        glyph->bottomSideBearing = bottom;
    }
}

static void fontface_adjust_cff_oblique_bearings(DWRITE_GLYPH_METRICS *metrics, UINT32 count)
{
    UINT32 i;

    for (i = 0; i < count; ++i)
    {
        DWRITE_GLYPH_METRICS *glyph = metrics + i;
        INT64 maximum = (INT64)glyph->verticalOriginY - glyph->topSideBearing;
        INT64 minimum = (INT64)glyph->verticalOriginY + glyph->bottomSideBearing - glyph->advanceHeight;
        INT64 left = glyph->leftSideBearing + ((minimum * 87) >> 8);
        INT64 right = glyph->rightSideBearing - ((maximum * 87) >> 8);

        if (left >= INT32_MIN && left <= INT32_MAX && right >= INT32_MIN && right <= INT32_MAX)
        {
            glyph->leftSideBearing = left;
            glyph->rightSideBearing = right;
        }
    }
}

static HRESULT WINAPI dwritefontface_GetDesignGlyphMetrics(IDWriteFontFace7 *iface,
        UINT16 const *glyphs, UINT32 glyph_count, DWRITE_GLYPH_METRICS *ret, BOOL is_sideways)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    HRESULT hr;

    TRACE("%p, %p, %u, %p, %d.\n", iface, glyphs, glyph_count, ret, is_sideways);

    if (is_sideways)
        FIXME("sideways metrics are not supported.\n");

    hr = fontface_get_design_glyph_metrics(fontface, glyphs, glyph_count, ret, FALSE, NULL);
    if (SUCCEEDED(hr) && glyph_count)
    {
        if (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE)
            opentype_adjust_design_glyph_metrics(fontface, glyphs, glyph_count, is_sideways, ret, NULL);
        if (is_sideways && (fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) &&
                (fontface->glyph_image_formats & (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_CFF)))
            fontface_adjust_sideways_oblique_metrics(fontface, glyphs, glyph_count, ret);
        if (!is_sideways && (fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) &&
                (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_CFF))
            fontface_adjust_cff_oblique_bearings(ret, glyph_count);
    }
    return hr;
}

static HRESULT WINAPI dwritefontface_GetGlyphIndices(IDWriteFontFace7 *iface, UINT32 const *codepoints,
    UINT32 count, UINT16 *glyphs)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    unsigned int i;

    TRACE("%p, %p, %u, %p.\n", iface, codepoints, count, glyphs);

    if (!glyphs)
        return E_INVALIDARG;

    if (!codepoints)
    {
        memset(glyphs, 0, count * sizeof(*glyphs));
        return E_INVALIDARG;
    }

    for (i = 0; i < count; ++i)
        glyphs[i] = dwritefontface_get_glyph(fontface, codepoints[i]);

    return S_OK;
}

static HRESULT WINAPI dwritefontface_TryGetFontTable(IDWriteFontFace7 *iface, UINT32 table_tag,
    const void **table_data, UINT32 *table_size, void **context, BOOL *exists)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    struct file_stream_desc stream_desc;

    TRACE("%p, %s, %p, %p, %p, %p.\n", iface, debugstr_fourcc(table_tag), table_data, table_size, context, exists);

    stream_desc.stream = fontface->stream;
    stream_desc.face_type = fontface->type;
    stream_desc.face_index = fontface->index;
    return opentype_try_get_font_table(&stream_desc, table_tag, table_data, context, table_size, exists);
}

static void WINAPI dwritefontface_ReleaseFontTable(IDWriteFontFace7 *iface, void *table_context)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p.\n", iface, table_context);

    IDWriteFontFileStream_ReleaseFileFragment(fontface->stream, table_context);
}

static void apply_outline_point_offset(const D2D1_POINT_2F *src, const D2D1_POINT_2F *offset,
        D2D1_POINT_2F *dst)
{
    dst->x = src->x + offset->x;
    dst->y = src->y + offset->y;
}

static HRESULT WINAPI dwritefontface_GetGlyphRunOutline(IDWriteFontFace7 *iface, FLOAT emSize,
    UINT16 const *glyphs, FLOAT const* advances, DWRITE_GLYPH_OFFSET const *offsets,
    UINT32 count, BOOL is_sideways, BOOL is_rtl, IDWriteGeometrySink *sink)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    D2D1_POINT_2F *origins, baseline_origin = { 0 };
    struct dwrite_outline outline, outline_size;
    struct get_glyph_outline_params params;
    D2D1_BEZIER_SEGMENT segment;
    D2D1_POINT_2F point;
    DWRITE_GLYPH_RUN run;
    unsigned int i, j, p;
    NTSTATUS status;
    HRESULT hr;

    TRACE("%p, %.8e, %p, %p, %p, %u, %d, %d, %p.\n", iface, emSize, glyphs, advances, offsets,
        count, is_sideways, is_rtl, sink);

    if (!glyphs || !sink)
        return E_INVALIDARG;

    if (!count)
        return S_OK;

    run.fontFace = (IDWriteFontFace *)iface;
    run.fontEmSize = emSize;
    run.glyphCount = count;
    run.glyphIndices = glyphs;
    run.glyphAdvances = advances;
    run.glyphOffsets = offsets;
    run.isSideways = is_sideways;
    run.bidiLevel = is_rtl ? 1 : 0;

    if (!(origins = malloc(sizeof(*origins) * count)))
        return E_OUTOFMEMORY;

    if (FAILED(hr = compute_glyph_origins(&run, DWRITE_MEASURING_MODE_NATURAL, baseline_origin, NULL, origins)))
    {
        free(origins);
        return hr;
    }

    ID2D1SimplifiedGeometrySink_SetFillMode(sink, D2D1_FILL_MODE_WINDING);

    memset(&outline_size, 0, sizeof(outline_size));
    memset(&outline, 0, sizeof(outline));

    params.object = fontface->get_font_object(fontface);
    params.simulations = fontface->simulations;
    params.glyph_image_formats = fontface->glyph_image_formats;
    params.emsize = emSize;
    params.sideways = is_sideways;

    for (i = 0; i < count; ++i)
    {
        outline.tags.count = outline.points.count = 0;

        EnterCriticalSection(&fontface->cs);

        params.glyph = glyphs[i];
        params.outline = &outline_size;

        if (!(status = UNIX_CALL(get_glyph_outline, &params)))
        {
            dwrite_array_reserve((void **)&outline.tags.values, &outline.tags.size, outline_size.tags.count,
                    sizeof(*outline.tags.values));
            dwrite_array_reserve((void **)&outline.points.values, &outline.points.size, outline_size.points.count,
                    sizeof(*outline.points.values));

            params.outline = &outline;
            if ((status = UNIX_CALL(get_glyph_outline, &params)))
            {
                WARN("Failed to get glyph outline for glyph %u.\n", glyphs[i]);
            }
        }
        LeaveCriticalSection(&fontface->cs);

        if (status)
            continue;

        for (j = 0, p = 0; j < outline.tags.count; ++j)
        {
            switch (outline.tags.values[j])
            {
                case OUTLINE_BEGIN_FIGURE:
                    apply_outline_point_offset(&outline.points.values[p++], &origins[i], &point);
                    ID2D1SimplifiedGeometrySink_BeginFigure(sink, point, D2D1_FIGURE_BEGIN_FILLED);
                    break;
                case OUTLINE_END_FIGURE:
                    ID2D1SimplifiedGeometrySink_EndFigure(sink, D2D1_FIGURE_END_CLOSED);
                    break;
                case OUTLINE_LINE:
                    apply_outline_point_offset(&outline.points.values[p++], &origins[i], &point);
                    ID2D1SimplifiedGeometrySink_AddLines(sink, &point, 1);
                    break;
                case OUTLINE_BEZIER:
                    apply_outline_point_offset(&outline.points.values[p++], &origins[i], &segment.point1);
                    apply_outline_point_offset(&outline.points.values[p++], &origins[i], &segment.point2);
                    apply_outline_point_offset(&outline.points.values[p++], &origins[i], &segment.point3);
                    ID2D1SimplifiedGeometrySink_AddBeziers(sink, &segment, 1);
                    break;
            }
        }
    }

    free(outline.tags.values);
    free(outline.points.values);
    free(origins);

    return S_OK;
}

static DWRITE_RENDERING_MODE fontface_renderingmode_from_measuringmode(DWRITE_MEASURING_MODE measuring,
        float ppem, const struct dwrite_fonttable *gasp, BOOL natural)
{
    DWRITE_RENDERING_MODE mode = DWRITE_RENDERING_MODE_DEFAULT;

    switch (measuring)
    {
    case DWRITE_MEASURING_MODE_NATURAL:
    {
        if (natural && opentype_get_gasp_version(gasp) &&
                !(opentype_get_gasp_flags(gasp, ppem) & GASP_SYMMETRIC_SMOOTHING))
            mode = DWRITE_RENDERING_MODE_NATURAL;
        else
            mode = DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC;
        break;
    }
    case DWRITE_MEASURING_MODE_GDI_CLASSIC:
        mode = DWRITE_RENDERING_MODE_GDI_CLASSIC;
        break;
    case DWRITE_MEASURING_MODE_GDI_NATURAL:
        mode = DWRITE_RENDERING_MODE_GDI_NATURAL;
        break;
    default:
        ;
    }

    return mode;
}

static HRESULT WINAPI dwritefontface_GetRecommendedRenderingMode(IDWriteFontFace7 *iface, FLOAT emSize,
    FLOAT ppdip, DWRITE_MEASURING_MODE measuring, IDWriteRenderingParams *params, DWRITE_RENDERING_MODE *mode)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    BOOL valid_ppem;
    FLOAT ppem;

    TRACE("%p, %.8e, %.8e, %d, %p, %p.\n", iface, emSize, ppdip, measuring, params, mode);

    if (!params) {
        *mode = DWRITE_RENDERING_MODE_DEFAULT;
        return E_INVALIDARG;
    }

    *mode = IDWriteRenderingParams_GetRenderingMode(params);
    if (*mode != DWRITE_RENDERING_MODE_DEFAULT)
        return S_OK;

    ppem = emSize * ppdip;

    if (ppem >= RECOMMENDED_OUTLINE_AA_THRESHOLD) {
        *mode = DWRITE_RENDERING_MODE_OUTLINE;
        return S_OK;
    }

    valid_ppem = ppem > 0.0f && isfinite(ppem);
    *mode = fontface_renderingmode_from_measuringmode(measuring, valid_ppem ? floorf(ppem + 0.5f) : ppem,
            get_fontface_gasp(fontface), valid_ppem || ppem <= RECOMMENDED_NATURAL_PPEM);
    return S_OK;
}

static HRESULT WINAPI dwritefontface_GetGdiCompatibleMetrics(IDWriteFontFace7 *iface, FLOAT emSize, FLOAT pixels_per_dip,
    DWRITE_MATRIX const *transform, DWRITE_FONT_METRICS *metrics)
{
    DWRITE_FONT_METRICS1 metrics1;
    HRESULT hr = IDWriteFontFace7_GetGdiCompatibleMetrics(iface, emSize, pixels_per_dip, transform, &metrics1);
    memcpy(metrics, &metrics1, sizeof(*metrics));
    return hr;
}

static inline int round_metric(FLOAT metric)
{
    return (int)floorf(metric + 0.5f);
}

UINT32 fontface_get_design_bold_adjustment(const struct dwrite_fontface *fontface)
{
    if (!(fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD))
        return 0;

    if (fontface->glyph_image_formats & (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_CFF))
        return (fontface->metrics.designUnitsPerEm + 25) / 50;
    return (fontface->metrics.designUnitsPerEm + 49) / 50;
}

static HRESULT fontface_get_vertical_design_advance(struct dwrite_fontface *fontface, UINT16 glyph,
        BOOL natural, UINT32 *advance)
{
    DWRITE_GLYPH_METRICS metrics;
    HRESULT hr;

    hr = fontface_get_design_glyph_metrics(fontface, &glyph, 1, &metrics, !natural, NULL);
    if (FAILED(hr)) return hr;

    *advance = metrics.advanceHeight;
    if (natural && *advance &&
            !(fontface->glyph_image_formats & (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_CFF)))
        *advance += fontface_get_design_bold_adjustment(fontface);
    return S_OK;
}

static float fontface_get_gdi_ppem(float size)
{
    float ppem = floorf(size + 0.5f);

    return ppem > 0.0f ? ppem : size;
}

static BOOL fontface_get_gdi_transform_scales(const DWRITE_MATRIX *transform, float *scale_x, float *scale_y)
{
    if (!transform)
        *scale_x = *scale_y = 1.0f;
    else if (!transform->m12 && !transform->m21)
    {
        *scale_x = fabsf(transform->m11);
        *scale_y = fabsf(transform->m22);
    }
    else if (!transform->m11 && !transform->m22)
    {
        *scale_x = fabsf(transform->m12);
        *scale_y = fabsf(transform->m21);
    }
    else
        return FALSE;

    return *scale_x > 0.0f && isfinite(*scale_x) && *scale_y > 0.0f && isfinite(*scale_y);
}

static float fontface_get_gdi_transform_scale(const DWRITE_MATRIX *transform, BOOL vertical, BOOL *nonuniform)
{
    float scale_x, scale_y;

    if (fontface_get_gdi_transform_scales(transform, &scale_x, &scale_y)
            && (scale_x == scale_y || nonuniform))
    {
        if (nonuniform) *nonuniform = scale_x != scale_y;
        return vertical ? scale_y : scale_x;
    }
    FIXME("Transform is not supported, %s.\n", debugstr_matrix(transform));
    return 1.0f;
}

static BOOL fontface_has_regular_gdi_design_advance(const struct dwrite_fontface *fontface, float ppem,
        const DWRITE_MATRIX *transform)
{
    return !fontface->simulations && fontface->instructed_advance &&
            (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE) &&
            ppem > 0.0f && ppem == fontface->metrics.designUnitsPerEm &&
            (!transform || (transform->m11 > 0.0f && transform->m11 == transform->m22 &&
            !transform->m12 && !transform->m21));
}

enum upright_gdi_fit
{
    UPRIGHT_GDI_FIT_NONE,
    UPRIGHT_GDI_FIT_UNHINTED,
    UPRIGHT_GDI_FIT_HINTED,
};

static enum upright_gdi_fit fontface_get_upright_gdi_fit_ppem(const struct dwrite_fontface *fontface, float em_size, float ppdip,
        const DWRITE_MATRIX *transform, float *fit_ppem)
{
    float scale_x, scale_y, size;

    if (!fontface->instructed_advance || !fontface->metrics.designUnitsPerEm ||
            !(fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE) ||
            (transform && (transform->m12 || transform->m21 || transform->m11 <= 0.0f || transform->m22 <= 0.0f)) ||
            !fontface_get_gdi_transform_scales(transform, &scale_x, &scale_y))
        return UPRIGHT_GDI_FIT_NONE;

    size = em_size * (ppdip * scale_x);
    if (size <= 0.0f || !isfinite(size)) return UPRIGHT_GDI_FIT_NONE;
    if (scale_x == scale_y)
    {
        float ppem = fontface_get_gdi_ppem(size);

        if (size < 0.5f || size == 1.0f)
        {
            *fit_ppem = size == 1.0f ? 1.0f : 0.0f;
            return UPRIGHT_GDI_FIT_UNHINTED;
        }
        if (ppem < 2.0f || (ppem == fontface->metrics.designUnitsPerEm &&
                !(fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD) &&
                (!(fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) || size <= ppem - 0.5f)))
            return UPRIGHT_GDI_FIT_NONE;
        size = ppem;
    }
    *fit_ppem = size;
    return UPRIGHT_GDI_FIT_HINTED;
}

static BOOL fontface_has_gdi_affine_transform(const DWRITE_MATRIX *transform)
{
    return transform && transform->m11 && transform->m12 && transform->m21 && transform->m22 &&
            isfinite(transform->m11) && isfinite(transform->m12) &&
            isfinite(transform->m21) && isfinite(transform->m22);
}

static BOOL fontface_has_gdi_one_axis_shear(const DWRITE_MATRIX *transform)
{
    return transform && ((transform->m12 == 0.0f) != (transform->m21 == 0.0f)) &&
            isfinite(transform->m12) && isfinite(transform->m21) && transform->m11 > 0.0f &&
            transform->m22 > 0.0f && isfinite(transform->m11) && isfinite(transform->m22);
}

static double fontface_scale_gdi_metric(double metric, float ppem, unsigned int upem)
{
    return floor(metric * ppem * 64.0 / upem + 0.5) / 64.0;
}

static double fontface_quantize_gdi_em(double em)
{
    return floor(em * 65536.0 + 0.5) / 65536.0;
}

static INT32 fontface_round_gdi_vertical_metric(double em, unsigned int upem)
{
    return (INT32)floor(em * upem + 0.5);
}

static INT32 fontface_convert_gdi_metric(double pixels, float ppem, unsigned int upem)
{
    return fontface_round_gdi_vertical_metric(fontface_quantize_gdi_em(pixels / ppem), upem);
}

static INT32 fontface_get_cff_gdi_oblique_adjustment(unsigned int upem)
{
    unsigned int lower, upper;

    if (upem > 9782) return 0;
    lower = (upem * 1459 + 0xffff) >> 16;
    upper = (upem * 1460 + 0xffff) >> 16;
    return lower == upper ? (INT32)lower : -1;
}

static int fontface_get_cff_gdi_advance(struct dwrite_fontface *fontface, UINT16 glyph, BOOL use_design_bold,
        INT32 oblique_adjustment)
{
    unsigned int upem = fontface->metrics.designUnitsPerEm;
    BOOL has_contours;
    int advance = fontface_get_glyph_advance(fontface, upem, glyph, DWRITE_MEASURING_MODE_NATURAL, &has_contours);

    if (!advance || !(fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD)) return advance;
    if (use_design_bold)
    {
        if (has_contours) advance += fontface_get_design_bold_adjustment(fontface);
    }
    else if (fontface->flags & FONTFACE_CFF1)
        advance += oblique_adjustment >= 0 ? oblique_adjustment : fontface_get_design_bold_adjustment(fontface);
    return advance;
}

static int fontface_get_gdi_design_advance(struct dwrite_fontface *fontface, DWRITE_MEASURING_MODE mode,
        float size, UINT16 glyph, BOOL is_sideways)
{
    float ppem = fontface_get_gdi_ppem(size);
    int advance;

    if (!ppem) return 0;
    advance = fontface_get_glyph_advance(fontface, ppem, glyph, mode, NULL);
    if (advance && (fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD))
        ++advance;
    if (is_sideways || !(fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE))
        return round_metric((float)advance * fontface->metrics.designUnitsPerEm / ppem);
    return fontface_convert_gdi_metric(advance, ppem, fontface->metrics.designUnitsPerEm);
}

static INT32 fontface_get_fitted_gdi_width(struct dwrite_fontface *fontface, float size, UINT16 glyph,
        INT32 advance, BOOL fractional, BOOL round_pixels, BOOL hint_advance)
{
    unsigned int upem = fontface->metrics.designUnitsPerEm;
    unsigned int grid = fractional ? 16 : 1;
    float scaler_ppem;
    double pixels;

    if (!size) return 0;

    scaler_ppem = fontface->force_integer_ppem ? fontface_get_gdi_ppem(size) : size;
    pixels = floor(fontface_scale_gdi_metric(advance, scaler_ppem, upem) * grid + 0.5) / grid;
    if (hint_advance && fontface->instructed_advance)
        pixels += fontface_get_glyph_advance(fontface, scaler_ppem, glyph, DWRITE_GLYPH_ADVANCE_HINT_DELTA, NULL) / 64.0;

    if (pixels && (fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD))
        ++pixels;
    if (round_pixels) pixels = floor(pixels + 0.5);
    return fontface_convert_gdi_metric(pixels, size, upem);
}

static INT32 fontface_get_fitted_gdi_advance(struct dwrite_fontface *fontface, float size, UINT16 glyph,
        BOOL fractional, BOOL round_pixels, BOOL hint_advance)
{
    struct dwrite_glyph_metrics original;
    DWRITE_GLYPH_METRICS metrics;
    HRESULT hr = fontface_get_design_glyph_metrics(fontface, &glyph, 1, &metrics, TRUE, &original);

    return FAILED(hr) ? 0 : fontface_get_fitted_gdi_width(fontface, size, glyph, original.gdi_advance_width,
            fractional, round_pixels, hint_advance);
}

static int fontface_get_gdi_vertical_advance(struct dwrite_fontface *fontface, float size, UINT32 height,
        BOOL nonuniform, double *pixel_advance)
{
    unsigned int upem = fontface->metrics.designUnitsPerEm;
    float ppem = nonuniform ? size : fontface_get_gdi_ppem(size);
    float scaler_ppem = nonuniform && fontface->force_integer_ppem ? fontface_get_gdi_ppem(size) : ppem;
    double advance;

    if (!ppem || !isfinite(ppem) || !upem) return 0;
    advance = ceil(fontface_scale_gdi_metric(height, scaler_ppem, upem) - 0.5);
    if (advance && (fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD))
        ++advance;
    if (pixel_advance) *pixel_advance = advance;
    return fontface_convert_gdi_metric(advance, ppem, upem);
}

static double fontface_get_sheared_gdi_origin_offset(struct dwrite_fontface *fontface, float width_size,
        INT32 width, double shear)
{
    float scaler_ppem = fontface->force_integer_ppem ? fontface_get_gdi_ppem(width_size) : width_size;
    double center = fontface_scale_gdi_metric(width / 2, scaler_ppem, fontface->metrics.designUnitsPerEm);
    double projection = center * shear;

    return round(projection * 64.0) / 64.0 - projection;
}

static INT32 fontface_get_gdi_vertical_origin(struct dwrite_fontface *fontface, float size, UINT16 glyph, INT32 origin,
        BOOL nonuniform, double advance, double origin_offset, BOOL sideways, const DWRITE_MATRIX *transform,
        DWRITE_GLYPH_METRICS *fit_metrics)
{
    unsigned int upem = fontface->metrics.designUnitsPerEm;
    float ppem = nonuniform ? size : fontface_get_gdi_ppem(size);
    float scaler_ppem = nonuniform && fontface->force_integer_ppem ? fontface_get_gdi_ppem(size) : ppem;
    double pixels = floor(fontface_scale_gdi_metric(origin, scaler_ppem, upem) + 0.5);

    if (fit_metrics && ppem >= 1.0f)
    {
        struct get_glyph_bbox_params params;
        BOOL subpixel = sideways && (!transform || transform->m11 || transform->m22);
        BOOL fit_top = !fontface->simulations;
        RECT bounds;
        NTSTATUS status;

        if (!fit_top && (ppem <= 50.0f ||
                (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE)))
        {
            const struct dwrite_fonttable *gasp = get_fontface_gasp(fontface);

            fit_top = !gasp->exists || (opentype_get_gasp_flags(gasp, ppem) &
                    (GASP_GRIDFIT | GASP_SYMMETRIC_GRIDFIT));
        }

        params.object = fontface->get_font_object(fontface);
        params.glyph_image_formats = fontface->glyph_image_formats;
        params.simulations = fit_top && ppem > 50.0f ? fontface->simulations : DWRITE_FONT_SIMULATIONS_NONE;
        params.glyph = glyph;
        params.gridfit = !sideways;
        params.rounding = subpixel ? DWRITE_GLYPH_BBOX_SIXTH_PIXEL : DWRITE_GLYPH_BBOX_PIXEL;
        params.emsize = sideways ? scaler_ppem : ppem;
        params.offset_x = params.offset_y = 0.0f;
        params.m = identity_2x2;
        params.bbox = &bounds;
        status = UNIX_CALL(get_glyph_bbox, &params);
        if (!status && sideways)
        {
            if (bounds.top != bounds.bottom)
            {
                double units_per_pixel = subpixel ? 6.0 : 1.0;
                double bottom = bounds.bottom;

                if (subpixel && transform && transform->m12 && !transform->m21)
                    bottom -= 1.0;
                if (fit_top)
                    fit_metrics->topSideBearing = fontface_convert_gdi_metric(
                            pixels + bounds.top / units_per_pixel, ppem, upem);
                fit_metrics->bottomSideBearing = fontface_convert_gdi_metric(
                        advance - pixels - bottom / units_per_pixel, ppem, upem);
            }
        }
        else if (!status)
        {
            float em_per_pixel = 1.0f / ppem;
            double origin_em = fontface_quantize_gdi_em((float)pixels * em_per_pixel);
            double advance_em = fontface_quantize_gdi_em((float)advance * em_per_pixel);
            double bottom_em = fontface_quantize_gdi_em(bounds.bottom * em_per_pixel);

            if (fit_top)
            {
                double top_em = fontface_quantize_gdi_em(-(float)bounds.top * em_per_pixel);

                fit_metrics->topSideBearing = fontface_round_gdi_vertical_metric(origin_em - top_em, upem);
            }
            fit_metrics->bottomSideBearing = fontface_round_gdi_vertical_metric(advance_em - origin_em - bottom_em,
                    upem);
        }
    }

    return fontface_convert_gdi_metric(pixels + origin_offset, ppem, upem);
}

static void fontface_get_cff_gdi_simulated_vertical_metrics(struct dwrite_fontface *fontface, UINT16 glyph,
        const struct dwrite_glyph_metrics *original, BOOL oblique, DWRITE_GLYPH_METRICS *metrics)
{
    INT32 ymin, ymax, growth = 0;

    if ((fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD) && fontface_glyph_has_contours(fontface, glyph))
    {
        unsigned int strength = !oblique && (fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) ?
                1459 : 0x10000 / 50;

        growth = (fontface->metrics.designUnitsPerEm * strength) / 0x10000;
    }

    if (oblique)
    {
        ymin = original->cff_oblique_ymin;
        ymax = original->cff_oblique_ymax;
    }
    else
    {
        ymax = fontface->typo_metrics.ascent - original->gdi_top_side_bearing;
        ymin = original->gdi_vertical_origin + original->design.bottomSideBearing - (INT32)original->gdi_advance_height;
    }

    metrics->advanceHeight = original->gdi_advance_height;
    if (original->has_vertical_metrics)
    {
        metrics->topSideBearing = original->gdi_top_side_bearing + original->gdi_vertical_origin - fontface->typo_metrics.ascent;
        metrics->verticalOriginY = ymax + growth + metrics->topSideBearing;
    }
    else
    {
        metrics->verticalOriginY = original->gdi_vertical_origin;
        metrics->topSideBearing = metrics->verticalOriginY - ymax - growth;
    }
    metrics->bottomSideBearing = (INT32)metrics->advanceHeight - metrics->verticalOriginY + ymin;
}

static HRESULT WINAPI dwritefontface_GetGdiCompatibleGlyphMetrics(IDWriteFontFace7 *iface, FLOAT emSize, FLOAT ppdip,
    DWRITE_MATRIX const *m, BOOL use_gdi_natural, UINT16 const *glyphs, UINT32 glyph_count,
    DWRITE_GLYPH_METRICS *metrics, BOOL is_sideways)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    DWRITE_MEASURING_MODE mode;
    FLOAT scale_x, scale_y, scale, size, advance_size, height_size = 0.0f;
    FLOAT sheared_height_size = 0.0f, fitted_width_size = 0.0f, upright_hint_ppem = 0.0f;
    BOOL use_design_origin, use_cff_design_metrics, use_cff_simulated_metrics, use_cff_advance, fit_bearings;
    BOOL nonuniform = FALSE, fractional_width = FALSE, regular_design_advance;
    enum upright_gdi_fit fit_upright_width = UPRIGHT_GDI_FIT_NONE;
    BOOL cff = !!(fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_CFF);
    BOOL oblique = !!(fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE);
    BOOL cff_sideways_oblique = cff && is_sideways && oblique;
    INT32 oblique_adjustment = -1;
    HRESULT hr = S_OK;
    UINT32 i;

    TRACE("%p, %.8e, %.8e, %p, %d, %p, %u, %p, %d.\n", iface, emSize, ppdip, m, use_gdi_natural, glyphs,
        glyph_count, metrics, is_sideways);

    size = emSize * ppdip;
    advance_size = emSize * (ppdip * fontface_get_gdi_transform_scale(m, FALSE, NULL));
    regular_design_advance = !is_sideways && emSize > 0.0f && ppdip > 0.0f &&
            fontface_has_regular_gdi_design_advance(fontface, advance_size, m);
    use_design_origin = size > 0.0f && isfinite(size) && fontface_has_gdi_affine_transform(m);
    use_cff_advance = cff && advance_size > 0.0f && isfinite(advance_size);
    if (use_cff_advance && !use_design_origin && cff_sideways_oblique &&
            (fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD) && (fontface->flags & FONTFACE_CFF1))
    {
        oblique_adjustment = fontface_get_cff_gdi_oblique_adjustment(fontface->metrics.designUnitsPerEm);
        use_cff_advance = oblique_adjustment >= 0;
    }
    use_cff_design_metrics = cff && size > 0.0f && isfinite(size) &&
            (use_design_origin || (!(fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD) &&
            (!is_sideways || !(fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE))));
    use_cff_simulated_metrics = cff && size > 0.0f && isfinite(size) &&
            (cff_sideways_oblique || (fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD));
    fit_bearings = !fontface->simulations || fontface->simulations == DWRITE_FONT_SIMULATIONS_BOLD;
    if (is_sideways)
        fit_bearings = fit_bearings && (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE);
    else if (m)
        fit_bearings = fit_bearings && !m->m12 && !m->m21 && m->m11 == m->m22 && m->m11 > 0.0f;
    if (!is_sideways)
        fit_upright_width = fontface_get_upright_gdi_fit_ppem(fontface, emSize, ppdip, m, &upright_hint_ppem);
    if (fontface_get_gdi_transform_scales(m, &scale_x, &scale_y))
    {
        nonuniform = scale_x != scale_y;
        height_size = emSize * (ppdip * (is_sideways ? scale_x : scale_y));
        if (is_sideways && (fontface->instructed_advance || oblique) &&
                (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE) &&
                (!m || (!m->m12 && !m->m21 && m->m11 > 0.0f && m->m22 > 0.0f)) &&
                (!fontface->instructed_advance || !oblique || scale_x * (87.0 / 512.0) < 0.5 * scale_y))
        {
            fitted_width_size = emSize * (ppdip * scale_y);
            if (!nonuniform)
                fitted_width_size = fontface_get_gdi_ppem(fitted_width_size);
            fractional_width = oblique;
        }
    }
    else if (fontface_has_gdi_one_axis_shear(m))
    {
        sheared_height_size = emSize * (ppdip * (is_sideways ? m->m11 : m->m22));
        if (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE)
        {
            if (!is_sideways || m->m21 || !(fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE))
                fitted_width_size = emSize * (ppdip * (is_sideways ? m->m22 : m->m11));
            fractional_width = is_sideways ? m->m21 != 0.0f : m->m12 != 0.0f || use_gdi_natural;
        }
    }
    scale = size / fontface->metrics.designUnitsPerEm;
    mode = use_gdi_natural ? DWRITE_MEASURING_MODE_GDI_NATURAL : DWRITE_MEASURING_MODE_GDI_CLASSIC;

    EnterCriticalSection(&fontface->cs);
    for (i = 0; i < glyph_count; ++i)
    {
        DWRITE_GLYPH_METRICS *ret = metrics + i;
        DWRITE_GLYPH_METRICS design;
        struct dwrite_glyph_metrics original;
        double advance = 0.0;

        hr = fontface_get_design_glyph_metrics(fontface, glyphs + i, 1, &design, TRUE, &original);
        if (FAILED(hr))
            break;

        if (use_cff_advance)
            ret->advanceWidth = fontface_get_cff_gdi_advance(fontface, glyphs[i], use_design_origin,
                    oblique_adjustment);
        else if (regular_design_advance)
        {
            INT32 width = original.design.advanceWidth;

            opentype_adjust_design_glyph_metrics(fontface, glyphs + i, 1, FALSE, NULL, &width);
            ret->advanceWidth = width;
        }
        else if (fit_upright_width)
            ret->advanceWidth = fontface_get_fitted_gdi_width(fontface, upright_hint_ppem, glyphs[i],
                    original.gdi_advance_width, use_gdi_natural, TRUE, fit_upright_width == UPRIGHT_GDI_FIT_HINTED);
        else if (fitted_width_size > 0.0f && isfinite(fitted_width_size) && fontface->metrics.designUnitsPerEm)
            ret->advanceWidth = fontface_get_fitted_gdi_width(fontface, fitted_width_size, glyphs[i],
                    original.gdi_advance_width, fractional_width, FALSE, TRUE);
        else
            ret->advanceWidth = fontface_get_gdi_design_advance(fontface, mode, advance_size, glyphs[i], is_sideways);

#define SCALE_METRIC(x) ret->x = round_metric(round_metric((design.x) * scale) / scale)
        SCALE_METRIC(leftSideBearing);
        SCALE_METRIC(rightSideBearing);
        if (use_cff_design_metrics)
        {
            if (is_sideways && (fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE))
                fontface_adjust_sideways_oblique_metrics(fontface, glyphs + i, 1, &original.design);
            ret->advanceHeight = original.design.advanceHeight;
            ret->verticalOriginY = original.design.verticalOriginY;
            ret->topSideBearing = original.design.topSideBearing;
            ret->bottomSideBearing = original.design.bottomSideBearing;
            continue;
        }
        if (use_cff_simulated_metrics)
        {
            fontface_get_cff_gdi_simulated_vertical_metrics(fontface, glyphs[i], &original, cff_sideways_oblique, ret);
            continue;
        }
        SCALE_METRIC(topSideBearing);
        if (height_size > 0.0f && isfinite(height_size))
            ret->advanceHeight = cff ? design.advanceHeight :
                    fontface_get_gdi_vertical_advance(fontface, height_size, design.advanceHeight, nonuniform, &advance);
        else if (!cff && original.has_vertical_metrics && sheared_height_size > 0.0f && isfinite(sheared_height_size))
            ret->advanceHeight = fontface_get_gdi_vertical_advance(fontface, sheared_height_size, design.advanceHeight,
                    TRUE, &advance);
        else
            SCALE_METRIC(advanceHeight);
        SCALE_METRIC(bottomSideBearing);
        if (use_design_origin && (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE))
        {
            design = original.design;
            if (original.has_vertical_metrics)
            {
                if (is_sideways && (fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE))
                {
                    hr = dwritefontface_GetDesignGlyphMetrics(iface, glyphs + i, 1, &design, TRUE);
                    if (FAILED(hr)) break;
                }
                ret->topSideBearing = design.topSideBearing;
                ret->bottomSideBearing = design.bottomSideBearing;
            }
            ret->advanceHeight = design.advanceHeight;
            ret->verticalOriginY = design.verticalOriginY;
        }
        else if (!cff && original.has_vertical_metrics && height_size > 0.0f && isfinite(height_size) &&
                fontface->metrics.designUnitsPerEm)
            ret->verticalOriginY = fontface_get_gdi_vertical_origin(fontface, height_size, glyphs[i], design.verticalOriginY,
                    nonuniform, advance, 0.0, is_sideways, m, fit_bearings ? ret : NULL);
        else if (!cff && original.has_vertical_metrics && is_sideways &&
                !(fontface->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) && sheared_height_size > 0.0f &&
                isfinite(sheared_height_size) && fontface->metrics.designUnitsPerEm)
        {
            double origin_offset = 0.0;

            if (m->m21 && m->m11 == m->m22 && fitted_width_size > 0.0f && isfinite(fitted_width_size))
            {
                double shear = (double)m->m21 / m->m22;
                double fixed_shear = shear * 65536.0;

                if (m->m11 == 1.0f || (!fontface->instructed_advance &&
                        fixed_shear >= INT32_MIN && fixed_shear <= INT32_MAX && floor(fixed_shear) == fixed_shear))
                    origin_offset = fontface_get_sheared_gdi_origin_offset(fontface, fitted_width_size,
                            original.gdi_advance_width, shear);
            }
            ret->verticalOriginY = fontface_get_gdi_vertical_origin(fontface, sheared_height_size, glyphs[i],
                    design.verticalOriginY, TRUE, advance, origin_offset, TRUE, m,
                    fit_bearings && (!m->m21 || sheared_height_size == fontface->metrics.designUnitsPerEm ||
                        (m->m11 == m->m22 && sheared_height_size >= fontface->metrics.designUnitsPerEm * 0.25f)) ? ret : NULL);
        }
        else
        {
            design.verticalOriginY = fontface->typo_metrics.ascent;
            SCALE_METRIC(verticalOriginY);
        }
#undef  SCALE_METRIC
    }
    LeaveCriticalSection(&fontface->cs);

    return S_OK;
}

static void WINAPI dwritefontface1_GetMetrics(IDWriteFontFace7 *iface, DWRITE_FONT_METRICS1 *metrics)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p.\n", iface, metrics);

    *metrics = fontface->metrics;
}

static HRESULT WINAPI dwritefontface1_GetGdiCompatibleMetrics(IDWriteFontFace7 *iface, FLOAT em_size,
        FLOAT pixels_per_dip, const DWRITE_MATRIX *m, DWRITE_FONT_METRICS1 *metrics)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    const DWRITE_FONT_METRICS1 *design = &fontface->metrics;
    UINT16 ascent, descent;
    FLOAT scale;

    TRACE("%p, %.8e, %.8e, %p, %p.\n", iface, em_size, pixels_per_dip, m, metrics);

    if (em_size <= 0.0f || pixels_per_dip <= 0.0f) {
        memset(metrics, 0, sizeof(*metrics));
        return E_INVALIDARG;
    }

    em_size *= pixels_per_dip;
    if (m && m->m22 != 0.0f)
        em_size *= fabs(m->m22);

    scale = em_size / design->designUnitsPerEm;
    if (!opentype_get_vdmx_size(get_fontface_vdmx(fontface), em_size, &ascent, &descent))
    {
        ascent = round_metric(design->ascent * scale);
        descent = round_metric(design->descent * scale);
    }

#define SCALE_METRIC(x) metrics->x = round_metric(round_metric((design->x) * scale) / scale)
    metrics->designUnitsPerEm = design->designUnitsPerEm;
    metrics->ascent = round_metric(ascent / scale);
    metrics->descent = round_metric(descent / scale);

    SCALE_METRIC(lineGap);
    SCALE_METRIC(capHeight);
    SCALE_METRIC(xHeight);
    SCALE_METRIC(underlinePosition);
    SCALE_METRIC(underlineThickness);
    SCALE_METRIC(strikethroughPosition);
    SCALE_METRIC(strikethroughThickness);
    SCALE_METRIC(glyphBoxLeft);
    SCALE_METRIC(glyphBoxTop);
    SCALE_METRIC(glyphBoxRight);
    SCALE_METRIC(glyphBoxBottom);
    SCALE_METRIC(subscriptPositionX);
    SCALE_METRIC(subscriptPositionY);
    SCALE_METRIC(subscriptSizeX);
    SCALE_METRIC(subscriptSizeY);
    SCALE_METRIC(superscriptPositionX);
    SCALE_METRIC(superscriptPositionY);
    SCALE_METRIC(superscriptSizeX);
    SCALE_METRIC(superscriptSizeY);

    metrics->hasTypographicMetrics = design->hasTypographicMetrics;
#undef SCALE_METRIC

    return S_OK;
}

static void WINAPI dwritefontface1_GetCaretMetrics(IDWriteFontFace7 *iface, DWRITE_CARET_METRICS *metrics)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p.\n", iface, metrics);

    *metrics = fontface->caret;
}

static HRESULT WINAPI dwritefontface1_GetUnicodeRanges(IDWriteFontFace7 *iface, UINT32 max_count,
    DWRITE_UNICODE_RANGE *ranges, UINT32 *count)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %u, %p, %p.\n", iface, max_count, ranges, count);

    *count = 0;
    if (max_count && !ranges)
        return E_INVALIDARG;

    dwrite_cmap_init(&fontface->cmap, NULL, fontface->index, fontface->type);
    return opentype_cmap_get_unicode_ranges(&fontface->cmap, max_count, ranges, count);
}

static BOOL WINAPI dwritefontface1_IsMonospacedFont(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return !!(fontface->flags & FONT_IS_MONOSPACED);
}

static int fontface_get_natural_design_advance(struct dwrite_fontface *fontface, UINT16 glyph, BOOL embolden_zero)
{
    BOOL has_contours;
    int advance;

    if (glyph < fontface->shared_hvar_glyph_count)
        return fontface->shared_hvar_advance;
    advance = fontface_get_glyph_advance(fontface, fontface->metrics.designUnitsPerEm, glyph,
            DWRITE_MEASURING_MODE_NATURAL, &has_contours);
    if (has_contours && (advance || embolden_zero))
        advance += fontface_get_design_bold_adjustment(fontface);

    return advance;
}

static int fontface_get_design_advance(struct dwrite_fontface *fontface, DWRITE_MEASURING_MODE measuring_mode,
        float size, UINT16 glyph, BOOL is_sideways, BOOL nonuniform, BOOL use_design_height)
{
    UINT32 height;

    switch (measuring_mode)
    {
        case DWRITE_MEASURING_MODE_NATURAL:
            if (is_sideways)
            {
                if (FAILED(fontface_get_vertical_design_advance(fontface, glyph, TRUE, &height))) return 0;
                return height;
            }
            return fontface_get_natural_design_advance(fontface, glyph, TRUE);
        case DWRITE_MEASURING_MODE_GDI_NATURAL:
        case DWRITE_MEASURING_MODE_GDI_CLASSIC:
            if (is_sideways)
            {
                if (FAILED(fontface_get_vertical_design_advance(fontface, glyph, FALSE, &height))) return 0;
                if (use_design_height) return height;
                return fontface_get_gdi_vertical_advance(fontface, size, height, nonuniform, NULL);
            }
            return fontface_get_gdi_design_advance(fontface, measuring_mode, size, glyph, FALSE);
        default:
            WARN("Unknown measuring mode %u.\n", measuring_mode);
            return 0;
    }
}

static HRESULT WINAPI dwritefontface1_GetDesignGlyphAdvances(IDWriteFontFace7 *iface,
    UINT32 glyph_count, UINT16 const *glyphs, INT32 *advances, BOOL is_sideways)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    BOOL truetype = !!(fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE);
    unsigned int i;

    TRACE("%p, %u, %p, %p, %d.\n", iface, glyph_count, glyphs, advances, is_sideways);

    if (is_sideways)
    {
        if (glyph_count && !glyphs) return E_INVALIDARG;
        for (i = 0; i < glyph_count; ++i)
        {
            UINT32 advance;
            HRESULT hr = fontface_get_vertical_design_advance(fontface, glyphs[i], TRUE, &advance);
            if (FAILED(hr)) return hr;
            advances[i] = advance;
        }
        return S_OK;
    }

    EnterCriticalSection(&fontface->cs);
    for (i = 0; i < glyph_count; ++i)
        advances[i] = fontface_get_natural_design_advance(fontface, glyphs[i], !truetype);
    LeaveCriticalSection(&fontface->cs);

    if (glyph_count && truetype)
        opentype_adjust_design_glyph_metrics(fontface, glyphs, glyph_count, FALSE, NULL, advances);

    return S_OK;
}

static BOOL fontface_has_untransformed_gdi_design_size(const struct dwrite_fontface *fontface, float size, float ppdip,
        const DWRITE_MATRIX *transform)
{
    return (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE) &&
            size == fontface->metrics.designUnitsPerEm && ppdip == 1.0f &&
            (!transform || (transform->m11 == 1.0f && transform->m22 == 1.0f && !transform->m12 && !transform->m21));
}

static BOOL fontface_has_oblique_gdi_design_advance(const struct dwrite_fontface *fontface)
{
    return fontface->instructed_advance && fontface->simulations == DWRITE_FONT_SIMULATIONS_OBLIQUE;
}

static HRESULT WINAPI dwritefontface1_GetGdiCompatibleGlyphAdvances(IDWriteFontFace7 *iface,
    float em_size, float ppdip, const DWRITE_MATRIX *transform, BOOL use_gdi_natural,
    BOOL is_sideways, UINT32 glyph_count, UINT16 const *glyphs, INT32 *advances)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    DWRITE_MEASURING_MODE measuring_mode;
    BOOL use_design_height = !!(fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_CFF);
    BOOL use_cff_advance, use_design_bold, use_sheared_width, nonuniform = FALSE;
    enum upright_gdi_fit fit_upright_width = UPRIGHT_GDI_FIT_NONE;
    UINT32 i;
    float size, upright_hint_ppem = 0.0f;

    TRACE("%p, %.8e, %.8e, %p, %d, %d, %u, %p, %p.\n", iface, em_size, ppdip, transform,
        use_gdi_natural, is_sideways, glyph_count, glyphs, advances);

    if (em_size < 0.0f || ppdip <= 0.0f) {
        memset(advances, 0, sizeof(*advances) * glyph_count);
        return E_INVALIDARG;
    }

    if (em_size == 0.0f) {
        memset(advances, 0, sizeof(*advances) * glyph_count);
        return S_OK;
    }

    if (!is_sideways && (fontface->has_hvar || fontface_has_oblique_gdi_design_advance(fontface)) &&
            fontface_has_untransformed_gdi_design_size(fontface, em_size, ppdip, transform))
        return dwritefontface1_GetDesignGlyphAdvances(iface, glyph_count, glyphs, advances, FALSE);

    measuring_mode = use_gdi_natural ? DWRITE_MEASURING_MODE_GDI_NATURAL : DWRITE_MEASURING_MODE_GDI_CLASSIC;
    use_sheared_width = !is_sideways && (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE) &&
            fontface_has_gdi_one_axis_shear(transform);
    size = em_size * (ppdip * (use_sheared_width ? transform->m11 :
            fontface_get_gdi_transform_scale(transform, FALSE, is_sideways ? &nonuniform : NULL)));
    if (!is_sideways && fontface_has_regular_gdi_design_advance(fontface, size, transform))
        return dwritefontface1_GetDesignGlyphAdvances(iface, glyph_count, glyphs, advances, FALSE);
    use_sheared_width = use_sheared_width && size > 0.0f && isfinite(size) && fontface->metrics.designUnitsPerEm;
    use_cff_advance = !is_sideways && use_design_height && size > 0.0f && isfinite(size);
    use_design_bold = use_cff_advance && fontface_has_gdi_affine_transform(transform);
    if (!is_sideways)
        fit_upright_width = fontface_get_upright_gdi_fit_ppem(fontface, em_size, ppdip, transform, &upright_hint_ppem);

    EnterCriticalSection(&fontface->cs);
    for (i = 0; i < glyph_count; ++i)
    {
        if (use_cff_advance)
            advances[i] = fontface_get_cff_gdi_advance(fontface, glyphs[i], use_design_bold, -1);
        else if (use_sheared_width || fit_upright_width)
            advances[i] = fontface_get_fitted_gdi_advance(fontface, use_sheared_width ? size : upright_hint_ppem,
                    glyphs[i], use_gdi_natural || (use_sheared_width && transform->m12 != 0.0f), !use_sheared_width,
                    use_sheared_width || fit_upright_width == UPRIGHT_GDI_FIT_HINTED);
        else
            advances[i] = fontface_get_design_advance(fontface, measuring_mode, size, glyphs[i], is_sideways,
                    nonuniform, use_design_height);
    }
    LeaveCriticalSection(&fontface->cs);

    return S_OK;
}

static HRESULT WINAPI dwritefontface1_GetKerningPairAdjustments(IDWriteFontFace7 *iface, UINT32 count,
    const UINT16 *glyphs, INT32 *values)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %u, %p, %p.\n", iface, count, glyphs, values);

    if (!(glyphs || values) || !count)
        return E_INVALIDARG;

    if (!glyphs || count == 1)
    {
        memset(values, 0, count * sizeof(*values));
        return E_INVALIDARG;
    }

    return opentype_get_kerning_pairs(fontface, count, glyphs, values);
}

static BOOL WINAPI dwritefontface1_HasKerningPairs(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return opentype_has_kerning_pairs(fontface);
}

static HRESULT WINAPI dwritefontface1_GetRecommendedRenderingMode(IDWriteFontFace7 *iface,
    FLOAT font_emsize, FLOAT dpiX, FLOAT dpiY, const DWRITE_MATRIX *transform, BOOL is_sideways,
    DWRITE_OUTLINE_THRESHOLD threshold, DWRITE_MEASURING_MODE measuring_mode, DWRITE_RENDERING_MODE *rendering_mode)
{
    DWRITE_GRID_FIT_MODE gridfitmode;
    return IDWriteFontFace2_GetRecommendedRenderingMode((IDWriteFontFace2 *)iface, font_emsize, dpiX, dpiY, transform,
            is_sideways, threshold, measuring_mode, NULL, rendering_mode, &gridfitmode);
}

static HRESULT WINAPI dwritefontface1_GetVerticalGlyphVariants(IDWriteFontFace7 *iface, UINT32 glyph_count,
        const UINT16 *nominal_glyphs, UINT16 *glyphs)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %u, %p, %p.\n", iface, glyph_count, nominal_glyphs, glyphs);

    return opentype_get_vertical_glyph_variants(fontface, glyph_count, nominal_glyphs, glyphs);
}

static BOOL WINAPI dwritefontface1_HasVerticalGlyphVariants(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return opentype_has_vertical_variants(fontface);
}

static BOOL WINAPI dwritefontface2_IsColorFont(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return !!(fontface->flags & FONT_IS_COLORED);
}

static UINT32 WINAPI dwritefontface2_GetColorPaletteCount(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return opentype_get_cpal_palettecount(get_fontface_cpal(fontface));
}

static UINT32 WINAPI dwritefontface2_GetPaletteEntryCount(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return opentype_get_cpal_paletteentrycount(get_fontface_cpal(fontface));
}

static HRESULT WINAPI dwritefontface2_GetPaletteEntries(IDWriteFontFace7 *iface, UINT32 palette_index,
    UINT32 first_entry_index, UINT32 entry_count, DWRITE_COLOR_F *entries)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %u, %u, %u, %p.\n", iface, palette_index, first_entry_index, entry_count, entries);

    return opentype_get_cpal_entries(get_fontface_cpal(fontface), palette_index, first_entry_index, entry_count, entries);
}

/* A transform renders the em at its largest singular value; translation does not count. */
static float fontface_transform_scale(const DWRITE_MATRIX *m)
{
    float half, det;

    if (!m)
        return 1.0f;
    half = (m->m11 * m->m11 + m->m12 * m->m12 + m->m21 * m->m21 + m->m22 * m->m22) / 2.0f;
    det = m->m11 * m->m22 - m->m12 * m->m21;
    return sqrtf(half + sqrtf(max(half * half - det * det, 0.0f)));
}

static float fontface_get_outline_ppem(float em_size, float dpi_x, float dpi_y, const DWRITE_MATRIX *transform,
        float ppem)
{
    float scale_x = dpi_x / 96.0f, scale_y = dpi_y / 96.0f;
    DWRITE_MATRIX device;

    if (!transform || dpi_x == dpi_y || !(dpi_x > 0.0f && dpi_y > 0.0f) || !isfinite(dpi_x) || !isfinite(dpi_y))
        return ppem;

    device = *transform;
    device.m11 *= scale_x;
    device.m12 *= scale_y;
    device.m21 *= scale_x;
    device.m22 *= scale_y;
    return em_size * fontface_transform_scale(&device);
}

static DWRITE_RENDERING_MODE fontface_get_transformed_rendering_mode(struct dwrite_fontface *fontface,
        DWRITE_MEASURING_MODE measuring, float ppem, float outline_ppem, float dpi_x, float dpi_y,
        const DWRITE_MATRIX *transform, BOOL sideways)
{
    static const float limit = 1.0f / 65536.0f;
    BOOL natural = ppem <= RECOMMENDED_NATURAL_PPEM;

    if (dpi_x > 0.0f && dpi_y > 0.0f && isfinite(dpi_x) && isfinite(dpi_y) &&
            outline_ppem > 0.0f && isfinite(outline_ppem))
    {
        const float x = dpi_x / 96.0f, y = dpi_y / 96.0f;

        if (!transform)
            natural = !sideways;
        else if (sideways)
            natural = fabsf(transform->m11 * x) < limit && fabsf(transform->m22 * y) < limit;
        else
            natural = fabsf(transform->m12 * y) < limit && fabsf(transform->m21 * x) < limit;
        ppem = floorf(outline_ppem + 0.5f);
    }

    return fontface_renderingmode_from_measuringmode(measuring, ppem, get_fontface_gasp(fontface), natural);
}

static DWRITE_GRID_FIT_MODE fontface_get_recommended_gridfit(struct dwrite_fontface *fontface,
        DWRITE_RENDERING_MODE1 mode, DWRITE_MEASURING_MODE measuring, float ppem, float outline_threshold)
{
    switch (mode)
    {
    case DWRITE_RENDERING_MODE1_OUTLINE:
        return DWRITE_GRID_FIT_MODE_DISABLED;
    case DWRITE_RENDERING_MODE1_ALIASED:
    case DWRITE_RENDERING_MODE1_GDI_CLASSIC:
    case DWRITE_RENDERING_MODE1_GDI_NATURAL:
        return DWRITE_GRID_FIT_MODE_ENABLED;
    case DWRITE_RENDERING_MODE1_NATURAL:
    case DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC:
    case DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED:
        break;
    default:
        if (ppem >= outline_threshold)
            return DWRITE_GRID_FIT_MODE_DISABLED;
        if (measuring == DWRITE_MEASURING_MODE_GDI_CLASSIC || measuring == DWRITE_MEASURING_MODE_GDI_NATURAL)
            return DWRITE_GRID_FIT_MODE_ENABLED;
        break;
    }

    return opentype_get_recommended_gridfit(get_fontface_gasp(fontface), floorf(ppem + 0.5f)) ?
            DWRITE_GRID_FIT_MODE_ENABLED : DWRITE_GRID_FIT_MODE_DISABLED;
}

static HRESULT WINAPI dwritefontface2_GetRecommendedRenderingMode(IDWriteFontFace7 *iface, FLOAT emSize,
    FLOAT dpiX, FLOAT dpiY, DWRITE_MATRIX const *m, BOOL is_sideways, DWRITE_OUTLINE_THRESHOLD threshold,
    DWRITE_MEASURING_MODE measuringmode, IDWriteRenderingParams *params, DWRITE_RENDERING_MODE *renderingmode,
    DWRITE_GRID_FIT_MODE *gridfitmode)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    FLOAT emthreshold, ppem, outline_ppem;

    TRACE("%p, %.8e, %.8e, %.8e, %p, %d, %d, %d, %p, %p, %p.\n", iface, emSize, dpiX, dpiY, m, is_sideways, threshold,
        measuringmode, params, renderingmode, gridfitmode);

    ppem = emSize * (max(dpiX, dpiY) / 96.0f * fontface_transform_scale(m));
    outline_ppem = fontface_get_outline_ppem(emSize, dpiX, dpiY, m, ppem);

    *renderingmode = DWRITE_RENDERING_MODE_DEFAULT;
    *gridfitmode = DWRITE_GRID_FIT_MODE_DEFAULT;
    if (params) {
        IDWriteRenderingParams2 *params2;
        HRESULT hr;

        hr = IDWriteRenderingParams_QueryInterface(params, &IID_IDWriteRenderingParams2, (void**)&params2);
        if (hr == S_OK) {
            *renderingmode = IDWriteRenderingParams2_GetRenderingMode(params2);
            *gridfitmode = IDWriteRenderingParams2_GetGridFitMode(params2);
            IDWriteRenderingParams2_Release(params2);
        }
        else
            *renderingmode = IDWriteRenderingParams_GetRenderingMode(params);
    }

    emthreshold = threshold == DWRITE_OUTLINE_THRESHOLD_ANTIALIASED ? RECOMMENDED_OUTLINE_AA_THRESHOLD : RECOMMENDED_OUTLINE_A_THRESHOLD;

    if (*gridfitmode == DWRITE_GRID_FIT_MODE_DEFAULT)
        *gridfitmode = fontface_get_recommended_gridfit(fontface, (DWRITE_RENDERING_MODE1)*renderingmode,
                measuringmode, outline_ppem, emthreshold);

    if (*renderingmode == DWRITE_RENDERING_MODE_DEFAULT) {
        if (outline_ppem >= emthreshold)
            *renderingmode = DWRITE_RENDERING_MODE_OUTLINE;
        else
            *renderingmode = fontface_get_transformed_rendering_mode(fontface, measuringmode, ppem, outline_ppem,
                    dpiX, dpiY, m, is_sideways);
    }

    return S_OK;
}

static HRESULT WINAPI dwritefontface3_GetFontFaceReference(IDWriteFontFace7 *iface,
        IDWriteFontFaceReference **reference)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p.\n", iface, reference);

    *reference = &fontface->IDWriteFontFaceReference_iface;
    IDWriteFontFaceReference_AddRef(*reference);

    return S_OK;
}

static void WINAPI dwritefontface3_GetPanose(IDWriteFontFace7 *iface, DWRITE_PANOSE *panose)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p.\n", iface, panose);

    *panose = fontface->panose;
}

static DWRITE_FONT_WEIGHT WINAPI dwritefontface3_GetWeight(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return fontface->weight;
}

static DWRITE_FONT_STRETCH WINAPI dwritefontface3_GetStretch(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return fontface->stretch;
}

static DWRITE_FONT_STYLE WINAPI dwritefontface3_GetStyle(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return fontface->style;
}

static HRESULT WINAPI dwritefontface3_GetFamilyNames(IDWriteFontFace7 *iface, IDWriteLocalizedStrings **names)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p.\n", iface, names);

    return clone_localizedstrings(fontface->family_names, names);
}

static HRESULT WINAPI dwritefontface3_GetFaceNames(IDWriteFontFace7 *iface, IDWriteLocalizedStrings **names)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p.\n", iface, names);

    return clone_localizedstrings(fontface->names, names);
}

static HRESULT get_font_info_strings(const struct file_stream_desc *stream_desc, IDWriteFontFile *file,
        DWRITE_INFORMATIONAL_STRING_ID stringid, IDWriteLocalizedStrings **strings_cache,
        IDWriteLocalizedStrings **ret, BOOL *exists)
{
    HRESULT hr = S_OK;

    *exists = FALSE;
    *ret = NULL;

    if (stringid > DWRITE_INFORMATIONAL_STRING_SUPPORTED_SCRIPT_LANGUAGE_TAG
            || stringid <= DWRITE_INFORMATIONAL_STRING_NONE)
    {
        return S_OK;
    }

    if (!strings_cache[stringid])
    {
        struct file_stream_desc desc = *stream_desc;

        if (!desc.stream)
            hr = get_filestream_from_file(file, &desc.stream);
        if (SUCCEEDED(hr))
            opentype_get_font_info_strings(&desc, stringid, &strings_cache[stringid]);

        if (!stream_desc->stream && desc.stream)
            IDWriteFontFileStream_Release(desc.stream);
    }

    if (SUCCEEDED(hr) && strings_cache[stringid])
    {
        hr = clone_localizedstrings(strings_cache[stringid], ret);
        if (SUCCEEDED(hr))
            *exists = TRUE;
    }

    return hr;
}

static HRESULT WINAPI dwritefontface3_GetInformationalStrings(IDWriteFontFace7 *iface,
        DWRITE_INFORMATIONAL_STRING_ID stringid, IDWriteLocalizedStrings **strings, BOOL *exists)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    struct file_stream_desc stream_desc;

    TRACE("%p, %u, %p, %p.\n", iface, stringid, strings, exists);

    stream_desc.stream = fontface->stream;
    stream_desc.face_index = fontface->index;
    stream_desc.face_type = fontface->type;
    return get_font_info_strings(&stream_desc, NULL, stringid, fontface->info_strings, strings, exists);
}

static BOOL WINAPI dwritefontface3_HasCharacter(IDWriteFontFace7 *iface, UINT32 ch)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %#x.\n", iface, ch);

    return !!dwritefontface_get_glyph(fontface, ch);
}

static HRESULT WINAPI dwritefontface3_GetRecommendedRenderingMode(IDWriteFontFace7 *iface, FLOAT emSize, FLOAT dpiX, FLOAT dpiY,
    DWRITE_MATRIX const *m, BOOL is_sideways, DWRITE_OUTLINE_THRESHOLD threshold, DWRITE_MEASURING_MODE measuring_mode,
    IDWriteRenderingParams *params, DWRITE_RENDERING_MODE1 *rendering_mode, DWRITE_GRID_FIT_MODE *gridfit_mode)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    unsigned int mode;
    FLOAT emthreshold, ppem, outline_ppem;

    TRACE("%p, %.8e, %.8e, %.8e, %p, %d, %d, %d, %p, %p, %p.\n", iface, emSize, dpiX, dpiY, m, is_sideways, threshold,
        measuring_mode, params, rendering_mode, gridfit_mode);

    ppem = emSize * (max(dpiX, dpiY) / 96.0f * fontface_transform_scale(m));
    outline_ppem = fontface_get_outline_ppem(emSize, dpiX, dpiY, m, ppem);

    *rendering_mode = DWRITE_RENDERING_MODE1_DEFAULT;
    *gridfit_mode = DWRITE_GRID_FIT_MODE_DEFAULT;
    if (params) {
        IDWriteRenderingParams3 *params3;
        HRESULT hr;

        hr = IDWriteRenderingParams_QueryInterface(params, &IID_IDWriteRenderingParams3, (void**)&params3);
        if (hr == S_OK) {
            mode = IDWriteRenderingParams3_GetRenderingMode1(params3);
            *gridfit_mode = IDWriteRenderingParams3_GetGridFitMode(params3);
            IDWriteRenderingParams3_Release(params3);
        }
        else
            mode = IDWriteRenderingParams_GetRenderingMode(params);
        *rendering_mode = mode;
    }

    emthreshold = threshold == DWRITE_OUTLINE_THRESHOLD_ANTIALIASED ? RECOMMENDED_OUTLINE_AA_THRESHOLD : RECOMMENDED_OUTLINE_A_THRESHOLD;

    if (*gridfit_mode == DWRITE_GRID_FIT_MODE_DEFAULT)
        *gridfit_mode = fontface_get_recommended_gridfit(fontface, *rendering_mode, measuring_mode, outline_ppem, emthreshold);

    if (*rendering_mode == DWRITE_RENDERING_MODE1_DEFAULT) {
        if (outline_ppem >= emthreshold)
            mode = DWRITE_RENDERING_MODE1_OUTLINE;
        else
            mode = fontface_get_transformed_rendering_mode(fontface, measuring_mode, ppem, outline_ppem,
                    dpiX, dpiY, m, is_sideways);
        *rendering_mode = mode;
    }

    return S_OK;
}

static BOOL WINAPI dwritefontface3_IsCharacterLocal(IDWriteFontFace7 *iface, UINT32 ch)
{
    return dwritefontface3_HasCharacter(iface, ch);
}

static BOOL WINAPI dwritefontface3_IsGlyphLocal(IDWriteFontFace7 *iface, UINT16 glyph)
{
    TRACE("%p, %u.\n", iface, glyph);

    return TRUE;
}

static HRESULT WINAPI dwritefontface3_AreCharactersLocal(IDWriteFontFace7 *iface, WCHAR const *text,
    UINT32 count, BOOL enqueue_if_not, BOOL *are_local)
{
    struct dwrite_fontface *face = impl_from_IDWriteFontFace7(iface);
    UINT32 i;

    TRACE("%p, %p, %u, %d, %p.\n", iface, text, count, enqueue_if_not, are_local);

    if (!are_local || (!text && count))
        return E_INVALIDARG;

    for (i = 0; i < count; ++i)
    {
        UINT32 codepoint = text[i];

        if (IS_HIGH_SURROGATE(codepoint) && i + 1 < count && IS_LOW_SURROGATE(text[i + 1]))
        {
            codepoint = 0x10000 + ((codepoint - 0xd800) << 10) + text[i + 1] - 0xdc00;
            ++i;
        }
        if (!dwritefontface_get_glyph(face, codepoint))
        {
            *are_local = FALSE;
            return S_OK;
        }
    }
    *are_local = TRUE;
    return S_OK;
}

static HRESULT WINAPI dwritefontface3_AreGlyphsLocal(IDWriteFontFace7 *iface, UINT16 const *glyphs,
    UINT32 count, BOOL enqueue_if_not, BOOL *are_local)
{
    TRACE("%p, %p, %u, %d, %p.\n", iface, glyphs, count, enqueue_if_not, are_local);

    if (!are_local || (!glyphs && count))
        return E_INVALIDARG;

    *are_local = TRUE;
    return S_OK;
}

static HRESULT WINAPI dwritefontface4_GetGlyphImageFormats_(IDWriteFontFace7 *iface, UINT16 glyph,
    UINT32 ppem_first, UINT32 ppem_last, DWRITE_GLYPH_IMAGE_FORMATS *formats)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    const UINT32 outlines = DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_CFF |
            DWRITE_GLYPH_IMAGE_FORMATS_COLR | DWRITE_GLYPH_IMAGE_FORMATS_COLR_PAINT_TREE;
    static const DWRITE_GLYPH_IMAGE_FORMATS cbdt_formats[] =
    {
        DWRITE_GLYPH_IMAGE_FORMATS_PNG,
        DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8,
    };
    const UINT32 sbix_formats = DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF |
            DWRITE_GLYPH_IMAGE_FORMATS_JPEG;
    UINT32 image_formats = fontface->glyph_image_formats & ~outlines;
    DWRITE_GLYPH_IMAGE_FORMATS available = DWRITE_GLYPH_IMAGE_FORMATS_NONE;
    unsigned int i;
    HRESULT hr;

    TRACE("%p, %u, %u, %u, %p.\n", iface, glyph, ppem_first, ppem_last, formats);

    if (!formats)
        return E_INVALIDARG;

    if (image_formats & DWRITE_GLYPH_IMAGE_FORMATS_SVG)
    {
        if (opentype_get_svg_glyph(fontface, glyph, NULL) == S_OK)
            available = DWRITE_GLYPH_IMAGE_FORMATS_SVG;
        image_formats &= ~DWRITE_GLYPH_IMAGE_FORMATS_SVG;
    }

    if (fontface->sbix.data && (image_formats & sbix_formats))
    {
        DWRITE_GLYPH_IMAGE_FORMATS bitmap;

        hr = opentype_get_sbix_image(fontface, glyph, ppem_first, ppem_last, DWRITE_GLYPH_IMAGE_FORMATS_NONE,
                &bitmap, NULL);
        if (FAILED(hr))
            return hr;
        available |= bitmap;
        image_formats &= ~sbix_formats;
    }

    for (i = 0; i < ARRAY_SIZE(cbdt_formats); ++i)
    {
        DWRITE_GLYPH_IMAGE_FORMATS format = cbdt_formats[i];

        if (!(fontface->cbdt_formats & format))
            continue;
        hr = opentype_get_cbdt_image(fontface, glyph, ppem_first, ppem_last, format, NULL, NULL);
        if (FAILED(hr))
            return hr;
        if (hr == S_OK)
            available |= format;
        image_formats &= ~format;
    }

    if (image_formats)
    {
        FIXME("Per-glyph color image formats are not implemented.\n");
        return E_NOTIMPL;
    }

    *formats = available;
    return S_OK;
}

static DWRITE_GLYPH_IMAGE_FORMATS WINAPI dwritefontface4_GetGlyphImageFormats(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p.\n", iface);

    return fontface->glyph_image_formats;
}

static BOOL is_closer_bitmap_strike(UINT32 candidate, UINT32 other, UINT32 requested)
{
    if (candidate >= requested)
        return other < requested || candidate <= other;

    return candidate > other;
}

static HRESULT WINAPI dwritefontface4_GetGlyphImageData(IDWriteFontFace7 *iface, UINT16 glyph,
    UINT32 ppem, DWRITE_GLYPH_IMAGE_FORMATS format, DWRITE_GLYPH_IMAGE_DATA *data, void **context)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    const UINT32 image_formats = DWRITE_GLYPH_IMAGE_FORMATS_SVG | DWRITE_GLYPH_IMAGE_FORMATS_PNG |
            DWRITE_GLYPH_IMAGE_FORMATS_JPEG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF |
            DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8;
    UINT32 requested_format = format;
    HRESULT hr;

    TRACE("%p, %u, %u, %d, %p, %p.\n", iface, glyph, ppem, format, data, context);

    if (!data || !context)
        return E_INVALIDARG;

    memset(data, 0, sizeof(*data));
    *context = NULL;
    if (!(requested_format & image_formats) || (requested_format & (requested_format - 1)))
        return E_INVALIDARG;

    if (!(fontface->glyph_image_formats & requested_format))
        return S_OK;

    if (format == DWRITE_GLYPH_IMAGE_FORMATS_SVG)
    {
        hr = opentype_get_svg_glyph(fontface, glyph, data);
        return hr == S_FALSE ? S_OK : hr;
    }

    if (fontface->sbix.data && (format == DWRITE_GLYPH_IMAGE_FORMATS_TIFF || format == DWRITE_GLYPH_IMAGE_FORMATS_JPEG ||
            (format == DWRITE_GLYPH_IMAGE_FORMATS_PNG && !(fontface->cbdt_formats & DWRITE_GLYPH_IMAGE_FORMATS_PNG))))
    {
        hr = opentype_get_sbix_image(fontface, glyph, ppem, ppem, format, NULL, data);
        return hr == S_FALSE ? S_OK : hr;
    }

    if (format == DWRITE_GLYPH_IMAGE_FORMATS_PNG)
    {
        DWRITE_GLYPH_IMAGE_DATA sbix = {0};

        if (fontface->sbix.data)
        {
            hr = opentype_get_sbix_image(fontface, glyph, ppem, ppem, format, NULL, &sbix);
            if (FAILED(hr))
                return hr;
        }

        hr = opentype_get_cbdt_image(fontface, glyph, ppem, ppem, format, data, context);
        if (sbix.imageData && (hr != S_OK || is_closer_bitmap_strike(sbix.pixelsPerEm, data->pixelsPerEm, ppem)))
        {
            IDWriteFontFace7_ReleaseFontTable(iface, *context);
            *data = sbix;
            *context = NULL;
            return S_OK;
        }

        return hr == S_FALSE ? S_OK : hr;
    }

    if (format == DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8)
    {
        hr = opentype_get_cbdt_image(fontface, glyph, ppem, ppem, format, data, context);
        return hr == S_FALSE ? S_OK : hr;
    }

    FIXME("Retrieving color glyph image data is not implemented.\n");
    return E_NOTIMPL;
}

static void WINAPI dwritefontface4_ReleaseGlyphImageData(IDWriteFontFace7 *iface, void *context)
{
    TRACE("%p, %p.\n", iface, context);

    if (context)
        IDWriteFontFace7_ReleaseFontTable(iface, context);
}

static UINT32 WINAPI dwritefontface5_GetFontAxisValueCount(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    IDWriteFontResource *resource;
    UINT32 count;

    TRACE("%p.\n", iface);

    if (fontface->axis_value_count)
        return fontface->axis_value_count;

    if (FAILED(IDWriteFontFace7_GetFontResource(iface, &resource)))
        return 0;
    count = IDWriteFontResource_GetFontAxisCount(resource);
    IDWriteFontResource_Release(resource);
    return count;
}

static HRESULT WINAPI dwritefontface5_GetFontAxisValues(IDWriteFontFace7 *iface, DWRITE_FONT_AXIS_VALUE *axis_values,
        UINT32 value_count)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    IDWriteFontResource *resource;
    UINT32 count;
    HRESULT hr;

    TRACE("%p, %p, %u.\n", iface, axis_values, value_count);

    if (fontface->axis_value_count)
    {
        if (value_count < fontface->axis_value_count)
            return E_NOT_SUFFICIENT_BUFFER;
        memcpy(axis_values, fontface->axis_values, fontface->axis_value_count * sizeof(*axis_values));
        return S_OK;
    }

    if (FAILED(hr = IDWriteFontFace7_GetFontResource(iface, &resource)))
        return hr;
    count = IDWriteFontResource_GetFontAxisCount(resource);
    if (value_count < count)
        hr = E_NOT_SUFFICIENT_BUFFER;
    else
        hr = IDWriteFontResource_GetDefaultFontAxisValues(resource, axis_values, count);
    IDWriteFontResource_Release(resource);
    return hr;
}

#ifdef __LIBERNT__
static BOOL WINAPI dwritefontface5_HasVariations(IDWriteFontFace7 *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    struct file_stream_desc stream_desc;

    TRACE("%p.\n", iface);

    stream_desc.stream = fontface->stream;
    stream_desc.face_type = fontface->type;
    stream_desc.face_index = fontface->index;
    return opentype_has_font_variations(&stream_desc);
}
#else
static BOOL WINAPI dwritefontface5_HasVariations(IDWriteFontFace7 *iface)
{
    static int once;

    if (!once++)
        FIXME("%p: stub\n", iface);

    return FALSE;
}
#endif

static HRESULT WINAPI dwritefontface5_GetFontResource(IDWriteFontFace7 *iface, IDWriteFontResource **resource)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);

    TRACE("%p, %p.\n", iface, resource);

    return IDWriteFactory7_CreateFontResource(fontface->factory, fontface->file, fontface->index, resource);
}

static BOOL WINAPI dwritefontface5_Equals(IDWriteFontFace7 *iface, IDWriteFontFace *other)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface), *other_face;

    TRACE("%p, %p.\n", iface, other);

    if (!(other_face = unsafe_impl_from_IDWriteFontFace(other)))
        return FALSE;

    if (fontface->axis_value_count != other_face->axis_value_count ||
            (fontface->axis_value_count && memcmp(fontface->axis_values, other_face->axis_values,
                fontface->axis_value_count * sizeof(*fontface->axis_values))))
        return FALSE;

    return fontface->index == other_face->index &&
            fontface->simulations == other_face->simulations &&
            is_same_fontfile(fontface->file, other_face->file);
}

static HRESULT WINAPI dwritefontface6_GetFamilyNames(IDWriteFontFace7 *iface, DWRITE_FONT_FAMILY_MODEL model,
        IDWriteLocalizedStrings **names)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    BOOL exists = FALSE;

    TRACE("%p, %d, %p.\n", iface, model, names);

    if (model == DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC &&
            SUCCEEDED(IDWriteFontFace7_GetInformationalStrings(iface,
            DWRITE_INFORMATIONAL_STRING_TYPOGRAPHIC_FAMILY_NAMES, names, &exists)) && exists)
        return S_OK;

    return clone_localizedstrings(fontface->family_names, names);
}

static HRESULT WINAPI dwritefontface6_GetFaceNames(IDWriteFontFace7 *iface, DWRITE_FONT_FAMILY_MODEL model,
        IDWriteLocalizedStrings **names)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFace7(iface);
    BOOL exists = FALSE;

    TRACE("%p, %d, %p.\n", iface, model, names);

    if (model == DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC &&
            SUCCEEDED(IDWriteFontFace7_GetInformationalStrings(iface,
            DWRITE_INFORMATIONAL_STRING_TYPOGRAPHIC_SUBFAMILY_NAMES, names, &exists)) && exists)
        return S_OK;

    return clone_localizedstrings(fontface->names, names);
}

static DWRITE_PAINT_FEATURE_LEVEL WINAPI dwritefontface7_GetPaintFeatureLevel(IDWriteFontFace7 *iface,
        DWRITE_GLYPH_IMAGE_FORMATS format)
{
    TRACE("%p, %#x.\n", iface, format);

    return fontface_get_paint_feature_level(iface, format);
}

static HRESULT WINAPI dwritefontface7_CreatePaintReader(IDWriteFontFace7 *iface, DWRITE_GLYPH_IMAGE_FORMATS format,
        DWRITE_PAINT_FEATURE_LEVEL level, IDWritePaintReader **reader)
{
    TRACE("%p, %#x, %d, %p.\n", iface, format, level, reader);

    return create_paint_reader(iface, format, level, reader);
}

static const IDWriteFontFace7Vtbl dwritefontfacevtbl =
{
    dwritefontface_QueryInterface,
    dwritefontface_AddRef,
    dwritefontface_Release,
    dwritefontface_GetType,
    dwritefontface_GetFiles,
    dwritefontface_GetIndex,
    dwritefontface_GetSimulations,
    dwritefontface_IsSymbolFont,
    dwritefontface_GetMetrics,
    dwritefontface_GetGlyphCount,
    dwritefontface_GetDesignGlyphMetrics,
    dwritefontface_GetGlyphIndices,
    dwritefontface_TryGetFontTable,
    dwritefontface_ReleaseFontTable,
    dwritefontface_GetGlyphRunOutline,
    dwritefontface_GetRecommendedRenderingMode,
    dwritefontface_GetGdiCompatibleMetrics,
    dwritefontface_GetGdiCompatibleGlyphMetrics,
    dwritefontface1_GetMetrics,
    dwritefontface1_GetGdiCompatibleMetrics,
    dwritefontface1_GetCaretMetrics,
    dwritefontface1_GetUnicodeRanges,
    dwritefontface1_IsMonospacedFont,
    dwritefontface1_GetDesignGlyphAdvances,
    dwritefontface1_GetGdiCompatibleGlyphAdvances,
    dwritefontface1_GetKerningPairAdjustments,
    dwritefontface1_HasKerningPairs,
    dwritefontface1_GetRecommendedRenderingMode,
    dwritefontface1_GetVerticalGlyphVariants,
    dwritefontface1_HasVerticalGlyphVariants,
    dwritefontface2_IsColorFont,
    dwritefontface2_GetColorPaletteCount,
    dwritefontface2_GetPaletteEntryCount,
    dwritefontface2_GetPaletteEntries,
    dwritefontface2_GetRecommendedRenderingMode,
    dwritefontface3_GetFontFaceReference,
    dwritefontface3_GetPanose,
    dwritefontface3_GetWeight,
    dwritefontface3_GetStretch,
    dwritefontface3_GetStyle,
    dwritefontface3_GetFamilyNames,
    dwritefontface3_GetFaceNames,
    dwritefontface3_GetInformationalStrings,
    dwritefontface3_HasCharacter,
    dwritefontface3_GetRecommendedRenderingMode,
    dwritefontface3_IsCharacterLocal,
    dwritefontface3_IsGlyphLocal,
    dwritefontface3_AreCharactersLocal,
    dwritefontface3_AreGlyphsLocal,
    dwritefontface4_GetGlyphImageFormats_,
    dwritefontface4_GetGlyphImageFormats,
    dwritefontface4_GetGlyphImageData,
    dwritefontface4_ReleaseGlyphImageData,
    dwritefontface5_GetFontAxisValueCount,
    dwritefontface5_GetFontAxisValues,
    dwritefontface5_HasVariations,
    dwritefontface5_GetFontResource,
    dwritefontface5_Equals,
    dwritefontface6_GetFamilyNames,
    dwritefontface6_GetFaceNames,
    dwritefontface7_GetPaintFeatureLevel,
    dwritefontface7_CreatePaintReader,
};

static HRESULT WINAPI dwritefontface_reference_QueryInterface(IDWriteFontFaceReference *iface, REFIID riid, void **obj)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFaceReference(iface);
    return IDWriteFontFace7_QueryInterface(&fontface->IDWriteFontFace7_iface, riid, obj);
}

static ULONG WINAPI dwritefontface_reference_AddRef(IDWriteFontFaceReference *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFaceReference(iface);
    return IDWriteFontFace7_AddRef(&fontface->IDWriteFontFace7_iface);
}

static ULONG WINAPI dwritefontface_reference_Release(IDWriteFontFaceReference *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFaceReference(iface);
    return IDWriteFontFace7_Release(&fontface->IDWriteFontFace7_iface);
}

static HRESULT WINAPI dwritefontface_reference_CreateFontFace(IDWriteFontFaceReference *iface,
        IDWriteFontFace3 **ret)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFaceReference(iface);

    TRACE("%p, %p.\n", iface, ret);

    *ret = (IDWriteFontFace3 *)&fontface->IDWriteFontFace7_iface;
    IDWriteFontFace3_AddRef(*ret);

    return S_OK;
}

static HRESULT WINAPI dwritefontface_reference_CreateFontFaceWithSimulations(IDWriteFontFaceReference *iface,
        DWRITE_FONT_SIMULATIONS simulations, IDWriteFontFace3 **ret)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFaceReference(iface);
    struct fontface_desc desc = {0};

    TRACE("%p, %#x, %p.\n", iface, simulations, ret);

    if (fontface->fontset_entry)
        return fontset_create_fontface(fontface->factory, fontface->fontset_entry,
                fontface->system_alias ? fontface->family_names : NULL, simulations, (IDWriteFontFace7 **)ret);

    desc.system_alias = fontface->system_alias ? fontface->family_names : NULL;
    desc.factory = fontface->factory;
    desc.face_type = fontface->type;
    desc.file = fontface->file;
    desc.index = fontface->index;
    desc.simulations = simulations;
    desc.axis_values = fontface->reference_axis_values;
    desc.axis_value_count = fontface->reference_axis_value_count;
    return factory_create_fontface(&desc, (IDWriteFontFace7 **)ret);
}

static HRESULT fontface_get_reference_axis_values(const struct dwrite_fontface *face,
        const DWRITE_FONT_AXIS_VALUE **values, UINT32 *count, IDWriteFontFaceReference1 **allocated)
{
    const struct dwrite_fontset_entry *entry = face->fontset_entry;
    struct dwrite_fontfacereference *reference;
    HRESULT hr;

    if (!entry)
    {
        *values = face->reference_axis_values;
        *count = face->reference_axis_value_count;
        return S_OK;
    }
    if (entry->axes)
    {
        *values = entry->axis_values;
        *count = entry->axis_value_count;
        return S_OK;
    }

    hr = fontset_entry_create_reference(face->factory, entry, face->simulations, allocated);
    if (SUCCEEDED(hr))
    {
        reference = impl_from_IDWriteFontFaceReference1(*allocated);
        *values = reference->axis_values;
        *count = reference->axis_values_count;
    }
    return hr;
}

static BOOL WINAPI dwritefontface_reference_Equals(IDWriteFontFaceReference *iface, IDWriteFontFaceReference *ref)
{
    const struct dwrite_fontface *face = impl_from_IDWriteFontFaceReference(iface), *other_face = NULL;
    IDWriteFontFaceReference1 *allocated = NULL, *other_allocated = NULL;
    const struct dwrite_fontfacereference *other_reference;
    const DWRITE_FONT_AXIS_VALUE *axes, *other_axes;
    IDWriteFontFile *other_file;
    UINT32 index, simulations, count, other_count;
    BOOL equal = FALSE;

    TRACE("%p, %p.\n", iface, ref);

    if (iface == ref)
        return TRUE;
    if (!ref)
        return FALSE;
    if (ref->lpVtbl == iface->lpVtbl)
    {
        other_face = impl_from_IDWriteFontFaceReference(ref);
        other_file = other_face->file;
        index = other_face->index;
        simulations = other_face->simulations;
    }
    else if ((other_reference = unsafe_impl_from_IDWriteFontFaceReference(ref)))
    {
        other_file = other_reference->file;
        index = other_reference->index;
        simulations = other_reference->simulations;
        other_axes = other_reference->axis_values;
        other_count = other_reference->axis_values_count;
    }
    else
        return FALSE;

    if (face->index != index || face->simulations != simulations || !fontset_is_same_fontfile(face->file, other_file))
        return FALSE;

    if (SUCCEEDED(fontface_get_reference_axis_values(face, &axes, &count, &allocated)) &&
            (!other_face || SUCCEEDED(fontface_get_reference_axis_values(other_face, &other_axes, &other_count,
                    &other_allocated))))
        equal = count == other_count && (!count || !memcmp(axes, other_axes, count * sizeof(*axes)));
    if (other_allocated)
        IDWriteFontFaceReference1_Release(other_allocated);
    if (allocated)
        IDWriteFontFaceReference1_Release(allocated);
    return equal;
}

static UINT32 WINAPI dwritefontface_reference_GetFontFaceIndex(IDWriteFontFaceReference *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFaceReference(iface);

    TRACE("%p.\n", iface);

    return fontface->index;
}

static DWRITE_FONT_SIMULATIONS WINAPI dwritefontface_reference_GetSimulations(IDWriteFontFaceReference *iface)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFaceReference(iface);

    TRACE("%p.\n", iface);

    return fontface->simulations;
}

static HRESULT WINAPI dwritefontface_reference_GetFontFile(IDWriteFontFaceReference *iface, IDWriteFontFile **file)
{
    struct dwrite_fontface *fontface = impl_from_IDWriteFontFaceReference(iface);

    TRACE("%p, %p.\n", iface, file);

    *file = fontface->file;
    IDWriteFontFile_AddRef(*file);

    return S_OK;
}

static UINT64 fontfile_stream_get_size(IDWriteFontFileStream *stream)
{
    UINT64 size = 0;

    return SUCCEEDED(IDWriteFontFileStream_GetFileSize(stream, &size)) ? size : 0;
}

static HRESULT fontfile_stream_get_time(IDWriteFontFileStream *stream, FILETIME *writetime)
{
    ULARGE_INTEGER time;
    HRESULT hr;

    time.QuadPart = 0;
    hr = IDWriteFontFileStream_GetLastWriteTime(stream, &time.QuadPart);
    if (hr == E_NOTIMPL)
        time.QuadPart = 0;
    else if (FAILED(hr))
        return hr;

    writetime->dwLowDateTime = time.u.LowPart;
    writetime->dwHighDateTime = time.u.HighPart;
    return S_OK;
}

static UINT64 WINAPI dwritefontface_reference_GetFileSize(IDWriteFontFaceReference *iface)
{
    struct dwrite_fontface *face = impl_from_IDWriteFontFaceReference(iface);

    TRACE("%p.\n", iface);

    return fontfile_stream_get_size(face->stream);
}

static UINT64 WINAPI dwritefontface_reference_GetLocalFileSize(IDWriteFontFaceReference *iface)
{
    return dwritefontface_reference_GetFileSize(iface);
}

static HRESULT WINAPI dwritefontface_reference_GetFileTime(IDWriteFontFaceReference *iface, FILETIME *writetime)
{
    struct dwrite_fontface *face = impl_from_IDWriteFontFaceReference(iface);

    TRACE("%p, %p.\n", iface, writetime);

    if (!writetime)
        return E_INVALIDARG;

    return fontfile_stream_get_time(face->stream, writetime);
}

static DWRITE_LOCALITY WINAPI dwritefontface_reference_GetLocality(IDWriteFontFaceReference *iface)
{
    FIXME("%p.\n", iface);

    return DWRITE_LOCALITY_LOCAL;
}

static HRESULT WINAPI dwritefontface_reference_EnqueueFontDownloadRequest(IDWriteFontFaceReference *iface)
{
    TRACE("%p.\n", iface);

    return S_OK;
}

static HRESULT WINAPI dwritefontface_reference_EnqueueCharacterDownloadRequest(IDWriteFontFaceReference *iface,
        WCHAR const *chars, UINT32 count)
{
    TRACE("%p, %p, %u.\n", iface, chars, count);

    return S_OK;
}

static HRESULT WINAPI dwritefontface_reference_EnqueueGlyphDownloadRequest(IDWriteFontFaceReference *iface,
        UINT16 const *glyphs, UINT32 count)
{
    TRACE("%p, %p, %u.\n", iface, glyphs, count);

    return S_OK;
}

static HRESULT WINAPI dwritefontface_reference_EnqueueFileFragmentDownloadRequest(IDWriteFontFaceReference *iface,
        UINT64 offset, UINT64 size)
{
    TRACE("%p, 0x%s, 0x%s.\n", iface, wine_dbgstr_longlong(offset), wine_dbgstr_longlong(size));

    return S_OK;
}

static const IDWriteFontFaceReferenceVtbl dwritefontface_reference_vtbl =
{
    dwritefontface_reference_QueryInterface,
    dwritefontface_reference_AddRef,
    dwritefontface_reference_Release,
    dwritefontface_reference_CreateFontFace,
    dwritefontface_reference_CreateFontFaceWithSimulations,
    dwritefontface_reference_Equals,
    dwritefontface_reference_GetFontFaceIndex,
    dwritefontface_reference_GetSimulations,
    dwritefontface_reference_GetFontFile,
    dwritefontface_reference_GetLocalFileSize,
    dwritefontface_reference_GetFileSize,
    dwritefontface_reference_GetFileTime,
    dwritefontface_reference_GetLocality,
    dwritefontface_reference_EnqueueFontDownloadRequest,
    dwritefontface_reference_EnqueueCharacterDownloadRequest,
    dwritefontface_reference_EnqueueGlyphDownloadRequest,
    dwritefontface_reference_EnqueueFileFragmentDownloadRequest,
};

static HRESULT get_fontface_from_font(struct dwrite_font *font, IDWriteFontFace7 **fontface)
{
    struct dwrite_font_data *data = font->data;
    struct fontface_desc desc = {0};
    struct list *cached_list;
    HRESULT hr;

    *fontface = NULL;

    if (data->fontset_entry)
        return fontset_create_fontface(font->family->collection->factory, data->fontset_entry,
                font->family->data->system_alias, font->simulations, fontface);

    desc.system_alias = font->family->data->system_alias;
    desc.factory = font->family->collection->factory;
    desc.face_type = data->face_type;
    desc.file = data->file;
    desc.index = data->face_index;
    desc.simulations = font->simulations;
    desc.font_data = data;
    desc.reference_axis_values = data->axis;
    desc.reference_axis_value_count = ARRAY_SIZE(data->axis);

    hr = factory_get_cached_fontface(&desc, &cached_list, &IID_IDWriteFontFace4, (void **)fontface);
    if (hr == S_OK)
        return hr;

    if (FAILED(hr = get_filestream_from_file(data->file, &desc.stream)))
        return hr;

    hr = create_fontface(&desc, cached_list, fontface);

    IDWriteFontFileStream_Release(desc.stream);
    return hr;
}

static HRESULT WINAPI dwritefont_QueryInterface(IDWriteFont3 *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFont3) ||
        IsEqualIID(riid, &IID_IDWriteFont2) ||
        IsEqualIID(riid, &IID_IDWriteFont1) ||
        IsEqualIID(riid, &IID_IDWriteFont)  ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteFont3_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefont_AddRef(IDWriteFont3 *iface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);
    ULONG refcount = InterlockedIncrement(&font->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI dwritefont_Release(IDWriteFont3 *iface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);
    ULONG refcount = InterlockedDecrement(&font->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    if (!refcount)
    {
        IDWriteFontFamily2_Release(&font->family->IDWriteFontFamily2_iface);
        release_font_data(font->data);
        free(font);
    }

    return refcount;
}

static HRESULT WINAPI dwritefont_GetFontFamily(IDWriteFont3 *iface, IDWriteFontFamily **family)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %p.\n", iface, family);

    *family = (IDWriteFontFamily *)&font->family->IDWriteFontFamily2_iface;
    IDWriteFontFamily_AddRef(*family);
    return S_OK;
}

static DWRITE_FONT_WEIGHT WINAPI dwritefont_GetWeight(IDWriteFont3 *iface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p.\n", iface);

    if (font->simulations != font->data->simulations && (font->simulations & DWRITE_FONT_SIMULATIONS_BOLD) &&
            font->data->weight < DWRITE_FONT_WEIGHT_BOLD)
        return DWRITE_FONT_WEIGHT_BOLD;
    return font->data->weight;
}

static DWRITE_FONT_STRETCH WINAPI dwritefont_GetStretch(IDWriteFont3 *iface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p.\n", iface);

    return font->data->stretch;
}

static DWRITE_FONT_STYLE WINAPI dwritefont_GetStyle(IDWriteFont3 *iface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p.\n", iface);

    return font->style;
}

static BOOL WINAPI dwritefont_IsSymbolFont(IDWriteFont3 *iface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p.\n", iface);

    return !!(font->data->flags & FONT_IS_SYMBOL);
}

static HRESULT WINAPI dwritefont_GetFaceNames(IDWriteFont3 *iface, IDWriteLocalizedStrings **names)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %p.\n", iface, names);

    return clone_localizedstrings(font->data->names, names);
}

static HRESULT WINAPI dwritefont_GetInformationalStrings(IDWriteFont3 *iface,
    DWRITE_INFORMATIONAL_STRING_ID stringid, IDWriteLocalizedStrings **strings, BOOL *exists)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);
    struct dwrite_font_data *data = font->data;
    struct file_stream_desc stream_desc;

    TRACE("%p, %d, %p, %p.\n", iface, stringid, strings, exists);

    /* Stream will be created if necessary. */
    stream_desc.stream = NULL;
    stream_desc.face_index = data->face_index;
    stream_desc.face_type = data->face_type;
    return get_font_info_strings(&stream_desc, data->file, stringid, data->info_strings, strings, exists);
}

static DWRITE_FONT_SIMULATIONS WINAPI dwritefont_GetSimulations(IDWriteFont3 *iface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p.\n", iface);

    return font->simulations;
}

static void WINAPI dwritefont_GetMetrics(IDWriteFont3 *iface, DWRITE_FONT_METRICS *metrics)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %p.\n", iface, metrics);

    memcpy(metrics, &font->data->metrics, sizeof(*metrics));
}

static BOOL dwritefont_has_character(struct dwrite_font *font, UINT32 ch)
{
    UINT16 glyph;
    dwrite_cmap_init(&font->data->cmap, font->data->file, font->data->face_index, font->data->face_type);
    glyph = opentype_cmap_get_glyph(&font->data->cmap, ch);
    return glyph != 0;
}

static HRESULT WINAPI dwritefont_HasCharacter(IDWriteFont3 *iface, UINT32 ch, BOOL *exists)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %#x, %p.\n", iface, ch, exists);

    *exists = dwritefont_has_character(font, ch);

    return S_OK;
}

static HRESULT WINAPI dwritefont_CreateFontFace(IDWriteFont3 *iface, IDWriteFontFace **fontface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %p.\n", iface, fontface);

    return get_fontface_from_font(font, (IDWriteFontFace7 **)fontface);
}

static void WINAPI dwritefont1_GetMetrics(IDWriteFont3 *iface, DWRITE_FONT_METRICS1 *metrics)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %p.\n", iface, metrics);

    *metrics = font->data->metrics;
}

static void WINAPI dwritefont1_GetPanose(IDWriteFont3 *iface, DWRITE_PANOSE *panose)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %p.\n", iface, panose);

    *panose = font->data->panose;
}

static HRESULT WINAPI dwritefont1_GetUnicodeRanges(IDWriteFont3 *iface, UINT32 max_count, DWRITE_UNICODE_RANGE *ranges,
        UINT32 *count)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %u, %p, %p.\n", iface, max_count, ranges, count);

    *count = 0;
    if (max_count && !ranges)
        return E_INVALIDARG;

    dwrite_cmap_init(&font->data->cmap, font->data->file, font->data->face_index, font->data->face_type);
    return opentype_cmap_get_unicode_ranges(&font->data->cmap, max_count, ranges, count);
}

static BOOL WINAPI dwritefont1_IsMonospacedFont(IDWriteFont3 *iface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p.\n", iface);

    return !!(font->data->flags & FONT_IS_MONOSPACED);
}

static BOOL WINAPI dwritefont2_IsColorFont(IDWriteFont3 *iface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p.\n", iface);

    return !!(font->data->flags & FONT_IS_COLORED);
}

static HRESULT WINAPI dwritefont3_CreateFontFace(IDWriteFont3 *iface, IDWriteFontFace3 **fontface)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %p.\n", iface, fontface);

    return get_fontface_from_font(font, (IDWriteFontFace7 **)fontface);
}

static BOOL WINAPI dwritefont3_Equals(IDWriteFont3 *iface, IDWriteFont *other)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface), *other_font;

    TRACE("%p, %p.\n", iface, other);

    if (!(other_font = unsafe_impl_from_IDWriteFont(other)))
        return FALSE;

    return font->data->face_index == other_font->data->face_index
            && font->simulations == other_font->simulations
            && is_same_fontfile(font->data->file, other_font->data->file);
}

static HRESULT WINAPI dwritefont3_GetFontFaceReference(IDWriteFont3 *iface, IDWriteFontFaceReference **reference)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);
    const struct dwrite_fontset_entry *entry = font->data->fontset_entry;
    struct dwrite_fontfacereference *object;
    HRESULT hr;

    TRACE("%p, %p.\n", iface, reference);

    if (entry)
        hr = fontset_entry_create_reference(font->family->collection->factory, entry, font->simulations,
                (IDWriteFontFaceReference1 **)reference);
    else
        hr = IDWriteFactory7_CreateFontFaceReference(font->family->collection->factory, font->data->file,
                font->data->face_index, font->simulations, font->data->axis, ARRAY_SIZE(font->data->axis),
                (IDWriteFontFaceReference1 **)reference);
    if (FAILED(hr) || !font->family->data->system_alias)
        return hr;

    object = impl_from_IDWriteFontFaceReference1((IDWriteFontFaceReference1 *)*reference);
    object->system_alias = font->family->data->system_alias;
    IDWriteLocalizedStrings_AddRef(object->system_alias);
    return hr;
}

static BOOL WINAPI dwritefont3_HasCharacter(IDWriteFont3 *iface, UINT32 ch)
{
    struct dwrite_font *font = impl_from_IDWriteFont3(iface);

    TRACE("%p, %#x.\n", iface, ch);

    return dwritefont_has_character(font, ch);
}

static DWRITE_LOCALITY WINAPI dwritefont3_GetLocality(IDWriteFont3 *iface)
{
    FIXME("%p: stub.\n", iface);

    return DWRITE_LOCALITY_LOCAL;
}

static const IDWriteFont3Vtbl dwritefontvtbl = {
    dwritefont_QueryInterface,
    dwritefont_AddRef,
    dwritefont_Release,
    dwritefont_GetFontFamily,
    dwritefont_GetWeight,
    dwritefont_GetStretch,
    dwritefont_GetStyle,
    dwritefont_IsSymbolFont,
    dwritefont_GetFaceNames,
    dwritefont_GetInformationalStrings,
    dwritefont_GetSimulations,
    dwritefont_GetMetrics,
    dwritefont_HasCharacter,
    dwritefont_CreateFontFace,
    dwritefont1_GetMetrics,
    dwritefont1_GetPanose,
    dwritefont1_GetUnicodeRanges,
    dwritefont1_IsMonospacedFont,
    dwritefont2_IsColorFont,
    dwritefont3_CreateFontFace,
    dwritefont3_Equals,
    dwritefont3_GetFontFaceReference,
    dwritefont3_HasCharacter,
    dwritefont3_GetLocality
};

static struct dwrite_font *unsafe_impl_from_IDWriteFont(IDWriteFont *iface)
{
    if (!iface)
        return NULL;
    assert(iface->lpVtbl == (IDWriteFontVtbl*)&dwritefontvtbl);
    return CONTAINING_RECORD(iface, struct dwrite_font, IDWriteFont3_iface);
}

struct dwrite_fontface *unsafe_impl_from_IDWriteFontFace(IDWriteFontFace *iface)
{
    if (!iface)
        return NULL;
    assert(iface->lpVtbl == (IDWriteFontFaceVtbl*)&dwritefontfacevtbl);
    return CONTAINING_RECORD(iface, struct dwrite_fontface, IDWriteFontFace7_iface);
}

static struct dwrite_fontfacereference *unsafe_impl_from_IDWriteFontFaceReference(IDWriteFontFaceReference *iface)
{
    if (!iface)
        return NULL;
    if (iface->lpVtbl != (IDWriteFontFaceReferenceVtbl *)&fontfacereferencevtbl)
        return NULL;
    return CONTAINING_RECORD((IDWriteFontFaceReference1 *)iface, struct dwrite_fontfacereference,
            IDWriteFontFaceReference1_iface);
}

void get_logfont_from_font(IDWriteFont *iface, LOGFONTW *lf)
{
    struct dwrite_font *font = unsafe_impl_from_IDWriteFont(iface);
    *lf = font->data->lf;
}

void get_logfont_from_fontface(IDWriteFontFace *iface, LOGFONTW *lf)
{
    struct dwrite_fontface *fontface = unsafe_impl_from_IDWriteFontFace(iface);
    *lf = fontface->lf;
}

HRESULT get_fontsig_from_font(IDWriteFont *iface, FONTSIGNATURE *fontsig)
{
    struct dwrite_font *font = unsafe_impl_from_IDWriteFont(iface);
    *fontsig = font->data->fontsig;
    return S_OK;
}

HRESULT get_fontsig_from_fontface(IDWriteFontFace *iface, FONTSIGNATURE *fontsig)
{
    struct dwrite_fontface *fontface = unsafe_impl_from_IDWriteFontFace(iface);
    *fontsig = fontface->fontsig;
    return S_OK;
}

static HRESULT create_font_with_data(struct dwrite_fontfamily *family, struct dwrite_font_data *data,
        DWRITE_FONT_SIMULATIONS simulations, IDWriteFont3 **font)
{
    struct dwrite_font *object;

    *font = NULL;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->IDWriteFont3_iface.lpVtbl = &dwritefontvtbl;
    object->refcount = 1;
    object->family = family;
    IDWriteFontFamily2_AddRef(&family->IDWriteFontFamily2_iface);
    object->data = addref_font_data(data);
    object->simulations = simulations;
    object->style = simulations != data->simulations && (simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) ?
            DWRITE_FONT_STYLE_OBLIQUE : data->style;

    *font = &object->IDWriteFont3_iface;

    return S_OK;
}

static HRESULT create_font(struct dwrite_fontfamily *family, struct dwrite_font_data *data, IDWriteFont3 **font)
{
    return create_font_with_data(family, data, data->simulations, font);
}

IDWriteFontFile *get_fontfile_from_font(IDWriteFont *font_iface)
{
    struct dwrite_font *font = unsafe_impl_from_IDWriteFont(font_iface);
    IDWriteFontFile *file = NULL;

    if (font)
    {
        file = font->data->file;
        IDWriteFontFile_AddRef(file);
    }

    return file;
}

/* IDWriteFontList2 */
static HRESULT WINAPI dwritefontlist_QueryInterface(IDWriteFontList2 *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontList2) ||
        IsEqualIID(riid, &IID_IDWriteFontList1) ||
        IsEqualIID(riid, &IID_IDWriteFontList) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteFontList2_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefontlist_AddRef(IDWriteFontList2 *iface)
{
    struct dwrite_fontlist *fontlist = impl_from_IDWriteFontList2(iface);
    ULONG refcount = InterlockedIncrement(&fontlist->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI dwritefontlist_Release(IDWriteFontList2 *iface)
{
    struct dwrite_fontlist *fontlist = impl_from_IDWriteFontList2(iface);
    ULONG refcount = InterlockedDecrement(&fontlist->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        unsigned int i;

        if (fontlist->matches)
        {
            IDWriteFontSet4_Release(fontlist->matches);
            IDWriteFontCollection3_Release(&fontlist->collection->IDWriteFontCollection3_iface);
        }
        else
        {
            for (i = 0; i < fontlist->font_count; i++)
                release_font_data(fontlist->fonts[i]);
            free(fontlist->fonts);
        }
        if (fontlist->family)
            IDWriteFontFamily2_Release(&fontlist->family->IDWriteFontFamily2_iface);
        free(fontlist);
    }

    return refcount;
}

static HRESULT WINAPI dwritefontlist_GetFontCollection(IDWriteFontList2 *iface, IDWriteFontCollection **collection)
{
    struct dwrite_fontlist *fontlist = impl_from_IDWriteFontList2(iface);

    *collection = (IDWriteFontCollection *)&fontlist->collection->IDWriteFontCollection3_iface;
    IDWriteFontCollection_AddRef(*collection);
    return S_OK;
}

static UINT32 WINAPI dwritefontlist_GetFontCount(IDWriteFontList2 *iface)
{
    struct dwrite_fontlist *fontlist = impl_from_IDWriteFontList2(iface);

    TRACE("%p.\n", iface);

    return fontlist->font_count;
}

static HRESULT WINAPI dwritefontlist_GetFont(IDWriteFontList2 *iface, UINT32 index, IDWriteFont **font)
{
    struct dwrite_fontlist *fontlist = impl_from_IDWriteFontList2(iface);

    TRACE("%p, %u, %p.\n", iface, index, font);

    *font = NULL;

    if (fontlist->matches)
        return create_matched_font(fontlist, index, (IDWriteFont3 **)font);

    if (fontlist->font_count == 0)
        return S_FALSE;

    if (index >= fontlist->font_count)
        return E_FAIL;

    return create_font(fontlist->family, fontlist->fonts[index], (IDWriteFont3 **)font);
}

static DWRITE_LOCALITY WINAPI dwritefontlist1_GetFontLocality(IDWriteFontList2 *iface, UINT32 index)
{
    struct dwrite_fontlist *fontlist = impl_from_IDWriteFontList2(iface);
    if (fontlist->matches)
        return index < fontlist->font_count ? IDWriteFontSet4_GetFontLocality(fontlist->matches, index) :
                DWRITE_LOCALITY_REMOTE;


    TRACE("%p, %u.\n", iface, index);

    return index < fontlist->font_count ? DWRITE_LOCALITY_LOCAL : DWRITE_LOCALITY_REMOTE;
}

static HRESULT fontlist_get_font(const struct dwrite_fontlist *fontlist, unsigned int index,
        IDWriteFont3 **font)
{
    *font = NULL;

    if (fontlist->matches)
        return create_matched_font(fontlist, index, font);

    if (fontlist->font_count == 0)
        return S_FALSE;

    if (index >= fontlist->font_count)
        return E_FAIL;

    return create_font(fontlist->family, fontlist->fonts[index], font);
}

static HRESULT WINAPI dwritefontlist1_GetFont(IDWriteFontList2 *iface, UINT32 index, IDWriteFont3 **font)
{
    struct dwrite_fontlist *fontlist = impl_from_IDWriteFontList2(iface);

    TRACE("%p, %u, %p.\n", iface, index, font);

    return fontlist_get_font(fontlist, index, font);
}

static HRESULT WINAPI dwritefontlist1_GetFontFaceReference(IDWriteFontList2 *iface, UINT32 index,
    IDWriteFontFaceReference **reference)
{
    struct dwrite_fontlist *fontlist = impl_from_IDWriteFontList2(iface);
    IDWriteFont3 *font;
    HRESULT hr;

    TRACE("%p, %u, %p.\n", iface, index, reference);

    *reference = NULL;

    if (fontlist->matches)
        return index < fontlist->font_count ? IDWriteFontSet_GetFontFaceReference((IDWriteFontSet *)fontlist->matches,
                index, reference) : E_FAIL;

    if ((hr = fontlist_get_font(fontlist, index, &font)) == S_OK)
    {
        hr = IDWriteFont3_GetFontFaceReference(font, reference);
        IDWriteFont3_Release(font);
    }

    return hr;
}

static HRESULT WINAPI dwritefontlist2_GetFontSet(IDWriteFontList2 *iface, IDWriteFontSet1 **fontset)
{
    struct dwrite_fontlist *fontlist = impl_from_IDWriteFontList2(iface);

    TRACE("%p, %p.\n", iface, fontset);

    if (fontlist->matches)
        return IDWriteFontSet4_QueryInterface(fontlist->matches, &IID_IDWriteFontSet1, (void **)fontset);

    return fontset_create_from_font_data(fontlist->collection->factory, fontlist->fonts,
            fontlist->font_count, fontlist->collection->expiration, fontset);
}

static const IDWriteFontList2Vtbl dwritefontlistvtbl =
{
    dwritefontlist_QueryInterface,
    dwritefontlist_AddRef,
    dwritefontlist_Release,
    dwritefontlist_GetFontCollection,
    dwritefontlist_GetFontCount,
    dwritefontlist_GetFont,
    dwritefontlist1_GetFontLocality,
    dwritefontlist1_GetFont,
    dwritefontlist1_GetFontFaceReference,
    dwritefontlist2_GetFontSet,
};

static HRESULT create_fontlist_from_matches(struct dwrite_fontcollection *collection, struct dwrite_fontfamily *family,
        IDWriteFontSet4 *matches, IDWriteFontList2 **ret)
{
    struct dwrite_fontlist *list;

    if (!(list = calloc(1, sizeof(*list))))
        return E_OUTOFMEMORY;

    list->IDWriteFontList2_iface.lpVtbl = &dwritefontlistvtbl;
    list->refcount = 1;
    list->collection = collection;
    IDWriteFontCollection3_AddRef(&collection->IDWriteFontCollection3_iface);
    list->family = family;
    if (family)
        IDWriteFontFamily2_AddRef(&family->IDWriteFontFamily2_iface);
    list->matches = matches;
    IDWriteFontSet4_AddRef(matches);
    list->font_count = IDWriteFontSet4_GetFontCount(matches);
    *ret = &list->IDWriteFontList2_iface;
    return S_OK;
}

static HRESULT WINAPI dwritefontfamily_QueryInterface(IDWriteFontFamily2 *iface, REFIID riid, void **obj)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);

    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontFamily2) ||
        IsEqualIID(riid, &IID_IDWriteFontFamily1) ||
        IsEqualIID(riid, &IID_IDWriteFontFamily) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
    }
    else if (IsEqualIID(riid, &IID_IDWriteFontList2) ||
        IsEqualIID(riid, &IID_IDWriteFontList1) ||
        IsEqualIID(riid, &IID_IDWriteFontList))
    {
        *obj = &family->IDWriteFontList2_iface;
    }
    else
    {
        WARN("%s not implemented.\n", debugstr_guid(riid));
        *obj = NULL;
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*obj);
    return S_OK;
}

static ULONG WINAPI dwritefontfamily_AddRef(IDWriteFontFamily2 *iface)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);
    ULONG refcount = InterlockedIncrement(&family->refcount);

    TRACE("%p, %lu.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI dwritefontfamily_Release(IDWriteFontFamily2 *iface)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);
    ULONG refcount = InterlockedDecrement(&family->refcount);

    TRACE("%p, %lu.\n", iface, refcount);

    if (!refcount)
    {
        IDWriteFontCollection3_Release(&family->collection->IDWriteFontCollection3_iface);
        release_fontfamily_data(family->data);
        free(family);
    }

    return refcount;
}

static HRESULT WINAPI dwritefontfamily_GetFontCollection(IDWriteFontFamily2 *iface, IDWriteFontCollection **collection)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);

    TRACE("%p, %p.\n", iface, collection);

    *collection = (IDWriteFontCollection *)&family->collection->IDWriteFontCollection3_iface;
    IDWriteFontCollection_AddRef(*collection);
    return S_OK;
}

static UINT32 WINAPI dwritefontfamily_GetFontCount(IDWriteFontFamily2 *iface)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);

    TRACE("%p.\n", iface);

    return family->data->count;
}

static HRESULT WINAPI dwritefontfamily_GetFont(IDWriteFontFamily2 *iface, UINT32 index, IDWriteFont **font)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);

    TRACE("%p, %u, %p.\n", iface, index, font);

    *font = NULL;

    if (!family->data->count)
        return S_FALSE;

    if (index >= family->data->count)
        return E_INVALIDARG;

    return create_font(family, family->data->fonts[index], (IDWriteFont3 **)font);
}

static HRESULT WINAPI dwritefontfamily_GetFamilyNames(IDWriteFontFamily2 *iface, IDWriteLocalizedStrings **names)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);

    TRACE("%p, %p.\n", iface, names);

    return clone_localizedstrings(family->data->system_alias ? family->data->system_alias :
            family->data->familyname, names);
}

static BOOL is_better_font_match(const struct dwrite_font_propvec *next, const struct dwrite_font_propvec *cur,
    const struct dwrite_font_propvec *req)
{
    FLOAT cur_to_req = get_font_prop_vec_distance(cur, req);
    FLOAT next_to_req = get_font_prop_vec_distance(next, req);
    FLOAT cur_req_prod, next_req_prod;

    if (next_to_req < cur_to_req)
        return TRUE;

    if (next_to_req > cur_to_req)
        return FALSE;

    cur_req_prod = get_font_prop_vec_dotproduct(cur, req);
    next_req_prod = get_font_prop_vec_dotproduct(next, req);

    if (next_req_prod > cur_req_prod)
        return TRUE;

    if (next_req_prod < cur_req_prod)
        return FALSE;

    if (next->stretch > cur->stretch)
        return TRUE;
    if (next->stretch < cur->stretch)
        return FALSE;

    if (next->style > cur->style)
        return TRUE;
    if (next->style < cur->style)
        return FALSE;

    if (next->weight > cur->weight)
        return TRUE;
    if (next->weight < cur->weight)
        return FALSE;

    /* full match, no reason to prefer new variant */
    return FALSE;
}

static HRESULT WINAPI dwritefontfamily_GetFirstMatchingFont(IDWriteFontFamily2 *iface, DWRITE_FONT_WEIGHT weight,
        DWRITE_FONT_STRETCH stretch, DWRITE_FONT_STYLE style, IDWriteFont **font)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);
    struct dwrite_font_propvec req;
    size_t i, match;

    TRACE("%p, %d, %d, %d, %p.\n", iface, weight, stretch, style, font);

    if (!family->data->count)
    {
        *font = NULL;
        return DWRITE_E_NOFONT;
    }

    init_font_prop_vec(weight, stretch, style, &req);
    match = 0;

    for (i = 1; i < family->data->count; ++i)
    {
        if (is_better_font_match(&family->data->fonts[i]->propvec, &family->data->fonts[match]->propvec, &req))
            match = i;
    }

    return create_font(family, family->data->fonts[match], (IDWriteFont3 **)font);
}

typedef BOOL (*matching_filter_func)(const struct dwrite_font_data*);

static BOOL is_font_acceptable_for_normal(const struct dwrite_font_data *font)
{
    return font->style == DWRITE_FONT_STYLE_NORMAL || font->style == DWRITE_FONT_STYLE_ITALIC;
}

static BOOL is_font_acceptable_for_oblique_italic(const struct dwrite_font_data *font)
{
    return font->style == DWRITE_FONT_STYLE_OBLIQUE || font->style == DWRITE_FONT_STYLE_ITALIC;
}

static void matchingfonts_sort(struct dwrite_fontlist *fonts, const struct dwrite_font_propvec *req)
{
    UINT32 b = fonts->font_count - 1, j, t;

    while (1) {
        t = b;

        for (j = 0; j < b; j++) {
            if (is_better_font_match(&fonts->fonts[j+1]->propvec, &fonts->fonts[j]->propvec, req)) {
                struct dwrite_font_data *s = fonts->fonts[j];
                fonts->fonts[j] = fonts->fonts[j+1];
                fonts->fonts[j+1] = s;
                t = j;
            }
        }

        if (t == b)
            break;
        b = t;
    };
}

static HRESULT WINAPI dwritefontfamily_GetMatchingFonts(IDWriteFontFamily2 *iface, DWRITE_FONT_WEIGHT weight,
        DWRITE_FONT_STRETCH stretch, DWRITE_FONT_STYLE style, IDWriteFontList **ret)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);
    matching_filter_func func = NULL;
    struct dwrite_font_propvec req;
    struct dwrite_fontlist *fonts;
    size_t i;

    TRACE("%p, %d, %d, %d, %p.\n", iface, weight, stretch, style, ret);

    *ret = NULL;

    if (!(fonts = malloc(sizeof(*fonts))))
        return E_OUTOFMEMORY;

    /* Allocate as many as family has, not all of them will be necessary used. */
    if (!(fonts->fonts = calloc(family->data->count, sizeof(*fonts->fonts))))
    {
        free(fonts);
        return E_OUTOFMEMORY;
    }

    fonts->IDWriteFontList2_iface.lpVtbl = &dwritefontlistvtbl;
    fonts->refcount = 1;
    fonts->family = family;
    fonts->collection = family->collection;
    fonts->matches = NULL;
    IDWriteFontFamily2_AddRef(&family->IDWriteFontFamily2_iface);
    fonts->font_count = 0;

    /* Normal style accepts Normal or Italic, Oblique and Italic - both Oblique and Italic styles */
    if (style == DWRITE_FONT_STYLE_NORMAL) {
        if (family->data->has_normal_face || family->data->has_italic_face)
            func = is_font_acceptable_for_normal;
    }
    else /* requested oblique or italic */ {
        if (family->data->has_oblique_face || family->data->has_italic_face)
            func = is_font_acceptable_for_oblique_italic;
    }

    for (i = 0; i < family->data->count; ++i)
    {
        if (!func || func(family->data->fonts[i]))
        {
            fonts->fonts[fonts->font_count++] = addref_font_data(family->data->fonts[i]);
        }
    }

    /* now potential matches are sorted using same criteria GetFirstMatchingFont uses */
    init_font_prop_vec(weight, stretch, style, &req);
    matchingfonts_sort(fonts, &req);

    *ret = (IDWriteFontList *)&fonts->IDWriteFontList2_iface;
    return S_OK;
}

static DWRITE_LOCALITY WINAPI dwritefontfamily1_GetFontLocality(IDWriteFontFamily2 *iface, UINT32 index)
{
    FIXME("%p, %u.\n", iface, index);

    return DWRITE_LOCALITY_LOCAL;
}

static HRESULT WINAPI dwritefontfamily1_GetFont(IDWriteFontFamily2 *iface, UINT32 index, IDWriteFont3 **font)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);

    TRACE("%p, %u, %p.\n", iface, index, font);

    *font = NULL;

    if (!family->data->count)
        return S_FALSE;

    if (index >= family->data->count)
        return E_FAIL;

    return create_font(family, family->data->fonts[index], font);
}

static HRESULT WINAPI dwritefontfamily1_GetFontFaceReference(IDWriteFontFamily2 *iface, UINT32 index,
        IDWriteFontFaceReference **reference)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);
    const struct dwrite_font_data *font;
    struct dwrite_fontfacereference *object;
    HRESULT hr;

    TRACE("%p, %u, %p.\n", iface, index, reference);

    *reference = NULL;

    if (index >= family->data->count)
        return E_FAIL;

    font = family->data->fonts[index];
    if (font->fontset_entry)
        hr = fontset_entry_create_reference(family->collection->factory, font->fontset_entry, font->simulations,
                (IDWriteFontFaceReference1 **)reference);
    else
        hr = IDWriteFactory5_CreateFontFaceReference_((IDWriteFactory5 *)family->collection->factory,
                font->file, font->face_index, font->simulations, reference);
    if (FAILED(hr) || !family->data->system_alias)
        return hr;

    object = impl_from_IDWriteFontFaceReference1((IDWriteFontFaceReference1 *)*reference);
    object->system_alias = family->data->system_alias;
    IDWriteLocalizedStrings_AddRef(object->system_alias);
    return hr;
}

static HRESULT WINAPI dwritefontfamily2_GetMatchingFonts(IDWriteFontFamily2 *iface,
        DWRITE_FONT_AXIS_VALUE const *axis_values, UINT32 num_values, IDWriteFontList2 **fontlist)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);
    IDWriteFontSet4 *matches;
    IDWriteFontSet1 *source;
    HRESULT hr;

    TRACE("%p, %p, %u, %p.\n", iface, axis_values, num_values, fontlist);

    if (!fontlist)
        return E_INVALIDARG;
    *fontlist = NULL;
    if (num_values && !axis_values)
        return E_INVALIDARG;

    if (FAILED(hr = IDWriteFontFamily2_GetFontSet(iface, &source)))
        return hr;
    hr = fontset_match_axis_values(unsafe_impl_from_IDWriteFontSet((IDWriteFontSet *)source), NULL,
            axis_values, num_values, DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, TRUE, &matches);
    IDWriteFontSet1_Release(source);
    if (SUCCEEDED(hr))
    {
        hr = create_fontlist_from_matches(family->collection, family, matches, fontlist);
        IDWriteFontSet4_Release(matches);
    }
    return hr;
}

static HRESULT WINAPI dwritefontfamily2_GetFontSet(IDWriteFontFamily2 *iface, IDWriteFontSet1 **fontset)
{
    struct dwrite_fontfamily *family = impl_from_IDWriteFontFamily2(iface);

    TRACE("%p, %p.\n", iface, fontset);

    return fontset_create_from_font_data(family->collection->factory, family->data->fonts,
            family->data->count, family->collection->expiration, fontset);
}

static const IDWriteFontFamily2Vtbl fontfamilyvtbl =
{
    dwritefontfamily_QueryInterface,
    dwritefontfamily_AddRef,
    dwritefontfamily_Release,
    dwritefontfamily_GetFontCollection,
    dwritefontfamily_GetFontCount,
    dwritefontfamily_GetFont,
    dwritefontfamily_GetFamilyNames,
    dwritefontfamily_GetFirstMatchingFont,
    dwritefontfamily_GetMatchingFonts,
    dwritefontfamily1_GetFontLocality,
    dwritefontfamily1_GetFont,
    dwritefontfamily1_GetFontFaceReference,
    dwritefontfamily2_GetMatchingFonts,
    dwritefontfamily2_GetFontSet,
};

static HRESULT WINAPI dwritefontfamilylist_QueryInterface(IDWriteFontList2 *iface, REFIID riid, void **obj)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);
    return dwritefontfamily_QueryInterface(&family->IDWriteFontFamily2_iface, riid, obj);
}

static ULONG WINAPI dwritefontfamilylist_AddRef(IDWriteFontList2 *iface)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);
    return dwritefontfamily_AddRef(&family->IDWriteFontFamily2_iface);
}

static ULONG WINAPI dwritefontfamilylist_Release(IDWriteFontList2 *iface)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);
    return dwritefontfamily_Release(&family->IDWriteFontFamily2_iface);
}

static HRESULT WINAPI dwritefontfamilylist_GetFontCollection(IDWriteFontList2 *iface,
        IDWriteFontCollection **collection)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);
    return dwritefontfamily_GetFontCollection(&family->IDWriteFontFamily2_iface, collection);
}

static UINT32 WINAPI dwritefontfamilylist_GetFontCount(IDWriteFontList2 *iface)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);
    return dwritefontfamily_GetFontCount(&family->IDWriteFontFamily2_iface);
}

static HRESULT WINAPI dwritefontfamilylist_GetFont(IDWriteFontList2 *iface, UINT32 index, IDWriteFont **font)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);
    return dwritefontfamily_GetFont(&family->IDWriteFontFamily2_iface, index, font);
}

static DWRITE_LOCALITY WINAPI dwritefontfamilylist1_GetFontLocality(IDWriteFontList2 *iface, UINT32 index)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);
    return dwritefontfamily1_GetFontLocality(&family->IDWriteFontFamily2_iface, index);
}

static HRESULT WINAPI dwritefontfamilylist1_GetFont(IDWriteFontList2 *iface, UINT32 index, IDWriteFont3 **font)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);
    return dwritefontfamily1_GetFont(&family->IDWriteFontFamily2_iface, index, font);
}

static HRESULT WINAPI dwritefontfamilylist1_GetFontFaceReference(IDWriteFontList2 *iface, UINT32 index,
        IDWriteFontFaceReference **reference)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);
    return dwritefontfamily1_GetFontFaceReference(&family->IDWriteFontFamily2_iface, index, reference);
}

static HRESULT WINAPI dwritefontfamilylist2_GetFontSet(IDWriteFontList2 *iface, IDWriteFontSet1 **fontset)
{
    struct dwrite_fontfamily *family = impl_family_from_IDWriteFontList2(iface);

    TRACE("%p, %p.\n", iface, fontset);

    return fontset_create_from_font_data(family->collection->factory, family->data->fonts,
            family->data->count, family->collection->expiration, fontset);
}

static const IDWriteFontList2Vtbl fontfamilylistvtbl =
{
    dwritefontfamilylist_QueryInterface,
    dwritefontfamilylist_AddRef,
    dwritefontfamilylist_Release,
    dwritefontfamilylist_GetFontCollection,
    dwritefontfamilylist_GetFontCount,
    dwritefontfamilylist_GetFont,
    dwritefontfamilylist1_GetFontLocality,
    dwritefontfamilylist1_GetFont,
    dwritefontfamilylist1_GetFontFaceReference,
    dwritefontfamilylist2_GetFontSet,
};

static HRESULT create_fontfamily(struct dwrite_fontcollection *collection, UINT32 index,
        struct dwrite_fontfamily **family)
{
    struct dwrite_fontfamily *object;

    *family = NULL;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->IDWriteFontFamily2_iface.lpVtbl = &fontfamilyvtbl;
    object->IDWriteFontList2_iface.lpVtbl = &fontfamilylistvtbl;
    object->refcount = 1;
    object->collection = collection;
    IDWriteFontCollection3_AddRef(&collection->IDWriteFontCollection3_iface);
    object->data = collection->family_data[index];
    InterlockedIncrement(&object->data->refcount);

    *family = object;

    return S_OK;
}

static HRESULT WINAPI dwritefontcollection_QueryInterface(IDWriteFontCollection3 *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontCollection3) ||
        IsEqualIID(riid, &IID_IDWriteFontCollection2) ||
        IsEqualIID(riid, &IID_IDWriteFontCollection1) ||
        IsEqualIID(riid, &IID_IDWriteFontCollection) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteFontCollection3_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *obj = NULL;

    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefontcollection_AddRef(IDWriteFontCollection3 *iface)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);
    ULONG refcount = InterlockedIncrement(&collection->refcount);

    TRACE("%p, refcount %ld.\n", collection, refcount);

    return refcount;
}

static ULONG WINAPI dwritefontcollection_Release(IDWriteFontCollection3 *iface)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);
    IDWriteFactory7 *factory = collection->factory;
    ULONG refcount;
    size_t i;

    factory_lock(factory);
    refcount = InterlockedDecrement(&collection->refcount);
    if (!refcount)
        factory_detach_fontcollection(factory, iface);
    factory_unlock(factory);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    if (!refcount)
    {
#ifdef __LIBERNT__
        BOOL com_factory_ref = collection->com_factory_ref;
#endif

        for (i = 0; i < collection->count; ++i)
            release_fontfamily_data(collection->family_data[i]);
        for (i = 0; i < collection->set.count; ++i)
            release_fontset_entry(collection->set.entries[i]);
        free(collection->set.entries);
        free(collection->family_data);
        release_font_expiration(collection->expiration);
        free(collection);
#ifdef __LIBERNT__
        if (com_factory_ref)
            IDWriteFactory7_Release(factory);
        factory_internal_release(factory);
#else
        IDWriteFactory7_Release(factory);
#endif
    }

    return refcount;
}

static UINT32 WINAPI dwritefontcollection_GetFontFamilyCount(IDWriteFontCollection3 *iface)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);

    TRACE("%p.\n", iface);

    return collection->count;
}

static HRESULT WINAPI dwritefontcollection_GetFontFamily(IDWriteFontCollection3 *iface, UINT32 index,
        IDWriteFontFamily **ret)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);
    struct dwrite_fontfamily *family;
    HRESULT hr;

    TRACE("%p, %u, %p.\n", iface, index, ret);

    *ret = NULL;

    if (index >= collection->count)
        return E_FAIL;

    if (SUCCEEDED(hr = create_fontfamily(collection, index, &family)))
        *ret = (IDWriteFontFamily *)&family->IDWriteFontFamily2_iface;

    return hr;
}

static UINT32 collection_find_family(struct dwrite_fontcollection *collection, const WCHAR *name)
{
    size_t i;

    for (i = 0; i < collection->count; ++i)
    {
        IDWriteLocalizedStrings *family_name = collection->family_data[i]->familyname;
        UINT32 j, count = IDWriteLocalizedStrings_GetCount(family_name);
        HRESULT hr;

        for (j = 0; j < count; j++)
        {
            WCHAR buffer[255];
            hr = IDWriteLocalizedStrings_GetString(family_name, j, buffer, ARRAY_SIZE(buffer));
            if (SUCCEEDED(hr) && !wcsicmp(buffer, name))
                return i;
        }
    }

    return ~0u;
}

#ifdef __LIBERNT__
static const WCHAR *reactos_family_substitute(const WCHAR *name)
{
    static const struct { const WCHAR *from; const WCHAR *to; } map[] =
    {
        { L"Segoe UI", L"Selawik" },
        { L"Segoe UI Light", L"Selawik Light" },
        { L"Segoe UI Semilight", L"Selawik Semilight" },
        { L"Segoe UI Semibold", L"Selawik Semibold" },
        { L"Segoe UI Variable", L"Selawik" },
        { L"Segoe UI Variable Text", L"Selawik" },
        { L"Segoe UI Variable Display", L"Selawik" },
        { L"Segoe UI Variable Small", L"Selawik" },
        { L"Segoe Fluent Icons", L"Segoe MDL2 Assets" },
        { L"Segoe UI Symbol", L"Segoe MDL2 Assets" },
        { L"Calibri", L"Selawik" },
        { L"Cambria", L"Georgia" },
        { L"Consolas", L"Lucida Console" },
        { L"Cascadia Code", L"Lucida Console" },
        { L"Cascadia Mono", L"Lucida Console" },
    };
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(map); i++)
    {
        if (!wcsicmp(name, map[i].from)) return map[i].to;
    }
    return NULL;
}

static const struct dwrite_font_data *collection_family_get_regular(const struct dwrite_fontcollection *collection,
        UINT32 index)
{
    const struct dwrite_fontfamily_data *family;
    size_t i;

    assert(index < collection->count);

    family = collection->family_data[index];
    for (i = 0; i < family->count; i++)
    {
        const struct dwrite_font_data *font = family->fonts[i];

        if (font->weight == DWRITE_FONT_WEIGHT_NORMAL && font->style == DWRITE_FONT_STYLE_NORMAL &&
                font->stretch == DWRITE_FONT_STRETCH_NORMAL && font->simulations == DWRITE_FONT_SIMULATIONS_NONE)
            return font;
    }
    return NULL;
}

/* A family that lacks its regular face gives way to a substitute with the same metrics */
static BOOL collection_family_is_replaced(const struct dwrite_fontcollection *collection, UINT32 index,
        UINT32 substitute)
{
    const struct dwrite_font_data *regular, *font;

    if (index == ~0u)
        return TRUE;
    if (substitute == ~0u || collection_family_get_regular(collection, index) ||
            !(regular = collection_family_get_regular(collection, substitute)))
        return FALSE;

    assert(collection->family_data[index]->count > 0);
    font = collection->family_data[index]->fonts[0];
    return font->metrics.designUnitsPerEm == regular->metrics.designUnitsPerEm &&
            font->metrics.ascent == regular->metrics.ascent && font->metrics.descent == regular->metrics.descent &&
            font->metrics.lineGap == regular->metrics.lineGap;
}
#endif

static HRESULT WINAPI dwritefontcollection_FindFamilyName(IDWriteFontCollection3 *iface, const WCHAR *name,
        UINT32 *index, BOOL *exists)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);

    TRACE("%p, %s, %p, %p.\n", iface, debugstr_w(name), index, exists);

    *index = collection_find_family(collection, name);
#ifdef __LIBERNT__
    if (collection->com_factory_ref)
    {
        const WCHAR *name_to = reactos_family_substitute(name);
        UINT32 substitute = name_to ? collection_find_family(collection, name_to) : ~0u;

        if (collection_family_is_replaced(collection, *index, substitute))
            *index = substitute;
    }
#endif
    *exists = *index != ~0u;
    return S_OK;
}

static BOOL font_data_matches_face_axes(const struct dwrite_font_data *data, const struct dwrite_fontset_entry *face,
        const struct dwrite_var_axis *axes, unsigned int count)
{
    unsigned int i;

    for (i = 0; i < count; ++i)
    {
        float value;

        if (!axes[i].is_variation_axis)
            continue;
        value = data->fontset_entry ? fontset_entry_axis_value(data->fontset_entry, &axes[i]) : axes[i].default_value;
        if (value != fontset_entry_axis_value(face, &axes[i]))
            return FALSE;
    }
    return TRUE;
}

static HRESULT WINAPI dwritefontcollection_GetFontFromFontFace(IDWriteFontCollection3 *iface, IDWriteFontFace *face,
        IDWriteFont **font)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);
    struct dwrite_fontset_entry search = {0};
    struct dwrite_font_data *match = NULL;
    struct dwrite_var_axis *axes = NULL;
    struct dwrite_fontfamily *family;
    IDWriteFontFace7 *face5;
    unsigned int axis_count = 0;
    size_t i, j, family_index = 0;
    UINT32 count = 1;
    HRESULT hr;

    TRACE("%p, %p, %p.\n", iface, face, font);

    *font = NULL;

    if (!face)
        return E_INVALIDARG;
    if (FAILED(hr = IDWriteFontFace_GetFiles(face, &count, &search.file)))
        return hr;

    search.face_type = IDWriteFontFace_GetType(face);
    search.face_index = IDWriteFontFace_GetIndex(face);
    search.simulations = IDWriteFontFace_GetSimulations(face);

    if (SUCCEEDED(IDWriteFontFace_QueryInterface(face, &IID_IDWriteFontFace5, (void **)&face5)))
    {
        if (IDWriteFontFace7_HasVariations(face5) &&
                SUCCEEDED(hr = fontset_get_file_axes(&search, &axes, &axis_count)))
        {
            search.axis_value_count = IDWriteFontFace7_GetFontAxisValueCount(face5);
            if (search.axis_value_count)
            {
                if (!(search.axis_values = calloc(search.axis_value_count, sizeof(*search.axis_values))))
                    hr = E_OUTOFMEMORY;
                else
                    hr = IDWriteFontFace7_GetFontAxisValues(face5, search.axis_values, search.axis_value_count);
            }
        }
        IDWriteFontFace7_Release(face5);
        if (FAILED(hr))
            goto done;
    }

    for (i = 0; i < collection->count; ++i)
    {
        struct dwrite_fontfamily_data *family_data = collection->family_data[i];

        for (j = 0; j < family_data->count; ++j)
        {
            struct dwrite_font_data *data = family_data->fonts[j];

            if (search.face_index != data->face_index || !is_same_fontfile(search.file, data->file) ||
                    !font_data_matches_face_axes(data, &search, axes, axis_count))
                continue;
            if (!match || (!data->simulations && match->simulations) || data->simulations == search.simulations)
            {
                match = data;
                family_index = i;
            }
            if (data->simulations == search.simulations)
                goto found;
        }
    }

found:
    hr = DWRITE_E_NOFONT;
    if (match && SUCCEEDED(hr = create_fontfamily(collection, family_index, &family)))
    {
        hr = create_font_with_data(family, match, search.simulations, (IDWriteFont3 **)font);
        IDWriteFontFamily2_Release(&family->IDWriteFontFamily2_iface);
    }

done:
    free(axes);
    free(search.axis_values);
    IDWriteFontFile_Release(search.file);
    return hr;
}

static HRESULT fontset_create_from_font_collection(struct dwrite_fontcollection *collection, IDWriteFontSet1 **fontset)
{
    struct dwrite_font_data **fonts;
    size_t count = 0, i, j, k = 0;
    HRESULT hr;

    *fontset = NULL;

    /* TODO: create a set for EUDC collection to have a single path for all collection types */

    if (collection->set.count)
    {
        hr = fontset_create_from_set(collection->factory, collection->set.entries,
                collection->set.count, FALSE, collection->expiration, (IDWriteFontSet **)fontset);
#ifdef __LIBERNT__
        if (SUCCEEDED(hr))
            fontset_use_internal_factory_ref(*fontset);
#endif
        return hr;
    }

    for (i = 0; i < collection->count; ++i)
        count += collection->family_data[i]->count;

    if (!(fonts = calloc(count, sizeof(*fonts))))
        return E_OUTOFMEMORY;

    for (i = 0; i < collection->count; ++i)
        for (j = 0; j < collection->family_data[i]->count; ++j)
            fonts[k++] = collection->family_data[i]->fonts[j];

    hr = fontset_create_from_font_data(collection->factory, fonts, count, collection->expiration, fontset);
#ifdef __LIBERNT__
    if (SUCCEEDED(hr))
        fontset_use_internal_factory_ref(*fontset);
#endif

    free(fonts);

    return hr;
}

static HRESULT WINAPI dwritefontcollection1_GetFontSet(IDWriteFontCollection3 *iface, IDWriteFontSet **fontset)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);

    TRACE("%p, %p.\n", iface, fontset);

    return fontset_create_from_font_collection(collection, (IDWriteFontSet1 **)fontset);
}

static HRESULT WINAPI dwritefontcollection1_GetFontFamily(IDWriteFontCollection3 *iface, UINT32 index,
        IDWriteFontFamily1 **ret)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);
    struct dwrite_fontfamily *family;
    HRESULT hr;

    TRACE("%p, %u, %p.\n", iface, index, ret);

    *ret = NULL;

    if (index >= collection->count)
        return E_FAIL;

    if (SUCCEEDED(hr = create_fontfamily(collection, index, &family)))
        *ret = (IDWriteFontFamily1 *)&family->IDWriteFontFamily2_iface;

    return hr;
}

static HRESULT WINAPI dwritefontcollection2_GetFontFamily(IDWriteFontCollection3 *iface,
        UINT32 index, IDWriteFontFamily2 **ret)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);
    struct dwrite_fontfamily *family;
    HRESULT hr;

    TRACE("%p, %u, %p.\n", iface, index, ret);

    *ret = NULL;

    if (index >= collection->count)
        return E_FAIL;

    if (SUCCEEDED(hr = create_fontfamily(collection, index, &family)))
        *ret = &family->IDWriteFontFamily2_iface;

    return hr;
}

static HRESULT WINAPI dwritefontcollection2_GetMatchingFonts(IDWriteFontCollection3 *iface,
        const WCHAR *familyname, DWRITE_FONT_AXIS_VALUE const *axis_values, UINT32 num_values,
        IDWriteFontList2 **fontlist)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);
    IDWriteFontSet4 *matches;
    IDWriteFontSet1 *source;
    HRESULT hr;

    TRACE("%p, %s, %p, %u, %p.\n", iface, debugstr_w(familyname), axis_values, num_values, fontlist);

    if (!fontlist)
        return E_INVALIDARG;
    *fontlist = NULL;
    if (!familyname || (num_values && !axis_values))
        return E_INVALIDARG;

    if (FAILED(hr = fontset_create_from_font_collection(collection, &source)))
        return hr;
    hr = IDWriteFontSet4_GetMatchingFonts((IDWriteFontSet4 *)source, familyname, axis_values, num_values,
            DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, &matches);
    IDWriteFontSet1_Release(source);
    if (FAILED(hr))
        return hr;

    if (!IDWriteFontSet4_GetFontCount(matches))
    {
        UINT32 index;
        BOOL exists;

        dwritefontcollection_FindFamilyName(iface, familyname, &index, &exists);
        if (exists)
        {
            struct dwrite_fontfamily *family;

            IDWriteFontSet4_Release(matches);
            if (FAILED(hr = create_fontfamily(collection, index, &family)))
                return hr;
            hr = IDWriteFontFamily2_GetMatchingFonts(&family->IDWriteFontFamily2_iface, axis_values, num_values,
                    fontlist);
            IDWriteFontFamily2_Release(&family->IDWriteFontFamily2_iface);
            return hr;
        }
    }
    hr = create_fontlist_from_matches(collection, NULL, matches, fontlist);
    IDWriteFontSet4_Release(matches);
    return hr;
}

static DWRITE_FONT_FAMILY_MODEL WINAPI dwritefontcollection2_GetFontFamilyModel(IDWriteFontCollection3 *iface)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);

    TRACE("%p.\n", iface);

    return collection->family_model;
}

static HRESULT WINAPI dwritefontcollection2_GetFontSet(IDWriteFontCollection3 *iface, IDWriteFontSet1 **fontset)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);

    TRACE("%p, %p.\n", iface, fontset);

    return fontset_create_from_font_collection(collection, fontset);
}

static HANDLE WINAPI dwritefontcollection3_GetExpirationEvent(IDWriteFontCollection3 *iface)
{
    struct dwrite_fontcollection *collection = impl_from_IDWriteFontCollection3(iface);

    TRACE("%p.\n", iface);

    return collection->expiration ? collection->expiration->event : NULL;
}

static const IDWriteFontCollection3Vtbl fontcollectionvtbl =
{
    dwritefontcollection_QueryInterface,
    dwritefontcollection_AddRef,
    dwritefontcollection_Release,
    dwritefontcollection_GetFontFamilyCount,
    dwritefontcollection_GetFontFamily,
    dwritefontcollection_FindFamilyName,
    dwritefontcollection_GetFontFromFontFace,
    dwritefontcollection1_GetFontSet,
    dwritefontcollection1_GetFontFamily,
    dwritefontcollection2_GetFontFamily,
    dwritefontcollection2_GetMatchingFonts,
    dwritefontcollection2_GetFontFamilyModel,
    dwritefontcollection2_GetFontSet,
    dwritefontcollection3_GetExpirationEvent,
};

static HRESULT fontfamily_add_font(struct dwrite_fontfamily_data *family_data, struct dwrite_font_data *font_data)
{
    if (!dwrite_array_reserve((void **)&family_data->fonts, &family_data->size, family_data->count + 1,
            sizeof(*family_data->fonts)))
    {
        return E_OUTOFMEMORY;
    }

    family_data->fonts[family_data->count++] = font_data;
    if (font_data->style == DWRITE_FONT_STYLE_NORMAL)
        family_data->has_normal_face = 1;
    else if (font_data->style == DWRITE_FONT_STYLE_OBLIQUE)
        family_data->has_oblique_face = 1;
    else
        family_data->has_italic_face = 1;
    return S_OK;
}

static HRESULT fontcollection_add_family(struct dwrite_fontcollection *collection,
        struct dwrite_fontfamily_data *family)
{
    if (!dwrite_array_reserve((void **)&collection->family_data, &collection->size, collection->count + 1,
            sizeof(*collection->family_data)))
    {
        return E_OUTOFMEMORY;
    }

    collection->family_data[collection->count++] = family;
    return S_OK;
}

static void init_font_collection(struct dwrite_fontcollection *collection, IDWriteFactory7 *factory,
        DWRITE_FONT_FAMILY_MODEL family_model)
{
    collection->IDWriteFontCollection3_iface.lpVtbl = &fontcollectionvtbl;
    collection->refcount = 1;
    collection->factory = factory;
#ifdef __LIBERNT__
    factory_internal_addref(collection->factory);
#else
    IDWriteFactory7_AddRef(collection->factory);
#endif
    collection->family_model = family_model;
}

HRESULT get_filestream_from_file(IDWriteFontFile *file, IDWriteFontFileStream **stream)
{
    IDWriteFontFileLoader *loader;
    const void *key;
    UINT32 key_size;
    HRESULT hr;

    *stream = NULL;

    hr = IDWriteFontFile_GetReferenceKey(file, &key, &key_size);
    if (FAILED(hr))
        return hr;

    hr = IDWriteFontFile_GetLoader(file, &loader);
    if (FAILED(hr))
        return hr;

    hr = IDWriteFontFileLoader_CreateStreamFromKey(loader, key, key_size, stream);
    IDWriteFontFileLoader_Release(loader);
    if (FAILED(hr))
        return hr;

    return hr;
}

static void fontstrings_get_en_string(IDWriteLocalizedStrings *strings, WCHAR *buffer, UINT32 size)
{
    BOOL exists = FALSE;
    UINT32 index;
    HRESULT hr;

    buffer[0] = 0;
    hr = IDWriteLocalizedStrings_FindLocaleName(strings, L"en-us", &index, &exists);
    if (FAILED(hr) || !exists)
        return;

    IDWriteLocalizedStrings_GetString(strings, index, buffer, size);
}

static int trim_spaces(WCHAR *in, WCHAR *ret)
{
    int len;

    while (iswspace(*in))
        in++;

    ret[0] = 0;
    if (!(len = wcslen(in)))
        return 0;

    while (iswspace(in[len-1]))
        len--;

    memcpy(ret, in, len*sizeof(WCHAR));
    ret[len] = 0;

    return len;
}

struct name_token {
    struct list entry;
    const WCHAR *ptr;
    INT len;     /* token length */
    INT fulllen; /* full length including following separators */
};

static inline BOOL is_name_separator_char(WCHAR ch)
{
    return ch == ' ' || ch == '.' || ch == '-' || ch == '_';
}

struct name_pattern {
    const WCHAR *part1; /* NULL indicates end of list */
    const WCHAR *part2; /* optional, if not NULL should point to non-empty string */
};

static BOOL match_pattern_list(struct list *tokens, const struct name_pattern *patterns, struct name_token *match)
{
    const struct name_pattern *pattern;
    struct name_token *token;
    int i = 0;

    while ((pattern = &patterns[i++])->part1)
    {
        int len_part1 = wcslen(pattern->part1);
        int len_part2 = pattern->part2 ? wcslen(pattern->part2) : 0;

        LIST_FOR_EACH_ENTRY(token, tokens, struct name_token, entry)
        {
            if (!len_part2)
            {
                /* simple case with single part pattern */
                if (token->len != len_part1)
                    continue;

                if (!wcsnicmp(token->ptr, pattern->part1, len_part1))
                {
                    if (match) *match = *token;
                    list_remove(&token->entry);
                    free(token);
                    return TRUE;
                }
            }
            else
            {
                struct name_token *next_token;
                struct list *next_entry;

                /* pattern parts are stored in reading order, tokens list is reversed */
                if (token->len < len_part2)
                    continue;

                /* it's possible to have combined string as a token, like ExtraCondensed */
                if (token->len == len_part1 + len_part2)
                {
                    if (wcsnicmp(token->ptr, pattern->part1, len_part1))
                        continue;

                    if (wcsnicmp(&token->ptr[len_part1], pattern->part2, len_part2))
                        continue;

                    /* combined string match */
                    if (match) *match = *token;
                    list_remove(&token->entry);
                    free(token);
                    return TRUE;
                }

                /* now it's only possible to have two tokens matched to respective pattern parts */
                if (token->len != len_part2)
                    continue;

                next_entry = list_next(tokens, &token->entry);
                if (next_entry) {
                    next_token = LIST_ENTRY(next_entry, struct name_token, entry);
                    if (next_token->len != len_part1)
                        continue;

                    if (wcsnicmp(token->ptr, pattern->part2, len_part2))
                        continue;

                    if (wcsnicmp(next_token->ptr, pattern->part1, len_part1))
                        continue;

                    /* both parts matched, remove tokens */
                    if (match) {
                        match->ptr = next_token->ptr;
                        match->len = (token->ptr - next_token->ptr) + token->len;
                    }
                    list_remove(&token->entry);
                    list_remove(&next_token->entry);
                    free(next_token);
                    free(token);
                    return TRUE;
                }
            }
        }
    }

    if (match) {
        match->ptr = NULL;
        match->len = 0;
    }
    return FALSE;
}

static DWRITE_FONT_STYLE font_extract_style(struct list *tokens, DWRITE_FONT_STYLE style, struct name_token *match)
{
    static const struct name_pattern italic_patterns[] =
    {
        { L"ita" },
        { L"ital" },
        { L"italic" },
        { L"cursive" },
        { L"kursiv" },
        { NULL }
    };

    static const struct name_pattern oblique_patterns[] =
    {
        { L"inclined" },
        { L"oblique" },
        { L"backslanted" },
        { L"backslant" },
        { L"slanted" },
        { NULL }
    };

    /* italic patterns first */
    if (match_pattern_list(tokens, italic_patterns, match))
        return DWRITE_FONT_STYLE_ITALIC;

    /* oblique patterns */
    if (match_pattern_list(tokens, oblique_patterns, match))
        return DWRITE_FONT_STYLE_OBLIQUE;

    return style;
}

static DWRITE_FONT_STRETCH font_extract_stretch(struct list *tokens, DWRITE_FONT_STRETCH stretch,
    struct name_token *match)
{
    static const struct name_pattern ultracondensed_patterns[] =
    {
        { L"extra", L"compressed" },
        { L"ext", L"compressed" },
        { L"ultra", L"compressed" },
        { L"ultra", L"condensed" },
        { L"ultra", L"cond" },
        { NULL }
    };

    static const struct name_pattern extracondensed_patterns[] =
    {
        { L"compressed" },
        { L"extra", L"condensed" },
        { L"ext", L"condensed" },
        { L"extra", L"cond" },
        { L"ext", L"cond" },
        { NULL }
    };

    static const struct name_pattern semicondensed_patterns[] =
    {
        { L"narrow" },
        { L"compact" },
        { L"semi", L"condensed" },
        { L"semi", L"cond" },
        { NULL }
    };

    static const struct name_pattern semiexpanded_patterns[] =
    {
        { L"wide" },
        { L"semi", L"expanded" },
        { L"semi", L"extended" },
        { NULL }
    };

    static const struct name_pattern extraexpanded_patterns[] =
    {
        { L"extra", L"expanded" },
        { L"ext", L"expanded" },
        { L"extra", L"extended" },
        { L"ext", L"extended" },
        { NULL }
    };

    static const struct name_pattern ultraexpanded_patterns[] =
    {
        { L"ultra", L"expanded" },
        { L"ultra", L"extended" },
        { NULL }
    };

    static const struct name_pattern condensed_patterns[] =
    {
        { L"condensed" },
        { L"cond" },
        { NULL }
    };

    static const struct name_pattern expanded_patterns[] =
    {
        { L"expanded" },
        { L"extended" },
        { NULL }
    };

    if (match_pattern_list(tokens, ultracondensed_patterns, match))
        return DWRITE_FONT_STRETCH_ULTRA_CONDENSED;

    if (match_pattern_list(tokens, extracondensed_patterns, match))
        return DWRITE_FONT_STRETCH_EXTRA_CONDENSED;

    if (match_pattern_list(tokens, semicondensed_patterns, match))
        return DWRITE_FONT_STRETCH_SEMI_CONDENSED;

    if (match_pattern_list(tokens, semiexpanded_patterns, match))
        return DWRITE_FONT_STRETCH_SEMI_EXPANDED;

    if (match_pattern_list(tokens, extraexpanded_patterns, match))
        return DWRITE_FONT_STRETCH_EXTRA_EXPANDED;

    if (match_pattern_list(tokens, ultraexpanded_patterns, match))
        return DWRITE_FONT_STRETCH_ULTRA_EXPANDED;

    if (match_pattern_list(tokens, condensed_patterns, match))
        return DWRITE_FONT_STRETCH_CONDENSED;

    if (match_pattern_list(tokens, expanded_patterns, match))
        return DWRITE_FONT_STRETCH_EXPANDED;

    return stretch;
}

static DWRITE_FONT_WEIGHT font_extract_weight(struct list *tokens, DWRITE_FONT_WEIGHT weight,
    struct name_token *match)
{
    static const struct name_pattern thin_patterns[] =
    {
        { L"extra", L"thin" },
        { L"ext", L"thin" },
        { L"ultra", L"thin" },
        { NULL }
    };

    static const struct name_pattern extralight_patterns[] =
    {
        { L"extra", L"light" },
        { L"ext", L"light" },
        { L"ultra", L"light" },
        { NULL }
    };

    static const struct name_pattern semilight_patterns[] =
    {
        { L"semi", L"light" },
        { NULL }
    };

    static const struct name_pattern demibold_patterns[] =
    {
        { L"semi", L"bold" },
        { L"demi", L"bold" },
        { NULL }
    };

    static const struct name_pattern extrabold_patterns[] =
    {
        { L"extra", L"bold" },
        { L"ext", L"bold" },
        { L"ultra", L"bold" },
        { NULL }
    };

    static const struct name_pattern extrablack_patterns[] =
    {
        { L"extra", L"black" },
        { L"ext", L"black" },
        { L"ultra", L"black" },
        { NULL }
    };

    static const struct name_pattern bold_patterns[] =
    {
        { L"bold" },
        { NULL }
    };

    static const struct name_pattern thin2_patterns[] =
    {
        { L"thin" },
        { NULL }
    };

    static const struct name_pattern light_patterns[] =
    {
        { L"light" },
        { NULL }
    };

    static const struct name_pattern medium_patterns[] =
    {
        { L"medium" },
        { NULL }
    };

    static const struct name_pattern black_patterns[] =
    {
        { L"black" },
        { L"heavy" },
        { L"nord" },
        { NULL }
    };

    static const struct name_pattern demibold2_patterns[] =
    {
        { L"demi" },
        { NULL }
    };

    static const struct name_pattern extrabold2_patterns[] =
    {
        { L"ultra" },
        { NULL }
    };

    /* FIXME: allow optional 'face' suffix, separated or not. It's removed together with
       matching pattern. */

    if (match_pattern_list(tokens, thin_patterns, match))
        return DWRITE_FONT_WEIGHT_THIN;

    if (match_pattern_list(tokens, extralight_patterns, match))
        return DWRITE_FONT_WEIGHT_EXTRA_LIGHT;

    if (match_pattern_list(tokens, semilight_patterns, match))
        return DWRITE_FONT_WEIGHT_SEMI_LIGHT;

    if (match_pattern_list(tokens, demibold_patterns, match))
        return DWRITE_FONT_WEIGHT_DEMI_BOLD;

    if (match_pattern_list(tokens, extrabold_patterns, match))
        return DWRITE_FONT_WEIGHT_EXTRA_BOLD;

    if (match_pattern_list(tokens, extrablack_patterns, match))
        return DWRITE_FONT_WEIGHT_EXTRA_BLACK;

    if (match_pattern_list(tokens, bold_patterns, match))
        return DWRITE_FONT_WEIGHT_BOLD;

    if (match_pattern_list(tokens, thin2_patterns, match))
        return DWRITE_FONT_WEIGHT_THIN;

    if (match_pattern_list(tokens, light_patterns, match))
        return DWRITE_FONT_WEIGHT_LIGHT;

    if (match_pattern_list(tokens, medium_patterns, match))
        return DWRITE_FONT_WEIGHT_MEDIUM;

    if (match_pattern_list(tokens, black_patterns, match))
        return DWRITE_FONT_WEIGHT_BLACK;

    if (match_pattern_list(tokens, black_patterns, match))
        return DWRITE_FONT_WEIGHT_BLACK;

    if (match_pattern_list(tokens, demibold2_patterns, match))
        return DWRITE_FONT_WEIGHT_DEMI_BOLD;

    if (match_pattern_list(tokens, extrabold2_patterns, match))
        return DWRITE_FONT_WEIGHT_EXTRA_BOLD;

    /* FIXME: use abbreviated names to extract weight */

    return weight;
}

struct knownweight_entry
{
    const WCHAR *nameW;
    DWRITE_FONT_WEIGHT weight;
};

static int __cdecl compare_knownweights(const void *a, const void* b)
{
    DWRITE_FONT_WEIGHT target = *(DWRITE_FONT_WEIGHT*)a;
    const struct knownweight_entry *entry = (struct knownweight_entry*)b;
    int ret = 0;

    if (target > entry->weight)
        ret = 1;
    else if (target < entry->weight)
        ret = -1;

    return ret;
}

static BOOL is_known_weight_value(DWRITE_FONT_WEIGHT weight, WCHAR *nameW)
{
    static const struct knownweight_entry knownweights[] =
    {
        { L"Thin",        DWRITE_FONT_WEIGHT_THIN },
        { L"Extra Light", DWRITE_FONT_WEIGHT_EXTRA_LIGHT },
        { L"Light",       DWRITE_FONT_WEIGHT_LIGHT },
        { L"Semi Light",  DWRITE_FONT_WEIGHT_SEMI_LIGHT },
        { L"Medium",      DWRITE_FONT_WEIGHT_MEDIUM },
        { L"Demi Bold",   DWRITE_FONT_WEIGHT_DEMI_BOLD },
        { L"Bold",        DWRITE_FONT_WEIGHT_BOLD },
        { L"Extra Bold",  DWRITE_FONT_WEIGHT_EXTRA_BOLD },
        { L"Black",       DWRITE_FONT_WEIGHT_BLACK },
        { L"Extra Black", DWRITE_FONT_WEIGHT_EXTRA_BLACK }
    };
    const struct knownweight_entry *ptr;

    ptr = bsearch(&weight, knownweights, ARRAY_SIZE(knownweights), sizeof(*knownweights),
        compare_knownweights);
    if (!ptr) {
        nameW[0] = 0;
        return FALSE;
    }

    wcscpy(nameW, ptr->nameW);
    return TRUE;
}

static inline void font_name_token_to_str(const struct name_token *name, WCHAR *strW)
{
    memcpy(strW, name->ptr, name->len * sizeof(WCHAR));
    strW[name->len] = 0;
}

/* Modifies facenameW string, and returns pointer to regular term that was removed */
static const WCHAR *facename_remove_regular_term(WCHAR *facenameW, INT len)
{
    static const WCHAR *regular_patterns[] =
    {
        L"Book",
        L"Normal",
        L"Regular",
        L"Roman",
        L"Upright",
        NULL
    };

    const WCHAR *regular_ptr = NULL, *ptr;
    int i = 0;

    if (len == -1)
        len = wcslen(facenameW);

    /* remove rightmost regular variant from face name */
    while (!regular_ptr && (ptr = regular_patterns[i++]))
    {
        int pattern_len = wcslen(ptr);
        WCHAR *src;

        if (pattern_len > len)
            continue;

        src = facenameW + len - pattern_len;
        while (src >= facenameW)
        {
            if (!wcsnicmp(src, ptr, pattern_len))
            {
                memmove(src, src + pattern_len, (len - pattern_len - (src - facenameW) + 1)*sizeof(WCHAR));
                len = wcslen(facenameW);
                regular_ptr = ptr;
                break;
            }
            else
                src--;
        }
    }

    return regular_ptr;
}

static void fontname_tokenize(struct list *tokens, const WCHAR *nameW)
{
    const WCHAR *ptr;

    list_init(tokens);
    ptr = nameW;

    while (*ptr)
    {
        struct name_token *token = malloc(sizeof(*token));
#ifdef __LIBERNT__
        if (!token)
            RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, NULL);
#endif
        token->ptr = ptr;
        token->len = 0;
        token->fulllen = 0;

        while (*ptr && !is_name_separator_char(*ptr)) {
            token->len++;
            token->fulllen++;
            ptr++;
        }

        /* skip separators */
        while (is_name_separator_char(*ptr)) {
            token->fulllen++;
            ptr++;
        }

        list_add_head(tokens, &token->entry);
    }
}

static void fontname_tokens_to_str(struct list *tokens, WCHAR *nameW)
{
    struct name_token *token, *token2;
    LIST_FOR_EACH_ENTRY_SAFE_REV(token, token2, tokens, struct name_token, entry) {
        int len;

        list_remove(&token->entry);

        /* don't include last separator */
        len = list_empty(tokens) ? token->len : token->fulllen;
        memcpy(nameW, token->ptr, len * sizeof(WCHAR));
        nameW += len;

        free(token);
    }
    *nameW = 0;
}

static BOOL font_apply_differentiation_rules(struct dwrite_font_data *font, WCHAR *familyW, WCHAR *faceW)
{
    struct name_token stretch_name, weight_name, style_name;
    WCHAR familynameW[512], facenameW[255], finalW[512];
    WCHAR weightW[512], stretchW[512], styleW[512];
    const WCHAR *regular_ptr = NULL;
    DWRITE_FONT_STRETCH stretch;
    DWRITE_FONT_WEIGHT weight;
    struct list tokens;
    int len;

    /* remove leading and trailing spaces from family and face name */
    trim_spaces(familyW, familynameW);
    len = trim_spaces(faceW, facenameW);

    /* remove rightmost regular variant from face name */
    regular_ptr = facename_remove_regular_term(facenameW, len);

    /* append face name to family name, FIXME check if face name is a substring of family name */
    if (*facenameW)
    {
        wcscat(familynameW, L" ");
        wcscat(familynameW, facenameW);
    }

    /* tokenize with " .-_" */
    fontname_tokenize(&tokens, familynameW);

    /* extract and resolve style */
    font->style = font_extract_style(&tokens, font->style, &style_name);

    /* extract stretch */
    stretch = font_extract_stretch(&tokens, font->stretch, &stretch_name);

    /* extract weight */
    weight = font_extract_weight(&tokens, font->weight, &weight_name);

    /* resolve weight */
    if (weight != font->weight)
    {
        if (!(weight < DWRITE_FONT_WEIGHT_NORMAL && font->weight < DWRITE_FONT_WEIGHT_NORMAL) &&
            !(weight > DWRITE_FONT_WEIGHT_MEDIUM && font->weight > DWRITE_FONT_WEIGHT_MEDIUM) &&
            !((weight == DWRITE_FONT_WEIGHT_NORMAL && font->weight == DWRITE_FONT_WEIGHT_MEDIUM) ||
              (weight == DWRITE_FONT_WEIGHT_MEDIUM && font->weight == DWRITE_FONT_WEIGHT_NORMAL)) &&
            !(abs((int)weight - (int)font->weight) <= 150 &&
              font->weight != DWRITE_FONT_WEIGHT_NORMAL &&
              font->weight != DWRITE_FONT_WEIGHT_MEDIUM &&
              font->weight != DWRITE_FONT_WEIGHT_BOLD))
        {
            font->weight = weight;
        }
    }

    /* Resolve stretch - extracted stretch can't be normal, it will override specified stretch if
       it's leaning in opposite direction from normal comparing to specified stretch or if specified
       stretch itself is normal (extracted stretch is never normal). */
    if (stretch != font->stretch) {
        if ((font->stretch == DWRITE_FONT_STRETCH_NORMAL) ||
            (font->stretch < DWRITE_FONT_STRETCH_NORMAL && stretch > DWRITE_FONT_STRETCH_NORMAL) ||
            (font->stretch > DWRITE_FONT_STRETCH_NORMAL && stretch < DWRITE_FONT_STRETCH_NORMAL)) {

            font->stretch = stretch;
        }
    }

    /* FIXME: cleanup face name from possible 2-3 digit prefixes */

    /* get final combined string from what's left in token list, list is released */
    fontname_tokens_to_str(&tokens, finalW);

    if (!wcscmp(familyW, finalW))
        return FALSE;

    /* construct face name */
    wcscpy(familyW, finalW);

    /* resolved weight name */
    if (weight_name.ptr)
        font_name_token_to_str(&weight_name, weightW);
    /* ignore normal weight */
    else if (font->weight == DWRITE_FONT_WEIGHT_NORMAL)
        weightW[0] = 0;
    /* for known weight values use appropriate names */
    else if (is_known_weight_value(font->weight, weightW)) {
    }
    /* use Wnnn format as a fallback in case weight is not one of known values */
    else
        swprintf(weightW, ARRAY_SIZE(weightW), L"W%d", font->weight);

    /* resolved stretch name */
    if (stretch_name.ptr)
        font_name_token_to_str(&stretch_name, stretchW);
    /* ignore normal stretch */
    else if (font->stretch == DWRITE_FONT_STRETCH_NORMAL)
        stretchW[0] = 0;
    /* use predefined stretch names */
    else
    {
        static const WCHAR *stretchnamesW[] =
        {
            NULL, /* DWRITE_FONT_STRETCH_UNDEFINED */
            L"Ultra Condensed",
            L"Extra Condensed",
            L"Condensed",
            L"Semi Condensed",
            NULL, /* DWRITE_FONT_STRETCH_NORMAL */
            L"Semi Expanded",
            L"Expanded",
            L"Extra Expanded",
            L"Ultra Expanded"
        };
        wcscpy(stretchW, stretchnamesW[font->stretch]);
    }

    /* resolved style name */
    if (style_name.ptr)
        font_name_token_to_str(&style_name, styleW);
    else if (font->style == DWRITE_FONT_STYLE_NORMAL)
        styleW[0] = 0;
    /* use predefined names */
    else
        wcscpy(styleW, font->style == DWRITE_FONT_STYLE_ITALIC ? L"Italic" : L"Oblique");

    /* use Regular match if it was found initially */
    if (!*weightW && !*stretchW && !*styleW)
        wcscpy(faceW, regular_ptr ? regular_ptr : L"Regular");
    else
    {
        faceW[0] = 0;

        if (*stretchW) wcscpy(faceW, stretchW);

        if (*weightW)
        {
            if (*faceW) wcscat(faceW, L" ");
            wcscat(faceW, weightW);
        }

        if (*styleW)
        {
            if (*faceW) wcscat(faceW, L" ");
            wcscat(faceW, styleW);
        }
    }

    TRACE("resolved family %s, face %s\n", debugstr_w(familyW), debugstr_w(faceW));
    return TRUE;
}

static const float width_axis_values[] =
{
    0.0f, /* DWRITE_FONT_STRETCH_UNDEFINED */
    50.0f, /* DWRITE_FONT_STRETCH_ULTRA_CONDENSED */
    62.5f, /* DWRITE_FONT_STRETCH_EXTRA_CONDENSED */
    75.0f, /* DWRITE_FONT_STRETCH_CONDENSED */
    87.5f, /* DWRITE_FONT_STRETCH_SEMI_CONDENSED */
    100.0f, /* DWRITE_FONT_STRETCH_NORMAL */
    112.5f, /* DWRITE_FONT_STRETCH_SEMI_EXPANDED */
    125.0f, /* DWRITE_FONT_STRETCH_EXPANDED */
    150.0f, /* DWRITE_FONT_STRETCH_EXTRA_EXPANDED */
    200.0f, /* DWRITE_FONT_STRETCH_ULTRA_EXPANDED */
};

static DWRITE_FONT_WEIGHT font_weight_from_axis(float value)
{
    return (DWRITE_FONT_WEIGHT)min(999.0f, max(1.0f, value + 0.5f));
}

static DWRITE_FONT_STRETCH font_stretch_from_axis(float value)
{
    unsigned int i;

    for (i = 2; i < ARRAY_SIZE(width_axis_values); ++i)
        if (value < (width_axis_values[i - 1] + width_axis_values[i]) * 0.5f)
            return (DWRITE_FONT_STRETCH)(i - 1);

    return (DWRITE_FONT_STRETCH)(ARRAY_SIZE(width_axis_values) - 1);
}

static HRESULT init_font_data(const struct fontface_desc *desc, DWRITE_FONT_FAMILY_MODEL family_model,
        BOOL matched, struct dwrite_font_data **ret)
{
    struct file_stream_desc stream_desc;
    struct dwrite_font_props props;
    struct dwrite_font_data *data;
    WCHAR familyW[512], faceW[512];
    unsigned int i;
    HRESULT hr;

    *ret = NULL;

    if (!(data = calloc(1, sizeof(*data))))
        return E_OUTOFMEMORY;

    data->refcount = 1;
    data->file = desc->file;
    data->face_index = desc->index;
    data->face_type = desc->face_type;
    IDWriteFontFile_AddRef(data->file);

    stream_desc.stream = desc->stream;
    stream_desc.face_type = desc->face_type;
    stream_desc.face_index = desc->index;
    opentype_get_font_properties(&stream_desc, &props);
    opentype_get_font_metrics(&stream_desc, &data->metrics, NULL, NULL, NULL);
    opentype_get_font_facename(&stream_desc, props.lf.lfFaceName, &data->names);
#ifdef __LIBERNT__
    if (!data->names && FAILED(hr = create_localizedstrings(&data->names)))
    {
        release_font_data(data);
        return hr;
    }
#endif

    if (FAILED(hr = opentype_get_font_familyname(&stream_desc, family_model, &data->family_names)))
    {
        WARN("Unable to get family name from the font file, hr %#lx.\n", hr);
        release_font_data(data);
        return hr;
    }

    data->style = props.style;
    data->stretch = props.stretch;
    data->weight = props.weight;
    data->panose = props.panose;
    data->fontsig = props.fontsig;
    data->lf = props.lf;
    data->flags = props.flags;

    fontstrings_get_en_string(data->family_names, familyW, 255);
    fontstrings_get_en_string(data->names, faceW, 255);

    if (family_model == DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE
            && font_apply_differentiation_rules(data, familyW, faceW))
    {
        set_en_localizedstring(data->family_names, familyW);
        set_en_localizedstring(data->names, faceW);
    }

    if (desc->fontset_entry && (desc->fontset_entry->axes || (desc->fontset_entry->named_instance &&
            family_model == DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE)))
    {
        DWRITE_FONT_PROPERTY_ID property = family_model == DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC ?
                DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME : DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME;
        IDWriteLocalizedStrings *names = fontset_entry_get_property(desc->fontset_entry, property);

        if (names)
        {
            IDWriteLocalizedStrings_Release(data->family_names);
            data->family_names = names;
        }
    }
    if (desc->fontset_entry && desc->fontset_entry->named_instance)
    {
        IDWriteLocalizedStrings *names;

        if ((names = fontset_entry_get_property(desc->fontset_entry, family_model == DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC ?
                DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME : DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FACE_NAME)))
        {
            if (data->names)
                IDWriteLocalizedStrings_Release(data->names);
            data->names = names;
        }
    }
    if (desc->fontset_entry && (desc->fontset_entry->named_instance || desc->fontset_entry->axes || matched))
    {
        data->fontset_entry = addref_fontset_entry(desc->fontset_entry);
        data->simulations = desc->simulations;
        for (i = 0; i < data->fontset_entry->axis_value_count; ++i)
        {
            const DWRITE_FONT_AXIS_VALUE *axis = &data->fontset_entry->axis_values[i];

            if (axis->axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT)
                data->weight = font_weight_from_axis(axis->value);
            else if (axis->axisTag == DWRITE_FONT_AXIS_TAG_WIDTH)
                data->stretch = font_stretch_from_axis(axis->value);
        }
    }
    if (matched && (data->simulations & DWRITE_FONT_SIMULATIONS_BOLD) && data->weight < DWRITE_FONT_WEIGHT_BOLD)
        data->weight = DWRITE_FONT_WEIGHT_BOLD;
    if (matched && (data->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE))
        data->style = DWRITE_FONT_STYLE_OBLIQUE;
    init_font_prop_vec(data->weight, data->stretch, data->style, &data->propvec);

    data->axis[0].axisTag = DWRITE_FONT_AXIS_TAG_WEIGHT;
    data->axis[0].value = props.weight;
    data->axis[1].axisTag = DWRITE_FONT_AXIS_TAG_WIDTH;
    data->axis[1].value = width_axis_values[props.stretch];
    data->axis[2].axisTag = DWRITE_FONT_AXIS_TAG_ITALIC;
    data->axis[2].value = data->style == DWRITE_FONT_STYLE_ITALIC ? 1.0f : 0.0f;
    data->axis[3].axisTag = DWRITE_FONT_AXIS_TAG_SLANT;
    data->axis[3].value = props.slant_angle;

    *ret = data;
    return S_OK;
}

static HRESULT create_matched_font(const struct dwrite_fontlist *list, UINT32 index, IDWriteFont3 **font)
{
    struct dwrite_fontset *set = unsafe_impl_from_IDWriteFontSet((IDWriteFontSet *)list->matches);
    struct dwrite_fontcollection *collection = list->collection;
    struct dwrite_fontfamily *family = list->family;
    struct dwrite_fontset_entry *entry;
    struct dwrite_font_data *data;
    struct fontface_desc desc = {0};
    HRESULT hr;

    if (index >= list->font_count)
        return E_FAIL;

    entry = set->entries[index];
    if (FAILED(hr = get_filestream_from_file(entry->file, &desc.stream)))
        return hr;
    desc.factory = collection->factory;
    desc.face_type = entry->face_type;
    desc.file = entry->file;
    desc.index = entry->face_index;
    desc.simulations = entry->simulations;
    desc.fontset_entry = entry;
    hr = init_font_data(&desc, collection->family_model, TRUE, &data);
    IDWriteFontFileStream_Release(desc.stream);
    if (FAILED(hr))
        return hr;

    if (!family)
    {
        WCHAR name[255];

        fontstrings_get_en_string(data->family_names, name, ARRAY_SIZE(name));
        hr = create_fontfamily(collection, collection_find_family(collection, name), &family);
    }
    if (SUCCEEDED(hr))
    {
        hr = create_font(family, data, font);
        if (!list->family)
            IDWriteFontFamily2_Release(&family->IDWriteFontFamily2_iface);
    }
    release_font_data(data);
    return hr;
}

static HRESULT init_font_data_from_font(const struct dwrite_font_data *src, DWRITE_FONT_SIMULATIONS simulations,
        const WCHAR *facenameW, struct dwrite_font_data **ret)
{
    struct dwrite_font_data *data;

    *ret = NULL;

    if (!(data = calloc(1, sizeof(*data))))
        return E_OUTOFMEMORY;

    *data = *src;
    data->refcount = 1;
    data->simulations |= simulations;
    if (simulations & DWRITE_FONT_SIMULATIONS_BOLD)
        data->weight = DWRITE_FONT_WEIGHT_BOLD;
    if (simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE)
        data->style = DWRITE_FONT_STYLE_OBLIQUE;
    memset(data->info_strings, 0, sizeof(data->info_strings));
    data->names = NULL;
    IDWriteFontFile_AddRef(data->file);
    if (data->fontset_entry)
        addref_fontset_entry(data->fontset_entry);
    IDWriteLocalizedStrings_AddRef(data->family_names);

    create_localizedstrings(&data->names);
    add_localizedstring(data->names, L"en-us", facenameW);

    init_font_prop_vec(data->weight, data->stretch, data->style, &data->propvec);

    *ret = data;
    return S_OK;
};

static HRESULT init_fontfamily_data(IDWriteLocalizedStrings *familyname, struct dwrite_fontfamily_data **ret)
{
    struct dwrite_fontfamily_data *data;

    if (!(data = calloc(1, sizeof(*data))))
        return E_OUTOFMEMORY;

    data->refcount = 1;
    data->familyname = familyname;
    IDWriteLocalizedStrings_AddRef(familyname);

    *ret = data;

    return S_OK;
}

static void fontfamily_add_bold_simulated_face(struct dwrite_fontfamily_data *family)
{
    size_t i, j, heaviest;

    for (i = 0; i < family->count; ++i)
    {
        DWRITE_FONT_WEIGHT weight = family->fonts[i]->weight;
        heaviest = i;

        if (family->fonts[i]->bold_sim_tested)
            continue;

        family->fonts[i]->bold_sim_tested = 1;
        for (j = i; j < family->count; ++j)
        {
            if (family->fonts[j]->bold_sim_tested)
                continue;

            if ((family->fonts[i]->style == family->fonts[j]->style) &&
                (family->fonts[i]->stretch == family->fonts[j]->stretch)) {
                if (family->fonts[j]->weight > weight) {
                    weight = family->fonts[j]->weight;
                    heaviest = j;
                }
                family->fonts[j]->bold_sim_tested = 1;
            }
        }

        if (weight >= DWRITE_FONT_WEIGHT_SEMI_LIGHT && weight <= 550)
        {
            static const struct name_pattern weightsim_patterns[] =
            {
                { L"extra", L"light" },
                { L"ext", L"light" },
                { L"ultra", L"light" },
                { L"semi", L"light" },
                { L"semi", L"bold" },
                { L"demi", L"bold" },
                { L"bold" },
                { L"thin" },
                { L"light" },
                { L"medium" },
                { L"demi" },
                { NULL }
            };

            WCHAR facenameW[255 + 8], initialW[255];
            struct dwrite_font_data *boldface;
            struct list tokens;

            /* add Bold simulation based on heaviest face data */

            /* Simulated face name should only contain Bold as weight term,
               so remove existing regular and weight terms. */
            fontstrings_get_en_string(family->fonts[heaviest]->names, initialW, ARRAY_SIZE(initialW));
            facename_remove_regular_term(initialW, -1);

            /* remove current weight pattern */
            fontname_tokenize(&tokens, initialW);
            match_pattern_list(&tokens, weightsim_patterns, NULL);
            fontname_tokens_to_str(&tokens, facenameW);

            /* Bold suffix for new name */
            if (*facenameW) wcscat(facenameW, L" ");
            wcscat(facenameW, L"Bold");

            if (init_font_data_from_font(family->fonts[heaviest], DWRITE_FONT_SIMULATIONS_BOLD, facenameW, &boldface) == S_OK) {
                boldface->bold_sim_tested = 1;
                boldface->lf.lfWeight += (FW_BOLD - FW_REGULAR) / 2 + 1;
                fontfamily_add_font(family, boldface);
            }
        }
    }
}

static BOOL fontfamily_is_same_named_resource(const struct dwrite_font_data *left, const struct dwrite_font_data *right)
{
    return left->fontset_entry && right->fontset_entry &&
            fontset_is_same_resource(left->fontset_entry, right->fontset_entry);
}

static void fontfamily_order_named_instances(struct dwrite_fontfamily_data *family)
{
    size_t i, j;

    for (i = 1; i < family->count; ++i)
    {
        struct dwrite_font_data *font = family->fonts[i];

        /* Reorder weights within each resource and keep the original order at equal weights. */
        for (j = i; j && family->fonts[j - 1]->weight > font->weight &&
                fontfamily_is_same_named_resource(family->fonts[j - 1], font); --j)
            family->fonts[j] = family->fonts[j - 1];
        family->fonts[j] = font;
    }
}

static BOOL fontfamily_oblique_is_same_position(const struct dwrite_font_data *left, const struct dwrite_font_data *right)
{
    const struct dwrite_fontset_entry *first = left->fontset_entry, *second = right->fontset_entry;

    if (left->weight != right->weight || left->stretch != right->stretch)
        return FALSE;
    if (!fontfamily_is_same_named_resource(left, right))
        return TRUE;

    /* Named instances of one resource can have the same WSS properties at different coordinates. */
    return first->axis_value_count == second->axis_value_count && (!first->axis_value_count ||
            !memcmp(first->axis_values, second->axis_values, first->axis_value_count * sizeof(*first->axis_values)));
}

static void fontfamily_add_oblique_simulated_face(struct dwrite_fontfamily_data *family)
{
    size_t i, j;

    for (i = 0; i < family->count; ++i)
    {
        UINT32 regular = ~0u, oblique = ~0u;
        struct dwrite_font_data *obliqueface;
        WCHAR facenameW[255 + 8];

        if (family->fonts[i]->oblique_sim_tested)
            continue;

        family->fonts[i]->oblique_sim_tested = 1;
        if (family->fonts[i]->style == DWRITE_FONT_STYLE_NORMAL)
            regular = i;
        else if (family->fonts[i]->style == DWRITE_FONT_STYLE_OBLIQUE)
            oblique = i;

        /* find regular style with same weight/stretch values */
        for (j = i; j < family->count; ++j)
        {
            if (family->fonts[j]->oblique_sim_tested)
                continue;

            if (fontfamily_oblique_is_same_position(family->fonts[i], family->fonts[j]))
            {
                family->fonts[j]->oblique_sim_tested = 1;
                if (regular == ~0 && family->fonts[j]->style == DWRITE_FONT_STYLE_NORMAL)
                    regular = j;

                if (oblique == ~0 && family->fonts[j]->style == DWRITE_FONT_STYLE_OBLIQUE)
                    oblique = j;
            }

            if (regular != ~0u && oblique != ~0u)
                break;
        }

        /* no regular variant for this weight/stretch pair, nothing to base simulated face on */
        if (regular == ~0u)
            continue;

        /* regular face exists, and corresponding oblique is present as well, nothing to do */
        if (oblique != ~0u)
            continue;

        /* add oblique simulation based on this regular face */

        /* remove regular term if any, append 'Oblique' */
        fontstrings_get_en_string(family->fonts[regular]->names, facenameW, 255);
        facename_remove_regular_term(facenameW, -1);

        if (*facenameW) wcscat(facenameW, L" ");
        wcscat(facenameW, L"Oblique");

        if (init_font_data_from_font(family->fonts[regular], DWRITE_FONT_SIMULATIONS_OBLIQUE, facenameW, &obliqueface) == S_OK) {
            obliqueface->oblique_sim_tested = 1;
            obliqueface->lf.lfItalic = 1;
            fontfamily_add_font(family, obliqueface);
        }
    }
}

static BOOL fontcollection_add_replacement(struct dwrite_fontcollection *collection, const WCHAR *target_name,
    const WCHAR *replacement_name)
{
    UINT32 i = collection_find_family(collection, replacement_name);
    struct dwrite_fontfamily_data *target;
    IDWriteLocalizedStrings *strings;
    HRESULT hr;

    /* replacement does not exist */
    if (i == ~0u)
        return FALSE;

    hr = create_localizedstrings(&strings);
    if (FAILED(hr))
        return FALSE;

    /* add a new family with target name, reuse font data from replacement */
    add_localizedstring(strings, L"en-us", target_name);
    hr = init_fontfamily_data(strings, &target);
    if (hr == S_OK) {
        struct dwrite_fontfamily_data *replacement = collection->family_data[i];
        WCHAR nameW[255];

        for (i = 0; i < replacement->count; ++i)
        {
            fontfamily_add_font(target, replacement->fonts[i]);
            addref_font_data(replacement->fonts[i]);
        }

        fontcollection_add_family(collection, target);
        fontstrings_get_en_string(replacement->familyname, nameW, ARRAY_SIZE(nameW));
        TRACE("replacement %s -> %s\n", debugstr_w(target_name), debugstr_w(nameW));
    }
    IDWriteLocalizedStrings_Release(strings);
    return TRUE;
}

/* Add family mappings from HKCU\Software\Wine\Fonts\Replacements. This only affects
   system font collections. */
static void fontcollection_add_replacements(struct dwrite_fontcollection *collection)
{
    DWORD max_namelen, max_datalen, i = 0, type, datalen, namelen;
    WCHAR *name;
    void *data;
    HKEY hkey;

    if (RegOpenKeyA(HKEY_CURRENT_USER, "Software\\Wine\\Fonts\\Replacements", &hkey))
        return;

    if (RegQueryInfoKeyW(hkey, NULL, NULL, NULL, NULL, NULL, NULL, NULL, &max_namelen, &max_datalen, NULL, NULL)) {
        RegCloseKey(hkey);
        return;
    }

    max_namelen++; /* returned value doesn't include room for '\0' */
    name = malloc(max_namelen * sizeof(WCHAR));
    data = malloc(max_datalen);

    datalen = max_datalen;
    namelen = max_namelen;
    while (RegEnumValueW(hkey, i++, name, &namelen, NULL, &type, data, &datalen) == ERROR_SUCCESS) {
        if (collection_find_family(collection, name) == ~0u) {
            if (type == REG_MULTI_SZ) {
                WCHAR *replacement = data;
                while (*replacement) {
                    if (fontcollection_add_replacement(collection, name, replacement))
                        break;
                    replacement += wcslen(replacement) + 1;
                }
            }
            else if (type == REG_SZ)
                fontcollection_add_replacement(collection, name, data);
        }
        else
	    TRACE("%s is available, won't be replaced.\n", debugstr_w(name));

        datalen = max_datalen;
        namelen = max_namelen;
    }

    free(data);
    free(name);
    RegCloseKey(hkey);
}

HRESULT create_font_collection(IDWriteFactory7 *factory, IDWriteFontFileEnumerator *enumerator,
        IDWriteFontCollection3 **ret)
{
    struct fontfile_enum {
        struct list entry;
        IDWriteFontFile *file;
    };
    struct fontfile_enum *fileenum, *fileenum2;
    struct list scannedfiles;
    IDWriteFontSetBuilder1 *builder;
    IDWriteFontSet *fontset = NULL;
    HRESULT hr;

    *ret = NULL;

    if (FAILED(hr = create_fontset_builder(factory, FALSE, (IDWriteFontSetBuilder2 **)&builder)))
        return hr;

    TRACE("building font collection:\n");

    list_init(&scannedfiles);

    for (;;)
    {
        IDWriteFontFile *file;
        BOOL current = FALSE, same = FALSE;

        hr = IDWriteFontFileEnumerator_MoveNext(enumerator, &current);
        if (hr != S_OK || !current)
            break;

        hr = IDWriteFontFileEnumerator_GetCurrentFontFile(enumerator, &file);
        if (FAILED(hr))
            continue;

        /* check if we've scanned this file already */
        LIST_FOR_EACH_ENTRY(fileenum, &scannedfiles, struct fontfile_enum, entry) {
            if ((same = is_same_fontfile(fileenum->file, file)))
                break;
        }

        if (same) {
            IDWriteFontFile_Release(file);
            continue;
        }

        /* add to scanned list */
        fileenum = malloc(sizeof(*fileenum));
#ifdef __LIBERNT__
        if (!fileenum)
            RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, NULL);
#endif
        fileenum->file = file;
        list_add_tail(&scannedfiles, &fileenum->entry);

        if (FAILED(hr = IDWriteFontSetBuilder1_AddFontFile(builder, file)))
            break;
    }

    if (SUCCEEDED(hr))
        hr = IDWriteFontSetBuilder1_CreateFontSet(builder, &fontset);

    if (SUCCEEDED(hr))
        hr = create_font_collection_from_set(factory, fontset, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE, FALSE,
                 &IID_IDWriteFontCollection3, (void **)ret);

    LIST_FOR_EACH_ENTRY_SAFE(fileenum, fileenum2, &scannedfiles, struct fontfile_enum, entry)
    {
        IDWriteFontFile_Release(fileenum->file);
        list_remove(&fileenum->entry);
        free(fileenum);
    }

    if (fontset)
        IDWriteFontSet_Release(fontset);
    IDWriteFontSetBuilder1_Release(builder);

    return hr;
}

static HRESULT collection_add_font_entry(struct dwrite_fontcollection *collection, const struct fontface_desc *desc
#ifdef __LIBERNT__
        , IDWriteLocalizedStrings *family_names
#endif
        )
{
    struct dwrite_font_data *font_data;
    WCHAR familyW[255];
    UINT32 index;
    HRESULT hr;

    if (FAILED(hr = init_font_data(desc, collection->family_model, FALSE, &font_data)))
        return hr;

#ifdef __LIBERNT__
    /* A family name given to a font set entry wins over the one in the file */
    if (family_names)
    {
        IDWriteLocalizedStrings_AddRef(family_names);
        if (font_data->family_names)
            IDWriteLocalizedStrings_Release(font_data->family_names);
        font_data->family_names = family_names;
    }
#endif

    fontstrings_get_en_string(font_data->family_names, familyW, ARRAY_SIZE(familyW));

    /* ignore dot named faces */
    if (familyW[0] == '.')
    {
        WARN("Ignoring face %s\n", debugstr_w(familyW));
        release_font_data(font_data);
        return S_OK;
    }

    index = collection_find_family(collection, familyW);
    if (index != ~0u)
        hr = fontfamily_add_font(collection->family_data[index], font_data);
    else
    {
        struct dwrite_fontfamily_data *family_data;

        /* Create and initialize new family */
        hr = init_fontfamily_data(font_data->family_names, &family_data);
        if (hr == S_OK)
        {
            /* add font to family, family - to collection */
            hr = fontfamily_add_font(family_data, font_data);
            if (hr == S_OK)
                hr = fontcollection_add_family(collection, family_data);

            if (FAILED(hr))
                release_fontfamily_data(family_data);
        }
    }

    if (FAILED(hr))
        release_font_data(font_data);

    return hr;
}

HRESULT create_font_collection_from_set(IDWriteFactory7 *factory, IDWriteFontSet *fontset,
        DWRITE_FONT_FAMILY_MODEL family_model, BOOL system, REFGUID riid, void **ret)
{
    struct dwrite_fontset *set = unsafe_impl_from_IDWriteFontSet(fontset);
    struct dwrite_fontcollection *collection;
    HRESULT hr = S_OK;
    size_t i;

    *ret = NULL;

    if (!(collection = calloc(1, sizeof(*collection))))
        return E_OUTOFMEMORY;

    if (!(collection->set.entries = calloc(set->count, sizeof(*collection->set.entries))))
    {
        free(collection);
        return E_OUTOFMEMORY;
    }

    init_font_collection(collection, factory, family_model);
#ifdef __LIBERNT__
    if (system)
    {
        IDWriteFactory7_AddRef(factory);
        collection->com_factory_ref = TRUE;
    }
#endif
    collection->expiration = addref_font_expiration(set->expiration);

    collection->set.count = set->count;
    for (i = 0; i < set->count; ++i)
    {
        struct dwrite_fontset_entry *entry = set->entries[i];
        IDWriteFontFileStream *stream;
        struct fontface_desc desc = {0};

        collection->set.entries[i] = addref_fontset_entry(set->entries[i]);

        if (FAILED(get_filestream_from_file(entry->file, &stream)))
        {
            WARN("Failed to get file stream.\n");
            continue;
        }

        desc.factory = factory;
        desc.face_type = entry->face_type;
        desc.file = entry->file;
        desc.stream = stream;
        desc.index = entry->face_index;
        desc.simulations = entry->simulations;
        desc.fontset_entry = entry;

#ifdef __LIBERNT__
        hr = collection_add_font_entry(collection, &desc,
                (family_model == DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE &&
                 entry->props[DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME] &&
                 entry->props[DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME] != (void *)0x1) ?
                entry->props[DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME] : NULL);
        if (FAILED(hr))
#else
        if (FAILED(hr = collection_add_font_entry(collection, &desc)))
#endif
            WARN("Failed to add font collection element, hr %#lx.\n", hr);

        IDWriteFontFileStream_Release(stream);
    }

    for (i = 0; i < collection->count; ++i)
        fontfamily_order_named_instances(collection->family_data[i]);

    if (family_model == DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE)
    {
        for (i = 0; i < collection->count; ++i)
        {
            fontfamily_add_bold_simulated_face(collection->family_data[i]);
            fontfamily_add_oblique_simulated_face(collection->family_data[i]);
        }
    }

    if (set->is_system)
    {
        fontcollection_add_replacements(collection);
#ifdef __LIBERNT__
        /* Keep the original lookup key. Only the system fallback presents
         * Selawik as Segoe UI, and a real Segoe UI family takes precedence. */
        if (collection_find_family(collection, L"Segoe UI") == ~0u)
        {
            UINT32 index = collection_find_family(collection, L"Selawik");
            if (index != ~0u)
            {
                IDWriteLocalizedStrings **alias = &collection->family_data[index]->system_alias;
                if (FAILED(hr = create_localizedstrings(alias)) ||
                        FAILED(hr = add_localizedstring(*alias, L"en-US", L"Segoe UI")))
                {
                    IDWriteFontCollection3_Release(&collection->IDWriteFontCollection3_iface);
                    return hr;
                }
            }
        }
#endif
    }

    hr = IDWriteFontCollection3_QueryInterface(&collection->IDWriteFontCollection3_iface, riid, ret);
    IDWriteFontCollection3_Release(&collection->IDWriteFontCollection3_iface);

    return hr;
}

static HRESULT create_local_file_reference(IDWriteFactory7 *factory, const WCHAR *filename, IDWriteFontFile **file)
{
    HRESULT hr;

    /* Fonts installed in 'Fonts' system dir don't get full path in registry font files cache */
    if (!wcschr(filename, '\\'))
    {
        WCHAR fullpathW[MAX_PATH];

        GetWindowsDirectoryW(fullpathW, ARRAY_SIZE(fullpathW));
        wcscat(fullpathW, L"\\fonts\\");
        wcscat(fullpathW, filename);

        hr = IDWriteFactory7_CreateFontFileReference(factory, fullpathW, NULL, file);
    }
    else
        hr = IDWriteFactory7_CreateFontFileReference(factory, filename, NULL, file);

    return hr;
}

static HRESULT eudc_collection_add_family(IDWriteFactory7 *factory, struct dwrite_fontcollection *collection,
    const WCHAR *keynameW, const WCHAR *pathW)
{
    struct dwrite_fontfamily_data *family_data;
    IDWriteLocalizedStrings *names;
    DWRITE_FONT_FACE_TYPE face_type;
    DWRITE_FONT_FILE_TYPE file_type;
    IDWriteFontFileStream *stream;
    IDWriteFontFile *file;
    UINT32 face_count, i;
    BOOL supported;
    HRESULT hr;

    /* create font file from this path */
    hr = create_local_file_reference(factory, pathW, &file);
    if (FAILED(hr))
        return S_FALSE;

    if (FAILED(get_filestream_from_file(file, &stream))) {
        IDWriteFontFile_Release(file);
        return S_FALSE;
    }

    /* Unsupported formats are skipped. */
    hr = opentype_analyze_font(stream, &supported, &file_type, &face_type, &face_count);
    if (FAILED(hr) || !supported || face_count == 0) {
        TRACE("Unsupported font (%p, 0x%08lx, %d, %u)\n", file, hr, supported, face_count);
        IDWriteFontFileStream_Release(stream);
        IDWriteFontFile_Release(file);
        return S_FALSE;
    }

    /* create and init new family */

    /* Family names are added for non-specific locale, represented with empty string.
       Default family appears with empty family name. */
    create_localizedstrings(&names);
    if (!wcsicmp(keynameW, L"SystemDefaultEUDCFont"))
        add_localizedstring(names, L"", L"");
    else
        add_localizedstring(names, L"", keynameW);

    hr = init_fontfamily_data(names, &family_data);
    IDWriteLocalizedStrings_Release(names);
    if (hr != S_OK) {
        IDWriteFontFile_Release(file);
        return hr;
    }

    /* fill with faces */
    for (i = 0; i < face_count; i++) {
        struct dwrite_font_data *font_data;
        struct fontface_desc desc = {0};

        /* Allocate new font data structure. */
        desc.factory = factory;
        desc.face_type = face_type;
        desc.index = i;
        desc.file = file;
        desc.stream = stream;
        desc.simulations = DWRITE_FONT_SIMULATIONS_NONE;
        desc.font_data = NULL;

        hr = init_font_data(&desc, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE, FALSE, &font_data);
        if (FAILED(hr))
            continue;

        /* add font to family */
        hr = fontfamily_add_font(family_data, font_data);
        if (hr != S_OK)
            release_font_data(font_data);
    }

    /* add family to collection */
    hr = fontcollection_add_family(collection, family_data);
    if (FAILED(hr))
        release_fontfamily_data(family_data);
    IDWriteFontFileStream_Release(stream);
    IDWriteFontFile_Release(file);

    return hr;
}

HRESULT get_eudc_fontcollection(IDWriteFactory7 *factory, IDWriteFontCollection3 **ret)
{
    struct dwrite_fontcollection *collection;
    WCHAR eudckeypathW[16];
    HKEY eudckey;
    UINT32 index;
    BOOL exists;
    LONG retval;
    HRESULT hr;
    size_t i;

    TRACE("building EUDC font collection for factory %p, ACP %u\n", factory, GetACP());

    *ret = NULL;

    if (!(collection = calloc(1, sizeof(*collection))))
        return E_OUTOFMEMORY;

    init_font_collection(collection, factory, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE);
#ifdef __LIBERNT__
    /* The EUDC collection holds a COM reference on the factory like the system collection */
    IDWriteFactory7_AddRef(factory);
    collection->com_factory_ref = TRUE;
#endif

    *ret = &collection->IDWriteFontCollection3_iface;

    /* return empty collection if EUDC fonts are not configured */
    swprintf(eudckeypathW, ARRAY_SIZE(eudckeypathW), L"EUDC\\%u", GetACP());
    if (RegOpenKeyExW(HKEY_CURRENT_USER, eudckeypathW, 0, GENERIC_READ, &eudckey))
        return S_OK;

    retval = ERROR_SUCCESS;
    index = 0;
    while (retval != ERROR_NO_MORE_ITEMS) {
        WCHAR keynameW[64], pathW[MAX_PATH];
        DWORD type, path_len, name_len;

        path_len = ARRAY_SIZE(pathW);
        name_len = ARRAY_SIZE(keynameW);
        retval = RegEnumValueW(eudckey, index++, keynameW, &name_len, NULL, &type, (BYTE*)pathW, &path_len);
        if (retval || type != REG_SZ)
            continue;

        hr = eudc_collection_add_family(factory, collection, keynameW, pathW);
        if (hr != S_OK)
            WARN("failed to add family %s, path %s\n", debugstr_w(keynameW), debugstr_w(pathW));
    }
    RegCloseKey(eudckey);

    /* try to add global default if not defined for specific codepage */
    exists = FALSE;
    hr = IDWriteFontCollection3_FindFamilyName(&collection->IDWriteFontCollection3_iface, L"",
        &index, &exists);
    if (FAILED(hr) || !exists)
    {
        hr = eudc_collection_add_family(factory, collection, L"", L"EUDC.TTE");
        if (hr != S_OK)
            WARN("failed to add global default EUDC font, 0x%08lx\n", hr);
    }

    /* EUDC collection offers simulated faces too */
    for (i = 0; i < collection->count; ++i)
    {
        fontfamily_add_bold_simulated_face(collection->family_data[i]);
        fontfamily_add_oblique_simulated_face(collection->family_data[i]);
    }

    return S_OK;
}

static HRESULT WINAPI dwritefontfile_QueryInterface(IDWriteFontFile *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDWriteFontFile))
    {
        *obj = iface;
        IDWriteFontFile_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefontfile_AddRef(IDWriteFontFile *iface)
{
    struct dwrite_fontfile *file = impl_from_IDWriteFontFile(iface);
    ULONG refcount = InterlockedIncrement(&file->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI dwritefontfile_Release(IDWriteFontFile *iface)
{
    struct dwrite_fontfile *file = impl_from_IDWriteFontFile(iface);
    ULONG refcount = InterlockedDecrement(&file->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    if (!refcount)
    {
        IDWriteFontFileLoader_Release(file->loader);
        if (file->stream)
            IDWriteFontFileStream_Release(file->stream);
        free(file->reference_key);
        free(file);
    }

    return refcount;
}

static HRESULT WINAPI dwritefontfile_GetReferenceKey(IDWriteFontFile *iface, const void **key, UINT32 *key_size)
{
    struct dwrite_fontfile *file = impl_from_IDWriteFontFile(iface);

    TRACE("%p, %p, %p.\n", iface, key, key_size);

    *key = file->reference_key;
    *key_size = file->key_size;

    return S_OK;
}

static HRESULT WINAPI dwritefontfile_GetLoader(IDWriteFontFile *iface, IDWriteFontFileLoader **loader)
{
    struct dwrite_fontfile *file = impl_from_IDWriteFontFile(iface);

    TRACE("%p, %p.\n", iface, loader);

    *loader = file->loader;
    IDWriteFontFileLoader_AddRef(*loader);

    return S_OK;
}

static HRESULT WINAPI dwritefontfile_Analyze(IDWriteFontFile *iface, BOOL *is_supported, DWRITE_FONT_FILE_TYPE *file_type,
    DWRITE_FONT_FACE_TYPE *face_type, UINT32 *face_count)
{
    struct dwrite_fontfile *file = impl_from_IDWriteFontFile(iface);
    IDWriteFontFileStream *stream;
    HRESULT hr;

    TRACE("%p, %p, %p, %p, %p.\n", iface, is_supported, file_type, face_type, face_count);

    *is_supported = FALSE;
    *file_type = DWRITE_FONT_FILE_TYPE_UNKNOWN;
    if (face_type)
        *face_type = DWRITE_FONT_FACE_TYPE_UNKNOWN;
    *face_count = 0;

    hr = IDWriteFontFileLoader_CreateStreamFromKey(file->loader, file->reference_key, file->key_size, &stream);
    if (FAILED(hr))
        return hr;

    hr = opentype_analyze_font(stream, is_supported, file_type, face_type, face_count);

    /* TODO: Further Analysis */
    IDWriteFontFileStream_Release(stream);
    return S_OK;
}

static const IDWriteFontFileVtbl dwritefontfilevtbl =
{
    dwritefontfile_QueryInterface,
    dwritefontfile_AddRef,
    dwritefontfile_Release,
    dwritefontfile_GetReferenceKey,
    dwritefontfile_GetLoader,
    dwritefontfile_Analyze,
};

HRESULT create_font_file(IDWriteFontFileLoader *loader, const void *reference_key, UINT32 key_size,
        IDWriteFontFile **ret)
{
    struct dwrite_fontfile *file;
    void *key;

    *ret = NULL;

    file = calloc(1, sizeof(*file));
    key = malloc(key_size);
    if (!file || !key)
    {
        free(file);
        free(key);
        return E_OUTOFMEMORY;
    }

    file->IDWriteFontFile_iface.lpVtbl = &dwritefontfilevtbl;
    file->refcount = 1;
    IDWriteFontFileLoader_AddRef(loader);
    file->loader = loader;
    file->stream = NULL;
    file->reference_key = key;
    memcpy(file->reference_key, reference_key, key_size);
    file->key_size = key_size;

    *ret = &file->IDWriteFontFile_iface;

    return S_OK;
}

HRESULT fontface_resolve_axes(const struct fontface_desc *desc, DWRITE_FONT_AXIS_VALUE **values, UINT32 *count)
{
    struct file_stream_desc stream = {0};
    DWRITE_FONT_AXIS_VALUE *selected;
    struct dwrite_var_axis *axes;
    unsigned int axis_count, i, j;
    BOOL changed = FALSE;
    HRESULT hr;

    *values = NULL;
    *count = 0;
    if (!desc->axis_value_count)
        return S_OK;

    stream.stream = desc->stream;
    stream.face_type = desc->face_type;
    stream.face_index = desc->index;
    if (FAILED(hr = opentype_get_font_var_axis(&stream, &axes, &axis_count)))
        return hr;
    if (!axis_count)
    {
        free(axes);
        return S_OK;
    }
    if (!(selected = calloc(axis_count, sizeof(*selected))))
    {
        free(axes);
        return E_OUTOFMEMORY;
    }

    for (i = 0; i < axis_count; ++i)
    {
        FLOAT value = axes[i].default_value;

        for (j = 0; axes[i].is_variation_axis && j < desc->axis_value_count; ++j)
        {
            FLOAT requested = desc->axis_values[j].value;
            if (desc->axis_values[j].axisTag != axes[i].tag)
                continue;
            if (requested < axes[i].min_value)
                value = axes[i].min_value;
            else if (requested > axes[i].max_value)
                value = axes[i].max_value;
            else if (requested >= axes[i].min_value && requested <= axes[i].max_value)
                value = requested;
            break;
        }
        if (value != axes[i].default_value)
            changed = TRUE;
        else
            value = axes[i].default_value;
        selected[i].axisTag = axes[i].tag;
        selected[i].value = value;
    }
    free(axes);
    if (!changed)
    {
        free(selected);
        return S_OK;
    }
    *values = selected;
    *count = axis_count;
    return S_OK;
}

static UINT64 dwrite_fontface_get_font_object(struct dwrite_fontface *fontface)
{
    struct create_font_object_params create_params;
    struct release_font_object_params release_params;
    UINT64 font_object, size;
    const void *data_ptr;
    void *data_context;

    if (!fontface->font_object && SUCCEEDED(IDWriteFontFileStream_GetFileSize(fontface->stream, &size)))
    {
        if (SUCCEEDED(IDWriteFontFileStream_ReadFileFragment(fontface->stream, &data_ptr, 0, size, &data_context)))
        {
            create_params.data = data_ptr;
            create_params.size = size;
            create_params.index = fontface->index;
            create_params.axis_values = fontface->axis_values;
            create_params.axis_value_count = fontface->axis_value_count;
            create_params.object = &font_object;
#ifdef __LIBERNT__
            font_object = 0;
#endif

            UNIX_CALL(create_font_object, &create_params);

            if (!font_object)
            {
                WARN("Backend failed to create font object.\n");
                IDWriteFontFileStream_ReleaseFileFragment(fontface->stream, data_context);
                return 0;
            }

            if (!InterlockedCompareExchange64((LONGLONG *)&fontface->font_object, font_object, 0))
            {
                fontface->data_context = data_context;
            }
            else
            {
                release_params.object = font_object;
                UNIX_CALL(release_font_object, &release_params);
                IDWriteFontFileStream_ReleaseFileFragment(fontface->stream, data_context);
            }
        }
    }

    return fontface->font_object;
}

HRESULT create_fontface(const struct fontface_desc *desc, struct list *cached_list, IDWriteFontFace7 **ret)
{
    struct file_stream_desc stream_desc;
    struct dwrite_font_data *font_data;
    struct dwrite_fontface *fontface;
    HRESULT hr;
    int i;

    *ret = NULL;

    if (!(fontface = calloc(1, sizeof(*fontface))))
        return E_OUTOFMEMORY;

    if (desc->axis_value_count)
    {
        if (!(fontface->axis_values = calloc(desc->axis_value_count, sizeof(*fontface->axis_values))))
        {
            free(fontface);
            return E_OUTOFMEMORY;
        }
        memcpy(fontface->axis_values, desc->axis_values, desc->axis_value_count * sizeof(*fontface->axis_values));
        fontface->axis_value_count = desc->axis_value_count;
    }
    if (desc->reference_axis_value_count)
    {
        if (!(fontface->reference_axis_values = calloc(desc->reference_axis_value_count,
                sizeof(*fontface->reference_axis_values))))
        {
            free(fontface->axis_values);
            free(fontface);
            return E_OUTOFMEMORY;
        }
        memcpy(fontface->reference_axis_values, desc->reference_axis_values,
                desc->reference_axis_value_count * sizeof(*fontface->reference_axis_values));
        fontface->reference_axis_value_count = desc->reference_axis_value_count;
    }

    fontface->IDWriteFontFace7_iface.lpVtbl = &dwritefontfacevtbl;
    fontface->IDWriteFontFaceReference_iface.lpVtbl = &dwritefontface_reference_vtbl;
    fontface->refcount = 1;
    fontface->type = desc->face_type;
    fontface->vdmx.exists = TRUE;
    fontface->gasp.exists = TRUE;
    fontface->cpal.exists = TRUE;
    fontface->colr.exists = TRUE;
    fontface->kern.exists = TRUE;
    fontface->index = desc->index;
    fontface->simulations = desc->simulations;
    fontface->factory = desc->factory;
    IDWriteFactory7_AddRef(fontface->factory);
    fontface->file = desc->file;
    IDWriteFontFile_AddRef(fontface->file);
    fontface->stream = desc->stream;
    IDWriteFontFileStream_AddRef(fontface->stream);
    if (desc->fontset_entry)
        fontface->fontset_entry = addref_fontset_entry(desc->fontset_entry);
    InitializeCriticalSection(&fontface->cs);
    fontface_cache_init(fontface);

    stream_desc.stream = fontface->stream;
    stream_desc.face_type = desc->face_type;
    stream_desc.face_index = desc->index;
    opentype_get_font_metrics(&stream_desc, &fontface->metrics, &fontface->caret, &fontface->force_integer_ppem,
            &fontface->instructed_advance);
    opentype_get_font_typo_metrics(&stream_desc, &fontface->typo_metrics.ascent, &fontface->typo_metrics.descent);
    if (!(fontface->simulations & DWRITE_FONT_SIMULATIONS_BOLD))
    {
        UINT16 shared_count = opentype_get_shared_hvar_advance(&stream_desc,
                &fontface->has_hvar, &fontface->shared_hvar_advance);

        if (fontface->axis_value_count)
            fontface->shared_hvar_glyph_count = shared_count;
    }
    if (desc->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) {
        /* TODO: test what happens if caret is already slanted */
        if (fontface->caret.slopeRise == 1) {
            fontface->caret.slopeRise = fontface->metrics.designUnitsPerEm;
            fontface->caret.slopeRun = fontface->caret.slopeRise / 3;
        }
    }
    fontface->glyph_image_formats = opentype_get_glyph_image_formats(fontface);

    /* Font properties are reused from font object when 'normal' face creation path is used:
       collection -> family -> matching font -> fontface.

       If face is created directly from factory we have to go through properties resolution.
    */
    if (desc->font_data)
    {
        font_data = addref_font_data(desc->font_data);
    }
    else
    {
        hr = init_font_data(desc, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE, FALSE, &font_data);
        if (FAILED(hr))
        {
            IDWriteFontFace7_Release(&fontface->IDWriteFontFace7_iface);
            return hr;
        }
    }

    fontface->weight = font_data->weight;
    fontface->style = font_data->style;
    fontface->stretch = font_data->stretch;
    for (i = 0; i < fontface->axis_value_count; ++i)
    {
        const DWRITE_FONT_AXIS_VALUE *axis = &fontface->axis_values[i];

        if (axis->axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT)
            fontface->weight = font_weight_from_axis(axis->value);
        else if (axis->axisTag == DWRITE_FONT_AXIS_TAG_WIDTH)
            fontface->stretch = font_stretch_from_axis(axis->value);
    }
    if (desc->simulations & DWRITE_FONT_SIMULATIONS_BOLD)
        fontface->weight = DWRITE_FONT_WEIGHT_BOLD;
    if (desc->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE)
        fontface->style = DWRITE_FONT_STYLE_OBLIQUE;
    fontface->panose = font_data->panose;
    fontface->fontsig = font_data->fontsig;
    fontface->lf = font_data->lf;
    fontface->flags |= font_data->flags & (FONT_IS_SYMBOL | FONT_IS_MONOSPACED | FONT_IS_COLORED);
    fontface->names = font_data->names;
    if (fontface->names)
        IDWriteLocalizedStrings_AddRef(fontface->names);
    fontface->system_alias = desc->system_alias != NULL;
    fontface->family_names = desc->system_alias ? desc->system_alias : font_data->family_names;
    if (fontface->family_names)
        IDWriteLocalizedStrings_AddRef(fontface->family_names);
    memcpy(fontface->info_strings, font_data->info_strings, sizeof(fontface->info_strings));
    for (i = 0; i < ARRAY_SIZE(fontface->info_strings); ++i)
    {
        if (fontface->info_strings[i])
            IDWriteLocalizedStrings_AddRef(fontface->info_strings[i]);
    }
    fontface->cmap.stream = fontface->stream;
    IDWriteFontFileStream_AddRef(fontface->cmap.stream);
    release_font_data(font_data);

#ifdef __LIBERNT__
    fontface->get_font_object = dwrite_fontface_get_font_object;
    if (!fontface->get_font_object(fontface))
    {
        IDWriteFontFace7_Release(&fontface->IDWriteFontFace7_iface);
        return DWRITE_E_FILEFORMAT;
    }
#endif
    fontface->cached = factory_cache_fontface(fontface->factory, cached_list,
            &fontface->IDWriteFontFace7_iface, !!desc->system_alias);
    fontface->get_font_object = dwrite_fontface_get_font_object;

    *ret = &fontface->IDWriteFontFace7_iface;

    return S_OK;
}

/* IDWriteLocalFontFileLoader and its required IDWriteFontFileStream */
struct local_refkey
{
    FILETIME writetime;
    WCHAR name[1];
};

struct local_cached_stream
{
    struct list entry;
    IDWriteFontFileStream *stream;
    struct local_refkey *key;
    UINT32 key_size;
};

struct dwrite_localfontfilestream
{
    IDWriteFontFileStream IDWriteFontFileStream_iface;
    LONG refcount;

    struct local_cached_stream *entry;
    const void *file_ptr;
    UINT64 size;
};

struct dwrite_localfontfileloader
{
    IDWriteLocalFontFileLoader IDWriteLocalFontFileLoader_iface;
    LONG refcount;

    struct list streams;
    CRITICAL_SECTION cs;
};

static struct dwrite_localfontfileloader local_fontfile_loader;

struct dwrite_inmemory_stream_data
{
    LONG refcount;
    IUnknown *owner;
    void *data;
    UINT32 size;
};

struct dwrite_inmemory_filestream
{
    IDWriteFontFileStream IDWriteFontFileStream_iface;
    LONG refcount;

    struct dwrite_inmemory_stream_data *data;
};

struct dwrite_inmemory_fileloader
{
    IDWriteInMemoryFontFileLoader IDWriteInMemoryFontFileLoader_iface;
    LONG refcount;

    struct dwrite_inmemory_stream_data **streams;
    size_t size;
    size_t count;
};

static inline struct dwrite_localfontfileloader *impl_from_IDWriteLocalFontFileLoader(IDWriteLocalFontFileLoader *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_localfontfileloader, IDWriteLocalFontFileLoader_iface);
}

static inline struct dwrite_localfontfilestream *impl_from_IDWriteFontFileStream(IDWriteFontFileStream *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_localfontfilestream, IDWriteFontFileStream_iface);
}

static inline struct dwrite_inmemory_fileloader *impl_from_IDWriteInMemoryFontFileLoader(IDWriteInMemoryFontFileLoader *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_inmemory_fileloader, IDWriteInMemoryFontFileLoader_iface);
}

static inline struct dwrite_inmemory_filestream *inmemory_impl_from_IDWriteFontFileStream(IDWriteFontFileStream *iface)
{
    return CONTAINING_RECORD(iface, struct dwrite_inmemory_filestream, IDWriteFontFileStream_iface);
}

static void release_inmemory_stream(struct dwrite_inmemory_stream_data *stream)
{
    if (InterlockedDecrement(&stream->refcount) == 0)
    {
        if (stream->owner)
            IUnknown_Release(stream->owner);
        else
            free(stream->data);
        free(stream);
    }
}

static HRESULT WINAPI localfontfilestream_QueryInterface(IDWriteFontFileStream *iface, REFIID riid, void **obj)
{
    struct dwrite_localfontfilestream *stream = impl_from_IDWriteFontFileStream(iface);

    TRACE_(dwrite_file)("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontFileStream) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        if (InterlockedIncrement(&stream->refcount) == 1)
        {
            InterlockedDecrement(&stream->refcount);
            *obj = NULL;
            return E_FAIL;
        }
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI localfontfilestream_AddRef(IDWriteFontFileStream *iface)
{
    struct dwrite_localfontfilestream *stream = impl_from_IDWriteFontFileStream(iface);
    ULONG refcount = InterlockedIncrement(&stream->refcount);

    TRACE_(dwrite_file)("%p, refcount %ld.\n", iface, refcount);

    return refcount;
}

static inline void release_cached_stream(struct local_cached_stream *stream)
{
    list_remove(&stream->entry);
    free(stream->key);
    free(stream);
}

static ULONG WINAPI localfontfilestream_Release(IDWriteFontFileStream *iface)
{
    struct dwrite_localfontfilestream *stream = impl_from_IDWriteFontFileStream(iface);
    ULONG refcount = InterlockedDecrement(&stream->refcount);

    TRACE_(dwrite_file)("%p, refcount %ld.\n", iface, refcount);

    if (!refcount)
    {
        UnmapViewOfFile(stream->file_ptr);

        EnterCriticalSection(&local_fontfile_loader.cs);
        release_cached_stream(stream->entry);
        LeaveCriticalSection(&local_fontfile_loader.cs);

        free(stream);
    }

    return refcount;
}

static HRESULT WINAPI localfontfilestream_ReadFileFragment(IDWriteFontFileStream *iface, void const **fragment_start,
    UINT64 offset, UINT64 fragment_size, void **fragment_context)
{
    struct dwrite_localfontfilestream *stream = impl_from_IDWriteFontFileStream(iface);

    TRACE_(dwrite_file)("%p, %p, 0x%s, 0x%s, %p.\n", iface, fragment_start,
          wine_dbgstr_longlong(offset), wine_dbgstr_longlong(fragment_size), fragment_context);

    *fragment_context = NULL;

    if ((offset >= stream->size - 1) || (fragment_size > stream->size - offset))
    {
        *fragment_start = NULL;
        return E_FAIL;
    }

    *fragment_start = (char *)stream->file_ptr + offset;
    return S_OK;
}

static void WINAPI localfontfilestream_ReleaseFileFragment(IDWriteFontFileStream *iface, void *fragment_context)
{
    TRACE_(dwrite_file)("%p, %p.\n", iface, fragment_context);
}

static HRESULT WINAPI localfontfilestream_GetFileSize(IDWriteFontFileStream *iface, UINT64 *size)
{
    struct dwrite_localfontfilestream *stream = impl_from_IDWriteFontFileStream(iface);

    TRACE_(dwrite_file)("%p, %p.\n", iface, size);

    *size = stream->size;
    return S_OK;
}

static HRESULT WINAPI localfontfilestream_GetLastWriteTime(IDWriteFontFileStream *iface, UINT64 *last_writetime)
{
    struct dwrite_localfontfilestream *stream = impl_from_IDWriteFontFileStream(iface);
    ULARGE_INTEGER li;

    TRACE_(dwrite_file)("%p, %p.\n", iface, last_writetime);

    li.u.LowPart = stream->entry->key->writetime.dwLowDateTime;
    li.u.HighPart = stream->entry->key->writetime.dwHighDateTime;
    *last_writetime = li.QuadPart;

    return S_OK;
}

static const IDWriteFontFileStreamVtbl localfontfilestreamvtbl =
{
    localfontfilestream_QueryInterface,
    localfontfilestream_AddRef,
    localfontfilestream_Release,
    localfontfilestream_ReadFileFragment,
    localfontfilestream_ReleaseFileFragment,
    localfontfilestream_GetFileSize,
    localfontfilestream_GetLastWriteTime
};

static HRESULT create_localfontfilestream(const void *file_ptr, UINT64 size, struct local_cached_stream *entry,
        IDWriteFontFileStream **ret)
{
    struct dwrite_localfontfilestream *object;

    *ret = NULL;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->IDWriteFontFileStream_iface.lpVtbl = &localfontfilestreamvtbl;
    object->refcount = 1;

    object->file_ptr = file_ptr;
    object->size = size;
    object->entry = entry;

    *ret = &object->IDWriteFontFileStream_iface;

    return S_OK;
}

static HRESULT WINAPI localfontfileloader_QueryInterface(IDWriteLocalFontFileLoader *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteLocalFontFileLoader) ||
        IsEqualIID(riid, &IID_IDWriteFontFileLoader) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteLocalFontFileLoader_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI localfontfileloader_AddRef(IDWriteLocalFontFileLoader *iface)
{
    struct dwrite_localfontfileloader *loader = impl_from_IDWriteLocalFontFileLoader(iface);
    ULONG refcount = InterlockedIncrement(&loader->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI localfontfileloader_Release(IDWriteLocalFontFileLoader *iface)
{
    struct dwrite_localfontfileloader *loader = impl_from_IDWriteLocalFontFileLoader(iface);
    ULONG refcount = InterlockedDecrement(&loader->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    return refcount;
}

static HRESULT create_local_cached_stream(const void *key, UINT32 key_size, struct local_cached_stream **ret)
{
    const struct local_refkey *refkey = key;
    struct local_cached_stream *stream;
    IDWriteFontFileStream *filestream;
    HANDLE file, mapping;
    LARGE_INTEGER size;
    void *file_ptr;
    HRESULT hr = S_OK;

    *ret = NULL;

    file = CreateFileW(refkey->name, GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE,
            NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        WARN_(dwrite_file)("Failed to open the file %s, error %ld.\n", debugstr_w(refkey->name), GetLastError());
#ifdef __LIBERNT__
        if (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)
            return DWRITE_E_FILENOTFOUND;
#endif
        return E_FAIL;
    }

    GetFileSizeEx(file, &size);
    mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    CloseHandle(file);
    if (!mapping)
        return E_FAIL;

    file_ptr = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(mapping);
    if (!file_ptr) {
        ERR("mapping failed, file size %s, error %ld\n", wine_dbgstr_longlong(size.QuadPart), GetLastError());
        return E_FAIL;
    }

    if (!(stream = malloc(sizeof(*stream))))
    {
        UnmapViewOfFile(file_ptr);
        return E_OUTOFMEMORY;
    }

    if (!(stream->key = malloc(key_size)))
    {
        UnmapViewOfFile(file_ptr);
        free(stream);
        return E_OUTOFMEMORY;
    }

    stream->key_size = key_size;
    memcpy(stream->key, key, key_size);

    if (FAILED(hr = create_localfontfilestream(file_ptr, size.QuadPart, stream, &filestream)))
    {
        UnmapViewOfFile(file_ptr);
        free(stream->key);
        free(stream);
        return hr;
    }

    stream->stream = filestream;

    *ret = stream;

    return S_OK;
}

static HRESULT WINAPI localfontfileloader_CreateStreamFromKey(IDWriteLocalFontFileLoader *iface, const void *key,
        UINT32 key_size, IDWriteFontFileStream **ret)
{
    struct dwrite_localfontfileloader *loader = impl_from_IDWriteLocalFontFileLoader(iface);
    struct local_cached_stream *stream;
    HRESULT hr = S_OK;

    TRACE("%p, %p, %u, %p.\n", iface, key, key_size, ret);

    EnterCriticalSection(&loader->cs);

    *ret = NULL;

    /* search cache first */
    LIST_FOR_EACH_ENTRY(stream, &loader->streams, struct local_cached_stream, entry)
    {
        if (key_size == stream->key_size && !memcmp(stream->key, key, key_size)) {
            IDWriteFontFileStream_QueryInterface(stream->stream, &IID_IDWriteFontFileStream, (void **)ret);
            break;
        }
    }

    if (*ret == NULL && (hr = create_local_cached_stream(key, key_size, &stream)) == S_OK)
    {
        list_add_head(&loader->streams, &stream->entry);
        *ret = stream->stream;
    }

    LeaveCriticalSection(&loader->cs);

    return hr;
}

static HRESULT WINAPI localfontfileloader_GetFilePathLengthFromKey(IDWriteLocalFontFileLoader *iface, void const *key,
        UINT32 key_size, UINT32 *length)
{
    const struct local_refkey *refkey = key;

    TRACE("%p, %p, %u, %p.\n", iface, key, key_size, length);

    *length = wcslen(refkey->name);
    return S_OK;
}

static HRESULT WINAPI localfontfileloader_GetFilePathFromKey(IDWriteLocalFontFileLoader *iface, void const *key,
        UINT32 key_size, WCHAR *path, UINT32 length)
{
    const struct local_refkey *refkey = key;

    TRACE("%p, %p, %u, %p, %u.\n", iface, key, key_size, path, length);

    if (length < wcslen(refkey->name))
        return E_INVALIDARG;

    wcscpy(path, refkey->name);
    return S_OK;
}

static HRESULT WINAPI localfontfileloader_GetLastWriteTimeFromKey(IDWriteLocalFontFileLoader *iface, void const *key,
        UINT32 key_size, FILETIME *writetime)
{
    const struct local_refkey *refkey = key;

    TRACE("%p, %p, %u, %p.\n", iface, key, key_size, writetime);

    *writetime = refkey->writetime;
    return S_OK;
}

static const IDWriteLocalFontFileLoaderVtbl localfontfileloadervtbl =
{
    localfontfileloader_QueryInterface,
    localfontfileloader_AddRef,
    localfontfileloader_Release,
    localfontfileloader_CreateStreamFromKey,
    localfontfileloader_GetFilePathLengthFromKey,
    localfontfileloader_GetFilePathFromKey,
    localfontfileloader_GetLastWriteTimeFromKey
};

void init_local_fontfile_loader(void)
{
    local_fontfile_loader.IDWriteLocalFontFileLoader_iface.lpVtbl = &localfontfileloadervtbl;
    local_fontfile_loader.refcount = 1;
    list_init(&local_fontfile_loader.streams);
    InitializeCriticalSectionEx(&local_fontfile_loader.cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    local_fontfile_loader.cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": localfileloader.lock");
}

IDWriteFontFileLoader *get_local_fontfile_loader(void)
{
    return (IDWriteFontFileLoader *)&local_fontfile_loader.IDWriteLocalFontFileLoader_iface;
}

HRESULT get_local_refkey(const WCHAR *path, const FILETIME *writetime, void **key, UINT32 *size)
{
    WIN32_FILE_ATTRIBUTE_DATA info;
    struct local_refkey *refkey;
    size_t len;

    if (!path)
        return E_INVALIDARG;

    if (!writetime)
    {
        if (!GetFileAttributesExW(path, GetFileExInfoStandard, &info))
            return DWRITE_E_FILENOTFOUND;

        writetime = &info.ftLastWriteTime;
    }

    len = wcslen(path) + 1;

    *size = FIELD_OFFSET(struct local_refkey, name) + len * sizeof(WCHAR);
    *key = NULL;

    if (!(refkey = malloc(*size)))
        return E_OUTOFMEMORY;

    refkey->writetime = *writetime;
    memcpy(refkey->name, path, len * sizeof(WCHAR));
#ifdef __LIBERNT__
    /* File names that differ only in case name the same file, so they share a key */
    {
        size_t i;

        for (i = 0; i < len; i++)
            refkey->name[i] = towupper(refkey->name[i]);
    }
#endif

    *key = refkey;

    return S_OK;
}

static HRESULT WINAPI glyphrunanalysis_QueryInterface(IDWriteGlyphRunAnalysis *iface, REFIID riid, void **ppv)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), ppv);

    if (IsEqualIID(riid, &IID_IDWriteGlyphRunAnalysis) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *ppv = iface;
        IDWriteGlyphRunAnalysis_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI glyphrunanalysis_AddRef(IDWriteGlyphRunAnalysis *iface)
{
    struct dwrite_glyphrunanalysis *analysis = impl_from_IDWriteGlyphRunAnalysis(iface);
    ULONG refcount = InterlockedIncrement(&analysis->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI glyphrunanalysis_Release(IDWriteGlyphRunAnalysis *iface)
{
    struct dwrite_glyphrunanalysis *analysis = impl_from_IDWriteGlyphRunAnalysis(iface);
    ULONG refcount = InterlockedDecrement(&analysis->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    if (!refcount)
    {
        if (analysis->run.fontFace)
            IDWriteFontFace_Release(analysis->run.fontFace);
        free(analysis->glyphs);
        free(analysis->origins);
        free(analysis->bitmap);
        free(analysis);
    }

    return refcount;
}

static BOOL is_gdi_rendering_mode(DWRITE_RENDERING_MODE1 mode)
{
    return mode == DWRITE_RENDERING_MODE1_GDI_CLASSIC || mode == DWRITE_RENDERING_MODE1_GDI_NATURAL;
}

static void glyphrunanalysis_get_glyph_origin(const struct dwrite_glyphrunanalysis *analysis, UINT32 i,
        struct dwrite_glyphbitmap *bitmap, POINT *origin)
{
    float x = analysis->origins[i].x, y = analysis->origins[i].y;
    BOOL gdi_mode = is_gdi_rendering_mode(analysis->rendering_mode);
    BOOL snap_x = gdi_mode || analysis->rendering_mode == DWRITE_RENDERING_MODE1_ALIASED;
    BOOL snap_y = analysis->sampling ? gdi_mode : analysis->gridfit;

    origin->x = (LONG)floorf(snap_x ? x + 0.5f : x);
    origin->y = (LONG)floorf(snap_y ? y + 0.5f : y);
    bitmap->offset_x = snap_x ? 0.0f : x - origin->x;
    bitmap->offset_y = snap_y ? 0.0f : y - origin->y;
}

static void glyphrunanalysis_get_texturebounds(struct dwrite_glyphrunanalysis *analysis, RECT *bounds)
{
    const struct dwrite_sample_grid grid = dwrite_get_sample_grid(analysis->sampling);
    struct dwrite_glyphbitmap glyph_bitmap;
    UINT32 i;

    if (analysis->flags & RUNANALYSIS_BOUNDS_READY) {
        *bounds = analysis->bounds;
        return;
    }

    memset(&glyph_bitmap, 0, sizeof(glyph_bitmap));
    glyph_bitmap.simulations = analysis->simulations;
    glyph_bitmap.emsize = analysis->run.fontEmSize;
    glyph_bitmap.gridfit = analysis->gridfit;
    glyph_bitmap.sampling = analysis->sampling;
    if (analysis->flags & RUNANALYSIS_USE_TRANSFORM)
        glyph_bitmap.m = &analysis->m;

    for (i = 0; i < analysis->run.glyphCount; i++) {
        RECT *bbox = &glyph_bitmap.bbox;
        size_t bitmap_size;
        unsigned int rows;
        POINT origin;

        glyph_bitmap.glyph = analysis->run.glyphIndices[i];
        glyphrunanalysis_get_glyph_origin(analysis, i, &glyph_bitmap, &origin);
        dwrite_fontface_get_glyph_bbox(analysis->run.fontFace, &glyph_bitmap);

        if (grid.horizontal)
            bitmap_size = get_sample_size(bbox, grid, &glyph_bitmap.pitch, &rows);
        else
            bitmap_size = get_glyph_bitmap_pitch(analysis->rendering_mode, bbox->right - bbox->left) *
                    (bbox->bottom - bbox->top);
        if (bitmap_size > analysis->max_glyph_bitmap_size)
            analysis->max_glyph_bitmap_size = bitmap_size;

        OffsetRect(bbox, origin.x, origin.y);
        UnionRect(&analysis->bounds, &analysis->bounds, bbox);
    }

    analysis->flags |= RUNANALYSIS_BOUNDS_READY;
    *bounds = analysis->bounds;
}

static HRESULT WINAPI glyphrunanalysis_GetAlphaTextureBounds(IDWriteGlyphRunAnalysis *iface,
        DWRITE_TEXTURE_TYPE type, RECT *bounds)
{
    struct dwrite_glyphrunanalysis *analysis = impl_from_IDWriteGlyphRunAnalysis(iface);

    TRACE("%p, %d, %p.\n", iface, type, bounds);

    if ((UINT32)type > DWRITE_TEXTURE_CLEARTYPE_3x1) {
        SetRectEmpty(bounds);
        return E_INVALIDARG;
    }

    if (type != analysis->texture_type)
    {
        SetRectEmpty(bounds);
        return S_OK;
    }

    glyphrunanalysis_get_texturebounds(analysis, bounds);
    return S_OK;
}

static inline BYTE *get_pixel_ptr(BYTE *ptr, DWRITE_TEXTURE_TYPE type, const RECT *runbounds, const RECT *bounds)
{
    if (type == DWRITE_TEXTURE_CLEARTYPE_3x1)
        return ptr + (runbounds->top - bounds->top) * (bounds->right - bounds->left) * 3 +
            (runbounds->left - bounds->left) * 3;
    else
        return ptr + (runbounds->top - bounds->top) * (bounds->right - bounds->left) +
            runbounds->left - bounds->left;
}

static void filter_cleartype_samples(const BYTE *samples, int pitch, unsigned int width, unsigned int height,
        unsigned int vertical_samples, BYTE *dst)
{
    static const BYTE natural_weights[] = {1};
    static const BYTE symmetric_weights[] = {4, 9, 10, 9, 4};
    const BOOL natural = vertical_samples == CLEARTYPE_NATURAL_VERTICAL_SAMPLES;
    const BYTE *weights = natural ? natural_weights : symmetric_weights;
    const unsigned int normalization = CLEARTYPE_HORIZONTAL_SAMPLES * (natural ? 1 : 36);
    unsigned int y, channel, row, sample;

    for (y = 0; y < height; ++y)
    {
        const BYTE *src = samples + (size_t)y * vertical_samples * pitch;

        for (channel = 0; channel < width * 3; ++channel)
        {
            unsigned int alpha = 0;

            for (row = 0; row < vertical_samples; ++row)
            {
                const BYTE *coverage = src + (size_t)row * pitch + channel * CLEARTYPE_CHANNEL_STEP;

                for (sample = 0; sample < CLEARTYPE_HORIZONTAL_SAMPLES; ++sample)
                    alpha += coverage[sample] * weights[row];
            }
            *dst++ = (alpha + normalization / 2) / normalization;
        }
    }
}

static void filter_grayscale_samples(const BYTE *samples, int pitch, unsigned int width, unsigned int height,
        struct dwrite_sample_grid grid, BYTE *dst)
{
    const unsigned int rows = grid.downsampled ? 1 : grid.vertical;
    const unsigned int count = grid.horizontal * rows;
    unsigned int x, y, row, sample;

    for (y = 0; y < height; ++y)
    {
        const BYTE *src = samples + (size_t)y * grid.vertical * pitch;

        for (x = 0; x < width; ++x)
        {
            unsigned int alpha = 0;

            for (row = 0; row < rows; ++row)
            {
                const BYTE *coverage = src + (size_t)row * pitch + x * grid.horizontal;

                for (sample = 0; sample < grid.horizontal; ++sample)
                    alpha += coverage[sample];
            }
            *dst++ = (alpha + count / 2) / count;
        }
    }
}

static HRESULT glyphrunanalysis_render_sampled(struct dwrite_glyphrunanalysis *analysis)
{
    struct dwrite_fontface *fontface = unsafe_impl_from_IDWriteFontFace(analysis->run.fontFace);
    struct dwrite_glyphbitmap glyph = {0};
    const RECT *bounds = &analysis->bounds;
    const struct dwrite_sample_grid grid = dwrite_get_sample_grid(analysis->sampling);
    const unsigned int channels = analysis->texture_type == DWRITE_TEXTURE_CLEARTYPE_3x1 ? 3 : 1;
    unsigned int width, height, rows, i;
    size_t size;
    BYTE *samples;
    int pitch;

    if (!(size = get_sample_size(bounds, grid, &pitch, &rows)))
        return E_OUTOFMEMORY;
    if (!(samples = calloc(1, size)))
        return E_OUTOFMEMORY;
    if (!(glyph.buf = malloc(analysis->max_glyph_bitmap_size)))
    {
        free(samples);
        return E_OUTOFMEMORY;
    }
    width = bounds->right - bounds->left;
    height = bounds->bottom - bounds->top;
    if (!(analysis->bitmap = malloc((size_t)width * height * channels)))
    {
        free(glyph.buf);
        free(samples);
        return E_OUTOFMEMORY;
    }

    glyph.simulations = analysis->simulations;
    glyph.emsize = analysis->run.fontEmSize;
    glyph.gridfit = analysis->gridfit;
    glyph.sampling = analysis->sampling;
    if (analysis->flags & RUNANALYSIS_USE_TRANSFORM)
        glyph.m = &analysis->m;

    for (i = 0; i < analysis->run.glyphCount; ++i)
    {
        BYTE *dst;
        unsigned int x, y, is_1bpp;
        POINT origin;

        glyph.glyph = analysis->run.glyphIndices[i];
        glyphrunanalysis_get_glyph_origin(analysis, i, &glyph, &origin);
        dwrite_fontface_get_glyph_bbox(analysis->run.fontFace, &glyph);
        if (!(size = get_sample_size(&glyph.bbox, grid, &glyph.pitch, &rows)))
            continue;
        memset(glyph.buf, 0, size);
        if (FAILED(dwrite_fontface_get_glyph_bitmap(fontface, analysis->rendering_mode, &is_1bpp, &glyph)))
        {
            WARN("Failed to render glyph[%u] = %#x.\n", i, glyph.glyph);
            continue;
        }

        OffsetRect(&glyph.bbox, origin.x, origin.y);
        dst = samples + (size_t)(glyph.bbox.top - bounds->top) * grid.vertical * pitch +
                (size_t)(glyph.bbox.left - bounds->left) * grid.horizontal;
        for (y = 0; y < rows; ++y)
        {
            BYTE *dst_row = dst + (size_t)y * pitch;
            const BYTE *src_row = glyph.buf + (size_t)y * glyph.pitch;

            for (x = 0; x < glyph.pitch; ++x)
                dst_row[x] = max(dst_row[x], src_row[x]);
        }
    }
    if (channels == 3)
        filter_cleartype_samples(samples, pitch, width, height, grid.vertical, analysis->bitmap);
    else
        filter_grayscale_samples(samples, pitch, width, height, grid, analysis->bitmap);
    free(glyph.buf);
    free(samples);
    return S_OK;
}

static HRESULT glyphrunanalysis_render(struct dwrite_glyphrunanalysis *analysis)
{
    static const BYTE masks[8] = {0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01};
    struct dwrite_fontface *fontface = unsafe_impl_from_IDWriteFontFace(analysis->run.fontFace);
    struct dwrite_glyphbitmap glyph_bitmap;
    D2D_POINT_2F origin;
    UINT32 i, size;
    RECT *bbox;

    if (analysis->sampling)
    {
        HRESULT hr = glyphrunanalysis_render_sampled(analysis);
        if (FAILED(hr))
            return hr;
        goto rendered;
    }

    size = (analysis->bounds.right - analysis->bounds.left)*(analysis->bounds.bottom - analysis->bounds.top);
    if (analysis->texture_type == DWRITE_TEXTURE_CLEARTYPE_3x1)
        size *= 3;
    if (!(analysis->bitmap = calloc(1, size)))
    {
        WARN("Failed to allocate run bitmap, %s, type %s.\n", wine_dbgstr_rect(&analysis->bounds),
                analysis->texture_type == DWRITE_TEXTURE_CLEARTYPE_3x1 ? "3x1" : "1x1");
        return E_OUTOFMEMORY;
    }

    origin.x = origin.y = 0.0f;

    memset(&glyph_bitmap, 0, sizeof(glyph_bitmap));
    glyph_bitmap.simulations = analysis->simulations;
    glyph_bitmap.emsize = analysis->run.fontEmSize;
    glyph_bitmap.gridfit = analysis->gridfit;
    if (analysis->flags & RUNANALYSIS_USE_TRANSFORM)
        glyph_bitmap.m = &analysis->m;
    if (!(glyph_bitmap.buf = malloc(analysis->max_glyph_bitmap_size)))
        return E_OUTOFMEMORY;

    bbox = &glyph_bitmap.bbox;

    for (i = 0; i < analysis->run.glyphCount; ++i)
    {
        BYTE *src = glyph_bitmap.buf, *dst;
        int x, y, width, height;
        unsigned int is_1bpp;
        POINT origin;

        glyph_bitmap.glyph = analysis->run.glyphIndices[i];
        glyphrunanalysis_get_glyph_origin(analysis, i, &glyph_bitmap, &origin);
        dwrite_fontface_get_glyph_bbox(analysis->run.fontFace, &glyph_bitmap);

        if (IsRectEmpty(bbox))
            continue;

        width = bbox->right - bbox->left;
        height = bbox->bottom - bbox->top;

        glyph_bitmap.pitch = get_glyph_bitmap_pitch(analysis->rendering_mode, width);
        memset(src, 0, height * glyph_bitmap.pitch);

        if (FAILED(dwrite_fontface_get_glyph_bitmap(fontface, analysis->rendering_mode, &is_1bpp, &glyph_bitmap)))
        {
            WARN("Failed to render glyph[%u] = %#x.\n", i, glyph_bitmap.glyph);
            continue;
        }

        OffsetRect(bbox, origin.x, origin.y);

        /* blit to analysis bitmap */
        dst = get_pixel_ptr(analysis->bitmap, analysis->texture_type, bbox, &analysis->bounds);

        if (is_1bpp) {
            /* convert 1bpp to 8bpp/24bpp */
            if (analysis->texture_type == DWRITE_TEXTURE_CLEARTYPE_3x1) {
                for (y = 0; y < height; y++) {
                    for (x = 0; x < width; x++)
                        if (src[x / 8] & masks[x % 8])
                            dst[3*x] = dst[3*x+1] = dst[3*x+2] = DWRITE_ALPHA_MAX;
                    src += glyph_bitmap.pitch;
                    dst += (analysis->bounds.right - analysis->bounds.left) * 3;
                }
            }
            else {
                for (y = 0; y < height; y++) {
                    for (x = 0; x < width; x++)
                        if (src[x / 8] & masks[x % 8])
                            dst[x] = DWRITE_ALPHA_MAX;
                    src += glyph_bitmap.pitch;
                    dst += analysis->bounds.right - analysis->bounds.left;
                }
            }
        }
        else {
            if (analysis->texture_type == DWRITE_TEXTURE_CLEARTYPE_3x1) {
                for (y = 0; y < height; y++) {
                    for (x = 0; x < width; x++)
                        dst[3*x] = dst[3*x+1] = dst[3*x+2] = src[x] | dst[3*x];
                    src += glyph_bitmap.pitch;
                    dst += (analysis->bounds.right - analysis->bounds.left) * 3;
                }
            }
            else {
                for (y = 0; y < height; y++) {
                    for (x = 0; x < width; x++)
                        dst[x] |= src[x];
                    src += glyph_bitmap.pitch;
                    dst += analysis->bounds.right - analysis->bounds.left;
                }
            }
        }
    }
    free(glyph_bitmap.buf);

rendered:
    analysis->flags |= RUNANALYSIS_BITMAP_READY;

    /* we don't need this anymore */
    free(analysis->glyphs);
    free(analysis->origins);
    IDWriteFontFace_Release(analysis->run.fontFace);

    analysis->glyphs = NULL;
    analysis->origins = NULL;
    analysis->run.glyphIndices = NULL;
    analysis->run.fontFace = NULL;

    return S_OK;
}

static HRESULT WINAPI glyphrunanalysis_CreateAlphaTexture(IDWriteGlyphRunAnalysis *iface, DWRITE_TEXTURE_TYPE type,
    RECT const *bounds, BYTE *bitmap, UINT32 size)
{
    struct dwrite_glyphrunanalysis *analysis = impl_from_IDWriteGlyphRunAnalysis(iface);
    UINT32 required;
    RECT runbounds;

    TRACE("%p, %d, %s, %p, %u.\n", iface, type, wine_dbgstr_rect(bounds), bitmap, size);

    if (!bounds || !bitmap || (UINT32)type > DWRITE_TEXTURE_CLEARTYPE_3x1 || IsRectEmpty(bounds))
        return E_INVALIDARG;

#ifdef __LIBERNT__
    /* A ClearType texture from an analysis that has none fails before the buffer size is checked */
    if (type == DWRITE_TEXTURE_CLEARTYPE_3x1 && analysis->texture_type != type)
        return DWRITE_E_UNSUPPORTEDOPERATION;

    /* make sure buffer is large enough for requested texture type */
    required = (bounds->right - bounds->left) * (bounds->bottom - bounds->top);
    if (type == DWRITE_TEXTURE_CLEARTYPE_3x1)
        required *= 3;
#else
    /* make sure buffer is large enough for requested texture type */
    required = (bounds->right - bounds->left) * (bounds->bottom - bounds->top);
    if (analysis->texture_type == DWRITE_TEXTURE_CLEARTYPE_3x1)
        required *= 3;
#endif

    if (size < required)
        return E_NOT_SUFFICIENT_BUFFER;

#ifndef __LIBERNT__
    if (analysis->texture_type != type)
        return DWRITE_E_UNSUPPORTEDOPERATION;
#endif

    memset(bitmap, 0, size);
    if (analysis->texture_type != type)
        return S_OK;

    glyphrunanalysis_get_texturebounds(analysis, &runbounds);
    if (IntersectRect(&runbounds, &runbounds, bounds))
    {
        int pixel_size = type == DWRITE_TEXTURE_CLEARTYPE_3x1 ? 3 : 1;
        int src_width = (analysis->bounds.right - analysis->bounds.left) * pixel_size;
        int dst_width = (bounds->right - bounds->left) * pixel_size;
        int draw_width = (runbounds.right - runbounds.left) * pixel_size;
        BYTE *src, *dst;
        int y;

        if (!(analysis->flags & RUNANALYSIS_BITMAP_READY))
        {
            HRESULT hr;

            if (FAILED(hr = glyphrunanalysis_render(analysis)))
                return hr;
        }

        src = get_pixel_ptr(analysis->bitmap, type, &runbounds, &analysis->bounds);
        dst = get_pixel_ptr(bitmap, type, &runbounds, bounds);

        for (y = 0; y < runbounds.bottom - runbounds.top; y++) {
            memcpy(dst, src, draw_width);
            src += src_width;
            dst += dst_width;
        }
    }

    return S_OK;
}

static HRESULT WINAPI glyphrunanalysis_GetAlphaBlendParams(IDWriteGlyphRunAnalysis *iface, IDWriteRenderingParams *params,
    FLOAT *gamma, FLOAT *contrast, FLOAT *cleartypelevel)
{
    struct dwrite_glyphrunanalysis *analysis = impl_from_IDWriteGlyphRunAnalysis(iface);

    TRACE("%p, %p, %p, %p, %p.\n", iface, params, gamma, contrast, cleartypelevel);

    if (!params)
        return E_INVALIDARG;

    if (analysis->aa_mode == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE)
    {
        IDWriteRenderingParams1 *params1;

        *gamma = IDWriteRenderingParams_GetGamma(params);
        if (analysis->rendering_mode != DWRITE_RENDERING_MODE1_ALIASED &&
                SUCCEEDED(IDWriteRenderingParams_QueryInterface(params, &IID_IDWriteRenderingParams1, (void **)&params1)))
        {
            *contrast = IDWriteRenderingParams1_GetGrayscaleEnhancedContrast(params1);
            IDWriteRenderingParams1_Release(params1);
        }
        else
            *contrast = IDWriteRenderingParams_GetEnhancedContrast(params);
        *cleartypelevel = 0.0f;
        return S_OK;
    }

    switch (analysis->rendering_mode)
    {
    case DWRITE_RENDERING_MODE1_GDI_CLASSIC:
    case DWRITE_RENDERING_MODE1_GDI_NATURAL:
    {
        UINT value = 0;
        SystemParametersInfoW(SPI_GETFONTSMOOTHINGCONTRAST, 0, &value, 0);
        *gamma = (FLOAT)value / 1000.0f;
        *contrast = 0.0f;
        *cleartypelevel = 1.0f;
        break;
    }
    case DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED:
        WARN("NATURAL_SYMMETRIC_DOWNSAMPLED mode is ignored.\n");
        /* fallthrough */
    case DWRITE_RENDERING_MODE1_ALIASED:
    case DWRITE_RENDERING_MODE1_NATURAL:
    case DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC:
        *gamma = IDWriteRenderingParams_GetGamma(params);
        *contrast = IDWriteRenderingParams_GetEnhancedContrast(params);
        *cleartypelevel = IDWriteRenderingParams_GetClearTypeLevel(params);
        break;
    default:
        ;
    }

    return S_OK;
}

static const IDWriteGlyphRunAnalysisVtbl glyphrunanalysisvtbl =
{
    glyphrunanalysis_QueryInterface,
    glyphrunanalysis_AddRef,
    glyphrunanalysis_Release,
    glyphrunanalysis_GetAlphaTextureBounds,
    glyphrunanalysis_CreateAlphaTexture,
    glyphrunanalysis_GetAlphaBlendParams
};

static inline void transform_point(D2D_POINT_2F *point, const DWRITE_MATRIX *m)
{
    D2D_POINT_2F ret;
    ret.x = point->x * m->m11 + point->y * m->m21 + m->dx;
    ret.y = point->x * m->m12 + point->y * m->m22 + m->dy;
    *point = ret;
}

float fontface_get_scaled_design_advance(struct dwrite_fontface *fontface, DWRITE_MEASURING_MODE measuring_mode,
        float emsize, float ppdip, const DWRITE_MATRIX *transform, UINT16 glyph, BOOL is_sideways,
        BOOL use_nonuniform_scale)
{
    unsigned int upem = fontface->metrics.designUnitsPerEm;
    BOOL nonuniform = FALSE, use_design_height = FALSE;
    enum upright_gdi_fit fit_upright_width = UPRIGHT_GDI_FIT_NONE;
    float scale_x, scale_y, upright_hint_ppem = 0.0f;
    int advance;

    if (measuring_mode != DWRITE_MEASURING_MODE_NATURAL)
    {
        if (!is_sideways && use_nonuniform_scale)
        {
            if (fontface_has_oblique_gdi_design_advance(fontface) &&
                    fontface_has_untransformed_gdi_design_size(fontface, emsize, ppdip, transform))
            {
                dwritefontface1_GetDesignGlyphAdvances(&fontface->IDWriteFontFace7_iface, 1, &glyph, &advance, FALSE);
                return advance;
            }
            fit_upright_width = fontface_get_upright_gdi_fit_ppem(fontface, emsize, ppdip, transform, &upright_hint_ppem);
        }
        use_nonuniform_scale = use_nonuniform_scale && (is_sideways || fit_upright_width);
        ppdip *= fontface_get_gdi_transform_scale(transform, is_sideways && use_nonuniform_scale,
                use_nonuniform_scale ? &nonuniform : NULL);
        if (!is_sideways && emsize > 0.0f && ppdip > 0.0f &&
                fontface_has_regular_gdi_design_advance(fontface, emsize * ppdip, transform))
        {
            dwritefontface1_GetDesignGlyphAdvances(&fontface->IDWriteFontFace7_iface, 1, &glyph, &advance, FALSE);
            return advance / ppdip;
        }
        use_design_height = is_sideways && use_nonuniform_scale &&
                (fontface->glyph_image_formats & DWRITE_GLYPH_IMAGE_FORMATS_CFF) &&
                fontface_get_gdi_transform_scales(transform, &scale_x, &scale_y);
    }

    EnterCriticalSection(&fontface->cs);
    if (fit_upright_width)
        advance = fontface_get_fitted_gdi_advance(fontface, upright_hint_ppem, glyph,
                measuring_mode == DWRITE_MEASURING_MODE_GDI_NATURAL, TRUE, fit_upright_width == UPRIGHT_GDI_FIT_HINTED);
    else
        advance = fontface_get_design_advance(fontface, measuring_mode, emsize * ppdip, glyph, is_sideways, nonuniform,
                use_design_height);
    LeaveCriticalSection(&fontface->cs);

    switch (measuring_mode)
    {
        case DWRITE_MEASURING_MODE_NATURAL:
            return (float)advance * emsize / (float)upem;
        case DWRITE_MEASURING_MODE_GDI_NATURAL:
        case DWRITE_MEASURING_MODE_GDI_CLASSIC:
            if (!(ppdip > 0.0f)) return 0.0f;
            if (nonuniform) return advance * (emsize / upem);
            return floorf(advance * emsize * ppdip / upem + 0.5f) * (1.0f / ppdip);
        default:
            WARN("Unknown measuring mode %u.\n", measuring_mode);
            return 0.0f;
    }
}

HRESULT create_glyphrunanalysis(const struct glyphrunanalysis_desc *desc, IDWriteGlyphRunAnalysis **ret)
{
    struct dwrite_glyphrunanalysis *analysis;
    BOOL gdi_cleartype;
    unsigned int i;

    *ret = NULL;

    /* Check rendering, antialiasing, measuring, and grid fitting modes. */
    if ((UINT32)desc->rendering_mode > DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED ||
            (desc->rendering_mode == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED &&
                    desc->aa_mode != DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE) ||
            desc->rendering_mode == DWRITE_RENDERING_MODE1_OUTLINE ||
            desc->rendering_mode == DWRITE_RENDERING_MODE1_DEFAULT)
        return E_INVALIDARG;

    if ((UINT32)desc->aa_mode > DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE)
        return E_INVALIDARG;

    if ((UINT32)desc->gridfit_mode > DWRITE_GRID_FIT_MODE_ENABLED)
        return E_INVALIDARG;

    if ((UINT32)desc->measuring_mode > DWRITE_MEASURING_MODE_GDI_NATURAL)
        return E_INVALIDARG;

    if (!(analysis = calloc(1, sizeof(*analysis))))
        return E_OUTOFMEMORY;

    analysis->IDWriteGlyphRunAnalysis_iface.lpVtbl = &glyphrunanalysisvtbl;
    analysis->refcount = 1;
    analysis->rendering_mode = desc->rendering_mode;
    analysis->aa_mode = desc->aa_mode;
    analysis->simulations = IDWriteFontFace_GetSimulations(desc->run->fontFace);
    if (desc->gridfit_mode == DWRITE_GRID_FIT_MODE_DEFAULT)
    {
        const struct dwrite_fonttable *gasp = get_fontface_gasp(unsafe_impl_from_IDWriteFontFace(desc->run->fontFace));

        analysis->gridfit = desc->rendering_mode == DWRITE_RENDERING_MODE1_ALIASED ||
                desc->rendering_mode == DWRITE_RENDERING_MODE1_GDI_CLASSIC ||
                desc->rendering_mode == DWRITE_RENDERING_MODE1_GDI_NATURAL ||
                desc->measuring_mode != DWRITE_MEASURING_MODE_NATURAL || !gasp->exists ||
                (opentype_get_gasp_flags(gasp, desc->run->fontEmSize) & (GASP_GRIDFIT | GASP_SYMMETRIC_GRIDFIT));
    }
    else
        analysis->gridfit = desc->gridfit_mode == DWRITE_GRID_FIT_MODE_ENABLED;

    if (desc->rendering_mode == DWRITE_RENDERING_MODE1_ALIASED
            || desc->aa_mode == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE)
        analysis->texture_type = DWRITE_TEXTURE_ALIASED_1x1;
    else
        analysis->texture_type = DWRITE_TEXTURE_CLEARTYPE_3x1;

    gdi_cleartype = is_gdi_rendering_mode(analysis->rendering_mode) &&
            analysis->texture_type == DWRITE_TEXTURE_CLEARTYPE_3x1;
    if ((gdi_cleartype || !analysis->gridfit || analysis->aa_mode == DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE) &&
            (unsafe_impl_from_IDWriteFontFace(desc->run->fontFace)->glyph_image_formats &
                    (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_CFF)))
    {
        if (gdi_cleartype)
            analysis->sampling = DWRITE_GLYPH_BBOX_CLEARTYPE_NATURAL;
        else if (analysis->rendering_mode == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED)
            analysis->sampling = desc->run->glyphCount > 1 ? DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED_RUN :
                    DWRITE_GLYPH_BBOX_GRAYSCALE_DOWNSAMPLED;
    }

    if ((analysis->rendering_mode == DWRITE_RENDERING_MODE1_NATURAL ||
            analysis->rendering_mode == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC) &&
            (unsafe_impl_from_IDWriteFontFace(desc->run->fontFace)->glyph_image_formats &
                    (DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_CFF)))
    {
        BOOL symmetric = analysis->rendering_mode == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;

        if (analysis->texture_type == DWRITE_TEXTURE_CLEARTYPE_3x1)
            analysis->sampling = symmetric ? DWRITE_GLYPH_BBOX_CLEARTYPE_SYMMETRIC : DWRITE_GLYPH_BBOX_CLEARTYPE_NATURAL;
        else
            analysis->sampling = symmetric ? DWRITE_GLYPH_BBOX_GRAYSCALE_SYMMETRIC : DWRITE_GLYPH_BBOX_GRAYSCALE_NATURAL;
    }

    analysis->run = *desc->run;
    IDWriteFontFace_AddRef(analysis->run.fontFace);
    analysis->glyphs = calloc(desc->run->glyphCount, sizeof(*analysis->glyphs));
    analysis->origins = calloc(desc->run->glyphCount, sizeof(*analysis->origins));

    if (!analysis->glyphs || !analysis->origins)
    {
        free(analysis->glyphs);
        free(analysis->origins);

        analysis->glyphs = NULL;
        analysis->origins = NULL;

        IDWriteGlyphRunAnalysis_Release(&analysis->IDWriteGlyphRunAnalysis_iface);
        return E_OUTOFMEMORY;
    }

    /* check if transform is usable */
    if (desc->transform && memcmp(desc->transform, &identity, sizeof(*desc->transform))) {
        analysis->m = *desc->transform;
        analysis->flags |= RUNANALYSIS_USE_TRANSFORM;
    }

    analysis->run.glyphIndices = analysis->glyphs;
    memcpy(analysis->glyphs, desc->run->glyphIndices, desc->run->glyphCount*sizeof(*desc->run->glyphIndices));

    compute_glyph_origins(desc->run, desc->measuring_mode, desc->origin, desc->transform, analysis->origins);
    if (analysis->flags & RUNANALYSIS_USE_TRANSFORM)
    {
        for (i = 0; i < desc->run->glyphCount; ++i)
            transform_point(&analysis->origins[i], &analysis->m);
    }

    if ((analysis->flags & RUNANALYSIS_USE_TRANSFORM) && !desc->run->isSideways &&
            !analysis->simulations && desc->measuring_mode == DWRITE_MEASURING_MODE_NATURAL &&
            analysis->sampling && !analysis->gridfit &&
            (unsafe_impl_from_IDWriteFontFace(desc->run->fontFace)->glyph_image_formats &
             DWRITE_GLYPH_IMAGE_FORMATS_CFF) && !analysis->m.m12 && !analysis->m.m21 &&
            analysis->m.m11 == analysis->m.m22 && analysis->m.m11 > 0.0f)
    {
        const struct dwrite_sample_grid grid = dwrite_get_sample_grid(analysis->sampling);
        float size = analysis->run.fontEmSize * analysis->m.m11;

        if (size > 0.0f && isfinite(size) && size < (double)LONG_MAX / (64 * grid.horizontal))
        {
            analysis->run.fontEmSize = size;
            analysis->flags &= ~RUNANALYSIS_USE_TRANSFORM;
        }
    }

    if (desc->run->isSideways)
    {
        const DWRITE_MATRIX m = analysis->flags & RUNANALYSIS_USE_TRANSFORM ? analysis->m : identity;
        const float slope = analysis->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE ? 87.0f / 256.0f : 0.0f;

        analysis->m = (DWRITE_MATRIX){ slope * m.m11 - m.m21, slope * m.m12 - m.m22, m.m11, m.m12, 0.0f, 0.0f };
        analysis->flags |= RUNANALYSIS_USE_TRANSFORM;
        analysis->simulations &= ~DWRITE_FONT_SIMULATIONS_OBLIQUE;
    }

    *ret = &analysis->IDWriteGlyphRunAnalysis_iface;
    return S_OK;
}

/* IDWriteColorGlyphRunEnumerator1 */
static HRESULT WINAPI colorglyphenum_QueryInterface(IDWriteColorGlyphRunEnumerator1 *iface, REFIID riid, void **ppv)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), ppv);

    if (IsEqualIID(riid, &IID_IDWriteColorGlyphRunEnumerator1) ||
        IsEqualIID(riid, &IID_IDWriteColorGlyphRunEnumerator) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *ppv = iface;
        IDWriteColorGlyphRunEnumerator1_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI colorglyphenum_AddRef(IDWriteColorGlyphRunEnumerator1 *iface)
{
    struct dwrite_colorglyphenum *glyphenum = impl_from_IDWriteColorGlyphRunEnumerator1(iface);
    ULONG refcount = InterlockedIncrement(&glyphenum->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI colorglyphenum_Release(IDWriteColorGlyphRunEnumerator1 *iface)
{
    struct dwrite_colorglyphenum *glyphenum = impl_from_IDWriteColorGlyphRunEnumerator1(iface);
    ULONG refcount = InterlockedDecrement(&glyphenum->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        free(glyphenum->advances);
        free(glyphenum->color_advances);
        free(glyphenum->offsets);
        free(glyphenum->color_offsets);
        free(glyphenum->glyphindices);
        free(glyphenum->glyphs);
        if (glyphenum->colr.context)
            IDWriteFontFace7_ReleaseFontTable(glyphenum->fontface, glyphenum->colr.context);
        IDWriteFontFace7_Release(glyphenum->fontface);
        free(glyphenum);
    }

    return refcount;
}

static void colorglyphenum_build_regular_run(struct dwrite_colorglyphenum *glyphenum)
{
    DWRITE_COLOR_GLYPH_RUN1 *colorrun = &glyphenum->colorrun;
    UINT32 i;

    for (i = 0; i < glyphenum->glyph_count; ++i)
        glyphenum->glyphindices[i] = glyphenum->glyphs[i].format ? 1 : glyphenum->glyphs[i].index;
    memcpy(glyphenum->color_advances, glyphenum->advances, glyphenum->glyph_count * sizeof(*glyphenum->advances));
    if (glyphenum->offsets)
        memcpy(glyphenum->color_offsets, glyphenum->offsets, glyphenum->glyph_count * sizeof(*glyphenum->offsets));

    colorrun->baselineOriginX = glyphenum->origin.x;
    colorrun->glyphRun.glyphCount = glyphenum->glyph_count;
    colorrun->glyphImageFormat = glyphenum->outline_format;
    glyphenum->has_regular_glyphs = FALSE;
}

static void colorglyphenum_build_colr_run(struct dwrite_colorglyphenum *glyphenum)
{
    DWRITE_COLOR_GLYPH_RUN1 *colorrun = &glyphenum->colorrun;
    UINT32 i = glyphenum->position;
    struct dwrite_colorglyph *glyph = &glyphenum->glyphs[i].colr;

    colorrun->glyphImageFormat |= glyphenum->outline_format;
    colorrun->paletteIndex = glyph->palette_index;
    colorrun->glyphRun.glyphCount = 1;
    glyphenum->glyphindices[0] = glyph->glyph;
    if (glyphenum->offsets)
        glyphenum->color_offsets[0] = glyphenum->offsets[i];
    if (glyph->palette_index != 0xffff)
        IDWriteFontFace7_GetPaletteEntries(glyphenum->fontface, glyphenum->palette,
                glyph->palette_index, 1, &colorrun->runColor);

    opentype_colr_next_glyph(&glyphenum->colr, glyph);
    if (glyph->layer == glyph->num_layers)
    {
        glyphenum->distance += glyphenum->advances[i];
        ++glyphenum->position;
    }
}

static void colorglyphenum_build_image_run(struct dwrite_colorglyphenum *glyphenum)
{
    DWRITE_COLOR_GLYPH_RUN1 *colorrun = &glyphenum->colorrun;
    FLOAT previous_first_advance = glyphenum->color_advances[0], gap = 0.0f;
    UINT32 count = 0, i;

    for (i = glyphenum->position; i < glyphenum->glyph_count; ++i)
    {
        const struct color_run_glyph *glyph = &glyphenum->glyphs[i];
        FLOAT advance = glyphenum->advances[i];

        if (glyph->format && glyph->format != colorrun->glyphImageFormat)
            break;

        glyphenum->distance += advance;
        if (!glyph->format)
        {
            gap += advance;
            continue;
        }

        if (count)
            glyphenum->color_advances[count - 1] += gap;
        gap = 0.0f;
        glyphenum->glyphindices[count] = glyph->index;
        glyphenum->color_advances[count] = advance;
        if (glyphenum->offsets)
            glyphenum->color_offsets[count] = glyphenum->offsets[i];
        ++count;
    }

    if (count == 1)
        glyphenum->color_advances[0] = previous_first_advance;
    colorrun->glyphRun.glyphCount = count;
    colorrun->measuringMode = DWRITE_MEASURING_MODE_NATURAL;
    glyphenum->position = i;
}

static HRESULT WINAPI colorglyphenum_MoveNext(IDWriteColorGlyphRunEnumerator1 *iface, BOOL *has_run)
{
    struct dwrite_colorglyphenum *glyphenum = impl_from_IDWriteColorGlyphRunEnumerator1(iface);
    DWRITE_COLOR_GLYPH_RUN1 *colorrun = &glyphenum->colorrun;
    UINT32 i;

    TRACE("%p, %p.\n", iface, has_run);

    colorrun->glyphRun.glyphCount = 0;
    colorrun->paletteIndex = 0xffff;
    colorrun->measuringMode = glyphenum->measuring_mode;
    memset(&colorrun->runColor, 0, sizeof(colorrun->runColor));

    if (glyphenum->has_regular_glyphs)
        colorglyphenum_build_regular_run(glyphenum);
    else
    {
        for (i = glyphenum->position; i < glyphenum->glyph_count && !glyphenum->glyphs[i].format; ++i)
            glyphenum->distance += glyphenum->advances[i];
        glyphenum->position = i;

        if (i < glyphenum->glyph_count)
        {
            colorrun->baselineOriginX = glyphenum->origin.x + (colorrun->glyphRun.bidiLevel & 1 ?
                    -glyphenum->distance : glyphenum->distance);
            colorrun->glyphImageFormat = glyphenum->glyphs[i].format;
            if (colorrun->glyphImageFormat == DWRITE_GLYPH_IMAGE_FORMATS_COLR)
                colorglyphenum_build_colr_run(glyphenum);
            else
                colorglyphenum_build_image_run(glyphenum);
        }
    }

    *has_run = colorrun->glyphRun.glyphCount > 0;

    return S_OK;
}

static HRESULT colorglyphenum_get_current_run(const struct dwrite_colorglyphenum *glyphenum,
        DWRITE_COLOR_GLYPH_RUN1 const **run)
{
    if (glyphenum->colorrun.glyphRun.glyphCount == 0)
    {
        *run = NULL;
        return E_NOT_VALID_STATE;
    }

    *run = &glyphenum->colorrun;
    return S_OK;
}

static HRESULT WINAPI colorglyphenum_GetCurrentRun(IDWriteColorGlyphRunEnumerator1 *iface,
        DWRITE_COLOR_GLYPH_RUN const **run)
{
    struct dwrite_colorglyphenum *glyphenum = impl_from_IDWriteColorGlyphRunEnumerator1(iface);

    TRACE("%p, %p.\n", iface, run);

    return colorglyphenum_get_current_run(glyphenum, (DWRITE_COLOR_GLYPH_RUN1 const **)run);
}

static HRESULT WINAPI colorglyphenum1_GetCurrentRun(IDWriteColorGlyphRunEnumerator1 *iface,
        DWRITE_COLOR_GLYPH_RUN1 const **run)
{
    struct dwrite_colorglyphenum *glyphenum = impl_from_IDWriteColorGlyphRunEnumerator1(iface);

    TRACE("%p, %p.\n", iface, run);

    return colorglyphenum_get_current_run(glyphenum, run);
}

static const IDWriteColorGlyphRunEnumerator1Vtbl colorglyphenumvtbl =
{
    colorglyphenum_QueryInterface,
    colorglyphenum_AddRef,
    colorglyphenum_Release,
    colorglyphenum_MoveNext,
    colorglyphenum_GetCurrentRun,
    colorglyphenum1_GetCurrentRun,
};

static HRESULT get_color_run_image_format(struct dwrite_fontface *fontface, UINT16 glyph, UINT32 ppem,
        DWRITE_GLYPH_IMAGE_FORMATS formats, DWRITE_GLYPH_IMAGE_FORMATS *result)
{
    static const DWRITE_GLYPH_IMAGE_FORMATS bitmap_formats[] =
    {
        DWRITE_GLYPH_IMAGE_FORMATS_PNG,
        DWRITE_GLYPH_IMAGE_FORMATS_JPEG,
        DWRITE_GLYPH_IMAGE_FORMATS_TIFF,
        DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8,
    };
    IDWriteFontFace7 *face = &fontface->IDWriteFontFace7_iface;
    UINT32 best_ppem = 0;
    unsigned int i;

    *result = DWRITE_GLYPH_IMAGE_FORMATS_NONE;

    for (i = 0; i < ARRAY_SIZE(bitmap_formats); ++i)
    {
        DWRITE_GLYPH_IMAGE_DATA data;
        void *context;
        HRESULT hr;

        if (!(formats & bitmap_formats[i]))
            continue;
        hr = IDWriteFontFace7_GetGlyphImageData(face, glyph, ppem, bitmap_formats[i], &data, &context);
        if (SUCCEEDED(hr) && data.imageData && (!best_ppem || is_closer_bitmap_strike(data.pixelsPerEm, best_ppem, ppem)))
        {
            *result = bitmap_formats[i];
            best_ppem = data.pixelsPerEm;
        }
        IDWriteFontFace7_ReleaseGlyphImageData(face, context);
        if (FAILED(hr))
            return hr;
    }

    if (!*result && (formats & DWRITE_GLYPH_IMAGE_FORMATS_SVG) && opentype_get_svg_glyph(fontface, glyph, NULL) == S_OK)
        *result = DWRITE_GLYPH_IMAGE_FORMATS_SVG;

    return S_OK;
}

HRESULT create_colorglyphenum(D2D1_POINT_2F origin, const DWRITE_GLYPH_RUN *run,
        const DWRITE_GLYPH_RUN_DESCRIPTION *rundescr, DWRITE_GLYPH_IMAGE_FORMATS formats, DWRITE_MEASURING_MODE measuring_mode,
        const DWRITE_MATRIX *transform, unsigned int palette, IDWriteColorGlyphRunEnumerator1 **ret)
{
    const DWRITE_GLYPH_IMAGE_FORMATS outline_formats = DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE | DWRITE_GLYPH_IMAGE_FORMATS_CFF;
    struct dwrite_colorglyphenum *colorglyphenum;
    struct dwrite_fontface *fontface;
    BOOL has_colored_glyph = FALSE;
    unsigned int i;
    UINT32 ppem = 1;
    FLOAT scale, transformed_em;
    HRESULT hr;

    *ret = NULL;

    fontface = unsafe_impl_from_IDWriteFontFace(run->fontFace);
    formats &= fontface->glyph_image_formats;
    if ((formats & DWRITE_GLYPH_IMAGE_FORMATS_COLR) &&
            IDWriteFontFace7_GetColorPaletteCount(&fontface->IDWriteFontFace7_iface) <= palette)
        formats &= ~DWRITE_GLYPH_IMAGE_FORMATS_COLR;
    if (!(formats & ~outline_formats) || !run->glyphCount)
        return DWRITE_E_NOCOLOR;

    scale = fontface_transform_scale(transform);
    transformed_em = run->fontEmSize * scale;
    if (transformed_em >= 4294967296.0f)
        ppem = UINT_MAX;
    else if (transformed_em >= 1.0f)
        ppem = floorf(transformed_em + 0.5f);

    if (!(colorglyphenum = calloc(1, sizeof(*colorglyphenum))))
        return E_OUTOFMEMORY;

    colorglyphenum->IDWriteColorGlyphRunEnumerator1_iface.lpVtbl = &colorglyphenumvtbl;
    colorglyphenum->refcount = 1;
    colorglyphenum->origin = origin;
    colorglyphenum->fontface = &fontface->IDWriteFontFace7_iface;
    IDWriteFontFace7_AddRef(colorglyphenum->fontface);
    colorglyphenum->glyph_count = run->glyphCount;
    colorglyphenum->palette = palette;
    colorglyphenum->outline_format = formats & outline_formats;
    colorglyphenum->measuring_mode = measuring_mode;
    if (formats & DWRITE_GLYPH_IMAGE_FORMATS_COLR)
    {
        colorglyphenum->colr.exists = TRUE;
        get_fontface_table(colorglyphenum->fontface, MS_COLR_TAG, &colorglyphenum->colr);
    }

    if (!(colorglyphenum->glyphs = calloc(run->glyphCount, sizeof(*colorglyphenum->glyphs))))
    {
        hr = E_OUTOFMEMORY;
        goto failed;
    }

    for (i = 0; i < run->glyphCount; ++i)
    {
        struct color_run_glyph *glyph = &colorglyphenum->glyphs[i];

        glyph->index = run->glyphIndices[i];
        if (FAILED(hr = get_color_run_image_format(fontface, glyph->index, ppem, formats, &glyph->format)))
            goto failed;
        if (!glyph->format && colorglyphenum->colr.data &&
                opentype_get_colr_glyph(&colorglyphenum->colr, glyph->index, &glyph->colr) == S_OK && glyph->colr.num_layers)
            glyph->format = DWRITE_GLYPH_IMAGE_FORMATS_COLR;
        if (glyph->format)
            has_colored_glyph = TRUE;
        else
            colorglyphenum->has_regular_glyphs = TRUE;
    }

    if (!has_colored_glyph)
    {
        hr = DWRITE_E_NOCOLOR;
        goto failed;
    }

    if (!(colorglyphenum->advances = calloc(run->glyphCount, sizeof(*colorglyphenum->advances))) ||
            !(colorglyphenum->color_advances = calloc(run->glyphCount, sizeof(*colorglyphenum->color_advances))) ||
            !(colorglyphenum->glyphindices = calloc(run->glyphCount, sizeof(*colorglyphenum->glyphindices))))
    {
        hr = E_OUTOFMEMORY;
        goto failed;
    }
    if (run->glyphOffsets)
    {
        if (!(colorglyphenum->offsets = calloc(run->glyphCount, sizeof(*colorglyphenum->offsets))) ||
                !(colorglyphenum->color_offsets = calloc(run->glyphCount, sizeof(*colorglyphenum->color_offsets))))
        {
            hr = E_OUTOFMEMORY;
            goto failed;
        }
        memcpy(colorglyphenum->offsets, run->glyphOffsets, run->glyphCount * sizeof(*run->glyphOffsets));
    }

    if (run->glyphAdvances)
        memcpy(colorglyphenum->advances, run->glyphAdvances, run->glyphCount * sizeof(*run->glyphAdvances));
    else
    {
        UINT16 upem = fontface->metrics.designUnitsPerEm;
        BOOL use_bitmap_metrics = (fontface->sbix.data || fontface->cbdt_formats) &&
                !IDWriteFontFace7_HasVariations(colorglyphenum->fontface);
        BOOL gdi = measuring_mode == DWRITE_MEASURING_MODE_GDI_NATURAL ||
                measuring_mode == DWRITE_MEASURING_MODE_GDI_CLASSIC;

        for (i = 0; i < run->glyphCount; ++i)
        {
            UINT16 glyph = run->glyphIndices[i];
            FLOAT advance = 0.0f;

            if (!run->isSideways)
            {
                EnterCriticalSection(&fontface->cs);
                advance = fontface_get_design_advance(fontface, measuring_mode, transformed_em, glyph, FALSE, FALSE,
                        FALSE);
                LeaveCriticalSection(&fontface->cs);
            }

            if (run->isSideways || (!advance && use_bitmap_metrics))
            {
                advance = opentype_get_glyph_design_advance(fontface, glyph, run->isSideways);
                if (gdi && transformed_em > 0.0f)
                {
                    FLOAT pixels = floorf(advance * transformed_em / upem + 0.5f);
                    advance = floorf(pixels * upem / transformed_em + 0.5f);
                }
            }

            colorglyphenum->advances[i] = advance * run->fontEmSize / upem;
        }
    }
    colorglyphenum->color_advances[0] = colorglyphenum->advances[0];

    colorglyphenum->colorrun.baselineOriginY = origin.y;
    colorglyphenum->colorrun.glyphRun.fontFace = run->fontFace;
    colorglyphenum->colorrun.glyphRun.fontEmSize = run->fontEmSize;
    colorglyphenum->colorrun.glyphRun.glyphIndices = colorglyphenum->glyphindices;
    colorglyphenum->colorrun.glyphRun.glyphAdvances = colorglyphenum->color_advances;
    colorglyphenum->colorrun.glyphRun.glyphOffsets = colorglyphenum->color_offsets;
    colorglyphenum->colorrun.glyphRun.isSideways = run->isSideways;
    colorglyphenum->colorrun.glyphRun.bidiLevel = run->bidiLevel;

    *ret = &colorglyphenum->IDWriteColorGlyphRunEnumerator1_iface;
    return S_OK;

failed:
    IDWriteColorGlyphRunEnumerator1_Release(&colorglyphenum->IDWriteColorGlyphRunEnumerator1_iface);
    return hr;
}

/* IDWriteFontFaceReference */
static HRESULT WINAPI fontfacereference_QueryInterface(IDWriteFontFaceReference1 *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontFaceReference1) ||
            IsEqualIID(riid, &IID_IDWriteFontFaceReference) ||
            IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteFontFaceReference1_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *obj = NULL;

    return E_NOINTERFACE;
}

static ULONG WINAPI fontfacereference_AddRef(IDWriteFontFaceReference1 *iface)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);
    ULONG refcount = InterlockedIncrement(&reference->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI fontfacereference_Release(IDWriteFontFaceReference1 *iface)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);
    ULONG refcount = InterlockedDecrement(&reference->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        if (reference->system_alias)
            IDWriteLocalizedStrings_Release(reference->system_alias);
        IDWriteFontFile_Release(reference->file);
        IDWriteFactory7_Release(reference->factory);
        free(reference->axis_values);
        if (reference->fontset_entry)
            release_fontset_entry(reference->fontset_entry);
        free(reference);
    }

    return refcount;
}

static HRESULT WINAPI fontfacereference_CreateFontFace(IDWriteFontFaceReference1 *iface, IDWriteFontFace3 **fontface)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);

    TRACE("%p, %p.\n", iface, fontface);

    return IDWriteFontFaceReference1_CreateFontFaceWithSimulations(iface, reference->simulations, fontface);
}

static HRESULT WINAPI fontfacereference_CreateFontFaceWithSimulations(IDWriteFontFaceReference1 *iface,
    DWRITE_FONT_SIMULATIONS simulations, IDWriteFontFace3 **ret)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);
    DWRITE_FONT_FILE_TYPE file_type;
    struct fontface_desc desc = {0};
    BOOL is_supported;
    UINT32 face_num;
    HRESULT hr;

    TRACE("%p, %#x, %p.\n", iface, simulations, ret);

    if (reference->fontset_entry)
        return fontset_create_fontface(reference->factory, reference->fontset_entry, reference->system_alias,
                simulations, (IDWriteFontFace7 **)ret);

    hr = IDWriteFontFile_Analyze(reference->file, &is_supported, &file_type, &desc.face_type, &face_num);
    if (FAILED(hr))
        return hr;

#ifdef __LIBERNT__
    /* A reference to a face the file does not hold names no font in it */
    if (!is_supported || reference->index >= face_num)
        return DWRITE_E_FILEFORMAT;
#endif

    desc.system_alias = reference->system_alias;
    desc.factory = reference->factory;
    desc.file = reference->file;
    desc.index = reference->index;
    desc.simulations = simulations;
    desc.axis_values = reference->axis_values;
    desc.axis_value_count = reference->axis_values_count;
    return factory_create_fontface(&desc, (IDWriteFontFace7 **)ret);
}

static BOOL WINAPI fontfacereference_Equals(IDWriteFontFaceReference1 *iface, IDWriteFontFaceReference *ref)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);
    struct dwrite_fontfacereference *other = unsafe_impl_from_IDWriteFontFaceReference(ref);
    BOOL ret;

    TRACE("%p, %p.\n", iface, ref);

    ret = is_same_fontfile(reference->file, other->file) && reference->index == other->index &&
            reference->simulations == other->simulations && reference->axis_values_count == other->axis_values_count;
    if (ret && reference->axis_values_count)
        ret = !memcmp(reference->axis_values, other->axis_values,
                reference->axis_values_count * sizeof(*reference->axis_values));

    return ret;
}

static UINT32 WINAPI fontfacereference_GetFontFaceIndex(IDWriteFontFaceReference1 *iface)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);

    TRACE("%p.\n", iface);

    return reference->index;
}

static DWRITE_FONT_SIMULATIONS WINAPI fontfacereference_GetSimulations(IDWriteFontFaceReference1 *iface)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);

    TRACE("%p.\n", iface);

    return reference->simulations;
}

static HRESULT WINAPI fontfacereference_GetFontFile(IDWriteFontFaceReference1 *iface, IDWriteFontFile **file)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);
    IDWriteFontFileLoader *loader;
    const void *key;
    UINT32 key_size;
    HRESULT hr;

    TRACE("%p, %p.\n", iface, file);

    hr = IDWriteFontFile_GetReferenceKey(reference->file, &key, &key_size);
    if (FAILED(hr))
        return hr;

    hr = IDWriteFontFile_GetLoader(reference->file, &loader);
    if (FAILED(hr))
        return hr;

    hr = IDWriteFactory7_CreateCustomFontFileReference(reference->factory, key, key_size, loader, file);
    IDWriteFontFileLoader_Release(loader);

    return hr;
}

static UINT64 WINAPI fontfacereference_GetFileSize(IDWriteFontFaceReference1 *iface)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);
    IDWriteFontFileStream *stream;
    UINT64 size;

    TRACE("%p.\n", iface);

    if (FAILED(get_filestream_from_file(reference->file, &stream)))
        return 0;

    size = fontfile_stream_get_size(stream);
    IDWriteFontFileStream_Release(stream);
    return size;
}

static UINT64 WINAPI fontfacereference_GetLocalFileSize(IDWriteFontFaceReference1 *iface)
{
    return fontfacereference_GetFileSize(iface);
}

static HRESULT WINAPI fontfacereference_GetFileTime(IDWriteFontFaceReference1 *iface, FILETIME *writetime)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);
    IDWriteFontFileStream *stream;
    HRESULT hr;

    TRACE("%p, %p.\n", iface, writetime);

    if (!writetime)
        return E_INVALIDARG;

    if (FAILED(hr = get_filestream_from_file(reference->file, &stream)))
        return hr;

    hr = fontfile_stream_get_time(stream, writetime);
    IDWriteFontFileStream_Release(stream);
    return hr;
}

static DWRITE_LOCALITY WINAPI fontfacereference_GetLocality(IDWriteFontFaceReference1 *iface)
{
    FIXME("%p.\n", iface);

    return DWRITE_LOCALITY_LOCAL;
}

static HRESULT WINAPI fontfacereference_EnqueueFontDownloadRequest(IDWriteFontFaceReference1 *iface)
{
    TRACE("%p.\n", iface);

    return S_OK;
}

static HRESULT WINAPI fontfacereference_EnqueueCharacterDownloadRequest(IDWriteFontFaceReference1 *iface,
        WCHAR const *chars, UINT32 count)
{
    TRACE("%p, %p, %u.\n", iface, chars, count);

    return S_OK;
}

static HRESULT WINAPI fontfacereference_EnqueueGlyphDownloadRequest(IDWriteFontFaceReference1 *iface,
        UINT16 const *glyphs, UINT32 count)
{
    TRACE("%p, %p, %u.\n", iface, glyphs, count);

    return S_OK;
}

static HRESULT WINAPI fontfacereference_EnqueueFileFragmentDownloadRequest(IDWriteFontFaceReference1 *iface,
        UINT64 offset, UINT64 size)
{
    TRACE("%p, 0x%s, 0x%s.\n", iface, wine_dbgstr_longlong(offset), wine_dbgstr_longlong(size));

    return S_OK;
}

static HRESULT WINAPI fontfacereference1_CreateFontFace(IDWriteFontFaceReference1 *iface, IDWriteFontFace5 **fontface)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);
    IDWriteFontFace3 *fontface3;
    HRESULT hr;

    TRACE("%p, %p.\n", iface, fontface);

    /* FIXME: created instance should likely respect given axis. */
    if (SUCCEEDED(hr = IDWriteFontFaceReference1_CreateFontFaceWithSimulations(iface, reference->simulations,
            &fontface3)))
    {
        hr = IDWriteFontFace3_QueryInterface(fontface3, &IID_IDWriteFontFace5, (void **)fontface);
        IDWriteFontFace3_Release(fontface3);
    }

    return hr;
}

static UINT32 WINAPI fontfacereference1_GetFontAxisValueCount(IDWriteFontFaceReference1 *iface)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);

    TRACE("%p.\n", iface);

    return reference->axis_values_count;
}

static HRESULT WINAPI fontfacereference1_GetFontAxisValues(IDWriteFontFaceReference1 *iface,
        DWRITE_FONT_AXIS_VALUE *axis_values, UINT32 value_count)
{
    struct dwrite_fontfacereference *reference = impl_from_IDWriteFontFaceReference1(iface);

    TRACE("%p, %p, %u.\n", iface, axis_values, value_count);

    if (value_count < reference->axis_values_count)
        return E_NOT_SUFFICIENT_BUFFER;

    memcpy(axis_values, reference->axis_values, reference->axis_values_count * sizeof(*axis_values));

    return S_OK;
}

static const IDWriteFontFaceReference1Vtbl fontfacereferencevtbl =
{
    fontfacereference_QueryInterface,
    fontfacereference_AddRef,
    fontfacereference_Release,
    fontfacereference_CreateFontFace,
    fontfacereference_CreateFontFaceWithSimulations,
    fontfacereference_Equals,
    fontfacereference_GetFontFaceIndex,
    fontfacereference_GetSimulations,
    fontfacereference_GetFontFile,
    fontfacereference_GetLocalFileSize,
    fontfacereference_GetFileSize,
    fontfacereference_GetFileTime,
    fontfacereference_GetLocality,
    fontfacereference_EnqueueFontDownloadRequest,
    fontfacereference_EnqueueCharacterDownloadRequest,
    fontfacereference_EnqueueGlyphDownloadRequest,
    fontfacereference_EnqueueFileFragmentDownloadRequest,
    fontfacereference1_CreateFontFace,
    fontfacereference1_GetFontAxisValueCount,
    fontfacereference1_GetFontAxisValues,
};

HRESULT create_fontfacereference(IDWriteFactory7 *factory, IDWriteFontFile *file, UINT32 index,
        DWRITE_FONT_SIMULATIONS simulations, DWRITE_FONT_AXIS_VALUE const *axis_values, UINT32 axis_values_count,
        IDWriteFontFaceReference1 **ret)
{
    struct dwrite_fontfacereference *object;

    *ret = NULL;

    if (!is_simulation_valid(simulations))
        return E_INVALIDARG;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->IDWriteFontFaceReference1_iface.lpVtbl = &fontfacereferencevtbl;
    object->refcount = 1;

    object->factory = factory;
    IDWriteFactory7_AddRef(object->factory);
    object->file = file;
    IDWriteFontFile_AddRef(object->file);
    object->index = index;
    object->simulations = simulations;
    if (axis_values_count)
    {
        if (!(object->axis_values = malloc(axis_values_count * sizeof(*axis_values))))
        {
            IDWriteFontFaceReference1_Release(&object->IDWriteFontFaceReference1_iface);
            return E_OUTOFMEMORY;
        }
        memcpy(object->axis_values, axis_values, axis_values_count * sizeof(*axis_values));
        object->axis_values_count = axis_values_count;
    }

    *ret = &object->IDWriteFontFaceReference1_iface;

    return S_OK;
}

static HRESULT WINAPI inmemoryfilestream_QueryInterface(IDWriteFontFileStream *iface, REFIID riid, void **obj)
{
    TRACE_(dwrite_file)("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontFileStream) || IsEqualIID(riid, &IID_IUnknown)) {
        *obj = iface;
        IDWriteFontFileStream_AddRef(iface);
        return S_OK;
    }

    *obj = NULL;

    WARN("%s not implemented.\n", debugstr_guid(riid));
    return E_NOINTERFACE;
}

static ULONG WINAPI inmemoryfilestream_AddRef(IDWriteFontFileStream *iface)
{
    struct dwrite_inmemory_filestream *stream = inmemory_impl_from_IDWriteFontFileStream(iface);
    ULONG refcount = InterlockedIncrement(&stream->refcount);

    TRACE_(dwrite_file)("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI inmemoryfilestream_Release(IDWriteFontFileStream *iface)
{
    struct dwrite_inmemory_filestream *stream = inmemory_impl_from_IDWriteFontFileStream(iface);
    ULONG refcount = InterlockedDecrement(&stream->refcount);

    TRACE_(dwrite_file)("%p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        release_inmemory_stream(stream->data);
        free(stream);
    }

    return refcount;
}

static HRESULT WINAPI inmemoryfilestream_ReadFileFragment(IDWriteFontFileStream *iface, void const **fragment_start,
        UINT64 offset, UINT64 fragment_size, void **fragment_context)
{
    struct dwrite_inmemory_filestream *stream = inmemory_impl_from_IDWriteFontFileStream(iface);

    TRACE_(dwrite_file)("%p, %p, 0x%s, 0x%s, %p.\n", iface, fragment_start,
          wine_dbgstr_longlong(offset), wine_dbgstr_longlong(fragment_size), fragment_context);

    *fragment_context = NULL;

    if (offset > stream->data->size || fragment_size > stream->data->size - offset) {
        *fragment_start = NULL;
        return E_FAIL;
    }

    *fragment_start = (char *)stream->data->data + offset;
    return S_OK;
}

static void WINAPI inmemoryfilestream_ReleaseFileFragment(IDWriteFontFileStream *iface, void *fragment_context)
{
    TRACE_(dwrite_file)("%p, %p.\n", iface, fragment_context);
}

static HRESULT WINAPI inmemoryfilestream_GetFileSize(IDWriteFontFileStream *iface, UINT64 *size)
{
    struct dwrite_inmemory_filestream *stream = inmemory_impl_from_IDWriteFontFileStream(iface);

    TRACE_(dwrite_file)("%p, %p.\n", iface, size);

    *size = stream->data->size;

    return S_OK;
}

static HRESULT WINAPI inmemoryfilestream_GetLastWriteTime(IDWriteFontFileStream *iface, UINT64 *last_writetime)
{
    TRACE_(dwrite_file)("%p, %p.\n", iface, last_writetime);

    *last_writetime = 0;

    return E_NOTIMPL;
}

static const IDWriteFontFileStreamVtbl inmemoryfilestreamvtbl = {
    inmemoryfilestream_QueryInterface,
    inmemoryfilestream_AddRef,
    inmemoryfilestream_Release,
    inmemoryfilestream_ReadFileFragment,
    inmemoryfilestream_ReleaseFileFragment,
    inmemoryfilestream_GetFileSize,
    inmemoryfilestream_GetLastWriteTime,
};

static HRESULT create_inmemory_filestream(struct dwrite_inmemory_stream_data *data, IDWriteFontFileStream **ret)
{
    struct dwrite_inmemory_filestream *stream;

    if (!(stream = malloc(sizeof(*stream))))
        return E_OUTOFMEMORY;

    stream->IDWriteFontFileStream_iface.lpVtbl = &inmemoryfilestreamvtbl;
    stream->refcount = 1;
    stream->data = data;
    InterlockedIncrement(&data->refcount);
    *ret = &stream->IDWriteFontFileStream_iface;
    return S_OK;
}

#ifdef __LIBERNT__
HRESULT create_unpacked_fontfilestream(void *data, UINT32 size, IDWriteFontFileStream **stream)
{
    struct dwrite_inmemory_stream_data *stream_data;
    HRESULT hr;

    if (!(stream_data = malloc(sizeof(*stream_data))))
        return E_OUTOFMEMORY;
    stream_data->refcount = 1;
    stream_data->owner = NULL;
    stream_data->data = data;
    stream_data->size = size;

    hr = create_inmemory_filestream(stream_data, stream);
    if (SUCCEEDED(hr))
        release_inmemory_stream(stream_data);
    else
        free(stream_data);
    return hr;
}
#endif

static HRESULT WINAPI inmemoryfontfileloader_QueryInterface(IDWriteInMemoryFontFileLoader *iface,
        REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteInMemoryFontFileLoader) ||
        IsEqualIID(riid, &IID_IDWriteFontFileLoader) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteInMemoryFontFileLoader_AddRef(iface);
        return S_OK;
    }

    WARN("%s not implemented.\n", debugstr_guid(riid));

    *obj = NULL;

    return E_NOINTERFACE;
}

static ULONG WINAPI inmemoryfontfileloader_AddRef(IDWriteInMemoryFontFileLoader *iface)
{
    struct dwrite_inmemory_fileloader *loader = impl_from_IDWriteInMemoryFontFileLoader(iface);
    ULONG refcount = InterlockedIncrement(&loader->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI inmemoryfontfileloader_Release(IDWriteInMemoryFontFileLoader *iface)
{
    struct dwrite_inmemory_fileloader *loader = impl_from_IDWriteInMemoryFontFileLoader(iface);
    ULONG refcount = InterlockedDecrement(&loader->refcount);
    size_t i;

    TRACE("%p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        for (i = 0; i < loader->count; ++i)
            release_inmemory_stream(loader->streams[i]);
        free(loader->streams);
        free(loader);
    }

    return refcount;
}

static HRESULT WINAPI inmemoryfontfileloader_CreateStreamFromKey(IDWriteInMemoryFontFileLoader *iface,
        void const *key, UINT32 key_size, IDWriteFontFileStream **ret)
{
    struct dwrite_inmemory_fileloader *loader = impl_from_IDWriteInMemoryFontFileLoader(iface);
    DWORD index;

    TRACE("%p, %p, %u, %p.\n", iface, key, key_size, ret);

    *ret = NULL;

    if (key_size != sizeof(DWORD))
        return E_INVALIDARG;

    index = *(DWORD *)key;

    if (index >= loader->count)
        return E_INVALIDARG;

    return create_inmemory_filestream(loader->streams[index], ret);
}

static HRESULT WINAPI inmemoryfontfileloader_CreateInMemoryFontFileReference(IDWriteInMemoryFontFileLoader *iface,
        IDWriteFactory *factory, void const *data, UINT32 data_size, IUnknown *owner, IDWriteFontFile **fontfile)
{
    struct dwrite_inmemory_fileloader *loader = impl_from_IDWriteInMemoryFontFileLoader(iface);
    struct dwrite_inmemory_stream_data *stream;
    DWORD key;

    TRACE("%p, %p, %p, %u, %p, %p.\n", iface, factory, data, data_size, owner, fontfile);

    *fontfile = NULL;

    if (!dwrite_array_reserve((void **)&loader->streams, &loader->size, loader->count + 1, sizeof(*loader->streams)))
        return E_OUTOFMEMORY;

    if (!(stream = malloc(sizeof(*stream))))
        return E_OUTOFMEMORY;

    stream->refcount = 1;
    stream->size = data_size;
    stream->owner = owner;
    if (stream->owner) {
        IUnknown_AddRef(stream->owner);
        stream->data = (void *)data;
    }
    else {
        if (!(stream->data = malloc(data_size)))
        {
            free(stream);
            return E_OUTOFMEMORY;
        }
        memcpy(stream->data, data, data_size);
    }

    key = loader->count;
    loader->streams[loader->count++] = stream;

    return IDWriteFactory_CreateCustomFontFileReference(factory, &key, sizeof(key),
            (IDWriteFontFileLoader *)&loader->IDWriteInMemoryFontFileLoader_iface, fontfile);
}

static UINT32 WINAPI inmemoryfontfileloader_GetFileCount(IDWriteInMemoryFontFileLoader *iface)
{
    struct dwrite_inmemory_fileloader *loader = impl_from_IDWriteInMemoryFontFileLoader(iface);

    TRACE("%p.\n", iface);

    return loader->count;
}

static const IDWriteInMemoryFontFileLoaderVtbl inmemoryfontfileloadervtbl =
{
    inmemoryfontfileloader_QueryInterface,
    inmemoryfontfileloader_AddRef,
    inmemoryfontfileloader_Release,
    inmemoryfontfileloader_CreateStreamFromKey,
    inmemoryfontfileloader_CreateInMemoryFontFileReference,
    inmemoryfontfileloader_GetFileCount,
};

HRESULT create_inmemory_fileloader(IDWriteInMemoryFontFileLoader **ret)
{
    struct dwrite_inmemory_fileloader *loader;

    *ret = NULL;

    if (!(loader = calloc(1, sizeof(*loader))))
        return E_OUTOFMEMORY;

    loader->IDWriteInMemoryFontFileLoader_iface.lpVtbl = &inmemoryfontfileloadervtbl;
    loader->refcount = 1;

    *ret = &loader->IDWriteInMemoryFontFileLoader_iface;

    return S_OK;
}

static HRESULT WINAPI dwritefontresource_QueryInterface(IDWriteFontResource *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontResource) ||
            IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteFontResource_AddRef(iface);
        return S_OK;
    }

    WARN("Unsupported interface %s.\n", debugstr_guid(riid));

    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefontresource_AddRef(IDWriteFontResource *iface)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);
    ULONG refcount = InterlockedIncrement(&resource->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI dwritefontresource_Release(IDWriteFontResource *iface)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);
    ULONG refcount = InterlockedDecrement(&resource->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        IDWriteFactory7_Release(resource->factory);
        IDWriteFontFile_Release(resource->file);
        free(resource->axis);
        free(resource);
    }

    return refcount;
}

static HRESULT WINAPI dwritefontresource_GetFontFile(IDWriteFontResource *iface, IDWriteFontFile **fontfile)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);

    TRACE("%p, %p.\n", iface, fontfile);

    *fontfile = resource->file;
    IDWriteFontFile_AddRef(*fontfile);

    return S_OK;
}

static UINT32 WINAPI dwritefontresource_GetFontFaceIndex(IDWriteFontResource *iface)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);

    TRACE("%p.\n", iface);

    return resource->face_index;
}

static UINT32 WINAPI dwritefontresource_GetFontAxisCount(IDWriteFontResource *iface)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);

    TRACE("%p.\n", iface);

    return resource->axis_count;
}

static HRESULT WINAPI dwritefontresource_GetDefaultFontAxisValues(IDWriteFontResource *iface,
        DWRITE_FONT_AXIS_VALUE *values, UINT32 count)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);
    unsigned int i;

    TRACE("%p, %p, %u.\n", iface, values, count);

    if (count < resource->axis_count)
        return E_NOT_SUFFICIENT_BUFFER;
    if (count > resource->axis_count)
        return DWRITE_E_CACHEFORMAT;

    for (i = 0; i < resource->axis_count; ++i)
    {
        values[i].axisTag = resource->axis[i].tag;
        values[i].value = resource->axis[i].default_value;
    }

    return S_OK;
}

static HRESULT WINAPI dwritefontresource_GetFontAxisRanges(IDWriteFontResource *iface,
        DWRITE_FONT_AXIS_RANGE *ranges, UINT32 count)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);
    unsigned int i;

    TRACE("%p, %p, %u.\n", iface, ranges, count);

    if (count < resource->axis_count)
        return E_NOT_SUFFICIENT_BUFFER;
    if (count > resource->axis_count)
        return DWRITE_E_CACHEFORMAT;

    for (i = 0; i < resource->axis_count; ++i)
    {
        ranges[i].axisTag = resource->axis[i].tag;
        ranges[i].minValue = resource->axis[i].min_value;
        ranges[i].maxValue = resource->axis[i].max_value;
    }

    return S_OK;
}

static DWRITE_FONT_AXIS_ATTRIBUTES WINAPI dwritefontresource_GetFontAxisAttributes(IDWriteFontResource *iface,
        UINT32 axis)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);

    TRACE("%p, %u.\n", iface, axis);

    return axis < resource->axis_count ? resource->axis[axis].attributes : 0;
}

static HRESULT dwritefontresource_get_stream_desc(const struct dwrite_fontresource *resource,
        struct file_stream_desc *desc)
{
    desc->face_type = resource->face_type;
    desc->face_index = resource->face_index;
    return get_filestream_from_file(resource->file, &desc->stream);
}

static HRESULT WINAPI dwritefontresource_GetAxisNames(IDWriteFontResource *iface, UINT32 axis,
        IDWriteLocalizedStrings **names)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);
    struct file_stream_desc desc;
    HRESULT hr;

    TRACE("%p, %u, %p.\n", iface, axis, names);

    *names = NULL;
    if (axis >= resource->axis_count)
        return E_INVALIDARG;

    if (FAILED(hr = dwritefontresource_get_stream_desc(resource, &desc)))
        return hr;
    hr = opentype_get_font_axis_names(&desc, resource->axis[axis].name_id, names);
    IDWriteFontFileStream_Release(desc.stream);
    return hr;
}

static UINT32 WINAPI dwritefontresource_GetAxisValueNameCount(IDWriteFontResource *iface, UINT32 axis)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);
    struct file_stream_desc desc;
    UINT32 count;

    TRACE("%p, %u.\n", iface, axis);

    if (axis >= resource->axis_count || FAILED(dwritefontresource_get_stream_desc(resource, &desc)))
        return 0;
    count = opentype_get_font_axis_value_count(&desc, resource->axis[axis].tag);
    IDWriteFontFileStream_Release(desc.stream);
    return count;
}

static HRESULT WINAPI dwritefontresource_GetAxisValueNames(IDWriteFontResource *iface, UINT32 axis,
        UINT32 axis_value, DWRITE_FONT_AXIS_RANGE *axis_range, IDWriteLocalizedStrings **names)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);
    struct file_stream_desc desc;
    HRESULT hr;

    TRACE("%p, %u, %u, %p, %p.\n", iface, axis, axis_value, axis_range, names);

    *names = NULL;
    if (axis >= resource->axis_count)
        return E_INVALIDARG;
    if (FAILED(hr = dwritefontresource_get_stream_desc(resource, &desc)))
        return hr;
    hr = opentype_get_font_axis_value_names(&desc, resource->axis[axis].tag, axis_value, axis_range, names);
    IDWriteFontFileStream_Release(desc.stream);
    return hr;
}

static BOOL WINAPI dwritefontresource_HasVariations(IDWriteFontResource *iface)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);
    unsigned int i;

    TRACE("%p.\n", iface);

    for (i = 0; i < resource->axis_count; ++i)
        if (resource->axis[i].attributes & DWRITE_FONT_AXIS_ATTRIBUTES_VARIABLE)
            return TRUE;
    return FALSE;
}

static HRESULT WINAPI dwritefontresource_CreateFontFace(IDWriteFontResource *iface,
        DWRITE_FONT_SIMULATIONS simulations, DWRITE_FONT_AXIS_VALUE const *axis_values, UINT32 num_values,
        IDWriteFontFace5 **fontface)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);
    IDWriteFontFaceReference1 *reference;
    HRESULT hr;

    TRACE("%p, %#x, %p, %u, %p.\n", iface, simulations, axis_values, num_values, fontface);

    hr = IDWriteFactory7_CreateFontFaceReference(resource->factory, resource->file, resource->face_index,
            simulations, axis_values, num_values, &reference);
    if (SUCCEEDED(hr))
    {
        hr = IDWriteFontFaceReference1_CreateFontFace(reference, fontface);
        IDWriteFontFaceReference1_Release(reference);
    }

    return hr;
}

static HRESULT WINAPI dwritefontresource_CreateFontFaceReference(IDWriteFontResource *iface,
        DWRITE_FONT_SIMULATIONS simulations, DWRITE_FONT_AXIS_VALUE const *axis_values, UINT32 num_values,
        IDWriteFontFaceReference1 **reference)
{
    struct dwrite_fontresource *resource = impl_from_IDWriteFontResource(iface);

    TRACE("%p, %#x, %p, %u, %p.\n", iface, simulations, axis_values, num_values, reference);

    return IDWriteFactory7_CreateFontFaceReference(resource->factory, resource->file, resource->face_index,
            simulations, axis_values, num_values, reference);
}

static const IDWriteFontResourceVtbl fontresourcevtbl =
{
    dwritefontresource_QueryInterface,
    dwritefontresource_AddRef,
    dwritefontresource_Release,
    dwritefontresource_GetFontFile,
    dwritefontresource_GetFontFaceIndex,
    dwritefontresource_GetFontAxisCount,
    dwritefontresource_GetDefaultFontAxisValues,
    dwritefontresource_GetFontAxisRanges,
    dwritefontresource_GetFontAxisAttributes,
    dwritefontresource_GetAxisNames,
    dwritefontresource_GetAxisValueNameCount,
    dwritefontresource_GetAxisValueNames,
    dwritefontresource_HasVariations,
    dwritefontresource_CreateFontFace,
    dwritefontresource_CreateFontFaceReference,
};

HRESULT create_font_resource(IDWriteFactory7 *factory, IDWriteFontFile *file, UINT32 face_index,
        IDWriteFontResource **ret)
{
    struct dwrite_fontresource *resource;
    struct file_stream_desc stream_desc;
    DWRITE_FONT_FILE_TYPE file_type;
    DWRITE_FONT_FACE_TYPE face_type;
    unsigned int face_count;
    BOOL supported = FALSE;
    HRESULT hr;

    *ret = NULL;

    if (FAILED(hr = IDWriteFontFile_Analyze(file, &supported, &file_type, &face_type, &face_count)))
        return hr;

    if (!supported)
        return DWRITE_E_FILEFORMAT;

    if (!(resource = calloc(1, sizeof(*resource))))
        return E_OUTOFMEMORY;

    if (FAILED(hr = get_filestream_from_file(file, &stream_desc.stream)))
    {
        free(resource);
        return hr;
    }
    stream_desc.face_type = face_type;
    stream_desc.face_index = face_index;

    hr = opentype_get_font_var_axis(&stream_desc, &resource->axis, &resource->axis_count);
    IDWriteFontFileStream_Release(stream_desc.stream);
    if (FAILED(hr))
    {
        free(resource);
        return hr;
    }

    resource->IDWriteFontResource_iface.lpVtbl = &fontresourcevtbl;
    resource->refcount = 1;
    resource->face_index = face_index;
    resource->face_type = face_type;
    resource->file = file;
    IDWriteFontFile_AddRef(resource->file);
    resource->factory = factory;
    IDWriteFactory7_AddRef(resource->factory);

    *ret = &resource->IDWriteFontResource_iface;

    return S_OK;
}

static HRESULT WINAPI dwritefontset_QueryInterface(IDWriteFontSet4 *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontSet4) ||
            IsEqualIID(riid, &IID_IDWriteFontSet3) ||
            IsEqualIID(riid, &IID_IDWriteFontSet2) ||
            IsEqualIID(riid, &IID_IDWriteFontSet1) ||
            IsEqualIID(riid, &IID_IDWriteFontSet) ||
            IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteFontSet4_AddRef(iface);
        return S_OK;
    }

    WARN("Unsupported interface %s.\n", debugstr_guid(riid));
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefontset_AddRef(IDWriteFontSet4 *iface)
{
    struct dwrite_fontset *set = fontset_from_iface(iface);
    ULONG refcount, client_refs = 0;

    if (set->factory_cached && (client_refs = InterlockedIncrement(&set->factory_refs)) == 1)
        IDWriteFactory7_AddRef(set->factory);
    refcount = InterlockedIncrement(&set->refcount);
    if (set->factory_cached)
        refcount = client_refs;

    TRACE("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

#define MISSING_SET_PROP ((void *)0x1)

void release_fontset_entry(struct dwrite_fontset_entry *entry)
{
    unsigned int i;

    if (InterlockedDecrement(&entry->refcount) > 0)
        return;
    IDWriteFontFile_Release(entry->file);
    free(entry->axis_values);
    free(entry->axes);
    for (i = 0; i < ARRAY_SIZE(entry->props); ++i)
    {
        if (entry->props[i] && entry->props[i] != MISSING_SET_PROP)
            IDWriteLocalizedStrings_Release(entry->props[i]);
    }
    free(entry);
}

static IDWriteLocalizedStrings * fontset_entry_get_property(struct dwrite_fontset_entry *entry,
        DWRITE_FONT_PROPERTY_ID property)
{
    struct file_stream_desc stream_desc = { 0 };
    IDWriteLocalizedStrings *value = NULL;
    IDWriteLocalizedStrings *cached;

    assert(property > DWRITE_FONT_PROPERTY_ID_NONE && property <= DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME);

    cached = InterlockedCompareExchangePointer((void **)&entry->props[property], NULL, NULL);
    if (cached == MISSING_SET_PROP)
        return NULL;

    if (cached)
    {
        IDWriteLocalizedStrings_AddRef(cached);
        return cached;
    }

    if (entry->axes)
        return NULL;

    if (FAILED(get_filestream_from_file(entry->file, &stream_desc.stream)))
        return NULL;
    stream_desc.face_type = entry->face_type;
    stream_desc.face_index = entry->face_index;

    if (entry->axis_value_count && (property == DWRITE_FONT_PROPERTY_ID_FULL_NAME ||
            property == DWRITE_FONT_PROPERTY_ID_POSTSCRIPT_NAME ||
            property == DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME ||
            (property == DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME && entry->named_instance) ||
            property == DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FACE_NAME ||
            property == DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME) &&
            SUCCEEDED(opentype_get_variation_name(&stream_desc, property,
                entry->axis_values, entry->axis_value_count, &value)))
        goto done;

    if (property == DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME)
        opentype_get_font_familyname(&stream_desc, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE, &value);
    else if (property == DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME)
        opentype_get_font_familyname(&stream_desc, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &value);
    else if (property == DWRITE_FONT_PROPERTY_ID_FULL_NAME)
        opentype_get_font_info_strings(&stream_desc, DWRITE_INFORMATIONAL_STRING_FULL_NAME, &value);
    else if (property == DWRITE_FONT_PROPERTY_ID_POSTSCRIPT_NAME)
        opentype_get_font_info_strings(&stream_desc, DWRITE_INFORMATIONAL_STRING_POSTSCRIPT_NAME, &value);
    else if (property == DWRITE_FONT_PROPERTY_ID_DESIGN_SCRIPT_LANGUAGE_TAG)
        opentype_get_font_info_strings(&stream_desc, DWRITE_INFORMATIONAL_STRING_DESIGN_SCRIPT_LANGUAGE_TAG, &value);
    else if (property == DWRITE_FONT_PROPERTY_ID_SUPPORTED_SCRIPT_LANGUAGE_TAG)
        opentype_get_font_info_strings(&stream_desc, DWRITE_INFORMATIONAL_STRING_SUPPORTED_SCRIPT_LANGUAGE_TAG, &value);
    else if (property == DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME)
        opentype_get_font_info_strings(&stream_desc, DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES, &value);
    else if (property == DWRITE_FONT_PROPERTY_ID_WEIGHT || property == DWRITE_FONT_PROPERTY_ID_STRETCH
            || property == DWRITE_FONT_PROPERTY_ID_STYLE)
    {
        IDWriteLocalizedStrings *family_names = NULL, *face_names = NULL;
        struct dwrite_font_data data = { 0 };
        struct dwrite_font_props props;
        WCHAR buffW[16], familyW[512], faceW[512];

        opentype_get_font_properties(&stream_desc, &props);
        data.weight = props.weight;
        data.stretch = props.stretch;
        data.style = props.style;
        opentype_get_font_facename(&stream_desc, props.lf.lfFaceName, &face_names);
        if (face_names && SUCCEEDED(opentype_get_font_familyname(&stream_desc, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE,
                &family_names)))
        {
            fontstrings_get_en_string(family_names, familyW, 255);
            fontstrings_get_en_string(face_names, faceW, 255);
            font_apply_differentiation_rules(&data, familyW, faceW);
        }
        if (family_names)
            IDWriteLocalizedStrings_Release(family_names);
        if (face_names)
            IDWriteLocalizedStrings_Release(face_names);
        if (entry->axis_value_count)
        {
            struct fontface_desc desc = {0};
            DWRITE_FONT_AXIS_VALUE *axes;
            UINT32 count, i;

            desc.stream = stream_desc.stream;
            desc.face_type = stream_desc.face_type;
            desc.index = stream_desc.face_index;
            desc.axis_values = entry->axis_values;
            desc.axis_value_count = entry->axis_value_count;
            if (SUCCEEDED(fontface_resolve_axes(&desc, &axes, &count)))
            {
                for (i = 0; i < count; ++i)
                {
                    if (axes[i].axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT)
                        data.weight = font_weight_from_axis(axes[i].value);
                    else if (axes[i].axisTag == DWRITE_FONT_AXIS_TAG_WIDTH)
                        data.stretch = font_stretch_from_axis(axes[i].value);
                }
                free(axes);
            }
        }
        if (entry->simulations & DWRITE_FONT_SIMULATIONS_BOLD)
            data.weight = DWRITE_FONT_WEIGHT_BOLD;
        if (entry->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE)
            data.style = DWRITE_FONT_STYLE_OBLIQUE;
        swprintf(buffW, ARRAY_SIZE(buffW), L"%u", property == DWRITE_FONT_PROPERTY_ID_WEIGHT ? data.weight :
                property == DWRITE_FONT_PROPERTY_ID_STRETCH ? data.stretch : data.style);
        if (SUCCEEDED(create_localizedstrings(&value)) && FAILED(add_localizedstring(value, L"", buffW)))
        {
            IDWriteLocalizedStrings_Release(value);
            value = NULL;
        }
    }
    else
        WARN("Unsupported property %u.\n", property);

done:
    if (stream_desc.stream)
        IDWriteFontFileStream_Release(stream_desc.stream);

    cached = InterlockedCompareExchangePointer((void **)&entry->props[property],
            value ? value : MISSING_SET_PROP, NULL);
    if (cached)
    {
        if (value)
            IDWriteLocalizedStrings_Release(value);
        value = cached == MISSING_SET_PROP ? NULL : cached;
    }
    if (value)
        IDWriteLocalizedStrings_AddRef(value);

    return value;
}

static void init_fontset(struct dwrite_fontset *object, IDWriteFactory7 *factory,
        struct dwrite_fontset_entry **entries, unsigned int count, BOOL is_system, struct font_expiration *expiration,
        enum fontset_owner owner);

static ULONG fontset_release(struct dwrite_fontset *set)
{
    ULONG refcount;
    unsigned int i;

    TRACE("%p.\n", set);
    refcount = InterlockedDecrement(&set->refcount);

    if (!refcount)
    {
        if (set->first_resources)
            fontset_release(set->first_resources);
        for (i = 0; i < set->count; ++i)
            release_fontset_entry(set->entries[i]);
        free(set->entries);
        release_font_expiration(set->expiration);
        free(set);
    }

    return refcount;
}

void fontset_release_cached_set(IDWriteFontSet4 *iface)
{
    fontset_release(fontset_from_iface(iface));
}

static ULONG WINAPI dwritefontset_Release(IDWriteFontSet4 *iface)
{
    struct dwrite_fontset *set = fontset_from_iface(iface);
    IDWriteFactory7 *factory = set->factory;
    BOOL factory_cached = set->factory_cached;
    ULONG client_refs = factory_cached ? InterlockedDecrement(&set->factory_refs) : 0;
    BOOL release_factory = factory_cached && !client_refs;
#ifdef __LIBERNT__
    BOOL internal_ref = set->internal_ref;
#endif
    ULONG refcount = fontset_release(set);

    if (release_factory || (!factory_cached && !refcount))
    {
#ifdef __LIBERNT__
        if (internal_ref)
            factory_internal_release(factory);
        else
#endif
            IDWriteFactory7_Release(factory);
    }

    return factory_cached ? client_refs : refcount;
}

static UINT32 WINAPI dwritefontset_GetFontCount(IDWriteFontSet4 *iface)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);

    TRACE("%p.\n", iface);

    return set->count;
}

static HRESULT WINAPI dwritefontset1_GetFontFaceReference(IDWriteFontSet4 *iface, UINT32 index,
        IDWriteFontFaceReference1 **reference);

static HRESULT WINAPI dwritefontset_GetFontFaceReference(IDWriteFontSet4 *iface, UINT32 index,
        IDWriteFontFaceReference **reference)
{
    return dwritefontset1_GetFontFaceReference(iface, index, (IDWriteFontFaceReference1 **)reference);
}

static BOOL fontset_is_same_fontfile(IDWriteFontFile *left, IDWriteFontFile *right)
{
    IDWriteFontFileLoader *left_loader, *right_loader;
    BOOL same = FALSE;

    if (left == right)
        return TRUE;
    if (!is_same_fontfile(left, right) || FAILED(IDWriteFontFile_GetLoader(left, &left_loader)))
        return FALSE;
    if (SUCCEEDED(IDWriteFontFile_GetLoader(right, &right_loader)))
    {
        same = left_loader == right_loader;
        IDWriteFontFileLoader_Release(right_loader);
    }
    IDWriteFontFileLoader_Release(left_loader);
    return same;
}

static BOOL fontset_is_same_resource(const struct dwrite_fontset_entry *left, const struct dwrite_fontset_entry *right)
{
    return left->face_index == right->face_index && fontset_is_same_fontfile(left->file, right->file);
}

static HRESULT fontset_get_entry_axes(const struct dwrite_fontset_entry *entry,
        struct dwrite_var_axis **axes, unsigned int *count);
static BOOL fontset_entry_matches_properties(struct dwrite_fontset_entry *entry,
        const DWRITE_FONT_PROPERTY *props, UINT32 count, BOOL select_any);

static BOOL fontset_explicit_axes_match(const struct dwrite_fontset_entry *entry,
        const DWRITE_FONT_AXIS_VALUE *values, unsigned int count)
{
    return entry->axis_value_count == count && (!count || !memcmp(entry->axis_values, values, count * sizeof(*values)));
}

static BOOL fontset_file_axes_match(const struct dwrite_fontset_entry *entry, const struct dwrite_var_axis *axes,
        unsigned int axis_count, const DWRITE_FONT_AXIS_VALUE *values, unsigned int value_count)
{
    unsigned int i;

    if (axis_count != value_count)
        return FALSE;
    for (i = 0; i < axis_count; ++i)
    {
        if (axes[i].tag != values[i].axisTag || fontset_entry_axis_value(entry, &axes[i]) != values[i].value)
            return FALSE;
    }
    return TRUE;
}

static BOOL fontset_entries_match(const struct dwrite_fontset_entry *left, const struct dwrite_fontset_entry *right,
        DWRITE_FONT_SIMULATIONS simulations)
{
    struct dwrite_var_axis *axes;
    unsigned int count, i;
    BOOL match;

    if (left->simulations != simulations)
        return FALSE;
    if (left == right)
        return TRUE;

    if (!fontset_is_same_resource(left, right))
        return FALSE;

    if (left->axes && right->axes)
        return fontset_explicit_axes_match(left, right->axis_values, right->axis_value_count);
    if (!left->axes && !right->axes && !left->axis_value_count && !right->axis_value_count)
        return TRUE;
    if (FAILED(fontset_get_file_axes(left, &axes, &count)))
        return FALSE;

    if (left->axes)
        match = fontset_file_axes_match(right, axes, count, left->axis_values, left->axis_value_count);
    else if (right->axes)
        match = fontset_file_axes_match(left, axes, count, right->axis_values, right->axis_value_count);
    else
    {
        for (i = 0; i < count; ++i)
        {
            if (fontset_entry_axis_value(left, &axes[i]) != fontset_entry_axis_value(right, &axes[i]))
                break;
        }
        match = i == count;
    }
    free(axes);
    return match;
}

static HRESULT fontset_find_entry(const struct dwrite_fontset *set, const struct dwrite_fontset_entry *entry,
        DWRITE_FONT_SIMULATIONS simulations, UINT32 *index, BOOL *exists)
{
    unsigned int i;

    *index = ~0u;
    *exists = FALSE;
    if (!entry)
        return S_OK;

    for (i = 0; i < set->count; ++i)
    {
        if (fontset_entries_match(set->entries[i], entry, simulations))
        {
            *index = i;
            *exists = TRUE;
            break;
        }
    }
    return S_OK;
}

static HRESULT fontset_find_reference(const struct dwrite_fontset *set, const struct dwrite_fontset_entry *ref,
        UINT32 *index, BOOL *exists)
{
    const DWRITE_FONT_AXIS_VALUE *values = ref->axis_values;
    struct dwrite_var_axis *file_axes = NULL;
    unsigned int file_axis_count = 0, i;
    BOOL read_file_axes = FALSE;

    *index = ~0u;
    *exists = FALSE;
    for (i = 0; i < set->count; ++i)
    {
        const struct dwrite_fontset_entry *entry = set->entries[i];

        if (entry->simulations != ref->simulations || !fontset_is_same_resource(entry, ref))
            continue;

        if (entry->axes)
        {
            if (!fontset_explicit_axes_match(entry, values, ref->axis_value_count))
                continue;
        }
        else
        {
            if (!read_file_axes)
            {
                read_file_axes = TRUE;
                if (FAILED(fontset_get_file_axes(entry, &file_axes, &file_axis_count)))
                    file_axis_count = 0;
            }
            if (!file_axes || !fontset_file_axes_match(entry, file_axes, file_axis_count, values, ref->axis_value_count))
                continue;
        }

        *index = i;
        *exists = TRUE;
        break;
    }
    free(file_axes);
    return S_OK;
}

static HRESULT fontset_find_face(const struct dwrite_fontset *set, const struct dwrite_fontface *face,
        UINT32 *index, BOOL *exists)
{
    struct dwrite_fontset_entry search = {0};

    if (!face)
        return fontset_find_entry(set, NULL, DWRITE_FONT_SIMULATIONS_NONE, index, exists);
    if (face->fontset_entry)
        return fontset_find_entry(set, face->fontset_entry, face->simulations, index, exists);

    search.file = face->file;
    search.face_index = face->index;
    search.simulations = face->simulations;
    search.axis_values = face->reference_axis_values;
    search.axis_value_count = face->reference_axis_value_count;
    return fontset_find_reference(set, &search, index, exists);
}

static HRESULT WINAPI dwritefontset_FindFontFaceReference(IDWriteFontSet4 *iface,
        IDWriteFontFaceReference *reference, UINT32 *index, BOOL *exists)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    struct dwrite_fontfacereference *ref = unsafe_impl_from_IDWriteFontFaceReference(reference);

    TRACE("%p, %p, %p, %p.\n", iface, reference, index, exists);

    if (ref)
    {
        struct dwrite_fontset_entry search = {0};

        if (ref->fontset_entry)
            return fontset_find_entry(set, ref->fontset_entry, ref->simulations, index, exists);

        search.file = ref->file;
        search.face_index = ref->index;
        search.simulations = ref->simulations;
        search.axis_values = ref->axis_values;
        search.axis_value_count = ref->axis_values_count;
        return fontset_find_reference(set, &search, index, exists);
    }
    if (reference && reference->lpVtbl == &dwritefontface_reference_vtbl)
        return fontset_find_face(set, impl_from_IDWriteFontFaceReference(reference), index, exists);
    return fontset_find_entry(set, NULL, DWRITE_FONT_SIMULATIONS_NONE, index, exists);
}

static HRESULT WINAPI dwritefontset_FindFontFace(IDWriteFontSet4 *iface, IDWriteFontFace *fontface,
        UINT32 *index, BOOL *exists)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    struct dwrite_fontface *face = NULL;

    TRACE("%p, %p, %p, %p.\n", iface, fontface, index, exists);

    if (fontface && fontface->lpVtbl == (const IDWriteFontFaceVtbl *)&dwritefontfacevtbl)
        face = unsafe_impl_from_IDWriteFontFace(fontface);

    return fontset_find_face(set, face, index, exists);
}

static HRESULT fontset_get_property_list(const struct dwrite_fontset *set, DWRITE_FONT_PROPERTY_ID id,
        const WCHAR *preferred_locales, IDWriteStringList **ret)
{
    IDWriteStringList *list;
    unsigned int i;
    HRESULT hr;

    *ret = NULL;
    if ((unsigned int)id > DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME)
        return E_INVALIDARG;
    if (FAILED(hr = create_font_property_list(&list)))
        return hr;

    if (id != DWRITE_FONT_PROPERTY_ID_NONE)
    {
        for (i = 0; i < set->count; ++i)
        {
            IDWriteLocalizedStrings *strings = fontset_entry_get_property(set->entries[i], id);
            if (!strings)
                continue;
            hr = font_property_list_add_strings(list, strings, preferred_locales);
            IDWriteLocalizedStrings_Release(strings);
            if (FAILED(hr))
            {
                IDWriteStringList_Release(list);
                return hr;
            }
        }
    }

    *ret = list;
    return S_OK;
}

static HRESULT WINAPI dwritefontset_GetPropertyValues__(IDWriteFontSet4 *iface, DWRITE_FONT_PROPERTY_ID id,
        IDWriteStringList **values)
{
    TRACE("%p, %d, %p.\n", iface, id, values);

    return fontset_get_property_list(impl_from_IDWriteFontSet4(iface), id, NULL, values);
}

static HRESULT WINAPI dwritefontset_GetPropertyValues_(IDWriteFontSet4 *iface, DWRITE_FONT_PROPERTY_ID id,
        const WCHAR *preferred_locales, IDWriteStringList **values)
{
    TRACE("%p, %d, %s, %p.\n", iface, id, debugstr_w(preferred_locales), values);

    if (!preferred_locales || preferred_locales[wcscspn(preferred_locales, L" \t\r\n")])
    {
        *values = NULL;
        return E_INVALIDARG;
    }
    return fontset_get_property_list(impl_from_IDWriteFontSet4(iface), id, preferred_locales, values);
}

static HRESULT WINAPI dwritefontset_GetPropertyValues(IDWriteFontSet4 *iface, UINT32 index, DWRITE_FONT_PROPERTY_ID id,
        BOOL *exists, IDWriteLocalizedStrings **values)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);

    TRACE("%p, %u, %d, %p, %p.\n", iface, index, id, exists, values);

    if (!(id > DWRITE_FONT_PROPERTY_ID_NONE && id <= DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME) ||
            index >= set->count)
    {
        *values = NULL;
        *exists = FALSE;
        return E_INVALIDARG;
    }

    *values = fontset_entry_get_property(set->entries[index], id);
    *exists = !!*values;

    return S_OK;
}

static BOOL fontset_entry_is_matching(struct dwrite_fontset_entry *entry, DWRITE_FONT_PROPERTY const *props,
        unsigned int count)
{
    IDWriteLocalizedStrings *value;
    unsigned int i;
    BOOL ret;

    for (i = 0; i < count; ++i)
    {
        switch (props[i].propertyId)
        {
            case DWRITE_FONT_PROPERTY_ID_POSTSCRIPT_NAME:
            case DWRITE_FONT_PROPERTY_ID_FULL_NAME:
            case DWRITE_FONT_PROPERTY_ID_DESIGN_SCRIPT_LANGUAGE_TAG:
            case DWRITE_FONT_PROPERTY_ID_SUPPORTED_SCRIPT_LANGUAGE_TAG:
            case DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME:
            case DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME:
            case DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME:
                if (!(value = fontset_entry_get_property(entry, props[i].propertyId)))
                    return FALSE;

                ret = localizedstrings_contains(value, props[i].propertyValue);
                IDWriteLocalizedStrings_Release(value);
                if (!ret) return FALSE;
                break;
            case DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FACE_NAME:
            case DWRITE_FONT_PROPERTY_ID_SEMANTIC_TAG:
            case DWRITE_FONT_PROPERTY_ID_WEIGHT:
            case DWRITE_FONT_PROPERTY_ID_STRETCH:
            case DWRITE_FONT_PROPERTY_ID_STYLE:
            case DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME:
                FIXME("Unsupported property %d.\n", props[i].propertyId);
                /* fallthrough */
            default:
                return FALSE;
        }
    }

    return TRUE;
}

static HRESULT WINAPI dwritefontset_GetMatchingFonts(IDWriteFontSet4 *iface, DWRITE_FONT_PROPERTY const *props, UINT32 count,
        IDWriteFontSet **filtered_set)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    struct dwrite_fontset_entry **entries;
    unsigned int i, matched_count = 0;
    struct dwrite_fontset *object;

    TRACE("%p, %p, %u, %p.\n", iface, props, count, filtered_set);

    if (!props && count)
        return E_INVALIDARG;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    if (!(entries = calloc(set->count, sizeof(*entries))))
    {
        free(object);
        return E_OUTOFMEMORY;
    }

    for (i = 0; i < set->count; ++i)
    {
        if (fontset_entry_is_matching(set->entries[i], props, count))
        {
            entries[matched_count++] = addref_fontset_entry(set->entries[i]);
        }
    }

    if (!matched_count)
    {
        free(entries);
        entries = NULL;
    }

    init_fontset(object, set->factory, entries, matched_count, FALSE, set->expiration, FONTSET_CALLER);

    *filtered_set = (IDWriteFontSet *)&object->IDWriteFontSet4_iface;

    return S_OK;
}

static float font_match_axis_value(const DWRITE_FONT_AXIS_VALUE *values, unsigned int count,
        DWRITE_FONT_AXIS_TAG tag, float fallback)
{
    unsigned int i;

    for (i = 0; i < count; ++i)
        if (values[i].axisTag == tag)
            return isfinite(values[i].value) ? values[i].value : fallback;
    return fallback;
}

static void font_match_axis_scale(DWRITE_FONT_AXIS_TAG tag, float *normal, float *scale)
{
    *normal = 0.0f;
    *scale = 1.0f;
    switch (tag)
    {
        case DWRITE_FONT_AXIS_TAG_WEIGHT:
            *normal = 400.0f;
            *scale = 5.0f;
            break;
        case DWRITE_FONT_AXIS_TAG_WIDTH:
            *normal = 100.0f;
            *scale = 55.0f;
            break;
        case DWRITE_FONT_AXIS_TAG_ITALIC:
            *scale = 1400.0f;
            break;
        case DWRITE_FONT_AXIS_TAG_SLANT:
            *scale = 35.0f;
            break;
        case DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE:
            *normal = 12.0f;
            break;
        default:
            break;
    }
}

static void font_match_score_axis(struct dwrite_font_match *match, DWRITE_FONT_AXIS_TAG tag,
        float selected, float requested, float normal, float scale, DWRITE_FONT_SIMULATIONS simulations)
{
    double candidate, target, delta;

    if (!isfinite(selected))
        selected = normal;
    if (tag == DWRITE_FONT_AXIS_TAG_WEIGHT && (simulations & DWRITE_FONT_SIMULATIONS_BOLD))
        selected += 300.0f;
    else if (tag == DWRITE_FONT_AXIS_TAG_SLANT && (simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE))
        selected -= 20.0f;
    candidate = ((double)selected - normal) * scale;
    target = ((double)requested - normal) * scale;
    delta = candidate - target;
    match->distance += delta * delta;
    match->dot += candidate * target;
}

static HRESULT font_match_create_entry(struct dwrite_fontset_entry *source, DWRITE_FONT_SIMULATIONS simulations,
        DWRITE_FONT_AXIS_VALUE *values, unsigned int count, BOOL keep_names, struct dwrite_fontset_entry **result)
{
    static const DWRITE_FONT_PROPERTY_ID name_properties[] =
    {
        DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME,
        DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME,
        DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME,
        DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FACE_NAME,
        DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME,
        DWRITE_FONT_PROPERTY_ID_FULL_NAME,
        DWRITE_FONT_PROPERTY_ID_POSTSCRIPT_NAME,
    };
    struct dwrite_fontset_entry *entry;
    unsigned int i;
    HRESULT hr;

    if (FAILED(hr = fontset_create_entry(source->file, source->face_type, source->face_index, simulations, &entry)))
        return hr;
    if (source->axes)
    {
        if (source->axis_count && !(entry->axes = malloc(source->axis_count * sizeof(*entry->axes))))
        {
            release_fontset_entry(entry);
            return E_OUTOFMEMORY;
        }
        if (source->axis_count)
            memcpy(entry->axes, source->axes, source->axis_count * sizeof(*entry->axes));
        entry->axis_count = source->axis_count;
        for (i = 0; i < ARRAY_SIZE(source->props); ++i)
        {
            entry->props[i] = source->props[i];
            if (entry->props[i] && entry->props[i] != MISSING_SET_PROP)
                IDWriteLocalizedStrings_AddRef(entry->props[i]);
        }
    }
    else if (keep_names && source->named_instance)
    {
        for (i = 0; i < ARRAY_SIZE(name_properties); ++i)
        {
            DWRITE_FONT_PROPERTY_ID id = name_properties[i];
            IDWriteLocalizedStrings *value = fontset_entry_get_property(source, id);

            entry->props[id] = value ? value : MISSING_SET_PROP;
        }
    }
    entry->source_type = source->source_type;
    entry->axis_values = values;
    entry->axis_value_count = count;
    entry->named_instance = source->named_instance || (!source->axes && count != 0);
    *result = entry;
    return S_OK;
}

static HRESULT font_match_score(struct dwrite_fontset_entry *entry, const DWRITE_FONT_AXIS_VALUE *requested,
        unsigned int request_count, DWRITE_FONT_SIMULATIONS allowed_simulations, BOOL hybrid, struct dwrite_font_match *match)
{
    struct dwrite_var_axis *axes;
    DWRITE_FONT_AXIS_VALUE *values = NULL;
    DWRITE_FONT_SIMULATIONS simulations = hybrid ? DWRITE_FONT_SIMULATIONS_NONE : entry->simulations;
    unsigned int i, j, count, value_count;
    BOOL changed = FALSE;
    float target_weight, target_slant, weight = 400.0f, slant = 0.0f;
    HRESULT hr;

    if (FAILED(hr = fontset_get_entry_axes(entry, &axes, &count)))
        return hr;
    value_count = entry->axes ? entry->axis_value_count : count;
    if (value_count && !(values = calloc(value_count, sizeof(*values))))
    {
        free(axes);
        return E_OUTOFMEMORY;
    }
    if (entry->axes && value_count)
        memcpy(values, entry->axis_values, value_count * sizeof(*values));

    for (i = 0; i < count; ++i)
    {
        float initial = fontset_entry_axis_value(entry, &axes[i]);
        float position = initial;

        if (axes[i].is_variation_axis || (entry->axes && axes[i].has_values))
        {
            position = font_match_axis_value(requested, request_count, axes[i].tag,
                    entry->axes || hybrid ? initial : axes[i].default_value);
            position = min(axes[i].max_value, max(axes[i].min_value, position));
        }
        if (entry->axes)
        {
            for (j = 0; j < value_count; ++j)
            {
                if (values[j].axisTag == axes[i].tag)
                {
                    changed |= position != values[j].value;
                    values[j].value = position;
                    break;
                }
            }
            if (j == value_count)
            {
                float scale;

                font_match_axis_scale(axes[i].tag, &position, &scale);
            }
        }
        else
        {
            values[i].axisTag = axes[i].tag;
            values[i].value = position;
            changed |= position != initial;
        }
        if (hybrid)
        {
            float normal, scale, target;
            double selected, delta, deviation;

            font_match_axis_scale(axes[i].tag, &normal, &scale);
            target = font_match_axis_value(requested, request_count, axes[i].tag, normal);
            selected = isfinite(initial) ? initial : normal;
            delta = (selected - target) * scale;
            deviation = (selected - normal) * scale;
            match->source_distance += delta * delta;
            match->source_deviation += deviation * deviation;
        }
        axes[i].default_value = position;
        if (axes[i].tag == DWRITE_FONT_AXIS_TAG_WEIGHT)
            weight = position;
        else if (axes[i].tag == DWRITE_FONT_AXIS_TAG_SLANT)
            slant = position;
    }
    target_weight = font_match_axis_value(requested, request_count, DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f);
    target_slant = font_match_axis_value(requested, request_count, DWRITE_FONT_AXIS_TAG_SLANT, 0.0f);
    if (target_weight > (hybrid ? max(weight, 400.0f) : weight) + 150.0f)
        simulations |= allowed_simulations & DWRITE_FONT_SIMULATIONS_BOLD;
    if (target_slant <= slant - 10.0f)
        simulations |= allowed_simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE;

    for (i = 0; i < count; ++i)
    {
        float normal, scale, target, position = axes[i].default_value;

        font_match_axis_scale(axes[i].tag, &normal, &scale);
        target = font_match_axis_value(requested, request_count, axes[i].tag, normal);
        if (!entry->axes && !axes[i].is_variation_axis && axes[i].min_value != axes[i].max_value)
            position = min(axes[i].max_value, max(axes[i].min_value, target));
        font_match_score_axis(match, axes[i].tag, position, target, normal, scale, simulations);
    }
    for (i = 0; i < request_count; ++i)
    {
        DWRITE_FONT_AXIS_TAG tag = requested[i].axisTag;
        float normal, scale;

        for (j = 0; j < count && axes[j].tag != tag; ++j) {}
        if (j != count)
            continue;
        for (j = 0; j < i && requested[j].axisTag != tag; ++j) {}
        if (j != i)
            continue;
        font_match_axis_scale(tag, &normal, &scale);
        font_match_score_axis(match, tag, normal, isfinite(requested[i].value) ? requested[i].value : normal,
                normal, scale, simulations);
    }
    free(axes);

    if (changed || simulations != entry->simulations)
    {
        if (SUCCEEDED(hr = font_match_create_entry(entry, simulations, values, value_count, hybrid, &match->entry)))
            return S_OK;
    }
    else
    {
        match->entry = addref_fontset_entry(entry);
        hr = S_OK;
    }
    free(values);
    return hr;
}

static int __cdecl font_match_compare(const void *left, const void *right)
{
    const struct dwrite_font_match *a = left, *b = right;

    if (a->distance != b->distance)
        return a->distance < b->distance ? -1 : 1;
    if (a->entry->simulations != b->entry->simulations)
        return a->entry->simulations < b->entry->simulations ? -1 : 1;
    if (a->dot != b->dot)
        return a->dot > b->dot ? -1 : 1;
    if (a->source_distance != b->source_distance)
        return a->source_distance < b->source_distance ? -1 : 1;
    if (a->wss_family_match != b->wss_family_match)
        return a->wss_family_match ? -1 : 1;
    return (a->index > b->index) - (a->index < b->index);
}

static int font_match_compare_source(const struct dwrite_font_match *left, const struct dwrite_font_match *right)
{
    if (left->source_distance != right->source_distance)
        return left->source_distance < right->source_distance ? -1 : 1;
    if (left->source_deviation != right->source_deviation)
        return left->source_deviation < right->source_deviation ? -1 : 1;
    return font_match_compare(left, right);
}

static unsigned int fontset_entry_get_wss_value(struct dwrite_fontset_entry *entry,
        DWRITE_FONT_PROPERTY_ID property, unsigned int fallback, unsigned int maximum)
{
    IDWriteLocalizedStrings *values = fontset_entry_get_property(entry, property);
    WCHAR text[16], *end;
    unsigned long value = fallback;

    if (values)
    {
        if (SUCCEEDED(IDWriteLocalizedStrings_GetString(values, 0, text, ARRAY_SIZE(text))))
        {
            unsigned long number = wcstoul(text, &end, 10);

            if (end != text && !*end && number <= maximum)
                value = number;
        }
        IDWriteLocalizedStrings_Release(values);
    }
    return value;
}

struct dwrite_wss_match
{
    struct dwrite_fontset_entry *entry;
    DWRITE_FONT_WEIGHT weight;
    DWRITE_FONT_STRETCH stretch;
    DWRITE_FONT_STYLE style;
    int distance, dot;
};

static HRESULT fontset_score_wss(struct dwrite_fontset_entry *entry, DWRITE_FONT_WEIGHT weight,
        DWRITE_FONT_STRETCH stretch, DWRITE_FONT_STYLE style, struct dwrite_wss_match *match)
{
    DWRITE_FONT_SIMULATIONS simulations = DWRITE_FONT_SIMULATIONS_NONE;
    DWRITE_FONT_AXIS_VALUE *values = NULL;
    int weight_delta, stretch_delta, style_delta;
    HRESULT hr;

    match->weight = fontset_entry_get_wss_value(entry, DWRITE_FONT_PROPERTY_ID_WEIGHT, DWRITE_FONT_WEIGHT_NORMAL, 999);
    match->stretch = fontset_entry_get_wss_value(entry, DWRITE_FONT_PROPERTY_ID_STRETCH, DWRITE_FONT_STRETCH_NORMAL,
            DWRITE_FONT_STRETCH_ULTRA_EXPANDED);
    match->style = fontset_entry_get_wss_value(entry, DWRITE_FONT_PROPERTY_ID_STYLE, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STYLE_ITALIC);
    if (weight > 550 && match->weight <= 550 && weight > match->weight + 100)
    {
        match->weight = DWRITE_FONT_WEIGHT_BOLD;
        simulations |= DWRITE_FONT_SIMULATIONS_BOLD;
    }
    if (style != DWRITE_FONT_STYLE_NORMAL && match->style == DWRITE_FONT_STYLE_NORMAL)
    {
        match->style = DWRITE_FONT_STYLE_OBLIQUE;
        simulations |= DWRITE_FONT_SIMULATIONS_OBLIQUE;
    }

    weight_delta = (int)match->weight - (int)weight;
    stretch_delta = ((int)match->stretch - (int)stretch) * 220;
    style_delta = ((int)match->style - (int)style) * 140;
    match->distance = weight_delta * weight_delta + stretch_delta * stretch_delta + style_delta * style_delta;
    match->dot = ((int)match->weight - DWRITE_FONT_WEIGHT_NORMAL) * ((int)weight - DWRITE_FONT_WEIGHT_NORMAL) +
            ((int)match->stretch - DWRITE_FONT_STRETCH_NORMAL) * ((int)stretch - DWRITE_FONT_STRETCH_NORMAL) * 220 * 220 +
            (int)match->style * (int)style * 140 * 140;
    if (simulations == entry->simulations)
    {
        match->entry = addref_fontset_entry(entry);
        return S_OK;
    }
    if (entry->axis_value_count)
    {
        size_t size = entry->axis_value_count * sizeof(*values);

        if (!(values = malloc(size)))
            return E_OUTOFMEMORY;
        memcpy(values, entry->axis_values, size);
    }
    if (FAILED(hr = font_match_create_entry(entry, simulations, values, entry->axis_value_count, FALSE, &match->entry)))
        free(values);
    return hr;
}

static BOOL wss_match_precedes(const struct dwrite_wss_match *left, const struct dwrite_wss_match *right)
{
    DWRITE_FONT_SIMULATIONS a = left->entry->simulations, b = right->entry->simulations;

    if (left->stretch == right->stretch && left->style == right->style && left->weight != right->weight)
    {
        if ((a & DWRITE_FONT_SIMULATIONS_BOLD) && right->weight > 550)
            return FALSE;
        if ((b & DWRITE_FONT_SIMULATIONS_BOLD) && left->weight > 550)
            return TRUE;
    }
    if (left->distance != right->distance)
        return left->distance < right->distance;
    if (left->dot != right->dot)
        return left->dot > right->dot;
    if (a != b)
        return a < b;
    if (left->stretch != right->stretch)
        return left->stretch > right->stretch;
    if (left->style != right->style)
        return left->style > right->style;
    return left->weight > right->weight;
}

static HRESULT WINAPI dwritefontset_GetMatchingFonts_(IDWriteFontSet4 *iface, WCHAR const *family,
        DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STRETCH stretch, DWRITE_FONT_STYLE style, IDWriteFontSet **fontset)
{
    struct dwrite_fontset *source = impl_from_IDWriteFontSet4(iface), *result;
    const DWRITE_FONT_PROPERTY property = {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, family, L""};
    struct dwrite_fontset_entry **entries = NULL;
    struct dwrite_wss_match *matches = NULL;
    unsigned int i, j, count = 0;
    HRESULT hr = S_OK;

    TRACE("%p, %s, %d, %d, %d, %p.\n", iface, debugstr_w(family), weight, stretch, style, fontset);

    if (!fontset)
        return E_INVALIDARG;
    *fontset = NULL;
    if (!family || weight < 1 || weight > 999 || stretch < DWRITE_FONT_STRETCH_ULTRA_CONDENSED
            || stretch > DWRITE_FONT_STRETCH_ULTRA_EXPANDED || (unsigned int)style > DWRITE_FONT_STYLE_ITALIC)
        return E_INVALIDARG;

    if (source->count && !(matches = calloc(source->count, sizeof(*matches))))
        return E_OUTOFMEMORY;
    for (i = 0; i < source->count; ++i)
    {
        struct dwrite_fontset_entry *entry = source->entries[i];

        if (!fontset_entry_matches_properties(entry, &property, 1, FALSE))
            continue;
        if (FAILED(hr = fontset_score_wss(entry, weight, stretch, style, &matches[count])))
            goto done;
        ++count;
    }

    if (count && !(entries = calloc(count, sizeof(*entries))))
    {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    if (!(result = calloc(1, sizeof(*result))))
    {
        free(entries);
        hr = E_OUTOFMEMORY;
        goto done;
    }
    for (i = 0; i < count; ++i)
    {
        unsigned int best = i;
        struct dwrite_wss_match selected;

        for (j = i + 1; j < count; ++j)
            if (wss_match_precedes(&matches[j], &matches[best]))
                best = j;
        selected = matches[best];
        if (best != i)
        {
            memmove(matches + i + 1, matches + i, (best - i) * sizeof(*matches));
            matches[i] = selected;
        }
        entries[i] = addref_fontset_entry(selected.entry);
    }
    init_fontset(result, source->factory, entries, count, FALSE, source->expiration, FONTSET_CALLER);
    *fontset = (IDWriteFontSet *)&result->IDWriteFontSet4_iface;

done:
    for (i = 0; i < count; ++i)
        release_fontset_entry(matches[i].entry);
    free(matches);
    return hr;
}

static BOOL fontset_entry_matches_hybrid_name(struct dwrite_fontset_entry *entry, const DWRITE_FONT_PROPERTY *property)
{
    IDWriteLocalizedStrings *values = fontset_entry_get_property(entry, property->propertyId);
    BOOL matches;

    if (!values && property->propertyId == DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME)
        values = fontset_entry_get_property(entry, DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME);
    else if (!values && property->propertyId == DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME)
        values = fontset_entry_get_property(entry, DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME);
    if (!values)
        return FALSE;

    matches = localizedstrings_contains(values, property->propertyValue);
    IDWriteLocalizedStrings_Release(values);
    return matches;
}

static HRESULT fontset_match_axis_values(struct dwrite_fontset *source, const DWRITE_FONT_PROPERTY *property,
        const DWRITE_FONT_AXIS_VALUE *axis_values, unsigned int num_values, DWRITE_FONT_SIMULATIONS allowed_simulations,
        BOOL hybrid, IDWriteFontSet4 **fontset)
{
    const DWRITE_FONT_PROPERTY wss_family = {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME,
            property ? property->propertyValue : NULL, L""};
    struct dwrite_fontset_entry **entries = NULL;
    struct dwrite_font_match *matches = NULL;
    struct dwrite_fontset *result;
    unsigned int count = 0, i, j;
    HRESULT hr = S_OK;

    if (source->count && !(matches = calloc(source->count, sizeof(*matches))))
        return E_OUTOFMEMORY;

    for (i = 0; i < source->count; ++i)
    {
        struct dwrite_fontset_entry *entry = source->entries[i];
        struct dwrite_font_match match = {.index = i};

        if (property && (hybrid ? !fontset_entry_matches_hybrid_name(entry, property)
                : !fontset_entry_matches_properties(entry, property, 1, FALSE)))
            continue;
        if (hybrid && property && property->propertyId == DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME)
            match.wss_family_match = fontset_entry_matches_hybrid_name(entry, &wss_family);
        if (FAILED(hr = font_match_score(entry, axis_values, num_values, allowed_simulations, hybrid, &match)))
            goto done;

        for (j = 0; j < count && !fontset_is_same_resource(matches[j].entry, entry); ++j) {}
        if (j == count)
            matches[count++] = match;
        else if ((hybrid ? font_match_compare_source(&match, &matches[j]) :
                font_match_compare(&match, &matches[j])) < 0)
        {
            release_fontset_entry(matches[j].entry);
            matches[j] = match;
        }
        else
            release_fontset_entry(match.entry);
    }
    if (count && !(entries = calloc(count, sizeof(*entries))))
    {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    if (!(result = calloc(1, sizeof(*result))))
    {
        free(entries);
        hr = E_OUTOFMEMORY;
        goto done;
    }
    if (count)
        qsort(matches, count, sizeof(*matches), font_match_compare);
    for (i = 0; i < count; ++i)
        entries[i] = addref_fontset_entry(matches[i].entry);
    init_fontset(result, source->factory, entries, count, FALSE, source->expiration, FONTSET_CALLER);
    *fontset = &result->IDWriteFontSet4_iface;

done:
    for (i = 0; i < count; ++i)
        release_fontset_entry(matches[i].entry);
    free(matches);
    return hr;
}

static HRESULT WINAPI dwritefontset1_GetMatchingFonts(IDWriteFontSet4 *iface, DWRITE_FONT_PROPERTY const *property,
        DWRITE_FONT_AXIS_VALUE const *axis_values, UINT32 num_values, IDWriteFontSet1 **fontset)
{
    struct dwrite_fontset *source = impl_from_IDWriteFontSet4(iface);

    TRACE("%p, %p, %p, %u, %p.\n", iface, property, axis_values, num_values, fontset);

    if (!fontset)
        return E_INVALIDARG;
    *fontset = NULL;
    if (!property || !property->propertyValue || (num_values && !axis_values))
        return E_INVALIDARG;
    return fontset_match_axis_values(source, property, axis_values, num_values,
            DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE, FALSE, (IDWriteFontSet4 **)fontset);
}

UINT32 font_get_derived_axis_values(const DWRITE_FONT_AXIS_VALUE *input, UINT32 input_count, DWRITE_FONT_WEIGHT weight,
        DWRITE_FONT_STRETCH stretch, DWRITE_FONT_STYLE style, float size, DWRITE_FONT_AXIS_VALUE *output)
{
    const DWRITE_FONT_AXIS_VALUE defaults[] =
    {
        {DWRITE_FONT_AXIS_TAG_WEIGHT, weight},
        {DWRITE_FONT_AXIS_TAG_WIDTH, stretch > DWRITE_FONT_STRETCH_UNDEFINED && stretch < ARRAY_SIZE(width_axis_values) ?
                width_axis_values[stretch] : width_axis_values[DWRITE_FONT_STRETCH_NORMAL]},
        {DWRITE_FONT_AXIS_TAG_ITALIC, style == DWRITE_FONT_STYLE_ITALIC ? 1.0f : 0.0f},
        {DWRITE_FONT_AXIS_TAG_SLANT, style == DWRITE_FONT_STYLE_ITALIC ? -12.0f :
                style == DWRITE_FONT_STYLE_OBLIQUE ? -20.0f : 0.0f},
        {DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE, size * 0.75f},
    };
    unsigned int i, j, provided = 0, count = 0;

    if (!output || (input_count && !input))
        return 0;
    for (i = 0; i < input_count; ++i)
        for (j = 0; j < ARRAY_SIZE(defaults); ++j)
            if (input[i].axisTag == defaults[j].axisTag)
                provided |= 1u << j;
    for (i = 0; i < ARRAY_SIZE(defaults); ++i)
        if (!(provided & (1u << i)) && (defaults[i].axisTag != DWRITE_FONT_AXIS_TAG_OPTICAL_SIZE || size > 0.0f))
            output[count++] = defaults[i];
    return count;
}

static UINT32 WINAPI dwritefontset4_ConvertWeightStretchStyleToFontAxisValues(IDWriteFontSet4 *iface,
        DWRITE_FONT_AXIS_VALUE const *input, UINT32 input_count, DWRITE_FONT_WEIGHT weight,
        DWRITE_FONT_STRETCH stretch, DWRITE_FONT_STYLE style, float size, DWRITE_FONT_AXIS_VALUE *output)
{
    TRACE("%p, %p, %u, %u, %u, %u, %.8e, %p.\n", iface, input, input_count, weight, stretch, style, size, output);

    return font_get_derived_axis_values(input, input_count, weight, stretch, style, size, output);
}

static HRESULT WINAPI dwritefontset4_GetMatchingFonts(IDWriteFontSet4 *iface, const WCHAR *family,
        const DWRITE_FONT_AXIS_VALUE *values, UINT32 count, DWRITE_FONT_SIMULATIONS allowed_simulations,
        IDWriteFontSet4 **fontset)
{
    struct dwrite_fontset *source = impl_from_IDWriteFontSet4(iface);
    const DWRITE_FONT_PROPERTY properties[] =
    {
        {DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME, family, L""},
        {DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME, family, L""},
        {DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME, family, L""},
        {DWRITE_FONT_PROPERTY_ID_FULL_NAME, family, L""},
    };
    static const DWRITE_FONT_AXIS_TAG family_axes[] = {DWRITE_FONT_AXIS_TAG_WEIGHT, DWRITE_FONT_AXIS_TAG_ITALIC,
            DWRITE_FONT_AXIS_TAG_SLANT, DWRITE_FONT_AXIS_TAG_WIDTH};
    DWRITE_FONT_AXIS_VALUE filtered[ARRAY_SIZE(family_axes)];
    unsigned int i, j, k, axis_count, num_filtered = 0;

    TRACE("%p, %s, %p, %u, %#x, %p.\n", iface, debugstr_w(family), values, count, allowed_simulations, fontset);

    if (!fontset)
        return E_INVALIDARG;
    *fontset = NULL;
    if (!family || (count && !values))
        return E_INVALIDARG;
    for (i = 0; i < ARRAY_SIZE(properties); ++i)
    {
        for (j = 0; j < source->count; ++j)
            if (fontset_entry_matches_hybrid_name(source->entries[j], &properties[i]))
                break;
        if (j < source->count)
        {
            if (properties[i].propertyId == DWRITE_FONT_PROPERTY_ID_FULL_NAME)
                return fontset_match_axis_values(source, &properties[i], NULL, 0, DWRITE_FONT_SIMULATIONS_NONE,
                        TRUE, fontset);
            if (properties[i].propertyId == DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME)
                return fontset_match_axis_values(source, &properties[i], values, count, allowed_simulations, TRUE, fontset);

            axis_count = properties[i].propertyId == DWRITE_FONT_PROPERTY_ID_WIN32_FAMILY_NAME ?
                    ARRAY_SIZE(family_axes) - 1 : ARRAY_SIZE(family_axes);
            for (j = 0; j < axis_count; ++j)
            {
                for (k = 0; k < count && values[k].axisTag != family_axes[j]; ++k) {}
                if (k < count)
                    filtered[num_filtered++] = values[k];
            }
            return fontset_match_axis_values(source, &properties[i], filtered, num_filtered, allowed_simulations,
                    TRUE, fontset);
        }
    }
    return fontset_create_from_set(source->factory, NULL, 0, FALSE, source->expiration, (IDWriteFontSet **)fontset);
}

static HRESULT WINAPI dwritefontset1_GetFirstFontResources(IDWriteFontSet4 *iface, IDWriteFontSet1 **fontset)
{
    struct dwrite_fontset *set = fontset_from_iface(iface), *source = impl_from_IDWriteFontSet4(iface);
    struct dwrite_fontset *first, *installed;
    struct dwrite_fontset_entry **entries;
    unsigned int i, j, count = 0;
    IDWriteFontSet *copy;
    HRESULT hr;

    TRACE("%p, %p.\n", iface, fontset);

    if (!fontset)
        return E_INVALIDARG;
    *fontset = NULL;
    if (source != set || source->count < 2)
        return fontset_create_from_set(source->factory, source->entries, source->count, source->is_system,
                source->expiration, (IDWriteFontSet **)fontset);

    if (!(entries = calloc(source->count, sizeof(*entries))))
        return E_OUTOFMEMORY;
    for (i = 0; i < source->count; ++i)
    {
        for (j = 0; j < count && !fontset_is_same_resource(entries[j], source->entries[i]); ++j) {}
        if (j == count)
            entries[count++] = source->entries[i];
    }
    if (count == source->count)
    {
        free(entries);
        return fontset_create_from_set(source->factory, source->entries, source->count, source->is_system,
                source->expiration, (IDWriteFontSet **)fontset);
    }
    if (!(first = calloc(1, sizeof(*first))))
    {
        free(entries);
        return E_OUTOFMEMORY;
    }
    for (i = 0; i < count; ++i)
        addref_fontset_entry(entries[i]);
    init_fontset(first, source->factory, entries, count, source->is_system, source->expiration, FONTSET_PARENT);

    if (FAILED(hr = fontset_create_from_set(source->factory, source->entries, source->count, source->is_system,
            source->expiration, &copy)))
    {
        fontset_release(first);
        return hr;
    }
    if ((installed = InterlockedCompareExchangePointer((void **)&set->first_resources, first, NULL)))
    {
        fontset_release(first);
        IDWriteFontSet_Release(copy);
        return fontset_create_from_set(installed->factory, installed->entries, installed->count, installed->is_system,
                installed->expiration, (IDWriteFontSet **)fontset);
    }
    *fontset = (IDWriteFontSet1 *)copy;
    return S_OK;
}

static HRESULT WINAPI dwritefontset1_GetFilteredFonts__(IDWriteFontSet4 *iface, UINT32 const *indices,
        UINT32 num_indices, IDWriteFontSet1 **fontset)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface), *object;
    struct dwrite_fontset_entry **entries = NULL;
    unsigned int i;

    TRACE("%p, %p, %u, %p.\n", iface, indices, num_indices, fontset);

    *fontset = NULL;
    if (num_indices && !indices)
        return E_INVALIDARG;
    for (i = 0; i < num_indices; ++i)
        if (indices[i] >= set->count)
            return E_INVALIDARG;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;
    if (num_indices && !(entries = calloc(num_indices, sizeof(*entries))))
    {
        free(object);
        return E_OUTOFMEMORY;
    }
    for (i = 0; i < num_indices; ++i)
        entries[i] = addref_fontset_entry(set->entries[indices[i]]);
    init_fontset(object, set->factory, entries, num_indices, FALSE, set->expiration, FONTSET_CALLER);

    *fontset = (IDWriteFontSet1 *)&object->IDWriteFontSet4_iface;
    return S_OK;
}

static BOOL fontset_entry_matches_properties(struct dwrite_fontset_entry *entry,
        const DWRITE_FONT_PROPERTY *props, UINT32 count, BOOL select_any)
{
    unsigned int i;

    for (i = 0; i < count; ++i)
    {
        DWRITE_FONT_PROPERTY_ID id = props[i].propertyId;
        IDWriteLocalizedStrings *values;
        BOOL matches = FALSE;

        /* The property filters don't match the numeric WSS values exposed by GetPropertyValues. */
        if (props[i].propertyValue && id > DWRITE_FONT_PROPERTY_ID_NONE && id <= DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FACE_NAME
                && (id < DWRITE_FONT_PROPERTY_ID_WEIGHT || id > DWRITE_FONT_PROPERTY_ID_STYLE)
                && (values = fontset_entry_get_property(entry, id)))
        {
            matches = localizedstrings_contains(values, props[i].propertyValue);
            IDWriteLocalizedStrings_Release(values);
        }
        if (matches == select_any)
            return matches;
    }
    return !select_any;
}

static HRESULT WINAPI dwritefontset_GetPropertyOccurrenceCount(IDWriteFontSet4 *iface,
        const DWRITE_FONT_PROPERTY *property, UINT32 *count)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    unsigned int i;

    TRACE("%p, %p, %p.\n", iface, property, count);

    if (!count)
        return E_INVALIDARG;
    *count = 0;
    if (!property)
        return E_INVALIDARG;

    for (i = 0; i < set->count; ++i)
    {
        if (fontset_entry_matches_properties(set->entries[i], property, 1, FALSE))
            ++*count;
    }
    return S_OK;
}

static UINT32 fontset_get_property_indices(struct dwrite_fontset *set, const DWRITE_FONT_PROPERTY *props,
        UINT32 num_properties, BOOL select_any, UINT32 *indices, UINT32 capacity)
{
    UINT32 i, count = 0;

    for (i = 0; i < set->count; ++i)
    {
        if (!fontset_entry_matches_properties(set->entries[i], props, num_properties, select_any))
            continue;
        if (count < capacity)
            indices[count] = i;
        ++count;
    }
    return count;
}

static HRESULT WINAPI dwritefontset1_GetFilteredFonts(IDWriteFontSet4 *iface, DWRITE_FONT_PROPERTY const *props,
        UINT32 num_properties, BOOL select_any_property, IDWriteFontSet1 **fontset)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    UINT32 *indices = NULL, count;
    HRESULT hr;

    TRACE("%p, %p, %u, %d, %p.\n", iface, props, num_properties, select_any_property, fontset);

    *fontset = NULL;
    if (num_properties && !props)
        return E_INVALIDARG;
    if (!num_properties)
        return fontset_create_from_set(set->factory, set->entries, set->count, FALSE, set->expiration,
                (IDWriteFontSet **)fontset);
    if (set->count && !(indices = calloc(set->count, sizeof(*indices))))
        return E_OUTOFMEMORY;

    count = fontset_get_property_indices(set, props, num_properties, !!select_any_property, indices, set->count);
    hr = dwritefontset1_GetFilteredFonts__(iface, indices, count, fontset);
    free(indices);
    return hr;
}

static HRESULT WINAPI dwritefontset1_GetFilteredFontIndices(IDWriteFontSet4 *iface, DWRITE_FONT_PROPERTY const *props,
        UINT32 num_properties, BOOL select_any_property, UINT32 *indices, UINT32 num_indices, UINT32 *actual_num_indices)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    UINT32 count;

    TRACE("%p, %p, %u, %d, %p, %u, %p.\n", iface, props, num_properties, select_any_property, indices,
            num_indices, actual_num_indices);

    *actual_num_indices = 0;
    if ((num_properties && !props) || (num_indices && !indices))
        return E_INVALIDARG;

    count = fontset_get_property_indices(set, props, num_properties, !!select_any_property, indices, num_indices);
    if (count < num_indices)
        memset(indices + count, 0, (num_indices - count) * sizeof(*indices));
    *actual_num_indices = count;

    return num_indices < count ? E_NOT_SUFFICIENT_BUFFER : S_OK;
}

static HRESULT fontset_get_file_axes(const struct dwrite_fontset_entry *entry,
        struct dwrite_var_axis **axes, unsigned int *count)
{
    struct file_stream_desc desc;
    HRESULT hr;

    if (FAILED(hr = get_filestream_from_file(entry->file, &desc.stream)))
        return hr;
    desc.face_type = entry->face_type;
    desc.face_index = entry->face_index;
    hr = opentype_get_font_var_axis(&desc, axes, count);
    IDWriteFontFileStream_Release(desc.stream);
    return hr;
}

static HRESULT fontset_get_entry_axes(const struct dwrite_fontset_entry *entry,
        struct dwrite_var_axis **axes, unsigned int *count)
{
    if (!entry->axes)
        return fontset_get_file_axes(entry, axes, count);

    if (!(*axes = malloc(entry->axis_count * sizeof(**axes))))
        return E_OUTOFMEMORY;
    *count = entry->axis_count;
    memcpy(*axes, entry->axes, *count * sizeof(**axes));
    return S_OK;
}

static float fontset_entry_axis_value(const struct dwrite_fontset_entry *entry, const struct dwrite_var_axis *axis)
{
    unsigned int i;

    for (i = 0; i < entry->axis_value_count; ++i)
    {
        if (entry->axis_values[i].axisTag == axis->tag)
        {
            float value = entry->axis_values[i].value;

            if (value < axis->min_value)
                return axis->min_value;
            if (value > axis->max_value)
                return axis->max_value;
            return value;
        }
    }

    return axis->default_value;
}

static BOOL fontset_entry_matches_axis_range(const struct dwrite_fontset_entry *entry,
        const struct dwrite_var_axis *axes, unsigned int axis_count, const DWRITE_FONT_AXIS_RANGE *range)
{
    unsigned int i;

    if (entry->axes)
    {
        for (i = 0; i < entry->axis_value_count; ++i)
        {
            if (entry->axis_values[i].axisTag == range->axisTag &&
                    entry->axis_values[i].value >= range->minValue && entry->axis_values[i].value <= range->maxValue)
                return TRUE;
        }
        return FALSE;
    }

    for (i = 0; i < axis_count; ++i)
    {
        float value;

        if (axes[i].tag != range->axisTag)
            continue;
        value = fontset_entry_axis_value(entry, &axes[i]);
        if (range->axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && (entry->simulations & DWRITE_FONT_SIMULATIONS_BOLD))
            value = DWRITE_FONT_WEIGHT_BOLD;
        else if (range->axisTag == DWRITE_FONT_AXIS_TAG_SLANT && (entry->simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE))
            value = -20.0f;
        return value >= range->minValue && value <= range->maxValue;
    }
    return FALSE;
}

static BOOL fontset_entry_matches_axis_ranges(const struct dwrite_fontset_entry *entry,
        const struct dwrite_var_axis *axes, unsigned int axis_count,
        const DWRITE_FONT_AXIS_RANGE *ranges, unsigned int range_count, BOOL select_any)
{
    unsigned int i;

    for (i = 0; i < range_count; ++i)
    {
        BOOL matches = fontset_entry_matches_axis_range(entry, axes, axis_count, &ranges[i]);
        if (matches == select_any)
            return matches;
    }
    return !select_any;
}

static HRESULT WINAPI dwritefontset1_GetFilteredFontIndices_(IDWriteFontSet4 *iface, DWRITE_FONT_AXIS_RANGE const *ranges,
        UINT32 num_ranges, BOOL select_any_range, UINT32 *indices, UINT32 num_indices, UINT32 *actual_num_indices)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    size_t bytes = (size_t)num_indices * sizeof(*indices);
    unsigned int i, matched = 0;
    HRESULT hr;

    TRACE("%p, %p, %u, %d, %p, %u, %p.\n", iface, ranges, num_ranges, select_any_range, indices,
            num_indices, actual_num_indices);

    if (!actual_num_indices)
        return E_INVALIDARG;
    *actual_num_indices = 0;
    if ((num_ranges && !ranges) || (num_indices && !indices) || bytes / sizeof(*indices) != num_indices)
        return E_INVALIDARG;
    if (bytes)
        memset(indices, 0, bytes);

    for (i = 0; i < set->count; ++i)
    {
        struct dwrite_var_axis *axes = NULL;
        unsigned int count = 0;
        BOOL matches;

        if (num_ranges && !set->entries[i]->axes && FAILED(hr = fontset_get_entry_axes(set->entries[i], &axes, &count)))
        {
            if (bytes)
                memset(indices, 0, bytes);
            return hr;
        }
        matches = fontset_entry_matches_axis_ranges(set->entries[i], axes, count, ranges, num_ranges, !!select_any_range);
        free(axes);
        if (!matches)
            continue;
        if (matched < num_indices)
            indices[matched] = i;
        ++matched;
    }
    *actual_num_indices = matched;
    return matched > num_indices ? E_NOT_SUFFICIENT_BUFFER : S_OK;
}

static HRESULT WINAPI dwritefontset1_GetFilteredFonts_(IDWriteFontSet4 *iface, DWRITE_FONT_AXIS_RANGE const *axis_ranges,
        UINT32 num_ranges, BOOL select_any_range, IDWriteFontSet1 **fontset)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    UINT32 *indices = NULL, count;
    HRESULT hr;

    TRACE("%p, %p, %u, %d, %p.\n", iface, axis_ranges, num_ranges, select_any_range, fontset);

    *fontset = NULL;
    if (num_ranges && !axis_ranges)
        return E_INVALIDARG;
    if (!num_ranges)
        return fontset_create_from_set(set->factory, set->entries, select_any_range ? 0 : set->count,
                FALSE, set->expiration, (IDWriteFontSet **)fontset);
    if (set->count && !(indices = calloc(set->count, sizeof(*indices))))
        return E_OUTOFMEMORY;
    hr = dwritefontset1_GetFilteredFontIndices_(iface, axis_ranges, num_ranges, select_any_range, indices, set->count, &count);
    if (SUCCEEDED(hr))
        hr = dwritefontset1_GetFilteredFonts__(iface, indices, count, fontset);
    free(indices);
    return hr;
}

static HRESULT fontset_prepare_axis_ranges(DWRITE_FONT_AXIS_RANGE *ranges, UINT32 capacity, UINT32 *count)
{
    size_t bytes = (size_t)capacity * sizeof(*ranges);

    if (!count || (capacity && !ranges) || bytes / sizeof(*ranges) != capacity)
        return E_INVALIDARG;

    *count = 0;
    if (bytes)
        memset(ranges, 0, bytes);
    return S_OK;
}

static HRESULT WINAPI dwritefontset1_GetFontAxisRanges_(IDWriteFontSet4 *iface, UINT32 font_index,
        DWRITE_FONT_AXIS_RANGE *axis_ranges, UINT32 num_ranges, UINT32 *actual_num_ranges)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    struct dwrite_var_axis *axes;
    unsigned int count, i;
    HRESULT hr;

    TRACE("%p, %u, %p, %u, %p.\n", iface, font_index, axis_ranges, num_ranges, actual_num_ranges);

    if (FAILED(hr = fontset_prepare_axis_ranges(axis_ranges, num_ranges, actual_num_ranges)))
        return hr;
    if (font_index >= set->count)
        return E_FAIL;
    if (FAILED(hr = fontset_get_entry_axes(set->entries[font_index], &axes, &count)))
        return hr;

    *actual_num_ranges = count;
    for (i = 0; i < min(count, num_ranges); ++i)
    {
        axis_ranges[i].axisTag = axes[i].tag;
        axis_ranges[i].minValue = axes[i].min_value;
        axis_ranges[i].maxValue = axes[i].max_value;
    }
    free(axes);
    return num_ranges < count ? E_NOT_SUFFICIENT_BUFFER : S_OK;
}

static HRESULT fontset_add_axis_range(DWRITE_FONT_AXIS_RANGE **ranges, size_t *count, size_t *capacity,
        const struct dwrite_var_axis *axis)
{
    DWRITE_FONT_AXIS_RANGE *range;
    size_t i;

    for (i = 0; i < *count; ++i)
    {
        range = &(*ranges)[i];
        if (range->axisTag == axis->tag)
        {
            range->minValue = min(range->minValue, axis->min_value);
            range->maxValue = max(range->maxValue, axis->max_value);
            return S_OK;
        }
    }

    if (*count == ~0u || !dwrite_array_reserve((void **)ranges, capacity, *count + 1, sizeof(**ranges)))
        return E_OUTOFMEMORY;
    range = &(*ranges)[(*count)++];
    range->axisTag = axis->tag;
    range->minValue = axis->min_value;
    range->maxValue = axis->max_value;
    return S_OK;
}

static HRESULT WINAPI dwritefontset1_GetFontAxisRanges(IDWriteFontSet4 *iface, DWRITE_FONT_AXIS_RANGE *axis_ranges,
        UINT32 num_ranges, UINT32 *actual_num_ranges)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    size_t count = 0, capacity = 0;
    DWRITE_FONT_AXIS_RANGE *ranges = NULL;
    unsigned int i, j, axis_count;
    struct dwrite_var_axis *axes;
    HRESULT hr;

    TRACE("%p, %p, %u, %p.\n", iface, axis_ranges, num_ranges, actual_num_ranges);

    if (FAILED(hr = fontset_prepare_axis_ranges(axis_ranges, num_ranges, actual_num_ranges)))
        return hr;

    for (i = 0; i < set->count; ++i)
    {
        if (FAILED(hr = fontset_get_entry_axes(set->entries[i], &axes, &axis_count)))
            break;
        for (j = 0; j < axis_count; ++j)
            if (FAILED(hr = fontset_add_axis_range(&ranges, &count, &capacity, &axes[j])))
                break;
        free(axes);
        if (FAILED(hr))
            break;
    }
    if (SUCCEEDED(hr))
    {
        *actual_num_ranges = count;
        if (count && num_ranges)
            memcpy(axis_ranges, ranges, min(count, num_ranges) * sizeof(*axis_ranges));
        if (num_ranges < count)
            hr = E_NOT_SUFFICIENT_BUFFER;
    }
    free(ranges);
    return hr;
}

static HRESULT fontset_entry_create_reference(IDWriteFactory7 *factory, const struct dwrite_fontset_entry *entry,
        DWRITE_FONT_SIMULATIONS simulations, IDWriteFontFaceReference1 **reference)
{
    DWRITE_FONT_AXIS_VALUE *values = NULL;
    struct dwrite_var_axis *axes;
    unsigned int count, i;
    HRESULT hr;

    *reference = NULL;
    if (entry->axes)
        return create_fontfacereference(factory, entry->file, entry->face_index, simulations,
                entry->axis_values, entry->axis_value_count, reference);

    if (FAILED(hr = fontset_get_file_axes(entry, &axes, &count)))
        return hr;
    if (count && !(values = calloc(count, sizeof(*values))))
    {
        free(axes);
        return E_OUTOFMEMORY;
    }

    for (i = 0; i < count; ++i)
    {
        values[i].axisTag = axes[i].tag;
        values[i].value = fontset_entry_axis_value(entry, &axes[i]);
    }
    free(axes);
    hr = create_fontfacereference(factory, entry->file, entry->face_index, simulations, values, count, reference);
    free(values);
    return hr;
}

static HRESULT WINAPI dwritefontset1_GetFontFaceReference(IDWriteFontSet4 *iface, UINT32 index,
        IDWriteFontFaceReference1 **reference)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    struct dwrite_fontset_entry *entry;
    HRESULT hr;

    TRACE("%p, %u, %p.\n", iface, index, reference);

    *reference = NULL;
    if (index >= set->count)
        return E_INVALIDARG;
    entry = set->entries[index];
    hr = fontset_entry_create_reference(set->factory, entry, entry->simulations, reference);
    if (SUCCEEDED(hr))
        impl_from_IDWriteFontFaceReference1(*reference)->fontset_entry = addref_fontset_entry(entry);
    return hr;
}

static HRESULT WINAPI dwritefontset1_CreateFontResource(IDWriteFontSet4 *iface, UINT32 index, IDWriteFontResource **resource)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);

    TRACE("%p, %u, %p.\n", iface, index, resource);

    *resource = NULL;

    if (index >= set->count)
        return E_INVALIDARG;

    return IDWriteFactory7_CreateFontResource(set->factory, set->entries[index]->file,
            set->entries[index]->face_index, resource);
}

static HRESULT WINAPI dwritefontset1_CreateFontFace(IDWriteFontSet4 *iface, UINT32 index, IDWriteFontFace5 **fontface)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);
    struct dwrite_fontset_entry *entry;

    TRACE("%p, %u, %p.\n", iface, index, fontface);

    *fontface = NULL;
    if (index >= set->count)
        return E_INVALIDARG;

    entry = set->entries[index];
    return fontset_create_fontface(set->factory, entry, NULL, entry->simulations, (IDWriteFontFace7 **)fontface);
}

static DWRITE_LOCALITY WINAPI dwritefontset1_GetFontLocality(IDWriteFontSet4 *iface, UINT32 index)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);

    TRACE("%p, %u.\n", iface, index);

    return index < set->count ? DWRITE_LOCALITY_LOCAL : DWRITE_LOCALITY_REMOTE;
}

static HANDLE WINAPI dwritefontset2_GetExpirationEvent(IDWriteFontSet4 *iface)
{
    struct dwrite_fontset *set = fontset_from_iface(iface);

    TRACE("%p.\n", iface);

    return set->expiration ? set->expiration->event : NULL;
}

static DWRITE_FONT_SOURCE_TYPE WINAPI dwritefontset3_GetFontSourceType(IDWriteFontSet4 *iface, UINT32 index)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);

    TRACE("%p, %u.\n", iface, index);

    return index < set->count ? set->entries[index]->source_type : DWRITE_FONT_SOURCE_TYPE_UNKNOWN;
}

static UINT32 WINAPI dwritefontset3_GetFontSourceNameLength(IDWriteFontSet4 *iface, UINT32 index)
{
    TRACE("%p, %u.\n", iface, index);

    return 0;
}

static HRESULT WINAPI dwritefontset3_GetFontSourceName(IDWriteFontSet4 *iface, UINT32 index, WCHAR *buffer, UINT32 buffer_size)
{
    struct dwrite_fontset *set = impl_from_IDWriteFontSet4(iface);

    TRACE("%p, %u, %p, %u.\n", iface, index, buffer, buffer_size);

    if (!buffer_size)
        return E_NOT_SUFFICIENT_BUFFER;
    if (!buffer)
        return E_INVALIDARG;
    buffer[0] = 0;
    return index < set->count ? S_OK : E_INVALIDARG;
}

static const IDWriteFontSet4Vtbl fontsetvtbl =
{
    dwritefontset_QueryInterface,
    dwritefontset_AddRef,
    dwritefontset_Release,
    dwritefontset_GetFontCount,
    dwritefontset_GetFontFaceReference,
    dwritefontset_FindFontFaceReference,
    dwritefontset_FindFontFace,
    dwritefontset_GetPropertyValues__,
    dwritefontset_GetPropertyValues_,
    dwritefontset_GetPropertyValues,
    dwritefontset_GetPropertyOccurrenceCount,
    dwritefontset_GetMatchingFonts_,
    dwritefontset_GetMatchingFonts,
    dwritefontset1_GetMatchingFonts,
    dwritefontset1_GetFirstFontResources,
    dwritefontset1_GetFilteredFonts__,
    dwritefontset1_GetFilteredFonts_,
    dwritefontset1_GetFilteredFonts,
    dwritefontset1_GetFilteredFontIndices_,
    dwritefontset1_GetFilteredFontIndices,
    dwritefontset1_GetFontAxisRanges_,
    dwritefontset1_GetFontAxisRanges,
    dwritefontset1_GetFontFaceReference,
    dwritefontset1_CreateFontResource,
    dwritefontset1_CreateFontFace,
    dwritefontset1_GetFontLocality,
    dwritefontset2_GetExpirationEvent,
    dwritefontset3_GetFontSourceType,
    dwritefontset3_GetFontSourceNameLength,
    dwritefontset3_GetFontSourceName,
    dwritefontset4_ConvertWeightStretchStyleToFontAxisValues,
    dwritefontset4_GetMatchingFonts,
};

static struct dwrite_fontset *unsafe_impl_from_IDWriteFontSet(IDWriteFontSet *iface)
{
    if (!iface)
        return NULL;
    assert(iface->lpVtbl == (IDWriteFontSetVtbl *)&fontsetvtbl);
    return impl_from_IDWriteFontSet4((IDWriteFontSet4 *)iface);
}

static HRESULT fontset_create_entry(IDWriteFontFile *file, DWRITE_FONT_FACE_TYPE face_type,
        unsigned int face_index, unsigned int simulations, struct dwrite_fontset_entry **ret)
{
    struct dwrite_fontset_entry *entry;

    if (!(entry = calloc(1, sizeof(*entry))))
        return E_OUTOFMEMORY;

    entry->refcount = 1;
    entry->file = file;
    IDWriteFontFile_AddRef(entry->file);
    entry->face_type = face_type;
    entry->face_index = face_index;
    entry->simulations = simulations;

    *ret = entry;

    return S_OK;
}

static void init_fontset(struct dwrite_fontset *object, IDWriteFactory7 *factory,
        struct dwrite_fontset_entry **entries, unsigned int count, BOOL is_system, struct font_expiration *expiration,
        enum fontset_owner owner)
{
    object->IDWriteFontSet4_iface.lpVtbl = &fontsetvtbl;
    object->refcount = 1;
    object->factory = factory;
    if (owner == FONTSET_CALLER)
        IDWriteFactory7_AddRef(factory);
    object->entries = entries;
    object->count = count;
    object->is_system = is_system;
    object->expiration = addref_font_expiration(expiration);
    object->factory_cached = owner == FONTSET_FACTORY;
}

#ifdef __LIBERNT__
/* A font set made from a collection keeps the factory alive without a COM reference */
static void fontset_use_internal_factory_ref(IDWriteFontSet1 *iface)
{
    struct dwrite_fontset *set = fontset_from_iface((IDWriteFontSet4 *)iface);

    assert(!set->internal_ref);
    factory_internal_addref(set->factory);
    IDWriteFactory7_Release(set->factory);
    set->internal_ref = TRUE;
}
#endif

static HRESULT fontset_copy_entries(IDWriteFactory7 *factory, struct dwrite_fontset_entry **src_entries,
        unsigned int count, BOOL is_system, struct font_expiration *expiration, enum fontset_owner owner,
        struct dwrite_fontset **ret)
{
    struct dwrite_fontset_entry **entries = NULL;
    struct dwrite_fontset *object;
    unsigned int i;

    *ret = NULL;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    if (count)
    {
        if (!(entries = calloc(count, sizeof(*entries))))
        {
            free(object);
            return E_OUTOFMEMORY;
        }

        for (i = 0; i < count; ++i)
            entries[i] = addref_fontset_entry(src_entries[i]);
    }
    init_fontset(object, factory, entries, count, is_system, expiration, owner);

    *ret = object;

    return S_OK;
}

static HRESULT fontset_create_from_set(IDWriteFactory7 *factory, struct dwrite_fontset_entry **src_entries,
        unsigned int count, BOOL is_system, struct font_expiration *expiration, IDWriteFontSet **ret)
{
    struct dwrite_fontset *object;
    HRESULT hr;

    *ret = NULL;
    if (SUCCEEDED(hr = fontset_copy_entries(factory, src_entries, count, is_system, expiration, FONTSET_CALLER, &object)))
        *ret = (IDWriteFontSet *)&object->IDWriteFontSet4_iface;
    return hr;
}

HRESULT fontset_clone_cached_set(IDWriteFontSet4 *iface, IDWriteFontSet4 **ret)
{
    struct dwrite_fontset *source = impl_from_IDWriteFontSet4(iface), *object;
    HRESULT hr;

    *ret = NULL;
    if (SUCCEEDED(hr = fontset_copy_entries(source->factory, source->entries, source->count,
            source->is_system, source->expiration, FONTSET_FACTORY, &object)))
        *ret = &object->IDWriteFontSet4_iface;
    return hr;
}

static HRESULT fontset_create_from_font_data(IDWriteFactory7 *factory, struct dwrite_font_data **fonts,
        unsigned int count, struct font_expiration *expiration, IDWriteFontSet1 **ret)
{
    struct dwrite_fontset_entry **entries = NULL;
    struct dwrite_fontset *object;
    unsigned int i;
    HRESULT hr;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    if (count)
    {
        if (!(entries = calloc(count, sizeof(*entries))))
        {
            free(object);
            return E_OUTOFMEMORY;
        }

        /* FIXME: set available properties too */

        for (i = 0; i < count; ++i)
        {
            const struct dwrite_font_data *data = fonts[i];
            const struct dwrite_fontset_entry *source = data->fontset_entry;
            struct dwrite_fontset_entry *entry;

            if (FAILED(hr = fontset_create_entry(data->file, data->face_type, data->face_index,
                    data->simulations, &entry)))
                goto failed;

            if (source)
            {
                size_t size = source->axis_value_count * sizeof(*source->axis_values);

                if (!(entry->axis_values = malloc(size)))
                {
                    release_fontset_entry(entry);
                    hr = E_OUTOFMEMORY;
                    goto failed;
                }
                memcpy(entry->axis_values, source->axis_values, size);
                entry->axis_value_count = source->axis_value_count;
                entry->named_instance = TRUE;
            }
            entries[i] = entry;
        }
    }
    init_fontset(object, factory, entries, count, FALSE, expiration, FONTSET_CALLER);

    *ret = (IDWriteFontSet1 *)&object->IDWriteFontSet4_iface;

    return S_OK;

failed:
    while (i)
        release_fontset_entry(entries[--i]);
    free(entries);
    free(object);
    return hr;
}

static HRESULT WINAPI dwritefontsetbuilder_QueryInterface(IDWriteFontSetBuilder2 *iface,
        REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFontSetBuilder2) ||
            IsEqualIID(riid, &IID_IDWriteFontSetBuilder1) ||
            IsEqualIID(riid, &IID_IDWriteFontSetBuilder) ||
            IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteFontSetBuilder2_AddRef(iface);
        return S_OK;
    }

    WARN("Unsupported interface %s.\n", debugstr_guid(riid));
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefontsetbuilder_AddRef(IDWriteFontSetBuilder2 *iface)
{
    struct dwrite_fontset_builder *builder = impl_from_IDWriteFontSetBuilder2(iface);
    ULONG refcount = InterlockedIncrement(&builder->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI dwritefontsetbuilder_Release(IDWriteFontSetBuilder2 *iface)
{
    struct dwrite_fontset_builder *builder = impl_from_IDWriteFontSetBuilder2(iface);
    ULONG refcount = InterlockedDecrement(&builder->refcount);
    unsigned int i;

    TRACE("%p, refcount %lu.\n", iface, refcount);

    if (!refcount)
    {
        IDWriteFactory7_Release(builder->factory);
        for (i = 0; i < builder->count; ++i)
            release_fontset_entry(builder->entries[i]);
        free(builder->entries);
        free(builder);
    }

    return refcount;
}

static unsigned int fontset_get_property_number(const struct dwrite_fontset_entry_desc *desc,
        DWRITE_FONT_PROPERTY_ID property, unsigned int fallback)
{
    unsigned int i;

    for (i = 0; i < desc->property_count; ++i)
    {
        const DWRITE_FONT_PROPERTY *candidate = &desc->props[i];
        WCHAR *end;
        unsigned long value;

        if (candidate->propertyId != property || !candidate->propertyValue)
            continue;
        value = wcstoul(candidate->propertyValue, &end, 10);
        if (end != candidate->propertyValue && !*end && value <= UINT_MAX)
            return value;
    }

    return fallback;
}

static HRESULT fontset_init_builder_metadata(struct dwrite_fontset_entry *entry,
        const struct dwrite_fontset_entry_desc *desc)
{
    static const DWRITE_FONT_AXIS_TAG tags[] =
    {
        DWRITE_FONT_AXIS_TAG_WEIGHT, DWRITE_FONT_AXIS_TAG_WIDTH,
        DWRITE_FONT_AXIS_TAG_ITALIC, DWRITE_FONT_AXIS_TAG_SLANT,
    };
    unsigned int count = desc->axis_range_count, i, j, stretch, style;
    IDWriteLocalizedStrings *typographic, *wss;
    HRESULT hr;
    float defaults[ARRAY_SIZE(tags)];

    for (i = 0; i < desc->property_count; ++i)
    {
        const DWRITE_FONT_PROPERTY *prop = &desc->props[i];
        IDWriteLocalizedStrings **strings;

        if (!prop->propertyId || prop->propertyId >= ARRAY_SIZE(entry->props))
            continue;
        if (!prop->propertyValue)
            return E_INVALIDARG;

        strings = &entry->props[prop->propertyId];
        if (!*strings && FAILED(hr = create_localizedstrings(strings)))
            return hr;
        hr = add_localizedstring_sorted(*strings, prop->localeName ? prop->localeName : L"", prop->propertyValue);
        if (FAILED(hr))
            return hr;
    }

    typographic = entry->props[DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME];
    wss = entry->props[DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME];
    if (!!typographic != !!wss)
    {
        IDWriteLocalizedStrings *names = typographic ? typographic : wss;

        IDWriteLocalizedStrings_AddRef(names);
        entry->props[DWRITE_FONT_PROPERTY_ID_TYPOGRAPHIC_FAMILY_NAME] = names;
        entry->props[DWRITE_FONT_PROPERTY_ID_WEIGHT_STRETCH_STYLE_FAMILY_NAME] = names;
    }

    stretch = fontset_get_property_number(desc, DWRITE_FONT_PROPERTY_ID_STRETCH, DWRITE_FONT_STRETCH_NORMAL);
    style = fontset_get_property_number(desc, DWRITE_FONT_PROPERTY_ID_STYLE, DWRITE_FONT_STYLE_NORMAL);
    defaults[0] = fontset_get_property_number(desc, DWRITE_FONT_PROPERTY_ID_WEIGHT, DWRITE_FONT_WEIGHT_NORMAL);
    defaults[1] = stretch && stretch < ARRAY_SIZE(width_axis_values) ? width_axis_values[stretch] : 100.0f;
    defaults[2] = style == DWRITE_FONT_STYLE_ITALIC ? 1.0f : 0.0f;
    defaults[3] = style == DWRITE_FONT_STYLE_ITALIC || style == DWRITE_FONT_STYLE_OBLIQUE ? -12.0f : 0.0f;

    if (count > UINT_MAX - ARRAY_SIZE(tags) ||
            !(entry->axes = calloc(count + ARRAY_SIZE(tags), sizeof(*entry->axes))))
        return E_OUTOFMEMORY;

    for (i = 0; i < count; ++i)
    {
        entry->axes[i].tag = desc->axis_ranges[i].axisTag;
        entry->axes[i].min_value = desc->axis_ranges[i].minValue;
        entry->axes[i].max_value = desc->axis_ranges[i].maxValue;
        entry->axes[i].default_value = desc->axis_ranges[i].minValue;
        entry->axes[i].has_values = TRUE;
    }

    for (i = 0; i < ARRAY_SIZE(tags); ++i)
    {
        for (j = 0; j < desc->axis_range_count && desc->axis_ranges[j].axisTag != tags[i]; ++j) {}
        if (j < desc->axis_range_count)
            continue;
        for (j = 0; j < desc->axis_value_count && desc->axis_values[j].axisTag != tags[i]; ++j) {}
        if (j < desc->axis_value_count)
            defaults[i] = desc->axis_values[j].value;
        entry->axes[count].tag = tags[i];
        entry->axes[count].min_value = entry->axes[count].max_value = entry->axes[count].default_value = defaults[i];
        ++count;
    }
    entry->axis_count = count;

    return S_OK;
}

static HRESULT fontset_builder_add_entry(struct dwrite_fontset_builder *builder, const struct dwrite_fontset_entry_desc *desc)
{
    struct dwrite_fontset_entry *entry;
    HRESULT hr;

    if (!dwrite_array_reserve((void **)&builder->entries, &builder->capacity, builder->count + 1,
            sizeof(*builder->entries)))
    {
        return E_OUTOFMEMORY;
    }

    if (FAILED(hr = fontset_create_entry(desc->file, desc->face_type, desc->face_index, desc->simulations, &entry)))
        return hr;

    if (desc->explicit_metadata && FAILED(hr = fontset_init_builder_metadata(entry, desc)))
    {
        release_fontset_entry(entry);
        return hr;
    }

    entry->source_type = desc->source_type;
    entry->axis_values = desc->axis_values;
    entry->axis_value_count = desc->axis_value_count;
    entry->named_instance = desc->named_instance;
    builder->entries[builder->count++] = entry;

    return S_OK;
}

static HRESULT fontset_get_reference_axes(IDWriteFontFaceReference *reference, struct dwrite_fontset_entry_desc *desc)
{
    IDWriteFontFaceReference1 *extended;
    HRESULT hr;

    hr = IDWriteFontFaceReference_QueryInterface(reference, &IID_IDWriteFontFaceReference1, (void **)&extended);
    if (FAILED(hr))
        return hr == E_NOINTERFACE ? S_OK : hr;

    desc->axis_value_count = IDWriteFontFaceReference1_GetFontAxisValueCount(extended);
    if (desc->axis_value_count)
    {
        if (!(desc->axis_values = calloc(desc->axis_value_count, sizeof(*desc->axis_values))))
            hr = E_OUTOFMEMORY;
        else
            hr = IDWriteFontFaceReference1_GetFontAxisValues(extended, desc->axis_values, desc->axis_value_count);
    }
    IDWriteFontFaceReference1_Release(extended);
    return hr;
}

static HRESULT fontset_builder_add_file(struct dwrite_fontset_builder *builder, IDWriteFontFile *file,
        DWRITE_FONT_SOURCE_TYPE source_type)
{
    struct dwrite_fontset_entry_desc desc = { 0 };
    struct file_stream_desc stream_desc;
    DWRITE_FONT_FILE_TYPE filetype;
    size_t original_count = builder->count;
    unsigned int i, face_count;
    BOOL supported = FALSE;
    HRESULT hr;

    desc.file = file;
    desc.source_type = source_type;
    if (FAILED(hr = IDWriteFontFile_Analyze(desc.file, &supported, &filetype, &desc.face_type, &face_count)))
        return hr;

    if (!supported)
        return DWRITE_E_FILEFORMAT;

    if (FAILED(hr = get_filestream_from_file(file, &stream_desc.stream)))
        return hr;
    stream_desc.face_type = desc.face_type;
    for (i = 0; i < face_count; ++i)
    {
        struct dwrite_font_instances instances;
        unsigned int j;

        desc.face_index = stream_desc.face_index = i;
        opentype_get_font_instances(&stream_desc, &instances);
        desc.named_instance = instances.count != 0;
        desc.axis_value_count = desc.named_instance ? instances.axis_count : 0;
        for (j = 0; j < max(1u, instances.count); ++j)
        {
            desc.axis_values = NULL;
            if (desc.named_instance)
            {
                if (!(desc.axis_values = calloc(desc.axis_value_count, sizeof(*desc.axis_values))))
                {
                    hr = E_OUTOFMEMORY;
                    break;
                }
                opentype_get_font_instance_values(&instances, j, desc.axis_values);
            }
            if (FAILED(hr = fontset_builder_add_entry(builder, &desc)))
            {
                free(desc.axis_values);
                break;
            }
        }
        if (instances.table.context)
            IDWriteFontFileStream_ReleaseFileFragment(stream_desc.stream, instances.table.context);
        if (FAILED(hr))
            break;
    }
    IDWriteFontFileStream_Release(stream_desc.stream);
    if (FAILED(hr))
    {
        while (builder->count > original_count)
            release_fontset_entry(builder->entries[--builder->count]);
    }

    return hr;
}

static HRESULT fontset_builder_add_reference(struct dwrite_fontset_builder *builder,
        IDWriteFontFaceReference *reference, const DWRITE_FONT_PROPERTY *props, unsigned int prop_count,
        BOOL explicit_metadata)
{
    struct dwrite_fontset_entry_desc desc = { 0 };
    DWRITE_FONT_FILE_TYPE file_type;
    unsigned int face_count;
    BOOL supported;
    HRESULT hr;

    if (!reference || (prop_count && !props))
        return E_INVALIDARG;
    desc.explicit_metadata = explicit_metadata;
    desc.props = props;
    desc.property_count = prop_count;

    if (FAILED(hr = IDWriteFontFaceReference_GetFontFile(reference, &desc.file))) return hr;

    if (SUCCEEDED(hr = IDWriteFontFile_Analyze(desc.file, &supported, &file_type, &desc.face_type, &face_count)))
    {
        if (!supported)
            hr = DWRITE_E_FILEFORMAT;

        if (SUCCEEDED(hr))
        {
            desc.face_index = IDWriteFontFaceReference_GetFontFaceIndex(reference);
            desc.simulations = IDWriteFontFaceReference_GetSimulations(reference);
            if (SUCCEEDED(hr = fontset_get_reference_axes(reference, &desc)))
                hr = fontset_builder_add_entry(builder, &desc);
        }
    }

    if (FAILED(hr))
        free(desc.axis_values);
    IDWriteFontFile_Release(desc.file);

    return hr;
}

static HRESULT WINAPI dwritefontsetbuilder_AddFontFaceReference_(IDWriteFontSetBuilder2 *iface,
        IDWriteFontFaceReference *reference, const DWRITE_FONT_PROPERTY *props, UINT32 prop_count)
{
    TRACE("%p, %p, %p, %u.\n", iface, reference, props, prop_count);

    return fontset_builder_add_reference(impl_from_IDWriteFontSetBuilder2(iface), reference, props, prop_count, TRUE);
}

static HRESULT WINAPI dwritefontsetbuilder_AddFontFaceReference(IDWriteFontSetBuilder2 *iface,
        IDWriteFontFaceReference *reference)
{
    TRACE("%p, %p.\n", iface, reference);

    return fontset_builder_add_reference(impl_from_IDWriteFontSetBuilder2(iface), reference, NULL, 0, FALSE);
}

static HRESULT WINAPI dwritefontsetbuilder_AddFontSet(IDWriteFontSetBuilder2 *iface, IDWriteFontSet *fontset)
{
    struct dwrite_fontset_builder *builder = impl_from_IDWriteFontSetBuilder2(iface);
    const struct dwrite_fontset *source;
    unsigned int i;

    TRACE("%p, %p.\n", iface, fontset);

    if (!fontset || fontset->lpVtbl != (const IDWriteFontSetVtbl *)&fontsetvtbl)
        return E_INVALIDARG;

    source = unsafe_impl_from_IDWriteFontSet(fontset);
    if (!source->count)
        return S_OK;
    if (source->count > UINT_MAX - builder->count ||
            !dwrite_array_reserve((void **)&builder->entries, &builder->capacity, builder->count + source->count,
                sizeof(*builder->entries)))
        return E_OUTOFMEMORY;

    for (i = 0; i < source->count; ++i)
        builder->entries[builder->count++] = addref_fontset_entry(source->entries[i]);

    return S_OK;
}

static HRESULT WINAPI dwritefontsetbuilder_CreateFontSet(IDWriteFontSetBuilder2 *iface, IDWriteFontSet **fontset)
{
    struct dwrite_fontset_builder *builder = impl_from_IDWriteFontSetBuilder2(iface);

    TRACE("%p, %p.\n", iface, fontset);

    return fontset_create_from_set(builder->factory, builder->entries, builder->count, builder->is_system, NULL, fontset);
}

HRESULT fontset_builder_create_cached_set(IDWriteFontSetBuilder2 *iface, struct font_expiration *expiration,
        IDWriteFontSet4 **ret)
{
    struct dwrite_fontset_builder *builder = impl_from_IDWriteFontSetBuilder2(iface);
    struct dwrite_fontset *set;

    *ret = NULL;
    if (!(set = calloc(1, sizeof(*set))))
        return E_OUTOFMEMORY;

    init_fontset(set, builder->factory, builder->entries, builder->count, builder->is_system, expiration, FONTSET_FACTORY);
    builder->entries = NULL;
    builder->count = 0;
    builder->capacity = 0;
    *ret = &set->IDWriteFontSet4_iface;
    return S_OK;
}

static HRESULT WINAPI dwritefontsetbuilder1_AddFontFile(IDWriteFontSetBuilder2 *iface, IDWriteFontFile *file)
{
    struct dwrite_fontset_builder *builder = impl_from_IDWriteFontSetBuilder2(iface);

    TRACE("%p, %p.\n", iface, file);

    return fontset_builder_add_file(builder, file, DWRITE_FONT_SOURCE_TYPE_UNKNOWN);
}

static HRESULT WINAPI dwritefontsetbuilder2_AddFont(IDWriteFontSetBuilder2 *iface, IDWriteFontFile *file,
        unsigned int face_index, DWRITE_FONT_SIMULATIONS simulations, const DWRITE_FONT_AXIS_VALUE *axis_values,
        unsigned int num_values, const DWRITE_FONT_AXIS_RANGE *axis_ranges, unsigned int num_ranges,
        const DWRITE_FONT_PROPERTY *props, unsigned int num_properties)
{
    struct dwrite_fontset_builder *builder = impl_from_IDWriteFontSetBuilder2(iface);
    struct dwrite_fontset_entry_desc desc = {0};
    DWRITE_FONT_FILE_TYPE file_type;
    unsigned int face_count;
    BOOL supported;
    HRESULT hr;

    TRACE("%p, %p, %u, %#x, %p, %u, %p, %u, %p, %u.\n", iface, file, face_index, simulations, axis_values,
            num_values, axis_ranges, num_ranges, props, num_properties);

    if (!file || (simulations & ~(DWRITE_FONT_SIMULATIONS_BOLD | DWRITE_FONT_SIMULATIONS_OBLIQUE)) ||
            (num_values && !axis_values) || (num_ranges && !axis_ranges) || (num_properties && !props))
        return E_INVALIDARG;
    if (FAILED(hr = IDWriteFontFile_Analyze(file, &supported, &file_type, &desc.face_type, &face_count)))
        return hr;
    if (!supported)
        return DWRITE_E_FILEFORMAT;

    desc.file = file;
    desc.face_index = face_index;
    desc.axis_value_count = num_values;
    desc.axis_ranges = axis_ranges;
    desc.axis_range_count = num_ranges;
    desc.props = props;
    desc.property_count = num_properties;
    desc.explicit_metadata = TRUE;
    if (num_values)
    {
        if (!(desc.axis_values = calloc(num_values, sizeof(*desc.axis_values))))
            return E_OUTOFMEMORY;
        memcpy(desc.axis_values, axis_values, num_values * sizeof(*desc.axis_values));
    }
    if (FAILED(hr = fontset_builder_add_entry(builder, &desc)))
        free(desc.axis_values);

    return hr;
}

HRESULT fontset_builder_add_font_file(IDWriteFontSetBuilder2 *iface, const WCHAR *filepath,
        DWRITE_FONT_SOURCE_TYPE source_type)
{
    struct dwrite_fontset_builder *builder = impl_from_IDWriteFontSetBuilder2(iface);
    IDWriteFontFile *file;
    HRESULT hr;

    if (FAILED(hr = IDWriteFactory7_CreateFontFileReference(builder->factory, filepath, NULL, &file)))
        return hr;

    hr = fontset_builder_add_file(builder, file, source_type);
    IDWriteFontFile_Release(file);
    return hr;
}

static HRESULT WINAPI dwritefontsetbuilder2_AddFontFile(IDWriteFontSetBuilder2 *iface, const WCHAR *filepath)
{
    TRACE("%p, %s.\n", iface, debugstr_w(filepath));

    return fontset_builder_add_font_file(iface, filepath, DWRITE_FONT_SOURCE_TYPE_UNKNOWN);
}

static const IDWriteFontSetBuilder2Vtbl fontsetbuildervtbl =
{
    dwritefontsetbuilder_QueryInterface,
    dwritefontsetbuilder_AddRef,
    dwritefontsetbuilder_Release,
    dwritefontsetbuilder_AddFontFaceReference_,
    dwritefontsetbuilder_AddFontFaceReference,
    dwritefontsetbuilder_AddFontSet,
    dwritefontsetbuilder_CreateFontSet,
    dwritefontsetbuilder1_AddFontFile,
    dwritefontsetbuilder2_AddFont,
    dwritefontsetbuilder2_AddFontFile,
};

HRESULT create_fontset_builder(IDWriteFactory7 *factory, BOOL is_system, IDWriteFontSetBuilder2 **ret)
{
    struct dwrite_fontset_builder *builder;

    *ret = NULL;

    if (!(builder = calloc(1, sizeof(*builder))))
        return E_OUTOFMEMORY;

    builder->IDWriteFontSetBuilder2_iface.lpVtbl = &fontsetbuildervtbl;
    builder->refcount = 1;
    builder->is_system = is_system;
    builder->factory = factory;
    IDWriteFactory7_AddRef(builder->factory);

    *ret = &builder->IDWriteFontSetBuilder2_iface;

    return S_OK;
}
