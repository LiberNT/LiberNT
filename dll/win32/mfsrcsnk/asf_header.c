/*
 * PROJECT:     LiberNT Media Foundation sources and sinks
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ASF header language list lookup
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <stdlib.h>
#include <string.h>

#include "mfsrcsnk_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(mfplat);

#define ASF_OBJECT_HEADER_SIZE 24
#define ASF_HEADER_OBJECT_SIZE 30
#define ASF_HEADER_MAX_SIZE 0x100000

static const GUID asf_header_object = {0x75b22630, 0x668e, 0x11cf, {0xa6, 0xd9, 0x00, 0xaa, 0x00, 0x62, 0xce, 0x6c}};
static const GUID asf_stream_properties_object = {0xb7dc0791, 0xa9b7, 0x11cf, {0x8e, 0xe6, 0x00, 0xc0, 0x0c, 0x20, 0x53, 0x65}};
static const GUID asf_header_extension_object = {0x5fbf03b5, 0xa92e, 0x11cf, {0x8e, 0xe3, 0x00, 0xc0, 0x0c, 0x20, 0x53, 0x65}};
static const GUID asf_language_list_object = {0x7c4346a9, 0xefe0, 0x4bfc, {0xb2, 0x29, 0x39, 0x3e, 0xde, 0x41, 0x5c, 0x85}};
static const GUID asf_extended_stream_properties_object = {0x14e6a5cb, 0xc672, 0x4332, {0x83, 0x99, 0xa9, 0x69, 0x52, 0x06, 0x5b, 0x5a}};

struct asf_languages
{
    const BYTE *language_list;
    UINT64 language_list_size;
    UINT stream_number;
    INT language_index;
};

static UINT16 asf_read_u16(const BYTE *data)
{
    return data[0] | (data[1] << 8);
}

static UINT64 asf_read_u64(const BYTE *data)
{
    UINT64 value = 0;
    int i;

    for (i = 7; i >= 0; i--)
        value = (value << 8) | data[i];
    return value;
}

static BOOL asf_next_object(const BYTE *data, UINT64 size, UINT64 *offset, const GUID **guid, UINT64 *object_size)
{
    UINT64 length;

    if (size - *offset < ASF_OBJECT_HEADER_SIZE)
        return FALSE;
    length = asf_read_u64(data + *offset + sizeof(GUID));
    if (length < ASF_OBJECT_HEADER_SIZE || length > size - *offset)
        return FALSE;

    *guid = (const GUID *)(data + *offset);
    *object_size = length;
    return TRUE;
}

static void asf_parse_extension_objects(const BYTE *data, UINT64 size, struct asf_languages *languages)
{
    UINT64 offset = 0, object_size;
    const GUID *guid;

    for (; asf_next_object(data, size, &offset, &guid, &object_size); offset += object_size)
    {
        const BYTE *object = data + offset;

        if (IsEqualGUID(guid, &asf_language_list_object) && object_size >= ASF_OBJECT_HEADER_SIZE + 2)
        {
            languages->language_list = object + ASF_OBJECT_HEADER_SIZE;
            languages->language_list_size = object_size - ASF_OBJECT_HEADER_SIZE;
        }
        else if (IsEqualGUID(guid, &asf_extended_stream_properties_object) && object_size >= ASF_OBJECT_HEADER_SIZE + 52
                && asf_read_u16(object + ASF_OBJECT_HEADER_SIZE + 48) == languages->stream_number)
        {
            languages->language_index = asf_read_u16(object + ASF_OBJECT_HEADER_SIZE + 50);
        }
    }
}

static HRESULT asf_find_language(const BYTE *data, UINT64 size, UINT index, WCHAR *buffer, UINT buffer_size)
{
    struct asf_languages languages = {0};
    UINT64 offset = ASF_HEADER_OBJECT_SIZE, object_size, entry;
    UINT stream_index = 0, count, i, length;
    const GUID *guid;

    languages.stream_number = -1;
    languages.language_index = -1;

    for (; asf_next_object(data, size, &offset, &guid, &object_size); offset += object_size)
    {
        const BYTE *object = data + offset;

        if (IsEqualGUID(guid, &asf_stream_properties_object) && object_size >= ASF_OBJECT_HEADER_SIZE + 50
                && stream_index++ == index)
            languages.stream_number = asf_read_u16(object + ASF_OBJECT_HEADER_SIZE + 48) & 0x7f;
    }

    /* TODO: map streams declared only inside Extended Stream Properties objects */
    if (languages.stream_number == -1)
        return E_FAIL;

    offset = ASF_HEADER_OBJECT_SIZE;
    for (; asf_next_object(data, size, &offset, &guid, &object_size); offset += object_size)
    {
        if (IsEqualGUID(guid, &asf_header_extension_object) && object_size >= ASF_OBJECT_HEADER_SIZE + 22)
            asf_parse_extension_objects(data + offset + ASF_OBJECT_HEADER_SIZE + 22,
                    object_size - ASF_OBJECT_HEADER_SIZE - 22, &languages);
    }

    if (!languages.language_list || languages.language_index == -1)
        return E_FAIL;

    count = asf_read_u16(languages.language_list);
    if ((UINT)languages.language_index >= count)
        return E_FAIL;

    for (i = 0, entry = 2; i < count; i++)
    {
        if (entry >= languages.language_list_size)
            return E_FAIL;
        length = languages.language_list[entry];
        if (length > languages.language_list_size - entry - 1)
            return E_FAIL;
        if (i == (UINT)languages.language_index)
        {
            const BYTE *string = languages.language_list + entry + 1;
            UINT chars = length / sizeof(WCHAR), j;

            if (chars >= buffer_size)
                chars = buffer_size - 1;
            for (j = 0; j < chars; j++)
                buffer[j] = asf_read_u16(string + j * sizeof(WCHAR));
            buffer[j] = 0;
            return buffer[0] ? S_OK : E_FAIL;
        }
        entry += 1 + length;
    }

    return E_FAIL;
}

HRESULT asf_get_stream_language(IMFByteStream *stream, UINT index, WCHAR *buffer, UINT buffer_size)
{
    BYTE header[ASF_HEADER_OBJECT_SIZE], *data;
    QWORD position;
    UINT64 size;
    ULONG read;
    HRESULT hr;

    if (!buffer_size)
        return E_INVALIDARG;

    if (FAILED(hr = IMFByteStream_GetCurrentPosition(stream, &position)))
        return hr;

    if (FAILED(hr = IMFByteStream_SetCurrentPosition(stream, 0))
            || FAILED(hr = IMFByteStream_Read(stream, header, sizeof(header), &read)))
    {
        IMFByteStream_SetCurrentPosition(stream, position);
        return hr;
    }

    size = asf_read_u64(header + sizeof(GUID));
    if (read != sizeof(header) || !IsEqualGUID((const GUID *)header, &asf_header_object)
            || size < ASF_HEADER_OBJECT_SIZE || size > ASF_HEADER_MAX_SIZE)
    {
        IMFByteStream_SetCurrentPosition(stream, position);
        return E_FAIL;
    }

    if (!(data = malloc(size)))
    {
        IMFByteStream_SetCurrentPosition(stream, position);
        return E_OUTOFMEMORY;
    }

    memcpy(data, header, sizeof(header));
    hr = IMFByteStream_Read(stream, data + sizeof(header), size - sizeof(header), &read);
    if (SUCCEEDED(hr) && read != size - sizeof(header))
        hr = E_FAIL;
    if (SUCCEEDED(hr))
        hr = asf_find_language(data, size, index, buffer, buffer_size);

    free(data);
    IMFByteStream_SetCurrentPosition(stream, position);
    TRACE("index %u, hr %#lx, language %s\n", index, hr, SUCCEEDED(hr) ? debugstr_w(buffer) : "");
    return hr;
}
