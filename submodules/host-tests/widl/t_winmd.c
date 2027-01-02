/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check ECMA-335 WinMD tables, signatures and managed Windows Runtime references
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { TypeRef = 1, TypeDef, Field = 4, MethodDef = 6, Param = 8, MemberRef = 10, CustomAttribute = 12,
       TypeSpec = 27, Assembly = 32, AssemblyRef = 35, GenericParam = 42 };
enum { ValueType = 0x11, Class = 0x12, GenericInst = 0x15, String = 0x0e };

struct stream
{
    const uint8_t *ptr;
    size_t size;
};

struct metadata
{
    struct stream optional, sections, version;
    uint64_t sorted;
    unsigned section_count, strict, invalid_signature, negative, generated;
    const char *path;
    uint8_t *bytes;
    struct stream strings, blobs, guids, tables[45];
    uint32_t rows[64], width[45], string_size, blob_size, scope_size, parent_size, ctor_size;
};

static struct metadata *md;
static unsigned checks, failures;

static void require(int valid)
{
    if (!valid)
    {
        fprintf(stderr, "Invalid metadata or truncated input\n");
        exit(2);
    }
}

static struct stream take(struct stream *s, size_t count)
{
    struct stream part = {s->ptr, count};

    require(count <= s->size);
    s->ptr += count;
    s->size -= count;
    return part;
}

static struct stream at(struct stream s, size_t offset)
{
    take(&s, offset);
    return s;
}

static uint32_t read_uint(struct stream *s, unsigned size)
{
    const uint8_t *p = take(s, size).ptr;
    uint32_t value = 0;
    unsigned i;

    for (i = 0; i < size; ++i) value |= (uint32_t)p[i] << (8 * i);
    return value;
}

static uint32_t compressed(struct stream *s)
{
    unsigned first = read_uint(s, 1);
    uint32_t value = first;
    unsigned left = 0;

    if ((first & 0xc0) == 0x80)
    {
        value &= 0x3f;
        left = 1;
    }
    else if ((first & 0xe0) == 0xc0)
    {
        value &= 0x1f;
        left = 3;
    }
    else require(first < 0x80);
    while (left--) value = (value << 8) | read_uint(s, 1);
    if (md->strict && ((first >= 0x80 && value < 0x80) || (first >= 0xc0 && value < 0x4000)))
        md->invalid_signature = 1;
    return value;
}

static const char *name(struct stream *row)
{
    struct stream s = at(md->strings, read_uint(row, md->string_size));
    require(memchr(s.ptr, 0, s.size) != NULL);
    return (const char *)s.ptr;
}

static uint32_t index_size(unsigned table)
{
    return md->rows[table] < 65536 ? 2 : 4;
}

static unsigned coded_size(unsigned bits, const unsigned *ids, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i)
        if (md->rows[ids[i]] >= (1u << (16 - bits))) return 4;
    return 2;
}

#define CODED(bits, ...) coded_size(bits, (const unsigned[]){__VA_ARGS__}, sizeof((unsigned[]){__VA_ARGS__}) / sizeof(unsigned))

static void read_tables(struct stream s)
{
    unsigned i, heaps, guid_size, type_size;
    uint64_t valid;

    take(&s, 6);
    heaps = read_uint(&s, 1);
    take(&s, 1);
    valid = read_uint(&s, 4);
    valid |= (uint64_t)read_uint(&s, 4) << 32;
    md->sorted = read_uint(&s, 4);
    md->sorted |= (uint64_t)read_uint(&s, 4) << 32;
    for (i = 0; i < 64; ++i)
        if (valid & ((uint64_t)1 << i)) md->rows[i] = read_uint(&s, 4);
    md->string_size = heaps & 1 ? 4 : 2;
    guid_size = heaps & 2 ? 4 : 2;
    md->blob_size = heaps & 4 ? 4 : 2;
    md->scope_size = CODED(2, 0, 26, 35, TypeRef);
    type_size = CODED(2, TypeDef, TypeRef, 27);
    md->parent_size = CODED(5, 6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43);
    md->ctor_size = CODED(3, MethodDef, MemberRef);
    md->width[0] = 2 + md->string_size + 3 * guid_size;
    md->width[TypeRef] = md->scope_size + 2 * md->string_size;
    md->width[TypeDef] = 4 + 2 * md->string_size + type_size + index_size(Field) + index_size(MethodDef);
    md->width[Field] = 2 + md->string_size + md->blob_size;
    md->width[MethodDef] = 8 + md->string_size + md->blob_size + index_size(Param);
    md->width[Param] = 4 + md->string_size;
    md->width[9] = index_size(TypeDef) + type_size;
    md->width[MemberRef] = CODED(3, TypeDef, TypeRef, 26, MethodDef, 27) + md->string_size + md->blob_size;
    md->width[11] = 2 + CODED(2, Field, Param, 23) + md->blob_size;
    md->width[CustomAttribute] = md->parent_size + md->ctor_size + md->blob_size;
    md->width[13] = CODED(1, Field, Param) + md->blob_size;
    md->width[14] = 2 + CODED(2, TypeDef, MethodDef, Assembly) + md->blob_size;
    md->width[15] = 6 + index_size(TypeDef);
    md->width[16] = 4 + index_size(Field);
    md->width[17] = md->blob_size;
    md->width[18] = index_size(TypeDef) + index_size(20);
    md->width[20] = 2 + md->string_size + type_size;
    md->width[21] = index_size(TypeDef) + index_size(23);
    md->width[23] = 2 + md->string_size + md->blob_size;
    md->width[24] = 2 + index_size(MethodDef) + CODED(1, 20, 23);
    md->width[25] = index_size(TypeDef) + 2 * CODED(1, MethodDef, MemberRef);
    md->width[26] = md->string_size;
    md->width[TypeSpec] = md->blob_size;
    md->width[28] = 2 + CODED(1, Field, MethodDef) + md->string_size + index_size(26);
    md->width[29] = 4 + index_size(Field);
    md->width[Assembly] = 16 + md->blob_size + 2 * md->string_size;
    md->width[33] = 4;
    md->width[34] = 12;
    md->width[AssemblyRef] = 12 + 2 * md->blob_size + 2 * md->string_size;
    md->width[36] = 4 + index_size(AssemblyRef);
    md->width[37] = 12 + index_size(AssemblyRef);
    md->width[38] = 4 + md->string_size + md->blob_size;
    md->width[39] = 8 + 2 * md->string_size + CODED(2, 38, AssemblyRef, 39);
    md->width[40] = 8 + md->string_size + CODED(2, 38, AssemblyRef, 39);
    md->width[41] = 2 * index_size(TypeDef);
    md->width[GenericParam] = 4 + CODED(1, TypeDef, MethodDef) + md->string_size;
    md->width[43] = CODED(1, MethodDef, MemberRef) + md->blob_size;
    md->width[44] = index_size(GenericParam) + type_size;
    for (i = 0; i < 45; ++i)
    {
        if (!md->rows[i]) continue;
        require(md->width[i] && md->rows[i] <= s.size / md->width[i]);
        md->tables[i] = take(&s, (size_t)md->rows[i] * md->width[i]);
    }
}

static void read_streams(struct stream root)
{
    struct stream header, tables_stream = {0};
    uint32_t i, n, length;

    require(root.size >= 16 && !memcmp(root.ptr, "BSJB", 4));
    header = at(root, 12);
    length = read_uint(&header, 4);
    md->version = take(&header, length);
    take(&header, 2);
    n = read_uint(&header, 2);
    for (i = 0; i < n; ++i)
    {
        struct stream start = at(root, read_uint(&header, 4));
        struct stream stream = take(&start, read_uint(&header, 4));
        const char *key = (const char *)header.ptr;
        const uint8_t *end = memchr(header.ptr, 0, header.size);
        require(end != NULL);
        take(&header, ((size_t)(end - header.ptr) + 4) & ~(size_t)3);
        if (!strcmp(key, "#Strings")) md->strings = stream;
        if (!strcmp(key, "#GUID")) md->guids = stream;
        if (!strcmp(key, "#Blob")) md->blobs = stream;
        if (!strcmp(key, "#~")) tables_stream = stream;
    }
    require(md->strings.size && md->blobs.size && tables_stream.size);
    read_tables(tables_stream);
}

static struct stream row(unsigned table, uint32_t id)
{
    struct stream s = md->tables[table];
    require(id && id <= md->rows[table]);
    s = at(s, (size_t)(id - 1) * md->width[table]);
    return take(&s, md->width[table]);
}

static uint32_t type_scope(const char *ns, const char *type)
{
    uint32_t i;

    for (i = 1; i <= md->rows[TypeRef]; ++i)
    {
        struct stream entry = row(TypeRef, i);
        uint32_t scope = read_uint(&entry, md->scope_size);

        if (!strcmp(name(&entry), type) && !strcmp(name(&entry), ns)) return scope;
    }
    return 0;
}

static int check_foundation_scope(void)
{
    uint32_t scope = type_scope("Windows.Foundation", "IAsyncOperation`1");

    return scope && scope == type_scope("Windows.Foundation.Collections", "IVectorView`1");
}

static int match_type(struct stream *sig, unsigned kind, const char *ns, const char *type)
{
    uint32_t token, table;
    struct stream entry;

    if (!sig->size || read_uint(sig, 1) != kind) return 0;
    token = compressed(sig);
    if ((token & 3) > 1) return 0;
    table = (token & 3) ? TypeRef : TypeDef;
    entry = at(row(table, token >> 2), table == TypeRef ? md->scope_size : 4);
    return !strcmp(name(&entry), type) && !strcmp(name(&entry), ns);
}

static int generic(struct stream *sig, const char *ns, const char *type)
{
    return sig->size && read_uint(sig, 1) == GenericInst && match_type(sig, Class, ns, type) && compressed(sig) == 1;
}

static int signature(struct stream sig, int query)
{
    if (read_uint(&sig, 1) != 0x20 || compressed(&sig) != (query ? 3 : 0)) return 0;
    if (query && !generic(&sig, "Windows.Foundation", "IAsyncOperation`1")) return 0;
    if (!generic(&sig, "Windows.Foundation.Collections", "IVectorView`1")) return 0;
    if (query && (!match_type(&sig, Class, "Windows.Media.Core", "CodecInfo") ||
                  !match_type(&sig, ValueType, "Windows.Media.Core", "CodecKind") ||
                  !match_type(&sig, ValueType, "Windows.Media.Core", "CodecCategory"))) return 0;
    return sig.size == 1 && read_uint(&sig, 1) == String;
}

static uint32_t first_method(uint32_t type)
{
    unsigned size = index_size(MethodDef);
    struct stream s = at(row(TypeDef, type), md->width[TypeDef] - size);
    return read_uint(&s, size);
}

static int check_method(const char *type, int query)
{
    const char *method = query ? "FindAllAsync" : "get_Subtypes";
    uint32_t i, j, limit;

    for (i = 1; i <= md->rows[TypeDef]; ++i)
    {
        struct stream def = at(row(TypeDef, i), 4);
        if (strcmp(name(&def), type) != 0 || strcmp(name(&def), "Windows.Media.Core") != 0) continue;
        limit = i == md->rows[TypeDef] ? md->rows[MethodDef] + 1 : first_method(i + 1);
        for (j = first_method(i); j < limit; ++j)
        {
            struct stream m = at(row(MethodDef, j), 8), blob;
            uint32_t size;
            if (strcmp(name(&m), method) != 0) continue;
            blob = at(md->blobs, read_uint(&m, md->blob_size));
            size = compressed(&blob);
            return signature(take(&blob, size), query);
        }
    }
    return 0;
}

static int match_string(struct stream *s, const char *expected)
{
    size_t size = strlen(expected);
    return s->size && compressed(s) == size && size <= s->size && !memcmp(take(s, size).ptr, expected, size);
}

static int check_static(const char *class_name, const char *iface, uint32_t version)
{
    uint32_t i;

    for (i = 1; i <= md->rows[CustomAttribute]; ++i)
    {
        struct stream attr = row(CustomAttribute, i), def, member, ref, blob;
        uint32_t parent = read_uint(&attr, md->parent_size);
        uint32_t ctor = read_uint(&attr, md->ctor_size);
        uint32_t owner, size;

        if ((parent & 31) != 3 || (ctor & 7) != 3 || !(ctor >> 3) || (ctor >> 3) > md->rows[MemberRef]) continue;
        def = at(row(TypeDef, parent >> 5), 4);
        if (strcmp(name(&def), class_name) != 0) continue;
        member = row(MemberRef, ctor >> 3);
        owner = read_uint(&member, md->width[MemberRef] - md->string_size - md->blob_size);
        if ((owner & 7) != 1 || strcmp(name(&member), ".ctor") != 0) continue;
        ref = at(row(TypeRef, owner >> 3), md->scope_size);
        if (strcmp(name(&ref), "StaticAttribute") != 0 || strcmp(name(&ref), "Windows.Foundation.Metadata") != 0) continue;
        blob = at(md->blobs, read_uint(&attr, md->blob_size));
        size = compressed(&blob);
        blob = take(&blob, size);
        if (read_uint(&blob, 2) != 1 || !match_string(&blob, iface)) continue;
        return read_uint(&blob, 4) == version && match_string(&blob, "Windows.Foundation.UniversalApiContract") &&
               blob.size == 2 && !read_uint(&blob, 2);
    }
    return 0;
}

static struct stream blob_at(struct stream *s);

static int check_attributes(void)
{
    static const unsigned tables[] = {6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 44, 43};
    uint32_t i;
    unsigned invalid = 0;

    for (i = 1; i <= md->rows[CustomAttribute]; ++i)
    {
        struct stream attr = row(CustomAttribute, i);
        uint32_t parent = read_uint(&attr, md->parent_size);
        uint32_t ctor = read_uint(&attr, md->ctor_size);
        uint32_t tag = ctor & 7, id = ctor >> 3;
        struct stream value = blob_at(&attr);
        if ((parent & 31) >= sizeof(tables) / sizeof(*tables) || !(parent >> 5) ||
            (parent >> 5) > md->rows[tables[parent & 31]] || value.size < 4 || read_uint(&value, 2) != 1)
        {
            fprintf(stderr, "CustomAttribute %u invalid parent %#x or value\n", i, parent);
            return 0;
        }
        if ((tag == 2 || tag == 3) && id && id <= md->rows[tag == 2 ? MethodDef : MemberRef]) continue;
        fprintf(stderr, "CustomAttribute %u parent %#x has invalid constructor %#x\n", i, parent, ctor);
        ++invalid;
    }
    return md->rows[CustomAttribute] && !invalid;
}

static void check(const char *what, int success)
{
    ++checks;
    if (success) return;
    ++failures;
    fprintf(stderr, "FAIL %s\n", what);
}

static struct stream map_rva(struct stream file, struct stream sections, unsigned count, uint32_t rva)
{
    while (count--)
    {
        struct stream section = at(take(&sections, 40), 12);
        uint32_t start = read_uint(&section, 4), size = read_uint(&section, 4);
        uint32_t offset = read_uint(&section, 4);
        if (rva >= start && rva - start < size)
        {
            struct stream raw = at(file, offset);
            return at(take(&raw, size), rva - start);
        }
    }
    require(0);
    return file;
}

static void load(struct metadata *input, const char *path)
{
    FILE *file = fopen(path, "rb");
    struct stream pe, opt, sections, cli, file_data, root;
    uint32_t size, count, magic;
    long length;

    if (!file)
    {
        perror(path);
        exit(2);
    }
    md = input;
    md->path = path;
    require(!fseek(file, 0, SEEK_END));
    length = ftell(file);
    require(length > 0 && !fseek(file, 0, SEEK_SET));
    md->bytes = malloc(length);
    require(md->bytes && fread(md->bytes, 1, length, file) == (size_t)length);
    fclose(file);
    file_data = (struct stream){md->bytes, (size_t)length};
    pe = at(file_data, 60);
    pe = at(file_data, read_uint(&pe, 4));
    require(read_uint(&pe, 4) == 0x4550);
    take(&pe, 2);
    count = read_uint(&pe, 2);
    take(&pe, 12);
    size = read_uint(&pe, 2);
    take(&pe, 2);
    opt = take(&pe, size);
    sections = pe;
    md->optional = opt;
    md->sections = sections;
    md->section_count = count;
    magic = read_uint(&opt, 2);
    require(magic == 0x10b || magic == 0x20b);
    take(&opt, (magic == 0x10b ? 96 : 112) - 2 + 14 * 8);
    cli = map_rva(file_data, sections, count, read_uint(&opt, 4));
    take(&cli, 8);
    root = map_rva(file_data, sections, count, read_uint(&cli, 4));
    read_streams(take(&root, read_uint(&cli, 4)));
}

static struct stream blob_at(struct stream *s)
{
    struct stream data = at(md->blobs, read_uint(s, md->blob_size));
    uint32_t size = compressed(&data);
    return take(&data, size);
}

struct text
{
    char data[4096];
    size_t len;
};

static void append(struct text *out, const char *format, ...)
{
    size_t space = sizeof(out->data) - out->len;
    va_list args;
    int len;

    va_start(args, format);
    len = vsnprintf(out->data + out->len, space, format, args);
    va_end(args);
    require(len >= 0 && (size_t)len < space);
    out->len += len;
}

static void type_name(struct text *out, unsigned table, uint32_t id)
{
    struct stream entry = at(row(table, id), table == TypeRef ? md->scope_size : 4);
    const char *type = name(&entry);
    const char *ns = name(&entry);
    append(out, "%s.%s", ns, type);
}

static uint32_t find_type(const char *full)
{
    uint32_t i;
    for (i = 1; i <= md->rows[TypeDef]; ++i)
    {
        struct stream entry = at(row(TypeDef, i), 4);
        const char *type = name(&entry);
        const char *ns = name(&entry);
        size_t len = strlen(ns);
        if (!strncmp(full, ns, len) && full[len] == '.' && !strcmp(full + len + 1, type)) return i;
    }
    return 0;
}

static void describe_type(struct stream *sig, struct text *out, unsigned depth, int project);

static void describe_token(uint32_t token, struct text *out, unsigned depth)
{
    require(depth < 32);
    if ((token & 3) == 2)
    {
        struct stream spec = row(TypeSpec, token >> 2);
        struct stream sig = blob_at(&spec);
        describe_type(&sig, out, depth + 1, 0);
        require(!sig.size);
    }
    else
    {
        require((token & 3) <= 1);
        type_name(out, token & 1 ? TypeRef : TypeDef, token >> 2);
    }
}

static void describe_type(struct stream *sig, struct text *out, unsigned depth, int project)
{
    static const char *const primitives[] = {"?", "void", "bool", "char", "i1", "u1", "i2", "u2",
        "i4", "u4", "i8", "u8", "r4", "r8", "string"};
    unsigned code = read_uint(sig, 1), i, count;

    require(depth < 32);
    if (code > 0 && code < sizeof(primitives) / sizeof(*primitives)) append(out, "%s", primitives[code]);
    else if (code == 0x13 || code == 0x1e) append(out, "%s%u", code == 0x13 ? "!" : "!!", compressed(sig));
    else if (code == 0x1c) append(out, "object");
    else if (code == 0x18) append(out, "intptr");
    else if (code == 0x19) append(out, "uintptr");
    else if (code == 0x20 || code == 0x1f)
    {
        append(out, code == 0x20 ? "modopt(" : "modreq(");
        describe_token(compressed(sig), out, depth + 1);
        append(out, ")");
        describe_type(sig, out, depth + 1, project);
    }
    else if (code == 0x10 || code == 0x1d)
    {
        append(out, "%s", code == 0x10 ? "&" : "[]");
        describe_type(sig, out, depth + 1, project);
    }
    else if (code == GenericInst)
    {
        size_t start = out->len;
        if (md->strict)
        {
            struct stream head = *sig;
            if (read_uint(&head, 1) != Class || (compressed(&head) & 3) != 1)
            {
                md->invalid_signature = 1;
                return;
            }
        }
        describe_type(sig, out, depth + 1, project);
        count = compressed(sig);
        if (md->strict)
        {
            const char *arity = strrchr(out->data + start, '`');
            char *end;
            if (!arity || strtoul(arity + 1, &end, 10) != count || *end) md->invalid_signature = 1;
        }
        require(count && count <= sig->size);
        append(out, "<");
        for (i = 0; i < count; ++i)
        {
            if (i) append(out, ",");
            describe_type(sig, out, depth + 1, project);
        }
        append(out, ">");
    }
    else if (code == Class || code == ValueType)
    {
        struct text type = {0};
        const char *str = type.data;
        describe_token(compressed(sig), &type, depth + 1);
        if (project)
        {
            static const struct { const char *winrt, *clr; } projections[] =
            {
                {"Windows.Foundation.HResult", "System.Exception"},
                {"Windows.Foundation.Collections.IVectorView`1", "System.Collections.Generic.IReadOnlyList`1"},
                {"Windows.Foundation.Collections.IVector`1", "System.Collections.Generic.IList`1"},
                {"Windows.Foundation.Collections.IMapView`2", "System.Collections.Generic.IReadOnlyDictionary`2"},
                {"Windows.Foundation.Collections.IMap`2", "System.Collections.Generic.IDictionary`2"},
                {"Windows.Foundation.EventRegistrationToken", "System.Runtime.InteropServices.WindowsRuntime.EventRegistrationToken"}
            };
            for (i = 0; i < sizeof(projections) / sizeof(*projections); ++i)
                if (!strcmp(str, projections[i].winrt))
                {
                    if (!i) code = Class;
                    str = projections[i].clr;
                    break;
                }
        }
        append(out, "%c%s", code == Class ? 'C' : 'V', str);
    }
    else
    {
        fprintf(stderr, "%s unsupported element %#x\n", md->path, code);
        exit(2);
    }
}

static void method_signature(struct stream sig, struct text *out, int project)
{
    unsigned convention = read_uint(&sig, 1), count, i;

    append(out, "%02x ", convention);
    if (convention & 0x10) append(out, "generic%u ", compressed(&sig));
    count = compressed(&sig);
    describe_type(&sig, out, 0, project);
    append(out, "(");
    for (i = 0; i < count; ++i)
    {
        if (i) append(out, ",");
        describe_type(&sig, out, 0, project);
    }
    append(out, ")");
    require(!sig.size);
}

static uint32_t method_end(uint32_t type)
{
    return type == md->rows[TypeDef] ? md->rows[MethodDef] + 1 : first_method(type + 1);
}

static void describe_definition(uint32_t id, struct text *out)
{
    struct stream def = row(TypeDef, id);
    uint32_t flags = read_uint(&def, 4), i, owner, ctor, base, n = 0;
    unsigned token_size = CODED(2, TypeDef, TypeRef, TypeSpec);
    unsigned owner_size = CODED(1, TypeDef, MethodDef);

    append(out, "%x ", flags);
    take(&def, (size_t)2 * md->string_size);
    base = read_uint(&def, token_size);
    if (base) describe_token(base, out, 0);
    for (i = 1; i <= md->rows[GenericParam]; ++i)
    {
        struct stream g = row(GenericParam, i);
        unsigned number = read_uint(&g, 2), attributes = read_uint(&g, 2);
        owner = read_uint(&g, owner_size);
        if (owner == (id << 1))
        {
            require(number == n++);
            append(out, " !%u:%s/%u", number, name(&g), attributes);
        }
    }
    for (i = 1; i <= md->rows[CustomAttribute]; ++i)
    {
        struct stream attr = row(CustomAttribute, i), member, data;
        struct text type = {0};
        if (read_uint(&attr, md->parent_size) != ((id << 5) | 3)) continue;
        ctor = read_uint(&attr, md->ctor_size);
        if ((ctor & 7) != 3) continue;
        member = row(MemberRef, ctor >> 3);
        owner = read_uint(&member, md->width[MemberRef] - md->string_size - md->blob_size);
        if ((owner & 7) != 1 || strcmp(name(&member), ".ctor") != 0) continue;
        type_name(&type, TypeRef, owner >> 3);
        if (strcmp(type.data, "Windows.Foundation.Metadata.GuidAttribute") != 0) continue;
        data = blob_at(&attr);
        append(out, " guid=");
        while (data.size) append(out, "%02x", read_uint(&data, 1));
    }
    for (i = 1; i <= md->rows[9]; ++i)
    {
        struct stream impl = row(9, i);
        if (read_uint(&impl, index_size(TypeDef)) != id) continue;
        append(out, " requires ");
        describe_token(read_uint(&impl, token_size), out, 0);
    }
    for (i = first_method(id); i < method_end(id); ++i)
    {
        struct stream method = at(row(MethodDef, i), 6);
        unsigned attributes = read_uint(&method, 2);
        append(out, "\n %x %s ", attributes, name(&method));
        method_signature(blob_at(&method), out, 0);
    }
}

static void check_foundation(struct metadata *reference, struct metadata *actual)
{
    uint32_t i, id, count = 0;

    md = reference;
    for (i = 1; i <= reference->rows[TypeDef]; ++i)
    {
        struct text type = {0}, expected = {0}, value = {0};
        const char *arity;

        type_name(&type, TypeDef, i);
        arity = strchr(type.data, '`');
        if (!arity || strncmp(type.data, "Windows.Foundation.", 19) != 0) continue;
        if (strchr(type.data + 19, '.') && strncmp(type.data + 19, "Collections.", 12) != 0) continue;
        ++count;
        describe_definition(i, &expected);
        require(strstr(expected.data, " guid=") && (arity[1] == '1' || arity[1] == '2') && !arity[2]);
        md = actual;
        id = find_type(type.data);
        if (id) describe_definition(id, &value);
        check(type.data, id && !strcmp(expected.data, value.data));
        if (id && strcmp(expected.data, value.data) != 0)
            fprintf(stderr, "expected %s\nreceived %s\n", expected.data, value.data);
        md = reference;
    }
    check("24 open Foundation types in reference", count == 24);
    md = actual;
    check("valid CustomAttribute constructors", check_attributes());
}

static const char *assembly_name(void);
static const char *owner_of(const char *ns);

static int valid_client_ref(uint32_t id)
{
    struct stream entry = row(TypeRef, id), assembly;
    unsigned scope = read_uint(&entry, md->scope_size);
    const char *target, *ns;

    name(&entry);
    ns = name(&entry);
    if ((scope & 3) != 2 || !(scope >> 2) || (scope >> 2) > md->rows[AssemblyRef]) return 0;
    assembly = at(row(AssemblyRef, scope >> 2), 8);
    if ((read_uint(&assembly, 4) & 0xe00) != 0x200) return 0;
    take(&assembly, md->blob_size);
    target = name(&assembly);
    return !strcasecmp(target, "Windows") || !strcasecmp(target, owner_of(ns));
}

static void resolve(struct metadata *client, struct metadata *files, int count)
{
    uint32_t i, id, first = checks, errors = failures;
    unsigned types = 0, methods = 0;
    int j;

    md = client;
    for (i = 1; i <= client->rows[TypeRef]; ++i)
    {
        struct text type = {0};
        unsigned found = 0;

        type_name(&type, TypeRef, i);
        if (strncmp(type.data, "Windows.", 8) != 0) continue;
        ++types;
        for (j = 0; j < count; ++j)
        {
            md = &files[j];
            if (!strcasecmp(assembly_name(), owner_of(type.data)) && find_type(type.data)) ++found;
        }
        md = client;
        check(type.data, found == 1 && valid_client_ref(i));
    }
    for (i = 1; i <= client->rows[MemberRef]; ++i)
    {
        struct stream ref = row(MemberRef, i);
        unsigned parent = read_uint(&ref, md->width[MemberRef] - md->string_size - md->blob_size);
        struct text owner = {0}, expected = {0}, label = {0};
        const char *member = name(&ref);
        unsigned found = 0;

        if ((parent & 7) == 1) type_name(&owner, TypeRef, parent >> 3);
        else if ((parent & 7) == 4)
        {
            struct stream spec = row(TypeSpec, parent >> 3);
            struct stream sig = blob_at(&spec);
            if (read_uint(&sig, 1) != GenericInst) continue;
            take(&sig, 1);
            describe_token(compressed(&sig), &owner, 0);
        }
        if (strncmp(owner.data, "Windows.", 8) != 0) continue;
        ++methods;
        method_signature(blob_at(&ref), &expected, 1);
        append(&label, "%s.%s %s", owner.data, member, expected.data);
        for (j = 0; j < count; ++j)
        {
            uint32_t k;
            md = &files[j];
            if (strcasecmp(assembly_name(), owner_of(owner.data)) != 0) continue;
            id = find_type(owner.data);
            if (!id) continue;
            for (k = first_method(id); k < method_end(id); ++k)
            {
                struct stream method = at(row(MethodDef, k), 8);
                struct text actual = {0};
                if (strcmp(name(&method), member) != 0) continue;
                method_signature(blob_at(&method), &actual, 1);
                if (!strcmp(actual.data, expected.data)) ++found;
            }
        }
        check(label.data, found == 1);
        md = client;
    }
    check("nonempty Windows references", types && methods);
    printf("%s %u TypeRefs %u MemberRefs %u checks, %u failures\n", client->path, types, methods,
           checks - first, failures - errors);
}

static uint32_t peek(struct stream stream, size_t offset, unsigned size)
{
    take(&stream, offset);
    return read_uint(&stream, size);
}

static int image_size_valid(void)
{
    struct stream opt = md->optional;
    uint32_t align = peek(opt, 32, 4), size = peek(opt, 56, 4);
    uint64_t end = peek(opt, 60, 4);
    unsigned i;

    if (!align || (align & (align - 1))) return 0;
    for (i = 0; i < md->section_count; i++)
    {
        struct stream section = at(md->sections, (size_t)40 * i);
        uint32_t start = peek(section, 12, 4);
        uint32_t raw = peek(section, 16, 4), virt = peek(section, 8, 4);
        if ((start % align) || start < end) return 0;
        end = (uint64_t)start + (virt ? virt : raw);
    }
    return size == ((end + align - 1) & ~((uint64_t)align - 1));
}

static int sorted_tables(void)
{
    const unsigned keys[] = {9, 11, 12, 13, 14, 15, 16, 18, 21, 24, 25, 28, 29, 41, 42, 44};
    unsigned k, i;

    for (k = 0; k < sizeof(keys) / sizeof(*keys); ++k)
    {
        unsigned table = keys[k], offset = 0, size = index_size(TypeDef);
        uint64_t previous = 0;

        if (!md->rows[table]) continue;
        if (!(md->sorted & ((uint64_t)1 << table)))
        {
            if (table == 18 || table == 21) continue;
            return 0;
        }
        switch (table)
        {
        case 11: offset = 2; size = CODED(2, Field, Param, 23); break;
        case 12: size = md->parent_size; break;
        case 13: size = CODED(1, Field, Param); break;
        case 14: offset = 2; size = CODED(2, TypeDef, MethodDef, Assembly); break;
        case 15: offset = 6; break;
        case 16: case 29: offset = 4; size = index_size(Field); break;
        case 24: offset = 2 + index_size(MethodDef); size = CODED(1, 20, 23); break;
        case 28: offset = 2; size = CODED(1, Field, MethodDef); break;
        case 42: offset = 4; size = CODED(1, TypeDef, MethodDef); break;
        case 44: size = index_size(GenericParam); break;
        case 9: case 18: case 21: case 25: case 41: break;
        default: return 0;
        }
        for (i = 1; i <= md->rows[table]; ++i)
        {
            struct stream entry = row(table, i);
            uint64_t key = peek(entry, offset, size);
            /* Windows split files can retain declaration order within each InterfaceImpl class. */
            if (table == 9 && md->generated) key = (key << 32) | peek(entry, size, CODED(2, TypeDef, TypeRef, TypeSpec));
            if (table == GenericParam) key = (key << 16) | peek(entry, 0, 2);
            if (key < previous)
            {
                if (!md->negative) fprintf(stderr, "table %u row %u out of order\n", table, i);
                return 0;
            }
            previous = key;
        }
    }
    return 1;
}

static const char *assembly_name(void)
{
    struct stream s = at(row(Assembly, 1), 16 + md->blob_size);
    return name(&s);
}

static int flags_valid(void)
{
    uint32_t i;
    if ((peek(row(Assembly, 1), 12, 4) & 0xe00) != 0x200) return 0;
    for (i = 1; i <= md->rows[AssemblyRef]; ++i)
    {
        struct stream ref = row(AssemblyRef, i), field = at(ref, 12 + md->blob_size);
        unsigned flags = peek(ref, 8, 4) & 0xe00;
        int clr = !strcmp(name(&field), "mscorlib");
        static const uint8_t token[] = {0xb7, 0x7a, 0x5c, 0x56, 0x19, 0x34, 0xe0, 0x89};
        struct stream key;
        if (flags != (clr ? 0u : 0x200u)) return 0;
        if (peek(ref, 0, 4) != 0x00ff00ff || peek(ref, 4, 4) != 0x00ff00ff) return 0;
        take(&ref, 12);
        key = blob_at(&ref);
        if (clr ? key.size != sizeof(token) || memcmp(key.ptr, token, sizeof(token)) != 0 : key.size != 0) return 0;
    }
    for (i = 2; i <= md->rows[TypeDef]; ++i)
        if (!(peek(row(TypeDef, i), 0, 4) & 0x4000)) return 0;
    return 1;
}

static int valid_identity(void)
{
    struct stream module = at(row(0, 1), 2);
    const char *identity = assembly_name(), *filename = name(&module);
    const char *base = strrchr(md->path, '/');
    unsigned i;

    base = base ? base + 1 : md->path;
    if (md->rows[0] != 1 || md->rows[Assembly] != 1 || strcasecmp(base, filename) != 0 ||
        strncmp(identity, filename, strlen(identity)) != 0 || strcmp(filename + strlen(identity), ".winmd") != 0)
        return 0;
    for (i = 2; i <= md->rows[TypeDef]; ++i)
    {
        struct stream type = at(row(TypeDef, i), 4 + md->string_size);
        const char *ns = name(&type);
        if (strcmp(owner_of(ns), identity) != 0) return 0;
    }
    for (i = 0; i < 4; ++i)
        if (peek(row(Assembly, 1), 4 + 2 * i, 2) != 255) return 0;
    return 1;
}

static int namespace_in(const char *ns, const char *assembly)
{
    size_t length = strlen(assembly);
    return !strncasecmp(ns, assembly, length) && (!ns[length] || ns[length] == '.');
}

static const char *owner_of(const char *ns)
{
    static char assembly[128];
    const char *end;

    if (namespace_in(ns, "System")) return "mscorlib";
    if (!namespace_in(ns, "Windows") || !ns[7]) return "";
    if (namespace_in(ns, "Windows.UI.Xaml")) return "Windows.UI.Xaml";
    if (namespace_in(ns, "Windows.Management.Setup")) return "Windows.Management.Setup";
    end = strchr(ns + 8, '.');
    if (!end) return ns;
    require((size_t)(end - ns) < sizeof(assembly));
    memcpy(assembly, ns, end - ns);
    assembly[end - ns] = 0;
    return assembly;
}

static int scopes_valid(void)
{
    const char *self = assembly_name();
    unsigned i;

    for (i = 1; i <= md->rows[TypeRef]; ++i)
    {
        struct stream ref = row(TypeRef, i);
        unsigned scope = read_uint(&ref, md->scope_size);
        const char *type = name(&ref), *ns = name(&ref);
        const char *owner = owner_of(ns), *target = self;
        if (scope == 4)
        {
            if (!strcasecmp(self, owner)) continue;
        }
        else if ((scope & 3) == 2 && (scope >> 2) && (scope >> 2) <= md->rows[AssemblyRef])
        {
            struct stream assembly = at(row(AssemblyRef, scope >> 2), 12 + md->blob_size);
            target = name(&assembly);
            if (strcasecmp(owner, self) != 0 && !strcasecmp(target, owner)) continue;
        }
        if (!md->negative) fprintf(stderr, "%s.%s scope %#x %s expected %s\n", ns, type, scope, target, owner);
        return 0;
    }
    for (i = 1; i <= md->rows[AssemblyRef]; ++i)
    {
        struct stream ar = at(row(AssemblyRef, i), 12 + md->blob_size);
        const char *target = name(&ar);
        if (!strcmp(target, "mscorlib")) continue;
        if (!strcasecmp(target, self) || strcasecmp(target, owner_of(target)) != 0) return 0;
    }
    return 1;
}

static int signatures_valid(void)
{
    const unsigned list[] = {Field, MethodDef, MemberRef, 23, TypeSpec};
    uint32_t i, k;

    md->invalid_signature = 0;
    md->strict = 1;
    for (k = 0; k < sizeof(list) / sizeof(*list); k++)
    {
        unsigned table = list[k];
        for (i = 1; i <= md->rows[table]; ++i)
        {
            struct stream entry = row(table, i), sig;
            struct text out = {0};
            unsigned n = 0;
            if (table == MethodDef) take(&entry, 8 + md->string_size);
            else take(&entry, entry.size - md->blob_size);
            sig = blob_at(&entry);
            if (table != TypeSpec)
            {
                unsigned call = read_uint(&sig, 1);
                if (table != Field && call != 6) n = compressed(&sig);
            }
            do describe_type(&sig, &out, 0, 0); while (!md->invalid_signature && n--);
            if (sig.size || md->invalid_signature)
            {
                if (!md->negative) fprintf(stderr, "bad signature table %u row %u %s\n", table, i, out.data);
                md->strict = 0;
                return 0;
            }
        }
    }
    md->strict = 0;
    return 1;
}

static int version_valid(void)
{
    static const char version[20] = "WindowsRuntime 1.4";
    return md->version.size == sizeof(version) && !memcmp(md->version.ptr, version, sizeof(version));
}

static int unique_mvid(uint8_t (*ids)[16], int index)
{
    struct stream module = at(row(0, 1), 2 + md->string_size);
    unsigned id = read_uint(&module, module.size / 3);
    static const uint8_t zero[16];
    int i;

    if (!id || id > md->guids.size / 16) return 0;
    memcpy(ids[index], md->guids.ptr + (size_t)16 * (id - 1), 16);
    for (i = 0; i < index; ++i)
        if (!memcmp(ids[index], ids[i], 16)) return 0;
    return memcmp(ids[index], zero, 16) != 0;
}

static int has_default(uint32_t type, const char *expected)
{
    uint32_t i, found = 0;
    for (i = 1; i <= md->rows[CustomAttribute]; ++i)
    {
        struct stream attr = row(CustomAttribute, i), impl, member;
        uint32_t parent = read_uint(&attr, md->parent_size), ctor, owner;
        struct text target = {0}, attribute = {0};

        if ((parent & 31) != 5) continue;
        impl = row(9, parent >> 5);
        if (read_uint(&impl, index_size(TypeDef)) != type) continue;
        ctor = read_uint(&attr, md->ctor_size);
        if ((ctor & 7) != 3) continue;
        member = row(MemberRef, ctor >> 3);
        owner = read_uint(&member, md->width[MemberRef] - md->string_size - md->blob_size);
        if ((owner & 7) != 1) continue;
        type_name(&attribute, TypeRef, owner >> 3);
        if (strcmp(attribute.data, "Windows.Foundation.Metadata.DefaultAttribute") != 0) continue;
        describe_token(read_uint(&impl, CODED(2, TypeDef, TypeRef, TypeSpec)), &target, 0);
        if (strcmp(target.data, expected) != 0) return 0;
        ++found;
    }
    return found == 1;
}

static void check_defaults(void)
{
    static const struct { const char *class, *iface; } defaults[] =
    {
        {"Windows.Media.Core.CodecQuery", "Windows.Media.Core.ICodecQuery"},
        {"Windows.Media.Core.CodecInfo", "Windows.Media.Core.ICodecInfo"},
        {"Windows.ApplicationModel.Package", "Windows.ApplicationModel.IPackage"},
        {"Windows.ApplicationModel.Resources.Core.ResourceMap", "Windows.ApplicationModel.Resources.Core.IResourceMap"},
        {"Windows.Storage.StorageFile", "Windows.Storage.IStorageFile"},
        {"Windows.Storage.StorageFolder", "Windows.Storage.IStorageFolder"},
        {"Windows.UI.Core.CoreDispatcher", "Windows.UI.Core.ICoreDispatcher"}
    };
    unsigned i;
    for (i = 0; i < sizeof(defaults) / sizeof(*defaults); ++i)
    {
        uint32_t type;
        if (strcasecmp(owner_of(defaults[i].class), assembly_name()) != 0) continue;
        type = find_type(defaults[i].class);
        check(defaults[i].iface, type && has_default(type, defaults[i].iface));
    }
}

static void check_format(uint8_t (*ids)[16], int index)
{
    unsigned prior = failures;
    check("PE SizeOfImage covers aligned virtual sections", image_size_valid());
    check("WinMD version", version_valid());
    check("WindowsRuntime flags", flags_valid());
    check("Assembly and Module identity", valid_identity());
    check("unique module version ID", unique_mvid(ids, index));
    check("TypeRef and AssemblyRef scopes", scopes_valid());
    check("sorted metadata tables", sorted_tables());
    check("compressed signature blobs and generic TypeRefs", signatures_valid());
    check("attribute parents, constructors and blobs", check_attributes());
    check_defaults();
    if (failures != prior) fprintf(stderr, "%s %u format failures\n", md->path, failures - prior);
}

static int rejects_change(const uint8_t *field, uint8_t mask, int (*validate)(void))
{
    uint8_t *byte = md->bytes + (field - md->bytes);
    int rejected;

    require(validate());
    *byte ^= mask;
    rejected = !validate();
    *byte ^= mask;
    return rejected;
}

static void check_negative(void)
{
    uint32_t i, query = find_type("Windows.Media.Core.CodecQuery");

    require(query != 0);

    md->negative = 1;
    check("mis-sized PE image", rejects_change(md->optional.ptr + 57, 0x10, image_size_valid));
    check("incorrect TypeRef scope", rejects_change(row(TypeRef, 1).ptr, 1, scopes_valid));
    check("corrupt version", rejects_change(md->version.ptr, 1, version_valid));
    check("missing WindowsRuntime assembly flag", rejects_change(row(Assembly, 1).ptr + 13, 2, flags_valid));
    check("missing WindowsRuntime type flag", rejects_change(row(TypeDef, 2).ptr + 1, 0x40, flags_valid));
    check("inconsistent assembly version", rejects_change(row(Assembly, 1).ptr + 4, 1, valid_identity));
    check("inconsistent module name", rejects_change(row(0, 1).ptr + 2, 1, valid_identity));
    check("unsorted InterfaceImpl", rejects_change(row(9, 1).ptr + 1, 0x80, sorted_tables));
    for (i = first_method(query); i < method_end(query); ++i)
    {
        struct stream method = at(row(MethodDef, i), 8);
        struct stream sig;
        const uint8_t *token, *length, *kind;

        if (strcmp(name(&method), "FindAllAsync") != 0) continue;
        sig = blob_at(&method);
        length = sig.ptr - 1;
        take(&sig, 1);
        compressed(&sig);
        if (read_uint(&sig, 1) != GenericInst) continue;
        kind = sig.ptr;
        if (read_uint(&sig, 1) != Class) continue;
        if ((compressed(&sig) & 3) != 1) continue;
        token = sig.ptr - 1;
        check("GENERICINST over a value type", rejects_change(kind, Class ^ ValueType, signatures_valid));
        check("GENERICINST over TypeDef", rejects_change(token, 1, signatures_valid));
        check("trailing signature byte", rejects_change(length, *length ^ (*length + 1), signatures_valid));
        return;
    }
    check("generic FindAllAsync fixture", 0);
}

static void check_hresults(struct metadata *files, int count)
{
    static const struct { const char *type, *method, *result; } results[] =
    {
        {"Windows.Foundation.IAsyncInfo", "get_ErrorCode", "VWindows.Foundation.HResult"},
        {"Windows.Management.Deployment.IDeploymentResult", "get_ExtendedErrorCode", "VWindows.Foundation.HResult"},
        {"Windows.Management.Deployment.DeploymentResult", "get_ExtendedErrorCode", "VWindows.Foundation.HResult"},
        {"Windows.Media.Playback.IMediaPlayerFailedEventArgs", "get_ExtendedErrorCode", "VWindows.Foundation.HResult"},
        {"Windows.Media.Playback.MediaPlayerFailedEventArgs", "get_ExtendedErrorCode", "VWindows.Foundation.HResult"},
        {"Windows.Security.Authentication.OnlineId.IOnlineIdSystemTicketResult", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.Security.Authentication.OnlineId.OnlineIdSystemTicketResult", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.Security.Authentication.OnlineId.IOnlineIdServiceTicket", "get_ErrorCode", "i4"},
        {"Windows.Security.Authentication.OnlineId.OnlineIdServiceTicket", "get_ErrorCode", "i4"},
        {"Windows.UI.Composition.ICompositionEffectFactory", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.UI.Composition.CompositionEffectFactory", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.UI.Notifications.IToastFailedEventArgs", "get_ErrorCode", "VWindows.Foundation.HResult"},
        {"Windows.UI.Notifications.ToastFailedEventArgs", "get_ErrorCode", "VWindows.Foundation.HResult"},
        {"Windows.Web.Http.IHttpGetBufferResult", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.Web.Http.HttpGetBufferResult", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.Web.Http.IHttpGetInputStreamResult", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.Web.Http.HttpGetInputStreamResult", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.Web.Http.IHttpGetStringResult", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.Web.Http.HttpGetStringResult", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.Web.Http.IHttpRequestResult", "get_ExtendedError", "VWindows.Foundation.HResult"},
        {"Windows.Web.Http.HttpRequestResult", "get_ExtendedError", "VWindows.Foundation.HResult"}
    };
    unsigned i;
    int j;

    for (i = 0; i < sizeof(results) / sizeof(*results); ++i)
    {
        struct text value = {0};
        uint32_t id = 0, method;

        for (j = 0; j < count && !id; ++j)
        {
            md = &files[j];
            id = find_type(results[i].type);
        }
        for (method = id ? first_method(id) : 0; id && method < method_end(id); ++method)
        {
            struct stream entry = at(row(MethodDef, method), 8), sig;

            if (strcmp(name(&entry), results[i].method) != 0) continue;
            sig = blob_at(&entry);
            require(read_uint(&sig, 1) == 0x20 && compressed(&sig) == 0);
            describe_type(&sig, &value, 0, 0);
            break;
        }
        check(results[i].type, !strcmp(value.data, results[i].result));
        if (strcmp(value.data, results[i].result) != 0)
            fprintf(stderr, "%s returns %s, expected %s\n", results[i].method, value.data, results[i].result);
    }
}

int main(int argc, char **argv)
{
    struct metadata input = {0};

    if (argc == 4 && !strcmp(argv[1], "--foundation"))
    {
        struct metadata reference = {0};
        load(&reference, argv[2]);
        load(&input, argv[3]);
        check_foundation(&reference, &input);
        free(reference.bytes);
    }
    else if (argc >= 4 && !strcmp(argv[1], "--resolve"))
    {
        struct metadata *files = calloc(argc - 3, sizeof(*files));
        int i;

        if (!files) return 2;
        load(&input, argv[2]);
        for (i = 3; i < argc; ++i) load(&files[i - 3], argv[i]);
        resolve(&input, files, argc - 3);
        for (i = 3; i < argc; ++i) free(files[i - 3].bytes);
        free(files);
    }
    else if (argc >= 3 && !strcmp(argv[1], "--hresult"))
    {
        struct metadata *files = calloc(argc - 2, sizeof(*files));
        int i;

        if (!files) return 2;
        for (i = 2; i < argc; ++i) load(&files[i - 2], argv[i]);
        check_hresults(files, argc - 2);
        for (i = 2; i < argc; ++i) free(files[i - 2].bytes);
        free(files);
    }
    else if (argc >= 3 && (!strcmp(argv[1], "--check") || !strcmp(argv[1], "--generated")))
    {
        uint8_t (*ids)[16] = calloc(argc - 2, sizeof(*ids));
        int i;
        if (!ids) return 2;
        for (i = 2; i < argc; ++i)
        {
            struct metadata file = {0};
            load(&file, argv[i]);
            file.generated = !strcmp(argv[1], "--generated");
            check_format(ids, i - 2);
            free(file.bytes);
        }
        free(ids);
    }
    else if (argc == 3 && !strcmp(argv[1], "--negative"))
    {
        load(&input, argv[2]);
        check_negative();
    }
    else if (argc == 2)
    {
        load(&input, argv[1]);
        check("ICodecQuery.FindAllAsync", check_method("ICodecQuery", 1));
        check("CodecQuery.FindAllAsync", check_method("CodecQuery", 1));
        check("ICodecInfo.Subtypes", check_method("ICodecInfo", 0));
        check("CodecInfo.Subtypes", check_method("CodecInfo", 0));
        check("Foundation and Collections resolve to the same module or assembly", check_foundation_scope());
        check("CustomAttribute constructor indexes", check_attributes());
        check("CodecSubtypes static contract", check_static("CodecSubtypes", "Windows.Media.Core.ICodecSubtypesStatics", 0x40000));
        check("SpeechRecognizer first static", check_static("SpeechRecognizer", "Windows.Media.SpeechRecognition.ISpeechRecognizerStatics", 0x10000));
        check("SpeechRecognizer second static", check_static("SpeechRecognizer", "Windows.Media.SpeechRecognition.ISpeechRecognizerStatics2", 0x50000));
    }
    else return 2;
    free(input.bytes);
    printf("%u checks, %u failures\n", checks, failures);
    return !!failures;
}
