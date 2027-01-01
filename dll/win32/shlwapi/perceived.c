/*
 * PROJECT:     LiberNT shell utility library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What kind of file an extension stands for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>

int WINAPI StrCmpICW(LPCWSTR First, LPCWSTR Second);

#define WORD_LENGTH 40
#define FIXED_KIND PERCEIVEDFLAG_HARDCODED
#define FIXED_KIND_NATIVE (PERCEIVEDFLAG_HARDCODED | PERCEIVEDFLAG_NATIVESUPPORT)
#define WORD_KIND PERCEIVEDFLAG_SOFTCODED
#define WORD_KIND_NATIVE (PERCEIVEDFLAG_SOFTCODED | PERCEIVEDFLAG_NATIVESUPPORT)

typedef struct _PERCEIVED_KIND
{
    PERCEIVED Type;
    PCWSTR Name;
    INT RegisteredFlags;
    INT BuiltInFlags;
    PCWSTR Extensions;
} PERCEIVED_KIND;

/* The extensions of a kind follow each other, an empty one ends them */
static const PERCEIVED_KIND Kinds[] =
{
    { PERCEIVED_TYPE_UNSPECIFIED, L"", WORD_KIND, FIXED_KIND, L".lnk\0.search-ms\0" },
    { PERCEIVED_TYPE_TEXT, L"text", WORD_KIND_NATIVE, FIXED_KIND_NATIVE, L"" },
    { PERCEIVED_TYPE_IMAGE, L"image", WORD_KIND, FIXED_KIND_NATIVE | PERCEIVEDFLAG_GDIPLUS,
      L".bmp\0.dib\0.emf\0.gif\0.ico\0.jfif\0.jpe\0.jpeg\0.jpg\0.png\0.rle\0.tif\0.tiff\0.wmf\0" },
    { PERCEIVED_TYPE_AUDIO, L"audio", WORD_KIND, FIXED_KIND_NATIVE | PERCEIVEDFLAG_WMSDK,
      L".aif\0.aifc\0.aiff\0.au\0.m3u\0.mid\0.midi\0.mp2\0.mp3\0.rmi\0.snd\0.wav\0.wax\0.wma\0" },
    { PERCEIVED_TYPE_VIDEO, L"video", WORD_KIND, FIXED_KIND_NATIVE | PERCEIVEDFLAG_WMSDK,
      L".asf\0.asx\0.avi\0.dvr-ms\0.ivf\0.m1v\0.mp2v\0.mpa\0.mpe\0.mpeg\0.mpg\0.mpv2\0.wm\0.wmv\0.wmx\0.wvx\0" },
    { PERCEIVED_TYPE_COMPRESSED, L"compressed", WORD_KIND, FIXED_KIND_NATIVE | PERCEIVEDFLAG_ZIPFOLDER, L".zip\0" },
    { PERCEIVED_TYPE_DOCUMENT, L"document", WORD_KIND, FIXED_KIND, L".htm\0.html\0.mht\0" },
    { PERCEIVED_TYPE_SYSTEM, L"system", WORD_KIND, FIXED_KIND, L".cpl\0" },
    { PERCEIVED_TYPE_APPLICATION, L"application", WORD_KIND, FIXED_KIND,
      L".bas\0.bat\0.cmd\0.com\0.exe\0.hta\0.msi\0.pif\0.reg\0.scr\0.vb\0" },
    { PERCEIVED_TYPE_GAMEMEDIA, L"gamemedia", WORD_KIND_NATIVE, FIXED_KIND_NATIVE, L"" },
};

static BOOL
HasExtension(
    _In_ const PERCEIVED_KIND *Kind,
    _In_opt_ PCWSTR Extension)
{
    PCWSTR Entry;

    if (!Extension)
        return FALSE;
    for (Entry = Kind->Extensions; *Entry; Entry += wcslen(Entry) + 1)
        if (!StrCmpICW(Entry, Extension))
            return TRUE;
    return FALSE;
}

static HRESULT
ReadRegisteredWord(
    _In_opt_ PCWSTR Key,
    _Out_writes_(WORD_LENGTH) PWSTR Word)
{
    DWORD Size = WORD_LENGTH * sizeof(WCHAR);

    return HRESULT_FROM_WIN32(RegGetValueW(HKEY_CLASSES_ROOT, Key, L"PerceivedType", RRF_RT_REG_SZ, NULL, Word, &Size));
}

/* The class of the extension counts before the kinds that the system keeps apart from it */
static HRESULT
FindRegisteredWord(
    _In_opt_ PCWSTR Extension,
    _Out_writes_(WORD_LENGTH) PWSTR Word)
{
    WCHAR Key[MAX_PATH];
    HRESULT Result = ReadRegisteredWord(Extension, Word);

    if (SUCCEEDED(Result))
        return Result;
    Result = StringCchPrintfW(Key, RTL_NUMBER_OF(Key), L"SystemFileAssociations\\%s", Extension ? Extension : L"");
    return SUCCEEDED(Result) ? ReadRegisteredWord(Key, Word) : Result;
}

static HRESULT
CopyName(
    _In_ PCWSTR Name,
    _Outptr_opt_ PWSTR *Copy)
{
    return Copy ? SHStrDupW(Name, Copy) : S_OK;
}

/* A word that is no known kind is a kind of its own */
HRESULT
WINAPI
AssocGetPerceivedType(
    LPCWSTR Extension,
    PERCEIVED *Type,
    INT *Flags,
    LPWSTR *Name)
{
    WCHAR Word[WORD_LENGTH];
    HRESULT Result;
    UINT Index;

    *Type = PERCEIVED_TYPE_UNSPECIFIED;
    *Flags = PERCEIVEDFLAG_UNDEFINED;
    if (Name)
        *Name = NULL;

    for (Index = 0; Index < RTL_NUMBER_OF(Kinds); Index++)
    {
        if (!HasExtension(&Kinds[Index], Extension))
            continue;
        *Type = Kinds[Index].Type;
        *Flags = Kinds[Index].BuiltInFlags;
        return *Kinds[Index].Name ? CopyName(Kinds[Index].Name, Name) : E_FAIL;
    }

    Result = FindRegisteredWord(Extension, Word);
    if (FAILED(Result))
        return Result;
    for (Index = 0; Index < RTL_NUMBER_OF(Kinds); Index++)
    {
        if (StrCmpICW(Kinds[Index].Name, Word))
            continue;
        *Type = Kinds[Index].Type;
        *Flags = Kinds[Index].RegisteredFlags;
        return CopyName(Kinds[Index].Name, Name);
    }
    *Type = PERCEIVED_TYPE_CUSTOM;
    *Flags = WORD_KIND;
    return CopyName(Word, Name);
}
