/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for reading packages and bundles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "precomp.h"

#define APP_SIZE 150000
#define HUGE_SIZE (5ULL * 1024 * 1024 * 1024 + 12345)
#define WRONG_DATA ((HRESULT)0xA0000001)
#define NOT_FOUND HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)

static const CHAR PackageTypes[] =
    "<Default Extension=\"exe\" ContentType=\"application/x-exe\"/><Default Extension=\"png\" ContentType=\"image/png\"/>"
    "<Default Extension=\"txt\" ContentType=\"text/plain\"/><Default Extension=\"xml\" ContentType=\"application/vnd.ms-appx.manifest+xml\"/>";
static const CHAR BundleTypes[] =
    "<Default Extension=\"msix\" ContentType=\"application/vnd.ms-appx\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/vnd.ms-appx.bundlemanifest+xml\"/>";
static const CHAR ManifestFormat[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
    "<Package xmlns=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10\""
    " xmlns:uap=\"http://schemas.microsoft.com/appx/manifest/uap/windows10\""
    " xmlns:rescap=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities\" IgnorableNamespaces=\"uap rescap\">"
    "<Identity Name=\"Test.Package\" Publisher=\"CN=Test\" Version=\"1.2.3.4\" ProcessorArchitecture=\"%s\"/>"
    "<Properties><DisplayName>Test Package</DisplayName><PublisherDisplayName>Tester</PublisherDisplayName><Logo>logo.png</Logo></Properties>"
    "<Resources><Resource Language=\"en-us\"/><Resource Language=\"fr-fr\"/></Resources>"
    "<Dependencies><TargetDeviceFamily Name=\"Windows.Desktop\" MinVersion=\"10.0.17763.0\" MaxVersionTested=\"10.0.26100.0\"/>"
    "<PackageDependency Name=\"Microsoft.VCLibs.140.00\" Publisher=\"CN=Microsoft\" MinVersion=\"14.0.1.2\"/></Dependencies>"
    "<Capabilities><Capability Name=\"internetClient\"/><rescap:Capability Name=\"runFullTrust\"/><DeviceCapability Name=\"microphone\"/></Capabilities>"
    "<Applications><Application Id=\"App\" Executable=\"app.exe\" EntryPoint=\"Windows.FullTrustApplication\">"
    "<uap:VisualElements DisplayName=\"Test App\" Description=\"Test\" BackgroundColor=\"transparent\" Square150x150Logo=\"logo.png\""
    " Square44x44Logo=\"small.png\"/></Application></Applications></Package>";

static IAppxFactory *Factory;
static IAppxBundleFactory *BundleFactory;
static BYTE App[APP_SIZE];
static BYTE Logo[500];

#define ok_string(Expression, Expected) \
    do \
    { \
        PWSTR _Text = NULL; \
        HRESULT _hr = (Expression); \
        ok_hex(_hr, S_OK); \
        ok(_Text && !wcscmp(_Text, Expected), "Got %s, expected %s\n", wine_dbgstr_w(_Text), wine_dbgstr_w(Expected)); \
        CoTaskMemFree(_Text); \
    } while (0)

static
VOID
AddManifest(
    _Inout_ PPACKAGE Package,
    _In_ PCSTR Architecture)
{
    CHAR Manifest[sizeof(ManifestFormat) + 16];

    sprintf(Manifest, ManifestFormat, Architecture);
    if (Package->Defect != DefectNoManifest)
        PackageAdd(Package, "AppxManifest.xml", "AppxManifest.xml", Manifest, strlen(Manifest), ADD_MANIFEST);
}

static
VOID
BuildPackage(
    _Out_ PPACKAGE Package,
    _In_ DEFECT Defect,
    _In_ PCSTR Architecture)
{
    PackageStart(Package, Defect);
    PackageAdd(Package, "logo.png", "logo.png", Logo, sizeof(Logo), ADD_STORED);
    PackageAdd(Package, "app.exe", "app.exe", App, sizeof(App), ADD_TARGET);
    PackageAdd(Package, "Assets/read%20me.txt", "Assets\\read me.txt", "hello", 5, 0);
    AddManifest(Package, Architecture);
    PackageFinish(Package, PackageTypes);
}

static
HRESULT
OpenPackage(
    _In_ PPACKAGE Package,
    _Outptr_ IAppxPackageReader **Reader)
{
    IStream *Stream = PackageOpen(Package);
    HRESULT hr;

    *Reader = NULL;
    hr = IAppxFactory_CreatePackageReader(Factory, Stream, Reader);
    IStream_Release(Stream);
    return hr;
}

static
HRESULT
ReadAll(
    _In_ IStream *Stream,
    _In_reads_bytes_(Size) const BYTE *Expected,
    _In_ ULONG Size)
{
    ULONG Done, Read = 1;
    BYTE Buffer[7000];
    HRESULT hr;

    for (Done = 0; Read; Done += Read)
    {
        Read = 0;
        hr = IStream_Read(Stream, Buffer, sizeof(Buffer), &Read);
        /* Whatever the outcome, no wrong byte may come out */
        if (Read > Size - Done || memcmp(Buffer, Expected + Done, Read))
            return WRONG_DATA;
        if (FAILED(hr))
            return hr;
    }
    return Done == Size ? S_OK : S_FALSE;
}

static
HRESULT
ReadPackageFile(
    _In_ PPACKAGE Package,
    _In_ PCWSTR Name,
    _In_reads_bytes_(Size) const BYTE *Expected,
    _In_ ULONG Size)
{
    IAppxPackageReader *Reader;
    IStream *Stream = NULL;
    IAppxFile *File = NULL;
    HRESULT hr;

    hr = OpenPackage(Package, &Reader);
    if (FAILED(hr))
        return hr;
    hr = IAppxPackageReader_GetPayloadFile(Reader, Name, &File);
    if (SUCCEEDED(hr))
        hr = IAppxFile_GetStream(File, &Stream);
    if (SUCCEEDED(hr))
        hr = ReadAll(Stream, Expected, Size);
    if (Stream)
        IStream_Release(Stream);
    if (File)
        IAppxFile_Release(File);
    IAppxPackageReader_Release(Reader);
    return hr;
}

static
VOID
CheckFile(
    _In_ IAppxFile *File,
    _In_ PCWSTR Name,
    _In_ PCWSTR Type,
    _In_ ULONGLONG Size,
    _In_ APPX_COMPRESSION_OPTION Compression)
{
    APPX_COMPRESSION_OPTION Option = 99;
    UINT64 FileSize = 0;

    ok_string(IAppxFile_GetName(File, &_Text), Name);
    ok_string(IAppxFile_GetContentType(File, &_Text), Type);
    ok_hex(IAppxFile_GetSize(File, &FileSize), S_OK);
    ok(FileSize == Size, "%S: got size %I64u\n", Name, FileSize);
    ok_hex(IAppxFile_GetCompressionOption(File, &Option), S_OK);
    ok_int(Option, Compression);
}

static
VOID
TestStream(
    _In_ IStream *Stream)
{
    LARGE_INTEGER Move;
    ULARGE_INTEGER Position;
    BYTE Buffer[256];
    IStream *Clone;
    STATSTG Stat;
    ULONG Read;

    ok_hex(ReadAll(Stream, App, sizeof(App)), S_OK);
    Move.QuadPart = BLOCK_SIZE - 100;
    ok_hex(IStream_Seek(Stream, Move, STREAM_SEEK_SET, &Position), S_OK);
    ok(Position.QuadPart == BLOCK_SIZE - 100, "Got %I64u\n", Position.QuadPart);
    ok_hex(IStream_Read(Stream, Buffer, sizeof(Buffer), &Read), S_OK);
    ok(Read == sizeof(Buffer) && !memcmp(Buffer, App + BLOCK_SIZE - 100, sizeof(Buffer)), "Wrong data\n");

    ok_hex(IStream_Clone(Stream, &Clone), S_OK);
    Move.QuadPart = 0;
    ok_hex(IStream_Seek(Clone, Move, STREAM_SEEK_CUR, &Position), S_OK);
    ok(Position.QuadPart == BLOCK_SIZE - 100 + sizeof(Buffer), "Got %I64u\n", Position.QuadPart);
    IStream_Release(Clone);

    Move.QuadPart = -1;
    ok_hex(IStream_Seek(Stream, Move, STREAM_SEEK_END, NULL), S_OK);
    ok_hex(IStream_Read(Stream, Buffer, sizeof(Buffer), &Read), S_FALSE);
    ok_long(Read, 1);
    ok_hex(IStream_Read(Stream, Buffer, sizeof(Buffer), &Read), S_FALSE);
    ok_long(Read, 0);
    ok_hex(IStream_Seek(Stream, Move, 9, NULL), STG_E_INVALIDFUNCTION);
    ok_hex(IStream_Write(Stream, Buffer, 1, &Read), E_NOTIMPL);
    Position.QuadPart = 5;
    ok_hex(IStream_SetSize(Stream, Position), E_NOTIMPL);
    ok_hex(IStream_Stat(Stream, &Stat, STATFLAG_NONAME), S_OK);
    ok_long(Stat.type, STGTY_STREAM);
    ok(Stat.cbSize.QuadPart == sizeof(App), "Got %I64u\n", Stat.cbSize.QuadPart);
}

static
VOID
TestFiles(
    _In_ IAppxPackageReader *Reader)
{
    static const struct
    {
        PCWSTR Name;
        PCWSTR Type;
        ULONG Size;
        APPX_COMPRESSION_OPTION Compression;
    } Files[] =
    {
        { L"app.exe", L"application/x-exe", APP_SIZE, APPX_COMPRESSION_OPTION_NORMAL },
        { L"Assets\\read me.txt", L"text/plain", 5, APPX_COMPRESSION_OPTION_NORMAL },
        { L"logo.png", L"image/png", 500, APPX_COMPRESSION_OPTION_NONE },
    };
    IAppxFilesEnumerator *Enumerator;
    IAppxFile *File;
    IStream *Stream;
    BOOL More;
    ULONG Index;

    ok_hex(IAppxPackageReader_GetPayloadFiles(Reader, NULL), E_POINTER);
    ok_hex(IAppxPackageReader_GetPayloadFiles(Reader, &Enumerator), S_OK);
    ok_hex(IAppxFilesEnumerator_GetHasCurrent(Enumerator, &More), S_OK);
    for (Index = 0; More && Index < ARRAYSIZE(Files); Index++)
    {
        winetest_push_context("File %lu", Index);
        ok_hex(IAppxFilesEnumerator_GetCurrent(Enumerator, &File), S_OK);
        CheckFile(File, Files[Index].Name, Files[Index].Type, Files[Index].Size, Files[Index].Compression);
        IAppxFile_Release(File);
        ok_hex(IAppxFilesEnumerator_MoveNext(Enumerator, &More), S_OK);
        winetest_pop_context();
    }
    ok_long(Index, ARRAYSIZE(Files));
    ok_int(More, FALSE);
    ok_hex(IAppxFilesEnumerator_GetCurrent(Enumerator, &File), E_BOUNDS);
    ok_hex(IAppxFilesEnumerator_MoveNext(Enumerator, &More), E_BOUNDS);
    IAppxFilesEnumerator_Release(Enumerator);

    ok_hex(IAppxPackageReader_GetPayloadFile(Reader, NULL, &File), E_POINTER);
    ok_hex(IAppxPackageReader_GetPayloadFile(Reader, L"none", &File), NOT_FOUND);
    ok_hex(IAppxPackageReader_GetPayloadFile(Reader, L"Assets/read me.txt", &File), NOT_FOUND);
    ok_hex(IAppxPackageReader_GetPayloadFile(Reader, L"AppxManifest.xml", &File), NOT_FOUND);
    ok_hex(IAppxPackageReader_GetPayloadFile(Reader, L"[Content_Types].xml", &File), NOT_FOUND);
    ok_hex(IAppxPackageReader_GetPayloadFile(Reader, L"APP.EXE", &File), S_OK);
    ok_hex(IAppxFile_GetStream(File, NULL), E_POINTER);
    ok_hex(IAppxFile_GetStream(File, &Stream), S_OK);
    IAppxFile_Release(File);
    TestStream(Stream);
    IStream_Release(Stream);

    ok_hex(IAppxPackageReader_GetFootprintFile(Reader, APPX_FOOTPRINT_FILE_TYPE_SIGNATURE, &File), NOT_FOUND);
    ok_hex(IAppxPackageReader_GetFootprintFile(Reader, 99, &File), E_INVALIDARG);
    ok_hex(IAppxPackageReader_GetFootprintFile(Reader, APPX_FOOTPRINT_FILE_TYPE_MANIFEST, &File), S_OK);
    ok_string(IAppxFile_GetName(File, &_Text), L"AppxManifest.xml");
    ok_string(IAppxFile_GetContentType(File, &_Text), L"application/vnd.ms-appx.manifest+xml");
    IAppxFile_Release(File);
    ok_hex(IAppxPackageReader_GetFootprintFile(Reader, APPX_FOOTPRINT_FILE_TYPE_BLOCKMAP, &File), S_OK);
    ok_string(IAppxFile_GetContentType(File, &_Text), L"application/vnd.ms-appx.blockmap+xml");
    IAppxFile_Release(File);
}

static
VOID
TestBlockMap(
    _In_ IAppxPackageReader *Reader)
{
    IAppxBlockMapBlocksEnumerator *Blocks;
    IAppxBlockMapReader *BlockMap;
    IAppxBlockMapBlock *Block;
    IAppxBlockMapFile *File;
    IAppxFile *Content;
    IStream *Stream;
    UINT32 Size = 0;
    UINT64 FileSize = 0;
    PBYTE Hash = NULL;
    BSTR Method = NULL;
    BYTE Expected[32];
    IUri *Uri;
    ULONG Count = 0;
    BOOL Value;

    ok_hex(IAppxPackageReader_GetBlockMap(Reader, &BlockMap), S_OK);
    ok_hex(IAppxBlockMapReader_GetHashMethod(BlockMap, &Uri), S_OK);
    ok_hex(IUri_GetAbsoluteUri(Uri, &Method), S_OK);
    ok(!wcscmp(Method, L"http://www.w3.org/2001/04/xmlenc#sha256"), "Got %S\n", Method);
    SysFreeString(Method);
    IUri_Release(Uri);

    ok_hex(IAppxBlockMapReader_GetFile(BlockMap, L"none", &File), NOT_FOUND);
    ok_hex(IAppxBlockMapReader_GetFile(BlockMap, L"AppxManifest.xml", &File), S_OK);
    IAppxBlockMapFile_Release(File);
    ok_hex(IAppxBlockMapReader_GetFile(BlockMap, L"logo.png", &File), S_OK);
    ok_hex(IAppxBlockMapFile_GetLocalFileHeaderSize(File, &Size), S_OK);
    ok_long(Size, 38);
    ok_hex(IAppxBlockMapFile_GetUncompressedSize(File, &FileSize), S_OK);
    ok(FileSize == sizeof(Logo), "Got %I64u\n", FileSize);
    ok_hex(IAppxBlockMapFile_GetBlocks(File, &Blocks), S_OK);
    ok_hex(IAppxBlockMapBlocksEnumerator_GetCurrent(Blocks, &Block), S_OK);
    ok_hex(IAppxBlockMapBlock_GetCompressedSize(Block, &Size), S_OK);
    ok_long(Size, sizeof(Logo));
    ok_hex(IAppxBlockMapBlock_GetHash(Block, &Size, &Hash), S_OK);
    ok_long(Size, sizeof(Expected));
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, Logo, sizeof(Logo), Expected, sizeof(Expected));
    ok(Hash && !memcmp(Hash, Expected, sizeof(Expected)), "Wrong hash\n");
    CoTaskMemFree(Hash);
    IAppxBlockMapBlock_Release(Block);
    IAppxBlockMapBlocksEnumerator_Release(Blocks);
    IAppxBlockMapFile_Release(File);

    ok_hex(IAppxBlockMapReader_GetFile(BlockMap, L"app.exe", &File), S_OK);
    ok_hex(IAppxBlockMapFile_GetBlocks(File, &Blocks), S_OK);
    for (IAppxBlockMapBlocksEnumerator_GetHasCurrent(Blocks, &Value); Value; IAppxBlockMapBlocksEnumerator_MoveNext(Blocks, &Value))
        Count++;
    ok_long(Count, 3);
    IAppxBlockMapBlocksEnumerator_Release(Blocks);
    IAppxPackageReader_GetPayloadFile(Reader, L"app.exe", &Content);
    IAppxFile_GetStream(Content, &Stream);
    ok_hex(IAppxBlockMapFile_ValidateFileHash(File, Stream, &Value), S_OK);
    ok_int(Value, TRUE);
    IStream_Release(Stream);
    IAppxFile_Release(Content);
    IAppxPackageReader_GetPayloadFile(Reader, L"logo.png", &Content);
    IAppxFile_GetStream(Content, &Stream);
    ok_hex(IAppxBlockMapFile_ValidateFileHash(File, Stream, &Value), S_OK);
    ok_int(Value, FALSE);
    IStream_Release(Stream);
    IAppxFile_Release(Content);
    IAppxBlockMapFile_Release(File);
    IAppxBlockMapReader_Release(BlockMap);
}

static
VOID
TestManifest(
    _In_ IAppxManifestReader *Manifest)
{
    IAppxManifestPackageDependenciesEnumerator *Dependencies;
    IAppxManifestDeviceCapabilitiesEnumerator *Devices;
    IAppxManifestApplicationsEnumerator *Applications;
    IAppxManifestPackageDependency *Dependency;
    IAppxManifestResourcesEnumerator *Resources;
    IAppxManifestApplication *Application;
    IAppxManifestProperties *Properties;
    APPX_PACKAGE_ARCHITECTURE Architecture;
    IAppxManifestPackageId *Id;
    APPX_CAPABILITIES Capabilities;
    PWSTR Text = (PWSTR)1;
    UINT64 Version;
    BOOL Value;

    ok_hex(IAppxManifestReader_GetPackageId(Manifest, &Id), S_OK);
    ok_string(IAppxManifestPackageId_GetName(Id, &_Text), L"Test.Package");
    ok_string(IAppxManifestPackageId_GetPublisher(Id, &_Text), L"CN=Test");
    ok_string(IAppxManifestPackageId_GetPackageFamilyName(Id, &_Text), L"Test.Package_hz258y3tkez3a");
    ok_string(IAppxManifestPackageId_GetPackageFullName(Id, &_Text), L"Test.Package_1.2.3.4_x64__hz258y3tkez3a");
    ok_hex(IAppxManifestPackageId_GetResourceId(Id, &Text), S_OK);
    ok_ptr(Text, NULL);
    ok_hex(IAppxManifestPackageId_GetArchitecture(Id, &Architecture), S_OK);
    ok_int(Architecture, APPX_PACKAGE_ARCHITECTURE_X64);
    ok_hex(IAppxManifestPackageId_GetVersion(Id, &Version), S_OK);
    ok(Version == 0x0001000200030004ULL, "Got %I64x\n", Version);
    IAppxManifestPackageId_Release(Id);

    ok_hex(IAppxManifestReader_GetProperties(Manifest, &Properties), S_OK);
    ok_string(IAppxManifestProperties_GetStringValue(Properties, L"DisplayName", &_Text), L"Test Package");
    Text = (PWSTR)1;
    ok_hex(IAppxManifestProperties_GetStringValue(Properties, L"Description", &Text), S_OK);
    ok_ptr(Text, NULL);
    ok_hex(IAppxManifestProperties_GetStringValue(Properties, L"Foo", &Text), E_INVALIDARG);
    Value = 9;
    ok_hex(IAppxManifestProperties_GetBoolValue(Properties, L"Framework", &Value), S_OK);
    ok_int(Value, FALSE);
    ok_hex(IAppxManifestProperties_GetBoolValue(Properties, L"DisplayName", &Value), E_INVALIDARG);
    IAppxManifestProperties_Release(Properties);

    ok_hex(IAppxManifestReader_GetCapabilities(Manifest, &Capabilities), S_OK);
    ok_hex(Capabilities, APPX_CAPABILITY_INTERNET_CLIENT);
    ok_hex(IAppxManifestReader_GetPrerequisite(Manifest, L"OSMinVersion", &Version), S_OK);
    ok(Version == 0x000A000000000000ULL, "Got %I64x\n", Version);
    ok_hex(IAppxManifestReader_GetPrerequisite(Manifest, L"Foo", &Version), E_INVALIDARG);

    ok_hex(IAppxManifestReader_GetPackageDependencies(Manifest, &Dependencies), S_OK);
    ok_hex(IAppxManifestPackageDependenciesEnumerator_GetCurrent(Dependencies, &Dependency), S_OK);
    ok_string(IAppxManifestPackageDependency_GetName(Dependency, &_Text), L"Microsoft.VCLibs.140.00");
    ok_hex(IAppxManifestPackageDependency_GetMinVersion(Dependency, &Version), S_OK);
    ok(Version == 0x000E000000010002ULL, "Got %I64x\n", Version);
    IAppxManifestPackageDependency_Release(Dependency);
    IAppxManifestPackageDependenciesEnumerator_Release(Dependencies);

    ok_hex(IAppxManifestReader_GetResources(Manifest, &Resources), S_OK);
    ok_string(IAppxManifestResourcesEnumerator_GetCurrent(Resources, &_Text), L"en-us");
    ok_hex(IAppxManifestResourcesEnumerator_MoveNext(Resources, &Value), S_OK);
    ok_string(IAppxManifestResourcesEnumerator_GetCurrent(Resources, &_Text), L"fr-fr");
    IAppxManifestResourcesEnumerator_Release(Resources);
    ok_hex(IAppxManifestReader_GetDeviceCapabilities(Manifest, &Devices), S_OK);
    ok_string(IAppxManifestDeviceCapabilitiesEnumerator_GetCurrent(Devices, &_Text), L"microphone");
    IAppxManifestDeviceCapabilitiesEnumerator_Release(Devices);

    ok_hex(IAppxManifestReader_GetApplications(Manifest, &Applications), S_OK);
    ok_hex(IAppxManifestApplicationsEnumerator_GetCurrent(Applications, &Application), S_OK);
    ok_string(IAppxManifestApplication_GetAppUserModelId(Application, &_Text), L"Test.Package_hz258y3tkez3a!App");
    ok_string(IAppxManifestApplication_GetStringValue(Application, L"Executable", &_Text), L"app.exe");
    ok_string(IAppxManifestApplication_GetStringValue(Application, L"DisplayName", &_Text), L"Test App");
    ok_string(IAppxManifestApplication_GetStringValue(Application, L"Square44x44Logo", &_Text), L"small.png");
    ok_string(IAppxManifestApplication_GetStringValue(Application, L"SmallLogo", &_Text), L"small.png");
    ok_string(IAppxManifestApplication_GetStringValue(Application, L"ForegroundText", &_Text), L"light");
    Text = (PWSTR)1;
    ok_hex(IAppxManifestApplication_GetStringValue(Application, L"StartPage", &Text), S_OK);
    ok_ptr(Text, NULL);
    ok_hex(IAppxManifestApplication_GetStringValue(Application, L"Foo", &Text), E_INVALIDARG);
    IAppxManifestApplication_Release(Application);
    IAppxManifestApplicationsEnumerator_Release(Applications);
}

static
VOID
TestPackage(VOID)
{
    IAppxBlockMapReader *BlockMap;
    IAppxManifestReader *Manifest;
    IAppxPackageReader *Reader;
    IStream *Stream;
    PACKAGE Package;

    BuildPackage(&Package, DefectNone, "x64");
    Stream = PackageOpen(&Package);
    ok_hex(IAppxFactory_CreatePackageReader(Factory, NULL, &Reader), E_POINTER);
    ok_hex(IAppxFactory_CreatePackageReader(Factory, Stream, NULL), E_POINTER);
    IStream_Release(Stream);
    ok_hex(OpenPackage(&Package, &Reader), S_OK);
    if (Reader)
    {
        TestFiles(Reader);
        TestBlockMap(Reader);
        ok_hex(IAppxPackageReader_GetManifest(Reader, &Manifest), S_OK);
        TestManifest(Manifest);
        ok_hex(IAppxManifestReader_GetStream(Manifest, &Stream), S_OK);
        IAppxManifestReader_Release(Manifest);
        ok_hex(IAppxFactory_CreateManifestReader(Factory, Stream, &Manifest), S_OK);
        IStream_Release(Stream);
        TestManifest(Manifest);
        IAppxManifestReader_Release(Manifest);
        ok_hex(IAppxPackageReader_GetBlockMap(Reader, &BlockMap), S_OK);
        ok_hex(IAppxBlockMapReader_GetStream(BlockMap, &Stream), S_OK);
        IAppxBlockMapReader_Release(BlockMap);
        ok_hex(IAppxFactory_CreateBlockMapReader(Factory, Stream, &BlockMap), S_OK);
        IAppxBlockMapReader_Release(BlockMap);
        ok_hex(IAppxFactory_CreateManifestReader(Factory, Stream, &Manifest), APPX_E_INVALID_MANIFEST);
        IStream_Release(Stream);
        IAppxPackageReader_Release(Reader);
    }
    PackageFree(&Package);

    PackageStart(&Package, DefectNone);
    Package.Zip32 = TRUE;
    PackageAdd(&Package, "app.exe", "app.exe", App, sizeof(App), 0);
    AddManifest(&Package, "x64");
    PackageFinish(&Package, PackageTypes);
    ok_hex(ReadPackageFile(&Package, L"app.exe", App, sizeof(App)), S_OK);
    Append(&Package.Output, "x", 1);
    ok_hex(ReadPackageFile(&Package, L"app.exe", App, sizeof(App)), S_OK);
    PackageFree(&Package);
}

static
VOID
TestDefects(VOID)
{
    static const struct
    {
        DEFECT Defect;
        PCSTR Text;
        HRESULT Result;
    } Tests[] =
    {
        { DefectHash, "wrong hash", APPX_E_BLOCK_HASH_INVALID },
        { DefectData, "damaged data" },
        { DefectBlockSize, "wrong size of a block", APPX_E_INVALID_BLOCKMAP },
        { DefectMapSize, "wrong size in the block map", APPX_E_INVALID_BLOCKMAP },
        { DefectMapSizeHuge, "enormous size in the block map", APPX_E_INVALID_BLOCKMAP },
        { DefectFewBlocks, "missing block", APPX_E_INVALID_BLOCKMAP },
        { DefectNotMapped, "file out of the block map", APPX_E_INVALID_BLOCKMAP },
        { DefectNotStored, "file only in the block map", APPX_E_INVALID_BLOCKMAP },
        { DefectMapCrc, "wrong checksum of the block map" },
        { DefectBlockMapText, "cut block map", APPX_E_INVALID_BLOCKMAP },
        { DefectNoBlockMap, "no block map", APPX_E_MISSING_REQUIRED_FILE },
        { DefectNoContentTypes, "no content types" },
        { DefectNoManifest, "no manifest", APPX_E_INVALID_BLOCKMAP },
        { DefectManifestOnlyMapped, "manifest only in the block map", APPX_E_MISSING_REQUIRED_FILE },
        { DefectEncrypted, "encrypted file" },
        { DefectMethod, "unknown compression" },
        { DefectLocalName, "another name in front of the data" },
        { DefectSize, "wrong size" },
        { DefectPackedSize, "wrong compressed size" },
        { DefectHeaderOffset, "file out of the package" },
        { DefectHeaderOffset64, "file at the end of the address space" },
        { DefectDuplicate, "file listed twice" },
        { DefectDirectoryOffset, "directory out of the package" },
        { DefectDirectorySize, "enormous directory" },
        { DefectDirectoryCount, "wrong number of files" },
        { DefectEndOffset, "ZIP64 record out of the package" },
        { DefectTruncated, "cut package" },
    };
    PACKAGE Package;
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        BuildPackage(&Package, Tests[Index].Defect, "x64");
        hr = ReadPackageFile(&Package, L"app.exe", App, sizeof(App));
        if (Tests[Index].Result)
            ok(hr == Tests[Index].Result, "%s: got 0x%lx\n", Tests[Index].Text, hr);
        else
            ok(FAILED(hr) && hr != WRONG_DATA, "%s: got 0x%lx\n", Tests[Index].Text, hr);
        PackageFree(&Package);
    }
}

static
VOID
TestNames(VOID)
{
    static const struct
    {
        PCSTR Name;
        PCSTR MapName;
        PCWSTR Result;
    } Tests[] =
    {
        { "a/b%20c/d%25.txt", "a\\b c\\d%.txt", L"a\\b c\\d%.txt" },
        { "%5Ba%5D.txt", "[a].txt", L"[a].txt" },
        { "%C3%A9.txt", "\xC3\xA9.txt", L"\x00E9.txt" },
        { "../a.txt", "..\\a.txt" },
        { "a/../../b.txt", "a\\..\\..\\b.txt" },
        { "./a.txt", ".\\a.txt" },
        { "/a.txt", "\\a.txt" },
        { "//a/b/c.txt", "\\\\a\\b\\c.txt" },
        { "C:/a.txt", "C:\\a.txt" },
        { "a.txt:b.txt", "a.txt:b.txt" },
        { "..\\a.txt", "..\\a.txt" },
        { "a\\b.txt", "a\\b.txt" },
        { "%2e%2e/a.txt", "..\\a.txt" },
        { "a%2Fb.txt", "a\\b.txt" },
        { "a%5Cb.txt", "a\\b.txt" },
        { "a%00.txt", "a" },
        { "a%zz.txt", "a%zz.txt" },
        { "a//b.txt", "a\\\\b.txt" },
        { "con.txt", "con.txt" },
        { "a/NUL.txt", "a\\NUL.txt" },
        { "a.txt.", "a.txt." },
        { "a.txt%20", "a.txt " },
        { "a*.txt", "a*.txt" },
        { "\xC3\xA9.txt", "\xC3\xA9.txt" },
        { "a b.txt", "a b.txt" },
        { "b.txt", NULL },
        { "con.txt", NULL },
        { "a*.txt", NULL },
        { "../a.txt", NULL, L"logo.png" },
        { "a//b.txt", NULL, L"logo.png" },
        { "a%5Cb.txt", NULL, L"logo.png" },
        { "folder/", NULL, L"logo.png" },
    };
    PACKAGE Package;
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        PackageStart(&Package, DefectNone);
        PackageAdd(&Package, "logo.png", "logo.png", Logo, sizeof(Logo), ADD_STORED);
        PackageAdd(&Package, Tests[Index].Name, Tests[Index].MapName, "hello", 5, Tests[Index].MapName ? 0 : ADD_STORED);
        AddManifest(&Package, "x64");
        PackageFinish(&Package, PackageTypes);
        if (Tests[Index].MapName && Tests[Index].Result)
            hr = ReadPackageFile(&Package, Tests[Index].Result, (const BYTE *)"hello", 5);
        else
            hr = ReadPackageFile(&Package, L"logo.png", Logo, sizeof(Logo));
        ok(hr == (Tests[Index].Result ? S_OK : APPX_E_INVALID_BLOCKMAP), "%s: got 0x%lx\n", Tests[Index].Name, hr);
        PackageFree(&Package);
    }
}

static
VOID
TestContentTypes(VOID)
{
    static const struct
    {
        PCSTR Text;
        PCWSTR Type;
    } Tests[] =
    {
        { "<Override PartName=\"/LOGO.PNG\" ContentType=\"a/b\"/>", L"a/b" },
        { "<Override PartName=\"/none.png\" ContentType=\"a/b\"/>", L"image/png" },
        { "<Default Extension=\"PNG\" ContentType=\"a/b\"/>" },
        { "<Default Extension=\"\" ContentType=\"a/b\"/>" },
        { "<Default Extension=\"foo\" ContentType=\"\"/>" },
        { "<Override PartName=\"/a.png\" ContentType=\"a/b\"/><Override PartName=\"/A.png\" ContentType=\"a/b\"/>" },
        { "<Override PartName=\"logo.png\" ContentType=\"a/b\"/>" },
        { "<Override PartName=\"/../logo.png\" ContentType=\"a/b\"/>" },
    };
    IAppxPackageReader *Reader;
    CHAR Types[1024];
    PACKAGE Package;
    IAppxFile *File;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        winetest_push_context("Types %lu", Index);
        PackageStart(&Package, DefectNone);
        PackageAdd(&Package, "logo.png", "logo.png", Logo, sizeof(Logo), ADD_STORED);
        AddManifest(&Package, "x64");
        sprintf(Types, "%s%s", PackageTypes, Tests[Index].Text);
        PackageFinish(&Package, Types);
        ok(SUCCEEDED(OpenPackage(&Package, &Reader)) == (Tests[Index].Type != NULL), "Wrong result\n");
        if (Reader && Tests[Index].Type)
        {
            ok_hex(IAppxPackageReader_GetPayloadFile(Reader, L"logo.png", &File), S_OK);
            ok_string(IAppxFile_GetContentType(File, &_Text), Tests[Index].Type);
            IAppxFile_Release(File);
        }
        if (Reader)
            IAppxPackageReader_Release(Reader);
        PackageFree(&Package);
        winetest_pop_context();
    }
}

static
VOID
TestManifestText(VOID)
{
    static const struct
    {
        PCSTR Before;
        PCSTR Text;
        BOOL Valid;
    } Tests[] =
    {
        { " Publisher=", " ResourceId=\"split.scale-100\"", TRUE },
        { " Publisher=", " ResourceId=\"\"" },
        { " Publisher=", " ResourceId=\"..\"" },
        { " Publisher=", " ResourceId=\"\\..\\..\\x\"" },
        { " Publisher=", " ResourceId=\"a/b\"" },
        { " Publisher=", " ResourceId=\"abcdefghijklmnopqrstuvwxyz01234\"" },
        { " Package</DisplayName>", "<!-- text -->", TRUE },
        { "<Logo>", "<DisplayName>Again</DisplayName>" },
        { "<Logo>", "<Framework>false</Framework><Framework>true</Framework>" },
    };
    CHAR Manifest[sizeof(ManifestFormat) + 256], Text[sizeof(ManifestFormat) + 16];
    IAppxManifestReader *Reader;
    LARGE_INTEGER Start = { 0 };
    IStream *Stream;
    ULONG Index;
    PSTR Place;
    HRESULT hr;

    sprintf(Text, ManifestFormat, "x64");
    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        Place = strstr(Text, Tests[Index].Before);
        ok(Place != NULL, "No %s\n", Tests[Index].Before);
        if (!Place)
            continue;
        sprintf(Manifest, "%.*s%s%s", (int)(Place - Text), Text, Tests[Index].Text, Place);
        CreateStreamOnHGlobal(NULL, TRUE, &Stream);
        IStream_Write(Stream, Manifest, (ULONG)strlen(Manifest), NULL);
        IStream_Seek(Stream, Start, STREAM_SEEK_SET, NULL);
        Reader = NULL;
        hr = IAppxFactory_CreateManifestReader(Factory, Stream, &Reader);
        ok(hr == (Tests[Index].Valid ? S_OK : APPX_E_INVALID_MANIFEST), "%s: got 0x%lx\n", Tests[Index].Text, hr);
        if (Reader)
            IAppxManifestReader_Release(Reader);
        IStream_Release(Stream);
    }
}

static
VOID
BuildBundle(
    _Out_ PPACKAGE Bundle,
    _In_ PPACKAGE First,
    _In_ PCSTR Architecture,
    _In_ LONG OffsetError,
    _In_ LONG SizeError,
    _In_ ULONGLONG Gap)
{
    ULONGLONG Offset, SecondOffset;
    CHAR Manifest[2048];
    PACKAGE Second;

    PackageStart(Bundle, DefectNone);
    Offset = PackageAdd(Bundle, "first.msix", NULL, First->Output.Data, First->Output.Size, ADD_STORED);
    if (Gap)
        PackageAdd(Bundle, "gap.msix", NULL, NULL, Gap, ADD_STORED);
    BuildPackage(&Second, DefectNone, "x86");
    SecondOffset = PackageAdd(Bundle, "second.msix", NULL, Second.Output.Data, Second.Output.Size, ADD_STORED);
    sprintf(Manifest, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Bundle xmlns=\"http://schemas.microsoft.com/appx/2013/bundle\" SchemaVersion=\"3.0\">"
            "<Identity Name=\"Test.Package\" Publisher=\"CN=Test\" Version=\"2026.1.2.3\"/><Packages>"
            "<Package Type=\"application\" Version=\"1.2.3.4\" Architecture=\"%s\" FileName=\"first.msix\" Offset=\"%I64u\" Size=\"%lu\">"
            "<Resources><Resource Language=\"en-us\"/><Resource Language=\"fr-fr\"/></Resources></Package>"
            "<Package Type=\"application\" Version=\"1.2.3.4\" Architecture=\"x86\" FileName=\"second.msix\" Offset=\"%I64u\" Size=\"%lu\">"
            "<Resources><Resource Language=\"en-us\"/><Resource Language=\"fr-fr\"/></Resources></Package></Packages></Bundle>",
            Architecture, Offset + OffsetError, First->Output.Size + SizeError, SecondOffset, Second.Output.Size);
    PackageAdd(Bundle, "AppxMetadata/AppxBundleManifest.xml", "AppxMetadata\\AppxBundleManifest.xml", Manifest, strlen(Manifest), 0);
    PackageFinish(Bundle, BundleTypes);
    PackageFree(&Second);
}

static
HRESULT
OpenBundled(
    _In_ PPACKAGE Bundle,
    _In_ PCWSTR Name,
    _Outptr_ IAppxPackageReader **Package)
{
    IStream *Stream = PackageOpen(Bundle), *Content = NULL;
    IAppxBundleReader *Reader;
    IAppxFile *File = NULL;
    HRESULT hr;

    *Package = NULL;
    hr = IAppxBundleFactory_CreateBundleReader(BundleFactory, Stream, &Reader);
    IStream_Release(Stream);
    if (FAILED(hr))
        return hr;
    hr = IAppxBundleReader_GetPayloadPackage(Reader, Name, &File);
    if (SUCCEEDED(hr))
        hr = IAppxFile_GetStream(File, &Content);
    if (SUCCEEDED(hr))
        hr = IAppxFactory_CreatePackageReader(Factory, Content, Package);
    if (Content)
        IStream_Release(Content);
    if (File)
        IAppxFile_Release(File);
    IAppxBundleReader_Release(Reader);
    return hr;
}

static
VOID
TestBundleManifest(
    _In_ IAppxBundleManifestReader *Manifest,
    _In_ ULONG FirstSize)
{
    IAppxBundleManifestPackageInfoEnumerator *Items;
    IAppxManifestQualifiedResourcesEnumerator *Resources;
    IAppxManifestQualifiedResource *Resource;
    APPX_BUNDLE_PAYLOAD_PACKAGE_TYPE Type;
    IAppxBundleManifestPackageInfo *Item;
    IAppxManifestPackageId *Id;
    UINT64 Value;
    BOOL More;

    ok_hex(IAppxBundleManifestReader_GetPackageId(Manifest, &Id), S_OK);
    ok_string(IAppxManifestPackageId_GetPackageFullName(Id, &_Text), L"Test.Package_2026.1.2.3_neutral_~_hz258y3tkez3a");
    IAppxManifestPackageId_Release(Id);
    ok_hex(IAppxBundleManifestReader_GetPackageInfoItems(Manifest, &Items), S_OK);
    ok_hex(IAppxBundleManifestPackageInfoEnumerator_GetCurrent(Items, &Item), S_OK);
    ok_hex(IAppxBundleManifestPackageInfo_GetPackageType(Item, &Type), S_OK);
    ok_int(Type, APPX_BUNDLE_PAYLOAD_PACKAGE_TYPE_APPLICATION);
    ok_string(IAppxBundleManifestPackageInfo_GetFileName(Item, &_Text), L"first.msix");
    ok_hex(IAppxBundleManifestPackageInfo_GetOffset(Item, &Value), S_OK);
    ok(Value == 40, "Got %I64u\n", Value);
    ok_hex(IAppxBundleManifestPackageInfo_GetSize(Item, &Value), S_OK);
    ok(Value == FirstSize, "Got %I64u\n", Value);
    ok_hex(IAppxBundleManifestPackageInfo_GetPackageId(Item, &Id), S_OK);
    ok_string(IAppxManifestPackageId_GetPackageFullName(Id, &_Text), L"Test.Package_1.2.3.4_x64__hz258y3tkez3a");
    IAppxManifestPackageId_Release(Id);
    ok_hex(IAppxBundleManifestPackageInfo_GetResources(Item, &Resources), S_OK);
    ok_hex(IAppxManifestQualifiedResourcesEnumerator_GetCurrent(Resources, &Resource), S_OK);
    ok_string(IAppxManifestQualifiedResource_GetLanguage(Resource, &_Text), L"en-us");
    IAppxManifestQualifiedResource_Release(Resource);
    IAppxManifestQualifiedResourcesEnumerator_Release(Resources);
    IAppxBundleManifestPackageInfo_Release(Item);
    ok_hex(IAppxBundleManifestPackageInfoEnumerator_MoveNext(Items, &More), S_OK);
    ok_int(More, TRUE);
    ok_hex(IAppxBundleManifestPackageInfoEnumerator_MoveNext(Items, &More), S_OK);
    ok_int(More, FALSE);
    IAppxBundleManifestPackageInfoEnumerator_Release(Items);
}

static
VOID
TestBundle(VOID)
{
    IAppxBundleManifestReader *Manifest;
    IAppxFilesEnumerator *Packages;
    IAppxPackageReader *Package;
    IAppxBundleReader *Reader = NULL;
    IAppxFile *File;
    PACKAGE First, Bundle;
    IStream *Stream;
    HRESULT hr;

    BuildPackage(&First, DefectNone, "x64");
    BuildBundle(&Bundle, &First, "x64", 0, 0, 0);
    Stream = PackageOpen(&Bundle);
    ok_hex(IAppxBundleFactory_CreateBundleReader(BundleFactory, NULL, &Reader), E_POINTER);
    ok_hex(IAppxBundleFactory_CreateBundleReader(BundleFactory, Stream, &Reader), S_OK);
    ok_hex(IAppxFactory_CreatePackageReader(Factory, Stream, &Package), APPX_E_MISSING_REQUIRED_FILE);
    IStream_Release(Stream);
    if (Reader)
    {
        ok_hex(IAppxBundleReader_GetManifest(Reader, &Manifest), S_OK);
        TestBundleManifest(Manifest, First.Output.Size);
        ok_hex(IAppxBundleManifestReader_GetStream(Manifest, &Stream), S_OK);
        IAppxBundleManifestReader_Release(Manifest);
        ok_hex(IAppxBundleFactory_CreateBundleManifestReader(BundleFactory, Stream, &Manifest), S_OK);
        IStream_Release(Stream);
        TestBundleManifest(Manifest, First.Output.Size);
        IAppxBundleManifestReader_Release(Manifest);
        ok_hex(IAppxBundleReader_GetPayloadPackages(Reader, &Packages), S_OK);
        ok_hex(IAppxFilesEnumerator_GetCurrent(Packages, &File), S_OK);
        CheckFile(File, L"first.msix", L"application/vnd.ms-appx", First.Output.Size, APPX_COMPRESSION_OPTION_NONE);
        IAppxFile_Release(File);
        IAppxFilesEnumerator_Release(Packages);
        ok_hex(IAppxBundleReader_GetPayloadPackage(Reader, L"none.msix", &File), NOT_FOUND);
        ok_hex(IAppxBundleReader_GetFootprintFile(Reader, APPX_BUNDLE_FOOTPRINT_FILE_TYPE_SIGNATURE, &File), NOT_FOUND);
        ok_hex(IAppxBundleReader_GetFootprintFile(Reader, 3, &File), E_INVALIDARG);
        IAppxBundleReader_Release(Reader);
        ok_hex(OpenBundled(&Bundle, L"first.msix", &Package), S_OK);
        if (Package)
        {
            TestFiles(Package);
            IAppxPackageReader_Release(Package);
        }
    }
    PackageFree(&Bundle);

    BuildBundle(&Bundle, &First, "arm64", 0, 0, 0);
    hr = OpenBundled(&Bundle, L"first.msix", &Package);
    ok(hr == APPX_E_INVALID_MANIFEST, "Package for another processor: got 0x%lx\n", hr);
    PackageFree(&Bundle);
    BuildBundle(&Bundle, &First, "x86", 0, 0, 0);
    hr = OpenBundled(&Bundle, L"second.msix", &Package);
    ok(hr == APPX_E_INVALID_MANIFEST, "Two packages for one processor: got 0x%lx\n", hr);
    PackageFree(&Bundle);
    BuildBundle(&Bundle, &First, "x64", 0, -1, 0);
    hr = OpenBundled(&Bundle, L"first.msix", &Package);
    ok(hr == APPX_E_INVALID_MANIFEST, "Wrong size: got 0x%lx\n", hr);
    PackageFree(&Bundle);
    BuildBundle(&Bundle, &First, "x64", 1, 0, 0);
    hr = OpenBundled(&Bundle, L"first.msix", &Package);
    ok(FAILED(hr), "Wrong offset: got 0x%lx\n", hr);
    PackageFree(&Bundle);
    PackageFree(&First);
}

static
VOID
TestHuge(VOID)
{
    IAppxPackageReader *Reader = NULL;
    PACKAGE First, Bundle;
    LARGE_INTEGER Move;
    IStream *Stream;
    IAppxFile *File;
    BYTE Buffer[100];
    ULONG Read = 0;

    PackageStart(&First, DefectNone);
    PackageAdd(&First, "huge.txt", "huge.txt", NULL, HUGE_SIZE, ADD_STORED);
    PackageAdd(&First, "app.exe", "app.exe", App, sizeof(App), 0);
    AddManifest(&First, "x64");
    PackageFinish(&First, PackageTypes);
    ok_hex(OpenPackage(&First, &Reader), S_OK);
    if (Reader)
    {
        ok_hex(IAppxPackageReader_GetPayloadFile(Reader, L"app.exe", &File), S_OK);
        ok_hex(IAppxFile_GetStream(File, &Stream), S_OK);
        ok_hex(ReadAll(Stream, App, sizeof(App)), S_OK);
        IStream_Release(Stream);
        IAppxFile_Release(File);
        ok_hex(IAppxPackageReader_GetPayloadFile(Reader, L"huge.txt", &File), S_OK);
        CheckFile(File, L"huge.txt", L"text/plain", HUGE_SIZE, APPX_COMPRESSION_OPTION_NONE);
        ok_hex(IAppxFile_GetStream(File, &Stream), S_OK);
        Move.QuadPart = HUGE_SIZE - 50;
        ok_hex(IStream_Seek(Stream, Move, STREAM_SEEK_SET, NULL), S_OK);
        FillMemory(Buffer, sizeof(Buffer), 0xCC);
        ok_hex(IStream_Read(Stream, Buffer, sizeof(Buffer), &Read), S_FALSE);
        ok_long(Read, 50);
        ok(!Buffer[0] && !Buffer[49] && Buffer[50] == 0xCC, "Wrong data\n");
        IStream_Release(Stream);
        IAppxFile_Release(File);
        IAppxPackageReader_Release(Reader);
    }
    PackageFree(&First);

    BuildPackage(&First, DefectNone, "x64");
    BuildBundle(&Bundle, &First, "x64", 0, 0, HUGE_SIZE);
    ok_hex(OpenBundled(&Bundle, L"second.msix", &Reader), S_OK);
    if (Reader)
    {
        TestFiles(Reader);
        IAppxPackageReader_Release(Reader);
    }
    PackageFree(&Bundle);
    PackageFree(&First);
}

/* A stream that outlives the package, its factory and, without a count of its own, the DLL */
static
IStream *
OpenLastStream(
    _In_ PPACKAGE Package)
{
    IAppxPackageReader *Reader;
    IStream *Stream = NULL;
    IAppxFile *File;

    ok_hex(OpenPackage(Package, &Reader), S_OK);
    if (!Reader)
        return NULL;
    ok_hex(IAppxPackageReader_GetPayloadFile(Reader, L"app.exe", &File), S_OK);
    ok_hex(IAppxFile_GetStream(File, &Stream), S_OK);
    IAppxFile_Release(File);
    IAppxPackageReader_Release(Reader);
    return Stream;
}

START_TEST(appxpackaging)
{
    IUnknown *Unknown;
    IStream *Stream;
    PACKAGE Package;
    ULONG Index, Value = 1;
    HRESULT hr;

    for (Index = 0; Index < sizeof(App); Index++)
    {
        Value = Value * 1103515245 + 12345;
        App[Index] = (BYTE)(Value >> 16 & 63);
    }
    memcpy(Logo, App + 1000, sizeof(Logo));

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_AppxFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IAppxFactory, (PVOID *)&Factory);
    ok_hex(hr, S_OK);
    hr = CoCreateInstance(&CLSID_AppxBundleFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IAppxBundleFactory, (PVOID *)&BundleFactory);
    ok_hex(hr, S_OK);
    if (Factory && BundleFactory)
    {
        ok_hex(IAppxFactory_QueryInterface(Factory, &IID_IAppxBundleFactory, (PVOID *)&Unknown), S_OK);
        IUnknown_Release(Unknown);
        TestPackage();
        TestDefects();
        TestNames();
        TestContentTypes();
        TestManifestText();
        TestBundle();
        TestHuge();
        BuildPackage(&Package, DefectNone, "x64");
        Stream = OpenLastStream(&Package);
        IAppxBundleFactory_Release(BundleFactory);
        IAppxFactory_Release(Factory);
        CoFreeUnusedLibrariesEx(0, 0);
        CoFreeUnusedLibrariesEx(0, 0);
        if (Stream)
        {
            ok_hex(ReadAll(Stream, App, sizeof(App)), S_OK);
            IStream_Release(Stream);
        }
        PackageFree(&Package);
    }
    CoUninitialize();
}
