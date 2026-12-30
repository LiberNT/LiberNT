/*
 * PROJECT:     LiberNT application compatibility library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reading the tags of a shim database
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "windef.h"
#include "apphelp.h"

#define SDB_HEAD_SIZE           (sizeof(TAG) + sizeof(DWORD))
#define SDB_UNKNOWN_SIZE        0xffffffff
#define SDB_UNALIGNED_VERSION   1

BOOL WINAPI SdbpReadData(PDB pdb, PVOID dest, DWORD offset, DWORD num)
{
    if (offset > pdb->size || num > pdb->size - offset)
        return FALSE;

    memcpy(dest, pdb->data + offset, num);
    return TRUE;
}

TAG WINAPI SdbGetTagFromTagID(PDB pdb, TAGID tagid)
{
    TAG Tag;

    return SdbpReadData(pdb, &Tag, tagid, sizeof(Tag)) ? Tag : TAG_NULL;
}

static WORD SdbpGetTagType(_In_ PDB Database, _In_ TAGID Tag)
{
    return SdbGetTagFromTagID(Database, Tag) & TAG_TYPE_MASK;
}

static DWORD SdbpGetHeadSize(_In_ WORD Type)
{
    return Type < TAG_TYPE_LIST ? sizeof(TAG) : SDB_HEAD_SIZE;
}

DWORD WINAPI SdbGetTagDataSize(PDB pdb, TAGID tagid)
{
    DWORD Size = 0;

    switch (SdbpGetTagType(pdb, tagid))
    {
        case TAG_NULL:
        case TAG_TYPE_NULL:
            break;

        case TAG_TYPE_BYTE:
            Size = sizeof(BYTE);
            break;

        case TAG_TYPE_WORD:
            Size = sizeof(WORD);
            break;

        case TAG_TYPE_DWORD:
        case TAG_TYPE_STRINGREF:
            Size = sizeof(DWORD);
            break;

        case TAG_TYPE_QWORD:
            Size = sizeof(QWORD);
            break;

        default:
            SdbpReadData(pdb, &Size, tagid + sizeof(TAG), sizeof(Size));
            break;
    }

    if (tagid > pdb->size || Size > pdb->size - tagid)
    {
        SHIM_ERR("Tag 0x%x has more data than the database\n", tagid);
        return SDB_UNKNOWN_SIZE;
    }
    return Size;
}

static PVOID SdbpGetTagData(_In_ PDB Database, _In_ TAGID Tag)
{
    DWORD HeadSize = SdbpGetHeadSize(SdbpGetTagType(Database, Tag));

    if (Tag >= Database->size || HeadSize >= Database->size - Tag)
        return NULL;
    return Database->data + Tag + HeadSize;
}

static BOOL SdbpReadTagData(
    _In_ PDB Database,
    _In_ TAGID Tag,
    _In_ WORD Type,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ DWORD Size)
{
    DWORD DataSize;

    if (!SdbpCheckTagIDType(Database, Tag, Type))
        return FALSE;

    DataSize = SdbGetTagDataSize(Database, Tag);
    return DataSize <= Size && SdbpReadData(Database, Buffer, Tag + SdbpGetHeadSize(Type), DataSize);
}

static TAGID SdbpGetNextTagID(_In_ PDB Database, _In_ TAGID Tag)
{
    WORD Type = SdbpGetTagType(Database, Tag);
    DWORD Size = SdbGetTagDataSize(Database, Tag);

    if (Type == TAG_NULL || (Type == TAG_TYPE_LIST && Size == SDB_UNKNOWN_SIZE))
        return Database->size;

    if (Database->major != SDB_UNALIGNED_VERSION)
        Size = (Size + 1) & ~1;
    return Tag + SdbpGetHeadSize(Type) + Size;
}

TAGID WINAPI SdbGetFirstChild(PDB pdb, TAGID parent)
{
    if (parent == TAGID_ROOT)
        return _TAGID_ROOT < pdb->size ? _TAGID_ROOT : TAGID_NULL;

    if (SdbpGetTagType(pdb, parent) != TAG_TYPE_LIST || SdbpGetNextTagID(pdb, parent) - parent <= SDB_HEAD_SIZE)
        return TAGID_NULL;
    return parent + SDB_HEAD_SIZE;
}

TAGID WINAPI SdbGetNextChild(PDB pdb, TAGID parent, TAGID prev_child)
{
    TAGID End = pdb->size;
    TAGID Next;

    if (parent != TAGID_ROOT)
    {
        if (SdbpGetTagType(pdb, parent) != TAG_TYPE_LIST)
            return TAGID_NULL;
        End = min(End, SdbpGetNextTagID(pdb, parent));
    }

    Next = SdbpGetNextTagID(pdb, prev_child);
    return Next < End ? Next : TAGID_NULL;
}

static TAGID SdbpFindTag(_In_ PDB Database, _In_ TAGID Parent, _In_ TAGID Child, _In_ TAG Tag)
{
    while (Child != TAGID_NULL && SdbGetTagFromTagID(Database, Child) != Tag)
        Child = SdbGetNextChild(Database, Parent, Child);
    return Child;
}

TAGID WINAPI SdbFindFirstTag(PDB pdb, TAGID parent, TAG tag)
{
    return SdbpFindTag(pdb, parent, SdbGetFirstChild(pdb, parent), tag);
}

TAGID WINAPI SdbFindNextTag(PDB pdb, TAGID parent, TAGID prev_child)
{
    return SdbpFindTag(pdb, parent, SdbGetNextChild(pdb, parent, prev_child), SdbGetTagFromTagID(pdb, prev_child));
}

static TAGID SdbpFindString(_In_ PDB Database, _In_ TAGID Tag)
{
    DWORD Offset;

    if (SdbpReadTagData(Database, Tag, TAG_TYPE_STRINGREF, &Offset, sizeof(Offset)))
    {
        if (!Offset || Database->stringtable == TAGID_NULL)
            return TAGID_NULL;

        Tag = Database->stringtable + Offset;
        return SdbGetTagFromTagID(Database, Tag) == TAG_STRINGTABLE_ITEM ? Tag : TAGID_NULL;
    }
    return SdbpCheckTagIDType(Database, Tag, TAG_TYPE_STRING) ? Tag : TAGID_NULL;
}

LPWSTR WINAPI SdbpGetString(PDB pdb, TAGID tagid, PDWORD size)
{
    TAGID String = SdbpFindString(pdb, tagid);

    if (String == TAGID_NULL)
        return NULL;

    if (size)
    {
        *size = SdbGetTagDataSize(pdb, String);
        if (*size > pdb->size - String - SDB_HEAD_SIZE)
            return NULL;
    }
    return SdbpGetTagData(pdb, String);
}

LPWSTR WINAPI SdbGetStringTagPtr(PDB pdb, TAGID tagid)
{
    return pdb ? SdbpGetString(pdb, tagid, NULL) : NULL;
}

BOOL WINAPI SdbReadStringTag(PDB pdb, TAGID tagid, LPWSTR buffer, DWORD size)
{
    TAGID String = SdbpFindString(pdb, tagid);

    return String != TAGID_NULL && SdbpReadTagData(pdb, String, TAG_TYPE_STRING, buffer, size * sizeof(WCHAR));
}

WORD WINAPI SdbReadWORDTag(PDB pdb, TAGID tagid, WORD ret)
{
    WORD Value;

    return SdbpReadTagData(pdb, tagid, TAG_TYPE_WORD, &Value, sizeof(Value)) ? Value : ret;
}

DWORD WINAPI SdbReadDWORDTag(PDB pdb, TAGID tagid, DWORD ret)
{
    DWORD Value;

    return SdbpReadTagData(pdb, tagid, TAG_TYPE_DWORD, &Value, sizeof(Value)) ? Value : ret;
}

QWORD WINAPI SdbReadQWORDTag(PDB pdb, TAGID tagid, QWORD ret)
{
    QWORD Value;

    return SdbpReadTagData(pdb, tagid, TAG_TYPE_QWORD, &Value, sizeof(Value)) ? Value : ret;
}

BOOL WINAPI SdbReadBinaryTag(PDB pdb, TAGID tagid, PBYTE buffer, DWORD size)
{
    return SdbpReadTagData(pdb, tagid, TAG_TYPE_BINARY, buffer, size);
}

PVOID WINAPI SdbGetBinaryTagData(PDB pdb, TAGID tagid)
{
    return SdbpCheckTagIDType(pdb, tagid, TAG_TYPE_BINARY) ? SdbpGetTagData(pdb, tagid) : NULL;
}

static BOOL SdbpReadDatabaseID(_Inout_ PDB Database)
{
    TAGID Root = SdbFindFirstTag(Database, TAGID_ROOT, TAG_DATABASE);
    GUID Value = { 0 };
    TAGID Id;

    if (Root == TAGID_NULL)
    {
        SHIM_ERR("Failed to get root tag\n");
        return FALSE;
    }

    Id = SdbFindFirstTag(Database, Root, TAG_DATABASE_ID);
    if (Id == TAGID_NULL)
    {
        SHIM_ERR("Failed to get the database id\n");
        return FALSE;
    }

    if (!SdbReadBinaryTag(Database, Id, (PBYTE)&Value, sizeof(Value)))
        return FALSE;
    Database->database_id = Value;
    return !SdbIsNullGUID(&Value);
}

BOOL WINAPI SdbGetDatabaseID(PDB pdb, GUID *Guid)
{
    if (SdbIsNullGUID(&pdb->database_id) && !SdbpReadDatabaseID(pdb))
        return FALSE;

    *Guid = pdb->database_id;
    return TRUE;
}
