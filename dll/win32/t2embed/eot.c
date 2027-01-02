/*
 * PROJECT:     LiberNT Embedded font library
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Reading, writing and installing Embedded OpenType fonts
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "t2embed_private.h"

#include <winreg.h>
#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(t2embed);

#define EOT_MAJOR_VERSION      2
#define EOT_VERSION_2_2        0x00020002
#define EOT_MAGIC              0x504C
#define EOT_ROOT_STRING_XOR    0x50475342
#define EOT_XOR_KEY            0x50
#define EOT_SIZES_SIZE         12
#define EOT_FIXED_SIZE         84
#define EOT_GLYPH_INDEX_SUBSET 0x20000000
#define EOT_WINDOWS_CODEPAGE   1252

#define MAX_STREAM_BLOCK       0xFFFF
#define MAX_ROOT_STRING_LENGTH 0x7FFF

#define FSTYPE_NO_SUBSETTING 0x0100
#define FSTYPE_RESTRICTED    0x00F2

#define VALID_EMBED_FLAGS (TTEMBED_SUBSET | TTEMBED_TTCOMPRESSED | TTEMBED_FAILIFVARIATIONSIMULATED | TTEMBED_EMBEDEUDC | \
                           TTEMBED_VALIDATIONTESTS | TTEMBED_WEBOBJECT | TTEMBED_XORENCRYPTDATA | EOT_GLYPH_INDEX_SUBSET)
#define VALID_LOAD_FLAGS  (TTLOAD_PRIVATE | TTLOAD_EUDC_OVERWRITE)

typedef struct
{
    ULONG Size;
    ULONG FontSize;
    ULONG Flags;
    LONG Weight;
    BOOL Italic;
    USHORT Type;
    ULONG CheckSumAdjustment;
    WCHAR *FamilyName;
    WCHAR *RootString;
    ULONG RootStringLength;
    ULONG EudcFontSize;
} EOT_HEADER;

typedef struct
{
    const BYTE *Data;
    ULONG Size;
    ULONG Position;
} EOT_READER;

typedef struct
{
    BYTE *Data;
    ULONG Position;
} EOT_WRITER;

typedef struct _FONT_REFERENCE
{
    struct _FONT_REFERENCE *Next;
    HANDLE Font;
    LPWSTR WinName;
    LPSTR MacName;
} FONT_REFERENCE;

static SRWLOCK ReferencesLock = SRWLOCK_INIT;
static FONT_REFERENCE *References;

static void *Allocate(SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
}

static void Free(void *Data)
{
    HeapFree(GetProcessHeap(), 0, Data);
}

static void XorFontData(BYTE *Data, ULONG Size)
{
    ULONG i;

    for (i = 0; i < Size; i++)
        Data[i] ^= EOT_XOR_KEY;
}

static ULONG GetRootStringChecksum(const BYTE *Data, ULONG Size)
{
    ULONG Sum = 0, i;

    for (i = 0; i < Size; i++)
        Sum += Data[i];
    return Sum ^ EOT_ROOT_STRING_XOR;
}

ULONG GetEmbeddingPrivileges(USHORT Type)
{
    if (Type & LICENSE_EDITABLE)
        return EMBED_EDITABLE;
    if (Type & LICENSE_PREVIEWPRINT)
        return EMBED_PREVIEWPRINT;
    if (Type & FSTYPE_RESTRICTED)
        return EMBED_NOEMBEDDING;
    return EMBED_INSTALLABLE;
}

static LONG ReadStream(READEMBEDPROC Read, LPVOID Stream, BYTE *Data, ULONG Size)
{
    ULONG Block;

    for (; Size; Data += Block, Size -= Block)
    {
        Block = min(Size, MAX_STREAM_BLOCK);
        if (Read(Stream, Data, Block) != Block)
            return E_READFROMSTREAMFAILED;
    }
    return E_NONE;
}

static LONG WriteStream(WRITEEMBEDPROC Write, LPVOID Stream, const BYTE *Data, ULONG Size)
{
    ULONG Block;

    for (; Size; Data += Block, Size -= Block)
    {
        Block = min(Size, MAX_STREAM_BLOCK);
        if (Write(Stream, Data, Block) != Block)
            return E_SAVETOSTREAMFAILED;
    }
    return E_NONE;
}

static const BYTE *TakeBytes(EOT_READER *Reader, ULONG Size)
{
    const BYTE *Data = Reader->Data + Reader->Position;

    if (Size > Reader->Size - Reader->Position)
        return NULL;
    Reader->Position += Size;
    return Data;
}

static BOOL TakeUshort(EOT_READER *Reader, USHORT *Value)
{
    const BYTE *Data = TakeBytes(Reader, sizeof(*Value));

    if (!Data)
        return FALSE;
    memcpy(Value, Data, sizeof(*Value));
    return TRUE;
}

static BOOL TakeUlong(EOT_READER *Reader, ULONG *Value)
{
    const BYTE *Data = TakeBytes(Reader, sizeof(*Value));

    if (!Data)
        return FALSE;
    memcpy(Value, Data, sizeof(*Value));
    return TRUE;
}

static LONG TakeString(EOT_READER *Reader, WCHAR **String, USHORT *Size)
{
    const BYTE *Data;

    if (!TakeUshort(Reader, Size) || (*Size & 1))
        return E_FONTDATAINVALID;
    Data = TakeBytes(Reader, *Size);
    if (!Data)
        return E_FONTDATAINVALID;
    if (!String)
        return E_NONE;

    *String = Allocate(*Size + sizeof(WCHAR));
    if (!*String)
        return E_T2NOFREEMEMORY;
    memcpy(*String, Data, *Size);
    return E_NONE;
}

static void FreeHeader(EOT_HEADER *Header)
{
    Free(Header->FamilyName);
    Free(Header->RootString);
}

static LONG ParseHeader(const BYTE *Data, ULONG Size, ULONG Version, EOT_HEADER *Header)
{
    EOT_READER Reader = { Data, Size, EOT_SIZES_SIZE };
    ULONG Weight, Checksum, Ignored, i;
    USHORT Magic, Padding, StringSize;
    const BYTE *Bytes;
    LONG Result;

    if (!TakeUlong(&Reader, &Header->Flags))
        return E_FONTDATAINVALID;
    Bytes = TakeBytes(&Reader, 12);
    if (!Bytes)
        return E_FONTDATAINVALID;
    Header->Italic = Bytes[11] != 0;

    if (!TakeUlong(&Reader, &Weight) || !TakeUshort(&Reader, &Header->Type) || !TakeUshort(&Reader, &Magic))
        return E_FONTDATAINVALID;
    if (Magic != EOT_MAGIC)
        return E_FONTDATAINVALID;
    Header->Weight = Weight;

    if (!TakeBytes(&Reader, 24) || !TakeUlong(&Reader, &Header->CheckSumAdjustment) || !TakeBytes(&Reader, 16))
        return E_FONTDATAINVALID;

    for (i = 0; i < 4; i++)
    {
        if (!TakeUshort(&Reader, &Padding))
            return E_FONTDATAINVALID;
        Result = TakeString(&Reader, i == 0 ? &Header->FamilyName : NULL, &StringSize);
        if (Result)
            return Result;
    }

    if (!TakeUshort(&Reader, &Padding))
        return E_FONTDATAINVALID;
    Result = TakeString(&Reader, &Header->RootString, &StringSize);
    if (Result)
        return Result;
    Header->RootStringLength = StringSize / sizeof(WCHAR);

    if (Version < EOT_VERSION_2_2)
        return E_NONE;

    if (!TakeUlong(&Reader, &Checksum) || Checksum != GetRootStringChecksum((const BYTE *)Header->RootString, StringSize))
        return E_FONTDATAINVALID;
    if (!TakeUlong(&Reader, &Ignored) || !TakeUshort(&Reader, &Padding))
        return E_FONTDATAINVALID;
    if (!TakeUshort(&Reader, &StringSize) || !TakeBytes(&Reader, StringSize))
        return E_FONTDATAINVALID;
    if (!TakeUlong(&Reader, &Ignored) || !TakeUlong(&Reader, &Header->EudcFontSize))
        return E_FONTDATAINVALID;
    return TakeBytes(&Reader, Header->EudcFontSize) ? E_NONE : E_FONTDATAINVALID;
}

static LONG ReadHeader(READEMBEDPROC Read, LPVOID Stream, EOT_HEADER *Header)
{
    ULONG Version, HeaderSize;
    BYTE Sizes[EOT_SIZES_SIZE], *Data;
    LONG Result;

    ZeroMemory(Header, sizeof(*Header));

    Result = ReadStream(Read, Stream, Sizes, sizeof(Sizes));
    if (Result)
        return Result;

    memcpy(&Header->Size, Sizes, sizeof(ULONG));
    memcpy(&Header->FontSize, Sizes + 4, sizeof(ULONG));
    memcpy(&Version, Sizes + 8, sizeof(ULONG));

    if (HIWORD(Version) != EOT_MAJOR_VERSION)
        return E_FONTDATAINVALID;
    if (Header->FontSize > Header->Size || Header->Size - Header->FontSize < EOT_FIXED_SIZE)
        return E_FONTDATAINVALID;
    if (Header->Size > MAX_FONT_SIZE)
        return E_T2NOFREEMEMORY;

    HeaderSize = Header->Size - Header->FontSize;
    Data = Allocate(HeaderSize);
    if (!Data)
        return E_T2NOFREEMEMORY;

    memcpy(Data, Sizes, sizeof(Sizes));
    Result = ReadStream(Read, Stream, Data + sizeof(Sizes), HeaderSize - sizeof(Sizes));
    if (!Result)
        Result = ParseHeader(Data, HeaderSize, Version, Header);
    if (Result)
        FreeHeader(Header);
    Free(Data);
    return Result;
}

static BOOL IsUrlAllowed(const EOT_HEADER *Header, const TTLOADINFO *Info)
{
    ULONG Length, UrlLength, Start, End;

    if (!Info || !Info->pusRefStr || !Header->RootStringLength)
        return TRUE;

    for (UrlLength = 0; UrlLength < Info->usRefStrSize && Info->pusRefStr[UrlLength]; UrlLength++);

    for (Start = 0; Start < Header->RootStringLength; Start = End + 1)
    {
        for (End = Start; End < Header->RootStringLength && Header->RootString[End]; End++);

        Length = End - Start;
        if (Length && Length <= UrlLength &&
            CompareStringOrdinal(Header->RootString + Start, Length, Info->pusRefStr, Length, TRUE) == CSTR_EQUAL)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static LONG CheckHeader(const EOT_HEADER *Header, ULONG Privs, const TTLOADINFO *Info, ULONG *PrivStatus, ULONG *Status)
{
    if (!IsUrlAllowed(Header, Info))
        return E_SUBSTRING_TEST_FAIL;

    *PrivStatus = GetEmbeddingPrivileges(Header->Type);
    if (*PrivStatus == EMBED_NOEMBEDDING)
        return E_FONTNOTEMBEDDABLE;
    if (Privs)
        *PrivStatus = min(*PrivStatus, GetEmbeddingPrivileges((USHORT)Privs));

    if (Header->Flags & TTEMBED_SUBSET)
        *Status |= TTLOAD_FONT_SUBSETTED;
    if (Header->EudcFontSize)
        *Status |= TTLOAD_EUDC_SET;
    return E_NONE;
}

BYTE *GetFontTable(HDC Dc, ULONG Tag, ULONG *Size)
{
    DWORD GdiTag = (Tag >> 24) | ((Tag >> 8) & 0xFF00) | ((Tag << 8) & 0xFF0000) | (Tag << 24);
    BYTE *Data;

    *Size = GetFontData(Dc, GdiTag, 0, NULL, 0);
    if (*Size == GDI_ERROR || !*Size || *Size > MAX_FONT_SIZE)
        return NULL;

    Data = Allocate(*Size);
    if (Data && GetFontData(Dc, GdiTag, 0, Data, *Size) != *Size)
    {
        Free(Data);
        Data = NULL;
    }
    return Data;
}

static BOOL IsHeadSelected(const LOGFONTW *LogFont, ULONG CheckSumAdjustment, const BYTE *Head)
{
    BYTE *Selected = NULL;
    HFONT Font, OldFont;
    BOOL Same = FALSE;
    ULONG Size;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    if (!Dc)
        return FALSE;

    Font = CreateFontIndirectW(LogFont);
    if (Font)
    {
        OldFont = SelectObject(Dc, Font);
        Selected = GetFontTable(Dc, TAG_HEAD, &Size);
        if (Selected && Size >= 54)
            Same = Head ? !memcmp(Selected, Head, 54) : GetBe32(Selected + 8) == CheckSumAdjustment;
        SelectObject(Dc, OldFont);
        DeleteObject(Font);
    }
    Free(Selected);
    DeleteDC(Dc);
    return Same;
}

typedef struct
{
    const EOT_HEADER *Header;
    LOGFONTW LogFont;
    BOOL Found;
} FIND_FONT;

static int CALLBACK FindFontProc(const LOGFONTW *LogFont, const TEXTMETRICW *Metrics, DWORD Type, LPARAM Param)
{
    FIND_FONT *Find = (FIND_FONT *)Param;

    if (!(Type & TRUETYPE_FONTTYPE) || LogFont->lfWeight != Find->Header->Weight || !LogFont->lfItalic != !Find->Header->Italic)
        return TRUE;

    Find->LogFont = *LogFont;
    Find->Found = TRUE;
    return FALSE;
}

static LONG CheckInstalledFont(const EOT_HEADER *Header, LPCWSTR NewName)
{
    LPCWSTR Name = NewName ? NewName : Header->FamilyName;
    FIND_FONT Find = { Header };
    LOGFONTW LogFont = { 0 };
    HDC Dc;

    if (!*Name || lstrlenW(Name) >= LF_FACESIZE)
        return E_NONE;

    Dc = CreateCompatibleDC(NULL);
    if (!Dc)
        return E_ERRORGETTINGDC;

    LogFont.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(LogFont.lfFaceName, Name, LF_FACESIZE);
    EnumFontFamiliesExW(Dc, &LogFont, FindFontProc, (LPARAM)&Find, 0);
    DeleteDC(Dc);

    if (!Find.Found)
        return E_NONE;
    if (!NewName && IsHeadSelected(&Find.LogFont, Header->CheckSumAdjustment, NULL))
        return E_FONTALREADYEXISTS;
    return E_FONTNAMEALREADYEXISTS;
}

static BOOL IsFontReachable(const EOT_HEADER *Header, LPCWSTR NewName, const BYTE *Font, ULONG FontSize)
{
    const BYTE *Head = SfntFindTable(Font, FontSize, TAG_HEAD, 54, NULL);
    LPCWSTR Name = NewName ? NewName : Header->FamilyName;
    LOGFONTW LogFont = { 0 };

    if (!Head || (!NewName && !SfntHasFaceName(Font, FontSize, Name)))
        return FALSE;
    if (lstrlenW(Name) >= LF_FACESIZE)
        return TRUE;

    LogFont.lfHeight = -12;
    LogFont.lfWeight = Header->Weight;
    LogFont.lfItalic = Header->Italic;
    LogFont.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(LogFont.lfFaceName, Name, LF_FACESIZE);
    return IsHeadSelected(&LogFont, 0, Head);
}

static void FreeReference(FONT_REFERENCE *Reference)
{
    if (!Reference)
        return;
    if (Reference->Font)
        RemoveFontMemResourceEx(Reference->Font);
    Free(Reference->WinName);
    Free(Reference->MacName);
    Free(Reference);
}

static LONG InstallFont(const EOT_HEADER *Header, LPCWSTR NewName, BYTE *Font, ULONG FontSize, HANDLE *Handle)
{
    LPCWSTR Name = NewName ? NewName : Header->FamilyName;
    FONT_REFERENCE *Reference;
    const BYTE *MacName;
    USHORT MacSize = 0;
    DWORD Count = 0;
    LONG Result;

    if (!SfntFindTable(Font, FontSize, TAG_HEAD, 54, NULL))
        return E_ERRORREADINGFONTDATA;
    if (!SfntCheckTables(Font, FontSize))
        return E_ADDFONTFAILED;

    Result = CheckInstalledFont(Header, NewName);
    if (Result)
        return Result;

    MacName = SfntFindMacName(Font, FontSize, NAME_ID_FAMILY, &MacSize);

    Reference = Allocate(sizeof(*Reference));
    if (!Reference)
        return E_T2NOFREEMEMORY;
    Reference->WinName = Allocate((lstrlenW(Name) + 1) * sizeof(WCHAR));
    Reference->MacName = Allocate(MacSize + 1);
    if (!Reference->WinName || !Reference->MacName)
    {
        FreeReference(Reference);
        return E_T2NOFREEMEMORY;
    }
    lstrcpyW(Reference->WinName, Name);
    if (MacName)
        memcpy(Reference->MacName, MacName, MacSize);

    Reference->Font = AddFontMemResourceEx(Font, FontSize, NULL, &Count);
    if (!Reference->Font)
    {
        FreeReference(Reference);
        return E_ADDFONTFAILED;
    }
    if (!IsFontReachable(Header, NewName, Font, FontSize))
    {
        FreeReference(Reference);
        return E_FONTNAMEALREADYEXISTS;
    }

    AcquireSRWLockExclusive(&ReferencesLock);
    Reference->Next = References;
    References = Reference;
    ReleaseSRWLockExclusive(&ReferencesLock);

    *Handle = Reference;
    return E_NONE;
}

static LONG CheckLoadParameters(ULONG Flags, ULONG *PrivStatus, ULONG Privs, ULONG *Status, READEMBEDPROC Read)
{
    if (!PrivStatus)
        return E_PRIVSTATUSINVALID;
    if (!Status)
        return E_STATUSINVALID;
    if (!Read)
        return E_STREAMINVALID;
    if (Flags & ~VALID_LOAD_FLAGS)
        return E_FLAGSINVALID;

    *Status = 0;
    if (Privs != LICENSE_INSTALLABLE && Privs != LICENSE_PREVIEWPRINT && Privs != LICENSE_EDITABLE)
        return E_PRIVSINVALID;
    return E_NONE;
}

LONG WINAPI TTLoadEmbeddedFont(HANDLE *phFontReference, ULONG ulFlags, ULONG *pulPrivStatus, ULONG ulPrivs,
                               ULONG *pulStatus, READEMBEDPROC lpfnReadFromStream, LPVOID lpvReadStream,
                               LPWSTR szWinFamilyName, LPSTR szMacFamilyName, TTLOADINFO *pTTLoadInfo)
{
    EOT_HEADER Header;
    BYTE *Font = NULL;
    ULONG FontSize;
    LONG Result;

    TRACE("%p, %#lx, %p, %#lx, %p, %p, %p, %s, %s, %p\n", phFontReference, ulFlags, pulPrivStatus, ulPrivs, pulStatus,
          lpfnReadFromStream, lpvReadStream, debugstr_w(szWinFamilyName), debugstr_a(szMacFamilyName), pTTLoadInfo);

    if (!phFontReference)
        return E_FONTREFERENCEINVALID;
    Result = CheckLoadParameters(ulFlags, pulPrivStatus, ulPrivs, pulStatus, lpfnReadFromStream);
    if (Result)
        return Result;

    Result = ReadHeader(lpfnReadFromStream, lpvReadStream, &Header);
    if (Result)
        return Result;

    FontSize = Header.FontSize;
    /* TODO: decompress MicroType Express fonts, they are refused */
    if (Header.Flags & TTEMBED_TTCOMPRESSED)
        Result = E_ERRORDECOMPRESSINGFONTDATA;
    if (!Result)
        Result = CheckHeader(&Header, ulPrivs, pTTLoadInfo, pulPrivStatus, pulStatus);
    if (!Result)
    {
        Font = Allocate(max(FontSize, 1));
        Result = Font ? ReadStream(lpfnReadFromStream, lpvReadStream, Font, FontSize) : E_T2NOFREEMEMORY;
    }
    if (!Result)
    {
        if (Header.Flags & TTEMBED_XORENCRYPTDATA)
            XorFontData(Font, FontSize);
        if (szWinFamilyName)
            Result = SfntRename(&Font, &FontSize, szWinFamilyName, szMacFamilyName);
    }
    if (!Result)
        Result = InstallFont(&Header, szWinFamilyName, Font, FontSize, phFontReference);

    Free(Font);
    FreeHeader(&Header);
    return Result;
}

LONG WINAPI TTGetEmbeddedFontInfo(ULONG ulFlags, ULONG *pulPrivStatus, ULONG ulPrivs, ULONG *pulStatus,
                                  READEMBEDPROC lpfnReadFromStream, LPVOID lpvReadStream, TTLOADINFO *pTTLoadInfo)
{
    EOT_HEADER Header;
    LONG Result;

    TRACE("%#lx, %p, %#lx, %p, %p, %p, %p\n", ulFlags, pulPrivStatus, ulPrivs, pulStatus, lpfnReadFromStream,
          lpvReadStream, pTTLoadInfo);

    Result = CheckLoadParameters(ulFlags, pulPrivStatus, ulPrivs, pulStatus, lpfnReadFromStream);
    if (Result)
        return Result;

    Result = ReadHeader(lpfnReadFromStream, lpvReadStream, &Header);
    if (Result)
        return Result;

    Result = CheckHeader(&Header, ulPrivs, pTTLoadInfo, pulPrivStatus, pulStatus);
    if (!Result)
        Result = CheckInstalledFont(&Header, NULL);
    FreeHeader(&Header);
    return Result;
}

LONG WINAPI TTDeleteEmbeddedFont(HANDLE hFontReference, ULONG ulFlags, ULONG *pulStatus)
{
    FONT_REFERENCE **Link, *Reference;

    TRACE("%p, %#lx, %p\n", hFontReference, ulFlags, pulStatus);

    if (!hFontReference)
        return E_FONTREFERENCEINVALID;
    if (ulFlags & ~TTDELETE_DONTREMOVEFONT)
        return E_FLAGSINVALID;
    if (pulStatus)
        *pulStatus = 0;

    AcquireSRWLockExclusive(&ReferencesLock);
    for (Link = &References; *Link && *Link != hFontReference; Link = &(*Link)->Next);
    Reference = *Link;
    if (Reference)
        *Link = Reference->Next;
    ReleaseSRWLockExclusive(&ReferencesLock);

    if (!Reference)
        return E_FONTREFERENCEINVALID;
    FreeReference(Reference);
    return E_NONE;
}

LONG WINAPI TTGetNewFontName(HANDLE *phFontReference, LPWSTR szWinFamilyName, long cchMaxWinName,
                             LPSTR szMacFamilyName, long cchMaxMacName)
{
    FONT_REFERENCE *Reference;

    TRACE("%p, %p, %ld, %p, %ld\n", phFontReference, szWinFamilyName, cchMaxWinName, szMacFamilyName, cchMaxMacName);

    if (!phFontReference || !*phFontReference)
        return E_FONTREFERENCEINVALID;

    AcquireSRWLockShared(&ReferencesLock);
    for (Reference = References; Reference && Reference != *phFontReference; Reference = Reference->Next);
    if (Reference)
    {
        if (szWinFamilyName && cchMaxWinName > 0)
            lstrcpynW(szWinFamilyName, Reference->WinName, cchMaxWinName);
        if (szMacFamilyName && cchMaxMacName > 0)
            lstrcpynA(szMacFamilyName, Reference->MacName, cchMaxMacName);
    }
    ReleaseSRWLockShared(&ReferencesLock);
    return Reference ? E_NONE : E_FONTREFERENCEINVALID;
}

static void PutBytes(EOT_WRITER *Writer, const void *Data, ULONG Size)
{
    if (Writer->Data && Size)
        memcpy(Writer->Data + Writer->Position, Data, Size);
    Writer->Position += Size;
}

static void PutUshort(EOT_WRITER *Writer, USHORT Value)
{
    PutBytes(Writer, &Value, sizeof(Value));
}

static void PutUlong(EOT_WRITER *Writer, ULONG Value)
{
    PutBytes(Writer, &Value, sizeof(Value));
}

static void PutWideString(EOT_WRITER *Writer, LPCWSTR String)
{
    USHORT Size = (USHORT)((lstrlenW(String) + 1) * sizeof(WCHAR));

    PutUshort(Writer, Size);
    PutBytes(Writer, String, Size);
}

static void PutFontName(EOT_WRITER *Writer, const BYTE *Font, ULONG FontSize, USHORT NameId)
{
    const BYTE *Name;
    USHORT Length = 0, i;

    Name = SfntFindWinName(Font, FontSize, NameId, &Length);
    if (!Name)
        Length = 0;

    PutUshort(Writer, Length);
    for (i = 0; i < Length; i += 2)
        PutUshort(Writer, GetBe16(Name + i));
}

typedef struct
{
    const BYTE *Font;
    ULONG FontSize;
    const BYTE *Os2;
    const BYTE *Head;
    ULONG Flags;
    BYTE CharSet;
    BOOL Italic;
    LPCWSTR FamilyName;
    LPCWSTR StyleName;
    const TTEMBEDINFO *Info;
} EMBED_FONT;

static void PutHeader(EOT_WRITER *Writer, ULONG HeaderSize, const EMBED_FONT *Embed)
{
    static const ULONG Reserved[4];
    const USHORT *RootString = Embed->Info ? Embed->Info->pusRootStr : NULL;
    USHORT RootSize = RootString ? (USHORT)(Embed->Info->usRootStrSize * sizeof(WCHAR)) : 0;
    ULONG i;

    PutUlong(Writer, HeaderSize + Embed->FontSize);
    PutUlong(Writer, Embed->FontSize);
    PutUlong(Writer, EOT_VERSION_2_2);
    PutUlong(Writer, Embed->Flags);
    PutBytes(Writer, Embed->Os2 + 32, 10);
    PutBytes(Writer, &Embed->CharSet, 1);
    PutBytes(Writer, Embed->Italic ? "\xFF" : "", 1);
    PutUlong(Writer, GetBe16(Embed->Os2 + 4));
    PutUshort(Writer, GetBe16(Embed->Os2 + 8));
    PutUshort(Writer, EOT_MAGIC);
    for (i = 0; i < 4; i++)
        PutUlong(Writer, GetBe32(Embed->Os2 + 42 + 4 * i));
    for (i = 0; i < 2; i++)
        PutUlong(Writer, GetBe16(Embed->Os2) ? GetBe32(Embed->Os2 + 78 + 4 * i) : 0);
    PutUlong(Writer, GetBe32(Embed->Head + 8));
    PutBytes(Writer, Reserved, sizeof(Reserved));
    PutUshort(Writer, 0);
    PutWideString(Writer, Embed->FamilyName);
    PutUshort(Writer, 0);
    PutWideString(Writer, Embed->StyleName);
    PutUshort(Writer, 0);
    PutFontName(Writer, Embed->Font, Embed->FontSize, NAME_ID_VERSION);
    PutUshort(Writer, 0);
    PutFontName(Writer, Embed->Font, Embed->FontSize, NAME_ID_FULL);
    PutUshort(Writer, 0);
    PutUshort(Writer, RootSize);
    PutBytes(Writer, RootString, RootSize);
    PutUlong(Writer, GetRootStringChecksum((const BYTE *)RootString, RootSize));
    PutUlong(Writer, EOT_WINDOWS_CODEPAGE);
    PutUshort(Writer, 0);
    PutUshort(Writer, 0);
    PutUlong(Writer, 0);
    PutUlong(Writer, 0);
}

static LONG WriteFont(const EMBED_FONT *Embed, BYTE *Font, WRITEEMBEDPROC Write, LPVOID Stream)
{
    EOT_WRITER Writer = { 0 };
    ULONG HeaderSize;
    LONG Result;

    PutHeader(&Writer, 0, Embed);
    HeaderSize = Writer.Position;

    Writer.Data = Allocate(HeaderSize);
    if (!Writer.Data)
        return E_T2NOFREEMEMORY;
    Writer.Position = 0;
    PutHeader(&Writer, HeaderSize, Embed);

    Result = WriteStream(Write, Stream, Writer.Data, HeaderSize);
    Free(Writer.Data);
    if (Result)
        return Result;

    XorFontData(Font, Embed->FontSize);
    return WriteStream(Write, Stream, Font, Embed->FontSize);
}

static LONG EmbedFontData(HDC Dc, BYTE *Font, ULONG FontSize, ULONG Flags, ULONG CharSet, ULONG *PrivStatus, ULONG *Status,
                          WRITEEMBEDPROC Write, LPVOID Stream, const TTEMBEDINFO *Info)
{
    EMBED_FONT Embed = { Font, FontSize };
    OUTLINETEXTMETRICW *Outline = NULL;
    WCHAR FaceName[LF_FULLFACESIZE] = L"";
    TEXTMETRICW Metrics = { 0 };
    USHORT Type, Weight;
    ULONG Size;
    LONG Result;

    *Status = 0;
    *PrivStatus = EMBED_NOEMBEDDING;

    Embed.Os2 = SfntFindTable(Font, FontSize, TAG_OS2, 68, &Size);
    if (!Embed.Os2 || (GetBe16(Embed.Os2) && Size < 86))
        return E_FONTNOTEMBEDDABLE;

    Type = GetBe16(Embed.Os2 + 8);
    *PrivStatus = GetEmbeddingPrivileges(Type);
    if (*PrivStatus == EMBED_NOEMBEDDING)
        return E_FONTNOTEMBEDDABLE;

    Embed.Head = SfntFindTable(Font, FontSize, TAG_HEAD, 54, NULL);
    if (!Embed.Head || !SfntCheckTables(Font, FontSize))
        return E_ERRORREADINGFONTDATA;

    Weight = GetBe16(Embed.Os2 + 4);
    Embed.Italic = (GetBe16(Embed.Os2 + 62) & 1) || (GetBe16(Embed.Head + 44) & 2);

    if (GetTextMetricsW(Dc, &Metrics))
    {
        if ((Metrics.tmItalic && !Embed.Italic) || (Metrics.tmWeight >= FW_BOLD && Metrics.tmWeight > Weight))
            *Status |= TTEMBED_VARIATIONSIMULATED;
    }
    if ((*Status & TTEMBED_VARIATIONSIMULATED) && (Flags & TTEMBED_FAILIFVARIATIONSIMULATED))
    {
        *PrivStatus = EMBED_NOEMBEDDING;
        return E_FONTVARIATIONSIMULATED;
    }

    Size = GetOutlineTextMetricsW(Dc, 0, NULL);
    if (Size)
    {
        Outline = Allocate(Size);
        if (!Outline)
            return E_T2NOFREEMEMORY;
        if (!GetOutlineTextMetricsW(Dc, Size, Outline))
        {
            Free(Outline);
            return E_ERRORACCESSINGFACENAME;
        }
        Embed.FamilyName = (LPCWSTR)((BYTE *)Outline + (ULONG_PTR)Outline->otmpFamilyName);
        Embed.StyleName = (LPCWSTR)((BYTE *)Outline + (ULONG_PTR)Outline->otmpStyleName);
    }
    else
    {
        GetTextFaceW(Dc, ARRAYSIZE(FaceName), FaceName);
        Embed.FamilyName = FaceName;
        Embed.StyleName = L"";
    }

    /* TODO: reduce the font to the requested characters, the whole font is written */
    if ((Flags & TTEMBED_SUBSET) || (Type & FSTYPE_NO_SUBSETTING))
        *Status |= TTEMBED_SUBSETCANCEL;

    /* TODO: compress with MicroType Express, the font is written uncompressed */
    Embed.Flags = (Flags & ~(TTEMBED_SUBSET | TTEMBED_TTCOMPRESSED)) | TTEMBED_XORENCRYPTDATA;
    if (CharSet == CHARSET_GLYPHIDX)
        Embed.Flags |= EOT_GLYPH_INDEX_SUBSET;
    Embed.CharSet = Metrics.tmCharSet;
    Embed.Info = Info;

    Result = WriteFont(&Embed, Font, Write, Stream);
    Free(Outline);
    return Result;
}

static LONG CheckEmbedParameters(HDC Dc, ULONG Flags, ULONG CharSet, ULONG *PrivStatus, ULONG *Status,
                                 WRITEEMBEDPROC Write, const TTEMBEDINFO *Info)
{
    if (Flags & ~VALID_EMBED_FLAGS)
        return E_FLAGSINVALID;
    if (CharSet != CHARSET_UNICODE && CharSet != CHARSET_SYMBOL && CharSet != CHARSET_GLYPHIDX)
        return E_CHARSETINVALID;
    if (!Dc)
        return E_HDCINVALID;
    if (!PrivStatus)
        return E_PRIVSTATUSINVALID;
    if (!Status)
        return E_STATUSINVALID;
    if (!Write)
        return E_STREAMINVALID;
    if (Info && Info->pusRootStr && Info->usRootStrSize > MAX_ROOT_STRING_LENGTH)
        return E_INPUTPARAMINVALID;
    return E_NONE;
}

static LONG GetSelectedFace(HDC Dc, BYTE **Font, ULONG *FontSize)
{
    ULONG HeadSize, NameSize, Index, FaceSize;
    BYTE *Head, *Name, *Face;
    LONG Result;

    *Font = GetFontTable(Dc, TAG_TTC, FontSize);
    if (!*Font)
        *Font = GetFontTable(Dc, 0, FontSize);
    if (!*Font)
        return E_ERRORACCESSINGFONTDATA;
    if (!SfntIsCollection(*Font, *FontSize))
        return E_NONE;

    Head = GetFontTable(Dc, TAG_HEAD, &HeadSize);
    Name = GetFontTable(Dc, TAG_NAME, &NameSize);
    Result = E_ERRORACCESSINGFONTDATA;
    if (Head && Name && SfntFindFace(*Font, *FontSize, Head, HeadSize, Name, NameSize, &Index))
        Result = SfntExtractFace(*Font, *FontSize, Index, &Face, &FaceSize);
    Free(Head);
    Free(Name);
    Free(*Font);

    *Font = Result ? NULL : Face;
    *FontSize = Result ? 0 : FaceSize;
    return Result;
}

static LONG EmbedSelectedFont(HDC Dc, ULONG Flags, ULONG CharSet, ULONG *PrivStatus, ULONG *Status,
                              WRITEEMBEDPROC Write, LPVOID Stream, const TTEMBEDINFO *Info)
{
    OUTLINETEXTMETRICW Outline;
    ULONG FontSize;
    BYTE *Font;
    LONG Result;

    Result = CheckEmbedParameters(Dc, Flags, CharSet, PrivStatus, Status, Write, Info);
    if (Result)
        return Result;

    Outline.otmSize = sizeof(Outline);
    if (!GetOutlineTextMetricsW(Dc, sizeof(Outline), &Outline))
        return E_NOTATRUETYPEFONT;

    Result = GetSelectedFace(Dc, &Font, &FontSize);
    if (Result)
        return Result;

    Result = EmbedFontData(Dc, Font, FontSize, Flags, CharSet, PrivStatus, Status, Write, Stream, Info);
    Free(Font);
    return Result;
}

LONG WINAPI TTEmbedFont(HDC hDC, ULONG ulFlags, ULONG ulCharSet, ULONG *pulPrivStatus, ULONG *pulStatus,
                        WRITEEMBEDPROC lpfnWriteToStream, LPVOID lpvWriteStream, USHORT *pusCharCodeSet,
                        USHORT usCharCodeCount, USHORT usLanguage, TTEMBEDINFO *pTTEmbedInfo)
{
    TRACE("%p, %#lx, %lu, %p, %p, %p, %p, %p, %u, %u, %p\n", hDC, ulFlags, ulCharSet, pulPrivStatus, pulStatus,
          lpfnWriteToStream, lpvWriteStream, pusCharCodeSet, usCharCodeCount, usLanguage, pTTEmbedInfo);

    return EmbedSelectedFont(hDC, ulFlags, ulCharSet, pulPrivStatus, pulStatus, lpfnWriteToStream, lpvWriteStream, pTTEmbedInfo);
}

LONG WINAPI TTEmbedFontEx(HDC hDC, ULONG ulFlags, ULONG ulCharSet, ULONG *pulPrivStatus, ULONG *pulStatus,
                          WRITEEMBEDPROC lpfnWriteToStream, LPVOID lpvWriteStream, ULONG *pulCharCodeSet,
                          USHORT usCharCodeCount, USHORT usLanguage, TTEMBEDINFO *pTTEmbedInfo)
{
    TRACE("%p, %#lx, %lu, %p, %p, %p, %p, %p, %u, %u, %p\n", hDC, ulFlags, ulCharSet, pulPrivStatus, pulStatus,
          lpfnWriteToStream, lpvWriteStream, pulCharCodeSet, usCharCodeCount, usLanguage, pTTEmbedInfo);

    return EmbedSelectedFont(hDC, ulFlags, ulCharSet, pulPrivStatus, pulStatus, lpfnWriteToStream, lpvWriteStream, pTTEmbedInfo);
}

static LONG ReadFontFile(LPCSTR FileName, BYTE **Font, ULONG *FontSize)
{
    LARGE_INTEGER Size;
    LONG Result = E_NONE;
    HANDLE File;
    DWORD Read;

    if (!FileName)
        return E_FILE_NOT_FOUND;

    File = CreateFileA(FileName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return E_FILE_NOT_FOUND;

    if (!GetFileSizeEx(File, &Size) || !Size.QuadPart)
    {
        CloseHandle(File);
        return E_FILE_NOT_FOUND;
    }

    *Font = Size.QuadPart <= MAX_FONT_SIZE ? Allocate((SIZE_T)Size.QuadPart) : NULL;
    if (!*Font)
        Result = E_T2NOFREEMEMORY;
    else if (!ReadFile(File, *Font, Size.LowPart, &Read, NULL) || Read != Size.LowPart)
        Result = E_ERRORREADINGFONTDATA;
    CloseHandle(File);

    if (Result)
    {
        Free(*Font);
        return Result;
    }
    *FontSize = Size.LowPart;
    return E_NONE;
}

LONG WINAPI TTEmbedFontFromFileA(HDC hDC, LPCSTR szFontFileName, USHORT usTTCIndex, ULONG ulFlags, ULONG ulCharSet,
                                 ULONG *pulPrivStatus, ULONG *pulStatus, WRITEEMBEDPROC lpfnWriteToStream,
                                 LPVOID lpvWriteStream, USHORT *pusCharCodeSet, USHORT usCharCodeCount,
                                 USHORT usLanguage, TTEMBEDINFO *pTTEmbedInfo)
{
    BYTE *Font, *Face;
    ULONG FontSize;
    LONG Result;

    TRACE("%p, %s, %u, %#lx, %lu, %p, %p, %p, %p, %p, %u, %u, %p\n", hDC, debugstr_a(szFontFileName), usTTCIndex, ulFlags,
          ulCharSet, pulPrivStatus, pulStatus, lpfnWriteToStream, lpvWriteStream, pusCharCodeSet, usCharCodeCount,
          usLanguage, pTTEmbedInfo);

    Result = CheckEmbedParameters(hDC, ulFlags, ulCharSet, pulPrivStatus, pulStatus, lpfnWriteToStream, pTTEmbedInfo);
    if (Result)
        return Result;

    Result = ReadFontFile(szFontFileName, &Font, &FontSize);
    if (Result)
        return Result;

    if (SfntIsCollection(Font, FontSize))
    {
        Result = SfntExtractFace(Font, FontSize, usTTCIndex, &Face, &FontSize);
        Free(Font);
        if (Result)
            return Result;
        Font = Face;
    }

    Result = EmbedFontData(hDC, Font, FontSize, ulFlags, ulCharSet, pulPrivStatus, pulStatus, lpfnWriteToStream,
                           lpvWriteStream, pTTEmbedInfo);
    Free(Font);
    return Result;
}

LONG WINAPI TTCharToUnicode(HDC hDC, UCHAR *pucCharCodes, ULONG ulCharCodeSize, USHORT *pusShortCodes,
                            ULONG ulShortCodeSize, ULONG ulFlags)
{
    OUTLINETEXTMETRICW Outline;
    WCHAR Character;
    ULONG i;

    TRACE("%p, %p, %lu, %p, %lu, %#lx\n", hDC, pucCharCodes, ulCharCodeSize, pusShortCodes, ulShortCodeSize, ulFlags);

    if (!hDC)
        return E_HDCINVALID;
    if (!ulShortCodeSize)
        return ulCharCodeSize;
    if (!pucCharCodes || !pusShortCodes || !ulCharCodeSize)
        return E_ERRORCONVERTINGCHARS;

    Outline.otmSize = sizeof(Outline);
    if (!GetOutlineTextMetricsW(hDC, sizeof(Outline), &Outline))
        return E_ERRORCONVERTINGCHARS;

    for (i = 0; i < ulCharCodeSize; i++)
    {
        if (i == ulShortCodeSize)
            return E_ERRORCONVERTINGCHARS;
        if (Outline.otmTextMetrics.tmCharSet == SYMBOL_CHARSET)
            Character = 0xF000 + pucCharCodes[i];
        else if (!MultiByteToWideChar(EOT_WINDOWS_CODEPAGE, 0, (LPCSTR)&pucCharCodes[i], 1, &Character, 1))
            return E_ERRORCONVERTINGCHARS;
        pusShortCodes[i] = Character;
    }
    return E_NONE;
}

LONG WINAPI TTEnableEmbeddingForFacename(LPSTR lpszFacename, BOOL bEnable)
{
    DWORD Value = 0;
    LONG Error;
    HKEY Key;

    TRACE("%s, %d\n", debugstr_a(lpszFacename), bEnable);

    if (!lpszFacename)
        return E_FACENAMEINVALID;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Shared Tools\\t2embed", 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL))
        return E_ERRORACCESSINGEXCLUDELIST;

    if (bEnable)
        Error = RegDeleteValueA(Key, lpszFacename);
    else
        Error = RegSetValueExA(Key, lpszFacename, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);

    if (Error && !(bEnable && Error == ERROR_FILE_NOT_FOUND))
        return E_ERRORACCESSINGEXCLUDELIST;
    return E_NONE;
}

LONG WINAPI TTRunValidationTests(HDC hDC, TTVALIDATIONTESTPARAMS *pTestParam)
{
    TRACE("%p, %p\n", hDC, pTestParam);
    return E_API_NOTIMPL;
}

LONG WINAPI TTRunValidationTestsEx(HDC hDC, TTVALIDATIONTESTPARAMSEX *pTestParam)
{
    TRACE("%p, %p\n", hDC, pTestParam);
    return E_API_NOTIMPL;
}
