/*
 * GDI font objects
 *
 * Copyright 1993 Alexandre Julliard
 *           1997 Alex Korobka
 * Copyright 2002,2003 Shachar Shemesh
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

#include "fontp.h"
#include "glyphcache.h"
#include "w32kumfd.h"

typedef struct _W32K_FONT_KEY_SESSION
{
    HKEY wine_fonts_key;
} W32K_FONT_KEY_SESSION;

W32K_DEFINE_SESSION_PART(W32kFontKeySession, W32K_FONT_KEY_SESSION, NULL);

#define W32kFontKeySessionOf() W32K_FULL_SESSION(W32kFontKeySession, W32K_FONT_KEY_SESSION)
#define wine_fonts_key (W32kFontKeySessionOf()->wine_fonts_key)

static inline struct font_physdev *get_font_dev( PHYSDEV dev )
{
    return (struct font_physdev *)dev;
}

struct gdi_font_family
{
    struct wine_rb_entry    name_entry;
    struct wine_rb_entry    second_name_entry;
    unsigned int            refcount;
    WCHAR                   family_name[LF_FACESIZE];
    WCHAR                   second_name[LF_FACESIZE];
    struct list             faces;
    struct gdi_font_family *replacement;
};

struct gdi_font_face
{
    struct list   entry;
    unsigned int  refcount;
    WCHAR        *style_name;
    WCHAR        *full_name;
    WCHAR        *file;
    void         *data_ptr;
    SIZE_T        data_size;
    BOOL          file_queried;          /* writetime and data_size of the file are known */
    FILETIME      writetime;
    UINT          face_index;
    FONTSIGNATURE fs;
    UINT          ntmFlags;
    UINT          weight;
    UINT          version;
    UINT          flags;                 /* ADDFONT flags */
    BOOL          scalable;
    struct bitmap_font_size    size;     /* set if face is a bitmap */
    struct gdi_font_family    *family;
    struct gdi_font_enum_data *cached_enum_data;
    struct wine_rb_entry       full_name_entry;
};

static const struct font_backend_funcs *font_funcs = &W32kUmfdBackend;

static const MAT2 identity = { {0,1}, {0,0}, {0,0}, {0,1} };

static const WCHAR nt_prefixW[] = {'\\','?','?','\\'};

static const WCHAR true_type_suffixW[] = {' ','(','T','r','u','e','T','y','p','e',')',0};

static const WCHAR system_link_keyW[] =
{
    '\\','R','e','g','i','s','t','r','y',
    '\\','M','a','c','h','i','n','e',
    '\\','S','o','f','t','w','a','r','e',
    '\\','M','i','c','r','o','s','o','f','t',
    '\\','W','i','n','d','o','w','s',' ','N','T',
    '\\','C','u','r','r','e','n','t','V','e','r','s','i','o','n',
    '\\','F','o','n','t','L','i','n','k',
    '\\','S','y','s','t','e','m','L','i','n','k'
};

static const WCHAR associated_charset_keyW[] =
{
    '\\','R','e','g','i','s','t','r','y',
    '\\','M','a','c','h','i','n','e',
    '\\','S','y','s','t','e','m',
    '\\','C','u','r','r','e','n','t','C','o','n','t','r','o','l','S','e','t',
    '\\','C','o','n','t','r','o','l',
    '\\','F','o','n','t','A','s','s','o','c',
    '\\','A','s','s','o','c','i','a','t','e','d',' ','C','h','a','r','s','e','t'
};

static const WCHAR fonts_config_keyW[] =
{
    '\\','R','e','g','i','s','t','r','y',
    '\\','M','a','c','h','i','n','e',
    '\\','S','y','s','t','e','m',
    '\\','C','u','r','r','e','n','t','C','o','n','t','r','o','l','S','e','t',
    '\\','H','a','r','d','w','a','r','e',' ','P','r','o','f','i','l','e','s',
    '\\','C','u','r','r','e','n','t',
    '\\','S','o','f','t','w','a','r','e',
    '\\','F','o','n','t','s'
};

static const WCHAR fonts_win9x_config_keyW[] =
{
    '\\','R','e','g','i','s','t','r','y',
    '\\','M','a','c','h','i','n','e',
    '\\','S','o','f','t','w','a','r','e',
    '\\','M','i','c','r','o','s','o','f','t',
    '\\','W','i','n','d','o','w','s',
    '\\','C','u','r','r','e','n','t','V','e','r','s','i','o','n',
    '\\','F','o','n','t','s'
};

static const WCHAR fonts_winnt_config_keyW[] =
{
    '\\','R','e','g','i','s','t','r','y',
    '\\','M','a','c','h','i','n','e',
    '\\','S','o','f','t','w','a','r','e',
    '\\','M','i','c','r','o','s','o','f','t',
    '\\','W','i','n','d','o','w','s',' ','N','T',
    '\\','C','u','r','r','e','n','t','V','e','r','s','i','o','n',
    '\\','F','o','n','t','s'
};

static const WCHAR font_substitutes_keyW[] =
{
    '\\','R','e','g','i','s','t','r','y',
    '\\','M','a','c','h','i','n','e',
    '\\','S','o','f','t','w','a','r','e',
    '\\','M','i','c','r','o','s','o','f','t',
    '\\','W','i','n','d','o','w','s',' ','N','T',
    '\\','C','u','r','r','e','n','t','V','e','r','s','i','o','n',
    '\\','F','o','n','t','S','u','b','s','t','i','t','u','t','e','s'
};

typedef struct _W32K_FONT_RENDER_SESSION
{
    UINT font_smoothing;
    UINT subpixel_orientation;
    BOOL antialias_fakes;
    struct font_gamma_ramp GammaRamp;
} W32K_FONT_RENDER_SESSION;

static
VOID
NTAPI
W32kInitializeFontRenderSession(
    _Inout_ PVOID Part)
{
    W32K_FONT_RENDER_SESSION *Session = Part;

    Session->font_smoothing = GGO_BITMAP;
    Session->subpixel_orientation = GGO_GRAY4_BITMAP;
    Session->antialias_fakes = TRUE;
}

W32K_DEFINE_SESSION_PART(W32kFontRenderSession, W32K_FONT_RENDER_SESSION, W32kInitializeFontRenderSession);

#define W32kFontRenderSessionOf() W32K_FULL_SESSION(W32kFontRenderSession, W32K_FONT_RENDER_SESSION)
#define font_smoothing (W32kFontRenderSessionOf()->font_smoothing)
#define subpixel_orientation (W32kFontRenderSessionOf()->subpixel_orientation)
#define antialias_fakes (W32kFontRenderSessionOf()->antialias_fakes)
#define W32kFontGammaRamp (W32kFontRenderSessionOf()->GammaRamp)



static inline WCHAR facename_tolower( WCHAR c )
{
    if (c >= 'A' && c <= 'Z') return c - 'A' + 'a';
    else if (c > 127) return RtlDowncaseUnicodeChar( c );
    else return c;
}

static inline int facename_compare( const WCHAR *str1, const WCHAR *str2, SIZE_T len )
{
    while (len--)
    {
        WCHAR c1 = facename_tolower( *str1++ ), c2 = facename_tolower( *str2++ );
        if (c1 != c2) return c1 - c2;
        else if (!c1) return 0;
    }
    return 0;
}

  /* Device -> World size conversion */

/* Performs a device to world transformation on the specified size (which
 * is in integer format).
 */
static inline INT INTERNAL_YDSTOWS(DC *dc, INT height)
{
    double floatHeight;

    /* Perform operation with floating point */
    floatHeight = (double)height * dc->xformVport2World.eM22;
    /* Round to integers */
    return GDI_ROUND(floatHeight);
}

static double axis_length( double x, double y )
{
    if (y == 0) return fabs( x );
    if (x == 0) return fabs( y );
    return sqrt( x * x + y * y );
}

/* scale width and height along the turned text but don't mirror them */

static INT width_to_LP( DC *dc, INT width )
{
    const XFORM *xform = &dc->xformWorld2Vport;

    if (xform->eM12 == 0 || !dc->vport2WorldValid)
        return GDI_ROUND( (double)width * fabs( dc->xformVport2World.eM11 ));
    return GDI_ROUND( (double)width / axis_length( xform->eM11, xform->eM12 ));
}

static INT height_to_LP( DC *dc, INT height )
{
    const XFORM *xform = &dc->xformWorld2Vport;

    if (xform->eM21 == 0 || !dc->vport2WorldValid)
        return GDI_ROUND( (double)height * fabs( dc->xformVport2World.eM22 ));
    return GDI_ROUND( (double)height / axis_length( xform->eM21, xform->eM22 ));
}

static inline INT INTERNAL_YWSTODS(DC *dc, INT height)
{
    POINT pt[2];
    pt[0].x = pt[0].y = 0;
    pt[1].x = 0;
    pt[1].y = height;
    lp_to_dp(dc, pt, 2);
    return pt[1].y - pt[0].y;
}


/* for translate_charset_info */
static const CHARSETINFO charset_info[] =
{
    { ANSI_CHARSET,        1252,      { {0}, { FS_LATIN1 }}},
    { EASTEUROPE_CHARSET,  1250,      { {0}, { FS_LATIN2 }}},
    { RUSSIAN_CHARSET,     1251,      { {0}, { FS_CYRILLIC }}},
    { GREEK_CHARSET,       1253,      { {0}, { FS_GREEK }}},
    { TURKISH_CHARSET,     1254,      { {0}, { FS_TURKISH }}},
    { HEBREW_CHARSET,      1255,      { {0}, { FS_HEBREW }}},
    { ARABIC_CHARSET,      1256,      { {0}, { FS_ARABIC }}},
    { BALTIC_CHARSET,      1257,      { {0}, { FS_BALTIC }}},
    { VIETNAMESE_CHARSET,  1258,      { {0}, { FS_VIETNAMESE }}},
    { THAI_CHARSET,        874,       { {0}, { FS_THAI }}},
    { SHIFTJIS_CHARSET,    932,       { {0}, { FS_JISJAPAN }}},
    { GB2312_CHARSET,      936,       { {0}, { FS_CHINESESIMP }}},
    { HANGEUL_CHARSET,     949,       { {0}, { FS_WANSUNG }}},
    { CHINESEBIG5_CHARSET, 950,       { {0}, { FS_CHINESETRAD }}},
    { JOHAB_CHARSET,       1361,      { {0}, { FS_JOHAB }}},
    { 254,                 CP_UTF8,   { {0}, { 0x04000000 }}},
    { SYMBOL_CHARSET,      CP_SYMBOL, { {0}, { FS_SYMBOL }}}
};

static const char * const default_serif_list[3] =
{
    "Times New Roman",
    "Liberation Serif",
    "Bitstream Vera Serif"
};
static const char * const default_fixed_list[3] =
{
    "Courier New",
    "Liberation Mono",
    "Bitstream Vera Sans Mono"
};
static const char * const default_sans_list[3] =
{
    "Arial",
    "Liberation Sans",
    "Bitstream Vera Sans"
};
typedef struct _W32K_FONT_DEFAULT_SESSION
{
    WCHAR ff_roman_default[LF_FACESIZE];
    WCHAR ff_modern_default[LF_FACESIZE];
    WCHAR ff_swiss_default[LF_FACESIZE];
    ERESOURCE FontLock;
} W32K_FONT_DEFAULT_SESSION;

W32K_DEFINE_SESSION_PART(W32kFontDefaultSession, W32K_FONT_DEFAULT_SESSION, NULL);

#define W32kFontDefaultSessionOf() W32K_FULL_SESSION(W32kFontDefaultSession, W32K_FONT_DEFAULT_SESSION)
#define ff_roman_default (W32kFontDefaultSessionOf()->ff_roman_default)
#define ff_modern_default (W32kFontDefaultSessionOf()->ff_modern_default)
#define ff_swiss_default (W32kFontDefaultSessionOf()->ff_swiss_default)

ERESOURCE *
W32kFontLockOf(VOID)
{
    return &W32kFontDefaultSessionOf()->FontLock;
}


#ifdef WORDS_BIGENDIAN
#define GET_BE_WORD(x) (x)
#define GET_BE_DWORD(x) (x)
#else
#define GET_BE_WORD(x) RtlUshortByteSwap(x)
#define GET_BE_DWORD(x) RtlUlongByteSwap(x)
#endif

static void get_fonts_data_dir_path( const WCHAR *file, WCHAR *path )
{
    path[0] = 0;
}

static void get_fonts_win_dir_path( const WCHAR *file, WCHAR *path )
{
    asciiz_to_unicode( path, "\\??\\" );
    lstrcatW( path, SharedUserData->NtSystemRoot );
    lstrcatW( path, L"\\Fonts\\" );
    if (file) lstrcatW( path, file );
}

static WCHAR *get_nt_path( const WCHAR *path )
{
    WCHAR *ret;

    if (path[0] && path[1] == ':')
    {
        ret = W32kFontAlloc((wcslen(path) + 1 + ARRAY_SIZE(nt_prefixW)) * sizeof(WCHAR), FALSE);
        if (!ret) return NULL;
        memcpy( ret, nt_prefixW, sizeof(nt_prefixW) );
        wcscpy( ret + ARRAY_SIZE(nt_prefixW), path );
    }
    else
    {
        ret = W32kFontWcsdup(path);
        if (!ret) return NULL;
        if (ret[0] == '\\') ret[1] = '?';
    }
    return ret;
}

HKEY reg_open_key( HKEY root, const WCHAR *name, ULONG name_len )
{
    UNICODE_STRING nameW = { name_len, name_len, (WCHAR *)name };
    OBJECT_ATTRIBUTES attr;
    HANDLE ret;

    attr.Length = sizeof(attr);
    attr.RootDirectory = root;
    attr.ObjectName = &nameW;
    attr.Attributes = OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE;
    attr.SecurityDescriptor = NULL;
    attr.SecurityQualityOfService = NULL;

    if (NtOpenKeyEx( &ret, MAXIMUM_ALLOWED, &attr, 0 )) return 0;
    return ret;
}

HKEY reg_open_ascii_key( HKEY root, const char *name )
{
    WCHAR nameW[MAX_PATH];
    return reg_open_key( root, nameW, asciiz_to_unicode( nameW, name ) - sizeof(WCHAR) );
}

/* wrapper for NtCreateKey that creates the key recursively if necessary */
HKEY reg_create_key( HKEY root, const WCHAR *name, ULONG name_len,
                     DWORD options, DWORD *disposition )
{
    UNICODE_STRING nameW = { name_len, name_len, (WCHAR *)name };
    OBJECT_ATTRIBUTES attr;
    NTSTATUS status;
    HANDLE ret;

    attr.Length = sizeof(attr);
    attr.RootDirectory = root;
    attr.ObjectName = &nameW;
    attr.Attributes = OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE;
    attr.SecurityDescriptor = NULL;
    attr.SecurityQualityOfService = NULL;

    ret = 0;
    if (!root && (name_len < sizeof(WCHAR) || name[0] != '\\')) return 0;
    status = NtCreateKey( &ret, MAXIMUM_ALLOWED, &attr, 0, NULL, options, disposition );
    if (!NT_SUCCESS(status) && status != STATUS_OBJECT_NAME_NOT_FOUND) return 0;
    if (status == STATUS_OBJECT_NAME_NOT_FOUND)
    {
        static const WCHAR registry_rootW[] = { '\\','R','e','g','i','s','t','r','y','\\' };
        DWORD pos = 0, i = 0, len = name_len / sizeof(WCHAR);

        /* don't try to create registry root */
        if (!root && len > ARRAY_SIZE(registry_rootW) &&
            !memcmp( name, registry_rootW, sizeof(registry_rootW) ))
            i += ARRAY_SIZE(registry_rootW);

        while (i < len && name[i] != '\\') i++;
        if (i == len) return 0;
        for (;;)
        {
            unsigned int subkey_options = options;
            if (i < len) subkey_options &= ~(REG_OPTION_CREATE_LINK | REG_OPTION_OPEN_LINK);
            nameW.Buffer = (WCHAR *)name + pos;
            nameW.Length = (i - pos) * sizeof(WCHAR);
            status = NtCreateKey( &ret, MAXIMUM_ALLOWED, &attr, 0, NULL, subkey_options, disposition );

            if (attr.RootDirectory != root) NtClose( attr.RootDirectory );
            if (!NT_SUCCESS(status)) return 0;
            if (i == len) break;
            attr.RootDirectory = ret;
            while (i < len && name[i] == '\\') i++;
            pos = i;
            while (i < len && name[i] != '\\') i++;
        }
    }
    return ret;
}

HKEY reg_create_ascii_key( HKEY root, const char *name, DWORD options,
                           DWORD *disposition )
{
    WCHAR nameW[MAX_PATH];
    return reg_create_key( root, nameW, asciiz_to_unicode( nameW, name ) - sizeof(WCHAR),
                           options, disposition );
}

BOOL set_reg_value( HKEY hkey, const WCHAR *name, UINT type, const void *value, DWORD count )
{
    unsigned int name_size = name ? lstrlenW( name ) * sizeof(WCHAR) : 0;
    UNICODE_STRING nameW = { name_size, name_size, (WCHAR *)name };
    return !NtSetValueKey( hkey, &nameW, 0, type, (void *)value, count );
}

void set_reg_ascii_value( HKEY hkey, const char *name, const char *value )
{
    WCHAR nameW[64], valueW[128];
    asciiz_to_unicode( nameW, name );
    set_reg_value( hkey, nameW, REG_SZ, valueW, asciiz_to_unicode( valueW, value ));
}

ULONG query_reg_value( HKEY hkey, const WCHAR *name,
                       KEY_VALUE_PARTIAL_INFORMATION *info, ULONG size )
{
    unsigned int name_size = name ? lstrlenW( name ) * sizeof(WCHAR) : 0;
    UNICODE_STRING nameW = { name_size, name_size, (WCHAR *)name };

    if (NtQueryValueKey( hkey, &nameW, KeyValuePartialInformation,
                         info, size, &size ))
        return 0;

    return size - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);
}

ULONG query_reg_ascii_value( HKEY hkey, const char *name,
                             KEY_VALUE_PARTIAL_INFORMATION *info, ULONG size )
{
    WCHAR nameW[64];
    asciiz_to_unicode( nameW, name );
    return query_reg_value( hkey, nameW, info, size );
}

static BOOL reg_enum_value( HKEY hkey, unsigned int index, KEY_VALUE_FULL_INFORMATION *info,
                            ULONG size, WCHAR *name, ULONG name_size )
{
    ULONG full_size;

    if (NtEnumerateValueKey( hkey, index, KeyValueFullInformation,
                             info, size, &full_size ))
        return FALSE;

    if (name_size)
    {
        if (name_size < info->NameLength + sizeof(WCHAR)) return FALSE;
        memcpy( name, info->Name, info->NameLength );
        name[info->NameLength / sizeof(WCHAR)] = 0;
    }
    return TRUE;
}

void reg_delete_value( HKEY hkey, const WCHAR *name )
{
    unsigned int name_size = lstrlenW( name ) * sizeof(WCHAR);
    UNICODE_STRING nameW = { name_size, name_size, (WCHAR *)name };
    NtDeleteValueKey( hkey, &nameW );
}

BOOL reg_delete_tree( HKEY parent, const WCHAR *name, ULONG name_len )
{
    char buffer[4096];
    KEY_NODE_INFORMATION *key_info = (KEY_NODE_INFORMATION *)buffer;
    DWORD size;
    HKEY key;
    BOOL ret = TRUE;

    if (!(key = reg_open_key( parent, name, name_len ))) return FALSE;

    while (ret && !NtEnumerateKey( key, 0, KeyNodeInformation, key_info, sizeof(buffer), &size ))
        ret = reg_delete_tree( key, key_info->Name, key_info->NameLength );

    if (ret) ret = !NtDeleteKey( key );
    NtClose( key );
    return ret;
}

/* font substitutions */

struct gdi_font_subst
{
    struct list entry;
    int         from_charset;
    int         to_charset;
    WCHAR       names[1];
};

typedef struct _W32K_FONT_SUBST_SESSION
{
    struct list font_subst_list;
} W32K_FONT_SUBST_SESSION;

static
VOID
NTAPI
W32kInitializeFontSubstSession(
    _Inout_ PVOID Part)
{
    W32K_FONT_SUBST_SESSION *Session = Part;

    list_init(&Session->font_subst_list);
}

W32K_DEFINE_SESSION_PART(W32kFontSubstSession, W32K_FONT_SUBST_SESSION, W32kInitializeFontSubstSession);

#define W32kFontSubstSessionOf() W32K_FULL_SESSION(W32kFontSubstSession, W32K_FONT_SUBST_SESSION)
#define font_subst_list (W32kFontSubstSessionOf()->font_subst_list)

static inline WCHAR *get_subst_to_name( struct gdi_font_subst *subst )
{
    return subst->names + lstrlenW( subst->names ) + 1;
}

static void dump_gdi_font_subst(void)
{
    struct gdi_font_subst *subst;

    LIST_FOR_EACH_ENTRY( subst, &font_subst_list, struct gdi_font_subst, entry )
    {
        if (subst->from_charset != -1 || subst->to_charset != -1)
	    TRACE("%s,%d -> %s,%d\n", debugstr_w(subst->names),
                  subst->from_charset, debugstr_w(get_subst_to_name(subst)), subst->to_charset);
	else
	    TRACE("%s -> %s\n", debugstr_w(subst->names), debugstr_w(get_subst_to_name(subst)));
    }
}

static const WCHAR *get_gdi_font_subst( const WCHAR *from_name, int from_charset, int *to_charset )
{
    struct gdi_font_subst *subst;

    LIST_FOR_EACH_ENTRY( subst, &font_subst_list, struct gdi_font_subst, entry )
    {
        if (!facename_compare( subst->names, from_name, -1 ) &&
           (subst->from_charset == from_charset || subst->from_charset == -1))
        {
            if (to_charset) *to_charset = subst->to_charset;
            return get_subst_to_name( subst );
        }
    }
    return NULL;
}

/* Every charset finds a substitute that is given for one alone */
static const WCHAR *get_enum_font_subst( const WCHAR *from_name, int charset )
{
    const WCHAR *name = get_gdi_font_subst( from_name, charset, NULL );
    struct gdi_font_subst *subst;

    if (name || charset != DEFAULT_CHARSET) return name;
    LIST_FOR_EACH_ENTRY( subst, &font_subst_list, struct gdi_font_subst, entry )
        if (!facename_compare( subst->names, from_name, -1 )) return get_subst_to_name( subst );
    return NULL;
}

static BOOL add_gdi_font_subst( const WCHAR *from_name, int from_charset, const WCHAR *to_name, int to_charset )
{
    struct gdi_font_subst *subst;
    int len = lstrlenW( from_name ) + lstrlenW( to_name ) + 2;

    if (get_gdi_font_subst( from_name, from_charset, NULL )) return FALSE;  /* already exists */

    if (!(subst = W32kFontAlloc(offsetof(struct gdi_font_subst, names[len]), FALSE)))
        return FALSE;
    lstrcpyW( subst->names, from_name );
    lstrcpyW( get_subst_to_name(subst), to_name );
    subst->from_charset = from_charset;
    subst->to_charset = to_charset;
    list_add_tail( &font_subst_list, &subst->entry );
    return TRUE;
}

static void remove_gdi_font_subst( const WCHAR *from_name, const WCHAR *to_name )
{
    struct gdi_font_subst *subst;

    LIST_FOR_EACH_ENTRY( subst, &font_subst_list, struct gdi_font_subst, entry )
    {
        if (facename_compare( subst->names, from_name, -1 ) || subst->from_charset != -1 || subst->to_charset != -1 ||
            facename_compare( get_subst_to_name( subst ), to_name, -1 ))
            continue;
        list_remove( &subst->entry );
        W32kFontFree(subst);
        return;
    }
}

static void load_gdi_font_subst(void)
{
    char buffer[512];
    KEY_VALUE_FULL_INFORMATION *info = (KEY_VALUE_FULL_INFORMATION *)buffer;
    HKEY hkey;
    DWORD i = 0;
    WCHAR *data, *p, value[64];

    if (!(hkey = reg_open_key( NULL, font_substitutes_keyW, sizeof(font_substitutes_keyW) )))
        return;

    while (reg_enum_value( hkey, i++, info, sizeof(buffer), value, sizeof(value) ))
    {
        int from_charset = -1, to_charset = -1;

        if (info->Type != REG_SZ) continue;
        data = (WCHAR *)((char *)info + info->DataOffset);

        TRACE( "Got %s=%s\n", debugstr_w(value), debugstr_w(data) );
        if ((p = wcsrchr( value, ',' )) && p[1])
        {
            *p++ = 0;
            from_charset = wcstol( p, NULL, 10 );
        }
        if ((p = wcsrchr( data, ',' )) && p[1])
        {
            *p++ = 0;
            to_charset = wcstol( p, NULL, 10 );
        }

        /* Win 2000 doesn't allow mapping between different charsets
           or mapping of DEFAULT_CHARSET */
        if ((!from_charset || to_charset == from_charset) && to_charset != DEFAULT_CHARSET)
            add_gdi_font_subst( value, from_charset, data, to_charset );
    }
    NtClose( hkey );
}

/* font families */

static int family_namecmp( const WCHAR *str1, const WCHAR *str2 )
{
    int prio1, prio2, vert1 = (str1[0] == '@' ? 1 : 0), vert2 = (str2[0] == '@' ? 1 : 0);

    if (!facename_compare( str1, ff_swiss_default, LF_FACESIZE - 1 )) prio1 = 0;
    else if (!facename_compare( str1, ff_modern_default, LF_FACESIZE - 1 )) prio1 = 1;
    else if (!facename_compare( str1, ff_roman_default, LF_FACESIZE - 1 )) prio1 = 2;
    else prio1 = 3;

    if (!facename_compare( str2, ff_swiss_default, LF_FACESIZE - 1 )) prio2 = 0;
    else if (!facename_compare( str2, ff_modern_default, LF_FACESIZE - 1 )) prio2 = 1;
    else if (!facename_compare( str2, ff_roman_default, LF_FACESIZE - 1 )) prio2 = 2;
    else prio2 = 3;

    if (prio1 != prio2) return prio1 - prio2;
    if (vert1 != vert2) return vert1 - vert2;
    return facename_compare( str1 + vert1, str2 + vert2, LF_FACESIZE - 1 );
}

static int family_name_compare( const void *key, const struct wine_rb_entry *entry )
{
    const struct gdi_font_family *family = WINE_RB_ENTRY_VALUE( entry, const struct gdi_font_family, name_entry );
    return family_namecmp( (const WCHAR *)key, family->family_name );
}

static int family_second_name_compare( const void *key, const struct wine_rb_entry *entry )
{
    const struct gdi_font_family *family = WINE_RB_ENTRY_VALUE( entry, const struct gdi_font_family, second_name_entry );
    return family_namecmp( (const WCHAR *)key, family->second_name );
}

static int face_full_name_compare( const void *key, const struct wine_rb_entry *entry )
{
    const struct gdi_font_face *face = WINE_RB_ENTRY_VALUE( entry, const struct gdi_font_face, full_name_entry );
    return facename_compare( (const WCHAR *)key, face->full_name, LF_FULLFACESIZE - 1 );
}

typedef struct _W32K_FONT_FAMILY_SESSION
{
    struct wine_rb_tree family_name_tree;
    struct wine_rb_tree family_second_name_tree;
    struct wine_rb_tree face_full_name_tree;
} W32K_FONT_FAMILY_SESSION;

static
VOID
NTAPI
W32kInitializeFontFamilySession(
    _Inout_ PVOID Part)
{
    W32K_FONT_FAMILY_SESSION *Session = Part;

    wine_rb_init(&Session->family_name_tree, family_name_compare);
    wine_rb_init(&Session->family_second_name_tree, family_second_name_compare);
    wine_rb_init(&Session->face_full_name_tree, face_full_name_compare);
}

W32K_DEFINE_SESSION_PART(W32kFontFamilySession, W32K_FONT_FAMILY_SESSION, W32kInitializeFontFamilySession);

#define W32kFontFamilySessionOf() W32K_FULL_SESSION(W32kFontFamilySession, W32K_FONT_FAMILY_SESSION)
#define family_name_tree (W32kFontFamilySessionOf()->family_name_tree)
#define family_second_name_tree (W32kFontFamilySessionOf()->family_second_name_tree)
#define face_full_name_tree (W32kFontFamilySessionOf()->face_full_name_tree)

static int face_is_in_full_name_tree( const struct gdi_font_face *face )
{
    return face->full_name_entry.parent || face_full_name_tree.root == &face->full_name_entry;
}

static struct gdi_font_family *create_family( const WCHAR *name, const WCHAR *second_name )
{
    struct gdi_font_family *family = W32kFontAlloc(sizeof(*family), FALSE);

    if (!family) return NULL;
    family->refcount = 1;
    lstrcpynW( family->family_name, name, LF_FACESIZE );
    if (second_name && second_name[0] && wcsicmp( name, second_name ))
    {
        lstrcpynW( family->second_name, second_name, LF_FACESIZE );
        if (wine_rb_put( &family_second_name_tree, family->second_name, &family->second_name_entry ))
            family->second_name[0] = 0;
        else
            add_gdi_font_subst( family->second_name, -1, family->family_name, -1 );
    }
    else family->second_name[0] = 0;
    list_init( &family->faces );
    family->replacement = NULL;
    wine_rb_put( &family_name_tree, family->family_name, &family->name_entry );
    return family;
}

static void release_family( struct gdi_font_family *family )
{
    if (--family->refcount) return;
    assert( list_empty( &family->faces ));
    wine_rb_remove( &family_name_tree, &family->name_entry );
    if (family->second_name[0])
    {
        wine_rb_remove( &family_second_name_tree, &family->second_name_entry );
        remove_gdi_font_subst( family->second_name, family->family_name );
    }
    if (family->replacement) release_family( family->replacement );
    W32kFontFree(family);
}

static struct gdi_font_family *find_family_from_name( const WCHAR *name )
{
    struct wine_rb_entry *entry;
    if (!(entry = wine_rb_get( &family_name_tree, name ))) return NULL;
    return WINE_RB_ENTRY_VALUE( entry, struct gdi_font_family, name_entry );
}

static struct gdi_font_family *find_family_from_any_name( const WCHAR *name )
{
    struct wine_rb_entry *entry;
    struct gdi_font_family *family;
    if ((family = find_family_from_name( name ))) return family;
    if (!(entry = wine_rb_get( &family_second_name_tree, name ))) return NULL;
    return WINE_RB_ENTRY_VALUE( entry, struct gdi_font_family, second_name_entry );
}

static struct gdi_font_face *find_face_from_full_name( const WCHAR *full_name )
{
    struct wine_rb_entry *entry;
    if (!(entry = wine_rb_get( &face_full_name_tree, full_name ))) return NULL;
    return WINE_RB_ENTRY_VALUE( entry, struct gdi_font_face, full_name_entry );
}

static const struct list *get_family_face_list( const struct gdi_font_family *family )
{
    return family->replacement ? &family->replacement->faces : &family->faces;
}

static struct gdi_font_face *family_find_face_from_filename( struct gdi_font_family *family, const WCHAR *file_name )
{
    struct gdi_font_face *face;
    const WCHAR *file;
    LIST_FOR_EACH_ENTRY( face, get_family_face_list(family), struct gdi_font_face, entry )
    {
        if (!face->file) continue;
        file = wcsrchr(face->file, '\\');
        if (!file) file = face->file;
        else file++;
        if (wcsicmp( file, file_name )) continue;
        face->refcount++;
        return face;
    }
    return NULL;
}

static struct gdi_font_face *find_face_from_filename( const WCHAR *file_name, const WCHAR *family_name )
{
    struct gdi_font_family *family;
    struct gdi_font_face *face;

    TRACE( "looking for file %s name %s\n", debugstr_w(file_name), debugstr_w(family_name) );

    if (!family_name)
    {
        WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
            if ((face = family_find_face_from_filename( family, file_name ))) return face;
        return NULL;
    }

    if (!(family = find_family_from_name( family_name ))) return NULL;
    return family_find_face_from_filename( family, file_name );
}

static void dump_gdi_font_list(void)
{
    struct gdi_font_family *family;
    struct gdi_font_face *face;

    WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
    {
        TRACE( "Family: %s\n", debugstr_w(family->family_name) );
        LIST_FOR_EACH_ENTRY( face, &family->faces, struct gdi_font_face, entry )
        {
            TRACE( "\t%s\t%s\t%08x", debugstr_w(face->style_name), debugstr_w(face->full_name),
                   face->fs.fsCsb[0] );
            if (!face->scalable) TRACE(" %d", face->size.height );
            TRACE("\n");
	}
    }
}

static BOOL enum_fallbacks( DWORD pitch_and_family, int index, WCHAR buffer[LF_FACESIZE] )
{
    if (index < 3)
    {
        const char * const *defaults;

        if ((pitch_and_family & FIXED_PITCH) || (pitch_and_family & 0xf0) == FF_MODERN)
            defaults = default_fixed_list;
        else if ((pitch_and_family & 0xf0) == FF_ROMAN)
            defaults = default_serif_list;
        else
            defaults = default_sans_list;
        asciiz_to_unicode( buffer, defaults[index] );
        return TRUE;
    }
    return font_funcs->enum_family_fallbacks( pitch_and_family, index - 3, buffer );
}

static void set_default_family( DWORD pitch_and_family, WCHAR *default_name )
{
    struct wine_rb_entry *entry;
    WCHAR name[LF_FACESIZE];
    int i = 0;

    while (enum_fallbacks( pitch_and_family, i++, name ))
    {
        if (!(entry = wine_rb_get( &family_name_tree, name ))) continue;
        wine_rb_remove( &family_name_tree, entry );
        lstrcpynW( default_name, name, LF_FACESIZE - 1 );
        wine_rb_put( &family_name_tree, name, entry );
        return;
    }
}

static void reorder_font_list(void)
{
    set_default_family( FF_ROMAN, ff_roman_default );
    set_default_family( FF_MODERN, ff_modern_default );
    set_default_family( FF_SWISS, ff_swiss_default );
}

static void release_face( struct gdi_font_face *face )
{
    if (--face->refcount) return;
    if (face->family)
    {
        list_remove( &face->entry );
        release_family( face->family );
    }
    if (face_is_in_full_name_tree( face )) wine_rb_remove( &face_full_name_tree, &face->full_name_entry );
    W32kFontFree(face->file);
    W32kFontFree(face->style_name);
    W32kFontFree(face->full_name);
    W32kFontFree(face->cached_enum_data);
    W32kFontFree(face);
}

static void forget_realized_fonts(void);

static int remove_font( const WCHAR *file, DWORD flags )
{
    struct gdi_font_family *family, *family_next;
    struct gdi_font_face *face, *face_next;
    int count = 0;

    W32kFontLock( &font_lock );
    WINE_RB_FOR_EACH_ENTRY_DESTRUCTOR( family, family_next, &family_name_tree, struct gdi_font_family, name_entry )
    {
        family->refcount++;
        LIST_FOR_EACH_ENTRY_SAFE( face, face_next, &family->faces, struct gdi_font_face, entry )
        {
            if (!face->file) continue;
            if (LOWORD(face->flags & ~ADDFONT_NOT_ENUM) != LOWORD(flags)) continue;
            if (!wcsicmp( face->file, file ))
            {
                TRACE( "removing matching face %s refcount %d\n", debugstr_w(face->file), face->refcount );
                release_face( face );
                count++;
            }
	}
        release_family( family );
    }
    if (count) forget_realized_fonts();
    W32kFontUnlock( &font_lock );
    return count;
}

static inline BOOL faces_equal( const struct gdi_font_face *f1, const struct gdi_font_face *f2 )
{
    if (facename_compare( f1->full_name, f2->full_name, -1 )) return FALSE;
    if (f1->scalable) return TRUE;
    if (f1->size.y_ppem != f2->size.y_ppem) return FALSE;
    return !memcmp( &f1->fs, &f2->fs, sizeof(f1->fs) );
}

static inline int style_order( const struct gdi_font_face *face )
{
    switch (face->ntmFlags & (NTM_REGULAR | NTM_BOLD | NTM_ITALIC))
    {
    case NTM_REGULAR:
        return 0;
    case NTM_BOLD:
        return 1;
    case NTM_ITALIC:
        return 2;
    case NTM_BOLD | NTM_ITALIC:
        return 3;
    default:
        WARN( "Don't know how to order face %s with flags 0x%08x\n",
              debugstr_w(face->full_name), face->ntmFlags );
        return 9999;
    }
}

static BOOL insert_face_in_family_list( struct gdi_font_face *face, struct gdi_font_family *family )
{
    struct gdi_font_face *cursor;

    LIST_FOR_EACH_ENTRY( cursor, &family->faces, struct gdi_font_face, entry )
    {
        if (faces_equal( face, cursor ))
        {
            TRACE( "Already loaded face %s in family %s, original version %x, new version %x\n",
                   debugstr_w(face->full_name), debugstr_w(family->family_name),
                   cursor->version, face->version );

            if (face->file && cursor->file && !wcsicmp( face->file, cursor->file ))
            {
                cursor->refcount++;
                TRACE("Font %s already in list, refcount now %d\n",
                      debugstr_w(face->file), cursor->refcount);
                return FALSE;
            }
            if (face->version <= cursor->version)
            {
                TRACE("Original font %s is newer so skipping %s\n",
                      debugstr_w(cursor->file), debugstr_w(face->file));
                return FALSE;
            }
            else
            {
                TRACE("Replacing original %s with %s\n",
                      debugstr_w(cursor->file), debugstr_w(face->file));
                list_add_before( &cursor->entry, &face->entry );
                face->family = family;
                family->refcount++;
                face->refcount++;
                if (face_is_in_full_name_tree( cursor ))
                {
                    wine_rb_replace( &face_full_name_tree, &cursor->full_name_entry, &face->full_name_entry );
                    memset( &cursor->full_name_entry, 0, sizeof(cursor->full_name_entry) );
                }
                release_face( cursor );
                return TRUE;
            }
        }
        if (style_order( face ) < style_order( cursor )) break;
    }

    TRACE( "Adding face %s in family %s from %s\n", debugstr_w(face->full_name),
           debugstr_w(family->family_name), debugstr_w(face->file) );
    list_add_before( &cursor->entry, &face->entry );
    if (face->scalable) wine_rb_put( &face_full_name_tree, face->full_name, &face->full_name_entry );
    face->family = family;
    family->refcount++;
    face->refcount++;
    return TRUE;
}

static struct gdi_font_face *create_face( struct gdi_font_family *family, const WCHAR *style,
                                          const WCHAR *fullname, const WCHAR *file,
                                          void *data_ptr, SIZE_T data_size, UINT index, FONTSIGNATURE fs,
                                          DWORD ntmflags, DWORD weight, DWORD version, DWORD flags,
                                          const struct bitmap_font_size *size, BOOLEAN *failed )
{
    struct gdi_font_face *face = W32kFontAlloc(sizeof(*face), TRUE);

    *failed = FALSE;
    if (!face)
    {
        *failed = TRUE;
        return NULL;
    }
    face->refcount   = 1;
    face->style_name = W32kFontWcsdup(style);
    face->full_name  = W32kFontWcsdup(fullname);
    face->face_index = index;
    face->fs         = fs;
    face->ntmFlags   = ntmflags;
    face->weight     = weight;
    face->version    = version;
    face->flags      = flags;
    face->data_ptr   = data_ptr;
    face->data_size  = data_size;
    if (file) face->file = get_nt_path( file );
    if (!face->style_name || !face->full_name || (file && !face->file))
    {
        *failed = TRUE;
        release_face( face );
        return NULL;
    }
    if (size) face->size = *size;
    else face->scalable = TRUE;
    if (insert_face_in_family_list( face, family )) return face;
    release_face( face );
    return NULL;
}

int add_gdi_face( const WCHAR *family_name, const WCHAR *second_name,
                  const WCHAR *style, const WCHAR *fullname, const WCHAR *file,
                  void *data_ptr, SIZE_T data_size, UINT index, FONTSIGNATURE fs,
                  DWORD ntmflags, DWORD weight, DWORD version, DWORD flags,
                  const struct bitmap_font_size *size )
{
    struct gdi_font_face *face;
    struct gdi_font_family *family;
    BOOLEAN failed;
    int ret = 0;

    if ((family = find_family_from_name( family_name ))) family->refcount++;
    else if (!(family = create_family( family_name, second_name ))) return ret;

    if ((face = create_face( family, style, fullname, file, data_ptr, data_size,
                             index, fs, ntmflags, weight, version, flags, size, &failed )))
    {
        release_face( face );
    }
    release_family( family );
    if (!failed) ret++;

    if (fs.fsCsb[0] & FS_DBCS_MASK)
    {
        WCHAR vert_family[LF_FACESIZE], vert_second[LF_FACESIZE], vert_full[LF_FULLFACESIZE];

        vert_family[0] = '@';
        lstrcpynW( vert_family + 1, family_name, LF_FACESIZE - 1 );

        if (second_name && second_name[0])
        {
            vert_second[0] = '@';
            lstrcpynW( vert_second + 1, second_name, LF_FACESIZE - 1 );
        }
        else vert_second[0] = 0;

        if (fullname)
        {
            vert_full[0] = '@';
            lstrcpynW( vert_full + 1, fullname, LF_FULLFACESIZE - 1 );
            fullname = vert_full;
        }

        if ((family = find_family_from_name( vert_family ))) family->refcount++;
        else if (!(family = create_family( vert_family, vert_second ))) return ret;

        if ((face = create_face( family, style, fullname, file, data_ptr, data_size,
                                 index, fs, ntmflags, weight, version, flags | ADDFONT_VERTICAL_FONT, size, &failed )))
        {
            release_face( face );
        }
        release_family( family );
        if (!failed) ret++;
    }
    return ret;
}

/* font cache */

struct cached_face
{
    DWORD                   index;
    DWORD                   flags;
    DWORD                   ntmflags;
    DWORD                   weight;
    DWORD                   version;
    struct bitmap_font_size size;
    FONTSIGNATURE           fs;
    WCHAR                   full_name[1];
    /* WCHAR                file_name[]; */
};

/* font links */

struct gdi_font_link
{
    struct list            entry;
    struct list            links;
    WCHAR                  name[LF_FACESIZE];
    FONTSIGNATURE          fs;
};

struct gdi_font_link_entry
{
    struct list            entry;
    FONTSIGNATURE          fs;
    WCHAR                  family_name[LF_FACESIZE];
};

typedef struct _W32K_FONT_LINK_SESSION
{
    struct list font_links;
} W32K_FONT_LINK_SESSION;

static
VOID
NTAPI
W32kInitializeFontLinkSession(
    _Inout_ PVOID Part)
{
    W32K_FONT_LINK_SESSION *Session = Part;

    list_init(&Session->font_links);
}

W32K_DEFINE_SESSION_PART(W32kFontLinkSession, W32K_FONT_LINK_SESSION, W32kInitializeFontLinkSession);

#define W32kFontLinkSessionOf() W32K_FULL_SESSION(W32kFontLinkSession, W32K_FONT_LINK_SESSION)
#define font_links (W32kFontLinkSessionOf()->font_links)

static struct gdi_font_link *find_gdi_font_link( const WCHAR *name )
{
    struct gdi_font_link *link;

    LIST_FOR_EACH_ENTRY( link, &font_links, struct gdi_font_link, entry )
        if (!facename_compare( link->name, name, LF_FACESIZE - 1 )) return link;
    return NULL;
}

static struct gdi_font_family *find_family_from_font_links( const WCHAR *name, const WCHAR *subst,
                                                            FONTSIGNATURE fs )
{
    struct gdi_font_link *link;
    struct gdi_font_link_entry *entry;
    struct gdi_font_family *family;

    LIST_FOR_EACH_ENTRY( link, &font_links, struct gdi_font_link, entry )
    {
        if (!facename_compare( link->name, name, LF_FACESIZE - 1 ) ||
            (subst && !facename_compare( link->name, subst, LF_FACESIZE - 1 )))
        {
            TRACE("found entry in system list\n");
            LIST_FOR_EACH_ENTRY( entry, &link->links, struct gdi_font_link_entry, entry )
            {
                const struct gdi_font_link *links;

                family = find_family_from_name( entry->family_name );
                if (!fs.fsCsb[0]) return family;
                if (fs.fsCsb[0] & entry->fs.fsCsb[0]) return family;
                if ((links = find_gdi_font_link( family->family_name )) && fs.fsCsb[0] & links->fs.fsCsb[0])
                    return family;
            }
        }
    }
    return NULL;
}

static struct gdi_font_link *add_gdi_font_link( const WCHAR *name )
{
    struct gdi_font_link *link = find_gdi_font_link( name );

    if (link) return link;
    if ((link = W32kFontAlloc(sizeof(*link), FALSE)))
    {
        lstrcpynW( link->name, name, LF_FACESIZE );
        memset( &link->fs, 0, sizeof(link->fs) );
        list_init( &link->links );
        list_add_tail( &font_links, &link->entry );
    }
    return link;
}

static void add_gdi_font_link_entry( struct gdi_font_link *link, const WCHAR *family_name, FONTSIGNATURE fs )
{
    struct gdi_font_link_entry *entry;

    entry = W32kFontAlloc(sizeof(*entry), FALSE);
    if (!entry) return;
    lstrcpynW( entry->family_name, family_name, LF_FACESIZE );
    entry->fs = fs;
    link->fs.fsCsb[0] |= fs.fsCsb[0];
    link->fs.fsCsb[1] |= fs.fsCsb[1];
    list_add_tail( &link->links, &entry->entry );
}

static const WCHAR lucida_sans_unicodeW[] =
    {'L','u','c','i','d','a',' ','S','a','n','s',' ','U','n','i','c','o','d','e',0};
static const WCHAR microsoft_sans_serifW[] =
    {'M','i','c','r','o','s','o','f','t',' ','S','a','n','s',' ','S','e','r','i','f',0};
static const WCHAR tahomaW[] =
    {'T','a','h','o','m','a',0};
static const WCHAR ms_ui_gothicW[] =
    {'M','S',' ','U','I',' ','G','o','t','h','i','c',0};
static const WCHAR sim_sunW[] =
    {'S','i','m','S','u','n',0};
static const WCHAR gulimW[] =
    {'G','u','l','i','m',0};
static const WCHAR p_ming_li_uW[] =
    {'P','M','i','n','g','L','i','U',0};
static const WCHAR batangW[] =
    {'B','a','t','a','n','g',0};
static const WCHAR * const font_links_list[] =
{
    lucida_sans_unicodeW,
    microsoft_sans_serifW,
    tahomaW
};

static const struct font_links_defaults_list
{
    /* Keyed off substitution for "MS Shell Dlg" */
    const WCHAR *shelldlg;
    /* Maximum of four substitutes, plus terminating NULL pointer */
    const WCHAR *substitutes[5];
} font_links_defaults_list[] =
{
    /* Non East-Asian */
    { tahomaW, /* FIXME unverified ordering */
      { ms_ui_gothicW, sim_sunW, gulimW, p_ming_li_uW, NULL }
    },
    /* Below lists are courtesy of
     * http://blogs.msdn.com/michkap/archive/2005/06/18/430507.aspx
     */
    /* Japanese */
    { ms_ui_gothicW,
      { ms_ui_gothicW, p_ming_li_uW, sim_sunW, gulimW, NULL }
    },
    /* Chinese Simplified */
    { sim_sunW,
      { sim_sunW, p_ming_li_uW, ms_ui_gothicW, batangW, NULL }
    },
    /* Korean */
    { gulimW,
      { gulimW, p_ming_li_uW, ms_ui_gothicW, sim_sunW, NULL }
    },
    /* Chinese Traditional */
    { p_ming_li_uW,
      { p_ming_li_uW, sim_sunW, ms_ui_gothicW, batangW, NULL }
    }
};

static void populate_system_links( const WCHAR *name, const WCHAR * const *values )
{
    struct gdi_font_family *family;
    struct gdi_font_face *face;
    struct gdi_font_link *font_link;
    const WCHAR *file, *value;

    /* Don't store fonts that are only substitutes for other fonts */
    if (get_gdi_font_subst( name, -1, NULL ))
    {
        TRACE( "%s: Internal SystemLink entry for substituted font, ignoring\n", debugstr_w(name) );
        return;
    }
    font_link = add_gdi_font_link( name );
    for ( ; *values; values++)
    {
        if  (!facename_compare( name, *values, -1 )) continue;
        if (!(value = get_gdi_font_subst( *values, -1, NULL ))) value = *values;
        if (!(family = find_family_from_name( value ))) continue;
        /* use first extant filename for this Family */
        LIST_FOR_EACH_ENTRY( face, get_family_face_list(family), struct gdi_font_face, entry )
        {
            if (!face->file) continue;
            file = wcsrchr(face->file, '\\');
            if (!file) file = face->file;
            else file++;
            if ((face = find_face_from_filename( file, value )))
            {
                add_gdi_font_link_entry( font_link, face->family->family_name, face->fs );
                TRACE( "added internal SystemLink for %s to %s in %s\n",
                       debugstr_w(name), debugstr_w(value), debugstr_w(file) );
            }
            else TRACE( "Unable to find file %s face name %s\n", debugstr_w(file), debugstr_w(value) );
            break;
        }
    }
}

static void load_system_links(void)
{
    HKEY hkey;
    DWORD i, j;
    const WCHAR *shelldlg_name;
    struct gdi_font_link *font_link, *system_font_link;
    struct gdi_font_face *face;

    static const WCHAR ms_shell_dlgW[] = {'M','S',' ','S','h','e','l','l',' ','D','l','g',0};
    static const WCHAR systemW[] = {'S','y','s','t','e','m',0};
    static const WCHAR tahoma_ttfW[] = {'t','a','h','o','m','a','.','t','t','f',0};

    if ((hkey = reg_open_key( NULL, system_link_keyW, sizeof(system_link_keyW) )))
    {
        char buffer[4096];
        KEY_VALUE_FULL_INFORMATION *info = (KEY_VALUE_FULL_INFORMATION *)buffer;
        WCHAR value[MAX_PATH];
        WCHAR *entry, *next;

        i = 0;
        while (reg_enum_value( hkey, i++, info, sizeof(buffer), value, sizeof(value) ))
        {
            /* Don't store fonts that are only substitutes for other fonts */
            if (!get_gdi_font_subst( value, -1, NULL ))
            {
                char *data = (char *)info + info->DataOffset;
                font_link = add_gdi_font_link( value );
                for (entry = (WCHAR *)data; (char *)entry < data + info->DataLength && *entry; entry = next)
                {
                    const WCHAR *family_name = NULL;
                    WCHAR *p;

                    TRACE( "%s: %s\n", debugstr_w(value), debugstr_w(entry) );

                    next = entry + lstrlenW(entry) + 1;
                    if ((p = wcschr( entry, ',' )))
                    {
                        *p++ = 0;
                        while (*p == ' ' || *p == '\t') p++;
                        if (!(family_name = get_gdi_font_subst( p, -1, NULL ))) family_name = p;
                    }
                    if ((face = find_face_from_filename( entry, family_name )))
                    {
                        add_gdi_font_link_entry( font_link, face->family->family_name, face->fs );
                        TRACE("Adding file %s index %u\n", debugstr_w(face->file), face->face_index);
                    }
                    else TRACE( "Unable to find file %s family %s\n",
                                debugstr_w(entry), debugstr_w(family_name) );
                }
            }
            else TRACE("%s: SystemLink entry for substituted font, ignoring\n", debugstr_w(value));
        }
        NtClose( hkey );
    }

    if ((shelldlg_name = get_gdi_font_subst( ms_shell_dlgW, -1, NULL )))
    {
        for (i = 0; i < ARRAY_SIZE(font_links_defaults_list); i++)
        {
            const WCHAR *subst = get_gdi_font_subst( font_links_defaults_list[i].shelldlg, -1, NULL );

            if ((!facename_compare( font_links_defaults_list[i].shelldlg, shelldlg_name, -1 ) ||
                 (subst && !facename_compare( subst, shelldlg_name, -1 ))))
            {
                for (j = 0; j < ARRAY_SIZE(font_links_list); j++)
                    populate_system_links( font_links_list[j], font_links_defaults_list[i].substitutes );
                if (!facename_compare(shelldlg_name, font_links_defaults_list[i].substitutes[0], -1))
                    populate_system_links( shelldlg_name, font_links_defaults_list[i].substitutes );
            }
        }
    }
    else WARN( "could not find FontSubstitute for MS Shell Dlg\n" );

    /* Explicitly add an entry for the system font, this links to Tahoma and any links
       that Tahoma has */

    system_font_link = add_gdi_font_link( systemW );
    if ((face = find_face_from_filename( tahoma_ttfW, tahomaW )))
    {
        add_gdi_font_link_entry( system_font_link, face->family->family_name, face->fs );
        TRACE("Found Tahoma in %s index %u\n", debugstr_w(face->file), face->face_index);
    }
    if ((font_link = find_gdi_font_link( tahomaW )))
    {
        struct gdi_font_link_entry *entry;
        LIST_FOR_EACH_ENTRY( entry, &font_link->links, struct gdi_font_link_entry, entry )
            add_gdi_font_link_entry( system_font_link, entry->family_name, entry->fs );
    }
}

/* see TranslateCharsetInfo */
BOOL translate_charset_info( DWORD *src, CHARSETINFO *cs, DWORD flags )
{
    unsigned int i;

    switch (flags)
    {
    case TCI_SRCFONTSIG:
        for (i = 0; i < ARRAY_SIZE(charset_info); i++)
            if (charset_info[i].fs.fsCsb[0] & src[0]) goto found;
        return FALSE;
    case TCI_SRCCODEPAGE:
        for (i = 0; i < ARRAY_SIZE(charset_info); i++)
            if (PtrToUlong(src) == charset_info[i].ciACP) goto found;
        return FALSE;
    case TCI_SRCCHARSET:
        for (i = 0; i < ARRAY_SIZE(charset_info); i++)
            if (PtrToUlong(src) == charset_info[i].ciCharset) goto found;
        return FALSE;
    default:
        return FALSE;
    }
found:
    *cs = charset_info[i];
    return TRUE;
}

/* font matching */

static BOOL is_memory_face( const struct gdi_font_face *face )
{
    return !face->file && face->data_ptr;
}

static BOOL is_enumerated_face( const struct gdi_font_face *face )
{
    return !is_memory_face( face ) && !(face->flags & ADDFONT_NOT_ENUM);
}

static BOOL can_select_face( const struct gdi_font_face *face, FONTSIGNATURE fs, BOOL can_use_bitmap )
{
    struct gdi_font_link *font_link;

    if (is_memory_face( face ) && !W32kMemoryFontOwned( (ULONG)(ULONG_PTR)face->data_ptr )) return FALSE;
    if (!face->scalable && !can_use_bitmap) return FALSE;
    if (!fs.fsCsb[0]) return TRUE;
    if (fs.fsCsb[0] & face->fs.fsCsb[0]) return TRUE;
    if (!(font_link = find_gdi_font_link( face->family->family_name ))) return FALSE;
    if (fs.fsCsb[0] & font_link->fs.fsCsb[0]) return TRUE;
    return FALSE;
}

static struct gdi_font_face *find_best_matching_face( const struct gdi_font_family *family,
                                                      const LOGFONTW *lf, FONTSIGNATURE fs,
                                                      BOOL can_use_bitmap )
{
    struct gdi_font_face *face = NULL, *best = NULL, *best_bitmap = NULL;
    unsigned int best_score = 4;
    int best_diff = 0;
    int it = !!lf->lfItalic;
    int bd = lf->lfWeight > 550;
    int height = lf->lfHeight;

    LIST_FOR_EACH_ENTRY( face, get_family_face_list(family), struct gdi_font_face, entry )
    {
        int italic = !!(face->ntmFlags & NTM_ITALIC);
        int bold = !!(face->ntmFlags & NTM_BOLD);
        int score = (italic ^ it) + (bold ^ bd);

        if (!can_select_face( face, fs, can_use_bitmap )) continue;
        if (score > best_score) continue;
        TRACE( "(it=%d, bd=%d) is selected for (it=%d, bd=%d)\n", italic, bold, it, bd );
        best_score = score;
        best = face;
        if (best->scalable && best_score == 0) break;
        if (!best->scalable)
        {
            int diff;
            if (height > 0)
                diff = height - (signed int)best->size.height;
            else
                diff = -height - ((signed int)best->size.height - best->size.internal_leading);
            if (!best_bitmap ||
                (best_diff > 0 && diff >= 0 && diff < best_diff) ||
                (best_diff < 0 && diff > best_diff))
            {
                TRACE( "%d is better for %d diff was %d\n", best->size.height, height, best_diff );
                best_diff = diff;
                best_bitmap = best;
                if (best_score == 0 && best_diff == 0) break;
            }
        }
    }
    if (!best) return NULL;
    return best->scalable ? best : best_bitmap;
}

static struct gdi_font_face *find_matching_face_by_name( const WCHAR *name, const WCHAR *subst,
                                                         const LOGFONTW *lf, FONTSIGNATURE fs,
                                                         BOOL can_use_bitmap, const WCHAR **orig_name )
{
    struct gdi_font_family *family;
    struct gdi_font_face *face;

    family = find_family_from_any_name( name );
    if (family && (face = find_best_matching_face( family, lf, fs, can_use_bitmap ))) goto found;
    if (subst)
    {
        family = find_family_from_any_name( subst );
        if (family && (face = find_best_matching_face( family, lf, fs, can_use_bitmap ))) goto found;
    }

    /* search by full face name */
    WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
        LIST_FOR_EACH_ENTRY( face, get_family_face_list(family), struct gdi_font_face, entry )
            if (!facename_compare( face->full_name, name, LF_FACESIZE - 1 ) &&
                can_select_face( face, fs, can_use_bitmap ))
                return face;

    if ((family = find_family_from_font_links( name, subst, fs )))
    {
        if ((face = find_best_matching_face( family, lf, fs, can_use_bitmap ))) return face;
    }
    return NULL;

found:
    if (orig_name && family != face->family)
        *orig_name = family->family_name;
    return face;
}

/* Among the faces that match a request equally well the mapper picks the one of the ANSI_VAR_FONT stock font */
/* FIXME: a request with a height is not weighed against the sizes of that face */
static BOOL default_face_matches( const LOGFONTW *lf )
{
    BYTE family = lf->lfPitchAndFamily & 0xf0;

    return lf->lfCharSet != OEM_CHARSET && !lf->lfHeight && !lf->lfWidth && !lf->lfItalic && lf->lfWeight <= 550 &&
           !(lf->lfPitchAndFamily & FIXED_PITCH) && (family == FF_DONTCARE || family == FF_SWISS) &&
           lf->lfOutPrecision != OUT_TT_ONLY_PRECIS;
}

static struct gdi_font_face *find_any_face( const LOGFONTW *lf, FONTSIGNATURE fs,
                                            BOOL can_use_bitmap, BOOL want_vertical )
{
    struct gdi_font_family *family;
    struct gdi_font_face *face;
    WCHAR name[LF_FACESIZE + 1];
    int i = 0;

    if (can_use_bitmap && !want_vertical && default_face_matches( lf ) &&
        (family = find_family_from_name( L"MS Sans Serif" )) &&
        (face = find_best_matching_face( family, lf, fs, TRUE ))) return face;

    /* first try the family fallbacks */
    while (enum_fallbacks( lf->lfPitchAndFamily, i++, name ))
    {
        if (want_vertical)
        {
            memmove(name + 1, name, min(lstrlenW(name), LF_FACESIZE));
            name[0] = '@';
        }

        if (!(family = find_family_from_any_name(name))) continue;
        if ((face = find_best_matching_face( family, lf, fs, FALSE ))) return face;
    }
    /* otherwise try only scalable */
    WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
    {
        if ((family->family_name[0] == '@') == !want_vertical) continue;
        if ((face = find_best_matching_face( family, lf, fs, FALSE ))) return face;
    }
    if (!can_use_bitmap) return NULL;
    /* then also bitmap fonts */
    WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
    {
        if ((family->family_name[0] == '@') == !want_vertical) continue;
        if ((face = find_best_matching_face( family, lf, fs, can_use_bitmap ))) return face;
    }
    return NULL;
}

/* An unknown face with neither family nor weight gets the face of ANSI_VAR_FONT if that has its height */
static struct gdi_font_face *find_default_bitmap_face( const LOGFONTW *lf, FONTSIGNATURE fs )
{
    static const WCHAR ms_sans_serifW[] = {'M','S',' ','S','a','n','s',' ','S','e','r','i','f',0};
    struct gdi_font_family *family;
    struct gdi_font_face *face;
    LONG height;

    if (!lf->lfFaceName[0] || lf->lfPitchAndFamily || lf->lfWeight != FW_DONTCARE || !lf->lfHeight) return NULL;
    if (!(family = find_family_from_name( ms_sans_serifW ))) return NULL;
    if (!(face = find_best_matching_face( family, lf, fs, TRUE )) || face->scalable) return NULL;
    height = lf->lfHeight > 0 ? face->size.height : (LONG)face->size.internal_leading - (LONG)face->size.height;
    return lf->lfHeight == height ? face : NULL;
}

static struct gdi_font_face *find_matching_face( const LOGFONTW *lf, CHARSETINFO *csi, BOOL can_use_bitmap,
                                                 BOOL *substituted, const WCHAR **orig_name )
{
    BOOL want_vertical = (lf->lfFaceName[0] == '@');
    struct gdi_font_face *face;

    if (!translate_charset_info( (DWORD *)(INT_PTR)lf->lfCharSet, csi, TCI_SRCCHARSET ))
    {
        if (lf->lfCharSet != DEFAULT_CHARSET) FIXME( "Untranslated charset %d\n", lf->lfCharSet );
        csi->fs.fsCsb[0] = 0;
    }

    if (lf->lfFaceName[0])
    {
        int subst_charset;
        const WCHAR *subst = get_gdi_font_subst( lf->lfFaceName, lf->lfCharSet, &subst_charset );

	if (subst)
        {
	    TRACE( "substituting %s,%d -> %s,%d\n", debugstr_w(lf->lfFaceName), lf->lfCharSet,
                   debugstr_w(subst), (subst_charset != -1) ? subst_charset : lf->lfCharSet );
	    if (subst_charset != -1)
                translate_charset_info( (DWORD *)(INT_PTR)subst_charset, csi, TCI_SRCCHARSET );
            *substituted = TRUE;
	}

        if ((face = find_matching_face_by_name( lf->lfFaceName, subst, lf, csi->fs, can_use_bitmap, orig_name )))
            return face;
    }
    *substituted = FALSE; /* substitution is no longer relevant */

    /* If requested charset was DEFAULT_CHARSET then try using charset
       corresponding to the current ansi codepage */
    if (!csi->fs.fsCsb[0])
    {
        if (!translate_charset_info( (DWORD *)(INT_PTR)ansi_cp.CodePage, csi, TCI_SRCCODEPAGE ))
        {
            FIXME( "TCI failed on codepage %d\n", ansi_cp.CodePage );
            csi->fs.fsCsb[0] = 0;
        }
    }

    if (can_use_bitmap && !want_vertical && (face = find_default_bitmap_face( lf, csi->fs ))) return face;
    if ((face = find_any_face( lf, csi->fs, can_use_bitmap, want_vertical ))) return face;
    if (csi->fs.fsCsb[0])
    {
        csi->fs.fsCsb[0] = 0;
        if ((face = find_any_face( lf, csi->fs, can_use_bitmap, want_vertical ))) return face;
    }
    if (want_vertical && (face = find_any_face( lf, csi->fs, can_use_bitmap, FALSE ))) return face;
    return NULL;
}

/* realized font objects */

#define FIRST_FONT_HANDLE 1
#define MAX_FONT_HANDLES  5000

struct font_handle_entry
{
    struct gdi_font *font;
    WORD generation; /* generation count for reusing handle values */
};

typedef struct _W32K_FONT_HANDLE_SESSION
{
    struct font_handle_entry font_handles[MAX_FONT_HANDLES];
    struct font_handle_entry *next_free;
    struct font_handle_entry *next_unused;
} W32K_FONT_HANDLE_SESSION;

static
VOID
NTAPI
W32kInitializeFontHandleSession(
    _Inout_ PVOID Part)
{
    W32K_FONT_HANDLE_SESSION *Session = Part;

    Session->next_unused = Session->font_handles;
}

W32K_DEFINE_SESSION_PART(W32kFontHandleSession, W32K_FONT_HANDLE_SESSION, W32kInitializeFontHandleSession);

#define W32kFontHandleSessionOf() W32K_FULL_SESSION(W32kFontHandleSession, W32K_FONT_HANDLE_SESSION)
#define font_handles (W32kFontHandleSessionOf()->font_handles)
#define next_free (W32kFontHandleSessionOf()->next_free)
#define next_unused (W32kFontHandleSessionOf()->next_unused)

static struct font_handle_entry *handle_entry( unsigned int handle )
{
    unsigned int idx = LOWORD(handle) - FIRST_FONT_HANDLE;

    if (idx < MAX_FONT_HANDLES)
    {
        if (!HIWORD( handle ) || HIWORD( handle ) == font_handles[idx].generation)
            return &font_handles[idx];
    }
    if (handle) WARN( "invalid handle 0x%08x\n", handle );
    return NULL;
}

static struct gdi_font *get_font_from_handle( unsigned int handle )
{
    struct font_handle_entry *entry = handle_entry( handle );

    if (entry) return entry->font;
    RtlSetLastWin32Error( ERROR_INVALID_PARAMETER );
    return NULL;
}

static DWORD alloc_font_handle( struct gdi_font *font )
{
    struct font_handle_entry *entry;

    entry = next_free;
    if (entry)
        next_free = (struct font_handle_entry *)entry->font;
    else if (next_unused < font_handles + MAX_FONT_HANDLES)
        entry = next_unused++;
    else
    {
        ERR( "out of realized font handles\n" );
        return 0;
    }
    entry->font = font;
    if (++entry->generation == 0xffff) entry->generation = 1;
    return MAKELONG( entry - font_handles + FIRST_FONT_HANDLE, entry->generation );
}

static void free_font_handle( DWORD handle )
{
    struct font_handle_entry *entry;

    if ((entry = handle_entry( handle )))
    {
        entry->font = (struct gdi_font *)next_free;
        next_free = entry;
    }
}

static BOOL get_font_file_info( const WCHAR *file, FILETIME *writetime, SIZE_T *size )
{
    FILE_NETWORK_OPEN_INFORMATION info;
    UNICODE_STRING nt_name;
    OBJECT_ATTRIBUTES attr;

    RtlInitUnicodeString( &nt_name, file );
    InitializeObjectAttributes( &attr, &nt_name, OBJ_CASE_INSENSITIVE, NULL, NULL );
    if (!NT_SUCCESS(NtQueryFullAttributesFile( &attr, &info ))) return FALSE;
    writetime->dwLowDateTime  = info.LastWriteTime.LowPart;
    writetime->dwHighDateTime = info.LastWriteTime.HighPart;
    *size = info.EndOfFile.QuadPart;
    return TRUE;
}

static struct gdi_font *alloc_gdi_font( const WCHAR *file, void *data_ptr, SIZE_T data_size,
                                        struct gdi_font_face *face )
{
    UINT len = file ? lstrlenW(file) : 0;
    struct gdi_font *font = W32kFontAlloc(offsetof(struct gdi_font, file[len + 1]), TRUE);

    if (!font) return NULL;
    font->refcount = 1;
    font->matrix.eM11 = font->matrix.eM22 = 1.0;
    font->scale_y = 1;
    font->kern_count = -1;
    list_init( &font->child_fonts );

    if (file)
    {
        BOOL known;

        /* A face keeps what its file said: every size of it, and every font linked to it, asks again */
        ASSERT( !face || ExIsResourceAcquiredExclusiveLite( &font_lock ));
        if (face && face->file_queried)
        {
            font->writetime = face->writetime;
            font->data_size = face->data_size;
            known = TRUE;
        }
        else if ((known = get_font_file_info( file, &font->writetime, &font->data_size )) && face)
        {
            face->writetime = font->writetime;
            face->data_size = font->data_size;
            face->file_queried = TRUE;
        }
        if (known) memcpy( font->file, file, len * sizeof(WCHAR) );
    }
    else
    {
        font->data_ptr = data_ptr;
        font->data_size = data_size;
    }

    font->handle = alloc_font_handle( font );
    if (!font->handle)
    {
        W32kFontFree(font);
        return NULL;
    }
    return font;
}

static void free_gdi_font( struct gdi_font *font )
{
    DWORD i;
    struct gdi_font *child, *child_next;

    if (font->private) font_funcs->destroy_font( font );
    free_font_handle( font->handle );
    LIST_FOR_EACH_ENTRY_SAFE( child, child_next, &font->child_fonts, struct gdi_font, entry )
    {
        list_remove( &child->entry );
        free_gdi_font( child );
    }
    for (i = 0; i < font->gm_size; i++) W32kFontFree(font->gm[i]);
    W32kFontFree(font->otm.otmpFamilyName);
    W32kFontFree(font->otm.otmpStyleName);
    W32kFontFree(font->otm.otmpFaceName);
    W32kFontFree(font->otm.otmpFullName);
    W32kFontFree(font->gm);
    W32kFontFree(font->kern_pairs);
    W32kFontFree(font->gsub_table);
    W32kFontFree(font);
}

static inline const WCHAR *get_gdi_font_name( struct gdi_font *font )
{
    return font->use_logfont_name ? font->lf.lfFaceName : (WCHAR *)font->otm.otmpFamilyName;
}

static struct gdi_font *create_gdi_font( struct gdi_font_face *face, const WCHAR *family_name,
                                         const LOGFONTW *lf )
{
    struct gdi_font *font;

    if (!(font = alloc_gdi_font( face->file, face->data_ptr, face->data_size, face ))) return NULL;
    font->fs = face->fs;
    font->lf = *lf;
    font->fake_italic = (lf->lfItalic && !(face->ntmFlags & NTM_ITALIC));
    font->fake_bold = lf->lfWeight > 550 && !(face->ntmFlags & NTM_BOLD) && face->weight < 550;
    font->scalable = face->scalable;
    font->face_index = face->face_index;
    font->ntmFlags = face->ntmFlags;
    font->aa_flags = HIWORD( face->flags );
    if (!family_name) family_name = face->family->family_name;
    font->otm.otmpFamilyName = (char *)W32kFontWcsdup(family_name);
    font->otm.otmpStyleName = (char *)W32kFontWcsdup(face->style_name);
    font->otm.otmpFaceName = (char *)W32kFontWcsdup(face->full_name);
    if (!font->otm.otmpFamilyName || !font->otm.otmpStyleName || !font->otm.otmpFaceName)
    {
        free_gdi_font(font);
        return NULL;
    }
    return font;
}

struct glyph_metrics
{
    GLYPHMETRICS gm;
    ABC          abc;  /* metrics of the unrotated char */
    BOOL         init;
};

#define GM_BLOCK_SIZE 128

/* TODO: GGO format support */
static BOOL get_gdi_font_glyph_metrics( struct gdi_font *font, UINT index, GLYPHMETRICS *gm, ABC *abc )
{
    UINT block = index / GM_BLOCK_SIZE;
    UINT entry = index % GM_BLOCK_SIZE;

    if (block < font->gm_size && font->gm[block] && font->gm[block][entry].init)
    {
        *gm  = font->gm[block][entry].gm;
        *abc = font->gm[block][entry].abc;

        TRACE( "cached gm: %u, %u, %s, %d, %d abc: %d, %u, %d\n",
               gm->gmBlackBoxX, gm->gmBlackBoxY, wine_dbgstr_point( &gm->gmptGlyphOrigin ),
               gm->gmCellIncX, gm->gmCellIncY, abc->abcA, abc->abcB, abc->abcC );
        return TRUE;
    }

    return FALSE;
}

static void set_gdi_font_glyph_metrics( struct gdi_font *font, UINT index,
                                        const GLYPHMETRICS *gm, const ABC *abc )
{
    UINT block = index / GM_BLOCK_SIZE;
    UINT entry = index % GM_BLOCK_SIZE;

    if (block >= font->gm_size)
    {
        struct glyph_metrics **ptr;

        if (!(ptr = W32kFontRealloc(font->gm, (block + 1) * sizeof(*ptr)))) return;
        memset( ptr + font->gm_size, 0, (block + 1 - font->gm_size) * sizeof(*ptr) );
        font->gm_size = block + 1;
        font->gm = ptr;
    }
    if (!font->gm[block])
    {
        font->gm[block] = W32kFontAlloc(sizeof(**font->gm) * GM_BLOCK_SIZE, TRUE);
        if (!font->gm[block]) return;
    }
    font->gm[block][entry].gm   = *gm;
    font->gm[block][entry].abc  = *abc;
    font->gm[block][entry].init = TRUE;
}


/* GSUB table support */

typedef struct
{
    DWORD version;
    WORD ScriptList;
    WORD FeatureList;
    WORD LookupList;
} GSUB_Header;

typedef struct
{
    CHAR FeatureTag[4];
    WORD Feature;
} GSUB_FeatureRecord;

typedef struct
{
    WORD FeatureCount;
    GSUB_FeatureRecord FeatureRecord[1];
} GSUB_FeatureList;

typedef struct
{
    WORD FeatureParams; /* Reserved */
    WORD LookupCount;
    WORD LookupListIndex[1];
} GSUB_Feature;

typedef struct
{
    WORD LookupCount;
    WORD Lookup[1];
} GSUB_LookupList;

typedef struct
{
    WORD LookupType;
    WORD LookupFlag;
    WORD SubTableCount;
    WORD SubTable[1];
} GSUB_LookupTable;

typedef struct
{
    WORD CoverageFormat;
    WORD GlyphCount;
    WORD GlyphArray[1];
} GSUB_CoverageFormat1;

typedef struct
{
    WORD Start;
    WORD End;
    WORD StartCoverageIndex;
} GSUB_RangeRecord;

typedef struct
{
    WORD CoverageFormat;
    WORD RangeCount;
    GSUB_RangeRecord RangeRecord[1];
} GSUB_CoverageFormat2;

typedef struct
{
    WORD SubstFormat; /* = 1 */
    WORD Coverage;
    WORD DeltaGlyphID;
} GSUB_SingleSubstFormat1;

typedef struct
{
    WORD SubstFormat; /* = 2 */
    WORD Coverage;
    WORD GlyphCount;
    WORD Substitute[1];
} GSUB_SingleSubstFormat2;

static void *get_GSUB_vert_feature( struct gdi_font *font )
{
    int i, j;
    GSUB_Header *header;
    GSUB_FeatureList *feature_list;
    UINT length = font_funcs->get_font_data( font, MS_GSUB_TAG, 0, NULL, 0 );
    static const char* feature_tag[] = { "vrt2", "vert" };

    if (length == GDI_ERROR) return NULL;

    header = W32kFontAlloc(length, FALSE);
    if (!header) return NULL;
    if (font_funcs->get_font_data( font, MS_GSUB_TAG, 0, header, length ) != length)
    {
        W32kFontFree(header);
        return NULL;
    }
    TRACE( "Loaded GSUB table of %i bytes\n", length );

    /* gdi doesn't use ScriptList and LangSys for vertical writing feature */
    feature_list = (GSUB_FeatureList *)((BYTE *)header + GET_BE_WORD(header->FeatureList));
    for (i = 0; i < ARRAY_SIZE(feature_tag); i++)
    {
        for (j = 0; j < GET_BE_WORD(feature_list->FeatureCount); j++)
        {
            GSUB_FeatureRecord *feature = &feature_list->FeatureRecord[j];
            if (!memcmp( feature->FeatureTag, feature_tag[i], 4 ))
            {
                font->gsub_table = header;
                return (BYTE *)feature_list + GET_BE_WORD(feature->Feature);
            }
        }
    }
    TRACE("vrt2/vert feature not found\n");

    W32kFontFree(header);
    return NULL;
}

static int GSUB_is_glyph_covered( void *table, UINT glyph )
{
    GSUB_CoverageFormat1 *cf1 = table;

    if (GET_BE_WORD(cf1->CoverageFormat) == 1)
    {
        int i, count = GET_BE_WORD(cf1->GlyphCount);

        TRACE("Coverage Format 1, %i glyphs\n",count);
        for (i = 0; i < count; i++) if (glyph == GET_BE_WORD(cf1->GlyphArray[i])) return i;
        return -1;
    }
    else if (GET_BE_WORD(cf1->CoverageFormat) == 2)
    {
        int i, count;
        GSUB_CoverageFormat2 *cf2 = table;

        count = GET_BE_WORD(cf2->RangeCount);
        TRACE("Coverage Format 2, %i ranges\n",count);
        for (i = 0; i < count; i++)
        {
            if (glyph < GET_BE_WORD(cf2->RangeRecord[i].Start)) return -1;
            if ((glyph >= GET_BE_WORD(cf2->RangeRecord[i].Start)) &&
                (glyph <= GET_BE_WORD(cf2->RangeRecord[i].End)))
            {
                return (GET_BE_WORD(cf2->RangeRecord[i].StartCoverageIndex) +
                    glyph - GET_BE_WORD(cf2->RangeRecord[i].Start));
            }
        }
        return -1;
    }
    else ERR("Unknown CoverageFormat %i\n",GET_BE_WORD(cf1->CoverageFormat));

    return -1;
}

static UINT GSUB_apply_feature( GSUB_Header *header, GSUB_Feature *feature, UINT glyph )
{
    GSUB_LookupList *lookup = (GSUB_LookupList *)((BYTE *)header + GET_BE_WORD(header->LookupList));
    int i, j, offset;

    TRACE("%i lookups\n", GET_BE_WORD(feature->LookupCount));
    for (i = 0; i < GET_BE_WORD(feature->LookupCount); i++)
    {
        GSUB_LookupTable *look;
        offset = GET_BE_WORD(lookup->Lookup[GET_BE_WORD(feature->LookupListIndex[i])]);
        look = (GSUB_LookupTable *)((BYTE *)lookup + offset);
        TRACE("type %i, flag %x, subtables %i\n",
              GET_BE_WORD(look->LookupType),GET_BE_WORD(look->LookupFlag),GET_BE_WORD(look->SubTableCount));
        if (GET_BE_WORD(look->LookupType) == 1)
        {
            for (j = 0; j < GET_BE_WORD(look->SubTableCount); j++)
            {
                GSUB_SingleSubstFormat1 *ssf1;
                offset = GET_BE_WORD(look->SubTable[j]);
                ssf1 = (GSUB_SingleSubstFormat1 *)((BYTE *)look + offset);
                if (GET_BE_WORD(ssf1->SubstFormat) == 1)
                {
                    int offset = GET_BE_WORD(ssf1->Coverage);
                    TRACE("  subtype 1, delta %i\n", GET_BE_WORD(ssf1->DeltaGlyphID));
                    if (GSUB_is_glyph_covered( (BYTE *) ssf1 + offset, glyph ) != -1)
                    {
                        TRACE("  Glyph 0x%x ->",glyph);
                        glyph += GET_BE_WORD(ssf1->DeltaGlyphID);
                        TRACE(" 0x%x\n",glyph);
                    }
                }
                else
                {
                    GSUB_SingleSubstFormat2 *ssf2;
                    int index, offset;

                    ssf2 = (GSUB_SingleSubstFormat2 *)ssf1;
                    offset = GET_BE_WORD(ssf1->Coverage);
                    TRACE("  subtype 2,  glyph count %i\n", GET_BE_WORD(ssf2->GlyphCount));
                    index = GSUB_is_glyph_covered( (BYTE *)ssf2 + offset, glyph );
                    TRACE("  Coverage index %i\n",index);
                    if (index != -1)
                    {
                        TRACE("    Glyph is 0x%x ->",glyph);
                        glyph = GET_BE_WORD(ssf2->Substitute[index]);
                        TRACE("0x%x\n",glyph);
                    }
                }
            }
        }
        else FIXME("We only handle SubType 1\n");
    }
    return glyph;
}

static UINT get_GSUB_vert_glyph( struct gdi_font *font, UINT glyph )
{
    if (!glyph) return glyph;
    if (!font->gsub_table) return glyph;
    return GSUB_apply_feature( font->gsub_table, font->vert_feature, glyph );
}

static void add_child_font( struct gdi_font *font, const WCHAR *family_name )
{
    FONTSIGNATURE fs = {{0}};
    struct gdi_font *child;
    struct gdi_font_face *face;

    if (!(face = find_matching_face_by_name( family_name, NULL, &font->lf, fs, FALSE, NULL ))) return;

    if (!(child = create_gdi_font( face, family_name, &font->lf ))) return;
    child->matrix = font->matrix;
    child->can_use_bitmap = font->can_use_bitmap;
    child->scale_y = font->scale_y;
    child->aveWidth = font->aveWidth;
    child->charset = font->charset;
    child->codepage = font->codepage;
    child->base_font = font;
    list_add_tail( &font->child_fonts, &child->entry );
    TRACE( "created child font %p for base %p\n", child, font );
}

static void create_child_font_list( struct gdi_font *font )
{
    struct gdi_font_link *font_link;
    struct gdi_font_link_entry *entry;
    const WCHAR* font_name = (WCHAR *)font->otm.otmpFaceName;

    if ((font_link = find_gdi_font_link( font_name )))
    {
        TRACE("found entry in system list\n");
        LIST_FOR_EACH_ENTRY( entry, &font_link->links, struct gdi_font_link_entry, entry )
            add_child_font( font, entry->family_name );
    }
    /*
     * if not SYMBOL or OEM then we also get Microsoft Sans Serif
     * and all its fonts. This is how asian windows get default
     * fallbacks for fonts. We also include Tahoma and its fonts
     * as a backup.
     */
    if (font->charset != SYMBOL_CHARSET && font->charset != OEM_CHARSET)
    {
        if (facename_compare( font_name, microsoft_sans_serifW, -1 ) != 0)
        {
            add_child_font( font, microsoft_sans_serifW );
            if ((font_link = find_gdi_font_link( microsoft_sans_serifW )))
            {
                TRACE("found entry in default fallback list\n");
                LIST_FOR_EACH_ENTRY( entry, &font_link->links, struct gdi_font_link_entry, entry )
                    add_child_font( font, entry->family_name );
            }
        }
        if (facename_compare( font_name, tahomaW, -1 ) != 0)
        {
            add_child_font( font, tahomaW );
            if ((font_link = find_gdi_font_link( tahomaW )))
            {
                TRACE("found entry in default fallback list\n");
                LIST_FOR_EACH_ENTRY( entry, &font_link->links, struct gdi_font_link_entry, entry )
                    add_child_font( font, entry->family_name );
            }
        }
    }
}

/* font cache */

typedef struct _W32K_FONT_CACHE_SESSION
{
    struct list gdi_font_list;
    struct list unused_gdi_font_list;
    unsigned int unused_font_count;
} W32K_FONT_CACHE_SESSION;

static
VOID
NTAPI
W32kInitializeFontCacheSession(
    _Inout_ PVOID Part)
{
    W32K_FONT_CACHE_SESSION *Session = Part;

    list_init(&Session->gdi_font_list);
    list_init(&Session->unused_gdi_font_list);
}

W32K_DEFINE_SESSION_PART(W32kFontCacheSession, W32K_FONT_CACHE_SESSION, W32kInitializeFontCacheSession);

#define W32kFontCacheSessionOf() W32K_FULL_SESSION(W32kFontCacheSession, W32K_FONT_CACHE_SESSION)
#define gdi_font_list (W32kFontCacheSessionOf()->gdi_font_list)
#define unused_gdi_font_list (W32kFontCacheSessionOf()->unused_gdi_font_list)
#define unused_font_count (W32kFontCacheSessionOf()->unused_font_count)
#define UNUSED_CACHE_SIZE 32

static BOOL fontcmp( const struct gdi_font *font, DWORD hash, const LOGFONTW *lf,
                     const FMAT2 *matrix, BOOL can_use_bitmap )
{
    if (font->stale || font->hash != hash) return TRUE;
    if (memcmp( &font->matrix, matrix, sizeof(*matrix))) return TRUE;
    if (memcmp( &font->lf, lf, offsetof(LOGFONTW, lfFaceName))) return TRUE;
    if (!font->can_use_bitmap != !can_use_bitmap) return TRUE;
    return facename_compare( font->lf.lfFaceName, lf->lfFaceName, -1 );
}

static DWORD hash_font( const LOGFONTW *lf, const FMAT2 *matrix, BOOL can_use_bitmap )
{
    DWORD hash = 0, *ptr, two_chars;
    WORD *pwc;
    unsigned int i;

    for (i = 0, ptr = (DWORD *)matrix; i < sizeof(*matrix) / sizeof(DWORD); i++, ptr++)
        hash ^= *ptr;
    for(i = 0, ptr = (DWORD *)lf; i < 7; i++, ptr++)
        hash ^= *ptr;
    for(i = 0, ptr = (DWORD *)lf->lfFaceName; i < LF_FACESIZE/2; i++, ptr++)
    {
        two_chars = *ptr;
        pwc = (WCHAR *)&two_chars;
        if(!*pwc) break;
        *pwc = towupper(*pwc);
        pwc++;
        *pwc = towupper(*pwc);
        hash ^= two_chars;
        if(!*pwc) break;
    }
    hash ^= !can_use_bitmap;
    return hash;
}

static void cache_gdi_font( struct gdi_font *font )
{
    static DWORD cache_num = 1;

    font->cache_num = cache_num++;
    font->hash = hash_font( &font->lf, &font->matrix, font->can_use_bitmap );
    list_add_head( &gdi_font_list, &font->entry );
    TRACE( "font %p\n", font );
}

static struct gdi_font *find_cached_gdi_font( const LOGFONTW *lf, const FMAT2 *matrix, BOOL can_use_bitmap )
{
    struct gdi_font *font;
    DWORD hash = hash_font( lf, matrix, can_use_bitmap );

    /* try the in-use list */
    LIST_FOR_EACH_ENTRY( font, &gdi_font_list, struct gdi_font, entry )
    {
        if (fontcmp( font, hash, lf, matrix, can_use_bitmap )) continue;
        list_remove( &font->entry );
        list_add_head( &gdi_font_list, &font->entry );
        if (!font->refcount++)
        {
            list_remove( &font->unused_entry );
            unused_font_count--;
        }
        return font;
    }
    return NULL;
}

void release_gdi_font( struct gdi_font *font )
{
    if (!font) return;

    TRACE( "font %p\n", font );

    /* add it to the unused list */
    W32kFontLock( &font_lock );
    if (!--font->refcount)
    {
        list_add_head( &unused_gdi_font_list, &font->unused_entry );
        if (unused_font_count > UNUSED_CACHE_SIZE)
        {
            font = LIST_ENTRY( list_tail( &unused_gdi_font_list ), struct gdi_font, unused_entry );
            TRACE( "freeing %p\n", font );
            list_remove( &font->entry );
            list_remove( &font->unused_entry );
            free_gdi_font( font );
        }
        else unused_font_count++;
    }
    W32kFontUnlock( &font_lock );
}

/* A later selection maps again: the loaded fonts changed. A font still selected into a DC stays realized */
static void forget_realized_fonts(void)
{
    struct gdi_font *font, *next;

    ASSERT( ExIsResourceAcquiredExclusiveLite( &font_lock ));

    LIST_FOR_EACH_ENTRY_SAFE( font, next, &gdi_font_list, struct gdi_font, entry )
    {
        font->stale = TRUE;
        if (font->refcount) continue;
        list_remove( &font->entry );
        list_remove( &font->unused_entry );
        ASSERT( unused_font_count > 0 );
        unused_font_count--;
        free_gdi_font( font );
    }
}

static void update_codepage( UINT screen_dpi )
{
    W32kFontInitCodePages();
}

struct gdi_font_enum_data
{
    ENUMLOGFONTEXW elf;
    NEWTEXTMETRICEXW ntm;
};

struct enum_charset
{
    DWORD mask;
    DWORD charset;
    DWORD script;
};

static BOOL is_complex_script_ansi_cp(void)
{
    return (ansi_cp.CodePage == 874 /* Thai */
            || ansi_cp.CodePage == 1255 /* Hebrew */
            || ansi_cp.CodePage == 1256 /* Arabic */
        );
}

/***************************************************
 * create_enum_charset_list
 *
 * This function creates charset enumeration list because in DEFAULT_CHARSET
 * case, the ANSI codepage's charset takes precedence over other charsets.
 * Above rule doesn't apply if the ANSI codepage uses complex script (e.g. Thai).
 * This function works as a filter other than DEFAULT_CHARSET case.
 */
static DWORD create_enum_charset_list(DWORD charset, struct enum_charset *list)
{
    struct enum_charset *start = list;
    CHARSETINFO csi;
    int i;

    if (translate_charset_info( ULongToPtr(charset), &csi, TCI_SRCCHARSET ) && csi.fs.fsCsb[0] != 0)
    {
        list->mask    = csi.fs.fsCsb[0];
        list->charset = csi.ciCharset;
        for (i = 0; i < 32; i++) if (csi.fs.fsCsb[0] & (1u << i)) list->script = i;
        list++;
    }
    else /* charset is DEFAULT_CHARSET or invalid. */
    {
        DWORD mask = 0;

        /* Set the current codepage's charset as the first element. */
        if (!is_complex_script_ansi_cp() &&
            translate_charset_info( (DWORD *)(INT_PTR)ansi_cp.CodePage, &csi, TCI_SRCCODEPAGE ) &&
            csi.fs.fsCsb[0] != 0)
        {
            list->mask    = csi.fs.fsCsb[0];
            list->charset = csi.ciCharset;
            for (i = 0; i < 32; i++) if (csi.fs.fsCsb[0] & (1u << i)) list->script = i;
            mask |= csi.fs.fsCsb[0];
            list++;
        }

        /* Fill out left elements. */
        for (i = 0; i < 32; i++)
        {
            FONTSIGNATURE fs;
            fs.fsCsb[0] = 1u << i;
            fs.fsCsb[1] = 0;
            if (fs.fsCsb[0] & mask) continue; /* skip, already added. */
            if (!translate_charset_info( fs.fsCsb, &csi, TCI_SRCFONTSIG ))
                continue; /* skip, this is an invalid fsCsb bit. */
            list->mask    = fs.fsCsb[0];
            list->charset = csi.ciCharset;
            list->script  = i;
            mask |= fs.fsCsb[0];
            list++;
        }
        /* add catch all mask for remaining bits */
        if (~mask)
        {
            list->mask    = ~mask;
            list->charset = DEFAULT_CHARSET;
            list->script  = 33; /* other */
            list++;
        }
    }
    return list - start;
}

static UINT get_font_type( const NEWTEXTMETRICEXW *ntm )
{
    UINT ret = 0;

    if (ntm->ntmTm.tmPitchAndFamily & TMPF_TRUETYPE)  ret |= TRUETYPE_FONTTYPE;
    if (ntm->ntmTm.tmPitchAndFamily & TMPF_DEVICE)    ret |= DEVICE_FONTTYPE;
    if (!(ntm->ntmTm.tmPitchAndFamily & TMPF_VECTOR)) ret |= RASTER_FONTTYPE;
    return ret;
}

static BOOL get_face_enum_data( struct gdi_font_face *face, ENUMLOGFONTEXW *elf, NEWTEXTMETRICEXW *ntm )
{
    struct gdi_font *font;
    LOGFONTW lf = { .lfHeight = -4096 /* preferable EM Square size */ };

    if (!face->scalable) lf.lfHeight = 0;

    if (!(font = create_gdi_font( face, NULL, &lf ))) return FALSE;

    if (!font_funcs->load_font( font ))
    {
        free_gdi_font( font );
        return FALSE;
    }

    if (font->scalable && -lf.lfHeight % font->otm.otmEMSquare != 0)
    {
        /* reload with the original EM Square size */
        lf.lfHeight = -font->otm.otmEMSquare;
        free_gdi_font( font );

        if (!(font = create_gdi_font( face, NULL, &lf ))) return FALSE;
        if (!font_funcs->load_font( font ))
        {
            free_gdi_font( font );
            return FALSE;
        }
    }

    if (font_funcs->set_outline_text_metrics( font ))
    {
        static const DWORD ntm_ppem = 32;
        UINT cell_height;

#define TM font->otm.otmTextMetrics
#define SCALE_NTM(value) (muldiv( ntm->ntmTm.tmHeight, (value), max( TM.tmHeight, 1 ) ))
        cell_height = TM.tmHeight / max( -lf.lfHeight / (LONG)max( font->otm.otmEMSquare, 1 ), 1 );
        ntm->ntmTm.tmHeight = muldiv( ntm_ppem, cell_height, max( font->otm.otmEMSquare, 1 ) );
        ntm->ntmTm.tmAscent = SCALE_NTM( TM.tmAscent );
        ntm->ntmTm.tmDescent = ntm->ntmTm.tmHeight - ntm->ntmTm.tmAscent;
        ntm->ntmTm.tmInternalLeading = SCALE_NTM( TM.tmInternalLeading );
        ntm->ntmTm.tmExternalLeading = SCALE_NTM( TM.tmExternalLeading );
        ntm->ntmTm.tmAveCharWidth = SCALE_NTM( TM.tmAveCharWidth );
        ntm->ntmTm.tmMaxCharWidth = SCALE_NTM( TM.tmMaxCharWidth );

        memcpy((char *)&ntm->ntmTm + offsetof( TEXTMETRICW, tmWeight ),
               (const char *)&TM + offsetof( TEXTMETRICW, tmWeight ),
               sizeof(TEXTMETRICW) - offsetof( TEXTMETRICW, tmWeight ));
        ntm->ntmTm.ntmSizeEM = font->otm.otmEMSquare;
        ntm->ntmTm.ntmCellHeight = cell_height;
        ntm->ntmTm.ntmAvgWidth = font->ntmAvgWidth;
#undef SCALE_NTM
#undef TM
    }
    else if (font_funcs->set_bitmap_text_metrics( font ))
    {
        memcpy( &ntm->ntmTm, &font->otm.otmTextMetrics, sizeof(TEXTMETRICW) );
        ntm->ntmTm.ntmSizeEM = ntm->ntmTm.tmHeight - ntm->ntmTm.tmInternalLeading;
        ntm->ntmTm.ntmCellHeight = ntm->ntmTm.tmHeight;
        ntm->ntmTm.ntmAvgWidth = ntm->ntmTm.tmAveCharWidth;
    }
    ntm->ntmTm.ntmFlags = font->ntmFlags;
    ntm->ntmFontSig = font->fs;

    elf->elfLogFont.lfEscapement = 0;
    elf->elfLogFont.lfOrientation = 0;
    elf->elfLogFont.lfHeight = ntm->ntmTm.tmHeight;
    elf->elfLogFont.lfWidth = ntm->ntmTm.tmAveCharWidth;
    elf->elfLogFont.lfWeight = ntm->ntmTm.tmWeight;
    elf->elfLogFont.lfItalic = ntm->ntmTm.tmItalic;
    elf->elfLogFont.lfUnderline = ntm->ntmTm.tmUnderlined;
    elf->elfLogFont.lfStrikeOut = ntm->ntmTm.tmStruckOut;
    elf->elfLogFont.lfCharSet = ntm->ntmTm.tmCharSet;
    elf->elfLogFont.lfOutPrecision = OUT_STROKE_PRECIS;
    elf->elfLogFont.lfClipPrecision = CLIP_STROKE_PRECIS;
    elf->elfLogFont.lfQuality = DRAFT_QUALITY;
    elf->elfLogFont.lfPitchAndFamily = (ntm->ntmTm.tmPitchAndFamily & 0xf1) + 1;
    lstrcpynW( elf->elfLogFont.lfFaceName, (WCHAR *)font->otm.otmpFamilyName, LF_FACESIZE );
    lstrcpynW( elf->elfFullName, (WCHAR *)font->otm.otmpFaceName, LF_FULLFACESIZE );
    lstrcpynW( elf->elfStyle, (WCHAR *)font->otm.otmpStyleName, LF_FACESIZE );

    free_gdi_font( font );
    return TRUE;
}

static BOOL family_matches( struct gdi_font_family *family, const WCHAR *face_name )
{
    struct gdi_font_face *face;

    if (!facename_compare( face_name, family->family_name, LF_FACESIZE - 1 )) return TRUE;
    LIST_FOR_EACH_ENTRY( face, get_family_face_list(family), struct gdi_font_face, entry )
        if (!facename_compare( face_name, face->full_name, LF_FACESIZE - 1 )) return TRUE;
    return FALSE;
}

static BOOL face_matches( const WCHAR *family_name, struct gdi_font_face *face, const WCHAR *face_name )
{
    if (!facename_compare( face_name, family_name, LF_FACESIZE - 1)) return TRUE;
    return !facename_compare( face_name, face->full_name, LF_FACESIZE - 1 );
}

static BOOL enum_face_charsets( const struct gdi_font_family *family, struct gdi_font_face *face,
                                struct enum_charset *list, DWORD count, font_enum_proc proc, LPARAM lparam,
                                const WCHAR *subst )
{
    ENUMLOGFONTEXW elf;
    NEWTEXTMETRICEXW ntm;
    UINT type, i;

    if (!face->cached_enum_data)
    {
        struct gdi_font_enum_data *data;

        if (!(data = W32kFontAlloc(sizeof(*data), TRUE)) ||
            !get_face_enum_data( face, &data->elf, &data->ntm ))
        {
            W32kFontFree(data);
            return TRUE;
        }
        face->cached_enum_data = data;
    }

    elf = face->cached_enum_data->elf;
    ntm = face->cached_enum_data->ntm;
    type = get_font_type( &ntm );

    /* font replacement */
    if (family != face->family)
    {
        lstrcpynW( elf.elfLogFont.lfFaceName, family->family_name, LF_FACESIZE );
        lstrcpynW( elf.elfFullName, face->full_name, LF_FULLFACESIZE );
    }
    if (subst) lstrcpynW( elf.elfLogFont.lfFaceName, subst, LF_FACESIZE );

    for (i = 0; i < count; i++)
    {
        if (face->fs.fsCsb[0] == 0)  /* OEM */
        {
            elf.elfLogFont.lfCharSet = ntm.ntmTm.tmCharSet = OEM_CHARSET;
            elf.elfScript[0] = 32;
            i = count; /* break out of loop after enumeration */
        }
        else
        {
            if (!(face->fs.fsCsb[0] & list[i].mask)) continue;
            /* use the DEFAULT_CHARSET case only if no other charset is present */
            if (list[i].charset == DEFAULT_CHARSET && (face->fs.fsCsb[0] & ~list[i].mask)) continue;
            elf.elfLogFont.lfCharSet = ntm.ntmTm.tmCharSet = list[i].charset;
            /* caller may fill elfScript with the actual string, see load_script_name */
            elf.elfScript[0] = list[i].script;
        }
        TRACE( "face %s full %s style %s charset = %d type %d script %s it %d weight %d ntmflags %08x\n",
               debugstr_w(elf.elfLogFont.lfFaceName), debugstr_w(elf.elfFullName), debugstr_w(elf.elfStyle),
               elf.elfLogFont.lfCharSet, type, debugstr_w(elf.elfScript),
               elf.elfLogFont.lfItalic, elf.elfLogFont.lfWeight, ntm.ntmTm.ntmFlags );
        /* release section before callback (FIXME) */
        W32kFontUnlock( &font_lock );
        if (!proc( &elf.elfLogFont, (TEXTMETRICW *)&ntm, type, lparam )) return FALSE;
        W32kFontLock( &font_lock );
    }
    return TRUE;
}

/*************************************************************
 * font_EnumFonts
 */
static BOOL font_EnumFonts( PHYSDEV dev, LOGFONTW *lf, font_enum_proc proc, LPARAM lparam )
{
    struct gdi_font_family *family;
    struct gdi_font_face *face;
    struct enum_charset enum_charsets[32];
    UINT count, charset;

    charset = lf ? lf->lfCharSet : DEFAULT_CHARSET;

    count = create_enum_charset_list( charset, enum_charsets );

    W32kFontLock( &font_lock );

    if (lf && lf->lfFaceName[0])
    {
        const WCHAR *face_name = get_enum_font_subst( lf->lfFaceName, charset );
        const WCHAR *orig_name = NULL;

        TRACE( "facename = %s charset %d\n", debugstr_w(lf->lfFaceName), charset );
        if (face_name)
        {
            /* The other name of a font finds it under its first name */
            family = find_family_from_any_name( lf->lfFaceName );
            if (!family || facename_compare( family->family_name, face_name, LF_FACESIZE - 1 ))
                orig_name = lf->lfFaceName;
            TRACE( "substituting %s -> %s\n", debugstr_w(lf->lfFaceName), debugstr_w(face_name) );
        }
        else face_name = lf->lfFaceName;

        WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
        {
            if (!family_matches(family, face_name)) continue;
            LIST_FOR_EACH_ENTRY( face, get_family_face_list(family), struct gdi_font_face, entry )
            {
                if (!is_enumerated_face( face )) continue;
                if (!face_matches( family->family_name, face, face_name )) continue;
                if (!enum_face_charsets( family, face, enum_charsets, count, proc, lparam, orig_name ))
                    return FALSE; /* enum_face_charsets() unlocked font_lock */
	    }
	}
    }
    else
    {
        TRACE( "charset %d\n", charset );
        WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
        {
            LIST_FOR_EACH_ENTRY( face, get_family_face_list(family), struct gdi_font_face, entry )
                if (is_enumerated_face( face )) break;
            if (&face->entry == get_family_face_list(family)) continue;
            if (!enum_face_charsets( family, face, enum_charsets, count, proc, lparam, NULL ))
                return FALSE; /* enum_face_charsets() unlocked font_lock */
	}
    }
    W32kFontUnlock( &font_lock );
    return TRUE;
}


static BOOL check_unicode_tategaki( WCHAR ch )
{
    extern const unsigned short vertical_orientation_table[];
    unsigned short orientation = vertical_orientation_table[vertical_orientation_table[vertical_orientation_table[ch >> 8]+((ch >> 4) & 0x0f)]+ (ch & 0xf)];

    /* We only reach this code if typographical substitution did not occur */
    /* Type: U or Type: Tu */
    return (orientation ==  1 || orientation == 3);
}

static UINT get_glyph_index_symbol( struct gdi_font *font, UINT glyph )
{
    UINT index;

    if (glyph < 0x100) glyph += 0xf000;
    /* there are a number of old pre-Unicode "broken" TTFs, which
       do have symbols at U+00XX instead of U+f0XX */
    index = glyph;
    font_funcs->get_glyph_index( font, &index, FALSE );
    if (!index)
    {
        index = glyph - 0xf000;
        font_funcs->get_glyph_index( font, &index, FALSE );
    }
    return index;
}

static BOOL wc_to_index( UINT cp, WCHAR wc, unsigned char *dst, BOOL allow_default )
{
    const CPTABLEINFO *info;

    if (!(info = get_cptable( cp ))) return FALSE;

    if (info->CodePage == CP_UTF8)
    {
        if (wc < 0x80)
        {
            *dst = wc;
            return TRUE;
        }
        if (!allow_default) return FALSE;
        *dst = info->DefaultChar;
        return TRUE;
    }
    else if (info->DBCSCodePage)
    {
        WCHAR *uni2cp = info->WideCharTable;
        if (uni2cp[wc] & 0xff00) return FALSE;
        *dst = uni2cp[wc];
    }
    else
    {
        char *uni2cp = info->WideCharTable;
        *dst = uni2cp[wc];
    }

    if (info->MultiByteTable[*dst] != wc)
    {
        if (!allow_default) return FALSE;
        *dst = info->DefaultChar;
    }

    return TRUE;
}

static UINT get_glyph_index( struct gdi_font *font, UINT glyph )
{
    WCHAR wc = glyph;
    unsigned char ch;

    if (font_funcs->get_glyph_index( font, &glyph, TRUE )) return glyph;

    if (font->codepage == CP_SYMBOL)
    {
        glyph = get_glyph_index_symbol( font, wc );
        if (!glyph)
        {
            if (wc_to_index( CP_ACP, wc, &ch, TRUE ))
                glyph = get_glyph_index_symbol( font, (unsigned char)ch );
        }
    }
    else if (wc_to_index( font->codepage, wc, &ch, FALSE ))
    {
        glyph = (unsigned char)ch;
        font_funcs->get_glyph_index( font, &glyph, FALSE );
    }
    else return 0;

    return glyph;
}

static UINT get_glyph_index_linked( struct gdi_font **font, UINT glyph )
{
    struct gdi_font *child;
    UINT res;

    if ((res = get_glyph_index( *font, glyph ))) return res;
    if (glyph < 32) return 0;  /* don't check linked fonts for control characters */

    LIST_FOR_EACH_ENTRY( child, &(*font)->child_fonts, struct gdi_font, entry )
    {
        if (!child->private && !font_funcs->load_font( child )) continue;
        if ((res = get_glyph_index( child, glyph )))
        {
            *font = child;
            return res;
        }
    }
    return 0;
}

static DWORD get_glyph_outline( struct gdi_font *font, UINT glyph, UINT format,
                                GLYPHMETRICS *gm_ret, ABC *abc_ret, DWORD buflen, void *buf,
                                const MAT2 *mat )
{
    GLYPHMETRICS gm;
    ABC abc;
    DWORD ret = 1;
    UINT index = glyph;
    BOOL tategaki = (*get_gdi_font_name( font ) == '@');

    if (format & GGO_GLYPH_INDEX)
    {
        /* Windows bitmap font, e.g. Small Fonts, uses ANSI character code
           as glyph index. "Treasure Adventure Game" depends on this. */
        font_funcs->get_glyph_index( font, &index, FALSE );
        format &= ~GGO_GLYPH_INDEX;
        /* TODO: Window also turns off tategaki for glyphs passed in by index
            if their unicode code points fall outside of the range that is
            rotated. */
    }
    else
    {
        index = get_glyph_index_linked( &font, glyph );
        if (tategaki)
        {
            UINT orig = index;
            index = get_GSUB_vert_glyph( font, index );
            if (index == orig) tategaki = check_unicode_tategaki( glyph );
        }
    }

    if (mat && !memcmp( mat, &identity, sizeof(*mat) )) mat = NULL;

    if (format == GGO_METRICS && !mat && get_gdi_font_glyph_metrics( font, index, &gm, &abc ))
        goto done;

    ret = font_funcs->get_glyph_outline( font, index, format, &gm, &abc, buflen, buf, mat, tategaki );
    if (ret == GDI_ERROR)
    {
        if (gm_ret) memset( gm_ret, 0, sizeof(*gm_ret) );
        if (abc_ret) memset( abc_ret, 0, sizeof(*abc_ret) );
        return ret;
    }

    if (format == GGO_METRICS && !mat)
        set_gdi_font_glyph_metrics( font, index, &gm, &abc );

done:
    if (gm_ret) *gm_ret = gm;
    if (abc_ret) *abc_ret = abc;
    return ret;
}


static UINT char_at( const WCHAR *chars, UINT first, UINT i )
{
    return chars ? chars[i] : first + i;
}

/* Whether the glyph of a character is known, and with it whether its metrics are; a linked font has neither */
static BOOL find_char_metrics( struct gdi_font *font, UINT ch, GLYPHMETRICS *gm, ABC *abc, BOOL *found )
{
    UINT index = ch;
    BOOL result;

    *found = FALSE;
    if (!W32kGlyphCacheFindIndex( font, &index, TRUE, &result )) return FALSE;
    if (!result || !index) return TRUE;
    *found = get_gdi_font_glyph_metrics( font, index, gm, abc );
    return *found;
}

static void load_char_metrics( struct gdi_font *font, const WCHAR *chars, UINT first, UINT count )
{
    W32K_UMFD_CHAR asked[W32K_UMFD_MAX_CHARS];
    GLYPHMETRICS gm;
    ABC abc;
    BOOL found;
    UINT i, j, ch, asking = 0;

    for (i = 0; i < count && asking < ARRAY_SIZE(asked); i++)
    {
        ch = char_at( chars, first, i );
        if (find_char_metrics( font, ch, &gm, &abc, &found )) continue;
        for (j = 0; j < asking; j++) if (asked[j].Code == ch) break;
        if (j < asking) continue;
        memset( &asked[asking], 0, sizeof(asked[asking]) );
        asked[asking++].Code = ch;
    }
    if (!asking || !W32kUmfdGetCharMetricsOf( font, asked, asking )) return;
    for (i = 0; i < asking; i++)
        if (asked[i].HasMetrics)
            set_gdi_font_glyph_metrics( font, asked[i].Glyph, &asked[i].Metrics, &asked[i].Abc );
}

static BOOL get_char_abc( struct gdi_font *font, const WCHAR *chars, UINT first, UINT i, UINT count, ABC *abc )
{
    UINT ch = char_at( chars, first, i );
    GLYPHMETRICS gm;
    BOOL found;

    if (*get_gdi_font_name( font ) != '@')
    {
        if (!find_char_metrics( font, ch, &gm, abc, &found ))
        {
            load_char_metrics( font, chars ? chars + i : NULL, ch, count - i );
            find_char_metrics( font, ch, &gm, abc, &found );
        }
        if (found) return TRUE;
    }
    return get_glyph_outline( font, ch, GGO_METRICS, NULL, abc, 0, NULL, NULL ) != GDI_ERROR;
}


/*************************************************************
 * font_FontIsLinked
 */
static BOOL font_FontIsLinked( PHYSDEV dev )
{
    struct font_physdev *physdev = get_font_dev( dev );

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pFontIsLinked );
        return dev->funcs->pFontIsLinked( dev );
    }
    return !list_empty( &physdev->font->child_fonts );
}


/*************************************************************
 * font_GetCharABCWidths
 */
static BOOL font_GetCharABCWidths( PHYSDEV dev, UINT first, UINT count, WCHAR *chars, ABC *buffer )
{
    struct font_physdev *physdev = get_font_dev( dev );
    UINT i;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetCharABCWidths );
        return dev->funcs->pGetCharABCWidths( dev, first, count, chars, buffer );
    }

    TRACE( "%p, %u, %u, %p\n", physdev->font, first, count, buffer );

    W32kFontLock( &font_lock );
    for (i = 0; i < count; i++)
        get_char_abc( physdev->font, chars, first, i, count, &buffer[i] );
    W32kFontUnlock( &font_lock );
    return TRUE;
}


/*************************************************************
 * font_GetCharABCWidthsI
 */
static BOOL font_GetCharABCWidthsI( PHYSDEV dev, UINT first, UINT count, WORD *gi, ABC *buffer )
{
    struct font_physdev *physdev = get_font_dev( dev );
    UINT c;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetCharABCWidthsI );
        return dev->funcs->pGetCharABCWidthsI( dev, first, count, gi, buffer );
    }

    TRACE( "%p, %u, %u, %p\n", physdev->font, first, count, buffer );

    W32kFontLock( &font_lock );
    for (c = 0; c < count; c++, buffer++)
        get_glyph_outline( physdev->font, gi ? gi[c] : first + c, GGO_METRICS | GGO_GLYPH_INDEX,
                           NULL, buffer, 0, NULL, NULL );
    W32kFontUnlock( &font_lock );
    return TRUE;
}


/*************************************************************
 * font_GetCharWidth
 */
static BOOL font_GetCharWidth( PHYSDEV dev, UINT first, UINT count, const WCHAR *chars, INT *buffer )
{
    struct font_physdev *physdev = get_font_dev( dev );
    UINT i;
    ABC abc;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetCharWidth );
        return dev->funcs->pGetCharWidth( dev, first, count, chars, buffer );
    }

    TRACE( "%p, %d, %d, %p\n", physdev->font, first, count, buffer );

    W32kFontLock( &font_lock );
    for (i = 0; i < count; i++)
    {
        if (!get_char_abc( physdev->font, chars, first, i, count, &abc ))
            buffer[i] = 0;
        else
            buffer[i] = abc.abcA + abc.abcB + abc.abcC;
    }
    W32kFontUnlock( &font_lock );
    return TRUE;
}


/*************************************************************
 * font_GetCharWidthInfo
 */
static BOOL font_GetCharWidthInfo( PHYSDEV dev, void *ptr )
{
    struct font_physdev *physdev = get_font_dev( dev );
    struct char_width_info *info = ptr;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetCharWidthInfo );
        return dev->funcs->pGetCharWidthInfo( dev, ptr );
    }

    info->unk = 0;
    if (!physdev->font->scalable || !font_funcs->get_char_width_info( physdev->font, info ))
        info->lsb = info->rsb = 0;

    return TRUE;
}


/*************************************************************
 * font_GetFontData
 */
static DWORD font_GetFontData( PHYSDEV dev, DWORD table, DWORD offset, void *buf, DWORD size )
{
    struct font_physdev *physdev = get_font_dev( dev );

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetFontData );
        return dev->funcs->pGetFontData( dev, table, offset, buf, size );
    }
    return font_funcs->get_font_data( physdev->font, table, offset, buf, size );
}


/*************************************************************
 * font_GetFontRealizationInfo
 */
static BOOL font_GetFontRealizationInfo( PHYSDEV dev, void *ptr )
{
    struct font_physdev *physdev = get_font_dev( dev );
    struct font_realization_info *info = ptr;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetFontRealizationInfo );
        return dev->funcs->pGetFontRealizationInfo( dev, ptr );
    }

    TRACE( "(%p, %p)\n", physdev->font, info);

    info->flags = 1;
    if (physdev->font->scalable) info->flags |= 2;

    info->cache_num = physdev->font->cache_num;
    info->instance_id = physdev->font->handle;
    if (info->size == sizeof(*info))
    {
        info->file_count = 1;
        info->face_index = physdev->font->face_index;
        info->simulations = 0;
        if (physdev->font->fake_bold) info->simulations |= 0x1;
        if (physdev->font->fake_italic) info->simulations |= 0x2;
    }
    return TRUE;
}


/*************************************************************
 * font_GetFontUnicodeRanges
 */
static DWORD font_GetFontUnicodeRanges( PHYSDEV dev, GLYPHSET *glyphset )
{
    struct font_physdev *physdev = get_font_dev( dev );
    DWORD size, num_ranges;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetFontUnicodeRanges );
        return dev->funcs->pGetFontUnicodeRanges( dev, glyphset );
    }

    num_ranges = font_funcs->get_unicode_ranges( physdev->font, glyphset );
    size = offsetof( GLYPHSET, ranges[num_ranges] );
    if (glyphset)
    {
        glyphset->cbThis = size;
        glyphset->cRanges = num_ranges;
        glyphset->flAccel = 0;
    }
    return size;
}


/* Finds the glyphs of a run of characters; the ones that are not known yet are asked from the host together */
static void load_glyph_indices( struct gdi_font *font, const WCHAR *str, W32K_UMFD_INDEX *chars, UINT count )
{
    UINT i, glyph, unknown = 0;
    BOOL found;

    for (i = 0; i < count; i++)
    {
        glyph = chars[i].Code = str[i];
        if (!W32kGlyphCacheFindIndex( font, &glyph, TRUE, &found )) unknown++;
    }
    if (unknown > 1 && W32kUmfdGetGlyphIndicesOf( font, chars, count )) return;
    for (i = 0; i < count; i++)
    {
        glyph = str[i];
        chars[i].Found = font_funcs->get_glyph_index( font, &glyph, TRUE ) != FALSE;
        chars[i].Glyph = glyph;
    }
}

/*************************************************************
 * font_GetGlyphIndices
 */
static DWORD font_GetGlyphIndices( PHYSDEV dev, const WCHAR *str, INT count, WORD *gi, DWORD flags )
{
    struct font_physdev *physdev = get_font_dev( dev );
    UINT default_char;
    W32K_UMFD_INDEX *chars, *found = NULL;
    unsigned char ch;
    BOOL got_default = FALSE;
    int i;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetGlyphIndices );
        return dev->funcs->pGetGlyphIndices( dev, str, count, gi, flags );
    }

    if (flags & GGI_MARK_NONEXISTING_GLYPHS)
    {
        default_char = 0xffff;  /* XP would use 0x1f for bitmap fonts */
        got_default = TRUE;
    }

    chars = count > 1 ? W32kFontAlloc( min( count, W32K_UMFD_MAX_INDICES ) * sizeof(*chars), TRUE ) : NULL;
    W32kFontLock( &font_lock );

    for (i = 0; i < count; i++)
    {
        UINT glyph = str[i];

        if (chars)
        {
            if (!(i % W32K_UMFD_MAX_INDICES))
                load_glyph_indices( physdev->font, str + i, chars, min( count - i, W32K_UMFD_MAX_INDICES ));
            found = &chars[i % W32K_UMFD_MAX_INDICES];
            glyph = found->Glyph;
        }
        if (found ? !found->Found : !font_funcs->get_glyph_index( physdev->font, &glyph, TRUE ))
        {
            glyph = 0;
            if (physdev->font->codepage == CP_SYMBOL)
            {
                if (str[i] >= 0xf020 && str[i] <= 0xf100) glyph = str[i] - 0xf000;
                else if (str[i] < 0x100) glyph = str[i];
            }
            else if (wc_to_index( physdev->font->codepage, str[i], &ch, FALSE ))
                glyph = (unsigned char)ch;
        }
        if (!glyph)
        {
            if (!got_default)
            {
                default_char = font_funcs->get_default_glyph( physdev->font );
                got_default = TRUE;
            }
            gi[i] = default_char;
        }
        else gi[i] = get_GSUB_vert_glyph( physdev->font, glyph );
    }

    W32kFontUnlock( &font_lock );
    W32kFontFree( chars );
    return count;
}


/*************************************************************
 * font_GetGlyphOutline
 */
static DWORD font_GetGlyphOutline( PHYSDEV dev, UINT glyph, UINT format,
                                   GLYPHMETRICS *gm, DWORD buflen, void *buf, const MAT2 *mat )
{
    struct font_physdev *physdev = get_font_dev( dev );
    DWORD ret;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetGlyphOutline );
        return dev->funcs->pGetGlyphOutline( dev, glyph, format, gm, buflen, buf, mat );
    }
    W32kFontLock( &font_lock );
    ret = get_glyph_outline( physdev->font, glyph, format, gm, NULL, buflen, buf, mat );
    W32kFontUnlock( &font_lock );
    return ret;
}


/*************************************************************
 * font_GetKerningPairs
 */
static DWORD font_GetKerningPairs( PHYSDEV dev, DWORD count, KERNINGPAIR *pairs )
{
    struct font_physdev *physdev = get_font_dev( dev );

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetKerningPairs );
        return dev->funcs->pGetKerningPairs( dev, count, pairs );
    }

    W32kFontLock( &font_lock );
    if (physdev->font->kern_count == -1)
        physdev->font->kern_count = font_funcs->get_kerning_pairs( physdev->font,
                                                                   &physdev->font->kern_pairs );
    W32kFontUnlock( &font_lock );

    if (count && pairs)
    {
        count = min( count, physdev->font->kern_count );
        memcpy( pairs, physdev->font->kern_pairs, count * sizeof(*pairs) );
    }
    else count = physdev->font->kern_count;

    return count;
}


static void scale_outline_font_metrics( const struct gdi_font *font, OUTLINETEXTMETRICW *otm )
{
    double scale_x, scale_y;

    if (font->aveWidth)
    {
        scale_x = (double)font->aveWidth;
        scale_x /= (double)max( font->otm.otmTextMetrics.tmAveCharWidth, 1 );
    }
    else
        scale_x = font->scale_y;

    scale_x *= axis_length( font->matrix.eM11, font->matrix.eM12 );
    scale_y = font->scale_y * axis_length( font->matrix.eM21, font->matrix.eM22 );

/* Windows scales these values as signed integers even if they are unsigned */
#define SCALE_X(x) (x) = GDI_ROUND((int)(x) * (scale_x))
#define SCALE_Y(y) (y) = GDI_ROUND((int)(y) * (scale_y))

    SCALE_Y(otm->otmTextMetrics.tmHeight);
    SCALE_Y(otm->otmTextMetrics.tmAscent);
    SCALE_Y(otm->otmTextMetrics.tmDescent);
    SCALE_Y(otm->otmTextMetrics.tmInternalLeading);
    SCALE_Y(otm->otmTextMetrics.tmExternalLeading);

    SCALE_X(otm->otmTextMetrics.tmOverhang);
    if (font->fake_bold)
    {
        if (!font->scalable) otm->otmTextMetrics.tmOverhang++;
        otm->otmTextMetrics.tmAveCharWidth++;
        otm->otmTextMetrics.tmMaxCharWidth++;
    }
    SCALE_X(otm->otmTextMetrics.tmAveCharWidth);
    SCALE_X(otm->otmTextMetrics.tmMaxCharWidth);

    SCALE_Y(otm->otmAscent);
    SCALE_Y(otm->otmDescent);
    SCALE_Y(otm->otmLineGap);
    SCALE_Y(otm->otmsCapEmHeight);
    SCALE_Y(otm->otmsXHeight);
    SCALE_Y(otm->otmrcFontBox.top);
    SCALE_Y(otm->otmrcFontBox.bottom);
    SCALE_X(otm->otmrcFontBox.left);
    SCALE_X(otm->otmrcFontBox.right);
    SCALE_Y(otm->otmMacAscent);
    SCALE_Y(otm->otmMacDescent);
    SCALE_Y(otm->otmMacLineGap);
    SCALE_X(otm->otmptSubscriptSize.x);
    SCALE_Y(otm->otmptSubscriptSize.y);
    SCALE_X(otm->otmptSubscriptOffset.x);
    SCALE_Y(otm->otmptSubscriptOffset.y);
    SCALE_X(otm->otmptSuperscriptSize.x);
    SCALE_Y(otm->otmptSuperscriptSize.y);
    SCALE_X(otm->otmptSuperscriptOffset.x);
    SCALE_Y(otm->otmptSuperscriptOffset.y);
    SCALE_Y(otm->otmsStrikeoutSize);
    SCALE_Y(otm->otmsStrikeoutPosition);
    SCALE_Y(otm->otmsUnderscoreSize);
    SCALE_Y(otm->otmsUnderscorePosition);

#undef SCALE_X
#undef SCALE_Y
}

/*************************************************************
 * font_GetOutlineTextMetrics
 */
static UINT font_GetOutlineTextMetrics( PHYSDEV dev, UINT size, OUTLINETEXTMETRICW *metrics )
{
    struct font_physdev *physdev = get_font_dev( dev );
    UINT ret = 0;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetOutlineTextMetrics );
        return dev->funcs->pGetOutlineTextMetrics( dev, size, metrics );
    }

    if (!physdev->font->scalable) return 0;

    W32kFontLock( &font_lock );
    if (font_funcs->set_outline_text_metrics( physdev->font ))
    {
	ret = physdev->font->otm.otmSize;
        if (metrics && size >= physdev->font->otm.otmSize)
        {
            WCHAR *ptr = (WCHAR *)(metrics + 1);
            *metrics = physdev->font->otm;
            metrics->otmpFamilyName = (char *)ptr - (ULONG_PTR)metrics;
            lstrcpyW( ptr, (WCHAR *)physdev->font->otm.otmpFamilyName );
            ptr += lstrlenW(ptr) + 1;
            metrics->otmpStyleName = (char *)ptr - (ULONG_PTR)metrics;
            lstrcpyW( ptr, (WCHAR *)physdev->font->otm.otmpStyleName );
            ptr += lstrlenW(ptr) + 1;
            metrics->otmpFaceName = (char *)ptr - (ULONG_PTR)metrics;
            lstrcpyW( ptr, (WCHAR *)physdev->font->otm.otmpFaceName );
            ptr += lstrlenW(ptr) + 1;
            metrics->otmpFullName = (char *)ptr - (ULONG_PTR)metrics;
            lstrcpyW( ptr, (WCHAR *)physdev->font->otm.otmpFullName );
            scale_outline_font_metrics( physdev->font, metrics );
        }
    }
    W32kFontUnlock( &font_lock );
    return ret;
}


/*************************************************************
 * font_GetTextCharsetInfo
 */
static UINT font_GetTextCharsetInfo( PHYSDEV dev, FONTSIGNATURE *fs, DWORD flags )
{
    struct font_physdev *physdev = get_font_dev( dev );

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetTextCharsetInfo );
        return dev->funcs->pGetTextCharsetInfo( dev, fs, flags );
    }
    if (fs) *fs = physdev->font->fs;
    return physdev->font->charset;
}


/*************************************************************
 * font_GetTextExtentExPoint
 */
static BOOL font_GetTextExtentExPoint( PHYSDEV dev, const WCHAR *str, INT count, INT *dxs )
{
    struct font_physdev *physdev = get_font_dev( dev );
    INT i, pos;
    ABC abc;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetTextExtentExPoint );
        return dev->funcs->pGetTextExtentExPoint( dev, str, count, dxs );
    }

    TRACE( "%p, %s, %d\n", physdev->font, debugstr_wn(str, count), count );

    W32kFontLock( &font_lock );
    for (i = pos = 0; i < count; i++)
    {
        get_char_abc( physdev->font, str, 0, i, count, &abc );
        pos += abc.abcA + abc.abcB + abc.abcC;
        dxs[i] = pos;
    }
    W32kFontUnlock( &font_lock );
    return TRUE;
}


/*************************************************************
 * font_GetTextExtentExPointI
 */
static BOOL font_GetTextExtentExPointI( PHYSDEV dev, const WORD *indices, INT count, INT *dxs )
{
    struct font_physdev *physdev = get_font_dev( dev );
    INT i, pos;
    ABC abc;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetTextExtentExPointI );
        return dev->funcs->pGetTextExtentExPointI( dev, indices, count, dxs );
    }

    TRACE( "%p, %p, %d\n", physdev->font, indices, count );

    W32kFontLock( &font_lock );
    for (i = pos = 0; i < count; i++)
    {
        get_glyph_outline( physdev->font, indices[i], GGO_METRICS | GGO_GLYPH_INDEX,
                           NULL, &abc, 0, NULL, NULL );
        pos += abc.abcA + abc.abcB + abc.abcC;
        dxs[i] = pos;
    }
    W32kFontUnlock( &font_lock );
    return TRUE;
}


/*************************************************************
 * font_GetTextFace
 */
static INT font_GetTextFace( PHYSDEV dev, INT count, WCHAR *str )
{
    struct font_physdev *physdev = get_font_dev( dev );
    const WCHAR *font_name;
    INT len;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetTextFace );
        return dev->funcs->pGetTextFace( dev, count, str );
    }
    font_name = get_gdi_font_name( physdev->font );
    len = lstrlenW( font_name ) + 1;
    if (str)
    {
        lstrcpynW( str, font_name, count );
        len = min( count, len );
    }
    return len;
}


static void scale_font_metrics( struct gdi_font *font, TEXTMETRICW *tm )
{
    double scale_x, scale_y;

    /* Make sure that the font has sane width/height ratio */
    if (font->aveWidth && (tm->tmHeight <= 0 || (font->aveWidth + tm->tmHeight - 1) / tm->tmHeight > 100))
    {
        WARN( "Ignoring too large font->aveWidth %d\n", font->aveWidth );
        font->aveWidth = 0;
    }

    if (font->aveWidth)
    {
        scale_x = (double)font->aveWidth;
        scale_x /= (double)max( font->otm.otmTextMetrics.tmAveCharWidth, 1 );
    }
    else
        scale_x = font->scale_y;

    scale_x *= axis_length( font->matrix.eM11, font->matrix.eM12 );
    scale_y = font->scale_y * axis_length( font->matrix.eM21, font->matrix.eM22 );

#define SCALE_X(x) (x) = GDI_ROUND((x) * scale_x)
#define SCALE_Y(y) (y) = GDI_ROUND((y) * scale_y)

    SCALE_Y(tm->tmHeight);
    SCALE_Y(tm->tmAscent);
    SCALE_Y(tm->tmDescent);
    SCALE_Y(tm->tmInternalLeading);
    SCALE_Y(tm->tmExternalLeading);

    SCALE_X(tm->tmOverhang);
    if (font->fake_bold)
    {
        if (!font->scalable) tm->tmOverhang++;
        tm->tmAveCharWidth++;
        tm->tmMaxCharWidth++;
    }
    SCALE_X(tm->tmAveCharWidth);
    SCALE_X(tm->tmMaxCharWidth);

#undef SCALE_X
#undef SCALE_Y
}

/*************************************************************
 * font_GetTextMetrics
 */
static BOOL font_GetTextMetrics( PHYSDEV dev, TEXTMETRICW *metrics )
{
    struct font_physdev *physdev = get_font_dev( dev );
    BOOL ret = FALSE;

    if (!physdev->font)
    {
        dev = GET_NEXT_PHYSDEV( dev, pGetTextMetrics );
        return dev->funcs->pGetTextMetrics( dev, metrics );
    }

    W32kFontLock( &font_lock );
    if (font_funcs->set_outline_text_metrics( physdev->font ) ||
        font_funcs->set_bitmap_text_metrics( physdev->font ))
    {
        *metrics = physdev->font->otm.otmTextMetrics;
        scale_font_metrics( physdev->font, metrics );
        ret = TRUE;
    }
    W32kFontUnlock( &font_lock );
    return ret;
}


static BOOL face_has_oem_code_page( const struct gdi_font_face *face )
{
    static const struct { WORD code_page; DWORD mask; } oem_code_pages[] =
    {
        { 869, 1u << 16 }, { 866, 1u << 17 }, { 865, 1u << 18 }, { 864, 1u << 19 },
        { 863, 1u << 20 }, { 862, 1u << 21 }, { 861, 1u << 22 }, { 860, 1u << 23 },
        { 857, 1u << 24 }, { 855, 1u << 25 }, { 852, 1u << 26 }, { 775, 1u << 27 },
        { 737, 1u << 28 }, { 708, 1u << 29 }, { 850, 1u << 30 }, { 437, 1u << 31 },
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(oem_code_pages); i++)
        if (oem_code_pages[i].code_page == oem_cp.CodePage) return !!(face->fs.fsCsb[1] & oem_code_pages[i].mask);
    return FALSE;
}

static void get_nearest_charset( const WCHAR *family_name, struct gdi_font_face *face, CHARSETINFO *csi )
{
  /* Only get here if lfCharSet == DEFAULT_CHARSET or we couldn't find
     a single face with the requested charset.  The idea is to check if
     the selected font supports the current ANSI codepage, if it does
     return the corresponding charset, else return the first charset */

    int i;

    if (!face->fs.fsCsb[0])
    {
        csi->ciCharset = OEM_CHARSET;
        csi->ciACP = oem_cp.CodePage;
        return;
    }
    if (translate_charset_info( (DWORD*)(INT_PTR)ansi_cp.CodePage, csi, TCI_SRCCODEPAGE ))
    {
        const struct gdi_font_link *font_link;

        if (csi->fs.fsCsb[0] & face->fs.fsCsb[0]) return;
        font_link = find_gdi_font_link(family_name);
        if (font_link && (csi->fs.fsCsb[0] & font_link->fs.fsCsb[0])) return;
    }
    for (i = 0; i < 32; i++)
    {
        DWORD fs0 = 1u << i;
        if (face->fs.fsCsb[0] & fs0)
        {
	    if (translate_charset_info(&fs0, csi, TCI_SRCFONTSIG)) return;
            FIXME("TCI failing on %x\n", fs0);
	}
    }

    FIXME("returning DEFAULT_CHARSET face->fs.fsCsb[0] = %08x file = %s\n",
	  face->fs.fsCsb[0], debugstr_w(face->file));
    csi->ciACP = ansi_cp.CodePage;
    csi->ciCharset = DEFAULT_CHARSET;
}

static struct gdi_font *select_font( LOGFONTW *lf, FMAT2 dcmat, BOOL can_use_bitmap )
{
    struct gdi_font *font;
    struct gdi_font_face *face;
    INT height;
    CHARSETINFO csi;
    const WCHAR *orig_name = NULL;
    BOOL substituted = FALSE;

    static const WCHAR symbolW[] = {'S','y','m','b','o','l',0};

    /* If lfFaceName is "Symbol" then Windows fixes up lfCharSet to
       SYMBOL_CHARSET so that Symbol gets picked irrespective of the
       original value lfCharSet.  Note this is a special case for
       Symbol and doesn't happen at least for "Wingdings*" */
    if (!facename_compare( lf->lfFaceName, symbolW, -1 )) lf->lfCharSet = SYMBOL_CHARSET;

    /* check the cache first */
    if ((font = find_cached_gdi_font( lf, &dcmat, can_use_bitmap )))
    {
        TRACE( "returning cached gdiFont(%p)\n", font );
        return font;
    }
    if (!(face = find_matching_face( lf, &csi, can_use_bitmap, &substituted, &orig_name )))
    {
        FIXME( "can't find a single appropriate font - bailing\n" );
        return NULL;
    }
    height = lf->lfHeight;

    font = create_gdi_font( face, orig_name, lf );
    if (!font) return NULL;
    font->use_logfont_name = substituted;
    font->matrix = dcmat;
    font->can_use_bitmap = can_use_bitmap;
    if (lf->lfCharSet == OEM_CHARSET && face_has_oem_code_page( face ))
    {
        csi.ciCharset = OEM_CHARSET;
        csi.ciACP = oem_cp.CodePage;
    }
    else if (!csi.fs.fsCsb[0]) get_nearest_charset( face->family->family_name, face, &csi );
    font->charset = csi.ciCharset;
    font->codepage = csi.ciACP;

    TRACE( "Chosen: %s (%s/%p:%u)\n", debugstr_w(face->full_name), debugstr_w(face->file),
           face->data_ptr, face->face_index );

    font->aveWidth = height ? lf->lfWidth : 0;
    if (!face->scalable)
    {
        /* Windows uses integer scaling factors for bitmap fonts */
        INT scale, scaled_height, diff;
        struct gdi_font *cachedfont;

        if (height > 0)
            diff = height - (signed int)face->size.height;
        else
            diff = -height - ((signed int)face->size.height - face->size.internal_leading);

        /* FIXME: rotation of bitmap fonts is ignored */
        height = abs(GDI_ROUND( (double)height * font->matrix.eM22 ));
        if (font->aveWidth)
            font->aveWidth = (double)font->aveWidth * font->matrix.eM11;
        font->matrix.eM11 = font->matrix.eM22 = 1.0;
        dcmat.eM11 = dcmat.eM22 = 1.0;
        /* As we changed the matrix, we need to search the cache for the font again,
         * otherwise we might explode the cache. */
        if ((cachedfont = find_cached_gdi_font( lf, &dcmat, can_use_bitmap )))
        {
            TRACE("Found cached font after non-scalable matrix rescale!\n");
            free_gdi_font( font );
            return cachedfont;
        }

        if (height != 0) height = diff;
        height += face->size.height;

        scale = (height + face->size.height - 1) / face->size.height;
        scaled_height = scale * face->size.height;
        /* Only jump to the next height if the difference <= 25% original height */
        if (scale > 2 && scaled_height - height > face->size.height / 4) scale--;
        /* The jump between unscaled and doubled is delayed by 1 */
        else if (scale == 2 && scaled_height - height > (face->size.height / 4 - 1)) scale--;
        font->scale_y = scale;
        TRACE("font scale y: %d\n", font->scale_y);
    }

    if (!font_funcs->load_font( font ))
    {
        free_gdi_font( font );
        return NULL;
    }

    if (face->flags & ADDFONT_VERTICAL_FONT) /* We need to try to load the GSUB table */
        font->vert_feature = get_GSUB_vert_feature( font );

    create_child_font_list( font );

    TRACE( "caching: gdiFont=%p\n", font );
    cache_gdi_font( font );
    return font;
}

/*************************************************************
 * font_SelectFont
 */
static HFONT font_SelectFont( PHYSDEV dev, HFONT hfont, UINT *aa_flags )
{
    struct font_physdev *physdev = get_font_dev( dev );
    struct gdi_font *font = NULL, *prev = physdev->font;
    DC *dc = get_physdev_dc( dev );

    if (hfont)
    {
        LOGFONTW lf;
        FMAT2 dcmat;
        BOOL can_use_bitmap = !!(W32kDcGetDeviceCaps( dc->Dc, TEXTCAPS ) & TC_RA_ABLE);

        if (!W32kFontGetLogFont( hfont, &lf )) return 0;
        switch (lf.lfQuality)
        {
        case NONANTIALIASED_QUALITY:
            if (!*aa_flags) *aa_flags = GGO_BITMAP;
            break;
        case ANTIALIASED_QUALITY:
            if (!*aa_flags) *aa_flags = GGO_GRAY4_BITMAP;
            break;
        }

        if (lf.lfOutPrecision == OUT_TT_ONLY_PRECIS)
            can_use_bitmap = FALSE;

        lf.lfWidth = abs(lf.lfWidth);

        TRACE( "%s, h=%d, it=%d, weight=%d, PandF=%02x, charset=%d orient %d escapement %d\n",
               debugstr_w(lf.lfFaceName), lf.lfHeight, lf.lfItalic,
               lf.lfWeight, lf.lfPitchAndFamily, lf.lfCharSet, lf.lfOrientation,
               lf.lfEscapement );

        if (dc->attr->graphics_mode == GM_ADVANCED)
        {
            memcpy( &dcmat, &dc->xformWorld2Vport, sizeof(FMAT2) );
            /* try to avoid not necessary glyph transformations */
            if (dcmat.eM21 == 0.0 && dcmat.eM12 == 0.0 && dcmat.eM11 == dcmat.eM22)
            {
                lf.lfHeight *= fabs(dcmat.eM11);
                lf.lfWidth *= fabs(dcmat.eM11);
                dcmat.eM11 = dcmat.eM22 = dcmat.eM11 < 0 ? -1 : 1;
            }
        }
        else
        {
            /* Windows 3.1 compatibility mode GM_COMPATIBLE has only limited font scaling abilities */
            dcmat.eM11 = dcmat.eM22 = 1.0;
            dcmat.eM21 = dcmat.eM12 = 0;
            lf.lfOrientation = lf.lfEscapement;
            if (dc->vport2WorldValid)
            {
                if (dc->xformWorld2Vport.eM11 * dc->xformWorld2Vport.eM22 < 0)
                    lf.lfOrientation = -lf.lfOrientation;
                lf.lfHeight *= fabs(dc->xformWorld2Vport.eM22);
                lf.lfWidth *= fabs(dc->xformWorld2Vport.eM22);
            }
        }
        TRACE( "DC transform %f %f %f %f\n", dcmat.eM11, dcmat.eM12, dcmat.eM21, dcmat.eM22 );

        W32kFontLock( &font_lock );

        font = select_font( &lf, dcmat, can_use_bitmap );

        if (font)
        {
            if (!*aa_flags) *aa_flags = font->aa_flags;
            if (!*aa_flags)
            {
                if (lf.lfQuality == CLEARTYPE_QUALITY || lf.lfQuality == CLEARTYPE_NATURAL_QUALITY)
                    *aa_flags = subpixel_orientation;
                else
                    *aa_flags = font_smoothing;
            }
            *aa_flags = font_funcs->get_aa_flags( font, *aa_flags, antialias_fakes );
        }
        TRACE( "%p %s %d aa %x\n", hfont, debugstr_w(lf.lfFaceName), lf.lfHeight, *aa_flags );
        W32kFontUnlock( &font_lock );
    }
    physdev->font = font;
    if (prev) release_gdi_font( prev );
    return font ? hfont : 0;
}


const struct gdi_dc_funcs font_driver =
{
    .pEnumFonts = font_EnumFonts,
    .pFontIsLinked = font_FontIsLinked,
    .pGetCharABCWidths = font_GetCharABCWidths,
    .pGetCharABCWidthsI = font_GetCharABCWidthsI,
    .pGetCharWidth = font_GetCharWidth,
    .pGetCharWidthInfo = font_GetCharWidthInfo,
    .pGetFontData = font_GetFontData,
    .pGetFontRealizationInfo = font_GetFontRealizationInfo,
    .pGetFontUnicodeRanges = font_GetFontUnicodeRanges,
    .pGetGlyphIndices = font_GetGlyphIndices,
    .pGetGlyphOutline = font_GetGlyphOutline,
    .pGetKerningPairs = font_GetKerningPairs,
    .pGetOutlineTextMetrics = font_GetOutlineTextMetrics,
    .pGetTextCharsetInfo = font_GetTextCharsetInfo,
    .pGetTextExtentExPoint = font_GetTextExtentExPoint,
    .pGetTextExtentExPointI = font_GetTextExtentExPointI,
    .pGetTextFace = font_GetTextFace,
    .pGetTextMetrics = font_GetTextMetrics,
    .pSelectFont = font_SelectFont,
};

static BOOL get_key_value( HKEY key, const char *name, DWORD *value )
{
    char value_buffer[offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + 12 * sizeof(WCHAR)];
    KEY_VALUE_PARTIAL_INFORMATION *info = (void *)value_buffer;
    DWORD count;

    count = query_reg_ascii_value( key, name, info, sizeof(value_buffer) );
    if (count)
    {
        if (info->Type == REG_DWORD) memcpy( value, info->Data, sizeof(*value) );
        else *value = wcstol( (const WCHAR *)info->Data, NULL, 10 );
    }
    return !!count;
}

/* ClearType mixes colors in light, with the contrast in thousandths as the gamma */
static void set_font_contrast( ULONG contrast )
{
    DWORD i;

    if (contrast < 1000 || contrast > 2200) contrast = 1400;
    if (W32kFontGammaRamp.gamma == contrast) return;
    for (i = 0; i < 256; i++)
    {
        W32kFontGammaRamp.encode[i] = pow( i / 255., 1000. / contrast ) * 255. + .5;
        W32kFontGammaRamp.decode[i] = pow( i / 255., contrast / 1000. ) * 255. + .5;
    }
    W32kFontGammaRamp.gamma = contrast;
}

const UCHAR *W32kFontLinearRamp(VOID)
{
    ASSERT( W32kFontGammaRamp.gamma != 0 );
    return W32kFontGammaRamp.decode;
}

const UCHAR *W32kFontGammaCurve(VOID)
{
    ASSERT( W32kFontGammaRamp.gamma != 0 );
    return W32kFontGammaRamp.encode;
}

VOID NTAPI W32kFontSmoothingChanged( ULONG smoothing, ULONG type, ULONG orientation, ULONG contrast )
{
    UINT subpixel = orientation == FE_FONTSMOOTHINGORIENTATIONBGR ? WINE_GGO_HBGR_BITMAP : WINE_GGO_HRGB_BITMAP;

    PAGED_CODE();

    W32kFontLock( &font_lock );
    set_font_contrast( contrast );
    subpixel_orientation = subpixel;
    if (!smoothing)
        font_smoothing = GGO_BITMAP;
    else if (type & FE_FONTSMOOTHINGCLEARTYPE)
        font_smoothing = subpixel;
    else
        font_smoothing = GGO_GRAY4_BITMAP;
    W32kFontUnlock( &font_lock );
}

static UINT init_font_options(void)
{
    char value_buffer[offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + 20 * sizeof(WCHAR)];
    KEY_VALUE_PARTIAL_INFORMATION *info = (void *)value_buffer;
    HKEY key;
    DWORD val, gamma = 1400;
    UINT dpi = 0;

    if (query_reg_ascii_value( wine_fonts_key, "AntialiasFakeBoldOrItalic",
                               info, sizeof(value_buffer) ) && info->Type == REG_SZ)
    {
        static const WCHAR valsW[] = {'y','Y','t','T','1',0};
        antialias_fakes = (wcschr( valsW, *(const WCHAR *)info->Data ) != NULL);
    }

    if (!W32kFontGammaRamp.gamma) set_font_contrast( gamma );

    if (!dpi && (key = reg_open_key( NULL, fonts_config_keyW, sizeof(fonts_config_keyW) )))
    {
        if (get_key_value( key, "LogPixels", &val )) dpi = val;
        NtClose( key );
    }
    if (!dpi) dpi = 96;

    TRACE( "gamma %d screen dpi %u\n", W32kFontGammaRamp.gamma, dpi );
    return dpi;
}


/* Adds the justification of the breaks up to and including character i; a break never gets narrower than nothing */
static void add_break_extra( const DC *dc, INT *dx, int i, INT natural, BOOL is_break, UINT *total )
{
    LONGLONG width;

    if (is_break)
    {
        width = (LONGLONG)dx[i] - natural;
        *total += (UINT)(INT)max( dc->breakExtra, -max( width, 0 ) * W32K_BREAK_UNITS );
    }
    dx[i] = (INT)((UINT)dx[i] * W32K_BREAK_UNITS + *total + W32K_BREAK_UNITS / 2) >> W32K_BREAK_SHIFT;
}

/* compute positions for text rendering, in device coords */
static BOOL get_char_positions( DC *dc, const WCHAR *str, INT count, INT *dx, SIZE *size )
{
    TEXTMETRICW tm;
    PHYSDEV dev;

    size->cx = size->cy = 0;
    if (!count) return TRUE;

    dev = GET_DC_PHYSDEV( dc, pGetTextMetrics );
    dev->funcs->pGetTextMetrics( dev, &tm );

    dev = GET_DC_PHYSDEV( dc, pGetTextExtentExPoint );
    if (!dev->funcs->pGetTextExtentExPoint( dev, str, count, dx )) return FALSE;

    if (dc->breakExtra)
    {
        INT i, before = 0, next;
        UINT total = 0;

        for (i = 0; i < count; i++, before = next)
        {
            next = dx[i];
            add_break_extra( dc, dx, i, before, str[i] == tm.tmBreakChar, &total );
        }
    }
    size->cx = dx[count - 1];
    size->cy = tm.tmHeight;
    return TRUE;
}

/* compute positions for text rendering, in device coords */
static BOOL get_char_positions_indices( DC *dc, const WORD *indices, INT count, INT *dx, SIZE *size )
{
    TEXTMETRICW tm;
    PHYSDEV dev;

    size->cx = size->cy = 0;
    if (!count) return TRUE;

    dev = GET_DC_PHYSDEV( dc, pGetTextMetrics );
    dev->funcs->pGetTextMetrics( dev, &tm );

    dev = GET_DC_PHYSDEV( dc, pGetTextExtentExPointI );
    if (!dev->funcs->pGetTextExtentExPointI( dev, indices, count, dx )) return FALSE;

    if (dc->breakExtra)
    {
        WORD space_index;
        INT i, before = 0, next;
        UINT total = 0;

        dev = GET_DC_PHYSDEV( dc, pGetGlyphIndices );
        dev->funcs->pGetGlyphIndices( dev, &tm.tmBreakChar, 1, &space_index, 0 );

        for (i = 0; i < count; i++, before = next)
        {
            next = dx[i];
            add_break_extra( dc, dx, i, before, indices[i] == space_index, &total );
        }
    }
    size->cx = dx[count - 1];
    size->cy = tm.tmHeight;
    return TRUE;
}

/***********************************************************************
 *           get_text_charset_info
 *
 * Internal version of GetTextCharsetInfo() that takes a DC pointer.
 */
static UINT get_text_charset_info(DC *dc, FONTSIGNATURE *fs, DWORD flags)
{
    UINT ret = DEFAULT_CHARSET;
    PHYSDEV dev;

    dev = GET_DC_PHYSDEV( dc, pGetTextCharsetInfo );
    ret = dev->funcs->pGetTextCharsetInfo( dev, fs, flags );

    if (ret == DEFAULT_CHARSET && fs)
        memset(fs, 0, sizeof(FONTSIGNATURE));
    return ret;
}

/***********************************************************************
 *           NtGdiGetTextCharsetInfo    (win32u.@)
 */
UINT GreGetTextCharsetInfo( HDC hdc, FONTSIGNATURE *fs, DWORD flags )
{
    UINT ret = DEFAULT_CHARSET;
    DC *dc = get_dc_ptr(hdc);

    if (dc)
    {
        ret = get_text_charset_info( dc, fs, flags );
        release_dc_ptr( dc );
    }
    return ret;
}

#define ASSOC_CHARSET_OEM    1
#define ASSOC_CHARSET_ANSI   2
#define ASSOC_CHARSET_SYMBOL 4

static DWORD get_associated_charset_info(void)
{
    static int associated_charset = -1;

    if (associated_charset == -1)
    {
        char value_buffer[offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + 32 * sizeof(WCHAR)];
        KEY_VALUE_PARTIAL_INFORMATION *info = (void *)value_buffer;
        HKEY hkey;

        static const WCHAR yesW[] = {'y','e','s',0};

        associated_charset = 0;

        if (!(hkey = reg_open_key( NULL, associated_charset_keyW, sizeof(associated_charset_keyW) )))
            return 0;

        if (query_reg_ascii_value( hkey, "ANSI(00)", info, sizeof(value_buffer) ) &&
            info->Type == REG_SZ && !wcsicmp( (const WCHAR *)info->Data, yesW ))
            associated_charset |= ASSOC_CHARSET_ANSI;

        if (query_reg_ascii_value( hkey, "OEM(FF)", info, sizeof(value_buffer) ) &&
            info->Type == REG_SZ && !wcsicmp( (const WCHAR *)info->Data, yesW ))
            associated_charset |= ASSOC_CHARSET_OEM;

        if (query_reg_ascii_value( hkey, "SYMBOL(02)", info, sizeof(value_buffer) ) &&
            info->Type == REG_SZ && !wcsicmp( (const WCHAR *)info->Data, yesW ))
            associated_charset |= ASSOC_CHARSET_SYMBOL;

        NtClose( hkey );

        TRACE("associated_charset = %d\n", associated_charset);
    }

    return associated_charset;
}

static void update_font_code_page( DC *dc, HANDLE font )
{
    CHARSETINFO csi;
    int charset = get_text_charset_info( dc, NULL, 0 );

    if (charset == ANSI_CHARSET && get_associated_charset_info() & ASSOC_CHARSET_ANSI)
    {
        LOGFONTW lf;

        if (!W32kFontGetLogFont( font, &lf )) return;
        if (!(lf.lfClipPrecision & CLIP_DFA_DISABLE))
            charset = DEFAULT_CHARSET;
    }

    /* Hmm, nicely designed api this one! */
    if (translate_charset_info( ULongToPtr(charset), &csi, TCI_SRCCHARSET) )
        dc->attr->font_code_page = csi.ciACP;
    else {
        switch(charset) {
        case OEM_CHARSET:
            dc->attr->font_code_page = oem_cp.CodePage;
            break;
        case DEFAULT_CHARSET:
            dc->attr->font_code_page = ansi_cp.CodePage;
            break;

        case VISCII_CHARSET:
        case TCVN_CHARSET:
        case KOI8_CHARSET:
        case ISO3_CHARSET:
        case ISO4_CHARSET:
        case ISO10_CHARSET:
        case CELTIC_CHARSET:
            /* FIXME: These have no place here, but because x11drv
               enumerates fonts with these (made up) charsets some apps
               might use them and then the FIXME below would become
               annoying.  Now we could pick the intended codepage for
               each of these, but since it's broken anyway we'll just
               use CP_ACP and hope it'll go away...
            */
            dc->attr->font_code_page = CP_ACP;
            break;

        default:
            FIXME("Can't find codepage for charset %d\n", charset);
            dc->attr->font_code_page = CP_ACP;
            break;
        }
    }

    TRACE( "charset %d => cp %d\n", charset, dc->attr->font_code_page );
}

HGDIOBJ GreSelectFont( HDC hdc, HGDIOBJ handle )
{
    DC *dc = get_dc_ptr( hdc );

    if (!dc) return 0;
    dc->SelectsFont = TRUE;
    update_font_code_page( dc, handle );
    if (dc->font_gamma_ramp == NULL)
        dc->font_gamma_ramp = &W32kFontGammaRamp;
    release_dc_ptr( dc );
    return handle;
}

struct font_enum
{
    DC *dc;
    struct font_enum_entry *buf;
    ULONG size;
    ULONG count;
    ULONG charset;
};

static INT enum_fonts( const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp )
{
    struct font_enum *fe = (struct font_enum *)lp;

    if (fe->charset != DEFAULT_CHARSET && lf->lfCharSet != fe->charset) return 1;
    if ((type & RASTER_FONTTYPE) && !(W32kDcGetDeviceCaps( fe->dc->Dc, TEXTCAPS ) & TC_RA_ABLE))
        return 1;

    if (fe->buf && fe->count < fe->size)
    {
        fe->buf[fe->count].type = type;
        fe->buf[fe->count].lf = *(const ENUMLOGFONTEXW *)lf;
        fe->buf[fe->count].tm = *(const NEWTEXTMETRICEXW *)tm;
    }
    fe->count++;
    return 1;
}

/***********************************************************************
 *           NtGdiEnumFonts    (win32u.@)
 */
BOOL GreEnumFonts( HDC hdc, ULONG type, ULONG win32_compat, ULONG face_name_len,
                            const WCHAR *face_name, ULONG charset, ULONG *count, void *buf )
{
    struct font_enum fe;
    PHYSDEV physdev;
    LOGFONTW lf;
    BOOL ret;
    DC *dc;

    if (!(dc = get_dc_ptr( hdc ))) return 0;

    memset( &lf, 0, sizeof(lf) );
    lf.lfCharSet = charset;
    if (face_name_len) memcpy( lf.lfFaceName, face_name, face_name_len * sizeof(WCHAR) );

    fe.dc      = dc;
    fe.buf     = buf;
    fe.size    = *count / sizeof(*fe.buf);
    fe.count   = 0;
    fe.charset = charset;

    physdev = GET_DC_PHYSDEV( dc, pEnumFonts );
    ret = physdev->funcs->pEnumFonts( physdev, &lf, enum_fonts, (LPARAM)&fe );
    if (ret && buf) ret = fe.count <= fe.size;
    *count = fe.count * sizeof(*fe.buf);

    release_dc_ptr( dc );
    return ret;
}


/***********************************************************************
 *           NtGdiSetTextJustification    (win32u.@)
 */
BOOL GreSetTextJustification( HDC hdc, INT extra, INT breaks )
{
    LONG window, viewport;
    LONGLONG scaled, units = 0;
    DC *dc;

    if (!(dc = get_dc_ptr( hdc ))) return FALSE;

    /* The program can write the attributes at any time */
    window = ReadNoFence( (volatile LONG *)&dc->attr->wnd_ext.cx );
    viewport = ReadNoFence( (volatile LONG *)&dc->attr->vport_ext.cx );
    if (window)
    {
        window = (window == MINLONG) ? MAXLONG : abs( window );
        scaled = (LONGLONG)extra * ((viewport == MINLONG) ? MAXLONG : abs( viewport ));
        /* The units wrap at 32 bits, so a justification of this size leaves nothing */
        if (scaled / window > -W32K_BREAK_LIMIT && scaled / window < W32K_BREAK_LIMIT)
            units = scaled / window * W32K_BREAK_UNITS + scaled % window * W32K_BREAK_UNITS / window;
    }
    dc->breakExtra = breaks ? (INT)((LONGLONG)(INT)units / breaks) : 0;

    release_dc_ptr( dc );
    return TRUE;
}


/***********************************************************************
 *           NtGdiGetTextFaceW    (win32u.@)
 */
INT GreGetTextFaceW( HDC hdc, INT count, WCHAR *name, BOOL alias_name )
{
    PHYSDEV dev;
    INT ret;

    DC * dc = get_dc_ptr( hdc );
    if (!dc) return 0;

    dev = GET_DC_PHYSDEV( dc, pGetTextFace );
    ret = dev->funcs->pGetTextFace( dev, count, name );
    release_dc_ptr( dc );
    return ret;
}


/***********************************************************************
 *           NtGdiGetTextExtentExW    (win32u.@)
 *
 * Return the size of the string as it would be if it was output properly by
 * e.g. TextOut.
 */
BOOL GreGetTextExtentExW( HDC hdc, const WCHAR *str, INT count, INT max_ext,
                                   INT *nfit, INT *dxs, SIZE *size, UINT flags )
{
    DC *dc;
    int i;
    BOOL ret;
    INT buffer[256], *pos = dxs;

    if (count < 0) return FALSE;

    dc = get_dc_ptr(hdc);
    if (!dc) return FALSE;

    if (!dxs)
    {
        pos = buffer;
        if (count > 256 && !(pos = W32kFontAlloc(count * sizeof(*pos), FALSE)))
        {
            release_dc_ptr( dc );
            return FALSE;
        }
    }


    if (flags)
        ret = get_char_positions_indices( dc, str, count, pos, size );
    else
        ret = get_char_positions( dc, str, count, pos, size );
    if (ret)
    {
        if (dxs || nfit)
        {
            for (i = 0; i < count; i++)
            {
                unsigned int dx = width_to_LP( dc, pos[i] ) +
                    (i + 1) * dc->attr->char_extra;
                if (nfit && dx > (unsigned int)max_ext) break;
		if (dxs) dxs[i] = dx;
            }
            if (nfit) *nfit = i;
        }

        size->cx = width_to_LP( dc, size->cx ) + count * dc->attr->char_extra;
        size->cy = height_to_LP( dc, size->cy );
    }

    if (pos != buffer && pos != dxs) W32kFontFree(pos);
    release_dc_ptr( dc );

    TRACE("(%p, %s, %d) returning %dx%d\n", hdc, debugstr_wn(str,count),
          max_ext, size->cx, size->cy );
    return ret;
}

/***********************************************************************
 *           NtGdiGetTextMetricsW    (win32u.@)
 */
BOOL GreGetTextMetricsW( HDC hdc, TEXTMETRICW *metrics, ULONG flags )
{
    PHYSDEV physdev;
    BOOL ret = FALSE;
    DC * dc = get_dc_ptr( hdc );
    if (!dc) return FALSE;

    physdev = GET_DC_PHYSDEV( dc, pGetTextMetrics );
    ret = physdev->funcs->pGetTextMetrics( physdev, metrics );

    if (ret)
    {
    /* device layer returns values in device units
     * therefore we have to convert them to logical */

        metrics->tmDigitizedAspectX = W32kDcGetDeviceCaps(dc->Dc, LOGPIXELSX);
        metrics->tmDigitizedAspectY = W32kDcGetDeviceCaps(dc->Dc, LOGPIXELSY);
        metrics->tmHeight           = height_to_LP( dc, metrics->tmHeight );
        metrics->tmAscent           = height_to_LP( dc, metrics->tmAscent );
        metrics->tmDescent          = height_to_LP( dc, metrics->tmDescent );
        metrics->tmInternalLeading  = height_to_LP( dc, metrics->tmInternalLeading );
        metrics->tmExternalLeading  = height_to_LP( dc, metrics->tmExternalLeading );
        metrics->tmAveCharWidth     = width_to_LP( dc, metrics->tmAveCharWidth );
        metrics->tmMaxCharWidth     = width_to_LP( dc, metrics->tmMaxCharWidth );
        metrics->tmOverhang         = width_to_LP( dc, metrics->tmOverhang );
        ret = TRUE;

        TRACE("text metrics:\n"
          "    Weight = %03i\t FirstChar = %i\t AveCharWidth = %i\n"
          "    Italic = % 3i\t LastChar = %i\t\t MaxCharWidth = %i\n"
          "    UnderLined = %01i\t DefaultChar = %i\t Overhang = %i\n"
          "    StruckOut = %01i\t BreakChar = %i\t CharSet = %i\n"
          "    PitchAndFamily = %02x\n"
          "    --------------------\n"
          "    InternalLeading = %i\n"
          "    Ascent = %i\n"
          "    Descent = %i\n"
          "    Height = %i\n",
          metrics->tmWeight, metrics->tmFirstChar, metrics->tmAveCharWidth,
          metrics->tmItalic, metrics->tmLastChar, metrics->tmMaxCharWidth,
          metrics->tmUnderlined, metrics->tmDefaultChar, metrics->tmOverhang,
          metrics->tmStruckOut, metrics->tmBreakChar, metrics->tmCharSet,
          metrics->tmPitchAndFamily,
          metrics->tmInternalLeading,
          metrics->tmAscent,
          metrics->tmDescent,
          metrics->tmHeight );
    }
    release_dc_ptr( dc );
    return ret;
}


/***********************************************************************
 *           NtGdiGetOutlineTextMetricsInternalW    (win32u.@)
 */
UINT GreGetOutlineTextMetricsInternalW( HDC hdc, UINT cbData,
                                                 OUTLINETEXTMETRICW *lpOTM, ULONG opts )
{
    DC *dc = get_dc_ptr( hdc );
    OUTLINETEXTMETRICW *output = lpOTM;
    PHYSDEV dev;
    UINT ret;

    TRACE("(%p,%d,%p)\n", hdc, cbData, lpOTM);
    if(!dc) return 0;

    dev = GET_DC_PHYSDEV( dc, pGetOutlineTextMetrics );
    ret = dev->funcs->pGetOutlineTextMetrics( dev, cbData, output );

    if (lpOTM && ret > cbData)
    {
        output = W32kFontAlloc(ret, FALSE);
        if (!output)
            ret = 0;
        else
        {
            ret = dev->funcs->pGetOutlineTextMetrics( dev, ret, output );
            if (!ret)
                W32kFontFree(output);
        }
    }

    if (lpOTM && ret)
    {
        output->otmTextMetrics.tmDigitizedAspectX = W32kDcGetDeviceCaps(dc->Dc, LOGPIXELSX);
        output->otmTextMetrics.tmDigitizedAspectY = W32kDcGetDeviceCaps(dc->Dc, LOGPIXELSY);
        output->otmTextMetrics.tmHeight           = height_to_LP( dc, output->otmTextMetrics.tmHeight );
        output->otmTextMetrics.tmAscent           = height_to_LP( dc, output->otmTextMetrics.tmAscent );
        output->otmTextMetrics.tmDescent          = height_to_LP( dc, output->otmTextMetrics.tmDescent );
        output->otmTextMetrics.tmInternalLeading  = height_to_LP( dc, output->otmTextMetrics.tmInternalLeading );
        output->otmTextMetrics.tmExternalLeading  = height_to_LP( dc, output->otmTextMetrics.tmExternalLeading );
        output->otmTextMetrics.tmAveCharWidth     = width_to_LP( dc, output->otmTextMetrics.tmAveCharWidth );
        output->otmTextMetrics.tmMaxCharWidth     = width_to_LP( dc, output->otmTextMetrics.tmMaxCharWidth );
        output->otmTextMetrics.tmOverhang         = width_to_LP( dc, output->otmTextMetrics.tmOverhang );
        output->otmAscent                = height_to_LP( dc, output->otmAscent);
        output->otmDescent               = height_to_LP( dc, output->otmDescent);
        output->otmLineGap               = INTERNAL_YDSTOWS(dc, output->otmLineGap);
        output->otmsCapEmHeight          = INTERNAL_YDSTOWS(dc, output->otmsCapEmHeight);
        output->otmsXHeight              = INTERNAL_YDSTOWS(dc, output->otmsXHeight);
        output->otmrcFontBox.top         = height_to_LP( dc, output->otmrcFontBox.top);
        output->otmrcFontBox.bottom      = height_to_LP( dc, output->otmrcFontBox.bottom);
        output->otmrcFontBox.left        = width_to_LP( dc, output->otmrcFontBox.left);
        output->otmrcFontBox.right       = width_to_LP( dc, output->otmrcFontBox.right);
        output->otmMacAscent             = height_to_LP( dc, output->otmMacAscent);
        output->otmMacDescent            = height_to_LP( dc, output->otmMacDescent);
        output->otmMacLineGap            = INTERNAL_YDSTOWS(dc, output->otmMacLineGap);
        output->otmptSubscriptSize.x     = width_to_LP( dc, output->otmptSubscriptSize.x);
        output->otmptSubscriptSize.y     = height_to_LP( dc, output->otmptSubscriptSize.y);
        output->otmptSubscriptOffset.x   = width_to_LP( dc, output->otmptSubscriptOffset.x);
        output->otmptSubscriptOffset.y   = height_to_LP( dc, output->otmptSubscriptOffset.y);
        output->otmptSuperscriptSize.x   = width_to_LP( dc, output->otmptSuperscriptSize.x);
        output->otmptSuperscriptSize.y   = height_to_LP( dc, output->otmptSuperscriptSize.y);
        output->otmptSuperscriptOffset.x = width_to_LP( dc, output->otmptSuperscriptOffset.x);
        output->otmptSuperscriptOffset.y = height_to_LP( dc, output->otmptSuperscriptOffset.y);
        output->otmsStrikeoutSize        = INTERNAL_YDSTOWS(dc, output->otmsStrikeoutSize);
        output->otmsStrikeoutPosition    = height_to_LP( dc, output->otmsStrikeoutPosition);
        output->otmsUnderscoreSize       = height_to_LP( dc, output->otmsUnderscoreSize);
        output->otmsUnderscorePosition   = height_to_LP( dc, output->otmsUnderscorePosition);

        if(output != lpOTM)
        {
            memcpy(lpOTM, output, cbData);
            W32kFontFree(output);
            ret = cbData;
        }
    }
    release_dc_ptr(dc);
    return ret;
}

/***********************************************************************
 *           NtGdiGetCharWidthW    (win32u.@)
 */
BOOL GreGetCharWidthW( HDC hdc, UINT first, UINT last, WCHAR *chars,
                                ULONG flags, void *buf )
{
    UINT i, count = last;
    BOOL ret;
    PHYSDEV dev;
    DC *dc;

    if (flags & NTGDI_GETCHARWIDTH_INDICES)
    {
        ABC *abc;
        unsigned int i;

        if (!(abc = W32kFontAlloc(count * sizeof(ABC), FALSE)))
            return FALSE;

        if (!GreGetCharABCWidthsW( hdc, first, last, chars,
                                     NTGDI_GETCHARABCWIDTHS_INT | NTGDI_GETCHARABCWIDTHS_INDICES,
                                     abc ))
        {
            W32kFontFree(abc);
            return FALSE;
        }

        for (i = 0; i < count; i++)
            ((INT *)buf)[i] = abc[i].abcA + abc[i].abcB + abc[i].abcC;

        W32kFontFree(abc);
        return TRUE;
    }

    if (!(dc = get_dc_ptr( hdc ))) return FALSE;

    if (!chars) count = last - first + 1;
    dev = GET_DC_PHYSDEV( dc, pGetCharWidth );
    ret = dev->funcs->pGetCharWidth( dev, first, count, chars, buf );

    if (ret)
    {
        if (flags & NTGDI_GETCHARWIDTH_INT)
        {
            INT *buffer = buf;
            /* convert device units to logical */
            for (i = 0; i < count; i++)
                buffer[i] = width_to_LP( dc, buffer[i] );
        }
        else
        {
            float scale = fabs( dc->xformVport2World.eM11 ) / 16.0f;
            for (i = 0; i < count; i++)
                ((float *)buf)[i] = ((int *)buf)[i] * scale;
        }
    }
    release_dc_ptr( dc );
    return ret;
}


/***********************************************************************
 *           get_line_width
 *
 * Scale the underline / strikeout line width.
 */
static inline int get_line_width( DC *dc, int metric_size )
{
    int width = abs( INTERNAL_YWSTODS( dc, metric_size ));
    if (width == 0) width = 1;
    if (metric_size < 0) width = -width;
    return width;
}

static double vector_length( double x, double y )
{
    return sqrt( x * x + y * y );
}

/* a line that runs 270 or 90 degrees from the orientation of its glyphs is a column of them, down or up */
static BOOL is_text_column( const DC *dc, const LOGFONTW *lf, BOOL *up )
{
    LONG angle = (lf->lfEscapement % 3600 - lf->lfOrientation % 3600) % 3600;

    if (angle < 0) angle += 3600;
    *up = angle == 900;
    return dc->attr->graphics_mode == GM_ADVANCED && (angle == 2700 || angle == 900);
}

/* Every glyph of a column is centred across the line and starts a sixteenth of the ascent past the pen, with its
 * top on the way down and its baseline on the way up. The pen moves on by the height of the glyph above the
 * baseline and an eighth of the ascent. deltas gets the way in device units from each glyph to the next one,
 * start the place of the first one. */
/* TODO: character and break extra */
static BOOL layout_text_column( DC *dc, const LOGFONTW *logfont, const TEXTMETRICW *tm, const WCHAR *str,
                                UINT count, UINT flags, UINT align, BOOL up, POINT *deltas, POINT *start,
                                POINT *total )
{
    FMAT2 scale = { 1.0, 0.0, 0.0, 1.0 };
    const double esc = logfont->lfEscapement * M_PI / 1800, orient = logfont->lfOrientation * M_PI / 1800;
    const double esc_x = cos( esc ), esc_y = -sin( esc ), orient_x = cos( orient ), orient_y = -sin( orient );
    const double gap = tm->tmAscent / 16.0;
    double sum = 0, shift = 0, offset, height, middle;
    LOGFONTW lf = *logfont;
    struct gdi_font *font;
    GLYPHMETRICS gm;
    POINT *points;
    INT pen = 0;
    UINT i;

    ASSERT( count != 0 );
    ASSERT( tm->tmAscent >= 0 );

    points = W32kFontAlloc( (count + 2) * sizeof(*points), FALSE );
    if (!points) return FALSE;

    scale.eM11 = vector_length( dc->xformWorld2Vport.eM11 * orient_x + dc->xformWorld2Vport.eM21 * orient_y,
                                dc->xformWorld2Vport.eM12 * orient_x + dc->xformWorld2Vport.eM22 * orient_y );
    scale.eM22 = vector_length( dc->xformWorld2Vport.eM11 * orient_y - dc->xformWorld2Vport.eM21 * orient_x,
                                dc->xformWorld2Vport.eM12 * orient_y - dc->xformWorld2Vport.eM22 * orient_x );
    if (scale.eM11 == 0 || scale.eM22 == 0)
    {
        W32kFontFree( points );
        return FALSE;
    }

    lf.lfEscapement = lf.lfOrientation = 0;
    lf.lfWidth = abs( lf.lfWidth );
    W32kFontLock( &font_lock );
    font = select_font( &lf, scale, FALSE );
    for (i = 0; font && i < count; i++)
    {
        if (get_glyph_outline( font, str[i], GGO_METRICS | ((flags & ETO_GLYPH_INDEX) ? GGO_GLYPH_INDEX : 0),
                               &gm, NULL, 0, NULL, NULL ) == GDI_ERROR)
            memset( &gm, 0, sizeof(gm) );
        height = gm.gmptGlyphOrigin.y / scale.eM22;
        middle = gm.gmCellIncX / scale.eM11 / 2;
        offset = pen + gap + (up ? 0 : height);
        points[i].x = GDI_ROUND( offset * esc_x - middle * orient_x );
        points[i].y = GDI_ROUND( offset * esc_y - middle * orient_y );
        sum += height + 2 * gap;
        pen = GDI_ROUND( sum );
    }
    W32kFontUnlock( &font_lock );
    if (!font)
    {
        W32kFontFree( points );
        return FALSE;
    }
    release_gdi_font( font );

    points[count].x = GDI_ROUND( pen * esc_x );
    points[count].y = GDI_ROUND( pen * esc_y );
    points[count + 1].x = points[count + 1].y = 0;
    switch (align & (TA_TOP | TA_BOTTOM | TA_BASELINE))
    {
    case TA_TOP: shift = tm->tmAscent; break;
    case TA_BOTTOM: shift = -tm->tmDescent; break;
    }
    for (i = 0; i < count; i++)
    {
        points[i].x += GDI_ROUND( -shift * orient_y );
        points[i].y += GDI_ROUND( shift * orient_x );
    }

    lp_to_dp( dc, points, count + 2 );
    total->x = points[count].x - points[count + 1].x;
    total->y = points[count].y - points[count + 1].y;
    start->x = points[0].x - points[count + 1].x;
    start->y = points[0].y - points[count + 1].y;
    for (i = 0; i < count; i++)
    {
        deltas[i].x = points[i + 1].x - points[i].x;
        deltas[i].y = points[i + 1].y - points[i].y;
    }
    W32kFontFree( points );
    return TRUE;
}

/***********************************************************************
 *           NtGdiExtTextOutW    (win32u.@)
 *
 * Draws text using the currently selected font, background color, and text color.
 * 
 * 
 * PARAMS
 *    x,y    [I] coordinates of string
 *    flags  [I]
 *        ETO_GRAYED - undocumented on MSDN
 *        ETO_OPAQUE - use background color for fill the rectangle
 *        ETO_CLIPPED - clipping text to the rectangle
 *        ETO_GLYPH_INDEX - Buffer is of glyph locations in fonts rather
 *                          than encoded characters. Implies ETO_IGNORELANGUAGE
 *        ETO_RTLREADING - Paragraph is basically a right-to-left paragraph.
 *                         Affects BiDi ordering
 *        ETO_IGNORELANGUAGE - Undocumented in MSDN - instructs ExtTextOut not to do BiDi reordering
 *        ETO_PDY - unimplemented
 *        ETO_NUMERICSLATIN - unimplemented always assumed -
 *                            do not translate numbers into locale representations
 *        ETO_NUMERICSLOCAL - unimplemented - Numerals in Arabic/Farsi context should assume local form
 *    lprect [I] dimensions for clipping or/and opaquing
 *    str    [I] text string
 *    count  [I] number of symbols in string
 *    lpDx   [I] optional parameter with distance between drawing characters
 *
 * RETURNS
 *    Success: TRUE
 *    Failure: FALSE
 */
BOOL GreExtTextOutW( HDC hdc, INT x, INT y, UINT flags, const RECT *lprect,
                              const WCHAR *str, UINT count, const INT *lpDx, DWORD cp )
{
    BOOL ret = FALSE;
    UINT align;
    DWORD layout;
    POINT pt;
    TEXTMETRICW tm;
    LOGFONTW lf;
    double cosEsc, sinEsc;
    INT char_extra;
    SIZE sz;
    RECT rc;
    POINT to_top[3];
    POINT *deltas = NULL, width = {0, 0}, column_start = {0, 0};
    BOOL column = FALSE, up, no_path;
    DC * dc = get_dc_ptr( hdc );
    static int quietfixme = 0;

    if (!dc) return FALSE;
    if (count > INT_MAX)
    {
        release_dc_ptr( dc );
        return FALSE;
    }

    align = dc->attr->text_align;
    layout = dc->attr->layout;

    if (quietfixme == 0 && flags & (ETO_NUMERICSLOCAL | ETO_NUMERICSLATIN))
    {
        FIXME("flags ETO_NUMERICSLOCAL | ETO_NUMERICSLATIN unimplemented\n");
        quietfixme = 1;
    }


    if (flags & ETO_RTLREADING) align |= TA_RTLREADING;
    if (layout & LAYOUT_RTL)
    {
        if ((align & TA_CENTER) != TA_CENTER) align ^= TA_RIGHT;
        align ^= TA_RTLREADING;
    }

    TRACE("%p, %d, %d, %08x, %s, %s, %d, %p)\n", hdc, x, y, flags,
          wine_dbgstr_rect(lprect), debugstr_wn(str, count), count, lpDx);
    TRACE("align = %x bkmode = %x mapmode = %x\n", align, dc->attr->background_mode,
          dc->attr->map_mode);

    if(align & TA_UPDATECP)
    {
        pt = dc->attr->cur_pos;
        x = pt.x;
        y = pt.y;
    }

    GreGetTextMetricsW( hdc, &tm, 0 );
    if (!W32kFontGetLogFont( dc->hFont, &lf )) memset( &lf, 0, sizeof(lf) );

    if(!(tm.tmPitchAndFamily & TMPF_VECTOR)) /* Non-scalable fonts shouldn't be rotated */
        lf.lfEscapement = 0;

    /* A bitmap font leaves nothing in a path, the box and the lines of its text included */
    no_path = dc->Dc->PathOpen && !(tm.tmPitchAndFamily & TMPF_VECTOR);

    if ((dc->attr->graphics_mode == GM_COMPATIBLE) &&
        (dc->vport2WorldValid && dc->xformWorld2Vport.eM11 * dc->xformWorld2Vport.eM22 < 0))
    {
        lf.lfEscapement = -lf.lfEscapement;
    }

    if(lf.lfEscapement != 0)
    {
        cosEsc = cos(lf.lfEscapement * M_PI / 1800);
        sinEsc = sin(lf.lfEscapement * M_PI / 1800);
    }
    else
    {
        cosEsc = 1;
        sinEsc = 0;
    }

    if (lprect && (flags & (ETO_OPAQUE | ETO_CLIPPED)))
    {
        rc = *lprect;
        lp_to_dp(dc, (POINT*)&rc, 2);
        order_rect( &rc );
        if (flags & ETO_OPAQUE)
            W32kFontTextBackground( dc, &rc );
    }
    else flags &= ~ETO_CLIPPED;

    if(count == 0)
    {
        ret = TRUE;
        goto done;
    }

    pt.x = x;
    pt.y = y;
    lp_to_dp(dc, &pt, 1);
    x = pt.x;
    y = pt.y;

    char_extra = dc->attr->char_extra;
    if (char_extra && lpDx && W32kDcGetDeviceCaps( dc->Dc, TECHNOLOGY ) == DT_RASPRINTER)
        char_extra = 0; /* Printer drivers don't add char_extra if lpDx is supplied */

    if (!lpDx && (tm.tmPitchAndFamily & TMPF_VECTOR) && is_text_column( dc, &lf, &up ))
    {
        deltas = W32kFontAlloc( count * sizeof(*deltas), FALSE );
        if (!deltas || !layout_text_column( dc, &lf, &tm, str, count, flags, align, up, deltas, &column_start,
                                              &width ))
        {
            W32kFontFree( deltas );
            release_dc_ptr( dc );
            return FALSE;
        }
        column = TRUE;
        flags |= ETO_PDY;
    }
    else if(char_extra || dc->breakExtra || lpDx || lf.lfEscapement != 0)
    {
        UINT i;
        POINT total = {0, 0}, desired[2];

        deltas = W32kFontAlloc(count * sizeof(*deltas), FALSE);
        if (!deltas)
        {
            release_dc_ptr( dc );
            return FALSE;
        }
        if (lpDx)
        {
            if (flags & ETO_PDY)
            {
                for (i = 0; i < count; i++)
                {
                    deltas[i].x = lpDx[i * 2] + char_extra;
                    deltas[i].y = -lpDx[i * 2 + 1];
                }
            }
            else
            {
                for (i = 0; i < count; i++)
                {
                    deltas[i].x = lpDx[i] + char_extra;
                    deltas[i].y = 0;
                }
            }
        }
        else
        {
            INT *dx = W32kFontAlloc(count * sizeof(*dx), FALSE);

            if (!dx)
            {
                W32kFontFree(deltas);
                release_dc_ptr( dc );
                return FALSE;
            }
            GreGetTextExtentExW( hdc, str, count, -1, NULL, dx, &sz, !!(flags & ETO_GLYPH_INDEX) );

            deltas[0].x = dx[0];
            deltas[0].y = 0;
            for (i = 1; i < count; i++)
            {
                deltas[i].x = dx[i] - dx[i - 1];
                deltas[i].y = 0;
            }
            W32kFontFree(dx);
        }

        for(i = 0; i < count; i++)
        {
            total.x += deltas[i].x;
            total.y += deltas[i].y;

            desired[0].x = desired[0].y = 0;

            desired[1].x =  cosEsc * total.x + sinEsc * total.y;
            desired[1].y = -sinEsc * total.x + cosEsc * total.y;

            lp_to_dp(dc, desired, 2);
            desired[1].x -= desired[0].x;
            desired[1].y -= desired[0].y;

            if (dc->attr->graphics_mode == GM_COMPATIBLE)
            {
                if (dc->vport2WorldValid && dc->xformWorld2Vport.eM11 < 0)
                    desired[1].x = -desired[1].x;
                if (dc->vport2WorldValid && dc->xformWorld2Vport.eM22 < 0)
                    desired[1].y = -desired[1].y;
            }

            deltas[i].x = desired[1].x - width.x;
            deltas[i].y = desired[1].y - width.y;

            width = desired[1];
        }
        flags |= ETO_PDY;
    }
    else
    {
        POINT desired[2];

        GreGetTextExtentExW( hdc, str, count, 0, NULL, NULL, &sz, !!(flags & ETO_GLYPH_INDEX) );
        desired[0].x = desired[0].y = 0;
        desired[1].x = sz.cx;
        desired[1].y = 0;
        lp_to_dp(dc, desired, 2);
        desired[1].x -= desired[0].x;
        desired[1].y -= desired[0].y;

        if (dc->attr->graphics_mode == GM_COMPATIBLE)
        {
            if (dc->vport2WorldValid && dc->xformWorld2Vport.eM11 < 0)
                desired[1].x = -desired[1].x;
            if (dc->vport2WorldValid && dc->xformWorld2Vport.eM22 < 0)
                desired[1].y = -desired[1].y;
        }
        width = desired[1];
    }

    to_top[0].x = to_top[0].y = 0;
    to_top[1].x = GDI_ROUND( tm.tmAscent * sinEsc );
    to_top[1].y = GDI_ROUND( tm.tmAscent * cosEsc );
    to_top[2].x = GDI_ROUND( tm.tmDescent * sinEsc );
    to_top[2].y = GDI_ROUND( tm.tmDescent * cosEsc );
    lp_to_dp( dc, to_top, 3 );
    tm.tmAscent = abs(INTERNAL_YWSTODS(dc, tm.tmAscent));
    tm.tmDescent = abs(INTERNAL_YWSTODS(dc, tm.tmDescent));
    switch( align & (TA_LEFT | TA_RIGHT | TA_CENTER) )
    {
    case TA_LEFT:
        if (align & TA_UPDATECP)
        {
            pt.x = x + width.x;
            pt.y = y + width.y;
            dp_to_lp(dc, &pt, 1);
            dc->attr->cur_pos = pt;
        }
        break;

    case TA_CENTER:
        x -= width.x / 2;
        y -= width.y / 2;
        break;

    case TA_RIGHT:
        x -= width.x;
        y -= width.y;
        if (align & TA_UPDATECP)
        {
            pt.x = x;
            pt.y = y;
            dp_to_lp(dc, &pt, 1);
            dc->attr->cur_pos = pt;
        }
        break;
    }

    if (column)
    {
        x += column_start.x;
        y += column_start.y;
    }
    else if (dc->attr->graphics_mode == GM_ADVANCED)
    {
        /* the axes turn and mirror the text together with its place */
        switch( align & (TA_TOP | TA_BOTTOM | TA_BASELINE) )
        {
        case TA_TOP:
            x += to_top[1].x - to_top[0].x;
            y += to_top[1].y - to_top[0].y;
            break;

        case TA_BOTTOM:
            x -= to_top[2].x - to_top[0].x;
            y -= to_top[2].y - to_top[0].y;
            break;
        }
    }
    else switch( align & (TA_TOP | TA_BOTTOM | TA_BASELINE) )
    {
    case TA_TOP:
        y += tm.tmAscent * cosEsc;
        x += tm.tmAscent * sinEsc;
        break;

    case TA_BOTTOM:
        y -= tm.tmDescent * cosEsc;
        x -= tm.tmDescent * sinEsc;
        break;

    case TA_BASELINE:
        break;
    }

    if (dc->attr->background_mode != TRANSPARENT)
    {
        if(!((flags & ETO_CLIPPED) && (flags & ETO_OPAQUE)))
        {
            if(!(flags & ETO_OPAQUE) || !lprect ||
               x < rc.left || x + width.x >= rc.right ||
               y - tm.tmAscent < rc.top || y + tm.tmDescent >= rc.bottom)
            {
                RECT text_box;
                text_box.left = x;
                text_box.right = x + width.x;
                text_box.top = y - tm.tmAscent;
                text_box.bottom = y + tm.tmDescent;
                if (dc->attr->graphics_mode == GM_ADVANCED && !column)
                {
                    POINT up = { to_top[0].x - to_top[1].x, to_top[0].y - to_top[1].y };
                    POINT down = { to_top[2].x - to_top[0].x, to_top[2].y - to_top[0].y };

                    /* FIXME: the box of text at an angle that is not a multiple of 90 degrees is filled upright */
                    text_box.left = x + min( up.x, down.x ) + min( width.x, 0 );
                    text_box.right = x + max( up.x, down.x ) + max( width.x, 0 );
                    text_box.top = y + min( up.y, down.y ) + min( width.y, 0 );
                    text_box.bottom = y + max( up.y, down.y ) + max( width.y, 0 );
                }

                if (flags & ETO_CLIPPED) intersect_rect( &text_box, &text_box, &rc );
                if (!IsRectEmpty( &text_box ) && !no_path)
                    W32kFontTextBackground( dc, &text_box );
            }
        }
    }

    ret = W32kFontTextGlyphs( dc, x, y, (flags & ~ETO_OPAQUE), &rc, str, count, (INT*)deltas );

done:
    W32kFontFree(deltas);

    if (ret && (lf.lfUnderline || lf.lfStrikeOut))
    {
        int underlinePos, strikeoutPos;
        int underlineWidth, strikeoutWidth;
        UINT size = GreGetOutlineTextMetricsInternalW( hdc, 0, NULL, 0 );
        OUTLINETEXTMETRICW* otm = NULL;
        POINT pts[5];

        if (size) otm = W32kFontAlloc(size, FALSE);
        if(!otm)
        {
            underlinePos = 0;
            underlineWidth = tm.tmAscent / 20 + 1;
            strikeoutPos = tm.tmAscent / 2;
            strikeoutWidth = underlineWidth;
        }
        else
        {
            GreGetOutlineTextMetricsInternalW( hdc, size, otm, 0 );
            underlinePos = abs( INTERNAL_YWSTODS( dc, otm->otmsUnderscorePosition ));
            if (otm->otmsUnderscorePosition < 0) underlinePos = -underlinePos;
            underlineWidth = get_line_width( dc, otm->otmsUnderscoreSize );
            strikeoutPos = abs( INTERNAL_YWSTODS( dc, otm->otmsStrikeoutPosition ));
            if (otm->otmsStrikeoutPosition < 0) strikeoutPos = -strikeoutPos;
            strikeoutWidth = get_line_width( dc, otm->otmsStrikeoutSize );
            W32kFontFree(otm);
        }


        if (lf.lfUnderline && !no_path)
        {
            pts[0].x = x - (underlinePos + underlineWidth / 2) * sinEsc;
            pts[0].y = y - (underlinePos + underlineWidth / 2) * cosEsc;
            pts[1].x = x + width.x - (underlinePos + underlineWidth / 2) * sinEsc;
            pts[1].y = y + width.y - (underlinePos + underlineWidth / 2) * cosEsc;
            pts[2].x = pts[1].x + underlineWidth * sinEsc;
            pts[2].y = pts[1].y + underlineWidth * cosEsc;
            pts[3].x = pts[0].x + underlineWidth * sinEsc;
            pts[3].y = pts[0].y + underlineWidth * cosEsc;
            pts[4].x = pts[0].x;
            pts[4].y = pts[0].y;
            W32kFontTextLine( dc, pts, 4 );
        }

        if (lf.lfStrikeOut && !no_path)
        {
            pts[0].x = x - (strikeoutPos + strikeoutWidth / 2) * sinEsc;
            pts[0].y = y - (strikeoutPos + strikeoutWidth / 2) * cosEsc;
            pts[1].x = x + width.x - (strikeoutPos + strikeoutWidth / 2) * sinEsc;
            pts[1].y = y + width.y - (strikeoutPos + strikeoutWidth / 2) * cosEsc;
            pts[2].x = pts[1].x + strikeoutWidth * sinEsc;
            pts[2].y = pts[1].y + strikeoutWidth * cosEsc;
            pts[3].x = pts[0].x + strikeoutWidth * sinEsc;
            pts[3].y = pts[0].y + strikeoutWidth * cosEsc;
            pts[4].x = pts[0].x;
            pts[4].y = pts[0].y;
            W32kFontTextLine( dc, pts, 4 );
        }

    }

    release_dc_ptr( dc );

    return ret;
}


/******************************************************************************
 *           NtGdiGetCharABCWidthsW    (win32u.@)
 *
 * Retrieves widths of characters in range.
 *
 * PARAMS
 *    hdc       [I] Handle of device context
 *    firstChar [I] First character in range to query
 *    lastChar  [I] Last character in range to query
 *    abc       [O] Address of character-width structure
 *
 * NOTES
 *    Only works with TrueType fonts
 */
BOOL GreGetCharABCWidthsW( HDC hdc, UINT first, UINT last, WCHAR *chars,
                                    ULONG flags, void *buffer )
{
    DC *dc = get_dc_ptr(hdc);
    PHYSDEV dev;
    unsigned int i, count = last;
    BOOL ret;

    if (!dc) return FALSE;

    if (!buffer)
    {
        release_dc_ptr( dc );
        return FALSE;
    }

    if (flags & NTGDI_GETCHARABCWIDTHS_INDICES)
    {
        dev = GET_DC_PHYSDEV( dc, pGetCharABCWidthsI );
        ret = dev->funcs->pGetCharABCWidthsI( dev, first, count, chars, buffer );
    }
    else
    {
        if (!chars) count = last - first + 1;
        dev = GET_DC_PHYSDEV( dc, pGetCharABCWidths );
        ret = dev->funcs->pGetCharABCWidths( dev, first, count, chars, buffer );
    }

    if (ret)
    {
        ABC *abc = buffer;
        if (flags & NTGDI_GETCHARABCWIDTHS_INT)
        {
            /* convert device units to logical */
            for (i = 0; i < count; i++)
            {
                abc[i].abcA = width_to_LP( dc, abc[i].abcA );
                abc[i].abcB = width_to_LP( dc, abc[i].abcB );
                abc[i].abcC = width_to_LP( dc, abc[i].abcC );
            }
        }
        else
        {
            /* convert device units to logical */
            FLOAT scale = fabs( dc->xformVport2World.eM11 );
            ABCFLOAT *abcf = buffer;

            for (i = 0; i < count; i++)
            {
                abcf[i].abcfA = abc[i].abcA * scale;
                abcf[i].abcfB = abc[i].abcB * scale;
                abcf[i].abcfC = abc[i].abcC * scale;
            }
        }
    }

    release_dc_ptr( dc );
    return ret;
}


/***********************************************************************
 *           NtGdiGetGlyphOutline    (win32u.@)
 */
DWORD GreGetGlyphOutline( HDC hdc, UINT ch, UINT format, GLYPHMETRICS *metrics,
                                   DWORD size, void *buffer, const MAT2 *mat2,
                                   BOOL ignore_rotation )
{
    DC *dc;
    DWORD ret;
    PHYSDEV dev;

    TRACE( "(%p, %04x, %04x, %p, %d, %p, %p)\n", hdc, ch, format, metrics, size, buffer, mat2 );

    if (!mat2) return GDI_ERROR;

    dc = get_dc_ptr(hdc);
    if(!dc) return GDI_ERROR;

    dev = GET_DC_PHYSDEV( dc, pGetGlyphOutline );
    ret = dev->funcs->pGetGlyphOutline( dev, ch & 0xffff, format, metrics, size, buffer, mat2 );
    release_dc_ptr( dc );
    return ret;
}


/*************************************************************************
 *             NtGdiGetKerningPairs   (win32u.@)
 */
DWORD GreGetKerningPairs( HDC hdc, DWORD count, KERNINGPAIR *kern_pair )
{
    DC *dc;
    DWORD ret;
    PHYSDEV dev;

    TRACE( "(%p,%d,%p)\n", hdc, count, kern_pair );

    if (!count && kern_pair)
    {
        RtlSetLastWin32Error( ERROR_INVALID_PARAMETER );
        return 0;
    }

    dc = get_dc_ptr( hdc );
    if (!dc) return 0;

    dev = GET_DC_PHYSDEV( dc, pGetKerningPairs );
    ret = dev->funcs->pGetKerningPairs( dev, count, kern_pair );
    release_dc_ptr( dc );
    return ret;
}

/*************************************************************************
 *           NtGdiGetFontData    (win32u.@)
 *
 * Retrieve data for TrueType font.
 *
 * RETURNS
 *
 * success: Number of bytes returned
 * failure: GDI_ERROR
 *
 * NOTES
 *
 * Calls RtlSetLastWin32Error()
 *
 */
DWORD GreGetFontData( HDC hdc, DWORD table, DWORD offset, void *buffer, DWORD length )
{
    DC *dc = get_dc_ptr(hdc);
    PHYSDEV dev;
    DWORD ret;

    if(!dc) return GDI_ERROR;

    dev = GET_DC_PHYSDEV( dc, pGetFontData );
    ret = dev->funcs->pGetFontData( dev, table, offset, buffer, length );
    release_dc_ptr( dc );
    return ret;
}

/* The number of glyphs of the selected font: 'maxp' of an outline font, one per character of a bitmap font */
DWORD GreGetFontGlyphCount( HDC hdc )
{
    TEXTMETRICW tm;
    BYTE count[2];

    if (GreGetFontData( hdc, MS_MAKE_TAG('m','a','x','p'), 4, count, sizeof(count) ) == sizeof(count))
        return (count[0] << 8) | count[1];
    if (!GreGetTextMetricsW( hdc, &tm, 0 ) || tm.tmLastChar < tm.tmFirstChar) return GDI_ERROR;
    return tm.tmLastChar - tm.tmFirstChar + 1;
}

/*************************************************************************
 *           NtGdiGetGlyphIndicesW    (win32u.@)
 */
DWORD GreGetGlyphIndicesW( HDC hdc, const WCHAR *str, INT count,
                                    WORD *indices, DWORD flags )
{
    DC *dc = get_dc_ptr_quiet(hdc);
    PHYSDEV dev;
    DWORD ret;

    TRACE( "(%p, %s, %d, %p, 0x%x)\n", hdc, debugstr_wn(str, count), count, indices, flags );

    if(!dc) return GDI_ERROR;

    dev = GET_DC_PHYSDEV( dc, pGetGlyphIndices );
    ret = dev->funcs->pGetGlyphIndices( dev, str, count, indices, flags );
    release_dc_ptr( dc );
    return ret;
}

/***********************************************************************
 *								       *
 *           Font Resource API					       *
 *								       *
 ***********************************************************************/


static int add_system_font_resource( const WCHAR *file, DWORD flags )
{
    WCHAR path[MAX_PATH];
    int ret;

    /* try in %WINDIR%/fonts, needed for Fotobuch Designer */
    get_fonts_win_dir_path( file, path );
    W32kFontLock( &font_lock );
    if ((ret = font_funcs->add_font( path, flags ))) forget_realized_fonts();
    W32kFontUnlock( &font_lock );
    /* try in datadir/fonts (or builddir/fonts), needed for Magic the Gathering Online */
    if (!ret)
    {
        get_fonts_data_dir_path( file, path );
        W32kFontLock( &font_lock );
        if ((ret = font_funcs->add_font( path, flags ))) forget_realized_fonts();
        W32kFontUnlock( &font_lock );
    }
    return ret;
}

static BOOL remove_system_font_resource( LPCWSTR file, DWORD flags )
{
    WCHAR path[MAX_PATH];
    int ret;

    get_fonts_win_dir_path( file, path );
    if (!(ret = remove_font( path, flags )))
    {
        get_fonts_data_dir_path( file, path );
        ret = remove_font( path, flags );
    }
    return ret;
}

static int add_font_resource( LPCWSTR file, DWORD flags )
{
    int ret = 0;

    if (*file == '\\')
    {
        DWORD addfont_flags = ADDFONT_ALLOW_BITMAP | ADDFONT_ADD_RESOURCE;

        if (!(flags & FR_PRIVATE)) addfont_flags |= ADDFONT_ADD_TO_CACHE;
        if (flags & FR_NOT_ENUM) addfont_flags |= ADDFONT_NOT_ENUM;
        W32kFontLock( &font_lock );
        if ((ret = font_funcs->add_font( file, addfont_flags ))) forget_realized_fonts();
        W32kFontUnlock( &font_lock );
    }
    else if (!wcschr( file, '\\' ))
        ret = add_system_font_resource( file, ADDFONT_ALLOW_BITMAP | ADDFONT_ADD_RESOURCE );

    return ret;
}

static BOOL remove_font_resource( LPCWSTR file, DWORD flags )
{
    BOOL ret = FALSE;

    if (*file == '\\')
    {
        DWORD addfont_flags = ADDFONT_ALLOW_BITMAP | ADDFONT_ADD_RESOURCE;

        if (!(flags & FR_PRIVATE)) addfont_flags |= ADDFONT_ADD_TO_CACHE;
        ret = remove_font( file, addfont_flags );
    }
    else if (!wcschr( file, '\\' ))
        ret = remove_system_font_resource( file, ADDFONT_ALLOW_BITMAP | ADDFONT_ADD_RESOURCE );

    return ret;
}

static void load_system_bitmap_fonts(void)
{
    static const char * const fonts[] = { "FONTS.FON", "OEMFONT.FON", "FIXEDFON.FON" };
    static const WCHAR * const default_fonts[] = { L"vgasys.fon", L"vgaoem.fon", L"vgafix.fon" };
    static const WCHAR gre_initialize_keyW[] =
        L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion\\GRE_Initialize";
    char value_buffer[offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + MAX_PATH * sizeof(WCHAR)];
    KEY_VALUE_PARTIAL_INFORMATION *info = (void *)value_buffer;
    HKEY hkey;
    DWORD i;

    C_ASSERT( ARRAY_SIZE(fonts) == ARRAY_SIZE(default_fonts) );
    hkey = reg_open_key( NULL, gre_initialize_keyW, sizeof(gre_initialize_keyW) - sizeof(WCHAR) );
    for (i = 0; i < ARRAY_SIZE(fonts); i++)
    {
        if (hkey && query_reg_ascii_value( hkey, fonts[i], info, sizeof(value_buffer) ) && info->Type == REG_SZ)
            add_system_font_resource( (const WCHAR *)info->Data, ADDFONT_ALLOW_BITMAP );
        else
            add_system_font_resource( default_fonts[i], ADDFONT_ALLOW_BITMAP );
    }
    if (hkey) NtClose( hkey );
}

static void load_directory_fonts( WCHAR *path, UINT flags )
{
    IO_STATUS_BLOCK io = {{0}};
    OBJECT_ATTRIBUTES attr;
    UNICODE_STRING nt_name;
    HANDLE handle;
    char buf[8192];
    size_t len;

    len = lstrlenW( path );
    while (len && path[len - 1] == '\\') len--;

    nt_name.Buffer = path;
    nt_name.MaximumLength = nt_name.Length = len * sizeof(WCHAR);

    attr.Length = sizeof(attr);
    attr.RootDirectory = 0;
    attr.Attributes = OBJ_CASE_INSENSITIVE;
    attr.ObjectName = &nt_name;
    attr.SecurityDescriptor = NULL;
    attr.SecurityQualityOfService = NULL;

    if (NtOpenFile( &handle, GENERIC_READ | SYNCHRONIZE, &attr, &io,
                    FILE_SHARE_READ | FILE_SHARE_WRITE,
                    FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT ))
        return;

    path[len++] = '\\';

    while (!NtQueryDirectoryFile( handle, 0, NULL, NULL, &io, buf, sizeof(buf),
                                  FileBothDirectoryInformation, FALSE, NULL, FALSE ) &&
           io.Information)
    {
        FILE_BOTH_DIR_INFORMATION *info = (FILE_BOTH_DIR_INFORMATION *)buf;
        for (;;)
        {
            if (!(info->FileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            {
                memcpy( path + len, info->FileName, info->FileNameLength );
                path[len + info->FileNameLength / sizeof(WCHAR)] = 0;
                font_funcs->add_font( path, flags );
            }
            if (!info->NextEntryOffset) break;
            info = (FILE_BOTH_DIR_INFORMATION *)((char *)info + info->NextEntryOffset);
        }
    }

    NtClose( handle );
}

static void load_file_system_fonts(void)
{
    char value_buffer[offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + 1024 * sizeof(WCHAR)];
    KEY_VALUE_PARTIAL_INFORMATION *info = (void *)value_buffer;
    WCHAR *ptr, *next, *dir, path[MAX_PATH];

    /* Windows directory */
    get_fonts_win_dir_path( NULL, path );
    load_directory_fonts( path, ADDFONT_ALLOW_BITMAP );

    /* Wine data directory */
    get_fonts_data_dir_path( NULL, path );
    load_directory_fonts( path, ADDFONT_EXTERNAL_FONT );

    /* custom paths */
    /* @@ Wine registry key: HKCU\Software\Wine\Fonts */
    if (query_reg_ascii_value( wine_fonts_key, "Path", info, sizeof(value_buffer) ) &&
        info->Type == REG_SZ)
    {
        for (ptr = (WCHAR *)info->Data; ptr; ptr = next)
        {
            if ((next = wcschr( ptr, ';' ))) *next++ = 0;
            if (next && next - ptr < 2) continue;
            dir = get_nt_path( ptr );
            load_directory_fonts( dir, ADDFONT_EXTERNAL_FONT );
            W32kFontFree(dir);
        }
    }
}

struct external_key
{
    struct list entry;
    WCHAR       value[LF_FULLFACESIZE + 12];
};

static void load_registry_fonts(void)
{
    char value_buffer[offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + MAX_PATH * sizeof(WCHAR)];
    KEY_VALUE_PARTIAL_INFORMATION *info = (void *)value_buffer;
    KEY_VALUE_FULL_INFORMATION *enum_info = (KEY_VALUE_FULL_INFORMATION *)value_buffer;
    WCHAR value[LF_FULLFACESIZE + 12], *tmp, *path;
    DWORD i = 0, dlen;
    HKEY hkey;

    static const WCHAR dot_fonW[] = {'.','f','o','n',0};

    /* Look under HKLM\Software\Microsoft\Windows[ NT]\CurrentVersion\Fonts
       for any fonts not installed in %WINDOWSDIR%\Fonts.  They will have their
       full path as the entry.  Also look for any .fon fonts, since ReadFontDir
       will skip these. */
    if (FALSE)
        hkey = reg_open_key( NULL, fonts_win9x_config_keyW, sizeof(fonts_win9x_config_keyW) );
    else
        hkey = reg_open_key( NULL, fonts_winnt_config_keyW, sizeof(fonts_winnt_config_keyW) );
    if (!hkey) return;

    while (reg_enum_value( hkey, i++, enum_info, sizeof(value_buffer), value, sizeof(value) ))
    {
        if (enum_info->Type != REG_SZ) continue;
        if ((tmp = wcsrchr( value, ' ' )) && !facename_compare( tmp, true_type_suffixW, -1 )) *tmp = 0;
        if (find_face_from_full_name( value )) continue;
        if (tmp && !*tmp) *tmp = ' ';

        if (!(dlen = query_reg_value( hkey, value, info, sizeof(value_buffer) )) ||
            info->Type != REG_SZ)
        {
            WARN( "Unable to get face path %s\n", debugstr_w(value) );
            continue;
        }

        path = get_nt_path( (WCHAR *)info->Data );
        dlen = wcslen( path );
        if (*path == '\\')
            add_font_resource( path, ADDFONT_ALLOW_BITMAP );
        else if (dlen >= 5 && !wcsicmp( path + dlen - 4, dot_fonW ))
            add_system_font_resource( path, ADDFONT_ALLOW_BITMAP );
        W32kFontFree(path);
    }
    NtClose( hkey );
}

static struct gdi_font_face *find_face_of_file( const WCHAR *file, UINT index )
{
    struct gdi_font_family *family;
    struct gdi_font_face *face;

    WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
    {
        LIST_FOR_EACH_ENTRY( face, &family->faces, struct gdi_font_face, entry )
        {
            if (face->face_index == index && face->file && !wcsicmp( face->file, file )) return face;
        }
    }
    return NULL;
}

/* DirectWrite and the font folder take the installed fonts from this list */
/* TODO: list the bitmap fonts with their sizes */
static void store_registry_fonts(void)
{
    char value_buffer[offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + MAX_PATH * sizeof(WCHAR)];
    WCHAR dir[MAX_PATH], value[LF_FULLFACESIZE * 2];
    struct gdi_font_family *family;
    struct gdi_font_face *face, *next;
    const WCHAR *file;
    size_t dir_len, len;
    UINT index;
    HKEY hkey;

    hkey = reg_create_key( NULL, fonts_winnt_config_keyW, sizeof(fonts_winnt_config_keyW), 0, NULL );
    if (!hkey) return;

    get_fonts_win_dir_path( NULL, dir );
    dir_len = lstrlenW( dir );
    WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
    {
        LIST_FOR_EACH_ENTRY( face, &family->faces, struct gdi_font_face, entry )
        {
            if (!face->scalable || face->face_index || !face->file) continue;
            if (_wcsnicmp( face->file, dir, dir_len )) continue;
            file = face->file + dir_len;

            len = lstrlenW( face->full_name );
            if (len + ARRAY_SIZE(true_type_suffixW) > ARRAY_SIZE(value)) continue;
            memcpy( value, face->full_name, (len + 1) * sizeof(WCHAR) );
            for (index = 1; (next = find_face_of_file( face->file, index )); index++)
            {
                size_t next_len = lstrlenW( next->full_name );

                if (len + 3 + next_len + ARRAY_SIZE(true_type_suffixW) > ARRAY_SIZE(value)) break;
                memcpy( value + len, L" & ", 3 * sizeof(WCHAR) );
                memcpy( value + len + 3, next->full_name, (next_len + 1) * sizeof(WCHAR) );
                len += 3 + next_len;
            }
            ASSERT( len + ARRAY_SIZE(true_type_suffixW) <= ARRAY_SIZE(value) );
            memcpy( value + len, true_type_suffixW, sizeof(true_type_suffixW) );

            if (!query_reg_value( hkey, value, (KEY_VALUE_PARTIAL_INFORMATION *)value_buffer, sizeof(value_buffer) ))
                set_reg_value( hkey, value, REG_SZ, file, (lstrlenW( file ) + 1) * sizeof(WCHAR) );
        }
    }
    NtClose( hkey );
}

UINT font_init(void)
{
    UINT dpi = init_font_options();

    update_codepage( dpi );
    load_system_bitmap_fonts();
    load_file_system_fonts();
    load_registry_fonts();
    store_registry_fonts();
    reorder_font_list();
    load_gdi_font_subst();
    load_system_links();
    dump_gdi_font_list();
    dump_gdi_font_subst();
    return dpi;
}

#pragma pack(push,1)
struct fontdir
{
    WORD   num_of_resources;
    WORD   res_id;
    WORD   dfVersion;
    DWORD  dfSize;
    CHAR   dfCopyright[60];
    WORD   dfType;
    WORD   dfPoints;
    WORD   dfVertRes;
    WORD   dfHorizRes;
    WORD   dfAscent;
    WORD   dfInternalLeading;
    WORD   dfExternalLeading;
    BYTE   dfItalic;
    BYTE   dfUnderline;
    BYTE   dfStrikeOut;
    WORD   dfWeight;
    BYTE   dfCharSet;
    WORD   dfPixWidth;
    WORD   dfPixHeight;
    BYTE   dfPitchAndFamily;
    WORD   dfAvgWidth;
    WORD   dfMaxWidth;
    BYTE   dfFirstChar;
    BYTE   dfLastChar;
    BYTE   dfDefaultChar;
    BYTE   dfBreakChar;
    WORD   dfWidthBytes;
    DWORD  dfDevice;
    DWORD  dfFace;
    DWORD  dfReserved;
    CHAR   szDeviceName;
    CHAR   szFaceName[0x85];
};
C_ASSERT( sizeof(struct fontdir) == 251 );
#pragma pack(pop)

/*************************************************************************
 *             NtGdiMakeFontDir   (win32u.@)
 */
ULONG GreMakeFontDir( DWORD embed, BYTE *buffer, UINT size, const WCHAR *path, UINT len )
{
    UINT pos = 0;
    struct gdi_font *font;
    struct fontdir fontdir =
    {
        .num_of_resources = 1,
        .dfVersion        = 0x200,
        .dfSize           = offsetof( struct fontdir, szFaceName[LF_FACESIZE - 1] ),
        .dfCopyright      = "LiberNT fontdir",
        .dfType           = 0x4003 | (embed ? 0x80 : 0),
        .dfVertRes        = 72,
        .dfHorizRes       = 72,
        .dfFace           = offsetof( struct fontdir, szFaceName ),
    };

    if (size < sizeof(fontdir)) return 0;
    if (len <= sizeof(WCHAR)) return 0;
    if (path[len / sizeof(WCHAR) - 1]) return 0;
    if (wcslen( path ) != len / sizeof(WCHAR) - 1) return 0;
    if (!font_funcs) return 0;

    W32kFontLock( &font_lock );
    font = alloc_gdi_font( path, NULL, 0, NULL );
    if (font)
    {
        font->lf.lfHeight = 100;
        if (font_funcs->load_font( font ) && font_funcs->set_outline_text_metrics( font ) &&
            (font->otm.otmTextMetrics.tmPitchAndFamily & TMPF_TRUETYPE))
        {
            fontdir.dfPoints          = font->otm.otmEMSquare;
            fontdir.dfAscent          = font->otm.otmTextMetrics.tmAscent;
            fontdir.dfInternalLeading = font->otm.otmTextMetrics.tmInternalLeading;
            fontdir.dfExternalLeading = font->otm.otmTextMetrics.tmExternalLeading;
            fontdir.dfItalic          = font->otm.otmTextMetrics.tmItalic;
            fontdir.dfUnderline       = font->otm.otmTextMetrics.tmUnderlined;
            fontdir.dfStrikeOut       = font->otm.otmTextMetrics.tmStruckOut;
            fontdir.dfWeight          = font->otm.otmTextMetrics.tmWeight;
            fontdir.dfCharSet         = font->otm.otmTextMetrics.tmCharSet;
            fontdir.dfPixHeight       = font->otm.otmTextMetrics.tmHeight;
            fontdir.dfPitchAndFamily  = font->otm.otmTextMetrics.tmPitchAndFamily;
            fontdir.dfAvgWidth        = font->otm.otmTextMetrics.tmAveCharWidth;
            fontdir.dfMaxWidth        = font->otm.otmTextMetrics.tmMaxCharWidth;
            fontdir.dfFirstChar       = font->otm.otmTextMetrics.tmFirstChar;
            fontdir.dfLastChar        = font->otm.otmTextMetrics.tmLastChar;
            fontdir.dfDefaultChar     = font->otm.otmTextMetrics.tmDefaultChar;
            fontdir.dfBreakChar       = font->otm.otmTextMetrics.tmBreakChar;
            pos += win32u_wctomb( &ansi_cp, fontdir.szFaceName + pos, LF_FACESIZE,
                                  (WCHAR *)font->otm.otmpFamilyName, wcslen( (WCHAR *)font->otm.otmpFamilyName ) + 1 );
            pos += win32u_wctomb( &ansi_cp, fontdir.szFaceName + pos, LF_FACESIZE,
                                  (WCHAR *)font->otm.otmpFaceName, wcslen( (WCHAR *)font->otm.otmpFaceName ) + 1 );
            pos += win32u_wctomb( &ansi_cp, fontdir.szFaceName + pos, LF_FACESIZE,
                                  (WCHAR *)font->otm.otmpStyleName, wcslen( (WCHAR *)font->otm.otmpStyleName ) + 1 );
            memcpy( buffer, &fontdir, sizeof(fontdir) );
            pos += fontdir.dfFace;
        }
        free_gdi_font( font );
    }
    W32kFontUnlock( &font_lock );
    return pos;
}

/***********************************************************************
 *           NtGdiAddFontResourceW    (win32u.@)
 */
typedef struct _W32K_FONT_COOKIE_SESSION
{
    volatile LONG public_font_cookie;
} W32K_FONT_COOKIE_SESSION;

W32K_DEFINE_SESSION_PART(W32kFontCookieSession, W32K_FONT_COOKIE_SESSION, NULL);

#define W32kFontCookieSessionOf() W32K_FULL_SESSION(W32kFontCookieSession, W32K_FONT_COOKIE_SESSION)
#define public_font_cookie (W32kFontCookieSessionOf()->public_font_cookie)

INT GreAddFontResourceW( const WCHAR *str, ULONG size, ULONG files, DWORD flags,
                                  DWORD tid, void *dv )
{
    INT ret;

    if (!font_funcs) return 1;
    ret = add_font_resource( str, flags );
    if (ret && !(flags & FR_PRIVATE)) InterlockedIncrement( &public_font_cookie );
    return ret;
}

void GrePublicFontsChanged(void)
{
    InterlockedIncrement( &public_font_cookie );
}

UINT GreGetPublicFontTableChangeCookie(void)
{
    return (UINT)ReadAcquire( &public_font_cookie );
}

BOOL GreAnyLinkedFonts(void)
{
    BOOL ret;

    W32kFontLock( &font_lock );
    ret = !list_empty( &font_links );
    W32kFontUnlock( &font_lock );
    return ret;
}

HANDLE GreAddFontMemResourceEx( void *ptr, DWORD size, void *dv, ULONG dv_size, DWORD *count )
{
    ULONG memory_id;
    INT num_fonts;

    *count = 0;
    if (!font_funcs) return NULL;
    W32kFontLock( &font_lock );
    num_fonts = W32kUmfdAddMemoryFont( ptr, size, ADDFONT_ALLOW_BITMAP | ADDFONT_ADD_RESOURCE, &memory_id );
    if (num_fonts) forget_realized_fonts();
    W32kFontUnlock( &font_lock );
    if (!num_fonts) return NULL;
    *count = num_fonts;
    return (HANDLE)(ULONG_PTR)memory_id;
}

static int remove_memory_font_faces( ULONG memory_id )
{
    struct gdi_font_family *family, *family_next;
    struct gdi_font_face *face, *face_next;
    int count = 0;

    WINE_RB_FOR_EACH_ENTRY_DESTRUCTOR( family, family_next, &family_name_tree, struct gdi_font_family, name_entry )
    {
        family->refcount++;
        LIST_FOR_EACH_ENTRY_SAFE( face, face_next, &family->faces, struct gdi_font_face, entry )
        {
            if (face->file || (ULONG_PTR)face->data_ptr != memory_id) continue;
            release_face( face );
            count++;
        }
        release_family( family );
    }
    if (count) forget_realized_fonts();
    return count;
}

BOOL GreRemoveFontMemResourceEx( HANDLE handle )
{
    ULONG memory_id = (ULONG)(ULONG_PTR)handle;
    BOOL owned;

    if (!font_funcs || !memory_id || (ULONG_PTR)handle != memory_id) return FALSE;
    W32kFontLock( &font_lock );
    if ((owned = W32kMemoryFontOwned( memory_id )))
    {
        /* None is left of a font whose faces were all loaded already */
        remove_memory_font_faces( memory_id );
        W32kUmfdRemoveMemoryFont( memory_id );
    }
    W32kFontUnlock( &font_lock );
    return owned;
}

void GreRemoveProcessMemoryFonts( HANDLE process_id )
{
    ULONG memory_id;

    if (!font_funcs) return;
    W32kFontLock( &font_lock );
    while ((memory_id = W32kProcessMemoryFont( process_id )))
    {
        remove_memory_font_faces( memory_id );
        W32kUmfdRemoveMemoryFont( memory_id );
    }
    W32kFontUnlock( &font_lock );
}

/***********************************************************************
 *           NtGdiRemoveFontResourceW    (win32u.@)
 */
BOOL GreRemoveFontResourceW( const WCHAR *str, ULONG size, ULONG files, DWORD flags,
                                      DWORD tid, void *dv )
{
    BOOL ret;

    if (!font_funcs) return TRUE;
    ret = remove_font_resource( str, flags );
    if (ret && !(flags & FR_PRIVATE)) InterlockedIncrement( &public_font_cookie );
    return ret;
}

/***********************************************************************
 *           NtGdiGetFontUnicodeRanges    (win32u.@)
 *
 *  Retrieve a list of supported Unicode characters in a font.
 *
 *  PARAMS
 *   hdc  [I] Handle to a device context.
 *   lpgs [O] GLYPHSET structure specifying supported character ranges.
 *
 *  RETURNS
 *   Success: Number of bytes written to the buffer pointed to by lpgs.
 *   Failure: 0
 *
 */
DWORD GreGetFontUnicodeRanges( HDC hdc, GLYPHSET *lpgs )
{
    DWORD ret;
    PHYSDEV dev;
    DC *dc = get_dc_ptr(hdc);

    TRACE("(%p, %p)\n", hdc, lpgs);

    if (!dc) return 0;

    dev = GET_DC_PHYSDEV( dc, pGetFontUnicodeRanges );
    ret = dev->funcs->pGetFontUnicodeRanges( dev, lpgs );
    release_dc_ptr(dc);
    return ret;
}


/*************************************************************
 *           NtGdiFontIsLinked    (win32u.@)
 */
BOOL GreFontIsLinked( HDC hdc )
{
    DC *dc = get_dc_ptr(hdc);
    PHYSDEV dev;
    BOOL ret;

    if (!dc) return FALSE;
    dev = GET_DC_PHYSDEV( dc, pFontIsLinked );
    ret = dev->funcs->pFontIsLinked( dev );
    release_dc_ptr(dc);
    TRACE("returning %d\n", ret);
    return ret;
}

/*************************************************************
 *           NtGdiGetRealizationInfo    (win32u.@)
 */
BOOL GreGetRealizationInfo( HDC hdc, struct font_realization_info *info )
{
    BOOL is_v0 = info->size == FIELD_OFFSET(struct font_realization_info, file_count);
    PHYSDEV dev;
    BOOL ret;
    DC *dc;

    if (info->size != sizeof(*info) && !is_v0)
        return FALSE;

    dc = get_dc_ptr(hdc);
    if (!dc) return FALSE;
    dev = GET_DC_PHYSDEV( dc, pGetFontRealizationInfo );
    ret = dev->funcs->pGetFontRealizationInfo( dev, info );
    release_dc_ptr(dc);
    return ret;
}

/*************************************************************************
 *           NtGdiGetRasterizerCaps   (win32u.@)
 */
BOOL GreGetRasterizerCaps( RASTERIZER_STATUS *status, UINT size )
{
    status->nSize = sizeof(RASTERIZER_STATUS);
    status->wFlags = font_funcs ? (TT_AVAILABLE | TT_ENABLED) : 0;
    status->nLanguageID = 0;
    return TRUE;
}

/*************************************************************************
 *             NtGdiGetFontFileData   (win32u.@)
 */
BOOL GreGetFontFileData( DWORD instance_id, DWORD file_index, UINT64 *offset,
                                  void *buff, SIZE_T buff_size )
{
    struct gdi_font *font;
    DWORD tag = 0, size;
    BOOL ret = FALSE;

    if (!font_funcs) return FALSE;
    W32kFontLock( &font_lock );
    if ((font = get_font_from_handle( instance_id )))
    {
        if (font->ttc_item_offset) tag = MS_TTCF_TAG;
        size = font_funcs->get_font_data( font, tag, 0, NULL, 0 );
        if (size != GDI_ERROR && size >= buff_size && *offset <= size - buff_size)
            ret = font_funcs->get_font_data( font, tag, *offset, buff, buff_size ) != GDI_ERROR;
        else
            RtlSetLastWin32Error( ERROR_INVALID_PARAMETER );
    }
    W32kFontUnlock( &font_lock );
    return ret;
}

/*************************************************************************
 *             NtGdiGetFontFileInfo   (win32u.@)
 */
BOOL GreGetFontFileInfo( DWORD instance_id, DWORD file_index, struct font_fileinfo *info,
                                  SIZE_T size, SIZE_T *needed )
{
    SIZE_T i, required_size = 0;
    struct gdi_font *font;
    BOOL ret = FALSE;

    W32kFontLock( &font_lock );

    if ((font = get_font_from_handle( instance_id )))
    {
        const WCHAR *path = font->file;

        if (!wcsncmp( path, nt_prefixW, ARRAY_SIZE(nt_prefixW) )) path += ARRAY_SIZE(nt_prefixW);
        required_size = sizeof(*info) + lstrlenW( path ) * sizeof(WCHAR);
        if (required_size <= size)
        {
            info->writetime = font->writetime;
            info->size.QuadPart = font->data_size;
            for (i = 0; path[i]; i++) info->path[i] = RtlUpcaseUnicodeChar( path[i] );
            info->path[i] = 0;
            ret = TRUE;
        }
        else RtlSetLastWin32Error( ERROR_INSUFFICIENT_BUFFER );
    }

    W32kFontUnlock( &font_lock );
    if (needed) *needed = required_size;
    return ret;
}

/*************************************************************
 *           NtGdiGetCharWidthInfo    (win32u.@)
 */
BOOL GreGetCharWidthInfo( HDC hdc, struct char_width_info *info )
{
    PHYSDEV dev;
    BOOL ret;
    DC *dc;

    dc = get_dc_ptr(hdc);
    if (!dc) return FALSE;
    dev = GET_DC_PHYSDEV( dc, pGetCharWidthInfo );
    ret = dev->funcs->pGetCharWidthInfo( dev, info );

    if (ret)
    {
        info->lsb = width_to_LP( dc, info->lsb );
        info->rsb = width_to_LP( dc, info->rsb );
    }
    release_dc_ptr(dc);
    return ret;
}


/* GetFontResourceInfo: what the faces of one font file are */
static BOOL font_resource_info( const WCHAR *file, UINT type, UINT size, void *buffer, UINT *needed )
{
    struct gdi_font_family *family;
    struct gdi_font_face *face, *first;
    ENUMLOGFONTEXW elf;
    NEWTEXTMETRICEXW ntm;
    UINT index, vertical, count = 0, used = 0, length;
    WCHAR *text = buffer;
    LOGFONTW *fonts = buffer;
    BOOL found;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&font_lock));
    for (index = 0, found = TRUE; found; index++)
    {
        found = FALSE;
        for (vertical = 0; vertical < 2; vertical++)
        {
            first = NULL;
            WINE_RB_FOR_EACH_ENTRY( family, &family_name_tree, struct gdi_font_family, name_entry )
            {
                LIST_FOR_EACH_ENTRY( face, &family->faces, struct gdi_font_face, entry )
                {
                    if (!face->file || face->face_index != index || wcsicmp( face->file, file )) continue;
                    if (!!(face->flags & ADDFONT_VERTICAL_FONT) == !!vertical) first = face;
                }
            }
            if (!first) continue;
            found = TRUE;
            if (type == 1 && !vertical)
            {
                if (used)
                {
                    if (size >= (used + 4) * sizeof(WCHAR)) memcpy( text + used, L" & ", 3 * sizeof(WCHAR) );
                    used += 3;
                }
                length = lstrlenW( first->full_name );
                if (size >= (used + length) * sizeof(WCHAR)) memcpy( text + used, first->full_name, length * sizeof(WCHAR) );
                used += length;
            }
            else if (type == 2)
            {
                memset( &elf, 0, sizeof(elf) );
                memset( &ntm, 0, sizeof(ntm) );
                if (size >= (count + 1) * sizeof(*fonts))
                {
                    if (!get_face_enum_data( first, &elf, &ntm )) return FALSE;
                    lstrcpynW( elf.elfLogFont.lfFaceName, first->family->family_name, LF_FACESIZE );
                    fonts[count] = elf.elfLogFont;
                }
            }
            count++;
        }
    }
    if (!count) return FALSE;

    switch (type)
    {
    case 0:
        *needed = sizeof(DWORD);
        if (size >= sizeof(DWORD)) *(DWORD *)buffer = count;
        return TRUE;
    case 1:
        *needed = (used + 2) * sizeof(WCHAR);
        if (size >= *needed) text[used] = text[used + 1] = 0;
        return TRUE;
    default:
        ASSERT(type == 2);
        *needed = count * sizeof(*fonts);
        return TRUE;
    }
}

BOOL GreGetFontResourceInfo( const WCHAR *file, UINT type, UINT size, void *buffer, UINT *needed )
{
    BOOL ret, loaded = FALSE;

    if (!font_funcs) return FALSE;
    W32kFontLock( &font_lock );
    if (!(ret = font_resource_info( file, type, size, buffer, needed )))
    {
        loaded = font_funcs->add_font( file, ADDFONT_ALLOW_BITMAP | ADDFONT_ADD_RESOURCE ) > 0;
        if (loaded)
        {
            ret = font_resource_info( file, type, size, buffer, needed );
            remove_font( file, ADDFONT_ALLOW_BITMAP | ADDFONT_ADD_RESOURCE );
        }
    }
    W32kFontUnlock( &font_lock );
    return ret;
}
