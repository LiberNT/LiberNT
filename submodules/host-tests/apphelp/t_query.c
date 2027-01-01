/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Database lookup of the application compatibility library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/appcompat/apphelp/hsdb.c"
#include "hostcheck.h"

#define LAYER_VARIABLE_OFFSET 2876
#define VERSION(a, b, c, d) (((QWORD)(a) << 48) | ((QWORD)(b) << 32) | ((QWORD)(c) << 16) | (d))

typedef struct _NODE
{
    TAGID Parent;
    TAG Tag;
    PCWSTR Text;
    QWORD Value;
} NODE;

VOID HostUseProcessorBlock(PVOID Pcr);

ULONG g_ShimDebugLevel;

static NODE Nodes[32];
static TAGID NodeCount;
static DB Database;
static const ATTRINFO FileAttributes[] =
{
    { TAG_SIZE, ATTRIBUTE_AVAILABLE, { 1234 } },
    { TAG_PE_CHECKSUM, ATTRIBUTE_FAILED, { 0 } },
    { TAG_LINK_DATE, ATTRIBUTE_AVAILABLE, { 100 } },
    { TAG_UPTO_LINK_DATE, ATTRIBUTE_AVAILABLE, { 100 } },
    { TAG_FROM_LINK_DATE, ATTRIBUTE_AVAILABLE, { 100 } },
    { TAG_BIN_FILE_VERSION, ATTRIBUTE_AVAILABLE, { .qwattr = VERSION(5, 1, 2600, 0) } },
    { TAG_UPTO_BIN_FILE_VERSION, ATTRIBUTE_AVAILABLE, { .qwattr = VERSION(5, 1, 2600, 0) } },
    { TAG_FROM_BIN_FILE_VERSION, ATTRIBUTE_AVAILABLE, { .qwattr = VERSION(5, 1, 2600, 0) } },
    { TAG_BIN_PRODUCT_VERSION, ATTRIBUTE_FAILED, { 0 } },
    { TAG_UPTO_BIN_PRODUCT_VERSION, ATTRIBUTE_FAILED, { 0 } },
    { TAG_FROM_BIN_PRODUCT_VERSION, ATTRIBUTE_FAILED, { 0 } },
    { TAG_COMPANY_NAME, ATTRIBUTE_AVAILABLE, { .lpattr = L"LiberNT" } },
    { TAG_PRODUCT_NAME, ATTRIBUTE_FAILED, { 0 } },
};
static ATTRINFO Attributes[8][ARRAYSIZE(FileAttributes)];
static BOOL AttributesInUse[8];
static LONG AttributeSets;
static LONG BadFrees;
static LONG Allocations;
static LONG Opens;
static LONG Closes;
static LONG AllocationsUntilFailure;
static WCHAR OpenedPath[MAX_PATH];
static PCWSTR WindowsDirectory;
static PCWSTR UnreadableFile;
static PCWSTR CompatLayer;
static BOOL DatabaseMissing;

WCHAR *__cdecl wcspbrk(const WCHAR *s, const WCHAR *Set)
{
    for (; *s; ++s)
        for (const WCHAR *p = Set; *p; ++p)
            if (*p == *s)
                return (WCHAR *)s;
    return NULL;
}

BOOL WINAPIV ShimDbgPrint(SHIM_LOG_LEVEL Level, PCSTR FunctionName, PCSTR Format, ...) { return TRUE; }

static BOOL TakeAllocation(void)
{
    if (AllocationsUntilFailure && !--AllocationsUntilFailure)
        return FALSE;
    ++Allocations;
    return TRUE;
}

LPVOID SdbpAlloc(SIZE_T size) { return TakeAllocation() ? calloc(1, size) : NULL; }

void SdbpFree(LPVOID mem)
{
    --Allocations;
    free(mem);
}

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size) { return TakeAllocation() ? calloc(1, Size) : NULL; }

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block)
{
    --Allocations;
    free(Block);
    return TRUE;
}

DWORD SdbpStrlen(PCWSTR string) { return (DWORD)wcslen(string); }

NTSTATUS NTAPI RtlpEnsureBufferSize(ULONG Flags, PRTL_BUFFER Buffer, SIZE_T RequiredSize)
{
    PVOID Block = RtlAllocateHeap(NULL, 0, RequiredSize);

    if (!Block)
        return STATUS_NO_MEMORY;
    if (Buffer->Buffer != Buffer->StaticBuffer)
        RtlFreeHeap(NULL, 0, Buffer->Buffer);
    Buffer->Buffer = Block;
    Buffer->Size = (ULONG)RequiredSize;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlNtPathNameToDosPathName(ULONG Flags, PRTL_UNICODE_STRING_BUFFER Path, PULONG Type, PWSTR *FilePart)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlQueryEnvironmentVariable_U(PWSTR Environment, PCUNICODE_STRING Name, PUNICODE_STRING Value)
{
    size_t Size;

    if (!CompatLayer)
        return STATUS_VARIABLE_NOT_FOUND;
    Size = wcslen(CompatLayer) * sizeof(WCHAR);
    if (Size + sizeof(WCHAR) > Value->MaximumLength)
        return STATUS_BUFFER_TOO_SMALL;
    memcpy(Value->Buffer, CompatLayer, Size + sizeof(WCHAR));
    Value->Length = (USHORT)Size;
    return STATUS_SUCCESS;
}

UINT WINAPI GetSystemWindowsDirectoryW(LPWSTR Buffer, UINT Size)
{
    UINT Needed;

    if (!WindowsDirectory)
        return 0;
    Needed = (UINT)wcslen(WindowsDirectory);
    if (Size <= Needed)
        return Needed + 1;
    memcpy(Buffer, WindowsDirectory, (Needed + 1) * sizeof(WCHAR));
    return Needed;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Path) { return FILE_ATTRIBUTE_NORMAL; }

PDB WINAPI SdbOpenDatabase(LPCWSTR path, PATH_TYPE type)
{
    ++Opens;
    memcpy(OpenedPath, path, (min(wcslen(path), MAX_PATH - 1) + 1) * sizeof(WCHAR));
    return DatabaseMissing ? NULL : &Database;
}

void WINAPI SdbCloseDatabase(PDB pdb)
{
    if (pdb)
        ++Closes;
}

TAG WINAPI SdbGetTagFromTagID(PDB pdb, TAGID tagid) { return Nodes[tagid].Tag; }

static TAGID Next(TAGID parent, TAGID previous, TAG tag)
{
    for (TAGID n = previous + 1; n <= NodeCount; ++n)
        if (Nodes[n].Parent == parent && (!tag || Nodes[n].Tag == tag))
            return n;
    return TAGID_NULL;
}

TAGID WINAPI SdbGetFirstChild(PDB pdb, TAGID parent) { return Next(parent, 0, 0); }
TAGID WINAPI SdbGetNextChild(PDB pdb, TAGID parent, TAGID child) { return Next(parent, child, 0); }
TAGID WINAPI SdbFindFirstTag(PDB pdb, TAGID parent, TAG tag) { return Next(parent, 0, tag); }
TAGID WINAPI SdbFindNextTag(PDB pdb, TAGID parent, TAGID child) { return Next(parent, child, Nodes[child].Tag); }
LPWSTR WINAPI SdbGetStringTagPtr(PDB pdb, TAGID tagid) { return tagid ? (LPWSTR)Nodes[tagid].Text : NULL; }
DWORD WINAPI SdbReadDWORDTag(PDB pdb, TAGID tagid, DWORD ret) { return tagid ? (DWORD)Nodes[tagid].Value : ret; }
QWORD WINAPI SdbReadQWORDTag(PDB pdb, TAGID tagid, QWORD ret) { return tagid ? Nodes[tagid].Value : ret; }
LPCWSTR WINAPI SdbTagToString(TAG tag) { return L"tag"; }

TAGID WINAPI SdbFindFirstNamedTag(PDB pdb, TAGID root, TAGID find, TAGID nametag, LPCWSTR find_name)
{
    for (TAGID n = Next(root, 0, (TAG)find); n; n = Next(root, n, (TAG)find))
    {
        TAGID Name = Next(n, 0, (TAG)nametag);

        if (Name && !_wcsicmp(Nodes[Name].Text, find_name))
            return n;
    }
    return TAGID_NULL;
}

DWORD WINAPI SdbQueryDataExTagID(PDB pdb, TAGID tiExe, LPCWSTR lpszDataName, LPDWORD lpdwDataType, LPVOID lpBuffer,
                                 LPDWORD lpcbBufferSize, TAGID *ptiData)
{
    for (TAGID n = Next(tiExe, 0, TAG_DATA); n; n = Next(tiExe, n, TAG_DATA))
    {
        if (!wcscmp(Nodes[n].Text, lpszDataName))
        {
            *lpdwDataType = REG_DWORD;
            *(DWORD *)lpBuffer = (DWORD)Nodes[n].Value;
            *lpcbBufferSize = sizeof(DWORD);
            if (ptiData)
                *ptiData = n;
            return ERROR_SUCCESS;
        }
    }
    return ERROR_NOT_FOUND;
}

BOOL WINAPI SdbGetPermLayerKeys(PCWSTR wszPath, PWSTR pwszLayers, PDWORD pdwBytes, DWORD dwFlags) { return FALSE; }

BOOL WINAPI SdbGetFileAttributes(LPCWSTR path, PATTRINFO *attr_info_ret, LPDWORD attr_count)
{
    if (UnreadableFile && !_wcsicmp(path, UnreadableFile))
        return FALSE;
    for (ULONG n = 0; n < ARRAYSIZE(Attributes); ++n)
    {
        if (!AttributesInUse[n])
        {
            AttributesInUse[n] = TRUE;
            memcpy(Attributes[n], FileAttributes, sizeof(FileAttributes));
            ++AttributeSets;
            *attr_info_ret = Attributes[n];
            *attr_count = ARRAYSIZE(FileAttributes);
            return TRUE;
        }
    }
    return FALSE;
}

BOOL WINAPI SdbFreeFileAttributes(PATTRINFO attr_info)
{
    ULONG n = (ULONG)(attr_info - Attributes[0]) / ARRAYSIZE(FileAttributes);

    if (!AttributesInUse[n])
    {
        ++BadFrees;
        return FALSE;
    }
    AttributesInUse[n] = FALSE;
    --AttributeSets;
    return TRUE;
}

static TAGID Add(TAGID parent, TAG tag, PCWSTR text, QWORD value)
{
    NODE Node = { parent, tag, text, value };

    Nodes[++NodeCount] = Node;
    return NodeCount;
}

static TAGID AddFile(TAGID exe, PCWSTR name, DWORD size)
{
    TAGID File = Add(exe, TAG_MATCHING_FILE, NULL, 0);

    Add(File, TAG_NAME, name, 0);
    Add(File, TAG_SIZE, NULL, size);
    return File;
}

static void Reset(void)
{
    memset(AttributesInUse, 0, sizeof(AttributesInUse));
    AttributeSets = BadFrees = Allocations = Opens = Closes = AllocationsUntilFailure = 0;
    memset(OpenedPath, 0, sizeof(OpenedPath));
    UnreadableFile = CompatLayer = NULL;
    DatabaseMissing = FALSE;
    memset(Nodes, 0, sizeof(Nodes));
    NodeCount = 0;
}

static void CheckBalance(PCSTR What)
{
    HOST_CHECK_MSG(Opens == Closes, "%s: %d databases opened, %d closed", What, Opens, Closes);
    HOST_CHECK_MSG(Allocations == 0, "%s: %d allocations left", What, Allocations);
    HOST_CHECK_MSG(AttributeSets == 0, "%s: %d attribute sets left", What, AttributeSets);
    HOST_CHECK_MSG(BadFrees == 0, "%s: attributes freed twice %d times", What, BadFrees);
    BadFrees = 0;
}

static void TestNoWindowsDirectory(void)
{
    HSDB hsdb;

    Reset();
    hsdb = SdbInitDatabase(HID_DOS_PATHS | SDB_DATABASE_MAIN_SHIM, NULL);
    HOST_CHECK(hsdb == NULL);
    HOST_CHECK_MSG(Opens == 0, "no directory: opened a database in %d tries", Opens);
    if (hsdb)
        SdbReleaseDatabase(hsdb);
    HOST_CHECK(Allocations == 0);

    for (LONG n = 1; n <= 2; ++n)
    {
        Reset();
        WindowsDirectory = L"C:\\Windows";
        AllocationsUntilFailure = n;
        hsdb = SdbInitDatabase(HID_DOS_PATHS | SDB_DATABASE_MAIN_SHIM, NULL);
        HOST_CHECK(hsdb == NULL);
        HOST_CHECK_MSG(Opens == 0, "allocation %d failed: opened a database in %d tries", n, Opens);
        if (hsdb)
            SdbReleaseDatabase(hsdb);
    }
}

static void TestInit(void)
{
    static const struct { DWORD Type; PCWSTR Path; } Cases[] =
    {
        { SDB_DATABASE_MAIN_SHIM, L"C:\\Windows\\AppPatch\\sysmain.sdb" },
        { SDB_DATABASE_MAIN_MSI, L"C:\\Windows\\AppPatch\\msimain.sdb" },
        { SDB_DATABASE_MAIN_DRIVERS, L"C:\\Windows\\AppPatch\\drvmain.sdb" },
    };
    LONG Kept;
    HSDB hsdb;

    Reset();
    WindowsDirectory = L"C:\\Windows";
    SdbReleaseDatabase(SdbInitDatabase(HID_DOS_PATHS | SDB_DATABASE_MAIN_SHIM, NULL));
    Kept = Allocations;
    Opens = Closes = 0;
    for (ULONG n = 0; n < ARRAYSIZE(Cases); ++n)
    {
        hsdb = SdbInitDatabase(HID_DOS_PATHS | Cases[n].Type, NULL);
        HOST_CHECK(hsdb != NULL);
        HOST_CHECK_MSG(!wcscmp(OpenedPath, Cases[n].Path), "type %#x: wrong path", Cases[n].Type);
        SdbReleaseDatabase(hsdb);
    }
    HOST_CHECK(Opens == 3 && Closes == 3);
    HOST_CHECK(Allocations == Kept);

    HOST_CHECK(SdbInitDatabase(HID_DOS_PATHS, NULL) == NULL);
    HOST_CHECK(SdbInitDatabase(HID_DOS_PATHS | 0x80050000, NULL) == NULL);
    HOST_CHECK(Opens == 3 && Allocations == Kept);
    hsdb = SdbInitDatabase(HID_DOS_PATHS, L"C:\\own.sdb");
    HOST_CHECK(hsdb != NULL && !wcscmp(OpenedPath, L"C:\\own.sdb"));
    SdbReleaseDatabase(hsdb);
    DatabaseMissing = TRUE;
    HOST_CHECK(SdbInitDatabase(HID_DOS_PATHS | SDB_DATABASE_MAIN_SHIM, NULL) == NULL);
    HOST_CHECK(Allocations == Kept);
}

static void TestNoPath(void)
{
    SDBQUERYRESULT Result;

    Reset();
    memset(&Result, 0xcc, sizeof(Result));
    HOST_CHECK(!SdbGetMatchingExe(NULL, NULL, NULL, NULL, 0, &Result));
    HOST_CHECK(Result.dwExeCount == 0 && Result.dwLayerCount == 0);
    CheckBalance("no path");

    Reset();
    HOST_CHECK(!SdbGetMatchingExe(NULL, L"", NULL, NULL, 0, &Result));
    CheckBalance("empty path");

    Reset();
    DatabaseMissing = TRUE;
    HOST_CHECK(!SdbGetMatchingExe(NULL, L"C:\\app\\test.exe", NULL, NULL, 0, &Result));
    HOST_CHECK(Allocations == 0);
}

static TAGID BuildDatabase(TAGID *Layer)
{
    TAGID Root = Add(TAGID_ROOT, TAG_DATABASE, NULL, 0);
    TAGID Exe;

    *Layer = Add(Root, TAG_LAYER, NULL, 0);
    Add(*Layer, TAG_NAME, L"256Color", 0);
    Add(*Layer, TAG_DATA, L"SHIMVERSIONNT", 501);
    Exe = Add(Root, TAG_EXE, NULL, 0);
    Add(Exe, TAG_NAME, L"test.exe", 0);
    return Exe;
}

static void TestMatch(void)
{
    SDBQUERYRESULT Result;
    TAGID Exe, Layer;

    Reset();
    Exe = BuildDatabase(&Layer);
    AddFile(Exe, L"*", 1234);
    AddFile(Exe, L"one.dll", 1234);
    AddFile(Exe, L"two.dll", 1234);
    HOST_CHECK(SdbGetMatchingExe(NULL, L"C:\\app\\Test.exe", NULL, NULL, 0, &Result));
    HOST_CHECK(Result.dwExeCount == 1 && Result.atrExes[0] == Exe && Result.dwLayerCount == 0);
    HOST_CHECK(Result.dwFlags == (SDBQUERY_EXE_MATCHED | SHIMREG_HAS_ENVIRONMENT));
    CheckBalance("two files match");

    Nodes[NodeCount].Value = 5;
    HOST_CHECK(!SdbGetMatchingExe(NULL, L"C:\\app\\Test.exe", NULL, NULL, 0, &Result));
    HOST_CHECK(Result.dwExeCount == 0);
    CheckBalance("second file differs");

    UnreadableFile = L"C:\\app\\two.dll";
    HOST_CHECK(!SdbGetMatchingExe(NULL, L"C:\\app\\Test.exe", NULL, NULL, 0, &Result));
    CheckBalance("second file cannot be read");

    UnreadableFile = L"C:\\app\\Test.exe";
    HOST_CHECK(!SdbGetMatchingExe(NULL, L"C:\\app\\Test.exe", NULL, NULL, 0, &Result));
    CheckBalance("application cannot be read");
}

static void TestAttributes(void)
{
    static const struct { TAG Tag; QWORD Value; PCWSTR Text; BOOL Match; } Cases[] =
    {
        { TAG_SIZE, 1234, NULL, TRUE },
        { TAG_SIZE, 1235, NULL, FALSE },
        { TAG_PE_CHECKSUM, 0, NULL, FALSE },
        { TAG_PE_CHECKSUM, 77, NULL, FALSE },
        { TAG_COMPANY_NAME, 0, L"libernt", TRUE },
        { TAG_COMPANY_NAME, 0, L"LiberNT 2", FALSE },
        { TAG_PRODUCT_NAME, 0, L"LiberNT", FALSE },
        { TAG_LINK_DATE, 100, NULL, TRUE },
        { TAG_LINK_DATE, 101, NULL, FALSE },
        { TAG_UPTO_LINK_DATE, 101, NULL, TRUE },
        { TAG_UPTO_LINK_DATE, 100, NULL, TRUE },
        { TAG_UPTO_LINK_DATE, 99, NULL, FALSE },
        { TAG_FROM_LINK_DATE, 101, NULL, FALSE },
        { TAG_FROM_LINK_DATE, 100, NULL, TRUE },
        { TAG_FROM_LINK_DATE, 99, NULL, TRUE },
        { TAG_BIN_FILE_VERSION, VERSION(5, 1, 2600, 0), NULL, TRUE },
        { TAG_BIN_FILE_VERSION, VERSION(5, 1, 2600, 1), NULL, FALSE },
        { TAG_BIN_FILE_VERSION, VERSION(5, 1, 0xffff, 0xffff), NULL, TRUE },
        { TAG_BIN_FILE_VERSION, VERSION(5, 0xffff, 2600, 0xffff), NULL, TRUE },
        { TAG_BIN_FILE_VERSION, VERSION(5, 0xffff, 2601, 0xffff), NULL, FALSE },
        { TAG_BIN_PRODUCT_VERSION, 0, NULL, FALSE },
        { TAG_UPTO_BIN_FILE_VERSION, VERSION(5, 1, 2600, 0), NULL, TRUE },
        { TAG_UPTO_BIN_FILE_VERSION, VERSION(5, 1, 2599, 9999), NULL, FALSE },
        { TAG_UPTO_BIN_FILE_VERSION, VERSION(6, 0, 0, 0), NULL, TRUE },
        { TAG_UPTO_BIN_FILE_VERSION, VERSION(4, 90, 3000, 0), NULL, FALSE },
        { TAG_UPTO_BIN_FILE_VERSION, VERSION(5, 0xffff, 2599, 0), NULL, FALSE },
        { TAG_UPTO_BIN_FILE_VERSION, VERSION(5, 1, 0xffff, 0xffff), NULL, TRUE },
        { TAG_UPTO_BIN_PRODUCT_VERSION, VERSION(9, 0, 0, 0), NULL, FALSE },
        { TAG_FROM_BIN_FILE_VERSION, VERSION(5, 1, 2600, 0), NULL, TRUE },
        { TAG_FROM_BIN_FILE_VERSION, VERSION(5, 1, 2599, 9999), NULL, TRUE },
        { TAG_FROM_BIN_FILE_VERSION, VERSION(6, 0, 0, 0), NULL, FALSE },
        { TAG_FROM_BIN_FILE_VERSION, VERSION(5, 0xffff, 2601, 0), NULL, FALSE },
        { TAG_FROM_BIN_PRODUCT_VERSION, VERSION(1, 0, 0, 0), NULL, FALSE },
        { TAG_LINKER_VERSION, 5, NULL, TRUE },
    };
    SDBQUERYRESULT Result;
    TAGID Exe, Layer;

    for (ULONG n = 0; n < ARRAYSIZE(Cases); ++n)
    {
        for (ULONG Neighbour = 0; Neighbour < 2; ++Neighbour)
        {
            BOOL Match;

            Reset();
            Exe = BuildDatabase(&Layer);
            Add(AddFile(Exe, Neighbour ? L"one.dll" : L"*", 1234), Cases[n].Tag, Cases[n].Text, Cases[n].Value);
            Match = SdbGetMatchingExe(NULL, L"C:\\app\\test.exe", NULL, NULL, 0, &Result);
            HOST_CHECK_MSG(Match == Cases[n].Match, "tag %#x, value %#llx: match %d", Cases[n].Tag,
                           (unsigned long long)Cases[n].Value, Match);
            CheckBalance("attribute");
        }
    }
}

static void TestLayers(void)
{
    SDBQUERYRESULT Result;
    TAGID Exe, Layer, Second;

    Reset();
    Exe = BuildDatabase(&Layer);
    Second = Add(Nodes[Exe].Parent, TAG_LAYER, NULL, 0);
    Add(Second, TAG_NAME, L"640x480", 0);
    CompatLayer = L"!# 256color \t 640x480 256Color Unknown";
    HOST_CHECK(SdbGetMatchingExe(NULL, L"C:\\app\\other.exe", NULL, NULL, 0, &Result));
    HOST_CHECK(Result.dwExeCount == 0 && Result.dwLayerCount == 2);
    HOST_CHECK(Result.atrLayers[0] == Layer && Result.atrLayers[1] == Second);
    HOST_CHECK(Result.dwFlags == (SHIMREG_DISABLE_LAYER | SHIMREG_HAS_ENVIRONMENT));
    CheckBalance("layers from the environment");

    HOST_CHECK(!SdbGetMatchingExe(NULL, L"C:\\app\\other.exe", NULL, NULL, SDBGMEF_IGNORE_ENVIRONMENT, &Result));
    HOST_CHECK(Result.dwLayerCount == 0);
    CompatLayer = L"Unknown";
    HOST_CHECK(!SdbGetMatchingExe(NULL, L"C:\\app\\other.exe", NULL, NULL, 0, &Result));
    HOST_CHECK(Result.dwFlags == SHIMREG_DISABLE_LAYER);
    CheckBalance("unknown layer");
}

static void TestBadReference(void)
{
    DWORD Type, Value, Size = sizeof(Value);
    TAGREF Data;
    HSDB hsdb;

    Reset();
    WindowsDirectory = L"C:\\Windows";
    hsdb = SdbInitDatabase(HID_DOS_PATHS | SDB_DATABASE_MAIN_SHIM, NULL);
    HOST_CHECK(hsdb != NULL);
    if (!hsdb)
        return;
    HOST_CHECK(SdbQueryDataEx(hsdb, 0x20000000, L"A", &Type, &Value, &Size, &Data) == ERROR_INVALID_PARAMETER);
    HOST_CHECK(SdbQueryData(hsdb, 0x20000000, L"A", &Type, &Value, &Size) == ERROR_INVALID_PARAMETER);
    HOST_CHECK(SdbQueryData(hsdb, Add(TAGID_NULL, TAG_LAYER, NULL, 0), L"A", &Type, &Value, &Size) == ERROR_NOT_FOUND);
    SdbReleaseDatabase(hsdb);
}

static void TestPack(void)
{
    SDBQUERYRESULT Query = { 0 }, Back;
    ReactOS_ShimData *Data = NULL;
    DWORD Size = 0;
    TAGID Layer;

    Reset();
    BuildDatabase(&Layer);
    CompatLayer = L"256Color";
    Query.atrLayers[0] = Layer;
    Query.dwLayerCount = 1;
    HOST_CHECK(SdbPackAppCompatData(NULL, &Query, (PVOID *)&Data, &Size));
    HOST_CHECK(Data != NULL && Size == sizeof(*Data) && SdbGetAppCompatDataSize((PVOID)Data) == Size);
    HOST_CHECK(Data->dwRosProcessCompatVersion == 0x501 && !wcscmp((PCWSTR)((PBYTE)Data + LAYER_VARIABLE_OFFSET), L"256Color"));
    HOST_CHECK(Data->dwMagic == REACTOS_SHIMDATA_MAGIC && Data->dwSize == Size && !Data->dwExeCount && Data->dwLayerCount == 1);
    HOST_CHECK(!Data->ullReserved);
    HOST_CHECK(SdbUnpackAppCompatData(NULL, NULL, Data, &Back) && !memcmp(&Back, &Query, sizeof(Query)));
    HOST_CHECK(!SdbUnpackAppCompatData(NULL, NULL, NULL, &Back) && !SdbUnpackAppCompatData(NULL, NULL, Data, NULL));
    HOST_CHECK(!SdbGetAppCompatDataSize(NULL));
    --Data->dwSize;
    HOST_CHECK(!SdbUnpackAppCompatData(NULL, NULL, Data, &Back));
    ++Data->dwSize;
    ++Data->dwMagic;
    HOST_CHECK(!SdbUnpackAppCompatData(NULL, NULL, Data, &Back) && !SdbGetAppCompatDataSize((PVOID)Data));
    HOST_CHECK(!SdbPackAppCompatData(NULL, NULL, (PVOID *)&Data, &Size) && !SdbPackAppCompatData(NULL, &Query, NULL, &Size) &&
               !SdbPackAppCompatData(NULL, &Query, (PVOID *)&Data, NULL));
    RtlFreeHeap(NULL, 0, Data);
    CheckBalance("pack");

    DatabaseMissing = TRUE;
    Data = NULL;
    HOST_CHECK(SdbPackAppCompatData(NULL, &Query, (PVOID *)&Data, &Size));
    HOST_CHECK(Data != NULL && Data->dwRosProcessCompatVersion == 0 && Data->dwLayerCount == 1);
    if (Data)
        RtlFreeHeap(NULL, 0, Data);
    HOST_CHECK(Allocations == 0);
}

int main(void)
{
    static PEB Peb;
    static TEB Teb;

    Teb.NtTib.Self = &Teb.NtTib;
    Teb.ProcessEnvironmentBlock = &Peb;
    HostUseProcessorBlock(&Teb);

    TestNoWindowsDirectory();
    TestInit();
    TestNoPath();
    TestMatch();
    TestAttributes();
    TestLayers();
    TestBadReference();
    TestPack();
    return HOST_CHECK_DONE();
}
