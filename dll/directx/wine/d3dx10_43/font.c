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

#define COBJMACROS
#include <assert.h>
#include <stdint.h>
#include "d3dx10.h"
#include "usp10.h"

#include "wine/debug.h"
#include "wine/rbtree.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3dx);

#define D3DERR_INVALIDCALL 0x8876086c

struct d3dx_glyph
{
    unsigned int id;
    RECT black_box;
    POINT cell_inc;
    ID3D10ShaderResourceView *view;

    struct wine_rb_entry entry;
};

struct d3dx_font_texture
{
    ID3D10Texture2D *texture;
    ID3D10ShaderResourceView *view;
    uint32_t *pixels;
};

struct d3dx_font
{
    ID3DX10Font ID3DX10Font_iface;
    LONG refcount;

    HDC hdc;
    HFONT hfont;
    D3DX10_FONT_DESCW desc;
    TEXTMETRICW metrics;
    ID3D10Device *device;

    struct wine_rb_tree glyph_tree;

    struct d3dx_font_texture *textures;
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

static inline struct d3dx_font *impl_from_ID3DX10Font(ID3DX10Font *iface)
{
    return CONTAINING_RECORD(iface, struct d3dx_font, ID3DX10Font_iface);
}

static HRESULT WINAPI d3dx_font_QueryInterface(ID3DX10Font *iface, REFIID riid, void **out)
{
    TRACE("iface %p, riid %s, out %p.\n", iface, debugstr_guid(riid), out);

    if (IsEqualGUID(riid, &IID_ID3DX10Font)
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

static ULONG WINAPI d3dx_font_AddRef(ID3DX10Font *iface)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);
    ULONG refcount = InterlockedIncrement(&font->refcount);

    TRACE("%p increasing refcount to %lu.\n", iface, refcount);
    return refcount;
}

static ULONG WINAPI d3dx_font_Release(ID3DX10Font *iface)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);
    ULONG refcount = InterlockedDecrement(&font->refcount);

    TRACE("%p decreasing refcount to %lu.\n", iface, refcount);

    if (!refcount)
    {
        unsigned int i;

        wine_rb_destroy(&font->glyph_tree, glyph_rb_free, NULL);
        for (i = 0; i < font->texture_count; ++i)
        {
            ID3D10ShaderResourceView_Release(font->textures[i].view);
            ID3D10Texture2D_Release(font->textures[i].texture);
            free(font->textures[i].pixels);
        }
        free(font->textures);
        DeleteObject(font->hfont);
        DeleteDC(font->hdc);
        ID3D10Device_Release(font->device);
        free(font);
    }
    return refcount;
}

static HRESULT WINAPI d3dx_font_GetDevice(ID3DX10Font *iface, ID3D10Device **device)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);

    TRACE("iface %p, device %p.\n", iface, device);

    if (!device) return D3DERR_INVALIDCALL;
    *device = font->device;
    ID3D10Device_AddRef(font->device);

    return S_OK;
}

static HRESULT WINAPI d3dx_font_GetDescA(ID3DX10Font *iface, D3DX10_FONT_DESCA *desc)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);

    TRACE("iface %p, desc %p.\n", iface, desc);

    if (!desc)
        return D3DERR_INVALIDCALL;

    memcpy(desc, &font->desc, FIELD_OFFSET(D3DX10_FONT_DESCA, FaceName));
    WideCharToMultiByte(CP_ACP, 0, font->desc.FaceName, -1, desc->FaceName,
            ARRAY_SIZE(desc->FaceName), NULL, NULL);

    return S_OK;
}

static HRESULT WINAPI d3dx_font_GetDescW(ID3DX10Font *iface, D3DX10_FONT_DESCW *desc)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);

    TRACE("iface %p, desc %p.\n", iface, desc);

    if (!desc)
        return D3DERR_INVALIDCALL;

    *desc = font->desc;

    return S_OK;
}

static BOOL WINAPI d3dx_font_GetTextMetricsA(ID3DX10Font *iface, TEXTMETRICA *metrics)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);

    TRACE("iface %p, metrics %p.\n", iface, metrics);

    return GetTextMetricsA(font->hdc, metrics);
}

static BOOL WINAPI d3dx_font_GetTextMetricsW(ID3DX10Font *iface, TEXTMETRICW *metrics)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);

    TRACE("iface %p, metrics %p.\n", iface, metrics);

    return GetTextMetricsW(font->hdc, metrics);
}

static HDC WINAPI d3dx_font_GetDC(ID3DX10Font *iface)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);

    TRACE("iface %p.\n", iface);

    return font->hdc;
}

static HRESULT WINAPI d3dx_font_GetGlyphData(ID3DX10Font *iface, UINT glyph,
        ID3D10ShaderResourceView **view, RECT *black_box, POINT *cell_inc)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);
    struct d3dx_glyph *current_glyph;
    struct wine_rb_entry *entry;
    HRESULT hr;

    TRACE("iface %p, glyph %u, view %p, black_box %p, cell_inc %p.\n",
          iface, glyph, view, black_box, cell_inc);

    hr = ID3DX10Font_PreloadGlyphs(iface, glyph, glyph);
    if (FAILED(hr))
        return hr;

    if (!(entry = wine_rb_get(&font->glyph_tree, ULongToPtr(glyph))))
        return D3DX10_ERR_INVALID_DATA;

    current_glyph = WINE_RB_ENTRY_VALUE(entry, struct d3dx_glyph, entry);
    if (cell_inc)
        *cell_inc = current_glyph->cell_inc;
    if (black_box)
        *black_box = current_glyph->black_box;
    if (view)
    {
        *view = current_glyph->view;
        if (*view)
            ID3D10ShaderResourceView_AddRef(*view);
    }
    return S_OK;
}

static HRESULT WINAPI d3dx_font_PreloadCharacters(ID3DX10Font *iface, UINT first, UINT last)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);
    unsigned int i, count, start, end;
    WORD *indices;
    WCHAR *chars;

    TRACE("iface %p, first %u, last %u.\n", iface, first, last);

    if (last < first)
        return S_OK;

    count = last - first + 1;
    indices = malloc(count * sizeof(*indices));
    if (!indices)
        return E_OUTOFMEMORY;

    chars = malloc(count * sizeof(*chars));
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
        ID3DX10Font_PreloadGlyphs(iface, start, end);
        start = end = indices[i];
    }
    ID3DX10Font_PreloadGlyphs(iface, start, end);

    free(chars);
    free(indices);

    return S_OK;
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

static void upload_glyph_texture(struct d3dx_font *font, struct d3dx_font_texture *texture)
{
    unsigned int level, size = font->texture_size, x, y, c;
    uint32_t *src = texture->pixels, *mip = NULL, *dst;

    ID3D10Device_UpdateSubresource(font->device, (ID3D10Resource *)texture->texture, 0, NULL,
            src, size * sizeof(*src), 0);
    if (font->texture_levels > 1 && !(mip = malloc((size / 2) * (size / 2) * sizeof(*mip))))
    {
        WARN("Failed to allocate the glyph texture mipmaps.\n");
        return;
    }

    for (level = 1; level < font->texture_levels; ++level)
    {
        unsigned int dst_size = size > 1 ? size / 2 : 1;

        dst = level == 1 ? mip : src;
        for (y = 0; y < dst_size; ++y)
        {
            for (x = 0; x < dst_size; ++x)
            {
                const uint32_t *s0 = &src[(y * 2) * size + x * 2], *s1 = s0 + (size > 1 ? size : 0);
                const unsigned int dx = size > 1 ? 1 : 0;
                uint32_t value = 0;

                for (c = 0; c < 32; c += 8)
                {
                    unsigned int sum = ((s0[0] >> c) & 0xff) + ((s0[dx] >> c) & 0xff)
                            + ((s1[0] >> c) & 0xff) + ((s1[dx] >> c) & 0xff);

                    value |= ((sum + 2) / 4) << c;
                }
                dst[y * dst_size + x] = value;
            }
        }
        ID3D10Device_UpdateSubresource(font->device, (ID3D10Resource *)texture->texture, level, NULL,
                dst, dst_size * sizeof(*dst), 0);
        src = dst;
        size = dst_size;
    }
    free(mip);
}

static HRESULT create_glyph_texture(struct d3dx_font *font)
{
    struct d3dx_font_texture *textures, *texture;
    D3D10_TEXTURE2D_DESC desc;
    HRESULT hr;

    if (!(textures = realloc(font->textures, (font->texture_count + 1) * sizeof(*textures))))
        return E_OUTOFMEMORY;
    font->textures = textures;
    texture = &font->textures[font->texture_count];
    memset(texture, 0, sizeof(*texture));

    if (!(texture->pixels = calloc((size_t)font->texture_size * font->texture_size, sizeof(*texture->pixels))))
        return E_OUTOFMEMORY;

    desc.Width = font->texture_size;
    desc.Height = font->texture_size;
    desc.MipLevels = font->texture_levels;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = D3D10_USAGE_DEFAULT;
    desc.BindFlags = D3D10_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;
    if (FAILED(hr = ID3D10Device_CreateTexture2D(font->device, &desc, NULL, &texture->texture)))
    {
        free(texture->pixels);
        return hr;
    }
    if (FAILED(hr = ID3D10Device_CreateShaderResourceView(font->device, (ID3D10Resource *)texture->texture,
            NULL, &texture->view)))
    {
        ID3D10Texture2D_Release(texture->texture);
        free(texture->pixels);
        return hr;
    }

    ++font->texture_count;
    font->texture_pos = 0;
    return S_OK;
}

/* The glyphs are stored in a grid filled in Morton order, around their
 * baseline at glyph_size * i + tmAscent and centered horizontally in their cell. */
static HRESULT WINAPI d3dx_font_PreloadGlyphs(ID3DX10Font *iface, UINT first, UINT last)
{
    static const MAT2 mat = { {0,1}, {0,0}, {0,0}, {0,1} };
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);
    struct d3dx_font_texture *current_texture = NULL;
    unsigned int size, stride, glyph, x, y;
    GLYPHMETRICS metrics, bitmap_metrics;
    int glyph_left, glyph_top, dst_x, dst_y;
    struct d3dx_glyph *current_glyph;
    unsigned int cell_x, cell_y;
    BOOL dirty = FALSE;
    BYTE *buffer;
    HRESULT hr;

    TRACE("iface %p, first %u, last %u.\n", iface, first, last);

    if (last < first)
        return S_OK;

    if (font->texture_count)
        current_texture = &font->textures[font->texture_count - 1];

    for (glyph = first; glyph <= last; ++glyph)
    {
        if (wine_rb_get(&font->glyph_tree, ULongToPtr(glyph)))
            continue;

        if (!(current_glyph = malloc(sizeof(*current_glyph))))
        {
            if (dirty)
                upload_glyph_texture(font, current_texture);
            return E_OUTOFMEMORY;
        }

        current_glyph->id = glyph;
        current_glyph->view = NULL;
        SetRectEmpty(&current_glyph->black_box);
        current_glyph->cell_inc.x = current_glyph->cell_inc.y = 0;
        wine_rb_put(&font->glyph_tree, ULongToPtr(current_glyph->id), &current_glyph->entry);

        size = GetGlyphOutlineW(font->hdc, glyph, GGO_GLYPH_INDEX | GGO_GRAY8_BITMAP, &bitmap_metrics, 0, NULL, &mat);
        if (size == GDI_ERROR)
        {
            WARN("GetGlyphOutlineW failed.\n");
            continue;
        }
        if (!size)
            continue;

        if (!(buffer = malloc(size)))
        {
            if (dirty)
                upload_glyph_texture(font, current_texture);
            return E_OUTOFMEMORY;
        }

        GetGlyphOutlineW(font->hdc, glyph, GGO_GLYPH_INDEX | GGO_GRAY8_BITMAP, &bitmap_metrics, size, buffer, &mat);
        if (GetGlyphOutlineW(font->hdc, glyph, GGO_GLYPH_INDEX | GGO_METRICS, &metrics, 0, NULL, &mat) == GDI_ERROR)
            metrics = bitmap_metrics;

        if (font->texture_pos == font->glyphs_per_texture)
        {
            if (dirty)
                upload_glyph_texture(font, current_texture);
            dirty = FALSE;
            if (FAILED(hr = create_glyph_texture(font)))
            {
                free(buffer);
                return hr;
            }
            current_texture = &font->textures[font->texture_count - 1];
        }
        assert(current_texture);
        assert(font->texture_pos < font->glyphs_per_texture);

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
        current_glyph->view = current_texture->view;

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
                current_texture->pixels[dst_y * font->texture_size + dst_x] =
                        (buffer[y * stride + x] * 255 / 64 << 24) | 0x00ffffffu;
            }
        }

        free(buffer);
        dirty = TRUE;
        ++font->texture_pos;
    }
    if (dirty)
        upload_glyph_texture(font, current_texture);

    return S_OK;
}

static HRESULT WINAPI d3dx_font_PreloadTextA(ID3DX10Font *iface, const char *string, INT count)
{
    WCHAR *wstr;
    HRESULT hr;
    int countW;

    TRACE("iface %p, string %s, count %d.\n", iface, debugstr_an(string, count), count);

    if (!string && !count)
        return S_OK;

    if (!string)
        return D3DERR_INVALIDCALL;

    countW = MultiByteToWideChar(CP_ACP, 0, string, count < 0 ? -1 : count, NULL, 0);

    if (!(wstr = malloc(countW * sizeof(*wstr))))
        return E_OUTOFMEMORY;

    MultiByteToWideChar(CP_ACP, 0, string, count < 0 ? -1 : count, wstr, countW);

    hr = ID3DX10Font_PreloadTextW(iface, wstr, count < 0 ? countW - 1 : countW);

    free(wstr);

    return hr;
}

static HRESULT WINAPI d3dx_font_PreloadTextW(ID3DX10Font *iface, const WCHAR *string, INT count)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);
    WORD *indices;
    int i;

    TRACE("iface %p, string %s, count %d.\n", iface, debugstr_wn(string, count), count);

    if (!string && !count)
        return S_OK;

    if (!string)
        return D3DERR_INVALIDCALL;

    if (count < 0)
        count = lstrlenW(string);

    indices = malloc(count * sizeof(*indices));
    if (!indices)
        return E_OUTOFMEMORY;

    GetGlyphIndicesW(font->hdc, string, count, indices, 0);

    for (i = 0; i < count; ++i)
        ID3DX10Font_PreloadGlyphs(iface, indices[i], indices[i]);

    free(indices);

    return S_OK;
}

static INT WINAPI d3dx_font_DrawTextA(ID3DX10Font *iface, ID3DX10Sprite *sprite,
        const char *string, INT count, RECT *rect, UINT format, D3DXCOLOR color)
{
    int ret, countW;
    WCHAR *wstr;

    TRACE("iface %p, sprite %p, string %s, count %d, rect %s, format %#x, color {%.8e,%.8e,%.8e,%8e}.\n",
            iface, sprite, debugstr_an(string, count), count, wine_dbgstr_rect(rect), format,
            color.r, color.g, color.b, color.a);

    if (!string || !count)
        return 0;

    if (!(countW = MultiByteToWideChar(CP_ACP, 0, string, count < 0 ? -1 : count, NULL, 0)))
        return 0;

    if (!(wstr = calloc(countW, sizeof(*wstr))))
        return 0;

    MultiByteToWideChar(CP_ACP, 0, string, count < 0 ? -1 : count, wstr, countW);

    ret = ID3DX10Font_DrawTextW(iface, sprite, wstr, count < 0 ? countW - 1 : countW,
                              rect, format, color);

    free(wstr);

    return ret;
}

static void word_break(HDC hdc, const WCHAR *str, unsigned int *str_len,
        unsigned int chars_fit, unsigned int *chars_used, SIZE *size)
{
    SCRIPT_LOGATTR *sla;
    SCRIPT_ANALYSIS sa;
    unsigned int i;

    *chars_used = 0;

    if (!(sla = malloc(*str_len * sizeof(*sla))))
        return;

    memset(&sa, 0, sizeof(sa));
    sa.eScript = SCRIPT_UNDEFINED;

    ScriptBreak(str, *str_len, &sa, sla);

    i = chars_fit;
    while (i > 0 && !sla[i].fSoftBreak)
        --i;

    if (!sla[i].fSoftBreak)
        i = chars_fit;

    *chars_used = i;
    if (sla[i].fWhiteSpace)
        ++(*chars_used);

    while (i > 0 && sla[i - 1].fWhiteSpace)
        --i;
    *str_len = i;

    GetTextExtentExPointW(hdc, str, *str_len, 0, NULL, NULL, size);
    free(sla);
}

static const WCHAR *read_line(HDC hdc, const WCHAR *str, unsigned int *count,
        WCHAR *dest, unsigned int *dest_len, int width, UINT format, SIZE *size)
{
    unsigned int orig_count = *count;
    unsigned int i = 0;
    int num_fit;

    *dest_len = 0;
    while (*count && (str[i] != '\n' || (format & DT_SINGLELINE)))
    {
        --(*count);
        if (str[i] != '\r' && str[i] != '\n')
            dest[(*dest_len)++] = str[i];
        ++i;
    }

    num_fit = 0;
    GetTextExtentExPointW(hdc, dest, *dest_len, width, &num_fit, NULL, size);

    if (num_fit < *dest_len && (format & DT_WORDBREAK))
    {
        unsigned int chars_used;

        word_break(hdc, dest, dest_len, num_fit, &chars_used, size);
        *count = orig_count - chars_used;
        i = chars_used;
    }

    if (*count && str[i] == '\n')
    {
        --(*count);
        ++i;
    }

    if (*count)
        return str + i;
    return NULL;
}

static int compute_rect(struct d3dx_font *font, const WCHAR *string, unsigned int count,
        WCHAR *line, RECT *rect, UINT format)
{
    int y, lh, width, top = rect->top;
    int max_width = 0;
    SIZE size;

    y = rect->top;
    lh = font->metrics.tmHeight;
    width = rect->right - rect->left;

    while (string)
    {
        unsigned int line_len;

        string = read_line(font->hdc, string, &count, line, &line_len, width, format, &size);

        if (size.cx > max_width)
            max_width = size.cx;

        y += lh;
        if (!(format & DT_NOCLIP) && (y > rect->bottom))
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

static void glyph_sprite(const struct d3dx_font *font, const RECT *black_box, float x, float y,
        ID3D10ShaderResourceView *view, const D3DXCOLOR *color, D3DX10_SPRITE *sprite)
{
    const float width = black_box->right - black_box->left, height = black_box->bottom - black_box->top;

    memset(sprite, 0, sizeof(*sprite));
    /* FIXME: the glyph quad is placed in pixel units with y growing downwards; native placement is unverified. */
    sprite->matWorld._11 = width;
    sprite->matWorld._22 = -height;
    sprite->matWorld._33 = 1.0f;
    sprite->matWorld._41 = x + width / 2.0f;
    sprite->matWorld._42 = y + height / 2.0f;
    sprite->matWorld._44 = 1.0f;
    sprite->TexCoord.x = (float)black_box->left / font->texture_size;
    sprite->TexCoord.y = (float)black_box->top / font->texture_size;
    sprite->TexSize.x = width / font->texture_size;
    sprite->TexSize.y = height / font->texture_size;
    sprite->ColorModulate = *color;
    sprite->pTexture = view;
    sprite->TextureIndex = 0;
}

static INT WINAPI d3dx_font_DrawTextW(ID3DX10Font *iface, ID3DX10Sprite *sprite,
        const WCHAR *string, INT in_count, RECT *rect, UINT format, D3DXCOLOR color)
{
    struct d3dx_font *font = impl_from_ID3DX10Font(iface);
    int lh, x, y, width, top, ret = 0;
    ID3DX10Sprite *target = sprite;
    BOOL failed = FALSE;
    unsigned int count;
    RECT r = {0};
    WCHAR *line;
    HRESULT hr;
    SIZE size;

    TRACE("iface %p, sprite %p, string %s, in_count %d, rect %s, format %#x, color {%.8e,%.8e,%.8e,%.8e}.\n",
            iface, sprite, debugstr_wn(string, in_count), in_count, wine_dbgstr_rect(rect),
            format, color.r, color.g, color.b, color.a);

    if (!string)
        return 0;

    count = in_count < 0 ? lstrlenW(string) : in_count;

    if (!count)
        return 0;

    if (format & DT_CALCRECT)
        format |= DT_NOCLIP;

    if (format & DT_SINGLELINE)
        format &= ~DT_WORDBREAK;

    if (!(line = malloc(count * sizeof(*line))))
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

        ret = compute_rect(font, string, count, line, rect, format);

        if (format & DT_CALCRECT)
        {
            free(line);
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
        if (FAILED(hr = D3DX10CreateSprite(font->device, 0, &target)))
        {
            WARN("Failed to create a sprite, hr %#lx.\n", hr);
            free(line);
            return 0;
        }
        /* TODO: set up the projection of the internal sprite. */
        ID3DX10Sprite_Begin(target, 0);
    }

    while (string)
    {
        unsigned int line_len, i;
        GCP_RESULTSW results;

        string = read_line(font->hdc, string, &count, line, &line_len, width, format, &size);

        if (format & DT_CENTER)
            x = (rect->left + rect->right - size.cx) / 2;
        else if (format & DT_RIGHT)
            x = rect->right - size.cx;
        else
            x = rect->left;

        memset(&results, 0, sizeof(results));
        results.nGlyphs = line_len;

        if (!(results.lpCaretPos = malloc(line_len * sizeof(*results.lpCaretPos))))
        {
            failed = TRUE;
            break;
        }
        if (!(results.lpGlyphs = malloc(line_len * sizeof(*results.lpGlyphs))))
        {
            free(results.lpCaretPos);
            failed = TRUE;
            break;
        }

        GetCharacterPlacementW(font->hdc, line, line_len, 0, &results, 0);

        hr = S_OK;
        for (i = 0; i < results.nGlyphs && SUCCEEDED(hr); ++i)
        {
            ID3D10ShaderResourceView *view;
            D3DX10_SPRITE glyph;
            POINT cell_inc;
            RECT black_box;
            float pos_x, pos_y;

            if (FAILED(ID3DX10Font_GetGlyphData(iface, results.lpGlyphs[i], &view, &black_box, &cell_inc)))
                continue;
            if (!view)
                continue;

            pos_x = cell_inc.x + x + results.lpCaretPos[i];
            pos_y = cell_inc.y + y;

            if (!(format & DT_NOCLIP))
            {
                if (pos_x > rect->right)
                {
                    ID3D10ShaderResourceView_Release(view);
                    continue;
                }

                if (pos_x + black_box.right - black_box.left > rect->right)
                    black_box.right = black_box.left + rect->right - pos_x;

                if (pos_y + black_box.bottom - black_box.top > rect->bottom)
                    black_box.bottom = black_box.top + rect->bottom - pos_y;
            }

            glyph_sprite(font, &black_box, pos_x, pos_y, view, &color, &glyph);
            hr = ID3DX10Sprite_DrawSpritesBuffered(target, &glyph, 1);
            ID3D10ShaderResourceView_Release(view);
        }

        free(results.lpCaretPos);
        free(results.lpGlyphs);
        if (FAILED(hr))
        {
            failed = TRUE;
            break;
        }

        y += lh;
        if (!(DT_NOCLIP & format) && (y > rect->bottom))
            break;
    }

    if (!failed)
        ret = y - top;

    if (target != sprite)
    {
        ID3DX10Sprite_End(target);
        ID3DX10Sprite_Release(target);
    }

    free(line);

    return ret;
}

static const ID3DX10FontVtbl d3dx_font_vtbl =
{
    /*** IUnknown methods ***/
    d3dx_font_QueryInterface,
    d3dx_font_AddRef,
    d3dx_font_Release,
    /*** ID3DX10Font methods ***/
    d3dx_font_GetDevice,
    d3dx_font_GetDescA,
    d3dx_font_GetDescW,
    d3dx_font_GetTextMetricsA,
    d3dx_font_GetTextMetricsW,
    d3dx_font_GetDC,
    d3dx_font_GetGlyphData,
    d3dx_font_PreloadCharacters,
    d3dx_font_PreloadGlyphs,
    d3dx_font_PreloadTextA,
    d3dx_font_PreloadTextW,
    d3dx_font_DrawTextA,
    d3dx_font_DrawTextW,
};

HRESULT WINAPI D3DX10CreateFontA(ID3D10Device *device, INT height, UINT width, UINT weight,
        UINT miplevels, BOOL italic, UINT charset, UINT precision, UINT quality,
        UINT pitchandfamily, const char *facename, ID3DX10Font **font)
{
    D3DX10_FONT_DESCA desc;

    TRACE("device %p, height %d, width %u, weight %u, miplevels %u, italic %#x, charset %u, "
            "precision %u, quality %u, pitchandfamily %u, facename %s, font %p.\n",
            device, height, width, weight, miplevels, italic, charset, precision, quality,
            pitchandfamily, debugstr_a(facename), font);

    if (!device || !font)
        return D3DERR_INVALIDCALL;

    desc.Height = height;
    desc.Width = width;
    desc.Weight = weight;
    desc.MipLevels = miplevels;
    desc.Italic = italic;
    desc.CharSet = charset;
    desc.OutputPrecision = precision;
    desc.Quality = quality;
    desc.PitchAndFamily = pitchandfamily;
    if (facename)
        lstrcpyA(desc.FaceName, facename);
    else
        desc.FaceName[0] = 0;

    return D3DX10CreateFontIndirectA(device, &desc, font);
}

HRESULT WINAPI D3DX10CreateFontW(ID3D10Device *device, INT height, UINT width, UINT weight,
        UINT miplevels, BOOL italic, UINT charset, UINT precision, UINT quality,
        UINT pitchandfamily, const WCHAR *facename, ID3DX10Font **font)
{
    D3DX10_FONT_DESCW desc;

    TRACE("device %p, height %d, width %u, weight %u, miplevels %u, italic %#x, charset %u, "
            "precision %u, quality %u, pitchandfamily %u, facename %s, font %p.\n",
            device, height, width, weight, miplevels, italic, charset, precision, quality,
            pitchandfamily, debugstr_w(facename), font);

    if (!device || !font)
        return D3DERR_INVALIDCALL;

    desc.Height = height;
    desc.Width = width;
    desc.Weight = weight;
    desc.MipLevels = miplevels;
    desc.Italic = italic;
    desc.CharSet = charset;
    desc.OutputPrecision = precision;
    desc.Quality = quality;
    desc.PitchAndFamily = pitchandfamily;
    if (facename)
        lstrcpyW(desc.FaceName, facename);
    else
        desc.FaceName[0] = '\0';

    return D3DX10CreateFontIndirectW(device, &desc, font);
}

HRESULT WINAPI D3DX10CreateFontIndirectA(ID3D10Device *device, const D3DX10_FONT_DESCA *desc,
        ID3DX10Font **font)
{
    D3DX10_FONT_DESCW descW;

    TRACE("device %p, desc %p, font %p.\n", device, desc, font);

    if (!device || !desc || !font)
        return D3DERR_INVALIDCALL;

    memcpy(&descW, desc, FIELD_OFFSET(D3DX10_FONT_DESCA, FaceName));
    MultiByteToWideChar(CP_ACP, 0, desc->FaceName, -1, descW.FaceName, ARRAY_SIZE(descW.FaceName));
    return D3DX10CreateFontIndirectW(device, &descW, font);
}

HRESULT WINAPI D3DX10CreateFontIndirectW(ID3D10Device *device, const D3DX10_FONT_DESCW *desc,
        ID3DX10Font **font)
{
    struct d3dx_font *object;

    TRACE("device %p, desc %p, font %p.\n", device, desc, font);

    if (!device || !desc || !font)
        return D3DERR_INVALIDCALL;

    *font = NULL;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->hdc = CreateCompatibleDC(NULL);
    if (!object->hdc)
    {
        free(object);
        return E_FAIL;
    }

    object->hfont = CreateFontW(desc->Height, desc->Width, 0, 0, desc->Weight, desc->Italic, FALSE, FALSE, desc->CharSet,
            desc->OutputPrecision, CLIP_DEFAULT_PRECIS, desc->Quality, desc->PitchAndFamily, desc->FaceName);
    if (!object->hfont)
    {
        DeleteDC(object->hdc);
        free(object);
        return E_FAIL;
    }
    SelectObject(object->hdc, object->hfont);

    if (!GetTextMetricsW(object->hdc, &object->metrics))
    {
        DeleteObject(object->hfont);
        DeleteDC(object->hdc);
        free(object);
        return E_FAIL;
    }

    object->glyph_size = 1;
    while (object->glyph_size < (unsigned int)object->metrics.tmHeight)
        object->glyph_size <<= 1;

    object->texture_size = object->glyph_size;
    if (object->glyph_size < 256)
        object->texture_size = object->texture_size * 16 < 256 ? object->texture_size * 16 : 256;

    object->texture_levels = 1;
    while ((1u << (object->texture_levels - 1)) < object->glyph_size)
        ++object->texture_levels;

    object->glyphs_per_texture = object->texture_size * object->texture_size
            / (object->glyph_size * object->glyph_size);
    object->texture_pos = object->glyphs_per_texture;
    wine_rb_init(&object->glyph_tree, glyph_rb_compare);

    object->ID3DX10Font_iface.lpVtbl = &d3dx_font_vtbl;
    object->refcount = 1;
    object->device = device;
    object->desc = *desc;
    ID3D10Device_AddRef(device);

    *font = &object->ID3DX10Font_iface;

    return S_OK;
}
