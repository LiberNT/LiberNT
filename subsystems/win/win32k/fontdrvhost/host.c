/*
 * PROJECT:     LiberNT Font Driver Host
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Serves the requests of the font engine with the FreeType backend
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "winternl.h"
#include "wingdi.h"
#include "ntgdi_private.h"
#include "w32kshared.h"
#include "w32kumfd.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(fontdrvhost);

void FT_Message(const char *format, ...)
{
    char buffer[1024];
    va_list args;

    va_start(args, format);
    _vsnprintf(buffer, sizeof(buffer) - 1, format, args);
    va_end(args);
    buffer[sizeof(buffer) - 1] = 0;
    ERR("FreeType: %s", buffer);
}

void FT_Panic(const char *format, ...)
{
    char buffer[1024];
    va_list args;

    va_start(args, format);
    _vsnprintf(buffer, sizeof(buffer) - 1, format, args);
    va_end(args);
    buffer[sizeof(buffer) - 1] = 0;
    ERR("FreeType panic: %s", buffer);
    ExitProcess(3);
}

CPTABLEINFO ansi_cp;
static const struct font_backend_funcs *font_funcs;
static struct gdi_font **host_fonts;
static ULONG host_font_count;
static PW32K_UMFD_FACE face_collector;

struct memory_font
{
    void *data;
    SIZE_T size;
    ULONG users;
    BOOL removed;
};

static struct memory_font *memory_fonts;
static ULONG memory_font_count;
static ULONG face_collector_count;
static ULONG face_collector_dropped;

CPTABLEINFO *get_cptable(WORD cp)
{
    static CPTABLEINFO tables[100];
    static CPTABLEINFO utf8_table = { CP_UTF8 };
    USHORT *data;
    SIZE_T size;
    ULONG index;

    if (cp == CP_ACP)
        cp = (WORD)GetACP();
    if (cp == CP_UTF8)
        return &utf8_table;
    for (index = 0; index < ARRAY_SIZE(tables) && tables[index].CodePage != 0; index++)
    {
        if (tables[index].CodePage == cp)
            return &tables[index];
    }
    if (index == ARRAY_SIZE(tables))
    {
        ERR("no room for code page %u\n", cp);
        return NULL;
    }
    if (!NT_SUCCESS(NtGetNlsSectionPtr(11, cp, NULL, (void **)&data, &size)))
        return NULL;
    RtlInitCodePageTable(data, &tables[index]);
    return &tables[index];
}

DWORD win32u_mbtowc(CPTABLEINFO *info, WCHAR *dst, DWORD dstlen, const char *src, DWORD srclen)
{
    DWORD written = 0;

    if (info->CodePage == CP_UTF8)
        RtlUTF8ToUnicodeN(dst, dstlen * sizeof(WCHAR), &written, src, srclen);
    else
        RtlCustomCPToUnicodeN(info, dst, dstlen * sizeof(WCHAR), &written, src, srclen);
    return written / sizeof(WCHAR);
}

DWORD win32u_wctomb(CPTABLEINFO *info, char *dst, DWORD dstlen, const WCHAR *src, DWORD srclen)
{
    DWORD written = 0;

    if (info->CodePage == CP_UTF8)
        RtlUnicodeToUTF8N(dst, dstlen, &written, src, srclen * sizeof(WCHAR));
    else
        RtlUnicodeToCustomCPN(info, dst, dstlen, &written, src, srclen * sizeof(WCHAR));
    return written;
}

NTSTATUS ntdll_get_unix_file_name(const WCHAR *nt_name, char **name, UINT disposition)
{
    DWORD length = 0;
    NTSTATUS status;
    DWORD chars = (DWORD)wcslen(nt_name);

    UNREFERENCED_PARAMETER(disposition);
    *name = NULL;
    status = RtlUnicodeToUTF8N(NULL, 0, &length, nt_name, chars * sizeof(WCHAR));
    if (!NT_SUCCESS(status))
        return status;
    if (!(*name = malloc(length + 1)))
        return STATUS_NO_MEMORY;
    status = RtlUnicodeToUTF8N(*name, length, &length, nt_name, chars * sizeof(WCHAR));
    if (!NT_SUCCESS(status))
    {
        free(*name);
        *name = NULL;
        return status;
    }
    (*name)[length] = 0;
    return STATUS_SUCCESS;
}

NTSTATUS ntdll_get_dos_file_name(const char *name, WCHAR **nt_name, UINT disposition)
{
    DWORD length = 0;
    NTSTATUS status;
    DWORD bytes = (DWORD)strlen(name);

    UNREFERENCED_PARAMETER(disposition);
    *nt_name = NULL;
    status = RtlUTF8ToUnicodeN(NULL, 0, &length, name, bytes);
    if (!NT_SUCCESS(status))
        return status;
    if (!(*nt_name = malloc(length + sizeof(WCHAR))))
        return STATUS_NO_MEMORY;
    status = RtlUTF8ToUnicodeN(*nt_name, length, &length, name, bytes);
    if (!NT_SUCCESS(status))
    {
        free(*nt_name);
        *nt_name = NULL;
        return status;
    }
    (*nt_name)[length / sizeof(WCHAR)] = 0;
    return STATUS_SUCCESS;
}

BOOL host_map_file(const char *name, void **data, SIZE_T *size, ULONG64 *dev, ULONG64 *ino)
{
    FILE_STANDARD_INFORMATION standard;
    FILE_INTERNAL_INFORMATION internal;
    DWORD serial = 0;
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING path;
    IO_STATUS_BLOCK io;
    HANDLE file, section;
    LARGE_INTEGER offset;
    WCHAR *nt_name;
    NTSTATUS status;
    SIZE_T view = 0;
    void *base = NULL;

    *data = NULL;
    *size = 0;
    if (!NT_SUCCESS(ntdll_get_dos_file_name(name, &nt_name, FILE_OPEN)))
        return FALSE;
    RtlInitUnicodeString(&path, nt_name);
    InitializeObjectAttributes(&attributes, &path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    status = NtOpenFile(&file, FILE_READ_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE, &attributes, &io,
                        FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
    free(nt_name);
    if (!NT_SUCCESS(status))
        return FALSE;
    status = NtQueryInformationFile(file, &io, &standard, sizeof(standard), FileStandardInformation);
    if (NT_SUCCESS(status))
        status = NtQueryInformationFile(file, &io, &internal, sizeof(internal), FileInternalInformation);
    if (NT_SUCCESS(status) && !GetVolumeInformationByHandleW(file, NULL, 0, &serial, NULL, NULL, NULL, 0))
        status = STATUS_UNSUCCESSFUL;
    if (!NT_SUCCESS(status) || standard.EndOfFile.QuadPart == 0 || standard.EndOfFile.QuadPart > MAXLONG)
    {
        NtClose(file);
        return FALSE;
    }
    status = NtCreateSection(&section, SECTION_MAP_READ | SECTION_QUERY, NULL, NULL, PAGE_READONLY, SEC_COMMIT, file);
    NtClose(file);
    if (!NT_SUCCESS(status))
        return FALSE;
    offset.QuadPart = 0;
    status = NtMapViewOfSection(section, GetCurrentProcess(), &base, 0, 0, &offset, &view, ViewUnmap, 0, PAGE_READONLY);
    NtClose(section);
    if (!NT_SUCCESS(status))
        return FALSE;
    *data = base;
    *size = (SIZE_T)standard.EndOfFile.QuadPart;
    *dev = serial;
    *ino = (ULONG64)internal.IndexNumber.QuadPart;
    return TRUE;
}

void host_unmap_file(void *data)
{
    NtUnmapViewOfSection(GetCurrentProcess(), data);
}

static void copy_name(WCHAR *dst, const WCHAR *src)
{
    if (src == NULL)
    {
        dst[0] = 0;
        return;
    }
    lstrcpynW(dst, src, W32K_UMFD_NAME_CHARS);
}

int add_gdi_face(const WCHAR *family_name, const WCHAR *second_name, const WCHAR *style, const WCHAR *fullname,
                 const WCHAR *file, void *data_ptr, SIZE_T data_size, UINT index, FONTSIGNATURE fs, DWORD ntmflags,
                 DWORD weight, DWORD version, DWORD flags, const struct bitmap_font_size *size)
{
    PW32K_UMFD_FACE face;

    UNREFERENCED_PARAMETER(file);
    UNREFERENCED_PARAMETER(data_ptr);
    UNREFERENCED_PARAMETER(data_size);
    if (face_collector == NULL)
        return 0;
    if (face_collector_count == W32K_UMFD_MAX_FACES)
    {
        face_collector_dropped++;
        return 0;
    }
    face = &face_collector[face_collector_count++];
    memset(face, 0, sizeof(*face));
    copy_name(face->FamilyName, family_name);
    copy_name(face->SecondName, second_name);
    copy_name(face->StyleName, style);
    copy_name(face->FullName, fullname);
    face->Index = index;
    face->Fs = fs;
    face->NtmFlags = ntmflags;
    face->Weight = weight;
    face->Version = version;
    face->Flags = flags;
    if (size != NULL)
    {
        face->HasBitmapSize = TRUE;
        face->BitmapSize[0] = size->width;
        face->BitmapSize[1] = size->height;
        face->BitmapSize[2] = size->size;
        face->BitmapSize[3] = size->x_ppem;
        face->BitmapSize[4] = size->y_ppem;
        face->BitmapSize[5] = size->internal_leading;
    }
    return 1;
}

static void set_name(char **slot, const WCHAR *value)
{
    if (*slot != NULL && value[0] != 0 && wcscmp((const WCHAR *)*slot, value) == 0)
        return;
    free(*slot);
    *slot = value[0] != 0 ? (char *)wcsdup(value) : NULL;
}

static void get_name(WCHAR *dst, const char *slot)
{
    copy_name(dst, (const WCHAR *)slot);
}

static struct memory_font *find_memory_font(ULONG id)
{
    if (id == 0 || id > memory_font_count || memory_fonts[id - 1].data == NULL)
        return NULL;
    return &memory_fonts[id - 1];
}

static ULONG add_memory_font(const void *data, SIZE_T size)
{
    struct memory_font *grown;
    ULONG index;

    for (index = 0; index < memory_font_count && memory_fonts[index].data != NULL; index++)
        ;
    if (index == memory_font_count)
    {
        ULONG count = memory_font_count != 0 ? memory_font_count * 2 : 16;

        if (!(grown = realloc(memory_fonts, count * sizeof(*grown))))
            return 0;
        memset(grown + memory_font_count, 0, (count - memory_font_count) * sizeof(*grown));
        memory_fonts = grown;
        memory_font_count = count;
    }
    if (!(memory_fonts[index].data = malloc(size)))
        return 0;
    memcpy(memory_fonts[index].data, data, size);
    memory_fonts[index].size = size;
    memory_fonts[index].users = 0;
    memory_fonts[index].removed = FALSE;
    return index + 1;
}

static void release_memory_font(struct memory_font *memory)
{
    if (!memory->removed || memory->users != 0)
        return;
    free(memory->data);
    memset(memory, 0, sizeof(*memory));
}

static struct memory_font *memory_font_of(const struct gdi_font *font)
{
    ULONG index;

    if (font->file[0] != 0 || font->data_ptr == NULL)
        return NULL;
    for (index = 0; index < memory_font_count; index++)
    {
        if (memory_fonts[index].data == font->data_ptr)
            return &memory_fonts[index];
    }
    return NULL;
}

static void apply_state(struct gdi_font *font, const W32K_UMFD_FONT_STATE *state)
{
    struct memory_font *memory = find_memory_font(state->MemoryId);

    char *family = font->otm.otmpFamilyName;
    char *style = font->otm.otmpStyleName;
    char *face = font->otm.otmpFaceName;
    char *full = font->otm.otmpFullName;

    font->charset = state->Charset;
    font->codepage = state->Codepage;
    font->fs = state->Fs;
    font->lf = state->Lf;
    font->matrix.eM11 = state->Matrix[0];
    font->matrix.eM12 = state->Matrix[1];
    font->matrix.eM21 = state->Matrix[2];
    font->matrix.eM22 = state->Matrix[3];
    font->face_index = state->FaceIndex;
    font->scale_y = state->ScaleY;
    font->aveWidth = state->AveWidth;
    font->ppem = state->Ppem;
    font->yMax = state->YMax;
    font->yMin = state->YMin;
    font->ntmFlags = state->NtmFlags;
    font->ntmAvgWidth = state->NtmAvgWidth;
    font->aa_flags = state->AaFlags;
    font->ttc_item_offset = state->TtcItemOffset;
    font->can_use_bitmap = !!(state->Bits & W32K_UMFD_FONT_CAN_USE_BITMAP);
    font->fake_italic = !!(state->Bits & W32K_UMFD_FONT_FAKE_ITALIC);
    font->fake_bold = !!(state->Bits & W32K_UMFD_FONT_FAKE_BOLD);
    font->scalable = !!(state->Bits & W32K_UMFD_FONT_SCALABLE);
    font->use_logfont_name = !!(state->Bits & W32K_UMFD_FONT_USE_LOGFONT_NAME);
    font->writetime = state->WriteTime;
    font->otm = state->Otm;
    font->otm.otmpFamilyName = family;
    font->otm.otmpStyleName = style;
    font->otm.otmpFaceName = face;
    font->otm.otmpFullName = full;
    set_name(&font->otm.otmpFamilyName, state->FamilyName);
    set_name(&font->otm.otmpStyleName, state->StyleName);
    set_name(&font->otm.otmpFaceName, state->FaceName);
    set_name(&font->otm.otmpFullName, state->FullName);
    lstrcpynW(font->file, state->File, W32K_UMFD_PATH_CHARS);
    if (state->MemoryId != 0)
    {
        font->file[0] = 0;
        font->data_ptr = memory != NULL ? memory->data : NULL;
        font->data_size = memory != NULL ? memory->size : 0;
    }
}

static void capture_state(const struct gdi_font *font, ULONG id, W32K_UMFD_FONT_STATE *state)
{
    memset(state, 0, sizeof(*state));
    state->Id = id;
    state->Charset = font->charset;
    state->Codepage = font->codepage;
    state->Fs = font->fs;
    state->Lf = font->lf;
    state->Matrix[0] = font->matrix.eM11;
    state->Matrix[1] = font->matrix.eM12;
    state->Matrix[2] = font->matrix.eM21;
    state->Matrix[3] = font->matrix.eM22;
    state->FaceIndex = font->face_index;
    state->ScaleY = font->scale_y;
    state->AveWidth = font->aveWidth;
    state->Ppem = font->ppem;
    state->YMax = font->yMax;
    state->YMin = font->yMin;
    state->NtmFlags = font->ntmFlags;
    state->NtmAvgWidth = font->ntmAvgWidth;
    state->AaFlags = font->aa_flags;
    state->TtcItemOffset = font->ttc_item_offset;
    state->Bits = (font->can_use_bitmap ? W32K_UMFD_FONT_CAN_USE_BITMAP : 0) |
                  (font->fake_italic ? W32K_UMFD_FONT_FAKE_ITALIC : 0) |
                  (font->fake_bold ? W32K_UMFD_FONT_FAKE_BOLD : 0) |
                  (font->scalable ? W32K_UMFD_FONT_SCALABLE : 0) |
                  (font->use_logfont_name ? W32K_UMFD_FONT_USE_LOGFONT_NAME : 0);
    state->WriteTime = font->writetime;
    state->Otm = font->otm;
    state->Otm.otmpFamilyName = NULL;
    state->Otm.otmpStyleName = NULL;
    state->Otm.otmpFaceName = NULL;
    state->Otm.otmpFullName = NULL;
    get_name(state->FamilyName, font->otm.otmpFamilyName);
    get_name(state->StyleName, font->otm.otmpStyleName);
    get_name(state->FaceName, font->otm.otmpFaceName);
    get_name(state->FullName, font->otm.otmpFullName);
    lstrcpynW(state->File, font->file, W32K_UMFD_PATH_CHARS);
}

static struct gdi_font *alloc_host_font(ULONG *id)
{
    struct gdi_font **grown;
    struct gdi_font *font;
    ULONG index;

    for (index = 0; index < host_font_count && host_fonts[index] != NULL; index++)
        ;
    if (index == host_font_count)
    {
        ULONG count = host_font_count != 0 ? host_font_count * 2 : 64;

        if (!(grown = realloc(host_fonts, count * sizeof(*grown))))
            return NULL;
        memset(grown + host_font_count, 0, (count - host_font_count) * sizeof(*grown));
        host_fonts = grown;
        host_font_count = count;
    }
    font = calloc(1, FIELD_OFFSET(struct gdi_font, file[W32K_UMFD_PATH_CHARS]));
    if (font == NULL)
        return NULL;
    list_init(&font->entry);
    list_init(&font->unused_entry);
    list_init(&font->child_fonts);
    font->refcount = 1;
    host_fonts[index] = font;
    *id = index + 1;
    return font;
}

static struct gdi_font *find_host_font(ULONG id)
{
    if (id == 0 || id > host_font_count)
        return NULL;
    return host_fonts[id - 1];
}

static void free_host_font(ULONG id)
{
    struct gdi_font *font = find_host_font(id);
    struct memory_font *memory;

    if (font == NULL)
        return;
    if (font->private != NULL)
    {
        if ((memory = memory_font_of(font)) != NULL)
        {
            memory->users--;
            release_memory_font(memory);
        }
        font_funcs->destroy_font(font);
    }
    free(font->otm.otmpFamilyName);
    free(font->otm.otmpStyleName);
    free(font->otm.otmpFaceName);
    free(font->otm.otmpFullName);
    free(font);
    host_fonts[id - 1] = NULL;
}

static ULONG reply_room(void)
{
    return W32K_UMFD_MAX_DATA;
}

static void serve_font_request(const W32K_UMFD_REQUEST *request, PW32K_UMFD_REPLY reply, struct gdi_font *font)
{
    PUCHAR data = W32K_UMFD_REPLY_DATA(reply);
    GLYPHMETRICS metrics;
    ABC abc;

    switch (request->Code)
    {
        case W32kUmfdGetFontData:
            reply->Result = font_funcs->get_font_data(font, request->Arg[0], request->Arg[1],
                                                      request->Arg[3] ? data : NULL,
                                                      request->Arg[3] ? min(request->Arg[2], reply_room()) : 0);
            if (request->Arg[3] && reply->Result != GDI_ERROR)
                reply->DataSize = min(reply->Result, min(request->Arg[2], reply_room()));
            break;
        case W32kUmfdGetAaFlags:
            reply->Result = font_funcs->get_aa_flags(font, request->Arg[0], request->Arg[1]);
            break;
        case W32kUmfdGetGlyphIndex:
        {
            UINT glyph = request->Arg[0];

            reply->Result = font_funcs->get_glyph_index(font, &glyph, request->Arg[1]);
            reply->Arg[0] = glyph;
            break;
        }
        case W32kUmfdGetCharMetrics:
        {
            PW32K_UMFD_CHAR chars = (PW32K_UMFD_CHAR)data;
            UINT count = request->Arg[0], glyph, i;

            if (count > W32K_UMFD_MAX_CHARS || request->DataSize != count * sizeof(*chars))
                break;
            memcpy(chars, W32K_UMFD_REQUEST_DATA(request), request->DataSize);
            for (i = 0; i < count; i++)
            {
                glyph = chars[i].Code;
                chars[i].Found = font_funcs->get_glyph_index(font, &glyph, TRUE) != FALSE;
                chars[i].Glyph = glyph;
                memset(&metrics, 0, sizeof(metrics));
                memset(&abc, 0, sizeof(abc));
                chars[i].HasMetrics = chars[i].Found && glyph != 0 &&
                                      font_funcs->get_glyph_outline(font, glyph, GGO_METRICS, &metrics, &abc, 0, NULL,
                                                                    NULL, FALSE) != GDI_ERROR;
                chars[i].Metrics = metrics;
                chars[i].Abc = abc;
            }
            reply->Result = count;
            reply->DataSize = request->DataSize;
            break;
        }
        case W32kUmfdGetGlyphIndices:
        {
            PW32K_UMFD_INDEX chars = (PW32K_UMFD_INDEX)data;
            UINT count = request->Arg[0], glyph, i;

            if (count > W32K_UMFD_MAX_INDICES || request->DataSize != count * sizeof(*chars))
                break;
            memcpy(chars, W32K_UMFD_REQUEST_DATA(request), request->DataSize);
            for (i = 0; i < count; i++)
            {
                glyph = chars[i].Code;
                chars[i].Found = font_funcs->get_glyph_index(font, &glyph, TRUE) != FALSE;
                chars[i].Glyph = glyph;
            }
            reply->Result = count;
            reply->DataSize = request->DataSize;
            break;
        }
        case W32kUmfdGetDefaultGlyph:
            reply->Result = font_funcs->get_default_glyph(font);
            break;
        case W32kUmfdGetGlyphOutline:
        {
            UINT size = request->Arg[4] ? min(request->Arg[2], reply_room()) : 0;

            memset(&metrics, 0, sizeof(metrics));
            memset(&abc, 0, sizeof(abc));
            reply->Result = font_funcs->get_glyph_outline(font, request->Arg[0], request->Arg[1], &metrics, &abc,
                                                          size, size != 0 ? data : NULL,
                                                          request->HasTransform ? &request->Transform : NULL,
                                                          request->Arg[3]);
            reply->GlyphMetrics = metrics;
            reply->Abc = abc;
            if (size != 0 && reply->Result != GDI_ERROR)
                reply->DataSize = min(reply->Result, size);
            break;
        }
        case W32kUmfdGetUnicodeRanges:
        {
            UINT count = font_funcs->get_unicode_ranges(font, NULL);
            UINT bytes = FIELD_OFFSET(GLYPHSET, ranges[count]);

            reply->Result = count;
            if (request->Arg[0] && bytes <= reply_room())
            {
                memset(data, 0, bytes);
                reply->Result = font_funcs->get_unicode_ranges(font, (GLYPHSET *)data);
                reply->DataSize = bytes;
            }
            break;
        }
        case W32kUmfdGetCharWidthInfo:
        {
            struct char_width_info info;

            memset(&info, 0, sizeof(info));
            reply->Result = font_funcs->get_char_width_info(font, &info);
            reply->CharWidthInfo[0] = info.lsb;
            reply->CharWidthInfo[1] = info.rsb;
            reply->CharWidthInfo[2] = info.unk;
            break;
        }
        case W32kUmfdSetOutlineTextMetrics:
            reply->Result = font_funcs->set_outline_text_metrics(font);
            break;
        case W32kUmfdSetBitmapTextMetrics:
            reply->Result = font_funcs->set_bitmap_text_metrics(font);
            break;
        case W32kUmfdGetKerningPairs:
        {
            KERNINGPAIR *pairs = NULL;
            UINT count = font_funcs->get_kerning_pairs(font, &pairs);

            reply->Result = count;
            if (request->Arg[0] != 0 && count != 0 && pairs != NULL && count <= request->Arg[0] &&
                count * sizeof(*pairs) <= reply_room())
            {
                memcpy(data, pairs, count * sizeof(*pairs));
                reply->DataSize = count * sizeof(*pairs);
            }
            else if (request->Arg[0] != 0)
            {
                reply->Result = 0;
            }
            free(pairs);
            break;
        }
        default:
            reply->Result = 0;
            break;
    }
}

static void serve_request(const W32K_UMFD_REQUEST *request, PW32K_UMFD_REPLY reply)
{
    struct gdi_font *font = NULL, *base = NULL;
    struct memory_font *memory;
    ULONG id = 0;

    switch (request->Code)
    {
        case W32kUmfdAddFont:
            face_collector = (PW32K_UMFD_FACE)W32K_UMFD_REPLY_DATA(reply);
            face_collector_count = 0;
            face_collector_dropped = 0;
            reply->Result = font_funcs->add_font(request->File, request->Arg[0]);
            if (face_collector_dropped != 0)
                ERR("%s: %lu faces past the first %u dropped\n", debugstr_w(request->File),
                    face_collector_dropped, W32K_UMFD_MAX_FACES);
            reply->FaceCount = face_collector_count;
            reply->DataSize = face_collector_count * sizeof(W32K_UMFD_FACE);
            face_collector = NULL;
            return;
        case W32kUmfdAddMemFont:
            id = add_memory_font(W32K_UMFD_REQUEST_DATA(request), request->DataSize);
            if (id == 0)
                return;
            face_collector = (PW32K_UMFD_FACE)W32K_UMFD_REPLY_DATA(reply);
            face_collector_count = 0;
            face_collector_dropped = 0;
            reply->Result = font_funcs->add_mem_font(memory_fonts[id - 1].data, request->DataSize, request->Arg[0]);
            if (face_collector_dropped != 0)
                ERR("memory font %lu: %lu faces past the first %u dropped\n", id, face_collector_dropped,
                    W32K_UMFD_MAX_FACES);
            reply->FaceCount = face_collector_count;
            reply->DataSize = face_collector_count * sizeof(W32K_UMFD_FACE);
            face_collector = NULL;
            if (reply->FaceCount == 0)
            {
                memory_fonts[id - 1].removed = TRUE;
                release_memory_font(&memory_fonts[id - 1]);
                return;
            }
            reply->Arg[0] = id;
            return;
        case W32kUmfdRemoveMemFont:
            if (find_memory_font(request->Arg[0]) != NULL)
            {
                memory_fonts[request->Arg[0] - 1].removed = TRUE;
                release_memory_font(&memory_fonts[request->Arg[0] - 1]);
                reply->Result = TRUE;
            }
            return;
        case W32kUmfdEnumFamilyFallbacks:
            reply->Result = font_funcs->enum_family_fallbacks(request->Arg[0], request->Arg[1], reply->Name);
            return;
        case W32kUmfdDestroyFont:
            free_host_font(request->Font.Id);
            reply->Result = TRUE;
            return;
        default:
            break;
    }
    if (!request->HasFont)
        return;
    if (request->HasBase)
    {
        base = find_host_font(request->Base.Id);
        if (base == NULL)
            return;
        apply_state(base, &request->Base);
    }
    if (request->Code == W32kUmfdLoadFont)
    {
        font = alloc_host_font(&id);
        if (font == NULL)
            return;
        apply_state(font, &request->Font);
        font->base_font = base;
        reply->Result = font_funcs->load_font(font);
        if (!reply->Result)
        {
            free_host_font(id);
            return;
        }
        if ((memory = memory_font_of(font)) != NULL)
            memory->users++;
    }
    else
    {
        id = request->Font.Id;
        font = find_host_font(id);
        if (font == NULL)
            return;
        apply_state(font, &request->Font);
        font->base_font = base;
        serve_font_request(request, reply, font);
    }
    capture_state(font, id, &reply->Font);
    reply->HasFont = TRUE;
    if (base != NULL)
    {
        capture_state(base, request->Base.Id, &reply->Base);
        reply->HasBase = TRUE;
    }
}

static NTSTATUS WINAPI accept_thread_setup(void *args, ULONG size)
{
    UNREFERENCED_PARAMETER(args);
    UNREFERENCED_PARAMETER(size);
    return STATUS_SUCCESS;
}

/* The host runs without user32, whose callbacks the window manager would ask otherwise */
static void *const kernel_callbacks[W32kCallbackCount] = { [W32kCallbackClientThreadSetup] = accept_thread_setup };

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR command_line, int show)
{
    PW32K_UMFD_REQUEST request;
    PW32K_UMFD_REPLY reply;
    INT received;

    UNREFERENCED_PARAMETER(instance);
    UNREFERENCED_PARAMETER(previous);
    UNREFERENCED_PARAMETER(command_line);
    UNREFERENCED_PARAMETER(show);
    NtCurrentTeb()->Peb->KernelCallbackTable = (void *)kernel_callbacks;
    if (get_cptable(CP_ACP) == NULL)
    {
        ERR("no table for the ANSI code page %u\n", GetACP());
        return 1;
    }
    ansi_cp = *get_cptable(CP_ACP);
    font_funcs = init_freetype_lib();
    if (font_funcs == NULL)
    {
        ERR("the FreeType backend did not start\n");
        return 1;
    }
    request = VirtualAlloc(NULL, sizeof(*request) + W32K_UMFD_MAX_DATA, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    reply = VirtualAlloc(NULL, sizeof(*reply) + W32K_UMFD_MAX_DATA, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (request == NULL || reply == NULL)
        return 1;
    memset(reply, 0, sizeof(*reply));
    reply->Size = sizeof(*reply);
    reply->Code = W32kUmfdRegister;
    reply->Arg[0] = W32K_UMFD_VERSION;
    for (;;)
    {
        received = NtGdiExtEscape(NULL, NULL, 0, W32K_UMFD_ESCAPE, (INT)reply->Size, (const char *)reply,
                                  (INT)(sizeof(*request) + W32K_UMFD_MAX_DATA), (char *)request);
        if (received == 0)
        {
            memset(reply, 0, sizeof(*reply));
            reply->Size = sizeof(*reply);
            reply->Code = W32kUmfdIdle;
            continue;
        }
        if (received < 0)
        {
            ERR("the font engine refused the host (%d)\n", received);
            return 1;
        }
        if (received < (INT)sizeof(*request) || request->Size != sizeof(*request) ||
            request->DataSize > W32K_UMFD_MAX_DATA || (ULONG)received != sizeof(*request) + request->DataSize ||
            request->Code <= W32kUmfdRegister || request->Code >= W32kUmfdCodeMax)
        {
            ERR("bad request %u of %d bytes\n", request->Code, received);
            return 1;
        }
        memset(reply, 0, sizeof(*reply));
        reply->Code = request->Code;
        reply->Sequence = request->Sequence;
        serve_request(request, reply);
        reply->Size = sizeof(*reply) + reply->DataSize;
    }
}
