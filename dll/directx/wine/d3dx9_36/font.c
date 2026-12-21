/*
 * Copyright (C) 2008 Tony Wasserka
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
 *
 */


#include "d3dx9_private.h"

#include <assert.h>
#include <wctype.h>
#include "usp10.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3dx);

struct d3dx_glyph
{
    unsigned int id;
    RECT black_box;
    POINT cell_inc;
    IDirect3DTexture9 *texture;

    struct wine_rb_entry entry;
};

struct d3dx_font
{
    ID3DXFont ID3DXFont_iface;
    LONG ref;

    IDirect3DDevice9 *device;
    D3DXFONT_DESCW desc;
    TEXTMETRICW metrics;

    HDC hdc;
    HFONT hfont;

    struct wine_rb_tree glyph_tree;

    IDirect3DTexture9 **textures;
    unsigned int texture_count, texture_pos;

    unsigned int texture_size, texture_levels, glyph_size, glyphs_per_texture;
};

static int glyph_rb_compare(const void *key, const struct wine_rb_entry *entry)
{
    struct d3dx_glyph *glyph = WINE_RB_ENTRY_VALUE(entry, struct d3dx_glyph, entry);
    unsigned int id = (UINT_PTR)key;

    return id - glyph->id;
}

static void glyph_rb_free(struct wine_rb_entry *entry, void *context)
{
    struct d3dx_glyph *glyph = WINE_RB_ENTRY_VALUE(entry, struct d3dx_glyph, entry);

    free(glyph);
}

static inline struct d3dx_font *impl_from_ID3DXFont(ID3DXFont *iface)
{
    return CONTAINING_RECORD(iface, struct d3dx_font, ID3DXFont_iface);
}

static HRESULT WINAPI ID3DXFontImpl_QueryInterface(ID3DXFont *iface, REFIID riid, void **out)
{
    TRACE("iface %p, riid %s, out %p.\n", iface, debugstr_guid(riid), out);

    if (IsEqualGUID(riid, &IID_ID3DXFont)
            || IsEqualGUID(riid, &IID_IUnknown))
    {
        IUnknown_AddRef(iface);
        *out = iface;
        return S_OK;
    }

    WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(riid));

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI ID3DXFontImpl_AddRef(ID3DXFont *iface)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    ULONG ref = InterlockedIncrement(&font->ref);

    TRACE("%p increasing refcount to %lu.\n", iface, ref);
    return ref;
}

static ULONG WINAPI ID3DXFontImpl_Release(ID3DXFont *iface)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    ULONG ref = InterlockedDecrement(&font->ref);
    unsigned int i;

    TRACE("%p decreasing refcount to %lu.\n", iface, ref);

    if (!ref)
    {
        for (i = 0; i < font->texture_count; ++i)
            IDirect3DTexture9_Release(font->textures[i]);

        free(font->textures);

        wine_rb_destroy(&font->glyph_tree, glyph_rb_free, NULL);

        DeleteObject(font->hfont);
        DeleteDC(font->hdc);
        IDirect3DDevice9_Release(font->device);
        free(font);
    }
    return ref;
}

static HRESULT WINAPI ID3DXFontImpl_GetDevice(ID3DXFont *iface, IDirect3DDevice9 **device)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);

    TRACE("iface %p, device %p\n", iface, device);

    if( !device ) return D3DERR_INVALIDCALL;
    *device = font->device;
    IDirect3DDevice9_AddRef(font->device);

    return D3D_OK;
}

static HRESULT WINAPI ID3DXFontImpl_GetDescA(ID3DXFont *iface, D3DXFONT_DESCA *desc)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);

    TRACE("iface %p, desc %p\n", iface, desc);

    if( !desc ) return D3DERR_INVALIDCALL;
    memcpy(desc, &font->desc, FIELD_OFFSET(D3DXFONT_DESCA, FaceName));
    WideCharToMultiByte(CP_ACP, 0, font->desc.FaceName, -1, desc->FaceName, ARRAY_SIZE(desc->FaceName), NULL, NULL);

    return D3D_OK;
}

static HRESULT WINAPI ID3DXFontImpl_GetDescW(ID3DXFont *iface, D3DXFONT_DESCW *desc)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);

    TRACE("iface %p, desc %p\n", iface, desc);

    if( !desc ) return D3DERR_INVALIDCALL;
    *desc = font->desc;

    return D3D_OK;
}

static BOOL WINAPI ID3DXFontImpl_GetTextMetricsA(ID3DXFont *iface, TEXTMETRICA *metrics)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    TRACE("iface %p, metrics %p\n", iface, metrics);
    return GetTextMetricsA(font->hdc, metrics);
}

static BOOL WINAPI ID3DXFontImpl_GetTextMetricsW(ID3DXFont *iface, TEXTMETRICW *metrics)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    TRACE("iface %p, metrics %p\n", iface, metrics);
    return GetTextMetricsW(font->hdc, metrics);
}

static HDC WINAPI ID3DXFontImpl_GetDC(ID3DXFont *iface)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    TRACE("iface %p\n", iface);
    return font->hdc;
}

static HRESULT WINAPI ID3DXFontImpl_GetGlyphData(ID3DXFont *iface, UINT glyph,
        IDirect3DTexture9 **texture, RECT *black_box, POINT *cell_inc)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    struct wine_rb_entry *entry;
    HRESULT hr;

    TRACE("iface %p, glyph %#x, texture %p, black_box %p, cell_inc %p.\n",
          iface, glyph, texture, black_box, cell_inc);

    hr = ID3DXFont_PreloadGlyphs(iface, glyph, glyph);
    if (FAILED(hr))
        return hr;

    entry = wine_rb_get(&font->glyph_tree, ULongToPtr(glyph));
    if (entry)
    {
        struct d3dx_glyph *current_glyph = WINE_RB_ENTRY_VALUE(entry, struct d3dx_glyph, entry);

        if (cell_inc)
            *cell_inc = current_glyph->cell_inc;
        if (black_box)
            *black_box = current_glyph->black_box;
        if (texture)
        {
            *texture = current_glyph->texture;
            if (*texture)
                IDirect3DTexture9_AddRef(current_glyph->texture);
        }
        return D3D_OK;
    }

    return D3DXERR_INVALIDDATA;
}

static HRESULT WINAPI ID3DXFontImpl_PreloadCharacters(ID3DXFont *iface, UINT first, UINT last)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    unsigned int i, count, start, end;
    WORD *indices;
    WCHAR *chars;

    TRACE("iface %p, first %u, last %u.\n", iface, first, last);

    if (last < first)
        return D3D_OK;

    count = last - first + 1;
    indices = calloc(count, sizeof(*indices));
    if (!indices)
        return E_OUTOFMEMORY;

    chars = calloc(count, sizeof(*chars));
    if (!chars)
    {
        free(indices);
        return E_OUTOFMEMORY;
    }

    for (i = 0; i < count; ++i)
        chars[i] = first + i;

    GetGlyphIndicesW(font->hdc, chars, count, indices, 0);

    start = end = indices[0];
    for (i = 1; i < count; ++i)
    {
        if (indices[i] == end + 1)
        {
            end = indices[i];
            continue;
        }
        ID3DXFont_PreloadGlyphs(iface, start, end);
        start = end = indices[i];
    }
    ID3DXFont_PreloadGlyphs(iface, start, end);

    free(chars);
    free(indices);

    return D3D_OK;
}

static uint32_t morton_decode(uint32_t x)
{
    x &= 0x55555555;
    x = (x ^ (x >> 1)) & 0x33333333;
    x = (x ^ (x >> 2)) & 0x0f0f0f0f;
    x = (x ^ (x >> 4)) & 0x00ff00ff;
    x = (x ^ (x >> 8)) & 0x0000ffff;
    return x;
}

/* The glyphs are stored in a grid. Cell sizes vary between different font
 * sizes.
 *
 * The grid is filled in Morton order:
 *  1   2   5   6  17  18  21  22
 *  3   4   7   8  19  20  23  24
 *  9  10  13  14  25  26  29  30
 * 11  12  15  16  27  28  31  32
 * 33  34 ...
 * ...
 *
 * i.e. we try to fill one small square, then three equal-sized squares so
 * that we get one big square, etc.
 *
 * The glyphs are positioned around their baseline, which is located at y
 * position glyph_size * i + tmAscent. Concerning the x position, the glyphs
 * are centered around glyph_size * (i + 0.5). */
static void unmap_glyph_texture(IDirect3DTexture9 *texture)
{
    HRESULT hr;

    IDirect3DTexture9_UnlockRect(texture, 0);
    if (IDirect3DTexture9_GetLevelCount(texture) > 1
            && FAILED(hr = D3DXFilterTexture((IDirect3DBaseTexture9 *)texture, NULL, 0, D3DX_FILTER_BOX)))
        WARN("Failed to generate the glyph texture mipmaps, hr %#lx.\n", hr);
}

static HRESULT WINAPI ID3DXFontImpl_PreloadGlyphs(ID3DXFont *iface, UINT first, UINT last)
{
    static const MAT2 mat = { {0,1}, {0,0}, {0,0}, {0,1} };
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    IDirect3DTexture9 *current_texture = NULL;
    unsigned int size, stride, glyph, x, y;
    struct d3dx_glyph *current_glyph;
    D3DLOCKED_RECT lockrect;
    GLYPHMETRICS metrics, bitmap_metrics;
    int glyph_left, glyph_top, dst_x, dst_y;
    unsigned int cell_x, cell_y;
    BOOL mapped = FALSE;
    DWORD *pixel_data;
    BYTE *buffer;
    HRESULT hr;

    TRACE("iface %p, first %u, last %u.\n", iface, first, last);

    if (last < first)
        return D3D_OK;

    if (font->texture_count)
        current_texture = font->textures[font->texture_count - 1];

    for (glyph = first; glyph <= last; ++glyph)
    {
        if (wine_rb_get(&font->glyph_tree, ULongToPtr(glyph)))
            continue;

        current_glyph = malloc(sizeof(*current_glyph));
        if (!current_glyph)
        {
            if (mapped)
                unmap_glyph_texture(current_texture);
            return E_OUTOFMEMORY;
        }

        current_glyph->id = glyph;
        current_glyph->texture = NULL;
        wine_rb_put(&font->glyph_tree, ULongToPtr(current_glyph->id), &current_glyph->entry);

        size = GetGlyphOutlineW(font->hdc, glyph, GGO_GLYPH_INDEX | GGO_GRAY8_BITMAP, &bitmap_metrics, 0, NULL, &mat);
        if (size == GDI_ERROR)
        {
            WARN("GetGlyphOutlineW failed.\n");
            continue;
        }
        if (!size)
            continue;

        buffer = malloc(size);
        if (!buffer)
        {
            if (mapped)
                unmap_glyph_texture(current_texture);
            return E_OUTOFMEMORY;
        }

        GetGlyphOutlineW(font->hdc, glyph, GGO_GLYPH_INDEX | GGO_GRAY8_BITMAP, &bitmap_metrics, size, buffer, &mat);
        if (GetGlyphOutlineW(font->hdc, glyph, GGO_GLYPH_INDEX | GGO_METRICS, &metrics, 0, NULL, &mat) == GDI_ERROR)
            metrics = bitmap_metrics;

        if (font->texture_pos == font->glyphs_per_texture)
        {
            unsigned int new_texture_count = font->texture_count + 1;
            IDirect3DTexture9 **new_textures;

            if (mapped)
                unmap_glyph_texture(current_texture);
            mapped = FALSE;
            new_textures = realloc(font->textures, new_texture_count * sizeof(*new_textures));
            if (!new_textures)
            {
                free(buffer);
                return E_OUTOFMEMORY;
            }
            font->textures = new_textures;

            if (FAILED(hr = IDirect3DDevice9_CreateTexture(font->device, font->texture_size,
                    font->texture_size, font->texture_levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                    &font->textures[font->texture_count], NULL)))
            {
                free(buffer);
                return hr;
            }

            current_texture = font->textures[font->texture_count++];
            font->texture_pos = 0;
        }

        if (!mapped)
        {
            if (FAILED(hr = IDirect3DTexture9_LockRect(current_texture, 0, &lockrect, NULL, 0)))
            {
                free(buffer);
                return hr;
            }
            mapped = TRUE;
        }

        cell_x = morton_decode(font->texture_pos) * font->glyph_size;
        cell_y = morton_decode(font->texture_pos >> 1) * font->glyph_size;

        glyph_left = (int)cell_x - metrics.gmptGlyphOrigin.x + (int)(font->glyph_size / 2)
                - (int)(metrics.gmBlackBoxX / 2);
        glyph_top = (int)cell_y - metrics.gmptGlyphOrigin.y + font->metrics.tmAscent + 1;
        current_glyph->black_box.left = glyph_left - 1;
        current_glyph->black_box.top = glyph_top - 1;
        current_glyph->black_box.right = glyph_left + metrics.gmBlackBoxX + 1;
        current_glyph->black_box.bottom = glyph_top + metrics.gmBlackBoxY + 1;
        current_glyph->cell_inc.x = metrics.gmptGlyphOrigin.x - 1;
        current_glyph->cell_inc.y = font->metrics.tmAscent - metrics.gmptGlyphOrigin.y - 1;
        current_glyph->texture = current_texture;

        pixel_data = lockrect.pBits;
        stride = (bitmap_metrics.gmBlackBoxX + 3) & ~3;
        for (y = 0; y < bitmap_metrics.gmBlackBoxY; ++y)
        {
            dst_y = glyph_top + metrics.gmptGlyphOrigin.y - bitmap_metrics.gmptGlyphOrigin.y + (int)y;
            if (dst_y < current_glyph->black_box.top || dst_y >= current_glyph->black_box.bottom
                    || dst_y < (int)cell_y || dst_y >= (int)(cell_y + font->glyph_size))
                continue;
            for (x = 0; x < bitmap_metrics.gmBlackBoxX; ++x)
            {
                dst_x = glyph_left + bitmap_metrics.gmptGlyphOrigin.x - metrics.gmptGlyphOrigin.x + (int)x;
                if (dst_x < current_glyph->black_box.left || dst_x >= current_glyph->black_box.right
                        || dst_x < (int)cell_x || dst_x >= (int)(cell_x + font->glyph_size))
                    continue;
                pixel_data[dst_y * lockrect.Pitch / 4 + dst_x] =
                        (buffer[y * stride + x] * 255 / 64 << 24) | 0x00ffffffu;
            }
        }

        free(buffer);
        ++font->texture_pos;
    }
    if (mapped)
        unmap_glyph_texture(current_texture);

    return D3D_OK;
}

static HRESULT WINAPI ID3DXFontImpl_PreloadTextA(ID3DXFont *iface, const char *string, INT count)
{
    WCHAR *wstr;
    HRESULT hr;
    int countW;

    TRACE("iface %p, string %s, count %d.\n", iface, debugstr_an(string, count), count);

    if (!string && !count)
        return D3D_OK;

    if (!string)
        return D3DERR_INVALIDCALL;

    countW = MultiByteToWideChar(CP_ACP, 0, string, count < 0 ? -1 : count, NULL, 0);

    wstr = malloc(countW * sizeof(*wstr));
    if (!wstr)
        return E_OUTOFMEMORY;

    MultiByteToWideChar(CP_ACP, 0, string, count < 0 ? -1 : count, wstr, countW);

    hr = ID3DXFont_PreloadTextW(iface, wstr, count < 0 ? countW - 1 : countW);

    free(wstr);

    return hr;
}

static HRESULT WINAPI ID3DXFontImpl_PreloadTextW(ID3DXFont *iface, const WCHAR *string, INT count)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    WORD *indices;
    int i;

    TRACE("iface %p, string %s, count %d.\n", iface, debugstr_wn(string, count), count);

    if (!string && !count)
        return D3D_OK;

    if (!string)
        return D3DERR_INVALIDCALL;

    if (count < 0)
        count = lstrlenW(string);

    indices = malloc(count * sizeof(*indices));
    if (!indices)
        return E_OUTOFMEMORY;

    GetGlyphIndicesW(font->hdc, string, count, indices, 0);

    for (i = 0; i < count; ++i)
        ID3DXFont_PreloadGlyphs(iface, indices[i], indices[i]);

    free(indices);

    return D3D_OK;
}

static INT WINAPI ID3DXFontImpl_DrawTextA(ID3DXFont *iface, ID3DXSprite *sprite,
        const char *string, INT count, RECT *rect, DWORD format, D3DCOLOR color)
{
    int ret, countW;
    WCHAR *wstr;

    TRACE("iface %p, sprite %p, string %s, count %d, rect %s, format %#lx, color 0x%08lx.\n",
          iface,  sprite, debugstr_an(string, count), count, wine_dbgstr_rect(rect), format, color);

    if (!string || !count)
        return 0;

    countW = MultiByteToWideChar(CP_ACP, 0, string, count < 0 ? -1 : count, NULL, 0);

    if (!countW)
        return 0;

    wstr = calloc(countW, sizeof(*wstr));
    if (!wstr)
        return 0;

    MultiByteToWideChar(CP_ACP, 0, string, count < 0 ? -1 : count, wstr, countW);

    ret = ID3DXFont_DrawTextW(iface, sprite, wstr, count < 0 ? countW - 1 : countW,
                              rect, format, color);

    free(wstr);

    return ret;
}

enum line_end
{
    LINE_END_TEXT,
    LINE_END_NEWLINE,
    LINE_END_WRAP,
    LINE_END_WRAP_SPACE,
};

struct text_buffers
{
    WCHAR *line;
    BOOL *tab_before;
    unsigned int *src_pos;
    int *ends;
    SCRIPT_LOGATTR *sla;
    int *caret_pos;
    WCHAR *glyphs;
};

static void free_text_buffers(struct text_buffers *buffers)
{
    free(buffers->line);
    free(buffers->tab_before);
    free(buffers->src_pos);
    free(buffers->ends);
    free(buffers->sla);
    free(buffers->caret_pos);
    free(buffers->glyphs);
}

static BOOL alloc_text_buffers(struct text_buffers *buffers, unsigned int count)
{
    buffers->line = malloc(count * sizeof(*buffers->line));
    buffers->tab_before = malloc(count * sizeof(*buffers->tab_before));
    buffers->src_pos = malloc(count * sizeof(*buffers->src_pos));
    buffers->ends = malloc(count * sizeof(*buffers->ends));
    buffers->sla = malloc(count * sizeof(*buffers->sla));
    buffers->caret_pos = malloc(count * sizeof(*buffers->caret_pos));
    buffers->glyphs = malloc(count * sizeof(*buffers->glyphs));
    if (buffers->line && buffers->tab_before && buffers->src_pos && buffers->ends && buffers->sla
            && buffers->caret_pos && buffers->glyphs)
        return TRUE;
    free_text_buffers(buffers);
    return FALSE;
}

static BOOL is_text_space(WCHAR c)
{
    return c == '\t' || iswspace(c);
}

static void get_line_extents(struct d3dx_font *font, const WCHAR *str, unsigned int len, int *ends)
{
    int x = 0, tab_width = 8 * font->metrics.tmAveCharWidth;
    unsigned int i = 0, start, j;
    SIZE size;

    while (i < len)
    {
        if (str[i] == '\t')
        {
            if (tab_width > 0)
                x = (x / tab_width + 1) * tab_width;
            ends[i++] = x;
            continue;
        }

        start = i;
        while (i < len && str[i] != '\t')
            ++i;
        if (!GetTextExtentExPointW(font->hdc, str + start, i - start, 0, NULL, ends + start, &size))
            memset(ends + start, 0, (i - start) * sizeof(*ends));
        for (j = start; j < i; ++j)
            ends[j] += x;
        x = ends[i - 1];
    }
}

static unsigned int get_fit_count(const WCHAR *str, unsigned int len, const int *ends, int width)
{
    unsigned int fit = 0;
    int start;

    while (fit < len)
    {
        start = fit ? ends[fit - 1] : 0;
        if (str[fit] == '\t' ? start >= width : ends[fit] > width)
            break;
        ++fit;
    }

    return fit;
}

static unsigned int get_wrap_position(const WCHAR *str, unsigned int len, const BOOL *tab_before,
        SCRIPT_LOGATTR *sla, unsigned int fit, BOOL *soft_break)
{
    SCRIPT_ANALYSIS sa;
    unsigned int i;

    assert(fit < len);

    memset(&sa, 0, sizeof(sa));
    sa.eScript = SCRIPT_UNDEFINED;
    ScriptBreak(str, len, &sa, sla);

    /* Work back from the first character that does not fit to a place where we can break. */
    i = fit;
    while (i > 0 && (is_text_space(str[i]) || !(sla[i].fSoftBreak || tab_before[i])))
        --i;

    /* Without a word that fits, put in all characters that do fit. */
    if (!i)
        i = fit ? fit : 1;

    assert(i > 0 && i <= len);
    if (i < len)
        *soft_break = sla[i].fSoftBreak || tab_before[i];
    return i;
}

static const WCHAR *read_line(struct d3dx_font *font, const WCHAR *str, unsigned int *count,
        struct text_buffers *buffers, unsigned int *dest_len, int width, DWORD format,
        int *line_width, enum line_end *end, BOOL *word_start)
{
    unsigned int orig_count = *count;
    BOOL tab_pending = FALSE;
    unsigned int i = 0, n, fit;

    *dest_len = 0;
    while (*count && (str[i] != '\n' || (format & DT_SINGLELINE)))
    {
        --(*count);
        if (str[i] == '\t' && !(format & DT_EXPANDTABS))
        {
            tab_pending = *dest_len != 0;
        }
        else if (str[i] != '\r' && str[i] != '\n')
        {
            buffers->line[*dest_len] = str[i];
            buffers->tab_before[*dest_len] = tab_pending;
            buffers->src_pos[*dest_len] = i;
            ++(*dest_len);
            tab_pending = FALSE;
        }
        ++i;
    }

    get_line_extents(font, buffers->line, *dest_len, buffers->ends);

    *end = LINE_END_TEXT;
    if (*count && str[i] == '\n')
    {
        --(*count);
        ++i;
        *end = LINE_END_NEWLINE;
    }

    if ((format & DT_WORDBREAK) && *dest_len && width > 0)
    {
        fit = get_fit_count(buffers->line, *dest_len, buffers->ends, width);
        if (!fit && *word_start)
        {
            /* A word whose first character does not fit gets an empty line before it. */
            *dest_len = 0;
            *line_width = 0;
            *count = orig_count;
            *end = LINE_END_WRAP;
            *word_start = FALSE;
            return str;
        }
        n = fit < *dest_len
                ? get_wrap_position(buffers->line, *dest_len, buffers->tab_before, buffers->sla, fit, word_start)
                : *dest_len;
        if (n < *dest_len)
        {
            i = buffers->src_pos[n];
            *count = orig_count - i;
            *end = is_text_space(buffers->line[n - 1]) ? LINE_END_WRAP_SPACE : LINE_END_WRAP;
            *dest_len = n;
        }
    }

    if (*end == LINE_END_TEXT || *end == LINE_END_NEWLINE)
        *word_start = TRUE;

    n = *dest_len;
    while (n && is_text_space(buffers->line[n - 1]))
        --n;
    *line_width = n ? buffers->ends[n - 1] : 0;

    assert(*count < orig_count);
    if (*count)
        return str + i;
    return NULL;
}

static BOOL is_line_clipped(DWORD format, enum line_end end, int y, int lh, const RECT *rect)
{
    if (format & DT_NOCLIP)
        return FALSE;
    if (end == LINE_END_NEWLINE)
        return y > rect->bottom;
    if (end == LINE_END_WRAP_SPACE)
        return y - lh > rect->bottom;
    return FALSE;
}

static int compute_rect(struct d3dx_font *font, const WCHAR *string, unsigned int count,
        struct text_buffers *buffers, RECT *rect, DWORD format)
{
    int y, lh, width, top = rect->top;
    int max_width = 0, line_width;
    BOOL word_start = TRUE;
    enum line_end end;

    y = rect->top;
    lh = font->metrics.tmHeight;
    width = rect->right - rect->left;

    while (string)
    {
        unsigned int line_len;

        string = read_line(font, string, &count, buffers, &line_len, width, format, &line_width, &end, &word_start);
        if (end == LINE_END_TEXT && !line_len)
            break;

        if (line_width > max_width)
            max_width = line_width;

        y += lh;
        if (is_line_clipped(format, end, y, lh, rect))
            break;
    }

    if (format & DT_CENTER)
    {
        rect->left += (rect->right - rect->left - max_width) / 2;
        rect->right = rect->left + max_width;
    }
    else if (format & DT_RIGHT)
    {
        rect->left = rect->right - max_width;
    }
    else
    {
        rect->right = rect->left + max_width;
    }

    if (format & DT_VCENTER)
    {
        rect->top += (rect->bottom - y) / 2;
        rect->bottom = rect->top + y - top;
    }
    else if (format & DT_BOTTOM)
    {
        rect->top += rect->bottom - y;
    }
    else
    {
        rect->bottom = y;
    }

    return rect->bottom - top;
}

static HRESULT draw_text_run(ID3DXFont *iface, ID3DXSprite *target, struct text_buffers *buffers,
        const WCHAR *run, unsigned int run_len, int x, int y, const RECT *rect, DWORD format, D3DCOLOR color)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    GCP_RESULTSW results;
    unsigned int i;
    HRESULT hr;

    memset(&results, 0, sizeof(results));
    results.nGlyphs = run_len;
    results.lpCaretPos = buffers->caret_pos;
    results.lpGlyphs = buffers->glyphs;

    GetCharacterPlacementW(font->hdc, run, run_len, 0, &results, 0);

    for (i = 0; i < results.nGlyphs; ++i)
    {
        IDirect3DTexture9 *texture;
        D3DXVECTOR3 pos;
        POINT cell_inc;
        RECT black_box;

        ID3DXFont_GetGlyphData(iface, results.lpGlyphs[i], &texture, &black_box, &cell_inc);

        if (!texture)
            continue;

        pos.x = cell_inc.x + x + results.lpCaretPos[i];
        pos.y = cell_inc.y + y;
        pos.z = 0;

        if (!(format & DT_NOCLIP))
        {
            if (pos.x > rect->right)
            {
                IDirect3DTexture9_Release(texture);
                continue;
            }

            if (pos.x + black_box.right - black_box.left > rect->right)
                black_box.right = black_box.left + rect->right - pos.x;

            if (pos.y + black_box.bottom - black_box.top > rect->bottom)
                black_box.bottom = black_box.top + rect->bottom - pos.y;
        }

        hr = ID3DXSprite_Draw(target, texture, &black_box, NULL, &pos, color);
        IDirect3DTexture9_Release(texture);
        if (FAILED(hr))
            return hr;
    }

    return S_OK;
}

static INT WINAPI ID3DXFontImpl_DrawTextW(ID3DXFont *iface, ID3DXSprite *sprite,
        const WCHAR *string, INT in_count, RECT *rect, DWORD format, D3DCOLOR color)
{
    struct d3dx_font *font = impl_from_ID3DXFont(iface);
    int lh, x, y, width, top, line_width, ret = 0;
    struct text_buffers buffers;
    ID3DXSprite *target = sprite;
    BOOL word_start = TRUE;
    enum line_end end;
    unsigned int count;
    BOOL failed = FALSE;
    RECT r = {0};

    TRACE("iface %p, sprite %p, string %s, in_count %d, rect %s, format %#lx, color 0x%08lx.\n",
          iface,  sprite, debugstr_wn(string, in_count), in_count, wine_dbgstr_rect(rect), format, color);

    if (!string)
        return 0;

    count = in_count < 0 ? lstrlenW(string) : in_count;

    if (!count)
        return 0;

    if (format & DT_CALCRECT)
        format |= DT_NOCLIP;

    if (format & DT_SINGLELINE)
        format &= ~DT_WORDBREAK;

    if (!alloc_text_buffers(&buffers, count))
        return 0;

    if (!rect || format & (DT_CALCRECT | DT_VCENTER | DT_BOTTOM))
    {
        if (!rect)
        {
            rect = &r;
            format |= DT_NOCLIP;
        }
        else if (!(format & DT_CALCRECT))
        {
            r = *rect;
            rect = &r;
        }

        top = rect->top;

        ret = compute_rect(font, string, count, &buffers, rect, format);

        if (format & DT_CALCRECT)
        {
            free_text_buffers(&buffers);
            return ret;
        }
    }
    else
    {
        top = rect->top;
    }

    y = rect->top;
    lh = font->metrics.tmHeight;
    width = rect->right - rect->left;

    if (!sprite)
    {
        D3DXCreateSprite(font->device, &target);
        ID3DXSprite_Begin(target, 0);
    }

    while (string && !failed)
    {
        unsigned int line_len, start, run_end;

        string = read_line(font, string, &count, &buffers, &line_len, width, format, &line_width, &end, &word_start);
        if (end == LINE_END_TEXT && !line_len)
            break;

        if (format & DT_CENTER)
            x = (rect->left + rect->right - line_width) / 2;
        else if (format & DT_RIGHT)
            x = rect->right - line_width;
        else
            x = rect->left;

        for (start = 0; start < line_len && !failed; start = run_end)
        {
            if (buffers.line[start] == '\t')
            {
                run_end = start + 1;
                continue;
            }
            run_end = start;
            while (run_end < line_len && buffers.line[run_end] != '\t')
                ++run_end;
            failed = FAILED(draw_text_run(iface, target, &buffers, buffers.line + start, run_end - start,
                    x + (start ? buffers.ends[start - 1] : 0), y, rect, format, color));
        }

        y += lh;
        if (is_line_clipped(format, end, y, lh, rect))
            break;
    }

    if (!failed)
        ret = y - top;

    if (target != sprite)
    {
        ID3DXSprite_End(target);
        ID3DXSprite_Release(target);
    }

    free_text_buffers(&buffers);

    return ret;
}

static HRESULT WINAPI ID3DXFontImpl_OnLostDevice(ID3DXFont *iface)
{
    FIXME("iface %p stub!\n", iface);
    return D3D_OK;
}

static HRESULT WINAPI ID3DXFontImpl_OnResetDevice(ID3DXFont *iface)
{
    FIXME("iface %p stub\n", iface);
    return D3D_OK;
}

static const ID3DXFontVtbl D3DXFont_Vtbl =
{
    /*** IUnknown methods ***/
    ID3DXFontImpl_QueryInterface,
    ID3DXFontImpl_AddRef,
    ID3DXFontImpl_Release,
    /*** ID3DXFont methods ***/
    ID3DXFontImpl_GetDevice,
    ID3DXFontImpl_GetDescA,
    ID3DXFontImpl_GetDescW,
    ID3DXFontImpl_GetTextMetricsA,
    ID3DXFontImpl_GetTextMetricsW,
    ID3DXFontImpl_GetDC,
    ID3DXFontImpl_GetGlyphData,
    ID3DXFontImpl_PreloadCharacters,
    ID3DXFontImpl_PreloadGlyphs,
    ID3DXFontImpl_PreloadTextA,
    ID3DXFontImpl_PreloadTextW,
    ID3DXFontImpl_DrawTextA,
    ID3DXFontImpl_DrawTextW,
    ID3DXFontImpl_OnLostDevice,
    ID3DXFontImpl_OnResetDevice
};

HRESULT WINAPI D3DXCreateFontA(struct IDirect3DDevice9 *device, INT height, UINT width,
        UINT weight, UINT miplevels, BOOL italic, DWORD charset, DWORD precision, DWORD quality,
        DWORD pitchandfamily, const char *facename, struct ID3DXFont **font)
{
    D3DXFONT_DESCA desc;

    if( !device || !font ) return D3DERR_INVALIDCALL;

    desc.Height=height;
    desc.Width=width;
    desc.Weight=weight;
    desc.MipLevels=miplevels;
    desc.Italic=italic;
    desc.CharSet=charset;
    desc.OutputPrecision=precision;
    desc.Quality=quality;
    desc.PitchAndFamily=pitchandfamily;
    if(facename != NULL) lstrcpyA(desc.FaceName, facename);
    else desc.FaceName[0] = '\0';

    return D3DXCreateFontIndirectA(device, &desc, font);
}

HRESULT WINAPI D3DXCreateFontW(IDirect3DDevice9 *device, INT height, UINT width, UINT weight, UINT miplevels, BOOL italic, DWORD charset,
                               DWORD precision, DWORD quality, DWORD pitchandfamily, const WCHAR *facename, ID3DXFont **font)
{
    D3DXFONT_DESCW desc;

    if( !device || !font ) return D3DERR_INVALIDCALL;

    desc.Height=height;
    desc.Width=width;
    desc.Weight=weight;
    desc.MipLevels=miplevels;
    desc.Italic=italic;
    desc.CharSet=charset;
    desc.OutputPrecision=precision;
    desc.Quality=quality;
    desc.PitchAndFamily=pitchandfamily;
    if(facename != NULL) lstrcpyW(desc.FaceName, facename);
    else desc.FaceName[0] = '\0';

    return D3DXCreateFontIndirectW(device, &desc, font);
}

/***********************************************************************
 *           D3DXCreateFontIndirectA    (D3DX9_36.@)
 */
HRESULT WINAPI D3DXCreateFontIndirectA(IDirect3DDevice9 *device, const D3DXFONT_DESCA *desc, ID3DXFont **font)
{
    D3DXFONT_DESCW widedesc;

    if( !device || !desc || !font ) return D3DERR_INVALIDCALL;

    /* Copy everything but the last structure member. This requires the
       two D3DXFONT_DESC structures to be equal until the FaceName member */
    memcpy(&widedesc, desc, FIELD_OFFSET(D3DXFONT_DESCA, FaceName));
    MultiByteToWideChar(CP_ACP, 0, desc->FaceName, -1, widedesc.FaceName, ARRAY_SIZE(widedesc.FaceName));
    return D3DXCreateFontIndirectW(device, &widedesc, font);
}

/***********************************************************************
 *           D3DXCreateFontIndirectW    (D3DX9_36.@)
 */
HRESULT WINAPI D3DXCreateFontIndirectW(IDirect3DDevice9 *device, const D3DXFONT_DESCW *desc, ID3DXFont **font)
{
    D3DDEVICE_CREATION_PARAMETERS cpars;
    struct d3dx_font *object;
    D3DDISPLAYMODE mode;
    IDirect3D9 *d3d;
    HRESULT hr;

    TRACE("(%p, %p, %p)\n", device, desc, font);

    if( !device || !desc || !font ) return D3DERR_INVALIDCALL;

    /* the device MUST support D3DFMT_A8R8G8B8 */
    IDirect3DDevice9_GetDirect3D(device, &d3d);
    IDirect3DDevice9_GetCreationParameters(device, &cpars);
    IDirect3DDevice9_GetDisplayMode(device, 0, &mode);
    hr = IDirect3D9_CheckDeviceFormat(d3d, cpars.AdapterOrdinal, cpars.DeviceType, mode.Format, 0, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8);
    if (FAILED(hr))
    {
        IDirect3D9_Release(d3d);
        return D3DXERR_INVALIDDATA;
    }
    IDirect3D9_Release(d3d);

    object = calloc(1, sizeof(*object));
    if (!object)
    {
        *font = NULL;
        return E_OUTOFMEMORY;
    }
    object->ID3DXFont_iface.lpVtbl = &D3DXFont_Vtbl;
    object->ref = 1;
    object->device = device;
    object->desc = *desc;

    object->hdc = CreateCompatibleDC(NULL);
    if (!object->hdc)
    {
        free(object);
        return D3DXERR_INVALIDDATA;
    }

    object->hfont = CreateFontW(desc->Height, desc->Width, 0, 0, desc->Weight, desc->Italic, FALSE, FALSE, desc->CharSet,
                                desc->OutputPrecision, CLIP_DEFAULT_PRECIS, desc->Quality, desc->PitchAndFamily, desc->FaceName);
    if (!object->hfont)
    {
        DeleteDC(object->hdc);
        free(object);
        return D3DXERR_INVALIDDATA;
    }
    SelectObject(object->hdc, object->hfont);

    wine_rb_init(&object->glyph_tree, glyph_rb_compare);

    if (!GetTextMetricsW(object->hdc, &object->metrics))
    {
        DeleteObject(object->hfont);
        DeleteDC(object->hdc);
        free(object);
        return D3DXERR_INVALIDDATA;
    }

    object->glyph_size = make_pow2(object->metrics.tmHeight);

    object->texture_size = object->glyph_size;
    if (object->glyph_size < 256)
        object->texture_size = min(256, object->texture_size * 16);

    object->texture_levels = 1;
    while ((1u << (object->texture_levels - 1)) < object->glyph_size)
        ++object->texture_levels;

    object->glyphs_per_texture = object->texture_size * object->texture_size
            / (object->glyph_size * object->glyph_size);
    object->texture_pos = object->glyphs_per_texture;

    IDirect3DDevice9_AddRef(device);
    *font = &object->ID3DXFont_iface;

    return D3D_OK;
}
