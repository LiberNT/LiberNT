/*
 * PROJECT:     ReactOS Application compatibility module
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Sdb low level glue layer
 * COPYRIGHT:   Copyright 2011 André Hentschel
 *              Copyright 2013 Mislav Blaževic
 *              Copyright 2015-2019 Mark Jansen (mark.jansen@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <ntndk.h>
#include <stdlib.h>
#include <strsafe.h>
#include "apphelp.h"
#include "sdbstringtable.h"

#define STANDARD_DATABASE_MASK      0xF02F0000
#define DB_INFO_FLAGS_ALLOCATED     0x10000000
#define DATABASE_MAGIC              "sdbf"
#define HEAP_RESERVE                0x10000
#define TAG_INDEX_MASK              0x7FF
#define TAG_GROUP_MASK              (TAG_TYPE_MASK | 0x800)

typedef struct _DATABASE_HEADER
{
    DWORD Major;
    DWORD Minor;
    CHAR Magic[4];
} DATABASE_HEADER;

/* What SdbGetDatabaseInformationByName returns, in one block with the text */
typedef struct _FILE_DB_INFORMATION
{
    DB_INFORMATION Public;
    DWORD RuntimePlatform;
    WCHAR Description[ANYSIZE_ARRAY];
} FILE_DB_INFORMATION, *PFILE_DB_INFORMATION;

/* The databases that come with the system have fixed identifiers */
static const struct
{
    DWORD Type;
    GUID Id;
} StandardDatabases[] =
{
    { SDB_DATABASE_MAIN_SHIM, { 0x11111111, 0x1111, 0x1111, { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11 } } },
    { SDB_DATABASE_MAIN_MSI, { 0xD8FF6D16, 0x6A3A, 0x468A, { 0x8B, 0x44, 0x01, 0x71, 0x4D, 0xDC, 0x49, 0xEA } } },
    { SDB_DATABASE_MAIN_DRIVERS, { 0xF9AB2228, 0x3312, 0x4A73, { 0xB6, 0xF9, 0x93, 0x6D, 0x70, 0xE1, 0x12, 0xEF } } },
};

static HANDLE g_Heap;

#if SDBAPI_DEBUG_ALLOC

void SdbpInsertAllocation(PVOID address, SIZE_T size, int line, const char* file);
void SdbpUpdateAllocation(PVOID address, PVOID newaddress, SIZE_T size, int line, const char* file);
void SdbpRemoveAllocation(PVOID address, int line, const char* file);
void SdbpDebugHeapInit(HANDLE privateHeapPtr);
void SdbpDebugHeapDeinit(void);

LPVOID SdbpAlloc(SIZE_T size, int line, const char* file)
{
    PVOID Block = RtlAllocateHeap(g_Heap, HEAP_ZERO_MEMORY, size);

    SdbpInsertAllocation(Block, size, line, file);
    return Block;
}

LPVOID SdbpReAlloc(LPVOID mem, SIZE_T size, SIZE_T oldSize, int line, const char* file)
{
    PVOID Block = RtlReAllocateHeap(g_Heap, HEAP_ZERO_MEMORY, mem, size);

    SdbpUpdateAllocation(mem, Block, size, line, file);
    return Block;
}

void SdbpFree(LPVOID mem, int line, const char* file)
{
    SdbpRemoveAllocation(mem, line, file);
    RtlFreeHeap(g_Heap, 0, mem);
}

#else

#define SdbpDebugHeapInit(Heap)
#define SdbpDebugHeapDeinit()

LPVOID SdbpAlloc(SIZE_T size)
{
    return RtlAllocateHeap(g_Heap, HEAP_ZERO_MEMORY, size);
}

LPVOID SdbpReAlloc(LPVOID mem, SIZE_T size, SIZE_T oldSize)
{
    return RtlReAllocateHeap(g_Heap, HEAP_ZERO_MEMORY, mem, size);
}

void SdbpFree(LPVOID mem)
{
    RtlFreeHeap(g_Heap, 0, mem);
}

#endif

void SdbpHeapInit(void)
{
    g_Heap = RtlCreateHeap(HEAP_GROWABLE, NULL, 0, HEAP_RESERVE, NULL, NULL);
    SdbpDebugHeapInit(g_Heap);
}

void SdbpHeapDeinit(void)
{
    SdbpDebugHeapDeinit();
    g_Heap = RtlDestroyHeap(g_Heap);
}

static VOID SdbpCloseHandle(_Inout_ PHANDLE Handle)
{
    HANDLE Open = *Handle;

    *Handle = NULL;
    if (Open)
        NtClose(Open);
}

DWORD SdbpStrlen(PCWSTR string)
{
    return (DWORD)wcslen(string);
}

DWORD SdbpStrsize(PCWSTR string)
{
    return (SdbpStrlen(string) + 1) * sizeof(WCHAR);
}

PWSTR SdbpStrDup(LPCWSTR string)
{
    DWORD Size = SdbpStrsize(string);
    PWSTR Copy = SdbAlloc(Size);

    if (Copy)
        RtlCopyMemory(Copy, string, Size);
    return Copy;
}

PDB WINAPI SdbpCreate(LPCWSTR path, PATH_TYPE type, BOOL write)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING Name;
    NTSTATUS Status;
    PDB Database;

    Database = SdbAlloc(sizeof(*Database));
    if (!Database)
    {
        SHIM_ERR("Failed to allocate memory for shim database\n");
        return NULL;
    }
    Database->for_write = write;

    if (type != DOS_PATH)
    {
        RtlInitUnicodeString(&Name, path);
    }
    else if (!RtlDosPathNameToNtPathName_U(path, &Name, NULL, NULL))
    {
        SdbCloseDatabase(Database);
        return NULL;
    }

    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(&Database->file,
                          (write ? FILE_GENERIC_WRITE : FILE_GENERIC_READ) | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ,
                          write ? FILE_SUPERSEDE : FILE_OPEN,
                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    if (type == DOS_PATH)
        RtlFreeUnicodeString(&Name);

    if (!NT_SUCCESS(Status))
    {
        SHIM_ERR("Failed to create shim database file: %lx\n", Status);
        SdbCloseDatabase(Database);
        return NULL;
    }
    return Database;
}

void WINAPI SdbpFlush(PDB pdb)
{
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    ASSERT(pdb->for_write);
    Status = NtWriteFile(pdb->file, NULL, NULL, NULL, &IoStatusBlock, pdb->data, pdb->write_iter, NULL, NULL);
    if (!NT_SUCCESS(Status))
        SHIM_WARN("failed with 0x%lx\n", Status);
}

static NTSTATUS SdbpOpenForReading(_In_ PUNICODE_STRING Name, _Out_ PHANDLE File)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;

    InitializeObjectAttributes(&ObjectAttributes, Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtOpenFile(File,
                      GENERIC_READ | SYNCHRONIZE,
                      &ObjectAttributes,
                      &IoStatusBlock,
                      FILE_SHARE_READ,
                      FILE_SYNCHRONOUS_IO_NONALERT);
}

static NTSTATUS SdbpMapFile(_Inout_ PMEMMAPPED Mapping)
{
    FILE_STANDARD_INFORMATION Information;
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    Status = NtCreateSection(&Mapping->section,
                             STANDARD_RIGHTS_REQUIRED | SECTION_QUERY | SECTION_MAP_READ,
                             NULL,
                             NULL,
                             PAGE_READONLY,
                             SEC_COMMIT,
                             Mapping->file);
    if (Status == STATUS_MAPPED_FILE_SIZE_ZERO)
        return STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtQueryInformationFile(Mapping->file,
                                    &IoStatusBlock,
                                    &Information,
                                    sizeof(Information),
                                    FileStandardInformation);
    if (!NT_SUCCESS(Status))
        return Status;

    /* FIXME: only the low 32 bits of the size are used */
    Mapping->size = Information.EndOfFile.LowPart;
    Mapping->mapped_size = Mapping->size;
    return NtMapViewOfSection(Mapping->section,
                              NtCurrentProcess(),
                              (PVOID *)&Mapping->view,
                              0,
                              0,
                              NULL,
                              &Mapping->mapped_size,
                              ViewUnmap,
                              0,
                              PAGE_READONLY);
}

BOOL WINAPI SdbpOpenMemMappedFile(LPCWSTR path, PMEMMAPPED mapping)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    RtlZeroMemory(mapping, sizeof(*mapping));

    RtlInitUnicodeString(&Name, path);
    Status = SdbpOpenForReading(&Name, &mapping->file);
    if (Status == STATUS_OBJECT_NAME_INVALID || Status == STATUS_OBJECT_PATH_SYNTAX_BAD)
    {
        if (!RtlDosPathNameToNtPathName_U(path, &Name, NULL, NULL))
        {
            SHIM_ERR("Failed to convert %S to Nt path: 0x%lx\n", path, Status);
            return FALSE;
        }
        Status = SdbpOpenForReading(&Name, &mapping->file);
        RtlFreeUnicodeString(&Name);
    }

    if (!NT_SUCCESS(Status))
    {
        SHIM_ERR("Failed to open file %S: 0x%lx\n", path, Status);
        mapping->file = NULL;
        return FALSE;
    }

    Status = SdbpMapFile(mapping);
    if (!NT_SUCCESS(Status))
    {
        SHIM_ERR("Failed to map file %S: 0x%lx\n", path, Status);
        mapping->view = NULL;
        SdbpCloseMemMappedFile(mapping);
        return FALSE;
    }
    return TRUE;
}

void WINAPI SdbpCloseMemMappedFile(PMEMMAPPED mapping)
{
    PVOID View = mapping->view;

    mapping->view = NULL;
    mapping->size = mapping->mapped_size = 0;
    if (View)
        NtUnmapViewOfSection(NtCurrentProcess(), View);
    SdbpCloseHandle(&mapping->section);
    SdbpCloseHandle(&mapping->file);
}

BOOL WINAPI SdbpCheckTagType(TAG tag, WORD type)
{
    return (tag & TAG_TYPE_MASK) == type;
}

BOOL WINAPI SdbpCheckTagIDType(PDB pdb, TAGID tagid, WORD type)
{
    TAG Tag = SdbGetTagFromTagID(pdb, tagid);

    return Tag != TAG_NULL && SdbpCheckTagType(Tag, type);
}

static BOOL SdbpReadDatabase(_Inout_ PDB Database)
{
    FILE_STANDARD_INFORMATION Information;
    IO_STATUS_BLOCK IoStatusBlock;
    DATABASE_HEADER Header;
    NTSTATUS Status;

    Status = NtQueryInformationFile(Database->file,
                                    &IoStatusBlock,
                                    &Information,
                                    sizeof(Information),
                                    FileStandardInformation);
    if (!NT_SUCCESS(Status))
    {
        SHIM_ERR("Failed to get shim database size: 0x%lx\n", Status);
        return FALSE;
    }

    Database->size = Information.EndOfFile.LowPart;
    Database->data = SdbAlloc(Database->size);
    if (!Database->data)
    {
        SHIM_ERR("Failed to allocate %lu bytes for the shim database\n", Database->size);
        return FALSE;
    }

    Status = NtReadFile(Database->file, NULL, NULL, NULL, &IoStatusBlock, Database->data, Database->size, NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        SHIM_ERR("Failed to open shim database file: 0x%lx\n", Status);
        return FALSE;
    }

    if (!SdbpReadData(Database, &Header, 0, sizeof(Header)))
    {
        SHIM_ERR("Failed to read shim database header\n");
        return FALSE;
    }

    if (memcmp(Header.Magic, DATABASE_MAGIC, sizeof(Header.Magic)) != 0)
    {
        SHIM_ERR("Shim database header is invalid\n");
        return FALSE;
    }

    Database->major = Header.Major;
    Database->minor = Header.Minor;
    return TRUE;
}

static PDB SdbpOpenDatabase(_In_ PCWSTR Path, _In_ PATH_TYPE Type)
{
    PDB Database = SdbpCreate(Path, Type, FALSE);

    if (Database && !SdbpReadDatabase(Database))
    {
        SdbCloseDatabase(Database);
        return NULL;
    }
    return Database;
}

PDB WINAPI SdbOpenDatabase(LPCWSTR path, PATH_TYPE type)
{
    PDB Database;
    TAGID Root;

    Database = SdbpOpenDatabase(path, type);
    if (!Database)
        return NULL;

    if (Database->major != 2 && Database->major != 3)
    {
        SHIM_ERR("Invalid shim database version\n");
        SdbCloseDatabase(Database);
        return NULL;
    }

    Database->stringtable = SdbFindFirstTag(Database, TAGID_ROOT, TAG_STRINGTABLE);
    if (!SdbGetDatabaseID(Database, &Database->database_id))
        SHIM_INFO("Failed to get the database id\n");

    Root = SdbFindFirstTag(Database, TAGID_ROOT, TAG_DATABASE);
    if (Root != TAGID_NULL)
    {
        TAGID Name = SdbFindFirstTag(Database, Root, TAG_NAME);

        if (Name != TAGID_NULL)
            Database->database_name = SdbGetStringTagPtr(Database, Name);
    }
    if (!Database->database_name)
        SHIM_INFO("Failed to get the database name\n");

    return Database;
}

void WINAPI SdbCloseDatabase(PDB pdb)
{
    PDB Strings;

    /* A database that is written keeps its text in a second one */
    for (; pdb; pdb = Strings)
    {
        Strings = pdb->string_buffer;
        SdbpCloseHandle(&pdb->file);
        if (pdb->string_lookup)
            SdbpTableDestroy(&pdb->string_lookup);
        if (pdb->data)
            SdbFree(pdb->data);
        SdbFree(pdb);
    }
}

BOOL WINAPI SdbGUIDFromString(PCWSTR GuidString, GUID *Guid)
{
    UNICODE_STRING Text;

    RtlInitUnicodeString(&Text, GuidString);
    return NT_SUCCESS(RtlGUIDFromString(&Text, Guid));
}

BOOL WINAPI SdbGUIDToString(CONST GUID *Guid, PWSTR GuidString, SIZE_T Length)
{
    UNICODE_STRING Text;
    HRESULT Result;

    if (!NT_SUCCESS(RtlStringFromGUID(Guid, &Text)))
        return FALSE;

    Result = StringCchCopyNW(GuidString, Length, Text.Buffer, Text.Length / sizeof(WCHAR));
    RtlFreeUnicodeString(&Text);
    return SUCCEEDED(Result);
}

BOOL WINAPI SdbIsNullGUID(CONST GUID *Guid)
{
    static const GUID Null = { 0 };

    return !Guid || IsEqualGUID(&Null, Guid);
}

BOOL WINAPI SdbGetStandardDatabaseGUID(DWORD Flags, GUID* Guid)
{
    DWORD Index;

    for (Index = 0; Index < _countof(StandardDatabases); ++Index)
    {
        if (StandardDatabases[Index].Type != (Flags & STANDARD_DATABASE_MASK))
            continue;
        if (Guid)
            *Guid = StandardDatabases[Index].Id;
        return TRUE;
    }
    SHIM_ERR("Type 0x%x has no fixed identifier\n", Flags);
    return FALSE;
}

BOOL WINAPI SdbGetDatabaseVersion(LPCWSTR database, PDWORD VersionHi, PDWORD VersionLo)
{
    PDB Database;

    *VersionHi = 0;
    *VersionLo = 0;

    Database = SdbpOpenDatabase(database, DOS_PATH);
    if (!Database)
        return FALSE;

    *VersionHi = Database->major;
    *VersionLo = Database->minor;
    SdbCloseDatabase(Database);
    return TRUE;
}

BOOL WINAPI SdbGetDatabaseInformation(PDB pdb, PDB_INFORMATION information)
{
    DB_INFORMATION Known = { 0 };

    if (pdb)
    {
        Known.dwMajor = pdb->major;
        Known.dwMinor = pdb->minor;
        Known.Description = pdb->database_name;
        Known.Id = pdb->database_id;
        Known.dwFlags = SdbIsNullGUID(&Known.Id) ? 0 : DB_INFO_FLAGS_VALID_GUID;
    }
    *information = Known;
    return pdb != NULL;
}

BOOL WINAPI SdbGetDatabaseInformationByName(_In_ LPCWSTR lpwszFileName, _Outptr_ PDB_INFORMATION *ppAttrInfo)
{
    PDB Database = SdbOpenDatabase(lpwszFileName, DOS_PATH);
    PFILE_DB_INFORMATION Information;
    DWORD TextSize;

    if (!Database)
        return FALSE;

    /* TODO: read the runtime platform */
    TextSize = Database->database_name ? SdbpStrsize(Database->database_name) : 0;
    Information = SdbAlloc(sizeof(*Information) + TextSize);
    if (Information)
    {
        SdbGetDatabaseInformation(Database, &Information->Public);
        Information->Public.dwFlags |= DB_INFO_FLAGS_ALLOCATED;
        if (TextSize)
        {
            RtlCopyMemory(Information->Description, Database->database_name, TextSize);
            Information->Public.Description = Information->Description;
        }
        *ppAttrInfo = &Information->Public;
    }
    else
    {
        SHIM_ERR("No memory for the information about %S\n", lpwszFileName);
    }

    SdbCloseDatabase(Database);
    return Information != NULL;
}

VOID WINAPI SdbFreeDatabaseInformation(_In_opt_ PDB_INFORMATION information)
{
    if (information && (information->dwFlags & DB_INFO_FLAGS_ALLOCATED))
        SdbFree(information);
}

TAGID WINAPI SdbFindFirstNamedTag(PDB pdb, TAGID root, TAGID find, TAGID nametag, LPCWSTR find_name)
{
    TAGID Entry;

    for (Entry = SdbFindFirstTag(pdb, root, find);
         Entry != TAGID_NULL;
         Entry = SdbFindNextTag(pdb, root, Entry))
    {
        TAGID NameTag = SdbFindFirstTag(pdb, Entry, nametag);
        PCWSTR Name = NameTag != TAGID_NULL ? SdbGetStringTagPtr(pdb, NameTag) : NULL;

        if (Name && !_wcsicmp(Name, find_name))
            return Entry;
    }
    return TAGID_NULL;
}

TAGREF WINAPI SdbGetLayerTagRef(HSDB hsdb, LPCWSTR layerName)
{
    PDB Database = hsdb->pdb;
    TAGID Root, Layer;
    TAGREF LayerRef;

    Root = SdbFindFirstTag(Database, TAGID_ROOT, TAG_DATABASE);
    if (Root == TAGID_NULL)
        return TAGREF_NULL;

    Layer = SdbFindFirstNamedTag(Database, Root, TAG_LAYER, TAG_NAME, layerName);
    if (Layer == TAGID_NULL || !SdbTagIDToTagRef(hsdb, Database, Layer, &LayerRef))
        return TAGREF_NULL;
    return LayerRef;
}

DWORD WINAPI SdbQueryDataExTagID(
    PDB pdb,
    TAGID tiExe,
    LPCWSTR lpszDataName,
    LPDWORD lpdwDataType,
    LPVOID lpBuffer,
    LPDWORD lpcbBufferSize,
    TAGID *ptiData)
{
    DWORD Type = REG_NONE, Size = 0, Result = ERROR_SUCCESS;
    TAGID Data, Value;
    PCWSTR Text = NULL;
    QWORD Number = 0;
    TAG ValueTag = TAG_NULL;

    /* TODO: a missing name asks for the list of all names, a name can hold a path of nested entries */
    if (!lpszDataName || (!lpBuffer && !lpcbBufferSize))
        return ERROR_INVALID_PARAMETER;

    Data = SdbFindFirstNamedTag(pdb, tiExe, TAG_DATA, TAG_NAME, lpszDataName);
    if (Data == TAGID_NULL)
    {
        SHIM_INFO("No data tag found\n");
        return ERROR_NOT_FOUND;
    }

    Value = SdbFindFirstTag(pdb, Data, TAG_DATA_VALUETYPE);
    if (Value != TAGID_NULL)
        Type = SdbReadDWORDTag(pdb, Value, REG_NONE);
    switch (Type)
    {
        case REG_NONE:
            break;
        case REG_SZ:
            ValueTag = TAG_DATA_STRING;
            break;
        case REG_BINARY:
            ValueTag = TAG_DATA_BITS;
            break;
        case REG_DWORD:
            ValueTag = TAG_DATA_DWORD;
            break;
        case REG_QWORD:
            ValueTag = TAG_DATA_QWORD;
            break;
        default:
            SHIM_WARN("Data tag (0x%x) with bad value type 0x%x\n", Data, Type);
            return ERROR_INTERNAL_DB_CORRUPTION;
    }

    if (Type != REG_NONE)
    {
        Value = SdbFindFirstTag(pdb, Data, ValueTag);
        if (Value == TAGID_NULL)
        {
            SHIM_WARN("Data tag (0x%x) without data\n", Data);
            return ERROR_NOT_FOUND;
        }
    }

    if (Type == REG_SZ)
    {
        Text = SdbpGetString(pdb, Value, &Size);
        if (!Text)
            return ERROR_NOT_FOUND;
    }
    else if (Type == REG_BINARY)
    {
        Size = SdbGetTagDataSize(pdb, Value);
    }
    else if (Type == REG_DWORD)
    {
        Number = SdbReadDWORDTag(pdb, Value, 0);
        Size = sizeof(DWORD);
    }
    else if (Type == REG_QWORD)
    {
        Number = SdbReadQWORDTag(pdb, Value, 0);
        Size = sizeof(QWORD);
    }

    if (Size)
    {
        if (!lpBuffer || !lpcbBufferSize || *lpcbBufferSize < Size)
        {
            SHIM_WARN("The buffer is not sufficient to hold %u bytes\n", Size);
            Result = ERROR_INSUFFICIENT_BUFFER;
        }
        else if (Type == REG_SZ)
            StringCbCopyNW(lpBuffer, *lpcbBufferSize, Text, Size);
        else if (Type != REG_BINARY)
            memcpy(lpBuffer, &Number, Size);
        else if (!SdbReadBinaryTag(pdb, Value, lpBuffer, Size))
            return ERROR_NOT_FOUND;
    }

    if (lpcbBufferSize)
        *lpcbBufferSize = Size;
    if (lpdwDataType)
        *lpdwDataType = Type;
    if (ptiData)
        *ptiData = Data;
    return Result;
}

LONGLONG WINAPI SdbMakeIndexKeyFromString(LPCWSTR str)
{
    ULONGLONG Key = 0;
    int Shift = 56;

    /* FIXME: toupper leaves characters outside the ANSI range as they are */
    for (; *str && Shift >= 0; ++str)
    {
        WCHAR Character = (WCHAR)toupper(*str);
        BYTE Bytes[2] = { LOBYTE(Character), HIBYTE(Character) };
        DWORD Index;

        for (Index = 0; Index < _countof(Bytes) && Shift >= 0; ++Index)
        {
            if (Bytes[Index])
            {
                Key |= (ULONGLONG)Bytes[Index] << Shift;
                Shift -= 8;
            }
        }
    }
    return Key;
}

static const PCWSTR g_TagNullNames[] =
{
    L"InvalidTag", L"INCLUDE", L"GENERAL", L"MATCH_LOGIC_NOT", L"APPLY_ALL_SHIMS", L"USE_SERVICE_PACK_FILES",
    L"MITIGATION_OS", L"TRACE_PCA", L"INCLUDEEXCLUDEDLL", L"RAC_EVENT_OFF", L"TELEMETRY_OFF", L"SHIM_ENGINE_OFF",
    L"LAYER_PROPAGATION_OFF", L"FORCE_CACHE", L"MONITORING_OFF", L"QUIRK_OFF", L"ELEVATED_PROP_OFF",
    L"UPGRADE_ACTION_BLOCK_WEBSETUP", L"UPGRADE_ACTION_PROCEED_TO_MEDIASETUP", L"HWCOMPAT_DEVICE", L"HWEXCLUDE_DEVICE",
    L"WUCOMPAT_DEVICE", L"APPEND_COMMANDLINE", L"COMPARE_CASE", L"InvalidTag", L"InvalidTag", L"MATCHED_OBJECT",
    L"USE_INVENTORY"
};

static const PCWSTR g_TagWordNames[] =
{
    L"InvalidTag", L"MATCH_MODE", L"QUIRK_COMPONENT_CODE_ID", L"QUIRK_CODE_ID"
};

static const PCWSTR g_TagWordNamesIndex[] =
{
    L"InvalidTag", L"TAG", L"INDEX_TAG", L"INDEX_KEY"
};

static const PCWSTR g_TagDwordNames[] =
{
    L"InvalidTag", L"SIZE", L"OFFSET", L"CHECKSUM", L"SHIM_TAGID", L"PATCH_TAGID", L"MODULE_TYPE", L"VERDATEHI",
    L"VERDATELO", L"VERFILEOS", L"VERFILETYPE", L"PE_CHECKSUM", L"PREVOSMAJORVER", L"PREVOSMINORVER",
    L"PREVOSPLATFORMID", L"PREVOSBUILDNO", L"PROBLEMSEVERITY", L"LANGID", L"VER_LANGUAGE", L"OS_KIND", L"ENGINE",
    L"HTMLHELPID", L"INDEX_FLAGS", L"FLAGS", L"DATA_VALUETYPE", L"DATA_DWORD", L"LAYER_TAGID", L"MSI_TRANSFORM_TAGID",
    L"LINKER_VERSION", L"LINK_DATE", L"UPTO_LINK_DATE", L"InvalidTag", L"FLAG_TAGID", L"RUNTIME_PLATFORM",
    L"InvalidTag", L"GUEST_TARGET_PLATFORM", L"APP_NAME_RC_ID", L"VENDOR_NAME_RC_ID", L"SUMMARY_MSG_RC_ID",
    L"InvalidTag", L"DESCRIPTION_RC_ID", L"PARAMETER1_RC_ID", L"HWCOMPAT_HWID_COUNT", L"TITLE_MSG_RC_ID_BACKUP",
    L"SUMMARY_MSG_RC_ID_BACKUP", L"InvalidTag", L"InvalidTag", L"InvalidTag", L"CONTEXT_TAGID", L"EXE_WRAPPER",
    L"EXE_TYPE", L"FROM_LINK_DATE", L"REVISION_EQ", L"REVISION_LE", L"REVISION_GE", L"DATE_EQ", L"DATE_LE", L"DATE_GE",
    L"CPU_MODEL_EQ", L"CPU_MODEL_LE", L"CPU_MODEL_GE", L"CPU_FAMILY_EQ", L"CPU_FAMILY_LE", L"CPU_FAMILY_GE",
    L"CREATOR_REVISION_EQ", L"CREATOR_REVISION_LE", L"CREATOR_REVISION_GE", L"SIZE_OF_IMAGE", L"SHIM_CLASS",
    L"PACKAGEID_ARCHITECTURE", L"REINSTALL_UPGRADE_TYPE", L"BLOCK_UPGRADE_TYPE", L"ROUTING_MODE", L"OS_VERSION_VALUE",
    L"CRC_CHECKSUM", L"URL_ID", L"QUIRK_TAGID", L"InvalidTag", L"MIGRATION_DATA_TYPE", L"UPGRADE_DATA",
    L"MIGRATION_DATA_TAGID", L"REG_VALUE_TYPE", L"REG_VALUE_DATA_DWORD", L"TEXT_ENCODING", L"UX_BLOCKTYPE_OVERRIDE",
    L"EDITION", L"FW_LINK_ID", L"KB_ARTICLE_ID", L"InvalidTag", L"TITLE_MSG_RC_ID", L"LINK_TEXT_RC_ID",
    L"LINK_TEXT_RC_ID_BACKUP", L"InvalidTag", L"InvalidTag", L"InvalidTag", L"InvalidTag", L"REQUESTED_ATTRIBUTES",
    L"BACKUP_LABEL"
};

static const PCWSTR g_TagDwordNamesIndex[] =
{
    L"InvalidTag", L"TAGID"
};

static const PCWSTR g_TagQwordNames[] =
{
    L"InvalidTag", L"TIME", L"BIN_FILE_VERSION", L"BIN_PRODUCT_VERSION", L"MODTIME", L"FLAG_MASK_KERNEL",
    L"UPTO_BIN_PRODUCT_VERSION", L"DATA_QWORD", L"FLAG_MASK_USER", L"FLAGS_NTVDM1", L"FLAGS_NTVDM2", L"FLAGS_NTVDM3",
    L"FLAG_MASK_SHELL", L"UPTO_BIN_FILE_VERSION", L"FLAG_MASK_FUSION", L"FLAG_PROCESSPARAM", L"FLAG_LUA",
    L"FLAG_INSTALL", L"FROM_BIN_PRODUCT_VERSION", L"FROM_BIN_FILE_VERSION", L"PACKAGEID_VERSION",
    L"FROM_PACKAGEID_VERSION", L"UPTO_PACKAGEID_VERSION", L"OSMAXVERSIONTESTED", L"FROM_OSMAXVERSIONTESTED",
    L"UPTO_OSMAXVERSIONTESTED", L"FLAG_MASK_WINRT", L"REG_VALUE_DATA_QWORD", L"QUIRK_ENABLED_VERSION_LT", L"SOURCE_OS",
    L"SOURCE_OS_LTE", L"SOURCE_OS_GTE", L"FILESIZE"
};

static const PCWSTR g_TagStringRefNames[] =
{
    L"InvalidTag", L"NAME", L"DESCRIPTION", L"MODULE", L"API", L"VENDOR", L"APP_NAME", L"InvalidTag", L"COMMAND_LINE",
    L"COMPANY_NAME", L"DLLFILE", L"WILDCARD_NAME", L"InvalidTag", L"InvalidTag", L"InvalidTag", L"InvalidTag",
    L"PRODUCT_NAME", L"PRODUCT_VERSION", L"FILE_DESCRIPTION", L"FILE_VERSION", L"ORIGINAL_FILENAME", L"INTERNAL_NAME",
    L"LEGAL_COPYRIGHT", L"16BIT_DESCRIPTION", L"APPHELP_DETAILS", L"LINK_URL", L"LINK_TEXT", L"APPHELP_TITLE",
    L"APPHELP_CONTACT", L"SXS_MANIFEST", L"DATA_STRING", L"MSI_TRANSFORM_FILE", L"16BIT_MODULE_NAME",
    L"LAYER_DISPLAYNAME", L"COMPILER_VERSION", L"ACTION_TYPE", L"EXPORT_NAME", L"VENDOR_ID", L"DEVICE_ID",
    L"SUB_VENDOR_ID", L"SUB_SYSTEM_ID", L"PACKAGEID_NAME", L"PACKAGEID_PUBLISHER", L"PACKAGEID_LANGUAGE", L"URL",
    L"MANUFACTURER", L"MODEL", L"DATE", L"REG_VALUE_NAME", L"REG_VALUE_DATA_SZ", L"MIGRATION_DATA_TEXT",
    L"APP_STORE_PRODUCT_ID", L"MORE_INFO_URL", L"DEST_OS_VALUE_DEF", L"DEST_OS_GTE", L"DEST_OS_LT", L"DEST_OS",
    L"PACKAGE_STRONGNAME", L"FALLBACK_XML", L"LINK_TEXT_OVERRIDE", L"MATCH_LOGIC_NOT_IF_SDB_CAPABILITY_EXISTS",
    L"ESCAPE_CHARACTER", L"InvalidTag", L"InvalidTag", L"InvalidTag", L"InvalidTag", L"PUBLISHER", L"MATCHING_LABEL",
    L"UPTO_PRODUCT_VERSION", L"UPTO_FILE_VERSION", L"FROM_PRODUCT_VERSION", L"FROM_FILE_VERSION", L"LANGUAGE"
};

static const PCWSTR g_TagListNames[] =
{
    L"InvalidTag", L"DATABASE", L"LIBRARY", L"INEXCLUDE", L"SHIM", L"PATCH", L"APP", L"EXE", L"MATCHING_FILE",
    L"SHIM_REF", L"PATCH_REF", L"LAYER", L"FILE", L"APPHELP", L"LINK", L"DATA", L"MSI_TRANSFORM", L"MSI_TRANSFORM_REF",
    L"MSI_PACKAGE", L"FLAG", L"MSI_CUSTOM_ACTION", L"FLAG_REF", L"ACTION", L"LOOKUP", L"CONTEXT", L"CONTEXT_REF",
    L"KDEVICE", L"InvalidTag", L"KDRIVER", L"InvalidTag", L"MATCHING_DEVICE", L"ACPI", L"BIOS", L"CPU", L"OEM",
    L"KFLAG", L"KFLAG_REF", L"KSHIM", L"KSHIM_REF", L"REINSTALL_UPGRADE", L"KDATA", L"BLOCK_UPGRADE", L"InvalidTag",
    L"QUIRK", L"QUIRK_REF", L"BIOS_BLOCK", L"MATCHING_INFO_BLOCK", L"DEVICE_BLOCK", L"MIGRATION_DATA",
    L"MIGRATION_DATA_REF", L"MATCHING_REG", L"MATCHING_TEXT", L"MACHINE_BLOCK", L"OS_UPGRADE", L"PACKAGE", L"PICK_ONE",
    L"MATCH_PLUGIN", L"MIGRATION_SHIM", L"UPGRADE_DRIVER_BLOCK", L"InvalidTag", L"MIGRATION_SHIM_REF", L"CONTAINS_FILE",
    L"CONTAINS_HWID", L"DRIVER_PACKAGE_BLOCK", L"DEST_OS_VALUES", L"XAP", L"HWCOMPAT_SOURCES", L"HWCOMPAT_SOURCE_INFO",
    L"C_STRUCT", L"PROCESS_MODULE", L"C_STRUCT_REF", L"MATCHING_WILDCARD_FILE", L"MATCHING_WILDCARD_REG",
    L"MATCHING_DIR", L"MATCHING_SDB_CAPABILITY", L"MATCHING_COMMAND_LINE", L"InvalidTag", L"InvalidTag", L"InvalidTag",
    L"InvalidTag", L"InvalidTag", L"InvalidTag", L"InvalidTag", L"InvalidTag", L"BACKUP_FILE", L"BACKUP_APPLICATION",
    L"BACKUP_PACKAGE", L"RESTORE_FILE", L"RESTORE_APPLICATION", L"RESTORE_PACKAGE", L"BACKUP_INCLUDE_FILE",
    L"MATCHING_BACKUP_FILE", L"MATCHING_WILDCARD_BACKUP_FILE", L"RESTORE_ACTION", L"MATCHING_BACKUP_LABEL",
    L"MATCHING_RESTORE_ACTION", L"MATCHING_APPLICATION_ATTRIBUTES"
};

static const PCWSTR g_TagListNamesIndex[] =
{
    L"InvalidTag", L"STRINGTABLE", L"INDEXES", L"INDEX"
};

static const PCWSTR g_TagStringNamesIndex[] =
{
    L"InvalidTag", L"STRINGTABLE_ITEM"
};

static const PCWSTR g_TagBinaryNames[] =
{
    L"InvalidTag", L"InvalidTag", L"PATCH_BITS", L"FILE_BITS", L"EXE_ID", L"DATA_BITS", L"MSI_PACKAGE_ID",
    L"DATABASE_ID", L"CONTEXT_PLATFORM_ID", L"CONTEXT_BRANCH_ID", L"XAP_ID", L"C_STRUCT_BIN_DATA", L"C_STRUCT_VERSION",
    L"InvalidTag", L"InvalidTag", L"InvalidTag", L"FIX_ID", L"APP_ID", L"REG_VALUE_DATA_BINARY", L"TEXT", L"BACKUP_ID"
};

static const PCWSTR g_TagBinaryNamesIndex[] =
{
    L"InvalidTag", L"INDEX_BITS"
};

static const struct
{
    TAG Base;
    ULONG Count;
    const PCWSTR *Names;
} g_TagNames[] =
{
    { TAG_TYPE_NULL, _countof(g_TagNullNames), g_TagNullNames },
    { TAG_TYPE_WORD, _countof(g_TagWordNames), g_TagWordNames },
    { TAG_TYPE_WORD | 0x800, _countof(g_TagWordNamesIndex), g_TagWordNamesIndex },
    { TAG_TYPE_DWORD, _countof(g_TagDwordNames), g_TagDwordNames },
    { TAG_TYPE_DWORD | 0x800, _countof(g_TagDwordNamesIndex), g_TagDwordNamesIndex },
    { TAG_TYPE_QWORD, _countof(g_TagQwordNames), g_TagQwordNames },
    { TAG_TYPE_STRINGREF, _countof(g_TagStringRefNames), g_TagStringRefNames },
    { TAG_TYPE_LIST, _countof(g_TagListNames), g_TagListNames },
    { TAG_TYPE_LIST | 0x800, _countof(g_TagListNamesIndex), g_TagListNamesIndex },
    { TAG_TYPE_STRING | 0x800, _countof(g_TagStringNamesIndex), g_TagStringNamesIndex },
    { TAG_TYPE_BINARY, _countof(g_TagBinaryNames), g_TagBinaryNames },
    { TAG_TYPE_BINARY | 0x800, _countof(g_TagBinaryNamesIndex), g_TagBinaryNamesIndex },
};

LPCWSTR WINAPI SdbTagToString(TAG tag)
{
    ULONG Group;

    if (tag == TAG_NULL)
        return L"NULL";

    for (Group = 0; Group < _countof(g_TagNames); ++Group)
    {
        if ((tag & TAG_GROUP_MASK) == g_TagNames[Group].Base && (tag & TAG_INDEX_MASK) < g_TagNames[Group].Count)
            return g_TagNames[Group].Names[tag & TAG_INDEX_MASK];
    }
    return L"InvalidTag";
}
