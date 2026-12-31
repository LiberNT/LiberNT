/*
 * PROJECT:     ReactOS Application compatibility module
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shim matching / data (un)packing
 * COPYRIGHT:   Copyright 2011 André Hentschel
 *              Copyright 2013 Mislav Blaževic
 *              Copyright 2015-2025 Mark Jansen <mark.jansen@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windows.h>
#include <ntndk.h>
#include <strsafe.h>
#include "apphelp.h"
#include "compat_undoc.h"

#define MAX_LAYER_LENGTH            256
#define SDBQUERY_EXE_MATCHED        0x100
#define GPLK_USER                   1
#define GPLK_MACHINE                2
#define TAGREF_DATABASE_MASK        0xf0000000
#define ANY_VERSION                 0xffff
#define SHIMDATA_MAGIC              0xAC0DEDAB
#define REACTOS_COMPATVERSION_IGNOREMANIFEST 0xffffffff

typedef struct _ShimData
{
    DWORD dwSize;
    DWORD dwMagic;
    DWORD dwReserved1[2];
    SDBQUERYRESULT Query;
    WCHAR szLayer[MAX_LAYER_LENGTH];
    BYTE Reserved2[1892];
    WCHAR szLayerEnv[MAX_LAYER_LENGTH];
    WCHAR Reserved3[MAX_LAYER_LENGTH];
    DWORD dwRosProcessCompatVersion;
    union
    {
        PVOID RtlGetCurrentDirectory_U_RtlpMsysDecoy;
        ULONGLONG ullReserved;
    };
    DWORD dwReserved4[16];
} ShimData;

C_ASSERT(SHIMDATA_MAGIC == REACTOS_SHIMDATA_MAGIC);
C_ASSERT(sizeof(ShimData) == 3976);
C_ASSERT(offsetof(ShimData, Query) == 16);
C_ASSERT(offsetof(ShimData, szLayer) == 472);
C_ASSERT(offsetof(ShimData, szLayerEnv) == 2876);
C_ASSERT(offsetof(ShimData, dwRosProcessCompatVersion) == 3900);
C_ASSERT(sizeof(ShimData) == sizeof(ReactOS_ShimData));
C_ASSERT(offsetof(ShimData, dwSize) == offsetof(ReactOS_ShimData, dwSize));
C_ASSERT(offsetof(ShimData, dwMagic) == offsetof(ReactOS_ShimData, dwMagic));
C_ASSERT(offsetof(ShimData, dwRosProcessCompatVersion) == offsetof(ReactOS_ShimData, dwRosProcessCompatVersion));
C_ASSERT(offsetof(ShimData, Query.dwExeCount) == offsetof(ReactOS_ShimData, dwExeCount));
C_ASSERT(offsetof(ShimData, Query.dwLayerCount) == offsetof(ReactOS_ShimData, dwLayerCount));
C_ASSERT(offsetof(ShimData, RtlGetCurrentDirectory_U_RtlpMsysDecoy) == offsetof(ReactOS_ShimData, RtlGetCurrentDirectory_U_RtlpMsysDecoy));

static const UNICODE_STRING CompatLayerVariable = RTL_CONSTANT_STRING(L"__COMPAT_LAYER");

static BOOL SdbpIsFile(_In_ PCWSTR Path)
{
    DWORD Attributes = GetFileAttributesW(Path);

    return Attributes != INVALID_FILE_ATTRIBUTES && !(Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static INT SdbpCompareVersion(_In_ QWORD Limit, _In_ QWORD Version)
{
    INT Shift;

    for (Shift = 48; Shift >= 0; Shift -= 16)
    {
        WORD LimitPart = (WORD)(Limit >> Shift);
        WORD VersionPart = (WORD)(Version >> Shift);

        if (LimitPart != ANY_VERSION && LimitPart != VersionPart)
            return LimitPart < VersionPart ? -1 : 1;
    }
    return 0;
}

static BOOL SdbpMatchDword(_In_ TAG Tag, _In_ DWORD Value, _In_ DWORD FileValue)
{
    switch (Tag)
    {
        case TAG_UPTO_LINK_DATE:
            return FileValue <= Value;
        case TAG_FROM_LINK_DATE:
            return FileValue >= Value;
        default:
            return FileValue == Value;
    }
}

static BOOL SdbpMatchQword(_In_ TAG Tag, _In_ QWORD Value, _In_ QWORD FileValue)
{
    switch (Tag)
    {
        case TAG_BIN_FILE_VERSION:
        case TAG_BIN_PRODUCT_VERSION:
            return SdbpCompareVersion(Value, FileValue) == 0;
        case TAG_UPTO_BIN_FILE_VERSION:
        case TAG_UPTO_BIN_PRODUCT_VERSION:
            return SdbpCompareVersion(Value, FileValue) >= 0;
        case TAG_FROM_BIN_FILE_VERSION:
        case TAG_FROM_BIN_PRODUCT_VERSION:
            return SdbpCompareVersion(Value, FileValue) <= 0;
        default:
            return FileValue == Value;
    }
}

static BOOL SdbpMatchAttribute(_In_ PDB Database, _In_ TAGID Entry, _In_ const ATTRINFO *Attribute)
{
    PCWSTR Text;

    switch (Attribute->type & TAG_TYPE_MASK)
    {
        case TAG_TYPE_DWORD:
            return SdbpMatchDword(Attribute->type, SdbReadDWORDTag(Database, Entry, 0), Attribute->dwattr);

        case TAG_TYPE_QWORD:
            return SdbpMatchQword(Attribute->type, SdbReadQWORDTag(Database, Entry, 0), Attribute->qwattr);

        case TAG_TYPE_STRINGREF:
            /* TODO: patterns, and the limits of the versions that are text */
            Text = SdbGetStringTagPtr(Database, Entry);
            return Text && !_wcsicmp(Attribute->lpattr, Text);

        default:
            SHIM_WARN("Unhandled type 0x%x MATCHING_FILE\n", Attribute->type & TAG_TYPE_MASK);
            return FALSE;
    }
}

static BOOL SdbpMatchFileAttributes(
    _In_ PDB Database,
    _In_ TAGID MatchingFile,
    _In_reads_(Count) const ATTRINFO *Attributes,
    _In_ DWORD Count)
{
    TAGID Entry;

    for (Entry = SdbGetFirstChild(Database, MatchingFile);
         Entry != TAGID_NULL;
         Entry = SdbGetNextChild(Database, MatchingFile, Entry))
    {
        TAG Tag = SdbGetTagFromTagID(Database, Entry);
        DWORD Index;

        if (Tag == TAG_NAME)
            continue;

        for (Index = 0; Index < Count && Attributes[Index].type != Tag; ++Index)
            ;

        /* TODO: TAG_MATCH_LOGIC_NOT */
        if (Index == Count)
        {
            SHIM_WARN("Unhandled tag %ws in MATCHING_FILE\n", SdbTagToString(Tag));
            continue;
        }

        if (Attributes[Index].flags != ATTRIBUTE_AVAILABLE ||
            !SdbpMatchAttribute(Database, Entry, &Attributes[Index]))
        {
            return FALSE;
        }
    }
    return TRUE;
}

static BOOL SdbpMatchNeighbour(
    _In_ PDB Database,
    _In_ TAGID MatchingFile,
    _In_ PCWSTR Directory,
    _In_ PCWSTR Name)
{
    SIZE_T Length = wcslen(Directory) + 1 + wcslen(Name) + 1;
    WCHAR StaticPath[MAX_PATH];
    PWSTR Path = StaticPath;
    PATTRINFO Attributes;
    DWORD Count;
    BOOL Match = FALSE;

    if (Length > _countof(StaticPath))
    {
        Path = SdbAlloc(Length * sizeof(WCHAR));
        if (!Path)
            return FALSE;
    }

    if (SUCCEEDED(StringCchPrintfW(Path, Length, L"%s\\%s", Directory, Name)) &&
        SdbpIsFile(Path) &&
        SdbGetFileAttributes(Path, &Attributes, &Count))
    {
        Match = SdbpMatchFileAttributes(Database, MatchingFile, Attributes, Count);
        SdbFreeFileAttributes(Attributes);
    }

    if (Path != StaticPath)
        SdbFree(Path);
    return Match;
}

static BOOL SdbpMatchExe(
    _In_ PDB Database,
    _In_ TAGID Exe,
    _In_ PCWSTR Directory,
    _In_reads_(Count) const ATTRINFO *Attributes,
    _In_ DWORD Count)
{
    TAGID MatchingFile;

    for (MatchingFile = SdbFindFirstTag(Database, Exe, TAG_MATCHING_FILE);
         MatchingFile != TAGID_NULL;
         MatchingFile = SdbFindNextTag(Database, Exe, MatchingFile))
    {
        PCWSTR Name = SdbGetStringTagPtr(Database, SdbFindFirstTag(Database, MatchingFile, TAG_NAME));

        if (!Name)
            return FALSE;

        if (!wcscmp(Name, L"*"))
        {
            if (!SdbpMatchFileAttributes(Database, MatchingFile, Attributes, Count))
                return FALSE;
        }
        else if (!SdbpMatchNeighbour(Database, MatchingFile, Directory, Name))
        {
            return FALSE;
        }
    }
    return TRUE;
}

static VOID SdbpAddDatabaseGuid(_In_ PDB Database, _Inout_ PSDBQUERYRESULT Result)
{
    DWORD Index;

    for (Index = 0; Index < _countof(Result->rgGuidDB); ++Index)
    {
        if (IsEqualGUID(&Result->rgGuidDB[Index], &Database->database_id))
            return;

        if (!(Result->dwCustomSDBMap & (1 << Index)))
        {
            Result->rgGuidDB[Index] = Database->database_id;
            Result->dwCustomSDBMap |= 1 << Index;
            return;
        }
    }
}

static BOOL SdbpAddLayer(_In_ TAGREF Layer, _Inout_ PSDBQUERYRESULT Result)
{
    DWORD Index;

    for (Index = 0; Index < Result->dwLayerCount; ++Index)
    {
        if (Result->atrLayers[Index] == Layer)
            return FALSE;
    }

    if (Index >= _countof(Result->atrLayers))
        return FALSE;

    Result->atrLayers[Index] = Layer;
    Result->dwLayerCount++;
    return TRUE;
}

static BOOL SdbpAddNamedLayer(_In_ HSDB Handle, _In_ PCWSTR Name, _Inout_ PSDBQUERYRESULT Result)
{
    PDB Database = Handle->pdb;
    TAGID Root, Layer;
    TAGREF LayerRef;

    Root = SdbFindFirstTag(Database, TAGID_ROOT, TAG_DATABASE);
    if (Root == TAGID_NULL)
        return FALSE;

    Layer = SdbFindFirstNamedTag(Database, Root, TAG_LAYER, TAG_NAME, Name);
    if (Layer == TAGID_NULL ||
        !SdbTagIDToTagRef(Handle, Database, Layer, &LayerRef) ||
        !SdbpAddLayer(LayerRef, Result))
    {
        return FALSE;
    }

    SdbpAddDatabaseGuid(Database, Result);
    return TRUE;
}

static VOID SdbpAddExeLayers(_In_ HSDB Handle, _In_ PDB Database, _In_ TAGID Exe, _Inout_ PSDBQUERYRESULT Result)
{
    TAGID Layer;

    for (Layer = SdbFindFirstTag(Database, Exe, TAG_LAYER);
         Layer != TAGID_NULL;
         Layer = SdbFindNextTag(Database, Exe, Layer))
    {
        TAGID Entry = SdbFindFirstTag(Database, Layer, TAG_LAYER_TAGID);
        TAGID Target = Entry != TAGID_NULL ? SdbReadDWORDTag(Database, Entry, TAGID_NULL) : TAGID_NULL;
        TAGREF LayerRef;
        PCWSTR Name;

        if (Target != TAGID_NULL && SdbTagIDToTagRef(Handle, Database, Target, &LayerRef))
        {
            SdbpAddLayer(LayerRef, Result);
            continue;
        }

        Entry = SdbFindFirstTag(Database, Layer, TAG_NAME);
        Name = Entry != TAGID_NULL ? SdbGetStringTagPtr(Database, Entry) : NULL;
        if (Name)
            SdbpAddNamedLayer(Handle, Name, Result);
    }
}

static VOID SdbpAddExe(_In_ HSDB Handle, _In_ PDB Database, _In_ TAGID Exe, _Inout_ PSDBQUERYRESULT Result)
{
    TAGID Apphelp;
    TAGREF ExeRef;
    DWORD Index;

    if (!SdbTagIDToTagRef(Handle, Database, Exe, &ExeRef))
        return;

    for (Index = 0; Index < Result->dwExeCount; ++Index)
    {
        if (Result->atrExes[Index] == ExeRef)
            return;
    }

    if (Index >= _countof(Result->atrExes))
        return;

    Result->atrExes[Index] = ExeRef;
    Result->dwExeCount++;
    Result->dwFlags |= SDBQUERY_EXE_MATCHED | SHIMREG_HAS_ENVIRONMENT;

    Apphelp = SdbFindFirstTag(Database, Exe, TAG_APPHELP);
    if (Apphelp != TAGID_NULL)
    {
        TAGID Severity = SdbFindFirstTag(Database, Apphelp, TAG_PROBLEMSEVERITY);

        /* TODO: flags for severities other than 1 and 2 */
        Result->adwExeFlags[Index] = SdbReadDWORDTag(Database, Severity, 0) == 2 ? 0x3000 : 0x1000;
        Result->trApphelp = ExeRef;
        Result->dwFlags |= SHIMREG_DISABLE_LAYER;
    }

    SdbpAddExeLayers(Handle, Database, Exe, Result);
    SdbpAddDatabaseGuid(Database, Result);
}

static BOOL SdbpIsBlank(_In_ WCHAR Character)
{
    return Character == L' ' || Character == L'\t';
}

static BOOL SdbpAddLayerList(
    _In_ HSDB Handle,
    _Inout_updates_bytes_(Size) PWSTR Layers,
    _In_ DWORD Size,
    _Inout_ PSDBQUERYRESULT Result)
{
    const WCHAR *End = Layers + Size / sizeof(WCHAR);
    BOOL Added = FALSE;

    while (Layers < End && (*Layers == L'!' || *Layers == L'#' || SdbpIsBlank(*Layers)))
        ++Layers;

    while (Layers < End)
    {
        PWSTR Name, Separator;

        while (Layers < End && SdbpIsBlank(*Layers))
            ++Layers;
        if (Layers == End || *Layers == UNICODE_NULL)
            break;

        Name = Layers;
        Separator = wcspbrk(Name, L" \t");
        if (Separator)
            *Separator = UNICODE_NULL;

        if (SdbpAddNamedLayer(Handle, Name, Result))
            Added = TRUE;

        if (!Separator)
            break;
        Layers = Separator + 1;
    }
    return Added;
}

static BOOL SdbpAddEnvironmentLayers(_In_ HSDB Handle, _In_opt_ PWSTR Environment, _Inout_ PSDBQUERYRESULT Result)
{
    WCHAR Buffer[MAX_LAYER_LENGTH];
    UNICODE_STRING Value;

    RtlInitEmptyUnicodeString(&Value, Buffer, sizeof(Buffer));
    if (!NT_SUCCESS(RtlQueryEnvironmentVariable_U(Environment, &CompatLayerVariable, &Value)))
        return FALSE;

    Result->dwFlags |= SHIMREG_DISABLE_LAYER;
    if (!SdbpAddLayerList(Handle, Buffer, Value.Length, Result))
        return FALSE;

    Result->dwFlags |= SHIMREG_HAS_ENVIRONMENT;
    return TRUE;
}

static BOOL SdbpAddMatchingExes(
    _In_ HSDB Handle,
    _In_ TAGID Root,
    _Inout_ PWSTR Path,
    _Inout_ PWSTR Separator,
    _Inout_ PSDBQUERYRESULT Result,
    _Inout_ PBOOL Matched)
{
    PDB Database = Handle->pdb;
    PATTRINFO Attributes = NULL;
    DWORD Count = 0;
    TAGID Exe;

    /* TODO: use the TAG_EXE indexes and match the TAG_16BIT_MODULE_NAME entries */
    for (Exe = SdbFindFirstTag(Database, Root, TAG_EXE);
         Exe != TAGID_NULL;
         Exe = SdbFindNextTag(Database, Root, Exe))
    {
        PCWSTR Name = SdbGetStringTagPtr(Database, SdbFindFirstTag(Database, Exe, TAG_NAME));
        BOOL Match;

        /* TODO: match a name that holds more than the "*" wildcard */
        if (!Name || (wcscmp(Name, L"*") && _wcsicmp(Name, Separator + 1)))
            continue;

        if (!Attributes && !SdbGetFileAttributes(Path, &Attributes, &Count))
            return FALSE;

        *Separator = UNICODE_NULL;
        Match = SdbpMatchExe(Database, Exe, Path, Attributes, Count);
        *Separator = L'\\';

        if (Match)
        {
            SdbpAddExe(Handle, Database, Exe, Result);
            *Matched = TRUE;
        }
    }

    if (Attributes)
        SdbFreeFileAttributes(Attributes);
    return TRUE;
}

static BOOL SdbpMatchApplication(
    _In_ HSDB Handle,
    _Inout_ PWSTR Path,
    _In_opt_ PWSTR Environment,
    _In_ DWORD Flags,
    _Inout_ PSDBQUERYRESULT Result)
{
    WCHAR Layers[MAX_LAYER_LENGTH];
    DWORD Size = sizeof(Layers);
    PWSTR Separator;
    BOOL Matched = FALSE;
    TAGID Root;

    Separator = wcsrchr(Path, L'\\');
    if (!Separator)
    {
        SHIM_ERR("Failed to find Exe name in %S.\n", Path);
        return FALSE;
    }

    /* TODO: search the installed databases too */
    Root = SdbFindFirstTag(Handle->pdb, TAGID_ROOT, TAG_DATABASE);
    if (Root == TAGID_NULL || !SdbpAddMatchingExes(Handle, Root, Path, Separator, Result, &Matched))
        return FALSE;

    if (SdbGetPermLayerKeys(Path, Layers, &Size, GPLK_MACHINE | GPLK_USER))
    {
        SdbpAddLayerList(Handle, Layers, Size, Result);
        Matched = TRUE;
    }

    if (!(Flags & SDBGMEF_IGNORE_ENVIRONMENT) && SdbpAddEnvironmentLayers(Handle, Environment, Result))
        Matched = TRUE;

    return Matched;
}

static PCWSTR SdbpGetDefaultAppPatchDir(VOID)
{
    static const WCHAR AppPatch[] = L"\\AppPatch";
    static PWSTR DefaultDirectory;
    UINT Size, Length;
    PWSTR Directory;

    if (DefaultDirectory)
        return DefaultDirectory;

    Size = GetSystemWindowsDirectoryW(NULL, 0);
    if (!Size)
        return NULL;

    Size += _countof(AppPatch);
    Directory = SdbAlloc(Size * sizeof(WCHAR));
    if (!Directory)
        return NULL;

    Length = GetSystemWindowsDirectoryW(Directory, Size);
    if (!Length || Length >= Size || FAILED(StringCchCatW(Directory, Size, AppPatch)))
    {
        SdbFree(Directory);
        return NULL;
    }

    if (InterlockedCompareExchangePointer((PVOID *)&DefaultDirectory, Directory, NULL))
        SdbFree(Directory);
    return DefaultDirectory;
}

static BOOL SdbpGetMainDatabasePath(_In_ DWORD Type, _Out_writes_(Size) PWSTR Path, _In_ DWORD Size)
{
    PCWSTR Name;

    switch (Type)
    {
        case SDB_DATABASE_MAIN_SHIM:
            Name = L"\\sysmain.sdb";
            break;
        case SDB_DATABASE_MAIN_MSI:
            Name = L"\\msimain.sdb";
            break;
        case SDB_DATABASE_MAIN_DRIVERS:
            Name = L"\\drvmain.sdb";
            break;
        default:
            return FALSE;
    }

    return SUCCEEDED(SdbGetAppPatchDir(NULL, Path, Size)) && SUCCEEDED(StringCchCatW(Path, Size, Name));
}

HSDB WINAPI SdbInitDatabase(DWORD flags, LPCWSTR path)
{
    WCHAR MainPath[MAX_PATH];
    HSDB Handle;

    if (!path)
    {
        if (!SdbpGetMainDatabasePath(flags & HID_DATABASE_TYPE_MASK, MainPath, _countof(MainPath)))
            return NULL;
        path = MainPath;
        flags = HID_DOS_PATHS;
    }

    Handle = SdbAlloc(sizeof(*Handle));
    if (!Handle)
        return NULL;

    Handle->auto_loaded = FALSE;
    Handle->pdb = SdbOpenDatabase(path, (flags & 0xF) - 1);
    if (!Handle->pdb)
    {
        SdbFree(Handle);
        return NULL;
    }
    return Handle;
}

void WINAPI SdbReleaseDatabase(HSDB hsdb)
{
    if (hsdb)
    {
        SdbCloseDatabase(hsdb->pdb);
        SdbFree(hsdb);
    }
}

BOOL WINAPI SdbGetMatchingExe(
    HSDB hsdb,
    LPCWSTR path,
    LPCWSTR module_name,
    LPCWSTR env,
    DWORD flags,
    PSDBQUERYRESULT result)
{
    RTL_UNICODE_STRING_BUFFER DosPath = { { 0 } };
    WCHAR StaticPath[MAX_PATH];
    ULONG PathType = 0;
    BOOL Matched = FALSE;

    ZeroMemory(result, sizeof(*result));

    if (!path || !NT_SUCCESS(RtlInitUnicodeStringEx(&DosPath.String, path)))
        return FALSE;

    if (!hsdb)
    {
        hsdb = SdbInitDatabase(HID_DOS_PATHS | SDB_DATABASE_MAIN_SHIM, NULL);
        if (!hsdb)
            return FALSE;
        hsdb->auto_loaded = TRUE;
    }

    RtlInitBuffer(&DosPath.ByteBuffer, (PUCHAR)StaticPath, sizeof(StaticPath));
    if (NT_SUCCESS(RtlEnsureBufferSize(RTL_SKIP_BUFFER_COPY, &DosPath.ByteBuffer, DosPath.String.MaximumLength)))
    {
        RtlCopyMemory(DosPath.ByteBuffer.Buffer, path, DosPath.String.MaximumLength);
        DosPath.String.Buffer = (PWSTR)DosPath.ByteBuffer.Buffer;

        if (NT_SUCCESS(RtlNtPathNameToDosPathName(0, &DosPath, &PathType, NULL)))
            Matched = SdbpMatchApplication(hsdb, DosPath.String.Buffer, (PWSTR)env, flags, result);
        else
            SHIM_ERR("Failed to convert %S to DOS Path.\n", path);
    }
    else
    {
        SHIM_ERR("Failed to allocate the path buffer.\n");
    }

    RtlFreeBuffer(&DosPath.ByteBuffer);
    if (hsdb->auto_loaded)
        SdbReleaseDatabase(hsdb);
    return Matched;
}

HRESULT WINAPI SdbGetAppPatchDir(HSDB hsdb, LPWSTR path, DWORD size)
{
    PCWSTR Directory;
    HRESULT Result;

    if (!path)
        return S_OK;
    if (!size)
        return S_FALSE;

    *path = UNICODE_NULL;

    Directory = SdbpGetDefaultAppPatchDir();
    if (!Directory)
    {
        SHIM_ERR("Unable to obtain default AppPatch directory\n");
        return E_FAIL;
    }

    /* TODO: the directory of an open database */
    if (hsdb)
    {
        SHIM_ERR("Unimplemented for hsdb != NULL\n");
        return E_NOTIMPL;
    }

    Result = StringCchCopyW(path, size, Directory);
    return Result == STRSAFE_E_INSUFFICIENT_BUFFER ? S_OK : Result;
}

BOOL WINAPI SdbTagRefToTagID(HSDB hsdb, TAGREF trWhich, PDB* ppdb, TAGID* ptiWhich)
{
    /* TODO: references into a second database */
    BOOL Known = !(trWhich & TAGREF_DATABASE_MASK);

    if (!Known)
        SHIM_ERR("Multiple shim databases not yet implemented!\n");

    if (ppdb)
        *ppdb = Known ? hsdb->pdb : NULL;
    if (ptiWhich)
        *ptiWhich = Known ? trWhich : TAGID_NULL;
    return Known;
}

BOOL WINAPI SdbTagIDToTagRef(HSDB hsdb, PDB pdb, TAGID tiWhich, TAGREF* ptrWhich)
{
    /* TODO: references into a second database */
    BOOL Known = pdb == hsdb->pdb;

    if (!Known)
        SHIM_ERR("Multiple shim databases not yet implemented!\n");

    if (ptrWhich)
        *ptrWhich = Known ? tiWhich & ~TAGREF_DATABASE_MASK : TAGREF_NULL;
    return Known;
}

static DWORD SdbpGetCompatVersion(_In_ HSDB Handle, _In_ const SDBQUERYRESULT *Query)
{
    DWORD Version = 0;
    DWORD Index;

    for (Index = 0; Index < Query->dwLayerCount; ++Index)
    {
        DWORD Value = 0, Type, Size = sizeof(Value);

        SHIM_INFO("Layer 0x%x\n", Query->atrLayers[Index]);
        if (SdbQueryData(Handle, Query->atrLayers[Index], L"SHIMVERSIONNT", &Type, &Value, &Size) != ERROR_SUCCESS ||
            Type != REG_DWORD || Size != sizeof(Value))
        {
            continue;
        }

        if (Value != REACTOS_COMPATVERSION_IGNOREMANIFEST)
            Value = (Value % 100) | ((Value / 100) << 8);
        Version = max(Version, Value);
    }
    return Version;
}

BOOL WINAPI SdbPackAppCompatData(HSDB hsdb, PSDBQUERYRESULT pQueryResult, PVOID* ppData, DWORD *pdwSize)
{
    HSDB OwnDatabase = NULL;
    UNICODE_STRING Layers;
    ShimData* Data;

    if (!pQueryResult || !ppData || !pdwSize)
    {
        SHIM_WARN("Invalid params: %p, %p, %p\n", pQueryResult, ppData, pdwSize);
        return FALSE;
    }

    Data = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Data));
    if (!Data)
    {
        SHIM_WARN("Unable to allocate %d bytes\n", sizeof(*Data));
        return FALSE;
    }

    /* TODO: fill in szLayer */
    Data->dwSize = sizeof(*Data);
    Data->dwMagic = SHIMDATA_MAGIC;
    Data->Query = *pQueryResult;

    RtlInitEmptyUnicodeString(&Layers, Data->szLayerEnv, sizeof(Data->szLayerEnv) - sizeof(WCHAR));
    if (!NT_SUCCESS(RtlQueryEnvironmentVariable_U(NULL, &CompatLayerVariable, &Layers)))
        Data->szLayerEnv[0] = UNICODE_NULL;

    SHIM_INFO("\ndwFlags    0x%x\ndwMagic    0x%x\ntrExe      0x%x\ntrLayer    0x%x\n",
              Data->Query.dwFlags, Data->dwMagic, Data->Query.atrExes[0], Data->Query.atrLayers[0]);

    if (!hsdb)
        hsdb = OwnDatabase = SdbInitDatabase(HID_DOS_PATHS | SDB_DATABASE_MAIN_SHIM, NULL);

    if (hsdb)
        Data->dwRosProcessCompatVersion = SdbpGetCompatVersion(hsdb, pQueryResult);
    if (Data->dwRosProcessCompatVersion)
        SHIM_INFO("Setting ProcessCompatVersion 0x%x\n", Data->dwRosProcessCompatVersion);

    SdbReleaseDatabase(OwnDatabase);

    *ppData = Data;
    *pdwSize = Data->dwSize;
    return TRUE;
}

BOOL WINAPI SdbUnpackAppCompatData(HSDB hsdb, LPCWSTR pszImageName, PVOID pData, PSDBQUERYRESULT pQueryResult)
{
    const ShimData *Data = pData;

    if (!Data || Data->dwMagic != SHIMDATA_MAGIC || Data->dwSize < sizeof(*Data) || !pQueryResult)
        return FALSE;

    *pQueryResult = Data->Query;
    return TRUE;
}

DWORD WINAPI SdbGetAppCompatDataSize(ShimData* pData)
{
    return pData && pData->dwMagic == SHIMDATA_MAGIC ? pData->dwSize : 0;
}

DWORD WINAPI SdbQueryDataEx(
    HSDB hsdb,
    TAGREF trWhich,
    LPCWSTR lpszDataName,
    LPDWORD lpdwDataType,
    LPVOID lpBuffer,
    LPDWORD lpcbBufferSize,
    TAGREF *ptrData)
{
    TAGID Parent, Data;
    DWORD Result;
    PDB Database;

    if (!SdbTagRefToTagID(hsdb, trWhich, &Database, &Parent))
    {
        SHIM_WARN("Unable to translate trWhich=0x%x\n", trWhich);
        return ERROR_INVALID_PARAMETER;
    }

    Result = SdbQueryDataExTagID(Database, Parent, lpszDataName, lpdwDataType, lpBuffer, lpcbBufferSize, &Data);
    if (Result == ERROR_SUCCESS && ptrData)
        SdbTagIDToTagRef(hsdb, Database, Data, ptrData);
    return Result;
}

DWORD WINAPI SdbQueryData(
    HSDB hsdb,
    TAGREF trWhich,
    LPCWSTR lpszDataName,
    LPDWORD lpdwDataType,
    LPVOID lpBuffer,
    LPDWORD lpcbBufferSize)
{
    return SdbQueryDataEx(hsdb, trWhich, lpszDataName, lpdwDataType, lpBuffer, lpcbBufferSize, NULL);
}
