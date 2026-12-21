/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Advanced Systems Format container parser
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "asf.h"
#include "winerror.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

static const GUID ASF_Header_Object = {0x75b22630, 0x668e, 0x11cf, {0xa6, 0xd9, 0x00, 0xaa, 0x00, 0x62, 0xce, 0x6c}};
static const GUID ASF_Data_Object = {0x75b22636, 0x668e, 0x11cf, {0xa6, 0xd9, 0x00, 0xaa, 0x00, 0x62, 0xce, 0x6c}};
static const GUID ASF_File_Properties_Object = {0x8cabdca1, 0xa947, 0x11cf, {0x8e, 0xe4, 0x00, 0xc0, 0x0c, 0x20, 0x53, 0x65}};
static const GUID ASF_Stream_Properties_Object = {0xb7dc0791, 0xa9b7, 0x11cf, {0x8e, 0xe6, 0x00, 0xc0, 0x0c, 0x20, 0x53, 0x65}};
static const GUID ASF_Header_Extension_Object = {0x5fbf03b5, 0xa92e, 0x11cf, {0x8e, 0xe3, 0x00, 0xc0, 0x0c, 0x20, 0x53, 0x65}};
static const GUID ASF_Codec_List_Object = {0x86d15240, 0x311d, 0x11d0, {0xa3, 0xa4, 0x00, 0xa0, 0xc9, 0x03, 0x48, 0xf6}};
static const GUID ASF_Extended_Stream_Properties_Object = {0x14e6a5cb, 0xc672, 0x4332, {0x83, 0x99, 0xa9, 0x69, 0x52, 0x06, 0x5b, 0x5a}};
static const GUID ASF_Language_List_Object = {0x7c4346a9, 0xefe0, 0x4bfc, {0xb2, 0x29, 0x39, 0x3e, 0xde, 0x41, 0x5c, 0x85}};
static const GUID ASF_Audio_Media = {0xf8699e40, 0x5b4d, 0x11cf, {0xa8, 0xfd, 0x00, 0x80, 0x5f, 0x5c, 0x44, 0x2b}};
static const GUID ASF_Video_Media = {0xbc19efc0, 0x5b4d, 0x11cf, {0xa8, 0xfd, 0x00, 0x80, 0x5f, 0x5c, 0x44, 0x2b}};
static const GUID ASF_Audio_Spread = {0xbfc3cd50, 0x618f, 0x11cf, {0x8b, 0xb2, 0x00, 0xaa, 0x00, 0xb4, 0xe2, 0x20}};
static const GUID ASF_Payload_Extension_System_Sample_Duration = {0xc6bd9450, 0x867f, 0x4907, {0x83, 0xa3, 0xc7, 0x79, 0x21, 0xb7, 0x33, 0xad}};

#define ASF_OBJECT_HEADER_SIZE 24
#define ASF_HEADER_OBJECT_SIZE 30
#define ASF_DATA_OBJECT_SIZE 50
#define ASF_MAX_HEADER_SIZE (64 * 1024 * 1024)

struct asf_cursor
{
    const BYTE *data;
    SIZE_T size;
    SIZE_T pos;
    BOOL error;
};

static void cursor_init(struct asf_cursor *cursor, const BYTE *data, SIZE_T size)
{
    cursor->data = data;
    cursor->size = size;
    cursor->pos = 0;
    cursor->error = FALSE;
}

static SIZE_T cursor_left(const struct asf_cursor *cursor)
{
    assert(cursor->pos <= cursor->size);
    return cursor->size - cursor->pos;
}

static const BYTE *cursor_take(struct asf_cursor *cursor, SIZE_T size)
{
    const BYTE *ret;

    if (cursor->error || cursor_left(cursor) < size)
    {
        cursor->error = TRUE;
        return NULL;
    }
    ret = cursor->data + cursor->pos;
    cursor->pos += size;
    return ret;
}

static BYTE cursor_byte(struct asf_cursor *cursor)
{
    const BYTE *p = cursor_take(cursor, 1);
    return p ? p[0] : 0;
}

static WORD cursor_word(struct asf_cursor *cursor)
{
    const BYTE *p = cursor_take(cursor, 2);
    return p ? (WORD)(p[0] | (p[1] << 8)) : 0;
}

static DWORD cursor_dword(struct asf_cursor *cursor)
{
    const BYTE *p = cursor_take(cursor, 4);
    return p ? (DWORD)p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24) : 0;
}

static UINT64 cursor_qword(struct asf_cursor *cursor)
{
    UINT64 low = cursor_dword(cursor);
    UINT64 high = cursor_dword(cursor);
    return low | (high << 32);
}

static void cursor_guid(struct asf_cursor *cursor, GUID *guid)
{
    const BYTE *p = cursor_take(cursor, sizeof(*guid));

    if (p)
        memcpy(guid, p, sizeof(*guid));
    else
        memset(guid, 0, sizeof(*guid));
}

static DWORD cursor_sized(struct asf_cursor *cursor, unsigned int type)
{
    switch (type & 3)
    {
        case 1: return cursor_byte(cursor);
        case 2: return cursor_word(cursor);
        case 3: return cursor_dword(cursor);
        default: return 0;
    }
}

static WCHAR *dup_string(const BYTE *data, SIZE_T chars)
{
    WCHAR *ret;

    if (!(ret = calloc(chars + 1, sizeof(WCHAR))))
        return NULL;
    memcpy(ret, data, chars * sizeof(WCHAR));
    ret[chars] = 0;
    return ret;
}

static struct asf_stream_props *get_or_add_stream(struct asf_file *file, WORD number)
{
    struct asf_stream_props *streams;
    unsigned int i;

    for (i = 0; i < file->stream_count; ++i)
    {
        if (file->streams[i].number == number)
            return &file->streams[i];
    }

    if (file->stream_count >= ASF_MAX_STREAMS)
        return NULL;
    if (!(streams = realloc(file->streams, (file->stream_count + 1) * sizeof(*streams))))
        return NULL;
    file->streams = streams;
    memset(&streams[file->stream_count], 0, sizeof(*streams));
    streams[file->stream_count].number = number;
    streams[file->stream_count].duration_extension_index = 0xffff;
    return &streams[file->stream_count++];
}

static HRESULT parse_file_properties(struct asf_file *file, struct asf_cursor *cursor)
{
    GUID file_id;

    cursor_guid(cursor, &file_id);
    file->file_size = cursor_qword(cursor);
    file->creation_date = cursor_qword(cursor);
    file->packet_count = cursor_qword(cursor);
    file->play_duration = cursor_qword(cursor);
    file->send_duration = cursor_qword(cursor);
    file->preroll = cursor_qword(cursor);
    file->flags = cursor_dword(cursor);
    file->packet_size = cursor_dword(cursor);
    if (cursor_dword(cursor) != file->packet_size)
    {
        WARN("Variable packet sizes are not valid ASF.\n");
        return E_FAIL;
    }
    file->max_bitrate = cursor_dword(cursor);
    if (cursor->error)
        return E_FAIL;
    if (!file->packet_size)
        return E_FAIL;
    return S_OK;
}

static HRESULT parse_stream_properties(struct asf_file *file, struct asf_cursor *cursor)
{
    GUID type, ec_type;
    DWORD type_size, ec_size;
    struct asf_stream_props *stream;
    const BYTE *type_data, *ec_data;
    WORD flags;

    cursor_guid(cursor, &type);
    cursor_guid(cursor, &ec_type);
    cursor_qword(cursor);
    type_size = cursor_dword(cursor);
    ec_size = cursor_dword(cursor);
    flags = cursor_word(cursor);
    cursor_dword(cursor);
    type_data = cursor_take(cursor, type_size);
    ec_data = cursor_take(cursor, ec_size);
    if (cursor->error)
        return E_FAIL;

    if (!(flags & 0x7f))
    {
        WARN("Invalid stream number 0.\n");
        return E_FAIL;
    }

    if (!(stream = get_or_add_stream(file, flags & 0x7f)))
        return E_OUTOFMEMORY;

    if (stream->type_data)
    {
        WARN("Duplicate properties for stream %u.\n", stream->number);
        return E_FAIL;
    }

    stream->type = type;
    stream->encrypted = !!(flags & 0x8000);
    if (IsEqualGUID(&type, &ASF_Audio_Media))
        stream->kind = ASF_STREAM_AUDIO;
    else if (IsEqualGUID(&type, &ASF_Video_Media))
        stream->kind = ASF_STREAM_VIDEO;
    else
        stream->kind = ASF_STREAM_OTHER;

    if (!(stream->type_data = malloc(type_size ? type_size : 1)))
        return E_OUTOFMEMORY;
    memcpy(stream->type_data, type_data, type_size);
    stream->type_data_size = type_size;

    stream->spread_span = 1;
    if (IsEqualGUID(&ec_type, &ASF_Audio_Spread) && ec_size >= 5)
    {
        struct asf_cursor ec;

        cursor_init(&ec, ec_data, ec_size);
        stream->spread_span = cursor_byte(&ec);
        stream->spread_packet_size = cursor_word(&ec);
        stream->spread_chunk_size = cursor_word(&ec);
        if (!stream->spread_span)
            stream->spread_span = 1;
    }

    return S_OK;
}

static HRESULT parse_extended_stream_properties(struct asf_file *file, struct asf_cursor *cursor)
{
    struct asf_stream_props props, *stream;
    WORD name_count, extension_count, i;
    UINT64 start, end, frame_time;
    DWORD bitrate, max_object;
    WORD number, language;

    start = cursor_qword(cursor);
    end = cursor_qword(cursor);
    bitrate = cursor_dword(cursor);
    cursor_dword(cursor);
    cursor_dword(cursor);
    cursor_dword(cursor);
    cursor_dword(cursor);
    cursor_dword(cursor);
    max_object = cursor_dword(cursor);
    cursor_dword(cursor);
    number = cursor_word(cursor);
    language = cursor_word(cursor);
    frame_time = cursor_qword(cursor);
    name_count = cursor_word(cursor);
    extension_count = cursor_word(cursor);
    if (cursor->error)
        return E_FAIL;

    memset(&props, 0, sizeof(props));
    props.duration_extension_index = 0xffff;

    for (i = 0; i < name_count; ++i)
    {
        WORD length;

        cursor_word(cursor);
        length = cursor_word(cursor);
        cursor_take(cursor, length);
    }

    for (i = 0; i < extension_count; ++i)
    {
        GUID id;
        WORD size;
        DWORD info_size;

        cursor_guid(cursor, &id);
        size = cursor_word(cursor);
        info_size = cursor_dword(cursor);
        cursor_take(cursor, info_size);
        if (cursor->error)
            return E_FAIL;
        if (i < ARRAY_SIZE(props.extension_sizes))
        {
            props.extension_sizes[i] = size;
            if (IsEqualGUID(&id, &ASF_Payload_Extension_System_Sample_Duration) && size == sizeof(WORD))
                props.duration_extension_index = i;
        }
    }

    if (cursor->error)
        return E_FAIL;

    if (extension_count > ARRAY_SIZE(props.extension_sizes))
    {
        /* TODO: payload extension systems past the sixteenth one */
        FIXME("Stream %u has %u payload extension systems.\n", number, extension_count);
        extension_count = ARRAY_SIZE(props.extension_sizes);
        props.duration_extension_index = 0xffff;
    }

    if (cursor_left(cursor) >= ASF_OBJECT_HEADER_SIZE)
    {
        struct asf_cursor child;
        GUID id;
        UINT64 size;

        cursor_guid(cursor, &id);
        size = cursor_qword(cursor);
        if (IsEqualGUID(&id, &ASF_Stream_Properties_Object) && size >= ASF_OBJECT_HEADER_SIZE
                && size - ASF_OBJECT_HEADER_SIZE <= cursor_left(cursor))
        {
            HRESULT hr;

            cursor_init(&child, cursor_take(cursor, (SIZE_T)size - ASF_OBJECT_HEADER_SIZE),
                    (SIZE_T)size - ASF_OBJECT_HEADER_SIZE);
            if (FAILED(hr = parse_stream_properties(file, &child)))
                return hr;
        }
    }

    if (!number || number > 0x7f)
        return E_FAIL;
    if (!(stream = get_or_add_stream(file, number)))
        return E_OUTOFMEMORY;

    stream->has_extended = TRUE;
    stream->start_time = start;
    stream->end_time = end;
    stream->data_bitrate = bitrate;
    stream->max_object_size = max_object;
    stream->language_index = language;
    stream->avg_time_per_frame = frame_time;
    stream->extension_count = extension_count;
    memcpy(stream->extension_sizes, props.extension_sizes, sizeof(stream->extension_sizes));
    stream->duration_extension_index = props.duration_extension_index;
    return S_OK;
}

static HRESULT parse_language_list(struct asf_file *file, struct asf_cursor *cursor)
{
    WORD count, i;

    if (file->languages)
    {
        WARN("Duplicate language list.\n");
        return S_OK;
    }

    count = cursor_word(cursor);
    if (cursor->error)
        return E_FAIL;
    if (!count)
        return S_OK;
    if (!(file->languages = calloc(count, sizeof(*file->languages))))
        return E_OUTOFMEMORY;

    for (i = 0; i < count; ++i)
    {
        BYTE length = cursor_byte(cursor);
        const BYTE *data = cursor_take(cursor, length);

        if (cursor->error)
            return E_FAIL;
        if (!(file->languages[i] = dup_string(data, length / sizeof(WCHAR))))
            return E_OUTOFMEMORY;
        file->language_count = i + 1;
    }
    return S_OK;
}

static HRESULT parse_codec_list(struct asf_file *file, struct asf_cursor *cursor)
{
    GUID reserved;
    DWORD count, i;

    if (file->codecs)
    {
        WARN("Duplicate codec list.\n");
        return S_OK;
    }

    cursor_guid(cursor, &reserved);
    count = cursor_dword(cursor);
    if (cursor->error)
        return E_FAIL;
    if (!count)
        return S_OK;
    if (count > cursor_left(cursor) / 8)
        return E_FAIL;
    if (!(file->codecs = calloc(count, sizeof(*file->codecs))))
        return E_OUTOFMEMORY;

    for (i = 0; i < count; ++i)
    {
        struct asf_codec_entry *codec = &file->codecs[i];
        const BYTE *data;
        WORD length;

        codec->type = cursor_word(cursor);
        length = cursor_word(cursor);
        data = cursor_take(cursor, length * sizeof(WCHAR));
        if (cursor->error)
            return E_FAIL;
        if (!(codec->name = dup_string(data, length)))
            return E_OUTOFMEMORY;
        file->codec_count = i + 1;

        length = cursor_word(cursor);
        data = cursor_take(cursor, length * sizeof(WCHAR));
        if (cursor->error)
            return E_FAIL;
        if (!(codec->description = dup_string(data, length)))
            return E_OUTOFMEMORY;

        length = cursor_word(cursor);
        data = cursor_take(cursor, length);
        if (cursor->error)
            return E_FAIL;
        if (!(codec->info = malloc(length ? length : 1)))
            return E_OUTOFMEMORY;
        memcpy(codec->info, data, length);
        codec->info_size = length;
    }
    return S_OK;
}

static HRESULT parse_objects(struct asf_file *file, struct asf_cursor *cursor, BOOL extension);

static HRESULT parse_header_extension(struct asf_file *file, struct asf_cursor *cursor)
{
    struct asf_cursor child;
    GUID reserved1;
    DWORD size;

    cursor_guid(cursor, &reserved1);
    cursor_word(cursor);
    size = cursor_dword(cursor);
    if (cursor->error || size > cursor_left(cursor))
        return E_FAIL;

    cursor_init(&child, cursor_take(cursor, size), size);
    return parse_objects(file, &child, TRUE);
}

static HRESULT parse_objects(struct asf_file *file, struct asf_cursor *cursor, BOOL extension)
{
    HRESULT hr = S_OK;

    while (SUCCEEDED(hr) && cursor_left(cursor) >= ASF_OBJECT_HEADER_SIZE)
    {
        struct asf_cursor child;
        UINT64 size;
        GUID id;

        cursor_guid(cursor, &id);
        size = cursor_qword(cursor);
        if (size < ASF_OBJECT_HEADER_SIZE || size - ASF_OBJECT_HEADER_SIZE > cursor_left(cursor))
        {
            WARN("Invalid object size %I64u.\n", size);
            return E_FAIL;
        }
        cursor_init(&child, cursor_take(cursor, (SIZE_T)size - ASF_OBJECT_HEADER_SIZE),
                (SIZE_T)size - ASF_OBJECT_HEADER_SIZE);

        if (!extension && IsEqualGUID(&id, &ASF_File_Properties_Object))
            hr = parse_file_properties(file, &child);
        else if (!extension && IsEqualGUID(&id, &ASF_Stream_Properties_Object))
            hr = parse_stream_properties(file, &child);
        else if (!extension && IsEqualGUID(&id, &ASF_Header_Extension_Object))
            hr = parse_header_extension(file, &child);
        else if (!extension && IsEqualGUID(&id, &ASF_Codec_List_Object))
            hr = parse_codec_list(file, &child);
        else if (extension && IsEqualGUID(&id, &ASF_Extended_Stream_Properties_Object))
            hr = parse_extended_stream_properties(file, &child);
        else if (extension && IsEqualGUID(&id, &ASF_Language_List_Object))
            hr = parse_language_list(file, &child);
        else
            TRACE("Skipping object %s.\n", wine_dbgstr_guid(&id));
    }

    if (SUCCEEDED(hr) && cursor_left(cursor))
        TRACE("Ignoring %Iu trailing bytes.\n", cursor_left(cursor));
    return hr;
}

static int __cdecl compare_streams(const void *a, const void *b)
{
    const struct asf_stream_props *x = a, *y = b;
    return (int)x->number - (int)y->number;
}

HRESULT asf_parse_header(struct asf_file *file, asf_read_callback read, void *context, UINT64 file_size)
{
    BYTE header[ASF_HEADER_OBJECT_SIZE], data_header[ASF_DATA_OBJECT_SIZE];
    struct asf_cursor cursor;
    unsigned int i, j;
    UINT64 header_size;
    BYTE *buffer;
    GUID id;
    HRESULT hr;

    memset(file, 0, sizeof(*file));

    if (file_size < ASF_HEADER_OBJECT_SIZE + ASF_DATA_OBJECT_SIZE)
        return E_FAIL;
    if (FAILED(hr = read(context, 0, header, sizeof(header))))
        return hr;

    cursor_init(&cursor, header, sizeof(header));
    cursor_guid(&cursor, &id);
    header_size = cursor_qword(&cursor);
    if (!IsEqualGUID(&id, &ASF_Header_Object))
    {
        WARN("Not an ASF file.\n");
        return E_FAIL;
    }
    if (header_size < ASF_HEADER_OBJECT_SIZE || header_size > ASF_MAX_HEADER_SIZE
            || header_size + ASF_DATA_OBJECT_SIZE > file_size)
    {
        WARN("Invalid header size %I64u.\n", header_size);
        return E_FAIL;
    }

    if (!(buffer = malloc((SIZE_T)header_size)))
        return E_OUTOFMEMORY;
    if (FAILED(hr = read(context, 0, buffer, (UINT32)header_size)))
    {
        free(buffer);
        return hr;
    }

    cursor_init(&cursor, buffer + ASF_HEADER_OBJECT_SIZE, (SIZE_T)header_size - ASF_HEADER_OBJECT_SIZE);
    hr = parse_objects(file, &cursor, FALSE);
    free(buffer);
    if (FAILED(hr))
    {
        asf_free_file(file);
        return hr;
    }

    if (!file->packet_size)
    {
        WARN("Missing file properties.\n");
        asf_free_file(file);
        return E_FAIL;
    }

    for (i = 0, j = 0; i < file->stream_count; ++i)
    {
        if (file->streams[i].type_data)
            file->streams[j++] = file->streams[i];
        else
            WARN("Ignoring stream %u without properties.\n", file->streams[i].number);
    }
    file->stream_count = j;
    if (!file->stream_count)
    {
        WARN("No streams.\n");
        asf_free_file(file);
        return E_FAIL;
    }
    qsort(file->streams, file->stream_count, sizeof(*file->streams), compare_streams);

    if (FAILED(hr = read(context, header_size, data_header, sizeof(data_header))))
    {
        asf_free_file(file);
        return hr;
    }
    cursor_init(&cursor, data_header, sizeof(data_header));
    cursor_guid(&cursor, &id);
    cursor_qword(&cursor);
    cursor_take(&cursor, sizeof(GUID));
    file->data_packets = cursor_qword(&cursor);
    if (!IsEqualGUID(&id, &ASF_Data_Object))
    {
        WARN("Missing data object.\n");
        asf_free_file(file);
        return E_FAIL;
    }

    file->header_size = header_size;
    file->data_offset = header_size + ASF_DATA_OBJECT_SIZE;
    if (!file->data_packets || (file->flags & ASF_FILE_FLAG_BROADCAST))
        file->data_packets = (file_size - file->data_offset) / file->packet_size;

    TRACE("%u streams, %I64u packets of %lu bytes at %I64u, duration %I64u, preroll %I64u.\n",
            file->stream_count, file->data_packets, file->packet_size, file->data_offset,
            file->play_duration, file->preroll);
    return S_OK;
}

void asf_free_file(struct asf_file *file)
{
    unsigned int i;

    for (i = 0; i < file->stream_count; ++i)
        free(file->streams[i].type_data);
    free(file->streams);
    for (i = 0; i < file->language_count; ++i)
        free(file->languages[i]);
    free(file->languages);
    for (i = 0; i < file->codec_count; ++i)
    {
        free(file->codecs[i].name);
        free(file->codecs[i].description);
        free(file->codecs[i].info);
    }
    free(file->codecs);
    memset(file, 0, sizeof(*file));
}

const struct asf_stream_props *asf_find_stream(const struct asf_file *file, WORD number)
{
    unsigned int i;

    for (i = 0; i < file->stream_count; ++i)
    {
        if (file->streams[i].number == number)
            return &file->streams[i];
    }
    return NULL;
}

static HRESULT emit_payload(const struct asf_file *file, struct asf_cursor *cursor, BYTE property_flags,
        DWORD payload_size, BOOL have_size, asf_payload_callback callback, void *context)
{
    struct asf_payload payload;
    DWORD offset_field;
    BYTE stream;

    memset(&payload, 0, sizeof(payload));
    stream = cursor_byte(cursor);
    payload.stream_number = stream & 0x7f;
    payload.key_frame = !!(stream & 0x80);
    payload.object_number = cursor_sized(cursor, property_flags >> 4);
    offset_field = cursor_sized(cursor, property_flags >> 2);
    payload.replicated_size = cursor_sized(cursor, property_flags);
    payload.replicated = cursor_take(cursor, payload.replicated_size);
    if (have_size)
        payload_size = cursor_sized(cursor, payload_size);
    else
        payload_size = (DWORD)cursor_left(cursor);
    payload.data = cursor_take(cursor, payload_size);
    payload.size = payload_size;
    if (cursor->error)
    {
        WARN("Truncated payload.\n");
        return E_FAIL;
    }

    if (payload.replicated_size == 1)
    {
        struct asf_cursor sub;
        BYTE delta = payload.replicated[0];
        DWORD index = 0;

        cursor_init(&sub, payload.data, payload.size);
        while (cursor_left(&sub))
        {
            struct asf_payload part = payload;
            BYTE size = cursor_byte(&sub);

            part.data = cursor_take(&sub, size);
            if (sub.error)
            {
                WARN("Truncated sub-payload.\n");
                return E_FAIL;
            }
            part.size = size;
            part.object_number = payload.object_number + index;
            part.object_offset = 0;
            part.object_size = size;
            part.presentation_time = offset_field + index * delta;
            part.has_presentation_time = TRUE;
            part.replicated = NULL;
            part.replicated_size = 0;
            callback(context, &part);
            ++index;
        }
        return S_OK;
    }

    payload.object_offset = offset_field;
    if (payload.replicated_size >= 8)
    {
        payload.object_size = payload.replicated[0] | (payload.replicated[1] << 8)
                | (payload.replicated[2] << 16) | ((DWORD)payload.replicated[3] << 24);
        payload.presentation_time = payload.replicated[4] | (payload.replicated[5] << 8)
                | (payload.replicated[6] << 16) | ((DWORD)payload.replicated[7] << 24);
        payload.has_presentation_time = TRUE;
    }
    else
    {
        /* FIXME: a payload without replicated data is taken as a whole media object without a presentation time */
        payload.object_offset = 0;
        payload.object_size = payload.size;
    }

    if (payload.object_offset > payload.object_size || payload.size > payload.object_size - payload.object_offset)
    {
        WARN("Payload at %lu+%lu exceeds media object size %lu.\n",
                payload.object_offset, payload.size, payload.object_size);
        return E_FAIL;
    }

    callback(context, &payload);
    return S_OK;
}

HRESULT asf_parse_packet(const struct asf_file *file, const BYTE *packet, DWORD size,
        asf_payload_callback callback, void *context)
{
    BYTE length_flags, property_flags;
    DWORD packet_length, padding;
    struct asf_cursor cursor;
    SIZE_T data_end;

    cursor_init(&cursor, packet, size);

    length_flags = cursor_byte(&cursor);
    if (length_flags & 0x80)
    {
        if (length_flags & 0x70)
        {
            WARN("Unsupported error correction flags %#x.\n", length_flags);
            return E_FAIL;
        }
        cursor_take(&cursor, length_flags & 0x0f);
        length_flags = cursor_byte(&cursor);
    }

    property_flags = cursor_byte(&cursor);
    packet_length = cursor_sized(&cursor, length_flags >> 5);
    cursor_sized(&cursor, length_flags >> 1);
    padding = cursor_sized(&cursor, length_flags >> 3);
    cursor_dword(&cursor);
    cursor_word(&cursor);
    if (cursor.error)
    {
        WARN("Truncated packet header.\n");
        return E_FAIL;
    }

    if (!(length_flags & 0x60))
        packet_length = size;
    if (packet_length > size)
    {
        WARN("Packet length %lu exceeds packet size %lu.\n", packet_length, size);
        return E_FAIL;
    }
    padding += size - packet_length;
    if (padding > cursor_left(&cursor))
    {
        WARN("Padding %lu exceeds packet data.\n", padding);
        return E_FAIL;
    }
    data_end = size - padding;
    cursor.size = data_end;

    if (length_flags & 0x01)
    {
        BYTE payload_flags = cursor_byte(&cursor);
        unsigned int count = payload_flags & 0x3f, i;

        for (i = 0; i < count; ++i)
        {
            HRESULT hr;

            if (FAILED(hr = emit_payload(file, &cursor, property_flags, payload_flags >> 6, TRUE, callback, context)))
                return hr;
        }
        return S_OK;
    }

    return emit_payload(file, &cursor, property_flags, 0, FALSE, callback, context);
}

BOOL asf_get_sample_duration(const struct asf_stream_props *stream, const BYTE *replicated,
        DWORD replicated_size, DWORD *duration_ms)
{
    struct asf_cursor cursor;
    WORD i;

    if (stream->duration_extension_index == 0xffff || replicated_size < 8)
        return FALSE;

    cursor_init(&cursor, replicated + 8, replicated_size - 8);
    for (i = 0; i < stream->extension_count; ++i)
    {
        WORD size = stream->extension_sizes[i];

        if (size == 0xffff)
            size = cursor_word(&cursor);
        if (i == stream->duration_extension_index)
        {
            *duration_ms = cursor_word(&cursor);
            return !cursor.error;
        }
        cursor_take(&cursor, size);
        if (cursor.error)
            return FALSE;
    }
    return FALSE;
}
