/*
 * PROJECT:     ReactOS Application compatibility module
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Query file attributes used to match exe's
 * COPYRIGHT:   Copyright 2011 André Hentschel
 *              Copyright 2013 Mislav Blaževic
 *              Copyright 2015-2017 Mark Jansen (mark.jansen@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include "apphelp.h"
#include <stdlib.h>
#include <strsafe.h>
#include <winver.h>
#include <rtlfuncs.h>

#define CHECKSUM_START      0x200
#define CHECKSUM_SIZE       0x1000
#define EXPORT_NAME_SIZE    0x100

enum APPHELP_ATTRIBUTE
{
    ATTR_SIZE,
    ATTR_FILESIZE,
    ATTR_MODULE_TYPE,
    ATTR_SIZE_OF_IMAGE,
    ATTR_PE_CHECKSUM,
    ATTR_LINKER_VERSION,
    ATTR_LINK_DATE,
    ATTR_FROM_LINK_DATE,
    ATTR_UPTO_LINK_DATE,
    ATTR_FILE_KIND_DETAIL,
    ATTR_BIN_PRODUCT_VERSION,
    ATTR_FROM_BIN_PRODUCT_VERSION,
    ATTR_UPTO_BIN_PRODUCT_VERSION,
    ATTR_BIN_FILE_VERSION,
    ATTR_FROM_BIN_FILE_VERSION,
    ATTR_UPTO_BIN_FILE_VERSION,
    ATTR_PRODUCT_NAME,
    ATTR_PRODUCT_VERSION,
    ATTR_FROM_PRODUCT_VERSION,
    ATTR_UPTO_PRODUCT_VERSION,
    ATTR_FILE_VERSION,
    ATTR_FROM_FILE_VERSION,
    ATTR_UPTO_FILE_VERSION,
    ATTR_FILE_DESCRIPTION,
    ATTR_COMPANY_NAME,
    ATTR_ORIGINAL_FILENAME,
    ATTR_INTERNAL_NAME,
    ATTR_LEGAL_COPYRIGHT,
    ATTR_VER_LANGUAGE,
    ATTR_VERDATEHI,
    ATTR_VERDATELO,
    ATTR_VERFILEOS,
    ATTR_VERFILETYPE,
    ATTR_IS_ARM64X,
    ATTR_EXPORT_NAME,
    ATTR_EXE_WRAPPER,
    ATTR_16BIT_DESCRIPTION,
    ATTR_16BIT_MODULE_NAME,
    ATTR_CHECKSUM,
    ATTR_CRC_CHECKSUM,
    ATTR_CRC_CHECKSUM_BOOT,
    NUM_ATTRIBUTES
};

static const TAG g_AttributeTags[NUM_ATTRIBUTES] =
{
    TAG_SIZE,
    TAG_FILESIZE,
    TAG_MODULE_TYPE,
    TAG_SIZE_OF_IMAGE,
    TAG_PE_CHECKSUM,
    TAG_LINKER_VERSION,
    TAG_LINK_DATE,
    TAG_FROM_LINK_DATE,
    TAG_UPTO_LINK_DATE,
    TAG_FILE_KIND_DETAIL,
    TAG_BIN_PRODUCT_VERSION,
    TAG_FROM_BIN_PRODUCT_VERSION,
    TAG_UPTO_BIN_PRODUCT_VERSION,
    TAG_BIN_FILE_VERSION,
    TAG_FROM_BIN_FILE_VERSION,
    TAG_UPTO_BIN_FILE_VERSION,
    TAG_PRODUCT_NAME,
    TAG_PRODUCT_VERSION,
    TAG_FROM_PRODUCT_VERSION,
    TAG_UPTO_PRODUCT_VERSION,
    TAG_FILE_VERSION,
    TAG_FROM_FILE_VERSION,
    TAG_UPTO_FILE_VERSION,
    TAG_FILE_DESCRIPTION,
    TAG_COMPANY_NAME,
    TAG_ORIGINAL_FILENAME,
    TAG_INTERNAL_NAME,
    TAG_LEGAL_COPYRIGHT,
    TAG_VER_LANGUAGE,
    TAG_VERDATEHI,
    TAG_VERDATELO,
    TAG_VERFILEOS,
    TAG_VERFILETYPE,
    TAG_IS_ARM64X,
    TAG_EXPORT_NAME,
    TAG_EXE_WRAPPER,
    TAG_16BIT_DESCRIPTION,
    TAG_16BIT_MODULE_NAME,
    TAG_CHECKSUM,
    TAG_CRC_CHECKSUM,
    TAG_CRC_CHECKSUM_BOOT,
};

enum APPHELP_MODULETYPE
{
    MODTYPE_UNKNOWN = 0,
    MODTYPE_DOS = 1,
    MODTYPE_NE = 2,
    MODTYPE_PE = 3,
};

enum APPHELP_FILEKIND
{
    FILEKIND_EMPTY = 1,
    FILEKIND_DOS = 2,
    FILEKIND_NE = 4,
    FILEKIND_PE_I386 = 6,
    FILEKIND_PE_ARM64 = 0xA,
};

typedef struct _LANGUAGE_CODEPAGE
{
    WORD Language;
    WORD CodePage;
} LANGUAGE_CODEPAGE;

static VOID SdbpSetDword(_Inout_ PATTRINFO Attributes, _In_ enum APPHELP_ATTRIBUTE Index, _In_ DWORD Value)
{
    Attributes[Index].flags = ATTRIBUTE_AVAILABLE;
    Attributes[Index].dwattr = Value;
}

static VOID SdbpSetQword(_Inout_ PATTRINFO Attributes, _In_ enum APPHELP_ATTRIBUTE Index, _In_ QWORD Value)
{
    Attributes[Index].flags = ATTRIBUTE_AVAILABLE;
    Attributes[Index].qwattr = Value;
}

static BOOL SdbpSetString(_Inout_ PATTRINFO Attributes, _In_ enum APPHELP_ATTRIBUTE Index, _In_opt_ PCWSTR Value)
{
    if (!Value)
        return TRUE;

    Attributes[Index].lpattr = SdbpStrDup(Value);
    if (!Attributes[Index].lpattr)
        return FALSE;

    Attributes[Index].flags = ATTRIBUTE_AVAILABLE;
    return TRUE;
}

static BOOL SdbpSetAnsiString(
    _Inout_ PATTRINFO Attributes,
    _In_ enum APPHELP_ATTRIBUTE Index,
    _In_reads_(Length) const BYTE *Value,
    _In_ SIZE_T Length)
{
    PWSTR Text = SdbAlloc((Length + 1) * sizeof(WCHAR));
    SIZE_T Position;

    if (!Text)
        return FALSE;

    for (Position = 0; Position < Length; ++Position)
        Text[Position] = Value[Position];
    Text[Length] = UNICODE_NULL;

    Attributes[Index].flags = ATTRIBUTE_AVAILABLE;
    Attributes[Index].lpattr = Text;
    return TRUE;
}

static BOOL SdbpSetPascalString(
    _Inout_ PATTRINFO Attributes,
    _In_ enum APPHELP_ATTRIBUTE Index,
    _In_ const MEMMAPPED *Mapping,
    _In_ SIZE_T Offset)
{
    BYTE Length;

    if (Offset >= Mapping->size)
        return TRUE;

    Length = Mapping->view[Offset];
    if (!Length || Length >= Mapping->size - Offset)
        return TRUE;

    return SdbpSetAnsiString(Attributes, Index, Mapping->view + Offset + 1, Length);
}

static VOID SdbpReadFixedVersion(_Inout_ PATTRINFO Attributes, _In_ const VOID *VersionInfo)
{
    VS_FIXEDFILEINFO *Fixed;
    QWORD Version;
    UINT Size;

    if (!VerQueryValueW(VersionInfo, L"\\", (PVOID *)&Fixed, &Size) ||
        !Fixed || Size < sizeof(*Fixed) || Fixed->dwSignature != VS_FFI_SIGNATURE)
    {
        return;
    }

    Version = ((QWORD)Fixed->dwProductVersionMS << 32) | Fixed->dwProductVersionLS;
    SdbpSetQword(Attributes, ATTR_BIN_PRODUCT_VERSION, Version);
    SdbpSetQword(Attributes, ATTR_FROM_BIN_PRODUCT_VERSION, Version);
    SdbpSetQword(Attributes, ATTR_UPTO_BIN_PRODUCT_VERSION, Version);

    Version = ((QWORD)Fixed->dwFileVersionMS << 32) | Fixed->dwFileVersionLS;
    SdbpSetQword(Attributes, ATTR_BIN_FILE_VERSION, Version);
    SdbpSetQword(Attributes, ATTR_FROM_BIN_FILE_VERSION, Version);
    SdbpSetQword(Attributes, ATTR_UPTO_BIN_FILE_VERSION, Version);

    SdbpSetDword(Attributes, ATTR_VERDATEHI, Fixed->dwFileDateMS);
    SdbpSetDword(Attributes, ATTR_VERDATELO, Fixed->dwFileDateLS);
    SdbpSetDword(Attributes, ATTR_VERFILEOS, Fixed->dwFileOS);
    SdbpSetDword(Attributes, ATTR_VERFILETYPE, Fixed->dwFileType);
}

static BOOL SdbpReadVersionStrings(_Inout_ PATTRINFO Attributes, _In_ const VOID *VersionInfo)
{
    static const struct
    {
        enum APPHELP_ATTRIBUTE Index;
        PCWSTR Name;
    } Strings[] =
    {
        { ATTR_PRODUCT_NAME, L"ProductName" },
        { ATTR_PRODUCT_VERSION, L"ProductVersion" },
        { ATTR_FROM_PRODUCT_VERSION, L"ProductVersion" },
        { ATTR_UPTO_PRODUCT_VERSION, L"ProductVersion" },
        { ATTR_FILE_VERSION, L"FileVersion" },
        { ATTR_FROM_FILE_VERSION, L"FileVersion" },
        { ATTR_UPTO_FILE_VERSION, L"FileVersion" },
        { ATTR_FILE_DESCRIPTION, L"FileDescription" },
        { ATTR_COMPANY_NAME, L"CompanyName" },
        { ATTR_ORIGINAL_FILENAME, L"OriginalFilename" },
        { ATTR_INTERNAL_NAME, L"InternalName" },
        { ATTR_LEGAL_COPYRIGHT, L"LegalCopyright" },
    };
    LANGUAGE_CODEPAGE *Translation;
    UINT Size;
    DWORD Entry;

    if (!VerQueryValueW(VersionInfo, L"\\VarFileInfo\\Translation", (PVOID *)&Translation, &Size) ||
        !Translation || Size < sizeof(*Translation))
    {
        return TRUE;
    }

    SdbpSetDword(Attributes, ATTR_VER_LANGUAGE, Translation->Language);

    for (Entry = 0; Entry < _countof(Strings); ++Entry)
    {
        WCHAR Path[64];
        PWSTR Value;

        if (FAILED(StringCchPrintfW(Path, _countof(Path), L"\\StringFileInfo\\%04x%04x\\%s",
                                    Translation->Language, Translation->CodePage, Strings[Entry].Name)) ||
            !VerQueryValueW(VersionInfo, Path, (PVOID *)&Value, &Size) || !Size)
        {
            continue;
        }

        if (!SdbpSetString(Attributes, Strings[Entry].Index, Value))
            return FALSE;
    }
    return TRUE;
}

static BOOL SdbpReadVersionInfo(_Inout_ PATTRINFO Attributes, _In_ PCWSTR Path)
{
    BOOL Success = TRUE;
    PVOID VersionInfo;
    DWORD Size;

    if (!wcsncmp(Path, L"\\??\\", 4) && Path[4] != UNICODE_NULL && Path[5] == L':')
        Path += 4;

    Size = GetFileVersionInfoSizeW(Path, NULL);
    if (!Size)
        return TRUE;

    VersionInfo = SdbAlloc(Size);
    if (!VersionInfo)
        return TRUE;

    if (GetFileVersionInfoW(Path, 0, Size, VersionInfo))
    {
        SdbpReadFixedVersion(Attributes, VersionInfo);
        Success = SdbpReadVersionStrings(Attributes, VersionInfo);
    }
    SdbFree(VersionInfo);
    return Success;
}

static BOOL SdbpReadExportName(
    _Inout_ PATTRINFO Attributes,
    _In_ const MEMMAPPED *Mapping,
    _In_ PIMAGE_NT_HEADERS Headers)
{
    PIMAGE_EXPORT_DIRECTORY Directory;
    PIMAGE_SECTION_HEADER Section = NULL;
    const BYTE *Name, *End;
    SIZE_T Offset;
    ULONG Size;

    Directory = RtlImageDirectoryEntryToData(Mapping->view, FALSE, IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
    if (!Directory)
        return TRUE;

    Offset = (PBYTE)Directory - Mapping->view;
    if (Offset > Mapping->size || Mapping->size - Offset < sizeof(*Directory))
        return TRUE;

    Name = RtlImageRvaToVa(Headers, Mapping->view, Directory->Name, &Section);
    if (!Name)
        return TRUE;

    Offset = Name - Mapping->view;
    if (Offset >= Mapping->size)
        return TRUE;

    End = memchr(Name, 0, min(Mapping->size - Offset, EXPORT_NAME_SIZE));
    if (!End || End == Name)
        return TRUE;

    return SdbpSetAnsiString(Attributes, ATTR_EXPORT_NAME, Name, End - Name);
}

static BOOL SdbpReadPeAttributes(
    _Inout_ PATTRINFO Attributes,
    _In_ PCWSTR Path,
    _In_ const MEMMAPPED *Mapping,
    _In_ PIMAGE_NT_HEADERS Headers)
{
    if (!SdbpReadVersionInfo(Attributes, Path))
        return FALSE;

    SdbpSetDword(Attributes, ATTR_SIZE_OF_IMAGE, Headers->OptionalHeader.SizeOfImage);
    SdbpSetDword(Attributes, ATTR_PE_CHECKSUM, Headers->OptionalHeader.CheckSum);
    SdbpSetDword(Attributes, ATTR_LINKER_VERSION,
                 (DWORD)Headers->OptionalHeader.MajorImageVersion << 16 | Headers->OptionalHeader.MinorImageVersion);
    SdbpSetDword(Attributes, ATTR_LINK_DATE, Headers->FileHeader.TimeDateStamp);
    SdbpSetDword(Attributes, ATTR_FROM_LINK_DATE, Headers->FileHeader.TimeDateStamp);
    SdbpSetDword(Attributes, ATTR_UPTO_LINK_DATE, Headers->FileHeader.TimeDateStamp);

    /* TODO: recognise the programs that only unpack and start another one */
    SdbpSetDword(Attributes, ATTR_EXE_WRAPPER, FALSE);

    return SdbpReadExportName(Attributes, Mapping, Headers);
}

static BOOL SdbpReadNeAttributes(_Inout_ PATTRINFO Attributes, _In_ const MEMMAPPED *Mapping, _In_ SIZE_T Offset)
{
    const IMAGE_OS2_HEADER *Header = (const IMAGE_OS2_HEADER *)(Mapping->view + Offset);

    if (Mapping->size - Offset < sizeof(*Header))
        return TRUE;

    return SdbpSetPascalString(Attributes, ATTR_16BIT_DESCRIPTION, Mapping, (SIZE_T)(LONG_PTR)Header->ne_nrestab) &&
           SdbpSetPascalString(Attributes, ATTR_16BIT_MODULE_NAME, Mapping, Offset + Header->ne_restab);
}

static DWORD SdbpGetModuleType(_In_ const MEMMAPPED *Mapping, _Out_ PSIZE_T HeaderOffset)
{
    const IMAGE_DOS_HEADER *Dos = (const IMAGE_DOS_HEADER *)Mapping->view;
    const BYTE *Header;
    SIZE_T Left;

    *HeaderOffset = 0;

    if (Mapping->size < sizeof(*Dos) || Dos->e_magic != IMAGE_DOS_SIGNATURE)
        return MODTYPE_UNKNOWN;

    if (Dos->e_lfanew < 0 || (SIZE_T)Dos->e_lfanew >= Mapping->size)
        return MODTYPE_DOS;

    Left = Mapping->size - Dos->e_lfanew;
    Header = Mapping->view + Dos->e_lfanew;
    *HeaderOffset = Dos->e_lfanew;

    if (Left >= sizeof(WORD) &&
        (*(const WORD *)Header == IMAGE_OS2_SIGNATURE || *(const WORD *)Header == IMAGE_OS2_SIGNATURE_LE))
    {
        return MODTYPE_NE;
    }

    if (Left >= sizeof(DWORD) && *(const DWORD *)Header == IMAGE_NT_SIGNATURE)
        return MODTYPE_PE;

    return MODTYPE_DOS;
}

static VOID SdbpSetFileKind(
    _Inout_ PATTRINFO Attributes,
    _In_ const MEMMAPPED *Mapping,
    _In_ DWORD ModuleType,
    _In_opt_ PIMAGE_NT_HEADERS Headers)
{
    if (!Mapping->size)
    {
        SdbpSetDword(Attributes, ATTR_FILE_KIND_DETAIL, FILEKIND_EMPTY);
    }
    else if (ModuleType == MODTYPE_NE)
    {
        SdbpSetDword(Attributes, ATTR_FILE_KIND_DETAIL, FILEKIND_NE);
    }
    else if (ModuleType == MODTYPE_PE)
    {
        if (Headers && Headers->FileHeader.Machine == IMAGE_FILE_MACHINE_I386)
            SdbpSetDword(Attributes, ATTR_FILE_KIND_DETAIL, FILEKIND_PE_I386);
        else if (Headers && Headers->FileHeader.Machine == IMAGE_FILE_MACHINE_ARM64)
            SdbpSetDword(Attributes, ATTR_FILE_KIND_DETAIL, FILEKIND_PE_ARM64);
    }
    else if (Mapping->size >= sizeof(WORD) && *(const WORD *)Mapping->view == IMAGE_DOS_SIGNATURE)
    {
        SdbpSetDword(Attributes, ATTR_FILE_KIND_DETAIL, FILEKIND_DOS);
    }
}

static DWORD SdbpCalculateFileChecksum(_In_ const MEMMAPPED *Mapping)
{
    SIZE_T Size = min(Mapping->size, CHECKSUM_SIZE);
    SIZE_T Start = min(Mapping->size - Size, CHECKSUM_START);
    const DWORD *Data = (const DWORD *)(Mapping->view + Start);
    DWORD Checksum = 0;

    for (Size /= sizeof(DWORD); Size; --Size)
    {
        Checksum += *Data++;
        Checksum = (Checksum >> 1) | (Checksum << 31);
    }
    return Checksum;
}

static VOID SdbpSetFileContents(_Inout_ PATTRINFO Attributes, _In_ const MEMMAPPED *Mapping)
{
    BYTE Page[0x1000] = { 0 };

    SdbpSetDword(Attributes, ATTR_SIZE, (DWORD)Mapping->size);
    if (!Mapping->size)
        return;

    SdbpSetQword(Attributes, ATTR_FILESIZE, Mapping->size);
    SdbpSetDword(Attributes, ATTR_CHECKSUM, SdbpCalculateFileChecksum(Mapping));

    /* TODO: the CRC of a file larger than one page, TAG_CRC_CHECKSUM_BOOT and TAG_IS_ARM64X */
    if (Mapping->size <= sizeof(Page))
    {
        RtlCopyMemory(Page, Mapping->view, Mapping->size);
        SdbpSetDword(Attributes, ATTR_CRC_CHECKSUM, RtlComputeCrc32(0, Page, sizeof(Page)));
    }
}

static BOOL SdbpReadAttributes(_Inout_ PATTRINFO Attributes, _In_ PCWSTR Path, _In_ const MEMMAPPED *Mapping)
{
    PIMAGE_NT_HEADERS Headers = NULL;
    DWORD ModuleType;
    SIZE_T Offset;

    SdbpSetFileContents(Attributes, Mapping);

    ModuleType = SdbpGetModuleType(Mapping, &Offset);
    SdbpSetDword(Attributes, ATTR_MODULE_TYPE, ModuleType);

    if (ModuleType == MODTYPE_PE && Mapping->size - Offset >= sizeof(*Headers))
        Headers = (PIMAGE_NT_HEADERS)(Mapping->view + Offset);
    SdbpSetFileKind(Attributes, Mapping, ModuleType, Headers);

    if (Headers)
        return SdbpReadPeAttributes(Attributes, Path, Mapping, Headers);
    if (ModuleType == MODTYPE_NE)
        return SdbpReadNeAttributes(Attributes, Mapping, Offset);
    return TRUE;
}

BOOL WINAPI SdbFreeFileAttributes(PATTRINFO attr_info)
{
    DWORD Index;

    if (!attr_info)
        return TRUE;

    for (Index = 0; Index < NUM_ATTRIBUTES; ++Index)
    {
        if ((attr_info[Index].type & TAG_TYPE_MASK) == TAG_TYPE_STRINGREF && attr_info[Index].lpattr)
            SdbFree(attr_info[Index].lpattr);
    }
    SdbFree(attr_info);
    return TRUE;
}

BOOL WINAPI SdbGetFileAttributes(LPCWSTR path, PATTRINFO *attr_info_ret, LPDWORD attr_count)
{
    PATTRINFO Attributes;
    MEMMAPPED Mapping;
    DWORD Index;

    if (!attr_info_ret || !attr_count)
        return FALSE;

    *attr_info_ret = NULL;
    *attr_count = 0;

    if (!SdbpOpenMemMappedFile(path, &Mapping))
    {
        SHIM_ERR("Error retrieving FILEINFO structure\n");
        return FALSE;
    }

    Attributes = SdbAlloc(NUM_ATTRIBUTES * sizeof(*Attributes));
    if (Attributes)
    {
        for (Index = 0; Index < NUM_ATTRIBUTES; ++Index)
            Attributes[Index].type = g_AttributeTags[Index];

        if (SdbpReadAttributes(Attributes, path, &Mapping))
        {
            *attr_info_ret = Attributes;
            *attr_count = NUM_ATTRIBUTES;
        }
        else
        {
            SHIM_ERR("Failed to allocate the attributes\n");
            SdbFreeFileAttributes(Attributes);
        }
    }

    SdbpCloseMemMappedFile(&Mapping);
    return *attr_info_ret != NULL;
}
