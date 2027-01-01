/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build libraries that hold only metadata
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WIN32_NO_STATUS
#include <apitest.h>
#include <ntstatus.h>

#define COBJMACROS
#include <initguid.h>
#include <objbase.h>
#include <cor.h>
#include <corerror.h>
#include <corhdr.h>
#include <rometadata.h>
#include <rometadataapi.h>

#define TABLE_MODULE 0x00
#define TABLE_TYPEREF 0x01
#define TABLE_TYPEDEF 0x02
#define TABLE_FIELD 0x04
#define TABLE_METHOD 0x06
#define TABLE_MEMBERREF 0x0a
#define TABLE_CUSTOMATTRIBUTE 0x0c
#define TABLE_EVENTMAP 0x12
#define TABLE_EVENT 0x14
#define TABLE_PROPERTYMAP 0x15
#define TABLE_PROPERTY 0x17
#define TABLE_METHODSEMANTICS 0x18
#define TABLE_MODULEREF 0x1a

#define HEADERS_SIZE 0x200

/* CorOpenFlags */
#define OPEN_READ 0x00
#define OPEN_COPY_MEMORY 0x02
#define OPEN_TAKE_OWNERSHIP 0x20

#pragma pack(push, 1)

typedef struct
{
    USHORT Generation;
    USHORT Name;
    USHORT Mvid;
    USHORT EncId;
    USHORT EncBaseId;
} MODULE_ROW;

typedef struct
{
    USHORT Scope;
    USHORT Name;
    USHORT Namespace;
} TYPEREF_ROW;

typedef struct
{
    ULONG Flags;
    USHORT Name;
    USHORT Namespace;
    USHORT Extends;
    USHORT Fields;
    USHORT Methods;
} TYPEDEF_ROW;

typedef struct
{
    USHORT Flags;
    USHORT Name;
    USHORT Signature;
} FIELD_ROW;

typedef struct
{
    ULONG Rva;
    USHORT ImplFlags;
    USHORT Flags;
    USHORT Name;
    USHORT Signature;
    USHORT Params;
} METHOD_ROW;

typedef struct
{
    USHORT Class;
    USHORT Name;
    USHORT Signature;
} MEMBERREF_ROW;

typedef struct
{
    USHORT Parent;
    USHORT Type;
    USHORT Value;
} CUSTOMATTRIBUTE_ROW;

typedef struct
{
    USHORT Parent;
    USHORT List;
} MAP_ROW;

typedef struct
{
    USHORT Flags;
    USHORT Name;
    USHORT Type;
} EVENT_ROW, PROPERTY_ROW;

typedef struct
{
    USHORT Semantic;
    USHORT Method;
    USHORT Association;
} METHODSEMANTICS_ROW;

#pragma pack(pop)

typedef struct
{
    ULONG Rows[45];
    const void *Tables;
    ULONG TablesSize;
    const void *Strings;
    ULONG StringsSize;
    const void *Blobs;
    ULONG BlobsSize;
    const void *Guids;
    ULONG GuidsSize;
    BOOL NoTables;
} METADATA_PARTS;

BYTE *BuildImage(const METADATA_PARTS *Parts, ULONG *Size);
BYTE *GetMetadata(BYTE *Image, ULONG *Size);
ULONG *FindStream(BYTE *Metadata, const char *Name);
BYTE *CopyBytes(const BYTE *Image, ULONG Size);
void FreeImage(BYTE *Image);
HRESULT OpenImageWithFlags(const BYTE *Image, ULONG Size, DWORD Flags, REFIID Interface, void **Object);
HRESULT OpenImage(const BYTE *Image, ULONG Size, REFIID Interface, void **Object);
