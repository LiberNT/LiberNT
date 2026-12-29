/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reads the files of application packages and bundles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define APPX_BLOCK_SIZE 0x10000
#define APPX_HASH_MAX 64

#define APPX_FILE_MANIFEST L"AppxManifest.xml"
#define APPX_FILE_BUNDLE_MANIFEST L"AppxMetadata\\AppxBundleManifest.xml"
#define APPX_FILE_BLOCK_MAP L"AppxBlockMap.xml"
#define APPX_FILE_SIGNATURE L"AppxSignature.p7x"
#define APPX_FILE_CODE_INTEGRITY L"AppxMetadata\\CodeIntegrity.cat"

typedef struct _APPX_BLOCK
{
    /* Where the block starts in the stored data of the file */
    ULONGLONG Offset;
    /* Size in the package, 0 when the block map gives none because the file is not compressed */
    ULONG CompressedSize;
    BYTE Hash[APPX_HASH_MAX];
} APPX_BLOCK, *PAPPX_BLOCK;

typedef struct _APPX_BLOCK_MAP_FILE
{
    PCWSTR Name;
    ULONGLONG Size;
    ULONG HeaderSize;
    ULONG BlockCount;
    const APPX_BLOCK *Blocks;
} APPX_BLOCK_MAP_FILE, *PAPPX_BLOCK_MAP_FILE;

typedef struct _APPX_BLOCK_MAP
{
    PCWSTR HashMethod;
    ULONG HashSize;
    ULONG FileCount;
    const APPX_BLOCK_MAP_FILE *Files;
} APPX_BLOCK_MAP, *PAPPX_BLOCK_MAP;

typedef struct _APPX_IDENTITY
{
    PCWSTR Name;
    PCWSTR Publisher;
    ULONGLONG Version;
    /* As the manifest writes it: x86, x64, arm, arm64, x86a64 or neutral */
    PCWSTR Architecture;
    /* NULL when there is none */
    PCWSTR ResourceId;
} APPX_IDENTITY, *PAPPX_IDENTITY;

typedef struct _APPX_DEPENDENCY
{
    PCWSTR Name;
    PCWSTR Publisher;
    ULONGLONG MinVersion;
} APPX_DEPENDENCY, *PAPPX_DEPENDENCY;

typedef enum _APPX_APPLICATION_VALUE
{
    AppxApplicationId,
    AppxApplicationExecutable,
    AppxApplicationEntryPoint,
    AppxApplicationStartPage,
    AppxApplicationDisplayName,
    AppxApplicationDescription,
    AppxApplicationBackgroundColor,
    AppxApplicationForegroundText,
    AppxApplicationAppListEntry,
    AppxApplicationVisualGroup,
    AppxApplicationSquare150x150Logo,
    AppxApplicationSquare44x44Logo,
    AppxApplicationShortName,
    AppxApplicationWide310x150Logo,
    AppxApplicationSquare70x70Logo,
    AppxApplicationSquare71x71Logo,
    AppxApplicationSquare310x310Logo,
    AppxApplicationDefaultSize,
    AppxApplicationLockScreenLogo,
    AppxApplicationLockScreenNotification,
    AppxApplicationMinWidth,
    AppxApplicationValueMax
} APPX_APPLICATION_VALUE;

typedef struct _APPX_APPLICATION
{
    PCWSTR Values[AppxApplicationValueMax];
} APPX_APPLICATION, *PAPPX_APPLICATION;

typedef struct _APPX_MANIFEST
{
    APPX_IDENTITY Identity;
    PCWSTR DisplayName;
    PCWSTR PublisherDisplayName;
    PCWSTR Logo;
    PCWSTR Description;
    BOOL Framework;
    BOOL ResourcePackage;
    ULONGLONG MinVersion;
    ULONGLONG MaxVersionTested;
    /* Flags of APPX_CAPABILITIES */
    ULONG Capabilities;
    ULONG LanguageCount;
    const PCWSTR *Languages;
    ULONG DependencyCount;
    const APPX_DEPENDENCY *Dependencies;
    ULONG DeviceCapabilityCount;
    const PCWSTR *DeviceCapabilities;
    ULONG ApplicationCount;
    const APPX_APPLICATION *Applications;
} APPX_MANIFEST, *PAPPX_MANIFEST;

typedef struct _APPX_BUNDLE_RESOURCE
{
    PCWSTR Language;
    ULONG Scale;
    ULONG FeatureLevel;
} APPX_BUNDLE_RESOURCE, *PAPPX_BUNDLE_RESOURCE;

typedef struct _APPX_BUNDLE_PACKAGE
{
    APPX_IDENTITY Identity;
    BOOL Resource;
    PCWSTR FileName;
    ULONGLONG Offset;
    ULONGLONG Size;
    ULONG ResourceCount;
    const APPX_BUNDLE_RESOURCE *Resources;
} APPX_BUNDLE_PACKAGE, *PAPPX_BUNDLE_PACKAGE;

typedef struct _APPX_BUNDLE_MANIFEST
{
    APPX_IDENTITY Identity;
    ULONG PackageCount;
    const APPX_BUNDLE_PACKAGE *Packages;
} APPX_BUNDLE_MANIFEST, *PAPPX_BUNDLE_MANIFEST;

typedef struct _APPX_PACKAGE_FILE
{
    /* Relative path with backslashes; no part of it can leave the folder it is extracted to */
    PCWSTR Name;
    PCWSTR ContentType;
    ULONGLONG Size;
    ULONGLONG CompressedSize;
    BOOL Compressed;
    /* NULL for a file the block map does not cover: only its CRC is checked, or nothing for a package in a bundle */
    const APPX_BLOCK_MAP_FILE *Map;
    /* NULL unless the file is a package that the manifest of the bundle lists */
    const APPX_BUNDLE_PACKAGE *Bundled;
} APPX_PACKAGE_FILE, *PAPPX_PACKAGE_FILE;

/* Positions in the package as it is stored, for whoever verifies the signature */
typedef struct _APPX_PACKAGE_LAYOUT
{
    /* 0 and 0 when the package has no signature */
    ULONGLONG SignatureOffset;
    ULONGLONG SignatureSize;
    ULONGLONG DirectoryOffset;
    ULONGLONG DirectorySize;
    ULONGLONG PackageSize;
} APPX_PACKAGE_LAYOUT, *PAPPX_PACKAGE_LAYOUT;

typedef struct _APPX_PACKAGE *PAPPX_PACKAGE;

/* Opening a package checks its structure, never its signature */
HRESULT AppxPackageOpenStream(_In_ IStream *Stream, _In_ BOOL Bundle, _Outptr_ PAPPX_PACKAGE *Package);
/* A synchronous handle, opened without write sharing, that stays open for as long as the package */
HRESULT AppxPackageOpenHandle(_In_ HANDLE File, _In_ BOOL Bundle, _Outptr_ PAPPX_PACKAGE *Package);
/* Refuses a package that is not the one the manifest of the bundle announces */
HRESULT AppxPackageOpenNested(_In_ PAPPX_PACKAGE Bundle, _In_ const APPX_PACKAGE_FILE *File, _Outptr_ PAPPX_PACKAGE *Package);
VOID AppxPackageReference(_In_ PAPPX_PACKAGE Package);
VOID AppxPackageRelease(_In_opt_ PAPPX_PACKAGE Package);

/* The files are sorted by name; names compare without case */
ULONG AppxPackageCountFiles(_In_ PAPPX_PACKAGE Package);
const APPX_PACKAGE_FILE *AppxPackageGetFile(_In_ PAPPX_PACKAGE Package, _In_ ULONG Index);
const APPX_PACKAGE_FILE *AppxPackageFindFile(_In_ PAPPX_PACKAGE Package, _In_ PCWSTR Name);
const APPX_BLOCK_MAP *AppxPackageGetBlockMap(_In_ PAPPX_PACKAGE Package);
/* NULL for a bundle */
const APPX_MANIFEST *AppxPackageGetManifest(_In_ PAPPX_PACKAGE Package);
/* NULL for a package */
const APPX_BUNDLE_MANIFEST *AppxPackageGetBundleManifest(_In_ PAPPX_PACKAGE Package);
VOID AppxPackageGetLayout(_In_ PAPPX_PACKAGE Package, _Out_ PAPPX_PACKAGE_LAYOUT Layout);

/* Gives no byte of a block whose hash is wrong; Read is below Size only at the end of the file */
HRESULT AppxPackageReadFile(_In_ PAPPX_PACKAGE Package, _In_ const APPX_PACKAGE_FILE *File, _In_ ULONGLONG Offset,
                            _Out_writes_bytes_to_(Size, *Read) PVOID Buffer, _In_ ULONG Size, _Out_ PULONG Read);
HRESULT AppxPackageOpenFile(_In_ PAPPX_PACKAGE Package, _In_ const APPX_PACKAGE_FILE *File, _Outptr_ IStream **Stream);

/* The streams still in use: a DLL that gives them away cannot be unloaded before it is 0 */
LONG AppxCountStreams(VOID);

/* A manifest or a block map on its own */
HRESULT AppxManifestParse(_In_ IStream *Stream, _Outptr_ PAPPX_MANIFEST *Manifest);
VOID AppxManifestFree(_In_opt_ PAPPX_MANIFEST Manifest);
HRESULT AppxBlockMapParse(_In_ IStream *Stream, _Outptr_ PAPPX_BLOCK_MAP *Map);
VOID AppxBlockMapFree(_In_opt_ PAPPX_BLOCK_MAP Map);
const APPX_BLOCK_MAP_FILE *AppxBlockMapFindFile(_In_ const APPX_BLOCK_MAP *Map, _In_ PCWSTR Name);
HRESULT AppxBlockCheck(_In_ const APPX_BLOCK_MAP *Map, _In_ const APPX_BLOCK *Block, _In_reads_bytes_(Size) const VOID *Data, _In_ ULONG Size);
HRESULT AppxBundleManifestParse(_In_ IStream *Stream, _Outptr_ PAPPX_BUNDLE_MANIFEST *Manifest);
VOID AppxBundleManifestFree(_In_opt_ PAPPX_BUNDLE_MANIFEST Manifest);

#ifdef __cplusplus
}
#endif
