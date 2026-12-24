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

#pragma once

#include <assert.h>
#include <wctype.h>
#include "usp10.h"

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

static void get_line_extents(HDC hdc, const TEXTMETRICW *metrics, const WCHAR *str, unsigned int len, int *ends)
{
    int x = 0, tab_width = 8 * metrics->tmAveCharWidth;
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
        if (!GetTextExtentExPointW(hdc, str + start, i - start, 0, NULL, ends + start, &size))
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

static const WCHAR *read_line(HDC hdc, const TEXTMETRICW *metrics, const WCHAR *str, unsigned int *count,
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

    get_line_extents(hdc, metrics, buffers->line, *dest_len, buffers->ends);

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

static int compute_rect(HDC hdc, const TEXTMETRICW *metrics, const WCHAR *string, unsigned int count,
        struct text_buffers *buffers, RECT *rect, DWORD format)
{
    int y, lh, width, top = rect->top;
    int max_width = 0, line_width;
    BOOL word_start = TRUE;
    enum line_end end;

    y = rect->top;
    lh = metrics->tmHeight;
    width = rect->right - rect->left;

    while (string)
    {
        unsigned int line_len;

        string = read_line(hdc, metrics, string, &count, buffers, &line_len, width, format, &line_width, &end, &word_start);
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
